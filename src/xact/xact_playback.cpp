// SPDX-License-Identifier: LGPL-2.1-or-later
// Layer 1: XACT Wave, WaveBank, Cue, and SoundBank implementations.
#include "xact_objects.hpp"

namespace dxca::xact::com {

uint32_t DxcaXactEngine::allocateVoice(const void* excludeOwner) {
  auto tryAllocFreeLocked = [this]() -> uint32_t {
    for (uint32_t i = 0u; i < kXactMaxVoices; ++i) {
      if (!voiceUsed_[i]) {
        voiceUsed_[i] = true;
        const uint32_t vid =
            dxca::generated::id_space::slotLeaseId(true, i, kXactVoiceBase, kXactMaxVoices);
        winedxca_submit_packet(DXCA_CMD_VOICE_CREATE, vid, nullptr, 0u, 1, nullptr);
        return vid;
      }
    }
    return 0u;
  };
  EnterCriticalSection(&cs_);
  if (uint32_t vid = tryAllocFreeLocked(); vid != 0u) {
    LeaveCriticalSection(&cs_);
    return vid;
  }
  // Pass 1: reclaim naturally completed one-shots.
  for (DxcaXactWave* w : waves_) {
    if (w && w != excludeOwner && w->leasedVoiceId() != 0u) {
      w->pollState();
    }
  }
  for (DxcaXactCue* c : cues_) {
    if (c && c != excludeOwner && c->leasedVoiceId() != 0u) {
      c->pollState();
    }
  }
  if (uint32_t vid = tryAllocFreeLocked(); vid != 0u) {
    LeaveCriticalSection(&cs_);
    return vid;
  }
  // Pass 2: evict best victim via Lean-proved dsShouldPreferVoiceVictim.
  DxcaXactWave* bestWave = nullptr;
  DxcaXactCue* bestCue = nullptr;
  uint32_t bestPriority = 0u;
  bool bestLooping = false;
  uint64_t bestSerial = 0u;
  for (DxcaXactWave* w : waves_) {
    if (!w || w == excludeOwner || w->leasedVoiceId() == 0u) {
      continue;
    }
    const bool hasBest = (bestWave != nullptr || bestCue != nullptr);
    const uint32_t candPrio = w->isPlayingState() ? 1u : 0u;
    if (dxca::generated::frontend_math::dsShouldPreferVoiceVictim(
            true, false, candPrio, w->isLoopingVoice(), w->playSerial(), hasBest, bestPriority,
            bestLooping, bestSerial)) {
      bestWave = w;
      bestCue = nullptr;
      bestPriority = candPrio;
      bestLooping = w->isLoopingVoice();
      bestSerial = w->playSerial();
    }
  }
  for (DxcaXactCue* c : cues_) {
    if (!c || c == excludeOwner || c->leasedVoiceId() == 0u) {
      continue;
    }
    const bool hasBest = (bestWave != nullptr || bestCue != nullptr);
    const uint32_t candPrio = c->isPlayingState() ? 1u : 0u;
    if (dxca::generated::frontend_math::dsShouldPreferVoiceVictim(
            true, false, candPrio, c->isLoopingVoice(), c->playSerial(), hasBest, bestPriority,
            bestLooping, bestSerial)) {
      bestWave = nullptr;
      bestCue = c;
      bestPriority = candPrio;
      bestLooping = c->isLoopingVoice();
      bestSerial = c->playSerial();
    }
  }
  if (bestWave) {
    bestWave->evictVoiceLeaseLocked();
  } else if (bestCue) {
    bestCue->evictVoiceLeaseLocked();
  }
  const uint32_t vid = tryAllocFreeLocked();
  LeaveCriticalSection(&cs_);
  return vid;
}

void DxcaXactWave::evictVoiceLeaseLocked() {
  if (voiceId_ != 0u) {
    engine_->releaseVoice(voiceId_);
    voiceId_ = 0u;
  }
  state_ = kXactStateStopped;
}

void DxcaXactCue::evictVoiceLeaseLocked() {
  engine_->releaseCueCategorySlot(meta_.category, instanceId_);
  if (voiceId_ != 0u) {
    engine_->releaseVoice(voiceId_);
    voiceId_ = 0u;
  }
  if (state_ != kXactStateStopped) {
    state_ = kXactStateStopped;
    engine_->emitNotification(kNotifyCueStop, cueIndex_, soundBank_, nullptr, this, nullptr);
  }
}

HRESULT STDMETHODCALLTYPE DxcaXactWave::Destroy() {
  engine_->lockEngine();
  if (voiceId_ != 0u) {
    engine_->releaseVoice(voiceId_);
    voiceId_ = 0u;
  }
  engine_->unlockEngine();
  engine_->untrackAndDeleteWave(this);
  return S_OK;
}

HRESULT STDMETHODCALLTYPE DxcaXactWave::Play() {
  engine_->lockEngine();
  engine_->beginDeferNotifsLocked();
  if (pcm16_.empty()) {
    state_ = kXactStateStopped;
    engine_->endDeferNotifsAndUnlock();
    return S_OK;
  }
  if (voiceId_ == 0u) {
    voiceId_ = engine_->allocateVoice(this);
  }
  if (voiceId_ == 0u) {
    state_ = kXactStateStopped;
    engine_->endDeferNotifsAndUnlock();
    return E_FAIL;
  }
  if (!engine_->submitPcmToVoice(voiceId_, pcm16_.data(), pcm16_.size(), channels_, sampleRate_,
                                 std::clamp(volume_ * matrixGain_, 0.0f, 4.0f),
                                 xactPitchCentsToRatio(pitchCents_), loopCount_ == 255u,
                                 &playLifecycleSeq_)) {
    engine_->releaseVoice(voiceId_);
    voiceId_ = 0u;
    state_ = kXactStateStopped;
    engine_->endDeferNotifsAndUnlock();
    return E_FAIL;
  }
  if (pan_ != 0.0f) {
    DxcaCmdVoiceParamsPayload vp{};
    vp.pan = pan_;
    vp.paramMask = DXCA_VPARAM_PAN;
    winedxca_submit_packet(DXCA_CMD_VOICE_SET_PARAMS, voiceId_, &vp, sizeof(vp), 0, nullptr);
  }
  playSerial_ = engine_->nextPlaySerial();
  state_ = kXactStatePlaying;
  engine_->endDeferNotifsAndUnlock();
  return S_OK;
}

HRESULT STDMETHODCALLTYPE DxcaXactWave::Stop(DWORD) {
  engine_->lockEngine();
  if (voiceId_ != 0u) {
    engine_->releaseVoice(voiceId_);
    voiceId_ = 0u;
  }
  state_ = kXactStateStopped;
  engine_->unlockEngine();
  return S_OK;
}

HRESULT STDMETHODCALLTYPE DxcaXactWave::Pause(BOOL fPause) {
  engine_->lockEngine();
  const auto step =
      dxca::generated::peripheral_guards::stepXactPlaybackPause(state_, fPause != FALSE);
  if (!step.shouldEmit) {
    engine_->unlockEngine();
    return S_OK;
  }
  if (voiceId_ != 0u) {
    winedxca_submit_packet(fPause ? DXCA_CMD_VOICE_PAUSE : DXCA_CMD_VOICE_PLAY, voiceId_, nullptr,
                           0u, 1, nullptr);
  }
  state_ = static_cast<uint32_t>(step.nextState);
  engine_->unlockEngine();
  return S_OK;
}

HRESULT STDMETHODCALLTYPE DxcaXactWave::SetPitch(int16_t pitch) {
  pitchCents_ = static_cast<float>(pitch);
  if (voiceId_ != 0u) {
    DxcaCmdVoiceParamsPayload vp{};
    vp.pitch = xactPitchCentsToRatio(pitchCents_);
    vp.paramMask = DXCA_VPARAM_PITCH;
    winedxca_submit_packet(DXCA_CMD_VOICE_SET_PARAMS, voiceId_, &vp, sizeof(vp), 0, nullptr);
  }
  return S_OK;
}

HRESULT STDMETHODCALLTYPE DxcaXactWave::SetVolume(float volume) {
  volume_ = dxca::xact::clampXactLinearGain(volume);
  if (voiceId_ != 0u) {
    DxcaCmdVoiceParamsPayload vp{};
    vp.gain = dxca::xact::clampXactLinearGain(volume_ * matrixGain_);
    vp.pan = pan_;
    vp.paramMask = DXCA_VPARAM_GAIN | DXCA_VPARAM_PAN;
    winedxca_submit_packet(DXCA_CMD_VOICE_SET_PARAMS, voiceId_, &vp, sizeof(vp), 0, nullptr);
  }
  return S_OK;
}

static void xactMatrixToGainPan(uint32_t srcCh, uint32_t dstCh, const float* mat, float& outGain,
                                float& outPan) noexcept {
  outGain = 1.0f;
  outPan = 0.0f;
  if (!mat || srcCh == 0u || dstCh == 0u) return;
  auto safeMag = [](float v) noexcept -> float { return std::isfinite(v) ? std::fabs(v) : 0.0f; };
  float sumL = 0.0f;
  float sumR = 0.0f;
  // XACT SetMatrixCoefficients layout: mat[dst * srcCh + src] (dst rows x src cols).
  for (uint32_t s = 0u; s < srcCh; ++s) {
    sumL += safeMag(mat[s]);
    sumR += safeMag(dstCh >= 2u ? mat[static_cast<size_t>(srcCh) + s] : mat[s]);
  }
  const uint64_t lM = static_cast<uint64_t>(
      std::llround(std::clamp(static_cast<double>(sumL) * 1000.0, 0.0, 1.0e8)));
  const uint64_t rM = static_cast<uint64_t>(
      std::llround(std::clamp(static_cast<double>(sumR) * 1000.0, 0.0, 1.0e8)));
  const auto gp = dxca::generated::spatial_ca::computeMatrixGainPanMilli(lM, rM, 4000u);
  outGain = static_cast<float>(gp.gainMilli) * 0.001f;
  outPan = static_cast<float>(gp.panMilli) * 0.001f;
}

HRESULT STDMETHODCALLTYPE DxcaXactWave::SetMatrixCoefficients(uint32_t srcCh, uint32_t dstCh,
                                                              float* mat) {
  if (!mat || srcCh == 0u || dstCh == 0u) return E_INVALIDARG;
  xactMatrixToGainPan(srcCh, dstCh, mat, matrixGain_, pan_);
  if (voiceId_ != 0u) {
    DxcaCmdVoiceParamsPayload vp{};
    vp.gain = dxca::xact::clampXactLinearGain(volume_ * matrixGain_);
    vp.pan = pan_;
    vp.paramMask = DXCA_VPARAM_GAIN | DXCA_VPARAM_PAN;
    winedxca_submit_packet(DXCA_CMD_VOICE_SET_PARAMS, voiceId_, &vp, sizeof(vp), 0, nullptr);
  }
  return S_OK;
}

#pragma pack(push, 1)
struct XactWavePropertiesWire {
  char friendlyName[64];
  uint32_t formatMiniHeader;
  uint32_t durationInSamples;
  uint32_t loopStartSample;
  uint32_t loopTotalSamples;
  BOOL streaming;
};
struct XactWaveInstancePropertiesWire {
  XactWavePropertiesWire properties;
  BOOL backgroundMusic;
};
#pragma pack(pop)
static_assert(sizeof(XactWavePropertiesWire) == 84u);
static_assert(sizeof(XactWaveInstancePropertiesWire) == 88u);

HRESULT STDMETHODCALLTYPE DxcaXactWave::GetProperties(void* pProperties) {
  if (!pProperties) return E_POINTER;
  XactWaveInstancePropertiesWire wire{};
  std::snprintf(wire.properties.friendlyName, sizeof(wire.properties.friendlyName), "%s",
                waveName_.c_str());
  wire.properties.formatMiniHeader =
      encodePackedWaveFormat(fmtInfo_.codec, fmtInfo_.channels, fmtInfo_.sampleRate,
                             fmtInfo_.blockAlign, fmtInfo_.bitsPerSample >= 16u);
  wire.properties.durationInSamples =
      fmtInfo_.durationSamples != 0u
          ? fmtInfo_.durationSamples
          : static_cast<uint32_t>(pcm16_.size() / std::max<uint16_t>(1u, channels_));
  wire.properties.loopStartSample = loopStart_;
  wire.properties.loopTotalSamples = loopLength_;
  wire.backgroundMusic = FALSE;
  std::memcpy(pProperties, &wire, sizeof(wire));
  return S_OK;
}

void DxcaXactWave::pollState() {
  if (state_ != kXactStatePlaying || voiceId_ == 0u) return;
  if (const DxcaSharedCursorSlot* slot = winedxca_get_cursor_slot(voiceId_)) {
    DxcaSharedCursorSlot snap{};
    (void)dxcaReadCursorSlotConsistent(slot, &snap);
    if (snap.notifyEpoch >= playLifecycleSeq_ && snap.voiceState == DXCA_VOICE_STOPPED) {
      engine_->releaseVoice(voiceId_);
      voiceId_ = 0u;
      state_ = kXactStateStopped;
    }
  }
}

HRESULT STDMETHODCALLTYPE DxcaXactWaveBank::Destroy() {
  engine_->untrackAndDeleteWaveBank(this);
  return S_OK;
}

#if !DXCA_XACT_LEGACY20
HRESULT STDMETHODCALLTYPE DxcaXactWaveBank::GetWaveProperties(uint16_t nWaveIndex,
                                                              void* pWaveProperties) {
  if (!pWaveProperties) return E_POINTER;
  if (nWaveIndex >= parsed_.entries.size()) return E_INVALIDARG;
  const WaveEntry& e = parsed_.entries[nWaveIndex];
  XactWavePropertiesWire wire{};
  std::snprintf(wire.friendlyName, sizeof(wire.friendlyName), "%s", e.name.c_str());
  wire.formatMiniHeader =
      encodePackedWaveFormat(e.format.codec, e.format.channels, e.format.sampleRate,
                             e.format.blockAlign, e.format.bitsPerSample >= 16u);
  wire.durationInSamples = e.format.durationSamples;
  wire.loopStartSample = e.loopStart;
  wire.loopTotalSamples = e.loopLength;
  std::memcpy(pWaveProperties, &wire, sizeof(wire));
  return S_OK;
}

HRESULT STDMETHODCALLTYPE DxcaXactWaveBank::Stop(uint16_t nWaveIndex, DWORD dwFlags) {
  engine_->stopWavesForBank(this, nWaveIndex, dwFlags);
  return S_OK;
}
#endif

HRESULT STDMETHODCALLTYPE DxcaXactWaveBank::Prepare(uint16_t nWaveIndex, DWORD dwFlags,
                                                    DWORD dwPlayOffset, uint8_t nLoopCount,
                                                    IXact3WaveCom** ppWave) {
  if (!ppWave) return E_POINTER;
  if (nWaveIndex >= parsed_.entries.size()) return E_INVALIDARG;
  std::vector<int16_t> pcm;
  (void)decodeWaveEntryPcm16(raw_, parsed_, nWaveIndex, pcm);
  const WaveEntry& entry = parsed_.entries[nWaveIndex];
  DxcaXactEngine::applyPlayOffsetToPcm16(pcm, entry.format, dwFlags, dwPlayOffset);
  auto* w = new (std::nothrow)
      DxcaXactWave(engine_, this, nWaveIndex, entry.name, entry.format, entry.loopStart,
                   entry.loopLength, std::move(pcm), nLoopCount);
  if (!w) return E_OUTOFMEMORY;
  engine_->trackWave(w);
  *ppWave = w;
  return S_OK;
}

HRESULT STDMETHODCALLTYPE DxcaXactWaveBank::Play(uint16_t nWaveIndex, DWORD flags, DWORD playOff,
                                                 uint8_t loopCount, IXact3WaveCom** ppWave) {
  IXact3WaveCom* w = nullptr;
  const HRESULT hr = Prepare(nWaveIndex, flags, playOff, loopCount, &w);
  if (FAILED(hr)) return hr;
  if (!ppWave) {
    static_cast<DxcaXactWave*>(w)->setAutoReclaim(true);
  }
  (void)w->Play();
  if (ppWave) *ppWave = w;
  return S_OK;
}

HRESULT STDMETHODCALLTYPE DxcaXactCue::Play() {
  engine_->lockEngine();
  engine_->beginDeferNotifsLocked();
  if (meta_.variations.empty()) {
    state_ = kXactStateStopped;
    engine_->endDeferNotifsAndUnlock();
    return E_FAIL;
  }
  size_t pickIdx = 0u;
  if (meta_.variations.size() > 1u) {
    const uint8_t roll = static_cast<uint8_t>((instanceId_ * 73u + 19u) & 0xFFu);
    bool matched = false;
    for (size_t i = 0u; i < meta_.variations.size(); ++i) {
      if (roll >= meta_.variations[i].weightMin && roll <= meta_.variations[i].weightMax) {
        pickIdx = i;
        matched = true;
        break;
      }
    }
    if (!matched) {
      pickIdx = static_cast<size_t>(instanceId_) % meta_.variations.size();
    }
  }
  const SoundVariation& v = meta_.variations[pickIdx];
  std::string preferredWb;
  if (soundBank_ && v.waveBankIndex < soundBank_->parsed().waveBankNames.size()) {
    preferredWb = soundBank_->parsed().waveBankNames[v.waveBankIndex];
  }
  std::vector<int16_t> pcm;
  uint16_t ch = 1u;
  uint32_t rate = 48000u;
  bool hasLoop = false;
  if (!engine_->decodeWaveFromBanks(preferredWb, v.waveBankIndex, v.waveIndex, pcm, &ch, &rate,
                                    &hasLoop) ||
      pcm.empty()) {
    state_ = kXactStateStopped;
    engine_->endDeferNotifsAndUnlock();
    return S_OK;
  }
  float rpcVolDb = 0.0f;
  float rpcPitchCents = 0.0f;
  engine_->computeRpcDeltas(rpcVolDb, rpcPitchCents, &localVars_, &localVarSet_);
  const float gain = xactDbToLinear(meta_.volumeDb + rpcVolDb) *
                     engine_->categoryVolume(meta_.category) * matrixGain_;
  if (!engine_->acquireCueCategorySlot(meta_.category, instanceId_, gain, this)) {
    state_ = kXactStateStopped;
    engine_->endDeferNotifsAndUnlock();
    return E_FAIL;
  }
  if (voiceId_ == 0u) {
    voiceId_ = engine_->allocateVoice(this);
  }
  if (voiceId_ == 0u) {
    engine_->releaseCueCategorySlot(meta_.category, instanceId_);
    state_ = kXactStateStopped;
    engine_->endDeferNotifsAndUnlock();
    return E_FAIL;
  }
  const float pitchRatio = xactPitchCentsToRatio(meta_.pitchCents + rpcPitchCents);
  if (!engine_->submitPcmToVoice(voiceId_, pcm.data(), pcm.size(), ch, rate, gain, pitchRatio,
                                 hasLoop, &playLifecycleSeq_)) {
    engine_->releaseCueCategorySlot(meta_.category, instanceId_);
    engine_->releaseVoice(voiceId_);
    voiceId_ = 0u;
    state_ = kXactStateStopped;
    engine_->endDeferNotifsAndUnlock();
    return E_FAIL;
  }
  if (pan_ != 0.0f) {
    DxcaCmdVoiceParamsPayload vp{};
    vp.pan = pan_;
    vp.paramMask = DXCA_VPARAM_PAN;
    winedxca_submit_packet(DXCA_CMD_VOICE_SET_PARAMS, voiceId_, &vp, sizeof(vp), 0, nullptr);
  }
  looping_ = hasLoop;
  playSerial_ = engine_->nextPlaySerial();
  state_ = kXactStatePlaying;
  engine_->endDeferNotifsAndUnlock();
  return S_OK;
}

void DxcaXactCue::refreshVoiceParams() {
  engine_->lockEngine();
  if (voiceId_ == 0u || (state_ != kXactStatePlaying && state_ != kXactStatePaused)) {
    engine_->unlockEngine();
    return;
  }
  float rpcVolDb = 0.0f;
  float rpcPitchCents = 0.0f;
  engine_->computeRpcDeltas(rpcVolDb, rpcPitchCents, &localVars_, &localVarSet_);
  DxcaCmdVoiceParamsPayload vp{};
  vp.gain = dxca::xact::clampXactLinearGain(xactDbToLinear(meta_.volumeDb + rpcVolDb) *
                                            engine_->categoryVolume(meta_.category) * matrixGain_);
  vp.pitch = std::clamp(xactPitchCentsToRatio(meta_.pitchCents + rpcPitchCents), 0.25f, 4.0f);
  vp.pan = pan_;
  vp.paramMask = DXCA_VPARAM_GAIN | DXCA_VPARAM_PITCH | DXCA_VPARAM_PAN;
  winedxca_submit_packet(DXCA_CMD_VOICE_SET_PARAMS, voiceId_, &vp, sizeof(vp), 0, nullptr);
  engine_->unlockEngine();
}

HRESULT STDMETHODCALLTYPE DxcaXactCue::SetMatrixCoefficients(uint32_t srcCh, uint32_t dstCh,
                                                             float* mat) {
  if (!mat || srcCh == 0u || dstCh == 0u) return E_INVALIDARG;
  engine_->lockEngine();
  xactMatrixToGainPan(srcCh, dstCh, mat, matrixGain_, pan_);
  refreshVoiceParams();
  engine_->unlockEngine();
  return S_OK;
}

HRESULT STDMETHODCALLTYPE DxcaXactCue::Stop(DWORD) {
  engine_->lockEngine();
  engine_->beginDeferNotifsLocked();
  engine_->releaseCueCategorySlot(meta_.category, instanceId_);
  if (voiceId_ != 0u) {
    engine_->releaseVoice(voiceId_);
    voiceId_ = 0u;
  }
  if (state_ != kXactStateStopped) {
    state_ = kXactStateStopped;
    engine_->emitNotification(kNotifyCueStop, cueIndex_, soundBank_, nullptr, this, nullptr);
  }
  engine_->endDeferNotifsAndUnlock();
  return S_OK;
}

HRESULT STDMETHODCALLTYPE DxcaXactCue::Destroy() {
  engine_->lockEngine();
  if (voiceId_ != 0u) {
    engine_->releaseVoice(voiceId_);
    voiceId_ = 0u;
  }
  engine_->unlockEngine();
  engine_->untrackAndDeleteCue(this);
  return S_OK;
}

uint16_t STDMETHODCALLTYPE DxcaXactCue::GetVariableIndex(const char* szFriendlyName) {
  return engine_ ? engine_->GetGlobalVariableIndex(szFriendlyName) : 0xFFFFu;
}

HRESULT STDMETHODCALLTYPE DxcaXactCue::SetVariable(uint16_t nIndex, float nValue) {
  if (!dxca::generated::peripheral_guards::validateXactVarIndex(nIndex, kMaxVariables)) {
    return E_INVALIDARG;
  }
  localVars_[nIndex] = nValue;
  localVarSet_[nIndex] = true;
  refreshVoiceParams();
  return S_OK;
}

HRESULT STDMETHODCALLTYPE DxcaXactCue::GetVariable(uint16_t nIndex, float* nValue) {
  if (!nValue) return E_POINTER;
  if (!dxca::generated::peripheral_guards::validateXactVarIndex(nIndex, kMaxVariables)) {
    return E_INVALIDARG;
  }
  *nValue = localVars_[nIndex];
  return S_OK;
}

HRESULT STDMETHODCALLTYPE DxcaXactCue::Pause(BOOL fPause) {
  const auto step =
      dxca::generated::peripheral_guards::stepXactPlaybackPause(state_, fPause != FALSE);
  if (!step.shouldEmit) return S_OK;
  if (voiceId_ != 0u) {
    winedxca_submit_packet(fPause ? DXCA_CMD_VOICE_PAUSE : DXCA_CMD_VOICE_PLAY, voiceId_, nullptr,
                           0u, 1, nullptr);
  }
  state_ = static_cast<uint32_t>(step.nextState);
  return S_OK;
}

void DxcaXactCue::pollState() {
  if (state_ != kXactStatePlaying || voiceId_ == 0u) return;
  if (const DxcaSharedCursorSlot* slot = winedxca_get_cursor_slot(voiceId_)) {
    DxcaSharedCursorSlot snap{};
    (void)dxcaReadCursorSlotConsistent(slot, &snap);
    if (snap.notifyEpoch >= playLifecycleSeq_ && snap.voiceState == DXCA_VOICE_STOPPED) {
      engine_->releaseCueCategorySlot(meta_.category, instanceId_);
      engine_->releaseVoice(voiceId_);
      voiceId_ = 0u;
      state_ = kXactStateStopped;
      engine_->emitNotification(kNotifyCueStop, cueIndex_, soundBank_, nullptr, this, nullptr);
    }
  }
}

HRESULT STDMETHODCALLTYPE DxcaXactSoundBank::Prepare(uint16_t nCueIndex, DWORD, LONG,
                                                     IXact3CueCom** ppCue) {
  if (!ppCue) return E_POINTER;
  if (nCueIndex >= parsed_.cues.size()) return E_INVALIDARG;
  auto* cue = new (std::nothrow) DxcaXactCue(engine_, this, nCueIndex, parsed_.cues[nCueIndex]);
  if (!cue) return E_OUTOFMEMORY;
  engine_->trackCue(cue);
  *ppCue = cue;
  return S_OK;
}

HRESULT STDMETHODCALLTYPE DxcaXactSoundBank::Play(uint16_t nCueIndex, DWORD flags, LONG timeOff,
                                                  IXact3CueCom** ppCue) {
  IXact3CueCom* cue = nullptr;
  const HRESULT hr = Prepare(nCueIndex, flags, timeOff, &cue);
  if (FAILED(hr)) return hr;
  if (!ppCue) {
    static_cast<DxcaXactCue*>(cue)->setAutoReclaim(true);
  }
  (void)cue->Play();
  if (ppCue) *ppCue = cue;
  return S_OK;
}

HRESULT STDMETHODCALLTYPE DxcaXactSoundBank::Stop(uint16_t nCueIndex, DWORD dwFlags) {
  engine_->stopCuesForSoundBank(this, nCueIndex, dwFlags);
  return S_OK;
}

HRESULT STDMETHODCALLTYPE DxcaXactSoundBank::Destroy() {
  engine_->untrackAndDeleteSoundBank(this);
  return S_OK;
}

}  // namespace dxca::xact::com
