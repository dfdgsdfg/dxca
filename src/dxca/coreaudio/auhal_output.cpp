#include "dxca/coreaudio/auhal_output.hpp"

#include <AudioToolbox/AudioToolbox.h>
#include <CoreAudio/CoreAudio.h>
#include <CoreFoundation/CoreFoundation.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <thread>
#include <vector>

namespace dxca::coreaudio {

namespace {

uint32_t clampPeriodFrames(uint32_t frames) noexcept {
  if (frames < 64u) {
    return 64u;
  }
  if (frames > 2048u) {
    return 2048u;
  }
  return frames;
}

AudioDeviceID queryDefaultOutputDeviceId() noexcept {
  AudioObjectPropertyAddress addr{
      kAudioHardwarePropertyDefaultOutputDevice,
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

uint32_t queryDeviceNominalRate(AudioDeviceID deviceId, uint32_t fallbackRate) noexcept {
  if (deviceId == kAudioObjectUnknown) {
    return fallbackRate;
  }
  AudioObjectPropertyAddress rateAddr{
      kAudioDevicePropertyNominalSampleRate,
      kAudioObjectPropertyScopeOutput,
      kAudioObjectPropertyElementMain,
  };
  Float64 nominalRate = 0.0;
  UInt32 rateSize = sizeof(nominalRate);
  if (AudioObjectGetPropertyData(deviceId, &rateAddr, 0, nullptr, &rateSize, &nominalRate) ==
          noErr &&
      nominalRate >= 44100.0 && nominalRate <= 192000.0) {
    return static_cast<uint32_t>(nominalRate + 0.5);
  }
  return fallbackRate;
}

uint32_t countDeviceChannels(AudioDeviceID deviceId, AudioObjectPropertyScope scope) noexcept {
  AudioObjectPropertyAddress cfgAddr{
      kAudioDevicePropertyStreamConfiguration,
      scope,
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

void copyDeviceNameUtf8(AudioDeviceID deviceId, char* outBuf, size_t outCap) noexcept {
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
  std::snprintf(outBuf, outCap, "CoreAudio Output %u", static_cast<unsigned>(deviceId));
}

OSStatus propertyListenerProc(AudioObjectID inObjectID,
                              UInt32 inNumberAddresses,
                              const AudioObjectPropertyAddress* inAddresses,
                              void* inClientData) {
  (void)inObjectID;
  (void)inNumberAddresses;
  (void)inAddresses;
  auto* self = static_cast<AuhalOutput*>(inClientData);
  if (self) {
    self->notifyPropertyChanged();
  }
  return noErr;
}

OSStatus auhalRenderProc(void* inRefCon,
                         AudioUnitRenderActionFlags* ioActionFlags,
                         const AudioTimeStamp* inTimeStamp,
                         UInt32 inBusNumber,
                         UInt32 inNumberFrames,
                         AudioBufferList* ioData) {
  (void)ioActionFlags;
  (void)inTimeStamp;
  (void)inBusNumber;

  auto* bridge = static_cast<AuhalOutput::CallbackBridge*>(inRefCon);
  if (!bridge || !bridge->fn || !ioData || ioData->mNumberBuffers == 0u) {
    return noErr;
  }

  AudioBuffer& buf = ioData->mBuffers[0];
  if (!buf.mData || buf.mNumberChannels != 2u) {
    return noErr;
  }
  const uint32_t maxFrames = buf.mDataByteSize / (2u * sizeof(float));
  const uint32_t frames = inNumberFrames < maxFrames ? inNumberFrames : maxFrames;
  if (frames > 0u) {
    bridge->fn(bridge->userData, static_cast<float*>(buf.mData), frames, bridge->sampleRate);
  }
  return noErr;
}

}  // namespace

AuhalOutput::~AuhalOutput() {
  stop();
}

void AuhalOutput::notifyPropertyChanged() noexcept {
  if (!started_.load(std::memory_order_acquire)) {
    return;
  }
  reconfigPending_.store(true, std::memory_order_release);
  if (deviceChangeFn_) {
    deviceChangeFn_(deviceChangeUserData_);
  }
}

bool AuhalOutput::openHardwareUnit(uint32_t targetRate) noexcept {
  const AudioDeviceID defId = queryDefaultOutputDeviceId();

  auto trySubType = [&](OSType subType, AudioDeviceID bindDev) -> AudioUnit {
    AudioComponentDescription desc{};
    desc.componentType = kAudioUnitType_Output;
    desc.componentSubType = subType;
    desc.componentManufacturer = kAudioUnitManufacturer_Apple;

    AudioComponent comp = AudioComponentFindNext(nullptr, &desc);
    AudioUnit unit = nullptr;
    if (comp == nullptr || AudioComponentInstanceNew(comp, &unit) != noErr || unit == nullptr) {
      return nullptr;
    }

    OSStatus status = noErr;
    if (subType == kAudioUnitSubType_HALOutput && bindDev != kAudioObjectUnknown) {
      status = AudioUnitSetProperty(unit, kAudioOutputUnitProperty_CurrentDevice,
                                    kAudioUnitScope_Global, 0, &bindDev, sizeof(bindDev));
    }

    if (status == noErr) {
      AudioStreamBasicDescription asbd{};
      asbd.mSampleRate = static_cast<Float64>(targetRate);
      asbd.mFormatID = kAudioFormatLinearPCM;
      asbd.mFormatFlags = kAudioFormatFlagIsFloat | kAudioFormatFlagIsPacked;
      asbd.mBytesPerPacket = 8u;
      asbd.mFramesPerPacket = 1u;
      asbd.mBytesPerFrame = 8u;
      asbd.mChannelsPerFrame = 2u;
      asbd.mBitsPerChannel = 32u;

      status = AudioUnitSetProperty(unit, kAudioUnitProperty_StreamFormat, kAudioUnitScope_Input, 0,
                                    &asbd, sizeof(asbd));
    }
    if (status == noErr) {
      UInt32 maxFrames = 4096u;
      AudioUnitSetProperty(unit, kAudioUnitProperty_MaximumFramesPerSlice, kAudioUnitScope_Global,
                           0, &maxFrames, sizeof(maxFrames));

      UInt32 bufferFrames = periodFrames_;
      AudioUnitSetProperty(unit, kAudioDevicePropertyBufferFrameSize, kAudioUnitScope_Global, 0,
                           &bufferFrames, sizeof(bufferFrames));

      bridge_.fn = callback_;
      bridge_.userData = userData_;
      bridge_.sampleRate = targetRate;

      AURenderCallbackStruct cb{};
      cb.inputProc = &auhalRenderProc;
      cb.inputProcRefCon = &bridge_;
      status = AudioUnitSetProperty(unit, kAudioUnitProperty_SetRenderCallback,
                                    kAudioUnitScope_Input, 0, &cb, sizeof(cb));
    }
    if (status == noErr) {
      status = AudioUnitInitialize(unit);
    }
    if (status == noErr) {
      status = AudioOutputUnitStart(unit);
    }
    if (status == noErr) {
      return unit;
    }

    AudioUnitUninitialize(unit);
    AudioComponentInstanceDispose(unit);
    return nullptr;
  };

  AudioUnit unit = nullptr;
  if (defId != kAudioObjectUnknown) {
    unit = trySubType(kAudioUnitSubType_HALOutput, defId);
  }
  if (!unit) {
    unit = trySubType(kAudioUnitSubType_DefaultOutput, kAudioObjectUnknown);
  }
  if (!unit) {
    return false;
  }

  audioUnit_ = unit;
  activeDeviceId_ = static_cast<uint32_t>(defId);
  if (defId != kAudioObjectUnknown) {
    registerDeviceListeners(static_cast<uint32_t>(defId));
  }
  return true;
}

void AuhalOutput::closeHardwareUnit() noexcept {
  unregisterDeviceListeners();
  if (audioUnit_ != nullptr) {
    AudioUnit unit = static_cast<AudioUnit>(audioUnit_);
    AudioOutputUnitStop(unit);
    AudioUnitUninitialize(unit);
    AudioComponentInstanceDispose(unit);
    audioUnit_ = nullptr;
  }
  activeDeviceId_ = kAudioObjectUnknown;
}

void AuhalOutput::registerSystemListeners() noexcept {
  if (systemListenerRegistered_) {
    return;
  }
  AudioObjectPropertyAddress defAddr{
      kAudioHardwarePropertyDefaultOutputDevice,
      kAudioObjectPropertyScopeGlobal,
      kAudioObjectPropertyElementMain,
  };
  if (AudioObjectAddPropertyListener(kAudioObjectSystemObject, &defAddr, &propertyListenerProc,
                                     this) == noErr) {
    systemListenerRegistered_ = true;
  }
}

void AuhalOutput::unregisterSystemListeners() noexcept {
  if (!systemListenerRegistered_) {
    return;
  }
  AudioObjectPropertyAddress defAddr{
      kAudioHardwarePropertyDefaultOutputDevice,
      kAudioObjectPropertyScopeGlobal,
      kAudioObjectPropertyElementMain,
  };
  AudioObjectRemovePropertyListener(kAudioObjectSystemObject, &defAddr, &propertyListenerProc,
                                    this);
  systemListenerRegistered_ = false;
}

void AuhalOutput::registerDeviceListeners(uint32_t deviceId) noexcept {
  if (deviceListenerRegistered_ || deviceId == kAudioObjectUnknown) {
    return;
  }
  const AudioDeviceID dev = static_cast<AudioDeviceID>(deviceId);
  AudioObjectPropertyAddress rateAddr{
      kAudioDevicePropertyNominalSampleRate,
      kAudioObjectPropertyScopeOutput,
      kAudioObjectPropertyElementMain,
  };
  AudioObjectPropertyAddress aliveAddr{
      kAudioDevicePropertyDeviceIsAlive,
      kAudioObjectPropertyScopeGlobal,
      kAudioObjectPropertyElementMain,
  };
  AudioObjectAddPropertyListener(dev, &rateAddr, &propertyListenerProc, this);
  AudioObjectAddPropertyListener(dev, &aliveAddr, &propertyListenerProc, this);
  deviceListenerRegistered_ = true;
}

void AuhalOutput::unregisterDeviceListeners() noexcept {
  if (!deviceListenerRegistered_ || activeDeviceId_ == kAudioObjectUnknown) {
    deviceListenerRegistered_ = false;
    return;
  }
  const AudioDeviceID dev = static_cast<AudioDeviceID>(activeDeviceId_);
  AudioObjectPropertyAddress rateAddr{
      kAudioDevicePropertyNominalSampleRate,
      kAudioObjectPropertyScopeOutput,
      kAudioObjectPropertyElementMain,
  };
  AudioObjectPropertyAddress aliveAddr{
      kAudioDevicePropertyDeviceIsAlive,
      kAudioObjectPropertyScopeGlobal,
      kAudioObjectPropertyElementMain,
  };
  AudioObjectRemovePropertyListener(dev, &rateAddr, &propertyListenerProc, this);
  AudioObjectRemovePropertyListener(dev, &aliveAddr, &propertyListenerProc, this);
  deviceListenerRegistered_ = false;
}

void AuhalOutput::startFallbackClock() noexcept {
  fallbackScratch_.assign(static_cast<size_t>(periodFrames_) * 2u, 0.0f);
  stopRequested_.store(false, std::memory_order_release);
  fallbackActive_.store(true, std::memory_order_release);
  fallbackThread_ = std::thread(&AuhalOutput::fallbackThreadLoop, this);
}

void AuhalOutput::stopFallbackClock() noexcept {
  if (fallbackThread_.joinable()) {
    stopRequested_.store(true, std::memory_order_release);
    fallbackThread_.join();
  }
  fallbackActive_.store(false, std::memory_order_release);
}

bool AuhalOutput::start(uint32_t requestedSampleRate,
                        uint32_t requestedPeriodFrames,
                        bool forceFallbackClock,
                        RenderCallbackFn callback,
                        void* userData,
                        DeviceChangeFn onDeviceChange,
                        void* deviceChangeUserData) noexcept {
  if (started_.load(std::memory_order_acquire) || !callback) {
    return false;
  }

  callback_ = callback;
  userData_ = userData;
  deviceChangeFn_ = onDeviceChange;
  deviceChangeUserData_ = deviceChangeUserData;
  forceFallbackClock_ = forceFallbackClock;
  requestedSampleRate_ = requestedSampleRate;
  periodFrames_ = clampPeriodFrames(requestedPeriodFrames == 0u ? 256u : requestedPeriodFrames);

  uint32_t rate = 48000u;
  if (requestedSampleRate >= 44100u && requestedSampleRate <= 192000u) {
    rate = requestedSampleRate;
  } else {
    rate = queryDeviceNominalRate(queryDefaultOutputDeviceId(), 48000u);
  }
  sampleRate_.store(rate, std::memory_order_release);
  reconfigPending_.store(false, std::memory_order_release);
  simulatedSampleRate_.store(0u, std::memory_order_release);

  started_.store(true, std::memory_order_release);
  if (!forceFallbackClock_) {
    registerSystemListeners();
    if (openHardwareUnit(rate)) {
      fallbackActive_.store(false, std::memory_order_release);
      return true;
    }
  }

  startFallbackClock();
  return true;
}

void AuhalOutput::stop() noexcept {
  if (!started_.exchange(false, std::memory_order_acq_rel)) {
    return;
  }

  unregisterSystemListeners();
  closeHardwareUnit();
  stopFallbackClock();
  deviceChangeFn_ = nullptr;
  deviceChangeUserData_ = nullptr;
}

bool AuhalOutput::pollReconfigure() noexcept {
  if (!started_.load(std::memory_order_acquire)) {
    return false;
  }
  if (!reconfigPending_.exchange(false, std::memory_order_acq_rel)) {
    return false;
  }

  closeHardwareUnit();
  stopFallbackClock();

  const uint32_t simRate = simulatedSampleRate_.exchange(0u, std::memory_order_acq_rel);
  uint32_t newRate = sampleRate_.load(std::memory_order_acquire);
  if (simRate >= 44100u && simRate <= 192000u) {
    newRate = simRate;
  } else if (requestedSampleRate_ >= 44100u && requestedSampleRate_ <= 192000u) {
    newRate = requestedSampleRate_;
  } else {
    newRate = queryDeviceNominalRate(queryDefaultOutputDeviceId(), 48000u);
  }
  sampleRate_.store(newRate, std::memory_order_release);

  if (!forceFallbackClock_ && openHardwareUnit(newRate)) {
    fallbackActive_.store(false, std::memory_order_release);
  } else {
    startFallbackClock();
  }
  reconfigureCount_.fetch_add(1u, std::memory_order_release);
  return true;
}

void AuhalOutput::simulateHotSwitch(uint32_t newSampleRate) noexcept {
  if (!started_.load(std::memory_order_acquire)) {
    return;
  }
  simulatedSampleRate_.store(newSampleRate, std::memory_order_release);
  notifyPropertyChanged();
}

void AuhalOutput::fallbackThreadLoop() noexcept {
  const uint32_t rate = sampleRate_.load(std::memory_order_acquire);
  const uint64_t periodNs =
      (static_cast<uint64_t>(periodFrames_) * 1000000000ull) / (rate > 0u ? rate : 48000u);
  const auto periodDuration = std::chrono::nanoseconds(periodNs > 0u ? periodNs : 1000000ull);
  auto nextTick = std::chrono::steady_clock::now();

  while (!stopRequested_.load(std::memory_order_acquire)) {
    callback_(userData_, fallbackScratch_.data(), periodFrames_,
              sampleRate_.load(std::memory_order_relaxed));
    nextTick += periodDuration;
    const auto now = std::chrono::steady_clock::now();
    if (nextTick > now) {
      std::this_thread::sleep_for(nextTick - now);
    } else {
      nextTick = now;
    }
  }
}

bool AuhalOutput::enumerateOutputDevice(uint32_t index, DxcaDeviceInfo* outInfo) noexcept {
  if (!outInfo) {
    return false;
  }
  const AudioDeviceID defId = queryDefaultOutputDeviceId();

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
      if (defId != kAudioObjectUnknown &&
          countDeviceChannels(defId, kAudioObjectPropertyScopeOutput) > 0u) {
        ordered.push_back(defId);
      }
      for (AudioDeviceID dev : all) {
        if (dev == defId) {
          continue;
        }
        if (countDeviceChannels(dev, kAudioObjectPropertyScopeOutput) > 0u) {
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
    outInfo->isCapture = 0u;
    outInfo->nominalSampleRate = 48000u;
    outInfo->channelCount = 2u;
    std::snprintf(outInfo->nameUtf8, sizeof(outInfo->nameUtf8), "dxca CoreAudio");
    return true;
  }

  if (index >= ordered.size()) {
    return false;
  }

  const AudioDeviceID chosen = ordered[index];
  *outInfo = DxcaDeviceInfo{};
  outInfo->deviceIndex = index;
  outInfo->isDefault = (chosen == defId) ? 1u : 0u;
  outInfo->isCapture = 0u;
  outInfo->nominalSampleRate = queryDeviceNominalRate(chosen, 48000u);
  const uint32_t ch = countDeviceChannels(chosen, kAudioObjectPropertyScopeOutput);
  outInfo->channelCount = ch > 0u ? ch : 2u;
  copyDeviceNameUtf8(chosen, outInfo->nameUtf8, sizeof(outInfo->nameUtf8));
  return true;
}

}  // namespace dxca::coreaudio
