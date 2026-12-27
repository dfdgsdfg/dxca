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
#include <type_traits>
#include <variant>
#include <vector>

#include "generated/id_space.generated.hpp"
#include "generated/xa2_guards.generated.hpp"
#include "dxca/id_space.h"
#include "dxca/overloaded.hpp"
#include "protocol/wire_validate.hpp"
#include "dxca/shared_planes.h"
#include "winedxca_pe.h"
#include "dxca_xapo.hpp"
#include "xaudio2_math.hpp"
#include "xwma_decoder.hpp"

namespace dxca::xaudio2 {

inline constexpr uint32_t kXaVoiceIdBase = DXCA_XAUDIO2_VOICE_BASE;
inline constexpr uint32_t kXaVoiceIdCount = DXCA_XAUDIO2_VOICE_COUNT;
inline constexpr uint32_t kXaBufferIdBase = DXCA_XAUDIO2_BUFFER_BASE;
inline constexpr uint32_t kXaBufferIdCount = DXCA_XAUDIO2_BUFFER_COUNT;
inline constexpr size_t kMaxQueuedBuffers =
    64u;  // XAUDIO2_MAX_QUEUED_BUFFERS (< MixerRt::kMaxVoiceQueue)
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
class Xa2BatchGuard {
public:
  Xa2BatchGuard() {
    if (depth_ == 0u) {
      winedxca_submit_packet(DXCA_CMD_BATCH_BEGIN, 0u, nullptr, 0u, 0, nullptr);
      active_ = true;
    }
    ++depth_;
  }
  ~Xa2BatchGuard() {
    --depth_;
    if (active_) {
      winedxca_submit_packet(DXCA_CMD_BATCH_END, 0u, nullptr, 0u, 1, nullptr);
    }
  }
  Xa2BatchGuard(const Xa2BatchGuard&) = delete;
  Xa2BatchGuard& operator=(const Xa2BatchGuard&) = delete;

private:
  static inline thread_local uint32_t depth_ = 0u;
  bool active_ = false;
};

// Process-global XAudio2 voice/filter/buffer ID allocator so multiple IXAudio2 instances
// in the same Wine process never collide inside winedxca.so's shared MixerRt tables.
class Xa2GlobalIdPool {
public:
  static Xa2GlobalIdPool& instance();

  uint32_t allocVoiceId() {
    dxca::protocol::ScopedHierarchicalLock lock(mu_, dxca::protocol::LockLevel::Xapo);
    for (uint32_t i = 0u; i < kXaVoiceIdCount; ++i) {
      if (!usedVoices_[i]) {
        usedVoices_[i] = true;
        return dxca::generated::id_space::slotLeaseId(true, i, kXaVoiceIdBase, kXaVoiceIdCount);
      }
    }
    return 0u;
  }

  void freeVoiceId(uint32_t voiceId) {
    dxca::protocol::ScopedHierarchicalLock lock(mu_, dxca::protocol::LockLevel::Xapo);
    if (voiceId >= kXaVoiceIdBase && voiceId < kXaVoiceIdBase + kXaVoiceIdCount) {
      usedVoices_[voiceId - kXaVoiceIdBase] = false;
    }
  }

  uint32_t allocFilterId() {
    dxca::protocol::ScopedHierarchicalLock lock(mu_, dxca::protocol::LockLevel::Xapo);
    for (uint32_t f = 0u; f < kXaFilterIdCount; ++f) {
      if (!usedFilters_[f]) {
        usedFilters_[f] = true;
        return dxca::generated::id_space::slotLeaseId(true, f, kXaFilterIdBase, kXaFilterIdCount);
      }
    }
    return 0u;
  }

  void freeFilterId(uint32_t filterId) {
    dxca::protocol::ScopedHierarchicalLock lock(mu_, dxca::protocol::LockLevel::Xapo);
    if (filterId >= kXaFilterIdBase && filterId < kXaFilterIdBase + kXaFilterIdCount) {
      usedFilters_[filterId - kXaFilterIdBase] = false;
    }
  }

  uint64_t nextPlaySerial() noexcept {
    return playSerial_.fetch_add(1u, std::memory_order_relaxed) + 1u;
  }

  uint32_t allocBufferId() {
    dxca::protocol::ScopedHierarchicalLock lock(mu_, dxca::protocol::LockLevel::Xapo);
    for (uint32_t k = 0u; k < kXaBufferIdCount; ++k) {
      const uint32_t idx = (nextBufSearch_ + k) % kXaBufferIdCount;
      if (!usedBuffers_[idx]) {
        usedBuffers_[idx] = true;
        nextBufSearch_ = (idx + 1u) % kXaBufferIdCount;
        return dxca::generated::id_space::slotLeaseId(true, idx, kXaBufferIdBase, kXaBufferIdCount);
      }
    }
    return 0u;
  }

  void freeBufferId(uint32_t bufferId) {
    dxca::protocol::ScopedHierarchicalLock lock(mu_, dxca::protocol::LockLevel::Xapo);
    if (bufferId >= kXaBufferIdBase && bufferId < kXaBufferIdBase + kXaBufferIdCount) {
      usedBuffers_[bufferId - kXaBufferIdBase] = false;
    }
  }

private:
  std::mutex mu_;
  std::atomic<uint64_t> playSerial_{0u};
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
  struct Start {};
  struct Stop {
    uint32_t flags = 0u;
  };
  struct ExitLoop {};
  struct SetVolume {
    float volume = 1.0f;
  };
  struct SetChannelVolumes {
    uint32_t channels = 0u;
    std::vector<float> volumes{};
  };
  struct SetOutputMatrix {
    const VoiceCore* dstVoice = nullptr;
    uint32_t srcCh = 0u;
    uint32_t dstCh = 0u;
    std::vector<float> matrix{};
  };
  struct SetFilter {
    uint32_t type = 0u;
    float frequency = 1.0f;
    float oneOverQ = 1.0f;
  };
  struct SetOutputFilter {
    const VoiceCore* dstVoice = nullptr;
    uint32_t type = 0u;
    float frequency = 1.0f;
    float oneOverQ = 1.0f;
  };
  struct SetFrequencyRatio {
    float ratio = 1.0f;
  };
  struct SetEffectEnabled {
    uint32_t effectIndex = 0u;
    bool enabled = true;
  };
  struct SetEffectParameters {
    uint32_t effectIndex = 0u;
    std::vector<uint8_t> bytes{};
  };

  using Payload =
      std::variant<Start, Stop, ExitLoop, SetVolume, SetChannelVolumes, SetOutputMatrix, SetFilter,
                   SetOutputFilter, SetFrequencyRatio, SetEffectEnabled, SetEffectParameters>;
  static_assert(std::is_nothrow_move_constructible_v<Payload>);

  uint32_t opSet = 0u;
  VoiceCore* voice = nullptr;
  Payload payload{Start{}};

  const VoiceCore* destinationVoice() const noexcept {
    return std::visit(dxca::Overloaded{
                          [](const Start&) -> const VoiceCore* { return nullptr; },
                          [](const Stop&) -> const VoiceCore* { return nullptr; },
                          [](const ExitLoop&) -> const VoiceCore* { return nullptr; },
                          [](const SetVolume&) -> const VoiceCore* { return nullptr; },
                          [](const SetChannelVolumes&) -> const VoiceCore* { return nullptr; },
                          [](const SetOutputMatrix& p) -> const VoiceCore* { return p.dstVoice; },
                          [](const SetFilter&) -> const VoiceCore* { return nullptr; },
                          [](const SetOutputFilter& p) -> const VoiceCore* { return p.dstVoice; },
                          [](const SetFrequencyRatio&) -> const VoiceCore* { return nullptr; },
                          [](const SetEffectEnabled&) -> const VoiceCore* { return nullptr; },
                          [](const SetEffectParameters&) -> const VoiceCore* { return nullptr; },
                      },
                      payload);
  }
};

class VoiceCore {
public:
  enum class Kind {
    Source,
    Submix,
    Mastering,
  };

  VoiceCore(EngineCore& engine, Kind kind, uint32_t inputChannels, uint32_t inputSampleRate,
            uint32_t flags, uint32_t processingStage = 0u)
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

  bool reverbEnabledLocked() const DXCA_REQUIRES(mu_) {
    for (const auto& ef : effects_) {
      if (ef.enabled && ef.xapo && ef.xapo->isReverbKind()) {
        return true;
      }
    }
    return false;
  }
  bool fxEnabledLocked() const DXCA_REQUIRES(mu_) {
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
  float effectiveBusGain() const noexcept {
    return effectiveBusGain_.load(std::memory_order_acquire);
  }

  bool routesToReverbLocked(uint32_t depth = 0u) const DXCA_REQUIRES(mu_);
  bool routesToFxLocked(uint32_t depth = 0u) const DXCA_REQUIRES(mu_);
  void collectCustomXapos(std::vector<IXAPO*>& out, std::vector<const VoiceCore*>& visited,
                          uint32_t depth = 0u) const;
  void collectVolumeMeters(std::vector<DxcaXapoObject*>& out,
                           std::vector<const VoiceCore*>& visited, uint32_t depth = 0u) const;
  void pushReverbToUnixLocked() DXCA_REQUIRES(mu_);

  void setVolume(float vol, uint32_t opSet = kXaCommitNow);
  float getVolume() const {
    dxca::protocol::ScopedHierarchicalLock lock(mu_, dxca::protocol::LockLevel::Voice);
    return volume_;
  }
  void setChannelVolumes(uint32_t channels, const float* vols, uint32_t opSet = kXaCommitNow);
  void getChannelVolumes(uint32_t channels, float* vols) const {
    if (!vols) {
      return;
    }
    dxca::protocol::ScopedHierarchicalLock lock(mu_, dxca::protocol::LockLevel::Voice);
    for (uint32_t i = 0u; i < channels; ++i) {
      vols[i] = i < channelVolumes_.size() ? channelVolumes_[i] : 1.0f;
    }
  }
  void setOutputMatrix(const VoiceCore* dst, uint32_t srcCh, uint32_t dstCh, const float* mat,
                       uint32_t opSet = kXaCommitNow);
  void setOutputMatrix(uint32_t srcCh, uint32_t dstCh, const float* mat) {
    setOutputMatrix(nullptr, srcCh, dstCh, mat, kXaCommitNow);
  }
  void getOutputMatrix(const VoiceCore* dst, uint32_t srcCh, uint32_t dstCh, float* mat) const {
    if (!mat) {
      return;
    }
    dxca::protocol::ScopedHierarchicalLock lock(mu_, dxca::protocol::LockLevel::Voice);
    const std::vector<float>* srcVec = &matrix_;
    for (const auto& r : outputRoutes_) {
      if (r.dst == dst) {
        srcVec = &r.mat;
        break;
      }
    }
    const size_t total = static_cast<size_t>(srcCh) * dstCh;
    for (size_t i = 0u; i < total; ++i) {
      if (i < srcVec->size()) {
        mat[i] = (*srcVec)[i];
      } else if (srcCh == 1u) {
        mat[i] = 1.0f;
      } else {
        const size_t d = i / srcCh;
        const size_t s = i % srcCh;
        mat[i] = (d == s) ? 1.0f : 0.0f;
      }
    }
  }
  void getOutputMatrix(uint32_t srcCh, uint32_t dstCh, float* mat) const {
    getOutputMatrix(nullptr, srcCh, dstCh, mat);
  }

  void setFilter(uint32_t type, float freq, float oneOverQ, uint32_t opSet = kXaCommitNow);
  XaFilterState getFilter() const {
    dxca::protocol::ScopedHierarchicalLock lock(mu_, dxca::protocol::LockLevel::Voice);
    return filter_;
  }
  void setOutputFilter(const VoiceCore* dst, uint32_t type, float freq, float oneOverQ,
                       uint32_t opSet = kXaCommitNow);
  XaFilterState getOutputFilter(const VoiceCore* dst) const {
    dxca::protocol::ScopedHierarchicalLock lock(mu_, dxca::protocol::LockLevel::Voice);
    for (const auto& r : outputRoutes_) {
      if (r.dst == dst && r.hasFilter) {
        return r.filter;
      }
    }
    return filter_;
  }

  void setEffectChain(uint32_t count, IUnknown* const* effects, const BOOL* initialStates,
                      const uint32_t* outChs);
  HRESULT enableEffect(uint32_t idx, bool enable, uint32_t opSet = kXaCommitNow);
  bool getEffectState(uint32_t idx) const {
    dxca::protocol::ScopedHierarchicalLock lock(mu_, dxca::protocol::LockLevel::Voice);
    return idx < effects_.size() ? effects_[idx].enabled : false;
  }
  HRESULT setEffectParameters(uint32_t idx, const void* params, uint32_t bytes,
                              uint32_t opSet = kXaCommitNow);

  HRESULT getEffectParameters(uint32_t idx, void* params, uint32_t bytes) const {
    IXAPOParameters* customP = nullptr;
    {
      dxca::protocol::ScopedHierarchicalLock lock(mu_, dxca::protocol::LockLevel::Voice);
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
  bool routesToReverbCached() const noexcept {
    return cachedRoutesToReverb_.load(std::memory_order_acquire);
  }
  bool routesToFxCached() const noexcept {
    return cachedRoutesToFx_.load(std::memory_order_acquire);
  }

  bool hasSendTarget(const VoiceCore* target) const {
    dxca::protocol::ScopedHierarchicalLock lock(mu_, dxca::protocol::LockLevel::Voice);
    for (const auto& s : sends_) {
      if (s.targetCore == target) return true;
    }
    for (const auto& r : outputRoutes_) {
      if (r.dst == target) return true;
    }
    return false;
  }

  void detachSendTarget(const VoiceCore* dying) {
    dxca::protocol::ScopedHierarchicalLock lock(mu_, dxca::protocol::LockLevel::Voice);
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

  void notifyMasterChanged() DXCA_EXCLUDES(mu_);

protected:
  struct OutputRouteEntry {
    const VoiceCore* dst = nullptr;
    uint32_t srcCh = 0u;
    uint32_t dstCh = 0u;
    std::vector<float> mat{};
    bool hasFilter = false;
    XaFilterState filter{0u, 1.0f, 1.0f};
  };

  OutputRouteEntry& findOrCreateOutputRouteLocked(const VoiceCore* dst) DXCA_REQUIRES(mu_) {
    for (auto& r : outputRoutes_) {
      if (r.dst == dst) {
        return r;
      }
    }
    outputRoutes_.push_back(OutputRouteEntry{dst, 0u, 0u, {}, false, {0u, 1.0f, 1.0f}});
    return outputRoutes_.back();
  }

  void updateSelfBusGainLocked() noexcept DXCA_REQUIRES(mu_) {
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

  virtual void pushParamsLocked() DXCA_REQUIRES(mu_) {}
  virtual void pushFilterLocked() DXCA_REQUIRES(mu_) {}
  void pushEffectsChangedLocked() DXCA_REQUIRES(mu_);
  static void releaseEffectSlots(std::vector<XaEffectSlot>& oldEffects,
                                 const std::vector<DxcaXapoObject*>* keepOwners = nullptr) {
    for (auto& ef : oldEffects) {
      if (ef.xapo) {
        const bool keep = keepOwners != nullptr && std::find(keepOwners->begin(), keepOwners->end(),
                                                             ef.xapo) != keepOwners->end();
        if (!keep) {
          ef.xapo->setOwnerEngine(nullptr, 0u);
        }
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
  mutable dxca::protocol::Mutex mu_;
  float volume_ DXCA_GUARDED_BY(mu_) = 1.0f;
  std::atomic<float> selfBusGain_{1.0f};
  std::atomic<float> effectiveBusGain_{1.0f};
  std::vector<float> channelVolumes_ DXCA_GUARDED_BY(mu_);
  std::vector<float> matrix_ DXCA_GUARDED_BY(mu_);
  uint32_t matrixSrcCh_ DXCA_GUARDED_BY(mu_) = 0u;
  uint32_t matrixDstCh_ DXCA_GUARDED_BY(mu_) = 0u;
  std::vector<OutputRouteEntry> outputRoutes_ DXCA_GUARDED_BY(mu_);
  XaFilterState filter_ DXCA_GUARDED_BY(mu_){0u, 1.0f, 1.0f};
  std::vector<XaEffectSlot> effects_ DXCA_GUARDED_BY(mu_);
  std::vector<XaVoiceSendTarget> sends_ DXCA_GUARDED_BY(mu_);
  bool hasExplicitSends_ DXCA_GUARDED_BY(mu_) = false;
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

  SourceVoiceCore(EngineCore& engine, const WAVEFORMATEX& wfx, uint32_t flags, float maxFreqRatio,
                  CallbackSink* callback);

  ~SourceVoiceCore() override;

  bool isValid() const { return valid_; }

  bool tryReclaimIdleVoice();
  bool inspectVictimCandidate(uint32_t& outPriority, bool& outLooping, uint64_t& outSerial);
  bool evictVoiceLease();

  HRESULT start(uint32_t opSet = kXaCommitNow);
  HRESULT stop(uint32_t flags, uint32_t opSet = kXaCommitNow);
  HRESULT submitBuffer(uint32_t xaFlags, uint32_t audioBytes, const uint8_t* audioData,
                       uint32_t playBegin, uint32_t playLength, uint32_t loopBegin,
                       uint32_t loopLength, uint32_t loopCount, void* context,
                       const XwmaBufferMeta* wmaMeta = nullptr);
  HRESULT flushBuffers();
  HRESULT discontinuity();
  HRESULT exitLoop(uint32_t opSet = kXaCommitNow);
  void getStateZeroSyscall(uint32_t flags, void** outContext, uint32_t* outQueued,
                           uint64_t* outSamples);
  HRESULT setFrequencyRatio(float ratio, uint32_t opSet = kXaCommitNow);
  float getFrequencyRatio() const;
  HRESULT setSourceSampleRate(uint32_t newRate);
  void pollCallbacks(std::vector<XaCallbackEvent>& eventsOut, CallbackSink*& sinkOut,
                     uint32_t& bytesRequiredOut, std::shared_ptr<std::atomic<bool>>& aliveOut);
  void markDead() noexcept {
    if (aliveFlag_) {
      aliveFlag_->store(false, std::memory_order_release);
    }
  }
  void pauseForEngineStop();
  void resumeForEngineStart();
  void stopForEngineRelease();
  bool isPlaying() const {
    dxca::protocol::ScopedHierarchicalLock lock(mu_, dxca::protocol::LockLevel::Voice);
    return playing_;
  }

protected:
  void pushParamsLocked() DXCA_REQUIRES(mu_) override;
  void pushFilterLocked() DXCA_REQUIRES(mu_) override;

private:
  bool readCursorSnapshotLocked(uint32_t& outProc, uint64_t& outPlayBytes,
                                uint32_t& outState) const noexcept DXCA_REQUIRES(mu_);
  void advanceQueueLocked(std::vector<XaCallbackEvent>& outEvents) DXCA_REQUIRES(mu_);
  uint64_t readCursorSamplesLocked() const DXCA_REQUIRES(mu_);
  void releaseBufferLocked(uint32_t bufferId) DXCA_REQUIRES(mu_);
  void drainPendingDeletesLocked() DXCA_REQUIRES(mu_);
  void releaseVoiceLeaseLocked() DXCA_REQUIRES(mu_);
  void attachLeasedVoiceLocked(uint32_t vid) DXCA_REQUIRES(mu_);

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
  bool valid_ = false;
  const DxcaSharedCursorSlot* cursorSlot_ = nullptr;
  uint32_t createSeqId_ = 0u;
  uint64_t playSerial_ DXCA_GUARDED_BY(mu_) = 0u;
  bool playing_ DXCA_GUARDED_BY(mu_) = false;
  bool tailMuteAux_ DXCA_GUARDED_BY(mu_) = false;
  bool discontinuity_ DXCA_GUARDED_BY(mu_) = false;
  uint32_t nextQueueSeq_ DXCA_GUARDED_BY(mu_) = 0u;
  mutable uint64_t highWaterSamplesPlayed_ DXCA_GUARDED_BY(mu_) = 0u;
  XAudio2QueueShadow queueShadow_ DXCA_GUARDED_BY(mu_){};
  std::vector<XaCallbackEvent> pendingCallbackEvents_ DXCA_GUARDED_BY(mu_);
  std::vector<uint32_t> pendingDeletes_ DXCA_GUARDED_BY(mu_);
  std::shared_ptr<std::atomic<bool>> aliveFlag_ = std::make_shared<std::atomic<bool>>(true);
};

class EngineCore final : public DxcaXapoHost {
public:
  EngineCore() : hostSlot_(std::make_shared<DxcaXapoHostSlot>(this)) {}
  ~EngineCore() override {
    shutdown();
    if (hostSlot_) {
      dxca::protocol::ScopedHierarchicalLock lk(hostSlot_->mu, dxca::protocol::LockLevel::Callback);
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

  uint32_t allocVoiceId();
  void freeVoiceId(uint32_t voiceId);
  uint32_t allocFilterId();
  void freeFilterId(uint32_t filterId);
  uint64_t nextPlaySerial() noexcept;
  uint32_t acquireVoiceForPlay(SourceVoiceCore* requester);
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
  void setMasterReverbActive(bool active) {
    masterReverbActive_.store(active, std::memory_order_release);
  }
  bool anyFxActive() const { return masterFxActive_.load(std::memory_order_acquire); }
  void setMasterFxActive(bool active) { masterFxActive_.store(active, std::memory_order_release); }
  void onXapoParametersChanged() override { refreshAllVoiceRouting(); }
  void refreshAllVoiceRouting();

  uint32_t masterChannels() const { return masterChannels_.load(std::memory_order_relaxed); }
  uint32_t masterSampleRate() const { return masterSampleRate_.load(std::memory_order_relaxed); }
  float masterBusGain() const noexcept { return masterBusGain_.load(std::memory_order_acquire); }
  void setMasterBusGain(float g) noexcept { masterBusGain_.store(g, std::memory_order_release); }
  void getPerformanceCounts(uint32_t& activeSrc, uint32_t& totalSrc, uint32_t& activeSubmix,
                            uint32_t& latencySamples) const;
  VoiceCore* masteringVoice() const {
    dxca::protocol::ScopedHierarchicalLock lock(mu_, dxca::protocol::LockLevel::Xapo);
    return masteringVoice_;
  }

  void registerEngineCallback(EngineCallbackSink* cb) {
    dxca::protocol::ScopedHierarchicalLock cbLock(callbackDispatchMu_,
                                                  dxca::protocol::LockLevel::Callback);
    dxca::protocol::ScopedHierarchicalLock lock(mu_, dxca::protocol::LockLevel::Xapo);
    engineCallbacks_.push_back(cb);
  }
  void unregisterEngineCallback(EngineCallbackSink* cb) {
    dxca::protocol::ScopedHierarchicalLock cbLock(callbackDispatchMu_,
                                                  dxca::protocol::LockLevel::Callback);
    dxca::protocol::ScopedHierarchicalLock lock(mu_, dxca::protocol::LockLevel::Xapo);
    engineCallbacks_.erase(std::remove(engineCallbacks_.begin(), engineCallbacks_.end(), cb),
                           engineCallbacks_.end());
  }

  void startEngine();
  void stopEngine();
  void stageDeferredOp(Xa2DeferredOp op);
  void pruneDeferredOpsForVoice(const VoiceCore* v);
  HRESULT commitChanges(uint32_t opSet);
  bool isRunning() const { return running_.load(std::memory_order_relaxed); }
  dxca::protocol::RecursiveMutex& lifecycleMutex() const noexcept { return lifecycleMu_; }

private:
  static DWORD WINAPI watcherThreadProc(LPVOID param);
  void runWatcherTick();

  std::shared_ptr<DxcaXapoHostSlot> hostSlot_;
  mutable dxca::protocol::RecursiveMutex callbackDispatchMu_ DXCA_ACQUIRED_BEFORE(lifecycleMu_,
                                                                                  mu_);
  mutable dxca::protocol::RecursiveMutex lifecycleMu_ DXCA_ACQUIRED_BEFORE(mu_);
  mutable dxca::protocol::Mutex mu_;
  bool initialized_ = false;
  std::atomic<bool> running_{true};
  std::vector<Xa2DeferredOp> deferredOps_ DXCA_GUARDED_BY(mu_);
  std::vector<SourceVoiceCore*> sourceVoices_ DXCA_GUARDED_BY(mu_);
  std::vector<VoiceCore*> allVoices_ DXCA_GUARDED_BY(mu_);
  VoiceCore* masteringVoice_ DXCA_GUARDED_BY(mu_) = nullptr;
  std::atomic<bool> masterReverbActive_{false};
  std::atomic<bool> masterFxActive_{false};
  std::atomic<float> masterBusGain_{1.0f};
  std::atomic<uint32_t> masterChannels_{2u};
  std::atomic<uint32_t> masterSampleRate_{48000u};
  std::vector<EngineCallbackSink*> engineCallbacks_ DXCA_GUARDED_BY(mu_);
  std::atomic<HANDLE> stopEvent_{nullptr};
  HANDLE watcherThread_ = nullptr;
  std::atomic<DWORD> watcherThreadId_{0u};
};

}  // namespace dxca::xaudio2
