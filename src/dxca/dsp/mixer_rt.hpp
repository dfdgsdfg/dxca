#pragma once

#include "dxca/shared_planes.h"

#include <array>
#include <atomic>
#include <cstdint>

namespace dxca::dsp {

inline constexpr uint32_t kMaxVoices = 256u;
inline constexpr uint32_t kMaxBuffers = 4096u;
inline constexpr uint32_t kMaxVoiceQueue = 128u;
inline constexpr uint32_t kRtCmdCapacity = 4096u;
inline constexpr uint32_t kTapRingCapacityFrames = 16384u;

struct RtBufferView {
  const float* interleavedSamples = nullptr;
  uint32_t frameCount = 0u;
  uint32_t channels = 0u;
  uint32_t sampleRate = 0u;
  uint32_t byteSize = 0u;
  uint32_t bytesPerFrame = 0u;
  uint32_t valid = 0u;
};

enum class RtOp : uint16_t {
  SetListener = 1u,
  BindBuffer = 2u,
  UnbindBuffer = 3u,
  VoiceCreate = 4u,
  VoiceDelete = 5u,
  VoiceSetParams = 6u,
  VoiceSetStaticBuffer = 7u,
  VoiceQueueBuffer = 8u,
  VoicePlay = 9u,
  VoiceStop = 10u,
  VoicePause = 11u,
  VoiceRewind = 12u,
};

struct RtCommand {
  RtOp op = RtOp::VoiceCreate;
  uint16_t reserved = 0u;
  uint32_t voiceId = 0u;
  uint32_t sequenceId = 0u;
  uint32_t argU32 = 0u;
  uint32_t argSeq = 0u;
  RtBufferView bufferView{};
  DxcaCmdListenerPayload listener{};
  DxcaCmdVoiceParamsPayload voiceParams{};
};

struct MixerRt {
  void reset() noexcept;

  bool tryPushCommand(const RtCommand& cmd) noexcept;

  void renderBlock(float* outStereo,
                   uint32_t frameCount,
                   uint32_t outputSampleRate,
                   DxcaSharedCursorSlot* cursorTable,
                   uint32_t cursorSlotCount) noexcept;

  uint64_t completedRenderEpoch() const noexcept;
  uint64_t underrunCount() const noexcept;
  void recordUnderrun() noexcept;

  void setTapEnabled(bool enabled) noexcept;
  bool tapEnabled() const noexcept;
  uint32_t drainTapStereo(float* outStereo, uint32_t maxFrames) noexcept;

 private:
  struct ListenerState {
    float pos[3] = {0.0f, 0.0f, 0.0f};
    float vel[3] = {0.0f, 0.0f, 0.0f};
    float at[3] = {0.0f, 0.0f, -1.0f};
    float up[3] = {0.0f, 1.0f, 0.0f};
    float gain = 1.0f;
  };

  struct QueueEntry {
    uint32_t bufferId = 0u;
    uint32_t queueSeq = 0u;
  };

  struct VoiceSlot {
    bool allocated = false;
    bool queueMode = false;
    uint32_t state = DXCA_VOICE_INITIAL;
    float gain = 1.0f;
    float pitch = 1.0f;
    float minGain = 0.0f;
    float maxGain = 1.0f;
    float refDist = 1.0f;
    float maxDist = 1.0e6f;
    float rolloff = 1.0f;
    float pos[3] = {0.0f, 0.0f, 0.0f};
    float vel[3] = {0.0f, 0.0f, 0.0f};
    uint32_t looping = 0u;
    uint32_t sourceRelative = 0u;
    uint32_t staticBufferId = 0u;
    double frameCursor = 0.0;
    uint32_t buffersProcessed = 0u;
    uint32_t lastLifecycleSeq = 0u;
    std::array<QueueEntry, kMaxVoiceQueue> queue{};
    uint32_t queueHead = 0u;
    uint32_t queueCount = 0u;
  };

  void applyCommand(const RtCommand& cmd) noexcept;
  void mixVoice(VoiceSlot& voice,
                uint32_t frameCount,
                uint32_t outputSampleRate,
                const float* listenerRight,
                float* outStereo) noexcept;
  void writeTapStereo(const float* stereo, uint32_t frameCount) noexcept;

  ListenerState listener_{};
  std::array<RtBufferView, kMaxBuffers> buffers_{};
  std::array<VoiceSlot, kMaxVoices> voices_{};

  alignas(64) std::atomic<uint32_t> cmdWriteIdx_{0u};
  alignas(64) std::atomic<uint32_t> cmdReadIdx_{0u};
  std::array<RtCommand, kRtCmdCapacity> cmdRing_{};

  alignas(64) std::atomic<uint64_t> completedRenderEpoch_{0u};
  std::atomic<uint64_t> underrunCount_{0u};

  alignas(64) std::atomic<bool> tapEnabled_{false};
  std::atomic<uint32_t> tapWriteFrame_{0u};
  std::atomic<uint32_t> tapReadFrame_{0u};
  std::array<float, kTapRingCapacityFrames * 2u> tapSamples_{};
};

}  // namespace dxca::dsp
