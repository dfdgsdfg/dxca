// SPDX-License-Identifier: LGPL-2.1-or-later
// Layer 1: XAudio2 global ID pool, VoiceCore, and SourceVoiceCore implementations.
#include "xaudio2_engine_types.hpp"

#define DXCA_ABI_CHECK_XAUDIO2
#include "generated/abi_constants_check.generated.hpp"

namespace dxca::xaudio2 {

Xa2GlobalIdPool& Xa2GlobalIdPool::instance() {
  static Xa2GlobalIdPool pool;
  return pool;
}

VoiceCore::~VoiceCore() {
  engine_.unregisterVoice(this);
  std::vector<XaEffectSlot> oldEffects;
  {
    dxca::protocol::ScopedHierarchicalLock lock(mu_, dxca::protocol::LockLevel::Voice);
    oldEffects.swap(effects_);
  }
  releaseEffectSlots(oldEffects);
}

HRESULT VoiceCore::setSends(const std::vector<XaVoiceSendTarget>& sends, bool isNullDefault) {
  dxca::protocol::ScopedHierarchicalLock gLock(engine_.lifecycleMutex(),
                                               dxca::protocol::LockLevel::Lifecycle);
  if (isNullDefault) {
    {
      dxca::protocol::ScopedHierarchicalLock lock(mu_, dxca::protocol::LockLevel::Voice);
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
        !dxca::protocol::xaudio2SendEdgeAllowed(
            kindCode(kind_), processingStage_, kindCode(target->kind_), target->processingStage_)) {
      return kXaErrInvalidCall;
    }
  }
  {
    dxca::protocol::ScopedHierarchicalLock lock(mu_, dxca::protocol::LockLevel::Voice);
    sends_ = sends;
    hasExplicitSends_ = true;
    pushParamsLocked();
  }
  engine_.refreshAllVoiceRouting();
  return S_OK;
}

bool VoiceCore::routesToReverb(uint32_t depth) const {
  dxca::protocol::ScopedHierarchicalLock gLock(engine_.lifecycleMutex(),
                                               dxca::protocol::LockLevel::Lifecycle);
  dxca::protocol::ScopedHierarchicalLock lock(mu_, dxca::protocol::LockLevel::Voice);
  return routesToReverbLocked(depth);
}

bool VoiceCore::routesToFx(uint32_t depth) const {
  dxca::protocol::ScopedHierarchicalLock gLock(engine_.lifecycleMutex(),
                                               dxca::protocol::LockLevel::Lifecycle);
  dxca::protocol::ScopedHierarchicalLock lock(mu_, dxca::protocol::LockLevel::Voice);
  return routesToFxLocked(depth);
}

bool VoiceCore::routesToReverbLocked(uint32_t depth) const {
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

bool VoiceCore::routesToFxLocked(uint32_t depth) const {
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

void VoiceCore::collectCustomXapos(std::vector<IXAPO*>& out, std::vector<const VoiceCore*>& visited,
                                   uint32_t depth) const {
  dxca::protocol::ScopedHierarchicalLock gLock(engine_.lifecycleMutex(),
                                               dxca::protocol::LockLevel::Lifecycle);
  if (depth >= 64u || std::find(visited.begin(), visited.end(), this) != visited.end()) {
    return;
  }
  visited.push_back(this);
  std::vector<const VoiceCore*> downstream;
  {
    dxca::protocol::ScopedHierarchicalLock lock(mu_, dxca::protocol::LockLevel::Voice);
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

void VoiceCore::setVolume(float vol, uint32_t opSet) {
  if (opSet != kXaCommitNow) {
    Xa2DeferredOp op{};
    op.opSet = opSet;
    op.voice = this;
    op.payload = Xa2DeferredOp::SetVolume{vol};
    engine_.stageDeferredOp(std::move(op));
    return;
  }
  {
    dxca::protocol::ScopedHierarchicalLock lock(mu_, dxca::protocol::LockLevel::Voice);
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

void VoiceCore::setChannelVolumes(uint32_t channels, const float* vols, uint32_t opSet) {
  if (opSet != kXaCommitNow) {
    Xa2DeferredOp::SetChannelVolumes payload{};
    payload.channels = channels;
    if (vols && channels > 0u) {
      payload.volumes.assign(vols, vols + channels);
    }
    Xa2DeferredOp op{};
    op.opSet = opSet;
    op.voice = this;
    op.payload = std::move(payload);
    engine_.stageDeferredOp(std::move(op));
    return;
  }
  {
    dxca::protocol::ScopedHierarchicalLock lock(mu_, dxca::protocol::LockLevel::Voice);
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

void VoiceCore::setOutputMatrix(const VoiceCore* dst, uint32_t srcCh, uint32_t dstCh,
                                const float* mat, uint32_t opSet) {
  if (opSet != kXaCommitNow) {
    Xa2DeferredOp::SetOutputMatrix payload{};
    payload.dstVoice = dst;
    payload.srcCh = srcCh;
    payload.dstCh = dstCh;
    if (mat && srcCh > 0u && dstCh > 0u) {
      payload.matrix.assign(mat, mat + static_cast<size_t>(srcCh) * dstCh);
    }
    Xa2DeferredOp op{};
    op.opSet = opSet;
    op.voice = this;
    op.payload = std::move(payload);
    engine_.stageDeferredOp(std::move(op));
    return;
  }
  {
    dxca::protocol::ScopedHierarchicalLock lock(mu_, dxca::protocol::LockLevel::Voice);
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
  }
  if (kind_ != Kind::Source) {
    engine_.refreshAllVoiceRouting();
  }
}

void VoiceCore::setFilter(uint32_t type, float freq, float oneOverQ, uint32_t opSet) {
  if (opSet != kXaCommitNow) {
    Xa2DeferredOp op{};
    op.opSet = opSet;
    op.voice = this;
    op.payload = Xa2DeferredOp::SetFilter{type, freq, oneOverQ};
    engine_.stageDeferredOp(std::move(op));
    return;
  }
  dxca::protocol::ScopedHierarchicalLock lock(mu_, dxca::protocol::LockLevel::Voice);
  filter_.type = type;
  filter_.frequency = freq;
  filter_.oneOverQ = oneOverQ;
  pushFilterLocked();
}

void VoiceCore::setOutputFilter(const VoiceCore* dst, uint32_t type, float freq, float oneOverQ,
                                uint32_t opSet) {
  if (opSet != kXaCommitNow) {
    Xa2DeferredOp op{};
    op.opSet = opSet;
    op.voice = this;
    op.payload = Xa2DeferredOp::SetOutputFilter{dst, type, freq, oneOverQ};
    engine_.stageDeferredOp(std::move(op));
    return;
  }
  dxca::protocol::ScopedHierarchicalLock lock(mu_, dxca::protocol::LockLevel::Voice);
  auto& entry = findOrCreateOutputRouteLocked(dst);
  entry.hasFilter = true;
  entry.filter = {type, freq, oneOverQ};
  if (dst == nullptr) {
    filter_ = entry.filter;
  }
  pushFilterLocked();
}

void VoiceCore::collectVolumeMeters(std::vector<DxcaXapoObject*>& out,
                                    std::vector<const VoiceCore*>& visited, uint32_t depth) const {
  dxca::protocol::ScopedHierarchicalLock gLock(engine_.lifecycleMutex(),
                                               dxca::protocol::LockLevel::Lifecycle);
  if (depth >= 64u || std::find(visited.begin(), visited.end(), this) != visited.end()) {
    return;
  }
  visited.push_back(this);
  std::vector<const VoiceCore*> downstream;
  {
    dxca::protocol::ScopedHierarchicalLock lock(mu_, dxca::protocol::LockLevel::Voice);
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

void VoiceCore::pushReverbToUnixLocked() {
  Xa2BatchGuard batch;
  for (const auto& ef : effects_) {
    if (ef.enabled && ef.xapo && ef.xapo->isReverbKind()) {
      if (ef.xapo->kind() == DxcaXapoObject::Kind::Reverb) {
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
      } else {
        FxEffectEfxMapping m = ef.xapo->fxToEfxMapping();
        m.effect.effectId = kXaReverbEffectId;
        winedxca_submit_packet(DXCA_CMD_EFX_EFFECT_SET, 0u, &m.effect, sizeof(m.effect), 1,
                               nullptr);

        DxcaCmdEfxSlotPayload slot{kXaReverbAuxSlotId, kXaReverbEffectId, m.wetGain, 1u};
        winedxca_submit_packet(DXCA_CMD_EFX_SLOT_SET, 0u, &slot, sizeof(slot), 1, nullptr);
      }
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

void VoiceCore::setEffectChain(uint32_t count, IUnknown* const* effects, const BOOL* initialStates,
                               const uint32_t* outChs) {
  std::vector<XaEffectSlot> oldEffects;
  std::vector<DxcaXapoObject*> keptXapos;
  {
    dxca::protocol::ScopedHierarchicalLock lock(mu_, dxca::protocol::LockLevel::Voice);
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
          keptXapos.push_back(obj);
        } else {
          if (FAILED(
                  effects[i]->QueryInterface(kIidIXAPO, reinterpret_cast<void**>(&customXapo)))) {
            effects[i]->QueryInterface(kIidIXAPO27, reinterpret_cast<void**>(&customXapo));
          }
          if (customXapo) {
            if (FAILED(effects[i]->QueryInterface(kIidIXAPOParameters,
                                                  reinterpret_cast<void**>(&customParams)))) {
              effects[i]->QueryInterface(kIidIXAPO27Parameters,
                                         reinterpret_cast<void**>(&customParams));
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
  releaseEffectSlots(oldEffects, &keptXapos);
  engine_.refreshAllVoiceRouting();
}

HRESULT VoiceCore::enableEffect(uint32_t idx, bool enable, uint32_t opSet) {
  if (opSet != kXaCommitNow) {
    {
      dxca::protocol::ScopedHierarchicalLock lock(mu_, dxca::protocol::LockLevel::Voice);
      if (dxca::generated::xa2_guards::validateXa2EffectOp(
              idx, static_cast<uint32_t>(effects_.size()), 0u, true) != 0u) {
        return kXaErrInvalidCall;
      }
    }
    Xa2DeferredOp op{};
    op.opSet = opSet;
    op.voice = this;
    op.payload = Xa2DeferredOp::SetEffectEnabled{idx, enable};
    engine_.stageDeferredOp(std::move(op));
    return S_OK;
  }
  {
    dxca::protocol::ScopedHierarchicalLock lock(mu_, dxca::protocol::LockLevel::Voice);
    if (dxca::generated::xa2_guards::validateXa2EffectOp(
            idx, static_cast<uint32_t>(effects_.size()), 0u, true) != 0u) {
      return kXaErrInvalidCall;
    }
    effects_[idx].enabled = enable;
    pushEffectsChangedLocked();
  }
  engine_.refreshAllVoiceRouting();
  return S_OK;
}

HRESULT VoiceCore::setEffectParameters(uint32_t idx, const void* params, uint32_t bytes,
                                       uint32_t opSet) {
  if (opSet != kXaCommitNow) {
    {
      dxca::protocol::ScopedHierarchicalLock lock(mu_, dxca::protocol::LockLevel::Voice);
      const uint32_t ev = dxca::generated::xa2_guards::validateXa2EffectOp(
          idx, static_cast<uint32_t>(effects_.size()), bytes, params != nullptr);
      if (ev == 2u) return E_INVALIDARG;
      if (ev != 0u || (!effects_[idx].xapo && !effects_[idx].customParams)) {
        return kXaErrInvalidCall;
      }
    }
    Xa2DeferredOp::SetEffectParameters payload{};
    payload.effectIndex = idx;
    if (bytes > 0u && params) {
      const auto* raw = static_cast<const uint8_t*>(params);
      payload.bytes.assign(raw, raw + bytes);
    }
    Xa2DeferredOp op{};
    op.opSet = opSet;
    op.voice = this;
    op.payload = std::move(payload);
    engine_.stageDeferredOp(std::move(op));
    return S_OK;
  }
  DxcaXapoObject* target = nullptr;
  IXAPOParameters* customP = nullptr;
  {
    dxca::protocol::ScopedHierarchicalLock lock(mu_, dxca::protocol::LockLevel::Voice);
    const uint32_t ev = dxca::generated::xa2_guards::validateXa2EffectOp(
        idx, static_cast<uint32_t>(effects_.size()), bytes, params != nullptr);
    if (ev == 2u) return E_INVALIDARG;
    if (ev != 0u) {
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
    target->setParametersNoNotify(params, bytes);
    target->Release();
  } else if (customP) {
    customP->SetParameters(params, bytes);
    customP->Release();
  }
  {
    dxca::protocol::ScopedHierarchicalLock lock(mu_, dxca::protocol::LockLevel::Voice);
    pushEffectsChangedLocked();
  }
  engine_.refreshAllVoiceRouting();
  return S_OK;
}

void VoiceCore::pushEffectsChangedLocked() {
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

void VoiceCore::notifyMasterChanged() {
  dxca::protocol::ScopedHierarchicalLock lock(mu_, dxca::protocol::LockLevel::Voice);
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

SourceVoiceCore::SourceVoiceCore(EngineCore& engine, const WAVEFORMATEX& wfx, uint32_t flags,
                                 float maxFreqRatio, CallbackSink* callback)
    : VoiceCore(engine, Kind::Source, wfx.nChannels, wfx.nSamplesPerSec, flags),
      fmt_(wfx),
      maxFreqRatio_(std::isfinite(maxFreqRatio) ? std::clamp(maxFreqRatio, 1.0f, 1024.0f) : 2.0f),
      callback_(callback) {
  if (!dxca::generated::xa2_guards::validateXa2SourceFormat(wfx.nChannels, wfx.nSamplesPerSec)) {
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
    if (bits != 8u && bits != 16u && bits != 24u && bits != 32u) {
      return;
    }
    const uint32_t expectedAlign = ch * static_cast<uint32_t>(bits / 8u);
    if (wfx.nBlockAlign != 0u && wfx.nBlockAlign != expectedAlign) {
      return;
    }
    if (isFloat) {
      if (bits != 32u) {
        return;
      }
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

  valid_ = true;
  engine_.registerVoice(this);
  engine_.registerSourceVoice(this);
}

SourceVoiceCore::~SourceVoiceCore() {
  engine_.unregisterSourceVoice(this);
  std::vector<XaCallbackEvent> finalEvents;
  CallbackSink* cbSink = nullptr;
  {
    dxca::protocol::ScopedHierarchicalLock lock(mu_, dxca::protocol::LockLevel::Voice);
    cbSink = callback_;
    callback_ = nullptr;
    finalEvents.swap(pendingCallbackEvents_);
    if (voiceId_ != 0u) {
      winedxca_submit_packet(DXCA_CMD_VOICE_STOP, voiceId_, nullptr, 0u, 1, nullptr);
    }
    drainPendingDeletesLocked();
    std::vector<XaCallbackEvent> dropEvents;
    std::vector<uint32_t> dropBufIds;
    queueShadow_.flushWithBufferIds(dropEvents, dropBufIds);
    for (const uint32_t bufId : dropBufIds) {
      releaseBufferLocked(bufId);
    }
    if (voiceId_ != 0u) {
      winedxca_submit_packet(DXCA_CMD_VOICE_DELETE, voiceId_, nullptr, 0u, 1, nullptr);
      engine_.freeVoiceId(voiceId_);
      voiceId_ = 0u;
      cursorSlot_ = nullptr;
      createSeqId_ = 0u;
    }
    if (filterId_ != 0u) {
      engine_.freeFilterId(filterId_);
      filterId_ = 0u;
    }
  }
  if (cbSink && !finalEvents.empty()) {
    for (const auto& ev : finalEvents) {
      if (ev.kind == XaCallbackEvent::Kind::BufferEnd) {
        cbSink->onBufferEnd(reinterpret_cast<void*>(ev.context));
      } else if (ev.kind == XaCallbackEvent::Kind::StreamEnd) {
        cbSink->onStreamEnd();
      }
    }
  }
}

void SourceVoiceCore::stopForEngineRelease() {
  dxca::protocol::ScopedHierarchicalLock lock(mu_, dxca::protocol::LockLevel::Voice);
  callback_ = nullptr;
  playing_ = false;
  pendingCallbackEvents_.clear();
  if (voiceId_ != 0u) {
    winedxca_submit_packet(DXCA_CMD_VOICE_STOP, voiceId_, nullptr, 0u, 1, nullptr);
  }
}

void SourceVoiceCore::releaseBufferLocked(uint32_t bufferId) {
  if (bufferId != 0u) {
    DxcaCmdBufferDeletePayload del{bufferId, 0u};
    winedxca_submit_packet(DXCA_CMD_BUFFER_DELETE, 0u, &del, sizeof(del), 1, nullptr);
    engine_.freeBufferId(bufferId);
  }
}

void SourceVoiceCore::drainPendingDeletesLocked() {
  for (const uint32_t bufId : pendingDeletes_) {
    releaseBufferLocked(bufId);
  }
  pendingDeletes_.clear();
}

void SourceVoiceCore::releaseVoiceLeaseLocked() {
  (void)readCursorSamplesLocked();
  drainPendingDeletesLocked();
  if (voiceId_ != 0u) {
    winedxca_submit_packet(DXCA_CMD_VOICE_STOP, voiceId_, nullptr, 0u, 1, nullptr);
    winedxca_submit_packet(DXCA_CMD_VOICE_DELETE, voiceId_, nullptr, 0u, 1, nullptr);
    engine_.freeVoiceId(voiceId_);
    voiceId_ = 0u;
    cursorSlot_ = nullptr;
    createSeqId_ = 0u;
    nextQueueSeq_ = 0u;
    queueShadow_.syncProcessedWatermark(0u);
  }
  if (filterId_ != 0u) {
    engine_.freeFilterId(filterId_);
    filterId_ = 0u;
  }
}

void SourceVoiceCore::attachLeasedVoiceLocked(uint32_t vid) {
  voiceId_ = vid;
  winedxca_submit_packet(DXCA_CMD_VOICE_CREATE, voiceId_, nullptr, 0u, 1, &createSeqId_);
  cursorSlot_ = winedxca_get_cursor_slot(voiceId_);
  nextQueueSeq_ = 0u;
  queueShadow_.syncProcessedWatermark(0u);
  pushParamsLocked();
  pushFilterLocked();
  std::vector<XaQueuedBufferDesc> replay;
  replay.reserve(queueShadow_.buffersQueued());
  queueShadow_.forEachQueued([&replay](const XaQueuedBufferDesc& d) { replay.push_back(d); });
  for (const XaQueuedBufferDesc& d : replay) {
    const uint32_t qSeq = ++nextQueueSeq_;
    DxcaCmdVoiceBufferPayload q{d.bufferId, qSeq, 0u, 0u, 0u, 0u};
    if (d.infiniteLoop) {
      q.loopStartFrame = d.loopStartFrame;
      q.loopLengthFrames = d.loopLengthFrames;
      q.entryFlags = DXCA_VBUF_FLAG_LOOP_INFINITE;
    }
    winedxca_submit_packet(DXCA_CMD_VOICE_QUEUE_BUFFER, voiceId_, &q, sizeof(q), 1, nullptr);
  }
}

bool SourceVoiceCore::tryReclaimIdleVoice() {
  dxca::protocol::ScopedHierarchicalLock lock(mu_, dxca::protocol::LockLevel::Voice);
  advanceQueueLocked(pendingCallbackEvents_);
  drainPendingDeletesLocked();
  if (voiceId_ != 0u && (!playing_ || queueShadow_.buffersQueued() == 0u)) {
    releaseVoiceLeaseLocked();
    return true;
  }
  return false;
}

bool SourceVoiceCore::inspectVictimCandidate(uint32_t& outPriority, bool& outLooping,
                                             uint64_t& outSerial) {
  dxca::protocol::ScopedHierarchicalLock lock(mu_, dxca::protocol::LockLevel::Voice);
  if (voiceId_ == 0u) {
    return false;
  }
  outPriority = playing_ ? 1u : 0u;
  outLooping = queueShadow_.hasInfiniteLoop();
  outSerial = playSerial_;
  return true;
}

bool SourceVoiceCore::evictVoiceLease() {
  dxca::protocol::ScopedHierarchicalLock lock(mu_, dxca::protocol::LockLevel::Voice);
  if (voiceId_ == 0u) {
    return false;
  }
  advanceQueueLocked(pendingCallbackEvents_);
  drainPendingDeletesLocked();
  playing_ = false;
  releaseVoiceLeaseLocked();
  return true;
}

void SourceVoiceCore::pushParamsLocked() {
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
  const uint32_t masterGainMilli = static_cast<uint32_t>(
      std::lround(std::clamp(engine_.masterBusGain(), 0.0f, 16.0f) * 1000.0f));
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
                 kXaVParamRolloff | kXaVParamSourceRel | kXaVParamPan | DXCA_VPARAM_MIN_GAIN |
                 DXCA_VPARAM_MAX_GAIN;
  winedxca_submit_packet(DXCA_CMD_VOICE_SET_PARAMS, voiceId_, &vp, sizeof(vp), 0, nullptr);
}

void SourceVoiceCore::pushFilterLocked() {
  if (voiceId_ == 0u) {
    return;
  }
  Xa2BatchGuard batch;
  const EfxFilterScalarParams f = filterParamsToEfx(static_cast<XaFilterType>(filter_.type),
                                                    filter_.frequency, filter_.oneOverQ);
  DxcaCmdVoiceEfxPayload vefx{};
  if (f.filterType == 0u) {
    if (filterId_ != 0u) {
      engine_.freeFilterId(filterId_);
      filterId_ = 0u;
    }
    vefx.directFilterId = 0u;
  } else if (f.filterType == DXCA_EFX_FILTER_LOWPASS && f.gainLf >= 0.999f) {
    // Per-voice inline LPF (flat Q): works for all 64 voices without global filter-ID aliasing.
    if (filterId_ != 0u) {
      engine_.freeFilterId(filterId_);
      filterId_ = 0u;
    }
    vefx.directFilterId = 0u;
    vefx.inlineFilterFlags |= 1u;
    vefx.directInlineGain = f.gain;
    vefx.directInlineGainHf = f.gainHf;
  } else {
    if (filterId_ == 0u) {
      filterId_ = engine_.allocFilterId();
    }
    if (filterId_ != 0u) {
      DxcaCmdEfxFilterPayload fp{};
      fp.filterId = filterId_;
      fp.filterType = f.filterType;
      fp.gain = f.gain;
      fp.gainHf = f.gainHf;
      fp.gainLf = f.gainLf;
      winedxca_submit_packet(DXCA_CMD_EFX_FILTER_SET, 0u, &fp, sizeof(fp), 0, nullptr);
      vefx.directFilterId = filterId_;
    } else if (f.filterType == DXCA_EFX_FILTER_LOWPASS ||
               f.filterType == DXCA_EFX_FILTER_LOWPASS_1P) {
      // Overflow fallback: still apply per-voice inline LPF instead of dropping!
      vefx.directFilterId = 0u;
      vefx.inlineFilterFlags |= 1u;
      vefx.directInlineGain = f.gain;
      vefx.directInlineGainHf = f.gainHf;
    } else {
      vefx.directFilterId = 0u;
    }
  }

  const bool mutedByEmptySends = (hasExplicitSends_ && sends_.empty()) || tailMuteAux_;
  const bool attachReverb =
      !mutedByEmptySends &&
      (reverbEnabledLocked() || cachedRoutesToReverb_.load(std::memory_order_acquire) ||
       engine_.anyReverbActive());
  const bool attachFx = !mutedByEmptySends &&
                        (fxEnabledLocked() || cachedRoutesToFx_.load(std::memory_order_acquire) ||
                         engine_.anyFxActive());
  vefx.auxSlotId[0] = attachReverb ? kXaReverbAuxSlotId : 0u;
  vefx.auxSlotId[1] = attachFx ? kXaFxAuxSlotId : 0u;
  if (attachFx) {
    // XAudio2 FX (FXEQ, Limiter, Echo) are insert effects; mute parallel dry so flat FXEQ is 0 dB.
    vefx.inlineFilterFlags |= DXCA_VEFX_INLINE_FLAG_INSERT_DRY_MUTE;
  }
  // Apply per-send SetOutputFilterParameters to aux send inline filters (reverb/FX wet buses).
  for (const auto& r : outputRoutes_) {
    if (!r.hasFilter || !r.dst) {
      continue;
    }
    const EfxFilterScalarParams rf = filterParamsToEfx(static_cast<XaFilterType>(r.filter.type),
                                                       r.filter.frequency, r.filter.oneOverQ);
    if (rf.filterType == 0u) {
      continue;
    }
    if (attachReverb && (r.dst->hasReverb() || r.dst->routesToReverbCached())) {
      vefx.inlineFilterFlags |= (1u << 1u);
      vefx.auxInlineGain[0] = rf.gain;
      vefx.auxInlineGainHf[0] = rf.gainHf;
    }
    if (attachFx && (r.dst->hasFx() || r.dst->routesToFxCached())) {
      vefx.inlineFilterFlags |= (1u << 2u);
      vefx.auxInlineGain[1] = rf.gain;
      vefx.auxInlineGainHf[1] = rf.gainHf;
    }
  }
  vefx.updateMask = kXaVefxDirectFilter | kXaVefxAuxSend | DXCA_VEFX_INLINE_FILTERS;
  winedxca_submit_packet(DXCA_CMD_VOICE_SET_EFX, voiceId_, &vefx, sizeof(vefx), 0, nullptr);
}

HRESULT SourceVoiceCore::start(uint32_t opSet) {
  if (opSet != kXaCommitNow) {
    if (!valid_) {
      return kXaErrInvalidCall;
    }
    Xa2DeferredOp op{};
    op.opSet = opSet;
    op.voice = this;
    op.payload = Xa2DeferredOp::Start{};
    engine_.stageDeferredOp(std::move(op));
    return S_OK;
  }
  if (!valid_) {
    return kXaErrInvalidCall;
  }
  bool needLease = false;
  {
    dxca::protocol::ScopedHierarchicalLock lock(mu_, dxca::protocol::LockLevel::Voice);
    needLease = (voiceId_ == 0u);
  }
  uint32_t leasedVid = needLease ? engine_.acquireVoiceForPlay(this) : 0u;
  dxca::protocol::ScopedHierarchicalLock lock(mu_, dxca::protocol::LockLevel::Voice);
  Xa2BatchGuard batch;
  if (voiceId_ == 0u && leasedVid != 0u) {
    attachLeasedVoiceLocked(leasedVid);
    leasedVid = 0u;
  }
  if (leasedVid != 0u) {
    engine_.freeVoiceId(leasedVid);
  }
  if (tailMuteAux_) {
    tailMuteAux_ = false;
    pushFilterLocked();
  }
  playing_ = true;
  playSerial_ = engine_.nextPlaySerial();
  discontinuity_ = dxca::generated::frontend_math::stepXa2Discontinuity(discontinuity_, 3u);
  if (voiceId_ != 0u && engine_.isRunning()) {
    winedxca_submit_packet(DXCA_CMD_VOICE_PLAY, voiceId_, nullptr, 0u, 1, nullptr);
  }
  return S_OK;
}

void SourceVoiceCore::pauseForEngineStop() {
  dxca::protocol::ScopedHierarchicalLock lock(mu_, dxca::protocol::LockLevel::Voice);
  if (voiceId_ != 0u && playing_) {
    winedxca_submit_packet(DXCA_CMD_VOICE_PAUSE, voiceId_, nullptr, 0u, 1, nullptr);
  }
}

void SourceVoiceCore::resumeForEngineStart() {
  dxca::protocol::ScopedHierarchicalLock lock(mu_, dxca::protocol::LockLevel::Voice);
  if (voiceId_ != 0u && playing_) {
    winedxca_submit_packet(DXCA_CMD_VOICE_PLAY, voiceId_, nullptr, 0u, 1, nullptr);
  }
}

HRESULT SourceVoiceCore::stop(uint32_t flags, uint32_t opSet) {
  if (opSet != kXaCommitNow) {
    if (!valid_) {
      return kXaErrInvalidCall;
    }
    Xa2DeferredOp op{};
    op.opSet = opSet;
    op.voice = this;
    op.payload = Xa2DeferredOp::Stop{flags};
    engine_.stageDeferredOp(std::move(op));
    return S_OK;
  }
  dxca::protocol::ScopedHierarchicalLock lock(mu_, dxca::protocol::LockLevel::Voice);
  if (!valid_) {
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
  if (voiceId_ != 0u) {
    winedxca_submit_packet(DXCA_CMD_VOICE_PAUSE, voiceId_, nullptr, 0u, 1, nullptr);
  }
  return S_OK;
}

HRESULT SourceVoiceCore::discontinuity() {
  dxca::protocol::ScopedHierarchicalLock lock(mu_, dxca::protocol::LockLevel::Voice);
  discontinuity_ = dxca::generated::frontend_math::stepXa2Discontinuity(discontinuity_, 0u);
  return S_OK;
}

HRESULT SourceVoiceCore::exitLoop(uint32_t opSet) {
  if (opSet != kXaCommitNow) {
    Xa2DeferredOp op{};
    op.opSet = opSet;
    op.voice = this;
    op.payload = Xa2DeferredOp::ExitLoop{};
    engine_.stageDeferredOp(std::move(op));
    return S_OK;
  }
  dxca::protocol::ScopedHierarchicalLock lock(mu_, dxca::protocol::LockLevel::Voice);
  queueShadow_.clearHeadLoopCount();
  if (voiceId_ != 0u) {
    DxcaCmdVoiceParamsPayload vp{};
    vp.looping = 0u;
    vp.paramMask = DXCA_VPARAM_LOOPING;
    winedxca_submit_packet(DXCA_CMD_VOICE_SET_PARAMS, voiceId_, &vp, sizeof(vp), 0, nullptr);
  }
  return S_OK;
}

HRESULT SourceVoiceCore::setFrequencyRatio(float ratio, uint32_t opSet) {
  if (!std::isfinite(ratio)) {
    return kXaErrInvalidCall;
  }
  const int64_t ratioMicro = static_cast<int64_t>(std::llround(static_cast<double>(ratio) * 1.0e6));
  const int64_t maxRatioMicro =
      static_cast<int64_t>(std::llround(static_cast<double>(maxFreqRatio_) * 1.0e6));
  if (!dxca::generated::xa2_guards::validateXa2FreqRatioMicro(creationFlags_, ratioMicro,
                                                              maxRatioMicro) ||
      ratio < kXaMinFreqRatio || ratio > maxFreqRatio_) {
    return kXaErrInvalidCall;
  }
  if (opSet != kXaCommitNow) {
    Xa2DeferredOp op{};
    op.opSet = opSet;
    op.voice = this;
    op.payload = Xa2DeferredOp::SetFrequencyRatio{ratio};
    engine_.stageDeferredOp(std::move(op));
    return S_OK;
  }
  dxca::protocol::ScopedHierarchicalLock lock(mu_, dxca::protocol::LockLevel::Voice);
  freqRatio_ = ratio;
  pushParamsLocked();
  return S_OK;
}

float SourceVoiceCore::getFrequencyRatio() const {
  dxca::protocol::ScopedHierarchicalLock lock(mu_, dxca::protocol::LockLevel::Voice);
  return freqRatio_;
}

HRESULT SourceVoiceCore::setSourceSampleRate(uint32_t newRate) {
  dxca::protocol::ScopedHierarchicalLock lock(mu_, dxca::protocol::LockLevel::Voice);
  if (!dxca::generated::xa2_guards::validateXa2SourceSampleRate(
          creationFlags_, queueShadow_.buffersQueued(), newRate)) {
    return kXaErrInvalidCall;
  }
  inputSampleRate_ = newRate;
  return S_OK;
}

HRESULT SourceVoiceCore::submitBuffer(uint32_t xaFlags, uint32_t audioBytes,
                                      const uint8_t* audioData, uint32_t playBegin,
                                      uint32_t playLength, uint32_t loopBegin, uint32_t loopLength,
                                      uint32_t loopCount, void* context,
                                      const XwmaBufferMeta* wmaMeta) {
  if (!valid_ || (!audioData && audioBytes > 0u)) {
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
  const auto br = dxca::generated::xa2_guards::validateXa2BufferRange(
      totalFrames, playBegin, playLength, loopBegin, loopLength, loopCount);
  if (!br.valid) {
    return kXaErrInvalidCall;
  }
  const uint32_t startFrame = playBegin;
  const uint32_t effPlayFrames = static_cast<uint32_t>(br.effPlayFrames);

  // Downmix >2ch or convert >16-bit integer PCM to stereo/mono S16/F32/U8 compatible with MixerRt.
  std::vector<uint8_t> uploadVec;
  const uint64_t srcByteOff64 =
      static_cast<uint64_t>(startFrame) * static_cast<uint64_t>(srcBytesPerFrame);
  const uint64_t srcNeedBytes64 =
      static_cast<uint64_t>(effPlayFrames) * static_cast<uint64_t>(srcBytesPerFrame);
  if (srcByteOff64 > pcmBytes || srcNeedBytes64 > pcmBytes - srcByteOff64) {
    return kXaErrInvalidCall;
  }
  const uint8_t* uploadPtr = pcmPtr + static_cast<size_t>(srcByteOff64);
  const uint64_t uploadBytes64 =
      static_cast<uint64_t>(effPlayFrames) * static_cast<uint64_t>(decodedBytesPerFrame_);
  if (!dxca::generated::xa2_guards::validateXa2SubmitCapacity(0u, kMaxQueuedBuffers, uploadBytes64,
                                                              64ull * 1024ull * 1024ull)) {
    return kXaErrInvalidCall;
  }
  uint32_t uploadBytes = static_cast<uint32_t>(uploadBytes64);

  const bool isSrcFloat =
      !isMsAdpcm_ && !isImaAdpcm_ && !isXwma_ &&
      (decodedDxcaFormat_ == DXCA_FMT_MONO_F32 || decodedDxcaFormat_ == DXCA_FMT_STEREO_F32);
  const uint16_t srcBits = (isMsAdpcm_ || isImaAdpcm_ || isXwma_)
                               ? 16u
                               : (fmt_.wBitsPerSample > 0u ? fmt_.wBitsPerSample : 16u);
  const bool directCompatible =
      (srcChannels <= 2u) &&
      (isMsAdpcm_ || isImaAdpcm_ || isXwma_ || isSrcFloat || srcBits == 8u || srcBits == 16u);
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

  // Formally proved loop expansion plan (`DxcaCore.FrontendGuards.computeXa2LoopPlan`):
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
    const uint64_t availLoopBytes =
        (kMaxExpandedBytes > fixedBytes) ? (kMaxExpandedBytes - fixedBytes) : 0ull;
    const uint64_t effReps = std::max<uint64_t>(
        1u, dxca::generated::xa2_guards::clampXa2FiniteLoopReps(
                static_cast<uint32_t>(loopPlan.loopReps), loopBytes, availLoopBytes));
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

  // Defer completed buffer callbacks to the watcher thread (under callbackDispatchMu_) so
  // SubmitSourceBuffer never synchronously re-enters application locks on the caller thread.
  bool queueFull = false;
  {
    dxca::protocol::ScopedHierarchicalLock lock(mu_, dxca::protocol::LockLevel::Voice);
    advanceQueueLocked(pendingCallbackEvents_);
    drainPendingDeletesLocked();
    queueFull = (queueShadow_.buffersQueued() >= kMaxQueuedBuffers);
  }
  if (!aliveFlag_ || !aliveFlag_->load(std::memory_order_acquire)) {
    return S_OK;
  }
  if (queueFull) {
    return kXaErrInvalidCall;
  }

  bool needLeaseAfterSubmit = false;
  {
    dxca::protocol::ScopedHierarchicalLock lock(mu_, dxca::protocol::LockLevel::Voice);
    if (!dxca::generated::xa2_guards::validateXa2SubmitCapacity(queueShadow_.buffersQueued(),
                                                                kMaxQueuedBuffers, uploadBytes,
                                                                64ull * 1024ull * 1024ull)) {
      return kXaErrInvalidCall;
    }
    const uint32_t bufferId = engine_.allocBufferId();
    if (bufferId == 0u) {
      return E_OUTOFMEMORY;
    }

    uint32_t poolOffset = 0u;
    uint8_t* poolBase = winedxca_pcm_pool_base();
    if (poolBase != nullptr && uploadBytes > 0u &&
        winedxca_alloc_pcm_slice(uploadBytes, 16u, &poolOffset)) {
      uint8_t* dst = poolBase + poolOffset;
      std::memcpy(dst, uploadPtr, uploadBytes);
      DxcaCmdBufferDataPayload bp{};
      bp.bufferId = bufferId;
      bp.format = decodedDxcaFormat_;
      bp.sampleRate = inputSampleRate_;
      bp.poolOffset = poolOffset;
      bp.byteLength = uploadBytes;
      if (!winedxca_submit_packet(DXCA_CMD_BUFFER_DATA, 0u, &bp, sizeof(bp), 1, nullptr)) {
        winedxca_upload_buffer_sync(bufferId, decodedDxcaFormat_, inputSampleRate_, uploadPtr,
                                    uploadBytes);
      }
    } else {
      static const uint8_t kSilent[8] = {};
      const uint8_t* safePtr = (uploadBytes > 0u && uploadPtr) ? uploadPtr : kSilent;
      const uint32_t safeLen = uploadBytes > 0u ? uploadBytes : decodedBytesPerFrame_;
      winedxca_upload_buffer_sync(bufferId, decodedDxcaFormat_, inputSampleRate_, safePtr, safeLen);
    }

    discontinuity_ = dxca::generated::frontend_math::stepXa2Discontinuity(discontinuity_, 1u);
    const uint32_t loopStartF = infiniteLoop ? static_cast<uint32_t>(loopPlan.loopStart) : 0u;
    const uint32_t loopLenF = infiniteLoop ? static_cast<uint32_t>(loopPlan.loopFrames) : 0u;
    if (queueShadow_.enqueue({
            .context = reinterpret_cast<uintptr_t>(context),
            .decodedFrames = totalQueuedFrames,
            .decodedBytes = uploadBytes,
            .effectiveFrames = totalQueuedFrames,
            .endOfStream = (xaFlags & 0x0040u) != 0u,  // XAUDIO2_END_OF_STREAM
            .loopCount = loopCount,
            .bufferId = bufferId,
            .infiniteLoop = infiniteLoop,
            .loopStartFrame = loopStartF,
            .loopLengthFrames = loopLenF,
        })) {
      highWaterSamplesPlayed_ = 0u;
    }

    if (voiceId_ != 0u) {
      const uint32_t qSeq = ++nextQueueSeq_;
      Xa2BatchGuard batch;
      DxcaCmdVoiceBufferPayload q{bufferId, qSeq, 0u, 0u, 0u, 0u};
      if (infiniteLoop) {
        q.loopStartFrame = loopStartF;
        q.loopLengthFrames = loopLenF;
        q.entryFlags = DXCA_VBUF_FLAG_LOOP_INFINITE;
      }
      winedxca_submit_packet(DXCA_CMD_VOICE_QUEUE_BUFFER, voiceId_, &q, sizeof(q), 1, nullptr);
      if (playing_ && engine_.isRunning()) {
        winedxca_submit_packet(DXCA_CMD_VOICE_PLAY, voiceId_, nullptr, 0u, 1, nullptr);
      }
    } else if (playing_ && engine_.isRunning()) {
      needLeaseAfterSubmit = true;
    }
  }
  if (needLeaseAfterSubmit) {
    uint32_t leasedVid = engine_.acquireVoiceForPlay(this);
    dxca::protocol::ScopedHierarchicalLock lock(mu_, dxca::protocol::LockLevel::Voice);
    if (voiceId_ == 0u && leasedVid != 0u && playing_ && queueShadow_.buffersQueued() > 0u) {
      Xa2BatchGuard batch;
      attachLeasedVoiceLocked(leasedVid);
      leasedVid = 0u;
      if (engine_.isRunning()) {
        winedxca_submit_packet(DXCA_CMD_VOICE_PLAY, voiceId_, nullptr, 0u, 1, nullptr);
      }
    }
    if (leasedVid != 0u) {
      engine_.freeVoiceId(leasedVid);
    }
  }
  return S_OK;
}

HRESULT SourceVoiceCore::flushBuffers() {
  dxca::protocol::ScopedHierarchicalLock lock(mu_, dxca::protocol::LockLevel::Voice);
  if (!valid_) {
    return kXaErrInvalidCall;
  }
  Xa2BatchGuard batch;
  advanceQueueLocked(pendingCallbackEvents_);
  const uint64_t playedNow = readCursorSamplesLocked();
  if (voiceId_ != 0u) {
    winedxca_submit_packet(DXCA_CMD_VOICE_STOP, voiceId_, nullptr, 0u, 1, nullptr);
    DxcaCmdVoiceParamsPayload vp{};
    vp.looping = 0u;
    vp.paramMask = DXCA_VPARAM_LOOPING;
    winedxca_submit_packet(DXCA_CMD_VOICE_SET_PARAMS, voiceId_, &vp, sizeof(vp), 0, nullptr);
  }
  // XAudio2 spec: FlushSourceBuffers preserves the voice's started/stopped state (`playing_`)
  // so subsequent SubmitSourceBuffer() immediately plays if Start() was already called.
  discontinuity_ = dxca::generated::frontend_math::stepXa2Discontinuity(discontinuity_, 2u);
  drainPendingDeletesLocked();
  std::vector<XaCallbackEvent> events;
  std::vector<uint32_t> flushedIds;
  queueShadow_.flushWithBufferIds(events, flushedIds);
  queueShadow_.syncProcessedWatermark(nextQueueSeq_);
  queueShadow_.syncBaseCompletedSamples(playedNow);
  highWaterSamplesPlayed_ = playedNow;
  for (const uint32_t bufId : flushedIds) {
    releaseBufferLocked(bufId);
  }
  // Deliver flushed OnBufferEnd callbacks asynchronously on the watcher thread to prevent
  // app-thread lock self-deadlock and preserve callback ordering under callbackDispatchMu_.
  for (const auto& ev : events) {
    if (ev.kind == XaCallbackEvent::Kind::BufferEnd) {
      pendingCallbackEvents_.push_back(ev);
    }
  }
  return S_OK;
}

bool SourceVoiceCore::readCursorSnapshotLocked(uint32_t& outProc, uint64_t& outPlayBytes,
                                               uint32_t& outState) const noexcept {
  if (!cursorSlot_) {
    return false;
  }
  DxcaSharedCursorSlot snap{};
  (void)dxcaReadCursorSlotConsistent(cursorSlot_, &snap);
  if (createSeqId_ != 0u && snap.notifyEpoch < createSeqId_) {
    return false;
  }
  outProc = snap.buffersProcessed;
  outPlayBytes = snap.playByteOffset;
  outState = snap.voiceState;
  return true;
}

void SourceVoiceCore::advanceQueueLocked(std::vector<XaCallbackEvent>& outEvents) {
  if (!cursorSlot_ || queueShadow_.buffersQueued() == 0u) {
    return;
  }
  uint32_t rawProc = 0u;
  uint64_t playBytes = 0u;
  uint32_t state = 0u;
  if (!readCursorSnapshotLocked(rawProc, playBytes, state)) {
    return;
  }
  bool resetHighWater = false;
  queueShadow_.advanceByProcessed(rawProc, state == DXCA_VOICE_PLAYING, outEvents, pendingDeletes_,
                                  &resetHighWater);
  if (resetHighWater) {
    highWaterSamplesPlayed_ = 0u;
  } else {
    highWaterSamplesPlayed_ =
        std::max(highWaterSamplesPlayed_, queueShadow_.baseCompletedSamples());
  }
}

uint64_t SourceVoiceCore::readCursorSamplesLocked() const {
  if (!cursorSlot_ || queueShadow_.buffersQueued() == 0u) {
    highWaterSamplesPlayed_ =
        std::max(highWaterSamplesPlayed_, queueShadow_.baseCompletedSamples());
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

void SourceVoiceCore::getStateZeroSyscall(uint32_t flags, void** outContext, uint32_t* outQueued,
                                          uint64_t* outSamples) {
  dxca::protocol::ScopedHierarchicalLock lock(mu_, dxca::protocol::LockLevel::Voice);
  advanceQueueLocked(pendingCallbackEvents_);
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
}

void SourceVoiceCore::pollCallbacks(std::vector<XaCallbackEvent>& eventsOut, CallbackSink*& sinkOut,
                                    uint32_t& bytesRequiredOut,
                                    std::shared_ptr<std::atomic<bool>>& aliveOut) {
  eventsOut.clear();
  bytesRequiredOut = 0u;
  dxca::protocol::ScopedHierarchicalLock lock(mu_, dxca::protocol::LockLevel::Voice);
  if (!pendingCallbackEvents_.empty()) {
    eventsOut.swap(pendingCallbackEvents_);
  }
  advanceQueueLocked(eventsOut);
  drainPendingDeletesLocked();
  if (voiceId_ != 0u && queueShadow_.buffersQueued() == 0u && !tailMuteAux_) {
    releaseVoiceLeaseLocked();
  }
  if (playing_ && !discontinuity_ && queueShadow_.buffersQueued() <= 1u) {
    const uint32_t quantumFrames = std::max<uint32_t>(inputSampleRate_ / 100u, 64u);
    bytesRequiredOut = quantumFrames * std::max<uint32_t>(decodedBytesPerFrame_, 2u);
  }
  sinkOut = callback_;
  aliveOut = aliveFlag_;
}

}  // namespace dxca::xaudio2
