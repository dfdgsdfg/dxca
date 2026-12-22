// @formal-binding: F-BACK-1.4, F-BACK-1.5, F-BACK-2.1, F-BACK-2.2 | lean: DxcaCore.RtRings, DxcaCore.OpenAlAndDspBounds, DxcaCore.GraphAndHrir, DxcaCore.EfxSchema, DxcaCore.SpatialAndCoreAudio
#include "dsp/mixer_rt.hpp"
#include "dsp_math_internal.hpp"
#include "generated/spatial_ca.generated.hpp"
#include "dxca/id_space.h"
#include "protocol/efx_ir.hpp"
#include "protocol/wire_validate.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace dxca::dsp {

using namespace detail;

namespace {

inline bool isEaxAuxSlotId(uint32_t slotId) noexcept {
  return (slotId >= DXCA_OPENAL_EAX_AUX_SLOT_BASE &&
          slotId < DXCA_OPENAL_EAX_AUX_SLOT_BASE + DXCA_OPENAL_EAX_AUX_SLOT_COUNT) ||
         (slotId >= DXCA_DSOUND_EAX_AUX_SLOT_BASE &&
          slotId < DXCA_DSOUND_EAX_AUX_SLOT_BASE + DXCA_DSOUND_EAX_AUX_SLOT_COUNT);
}

void atomicPublishCursor(DxcaSharedCursorSlot* slot, uint64_t epoch, uint64_t playBytes,
                         uint64_t writeSafeBytes, uint32_t processed, uint32_t voiceState,
                         uint32_t lifecycleSeq, uint32_t underruns) noexcept {
  // Odd/even Boehm seqlock in reserved[0] prevents torn multi-field cursor snapshots on PE.
  const uint64_t seq = __atomic_load_n(&slot->reserved[0], __ATOMIC_RELAXED);
  __atomic_store_n(&slot->reserved[0], seq + 1u, __ATOMIC_RELAXED);
  __atomic_thread_fence(__ATOMIC_RELEASE);
  __atomic_store_n(&slot->playByteOffset, playBytes, __ATOMIC_RELAXED);
  __atomic_store_n(&slot->writeSafeByteOffset, writeSafeBytes, __ATOMIC_RELAXED);
  __atomic_store_n(&slot->buffersProcessed, processed, __ATOMIC_RELAXED);
  __atomic_store_n(&slot->voiceState, voiceState, __ATOMIC_RELAXED);
  __atomic_store_n(&slot->underrunCount, underruns, __ATOMIC_RELAXED);
  __atomic_store_n(&slot->notifyEpoch, lifecycleSeq, __ATOMIC_RELAXED);
  __atomic_store_n(&slot->completedRenderEpoch, epoch, __ATOMIC_RELAXED);
  __atomic_store_n(&slot->reserved[0], seq + 2u, __ATOMIC_RELEASE);
}

}  // namespace

void MixerRt::buildSincLut() noexcept DXCA_RT_NONBLOCKING {
  for (uint32_t p = 0u; p < kSincPhases; ++p) {
    const double frac = static_cast<double>(p) / static_cast<double>(kSincPhases);
    double sum = 0.0;
    for (uint32_t t = 0u; t < kSincTaps; ++t) {
      const double x = static_cast<double>(static_cast<int32_t>(t) - 3) - frac;
      double sinc = 1.0;
      if (std::fabs(x) > 1.0e-7) {
        const double px = static_cast<double>(kPi) * x;
        sinc = std::sin(px) / px;
      }
      const double win = 0.5 * (1.0 + std::cos(static_cast<double>(kPi) * x / 4.0));
      const double w = sinc * win;
      sincLut_[p][t] = static_cast<float>(w);
      sum += w;
    }
    if (sum > 1.0e-7) {
      const float invSum = static_cast<float>(1.0 / sum);
      for (uint32_t t = 0u; t < kSincTaps; ++t) {
        sincLut_[p][t] *= invSum;
      }
    }
  }
  sincLutReady_ = true;
}

void MixerRt::reset() noexcept DXCA_RT_NONBLOCKING {
  listener_ = ListenerState{};
  distanceModel_ = DXCA_DIST_INVERSE_CLAMPED;
  dopplerFactor_ = 1.0f;
  dopplerVelocity_ = 1.0f;
  speedOfSound_ = 343.3f;
  resamplerMode_ = DXCA_RESAMPLER_LINEAR;
  eaxEnabled_ = 1u;
  hrtfMode_.store(0u, std::memory_order_release);
  hrtfProfile_.store(DXCA_HRTF_PROFILE_FAST, std::memory_order_release);
  customHrirTable_.store(nullptr, std::memory_order_release);
  defaultKemarOverride_.store(nullptr, std::memory_order_release);
  buildDefaultKemarTable(48000u, defaultKemarTable_);
  if (!sincLutReady_) {
    buildSincLut();
  }
  headQuatSeq_.store(0u, std::memory_order_relaxed);
  headQuatW_.store(1.0f, std::memory_order_relaxed);
  headQuatX_.store(0.0f, std::memory_order_relaxed);
  headQuatY_.store(0.0f, std::memory_order_relaxed);
  headQuatZ_.store(0.0f, std::memory_order_relaxed);
  lastSampleRate_ = 48000u;
  dcEstL_ = 0.0f;
  dcEstR_ = 0.0f;
  focusCurrentGain_ = 1.0f;
  declickFramesTotal_ = 0u;
  declickFramesRemaining_ = 0u;
  focusTargetGain_.store(1.0f, std::memory_order_release);
  declickPendingFrames_.store(0u, std::memory_order_release);
  activeVoiceCount_.store(0u, std::memory_order_release);

  buildSincLut();

  for (auto& buf : buffers_) {
    buf = RtBufferView{};
  }
  for (auto& voice : voices_) {
    voice = VoiceSlot{};
  }
  for (auto& eff : effects_) {
    eff = DxcaCmdEfxEffectPayload{};
  }
  for (auto& flt : filters_) {
    flt = FilterParams{};
  }
  for (auto& slot : auxSlots_) {
    slot = AuxSlotState{};
  }
  for (auto& rev : reverbStates_) {
    rev.reset();
  }
  for (auto& auxEff : auxEffectStates_) {
    auxEff.reset();
  }
  cmdWriteIdx_.store(0u, std::memory_order_relaxed);
  cmdReadIdx_.store(0u, std::memory_order_relaxed);
  nextCmdSeq_ = 1u;
  appliedCmdSeq_ = 0u;
  completedRenderEpoch_.store(0u, std::memory_order_relaxed);
  completedCmdSeq_.store(0u, std::memory_order_relaxed);
  underrunCount_.store(0u, std::memory_order_relaxed);
  tapWriteFrame_.store(0u, std::memory_order_relaxed);
  tapReadFrame_.store(0u, std::memory_order_relaxed);
}

bool MixerRt::tryPushCommand(const RtCommand& cmd,
                             uint64_t* outCmdSeq) noexcept DXCA_RT_NONBLOCKING {
  const uint32_t w = cmdWriteIdx_.load(std::memory_order_relaxed);
  const uint32_t r = cmdReadIdx_.load(std::memory_order_acquire);
  const auto step = dxca::generated::wire::cmdRingPush(kRtCmdCapacity, w, r);
  if (!step.ok) {
    return false;
  }
  const uint64_t seq = nextCmdSeq_++;
  cmdRing_[step.slotIdx] = cmd;
  cmdRing_[step.slotIdx].cmdSeq = seq;
  cmdWriteIdx_.store(static_cast<uint32_t>(step.nextIdx), std::memory_order_release);
  if (outCmdSeq) {
    *outCmdSeq = seq;
  }
  return true;
}

uint64_t MixerRt::completedRenderEpoch() const noexcept DXCA_RT_NONBLOCKING {
  return completedRenderEpoch_.load(std::memory_order_acquire);
}

uint64_t MixerRt::completedCmdSeq() const noexcept DXCA_RT_NONBLOCKING {
  return completedCmdSeq_.load(std::memory_order_acquire);
}

uint64_t MixerRt::underrunCount() const noexcept DXCA_RT_NONBLOCKING {
  return underrunCount_.load(std::memory_order_relaxed);
}

void MixerRt::recordUnderrun() noexcept DXCA_RT_NONBLOCKING {
  underrunCount_.fetch_add(1u, std::memory_order_relaxed);
}

void MixerRt::setTapEnabled(bool enabled) noexcept DXCA_RT_NONBLOCKING {
  tapEnabled_.store(enabled, std::memory_order_release);
}

bool MixerRt::tapEnabled() const noexcept DXCA_RT_NONBLOCKING {
  return tapEnabled_.load(std::memory_order_acquire);
}

uint32_t MixerRt::drainTapStereo(float* outStereo,
                                 uint32_t maxFrames) noexcept DXCA_RT_NONBLOCKING {
  if (!outStereo || maxFrames == 0u) {
    return 0u;
  }
  const uint32_t w = tapWriteFrame_.load(std::memory_order_acquire);
  const uint32_t r = tapReadFrame_.load(std::memory_order_relaxed);
  const uint32_t avail = w - r;
  const uint32_t toCopy = avail < maxFrames ? avail : maxFrames;
  const uint32_t mask = kTapRingCapacityFrames - 1u;
  for (uint32_t i = 0u; i < toCopy; ++i) {
    const uint32_t idx = ((r + i) & mask) * 2u;
    outStereo[i * 2u] = tapSamples_[idx];
    outStereo[i * 2u + 1u] = tapSamples_[idx + 1u];
  }
  tapReadFrame_.store(r + toCopy, std::memory_order_release);
  return toCopy;
}

void MixerRt::writeTapStereo(const float* stereo,
                             uint32_t frameCount) noexcept DXCA_RT_NONBLOCKING {
  if (!tapEnabled_.load(std::memory_order_relaxed) || !stereo || frameCount == 0u) {
    return;
  }
  const uint32_t w = tapWriteFrame_.load(std::memory_order_relaxed);
  const uint32_t r = tapReadFrame_.load(std::memory_order_acquire);
  const uint32_t used = w - r;
  const uint32_t freeFrames = used < kTapRingCapacityFrames ? (kTapRingCapacityFrames - used) : 0u;
  const uint32_t toWrite = frameCount < freeFrames ? frameCount : freeFrames;
  const uint32_t mask = kTapRingCapacityFrames - 1u;
  for (uint32_t i = 0u; i < toWrite; ++i) {
    const uint32_t idx = ((w + i) & mask) * 2u;
    tapSamples_[idx] = stereo[i * 2u];
    tapSamples_[idx + 1u] = stereo[i * 2u + 1u];
  }
  tapWriteFrame_.store(w + toWrite, std::memory_order_release);
}

void MixerRt::updateVoiceFilterConfigs(VoiceSlot& voice,
                                       uint32_t sampleRate) noexcept DXCA_RT_NONBLOCKING {
  const float sr = static_cast<float>(sampleRate > 0u ? sampleRate : 48000u);
  if (voice.directFilterId > 0u && voice.directFilterId < kMaxEfxFilters) {
    const FilterParams& fp = filters_[voice.directFilterId];
    voice.directBiquad.configure(fp.type, fp.gain, fp.gainHf, fp.gainLf, sr);
  } else if ((voice.inlineFilterFlags & 1u) != 0u) {
    voice.directBiquad.configure(DXCA_EFX_FILTER_LOWPASS, voice.directInlineGain,
                                 voice.directInlineGainHf, 1.0f, sr);
  } else {
    voice.directBiquad.configure(DXCA_EFX_FILTER_NULL, 1.0f, 1.0f, 1.0f, sr);
  }
  for (uint32_t s = 0u; s < kMaxVoiceAuxSends; ++s) {
    const uint32_t fid = voice.auxFilterIds[s];
    if (fid > 0u && fid < kMaxEfxFilters) {
      const FilterParams& fp = filters_[fid];
      voice.auxBiquads[s].configure(fp.type, fp.gain, fp.gainHf, fp.gainLf, sr);
    } else if ((voice.inlineFilterFlags & (1u << (1u + s))) != 0u) {
      voice.auxBiquads[s].configure(DXCA_EFX_FILTER_LOWPASS, voice.auxInlineGain[s],
                                    voice.auxInlineGainHf[s], 1.0f, sr);
    } else {
      voice.auxBiquads[s].configure(DXCA_EFX_FILTER_NULL, 1.0f, 1.0f, 1.0f, sr);
    }
  }
}

void MixerRt::refreshAllVoiceFilterConfigs(uint32_t sampleRate) noexcept DXCA_RT_NONBLOCKING {
  for (uint32_t v = 1u; v < kMaxVoices; ++v) {
    if (voices_[v].allocated) {
      updateVoiceFilterConfigs(voices_[v], sampleRate);
    }
  }
}

void MixerRt::applyCommand(const RtCommand& cmd, uint32_t sampleRate) noexcept DXCA_RT_NONBLOCKING {
  if (cmd.op == RtOp::SetListener) {
    for (uint32_t i = 0u; i < 3u; ++i) {
      if (std::isfinite(cmd.listener.pos[i])) {
        listener_.pos[i] = cmd.listener.pos[i];
      }
      if (std::isfinite(cmd.listener.vel[i])) {
        listener_.vel[i] = cmd.listener.vel[i];
      }
      if (std::isfinite(cmd.listener.at[i])) {
        listener_.at[i] = cmd.listener.at[i];
      }
      if (std::isfinite(cmd.listener.up[i])) {
        listener_.up[i] = cmd.listener.up[i];
      }
    }
    if (std::isfinite(cmd.listener.gain)) {
      listener_.gain = cmd.listener.gain >= 0.0f ? cmd.listener.gain : 0.0f;
    }
    return;
  }

  if (cmd.op == RtOp::SetGlobalModel) {
    if (cmd.globalModel.distanceModel <= DXCA_DIST_EXPONENT_CLAMPED) {
      distanceModel_ = cmd.globalModel.distanceModel;
    }
    if (std::isfinite(cmd.globalModel.dopplerFactor) && cmd.globalModel.dopplerFactor >= 0.0f) {
      dopplerFactor_ = cmd.globalModel.dopplerFactor;
    }
    if (std::isfinite(cmd.globalModel.dopplerVelocity) && cmd.globalModel.dopplerVelocity > 0.0f) {
      dopplerVelocity_ = cmd.globalModel.dopplerVelocity;
    }
    if (std::isfinite(cmd.globalModel.speedOfSound) && cmd.globalModel.speedOfSound > 0.0f) {
      speedOfSound_ = cmd.globalModel.speedOfSound;
    }
    if (cmd.globalModel.resamplerMode <= DXCA_RESAMPLER_SINC) {
      resamplerMode_ = cmd.globalModel.resamplerMode;
    }
    eaxEnabled_ = cmd.globalModel.eaxEnabled ? 1u : 0u;
    return;
  }

  if (cmd.op == RtOp::SetEfxEffect) {
    const uint32_t eid = cmd.efxEffect.effectId;
    if (dxca::protocol::validateEfxCommandIds(DXCA_CMD_EFX_EFFECT_SET, eid, 0u)) {
      const uint32_t prevType = effects_[eid].effectType;
      effects_[eid] = cmd.efxEffect;
      if (prevType != cmd.efxEffect.effectType) {
        for (uint32_t s = 0u; s < kMaxAuxSlots; ++s) {
          if (auxSlots_[s].effectId == eid) {
            reverbStates_[s].reset();
            auxEffectStates_[s].reset();
          }
        }
      }
    }
    return;
  }

  if (cmd.op == RtOp::SetEfxFilter) {
    const uint32_t fid = cmd.efxFilter.filterId;
    if (dxca::protocol::validateEfxCommandIds(DXCA_CMD_EFX_FILTER_SET, fid, 0u)) {
      filters_[fid].type = cmd.efxFilter.filterType;
      if (std::isfinite(cmd.efxFilter.gain)) {
        filters_[fid].gain = clampFloat(cmd.efxFilter.gain, 0.0f, 1.0f);
      }
      if (std::isfinite(cmd.efxFilter.gainHf)) {
        filters_[fid].gainHf = clampFloat(cmd.efxFilter.gainHf, 0.0f, 1.0f);
      }
      if (std::isfinite(cmd.efxFilter.gainLf)) {
        filters_[fid].gainLf = clampFloat(cmd.efxFilter.gainLf, 0.0f, 1.0f);
      }
      refreshAllVoiceFilterConfigs(sampleRate);
    }
    return;
  }

  if (cmd.op == RtOp::SetEfxSlot) {
    const uint32_t sid = cmd.efxSlot.slotId;
    const uint32_t effId = (cmd.efxSlot.effectId < kMaxEfxEffects) ? cmd.efxSlot.effectId : 0u;
    if (dxca::protocol::validateEfxCommandIds(DXCA_CMD_EFX_SLOT_SET, sid, effId)) {
      AuxSlotState& slot = auxSlots_[sid - 1u];
      const uint32_t prevEffect = slot.effectId;
      slot.effectId = effId;
      if (std::isfinite(cmd.efxSlot.gain)) {
        slot.gain = clampFloat(cmd.efxSlot.gain, 0.0f, 1.0f);
      }
      slot.auxSendAuto = cmd.efxSlot.auxSendAuto;
      if (prevEffect != slot.effectId) {
        reverbStates_[sid - 1u].reset();
        auxEffectStates_[sid - 1u].reset();
      }
    }
    return;
  }

  if (cmd.op == RtOp::BatchBegin || cmd.op == RtOp::BatchEnd) {
    return;
  }

  if (cmd.op == RtOp::BindBuffer) {
    if (cmd.argU32 < kMaxBuffers) {
      buffers_[cmd.argU32] = cmd.bufferView;
    }
    return;
  }

  if (cmd.op == RtOp::UnbindBuffer) {
    if (cmd.argU32 < kMaxBuffers) {
      buffers_[cmd.argU32] = RtBufferView{};
    }
    return;
  }

  if (cmd.voiceId == 0u || cmd.voiceId >= kMaxVoices) {
    return;
  }

  VoiceSlot& voice = voices_[cmd.voiceId];
  switch (cmd.op) {
    case RtOp::VoiceCreate: {
      voice = VoiceSlot{};
      voice.allocated = true;
      voice.state = DXCA_VOICE_INITIAL;
      voice.lastLifecycleSeq = cmd.sequenceId;
      break;
    }
    case RtOp::VoiceDelete: {
      voice = VoiceSlot{};
      break;
    }
    case RtOp::VoiceSetParams: {
      const auto& p = cmd.voiceParams;
      if ((p.paramMask & DXCA_VPARAM_GAIN) != 0u && std::isfinite(p.gain)) {
        voice.gain = p.gain >= 0.0f ? p.gain : 0.0f;
      }
      if ((p.paramMask & DXCA_VPARAM_PITCH) != 0u && std::isfinite(p.pitch) && p.pitch > 0.0f) {
        voice.pitch = clampFloat(p.pitch, 1.0e-4f, 64.0f);
      }
      if ((p.paramMask & DXCA_VPARAM_MIN_GAIN) != 0u && std::isfinite(p.minGain)) {
        voice.minGain = clampFloat(p.minGain, 0.0f, 16.0f);
      }
      if ((p.paramMask & DXCA_VPARAM_MAX_GAIN) != 0u && std::isfinite(p.maxGain)) {
        voice.maxGain = clampFloat(p.maxGain, 0.0f, 16.0f);
      }
      if ((p.paramMask & DXCA_VPARAM_REF_DIST) != 0u && std::isfinite(p.refDist) &&
          p.refDist >= 0.0f) {
        voice.refDist = p.refDist;
      }
      if ((p.paramMask & DXCA_VPARAM_MAX_DIST) != 0u && std::isfinite(p.maxDist) &&
          p.maxDist >= 0.0f) {
        voice.maxDist = p.maxDist;
      }
      if ((p.paramMask & DXCA_VPARAM_ROLLOFF) != 0u && std::isfinite(p.rolloff) &&
          p.rolloff >= 0.0f) {
        voice.rolloff = p.rolloff;
      }
      if ((p.paramMask & DXCA_VPARAM_POSITION) != 0u) {
        for (uint32_t i = 0u; i < 3u; ++i) {
          if (std::isfinite(p.pos[i])) {
            voice.pos[i] = p.pos[i];
          }
        }
      }
      if ((p.paramMask & DXCA_VPARAM_VELOCITY) != 0u) {
        for (uint32_t i = 0u; i < 3u; ++i) {
          if (std::isfinite(p.vel[i])) {
            voice.vel[i] = p.vel[i];
          }
        }
      }
      if ((p.paramMask & DXCA_VPARAM_LOOPING) != 0u) {
        voice.looping = p.looping;
        if (p.looping == 0u && voice.queueMode && voice.queueCount > 0u) {
          voice.queue[voice.queueHead].entryFlags &= ~DXCA_VBUF_FLAG_LOOP_INFINITE;
        }
      }
      if ((p.paramMask & DXCA_VPARAM_SOURCE_REL) != 0u) {
        voice.sourceRelative = p.sourceRelative;
      }
      if ((p.paramMask & DXCA_VPARAM_PAN) != 0u && std::isfinite(p.pan)) {
        voice.pan = clampFloat(p.pan, -1.0f, 1.0f);
      }
      break;
    }
    case RtOp::VoiceSetEfx: {
      const auto& e = cmd.voiceEfx;
      const uint32_t candDirect = ((e.updateMask & DXCA_VEFX_DIRECT_FILTER) != 0u)
                                      ? e.directFilterId
                                      : voice.directFilterId;
      uint32_t candSlots[4]{};
      uint32_t candFilters[4]{};
      for (uint32_t s = 0u; s < kMaxVoiceAuxSends; ++s) {
        candSlots[s] =
            ((e.updateMask & DXCA_VEFX_AUX_SEND) != 0u) ? e.auxSlotId[s] : voice.auxSlotIds[s];
        candFilters[s] =
            ((e.updateMask & DXCA_VEFX_AUX_SEND) != 0u) ? e.auxFilterId[s] : voice.auxFilterIds[s];
      }
      if (dxca::protocol::validateVoiceEfxSlots(candDirect, candSlots, candFilters)) {
        if ((e.updateMask & DXCA_VEFX_DIRECT_FILTER) != 0u) {
          voice.directFilterId = candDirect;
        }
        if ((e.updateMask & DXCA_VEFX_AUX_SEND) != 0u) {
          for (uint32_t s = 0u; s < kMaxVoiceAuxSends; ++s) {
            voice.auxSlotIds[s] = candSlots[s];
            voice.auxFilterIds[s] = candFilters[s];
          }
        }
      }
      if ((e.updateMask & DXCA_VEFX_INLINE_FILTERS) != 0u) {
        voice.inlineFilterFlags = e.inlineFilterFlags & 0x3Fu;
        if (std::isfinite(e.directInlineGain)) {
          voice.directInlineGain = clampFloat(e.directInlineGain, 0.0f, 1.0f);
        }
        if (std::isfinite(e.directInlineGainHf)) {
          voice.directInlineGainHf = clampFloat(e.directInlineGainHf, 0.0f, 1.0f);
        }
        for (uint32_t s = 0u; s < kMaxVoiceAuxSends; ++s) {
          if (std::isfinite(e.auxInlineGain[s])) {
            voice.auxInlineGain[s] = clampFloat(e.auxInlineGain[s], 0.0f, 1.0f);
          }
          if (std::isfinite(e.auxInlineGainHf[s])) {
            voice.auxInlineGainHf[s] = clampFloat(e.auxInlineGainHf[s], 0.0f, 1.0f);
          }
        }
      }
      if ((e.updateMask & DXCA_VEFX_DIRECTION) != 0u) {
        for (uint32_t i = 0u; i < 3u; ++i) {
          if (std::isfinite(e.direction[i])) {
            voice.direction[i] = e.direction[i];
          }
        }
      }
      if ((e.updateMask & DXCA_VEFX_CONE) != 0u) {
        if (std::isfinite(e.coneInnerCos)) {
          voice.coneInnerCos = clampFloat(e.coneInnerCos, -1.0f, 1.0f);
        }
        if (std::isfinite(e.coneOuterCos)) {
          voice.coneOuterCos = clampFloat(e.coneOuterCos, -1.0f, 1.0f);
        }
        if (std::isfinite(e.coneOuterGain)) {
          voice.coneOuterGain = clampFloat(e.coneOuterGain, 0.0f, 1.0f);
        }
        if (std::isfinite(e.coneOuterGainHf)) {
          voice.coneOuterGainHf = clampFloat(e.coneOuterGainHf, 0.0f, 1.0f);
        }
      }
      if ((e.updateMask & DXCA_VEFX_AIR_ROOM) != 0u) {
        if (std::isfinite(e.airAbsorptionFactor)) {
          voice.airAbsorptionFactor = clampFloat(e.airAbsorptionFactor, 0.0f, 10.0f);
        }
        if (std::isfinite(e.roomRolloffFactor)) {
          voice.roomRolloffFactor = clampFloat(e.roomRolloffFactor, 0.0f, 10.0f);
        }
      }
      updateVoiceFilterConfigs(voice, sampleRate);
      break;
    }
    case RtOp::VoiceSetStaticBuffer: {
      voice.queueMode = false;
      voice.staticBufferId = cmd.argU32;
      voice.queueHead = 0u;
      voice.queueCount = 0u;
      voice.frameCursor = 0.0;
      voice.fadeRemaining = 0u;
      voice.seekPending = false;
      voice.state = DXCA_VOICE_INITIAL;
      voice.lastLifecycleSeq = cmd.sequenceId;
      break;
    }
    case RtOp::VoiceQueueBuffer: {
      voice.queueMode = true;
      voice.staticBufferId = 0u;
      const auto enq =
          dxca::generated::wire::vqEnqueue(kMaxVoiceQueue, voice.queueHead, voice.queueCount);
      if (enq.ok) {
        voice.queue[enq.slotIdx] = QueueEntry{cmd.argU32, cmd.argSeq, cmd.loopStartFrame,
                                              cmd.loopLengthFrames, cmd.entryFlags};
        voice.queueHead = static_cast<uint32_t>(enq.nextHead);
        voice.queueCount = static_cast<uint32_t>(enq.nextCount);
      }
      break;
    }
    case RtOp::VoiceSeek: {
      voice.lastLifecycleSeq = cmd.sequenceId;
      voice.seekPending = true;
      double targetFrame = static_cast<double>(cmd.argU64);
      if (voice.queueMode) {
        voice.queueLoopIdx = 0u;
        if (voice.looping != 0u) {
          while (voice.queueLoopIdx + 1u < voice.queueCount) {
            const uint32_t curIdx = (voice.queueHead + voice.queueLoopIdx) % kMaxVoiceQueue;
            const uint32_t curBufId = voice.queue[curIdx].bufferId;
            if (curBufId == 0u || curBufId >= kMaxBuffers || buffers_[curBufId].valid == 0u) {
              break;
            }
            const double curFrames = static_cast<double>(buffers_[curBufId].frameCount);
            if (targetFrame < curFrames) {
              break;
            }
            targetFrame -= curFrames;
            ++voice.queueLoopIdx;
          }
        } else {
          while (voice.queueCount > 1u) {
            const uint32_t headBufId = voice.queue[voice.queueHead].bufferId;
            if (headBufId == 0u || headBufId >= kMaxBuffers || buffers_[headBufId].valid == 0u) {
              break;
            }
            const double headFrames = static_cast<double>(buffers_[headBufId].frameCount);
            if (targetFrame < headFrames) {
              break;
            }
            const auto cons = dxca::generated::wire::vqConsumeHead(kMaxVoiceQueue, voice.queueHead,
                                                                   voice.queueCount);
            if (!cons.ok) {
              break;
            }
            const QueueEntry finished = voice.queue[cons.slotIdx];
            if (finished.queueSeq > voice.buffersProcessed) {
              voice.buffersProcessed = finished.queueSeq;
            }
            targetFrame -= headFrames;
            voice.queueHead = static_cast<uint32_t>(cons.nextHead);
            voice.queueCount = static_cast<uint32_t>(cons.nextCount);
          }
        }
      }
      const uint32_t activeQueueSlot =
          (voice.queueMode && voice.queueCount > 0u)
              ? ((voice.queueHead +
                  (voice.looping != 0u ? (voice.queueLoopIdx % voice.queueCount) : 0u)) %
                 kMaxVoiceQueue)
              : 0u;
      const uint32_t activeBuf =
          voice.queueMode ? (voice.queueCount > 0u ? voice.queue[activeQueueSlot].bufferId : 0u)
                          : voice.staticBufferId;
      if (activeBuf > 0u && activeBuf < kMaxBuffers && buffers_[activeBuf].valid != 0u) {
        const double maxF = static_cast<double>(buffers_[activeBuf].frameCount);
        if (targetFrame >= maxF) {
          targetFrame = maxF > 0.0 ? (maxF - 1.0) : 0.0;
        }
      }
      voice.frameCursor = targetFrame;
      break;
    }
    case RtOp::VoicePlay: {
      voice.allocated = true;
      voice.lastLifecycleSeq = cmd.sequenceId;
      voice.fadeRemaining = 0u;
      if (voice.state == DXCA_VOICE_STOPPED && !voice.seekPending) {
        voice.frameCursor = 0.0;
        voice.queueLoopIdx = 0u;
      }
      voice.seekPending = false;
      if (voice.queueMode) {
        if (voice.queueCount > 0u) {
          voice.state = DXCA_VOICE_PLAYING;
        } else {
          voice.state = DXCA_VOICE_STOPPED;
        }
      } else if (voice.staticBufferId > 0u && voice.staticBufferId < kMaxBuffers &&
                 buffers_[voice.staticBufferId].valid != 0u &&
                 buffers_[voice.staticBufferId].frameCount > 0u) {
        voice.state = DXCA_VOICE_PLAYING;
      } else {
        voice.state = DXCA_VOICE_STOPPED;
      }
      break;
    }
    case RtOp::VoiceStop: {
      if (voice.state == DXCA_VOICE_PLAYING &&
          (std::fabs(voice.lastSampleL) > 1.0e-5f || std::fabs(voice.lastSampleR) > 1.0e-5f)) {
        voice.fadeRemaining = kFadeOutSamples;
      }
      voice.lastLifecycleSeq = cmd.sequenceId;
      voice.frameCursor = 0.0;
      voice.seekPending = false;
      voice.state = DXCA_VOICE_STOPPED;
      if (voice.queueMode && voice.queueCount > 0u) {
        const uint32_t lastIdx = (voice.queueHead + voice.queueCount - 1u) % kMaxVoiceQueue;
        if (voice.queue[lastIdx].queueSeq > voice.buffersProcessed) {
          voice.buffersProcessed = voice.queue[lastIdx].queueSeq;
        }
        voice.queueHead = 0u;
        voice.queueCount = 0u;
        voice.queueLoopIdx = 0u;
      }
      break;
    }
    case RtOp::VoicePause: {
      if (voice.state == DXCA_VOICE_PLAYING &&
          (std::fabs(voice.lastSampleL) > 1.0e-5f || std::fabs(voice.lastSampleR) > 1.0e-5f)) {
        voice.fadeRemaining = kFadeOutSamples;
      }
      voice.lastLifecycleSeq = cmd.sequenceId;
      if (voice.state == DXCA_VOICE_PLAYING) {
        voice.state = DXCA_VOICE_PAUSED;
      }
      break;
    }
    case RtOp::VoiceRewind: {
      if (voice.state == DXCA_VOICE_PLAYING &&
          (std::fabs(voice.lastSampleL) > 1.0e-5f || std::fabs(voice.lastSampleR) > 1.0e-5f)) {
        voice.fadeRemaining = kFadeOutSamples;
      }
      voice.lastLifecycleSeq = cmd.sequenceId;
      voice.frameCursor = 0.0;
      voice.queueLoopIdx = 0u;
      voice.seekPending = false;
      voice.state = DXCA_VOICE_INITIAL;
      break;
    }
    case RtOp::SetListener:
    case RtOp::SetGlobalModel:
    case RtOp::SetEfxEffect:
    case RtOp::SetEfxFilter:
    case RtOp::SetEfxSlot:
    case RtOp::BindBuffer:
    case RtOp::UnbindBuffer:
    case RtOp::BatchBegin:
    case RtOp::BatchEnd:
      break;
  }
}

float MixerRt::computeDistanceGain(const VoiceSlot& voice,
                                   float dist) const noexcept DXCA_RT_NONBLOCKING {
  if (distanceModel_ == DXCA_DIST_NONE || voice.rolloff <= 0.0f) {
    return static_cast<float>(dxca::generated::spatial_ca::computeDistanceGainMicro(
               distanceModel_, 0u, 1000u, 1000u, 0u)) *
           1.0e-6f;
  }
  const float ref = voice.refDist > 0.0f ? voice.refDist : 1.0e-4f;
  const float maxD = voice.maxDist >= ref ? voice.maxDist : ref;

  // Distance attenuation is scale-invariant in (dist, ref, max): for inverse/exponent models,
  // clamp dist in float first and normalize only by max(effDist, ref) so huge maxDist defaults
  // (e.g. DS3D_DEFAULTMAXDISTANCE = 1e9) do not collapse quantization precision.
  const bool isLinearModel =
      (distanceModel_ == DXCA_DIST_LINEAR || distanceModel_ == DXCA_DIST_LINEAR_CLAMPED);
  const bool isClampedModel =
      (distanceModel_ == DXCA_DIST_INVERSE_CLAMPED || distanceModel_ == DXCA_DIST_LINEAR_CLAMPED ||
       distanceModel_ == DXCA_DIST_EXPONENT_CLAMPED);
  const float effDist = isClampedModel ? std::clamp(dist, ref, maxD) : std::max(dist, 0.0f);
  const float maxCoord =
      isLinearModel ? std::max({effDist, ref, maxD, 1.0e-3f}) : std::max({effDist, ref, 1.0e-3f});
  const double distScale =
      std::isfinite(maxCoord) ? (900000.0 / static_cast<double>(maxCoord)) : 1000.0;
  const uint64_t distUnits = static_cast<uint64_t>(
      std::max<int64_t>(0, dxca::efx_ir::quantizeFiniteI64(effDist, distScale, 0)));
  const uint64_t refUnits = static_cast<uint64_t>(
      std::max<int64_t>(1, dxca::efx_ir::quantizeFiniteI64(ref, distScale, 1000)));
  const uint64_t maxUnits = isLinearModel
                                ? static_cast<uint64_t>(std::max<int64_t>(
                                      static_cast<int64_t>(refUnits),
                                      dxca::efx_ir::quantizeFiniteI64(maxD, distScale, 900000)))
                                : std::max<uint64_t>(distUnits, refUnits);
  const uint64_t rolloffMicro = static_cast<uint64_t>(
      std::max<int64_t>(0, dxca::efx_ir::quantizeFiniteI64(voice.rolloff, 1.0e6, 0)));

  switch (distanceModel_) {
    case DXCA_DIST_INVERSE:
    case DXCA_DIST_INVERSE_CLAMPED:
    case DXCA_DIST_LINEAR:
    case DXCA_DIST_LINEAR_CLAMPED: {
      const uint32_t gainMicro = dxca::generated::spatial_ca::computeDistanceGainMicro(
          distanceModel_, distUnits, refUnits, maxUnits, rolloffMicro);
      return static_cast<float>(gainMicro) * 1.0e-6f;
    }
    case DXCA_DIST_EXPONENT:
    case DXCA_DIST_EXPONENT_CLAMPED: {
      const uint64_t clampedDistUnits = dxca::generated::spatial_ca::clampDistForModel(
          distanceModel_, distUnits, refUnits, maxUnits);
      const float d =
          std::max(1.0e-4f, static_cast<float>(clampedDistUnits) / static_cast<float>(distScale));
      const float g = std::pow(d / ref, -voice.rolloff);
      return std::isfinite(g) ? clampFloat(g, 0.0f, 16.0f) : 1.0f;
    }
    default:
      return 1.0f;
  }
}

float MixerRt::computeDopplerPitch(const VoiceSlot& voice) const noexcept DXCA_RT_NONBLOCKING {
  const float effSpeed = speedOfSound_ * (dopplerVelocity_ > 1.0e-4f ? dopplerVelocity_ : 1.0f);
  if (dopplerFactor_ <= 0.0f || effSpeed <= 1.0f) {
    return 1.0f;
  }
  const float lPosX = voice.sourceRelative != 0u ? 0.0f : listener_.pos[0];
  const float lPosY = voice.sourceRelative != 0u ? 0.0f : listener_.pos[1];
  const float lPosZ = voice.sourceRelative != 0u ? 0.0f : listener_.pos[2];

  const float slX = lPosX - voice.pos[0];
  const float slY = lPosY - voice.pos[1];
  const float slZ = lPosZ - voice.pos[2];
  const float magSq = slX * slX + slY * slY + slZ * slZ;
  if (magSq <= 1.0e-8f) {
    return 1.0f;
  }
  const float invMag = 1.0f / std::sqrt(magSq);
  const float nx = slX * invMag;
  const float ny = slY * invMag;
  const float nz = slZ * invMag;

  const float vL = nx * (voice.sourceRelative != 0u ? 0.0f : listener_.vel[0]) +
                   ny * (voice.sourceRelative != 0u ? 0.0f : listener_.vel[1]) +
                   nz * (voice.sourceRelative != 0u ? 0.0f : listener_.vel[2]);
  const float vS = nx * voice.vel[0] + ny * voice.vel[1] + nz * voice.vel[2];
  const double velScale = 100000000.0 / static_cast<double>(effSpeed);
  const uint64_t pitchNano = dxca::generated::spatial_ca::computeDopplerPitchNano(
      dxca::efx_ir::quantizeFiniteI64(effSpeed, velScale, 100000000),
      dxca::efx_ir::quantizeFiniteI64(dopplerFactor_, 1.0e6, 1000000),
      dxca::efx_ir::quantizeFiniteI64(vL, velScale, 0),
      dxca::efx_ir::quantizeFiniteI64(vS, velScale, 0));
  return static_cast<float>(static_cast<double>(pitchNano) * 1.0e-9);
}

void MixerRt::sampleVoice(const RtBufferView* buf, double cursor, bool wrapLoop, float* outL,
                          float* outR) const noexcept DXCA_RT_NONBLOCKING {
  const uint32_t fc = buf->frameCount;
  if (fc == 0u || buf->interleavedSamples == nullptr) {
    *outL = 0.0f;
    *outR = 0.0f;
    return;
  }
  auto wrapIdx = [fc, wrapLoop](int64_t idx) noexcept -> uint32_t {
    return dxca::protocol::wrapResampleIndex(idx, fc, wrapLoop);
  };

  if (!std::isfinite(cursor) || cursor < 0.0) {
    cursor = 0.0;
  }
  const double maxCursor = static_cast<double>(fc);
  if (cursor >= maxCursor) {
    cursor = wrapLoop ? std::fmod(cursor, maxCursor) : (maxCursor - 1.0);
    if (!std::isfinite(cursor) || cursor < 0.0) {
      cursor = 0.0;
    }
  }
  const uint32_t i0 = wrapIdx(static_cast<int64_t>(cursor));
  const float frac = clampFloat(static_cast<float>(cursor - std::floor(cursor)), 0.0f, 1.0f);

  if (resamplerMode_ == DXCA_RESAMPLER_LINEAR) {
    const uint32_t i1 = wrapIdx(static_cast<int64_t>(i0) + 1);
    if (buf->channels == 1u) {
      const float s0 = buf->interleavedSamples[i0];
      const float s1 = buf->interleavedSamples[i1];
      *outL = s0 + (s1 - s0) * frac;
      *outR = *outL;
    } else {
      const float s0L = buf->interleavedSamples[i0 * 2u];
      const float s0R = buf->interleavedSamples[i0 * 2u + 1u];
      const float s1L = buf->interleavedSamples[i1 * 2u];
      const float s1R = buf->interleavedSamples[i1 * 2u + 1u];
      *outL = s0L + (s1L - s0L) * frac;
      *outR = s0R + (s1R - s0R) * frac;
    }
    return;
  }

  if (resamplerMode_ == DXCA_RESAMPLER_CUBIC) {
    const int64_t base = static_cast<int64_t>(i0);
    const uint32_t im1 = wrapIdx(base - 1);
    const uint32_t i1 = wrapIdx(base + 1);
    const uint32_t i2 = wrapIdx(base + 2);
    const float t = frac;
    const float t2 = t * t;
    const float t3 = t2 * t;
    auto catmull = [t, t2, t3](float y0, float y1, float y2, float y3) noexcept -> float {
      const float c0 = y1;
      const float c1 = 0.5f * (y2 - y0);
      const float c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
      const float c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
      return ((c3 * t3) + (c2 * t2) + (c1 * t) + c0);
    };
    if (buf->channels == 1u) {
      const float m = catmull(buf->interleavedSamples[im1], buf->interleavedSamples[i0],
                              buf->interleavedSamples[i1], buf->interleavedSamples[i2]);
      *outL = m;
      *outR = m;
    } else {
      *outL = catmull(buf->interleavedSamples[im1 * 2u], buf->interleavedSamples[i0 * 2u],
                      buf->interleavedSamples[i1 * 2u], buf->interleavedSamples[i2 * 2u]);
      *outR = catmull(buf->interleavedSamples[im1 * 2u + 1u], buf->interleavedSamples[i0 * 2u + 1u],
                      buf->interleavedSamples[i1 * 2u + 1u], buf->interleavedSamples[i2 * 2u + 1u]);
    }
    return;
  }

  // 8-tap windowed sinc resampler using precomputed 64-phase LUT.
  uint32_t phase = static_cast<uint32_t>(frac * static_cast<float>(kSincPhases) + 0.5f);
  if (phase >= kSincPhases) {
    phase = kSincPhases - 1u;
  }
  const auto& coeffs = sincLut_[phase];
  const int64_t base = static_cast<int64_t>(i0);
  if (buf->channels == 1u) {
    float acc = 0.0f;
    for (uint32_t k = 0u; k < kSincTaps; ++k) {
      acc += buf->interleavedSamples[wrapIdx(base + static_cast<int64_t>(k) - 3)] * coeffs[k];
    }
    *outL = acc;
    *outR = acc;
  } else {
    float accL = 0.0f;
    float accR = 0.0f;
    for (uint32_t k = 0u; k < kSincTaps; ++k) {
      const uint32_t sIdx = wrapIdx(base + static_cast<int64_t>(k) - 3);
      accL += buf->interleavedSamples[sIdx * 2u] * coeffs[k];
      accR += buf->interleavedSamples[sIdx * 2u + 1u] * coeffs[k];
    }
    *outL = accL;
    *outR = accR;
  }
}

void MixerRt::mixVoiceChunk(
    VoiceSlot& voice, uint32_t chunkFrames, uint32_t outputSampleRate, const float* listenerForward,
    const float* listenerUp, const float* listenerRight, float* dryStereo,
    std::array<float*, kMaxAuxSlots>& auxPtrs,
    const std::array<bool, kMaxAuxSlots>& auxActive) noexcept DXCA_RT_NONBLOCKING {
  if (!voice.allocated || outputSampleRate == 0u) {
    return;
  }

  if (voice.state != DXCA_VOICE_PLAYING) {
    if (voice.fadeRemaining > 0u) {
      const uint32_t fadeCount =
          chunkFrames < voice.fadeRemaining ? chunkFrames : voice.fadeRemaining;
      for (uint32_t i = 0u; i < fadeCount; ++i) {
        const float ratio =
            static_cast<float>(voice.fadeRemaining) / static_cast<float>(kFadeOutSamples);
        dryStereo[i * 2u] += voice.lastSampleL * ratio;
        dryStereo[i * 2u + 1u] += voice.lastSampleR * ratio;
        --voice.fadeRemaining;
      }
      if (voice.fadeRemaining == 0u) {
        voice.lastSampleL = 0.0f;
        voice.lastSampleR = 0.0f;
      }
    }
    return;
  }

  const float dx = voice.pos[0] - (voice.sourceRelative != 0u ? 0.0f : listener_.pos[0]);
  const float dy = voice.pos[1] - (voice.sourceRelative != 0u ? 0.0f : listener_.pos[1]);
  const float dz = voice.pos[2] - (voice.sourceRelative != 0u ? 0.0f : listener_.pos[2]);
  const float dist = std::sqrt(dx * dx + dy * dy + dz * dz);

  float coneGain = 1.0f;
  float coneHfGain = 1.0f;
  const float dirSq = voice.direction[0] * voice.direction[0] +
                      voice.direction[1] * voice.direction[1] +
                      voice.direction[2] * voice.direction[2];
  if (dist > 1.0e-5f && dirSq > 1.0e-6f &&
      (voice.coneInnerCos > -0.9999f || voice.coneOuterCos > -0.9999f)) {
    const float invDist = 1.0f / dist;
    const float invDir = 1.0f / std::sqrt(dirSq);
    // Direction vector is source -> listener opposite vector: (-dx, -dy, -dz) normalized.
    const float dotVal =
        clampFloat((-dx * voice.direction[0] - dy * voice.direction[1] - dz * voice.direction[2]) *
                       (invDist * invDir),
                   -1.0f, 1.0f);
    if (dotVal >= voice.coneInnerCos) {
      coneGain = 1.0f;
      coneHfGain = 1.0f;
    } else if (dotVal <= voice.coneOuterCos) {
      coneGain = voice.coneOuterGain;
      coneHfGain = clampFloat(voice.coneOuterGainHf, 0.0f, 1.0f);
    } else {
      const float angle = std::acos(dotVal);
      const float innerAng = std::acos(clampFloat(voice.coneInnerCos, -1.0f, 1.0f));
      const float outerAng = std::acos(clampFloat(voice.coneOuterCos, -1.0f, 1.0f));
      const float span = outerAng - innerAng;
      const float t = span > 1.0e-5f ? clampFloat((angle - innerAng) / span, 0.0f, 1.0f) : 1.0f;
      coneGain = 1.0f + (voice.coneOuterGain - 1.0f) * t;
      coneHfGain = 1.0f + (clampFloat(voice.coneOuterGainHf, 0.0f, 1.0f) - 1.0f) * t;
    }
  }

  const float atten = computeDistanceGain(voice, dist);
  const float maxGain = voice.maxGain >= voice.minGain ? voice.maxGain : voice.minGain;
  const float totalGain = clampFloat(voice.gain * atten * coneGain, voice.minGain, maxGain);

  float pan = 0.0f;
  if (dist > 1.0e-5f) {
    const float invDist = 1.0f / dist;
    pan = clampFloat(
        (dx * listenerRight[0] + dy * listenerRight[1] + dz * listenerRight[2]) * invDist, -1.0f,
        1.0f);
  }
  const float panBal = clampFloat(voice.pan, -1.0f, 1.0f);
  const float balL = panBal > 0.0f ? (1.0f - panBal) : 1.0f;
  const float balR = panBal < 0.0f ? (1.0f + panBal) : 1.0f;
  const float gainL = totalGain * (pan <= 0.0f ? 1.0f : std::cos(pan * (kPi * 0.5f))) * balL;
  const float gainR = totalGain * (pan >= 0.0f ? 1.0f : std::cos((-pan) * (kPi * 0.5f))) * balR;
  const float stGainL = totalGain * balL;
  const float stGainR = totalGain * balR;
  const float effPitch = voice.pitch * computeDopplerPitch(voice);

  const bool directActive = voice.directBiquad.active;
  const bool airAbsorbActive = ((voice.airAbsorptionFactor > 1.0e-4f) &&
                                (voice.sourceRelative == 0u) && (dist > voice.refDist)) ||
                               (coneHfGain < 0.999f);
  const float srAirScale =
      48000.0f / static_cast<float>(std::max<uint32_t>(outputSampleRate, 8000u));
  const float distAirAlpha = ((voice.airAbsorptionFactor > 1.0e-4f) &&
                              (voice.sourceRelative == 0u) && (dist > voice.refDist))
                                 ? clampFloat(1.0f - std::exp(-0.0025f * voice.airAbsorptionFactor *
                                                              (dist - voice.refDist) * srAirScale),
                                              0.0f, 0.92f)
                                 : 0.0f;
  const float coneAirAlpha = (coneHfGain < 0.999f)
                                 ? clampFloat(std::pow(1.0f - coneHfGain, srAirScale), 0.0f, 0.92f)
                                 : 0.0f;
  const float airLpCoeff = airAbsorbActive ? std::max(distAirAlpha, coneAirAlpha) : 0.0f;
  const float auxRoomAtten =
      (voice.roomRolloffFactor > 1.0e-4f && voice.sourceRelative == 0u && dist > voice.refDist)
          ? clampFloat(
                voice.refDist / (voice.refDist + voice.roomRolloffFactor * (dist - voice.refDist)),
                0.0f, 1.0f)
          : 1.0f;
  bool anyAuxActive = false;
  bool anyDryReplacingAux = false;
  uint32_t sendSlotIdx[kMaxVoiceAuxSends] = {};
  bool sendEnabled[kMaxVoiceAuxSends] = {};
  for (uint32_t s = 0u; s < kMaxVoiceAuxSends; ++s) {
    const uint32_t sid = voice.auxSlotIds[s];
    if (sid > 0u && sid <= kMaxAuxSlots && auxActive[sid - 1u] && auxPtrs[sid - 1u] != nullptr) {
      sendSlotIdx[s] = sid - 1u;
      sendEnabled[s] = true;
      anyAuxActive = true;
      const uint32_t eid = auxSlots_[sid - 1u].effectId;
      if (eid > 0u && eid < kMaxEfxEffects) {
        const uint32_t et = effects_[eid].effectType;
        if (et == DXCA_EFX_EFFECT_EQUALIZER || et == DXCA_EFX_EFFECT_COMPRESSOR ||
            et == DXCA_EFX_EFFECT_DISTORTION || et == DXCA_EFX_EFFECT_RING_MODULATOR) {
          anyDryReplacingAux = true;
        }
      }
    }
  }

  const uint32_t hrtfOn = hrtfMode_.load(std::memory_order_relaxed);
  const uint32_t profile = hrtfProfile_.load(std::memory_order_relaxed);
  const bool useHrir = (hrtfOn != 0u) && (voice.sourceRelative == 0u) &&
                       (profile == DXCA_HRTF_PROFILE_KEMAR || profile == DXCA_HRTF_PROFILE_SOFA);
  const bool applyHrtf =
      !useHrir && (hrtfOn != 0u) && (voice.sourceRelative == 0u) && (std::fabs(pan) > 0.05f);

  HrirEntry hrirPair{};
  if (useHrir) {
    float azDeg = 0.0f;
    float elDeg = 0.0f;
    if (dist > 1.0e-5f) {
      const float invDist = 1.0f / dist;
      const float fwd = clampFloat(
          (dx * listenerForward[0] + dy * listenerForward[1] + dz * listenerForward[2]) * invDist,
          -1.0f, 1.0f);
      const float rgt = clampFloat(
          (dx * listenerRight[0] + dy * listenerRight[1] + dz * listenerRight[2]) * invDist, -1.0f,
          1.0f);
      const float upv = clampFloat(
          (dx * listenerUp[0] + dy * listenerUp[1] + dz * listenerUp[2]) * invDist, -1.0f, 1.0f);
      azDeg = std::atan2(rgt, fwd) * (180.0f / kPi);
      const float horiz = std::sqrt(fwd * fwd + rgt * rgt);
      elDeg = std::atan2(upv, horiz) * (180.0f / kPi);
    }
    const HrirTable* custom = customHrirTable_.load(std::memory_order_acquire);
    const HrirTable* kemarOverride = defaultKemarOverride_.load(std::memory_order_acquire);
    const HrirTable* fallbackKemar = kemarOverride != nullptr ? kemarOverride : &defaultKemarTable_;
    const HrirTable* hrirTable =
        (profile == DXCA_HRTF_PROFILE_SOFA && custom != nullptr) ? custom : fallbackKemar;
    sampleHrirPair(*hrirTable, azDeg, elDeg, hrirPair);
  }

  // If looping was cleared while queueLoopIdx > 0, consume entries before the current play index
  // in original monotonic queueSeq order so buffersProcessed remains accurate (must run before
  // the linear fast path too).
  if (voice.queueMode && voice.looping == 0u && voice.queueLoopIdx > 0u) {
    const uint32_t toConsume = std::min<uint32_t>(voice.queueLoopIdx, voice.queueCount);
    for (uint32_t c = 0u; c < toConsume; ++c) {
      const auto cons =
          dxca::generated::wire::vqConsumeHead(kMaxVoiceQueue, voice.queueHead, voice.queueCount);
      if (!cons.ok) break;
      const QueueEntry finished = voice.queue[cons.slotIdx];
      if (finished.queueSeq > voice.buffersProcessed) {
        voice.buffersProcessed = finished.queueSeq;
      }
      voice.queueHead = static_cast<uint32_t>(cons.nextHead);
      voice.queueCount = static_cast<uint32_t>(cons.nextCount);
    }
    voice.queueLoopIdx = 0u;
  }

  // Fast inner path when linear resampler, no filters/aux/HRTF, and buffer fits the whole chunk.
  const uint32_t initQueueSlot =
      (voice.queueMode && voice.queueCount > 0u)
          ? ((voice.queueHead +
              (voice.looping != 0u ? (voice.queueLoopIdx % voice.queueCount) : 0u)) %
             kMaxVoiceQueue)
          : 0u;
  uint32_t initBufId = voice.queueMode
                           ? (voice.queueCount > 0u ? voice.queue[initQueueSlot].bufferId : 0u)
                           : voice.staticBufferId;
  const bool initEntryLoop =
      voice.queueMode && voice.queueCount > 0u &&
      ((voice.queue[initQueueSlot].entryFlags & DXCA_VBUF_FLAG_LOOP_INFINITE) != 0u);
  if (resamplerMode_ == DXCA_RESAMPLER_LINEAR && !directActive && !airAbsorbActive &&
      !anyAuxActive && !applyHrtf && !useHrir && !initEntryLoop && initBufId > 0u &&
      initBufId < kMaxBuffers) {
    const RtBufferView* buf = &buffers_[initBufId];
    if (buf->valid != 0u && buf->interleavedSamples != nullptr && buf->frameCount > 1u &&
        (buf->channels == 1u || buf->channels == 2u)) {
      const double step = (static_cast<double>(buf->sampleRate) * static_cast<double>(effPitch)) /
                          static_cast<double>(outputSampleRate);
      if (voice.frameCursor >= 0.0 &&
          voice.frameCursor + static_cast<double>(chunkFrames) * step + 1.0 <
              static_cast<double>(buf->frameCount)) {
        double cur = voice.frameCursor;
        const float* samples = buf->interleavedSamples;
        float lastL = 0.0f;
        float lastR = 0.0f;
        if (buf->channels == 1u) {
          for (uint32_t i = 0u; i < chunkFrames; ++i) {
            const uint32_t i0 = static_cast<uint32_t>(cur);
            const float frac = static_cast<float>(cur - static_cast<double>(i0));
            const float s0 = samples[i0];
            const float mono = s0 + (samples[i0 + 1u] - s0) * frac;
            lastL = mono * gainL;
            lastR = mono * gainR;
            dryStereo[i * 2u] += lastL;
            dryStereo[i * 2u + 1u] += lastR;
            cur += step;
          }
        } else {
          for (uint32_t i = 0u; i < chunkFrames; ++i) {
            const uint32_t i0 = static_cast<uint32_t>(cur);
            const float frac = static_cast<float>(cur - static_cast<double>(i0));
            const uint32_t idx0 = i0 * 2u;
            const float s0L = samples[idx0];
            const float s0R = samples[idx0 + 1u];
            lastL = (s0L + (samples[idx0 + 2u] - s0L) * frac) * stGainL;
            lastR = (s0R + (samples[idx0 + 3u] - s0R) * frac) * stGainR;
            dryStereo[i * 2u] += lastL;
            dryStereo[i * 2u + 1u] += lastR;
            cur += step;
          }
        }
        voice.frameCursor = cur;
        voice.lastSampleL = lastL;
        voice.lastSampleR = lastR;
        return;
      }
    }
  }

  uint32_t stoppedAtIdx = chunkFrames;
  for (uint32_t outIdx = 0u; outIdx < chunkFrames; ++outIdx) {
    uint32_t activeBufId = 0u;
    if (voice.queueMode) {
      if (voice.queueCount > 0u) {
        const uint32_t curRel =
            (voice.looping != 0u) ? (voice.queueLoopIdx % voice.queueCount) : 0u;
        activeBufId = voice.queue[(voice.queueHead + curRel) % kMaxVoiceQueue].bufferId;
      }
    } else {
      activeBufId = voice.staticBufferId;
    }
    if (activeBufId == 0u || activeBufId >= kMaxBuffers) {
      voice.seekPending = false;
      voice.state = DXCA_VOICE_STOPPED;
      stoppedAtIdx = outIdx;
      break;
    }
    const RtBufferView* buf = &buffers_[activeBufId];
    if (buf->valid == 0u || buf->interleavedSamples == nullptr || buf->frameCount == 0u ||
        (buf->channels != 1u && buf->channels != 2u)) {
      voice.seekPending = false;
      voice.state = DXCA_VOICE_STOPPED;
      stoppedAtIdx = outIdx;
      break;
    }

    if (!std::isfinite(voice.frameCursor) || voice.frameCursor < 0.0) {
      voice.frameCursor = 0.0;
    }
    const bool headEntryLoopInfinite =
        voice.queueMode && voice.queueCount > 0u && voice.looping == 0u &&
        ((voice.queue[voice.queueHead].entryFlags & DXCA_VBUF_FLAG_LOOP_INFINITE) != 0u);
    if (headEntryLoopInfinite) {
      const QueueEntry& headEnt = voice.queue[voice.queueHead];
      const uint32_t ls = (headEnt.loopStartFrame < buf->frameCount) ? headEnt.loopStartFrame : 0u;
      const uint32_t le = (headEnt.loopLengthFrames > 0u &&
                           static_cast<uint64_t>(ls) + headEnt.loopLengthFrames <= buf->frameCount)
                              ? (ls + headEnt.loopLengthFrames)
                              : buf->frameCount;
      const double loopStartD = static_cast<double>(ls);
      const double loopEndD = static_cast<double>(le);
      const double loopSpanD = loopEndD - loopStartD;
      if (loopSpanD > 0.0 && voice.frameCursor >= loopEndD) {
        voice.frameCursor = loopStartD + std::fmod(voice.frameCursor - loopStartD, loopSpanD);
        if (!std::isfinite(voice.frameCursor) || voice.frameCursor < loopStartD) {
          voice.frameCursor = loopStartD;
        }
      }
    }
    if (voice.frameCursor >= static_cast<double>(buf->frameCount)) {
      if (voice.queueMode && voice.looping != 0u && voice.queueCount > 0u) {
        if (voice.queueCount == 1u) {
          voice.frameCursor = std::fmod(voice.frameCursor, static_cast<double>(buf->frameCount));
          if (!std::isfinite(voice.frameCursor) || voice.frameCursor < 0.0) {
            voice.frameCursor = 0.0;
          }
        } else {
          // OpenAL 1.1 §4.3.2: multi-buffer looping queues advance an immutable play index
          // without mutating queue[] or breaking monotonic queueSeq ordering.
          bool queueInvalid = false;
          uint32_t hops = 0u;
          while (voice.frameCursor >= static_cast<double>(buf->frameCount) &&
                 hops < voice.queueCount) {
            voice.frameCursor -= static_cast<double>(buf->frameCount);
            voice.queueLoopIdx = (voice.queueLoopIdx + 1u) % voice.queueCount;
            ++hops;
            activeBufId =
                voice.queue[(voice.queueHead + voice.queueLoopIdx) % kMaxVoiceQueue].bufferId;
            if (activeBufId == 0u || activeBufId >= kMaxBuffers) {
              queueInvalid = true;
              break;
            }
            buf = &buffers_[activeBufId];
            if (buf->valid == 0u || buf->interleavedSamples == nullptr || buf->frameCount == 0u ||
                (buf->channels != 1u && buf->channels != 2u)) {
              queueInvalid = true;
              break;
            }
          }
          if (queueInvalid) {
            voice.frameCursor = 0.0;
            voice.seekPending = false;
            voice.state = DXCA_VOICE_STOPPED;
            stoppedAtIdx = outIdx;
            break;
          }
          if (voice.frameCursor >= static_cast<double>(buf->frameCount)) {
            voice.frameCursor = std::fmod(voice.frameCursor, static_cast<double>(buf->frameCount));
          }
        }
      } else if (voice.queueMode) {
        bool queueStopped = false;
        while (voice.frameCursor >= static_cast<double>(buf->frameCount)) {
          const auto cons = dxca::generated::wire::vqConsumeHead(kMaxVoiceQueue, voice.queueHead,
                                                                 voice.queueCount);
          if (!cons.ok) {
            voice.frameCursor = 0.0;
            voice.seekPending = false;
            voice.state = DXCA_VOICE_STOPPED;
            queueStopped = true;
            break;
          }
          const QueueEntry finished = voice.queue[cons.slotIdx];
          if (finished.queueSeq > voice.buffersProcessed) {
            voice.buffersProcessed = finished.queueSeq;
          }
          voice.frameCursor -= static_cast<double>(buf->frameCount);
          voice.queueHead = static_cast<uint32_t>(cons.nextHead);
          voice.queueCount = static_cast<uint32_t>(cons.nextCount);
          if (voice.queueCount == 0u) {
            voice.frameCursor = 0.0;
            voice.seekPending = false;
            voice.state = DXCA_VOICE_STOPPED;
            queueStopped = true;
            break;
          }
          activeBufId = voice.queue[voice.queueHead].bufferId;
          if (activeBufId == 0u || activeBufId >= kMaxBuffers) {
            voice.frameCursor = 0.0;
            voice.seekPending = false;
            voice.state = DXCA_VOICE_STOPPED;
            queueStopped = true;
            break;
          }
          buf = &buffers_[activeBufId];
          if (buf->valid == 0u || buf->interleavedSamples == nullptr || buf->frameCount == 0u ||
              (buf->channels != 1u && buf->channels != 2u)) {
            voice.frameCursor = 0.0;
            voice.seekPending = false;
            voice.state = DXCA_VOICE_STOPPED;
            queueStopped = true;
            break;
          }
        }
        if (queueStopped) {
          stoppedAtIdx = outIdx;
          break;
        }
      } else if (voice.looping != 0u) {
        voice.frameCursor = std::fmod(voice.frameCursor, static_cast<double>(buf->frameCount));
        if (!std::isfinite(voice.frameCursor) || voice.frameCursor < 0.0) {
          voice.frameCursor = 0.0;
        }
      } else {
        voice.frameCursor = 0.0;
        voice.seekPending = false;
        voice.state = DXCA_VOICE_STOPPED;
        stoppedAtIdx = outIdx;
        break;
      }
    }

    float rawL = 0.0f;
    float rawR = 0.0f;
    const bool wrapSample = (voice.looping != 0u) && (!voice.queueMode || voice.queueCount == 1u);
    sampleVoice(buf, voice.frameCursor, wrapSample, &rawL, &rawR);

    float dryL = rawL * (buf->channels == 1u ? gainL : stGainL);
    float dryR = rawR * (buf->channels == 1u ? gainR : stGainR);

    if (useHrir && buf->channels == 1u) {
      // Feed unpanned mono signal into HRIR convolution; balL/balR applies balance once at output.
      const float monoIn = rawL * totalGain;
      constexpr uint32_t kHistSize = kHrirTaps * 2u;
      constexpr uint32_t kHistMask = kHistSize - 1u;
      const uint32_t wIdx = voice.hrirHistIdx;
      voice.hrirHist[wIdx] = flushDenormal(monoIn);
      float outL = 0.0f;
      float outR = 0.0f;
      const uint32_t delL = std::min<uint32_t>(hrirPair.delayL, kHrirTaps - 1u);
      const uint32_t delR = std::min<uint32_t>(hrirPair.delayR, kHrirTaps - 1u);
      for (uint32_t k = 0u; k < kHrirTaps; ++k) {
        const float sL =
            voice.hrirHist[dxca::protocol::hrirHistoryReadIdx(wIdx, delL, k, kHrirTaps)];
        const float sR =
            voice.hrirHist[dxca::protocol::hrirHistoryReadIdx(wIdx, delR, k, kHrirTaps)];
        outL += sL * hrirPair.left[k];
        outR += sR * hrirPair.right[k];
      }
      voice.hrirHistIdx = (wIdx + 1u) & kHistMask;
      dryL = flushDenormal(outL) * balL;
      dryR = flushDenormal(outR) * balR;
    } else if (applyHrtf && buf->channels == 1u) {
      const float shadowMix = clampFloat(std::fabs(pan), 0.0f, 1.0f);
      const float lpfAlpha = 1.0f - 0.65f * shadowMix;
      const float farAtten = 1.0f - 0.30f * shadowMix;
      if (pan > 0.0f) {
        voice.hrtfShadowL =
            flushDenormal(voice.hrtfShadowL + lpfAlpha * (dryL - voice.hrtfShadowL));
        dryL = voice.hrtfShadowL * farAtten;
      } else {
        voice.hrtfShadowR =
            flushDenormal(voice.hrtfShadowR + lpfAlpha * (dryR - voice.hrtfShadowR));
        dryR = voice.hrtfShadowR * farAtten;
      }
    }

    if (directActive) {
      BiquadFilter& f = voice.directBiquad;
      const float xL = dryL;
      const float yL = flushDenormal(f.b0 * xL + f.z1L);
      f.z1L = flushDenormal(f.b1 * xL - f.a1 * yL + f.z2L);
      f.z2L = flushDenormal(f.b2 * xL - f.a2 * yL);
      dryL = yL;

      const float xR = dryR;
      const float yR = flushDenormal(f.b0 * xR + f.z1R);
      f.z1R = flushDenormal(f.b1 * xR - f.a1 * yR + f.z2R);
      f.z2R = flushDenormal(f.b2 * xR - f.a2 * yR);
      dryR = yR;
    }

    if (airAbsorbActive) {
      voice.airLpL = flushDenormal(voice.airLpL * airLpCoeff + dryL * (1.0f - airLpCoeff));
      voice.airLpR = flushDenormal(voice.airLpR * airLpCoeff + dryR * (1.0f - airLpCoeff));
      dryL = voice.airLpL;
      dryR = voice.airLpR;
    }

    const bool insertDryMute =
        anyDryReplacingAux &&
        ((voice.inlineFilterFlags & DXCA_VEFX_INLINE_FLAG_INSERT_DRY_MUTE) != 0u);
    if (!insertDryMute) {
      dryStereo[outIdx * 2u] += dryL;
      dryStereo[outIdx * 2u + 1u] += dryR;
    }
    voice.lastSampleL = insertDryMute ? 0.0f : dryL;
    voice.lastSampleR = insertDryMute ? 0.0f : dryR;

    if (anyAuxActive) {
      for (uint32_t s = 0u; s < kMaxVoiceAuxSends; ++s) {
        if (!sendEnabled[s]) {
          continue;
        }
        float sendL = rawL * (buf->channels == 1u ? gainL : stGainL) * auxRoomAtten;
        float sendR = rawR * (buf->channels == 1u ? gainR : stGainR) * auxRoomAtten;
        BiquadFilter& sf = voice.auxBiquads[s];
        if (sf.active) {
          const float xL = sendL;
          const float yL = flushDenormal(sf.b0 * xL + sf.z1L);
          sf.z1L = flushDenormal(sf.b1 * xL - sf.a1 * yL + sf.z2L);
          sf.z2L = flushDenormal(sf.b2 * xL - sf.a2 * yL);
          sendL = yL;

          const float xR = sendR;
          const float yR = flushDenormal(sf.b0 * xR + sf.z1R);
          sf.z1R = flushDenormal(sf.b1 * xR - sf.a1 * yR + sf.z2R);
          sf.z2R = flushDenormal(sf.b2 * xR - sf.a2 * yR);
          sendR = yR;
        }
        float* auxDst = auxPtrs[sendSlotIdx[s]];
        auxDst[outIdx * 2u] += sendL;
        auxDst[outIdx * 2u + 1u] += sendR;
      }
    }

    const double step = (static_cast<double>(buf->sampleRate) * static_cast<double>(effPitch)) /
                        static_cast<double>(outputSampleRate);
    voice.frameCursor += step;
  }

  if (voice.state != DXCA_VOICE_PLAYING &&
      (std::fabs(voice.lastSampleL) > 1.0e-5f || std::fabs(voice.lastSampleR) > 1.0e-5f)) {
    // Render fade-out immediately starting at stoppedAtIdx (zero silent gap / double-pop)
    // and carry only any remaining ramp samples to the next render chunk.
    uint32_t rem = kFadeOutSamples;
    const float invFade = 1.0f / static_cast<float>(kFadeOutSamples);
    uint32_t idx = stoppedAtIdx;
    while (idx < chunkFrames && rem > 0u) {
      const float scale = static_cast<float>(rem) * invFade;
      dryStereo[idx * 2u] += voice.lastSampleL * scale;
      dryStereo[idx * 2u + 1u] += voice.lastSampleR * scale;
      --rem;
      ++idx;
    }
    voice.fadeRemaining = rem;
    if (rem == 0u) {
      voice.lastSampleL = 0.0f;
      voice.lastSampleR = 0.0f;
    }
  }
}

void MixerRt::renderBlock(float* outStereo, uint32_t frameCount, uint32_t outputSampleRate,
                          DxcaSharedCursorSlot* cursorTable,
                          uint32_t cursorSlotCount) noexcept DXCA_RT_NONBLOCKING {
  if (!outStereo || frameCount == 0u) {
    return;
  }
  if (outputSampleRate == 0u) {
    outputSampleRate = 48000u;
  }
  if (!sincLutReady_) {
    buildSincLut();
  }
  if (outputSampleRate != lastSampleRate_) {
    lastSampleRate_ = outputSampleRate;
    refreshAllVoiceFilterConfigs(outputSampleRate);
  }

  uint32_t r = cmdReadIdx_.load(std::memory_order_relaxed);
  const uint32_t w = cmdWriteIdx_.load(std::memory_order_acquire);
  const uint32_t pending = dxca::generated::wire::cmdRingUsed(kRtCmdCapacity, w, r);
  uint32_t lastSafe = 0u;
  uint32_t batchDepth = 0u;
  for (uint32_t i = 0u; i < pending; ++i) {
    const uint32_t idx = (r + i) & (kRtCmdCapacity - 1u);
    const RtOp op = cmdRing_[idx].op;
    if (op == RtOp::BatchBegin) {
      ++batchDepth;
    } else if (op == RtOp::BatchEnd) {
      if (batchDepth > 0u) {
        --batchDepth;
      }
    }
    if (batchDepth == 0u) {
      lastSafe = i + 1u;
    }
  }
  const uint32_t toDrain =
      dxca::protocol::planBatchSafeDrainCount(pending, lastSafe, batchDepth, kRtCmdCapacity);
  for (uint32_t i = 0u; i < toDrain; ++i) {
    const auto pop = dxca::generated::wire::cmdRingPop(kRtCmdCapacity, w, r);
    if (!pop.ok) {
      break;
    }
    const RtCommand& c = cmdRing_[pop.slotIdx];
    applyCommand(c, outputSampleRate);
    if (c.cmdSeq > appliedCmdSeq_) {
      appliedCmdSeq_ = c.cmdSeq;
    }
    r = static_cast<uint32_t>(pop.nextIdx);
  }
  cmdReadIdx_.store(r, std::memory_order_release);

  float listenerForward[3] = {listener_.at[0], listener_.at[1], listener_.at[2]};
  float listenerUp[3] = {listener_.up[0], listener_.up[1], listener_.up[2]};
  normalizeVec3(listenerForward, 0.0f, 0.0f, -1.0f);
  normalizeVec3(listenerUp, 0.0f, 1.0f, 0.0f);
  float listenerRight[3] = {1.0f, 0.0f, 0.0f};
  computeListenerRight(listenerForward, listenerUp, listenerRight);
  {
    float qw = 1.0f;
    float qx = 0.0f;
    float qy = 0.0f;
    float qz = 0.0f;
    for (int attempt = 0; attempt < 4; ++attempt) {
      const uint32_t s1 = headQuatSeq_.load(std::memory_order_acquire);
      if ((s1 & 1u) != 0u) {
        continue;
      }
      const float candW = headQuatW_.load(std::memory_order_relaxed);
      const float candX = headQuatX_.load(std::memory_order_relaxed);
      const float candY = headQuatY_.load(std::memory_order_relaxed);
      const float candZ = headQuatZ_.load(std::memory_order_relaxed);
      std::atomic_thread_fence(std::memory_order_acquire);
      const uint32_t s2 = headQuatSeq_.load(std::memory_order_relaxed);
      if (dxca::protocol::seqReaderAccept(s1, s2)) {
        qw = candW;
        qx = candX;
        qy = candY;
        qz = candZ;
        break;
      }
    }
    const float qNormSq = qw * qw + qx * qx + qy * qy + qz * qz;
    if (std::isfinite(qNormSq) && qNormSq > 1.0e-6f &&
        (std::fabs(qw - 1.0f) > 1.0e-5f || std::fabs(qx) > 1.0e-5f || std::fabs(qy) > 1.0e-5f ||
         std::fabs(qz) > 1.0e-5f)) {
      const float invQ = 1.0f / std::sqrt(qNormSq);
      qw *= invQ;
      qx *= invQ;
      qy *= invQ;
      qz *= invQ;
      // Rotate head in the listener's local orthonormal basis (R0, U0, B0 = -F0)
      // so head yaw/pitch/roll stay body-relative regardless of world facing.
      const float b0[3] = {-listenerForward[0], -listenerForward[1], -listenerForward[2]};
      const float u0[3] = {
          listenerRight[1] * listenerForward[2] - listenerRight[2] * listenerForward[1],
          listenerRight[2] * listenerForward[0] - listenerRight[0] * listenerForward[2],
          listenerRight[0] * listenerForward[1] - listenerRight[1] * listenerForward[0],
      };
      float fLoc[3] = {0.0f, 0.0f, -1.0f};
      float uLoc[3] = {0.0f, 1.0f, 0.0f};
      rotateVecByQuat(qw, qx, qy, qz, fLoc);
      rotateVecByQuat(qw, qx, qy, qz, uLoc);
      for (int c = 0; c < 3; ++c) {
        listenerForward[c] = fLoc[0] * listenerRight[c] + fLoc[1] * u0[c] + fLoc[2] * b0[c];
        listenerUp[c] = uLoc[0] * listenerRight[c] + uLoc[1] * u0[c] + uLoc[2] * b0[c];
      }
      computeListenerRight(listenerForward, listenerUp, listenerRight);
    }
  }

  std::array<bool, kMaxAuxSlots> auxActive{};
  for (uint32_t s = 0u; s < kMaxAuxSlots; ++s) {
    if (eaxEnabled_ == 0u && isEaxAuxSlotId(s + 1u)) {
      continue;
    }
    const uint32_t eid = auxSlots_[s].effectId;
    if (eid > 0u && eid < kMaxEfxEffects && effects_[eid].effectType != DXCA_EFX_EFFECT_NULL &&
        auxSlots_[s].gain > 1.0e-5f) {
      auxActive[s] = true;
    }
  }

  std::array<float*, kMaxAuxSlots> auxPtrs{};
  for (uint32_t s = 0u; s < kMaxAuxSlots; ++s) {
    auxPtrs[s] = auxActive[s] ? auxStorage_[s].data() : nullptr;
  }

  uint32_t frameOffset = 0u;
  while (frameOffset < frameCount) {
    const uint32_t chunkFrames =
        (frameCount - frameOffset) < kMixChunkFrames ? (frameCount - frameOffset) : kMixChunkFrames;
    float* dryChunk = outStereo + frameOffset * 2u;
    for (uint32_t i = 0u; i < chunkFrames * 2u; ++i) {
      dryChunk[i] = 0.0f;
    }
    for (uint32_t s = 0u; s < kMaxAuxSlots; ++s) {
      if (auxActive[s]) {
        for (uint32_t i = 0u; i < chunkFrames * 2u; ++i) {
          auxStorage_[s][i] = 0.0f;
        }
      }
    }

    uint32_t playingVoices = 0u;
    for (uint32_t v = 1u; v < kMaxVoices; ++v) {
      if (voices_[v].allocated &&
          (voices_[v].state == DXCA_VOICE_PLAYING || voices_[v].fadeRemaining > 0u)) {
        if (voices_[v].state == DXCA_VOICE_PLAYING) {
          ++playingVoices;
        }
        mixVoiceChunk(voices_[v], chunkFrames, outputSampleRate, listenerForward, listenerUp,
                      listenerRight, dryChunk, auxPtrs, auxActive);
      }
    }
    if (frameOffset == 0u) {
      activeVoiceCount_.store(playingVoices, std::memory_order_relaxed);
    }

    for (uint32_t s = 0u; s < kMaxAuxSlots; ++s) {
      if (!auxActive[s]) {
        continue;
      }
      const uint32_t eid = auxSlots_[s].effectId;
      if (eid == 0u || eid >= kMaxEfxEffects || effects_[eid].effectType == DXCA_EFX_EFFECT_NULL) {
        continue;
      }
      if (effects_[eid].effectType == DXCA_EFX_EFFECT_REVERB ||
          effects_[eid].effectType == DXCA_EFX_EFFECT_EAXREVERB) {
        reverbStates_[s].processBlock(auxStorage_[s].data(), dryChunk, chunkFrames,
                                      outputSampleRate, effects_[eid], auxSlots_[s].gain);
      } else {
        auxEffectStates_[s].processBlock(auxStorage_[s].data(), dryChunk, chunkFrames,
                                         outputSampleRate, effects_[eid], auxSlots_[s].gain);
      }
    }

    const float masterGain = listener_.gain;
    float sumL = 0.0f;
    float sumR = 0.0f;
    for (uint32_t i = 0u; i < chunkFrames; ++i) {
      sumL += dryChunk[i * 2u] * masterGain;
      sumR += dryChunk[i * 2u + 1u] * masterGain;
    }
    const float invFrames = 1.0f / static_cast<float>(chunkFrames);
    const float prevDcL = dcEstL_;
    const float prevDcR = dcEstR_;
    const float meanL = sumL * invFrames;
    const float meanR = sumR * invFrames;
    // Clamp sub-Hz drift so pure AC waveforms never accumulate bias while real DC steps are tracked.
    constexpr float kDcAlpha = 0.04f;
    dcEstL_ = flushDenormal(prevDcL + kDcAlpha * (meanL - prevDcL));
    dcEstR_ = flushDenormal(prevDcR + kDcAlpha * (meanR - prevDcR));
    if (std::fabs(dcEstL_) < 1.0e-5f) {
      dcEstL_ = 0.0f;
    }
    if (std::fabs(dcEstR_) < 1.0e-5f) {
      dcEstR_ = 0.0f;
    }
    const float stepDcL = (dcEstL_ - prevDcL) * invFrames;
    const float stepDcR = (dcEstR_ - prevDcR) * invFrames;
    const uint32_t pendingFade = declickPendingFrames_.exchange(0u, std::memory_order_acq_rel);
    if (pendingFade > 0u) {
      declickFramesTotal_ = pendingFade;
      declickFramesRemaining_ = pendingFade;
    }
    const float focusTarget = focusTargetGain_.load(std::memory_order_relaxed);
    const bool fastUnityPath =
        (focusTarget == 1.0f) && (focusCurrentGain_ == 1.0f) && (declickFramesRemaining_ == 0u);

    float curDcL = prevDcL;
    float curDcR = prevDcR;
    if (fastUnityPath) {
      for (uint32_t i = 0u; i < chunkFrames; ++i) {
        curDcL += stepDcL;
        curDcR += stepDcR;
        const float valL = dryChunk[i * 2u] * masterGain - curDcL;
        const float valR = dryChunk[i * 2u + 1u] * masterGain - curDcR;
        dryChunk[i * 2u] = softClip(valL);
        dryChunk[i * 2u + 1u] = softClip(valR);
      }
    } else {
      const float rampStep = 1.0f / std::max(1.0f, static_cast<float>(outputSampleRate) * 0.02f);
      for (uint32_t i = 0u; i < chunkFrames; ++i) {
        curDcL += stepDcL;
        curDcR += stepDcR;
        const float valL = dryChunk[i * 2u] * masterGain - curDcL;
        const float valR = dryChunk[i * 2u + 1u] * masterGain - curDcR;

        if (focusCurrentGain_ < focusTarget) {
          focusCurrentGain_ = std::min(focusTarget, focusCurrentGain_ + rampStep);
        } else if (focusCurrentGain_ > focusTarget) {
          focusCurrentGain_ = std::max(focusTarget, focusCurrentGain_ - rampStep);
        }

        float fade = 1.0f;
        if (declickFramesRemaining_ > 0u && declickFramesTotal_ > 0u) {
          fade = 1.0f - static_cast<float>(declickFramesRemaining_) /
                            static_cast<float>(declickFramesTotal_);
          --declickFramesRemaining_;
        }

        const float totalOutGain = focusCurrentGain_ * fade;
        dryChunk[i * 2u] = softClip(valL * totalOutGain);
        dryChunk[i * 2u + 1u] = softClip(valR * totalOutGain);
      }
    }

    frameOffset += chunkFrames;
  }

  writeTapStereo(outStereo, frameCount);

  const uint64_t nextEpoch = completedRenderEpoch_.load(std::memory_order_relaxed) + 1u;
  completedCmdSeq_.store(appliedCmdSeq_, std::memory_order_release);
  completedRenderEpoch_.store(nextEpoch, std::memory_order_release);

  const uint32_t underruns = static_cast<uint32_t>(underrunCount_.load(std::memory_order_relaxed));
  if (cursorTable && cursorSlotCount > 0u) {
    atomicPublishCursor(&cursorTable[0], nextEpoch, 0u, 0u, 0u, DXCA_VOICE_INITIAL, 0u, underruns);
    const uint32_t limit = cursorSlotCount < kMaxVoices ? cursorSlotCount : kMaxVoices;
    for (uint32_t v = 1u; v < limit; ++v) {
      const VoiceSlot& voice = voices_[v];
      if (!voice.allocated) {
        if (__atomic_load_n(&cursorTable[v].voiceState, __ATOMIC_RELAXED) != DXCA_VOICE_INITIAL) {
          atomicPublishCursor(&cursorTable[v], nextEpoch, 0u, 0u, 0u, DXCA_VOICE_INITIAL, 0u,
                              underruns);
        }
        continue;
      }
      uint64_t playBytes = 0u;
      uint64_t writeSafeBytes = 0u;
      const uint32_t pubQueueSlot =
          (voice.queueMode && voice.queueCount > 0u)
              ? ((voice.queueHead +
                  (voice.looping != 0u ? (voice.queueLoopIdx % voice.queueCount) : 0u)) %
                 kMaxVoiceQueue)
              : 0u;
      const uint32_t activeBuf =
          voice.queueMode ? (voice.queueCount > 0u ? voice.queue[pubQueueSlot].bufferId : 0u)
                          : voice.staticBufferId;
      if (activeBuf > 0u && activeBuf < kMaxBuffers && buffers_[activeBuf].valid != 0u) {
        const RtBufferView& buf = buffers_[activeBuf];
        const double safeCursor =
            (std::isfinite(voice.frameCursor) && voice.frameCursor > 0.0) ? voice.frameCursor : 0.0;
        const auto curFrame = static_cast<uint64_t>(safeCursor);
        playBytes = curFrame * buf.bytesPerFrame;
        if (playBytes > buf.byteSize) {
          playBytes = buf.byteSize;
        }
        if (buf.byteSize > 0u && buf.bytesPerFrame > 0u) {
          playBytes %= buf.byteSize;
          if (voice.state == DXCA_VOICE_PLAYING) {
            const float effPitch = voice.pitch * computeDopplerPitch(voice);
            const double ratio =
                (outputSampleRate > 0u)
                    ? ((static_cast<double>(buf.sampleRate) * static_cast<double>(effPitch)) /
                       static_cast<double>(outputSampleRate))
                    : 1.0;
            uint64_t leadFrames = static_cast<uint64_t>(
                std::ceil(static_cast<double>(frameCount) * (ratio > 0.0 ? ratio : 1.0)));
            if (leadFrames == 0u) {
              leadFrames = 1u;
            }
            uint64_t leadBytes = leadFrames * buf.bytesPerFrame;
            if (buf.byteSize > buf.bytesPerFrame && leadBytes >= buf.byteSize) {
              leadBytes = buf.byteSize - buf.bytesPerFrame;
            }
            writeSafeBytes = (playBytes + leadBytes) % buf.byteSize;
          } else {
            writeSafeBytes = playBytes;
          }
        }
      }
      atomicPublishCursor(&cursorTable[v], nextEpoch, playBytes, writeSafeBytes,
                          voice.buffersProcessed, voice.state, voice.lastLifecycleSeq, underruns);
    }
  }
}

void MixerRt::setHeadTrackQuaternion(float w, float x, float y,
                                     float z) noexcept DXCA_RT_NONBLOCKING {
  if (!std::isfinite(w) || !std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z)) {
    return;
  }
  const uint32_t s = headQuatSeq_.load(std::memory_order_relaxed);
  headQuatSeq_.store(s + 1u, std::memory_order_relaxed);
  std::atomic_thread_fence(std::memory_order_release);
  headQuatW_.store(w, std::memory_order_relaxed);
  headQuatX_.store(x, std::memory_order_relaxed);
  headQuatY_.store(y, std::memory_order_relaxed);
  headQuatZ_.store(z, std::memory_order_relaxed);
  headQuatSeq_.store(s + 2u, std::memory_order_release);
}

void MixerRt::setFocusGain(float gain) noexcept DXCA_RT_NONBLOCKING {
  const float clamped = std::isfinite(gain) ? std::clamp(gain, 0.0f, 1.0f) : 1.0f;
  focusTargetGain_.store(clamped, std::memory_order_release);
}

}  // namespace dxca::dsp
