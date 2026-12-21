// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once

#include <windows.h>
#include <mmreg.h>
#include <objbase.h>
#include <olectl.h>
#include <unknwn.h>
#include <xapo.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <mutex>
#include <vector>

#include "dxca/id_space.h"
#include "dxca/protocol/wire_validate.hpp"
#include "dxca/shared_planes.h"
#include "winedxca_pe.h"
#include "xaudio2/dxca_xapo.hpp"
#include "xaudio2/xaudio2_math.hpp"
#include "xaudio2/xwma_decoder.hpp"

namespace dxca::xaudio2 {

inline constexpr uint32_t kXaVoiceIdBase = DXCA_XAUDIO2_VOICE_BASE;
inline constexpr uint32_t kXaVoiceIdCount = DXCA_XAUDIO2_VOICE_COUNT;
inline constexpr uint32_t kXaBufferIdBase = DXCA_XAUDIO2_BUFFER_BASE;
inline constexpr uint32_t kXaBufferIdCount = DXCA_XAUDIO2_BUFFER_COUNT;
inline constexpr size_t kMaxQueuedBuffers = 64u;  // XAUDIO2_MAX_QUEUED_BUFFERS (< MixerRt::kMaxVoiceQueue)
inline constexpr uint32_t kXaFilterIdBase = DXCA_XAUDIO2_FILTER_BASE;
inline constexpr uint32_t kXaFilterIdCount = DXCA_XAUDIO2_FILTER_COUNT;
inline constexpr uint32_t kXaReverbEffectId = DXCA_XAUDIO2_REVERB_EFFECT_ID;
inline constexpr uint32_t kXaReverbAuxSlotId = DXCA_XAUDIO2_REVERB_AUX_SLOT_ID;
inline constexpr uint32_t kXaFxEffectId = DXCA_XAUDIO2_FX_EFFECT_ID;
inline constexpr uint32_t kXaFxAuxSlotId = DXCA_XAUDIO2_FX_AUX_SLOT_ID;

inline constexpr uint32_t kXaVParamGain = 1u << 0;
inline constexpr uint32_t kXaVParamPitch = 1u << 1;
inline constexpr uint32_t kXaVParamRefDist = 1u << 4;
inline constexpr uint32_t kXaVParamMaxDist = 1u << 5;
inline constexpr uint32_t kXaVParamRolloff = 1u << 6;
inline constexpr uint32_t kXaVParamSourceRel = 1u << 10;
inline constexpr uint32_t kXaVParamPan = 1u << 11;

inline constexpr uint32_t kXaVefxDirectFilter = 1u << 0;
inline constexpr uint32_t kXaVefxAuxSend = 1u << 1;

inline constexpr uint32_t kXaCommitNow = 0u;
inline constexpr uint32_t kXaCommitAll = 0u;
inline constexpr uint32_t kXaVoiceNoPitch = 0x0002u;
inline constexpr uint32_t kXaVoicePlayTails = 0x0020u;
inline constexpr float kXaMinFreqRatio = 1.0f / 1024.0f;

// Re-entrant RAII guard emitting DXCA_CMD_BATCH_BEGIN / DXCA_CMD_BATCH_END so
// multi-packet XAudio2 commits (OperationSet, filter+aux, buffer queue) apply atomically.
struct Xa2BatchGuard {
  static inline thread_local uint32_t depth = 0u;
  bool active = false;
  Xa2BatchGuard() {
    if (depth == 0u) {
      winedxca_submit_packet(DXCA_CMD_BATCH_BEGIN, 0u, nullptr, 0u, 0, nullptr);
      active = true;
    }
    ++depth;
  }
  ~Xa2BatchGuard() {
    --depth;
    if (active) {
      winedxca_submit_packet(DXCA_CMD_BATCH_END, 0u, nullptr, 0u, 1, nullptr);
    }
  }
  Xa2BatchGuard(const Xa2BatchGuard&) = delete;
  Xa2BatchGuard& operator=(const Xa2BatchGuard&) = delete;
};

// Process-global XAudio2 voice/filter/buffer ID allocator so multiple IXAudio2 instances
// in the same Wine process never collide inside winedxca.so's shared MixerRt tables.
class Xa2GlobalIdPool {
 public:
  static Xa2GlobalIdPool& instance() {
    static Xa2GlobalIdPool pool;
    return pool;
  }

  uint32_t allocVoiceId(uint32_t& outFilterId) {
    std::lock_guard<std::mutex> lock(mu_);
    outFilterId = 0u;
    for (uint32_t i = 0u; i < kXaVoiceIdCount; ++i) {
      if (!usedVoices_[i]) {
        usedVoices_[i] = true;
        for (uint32_t f = 0u; f < kXaFilterIdCount; ++f) {
          if (!usedFilters_[f]) {
            usedFilters_[f] = true;
            outFilterId = kXaFilterIdBase + f;
            break;
          }
        }
        return kXaVoiceIdBase + i;
      }
    }
    return 0u;
  }

  void freeVoiceId(uint32_t voiceId, uint32_t filterId) {
    std::lock_guard<std::mutex> lock(mu_);
    if (voiceId >= kXaVoiceIdBase && voiceId < kXaVoiceIdBase + kXaVoiceIdCount) {
      usedVoices_[voiceId - kXaVoiceIdBase] = false;
    }
    if (filterId >= kXaFilterIdBase && filterId < kXaFilterIdBase + kXaFilterIdCount) {
      usedFilters_[filterId - kXaFilterIdBase] = false;
    }
  }

  uint32_t allocBufferId() {
    std::lock_guard<std::mutex> lock(mu_);
    for (uint32_t k = 0u; k < kXaBufferIdCount; ++k) {
      const uint32_t idx = (nextBufSearch_ + k) % kXaBufferIdCount;
      if (!usedBuffers_[idx]) {
        usedBuffers_[idx] = true;
        nextBufSearch_ = (idx + 1u) % kXaBufferIdCount;
        return kXaBufferIdBase + idx;
      }
    }
    return 0u;
  }

  void freeBufferId(uint32_t bufferId) {
    std::lock_guard<std::mutex> lock(mu_);
    if (bufferId >= kXaBufferIdBase && bufferId < kXaBufferIdBase + kXaBufferIdCount) {
      usedBuffers_[bufferId - kXaBufferIdBase] = false;
    }
  }

 private:
  std::mutex mu_;
  std::array<bool, kXaVoiceIdCount> usedVoices_{};
  std::array<bool, kXaFilterIdCount> usedFilters_{};
  std::array<bool, kXaBufferIdCount> usedBuffers_{};
  uint32_t nextBufSearch_ = 0u;
};

inline constexpr HRESULT kXaErrInvalidCall = static_cast<HRESULT>(0x88960001u);
inline constexpr HRESULT kXaErrXapoFailed = static_cast<HRESULT>(0x88960003u);

inline constexpr GUID kClsidXAudio2_27 = {
    0x5a508685, 0xa254, 0x4fba, {0x9b, 0x82, 0x9a, 0x24, 0xb0, 0x03, 0x06, 0xaf}};
inline constexpr GUID kClsidXAudio2Debug_27 = {
    0xdb05ea35, 0x0329, 0x4d4b, {0xa5, 0x3a, 0x6d, 0xea, 0xd0, 0x3d, 0x38, 0x52}};
inline constexpr GUID kIidIXAudio2_27 = {
    0x8bcf1f58, 0x9fe7, 0x4583, {0x8a, 0xc6, 0xe2, 0xad, 0xc4, 0x65, 0xc8, 0xbb}};
inline constexpr GUID kIidIXAudio2_29 = {
    0x2b02e3cf, 0x2e0b, 0x4ec3, {0xbe, 0x45, 0x1b, 0x2a, 0x3f, 0xe7, 0x21, 0x0d}};
inline constexpr GUID kIidIXAudio2Extension = {
    0x84ac29bb, 0xd619, 0x44d2, {0xb1, 0x97, 0xe4, 0xac, 0xf7, 0xdf, 0x3e, 0xd6}};
inline constexpr GUID kSubformatPcm = {
    0x00000001, 0x0000, 0x0010, {0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71}};
inline constexpr GUID kSubformatIeeeFloat = {
    0x00000003, 0x0000, 0x0010, {0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71}};

struct XaEffectSlot {
  DxcaXapoObject* xapo = nullptr;
  IXAPO* customXapo = nullptr;
  IXAPOParameters* customParams = nullptr;
  bool enabled = true;
  uint32_t outputChannels = 2u;
};

struct XaFilterState {
  uint32_t type = 0u;
  float frequency = 1.0f;
  float oneOverQ = 1.0f;
};

struct XaVoiceSendTarget {
  uint32_t flags = 0u;
  void* targetCore = nullptr;  // VoiceCore*
};

class EngineCore;
class VoiceCore;

struct Xa2DeferredOp {
  enum class Kind : uint8_t {
    Start,
    Stop,
    ExitLoop,
    SetVolume,
    SetChannelVolumes,
    SetOutputMatrix,
    SetFilter,
    SetOutputFilter,
    SetFrequencyRatio,
    EnableEffect,
    DisableEffect,
    SetEffectParameters,
  };
  Kind kind = Kind::SetVolume;
  uint32_t opSet = 0u;
  VoiceCore* voice = nullptr;
  const VoiceCore* dstVoice = nullptr;
  uint32_t u32Arg0 = 0u;
  uint32_t u32Arg1 = 0u;
  float fArg0 = 0.0f;
  float fArg1 = 0.0f;
  std::vector<float> floats;
  std::vector<uint8_t> bytes;
};

class VoiceCore {
 public:
  enum class Kind {
    Source,
    Submix,
    Mastering,
  };

  VoiceCore(EngineCore& engine,
            Kind kind,
            uint32_t inputChannels,
            uint32_t inputSampleRate,
            uint32_t flags,
            uint32_t processingStage = 0u)
      : engine_(engine),
        kind_(kind),
        inputChannels_(std::max(1u, inputChannels)),
        inputSampleRate_(std::max(1000u, inputSampleRate)),
        creationFlags_(flags),
        processingStage_(processingStage),
        channelVolumes_(std::max(1u, inputChannels), 1.0f) {}

  virtual ~VoiceCore();

  Kind kind() const { return kind_; }
  uint32_t inputChannels() const { return inputChannels_; }
  uint32_t inputSampleRate() const { return inputSampleRate_; }
  uint32_t creationFlags() const { return creationFlags_; }
  uint32_t processingStage() const { return processingStage_; }
  uint32_t voiceId() const { return voiceId_; }

  bool reverbEnabledLocked() const {
    for (const auto& ef : effects_) {
      if (ef.enabled && ef.xapo && ef.xapo->kind() == DxcaXapoObject::Kind::Reverb) {
        return true;
      }
    }
    return false;
  }
  bool fxEnabledLocked() const {
    for (const auto& ef : effects_) {
      if (ef.enabled && ef.xapo && ef.xapo->isUnixFxKind()) {
        return true;
      }
    }
    return false;
  }
  bool hasReverb() const { return hasReverb_.load(std::memory_order_acquire); }
  bool hasFx() const { return hasFx_.load(std::memory_order_acquire); }
  float selfBusGain() const noexcept { return selfBusGain_.load(std::memory_order_acquire); }
  float effectiveBusGain() const noexcept { return effectiveBusGain_.load(std::memory_order_acquire); }

  bool routesToReverbLocked(uint32_t depth = 0u) const;
  bool routesToFxLocked(uint32_t depth = 0u) const;
  void collectCustomXapos(std::vector<IXAPO*>& out,
                          std::vector<const VoiceCore*>& visited,
                          uint32_t depth = 0u) const;
  void collectVolumeMeters(std::vector<DxcaXapoObject*>& out,
                           std::vector<const VoiceCore*>& visited,
                           uint32_t depth = 0u) const;
  void pushReverbToUnixLocked();

  void setVolume(float vol, uint32_t opSet = kXaCommitNow);
  float getVolume() const {
    std::lock_guard<std::mutex> lock(mu_);
    return volume_;
  }
  void setChannelVolumes(uint32_t channels, const float* vols, uint32_t opSet = kXaCommitNow);
  void getChannelVolumes(uint32_t channels, float* vols) const {
    if (!vols) {
      return;
    }
    std::lock_guard<std::mutex> lock(mu_);
    for (uint32_t i = 0u; i < channels; ++i) {
      vols[i] = i < channelVolumes_.size() ? channelVolumes_[i] : 1.0f;
    }
  }
  void setOutputMatrix(const VoiceCore* dst,
                       uint32_t srcCh,
                       uint32_t dstCh,
                       const float* mat,
                       uint32_t opSet = kXaCommitNow);
  void setOutputMatrix(uint32_t srcCh, uint32_t dstCh, const float* mat) {
    setOutputMatrix(nullptr, srcCh, dstCh, mat, kXaCommitNow);
  }
  void getOutputMatrix(const VoiceCore* dst, uint32_t srcCh, uint32_t dstCh, float* mat) const {
    if (!mat) {
      return;
    }
    std::lock_guard<std::mutex> lock(mu_);
    const std::vector<float>* srcVec = &matrix_;
    for (const auto& r : outputRoutes_) {
      if (r.dst == dst) {
        srcVec = &r.mat;
        break;
      }
    }
    const size_t total = static_cast<size_t>(srcCh) * dstCh;
    for (size_t i = 0u; i < total; ++i) {
      mat[i] = i < srcVec->size() ? (*srcVec)[i] : ((i / dstCh) == (i % dstCh) ? 1.0f : 0.0f);
    }
  }
  void getOutputMatrix(uint32_t srcCh, uint32_t dstCh, float* mat) const {
    getOutputMatrix(nullptr, srcCh, dstCh, mat);
  }

  void setFilter(uint32_t type, float freq, float oneOverQ, uint32_t opSet = kXaCommitNow);
  XaFilterState getFilter() const {
    std::lock_guard<std::mutex> lock(mu_);
    return filter_;
  }
  void setOutputFilter(const VoiceCore* dst,
                       uint32_t type,
                       float freq,
                       float oneOverQ,
                       uint32_t opSet = kXaCommitNow);
  XaFilterState getOutputFilter(const VoiceCore* dst) const {
    std::lock_guard<std::mutex> lock(mu_);
    for (const auto& r : outputRoutes_) {
      if (r.dst == dst && r.hasFilter) {
        return r.filter;
      }
    }
    return filter_;
  }

  void setEffectChain(uint32_t count, IUnknown* const* effects, const BOOL* initialStates, const uint32_t* outChs);
  HRESULT enableEffect(uint32_t idx, bool enable, uint32_t opSet = kXaCommitNow);
  bool getEffectState(uint32_t idx) const {
    std::lock_guard<std::mutex> lock(mu_);
    return idx < effects_.size() ? effects_[idx].enabled : false;
  }
  HRESULT setEffectParameters(uint32_t idx,
                              const void* params,
                              uint32_t bytes,
                              uint32_t opSet = kXaCommitNow);

  HRESULT getEffectParameters(uint32_t idx, void* params, uint32_t bytes) const {
    IXAPOParameters* customP = nullptr;
    {
      std::lock_guard<std::mutex> lock(mu_);
      if (idx >= effects_.size()) {
        return kXaErrInvalidCall;
      }
      if (effects_[idx].xapo) {
        effects_[idx].xapo->GetParameters(params, bytes);
        return S_OK;
      }
      customP = effects_[idx].customParams;
      if (customP) {
        customP->AddRef();
      }
    }
    if (customP) {
      customP->GetParameters(params, bytes);
      customP->Release();
      return S_OK;
    }
    return kXaErrInvalidCall;
  }

  static uint32_t kindCode(Kind k) noexcept {
    switch (k) {
      case Kind::Source:
        return dxca::protocol::kXaVoiceKindSource;
      case Kind::Submix:
        return dxca::protocol::kXaVoiceKindSubmix;
      case Kind::Mastering:
        return dxca::protocol::kXaVoiceKindMastering;
    }
    return dxca::protocol::kXaVoiceKindMastering;
  }

  HRESULT setSends(const std::vector<XaVoiceSendTarget>& sends, bool isNullDefault = false);

  bool routesToReverb(uint32_t depth = 0u) const;
  bool routesToFx(uint32_t depth = 0u) const;

  void detachSendTarget(const VoiceCore* dying) {
    std::lock_guard<std::mutex> lock(mu_);
    const size_t before = sends_.size();
    sends_.erase(
        std::remove_if(sends_.begin(), sends_.end(),
                       [dying](const XaVoiceSendTarget& s) { return s.targetCore == dying; }),
        sends_.end());
    outputRoutes_.erase(
        std::remove_if(outputRoutes_.begin(), outputRoutes_.end(),
                       [dying](const OutputRouteEntry& r) { return r.dst == dying; }),
        outputRoutes_.end());
    if (sends_.size() != before) {
      pushParamsLocked();
      pushFilterLocked();
    }
  }

  void notifyMasterChanged();

 protected:
  struct OutputRouteEntry {
    const VoiceCore* dst = nullptr;
    uint32_t srcCh = 0u;
    uint32_t dstCh = 0u;
    std::vector<float> mat{};
    bool hasFilter = false;
    XaFilterState filter{0u, 1.0f, 1.0f};
  };

  OutputRouteEntry& findOrCreateOutputRouteLocked(const VoiceCore* dst) {
    for (auto& r : outputRoutes_) {
      if (r.dst == dst) {
        return r;
      }
    }
    outputRoutes_.push_back(OutputRouteEntry{dst, 0u, 0u, {}, false, {0u, 1.0f, 1.0f}});
    return outputRoutes_.back();
  }

  void updateSelfBusGainLocked() noexcept {
    float matGain = volume_;
    float unusedPan = 0.0f;
    if (!matrix_.empty()) {
      computeMatrixGainPan(matrixSrcCh_, matrixDstCh_, matrix_.data(), volume_, matGain, unusedPan);
    }
    float chAvg = 1.0f;
    if (!channelVolumes_.empty()) {
      float sum = 0.0f;
      for (float c : channelVolumes_) {
        sum += c;
      }
      chAvg = sum / static_cast<float>(channelVolumes_.size());
    }
    const float g = std::clamp(std::fabs(matGain * chAvg), 0.0f, 16.0f);
    selfBusGain_.store(g, std::memory_order_release);
    if (kind_ == Kind::Mastering) {
      effectiveBusGain_.store(g, std::memory_order_release);
    }
  }

  virtual void pushParamsLocked() {}
  virtual void pushFilterLocked() {}
  void pushEffectsChangedLocked();
  static void releaseEffectSlots(std::vector<XaEffectSlot>& oldEffects) {
    for (auto& ef : oldEffects) {
      if (ef.xapo) {
        ef.xapo->setOwnerEngine(nullptr, 0u);
        ef.xapo->Release();
      }
      if (ef.customParams) {
        ef.customParams->Release();
      }
      if (ef.customXapo) {
        ef.customXapo->Release();
      }
    }
    oldEffects.clear();
  }

  EngineCore& engine_;
  Kind kind_;
  uint32_t inputChannels_;
  uint32_t inputSampleRate_;
  uint32_t creationFlags_;
  uint32_t processingStage_ = 0u;
  uint32_t voiceId_ = 0u;
  uint32_t filterId_ = 0u;
  mutable std::mutex mu_;
  float volume_ = 1.0f;
  std::atomic<float> selfBusGain_{1.0f};
  std::atomic<float> effectiveBusGain_{1.0f};
  std::vector<float> channelVolumes_;
  std::vector<float> matrix_;
  uint32_t matrixSrcCh_ = 0u;
  uint32_t matrixDstCh_ = 0u;
  std::vector<OutputRouteEntry> outputRoutes_;
  XaFilterState filter_{0u, 1.0f, 1.0f};
  std::vector<XaEffectSlot> effects_;
  std::vector<XaVoiceSendTarget> sends_;
  bool hasExplicitSends_ = false;
  std::atomic<bool> hasReverb_{false};
  std::atomic<bool> hasFx_{false};
  std::atomic<bool> cachedRoutesToReverb_{false};
  std::atomic<bool> cachedRoutesToFx_{false};
};

class SourceVoiceCore : public VoiceCore {
 public:
  struct CallbackSink {
    virtual ~CallbackSink() = default;
    virtual void onVoiceProcessingPassStart(uint32_t bytesRequired) = 0;
    virtual void onVoiceProcessingPassEnd() = 0;
    virtual void onStreamEnd() = 0;
    virtual void onBufferStart(void* context) = 0;
    virtual void onBufferEnd(void* context) = 0;
    virtual void onLoopEnd(void* context) = 0;
    virtual void onVoiceError(void* context, HRESULT error) = 0;
  };

  SourceVoiceCore(
      EngineCore& engine,
      const WAVEFORMATEX& wfx,
      uint32_t flags,
      float maxFreqRatio,
      CallbackSink* callback);

  ~SourceVoiceCore() override;

  bool isValid() const { return voiceId_ != 0u; }

  HRESULT start(uint32_t opSet = kXaCommitNow);
  HRESULT stop(uint32_t flags, uint32_t opSet = kXaCommitNow);
  HRESULT submitBuffer(
      uint32_t xaFlags,
      uint32_t audioBytes,
      const uint8_t* audioData,
      uint32_t playBegin,
      uint32_t playLength,
      uint32_t loopBegin,
      uint32_t loopLength,
      uint32_t loopCount,
      void* context,
      const XwmaBufferMeta* wmaMeta = nullptr);
  HRESULT flushBuffers();
  HRESULT discontinuity();
  HRESULT exitLoop(uint32_t opSet = kXaCommitNow);
  void getStateZeroSyscall(uint32_t flags, void** outContext, uint32_t* outQueued, uint64_t* outSamples);
  HRESULT setFrequencyRatio(float ratio, uint32_t opSet = kXaCommitNow);
  float getFrequencyRatio() const;
  HRESULT setSourceSampleRate(uint32_t newRate);
  void pollCallbacks(std::vector<XaCallbackEvent>& eventsOut,
                     CallbackSink*& sinkOut,
                     uint32_t& bytesRequiredOut,
                     std::shared_ptr<std::atomic<bool>>& aliveOut);
  void markDead() noexcept {
    if (aliveFlag_) {
      aliveFlag_->store(false, std::memory_order_release);
    }
  }
  void pauseForEngineStop();
  void resumeForEngineStart();
  bool isPlaying() const {
    std::lock_guard<std::mutex> lock(mu_);
    return playing_;
  }

 protected:
  void pushParamsLocked() override;
  void pushFilterLocked() override;

 private:
  bool readCursorSnapshotLocked(uint32_t& outProc,
                                uint64_t& outPlayBytes,
                                uint32_t& outState) const noexcept;
  void advanceQueueLocked(std::vector<XaCallbackEvent>& outEvents);
  uint64_t readCursorSamplesLocked() const;
  void releaseBufferLocked(uint32_t bufferId);
  void drainPendingDeletesLocked();

  WAVEFORMATEX fmt_{};
  MsAdpcmConfig msAdpcmCfg_{};
  std::vector<std::array<int32_t, 2>> msAdpcmCoefs_;
  ImaAdpcmConfig imaAdpcmCfg_{};
  XwmaFormatConfig xwmaCfg_{};
  bool isMsAdpcm_ = false;
  bool isImaAdpcm_ = false;
  bool isXwma_ = false;
  uint32_t decodedDxcaFormat_ = DXCA_FMT_STEREO16;
  uint32_t decodedBytesPerFrame_ = 4u;
  float maxFreqRatio_ = 2.0f;
  float freqRatio_ = 1.0f;
  CallbackSink* callback_ = nullptr;
  const DxcaSharedCursorSlot* cursorSlot_ = nullptr;
  bool playing_ = false;
  bool tailMuteAux_ = false;
  bool discontinuity_ = false;
  uint32_t nextQueueSeq_ = 0u;
  mutable uint64_t highWaterSamplesPlayed_ = 0u;
  XAudio2QueueShadow queueShadow_{};
  std::vector<uint32_t> pendingDeletes_;
  std::shared_ptr<std::atomic<bool>> aliveFlag_ = std::make_shared<std::atomic<bool>>(true);
};

class EngineCore final : public DxcaXapoHost {
 public:
  EngineCore() : hostSlot_(std::make_shared<DxcaXapoHostSlot>()) {
    hostSlot_->host = this;
  }
  ~EngineCore() override {
    shutdown();
    if (hostSlot_) {
      std::lock_guard<std::mutex> lk(hostSlot_->mu);
      hostSlot_->host = nullptr;
    }
  }
  std::shared_ptr<DxcaXapoHostSlot> hostSlot() const noexcept { return hostSlot_; }
  struct EngineCallbackSink {
    virtual ~EngineCallbackSink() = default;
    virtual void onProcessingPassStart() = 0;
    virtual void onProcessingPassEnd() = 0;
    virtual void onCriticalError(HRESULT error) = 0;
  };

  bool init();
  void shutdown();

  uint32_t allocVoiceId(uint32_t& outFilterId);
  void freeVoiceId(uint32_t voiceId, uint32_t filterId = 0u);
  bool isRegisteredVoice(const VoiceCore* v) const;
  uint32_t allocBufferId();
  void freeBufferId(uint32_t bufferId);

  void registerSourceVoice(SourceVoiceCore* v);
  void unregisterSourceVoice(SourceVoiceCore* v);
  void registerVoice(VoiceCore* v);
  void unregisterVoice(VoiceCore* v);
  void registerMasteringVoice(VoiceCore* v, uint32_t ch, uint32_t rate);
  void unregisterMasteringVoice(VoiceCore* v);

  bool anyReverbActive() const { return masterReverbActive_.load(std::memory_order_acquire); }
  void setMasterReverbActive(bool active) { masterReverbActive_.store(active, std::memory_order_release); }
  bool anyFxActive() const { return masterFxActive_.load(std::memory_order_acquire); }
  void setMasterFxActive(bool active) { masterFxActive_.store(active, std::memory_order_release); }
  void onXapoParametersChanged() override { refreshAllVoiceRouting(); }
  void refreshAllVoiceRouting();

  uint32_t masterChannels() const { return masterChannels_.load(std::memory_order_relaxed); }
  uint32_t masterSampleRate() const { return masterSampleRate_.load(std::memory_order_relaxed); }
  float masterBusGain() const noexcept { return masterBusGain_.load(std::memory_order_acquire); }
  void setMasterBusGain(float g) noexcept { masterBusGain_.store(g, std::memory_order_release); }
  void getPerformanceCounts(uint32_t& activeSrc,
                            uint32_t& totalSrc,
                            uint32_t& activeSubmix,
                            uint32_t& latencySamples) const;
  VoiceCore* masteringVoice() const {
    std::lock_guard<std::mutex> lock(mu_);
    return masteringVoice_;
  }

  void registerEngineCallback(EngineCallbackSink* cb) {
    std::lock_guard<std::recursive_mutex> cbLock(callbackDispatchMu_);
    std::lock_guard<std::mutex> lock(mu_);
    engineCallbacks_.push_back(cb);
  }
  void unregisterEngineCallback(EngineCallbackSink* cb) {
    std::lock_guard<std::recursive_mutex> cbLock(callbackDispatchMu_);
    std::lock_guard<std::mutex> lock(mu_);
    engineCallbacks_.erase(std::remove(engineCallbacks_.begin(), engineCallbacks_.end(), cb), engineCallbacks_.end());
  }

  void startEngine();
  void stopEngine();
  void stageDeferredOp(Xa2DeferredOp op);
  void pruneDeferredOpsForVoice(const VoiceCore* v);
  HRESULT commitChanges(uint32_t opSet);
  bool isRunning() const { return running_.load(std::memory_order_relaxed); }
  std::recursive_mutex& lifecycleMutex() const noexcept { return lifecycleMu_; }

 private:
  static DWORD WINAPI watcherThreadProc(LPVOID param);
  void runWatcherTick();

  std::shared_ptr<DxcaXapoHostSlot> hostSlot_;
  mutable std::recursive_mutex callbackDispatchMu_;
  mutable std::recursive_mutex lifecycleMu_;
  mutable std::mutex mu_;
  bool initialized_ = false;
  std::atomic<bool> running_{true};
  std::vector<Xa2DeferredOp> deferredOps_;
  std::vector<SourceVoiceCore*> sourceVoices_;
  std::vector<VoiceCore*> allVoices_;
  VoiceCore* masteringVoice_ = nullptr;
  std::atomic<bool> masterReverbActive_{false};
  std::atomic<bool> masterFxActive_{false};
  std::atomic<float> masterBusGain_{1.0f};
  std::atomic<uint32_t> masterChannels_{2u};
  std::atomic<uint32_t> masterSampleRate_{48000u};
  std::vector<EngineCallbackSink*> engineCallbacks_;
  std::atomic<HANDLE> stopEvent_{nullptr};
  HANDLE watcherThread_ = nullptr;
};

inline VoiceCore::~VoiceCore() {
  engine_.unregisterVoice(this);
  std::vector<XaEffectSlot> oldEffects;
  {
    std::lock_guard<std::mutex> lock(mu_);
    oldEffects.swap(effects_);
  }
  releaseEffectSlots(oldEffects);
}

inline HRESULT VoiceCore::setSends(const std::vector<XaVoiceSendTarget>& sends, bool isNullDefault) {
  std::lock_guard<std::recursive_mutex> gLock(engine_.lifecycleMutex());
  if (isNullDefault) {
    {
      std::lock_guard<std::mutex> lock(mu_);
      sends_.clear();
      hasExplicitSends_ = false;
      pushParamsLocked();
    }
    engine_.refreshAllVoiceRouting();
    return S_OK;
  }
  for (const auto& s : sends) {
    auto* target = static_cast<const VoiceCore*>(s.targetCore);
    if (!target || !engine_.isRegisteredVoice(target)) {
      return kXaErrInvalidCall;
    }
    if (target == this ||
        !dxca::protocol::xaudio2SendEdgeAllowed(kindCode(kind_), processingStage_,
                                                kindCode(target->kind_),
                                                target->processingStage_)) {
      return kXaErrInvalidCall;
    }
  }
  {
    std::lock_guard<std::mutex> lock(mu_);
    sends_ = sends;
    hasExplicitSends_ = true;
    pushParamsLocked();
  }
  engine_.refreshAllVoiceRouting();
  return S_OK;
}

inline bool VoiceCore::routesToReverb(uint32_t depth) const {
  std::lock_guard<std::recursive_mutex> gLock(engine_.lifecycleMutex());
  std::lock_guard<std::mutex> lock(mu_);
  return routesToReverbLocked(depth);
}

inline bool VoiceCore::routesToFx(uint32_t depth) const {
  std::lock_guard<std::recursive_mutex> gLock(engine_.lifecycleMutex());
  std::lock_guard<std::mutex> lock(mu_);
  return routesToFxLocked(depth);
}

inline bool VoiceCore::routesToReverbLocked(uint32_t depth) const {
  if (reverbEnabledLocked()) {
    return true;
  }
  if (depth >= 64u) {
    return false;
  }
  for (const auto& s : sends_) {
    auto* target = static_cast<const VoiceCore*>(s.targetCore);
    if (target && (target->hasReverb_.load(std::memory_order_acquire) ||
                   target->cachedRoutesToReverb_.load(std::memory_order_acquire))) {
      return true;
    }
  }
  return false;
}

inline bool VoiceCore::routesToFxLocked(uint32_t depth) const {
  if (fxEnabledLocked()) {
    return true;
  }
  if (depth >= 64u) {
    return false;
  }
  for (const auto& s : sends_) {
    auto* target = static_cast<const VoiceCore*>(s.targetCore);
    if (target && (target->hasFx_.load(std::memory_order_acquire) ||
                   target->cachedRoutesToFx_.load(std::memory_order_acquire))) {
      return true;
    }
  }
  return false;
}

inline void VoiceCore::collectCustomXapos(std::vector<IXAPO*>& out,
                                          std::vector<const VoiceCore*>& visited,
                                          uint32_t depth) const {
  std::lock_guard<std::recursive_mutex> gLock(engine_.lifecycleMutex());
  if (depth >= 64u || std::find(visited.begin(), visited.end(), this) != visited.end()) {
    return;
  }
  visited.push_back(this);
  std::vector<const VoiceCore*> downstream;
  {
    std::lock_guard<std::mutex> lock(mu_);
    for (const auto& ef : effects_) {
      if (ef.enabled && ef.customXapo) {
        ef.customXapo->AddRef();
        out.push_back(ef.customXapo);
      }
    }
    downstream.reserve(sends_.size());
    for (const auto& s : sends_) {
      if (s.targetCore) {
        downstream.push_back(static_cast<const VoiceCore*>(s.targetCore));
      }
    }
  }
  for (const VoiceCore* next : downstream) {
    next->collectCustomXapos(out, visited, depth + 1u);
  }
  if (depth == 0u) {
    if (VoiceCore* master = engine_.masteringVoice()) {
      master->collectCustomXapos(out, visited, depth + 1u);
    }
  }
}

inline void VoiceCore::setVolume(float vol, uint32_t opSet) {
  if (opSet != kXaCommitNow) {
    Xa2DeferredOp op{};
    op.kind = Xa2DeferredOp::Kind::SetVolume;
    op.opSet = opSet;
    op.voice = this;
    op.fArg0 = vol;
    engine_.stageDeferredOp(std::move(op));
    return;
  }
  {
    std::lock_guard<std::mutex> lock(mu_);
    volume_ = std::isfinite(vol) ? std::clamp(vol, -16777216.0f, 16777216.0f) : 1.0f;
    updateSelfBusGainLocked();
    if (kind_ == Kind::Mastering) {
      engine_.setMasterBusGain(selfBusGain_.load(std::memory_order_relaxed));
    }
    pushParamsLocked();
  }
  if (kind_ != Kind::Source) {
    engine_.refreshAllVoiceRouting();
  }
}

inline void VoiceCore::setChannelVolumes(uint32_t channels, const float* vols, uint32_t opSet) {
  if (opSet != kXaCommitNow) {
    Xa2DeferredOp op{};
    op.kind = Xa2DeferredOp::Kind::SetChannelVolumes;
    op.opSet = opSet;
    op.voice = this;
    op.u32Arg0 = channels;
    if (vols && channels > 0u) {
      op.floats.assign(vols, vols + channels);
    }
    engine_.stageDeferredOp(std::move(op));
    return;
  }
  {
    std::lock_guard<std::mutex> lock(mu_);
    const uint32_t n = std::min<uint32_t>(channels, static_cast<uint32_t>(channelVolumes_.size()));
    for (uint32_t i = 0u; i < n; ++i) {
      channelVolumes_[i] = vols ? std::max(0.0f, vols[i]) : 1.0f;
    }
    updateSelfBusGainLocked();
    if (kind_ == Kind::Mastering) {
      engine_.setMasterBusGain(selfBusGain_.load(std::memory_order_relaxed));
    }
    pushParamsLocked();
  }
  if (kind_ != Kind::Source) {
    engine_.refreshAllVoiceRouting();
  }
}

inline void VoiceCore::setOutputMatrix(const VoiceCore* dst,
                                       uint32_t srcCh,
                                       uint32_t dstCh,
                                       const float* mat,
                                       uint32_t opSet) {
  if (opSet != kXaCommitNow) {
    Xa2DeferredOp op{};
    op.kind = Xa2DeferredOp::Kind::SetOutputMatrix;
    op.opSet = opSet;
    op.voice = this;
    op.dstVoice = dst;
    op.u32Arg0 = srcCh;
    op.u32Arg1 = dstCh;
    if (mat && srcCh > 0u && dstCh > 0u) {
      op.floats.assign(mat, mat + static_cast<size_t>(srcCh) * dstCh);
    }
    engine_.stageDeferredOp(std::move(op));
    return;
  }
  std::lock_guard<std::mutex> lock(mu_);
  auto& entry = findOrCreateOutputRouteLocked(dst);
  entry.srcCh = srcCh;
  entry.dstCh = dstCh;
  if (mat && srcCh > 0u && dstCh > 0u) {
    entry.mat.assign(mat, mat + static_cast<size_t>(srcCh) * dstCh);
  } else {
    entry.mat.clear();
  }
  if (dst == nullptr || sends_.empty() || sends_[0].targetCore == dst) {
    matrixSrcCh_ = entry.srcCh;
    matrixDstCh_ = entry.dstCh;
    matrix_ = entry.mat;
    updateSelfBusGainLocked();
  }
  pushParamsLocked();
  if (kind_ != Kind::Source) {
    engine_.refreshAllVoiceRouting();
  }
}

inline void VoiceCore::setFilter(uint32_t type, float freq, float oneOverQ, uint32_t opSet) {
  if (opSet != kXaCommitNow) {
    Xa2DeferredOp op{};
    op.kind = Xa2DeferredOp::Kind::SetFilter;
    op.opSet = opSet;
    op.voice = this;
    op.u32Arg0 = type;
    op.fArg0 = freq;
    op.fArg1 = oneOverQ;
    engine_.stageDeferredOp(std::move(op));
    return;
  }
  std::lock_guard<std::mutex> lock(mu_);
  filter_.type = type;
  filter_.frequency = freq;
  filter_.oneOverQ = oneOverQ;
  pushFilterLocked();
}

inline void VoiceCore::setOutputFilter(
    const VoiceCore* dst, uint32_t type, float freq, float oneOverQ, uint32_t opSet) {
  if (opSet != kXaCommitNow) {
    Xa2DeferredOp op{};
    op.kind = Xa2DeferredOp::Kind::SetOutputFilter;
    op.opSet = opSet;
    op.voice = this;
    op.dstVoice = dst;
    op.u32Arg0 = type;
    op.fArg0 = freq;
    op.fArg1 = oneOverQ;
    engine_.stageDeferredOp(std::move(op));
    return;
  }
  std::lock_guard<std::mutex> lock(mu_);
  auto& entry = findOrCreateOutputRouteLocked(dst);
  entry.hasFilter = true;
  entry.filter = {type, freq, oneOverQ};
  if (dst == nullptr || sends_.empty() || sends_[0].targetCore == dst) {
    filter_ = entry.filter;
  }
  pushFilterLocked();
}

inline void VoiceCore::collectVolumeMeters(std::vector<DxcaXapoObject*>& out,
                                           std::vector<const VoiceCore*>& visited,
                                           uint32_t depth) const {
  std::lock_guard<std::recursive_mutex> gLock(engine_.lifecycleMutex());
  if (depth >= 64u || std::find(visited.begin(), visited.end(), this) != visited.end()) {
    return;
  }
  visited.push_back(this);
  std::vector<const VoiceCore*> downstream;
  {
    std::lock_guard<std::mutex> lock(mu_);
    for (const auto& ef : effects_) {
      if (ef.enabled && ef.xapo && ef.xapo->kind() == DxcaXapoObject::Kind::VolumeMeter) {
        ef.xapo->AddRef();
        out.push_back(ef.xapo);
      }
    }
    downstream.reserve(sends_.size());
    for (const auto& s : sends_) {
      if (s.targetCore) {
        downstream.push_back(static_cast<const VoiceCore*>(s.targetCore));
      }
    }
  }
  for (const VoiceCore* next : downstream) {
    next->collectVolumeMeters(out, visited, depth + 1u);
  }
  if (depth == 0u) {
    if (VoiceCore* master = engine_.masteringVoice()) {
      master->collectVolumeMeters(out, visited, depth + 1u);
    }
  }
}

inline void VoiceCore::pushReverbToUnixLocked() {
  Xa2BatchGuard batch;
  for (const auto& ef : effects_) {
    if (ef.enabled && ef.xapo && ef.xapo->kind() == DxcaXapoObject::Kind::Reverb) {
      const EfxReverbScalarParams r =
          reverbParamsToEfx(ef.xapo->reverbParams(), ef.xapo->reverbDisableLateField());
      DxcaCmdEfxEffectPayload eff{};
      eff.effectId = kXaReverbEffectId;
      eff.effectType = DXCA_EFX_EFFECT_REVERB;
      eff.density = r.density;
      eff.diffusion = r.diffusion;
      eff.gain = r.gain;
      eff.gainHf = r.gainHf;
      eff.gainLf = 1.0f;
      eff.decayTime = r.decayTime;
      eff.decayHfRatio = r.decayHfRatio;
      eff.reflectionsGain = r.reflectionsGain;
      eff.reflectionsDelay = r.reflectionsDelay;
      eff.lateReverbGain = r.lateReverbGain;
      eff.lateReverbDelay = r.lateReverbDelay;
      eff.airAbsorptionGainHf = 0.994f;
      eff.roomRolloffFactor = 0.0f;
      eff.decayHfLimit = 1u;
      winedxca_submit_packet(DXCA_CMD_EFX_EFFECT_SET, 0u, &eff, sizeof(eff), 1, nullptr);

      DxcaCmdEfxSlotPayload slot{kXaReverbAuxSlotId, kXaReverbEffectId, r.wetGain, 1u};
      winedxca_submit_packet(DXCA_CMD_EFX_SLOT_SET, 0u, &slot, sizeof(slot), 1, nullptr);
      break;
    }
  }
  for (const auto& ef : effects_) {
    if (ef.enabled && ef.xapo && ef.xapo->isUnixFxKind()) {
      FxEffectEfxMapping m = ef.xapo->fxToEfxMapping();
      m.effect.effectId = kXaFxEffectId;
      winedxca_submit_packet(DXCA_CMD_EFX_EFFECT_SET, 0u, &m.effect, sizeof(m.effect), 1, nullptr);

      DxcaCmdEfxSlotPayload slot{kXaFxAuxSlotId, kXaFxEffectId, m.wetGain, 1u};
      winedxca_submit_packet(DXCA_CMD_EFX_SLOT_SET, 0u, &slot, sizeof(slot), 1, nullptr);
      break;
    }
  }
}

inline void VoiceCore::setEffectChain(
    uint32_t count, IUnknown* const* effects, const BOOL* initialStates, const uint32_t* outChs) {
  std::vector<XaEffectSlot> oldEffects;
  {
    std::lock_guard<std::mutex> lock(mu_);
    oldEffects.swap(effects_);
    for (uint32_t i = 0u; i < count; ++i) {
      DxcaXapoObject* obj = nullptr;
      IXAPO* customXapo = nullptr;
      IXAPOParameters* customParams = nullptr;
      if (effects && effects[i]) {
        void* markerPtr = nullptr;
        if (SUCCEEDED(effects[i]->QueryInterface(kIidDxcaXapoMarker, &markerPtr)) && markerPtr) {
          obj = static_cast<DxcaXapoObject*>(markerPtr);
          obj->setOwnerEngine(engine_.hostSlot(), voiceId_);
        } else {
          if (FAILED(effects[i]->QueryInterface(kIidIXAPO, reinterpret_cast<void**>(&customXapo)))) {
            effects[i]->QueryInterface(kIidIXAPO27, reinterpret_cast<void**>(&customXapo));
          }
          if (customXapo) {
            if (FAILED(effects[i]->QueryInterface(
                    kIidIXAPOParameters, reinterpret_cast<void**>(&customParams)))) {
              effects[i]->QueryInterface(
                  kIidIXAPO27Parameters, reinterpret_cast<void**>(&customParams));
            }
          } else {
            obj = new DxcaXapoObject(DxcaXapoObject::Kind::Passthrough, GUID{});
            obj->setOwnerEngine(engine_.hostSlot(), voiceId_);
          }
        }
      }
      effects_.push_back({
          .xapo = obj,
          .customXapo = customXapo,
          .customParams = customParams,
          .enabled = initialStates ? (initialStates[i] != FALSE) : true,
          .outputChannels = outChs ? outChs[i] : inputChannels_,
      });
    }
    pushEffectsChangedLocked();
  }
  releaseEffectSlots(oldEffects);
  engine_.refreshAllVoiceRouting();
}

inline HRESULT VoiceCore::enableEffect(uint32_t idx, bool enable, uint32_t opSet) {
  if (opSet != kXaCommitNow) {
    {
      std::lock_guard<std::mutex> lock(mu_);
      if (idx >= effects_.size()) {
        return kXaErrInvalidCall;
      }
    }
    Xa2DeferredOp op{};
    op.kind = enable ? Xa2DeferredOp::Kind::EnableEffect : Xa2DeferredOp::Kind::DisableEffect;
    op.opSet = opSet;
    op.voice = this;
    op.u32Arg0 = idx;
    engine_.stageDeferredOp(std::move(op));
    return S_OK;
  }
  {
    std::lock_guard<std::mutex> lock(mu_);
    if (idx >= effects_.size()) {
      return kXaErrInvalidCall;
    }
    effects_[idx].enabled = enable;
    pushEffectsChangedLocked();
  }
  engine_.refreshAllVoiceRouting();
  return S_OK;
}

inline HRESULT VoiceCore::setEffectParameters(
    uint32_t idx, const void* params, uint32_t bytes, uint32_t opSet) {
  if (bytes > 0u && !params) {
    return E_INVALIDARG;
  }
  if (opSet != kXaCommitNow) {
    {
      std::lock_guard<std::mutex> lock(mu_);
      if (idx >= effects_.size() || (!effects_[idx].xapo && !effects_[idx].customParams)) {
        return kXaErrInvalidCall;
      }
    }
    Xa2DeferredOp op{};
    op.kind = Xa2DeferredOp::Kind::SetEffectParameters;
    op.opSet = opSet;
    op.voice = this;
    op.u32Arg0 = idx;
    if (bytes > 0u && params) {
      const auto* raw = static_cast<const uint8_t*>(params);
      op.bytes.assign(raw, raw + bytes);
    }
    engine_.stageDeferredOp(std::move(op));
    return S_OK;
  }
  DxcaXapoObject* target = nullptr;
  IXAPOParameters* customP = nullptr;
  {
    std::lock_guard<std::mutex> lock(mu_);
    if (idx >= effects_.size()) {
      return kXaErrInvalidCall;
    }
    if (effects_[idx].xapo) {
      target = effects_[idx].xapo;
      target->AddRef();
    } else if (effects_[idx].customParams) {
      customP = effects_[idx].customParams;
      customP->AddRef();
    } else {
      return kXaErrInvalidCall;
    }
  }
  if (target) {
    target->SetParameters(params, bytes);
    target->Release();
  } else if (customP) {
    customP->SetParameters(params, bytes);
    customP->Release();
  }
  {
    std::lock_guard<std::mutex> lock(mu_);
    pushEffectsChangedLocked();
  }
  engine_.refreshAllVoiceRouting();
  return S_OK;
}

inline void VoiceCore::pushEffectsChangedLocked() {
  const bool rev = reverbEnabledLocked();
  const bool fx = fxEnabledLocked();
  hasReverb_.store(rev, std::memory_order_release);
  hasFx_.store(fx, std::memory_order_release);
  if (kind_ == Kind::Mastering) {
    engine_.setMasterReverbActive(rev);
    engine_.setMasterFxActive(fx);
  }
  pushReverbToUnixLocked();
}

inline void VoiceCore::notifyMasterChanged() {
  std::lock_guard<std::mutex> lock(mu_);
  cachedRoutesToReverb_.store(routesToReverbLocked(), std::memory_order_release);
  cachedRoutesToFx_.store(routesToFxLocked(), std::memory_order_release);
  updateSelfBusGainLocked();
  if (kind_ == Kind::Submix) {
    const float selfG = selfBusGain_.load(std::memory_order_relaxed);
    float downG = 0.0f;
    if (!hasExplicitSends_) {
      downG = engine_.masterBusGain();
    } else if (!sends_.empty()) {
      for (const auto& s : sends_) {
        const auto* tgt = static_cast<const VoiceCore*>(s.targetCore);
        if (tgt) {
          downG = std::max(downG, tgt->effectiveBusGain());
        }
      }
    }
    effectiveBusGain_.store(std::clamp(selfG * downG, 0.0f, 16.0f), std::memory_order_release);
  }
  pushReverbToUnixLocked();
  pushFilterLocked();
  pushParamsLocked();
}

inline SourceVoiceCore::SourceVoiceCore(
    EngineCore& engine,
    const WAVEFORMATEX& wfx,
    uint32_t flags,
    float maxFreqRatio,
    CallbackSink* callback)
    : VoiceCore(engine, Kind::Source, wfx.nChannels, wfx.nSamplesPerSec, flags),
      fmt_(wfx),
      maxFreqRatio_(std::isfinite(maxFreqRatio) ? std::clamp(maxFreqRatio, 1.0f, 1024.0f) : 2.0f),
      callback_(callback) {
  if (wfx.nChannels == 0u || wfx.nChannels > 64u || wfx.nSamplesPerSec < 1000u ||
      wfx.nSamplesPerSec > 200000u) {
    return;
  }
  const uint16_t tag = wfx.wFormatTag;
  const uint32_t ch = std::max<uint32_t>(1u, wfx.nChannels);
  if (tag == kWaveFormatMsAdpcm) {
    isMsAdpcm_ = true;
    decodedDxcaFormat_ = (ch == 1u) ? DXCA_FMT_MONO16 : DXCA_FMT_STEREO16;
    decodedBytesPerFrame_ = static_cast<uint32_t>(std::min<uint32_t>(ch, 2u)) * 2u;
    msAdpcmCfg_.channels = static_cast<uint16_t>(std::min<uint32_t>(ch, 2u));
    msAdpcmCfg_.blockAlign = wfx.nBlockAlign;
    msAdpcmCfg_.samplesPerBlock = 0u;
    if (wfx.cbSize >= 4u) {
      const auto* extra = reinterpret_cast<const uint8_t*>(&wfx) + sizeof(WAVEFORMATEX);
      msAdpcmCfg_.samplesPerBlock = static_cast<uint16_t>(extra[0] | (extra[1] << 8));
      const uint16_t nCoef = static_cast<uint16_t>(extra[2] | (extra[3] << 8));
      if (nCoef > 0u && wfx.cbSize >= 4u + nCoef * 4u) {
        msAdpcmCoefs_.resize(nCoef);
        for (uint16_t i = 0u; i < nCoef; ++i) {
          msAdpcmCoefs_[i][0] = readLeI16(extra + 4u + i * 4u);
          msAdpcmCoefs_[i][1] = readLeI16(extra + 4u + i * 4u + 2u);
        }
        msAdpcmCfg_.coefs = msAdpcmCoefs_;
      }
    }
  } else if (tag == kWaveFormatImaAdpcm) {
    isImaAdpcm_ = true;
    decodedDxcaFormat_ = (ch == 1u) ? DXCA_FMT_MONO16 : DXCA_FMT_STEREO16;
    decodedBytesPerFrame_ = static_cast<uint32_t>(std::min<uint32_t>(ch, 2u)) * 2u;
    imaAdpcmCfg_.channels = static_cast<uint16_t>(std::min<uint32_t>(ch, 2u));
    imaAdpcmCfg_.blockAlign = wfx.nBlockAlign;
    imaAdpcmCfg_.samplesPerBlock = 0u;
    if (wfx.cbSize >= 2u) {
      const auto* extra = reinterpret_cast<const uint8_t*>(&wfx) + sizeof(WAVEFORMATEX);
      imaAdpcmCfg_.samplesPerBlock = static_cast<uint16_t>(extra[0] | (extra[1] << 8));
    }
  } else if (tag == dxca::protocol::kWaveFormatWmaAudio2 ||
             tag == dxca::protocol::kWaveFormatWmaAudio3 || parseXwmaWaveFormat(wfx, xwmaCfg_)) {
    isXwma_ = true;
    (void)parseXwmaWaveFormat(wfx, xwmaCfg_);
    decodedDxcaFormat_ = (ch == 1u) ? DXCA_FMT_MONO16 : DXCA_FMT_STEREO16;
    decodedBytesPerFrame_ = static_cast<uint32_t>(std::min<uint32_t>(ch, 2u)) * 2u;
  } else {
    bool isFloat = (tag == kWaveFormatIeeeFloat);
    if (tag == kWaveFormatExtensible && wfx.cbSize >= 22u) {
      const auto* ext = reinterpret_cast<const WAVEFORMATEXTENSIBLE*>(&wfx);
      isFloat = IsEqualGUID(ext->SubFormat, kSubformatIeeeFloat);
    }
    const uint16_t bits = wfx.wBitsPerSample > 0u ? wfx.wBitsPerSample : 16u;
    if (isFloat) {
      decodedDxcaFormat_ = (ch == 1u) ? DXCA_FMT_MONO_F32 : DXCA_FMT_STEREO_F32;
      decodedBytesPerFrame_ = static_cast<uint32_t>(std::min<uint32_t>(ch, 2u)) * 4u;
    } else if (bits == 8u) {
      decodedDxcaFormat_ = (ch == 1u) ? DXCA_FMT_MONO8 : DXCA_FMT_STEREO8;
      decodedBytesPerFrame_ = static_cast<uint32_t>(std::min<uint32_t>(ch, 2u)) * 1u;
    } else {
      decodedDxcaFormat_ = (ch == 1u) ? DXCA_FMT_MONO16 : DXCA_FMT_STEREO16;
      decodedBytesPerFrame_ = static_cast<uint32_t>(std::min<uint32_t>(ch, 2u)) * 2u;
    }
  }

  queueShadow_.reset();
  queueShadow_.setBytesPerFrame(decodedBytesPerFrame_);

  voiceId_ = engine_.allocVoiceId(filterId_);
  if (voiceId_ != 0u) {
    winedxca_submit_packet(DXCA_CMD_VOICE_CREATE, voiceId_, nullptr, 0u, 1, nullptr);
    cursorSlot_ = winedxca_get_cursor_slot(voiceId_);
    engine_.registerVoice(this);
    engine_.registerSourceVoice(this);
    std::lock_guard<std::mutex> lock(mu_);
    pushParamsLocked();
    pushFilterLocked();
  }
}

inline SourceVoiceCore::~SourceVoiceCore() {
  engine_.unregisterSourceVoice(this);
  if (voiceId_ != 0u) {
    std::lock_guard<std::mutex> lock(mu_);
    winedxca_submit_packet(DXCA_CMD_VOICE_STOP, voiceId_, nullptr, 0u, 1, nullptr);
    drainPendingDeletesLocked();
    std::vector<XaCallbackEvent> dropEvents;
    std::vector<uint32_t> dropBufIds;
    queueShadow_.flushWithBufferIds(dropEvents, dropBufIds);
    for (const uint32_t bufId : dropBufIds) {
      releaseBufferLocked(bufId);
    }
    winedxca_submit_packet(DXCA_CMD_VOICE_DELETE, voiceId_, nullptr, 0u, 1, nullptr);
    engine_.freeVoiceId(voiceId_, filterId_);
    voiceId_ = 0u;
    filterId_ = 0u;
  }
}

inline void SourceVoiceCore::releaseBufferLocked(uint32_t bufferId) {
  if (bufferId != 0u) {
    DxcaCmdBufferDeletePayload del{bufferId, 0u};
    winedxca_submit_packet(DXCA_CMD_BUFFER_DELETE, 0u, &del, sizeof(del), 1, nullptr);
    engine_.freeBufferId(bufferId);
  }
}

inline void SourceVoiceCore::drainPendingDeletesLocked() {
  for (const uint32_t bufId : pendingDeletes_) {
    releaseBufferLocked(bufId);
  }
  pendingDeletes_.clear();
}

inline void SourceVoiceCore::pushParamsLocked() {
  if (voiceId_ == 0u) {
    return;
  }
  float matGain = volume_;
  float pan = 0.0f;
  if (!matrix_.empty()) {
    computeMatrixGainPan(matrixSrcCh_, matrixDstCh_, matrix_.data(), volume_, matGain, pan);
  }
  float chAvg = 1.0f;
  if (!channelVolumes_.empty()) {
    float s = 0.0f;
    for (float c : channelVolumes_) {
      s += c;
    }
    chAvg = s / static_cast<float>(channelVolumes_.size());
  }
  const uint32_t masterGainMilli =
      static_cast<uint32_t>(std::lround(std::clamp(engine_.masterBusGain(), 0.0f, 16.0f) * 1000.0f));
  uint32_t maxSendGainMilli = 0u;
  uint32_t sendCount = 0u;
  for (const auto& s : sends_) {
    const auto* tgt = static_cast<const VoiceCore*>(s.targetCore);
    if (tgt) {
      // tgt->effectiveBusGain() already cascades arbitrary-depth Submix chains down to Master.
      const uint32_t gMilli = static_cast<uint32_t>(
          std::lround(std::clamp(tgt->effectiveBusGain(), 0.0f, 16.0f) * 1000.0f));
      if (gMilli > maxSendGainMilli) {
        maxSendGainMilli = gMilli;
      }
      ++sendCount;
    }
  }
  const uint32_t busGainMilli = dxca::generated::frontend_math::xa2ResolveBusGainMilli(
      hasExplicitSends_, sendCount, maxSendGainMilli, false, masterGainMilli);
  const float busCascade = static_cast<float>(busGainMilli) * 0.001f;
  DxcaCmdVoiceParamsPayload vp{};
  vp.gain = std::clamp(std::fabs(matGain * chAvg * busCascade), 0.0f, 16.0f);
  vp.minGain = 0.0f;
  vp.maxGain = 16.0f;
  vp.pitch = std::clamp(freqRatio_, kXaMinFreqRatio, maxFreqRatio_);
  vp.refDist = 1.0f;
  vp.maxDist = 1.0e6f;
  vp.rolloff = 0.0f;
  vp.sourceRelative = 1u;
  vp.pan = std::clamp(pan, -1.0f, 1.0f);
  vp.paramMask = kXaVParamGain | kXaVParamPitch | kXaVParamRefDist | kXaVParamMaxDist |
                 kXaVParamRolloff | kXaVParamSourceRel | kXaVParamPan |
                 DXCA_VPARAM_MIN_GAIN | DXCA_VPARAM_MAX_GAIN;
  winedxca_submit_packet(DXCA_CMD_VOICE_SET_PARAMS, voiceId_, &vp, sizeof(vp), 0, nullptr);
}

inline void SourceVoiceCore::pushFilterLocked() {
  if (voiceId_ == 0u) {
    return;
  }
  Xa2BatchGuard batch;
  const EfxFilterScalarParams f =
      filterParamsToEfx(static_cast<XaFilterType>(filter_.type), filter_.frequency, filter_.oneOverQ);
  DxcaCmdVoiceEfxPayload vefx{};
  if (f.filterType == DXCA_EFX_FILTER_LOWPASS && f.gainLf >= 0.999f) {
    // Per-voice inline LPF (flat Q): works for all 64 voices without global filter-ID aliasing.
    vefx.directFilterId = 0u;
    vefx.inlineFilterFlags |= 1u;
    vefx.directInlineGain = f.gain;
    vefx.directInlineGainHf = f.gainHf;
  } else if (f.filterType != 0u && filterId_ != 0u) {
    DxcaCmdEfxFilterPayload fp{};
    fp.filterId = filterId_;
    fp.filterType = f.filterType;
    fp.gain = f.gain;
    fp.gainHf = f.gainHf;
    fp.gainLf = f.gainLf;
    winedxca_submit_packet(DXCA_CMD_EFX_FILTER_SET, 0u, &fp, sizeof(fp), 0, nullptr);
    vefx.directFilterId = filterId_;
  } else if (f.filterType == DXCA_EFX_FILTER_LOWPASS || f.filterType == DXCA_EFX_FILTER_LOWPASS_1P) {
    // Overflow fallback for voices 17..64: still apply per-voice inline LPF instead of dropping!
    vefx.directFilterId = 0u;
    vefx.inlineFilterFlags |= 1u;
    vefx.directInlineGain = f.gain;
    vefx.directInlineGainHf = f.gainHf;
  } else {
    vefx.directFilterId = 0u;
  }

  const bool mutedByEmptySends = (hasExplicitSends_ && sends_.empty()) || tailMuteAux_;
  const bool attachReverb =
      !mutedByEmptySends &&
      (reverbEnabledLocked() || cachedRoutesToReverb_.load(std::memory_order_acquire) ||
       engine_.anyReverbActive());
  const bool attachFx =
      !mutedByEmptySends &&
      (fxEnabledLocked() || cachedRoutesToFx_.load(std::memory_order_acquire) ||
       engine_.anyFxActive());
  vefx.auxSlotId[0] = attachReverb ? kXaReverbAuxSlotId : 0u;
  vefx.auxSlotId[1] = attachFx ? kXaFxAuxSlotId : 0u;
  // Apply per-send SetOutputFilterParameters to aux send inline filters (reverb/FX wet buses).
  for (const auto& r : outputRoutes_) {
    if (!r.hasFilter || !r.dst) {
      continue;
    }
    const EfxFilterScalarParams rf =
        filterParamsToEfx(static_cast<XaFilterType>(r.filter.type), r.filter.frequency, r.filter.oneOverQ);
    if (rf.filterType == 0u) {
      continue;
    }
    if (attachReverb && (r.dst->hasReverb() || r.dst->routesToReverbLocked())) {
      vefx.inlineFilterFlags |= (1u << 1u);
      vefx.auxInlineGain[0] = rf.gain;
      vefx.auxInlineGainHf[0] = rf.gainHf;
    }
    if (attachFx && (r.dst->hasFx() || r.dst->routesToFxLocked())) {
      vefx.inlineFilterFlags |= (1u << 2u);
      vefx.auxInlineGain[1] = rf.gain;
      vefx.auxInlineGainHf[1] = rf.gainHf;
    }
  }
  vefx.updateMask = kXaVefxDirectFilter | kXaVefxAuxSend | DXCA_VEFX_INLINE_FILTERS;
  winedxca_submit_packet(DXCA_CMD_VOICE_SET_EFX, voiceId_, &vefx, sizeof(vefx), 0, nullptr);
}

inline HRESULT SourceVoiceCore::start(uint32_t opSet) {
  if (opSet != kXaCommitNow) {
    if (voiceId_ == 0u) {
      return kXaErrInvalidCall;
    }
    Xa2DeferredOp op{};
    op.kind = Xa2DeferredOp::Kind::Start;
    op.opSet = opSet;
    op.voice = this;
    engine_.stageDeferredOp(std::move(op));
    return S_OK;
  }
  std::lock_guard<std::mutex> lock(mu_);
  if (voiceId_ == 0u) {
    return kXaErrInvalidCall;
  }
  Xa2BatchGuard batch;
  if (tailMuteAux_) {
    tailMuteAux_ = false;
    pushFilterLocked();
  }
  playing_ = true;
  discontinuity_ = dxca::generated::frontend_math::stepXa2Discontinuity(discontinuity_, 3u);
  if (engine_.isRunning()) {
    winedxca_submit_packet(DXCA_CMD_VOICE_PLAY, voiceId_, nullptr, 0u, 1, nullptr);
  }
  return S_OK;
}

inline void SourceVoiceCore::pauseForEngineStop() {
  std::lock_guard<std::mutex> lock(mu_);
  if (voiceId_ != 0u && playing_) {
    winedxca_submit_packet(DXCA_CMD_VOICE_PAUSE, voiceId_, nullptr, 0u, 1, nullptr);
  }
}

inline void SourceVoiceCore::resumeForEngineStart() {
  std::lock_guard<std::mutex> lock(mu_);
  if (voiceId_ != 0u && playing_) {
    winedxca_submit_packet(DXCA_CMD_VOICE_PLAY, voiceId_, nullptr, 0u, 1, nullptr);
  }
}

inline HRESULT SourceVoiceCore::stop(uint32_t flags, uint32_t opSet) {
  if (opSet != kXaCommitNow) {
    if (voiceId_ == 0u) {
      return kXaErrInvalidCall;
    }
    Xa2DeferredOp op{};
    op.kind = Xa2DeferredOp::Kind::Stop;
    op.opSet = opSet;
    op.voice = this;
    op.u32Arg0 = flags;
    engine_.stageDeferredOp(std::move(op));
    return S_OK;
  }
  std::lock_guard<std::mutex> lock(mu_);
  if (voiceId_ == 0u) {
    return kXaErrInvalidCall;
  }
  Xa2BatchGuard batch;
  (void)readCursorSamplesLocked();
  playing_ = false;
  // XAUDIO2_PLAY_TAILS: stop dry source consumption while letting wet aux/reverb tails ring out.
  // Stop(0): immediately detach aux sends as well as pausing source input.
  const bool playTails = (flags & kXaVoicePlayTails) != 0u;
  if (!playTails && !tailMuteAux_) {
    tailMuteAux_ = true;
    pushFilterLocked();
  }
  winedxca_submit_packet(DXCA_CMD_VOICE_PAUSE, voiceId_, nullptr, 0u, 1, nullptr);
  return S_OK;
}

inline HRESULT SourceVoiceCore::discontinuity() {
  std::lock_guard<std::mutex> lock(mu_);
  discontinuity_ = dxca::generated::frontend_math::stepXa2Discontinuity(discontinuity_, 0u);
  return S_OK;
}

inline HRESULT SourceVoiceCore::exitLoop(uint32_t opSet) {
  if (opSet != kXaCommitNow) {
    Xa2DeferredOp op{};
    op.kind = Xa2DeferredOp::Kind::ExitLoop;
    op.opSet = opSet;
    op.voice = this;
    engine_.stageDeferredOp(std::move(op));
    return S_OK;
  }
  std::lock_guard<std::mutex> lock(mu_);
  queueShadow_.clearHeadLoopCount();
  if (voiceId_ != 0u) {
    DxcaCmdVoiceParamsPayload vp{};
    vp.looping = 0u;
    vp.paramMask = DXCA_VPARAM_LOOPING;
    winedxca_submit_packet(DXCA_CMD_VOICE_SET_PARAMS, voiceId_, &vp, sizeof(vp), 0, nullptr);
  }
  return S_OK;
}

inline HRESULT SourceVoiceCore::setFrequencyRatio(float ratio, uint32_t opSet) {
  if ((creationFlags_ & kXaVoiceNoPitch) != 0u && ratio != 1.0f) {
    return kXaErrInvalidCall;
  }
  if (!std::isfinite(ratio) || ratio < kXaMinFreqRatio || ratio > maxFreqRatio_) {
    return kXaErrInvalidCall;
  }
  if (opSet != kXaCommitNow) {
    Xa2DeferredOp op{};
    op.kind = Xa2DeferredOp::Kind::SetFrequencyRatio;
    op.opSet = opSet;
    op.voice = this;
    op.fArg0 = ratio;
    engine_.stageDeferredOp(std::move(op));
    return S_OK;
  }
  std::lock_guard<std::mutex> lock(mu_);
  freqRatio_ = ratio;
  pushParamsLocked();
  return S_OK;
}

inline float SourceVoiceCore::getFrequencyRatio() const {
  std::lock_guard<std::mutex> lock(mu_);
  return freqRatio_;
}

inline HRESULT SourceVoiceCore::setSourceSampleRate(uint32_t newRate) {
  if (newRate < 1000u || newRate > 200000u) {
    return kXaErrInvalidCall;
  }
  std::lock_guard<std::mutex> lock(mu_);
  if ((creationFlags_ & 0x0004u) != 0u || queueShadow_.buffersQueued() > 0u) {
    return kXaErrInvalidCall;
  }
  inputSampleRate_ = newRate;
  return S_OK;
}

inline HRESULT SourceVoiceCore::submitBuffer(
    uint32_t xaFlags,
    uint32_t audioBytes,
    const uint8_t* audioData,
    uint32_t playBegin,
    uint32_t playLength,
    uint32_t loopBegin,
    uint32_t loopLength,
    uint32_t loopCount,
    void* context,
    const XwmaBufferMeta* wmaMeta) {
  if (voiceId_ == 0u || (!audioData && audioBytes > 0u)) {
    return kXaErrInvalidCall;
  }
  const std::span<const uint8_t> rawSpan(audioData, audioBytes);
  std::vector<int16_t> adpcmDecoded;
  const uint8_t* pcmPtr = audioData;
  uint32_t pcmBytes = audioBytes;
  uint32_t srcChannels = std::max<uint32_t>(1u, fmt_.nChannels);
  uint32_t srcBytesPerFrame = fmt_.nBlockAlign;

  if (isMsAdpcm_) {
    if (!decodeMsAdpcmToS16(rawSpan, msAdpcmCfg_, adpcmDecoded)) {
      return kXaErrInvalidCall;
    }
    pcmPtr = reinterpret_cast<const uint8_t*>(adpcmDecoded.data());
    pcmBytes = static_cast<uint32_t>(adpcmDecoded.size() * sizeof(int16_t));
    srcChannels = msAdpcmCfg_.channels;
    srcBytesPerFrame = srcChannels * 2u;
  } else if (isImaAdpcm_) {
    if (!decodeImaAdpcmToS16(rawSpan, imaAdpcmCfg_, adpcmDecoded)) {
      return kXaErrInvalidCall;
    }
    pcmPtr = reinterpret_cast<const uint8_t*>(adpcmDecoded.data());
    pcmBytes = static_cast<uint32_t>(adpcmDecoded.size() * sizeof(int16_t));
    srcChannels = imaAdpcmCfg_.channels;
    srcBytesPerFrame = srcChannels * 2u;
  } else if (isXwma_) {
    if (!wmaMeta || !decodeXwmaToS16(rawSpan, xwmaCfg_, *wmaMeta, adpcmDecoded)) {
      return kXaErrInvalidCall;
    }
    pcmPtr = reinterpret_cast<const uint8_t*>(adpcmDecoded.data());
    pcmBytes = static_cast<uint32_t>(adpcmDecoded.size() * sizeof(int16_t));
    srcChannels = xwmaCfg_.channels;
    srcBytesPerFrame = srcChannels * 2u;
  } else if (srcBytesPerFrame == 0u) {
    const uint16_t bits = fmt_.wBitsPerSample > 0u ? fmt_.wBitsPerSample : 16u;
    srcBytesPerFrame = srcChannels * (bits / 8u);
  }

  const uint32_t totalFrames = srcBytesPerFrame > 0u ? (pcmBytes / srcBytesPerFrame) : 0u;
  if (playBegin > totalFrames ||
      (playLength > 0u && (static_cast<uint64_t>(playBegin) + playLength > totalFrames))) {
    return kXaErrInvalidCall;
  }
  const uint32_t startFrame = playBegin;
  const uint32_t availFrames = totalFrames - startFrame;
  const uint32_t effPlayFrames = (playLength > 0u) ? playLength : availFrames;
  if (loopCount > 254u && loopCount != 255u && loopCount != 0xFFFFFFFFu) {
    return kXaErrInvalidCall;
  }
  if (loopCount > 0u) {
    if (loopBegin < startFrame || loopBegin > startFrame + effPlayFrames ||
        (loopLength > 0u && (static_cast<uint64_t>(loopBegin) + loopLength > totalFrames))) {
      return kXaErrInvalidCall;
    }
  }

  // Downmix >2ch or convert >16-bit integer PCM to stereo/mono S16/F32/U8 compatible with MixerRt.
  std::vector<uint8_t> uploadVec;
  const uint8_t* uploadPtr = pcmPtr + static_cast<size_t>(startFrame) * srcBytesPerFrame;
  const uint64_t uploadBytes64 =
      static_cast<uint64_t>(effPlayFrames) * static_cast<uint64_t>(decodedBytesPerFrame_);
  if (uploadBytes64 > 64ull * 1024ull * 1024ull) {
    return kXaErrInvalidCall;
  }
  uint32_t uploadBytes = static_cast<uint32_t>(uploadBytes64);

  const bool isSrcFloat =
      !isMsAdpcm_ && !isImaAdpcm_ && !isXwma_ &&
      (decodedDxcaFormat_ == DXCA_FMT_MONO_F32 || decodedDxcaFormat_ == DXCA_FMT_STEREO_F32);
  const uint16_t srcBits =
      (isMsAdpcm_ || isImaAdpcm_ || isXwma_) ? 16u : (fmt_.wBitsPerSample > 0u ? fmt_.wBitsPerSample : 16u);
  const bool directCompatible = (srcChannels <= 2u) &&
                                (isMsAdpcm_ || isImaAdpcm_ || isXwma_ || isSrcFloat ||
                                 srcBits == 8u || srcBits == 16u);
  if (!directCompatible && srcBytesPerFrame > 0u && effPlayFrames > 0u) {
    const uint16_t dstCh = (srcChannels == 1u) ? 1u : 2u;
    const uint32_t dstFrameBytes = decodedBytesPerFrame_;
    uploadBytes = effPlayFrames * dstFrameBytes;
    uploadVec.resize(uploadBytes);
    auto readSampleS16 = [srcBits](const uint8_t* p, uint32_t chIdx) noexcept -> int16_t {
      if (srcBits == 24u) {
        const uint8_t* q = p + chIdx * 3u;
        int32_t v = static_cast<int32_t>(q[0]) | (static_cast<int32_t>(q[1]) << 8) |
                    (static_cast<int32_t>(q[2]) << 16);
        if (v & 0x800000) v |= ~0xFFFFFF;
        return static_cast<int16_t>(v >> 8);
      }
      if (srcBits == 32u) {
        int32_t v = 0;
        std::memcpy(&v, p + chIdx * 4u, sizeof(int32_t));
        return static_cast<int16_t>(v >> 16);
      }
      if (srcBits == 8u) {
        return static_cast<int16_t>((static_cast<int32_t>(p[chIdx]) - 128) << 8);
      }
      int16_t v = 0;
      std::memcpy(&v, p + chIdx * 2u, sizeof(int16_t));
      return v;
    };
    auto downmixToStereo = [](const float* src, uint32_t ch, float& outL, float& outR) noexcept {
      // Peak-safe ITU-R BS.775 stereo fold-down via Lean SpatialAndCoreAudio::lookupDownmixWeights.
      const auto w = dxca::generated::spatial_ca::lookupDownmixWeights(ch);
      const float wFront = static_cast<float>(static_cast<double>(w.frontNano) * 1.0e-9);
      const float wCenter = static_cast<float>(static_cast<double>(w.centerNano) * 1.0e-9);
      const float wLfe = static_cast<float>(static_cast<double>(w.lfeNano) * 1.0e-9);
      const float wRear = static_cast<float>(static_cast<double>(w.rearNano) * 1.0e-9);
      const float wSide = static_cast<float>(static_cast<double>(w.sideNano) * 1.0e-9);
      const float wBackC = static_cast<float>(static_cast<double>(w.backCenterNano) * 1.0e-9);
      float l = 0.0f;
      float r = 0.0f;
      if (ch == 4u) {
        l = src[0] * wFront + src[2] * wRear;
        r = src[1] * wFront + src[3] * wRear;
      } else if (ch == 6u) {
        const float c = src[2] * wCenter + src[3] * wLfe;
        l = src[0] * wFront + c + src[4] * wRear;
        r = src[1] * wFront + c + src[5] * wRear;
      } else if (ch == 7u) {
        const float c = src[2] * wCenter + src[3] * wLfe + src[6] * wBackC;
        l = src[0] * wFront + c + src[4] * wSide;
        r = src[1] * wFront + c + src[5] * wSide;
      } else if (ch >= 8u) {
        const float c = src[2] * wCenter + src[3] * wLfe;
        l = src[0] * wFront + c + src[4] * wRear + src[6] * wSide;
        r = src[1] * wFront + c + src[5] * wRear + src[7] * wSide;
      } else if (ch == 5u) {
        const float c = src[2] * 0.29289322f;
        l = src[0] * 0.41421356f + c + src[3] * 0.29289322f;
        r = src[1] * 0.41421356f + c + src[4] * 0.29289322f;
      } else if (ch == 3u) {
        const float c = src[2] * 0.41421356f;
        l = src[0] * 0.58578644f + c;
        r = src[1] * 0.58578644f + c;
      } else {
        l = src[0];
        r = (ch >= 2u) ? src[1] : src[0];
      }
      outL = std::clamp(l, -1.0f, 1.0f);
      outR = std::clamp(r, -1.0f, 1.0f);
    };
    std::array<float, 16u> chTmp{};
    const uint32_t clampedSrcCh = std::min<uint32_t>(srcChannels, 16u);
    for (uint32_t f = 0u; f < effPlayFrames; ++f) {
      const uint8_t* frameSrc = pcmPtr + static_cast<size_t>(startFrame + f) * srcBytesPerFrame;
      if (decodedDxcaFormat_ == DXCA_FMT_STEREO_F32 || decodedDxcaFormat_ == DXCA_FMT_MONO_F32) {
        auto* dst = reinterpret_cast<float*>(uploadVec.data()) + f * dstCh;
        const auto* src = reinterpret_cast<const float*>(frameSrc);
        if (srcChannels > 2u && dstCh == 2u) {
          downmixToStereo(src, clampedSrcCh, dst[0], dst[1]);
        } else {
          for (uint16_t c = 0u; c < dstCh; ++c) {
            dst[c] = src[c];
          }
        }
      } else if (decodedDxcaFormat_ == DXCA_FMT_STEREO8 || decodedDxcaFormat_ == DXCA_FMT_MONO8) {
        uint8_t* dst = uploadVec.data() + f * dstCh;
        if (srcChannels > 2u && dstCh == 2u) {
          for (uint32_t c = 0u; c < clampedSrcCh; ++c) {
            chTmp[c] = (static_cast<float>(frameSrc[c]) - 128.0f) / 128.0f;
          }
          float l = 0.0f, r = 0.0f;
          downmixToStereo(chTmp.data(), clampedSrcCh, l, r);
          dst[0] = static_cast<uint8_t>(std::clamp(std::lround(l * 127.0f) + 128l, 0l, 255l));
          dst[1] = static_cast<uint8_t>(std::clamp(std::lround(r * 127.0f) + 128l, 0l, 255l));
        } else {
          for (uint16_t c = 0u; c < dstCh; ++c) {
            dst[c] = frameSrc[c];
          }
        }
      } else {
        auto* dst = reinterpret_cast<int16_t*>(uploadVec.data()) + f * dstCh;
        if (srcChannels > 2u && dstCh == 2u) {
          for (uint32_t c = 0u; c < clampedSrcCh; ++c) {
            chTmp[c] = static_cast<float>(readSampleS16(frameSrc, c)) / 32768.0f;
          }
          float l = 0.0f, r = 0.0f;
          downmixToStereo(chTmp.data(), clampedSrcCh, l, r);
          dst[0] = static_cast<int16_t>(std::clamp(std::lround(l * 32767.0f), -32768l, 32767l));
          dst[1] = static_cast<int16_t>(std::clamp(std::lround(r * 32767.0f), -32768l, 32767l));
        } else {
          for (uint16_t c = 0u; c < dstCh; ++c) {
            dst[c] = readSampleS16(frameSrc, c);
          }
        }
      }
    }
    uploadPtr = uploadVec.data();
  }

  // Formally proved loop expansion plan (`DxcaCore.FrontendProtocols.computeXa2LoopPlan`):
  // builds `[intro][loop * reps][outro]` and handles `LoopLength == 0` (loop to end).
  const uint32_t safeLoopStart = std::min(loopBegin, startFrame + effPlayFrames);
  const uint32_t relLoopStart = safeLoopStart >= startFrame ? (safeLoopStart - startFrame) : 0u;
  const auto loopPlan = dxca::generated::frontend_math::computeXa2LoopPlan(
      effPlayFrames, relLoopStart, loopLength, loopCount);
  const bool infiniteLoop = loopPlan.hasLoop && loopPlan.infinite;
  std::vector<uint8_t> loopExpanded;
  uint64_t totalQueuedFrames = effPlayFrames;
  if (loopPlan.hasLoop && !loopPlan.infinite && loopPlan.loopFrames > 0u &&
      loopPlan.loopReps > 0u) {
    const size_t introBytes = static_cast<size_t>(loopPlan.introFrames) * decodedBytesPerFrame_;
    const size_t loopStartBytes = static_cast<size_t>(loopPlan.loopStart) * decodedBytesPerFrame_;
    const size_t loopBytes = static_cast<size_t>(loopPlan.loopFrames) * decodedBytesPerFrame_;
    const size_t outroStartBytes = static_cast<size_t>(loopPlan.outroStart) * decodedBytesPerFrame_;
    const size_t outroBytes = static_cast<size_t>(loopPlan.outroFrames) * decodedBytesPerFrame_;
    constexpr uint64_t kMaxExpandedBytes = 64ull * 1024ull * 1024ull;
    const uint64_t fixedBytes = introBytes + outroBytes;
    const uint64_t maxRepsByMem =
        (loopBytes > 0u && kMaxExpandedBytes > fixedBytes)
            ? ((kMaxExpandedBytes - fixedBytes) / loopBytes)
            : 1u;
    const uint64_t effReps = std::max<uint64_t>(1u, std::min<uint64_t>(loopPlan.loopReps, maxRepsByMem));
    const uint64_t expandedFrames =
        loopPlan.introFrames + loopPlan.loopFrames * effReps + loopPlan.outroFrames;
    const uint64_t expandedBytes64 = expandedFrames * decodedBytesPerFrame_;
    if (expandedBytes64 <= kMaxExpandedBytes) {
      loopExpanded.reserve(static_cast<size_t>(expandedBytes64));
      if (introBytes > 0u) {
        loopExpanded.insert(loopExpanded.end(), uploadPtr, uploadPtr + introBytes);
      }
      const uint8_t* loopSrc = uploadPtr + loopStartBytes;
      for (uint64_t r = 0u; r < effReps; ++r) {
        loopExpanded.insert(loopExpanded.end(), loopSrc, loopSrc + loopBytes);
      }
      if (outroBytes > 0u) {
        loopExpanded.insert(loopExpanded.end(), uploadPtr + outroStartBytes,
                            uploadPtr + outroStartBytes + outroBytes);
      }
      uploadPtr = loopExpanded.data();
      uploadBytes = static_cast<uint32_t>(loopExpanded.size());
      totalQueuedFrames = expandedFrames;
    }
  }

  // Apply any enabled custom (non-built-in) IXAPO processors and VolumeMeter XAPOs on the chain.
  std::vector<IXAPO*> customChain;
  std::vector<DxcaXapoObject*> volumeMeters;
  {
    std::vector<const VoiceCore*> visited;
    collectCustomXapos(customChain, visited);
    visited.clear();
    collectVolumeMeters(volumeMeters, visited);
  }
  std::vector<uint8_t> customProcessedVec;
  if ((!customChain.empty() || !volumeMeters.empty()) && uploadBytes > 0u &&
      decodedBytesPerFrame_ > 0u) {
    const uint32_t procCh =
        (decodedDxcaFormat_ == DXCA_FMT_MONO8 || decodedDxcaFormat_ == DXCA_FMT_MONO16 ||
         decodedDxcaFormat_ == DXCA_FMT_MONO_F32)
            ? 1u
            : 2u;
    const uint32_t procFrames = uploadBytes / decodedBytesPerFrame_;
    if (procFrames > 0u) {
      std::vector<float> fBuf(static_cast<size_t>(procFrames) * procCh, 0.0f);
      const size_t totalSamp = fBuf.size();
      if (decodedDxcaFormat_ == DXCA_FMT_MONO_F32 || decodedDxcaFormat_ == DXCA_FMT_STEREO_F32) {
        std::memcpy(fBuf.data(), uploadPtr, totalSamp * sizeof(float));
      } else if (decodedDxcaFormat_ == DXCA_FMT_MONO8 || decodedDxcaFormat_ == DXCA_FMT_STEREO8) {
        for (size_t i = 0; i < totalSamp; ++i) {
          fBuf[i] = (static_cast<float>(uploadPtr[i]) - 128.0f) / 128.0f;
        }
      } else {
        const auto* s16 = reinterpret_cast<const int16_t*>(uploadPtr);
        for (size_t i = 0; i < totalSamp; ++i) {
          fBuf[i] = static_cast<float>(s16[i]) / 32768.0f;
        }
      }

      if (!customChain.empty()) {
        WAVEFORMATEX wfxFloat{};
        wfxFloat.wFormatTag = kWaveFormatIeeeFloat;
        wfxFloat.nChannels = static_cast<WORD>(procCh);
        wfxFloat.nSamplesPerSec = inputSampleRate_;
        wfxFloat.wBitsPerSample = 32u;
        wfxFloat.nBlockAlign = static_cast<WORD>(procCh * sizeof(float));
        wfxFloat.nAvgBytesPerSec = inputSampleRate_ * wfxFloat.nBlockAlign;

        for (IXAPO* xapo : customChain) {
          XAPO_REGISTRATION_PROPERTIES* regProps = nullptr;
          bool inPlace = true;
          if (SUCCEEDED(xapo->GetRegistrationProperties(&regProps)) && regProps) {
            inPlace = (regProps->Flags &
                       (XAPO_FLAG_INPLACE_SUPPORTED | XAPO_FLAG_INPLACE_REQUIRED)) != 0u;
            CoTaskMemFree(regProps);
          }
          XAPO_LOCKFORPROCESS_BUFFER_PARAMETERS lp{&wfxFloat, procFrames};
          if (SUCCEEDED(xapo->LockForProcess(1u, &lp, 1u, &lp))) {
            std::vector<float> outScratch;
            XAPO_PROCESS_BUFFER_PARAMETERS inP{fBuf.data(), XAPO_BUFFER_VALID, procFrames};
            XAPO_PROCESS_BUFFER_PARAMETERS outP{};
            if (inPlace) {
              outP = {fBuf.data(), XAPO_BUFFER_VALID, procFrames};
            } else {
              outScratch = fBuf;
              outP = {outScratch.data(), XAPO_BUFFER_VALID, procFrames};
            }
            xapo->Process(1u, &inP, 1u, &outP, TRUE);
            xapo->UnlockForProcess();
            if (outP.BufferFlags == XAPO_BUFFER_SILENT) {
              std::fill(fBuf.begin(), fBuf.end(), 0.0f);
            } else if (!inPlace) {
              fBuf.swap(outScratch);
            }
          }
        }

        customProcessedVec.resize(uploadBytes);
        if (decodedDxcaFormat_ == DXCA_FMT_MONO_F32 || decodedDxcaFormat_ == DXCA_FMT_STEREO_F32) {
          std::memcpy(customProcessedVec.data(), fBuf.data(), totalSamp * sizeof(float));
        } else if (decodedDxcaFormat_ == DXCA_FMT_MONO8 || decodedDxcaFormat_ == DXCA_FMT_STEREO8) {
          for (size_t i = 0; i < totalSamp; ++i) {
            const long v = std::lround(std::clamp(fBuf[i], -1.0f, 1.0f) * 127.0f) + 128l;
            customProcessedVec[i] = static_cast<uint8_t>(std::clamp(v, 0l, 255l));
          }
        } else {
          auto* d16 = reinterpret_cast<int16_t*>(customProcessedVec.data());
          for (size_t i = 0; i < totalSamp; ++i) {
            const long v = std::lround(std::clamp(fBuf[i], -1.0f, 1.0f) * 32767.0f);
            d16[i] = static_cast<int16_t>(std::clamp(v, -32768l, 32767l));
          }
        }
        uploadPtr = customProcessedVec.data();
      }
      for (DxcaXapoObject* vm : volumeMeters) {
        vm->observeVolumeMeterSamples(fBuf.data(), totalSamp);
      }
    }
  }
  for (IXAPO* xapo : customChain) {
    xapo->Release();
  }
  for (DxcaXapoObject* vm : volumeMeters) {
    vm->Release();
  }

  CallbackSink* sink = nullptr;
  std::shared_ptr<std::atomic<bool>> alive;
  std::vector<XaCallbackEvent> completedEvents;
  bool queueFull = false;
  {
    std::lock_guard<std::mutex> lock(mu_);
    advanceQueueLocked(completedEvents);
    drainPendingDeletesLocked();
    sink = callback_;
    alive = aliveFlag_;
    queueFull = (queueShadow_.buffersQueued() >= kMaxQueuedBuffers);
  }
  if (sink && alive && !completedEvents.empty()) {
    for (const auto& ev : completedEvents) {
      if (!alive->load(std::memory_order_acquire)) {
        break;
      }
      switch (ev.kind) {
        case XaCallbackEvent::Kind::BufferStart:
          sink->onBufferStart(reinterpret_cast<void*>(ev.context));
          break;
        case XaCallbackEvent::Kind::LoopEnd:
          sink->onLoopEnd(reinterpret_cast<void*>(ev.context));
          break;
        case XaCallbackEvent::Kind::BufferEnd:
          sink->onBufferEnd(reinterpret_cast<void*>(ev.context));
          break;
        case XaCallbackEvent::Kind::StreamEnd:
          sink->onStreamEnd();
          break;
      }
    }
  }
  if (!alive || !alive->load(std::memory_order_acquire)) {
    return S_OK;
  }
  if (queueFull) {
    return kXaErrInvalidCall;
  }

  std::lock_guard<std::mutex> lock(mu_);
  if (queueShadow_.buffersQueued() >= kMaxQueuedBuffers) {
    return kXaErrInvalidCall;
  }
  const uint32_t bufferId = engine_.allocBufferId();
  if (bufferId == 0u) {
    return E_OUTOFMEMORY;
  }

  uint32_t poolOffset = 0u;
  if (uploadBytes > 0u && winedxca_alloc_pcm_slice(uploadBytes, 16u, &poolOffset)) {
    uint8_t* dst = winedxca_pcm_pool_base() + poolOffset;
    std::memcpy(dst, uploadPtr, uploadBytes);
    DxcaCmdBufferDataPayload bp{};
    bp.bufferId = bufferId;
    bp.format = decodedDxcaFormat_;
    bp.sampleRate = inputSampleRate_;
    bp.poolOffset = poolOffset;
    bp.byteLength = uploadBytes;
    if (!winedxca_submit_packet(DXCA_CMD_BUFFER_DATA, 0u, &bp, sizeof(bp), 1, nullptr)) {
      winedxca_upload_buffer_sync(bufferId, decodedDxcaFormat_, inputSampleRate_, uploadPtr, uploadBytes);
    }
  } else {
    static const uint8_t kSilent[8] = {};
    const uint8_t* safePtr = (uploadBytes > 0u && uploadPtr) ? uploadPtr : kSilent;
    const uint32_t safeLen = uploadBytes > 0u ? uploadBytes : decodedBytesPerFrame_;
    winedxca_upload_buffer_sync(bufferId, decodedDxcaFormat_, inputSampleRate_, safePtr, safeLen);
  }

  const uint32_t qSeq = ++nextQueueSeq_;
  discontinuity_ = dxca::generated::frontend_math::stepXa2Discontinuity(discontinuity_, 1u);
  queueShadow_.enqueue({
      .context = reinterpret_cast<uintptr_t>(context),
      .decodedFrames = totalQueuedFrames,
      .decodedBytes = uploadBytes,
      .effectiveFrames = totalQueuedFrames,
      .endOfStream = (xaFlags & 0x0040u) != 0u,  // XAUDIO2_END_OF_STREAM
      .loopCount = loopCount,
      .bufferId = bufferId,
  });

  Xa2BatchGuard batch;
  DxcaCmdVoiceBufferPayload q{bufferId, qSeq};
  winedxca_submit_packet(DXCA_CMD_VOICE_QUEUE_BUFFER, voiceId_, &q, sizeof(q), 1, nullptr);
  if (infiniteLoop) {
    DxcaCmdVoiceParamsPayload vp{};
    vp.looping = 1u;
    vp.paramMask = DXCA_VPARAM_LOOPING;
    winedxca_submit_packet(DXCA_CMD_VOICE_SET_PARAMS, voiceId_, &vp, sizeof(vp), 0, nullptr);
  }
  if (playing_ && engine_.isRunning()) {
    winedxca_submit_packet(DXCA_CMD_VOICE_PLAY, voiceId_, nullptr, 0u, 1, nullptr);
  }
  return S_OK;
}

inline HRESULT SourceVoiceCore::flushBuffers() {
  CallbackSink* sink = nullptr;
  std::shared_ptr<std::atomic<bool>> alive;
  std::vector<XaCallbackEvent> events;
  {
    std::lock_guard<std::mutex> lock(mu_);
    if (voiceId_ == 0u) {
      return kXaErrInvalidCall;
    }
    Xa2BatchGuard batch;
    (void)readCursorSamplesLocked();
    winedxca_submit_packet(DXCA_CMD_VOICE_STOP, voiceId_, nullptr, 0u, 1, nullptr);
    DxcaCmdVoiceParamsPayload vp{};
    vp.looping = 0u;
    vp.paramMask = DXCA_VPARAM_LOOPING;
    winedxca_submit_packet(DXCA_CMD_VOICE_SET_PARAMS, voiceId_, &vp, sizeof(vp), 0, nullptr);
    // XAudio2 spec: FlushSourceBuffers preserves the voice's started/stopped state (`playing_`)
    // so subsequent SubmitSourceBuffer() immediately plays if Start() was already called.
    discontinuity_ = dxca::generated::frontend_math::stepXa2Discontinuity(discontinuity_, 2u);
    drainPendingDeletesLocked();
    std::vector<uint32_t> flushedIds;
    queueShadow_.flushWithBufferIds(events, flushedIds);
    queueShadow_.syncProcessedWatermark(nextQueueSeq_);
    for (const uint32_t bufId : flushedIds) {
      releaseBufferLocked(bufId);
    }
    sink = callback_;
    alive = aliveFlag_;
  }
  if (sink && alive) {
    for (const auto& ev : events) {
      if (!alive->load(std::memory_order_acquire)) {
        break;
      }
      if (ev.kind == XaCallbackEvent::Kind::BufferEnd) {
        sink->onBufferEnd(reinterpret_cast<void*>(ev.context));
      }
    }
  }
  return S_OK;
}

inline bool SourceVoiceCore::readCursorSnapshotLocked(uint32_t& outProc,
                                                      uint64_t& outPlayBytes,
                                                      uint32_t& outState) const noexcept {
  if (!cursorSlot_) {
    return false;
  }
  // Bounded epoch-stability snapshot prevents torn (buffersProcessed, playByteOffset, voiceState) reads.
  for (uint32_t attempt = 0u; attempt < 4u; ++attempt) {
    const uint64_t ep0 = __atomic_load_n(&cursorSlot_->completedRenderEpoch, __ATOMIC_ACQUIRE);
    const uint32_t proc = __atomic_load_n(&cursorSlot_->buffersProcessed, __ATOMIC_RELAXED);
    const uint64_t playBytes = __atomic_load_n(&cursorSlot_->playByteOffset, __ATOMIC_RELAXED);
    const uint32_t state = __atomic_load_n(&cursorSlot_->voiceState, __ATOMIC_RELAXED);
    std::atomic_thread_fence(std::memory_order_acquire);
    const uint64_t ep1 = __atomic_load_n(&cursorSlot_->completedRenderEpoch, __ATOMIC_ACQUIRE);
    outProc = proc;
    outPlayBytes = playBytes;
    outState = state;
    if (ep0 == ep1) {
      return true;
    }
  }
  return true;
}

inline void SourceVoiceCore::advanceQueueLocked(std::vector<XaCallbackEvent>& outEvents) {
  if (!cursorSlot_ || queueShadow_.buffersQueued() == 0u) {
    return;
  }
  uint32_t rawProc = 0u;
  uint64_t playBytes = 0u;
  uint32_t state = 0u;
  if (!readCursorSnapshotLocked(rawProc, playBytes, state)) {
    return;
  }
  queueShadow_.advanceByProcessed(rawProc, state == DXCA_VOICE_PLAYING, outEvents, pendingDeletes_);
  highWaterSamplesPlayed_ = std::max(highWaterSamplesPlayed_, queueShadow_.baseCompletedSamples());
}

inline uint64_t SourceVoiceCore::readCursorSamplesLocked() const {
  if (!cursorSlot_ || queueShadow_.buffersQueued() == 0u) {
    highWaterSamplesPlayed_ = std::max(highWaterSamplesPlayed_, queueShadow_.baseCompletedSamples());
    return highWaterSamplesPlayed_;
  }
  uint32_t rawProc = 0u;
  uint64_t playBytes = 0u;
  uint32_t state = 0u;
  if (!readCursorSnapshotLocked(rawProc, playBytes, state)) {
    return highWaterSamplesPlayed_;
  }
  uint64_t candidate = queueShadow_.baseCompletedSamples();
  if (state == DXCA_VOICE_PLAYING || state == DXCA_VOICE_PAUSED) {
    const uint64_t inFlightFrames =
        decodedBytesPerFrame_ > 0u ? (playBytes / decodedBytesPerFrame_) : 0u;
    candidate += std::min(inFlightFrames, queueShadow_.headEffectiveFrames());
  }
  highWaterSamplesPlayed_ = std::max(highWaterSamplesPlayed_, candidate);
  return highWaterSamplesPlayed_;
}

inline void SourceVoiceCore::getStateZeroSyscall(
    uint32_t flags, void** outContext, uint32_t* outQueued, uint64_t* outSamples) {
  std::vector<XaCallbackEvent> events;
  CallbackSink* sink = nullptr;
  std::shared_ptr<std::atomic<bool>> alive;
  {
    std::lock_guard<std::mutex> lock(mu_);
    advanceQueueLocked(events);
    if (outContext) {
      *outContext = reinterpret_cast<void*>(queueShadow_.currentBufferContext());
    }
    if (outQueued) {
      *outQueued = queueShadow_.buffersQueued();
    }
    if (outSamples) {
      const bool omitSamples = (flags & 0x0100u) != 0u;  // XAUDIO2_VOICE_NOSAMPLESPLAYED
      *outSamples = omitSamples ? 0u : readCursorSamplesLocked();
    }
    sink = callback_;
    alive = aliveFlag_;
  }
  if (sink && alive && !events.empty()) {
    for (const auto& ev : events) {
      if (!alive->load(std::memory_order_acquire)) {
        break;
      }
      if (ev.kind == XaCallbackEvent::Kind::BufferStart) {
        sink->onBufferStart(reinterpret_cast<void*>(ev.context));
      } else if (ev.kind == XaCallbackEvent::Kind::LoopEnd) {
        sink->onLoopEnd(reinterpret_cast<void*>(ev.context));
      } else if (ev.kind == XaCallbackEvent::Kind::BufferEnd) {
        sink->onBufferEnd(reinterpret_cast<void*>(ev.context));
      } else if (ev.kind == XaCallbackEvent::Kind::StreamEnd) {
        sink->onStreamEnd();
      }
    }
  }
}

inline void SourceVoiceCore::pollCallbacks(std::vector<XaCallbackEvent>& eventsOut,
                                           CallbackSink*& sinkOut,
                                           uint32_t& bytesRequiredOut,
                                           std::shared_ptr<std::atomic<bool>>& aliveOut) {
  eventsOut.clear();
  bytesRequiredOut = 0u;
  std::lock_guard<std::mutex> lock(mu_);
  advanceQueueLocked(eventsOut);
  drainPendingDeletesLocked();
  if (playing_ && !discontinuity_ && queueShadow_.buffersQueued() <= 1u) {
    const uint32_t quantumFrames = std::max<uint32_t>(inputSampleRate_ / 100u, 64u);
    bytesRequiredOut = quantumFrames * std::max<uint32_t>(decodedBytesPerFrame_, 2u);
  }
  sinkOut = callback_;
  aliveOut = aliveFlag_;
}

inline bool EngineCore::init() {
  std::lock_guard<std::mutex> lock(mu_);
  if (initialized_) {
    return true;
  }
  if (!winedxca_session_open()) {
    return false;
  }
  initialized_ = true;
  running_.store(true, std::memory_order_release);
  stopEvent_.store(CreateEventW(nullptr, TRUE, FALSE, nullptr), std::memory_order_release);
  watcherThread_ = CreateThread(nullptr, 0, watcherThreadProc, this, 0, nullptr);
  return true;
}

inline void EngineCore::shutdown() {
  HANDLE th = nullptr;
  HANDLE ev = nullptr;
  {
    std::lock_guard<std::mutex> lock(mu_);
    if (!initialized_) {
      return;
    }
    initialized_ = false;
    th = watcherThread_;
    ev = stopEvent_.exchange(nullptr, std::memory_order_acq_rel);
    watcherThread_ = nullptr;
  }
  if (ev) {
    SetEvent(ev);
  }
  if (th) {
    WaitForSingleObject(th, INFINITE);
    CloseHandle(th);
  }
  if (ev) {
    CloseHandle(ev);
  }
  winedxca_session_close();
}

inline uint32_t EngineCore::allocVoiceId(uint32_t& outFilterId) {
  return Xa2GlobalIdPool::instance().allocVoiceId(outFilterId);
}

inline void EngineCore::freeVoiceId(uint32_t voiceId, uint32_t filterId) {
  Xa2GlobalIdPool::instance().freeVoiceId(voiceId, filterId);
}

inline bool EngineCore::isRegisteredVoice(const VoiceCore* v) const {
  std::lock_guard<std::mutex> lock(mu_);
  return std::find(allVoices_.begin(), allVoices_.end(), v) != allVoices_.end();
}

inline uint32_t EngineCore::allocBufferId() {
  return Xa2GlobalIdPool::instance().allocBufferId();
}

inline void EngineCore::freeBufferId(uint32_t bufferId) {
  Xa2GlobalIdPool::instance().freeBufferId(bufferId);
}

inline void EngineCore::stageDeferredOp(Xa2DeferredOp op) {
  std::lock_guard<std::mutex> lock(mu_);
  const auto st = stepXa2OpSet(!deferredOps_.empty(), "StageOp");
  if (!st.publishesLive) {
    deferredOps_.push_back(std::move(op));
  }
}

inline void EngineCore::pruneDeferredOpsForVoice(const VoiceCore* v) {
  std::lock_guard<std::mutex> lock(mu_);
  const auto st = stepXa2OpSet(!deferredOps_.empty(), "VoiceDestroy");
  if (st.clearsStaged) {
    deferredOps_.erase(
        std::remove_if(deferredOps_.begin(), deferredOps_.end(),
                       [v](const Xa2DeferredOp& op) {
                         return op.voice == v || op.dstVoice == v;
                       }),
        deferredOps_.end());
  }
}

inline HRESULT EngineCore::commitChanges(uint32_t opSet) {
  std::lock_guard<std::recursive_mutex> gLock(lifecycleMu_);
  std::vector<Xa2DeferredOp> toRun;
  {
    std::lock_guard<std::mutex> lock(mu_);
    const char* evt = (opSet == kXaCommitAll) ? "CommitAll" : "CommitMatch";
    const auto st = stepXa2OpSet(!deferredOps_.empty(), evt);
    if (!st.publishesLive) {
      return S_OK;
    }
    std::vector<Xa2DeferredOp> keep;
    keep.reserve(deferredOps_.size());
    for (auto& op : deferredOps_) {
      if (opSet == kXaCommitAll || op.opSet == opSet) {
        toRun.push_back(std::move(op));
      } else {
        keep.push_back(std::move(op));
      }
    }
    deferredOps_.swap(keep);
  }
  if (toRun.empty()) {
    return S_OK;
  }
  // Wrap the entire OperationSet commit in a single atomic DXCA_CMD_BATCH_BEGIN..END
  // transaction so AUHAL IOProc renders all committed changes on the same audio quantum.
  Xa2BatchGuard batch;
  for (const auto& op : toRun) {
    if (!op.voice || !isRegisteredVoice(op.voice)) {
      continue;
    }
    if (op.dstVoice && !isRegisteredVoice(op.dstVoice)) {
      continue;
    }
    switch (op.kind) {
      case Xa2DeferredOp::Kind::Start:
        if (op.voice->kind() == VoiceCore::Kind::Source) {
          static_cast<SourceVoiceCore*>(op.voice)->start(kXaCommitNow);
        }
        break;
      case Xa2DeferredOp::Kind::Stop:
        if (op.voice->kind() == VoiceCore::Kind::Source) {
          static_cast<SourceVoiceCore*>(op.voice)->stop(op.u32Arg0, kXaCommitNow);
        }
        break;
      case Xa2DeferredOp::Kind::ExitLoop:
        if (op.voice->kind() == VoiceCore::Kind::Source) {
          static_cast<SourceVoiceCore*>(op.voice)->exitLoop(kXaCommitNow);
        }
        break;
      case Xa2DeferredOp::Kind::SetVolume:
        op.voice->setVolume(op.fArg0, kXaCommitNow);
        break;
      case Xa2DeferredOp::Kind::SetChannelVolumes:
        op.voice->setChannelVolumes(op.u32Arg0, op.floats.empty() ? nullptr : op.floats.data(),
                                    kXaCommitNow);
        break;
      case Xa2DeferredOp::Kind::SetOutputMatrix:
        op.voice->setOutputMatrix(op.dstVoice, op.u32Arg0, op.u32Arg1,
                                  op.floats.empty() ? nullptr : op.floats.data(), kXaCommitNow);
        break;
      case Xa2DeferredOp::Kind::SetFilter:
        op.voice->setFilter(op.u32Arg0, op.fArg0, op.fArg1, kXaCommitNow);
        break;
      case Xa2DeferredOp::Kind::SetOutputFilter:
        op.voice->setOutputFilter(op.dstVoice, op.u32Arg0, op.fArg0, op.fArg1, kXaCommitNow);
        break;
      case Xa2DeferredOp::Kind::SetFrequencyRatio:
        if (op.voice->kind() == VoiceCore::Kind::Source) {
          static_cast<SourceVoiceCore*>(op.voice)->setFrequencyRatio(op.fArg0, kXaCommitNow);
        }
        break;
      case Xa2DeferredOp::Kind::EnableEffect:
        op.voice->enableEffect(op.u32Arg0, true, kXaCommitNow);
        break;
      case Xa2DeferredOp::Kind::DisableEffect:
        op.voice->enableEffect(op.u32Arg0, false, kXaCommitNow);
        break;
      case Xa2DeferredOp::Kind::SetEffectParameters:
        op.voice->setEffectParameters(op.u32Arg0, op.bytes.empty() ? nullptr : op.bytes.data(),
                                      static_cast<uint32_t>(op.bytes.size()), kXaCommitNow);
        break;
    }
  }
  return S_OK;
}

inline void EngineCore::registerSourceVoice(SourceVoiceCore* v) {
  std::lock_guard<std::recursive_mutex> gLock(lifecycleMu_);
  std::lock_guard<std::mutex> lock(mu_);
  sourceVoices_.push_back(v);
}

inline void EngineCore::unregisterSourceVoice(SourceVoiceCore* v) {
  if (v) {
    v->markDead();
  }
  std::lock_guard<std::recursive_mutex> cbLock(callbackDispatchMu_);
  std::lock_guard<std::recursive_mutex> gLock(lifecycleMu_);
  std::lock_guard<std::mutex> lock(mu_);
  sourceVoices_.erase(std::remove(sourceVoices_.begin(), sourceVoices_.end(), v), sourceVoices_.end());
}

inline void EngineCore::registerVoice(VoiceCore* v) {
  std::lock_guard<std::recursive_mutex> gLock(lifecycleMu_);
  std::lock_guard<std::mutex> lock(mu_);
  allVoices_.push_back(v);
}

inline void EngineCore::unregisterVoice(VoiceCore* v) {
  std::lock_guard<std::recursive_mutex> gLock(lifecycleMu_);
  pruneDeferredOpsForVoice(v);
  std::vector<VoiceCore*> remaining;
  {
    std::lock_guard<std::mutex> lock(mu_);
    allVoices_.erase(std::remove(allVoices_.begin(), allVoices_.end(), v), allVoices_.end());
    if (masteringVoice_ == v) {
      masteringVoice_ = nullptr;
    }
    remaining = allVoices_;
  }
  for (VoiceCore* other : remaining) {
    if (other) {
      other->detachSendTarget(v);
    }
  }
  if (!remaining.empty()) {
    refreshAllVoiceRouting();
  }
}

inline void EngineCore::registerMasteringVoice(VoiceCore* v, uint32_t ch, uint32_t rate) {
  std::lock_guard<std::recursive_mutex> gLock(lifecycleMu_);
  std::lock_guard<std::mutex> lock(mu_);
  masteringVoice_ = v;
  masterChannels_.store(std::max(1u, ch), std::memory_order_relaxed);
  masterSampleRate_.store(std::max(1000u, rate), std::memory_order_relaxed);
}

inline void EngineCore::unregisterMasteringVoice(VoiceCore* v) {
  std::lock_guard<std::recursive_mutex> gLock(lifecycleMu_);
  std::lock_guard<std::mutex> lock(mu_);
  if (masteringVoice_ == v) {
    masteringVoice_ = nullptr;
    masterReverbActive_.store(false, std::memory_order_release);
    masterFxActive_.store(false, std::memory_order_release);
    masterBusGain_.store(1.0f, std::memory_order_release);
  }
}

inline void EngineCore::refreshAllVoiceRouting() {
  std::lock_guard<std::recursive_mutex> gLock(lifecycleMu_);
  std::vector<VoiceCore*> snapshot;
  {
    std::lock_guard<std::mutex> lock(mu_);
    snapshot = allVoices_;
  }
  // Propagate transitive reverb/FX flags and multi-hop Submix effectiveBusGain across
  // arbitrary DAG depth (bounded by |V| passes since XAudio2VoiceGraph enforces strict stage DAG)
  // in strict LockHierarchy order (lifecycleMu_ -> VoiceCore::mu_).
  const size_t maxPasses = std::max<size_t>(1u, std::min<size_t>(snapshot.size(), 64u));
  std::vector<float> prevGains(snapshot.size(), -1.0f);
  std::vector<uint8_t> prevFlags(snapshot.size(), 0xFFu);
  for (size_t pass = 0u; pass < maxPasses; ++pass) {
    bool changed = false;
    for (size_t i = 0u; i < snapshot.size(); ++i) {
      VoiceCore* v = snapshot[i];
      if (!v) continue;
      v->notifyMasterChanged();
      const float g = v->effectiveBusGain();
      const uint8_t fl = (v->hasReverb() ? 1u : 0u) | (v->hasFx() ? 2u : 0u);
      if (std::fabs(g - prevGains[i]) > 1e-6f || fl != prevFlags[i]) {
        prevGains[i] = g;
        prevFlags[i] = fl;
        changed = true;
      }
    }
    if (!changed && pass > 0u) {
      break;
    }
  }
}

inline void EngineCore::startEngine() {
  running_.store(true, std::memory_order_release);
  std::lock_guard<std::recursive_mutex> gLock(lifecycleMu_);
  std::vector<SourceVoiceCore*> snapshot;
  {
    std::lock_guard<std::mutex> lock(mu_);
    snapshot = sourceVoices_;
  }
  for (SourceVoiceCore* v : snapshot) {
    if (v) v->resumeForEngineStart();
  }
}

inline void EngineCore::stopEngine() {
  running_.store(false, std::memory_order_release);
  std::lock_guard<std::recursive_mutex> gLock(lifecycleMu_);
  std::vector<SourceVoiceCore*> snapshot;
  {
    std::lock_guard<std::mutex> lock(mu_);
    snapshot = sourceVoices_;
  }
  for (SourceVoiceCore* v : snapshot) {
    if (v) v->pauseForEngineStop();
  }
}

inline void EngineCore::getPerformanceCounts(uint32_t& activeSrc,
                                             uint32_t& totalSrc,
                                             uint32_t& activeSubmix,
                                             uint32_t& latencySamples) const {
  std::lock_guard<std::recursive_mutex> gLock(lifecycleMu_);
  std::vector<SourceVoiceCore*> srcs;
  std::vector<VoiceCore*> all;
  {
    std::lock_guard<std::mutex> lock(mu_);
    srcs = sourceVoices_;
    all = allVoices_;
  }
  totalSrc = static_cast<uint32_t>(srcs.size());
  activeSrc = 0u;
  for (SourceVoiceCore* v : srcs) {
    if (v && v->isPlaying()) ++activeSrc;
  }
  activeSubmix = 0u;
  for (VoiceCore* v : all) {
    if (v && v->kind() == VoiceCore::Kind::Submix) ++activeSubmix;
  }
  const uint32_t sr = masterSampleRate_.load(std::memory_order_relaxed);
  latencySamples = std::max<uint32_t>(sr / 100u, 64u);
}

inline DWORD WINAPI EngineCore::watcherThreadProc(LPVOID param) {
  auto* self = static_cast<EngineCore*>(param);
  for (;;) {
    HANDLE ev = self->stopEvent_.load(std::memory_order_acquire);
    if (!ev || WaitForSingleObject(ev, 5) != WAIT_TIMEOUT) {
      break;
    }
    if (self->running_.load(std::memory_order_acquire)) {
      self->runWatcherTick();
    }
  }
  return 0;
}

inline void EngineCore::runWatcherTick() {
  struct PendingBatch {
    SourceVoiceCore::CallbackSink* sink = nullptr;
    std::shared_ptr<std::atomic<bool>> alive;
    uint32_t bytesRequired = 0u;
    std::vector<XaCallbackEvent> events;
  };
  // Hold callbackDispatchMu_ (rank 4, recursive for re-entrant DestroyVoice/Unregister)
  // so cross-thread teardown waits until callbacks finish without holding lifecycleMu_/mu_.
  std::lock_guard<std::recursive_mutex> cbLock(callbackDispatchMu_);
  std::vector<EngineCallbackSink*> engCbs;
  std::vector<PendingBatch> batches;
  {
    std::lock_guard<std::recursive_mutex> gLock(lifecycleMu_);
    std::vector<SourceVoiceCore*> voices;
    {
      std::lock_guard<std::mutex> lock(mu_);
      voices = sourceVoices_;
      engCbs = engineCallbacks_;
    }
    for (SourceVoiceCore* v : voices) {
      if (!v) {
        continue;
      }
      PendingBatch batch{};
      v->pollCallbacks(batch.events, batch.sink, batch.bytesRequired, batch.alive);
      if (batch.sink && batch.alive && batch.alive->load(std::memory_order_acquire)) {
        batches.push_back(std::move(batch));
      }
    }
  }
  auto isEngCbAlive = [this](EngineCallbackSink* cb) -> bool {
    std::lock_guard<std::mutex> lock(mu_);
    return std::find(engineCallbacks_.begin(), engineCallbacks_.end(), cb) != engineCallbacks_.end();
  };
  for (EngineCallbackSink* ecb : engCbs) {
    if (ecb && isEngCbAlive(ecb)) {
      ecb->onProcessingPassStart();
    }
  }
  for (const auto& batch : batches) {
    if (!batch.sink || !batch.alive || !batch.alive->load(std::memory_order_acquire)) {
      continue;
    }
    batch.sink->onVoiceProcessingPassStart(batch.bytesRequired);
    for (const auto& ev : batch.events) {
      if (!batch.alive->load(std::memory_order_acquire)) {
        break;
      }
      if (ev.kind == XaCallbackEvent::Kind::BufferStart) {
        batch.sink->onBufferStart(reinterpret_cast<void*>(ev.context));
      } else if (ev.kind == XaCallbackEvent::Kind::LoopEnd) {
        batch.sink->onLoopEnd(reinterpret_cast<void*>(ev.context));
      } else if (ev.kind == XaCallbackEvent::Kind::BufferEnd) {
        batch.sink->onBufferEnd(reinterpret_cast<void*>(ev.context));
      } else if (ev.kind == XaCallbackEvent::Kind::StreamEnd) {
        batch.sink->onStreamEnd();
      }
    }
    if (batch.alive->load(std::memory_order_acquire)) {
      batch.sink->onVoiceProcessingPassEnd();
    }
  }
  for (EngineCallbackSink* ecb : engCbs) {
    if (ecb && isEngCbAlive(ecb)) {
      ecb->onProcessingPassEnd();
    }
  }
}

}  // namespace dxca::xaudio2
