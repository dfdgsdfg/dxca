// @formal-binding: F-BACK-1.2, F-BACK-2.2 | lean: DxcaCore.VoiceAndSwitch, DxcaCore.SpatialAndCoreAudio | tla: AudioHotSwitch.tla
#include "coreaudio/auhal_output.hpp"
#include "generated/spatial_ca.generated.hpp"
#include "generated/wire_validate.generated.hpp"
#include "protocol/com_lifecycle.hpp"

#include <AudioToolbox/AudioToolbox.h>
#include <CoreAudio/CoreAudio.h>
#include <CoreFoundation/CoreFoundation.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <shared_mutex>
#include <thread>
#include <unordered_set>
#include <vector>

namespace dxca::coreaudio {

namespace {

// Live-instance barrier synchronizing async CoreAudio HAL property listeners against stop()/~AuhalOutput().
std::shared_mutex& auhalLiveMutex() {
  static std::shared_mutex mu;
  return mu;
}

std::unordered_set<AuhalOutput*>& auhalLiveSet() {
  static std::unordered_set<AuhalOutput*> set;
  return set;
}

struct HotSwitchTableRow {
  const char* fromState;
  const char* event;
  const char* nextState;
  bool reqIdleCb;
  bool updatesRate;
};

constexpr bool hotSwitchBarrierCheck(const char* fromState, const char* event, bool inCallback,
                                     bool& outUpdatesRate) noexcept {
  constexpr HotSwitchTableRow kRows[] = {
#define DXCA_HOT_SWITCH_TRANSITION(FromSt, Evt, NextSt, ReqIdle, UpdRate) \
  {FromSt, Evt, NextSt, ReqIdle, UpdRate},
#define DXCA_HOT_SWITCH_GUARD(ReqBarrier)
#include "generated/hot_switch_table.generated.inc"
#undef DXCA_HOT_SWITCH_GUARD
#undef DXCA_HOT_SWITCH_TRANSITION
  };
  constexpr bool kRequireBarrier =
#define DXCA_HOT_SWITCH_TRANSITION(FromSt, Evt, NextSt, ReqIdle, UpdRate)
#define DXCA_HOT_SWITCH_GUARD(ReqBarrier) (ReqBarrier)
#include "generated/hot_switch_table.generated.inc"
#undef DXCA_HOT_SWITCH_GUARD
#undef DXCA_HOT_SWITCH_TRANSITION
      ;
  for (const auto& r : kRows) {
    if (std::strcmp(r.fromState, fromState) == 0 && std::strcmp(r.event, event) == 0) {
      if ((r.reqIdleCb || kRequireBarrier) && inCallback) {
        return false;
      }
      outUpdatesRate = r.updatesRate;
      return true;
    }
  }
  return false;
}

bool containsIgnoreCase(const char* haystack, const char* needle) noexcept {
  if (!haystack || !needle || *needle == '\0') {
    return false;
  }
  const size_t nLen = std::strlen(needle);
  for (const char* p = haystack; *p != '\0'; ++p) {
    size_t i = 0u;
    while (i < nLen && p[i] != '\0' &&
           std::tolower(static_cast<unsigned char>(p[i])) ==
               std::tolower(static_cast<unsigned char>(needle[i]))) {
      ++i;
    }
    if (i == nLen) {
      return true;
    }
  }
  return false;
}

uint32_t clampPeriodFrames(uint32_t frames) noexcept {
  return dxca::generated::spatial_ca::negotiateAuhalPeriodFrames(frames, false, false);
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
    const Boolean ok =
        CFStringGetCString(cfName, outBuf, static_cast<CFIndex>(outCap), kCFStringEncodingUTF8);
    CFRelease(cfName);
    if (ok && outBuf[0] != '\0') {
      return;
    }
  }
  std::snprintf(outBuf, outCap, "CoreAudio Output %u", static_cast<unsigned>(deviceId));
}

OSStatus propertyListenerProc(AudioObjectID inObjectID, UInt32 inNumberAddresses,
                              const AudioObjectPropertyAddress* inAddresses, void* inClientData) {
  (void)inObjectID;
  (void)inNumberAddresses;
  (void)inAddresses;
  auto* self = static_cast<AuhalOutput*>(inClientData);
  if (self) {
    protocol::ScopedHierarchicalSharedLock liveLock(auhalLiveMutex(),
                                                    protocol::LockLevel::Lifecycle);
    if (auhalLiveSet().contains(self)) {
      self->notifyPropertyChanged();
    }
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
  // Hold deviceChangeMu_ across the lightweight doorbell notification so stop()
  // cannot return and tear down the owner AudioSession while fn(ud) is in flight.
  protocol::ScopedHierarchicalLock lock(deviceChangeMu_, protocol::LockLevel::Voice);
  if (deviceChangeFn_) {
    deviceChangeFn_(deviceChangeUserData_);
  }
}

bool AuhalOutput::openHardwareUnit(uint32_t targetRate) noexcept {
  const AudioDeviceID defId = queryDefaultOutputDeviceId();
  bool isHeadphone = false;
  bool isBluetooth = false;
  if (defId != kAudioObjectUnknown) {
    UInt32 transport = 0u;
    UInt32 tSize = sizeof(transport);
    AudioObjectPropertyAddress transAddr{
        kAudioDevicePropertyTransportType,
        kAudioObjectPropertyScopeGlobal,
        kAudioObjectPropertyElementMain,
    };
    if (AudioObjectGetPropertyData(defId, &transAddr, 0, nullptr, &tSize, &transport) != noErr) {
      transport = 0u;
    }

    UInt32 dataSource = 0u;
    UInt32 dsSize = sizeof(dataSource);
    AudioObjectPropertyAddress dsAddr{
        kAudioDevicePropertyDataSource,
        kAudioObjectPropertyScopeOutput,
        kAudioObjectPropertyElementMain,
    };
    if (AudioObjectGetPropertyData(defId, &dsAddr, 0, nullptr, &dsSize, &dataSource) != noErr) {
      dataSource = 0u;
    }

    char devName[128] = {};
    copyDeviceNameUtf8(defId, devName, sizeof(devName));
    classifyOutputDevice(transport, dataSource, devName, &isHeadphone, &isBluetooth);
  }
  isHeadphoneOutput_.store(isHeadphone, std::memory_order_release);
  isBluetoothOutput_.store(isBluetooth, std::memory_order_release);
  const uint32_t effFrames = dxca::generated::spatial_ca::negotiateAuhalPeriodFrames(
      periodFrames_, btPopGuardEnabled_, isBluetooth);
  effectivePeriodFrames_.store(effFrames, std::memory_order_release);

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

      UInt32 bufferFrames = effFrames;
      AudioUnitSetProperty(unit, kAudioDevicePropertyBufferFrameSize, kAudioUnitScope_Global, 0,
                           &bufferFrames, sizeof(bufferFrames));

      bridge_.fn = callback_;
      bridge_.userData = userData_;
      bridge_.sampleRate = targetRate;
      bridge_.activeCallbacks = &activeCallbacks_;

      AURenderCallbackStruct cb{};
      cb.inputProc = &dxcaAudioHalRenderCallback;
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
  AudioObjectPropertyAddress restartAddr{
      kAudioHardwarePropertyServiceRestarted,
      kAudioObjectPropertyScopeGlobal,
      kAudioObjectPropertyElementMain,
  };
  if (AudioObjectAddPropertyListener(kAudioObjectSystemObject, &defAddr, &propertyListenerProc,
                                     this) == noErr) {
    (void)AudioObjectAddPropertyListener(kAudioObjectSystemObject, &restartAddr,
                                         &propertyListenerProc, this);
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
  AudioObjectPropertyAddress restartAddr{
      kAudioHardwarePropertyServiceRestarted,
      kAudioObjectPropertyScopeGlobal,
      kAudioObjectPropertyElementMain,
  };
  AudioObjectRemovePropertyListener(kAudioObjectSystemObject, &defAddr, &propertyListenerProc,
                                    this);
  AudioObjectRemovePropertyListener(kAudioObjectSystemObject, &restartAddr, &propertyListenerProc,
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

bool AuhalOutput::start(uint32_t requestedSampleRate, uint32_t requestedPeriodFrames,
                        bool forceFallbackClock, RenderCallbackFn callback, void* userData,
                        DeviceChangeFn onDeviceChange, void* deviceChangeUserData,
                        bool btPopGuardEnabled) noexcept {
  if (started_.load(std::memory_order_acquire) || !callback) {
    return false;
  }

  callback_ = callback;
  userData_ = userData;
  {
    protocol::ScopedHierarchicalLock lock(deviceChangeMu_, protocol::LockLevel::Voice);
    deviceChangeFn_ = onDeviceChange;
    deviceChangeUserData_ = deviceChangeUserData;
  }
  forceFallbackClock_ = forceFallbackClock;
  btPopGuardEnabled_ = btPopGuardEnabled;
  requestedSampleRate_ = requestedSampleRate;
  periodFrames_ = clampPeriodFrames(requestedPeriodFrames == 0u ? 256u : requestedPeriodFrames);
  effectivePeriodFrames_.store(periodFrames_, std::memory_order_release);
  isHeadphoneOutput_.store(false, std::memory_order_release);
  isBluetoothOutput_.store(false, std::memory_order_release);

  const uint32_t nominalRate = queryDeviceNominalRate(queryDefaultOutputDeviceId(), 48000u);
  const uint32_t rate =
      dxca::generated::spatial_ca::negotiateAuhalRate(requestedSampleRate, nominalRate);
  sampleRate_.store(rate, std::memory_order_release);
  reconfigPending_.store(false, std::memory_order_release);
  simulatedSampleRate_.store(0u, std::memory_order_release);

  started_.store(true, std::memory_order_release);
  {
    protocol::ScopedHierarchicalLock liveLock(auhalLiveMutex(), protocol::LockLevel::Lifecycle);
    auhalLiveSet().insert(this);
  }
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
  // Drain any in-flight asynchronous CoreAudio HAL property listener before tearing down members.
  {
    protocol::ScopedHierarchicalLock liveLock(auhalLiveMutex(), protocol::LockLevel::Lifecycle);
    auhalLiveSet().erase(this);
  }
  stopFallbackClock();
  {
    protocol::ScopedHierarchicalLock lock(deviceChangeMu_, protocol::LockLevel::Voice);
    deviceChangeFn_ = nullptr;
    deviceChangeUserData_ = nullptr;
  }
}

bool AuhalOutput::pollReconfigure() noexcept {
  const bool isStarted = started_.load(std::memory_order_acquire);
  const bool wasPending =
      isStarted ? reconfigPending_.exchange(false, std::memory_order_acq_rel) : false;
  if (!dxca::generated::wire::canBeginHotSwitchBarrier(isStarted, wasPending)) {
    return false;
  }
  bool updatesRate = false;
  const bool cbActiveBefore = activeCallbacks_.load(std::memory_order_acquire) != 0u;
  if (!hotSwitchBarrierCheck("Running", "PauseForSwitch", cbActiveBefore, updatesRate)) {
    // Re-arm reconfigure so a later control tick retries cleanly.
    reconfigPending_.store(true, std::memory_order_release);
    return false;
  }

  closeHardwareUnit();
  stopFallbackClock();
  for (uint32_t spin = 0u; spin < 200u && activeCallbacks_.load(std::memory_order_acquire) != 0u;
       ++spin) {
    std::this_thread::sleep_for(std::chrono::microseconds(100));
  }

  const bool cbActiveAfter = activeCallbacks_.load(std::memory_order_acquire) != 0u;
  if (!hotSwitchBarrierCheck("Paused", "CompleteSwitchBarrier", cbActiveAfter, updatesRate) ||
      !updatesRate) {
    // Never leave output silently dead on barrier timeout: re-arm reconfigure.
    reconfigPending_.store(true, std::memory_order_release);
    return false;
  }

  const uint32_t simRate = simulatedSampleRate_.exchange(0u, std::memory_order_acq_rel);
  const uint32_t nomRate = queryDeviceNominalRate(queryDefaultOutputDeviceId(), 48000u);
  const uint32_t reqRate =
      (simRate >= 44100u && simRate <= 192000u) ? simRate : requestedSampleRate_;
  const uint32_t newRate = dxca::generated::spatial_ca::negotiateAuhalRate(reqRate, nomRate);
  sampleRate_.store(newRate, std::memory_order_release);

  if (!forceFallbackClock_ && openHardwareUnit(newRate)) {
    fallbackActive_.store(false, std::memory_order_release);
  } else {
    effectivePeriodFrames_.store(periodFrames_, std::memory_order_release);
    isHeadphoneOutput_.store(false, std::memory_order_release);
    isBluetoothOutput_.store(false, std::memory_order_release);
    startFallbackClock();
  }
  reconfigureCount_.fetch_add(1u, std::memory_order_release);
  return true;
}

void AuhalOutput::simulateHotSwitch(uint32_t newSampleRate) noexcept {
  if (!dxca::generated::wire::canRequestHotSwitch(started_.load(std::memory_order_acquire),
                                                  newSampleRate,
                                                  sampleRate_.load(std::memory_order_acquire))) {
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

void AuhalOutput::classifyOutputDevice(uint32_t transportType, uint32_t dataSource,
                                       const char* deviceNameUtf8, bool* outIsHeadphone,
                                       bool* outIsBluetooth) noexcept {
  constexpr uint32_t kTransportBluetooth = 0x626C7565u;     // 'blue'
  constexpr uint32_t kTransportBluetoothLe = 0x626C6561u;   // 'blea'
  constexpr uint32_t kSourceHeadphones = 0x6864706Eu;       // 'hdpn'
  constexpr uint32_t kSourceInternalSpeaker = 0x6973706Bu;  // 'ispk'

  const bool isBt =
      (transportType == kTransportBluetooth || transportType == kTransportBluetoothLe);
  const bool nameHp = containsIgnoreCase(deviceNameUtf8, "headphone") ||
                      containsIgnoreCase(deviceNameUtf8, "airpods") ||
                      containsIgnoreCase(deviceNameUtf8, "beats") ||
                      containsIgnoreCase(deviceNameUtf8, "headset") ||
                      containsIgnoreCase(deviceNameUtf8, "earbud") ||
                      containsIgnoreCase(deviceNameUtf8, "wh-1000") ||
                      containsIgnoreCase(deviceNameUtf8, "wf-1000");

  bool isHp = isBt || (dataSource == kSourceHeadphones) || nameHp;
  if (dataSource == kSourceInternalSpeaker && !isBt && !nameHp) {
    isHp = false;
  }
  if (outIsHeadphone) {
    *outIsHeadphone = isHp;
  }
  if (outIsBluetooth) {
    *outIsBluetooth = isBt;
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
