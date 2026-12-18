#include "dxca/coreaudio/auhal_capture.hpp"

#include <AudioToolbox/AudioToolbox.h>
#include <CoreAudio/CoreAudio.h>
#include <CoreFoundation/CoreFoundation.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <vector>

namespace dxca::coreaudio {

namespace {

uint32_t bytesPerFrameForFormat(uint32_t fmt, uint32_t chFallback) noexcept {
  switch (fmt) {
    case DXCA_FMT_MONO8:
      return 1u;
    case DXCA_FMT_MONO16:
    case DXCA_FMT_STEREO8:
      return 2u;
    case DXCA_FMT_STEREO16:
    case DXCA_FMT_MONO_F32:
      return 4u;
    case DXCA_FMT_STEREO_F32:
      return 8u;
    default:
      return chFallback * 2u;
  }
}

uint32_t channelsForFormat(uint32_t fmt, uint32_t fallbackCh) noexcept {
  switch (fmt) {
    case DXCA_FMT_MONO8:
    case DXCA_FMT_MONO16:
    case DXCA_FMT_MONO_F32:
      return 1u;
    case DXCA_FMT_STEREO8:
    case DXCA_FMT_STEREO16:
    case DXCA_FMT_STEREO_F32:
      return 2u;
    default:
      return fallbackCh >= 2u ? 2u : 1u;
  }
}

AudioDeviceID queryDefaultInputDeviceId() noexcept {
  AudioObjectPropertyAddress addr{
      kAudioHardwarePropertyDefaultInputDevice,
      kAudioObjectPropertyScopeGlobal,
      kAudioObjectPropertyElementMain,
  };
  AudioDeviceID deviceId = kAudioObjectUnknown;
  UInt32 size = sizeof(deviceId);
  if (AudioObjectGetPropertyData(kAudioObjectSystemObject, &addr, 0, nullptr, &size, &deviceId) !=
      noErr) {
    return kAudioObjectUnknown;
  }
  return deviceId;
}

uint32_t queryInputDeviceNominalRate(AudioDeviceID deviceId, uint32_t fallbackRate) noexcept {
  if (deviceId == kAudioObjectUnknown) {
    return fallbackRate;
  }
  AudioObjectPropertyAddress rateAddr{
      kAudioDevicePropertyNominalSampleRate,
      kAudioObjectPropertyScopeInput,
      kAudioObjectPropertyElementMain,
  };
  Float64 nominalRate = 0.0;
  UInt32 rateSize = sizeof(nominalRate);
  if (AudioObjectGetPropertyData(deviceId, &rateAddr, 0, nullptr, &rateSize, &nominalRate) ==
          noErr &&
      nominalRate >= 8000.0 && nominalRate <= 192000.0) {
    return static_cast<uint32_t>(nominalRate + 0.5);
  }
  return fallbackRate;
}

uint32_t countInputDeviceChannels(AudioDeviceID deviceId) noexcept {
  AudioObjectPropertyAddress cfgAddr{
      kAudioDevicePropertyStreamConfiguration,
      kAudioObjectPropertyScopeInput,
      kAudioObjectPropertyElementMain,
  };
  UInt32 size = 0u;
  if (AudioObjectGetPropertyDataSize(deviceId, &cfgAddr, 0, nullptr, &size) != noErr ||
      size < sizeof(AudioBufferList)) {
    return 0u;
  }
  std::vector<uint8_t> raw(size);
  auto* abl = reinterpret_cast<AudioBufferList*>(raw.data());
  if (AudioObjectGetPropertyData(deviceId, &cfgAddr, 0, nullptr, &size, abl) != noErr) {
    return 0u;
  }
  uint32_t total = 0u;
  for (UInt32 i = 0u; i < abl->mNumberBuffers; ++i) {
    total += abl->mBuffers[i].mNumberChannels;
  }
  return total;
}

void copyInputDeviceNameUtf8(AudioDeviceID deviceId, char* outBuf, size_t outCap) noexcept {
  if (!outBuf || outCap == 0u) {
    return;
  }
  AudioObjectPropertyAddress nameAddr{
      kAudioObjectPropertyName,
      kAudioObjectPropertyScopeGlobal,
      kAudioObjectPropertyElementMain,
  };
  CFStringRef cfName = nullptr;
  UInt32 size = sizeof(cfName);
  if (AudioObjectGetPropertyData(deviceId, &nameAddr, 0, nullptr, &size, &cfName) == noErr &&
      cfName != nullptr) {
    const Boolean ok = CFStringGetCString(cfName, outBuf, static_cast<CFIndex>(outCap),
                                          kCFStringEncodingUTF8);
    CFRelease(cfName);
    if (ok && outBuf[0] != '\0') {
      return;
    }
  }
  std::snprintf(outBuf, outCap, "CoreAudio Input %u", static_cast<unsigned>(deviceId));
}

OSStatus auhalInputProc(void* inRefCon,
                        AudioUnitRenderActionFlags* ioActionFlags,
                        const AudioTimeStamp* inTimeStamp,
                        UInt32 inBusNumber,
                        UInt32 inNumberFrames,
                        AudioBufferList* ioData) {
  (void)ioData;
  auto* self = static_cast<AuhalCapture*>(inRefCon);
  if (!self) {
    return noErr;
  }
  return self->handleInputCallback(nullptr, ioActionFlags, inTimeStamp, inBusNumber,
                                   inNumberFrames);
}

}  // namespace

AuhalCapture::~AuhalCapture() {
  stop();
}

void AuhalCapture::attachRing(DxcaSharedCaptureRingHeader* hdr,
                              uint8_t* ringData,
                              uint32_t capBytes,
                              uint32_t captureMode,
                              bool forceSilenceClock) noexcept {
  stop();
  hdr_ = hdr;
  ringData_ = ringData;
  capBytes_ = capBytes;
  captureMode_ = captureMode;
  forceSilenceClock_ = forceSilenceClock;
  if (hdr_) {
    hdr_->magic = DXCA_CAPTURE_RING_MAGIC;
    hdr_->capacityBytes = capBytes_;
    __atomic_store_n(&hdr_->writeByteOffset, 0u, __ATOMIC_RELEASE);
    __atomic_store_n(&hdr_->readByteOffset, 0u, __ATOMIC_RELEASE);
    __atomic_store_n(&hdr_->overrunCount, 0u, __ATOMIC_RELEASE);
    __atomic_store_n(&hdr_->sampleRate, sampleRate_, __ATOMIC_RELEASE);
    __atomic_store_n(&hdr_->channels, static_cast<uint16_t>(channels_), __ATOMIC_RELEASE);
    __atomic_store_n(&hdr_->sampleFormat, static_cast<uint16_t>(sampleFormat_), __ATOMIC_RELEASE);
  }
}

void AuhalCapture::configure(uint32_t sampleRate,
                             uint32_t channels,
                             uint32_t sampleFormat) noexcept {
  const bool wasStarted = started_.load(std::memory_order_acquire);
  if (wasStarted) {
    stop();
  }
  sampleRate_ = (sampleRate >= 8000u && sampleRate <= 192000u) ? sampleRate : 48000u;
  sampleFormat_ = sampleFormat != 0u ? sampleFormat : DXCA_FMT_MONO16;
  channels_ = channelsForFormat(sampleFormat_, channels);
  if (hdr_) {
    __atomic_store_n(&hdr_->sampleRate, sampleRate_, __ATOMIC_RELEASE);
    __atomic_store_n(&hdr_->channels, static_cast<uint16_t>(channels_), __ATOMIC_RELEASE);
    __atomic_store_n(&hdr_->sampleFormat, static_cast<uint16_t>(sampleFormat_), __ATOMIC_RELEASE);
    __atomic_store_n(&hdr_->writeByteOffset, 0u, __ATOMIC_RELEASE);
    __atomic_store_n(&hdr_->readByteOffset, 0u, __ATOMIC_RELEASE);
  }
  if (wasStarted) {
    start();
  }
}

bool AuhalCapture::tryOpenInputUnit(uint32_t subType, uint32_t inDev) noexcept {
  AudioComponentDescription desc{};
  desc.componentType = kAudioUnitType_Output;
  desc.componentSubType = subType;
  desc.componentManufacturer = kAudioUnitManufacturer_Apple;

  AudioComponent comp = AudioComponentFindNext(nullptr, &desc);
  AudioUnit unit = nullptr;
  if (comp == nullptr || AudioComponentInstanceNew(comp, &unit) != noErr || unit == nullptr) {
    return false;
  }

  UInt32 enableInput = 1u;
  UInt32 disableOutput = 0u;
  OSStatus status = AudioUnitSetProperty(unit, kAudioOutputUnitProperty_EnableIO,
                                         kAudioUnitScope_Input, 1, &enableInput, sizeof(enableInput));
  if (status == noErr) {
    status = AudioUnitSetProperty(unit, kAudioOutputUnitProperty_EnableIO, kAudioUnitScope_Output,
                                  0, &disableOutput, sizeof(disableOutput));
  }
  if (status == noErr) {
    AudioDeviceID dev = static_cast<AudioDeviceID>(inDev);
    status = AudioUnitSetProperty(unit, kAudioOutputUnitProperty_CurrentDevice,
                                  kAudioUnitScope_Global, 0, &dev, sizeof(dev));
  }
  if (status == noErr) {
    hwChannels_ = channels_ == 2u ? 2u : 1u;
    AudioStreamBasicDescription asbd{};
    asbd.mSampleRate = static_cast<Float64>(sampleRate_);
    asbd.mFormatID = kAudioFormatLinearPCM;
    asbd.mFormatFlags = kAudioFormatFlagIsFloat | kAudioFormatFlagIsPacked;
    asbd.mFramesPerPacket = 1u;
    asbd.mChannelsPerFrame = hwChannels_;
    asbd.mBitsPerChannel = 32u;
    asbd.mBytesPerFrame = hwChannels_ * 4u;
    asbd.mBytesPerPacket = asbd.mBytesPerFrame;
    status = AudioUnitSetProperty(unit, kAudioUnitProperty_StreamFormat, kAudioUnitScope_Output, 1,
                                  &asbd, sizeof(asbd));
  }
  if (status == noErr) {
    AURenderCallbackStruct cb{};
    cb.inputProc = &auhalInputProc;
    cb.inputProcRefCon = this;
    status = AudioUnitSetProperty(unit, kAudioOutputUnitProperty_SetInputCallback,
                                  kAudioUnitScope_Global, 0, &cb, sizeof(cb));
  }
  if (status == noErr) {
    status = AudioUnitInitialize(unit);
  }
  if (status == noErr) {
    status = AudioOutputUnitStart(unit);
  }
  if (status == noErr) {
    audioUnit_ = unit;
    usingVoiceProcessing_ = (subType == kAudioUnitSubType_VoiceProcessingIO);
    return true;
  }

  AudioUnitUninitialize(unit);
  AudioComponentInstanceDispose(unit);
  return false;
}

bool AuhalCapture::openHardwareInput() noexcept {
  const AudioDeviceID inDev = queryDefaultInputDeviceId();
  if (inDev == kAudioObjectUnknown || countInputDeviceChannels(inDev) == 0u) {
    return false;
  }

  if (voiceProcessingEnabled_ &&
      tryOpenInputUnit(kAudioUnitSubType_VoiceProcessingIO, static_cast<uint32_t>(inDev))) {
    return true;
  }
  return tryOpenInputUnit(kAudioUnitSubType_HALOutput, static_cast<uint32_t>(inDev));
}

void AuhalCapture::closeHardwareInput() noexcept {
  usingVoiceProcessing_ = false;
  if (audioUnit_ != nullptr) {
    AudioUnit unit = static_cast<AudioUnit>(audioUnit_);
    AudioOutputUnitStop(unit);
    AudioUnitUninitialize(unit);
    AudioComponentInstanceDispose(unit);
    audioUnit_ = nullptr;
  }
}

int32_t AuhalCapture::handleInputCallback(void* unitVoid,
                                          uint32_t* ioActionFlags,
                                          const void* inTimeStamp,
                                          uint32_t inBusNumber,
                                          uint32_t inNumberFrames) noexcept {
  (void)unitVoid;
  AudioUnit unit = static_cast<AudioUnit>(audioUnit_);
  if (!unit || !started_.load(std::memory_order_relaxed)) {
    return noErr;
  }
  const uint32_t frames = std::min<uint32_t>(inNumberFrames, 4096u);
  if (frames == 0u) {
    return noErr;
  }
  AudioBufferList abl{};
  abl.mNumberBuffers = 1u;
  abl.mBuffers[0].mNumberChannels = hwChannels_;
  abl.mBuffers[0].mDataByteSize = frames * hwChannels_ * sizeof(float);
  abl.mBuffers[0].mData = ioFloatScratch_.data();

  if (AudioUnitRender(unit, ioActionFlags, static_cast<const AudioTimeStamp*>(inTimeStamp),
                      inBusNumber, frames, &abl) == noErr) {
    encodeAndPushFloat(ioFloatScratch_.data(), frames, hwChannels_);
  }
  return noErr;
}

void AuhalCapture::encodeAndPushFloat(const float* inFloat,
                                      uint32_t frames,
                                      uint32_t srcCh) noexcept {
  if (!inFloat || frames == 0u) {
    return;
  }
  const uint32_t dstCh = channels_;
  const uint32_t bpf = bytesPerFrameForFormat(sampleFormat_, dstCh);
  const uint32_t neededBytes = frames * bpf;
  if (neededBytes > ioEncodedScratch_.size()) {
    return;
  }
  uint8_t* dst = ioEncodedScratch_.data();

  auto sampleAt = [inFloat, srcCh](uint32_t f, uint32_t c) noexcept -> float {
    if (srcCh == 1u) {
      return inFloat[f];
    }
    return inFloat[f * srcCh + (c < srcCh ? c : 0u)];
  };

  for (uint32_t f = 0u; f < frames; ++f) {
    for (uint32_t c = 0u; c < dstCh; ++c) {
      const float s = std::clamp(sampleAt(f, c), -1.0f, 1.0f);
      if (sampleFormat_ == DXCA_FMT_MONO8 || sampleFormat_ == DXCA_FMT_STEREO8) {
        const long v = static_cast<long>(s * 127.0f) + 128L;
        dst[f * dstCh + c] = static_cast<uint8_t>(std::clamp(v, 0L, 255L));
      } else if (sampleFormat_ == DXCA_FMT_MONO_F32 || sampleFormat_ == DXCA_FMT_STEREO_F32) {
        std::memcpy(dst + (f * dstCh + c) * 4u, &s, sizeof(float));
      } else {
        const long v = static_cast<long>(s * 32767.0f);
        const int16_t i16 = static_cast<int16_t>(std::clamp(v, -32768L, 32767L));
        std::memcpy(dst + (f * dstCh + c) * 2u, &i16, sizeof(int16_t));
      }
    }
  }
  pushCapturedPcm(dst, neededBytes);
}

void AuhalCapture::pushCapturedPcm(const uint8_t* bytes, uint32_t byteSize) noexcept {
  if (!hdr_ || !ringData_ || capBytes_ == 0u || !bytes || byteSize == 0u) {
    return;
  }
  if (byteSize > capBytes_) {
    bytes += (byteSize - capBytes_);
    byteSize = capBytes_;
    __atomic_fetch_add(&hdr_->overrunCount, 1u, __ATOMIC_RELAXED);
  }

  const uint64_t w = __atomic_load_n(&hdr_->writeByteOffset, __ATOMIC_RELAXED);
  const uint64_t r = __atomic_load_n(&hdr_->readByteOffset, __ATOMIC_ACQUIRE);
  if ((w - r) + byteSize > capBytes_) {
    __atomic_fetch_add(&hdr_->overrunCount, 1u, __ATOMIC_RELAXED);
  }

  const uint32_t pos = static_cast<uint32_t>(w % capBytes_);
  const uint32_t first = std::min<uint32_t>(byteSize, capBytes_ - pos);
  std::memcpy(ringData_ + pos, bytes, first);
  if (byteSize > first) {
    std::memcpy(ringData_, bytes + first, byteSize - first);
  }
  __atomic_store_n(&hdr_->writeByteOffset, w + byteSize, __ATOMIC_RELEASE);
}

void AuhalCapture::pushSilenceFrames(uint32_t frames) noexcept {
  if (!hdr_ || !ringData_ || capBytes_ == 0u || frames == 0u) {
    return;
  }
  const uint32_t bpf = bytesPerFrameForFormat(sampleFormat_, channels_);
  uint32_t remaining = frames * bpf;
  const uint8_t fillByte =
      (sampleFormat_ == DXCA_FMT_MONO8 || sampleFormat_ == DXCA_FMT_STEREO8) ? 128u : 0u;
  std::array<uint8_t, 4096u> zeros{};
  zeros.fill(fillByte);
  while (remaining > 0u) {
    const uint32_t chunk = std::min<uint32_t>(remaining, static_cast<uint32_t>(zeros.size()));
    pushCapturedPcm(zeros.data(), chunk);
    remaining -= chunk;
  }
}

uint64_t AuhalCapture::overrunCount() const noexcept {
  return hdr_ ? __atomic_load_n(&hdr_->overrunCount, __ATOMIC_ACQUIRE) : 0u;
}

bool AuhalCapture::start() noexcept {
  if (started_.load(std::memory_order_acquire)) {
    return true;
  }
  if (!hdr_ || !ringData_ || capBytes_ == 0u) {
    return false;
  }
  started_.store(true, std::memory_order_release);

  if (captureMode_ == DXCA_CAPTURE_AUTO && !forceSilenceClock_) {
    if (openHardwareInput()) {
      return true;
    }
  }

  stopRequested_.store(false, std::memory_order_release);
  silenceThread_ = std::thread(&AuhalCapture::silenceThreadLoop, this);
  return true;
}

void AuhalCapture::stop() noexcept {
  if (!started_.exchange(false, std::memory_order_acq_rel)) {
    return;
  }
  closeHardwareInput();
  if (silenceThread_.joinable()) {
    stopRequested_.store(true, std::memory_order_release);
    silenceThread_.join();
  }
}

void AuhalCapture::silenceThreadLoop() noexcept {
  constexpr uint32_t kPeriodMs = 10u;
  const uint32_t framesPerTick = std::max<uint32_t>(1u, sampleRate_ / 100u);
  auto nextTick = std::chrono::steady_clock::now();
  while (!stopRequested_.load(std::memory_order_acquire)) {
    pushSilenceFrames(framesPerTick);
    nextTick += std::chrono::milliseconds(kPeriodMs);
    const auto now = std::chrono::steady_clock::now();
    if (nextTick > now) {
      std::this_thread::sleep_for(nextTick - now);
    } else {
      nextTick = now;
    }
  }
}

bool AuhalCapture::enumerateCaptureDevice(uint32_t index, DxcaDeviceInfo* outInfo) noexcept {
  if (!outInfo) {
    return false;
  }
  const AudioDeviceID defId = queryDefaultInputDeviceId();

  AudioObjectPropertyAddress devsAddr{
      kAudioHardwarePropertyDevices,
      kAudioObjectPropertyScopeGlobal,
      kAudioObjectPropertyElementMain,
  };
  UInt32 size = 0u;
  std::vector<AudioDeviceID> ordered;
  if (AudioObjectGetPropertyDataSize(kAudioObjectSystemObject, &devsAddr, 0, nullptr, &size) ==
          noErr &&
      size >= sizeof(AudioDeviceID)) {
    std::vector<AudioDeviceID> all(size / sizeof(AudioDeviceID));
    if (AudioObjectGetPropertyData(kAudioObjectSystemObject, &devsAddr, 0, nullptr, &size,
                                   all.data()) == noErr) {
      if (defId != kAudioObjectUnknown && countInputDeviceChannels(defId) > 0u) {
        ordered.push_back(defId);
      }
      for (AudioDeviceID dev : all) {
        if (dev == defId) {
          continue;
        }
        if (countInputDeviceChannels(dev) > 0u) {
          ordered.push_back(dev);
        }
      }
    }
  }

  if (ordered.empty()) {
    if (index > 0u) {
      return false;
    }
    *outInfo = DxcaDeviceInfo{};
    outInfo->deviceIndex = 0u;
    outInfo->isDefault = 1u;
    outInfo->isCapture = 1u;
    outInfo->nominalSampleRate = 48000u;
    outInfo->channelCount = 1u;
    std::snprintf(outInfo->nameUtf8, sizeof(outInfo->nameUtf8), "dxca Silence Capture");
    return true;
  }

  if (index >= ordered.size()) {
    return false;
  }

  const AudioDeviceID chosen = ordered[index];
  *outInfo = DxcaDeviceInfo{};
  outInfo->deviceIndex = index;
  outInfo->isDefault = (chosen == defId) ? 1u : 0u;
  outInfo->isCapture = 1u;
  outInfo->nominalSampleRate = queryInputDeviceNominalRate(chosen, 48000u);
  const uint32_t ch = countInputDeviceChannels(chosen);
  outInfo->channelCount = ch > 0u ? ch : 1u;
  copyInputDeviceNameUtf8(chosen, outInfo->nameUtf8, sizeof(outInfo->nameUtf8));
  return true;
}

}  // namespace dxca::coreaudio
