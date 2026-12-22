#pragma once

#include "dxca/audio_c.h"
#include "coreaudio/auhal_ioproc_rt.hpp"
#include "protocol/com_lifecycle.hpp"

#include <atomic>
#include <cstdint>
#include <mutex>
#include <thread>
#include <vector>

namespace dxca::coreaudio {

using DeviceChangeFn = void (*)(void* userData) noexcept;

class AuhalOutput {
public:
  AuhalOutput() = default;
  ~AuhalOutput();

  AuhalOutput(const AuhalOutput&) = delete;
  AuhalOutput& operator=(const AuhalOutput&) = delete;

  bool start(uint32_t requestedSampleRate, uint32_t requestedPeriodFrames, bool forceFallbackClock,
             RenderCallbackFn callback, void* userData, DeviceChangeFn onDeviceChange = nullptr,
             void* deviceChangeUserData = nullptr, bool btPopGuardEnabled = true) noexcept;
  void stop() noexcept;

  bool pollReconfigure() noexcept;
  bool hasPendingReconfigure() const noexcept {
    return reconfigPending_.load(std::memory_order_acquire);
  }
  void simulateHotSwitch(uint32_t newSampleRate) noexcept;

  uint32_t sampleRate() const noexcept { return sampleRate_.load(std::memory_order_acquire); }
  uint32_t periodFrames() const noexcept { return periodFrames_; }
  uint32_t effectivePeriodFrames() const noexcept {
    return effectivePeriodFrames_.load(std::memory_order_acquire);
  }
  bool isHeadphoneOutput() const noexcept {
    return isHeadphoneOutput_.load(std::memory_order_acquire);
  }
  bool isBluetoothOutput() const noexcept {
    return isBluetoothOutput_.load(std::memory_order_acquire);
  }
  bool usingFallbackClock() const noexcept {
    return fallbackActive_.load(std::memory_order_acquire);
  }
  uint64_t reconfigureCount() const noexcept {
    return reconfigureCount_.load(std::memory_order_acquire);
  }

  static void classifyOutputDevice(uint32_t transportType, uint32_t dataSource,
                                   const char* deviceNameUtf8, bool* outIsHeadphone,
                                   bool* outIsBluetooth) noexcept;
  static bool enumerateOutputDevice(uint32_t index, DxcaDeviceInfo* outInfo) noexcept;

  using CallbackBridge = AuhalCallbackBridge;

  void notifyPropertyChanged() noexcept;

private:
  bool openHardwareUnit(uint32_t targetRate) noexcept;
  void closeHardwareUnit() noexcept;
  void registerSystemListeners() noexcept;
  void unregisterSystemListeners() noexcept;
  void registerDeviceListeners(uint32_t deviceId) noexcept;
  void unregisterDeviceListeners() noexcept;
  void startFallbackClock() noexcept;
  void stopFallbackClock() noexcept;
  void fallbackThreadLoop() noexcept;

  RenderCallbackFn callback_ = nullptr;
  void* userData_ = nullptr;
  protocol::Mutex deviceChangeMu_{};
  DeviceChangeFn deviceChangeFn_ DXCA_GUARDED_BY(deviceChangeMu_) = nullptr;
  void* deviceChangeUserData_ DXCA_GUARDED_BY(deviceChangeMu_) = nullptr;

  uint32_t requestedSampleRate_ = 0u;
  std::atomic<uint32_t> sampleRate_{48000u};
  uint32_t periodFrames_ = 256u;
  std::atomic<uint32_t> effectivePeriodFrames_{256u};
  bool btPopGuardEnabled_ = true;
  bool forceFallbackClock_ = false;
  std::atomic<bool> isHeadphoneOutput_{false};
  std::atomic<bool> isBluetoothOutput_{false};

  void* audioUnit_ = nullptr;
  uint32_t activeDeviceId_ = 0u;
  bool systemListenerRegistered_ = false;
  bool deviceListenerRegistered_ = false;
  CallbackBridge bridge_{};

  std::atomic<bool> started_{false};
  std::atomic<bool> reconfigPending_{false};
  std::atomic<uint32_t> activeCallbacks_{0u};
  std::atomic<uint32_t> simulatedSampleRate_{0u};
  std::atomic<uint64_t> reconfigureCount_{0u};

  std::atomic<bool> stopRequested_{false};
  std::atomic<bool> fallbackActive_{false};
  std::thread fallbackThread_{};
  std::vector<float> fallbackScratch_{};
};

}  // namespace dxca::coreaudio
