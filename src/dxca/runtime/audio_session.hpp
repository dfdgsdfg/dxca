#pragma once

#include "dxca/audio_c.h"
#include "coreaudio/auhal_capture.hpp"
#include "coreaudio/auhal_output.hpp"
#include "coreaudio/head_tracker.hpp"
#include "dsp/mixer_rt.hpp"
#include "dxca/live_status.h"
#include "protocol/com_lifecycle.hpp"
#include "runtime/hrir_loader.hpp"
#include "dxca/tracing.hpp"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <mutex>
#include <optional>
#include <queue>
#include <string>
#include <thread>
#include <vector>

namespace dxca::runtime {

class AudioSession {
public:
  static std::unique_ptr<AudioSession> create(const DxcaSessionCreateDesc& desc,
                                              void* controlRingPtr, void* pcmPoolPtr,
                                              void* cursorTablePtr, bool forceFallbackClock = false,
                                              void* captureRingPtr = nullptr);
  static std::unique_ptr<AudioSession> createSteppable(const DxcaSessionCreateDesc& desc,
                                                       void* controlRingPtr, void* pcmPoolPtr,
                                                       void* cursorTablePtr,
                                                       void* captureRingPtr = nullptr);
  ~AudioSession();

  AudioSession(const AudioSession&) = delete;
  AudioSession& operator=(const AudioSession&) = delete;

  void ringDoorbell(uint32_t wakeReason) noexcept;
  bool uploadBufferSync(uint32_t bufferId, uint32_t format, uint32_t sampleRate, const void* data,
                        uint32_t byteSize);
  void getMetrics(DxcaMetricsCounters* outCounters) const noexcept;

  uint64_t reclaimedSlabCount() const noexcept {
    return reclaimedSlabs_.load(std::memory_order_acquire);
  }
  uint32_t sampleRate() const noexcept { return auhal_.sampleRate(); }
  uint64_t reconfigureCount() const noexcept { return auhal_.reconfigureCount(); }
  void simulateHotSwitch(uint32_t newSampleRate) noexcept;

  // Deterministic steppable verification seam (for single-threaded PBT / temporal hunters).
  bool openTraceFile(const char* path);
  uint64_t traceDroppedCount() const noexcept { return rtTraceRing_.droppedCount(); }
  void stepControlOnce();
  bool tryEnterControlSleep(void (*beforeRecheck)(void*) = nullptr,
                            void* hookCtx = nullptr) noexcept;
  void wakeControlFromSleep() noexcept;
  void stepRenderBlock(float* outStereo, uint32_t frameCount, uint32_t sampleRate) noexcept;
  size_t pendingRetiredSlabCount() const noexcept { return retiredSlabs_.size(); }
  uint64_t completedRenderEpoch() const noexcept {
    return mixer_ ? mixer_->completedRenderEpoch() : 0u;
  }
  uint64_t droppedPacketCount() const noexcept;

  bool reloadHrirTableFromPath(const char* path);
  coreaudio::HeadTracker& headTracker() noexcept { return headTracker_; }
  const coreaudio::HeadTracker& headTracker() const noexcept { return headTracker_; }
  size_t pendingRetiredHrirCount() const noexcept {
    protocol::ScopedHierarchicalLock lock(hrirMu_, protocol::LockLevel::Xapo);
    return retiredHrirTables_.size();
  }
  uint64_t reclaimedHrirCount() const noexcept {
    return reclaimedHrirCount_.load(std::memory_order_acquire);
  }
  bool voiceProcessingConfigured() const noexcept { return capture_.voiceProcessingEnabled(); }
  const dsp::MixerRt* mixerForTest() const noexcept { return mixer_.get(); }
  void shutdown() noexcept;
  static void rtRenderTrampoline(void* userData, float* outStereo, uint32_t frameCount,
                                 uint32_t sampleRate) noexcept DXCA_RT_NONBLOCKING;

private:
  struct BufferSlab {
    std::vector<float> samples;
    uint32_t format = 0u;
    uint32_t channels = 0u;
    uint32_t frameCount = 0u;
    uint32_t sampleRate = 0u;
    uint32_t byteSize = 0u;
    uint32_t bytesPerFrame = 0u;
    uint64_t retireEpoch = 0u;
    uint64_t retireCmdSeq = 0u;
  };

  struct PendingSyncUpload {
    uint32_t bufferId = 0u;
    std::unique_ptr<BufferSlab> slab;
    std::optional<bool> result{};
  };

  AudioSession() = default;
  bool init(const DxcaSessionCreateDesc& desc, void* controlRingPtr, void* pcmPoolPtr,
            void* cursorTablePtr, bool forceFallbackClock, void* captureRingPtr, bool steppable);

  static void onOutputDeviceChanged(void* userData) noexcept;

  void controlThreadLoop();
  void drainControlRing();
  void processPendingSyncUploads();
  void handleControlPacket(const DxcaControlPacketHeader& pkt, const uint8_t* payload);
  void applyReconfigureFollowup();
  bool pushRtCommandWithWait(const dsp::RtCommand& cmd, uint64_t* outCmdSeq = nullptr);
  bool bindDecodedSlab(uint32_t bufferId, std::unique_ptr<BufferSlab> slab);
  bool retireBufferSlot(uint32_t bufferId);
  void updateDefaultKemarForSampleRate(uint32_t sampleRate);
  void reapRetiredSlabs() noexcept;
  void drainWavTap();
  void openWavTap(const char* path);
  void closeWavTap() noexcept;
  void drainTraceRing() noexcept;
  void writeTraceEventJson(uint32_t eventId, uint16_t category, uint8_t phase, uint64_t tsNs,
                           uint32_t tid, uint64_t arg0, uint32_t arg1) noexcept;
  void closeTraceFile() noexcept;
  void openLiveStatusFile() noexcept;
  void publishLiveStatus(bool force) noexcept;
  void closeLiveStatusFile() noexcept;

  static std::unique_ptr<BufferSlab> decodePcmToFloat(const void* srcBytes, uint32_t byteLength,
                                                      uint32_t format, uint32_t sampleRate);

  DxcaSessionCreateDesc desc_{};
  DxcaSharedControlRingHeader* ringHdr_ = nullptr;
  uint8_t* ringData_ = nullptr;
  uint32_t ringDataCap_ = 0u;
  const uint8_t* pcmPool_ = nullptr;
  uint32_t pcmPoolBytes_ = 0u;
  DxcaSharedCursorSlot* cursorTable_ = nullptr;
  uint32_t cursorSlotCount_ = 0u;

  struct RetiredHrirTable {
    std::unique_ptr<dsp::HrirTable> table;
    uint64_t retireEpoch = 0u;
  };

  std::unique_ptr<dsp::MixerRt> mixer_{};
  coreaudio::AuhalOutput auhal_{};
  coreaudio::AuhalCapture capture_{};
  coreaudio::HeadTracker headTracker_{};

  mutable dxca::protocol::Mutex hrirMu_{};
  std::unique_ptr<dsp::HrirTable> activeHrirTable_ DXCA_GUARDED_BY(hrirMu_){};
  std::unique_ptr<dsp::HrirTable> activeDefaultKemar_ DXCA_GUARDED_BY(hrirMu_){};
  uint32_t activeDefaultKemarSr_ DXCA_GUARDED_BY(hrirMu_) = 0u;
  std::vector<RetiredHrirTable> retiredHrirTables_ DXCA_GUARDED_BY(hrirMu_){};
  std::atomic<uint64_t> reclaimedHrirCount_{0u};

  std::array<std::unique_ptr<BufferSlab>, dsp::kMaxBuffers> activeSlabs_{};
  std::vector<std::unique_ptr<BufferSlab>> retiredSlabs_{};
  std::atomic<uint64_t> reclaimedSlabs_{0u};
  std::atomic<uint64_t> renderBlockNsMax_{0u};

  dxca::protocol::Mutex wakeMu_{};
  std::condition_variable wakeCv_{};
  dxca::protocol::Mutex syncUploadMu_{};
  std::condition_variable syncUploadCv_{};
  std::queue<std::shared_ptr<PendingSyncUpload>> syncUploads_ DXCA_GUARDED_BY(syncUploadMu_){};
  std::atomic<bool> syncUploadsPending_{false};

  dxca::protocol::Mutex shutdownMu_{};
  bool shutdownDone_ DXCA_GUARDED_BY(shutdownMu_) = false;
  bool reconfigFollowupPending_ = false;
  std::atomic<bool> stopRequested_{false};
  bool forceFallbackClock_ = false;
  bool steppable_ = false;
  dxca::protocol::Mutex initMu_{};
  std::condition_variable initCv_{};
  bool initDone_ DXCA_GUARDED_BY(initMu_) = false;
  bool initOk_ DXCA_GUARDED_BY(initMu_) = false;
  std::thread controlThread_{};

  std::FILE* wavTapFile_ = nullptr;
  uint64_t wavTapDataBytes_ = 0u;
  std::vector<float> tapFloatScratch_{};
  std::vector<int16_t> tapInt16Scratch_{};

  DxcaSharedCaptureRingHeader* capHdr_ = nullptr;
  uint8_t* capData_ = nullptr;
  uint32_t capDataBytes_ = 0u;
  bool loopbackActive_ = false;
  uint32_t loopbackFormat_ = DXCA_FMT_STEREO16;
  uint32_t loopbackChannels_ = 2u;
  uint32_t loopbackRate_ = 48000u;
  double loopbackResampPhase_ = 0.0;
  float loopbackPrevL_ = 0.0f;
  float loopbackPrevR_ = 0.0f;
  std::vector<float> loopbackResampScratch_{};
  std::vector<uint8_t> loopbackBytesScratch_{};

  dxca::tracing::RtTraceRing rtTraceRing_{};
  std::FILE* traceFile_ = nullptr;
  std::atomic<bool> traceEnabled_{false};
  bool traceFirstEvent_ = true;

  int liveStatusFd_ = -1;
  DxcaLiveStatusSnapshot* liveStatusMap_ = nullptr;
  std::string liveStatusPath_{};
  std::chrono::steady_clock::time_point lastStatusPublish_{};
};

}  // namespace dxca::runtime
