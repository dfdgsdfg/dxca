#pragma once

#include "dxca/audio_c.h"
#include "dxca/coreaudio/auhal_capture_ioproc_rt.hpp"

#include <array>
#include <atomic>
#include <cstdint>
#include <thread>

namespace dxca::coreaudio {

class AuhalCapture {
 public:
  AuhalCapture() = default;
  ~AuhalCapture();

  AuhalCapture(const AuhalCapture&) = delete;
  AuhalCapture& operator=(const AuhalCapture&) = delete;

  void attachRing(DxcaSharedCaptureRingHeader* hdr,
                  uint8_t* ringData,
                  uint32_t capBytes,
                  uint32_t captureMode,
                  bool forceSilenceClock = false) noexcept;

  void setVoiceProcessing(bool enabled) noexcept { voiceProcessingEnabled_ = enabled; }
  bool voiceProcessingEnabled() const noexcept { return voiceProcessingEnabled_; }
  bool usingVoiceProcessing() const noexcept { return usingVoiceProcessing_; }

  void configure(uint32_t sampleRate, uint32_t channels, uint32_t sampleFormat) noexcept;
  bool start() noexcept;
  void stop() noexcept;

  void pushSilenceFrames(uint32_t frames) noexcept;
  uint64_t overrunCount() const noexcept;
  bool active() const noexcept { return started_.load(std::memory_order_acquire); }

  static bool enumerateCaptureDevice(uint32_t index, DxcaDeviceInfo* outInfo) noexcept;

  int32_t handleInputCallback(void* unitVoid,
                              uint32_t* ioActionFlags,
                              const void* inTimeStamp,
                              uint32_t inBusNumber,
                              uint32_t inNumberFrames) noexcept;

 private:
  void syncRtBridge() noexcept;
  bool tryOpenInputUnit(uint32_t subType, uint32_t inDev) noexcept;
  bool openHardwareInput() noexcept;
  void closeHardwareInput() noexcept;
  void pushCapturedPcm(const uint8_t* bytes, uint32_t byteSize) noexcept;
  void encodeAndPushFloat(const float* inFloat, uint32_t frames, uint32_t srcCh) noexcept;
  void silenceThreadLoop() noexcept;

  DxcaSharedCaptureRingHeader* hdr_ = nullptr;
  uint8_t* ringData_ = nullptr;
  uint32_t capBytes_ = 0u;
  uint32_t captureMode_ = DXCA_CAPTURE_SILENCE;
  bool forceSilenceClock_ = false;
  bool voiceProcessingEnabled_ = false;
  bool usingVoiceProcessing_ = false;

  uint32_t sampleRate_ = 48000u;
  uint32_t channels_ = 1u;
  uint32_t sampleFormat_ = DXCA_FMT_MONO16;
  uint32_t hwChannels_ = 1u;

  std::atomic<void*> audioUnit_{nullptr};
  std::atomic<bool> started_{false};
  std::atomic<bool> stopRequested_{false};
  std::thread silenceThread_{};

  // Preallocated RT scratch buffers so CoreAudio input IOProc never allocates.
  std::array<float, 4096u * 2u> ioFloatScratch_{};
  std::array<uint8_t, 4096u * 8u> ioEncodedScratch_{};
  AuhalCaptureRtBridge rtBridge_{};
};

}  // namespace dxca::coreaudio
