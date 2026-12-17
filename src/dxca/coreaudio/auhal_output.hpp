#pragma once

#include "dxca/audio_c.h"

#include <atomic>
#include <cstdint>
#include <thread>
#include <vector>

namespace dxca::coreaudio {

using RenderCallbackFn = void (*)(void* userData,
                                  float* outStereo,
                                  uint32_t frameCount,
                                  uint32_t sampleRate) noexcept;

class AuhalOutput {
 public:
  AuhalOutput() = default;
  ~AuhalOutput();

  AuhalOutput(const AuhalOutput&) = delete;
  AuhalOutput& operator=(const AuhalOutput&) = delete;

  bool start(uint32_t requestedSampleRate,
             uint32_t requestedPeriodFrames,
             bool forceFallbackClock,
             RenderCallbackFn callback,
             void* userData) noexcept;
  void stop() noexcept;

  uint32_t sampleRate() const noexcept { return sampleRate_; }
  uint32_t periodFrames() const noexcept { return periodFrames_; }
  bool usingFallbackClock() const noexcept { return fallbackActive_.load(std::memory_order_acquire); }

  static bool enumerateOutputDevice(uint32_t index, DxcaDeviceInfo* outInfo) noexcept;

 private:
  void fallbackThreadLoop() noexcept;

  RenderCallbackFn callback_ = nullptr;
  void* userData_ = nullptr;
  uint32_t sampleRate_ = 48000u;
  uint32_t periodFrames_ = 256u;

  void* audioUnit_ = nullptr;
  std::atomic<bool> started_{false};
  std::atomic<bool> stopRequested_{false};
  std::atomic<bool> fallbackActive_{false};
  std::thread fallbackThread_{};
  std::vector<float> fallbackScratch_{};
};

}  // namespace dxca::coreaudio
