#pragma once

#include "dsp/hrtf_hrir.hpp"
#include "dxca/id_space.h"
#include "dxca/shared_planes.h"

#include <array>
#include <atomic>
#include <cstdint>

namespace dxca::dsp {

inline constexpr uint32_t kMaxVoices = DXCA_ID_MAX_VOICES;
inline constexpr uint32_t kMaxBuffers = DXCA_ID_MAX_BUFFERS;
inline constexpr uint32_t kMaxVoiceQueue = DXCA_ID_MAX_VOICE_QUEUE;
inline constexpr uint32_t kRtCmdCapacity = 4096u;
inline constexpr uint32_t kTapRingCapacityFrames = 16384u;

inline constexpr uint32_t kMaxEfxEffects = DXCA_ID_MAX_EFX_EFFECTS;
inline constexpr uint32_t kMaxEfxFilters = DXCA_ID_MAX_EFX_FILTERS;
inline constexpr uint32_t kMaxAuxSlots = DXCA_ID_MAX_AUX_SLOTS;
inline constexpr uint32_t kMaxVoiceAuxSends = 4u;
inline constexpr uint32_t kMixChunkFrames = 256u;

inline constexpr uint32_t kSincPhases = 64u;
inline constexpr uint32_t kSincTaps = 8u;

inline constexpr uint32_t kFadeOutSamples = 32u;

struct RtBufferView {
  const float* interleavedSamples = nullptr;
  uint32_t frameCount = 0u;
  uint32_t channels = 0u;
  uint32_t sampleRate = 0u;
  uint32_t byteSize = 0u;
  uint32_t bytesPerFrame = 0u;
  uint32_t valid = 0u;
};

// Pure RT-safe PCM layout query and decode-to-float conversion with ITU-R downmix.
bool computeDecodedLayout(uint32_t format, uint32_t byteLength, uint32_t* outChannels,
                          uint32_t* outFrames,
                          uint32_t* outBytesPerFrame) noexcept DXCA_RT_NONBLOCKING;

bool decodePcmToFloat(const void* srcBytes, uint32_t byteLength, uint32_t format, float* outFloat,
                      uint32_t outFloatCap) noexcept DXCA_RT_NONBLOCKING;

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
  SetGlobalModel = 13u,
  VoiceSeek = 14u,
  SetEfxEffect = 15u,
  SetEfxFilter = 16u,
  SetEfxSlot = 17u,
  VoiceSetEfx = 18u,
  BatchBegin = 19u,
  BatchEnd = 20u,
};

struct RtCommand {
  RtOp op = RtOp::VoiceCreate;
  uint16_t reserved = 0u;
  uint32_t voiceId = 0u;
  uint32_t sequenceId = 0u;
  uint32_t argU32 = 0u;
  uint32_t argSeq = 0u;
  uint32_t loopStartFrame = 0u;
  uint32_t loopLengthFrames = 0u;
  uint32_t entryFlags = 0u;
  uint64_t argU64 = 0u;
  uint64_t cmdSeq = 0u;
  RtBufferView bufferView{};
  DxcaCmdListenerPayload listener{};
  DxcaCmdVoiceParamsPayload voiceParams{};
  DxcaCmdGlobalModelPayload globalModel{};
  DxcaCmdEfxEffectPayload efxEffect{};
  DxcaCmdEfxFilterPayload efxFilter{};
  DxcaCmdEfxSlotPayload efxSlot{};
  DxcaCmdVoiceEfxPayload voiceEfx{};
};

struct BiquadFilter {
  bool active = false;
  float b0 = 1.0f;
  float b1 = 0.0f;
  float b2 = 0.0f;
  float a1 = 0.0f;
  float a2 = 0.0f;
  float z1L = 0.0f;
  float z2L = 0.0f;
  float z1R = 0.0f;
  float z2R = 0.0f;

  void resetState() noexcept DXCA_RT_NONBLOCKING;
  void configure(uint32_t filterType, float gain, float gainHf, float gainLf,
                 float sampleRate) noexcept DXCA_RT_NONBLOCKING;
};

struct FdnReverbState {
  static constexpr uint32_t kPreDelayLen = 2048u;
  static constexpr uint32_t kAp1Len = 142u;
  static constexpr uint32_t kAp2Len = 211u;
  static constexpr uint32_t kAp3Len = 161u;
  static constexpr uint32_t kAp4Len = 233u;
  static constexpr std::array<uint32_t, 4> kDelayLens = {1499u, 1783u, 2111u, 2477u};

  std::array<float, kPreDelayLen> preDelayL{};
  std::array<float, kPreDelayLen> preDelayR{};
  std::array<float, kAp1Len> ap1L{};
  std::array<float, kAp2Len> ap2L{};
  std::array<float, kAp3Len> ap3R{};
  std::array<float, kAp4Len> ap4R{};
  std::array<float, 1499u> line0{};
  std::array<float, 1783u> line1{};
  std::array<float, 2111u> line2{};
  std::array<float, 2477u> line3{};
  std::array<float, 4u> dampState{};
  float hfLpL = 0.0f;
  float hfLpR = 0.0f;

  uint32_t preDelayIdx = 0u;
  uint32_t ap1Idx = 0u;
  uint32_t ap2Idx = 0u;
  uint32_t ap3Idx = 0u;
  uint32_t ap4Idx = 0u;
  std::array<uint32_t, 4u> lineIdx{};

  void reset() noexcept DXCA_RT_NONBLOCKING;
  void processBlock(const float* inStereo, float* outStereo, uint32_t frameCount,
                    uint32_t sampleRate, const DxcaCmdEfxEffectPayload& effect,
                    float slotGain) noexcept DXCA_RT_NONBLOCKING;
};

struct AuxEffectState {
  static constexpr uint32_t kDelayLen = 131072u;

  std::array<float, kDelayLen> delayL{};
  std::array<float, kDelayLen> delayR{};
  uint32_t writeIdx = 0u;
  float lfoPhase = 0.0f;
  float lpStateL = 0.0f;
  float lpStateR = 0.0f;
  float bpL1 = 0.0f;
  float bpL2 = 0.0f;
  float bpR1 = 0.0f;
  float bpR2 = 0.0f;
  float env = 0.0f;
  float pitchPhase = 0.0f;
  std::array<float, 4u> apStateL{};
  std::array<float, 4u> apStateR{};
  BiquadFilter eqLow{};
  BiquadFilter eqMid1{};
  BiquadFilter eqMid2{};
  BiquadFilter eqHigh{};

  void reset() noexcept DXCA_RT_NONBLOCKING;
  void processBlock(const float* inStereo, float* outStereo, uint32_t frameCount,
                    uint32_t sampleRate, const DxcaCmdEfxEffectPayload& effect,
                    float slotGain) noexcept DXCA_RT_NONBLOCKING;
};

class MixerRt {
public:
  void reset() noexcept DXCA_RT_NONBLOCKING;

  bool tryPushCommand(const RtCommand& cmd,
                      uint64_t* outCmdSeq = nullptr) noexcept DXCA_RT_NONBLOCKING;

  void renderBlock(float* outStereo, uint32_t frameCount, uint32_t outputSampleRate,
                   DxcaSharedCursorSlot* cursorTable,
                   uint32_t cursorSlotCount) noexcept DXCA_RT_NONBLOCKING;

  uint64_t completedRenderEpoch() const noexcept DXCA_RT_NONBLOCKING;
  uint64_t completedCmdSeq() const noexcept DXCA_RT_NONBLOCKING;
  uint64_t underrunCount() const noexcept DXCA_RT_NONBLOCKING;
  uint32_t activeVoiceCount() const noexcept DXCA_RT_NONBLOCKING {
    return activeVoiceCount_.load(std::memory_order_relaxed);
  }
  void recordUnderrun() noexcept DXCA_RT_NONBLOCKING;

  void setTapEnabled(bool enabled) noexcept DXCA_RT_NONBLOCKING;
  bool tapEnabled() const noexcept DXCA_RT_NONBLOCKING;
  uint32_t drainTapStereo(float* outStereo, uint32_t maxFrames) noexcept DXCA_RT_NONBLOCKING;

  void setHrtfMode(uint32_t mode) noexcept DXCA_RT_NONBLOCKING {
    hrtfMode_.store(mode, std::memory_order_release);
  }
  uint32_t hrtfMode() const noexcept DXCA_RT_NONBLOCKING {
    return hrtfMode_.load(std::memory_order_acquire);
  }

  void setHrtfProfile(uint32_t profile) noexcept DXCA_RT_NONBLOCKING {
    hrtfProfile_.store(profile, std::memory_order_release);
  }
  uint32_t hrtfProfile() const noexcept DXCA_RT_NONBLOCKING {
    return hrtfProfile_.load(std::memory_order_acquire);
  }

  void setCustomHrirTable(const HrirTable* table) noexcept DXCA_RT_NONBLOCKING {
    customHrirTable_.store(table, std::memory_order_release);
  }

  void setDefaultKemarTable(const HrirTable* table) noexcept DXCA_RT_NONBLOCKING {
    defaultKemarOverride_.store(table, std::memory_order_release);
  }

  void setHeadTrackQuaternion(float w, float x, float y, float z) noexcept DXCA_RT_NONBLOCKING;

  void setFocusGain(float gain) noexcept DXCA_RT_NONBLOCKING;
  float focusGain() const noexcept DXCA_RT_NONBLOCKING {
    return focusTargetGain_.load(std::memory_order_acquire);
  }

  void triggerDeclickFadeIn(uint32_t frames) noexcept DXCA_RT_NONBLOCKING {
    if (frames > 0u) {
      declickPendingFrames_.store(frames, std::memory_order_release);
    }
  }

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
    uint32_t loopStartFrame = 0u;
    uint32_t loopLengthFrames = 0u;
    uint32_t entryFlags = 0u;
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
    float direction[3] = {0.0f, 0.0f, 0.0f};
    float coneInnerCos = -1.0f;
    float coneOuterCos = -1.0f;
    float coneOuterGain = 0.0f;
    float coneOuterGainHf = 1.0f;
    float airAbsorptionFactor = 0.0f;
    float roomRolloffFactor = 0.0f;
    float airLpL = 0.0f;
    float airLpR = 0.0f;
    uint32_t looping = 0u;
    uint32_t sourceRelative = 0u;
    float pan = 0.0f;
    bool seekPending = false;
    uint32_t staticBufferId = 0u;
    double frameCursor = 0.0;
    uint32_t buffersProcessed = 0u;
    uint32_t lastLifecycleSeq = 0u;
    uint32_t directFilterId = 0u;
    std::array<uint32_t, kMaxVoiceAuxSends> auxSlotIds{};
    std::array<uint32_t, kMaxVoiceAuxSends> auxFilterIds{};
    uint32_t inlineFilterFlags = 0u;
    float directInlineGain = 1.0f;
    float directInlineGainHf = 1.0f;
    std::array<float, kMaxVoiceAuxSends> auxInlineGain = {1.0f, 1.0f, 1.0f, 1.0f};
    std::array<float, kMaxVoiceAuxSends> auxInlineGainHf = {1.0f, 1.0f, 1.0f, 1.0f};
    BiquadFilter directBiquad{};
    std::array<BiquadFilter, kMaxVoiceAuxSends> auxBiquads{};
    float lastSampleL = 0.0f;
    float lastSampleR = 0.0f;
    float hrtfShadowL = 0.0f;
    float hrtfShadowR = 0.0f;
    std::array<float, kHrirTaps * 2u> hrirHist{};
    uint32_t hrirHistIdx = 0u;
    uint32_t fadeRemaining = 0u;
    std::array<QueueEntry, kMaxVoiceQueue> queue{};
    uint32_t queueHead = 0u;
    uint32_t queueCount = 0u;
    uint32_t queueLoopIdx = 0u;
  };

  struct FilterParams {
    uint32_t type = DXCA_EFX_FILTER_NULL;
    float gain = 1.0f;
    float gainHf = 1.0f;
    float gainLf = 1.0f;
  };

  struct AuxSlotState {
    uint32_t effectId = 0u;
    float gain = 1.0f;
    uint32_t auxSendAuto = 1u;
  };

  void buildSincLut() noexcept DXCA_RT_NONBLOCKING;
  void updateVoiceFilterConfigs(VoiceSlot& voice, uint32_t sampleRate) noexcept DXCA_RT_NONBLOCKING;
  void refreshAllVoiceFilterConfigs(uint32_t sampleRate) noexcept DXCA_RT_NONBLOCKING;
  void applyCommand(const RtCommand& cmd, uint32_t sampleRate) noexcept DXCA_RT_NONBLOCKING;
  float computeDistanceGain(const VoiceSlot& voice, float dist) const noexcept DXCA_RT_NONBLOCKING;
  float computeDopplerPitch(const VoiceSlot& voice) const noexcept DXCA_RT_NONBLOCKING;
  void sampleVoice(const RtBufferView* buf, double cursor, bool wrapLoop, float* outL,
                   float* outR) const noexcept DXCA_RT_NONBLOCKING;
  void mixVoiceChunk(VoiceSlot& voice, uint32_t chunkFrames, uint32_t outputSampleRate,
                     const float* listenerForward, const float* listenerUp,
                     const float* listenerRight, float* dryStereo,
                     std::array<float*, kMaxAuxSlots>& auxPtrs,
                     const std::array<bool, kMaxAuxSlots>& auxActive) noexcept DXCA_RT_NONBLOCKING;
  void writeTapStereo(const float* stereo, uint32_t frameCount) noexcept DXCA_RT_NONBLOCKING;

  ListenerState listener_{};
  uint32_t distanceModel_ = DXCA_DIST_INVERSE_CLAMPED;
  float dopplerFactor_ = 1.0f;
  float dopplerVelocity_ = 1.0f;
  float speedOfSound_ = 343.3f;
  uint32_t resamplerMode_ = DXCA_RESAMPLER_LINEAR;
  uint32_t eaxEnabled_ = 1u;
  std::atomic<uint32_t> hrtfMode_{0u};
  std::atomic<uint32_t> hrtfProfile_{DXCA_HRTF_PROFILE_FAST};
  std::atomic<const HrirTable*> customHrirTable_{nullptr};
  std::atomic<const HrirTable*> defaultKemarOverride_{nullptr};
  HrirTable defaultKemarTable_{};
  std::atomic<uint32_t> headQuatSeq_{0u};
  std::atomic<float> headQuatW_{1.0f};
  std::atomic<float> headQuatX_{0.0f};
  std::atomic<float> headQuatY_{0.0f};
  std::atomic<float> headQuatZ_{0.0f};
  uint32_t lastSampleRate_ = 48000u;

  float dcEstL_ = 0.0f;
  float dcEstR_ = 0.0f;
  float focusCurrentGain_ = 1.0f;
  uint32_t declickFramesTotal_ = 0u;
  uint32_t declickFramesRemaining_ = 0u;
  std::atomic<float> focusTargetGain_{1.0f};
  std::atomic<uint32_t> declickPendingFrames_{0u};

  std::array<std::array<float, kSincTaps>, kSincPhases> sincLut_{};
  bool sincLutReady_ = false;

  std::array<RtBufferView, kMaxBuffers> buffers_{};
  std::array<VoiceSlot, kMaxVoices> voices_{};
  std::array<DxcaCmdEfxEffectPayload, kMaxEfxEffects> effects_{};
  std::array<FilterParams, kMaxEfxFilters> filters_{};
  std::array<AuxSlotState, kMaxAuxSlots> auxSlots_{};
  std::array<FdnReverbState, kMaxAuxSlots> reverbStates_{};
  std::array<AuxEffectState, kMaxAuxSlots> auxEffectStates_{};
  std::array<std::array<float, kMixChunkFrames * 2u>, kMaxAuxSlots> auxStorage_{};

  alignas(64) std::atomic<uint32_t> cmdWriteIdx_{0u};
  alignas(64) std::atomic<uint32_t> cmdReadIdx_{0u};
  uint64_t nextCmdSeq_ = 1u;
  uint64_t appliedCmdSeq_ = 0u;
  std::array<RtCommand, kRtCmdCapacity> cmdRing_{};

  alignas(64) std::atomic<uint64_t> completedRenderEpoch_{0u};
  std::atomic<uint64_t> completedCmdSeq_{0u};
  std::atomic<uint64_t> underrunCount_{0u};
  std::atomic<uint32_t> activeVoiceCount_{0u};

  alignas(64) std::atomic<bool> tapEnabled_{false};
  std::atomic<uint32_t> tapWriteFrame_{0u};
  std::atomic<uint32_t> tapReadFrame_{0u};
  std::array<float, kTapRingCapacityFrames * 2u> tapSamples_{};
};

}  // namespace dxca::dsp
