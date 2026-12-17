#include "dxca/coreaudio/auhal_output.hpp"

#include <AudioToolbox/AudioToolbox.h>
#include <CoreAudio/CoreAudio.h>
#include <CoreFoundation/CoreFoundation.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <thread>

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

uint32_t queryDefaultDeviceNominalRate(uint32_t fallbackRate) noexcept {
  AudioObjectPropertyAddress addr{
      kAudioHardwarePropertyDefaultOutputDevice,
      kAudioObjectPropertyScopeGlobal,
      kAudioObjectPropertyElementMain,
  };
  AudioDeviceID deviceId = kAudioObjectUnknown;
  UInt32 size = sizeof(deviceId);
  if (AudioObjectGetPropertyData(kAudioObjectSystemObject, &addr, 0, nullptr, &size, &deviceId) != noErr ||
      deviceId == kAudioObjectUnknown) {
    return fallbackRate;
  }

  AudioObjectPropertyAddress rateAddr{
      kAudioDevicePropertyNominalSampleRate,
      kAudioObjectPropertyScopeOutput,
      kAudioObjectPropertyElementMain,
  };
  Float64 nominalRate = 0.0;
  UInt32 rateSize = sizeof(nominalRate);
  if (AudioObjectGetPropertyData(deviceId, &rateAddr, 0, nullptr, &rateSize, &nominalRate) == noErr &&
      nominalRate >= 44100.0 && nominalRate <= 192000.0) {
    return static_cast<uint32_t>(nominalRate + 0.5);
  }
  return fallbackRate;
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

  struct CallbackBridge {
    RenderCallbackFn fn;
    void* userData;
    uint32_t sampleRate;
  };
  auto* bridge = static_cast<CallbackBridge*>(inRefCon);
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

struct CallbackBridgeStorage {
  RenderCallbackFn fn = nullptr;
  void* userData = nullptr;
  uint32_t sampleRate = 48000u;
};

// Keeps the POD callback pointer valid while the AudioUnit runs without allocating in the IOProc.
CallbackBridgeStorage& callbackBridgeForUnit(AudioUnit unit) {
  static CallbackBridgeStorage sBridge;
  (void)unit;
  return sBridge;
}

}  // namespace

AuhalOutput::~AuhalOutput() {
  stop();
}

bool AuhalOutput::start(uint32_t requestedSampleRate,
                        uint32_t requestedPeriodFrames,
                        bool forceFallbackClock,
                        RenderCallbackFn callback,
                        void* userData) noexcept {
  if (started_.load(std::memory_order_acquire) || !callback) {
    return false;
  }

  callback_ = callback;
  userData_ = userData;
  periodFrames_ = clampPeriodFrames(requestedPeriodFrames == 0u ? 256u : requestedPeriodFrames);

  if (requestedSampleRate >= 44100u && requestedSampleRate <= 192000u) {
    sampleRate_ = requestedSampleRate;
  } else {
    sampleRate_ = queryDefaultDeviceNominalRate(48000u);
  }

  if (!forceFallbackClock) {
    AudioComponentDescription desc{};
    desc.componentType = kAudioUnitType_Output;
    desc.componentSubType = kAudioUnitSubType_DefaultOutput;
    desc.componentManufacturer = kAudioUnitManufacturer_Apple;

    AudioComponent comp = AudioComponentFindNext(nullptr, &desc);
    AudioUnit unit = nullptr;
    if (comp != nullptr && AudioComponentInstanceNew(comp, &unit) == noErr && unit != nullptr) {
      AudioStreamBasicDescription asbd{};
      asbd.mSampleRate = static_cast<Float64>(sampleRate_);
      asbd.mFormatID = kAudioFormatLinearPCM;
      asbd.mFormatFlags = kAudioFormatFlagIsFloat | kAudioFormatFlagIsPacked;
      asbd.mBytesPerPacket = 8u;
      asbd.mFramesPerPacket = 1u;
      asbd.mBytesPerFrame = 8u;
      asbd.mChannelsPerFrame = 2u;
      asbd.mBitsPerChannel = 32u;

      OSStatus status = AudioUnitSetProperty(
          unit, kAudioUnitProperty_StreamFormat, kAudioUnitScope_Input, 0, &asbd, sizeof(asbd));
      if (status == noErr) {
        UInt32 maxFrames = 4096u;
        AudioUnitSetProperty(unit, kAudioUnitProperty_MaximumFramesPerSlice,
                             kAudioUnitScope_Global, 0, &maxFrames, sizeof(maxFrames));

        UInt32 bufferFrames = periodFrames_;
        AudioUnitSetProperty(unit, kAudioDevicePropertyBufferFrameSize, kAudioUnitScope_Global, 0,
                             &bufferFrames, sizeof(bufferFrames));

        auto& bridge = callbackBridgeForUnit(unit);
        bridge.fn = callback_;
        bridge.userData = userData_;
        bridge.sampleRate = sampleRate_;

        AURenderCallbackStruct cb{};
        cb.inputProc = &auhalRenderProc;
        cb.inputProcRefCon = &bridge;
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
        audioUnit_ = unit;
        fallbackActive_.store(false, std::memory_order_release);
        started_.store(true, std::memory_order_release);
        return true;
      }

      AudioUnitUninitialize(unit);
      AudioComponentInstanceDispose(unit);
    }
  }

  // Fallback silent software clock keeps cursor progress alive when no CoreAudio output is open.
  fallbackScratch_.assign(static_cast<size_t>(periodFrames_) * 2u, 0.0f);
  stopRequested_.store(false, std::memory_order_release);
  fallbackActive_.store(true, std::memory_order_release);
  started_.store(true, std::memory_order_release);
  fallbackThread_ = std::thread(&AuhalOutput::fallbackThreadLoop, this);
  return true;
}

void AuhalOutput::stop() noexcept {
  if (!started_.exchange(false, std::memory_order_acq_rel)) {
    return;
  }

  if (audioUnit_ != nullptr) {
    AudioUnit unit = static_cast<AudioUnit>(audioUnit_);
    AudioOutputUnitStop(unit);
    AudioUnitUninitialize(unit);
    AudioComponentInstanceDispose(unit);
    audioUnit_ = nullptr;
  }

  if (fallbackThread_.joinable()) {
    stopRequested_.store(true, std::memory_order_release);
    fallbackThread_.join();
  }
  fallbackActive_.store(false, std::memory_order_release);
}

void AuhalOutput::fallbackThreadLoop() noexcept {
  const uint64_t periodNs =
      (static_cast<uint64_t>(periodFrames_) * 1000000000ull) / sampleRate_;
  const auto periodDuration = std::chrono::nanoseconds(periodNs > 0u ? periodNs : 1000000ull);
  auto nextTick = std::chrono::steady_clock::now();

  while (!stopRequested_.load(std::memory_order_acquire)) {
    callback_(userData_, fallbackScratch_.data(), periodFrames_, sampleRate_);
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
  if (!outInfo || index > 0u) {
    return false;
  }
  *outInfo = DxcaDeviceInfo{};
  outInfo->deviceIndex = 0u;
  outInfo->isDefault = 1u;
  outInfo->isCapture = 0u;
  outInfo->nominalSampleRate = queryDefaultDeviceNominalRate(48000u);
  outInfo->channelCount = 2u;

  std::snprintf(outInfo->nameUtf8, sizeof(outInfo->nameUtf8), "dxca CoreAudio");
  return true;
}

}  // namespace dxca::coreaudio
