// SPDX-License-Identifier: LGPL-2.1-or-later
// Layer 2: OpenAL source lifecycle, queueing, playback state, and cursor queries.
#include "openal_source.hpp"
#include "openal_buffer.hpp"

namespace dxca::openal::detail {

void pushSourceParams(ALuint sid, const SourceMeta& s, uint32_t mask) {
  (void)sid;
  if (isCurrentContextLoopback() || s.unixVoiceId == 0u) {
    return;
  }
  DxcaCmdVoiceParamsPayload p{};
  float eaxScale = 1.0f;
  float effRolloff = s.rolloff;
  float doppRatio = 1.0f;
  float panOffset = 0.0f;
  if (gEaxActive) {
    const uint32_t ver = (s.activeEaxVersion != 0u) ? s.activeEaxVersion : 2u;
    const auto eaxSrcMb = dxca::efx_ir::selectActiveEaxSourceMb(
        ver, s.eaxCommitted.lDirect, s.eaxCommitted.lOcclusion, s.eaxCommitted.lObstruction,
        s.eax30Committed.lDirect, s.eax30Committed.lOcclusion, s.eax30Committed.lObstruction,
        s.eax45Committed.base.lDirect, s.eax45Committed.base.lOcclusion,
        s.eax45Committed.base.lObstruction);
    int32_t dHf = s.eaxCommitted.lDirectHF;
    int32_t rMb = s.eaxCommitted.lRoom;
    int32_t rHf = s.eaxCommitted.lRoomHF;
    int32_t excl = 0;
    int64_t occDirR = 1000;
    int64_t occRoomR =
        dxca::efx_ir::quantizeFiniteI64(s.eaxCommitted.flOcclusionRoomRatio, 1000.0, 1500);
    int32_t outVolHf = s.eaxCommitted.lOutsideVolumeHF;
    int64_t airAbs =
        dxca::efx_ir::quantizeFiniteI64(s.eaxCommitted.flAirAbsorptionFactor, 1000.0, 1000);
    int64_t roomRoll =
        dxca::efx_ir::quantizeFiniteI64(s.eaxCommitted.flRoomRolloffFactor, 1000.0, 0);
    int64_t srcRoll = 0;
    int64_t srcDopp = 0;
    if (ver == 4u) {
      dHf = s.eax45Committed.base.lDirectHF;
      rMb = s.eax45Committed.base.lRoom;
      rHf = s.eax45Committed.base.lRoomHF;
      excl = s.eax45Committed.base.lExclusion;
      occDirR = dxca::efx_ir::quantizeFiniteI64(s.eax45Committed.base.flOcclusionDirectRatio,
                                                1000.0, 1000);
      occRoomR =
          dxca::efx_ir::quantizeFiniteI64(s.eax45Committed.base.flOcclusionRoomRatio, 1000.0, 1500);
      outVolHf = s.eax45Committed.base.lOutsideVolumeHF;
      airAbs = dxca::efx_ir::quantizeFiniteI64(s.eax45Committed.base.flAirAbsorptionFactor, 1000.0,
                                               1000);
      roomRoll =
          dxca::efx_ir::quantizeFiniteI64(s.eax45Committed.base.flRoomRolloffFactor, 1000.0, 0);
      srcRoll = dxca::efx_ir::quantizeFiniteI64(s.eax45Committed.base.flRolloffFactor, 1000.0, 0);
      srcDopp = dxca::efx_ir::quantizeFiniteI64(s.eax45Committed.base.flDopplerFactor, 1000.0, 0);
    } else if (ver == 3u) {
      dHf = s.eax30Committed.lDirectHF;
      rMb = s.eax30Committed.lRoom;
      rHf = s.eax30Committed.lRoomHF;
      excl = s.eax30Committed.lExclusion;
      occDirR =
          dxca::efx_ir::quantizeFiniteI64(s.eax30Committed.flOcclusionDirectRatio, 1000.0, 1000);
      occRoomR =
          dxca::efx_ir::quantizeFiniteI64(s.eax30Committed.flOcclusionRoomRatio, 1000.0, 1500);
      outVolHf = s.eax30Committed.lOutsideVolumeHF;
      airAbs =
          dxca::efx_ir::quantizeFiniteI64(s.eax30Committed.flAirAbsorptionFactor, 1000.0, 1000);
      roomRoll = dxca::efx_ir::quantizeFiniteI64(s.eax30Committed.flRoomRolloffFactor, 1000.0, 0);
      srcRoll = dxca::efx_ir::quantizeFiniteI64(s.eax30Committed.flRolloffFactor, 1000.0, 0);
      srcDopp = dxca::efx_ir::quantizeFiniteI64(s.eax30Committed.flDopplerFactor, 1000.0, 0);
    }
    const auto eaxLowered = dxca::efx_ir::lowerEaxSourceParams(
        static_cast<int32_t>(eaxSrcMb.directMb), dHf, rMb, rHf,
        static_cast<int32_t>(eaxSrcMb.obstructionMb), static_cast<int32_t>(eaxSrcMb.occlusionMb),
        excl, occDirR, occRoomR, outVolHf, airAbs, roomRoll);
    eaxScale = static_cast<float>(eaxLowered.directGainMicro) * 1.0e-6f;
    if (ver >= 3u) {
      const auto f3d = dxca::efx_ir::computeEaxSource3dFactors(
          dxca::efx_ir::quantizeFiniteI64(s.rolloff, 1000.0, 1000), srcRoll,
          dxca::efx_ir::quantizeFiniteI64(gDopplerFactor, 1000.0, 1000), srcDopp, ver);
      effRolloff = static_cast<float>(f3d.effectiveRolloffMilli) * 0.001f;
      if (gDopplerFactor > 1.0e-4f) {
        doppRatio = (static_cast<float>(f3d.effectiveDopplerMilli) * 0.001f) / gDopplerFactor;
      }
    }
    if (ver == 4u && s.sourceRelative != 0u && s.eax45Committed.hasCustomSpeakerLevels) {
      const auto spMix = dxca::efx_ir::computeEax50SpeakerGainPanMilli(
          s.eax45Committed.speakerLevels[0], s.eax45Committed.speakerLevels[1],
          s.eax45Committed.speakerLevels[2], s.eax45Committed.speakerLevels[3],
          s.eax45Committed.speakerLevels[4], s.eax45Committed.speakerLevels[5],
          s.eax45Committed.speakerLevels[6], s.eax45Committed.speakerLevels[7]);
      eaxScale *= static_cast<float>(spMix.gainMilli) * 0.001f;
      panOffset = static_cast<float>(spMix.panMilli) * 0.001f;
    }
  }
  // OpenAL 1.1 §4.1: multichannel buffers are never spatialized unless AL_SOURCE_SPATIALIZE_SOFT=AL_TRUE.
  const ALuint activeBuf =
      s.queueMode ? (s.fifoCount > 0u ? s.fifo[s.fifoHead] : 0u) : s.staticBufferId;
  const bool isMultichannel = (activeBuf > 0u && activeBuf < gBuffers.size() &&
                               gBuffers[activeBuf].allocated && gBuffers[activeBuf].channels > 1u);
  const bool bypassSpatial = isMultichannel && (s.spatializeSoft != AL_TRUE);

  p.gain = s.gain * eaxScale;
  p.pitch = s.pitch;
  p.minGain = s.minGain;
  p.maxGain = s.maxGain;
  p.refDist = s.refDist;
  p.maxDist = s.maxDist;
  p.rolloff = bypassSpatial ? 0.0f : effRolloff;
  p.pan = panOffset;
  if (bypassSpatial) {
    p.pos[0] = 0.0f;
    p.pos[1] = 0.0f;
    p.pos[2] = 0.0f;
    p.vel[0] = 0.0f;
    p.vel[1] = 0.0f;
    p.vel[2] = 0.0f;
    p.sourceRelative = 1u;
  } else {
    std::memcpy(p.pos, s.pos, sizeof(p.pos));
    p.vel[0] = s.vel[0] * doppRatio;
    p.vel[1] = s.vel[1] * doppRatio;
    p.vel[2] = s.vel[2] * doppRatio;
    p.sourceRelative = s.sourceRelative;
  }
  p.looping = s.looping;
  p.paramMask = mask | ((panOffset != 0.0f || s.hadEaxPan) ? DXCA_VPARAM_PAN : 0u) |
                (bypassSpatial ? (DXCA_VPARAM_ROLLOFF | DXCA_VPARAM_POSITION |
                                  DXCA_VPARAM_VELOCITY | DXCA_VPARAM_SOURCE_REL)
                               : 0u);
  if (isCurrentContextLoopback() || s.unixVoiceId == 0u) {
    return;
  }
  winedxca_submit_packet(DXCA_CMD_VOICE_SET_PARAMS, s.unixVoiceId, &p, sizeof(p), 0, nullptr);
}

float angleDegToCos(float deg) {
  const float clamped = std::clamp(deg, 0.0f, 360.0f);
  const float halfRad = (clamped * 0.5f) * (kPi / 180.0f);
  return std::cos(halfRad);
}

void pushSourceEfxLocked(ALuint sid, const SourceMeta& s, uint32_t updateMask) {
  (void)sid;
  if (isCurrentContextLoopback() || s.unixVoiceId == 0u) {
    return;
  }
  DxcaCmdVoiceEfxPayload p{};
  p.directFilterId = s.directFilterId;
  for (uint32_t i = 0u; i < kMaxAuxSends; ++i) {
    p.auxSlotId[i] = s.auxSlotId[i];
    p.auxFilterId[i] = s.auxFilterId[i];
  }
  std::memcpy(p.direction, s.direction, sizeof(p.direction));
  p.coneInnerCos = angleDegToCos(s.coneInnerAngle);
  p.coneOuterCos = angleDegToCos(s.coneOuterAngle);
  p.coneOuterGain = s.coneOuterGain;
  p.coneOuterGainHf = s.coneOuterGainHf;
  p.airAbsorptionFactor = s.airAbsorptionFactor;
  p.roomRolloffFactor = s.roomRolloffFactor;
  p.updateMask = updateMask;
  p.inlineFilterFlags = s.inlineFilterFlags;
  p.directInlineGain = s.directInlineGain;
  p.directInlineGainHf = s.directInlineGainHf;
  for (uint32_t i = 0u; i < kMaxAuxSends; ++i) {
    p.auxInlineGain[i] = s.auxInlineGain[i];
    p.auxInlineGainHf[i] = s.auxInlineGainHf[i];
  }
  winedxca_submit_packet(DXCA_CMD_VOICE_SET_EFX, s.unixVoiceId, &p, sizeof(p), 0, nullptr);
}

void detachSourceAllBuffersLocked(SourceMeta& src) {
  if (src.staticBufferId != 0u) {
    detachBufferRefLocked(src.staticBufferId);
    src.staticBufferId = 0u;
  }
  for (uint32_t i = 0u; i < src.fifoCount; ++i) {
    const uint32_t idx = (src.fifoHead + i) % kMaxSourceFifo;
    detachBufferRefLocked(src.fifo[idx]);
  }
  const auto qs = dxca::openal::stepQueueShadow(5u, src.fifoCount, src.nextQueueSeq,
                                                src.unqueuedTotal, src.optimisticStop,
                                                src.optimisticStopSeq, src.unixQueueCleared, 0u);
  src.fifoHead = 0u;
  src.fifoCount = static_cast<uint32_t>(qs.fifoCount);
  src.nextQueueSeq = static_cast<uint32_t>(qs.nextSeq);
  src.unqueuedTotal = static_cast<uint32_t>(qs.unqueuedTotal);
  src.optimisticStop = qs.optimisticStop;
  src.optimisticStopSeq = static_cast<uint32_t>(qs.optimisticStopSeq);
  src.unixQueueCleared = qs.unixQueueCleared;
  src.loopbackQueueIdx = 0u;
  src.loopbackFramePos = 0.0;
  src.loopbackSeekPending = false;
}

uint32_t computeProcessedCountLocked(ALuint sid, const SourceMeta& src) {
  (void)sid;
  const bool lb = isCurrentContextLoopback();
  uint32_t doneSeq = 0u;
  uint32_t rtProcessed = 0u;
  if (!lb && src.unixVoiceId != 0u) {
    const DxcaSharedCursorSlot* slot = winedxca_get_cursor_slot(src.unixVoiceId);
    winedxca_inc_cursor_poll();
    if (slot) {
      DxcaSharedCursorSlot snap{};
      (void)dxcaReadCursorSlotConsistent(slot, &snap);
      doneSeq = snap.notifyEpoch;
      rtProcessed = snap.buffersProcessed;
    }
  }
  return dxca::openal::computeProcessedCount(lb, src.loopbackQueueIdx, src.fifoCount, doneSeq,
                                             src.lastLifecycleSeq, rtProcessed, src.optimisticStop,
                                             src.optimisticStopSeq, src.unqueuedTotal);
}

ALenum querySourceStateLocked(ALuint sid, const SourceMeta& src) {
  (void)sid;
  const bool lb = isCurrentContextLoopback();
  if (lb || src.unixVoiceId == 0u) {
    return static_cast<ALenum>(dxca::openal::resolveSourceState(
        true, static_cast<uint32_t>(src.expectedState), 0u, 0u, 0u));
  }
  const DxcaSharedCursorSlot* slot = winedxca_get_cursor_slot(src.unixVoiceId);
  winedxca_inc_cursor_poll();
  if (!slot) {
    return src.expectedState;
  }
  DxcaSharedCursorSlot snap{};
  (void)dxcaReadCursorSlotConsistent(slot, &snap);
  return static_cast<ALenum>(
      dxca::openal::resolveSourceState(false, static_cast<uint32_t>(src.expectedState),
                                       snap.notifyEpoch, src.lastLifecycleSeq, snap.voiceState));
}

uint64_t querySourcePlayBytesLocked(ALuint sid, const SourceMeta& src) {
  if (isCurrentContextLoopback()) {
    if (src.expectedState != AL_PLAYING && src.expectedState != AL_PAUSED) {
      return 0u;
    }
    const ALuint bid =
        src.queueMode ? (src.loopbackQueueIdx < src.fifoCount
                             ? src.fifo[(src.fifoHead + src.loopbackQueueIdx) % src.fifo.size()]
                             : 0u)
                      : src.staticBufferId;
    uint32_t bpf = 2u;
    uint32_t maxFrames = 0u;
    if (dxca::openal::validateObjectId(bid, kOpenAlBufferBase, DXCA_OPENAL_BUFFER_COUNT) &&
        gBuffers[bid].allocated && gBuffers[bid].bytesPerFrame > 0u) {
      bpf = gBuffers[bid].bytesPerFrame;
      maxFrames = gBuffers[bid].frameCount;
    }
    const double safePos = (std::isfinite(src.loopbackFramePos) && src.loopbackFramePos > 0.0)
                               ? std::min(src.loopbackFramePos, static_cast<double>(maxFrames))
                               : 0.0;
    return static_cast<uint64_t>(safePos) * bpf;
  }
  const ALenum state = querySourceStateLocked(sid, src);
  if ((state != AL_PLAYING && state != AL_PAUSED) || src.unixVoiceId == 0u) {
    return 0u;
  }
  const DxcaSharedCursorSlot* slot = winedxca_get_cursor_slot(src.unixVoiceId);
  if (!slot) {
    return 0u;
  }
  DxcaSharedCursorSlot snap{};
  (void)dxcaReadCursorSlotConsistent(slot, &snap);
  if (snap.notifyEpoch < src.lastLifecycleSeq) {
    return 0u;
  }
  return snap.playByteOffset;
}

ALuint currentSourceBufferIdLocked(const SourceMeta& src) {
  return src.queueMode ? (src.fifoCount > 0u ? src.fifo[src.fifoHead] : 0u) : src.staticBufferId;
}

void releaseSourceUnixVoiceLocked(ALuint sid, SourceMeta& s) {
  const uint32_t vid = s.unixVoiceId;
  if (vid == 0u) {
    return;
  }
  winedxca_submit_packet(DXCA_CMD_VOICE_STOP, vid, nullptr, 0u, 1, nullptr);
  winedxca_submit_packet(DXCA_CMD_VOICE_DELETE, vid, nullptr, 0u, 1, nullptr);
  if (vid >= kOpenAlVoiceBase && vid < kOpenAlVoiceBase + DXCA_OPENAL_VOICE_COUNT) {
    const uint32_t slotIdx = vid - kOpenAlVoiceBase;
    if (gUnixVoiceOwner[slotIdx] == sid) {
      gUnixVoiceOwner[slotIdx] = 0u;
    }
  }
  s.unixVoiceId = 0u;
}

uint32_t acquireUnixVoiceForSourceLocked(ALuint sid) {
  const auto* cfg = winedxca_get_config();
  const uint32_t maxUnixVoices = dxca::openal::validateMaxVoices(
      cfg ? cfg->maxVoices : DXCA_OPENAL_VOICE_COUNT, DXCA_OPENAL_VOICE_COUNT);
  for (uint32_t i = 0u; i < maxUnixVoices; ++i) {
    if (gUnixVoiceOwner[i] == 0u) {
      gUnixVoiceOwner[i] = sid;
      return kOpenAlVoiceBase + i;
    }
  }
  // Pass 1: reclaim stopped or initial sources.
  for (uint32_t i = 0u; i < maxUnixVoices; ++i) {
    const ALuint owner = gUnixVoiceOwner[i];
    if (owner == 0u || owner == sid || owner >= gSources.size()) {
      continue;
    }
    SourceMeta& os = gSources[owner];
    const ALenum st = querySourceStateLocked(owner, os);
    if (st == AL_STOPPED || st == AL_INITIAL) {
      os.expectedState = st;
      if (os.queueMode && st == AL_STOPPED) {
        os.unixQueueCleared = true;
        os.optimisticStop = true;
        os.optimisticStopSeq = os.nextQueueSeq;
      }
      releaseSourceUnixVoiceLocked(owner, os);
      if (gUnixVoiceOwner[i] == 0u) {
        gUnixVoiceOwner[i] = sid;
        return kOpenAlVoiceBase + i;
      }
    }
  }
  // Pass 2: evict best victim via Lean-proved dsShouldPreferVoiceVictim.
  ALuint bestOwner = 0u;
  uint32_t bestPriority = 0u;
  bool bestLooping = false;
  uint64_t bestSerial = 0u;
  for (uint32_t i = 0u; i < maxUnixVoices; ++i) {
    const ALuint owner = gUnixVoiceOwner[i];
    if (owner == 0u || owner == sid || owner >= gSources.size()) {
      continue;
    }
    const SourceMeta& os = gSources[owner];
    const ALenum st = querySourceStateLocked(owner, os);
    const uint32_t candPrio = (st == AL_PLAYING) ? 1u : 0u;
    const bool candLoop = (os.looping != 0u);
    if (dxca::generated::frontend_math::dsShouldPreferVoiceVictim(
            true, false, candPrio, candLoop, os.playSerial, bestOwner != 0u, bestPriority,
            bestLooping, bestSerial)) {
      bestOwner = owner;
      bestPriority = candPrio;
      bestLooping = candLoop;
      bestSerial = os.playSerial;
    }
  }
  if (bestOwner != 0u) {
    SourceMeta& victim = gSources[bestOwner];
    victim.expectedState = AL_STOPPED;
    if (victim.queueMode) {
      victim.unixQueueCleared = true;
      victim.optimisticStop = true;
      victim.optimisticStopSeq = victim.nextQueueSeq;
    }
    releaseSourceUnixVoiceLocked(bestOwner, victim);
  }
  for (uint32_t i = 0u; i < maxUnixVoices; ++i) {
    if (gUnixVoiceOwner[i] == 0u) {
      gUnixVoiceOwner[i] = sid;
      return kOpenAlVoiceBase + i;
    }
  }
  return 0u;
}

void hydrateUnixVoiceLocked(ALuint sid, SourceMeta& s) {
  if (s.unixVoiceId != 0u) {
    return;
  }
  const uint32_t vid = acquireUnixVoiceForSourceLocked(sid);
  if (vid == 0u) {
    return;
  }
  s.unixVoiceId = vid;
  uint32_t seq = 0u;
  winedxca_submit_packet(DXCA_CMD_VOICE_CREATE, vid, nullptr, 0u, 1, &seq);
  s.lastLifecycleSeq = seq;
  constexpr uint32_t kAllParamsMask =
      DXCA_VPARAM_GAIN | DXCA_VPARAM_PITCH | DXCA_VPARAM_MIN_GAIN | DXCA_VPARAM_MAX_GAIN |
      DXCA_VPARAM_REF_DIST | DXCA_VPARAM_MAX_DIST | DXCA_VPARAM_ROLLOFF | DXCA_VPARAM_POSITION |
      DXCA_VPARAM_VELOCITY | DXCA_VPARAM_LOOPING | DXCA_VPARAM_SOURCE_REL;
  pushSourceParams(sid, s, kAllParamsMask);
  constexpr uint32_t kAllEfxMask = DXCA_VEFX_DIRECT_FILTER | DXCA_VEFX_AUX_SEND | DXCA_VEFX_CONE |
                                   DXCA_VEFX_DIRECTION | DXCA_VEFX_AIR_ROOM |
                                   DXCA_VEFX_INLINE_FILTERS;
  pushSourceEfxLocked(sid, s, kAllEfxMask);
  if (!s.queueMode && s.staticBufferId != 0u) {
    DxcaCmdVoiceBufferPayload bp{s.staticBufferId, 0u, 0u, 0u, 0u, 0u};
    winedxca_submit_packet(DXCA_CMD_VOICE_SET_BUFFER, vid, &bp, sizeof(bp), 1, &seq);
    s.lastLifecycleSeq = seq;
    if (s.pendingUnixSeek) {
      DxcaCmdVoiceSeekPayload seek{s.pendingUnixSeekFrame, 0u, 0u};
      winedxca_submit_packet(DXCA_CMD_VOICE_SEEK, vid, &seek, sizeof(seek), 1, &seq);
      s.lastLifecycleSeq = seq;
    }
  } else if (s.queueMode && s.fifoCount > 0u) {
    s.unixQueueCleared = true;
  }
}

}  // namespace dxca::openal::detail

using namespace dxca::openal::detail;

extern "C" {

void __cdecl alGenSources(ALsizei n, ALuint* sources) {
  OalScopedLock oalLock;
  const uint32_t sourceEnd = kOpenAlSourceBase + kOpenAlSourceCount;
  ALsizei avail = 0;
  for (uint32_t i = kOpenAlSourceBase; i < sourceEnd && avail < n; ++i) {
    if (!gSources[i].allocated) {
      ++avail;
    }
  }
  const uint32_t gv = dxca::openal::validateGenCount(n, avail, sources != nullptr);
  if (gv == 1u) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  if (gv == 2u) {
    setAlError(AL_OUT_OF_MEMORY);
    return;
  }
  ALsizei found = 0;
  for (uint32_t i = kOpenAlSourceBase; i < sourceEnd && found < n; ++i) {
    if (!gSources[i].allocated) {
      gSources[i] = SourceMeta{};
      gSources[i].allocated = true;
      gSources[i].expectedState = AL_INITIAL;
      sources[found++] = i;
      if (gEaxActive) {
        gSources[i].auxSlotId[0] = kEax20SlotId;
      }
    }
  }
}

void __cdecl alDeleteSources(ALsizei n, const ALuint* sources) {
  const uint32_t bv = dxca::openal::validateBatchCount(n, sources != nullptr);
  if (bv == 2u) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  if (bv == 1u) {
    return;
  }
  OalScopedLock oalLock;
  for (ALsizei i = 0; i < n; ++i) {
    const ALuint sid = sources[i];
    const bool inRange = dxca::openal::validateObjectId(sid, kOpenAlSourceBase, kOpenAlSourceCount);
    if (dxca::openal::validateDeleteResource(sid, kOpenAlSourceBase, kOpenAlSourceCount,
                                             inRange ? gSources[sid].allocated : false,
                                             false) != 0u) {
      setAlError(AL_INVALID_NAME);
      return;
    }
    for (ALsizei j = 0; j < i; ++j) {
      if (sources[j] == sid) {
        setAlError(AL_INVALID_NAME);
        return;
      }
    }
  }
  for (ALsizei i = 0; i < n; ++i) {
    const ALuint sid = sources[i];
    if (!gSources[sid].allocated) {
      continue;
    }
    releaseSourceUnixVoiceLocked(sid, gSources[sid]);
    detachSourceAllBuffersLocked(gSources[sid]);
    gSources[sid] = SourceMeta{};
  }
}

ALboolean __cdecl alIsSource(ALuint source) {
  OalScopedLock oalLock;
  return (dxca::openal::validateObjectId(source, kOpenAlSourceBase, kOpenAlSourceCount) &&
          gSources[source].allocated)
             ? AL_TRUE
             : AL_FALSE;
}

void __cdecl alSourcef(ALuint source, ALenum param, ALfloat value) {
  OalScopedLock oalLock;
  if (!dxca::openal::validateObjectId(source, kOpenAlSourceBase, kOpenAlSourceCount) ||
      !gSources[source].allocated) {
    setAlError(AL_INVALID_NAME);
    return;
  }
  SourceMeta& s = gSources[source];
  uint32_t mask = 0u;
  switch (param) {
    case AL_GAIN:
      if (!dxca::openal::validateSourceFloat(0u, value)) {
        setAlError(AL_INVALID_VALUE);
        return;
      }
      if (s.gain != value) {
        s.gain = value;
        mask = DXCA_VPARAM_GAIN;
      }
      break;
    case AL_PITCH:
      if (!dxca::openal::validateSourceFloat(1u, value)) {
        setAlError(AL_INVALID_VALUE);
        return;
      }
      if (s.pitch != value) {
        s.pitch = value;
        mask = DXCA_VPARAM_PITCH;
      }
      break;
    case AL_MIN_GAIN:
      if (!dxca::openal::validateSourceFloat(2u, value)) {
        setAlError(AL_INVALID_VALUE);
        return;
      }
      if (s.minGain != value) {
        s.minGain = value;
        mask = DXCA_VPARAM_MIN_GAIN;
      }
      break;
    case AL_MAX_GAIN:
      if (!dxca::openal::validateSourceFloat(2u, value)) {
        setAlError(AL_INVALID_VALUE);
        return;
      }
      if (s.maxGain != value) {
        s.maxGain = value;
        mask = DXCA_VPARAM_MAX_GAIN;
      }
      break;
    case AL_REFERENCE_DISTANCE:
      if (!dxca::openal::validateSourceFloat(0u, value)) {
        setAlError(AL_INVALID_VALUE);
        return;
      }
      if (s.refDist != value) {
        s.refDist = value;
        mask = DXCA_VPARAM_REF_DIST;
      }
      break;
    case AL_MAX_DISTANCE:
      if (!dxca::openal::validateSourceFloat(0u, value)) {
        setAlError(AL_INVALID_VALUE);
        return;
      }
      if (s.maxDist != value) {
        s.maxDist = value;
        mask = DXCA_VPARAM_MAX_DIST;
      }
      break;
    case AL_ROLLOFF_FACTOR:
      if (!dxca::openal::validateSourceFloat(0u, value)) {
        setAlError(AL_INVALID_VALUE);
        return;
      }
      if (s.rolloff != value) {
        s.rolloff = value;
        mask = DXCA_VPARAM_ROLLOFF;
      }
      break;
    case AL_CONE_INNER_ANGLE:
      if (!dxca::openal::validateSourceFloat(3u, value)) {
        setAlError(AL_INVALID_VALUE);
      } else if (s.coneInnerAngle != value) {
        s.coneInnerAngle = value;
        pushSourceEfxLocked(source, s, DXCA_VEFX_CONE);
      }
      return;
    case AL_CONE_OUTER_ANGLE:
      if (!dxca::openal::validateSourceFloat(3u, value)) {
        setAlError(AL_INVALID_VALUE);
      } else if (s.coneOuterAngle != value) {
        s.coneOuterAngle = value;
        pushSourceEfxLocked(source, s, DXCA_VEFX_CONE);
      }
      return;
    case AL_CONE_OUTER_GAIN:
      if (!dxca::openal::validateSourceFloat(2u, value)) {
        setAlError(AL_INVALID_VALUE);
      } else if (s.coneOuterGain != value) {
        s.coneOuterGain = value;
        pushSourceEfxLocked(source, s, DXCA_VEFX_CONE);
      }
      return;
    case AL_CONE_OUTER_GAINHF:
      if (!dxca::openal::validateSourceFloat(2u, value)) {
        setAlError(AL_INVALID_VALUE);
      } else if (s.coneOuterGainHf != value) {
        s.coneOuterGainHf = value;
        pushSourceEfxLocked(source, s, DXCA_VEFX_CONE);
      }
      return;
    case AL_AIR_ABSORPTION_FACTOR:
      if (!dxca::openal::validateSourceFloat(4u, value)) {
        setAlError(AL_INVALID_VALUE);
      } else if (s.airAbsorptionFactor != value) {
        s.airAbsorptionFactor = value;
        pushSourceEfxLocked(source, s, DXCA_VEFX_AIR_ROOM);
      }
      return;
    case AL_ROOM_ROLLOFF_FACTOR:
      if (!dxca::openal::validateSourceFloat(4u, value)) {
        setAlError(AL_INVALID_VALUE);
      } else if (s.roomRolloffFactor != value) {
        s.roomRolloffFactor = value;
        pushSourceEfxLocked(source, s, DXCA_VEFX_AIR_ROOM);
      }
      return;
    case AL_SEC_OFFSET:
    case AL_SAMPLE_OFFSET:
    case AL_BYTE_OFFSET: {
      if (!dxca::openal::validateSourceFloat(0u, value) || value > 1.0e15f) {
        setAlError(AL_INVALID_VALUE);
        return;
      }
      const ALuint bid = currentSourceBufferIdLocked(s);
      const bool hasBuf =
          dxca::openal::validateObjectId(bid, kOpenAlBufferBase, DXCA_OPENAL_BUFFER_COUNT) &&
          gBuffers[bid].allocated;
      uint64_t totalFrames = 0u;
      uint64_t targetFrame = 0u;
      if (hasBuf) {
        const BufferMeta& b = gBuffers[bid];
        if (s.queueMode) {
          for (uint32_t i = 0u; i < s.fifoCount; ++i) {
            const ALuint qid = s.fifo[(s.fifoHead + i) % kMaxSourceFifo];
            if (dxca::openal::validateObjectId(qid, kOpenAlBufferBase, DXCA_OPENAL_BUFFER_COUNT) &&
                gBuffers[qid].allocated) {
              totalFrames += gBuffers[qid].frameCount;
            }
          }
        } else {
          totalFrames = b.frameCount;
        }
        const double rawVal = static_cast<double>(value);
        if (param == AL_SEC_OFFSET) {
          const double scaled = rawVal * static_cast<double>(b.sampleRate);
          if (!std::isfinite(scaled) || scaled > 1.0e15) {
            setAlError(AL_INVALID_VALUE);
            return;
          }
          targetFrame = static_cast<uint64_t>(scaled);
        } else if (param == AL_BYTE_OFFSET && b.bytesPerFrame > 0u) {
          targetFrame = static_cast<uint64_t>(rawVal) / b.bytesPerFrame;
        } else {
          targetFrame = static_cast<uint64_t>(rawVal);
        }
      }
      const uint32_t sv = dxca::openal::validateSeekTarget(hasBuf, targetFrame, totalFrames);
      if (sv == 1u) {
        return;
      }
      if (sv == 2u) {
        setAlError(AL_INVALID_VALUE);
        return;
      }
      uint32_t newQueueIdx = s.loopbackQueueIdx;
      uint64_t remFrame = targetFrame;
      if (s.queueMode) {
        newQueueIdx = 0u;
        while (newQueueIdx < s.fifoCount) {
          const ALuint qid = s.fifo[(s.fifoHead + newQueueIdx) % kMaxSourceFifo];
          const uint64_t fc =
              (dxca::openal::validateObjectId(qid, kOpenAlBufferBase, DXCA_OPENAL_BUFFER_COUNT) &&
               gBuffers[qid].allocated)
                  ? gBuffers[qid].frameCount
                  : 0u;
          if (remFrame < fc || newQueueIdx + 1u >= s.fifoCount) break;
          remFrame -= fc;
          ++newQueueIdx;
        }
      }
      const auto lbSeek = dxca::openal::stepLoopback(
          s.fifoCount, newQueueIdx, static_cast<uint64_t>(std::max(0.0, s.loopbackFramePos)),
          s.loopbackSeekPending, 1u, remFrame);
      s.loopbackQueueIdx = static_cast<uint32_t>(lbSeek.queueIdx);
      s.loopbackFramePos = static_cast<double>(lbSeek.framePos);
      s.loopbackSeekPending = lbSeek.seekPending;
      if (!isCurrentContextLoopback()) {
        s.pendingUnixSeek = true;
        s.pendingUnixSeekFrame = targetFrame;
        if (s.unixVoiceId != 0u) {
          DxcaCmdVoiceSeekPayload seek{targetFrame, 0u, 0u};
          uint32_t seq = 0u;
          winedxca_submit_packet(DXCA_CMD_VOICE_SEEK, s.unixVoiceId, &seek, sizeof(seek), 1, &seq);
          s.lastLifecycleSeq = seq;
        }
      }
      return;
    }
    default:
      setAlError(AL_INVALID_ENUM);
      return;
  }
  if (mask == 0u) {
    winedxca_inc_coalesced();
  } else {
    pushSourceParams(source, s, mask);
  }
}

void __cdecl alSource3f(ALuint source, ALenum param, ALfloat v1, ALfloat v2, ALfloat v3) {
  OalScopedLock oalLock;
  if (!dxca::openal::validateObjectId(source, kOpenAlSourceBase, kOpenAlSourceCount) ||
      !gSources[source].allocated) {
    setAlError(AL_INVALID_NAME);
    return;
  }
  if (param != AL_POSITION && param != AL_VELOCITY && param != AL_DIRECTION) {
    setAlError(AL_INVALID_ENUM);
    return;
  }
  if (!std::isfinite(v1) || !std::isfinite(v2) || !std::isfinite(v3)) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  SourceMeta& s = gSources[source];
  if (param == AL_POSITION) {
    if (s.pos[0] == v1 && s.pos[1] == v2 && s.pos[2] == v3) {
      winedxca_inc_coalesced();
    } else {
      s.pos[0] = v1;
      s.pos[1] = v2;
      s.pos[2] = v3;
      pushSourceParams(source, s, DXCA_VPARAM_POSITION);
    }
  } else if (param == AL_VELOCITY) {
    if (s.vel[0] == v1 && s.vel[1] == v2 && s.vel[2] == v3) {
      winedxca_inc_coalesced();
    } else {
      s.vel[0] = v1;
      s.vel[1] = v2;
      s.vel[2] = v3;
      pushSourceParams(source, s, DXCA_VPARAM_VELOCITY);
    }
  } else {
    if (s.direction[0] == v1 && s.direction[1] == v2 && s.direction[2] == v3) {
      winedxca_inc_coalesced();
    } else {
      s.direction[0] = v1;
      s.direction[1] = v2;
      s.direction[2] = v3;
      pushSourceEfxLocked(source, s, DXCA_VEFX_DIRECTION);
    }
  }
}

void __cdecl alSourcefv(ALuint source, ALenum param, const ALfloat* values) {
  if (!values) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  if (param == AL_POSITION || param == AL_VELOCITY || param == AL_DIRECTION) {
    alSource3f(source, param, values[0], values[1], values[2]);
    return;
  }
  alSourcef(source, param, values[0]);
}

void __cdecl alSourcei(ALuint source, ALenum param, ALint value) {
  OalScopedLock oalLock;
  if (!dxca::openal::validateObjectId(source, kOpenAlSourceBase, kOpenAlSourceCount) ||
      !gSources[source].allocated) {
    setAlError(AL_INVALID_NAME);
    return;
  }
  SourceMeta& s = gSources[source];
  switch (param) {
    case AL_BUFFER: {
      const ALuint bid = static_cast<ALuint>(value);
      const bool bidInRange =
          dxca::openal::validateObjectId(bid, kOpenAlBufferBase, DXCA_OPENAL_BUFFER_COUNT);
      const ALenum curState = querySourceStateLocked(source, s);
      const uint32_t bv = dxca::openal::validateSourceBufferBindStream(
          static_cast<uint32_t>(curState), bid, kOpenAlBufferBase, DXCA_OPENAL_BUFFER_COUNT,
          bidInRange ? gBuffers[bid].allocated : false, s.queueMode, s.fifoCount);
      if (bv == 1u) {
        setAlError(AL_INVALID_NAME);
        return;
      }
      if (bv == 2u) {
        setAlError(AL_INVALID_OPERATION);
        return;
      }
      detachSourceAllBuffersLocked(s);
      s.queueMode = false;
      s.staticBufferId = bid;
      if (bid != 0u) {
        attachBufferRefLocked(bid);
      }
      if (!isCurrentContextLoopback() && s.unixVoiceId != 0u) {
        DxcaCmdVoiceBufferPayload p{bid, 0u, 0u, 0u, 0u, 0u};
        uint32_t seq = 0u;
        winedxca_submit_packet(DXCA_CMD_VOICE_SET_BUFFER, s.unixVoiceId, &p, sizeof(p), 1, &seq);
        s.lastLifecycleSeq = seq;
        // Re-evaluate multichannel spatialization bypass immediately on buffer attach.
        pushSourceParams(source, s,
                         DXCA_VPARAM_ROLLOFF | DXCA_VPARAM_POSITION | DXCA_VPARAM_VELOCITY |
                             DXCA_VPARAM_SOURCE_REL);
      }
      s.expectedState = static_cast<ALenum>(
          dxca::openal::stepSourceState(static_cast<uint32_t>(curState), 4u, bid != 0u));
      break;
    }
    case AL_LOOPING: {
      if (!dxca::openal::validateBoolInt(value)) {
        setAlError(AL_INVALID_VALUE);
        return;
      }
      const uint32_t flag = static_cast<uint32_t>(value);
      if (s.looping == flag) {
        winedxca_inc_coalesced();
      } else {
        s.looping = flag;
        pushSourceParams(source, s, DXCA_VPARAM_LOOPING);
      }
      break;
    }
    case AL_SOURCE_RELATIVE: {
      if (!dxca::openal::validateBoolInt(value)) {
        setAlError(AL_INVALID_VALUE);
        return;
      }
      const uint32_t flag = static_cast<uint32_t>(value);
      if (s.sourceRelative == flag) {
        winedxca_inc_coalesced();
      } else {
        s.sourceRelative = flag;
        pushSourceParams(source, s, DXCA_VPARAM_SOURCE_REL);
      }
      break;
    }
    case AL_SEC_OFFSET:
    case AL_SAMPLE_OFFSET:
    case AL_BYTE_OFFSET: {
      if (value < 0) {
        setAlError(AL_INVALID_VALUE);
        return;
      }
      const ALuint bid = currentSourceBufferIdLocked(s);
      const bool hasBuf =
          dxca::openal::validateObjectId(bid, kOpenAlBufferBase, DXCA_OPENAL_BUFFER_COUNT) &&
          gBuffers[bid].allocated;
      uint64_t totalFrames = 0u;
      uint64_t targetFrame = 0u;
      if (hasBuf) {
        const BufferMeta& b = gBuffers[bid];
        if (s.queueMode) {
          for (uint32_t i = 0u; i < s.fifoCount; ++i) {
            const ALuint qid = s.fifo[(s.fifoHead + i) % kMaxSourceFifo];
            if (dxca::openal::validateObjectId(qid, kOpenAlBufferBase, DXCA_OPENAL_BUFFER_COUNT) &&
                gBuffers[qid].allocated) {
              totalFrames += gBuffers[qid].frameCount;
            }
          }
        } else {
          totalFrames = b.frameCount;
        }
        const uint64_t uval = static_cast<uint64_t>(value);
        if (param == AL_SEC_OFFSET) {
          targetFrame = uval * static_cast<uint64_t>(b.sampleRate);
        } else if (param == AL_BYTE_OFFSET && b.bytesPerFrame > 0u) {
          targetFrame = uval / b.bytesPerFrame;
        } else {
          targetFrame = uval;
        }
      }
      const uint32_t sv = dxca::openal::validateSeekTarget(hasBuf, targetFrame, totalFrames);
      if (sv == 1u) {
        return;
      }
      if (sv == 2u) {
        setAlError(AL_INVALID_VALUE);
        return;
      }
      uint32_t newQueueIdx = s.loopbackQueueIdx;
      uint64_t remFrame = targetFrame;
      if (s.queueMode) {
        newQueueIdx = 0u;
        while (newQueueIdx < s.fifoCount) {
          const ALuint qid = s.fifo[(s.fifoHead + newQueueIdx) % kMaxSourceFifo];
          const uint64_t fc =
              (dxca::openal::validateObjectId(qid, kOpenAlBufferBase, DXCA_OPENAL_BUFFER_COUNT) &&
               gBuffers[qid].allocated)
                  ? gBuffers[qid].frameCount
                  : 0u;
          if (remFrame < fc || newQueueIdx + 1u >= s.fifoCount) break;
          remFrame -= fc;
          ++newQueueIdx;
        }
      }
      const auto lbSeek = dxca::openal::stepLoopback(
          s.fifoCount, newQueueIdx, static_cast<uint64_t>(std::max(0.0, s.loopbackFramePos)),
          s.loopbackSeekPending, 1u, remFrame);
      s.loopbackQueueIdx = static_cast<uint32_t>(lbSeek.queueIdx);
      s.loopbackFramePos = static_cast<double>(lbSeek.framePos);
      s.loopbackSeekPending = lbSeek.seekPending;
      if (!isCurrentContextLoopback()) {
        s.pendingUnixSeek = true;
        s.pendingUnixSeekFrame = targetFrame;
        if (s.unixVoiceId != 0u) {
          DxcaCmdVoiceSeekPayload seek{targetFrame, 0u, 0u};
          uint32_t seq = 0u;
          winedxca_submit_packet(DXCA_CMD_VOICE_SEEK, s.unixVoiceId, &seek, sizeof(seek), 1, &seq);
          s.lastLifecycleSeq = seq;
        }
      }
      return;
    }
    case AL_CONE_INNER_ANGLE:
    case AL_CONE_OUTER_ANGLE:
    case AL_REFERENCE_DISTANCE:
    case AL_MAX_DISTANCE:
    case AL_ROLLOFF_FACTOR:
      oalLock.unlock();
      alSourcef(source, param, static_cast<ALfloat>(value));
      return;
    case AL_DIRECT_FILTER: {
      const ALuint fid = static_cast<ALuint>(value);
      if (fid != 0u &&
          (!dxca::openal::validateObjectId(fid, kOpenAlFilterBase, DXCA_OPENAL_FILTER_COUNT) ||
           !gFilters[fid].allocated)) {
        setAlError(AL_INVALID_VALUE);
        return;
      }
      // Always re-snapshot filter parameters on attach (Creative EFX Guide: filter mutations take
      // effect only when re-attached to a source).
      s.directFilterId = fid;
      pushSourceEfxLocked(source, s, DXCA_VEFX_DIRECT_FILTER);
      break;
    }
    case AL_DIRECT_FILTER_GAINHF_AUTO:
      if (!dxca::openal::validateBoolInt(value)) {
        setAlError(AL_INVALID_VALUE);
        return;
      }
      s.directFilterGainHfAuto = value;
      break;
    case AL_AUXILIARY_SEND_FILTER_GAIN_AUTO:
      if (!dxca::openal::validateBoolInt(value)) {
        setAlError(AL_INVALID_VALUE);
        return;
      }
      s.auxSendFilterGainAuto = value;
      break;
    case AL_AUXILIARY_SEND_FILTER_GAINHF_AUTO:
      if (!dxca::openal::validateBoolInt(value)) {
        setAlError(AL_INVALID_VALUE);
        return;
      }
      s.auxSendFilterGainHfAuto = value;
      break;
    case AL_DIRECT_CHANNELS_SOFT:
      if (!dxca::openal::validateBoolInt(value)) {
        setAlError(AL_INVALID_VALUE);
        return;
      }
      s.directChannelsSoft = value;
      break;
    case AL_SOURCE_SPATIALIZE_SOFT:
      if (!dxca::openal::validateSourceScalarMilli(6u, value)) {
        setAlError(AL_INVALID_VALUE);
        return;
      }
      s.spatializeSoft = value;
      break;
    case AL_SOURCE_RESAMPLER_SOFT:
      if (!dxca::openal::validateSourceScalarMilli(5u, value)) {
        setAlError(AL_INVALID_VALUE);
        return;
      }
      s.resamplerSoft = value;
      break;
    default:
      setAlError(AL_INVALID_ENUM);
      break;
  }
}

void __cdecl alSource3i(ALuint source, ALenum param, ALint v1, ALint v2, ALint v3) {
  if (param == AL_POSITION || param == AL_VELOCITY || param == AL_DIRECTION) {
    alSource3f(source, param, static_cast<ALfloat>(v1), static_cast<ALfloat>(v2),
               static_cast<ALfloat>(v3));
    return;
  }
  OalScopedLock oalLock;
  if (!dxca::openal::validateObjectId(source, kOpenAlSourceBase, kOpenAlSourceCount) ||
      !gSources[source].allocated) {
    setAlError(AL_INVALID_NAME);
    return;
  }
  if (param != AL_AUXILIARY_SEND_FILTER) {
    setAlError(AL_INVALID_ENUM);
    return;
  }
  const ALuint slotId = static_cast<ALuint>(v1);
  const ALint sendIdx = v2;
  const ALuint filterId = static_cast<ALuint>(v3);
  if (sendIdx < 0 || sendIdx >= static_cast<ALint>(kMaxAuxSends)) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  if (slotId != 0u &&
      (!dxca::openal::validateObjectId(slotId, kOpenAlAuxSlotBase, DXCA_OPENAL_AUX_SLOT_COUNT) ||
       !gAuxSlots[slotId].allocated)) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  if (filterId != 0u &&
      (!dxca::openal::validateObjectId(filterId, kOpenAlFilterBase, DXCA_OPENAL_FILTER_COUNT) ||
       !gFilters[filterId].allocated)) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  SourceMeta& s = gSources[source];
  s.auxSlotId[static_cast<uint32_t>(sendIdx)] = slotId;
  s.auxFilterId[static_cast<uint32_t>(sendIdx)] = filterId;
  pushSourceEfxLocked(source, s, DXCA_VEFX_AUX_SEND);
}

void __cdecl alSourceiv(ALuint source, ALenum param, const ALint* values) {
  if (!values) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  if (param == AL_AUXILIARY_SEND_FILTER || param == AL_POSITION || param == AL_VELOCITY ||
      param == AL_DIRECTION) {
    alSource3i(source, param, values[0], values[1], values[2]);
    return;
  }
  alSourcei(source, param, values[0]);
}

void __cdecl alGetSourcei(ALuint source, ALenum param, ALint* value) {
  if (!value) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  OalScopedLock oalLock;
  if (!dxca::openal::validateObjectId(source, kOpenAlSourceBase, kOpenAlSourceCount) ||
      !gSources[source].allocated) {
    setAlError(AL_INVALID_NAME);
    return;
  }
  const SourceMeta& s = gSources[source];
  switch (param) {
    case AL_SOURCE_STATE:
      *value = querySourceStateLocked(source, s);
      break;
    case AL_BUFFERS_QUEUED:
      *value = static_cast<ALint>(s.fifoCount);
      break;
    case AL_BUFFERS_PROCESSED:
      *value = static_cast<ALint>(computeProcessedCountLocked(source, s));
      break;
    case AL_BUFFER:
      *value = static_cast<ALint>(currentSourceBufferIdLocked(s));
      break;
    case AL_LOOPING:
      *value = static_cast<ALint>(s.looping);
      break;
    case AL_SOURCE_RELATIVE:
      *value = static_cast<ALint>(s.sourceRelative);
      break;
    case AL_SOURCE_TYPE:
      *value = s.queueMode ? AL_STREAMING : (s.staticBufferId != 0u ? AL_STATIC : AL_UNDETERMINED);
      break;
    case AL_DIRECT_FILTER:
      *value = static_cast<ALint>(s.directFilterId);
      break;
    case AL_DIRECT_FILTER_GAINHF_AUTO:
      *value = s.directFilterGainHfAuto;
      break;
    case AL_AUXILIARY_SEND_FILTER_GAIN_AUTO:
      *value = s.auxSendFilterGainAuto;
      break;
    case AL_AUXILIARY_SEND_FILTER_GAINHF_AUTO:
      *value = s.auxSendFilterGainHfAuto;
      break;
    case AL_CONE_INNER_ANGLE:
      *value = static_cast<ALint>(s.coneInnerAngle);
      break;
    case AL_CONE_OUTER_ANGLE:
      *value = static_cast<ALint>(s.coneOuterAngle);
      break;
    case AL_REFERENCE_DISTANCE:
      *value = static_cast<ALint>(s.refDist);
      break;
    case AL_MAX_DISTANCE:
      *value = static_cast<ALint>(s.maxDist);
      break;
    case AL_ROLLOFF_FACTOR:
      *value = static_cast<ALint>(s.rolloff);
      break;
    case AL_DIRECT_CHANNELS_SOFT:
      *value = s.directChannelsSoft;
      break;
    case AL_SOURCE_SPATIALIZE_SOFT:
      *value = s.spatializeSoft;
      break;
    case AL_SOURCE_RESAMPLER_SOFT:
      *value = s.resamplerSoft;
      break;
    case AL_BYTE_OFFSET:
    case AL_SAMPLE_OFFSET:
    case AL_SEC_OFFSET: {
      const uint64_t bytes = querySourcePlayBytesLocked(source, s);
      if (param == AL_BYTE_OFFSET) {
        *value = static_cast<ALint>(bytes);
      } else {
        const ALuint bid = currentSourceBufferIdLocked(s);
        uint32_t bpf = 2u;
        uint32_t sr = 48000u;
        if (dxca::openal::validateObjectId(bid, kOpenAlBufferBase, DXCA_OPENAL_BUFFER_COUNT) &&
            gBuffers[bid].allocated) {
          if (gBuffers[bid].bytesPerFrame > 0u) {
            bpf = gBuffers[bid].bytesPerFrame;
          }
          if (gBuffers[bid].sampleRate > 0u) {
            sr = gBuffers[bid].sampleRate;
          }
        }
        const uint64_t frames = bpf > 0u ? (bytes / bpf) : 0u;
        *value = (param == AL_SAMPLE_OFFSET) ? static_cast<ALint>(frames)
                                             : static_cast<ALint>(frames / sr);
      }
      break;
    }
    case AL_BYTE_LENGTH_SOFT:
    case AL_SAMPLE_LENGTH_SOFT:
    case AL_SEC_LENGTH_SOFT: {
      uint64_t totalBytes = 0u;
      uint64_t totalFrames = 0u;
      double totalSec = 0.0;
      if (s.queueMode) {
        for (uint32_t i = 0u; i < s.fifoCount; ++i) {
          const ALuint bid = s.fifo[(s.fifoHead + i) % s.fifo.size()];
          if (dxca::openal::validateObjectId(bid, kOpenAlBufferBase, DXCA_OPENAL_BUFFER_COUNT) &&
              gBuffers[bid].allocated) {
            totalBytes += gBuffers[bid].byteSize;
            totalFrames += gBuffers[bid].frameCount;
            if (gBuffers[bid].sampleRate > 0u) {
              totalSec += static_cast<double>(gBuffers[bid].frameCount) / gBuffers[bid].sampleRate;
            }
          }
        }
      } else if (dxca::openal::validateObjectId(s.staticBufferId, kOpenAlBufferBase,
                                                DXCA_OPENAL_BUFFER_COUNT) &&
                 gBuffers[s.staticBufferId].allocated) {
        const BufferMeta& b = gBuffers[s.staticBufferId];
        totalBytes = b.byteSize;
        totalFrames = b.frameCount;
        if (b.sampleRate > 0u) totalSec = static_cast<double>(b.frameCount) / b.sampleRate;
      }
      if (param == AL_BYTE_LENGTH_SOFT) {
        *value = static_cast<ALint>(totalBytes);
      } else if (param == AL_SAMPLE_LENGTH_SOFT) {
        *value = static_cast<ALint>(totalFrames);
      } else {
        *value = static_cast<ALint>(totalSec);
      }
      break;
    }
    default:
      setAlError(AL_INVALID_ENUM);
      break;
  }
}

void __cdecl alGetSource3i(ALuint source, ALenum param, ALint* v1, ALint* v2, ALint* v3) {
  if (!v1 || !v2 || !v3) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  OalScopedLock oalLock;
  if (!dxca::openal::validateObjectId(source, kOpenAlSourceBase, kOpenAlSourceCount) ||
      !gSources[source].allocated) {
    setAlError(AL_INVALID_NAME);
    return;
  }
  const SourceMeta& s = gSources[source];
  if (param == AL_POSITION) {
    *v1 = static_cast<ALint>(s.pos[0]);
    *v2 = static_cast<ALint>(s.pos[1]);
    *v3 = static_cast<ALint>(s.pos[2]);
  } else if (param == AL_VELOCITY) {
    *v1 = static_cast<ALint>(s.vel[0]);
    *v2 = static_cast<ALint>(s.vel[1]);
    *v3 = static_cast<ALint>(s.vel[2]);
  } else if (param == AL_DIRECTION) {
    *v1 = static_cast<ALint>(s.direction[0]);
    *v2 = static_cast<ALint>(s.direction[1]);
    *v3 = static_cast<ALint>(s.direction[2]);
  } else {
    setAlError(AL_INVALID_ENUM);
  }
}

void __cdecl alGetSourceiv(ALuint source, ALenum param, ALint* values) {
  if (!values) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  if (param == AL_POSITION || param == AL_VELOCITY || param == AL_DIRECTION) {
    alGetSource3i(source, param, &values[0], &values[1], &values[2]);
    return;
  }
  alGetSourcei(source, param, values);
}

void __cdecl alGetSourcef(ALuint source, ALenum param, ALfloat* value) {
  if (!value) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  OalScopedLock oalLock;
  if (!dxca::openal::validateObjectId(source, kOpenAlSourceBase, kOpenAlSourceCount) ||
      !gSources[source].allocated) {
    setAlError(AL_INVALID_NAME);
    return;
  }
  const SourceMeta& s = gSources[source];
  switch (param) {
    case AL_GAIN:
      *value = s.gain;
      break;
    case AL_PITCH:
      *value = s.pitch;
      break;
    case AL_MIN_GAIN:
      *value = s.minGain;
      break;
    case AL_MAX_GAIN:
      *value = s.maxGain;
      break;
    case AL_REFERENCE_DISTANCE:
      *value = s.refDist;
      break;
    case AL_MAX_DISTANCE:
      *value = s.maxDist;
      break;
    case AL_ROLLOFF_FACTOR:
      *value = s.rolloff;
      break;
    case AL_CONE_INNER_ANGLE:
      *value = s.coneInnerAngle;
      break;
    case AL_CONE_OUTER_ANGLE:
      *value = s.coneOuterAngle;
      break;
    case AL_CONE_OUTER_GAIN:
      *value = s.coneOuterGain;
      break;
    case AL_CONE_OUTER_GAINHF:
      *value = s.coneOuterGainHf;
      break;
    case AL_AIR_ABSORPTION_FACTOR:
      *value = s.airAbsorptionFactor;
      break;
    case AL_ROOM_ROLLOFF_FACTOR:
      *value = s.roomRolloffFactor;
      break;
    case AL_SEC_OFFSET:
    case AL_SAMPLE_OFFSET:
    case AL_BYTE_OFFSET: {
      const uint64_t bytes = querySourcePlayBytesLocked(source, s);
      if (param == AL_BYTE_OFFSET) {
        *value = static_cast<ALfloat>(bytes);
      } else {
        const ALuint bid = currentSourceBufferIdLocked(s);
        uint32_t bpf = 2u;
        uint32_t sr = 48000u;
        if (dxca::openal::validateObjectId(bid, kOpenAlBufferBase, DXCA_OPENAL_BUFFER_COUNT) &&
            gBuffers[bid].allocated) {
          if (gBuffers[bid].bytesPerFrame > 0u) bpf = gBuffers[bid].bytesPerFrame;
          if (gBuffers[bid].sampleRate > 0u) sr = gBuffers[bid].sampleRate;
        }
        const double frames = bpf > 0u ? static_cast<double>(bytes) / bpf : 0.0;
        *value = (param == AL_SAMPLE_OFFSET) ? static_cast<ALfloat>(frames)
                                             : static_cast<ALfloat>(frames / sr);
      }
      break;
    }
    case AL_BYTE_LENGTH_SOFT:
    case AL_SAMPLE_LENGTH_SOFT:
    case AL_SEC_LENGTH_SOFT: {
      uint64_t totalBytes = 0u;
      uint64_t totalFrames = 0u;
      double totalSec = 0.0;
      if (s.queueMode) {
        for (uint32_t i = 0u; i < s.fifoCount; ++i) {
          const ALuint bid = s.fifo[(s.fifoHead + i) % s.fifo.size()];
          if (dxca::openal::validateObjectId(bid, kOpenAlBufferBase, DXCA_OPENAL_BUFFER_COUNT) &&
              gBuffers[bid].allocated) {
            totalBytes += gBuffers[bid].byteSize;
            totalFrames += gBuffers[bid].frameCount;
            if (gBuffers[bid].sampleRate > 0u) {
              totalSec += static_cast<double>(gBuffers[bid].frameCount) / gBuffers[bid].sampleRate;
            }
          }
        }
      } else if (dxca::openal::validateObjectId(s.staticBufferId, kOpenAlBufferBase,
                                                DXCA_OPENAL_BUFFER_COUNT) &&
                 gBuffers[s.staticBufferId].allocated) {
        const BufferMeta& b = gBuffers[s.staticBufferId];
        totalBytes = b.byteSize;
        totalFrames = b.frameCount;
        if (b.sampleRate > 0u) totalSec = static_cast<double>(b.frameCount) / b.sampleRate;
      }
      if (param == AL_BYTE_LENGTH_SOFT) {
        *value = static_cast<ALfloat>(totalBytes);
      } else if (param == AL_SAMPLE_LENGTH_SOFT) {
        *value = static_cast<ALfloat>(totalFrames);
      } else {
        *value = static_cast<ALfloat>(totalSec);
      }
      break;
    }
    default:
      setAlError(AL_INVALID_ENUM);
      break;
  }
}

void __cdecl alGetSource3f(ALuint source, ALenum param, ALfloat* v1, ALfloat* v2, ALfloat* v3) {
  if (!v1 || !v2 || !v3) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  OalScopedLock oalLock;
  if (!dxca::openal::validateObjectId(source, kOpenAlSourceBase, kOpenAlSourceCount) ||
      !gSources[source].allocated) {
    setAlError(AL_INVALID_NAME);
    return;
  }
  const SourceMeta& s = gSources[source];
  const float* ptr =
      param == AL_POSITION
          ? s.pos
          : (param == AL_VELOCITY ? s.vel : (param == AL_DIRECTION ? s.direction : nullptr));
  if (ptr) {
    *v1 = ptr[0];
    *v2 = ptr[1];
    *v3 = ptr[2];
  } else {
    setAlError(AL_INVALID_ENUM);
  }
}

void __cdecl alGetSourcefv(ALuint source, ALenum param, ALfloat* values) {
  if (!values) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  if (param == AL_POSITION || param == AL_VELOCITY || param == AL_DIRECTION) {
    alGetSource3f(source, param, values, values + 1, values + 2);
  } else {
    alGetSourcef(source, param, values);
  }
}

void __cdecl alGetSourcei64SOFT(ALuint source, ALenum param, ALint64SOFT* value) {
  if (!value) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  OalScopedLock oalLock;
  const ALenum prevErr = activeContext() ? activeContext()->lastError : gAlGlobalError;
  ALint tmp = 0;
  alGetSourcei(source, param, &tmp);
  const ALenum curErr = activeContext() ? activeContext()->lastError : gAlGlobalError;
  if (curErr == prevErr) {
    *value = static_cast<ALint64SOFT>(tmp);
  }
}

void __cdecl alGetSource3i64SOFT(ALuint source, ALenum param, ALint64SOFT* v1, ALint64SOFT* v2,
                                 ALint64SOFT* v3) {
  if (!v1 || !v2 || !v3) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  OalScopedLock oalLock;
  const ALenum prevErr = activeContext() ? activeContext()->lastError : gAlGlobalError;
  ALint t1 = 0, t2 = 0, t3 = 0;
  alGetSource3i(source, param, &t1, &t2, &t3);
  const ALenum curErr = activeContext() ? activeContext()->lastError : gAlGlobalError;
  if (curErr == prevErr) {
    *v1 = t1;
    *v2 = t2;
    *v3 = t3;
  }
}

void __cdecl alGetSourcei64vSOFT(ALuint source, ALenum param, ALint64SOFT* values) {
  if (!values) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  if (param == AL_SAMPLE_OFFSET_LATENCY_SOFT) {
    OalScopedLock oalLock;
    if (!dxca::openal::validateObjectId(source, kOpenAlSourceBase, kOpenAlSourceCount) ||
        !gSources[source].allocated) {
      setAlError(AL_INVALID_NAME);
      return;
    }
    const SourceMeta& s = gSources[source];
    const bool lb = isCurrentContextLoopback();
    double frames = 0.0;
    if (lb) {
      frames = (s.expectedState == AL_PLAYING || s.expectedState == AL_PAUSED)
                   ? std::max(0.0, s.loopbackFramePos)
                   : 0.0;
    } else {
      const uint64_t bytes = querySourcePlayBytesLocked(source, s);
      const ALuint bid = currentSourceBufferIdLocked(s);
      const uint32_t bpf =
          (dxca::openal::validateObjectId(bid, kOpenAlBufferBase, DXCA_OPENAL_BUFFER_COUNT) &&
           gBuffers[bid].allocated && gBuffers[bid].bytesPerFrame > 0u)
              ? gBuffers[bid].bytesPerFrame
              : 2u;
      frames = static_cast<double>(bytes) / static_cast<double>(bpf);
    }
    const double safeFrames = (std::isfinite(frames) && frames > 0.0) ? frames : 0.0;
    const double wholeD = std::floor(safeFrames);
    const double fracD = std::clamp(safeFrames - wholeD, 0.0, 0.999999999);
    const uint64_t wholeU = static_cast<uint64_t>(std::min(wholeD, 2147483647.0));
    const uint64_t fracU = static_cast<uint64_t>(fracD * 4294967296.0);
    values[0] = static_cast<ALint64SOFT>(dxca::openal::packSoftLatencyQ32(wholeU, fracU));
    values[1] = lb ? 0ll : static_cast<ALint64SOFT>(computeOutputLatencyNs());
    return;
  }
  if (param == AL_POSITION || param == AL_VELOCITY || param == AL_DIRECTION) {
    alGetSource3i64SOFT(source, param, values, values + 1, values + 2);
  } else {
    alGetSourcei64SOFT(source, param, values);
  }
}

void __cdecl alGetSourcedSOFT(ALuint source, ALenum param, ALdouble* value) {
  if (!value) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  OalScopedLock oalLock;
  const ALenum prevErr = activeContext() ? activeContext()->lastError : gAlGlobalError;
  ALfloat f = 0.0f;
  alGetSourcef(source, param, &f);
  const ALenum curErr = activeContext() ? activeContext()->lastError : gAlGlobalError;
  if (curErr == prevErr) {
    *value = static_cast<ALdouble>(f);
  }
}

void __cdecl alGetSource3dSOFT(ALuint source, ALenum param, ALdouble* v1, ALdouble* v2,
                               ALdouble* v3) {
  if (!v1 || !v2 || !v3) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  OalScopedLock oalLock;
  const ALenum prevErr = activeContext() ? activeContext()->lastError : gAlGlobalError;
  ALfloat f1 = 0.0f, f2 = 0.0f, f3 = 0.0f;
  alGetSource3f(source, param, &f1, &f2, &f3);
  const ALenum curErr = activeContext() ? activeContext()->lastError : gAlGlobalError;
  if (curErr == prevErr) {
    *v1 = f1;
    *v2 = f2;
    *v3 = f3;
  }
}

void __cdecl alGetSourcedvSOFT(ALuint source, ALenum param, ALdouble* values) {
  if (!values) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  if (param == AL_SEC_OFFSET_LATENCY_SOFT) {
    OalScopedLock oalLock;
    if (!dxca::openal::validateObjectId(source, kOpenAlSourceBase, kOpenAlSourceCount) ||
        !gSources[source].allocated) {
      setAlError(AL_INVALID_NAME);
      return;
    }
    const SourceMeta& s = gSources[source];
    const bool lb = isCurrentContextLoopback();
    const ALuint bid = currentSourceBufferIdLocked(s);
    const bool validBuf =
        dxca::openal::validateObjectId(bid, kOpenAlBufferBase, DXCA_OPENAL_BUFFER_COUNT) &&
        gBuffers[bid].allocated;
    const uint32_t bpf =
        (validBuf && gBuffers[bid].bytesPerFrame > 0u) ? gBuffers[bid].bytesPerFrame : 2u;
    const uint32_t sr =
        (validBuf && gBuffers[bid].sampleRate > 0u) ? gBuffers[bid].sampleRate : 48000u;
    const double frames = lb ? ((s.expectedState == AL_PLAYING || s.expectedState == AL_PAUSED)
                                    ? std::max(0.0, s.loopbackFramePos)
                                    : 0.0)
                             : static_cast<double>(querySourcePlayBytesLocked(source, s)) / bpf;
    values[0] = frames / static_cast<double>(sr);
    values[1] = lb ? 0.0 : static_cast<double>(computeOutputLatencyNs()) / 1.0e9;
    return;
  }
  if (param == AL_POSITION || param == AL_VELOCITY || param == AL_DIRECTION) {
    alGetSource3dSOFT(source, param, values, values + 1, values + 2);
  } else {
    alGetSourcedSOFT(source, param, values);
  }
}

void __cdecl alSourcePlay(ALuint source) {
  OalScopedLock oalLock;
  if (!dxca::openal::validateObjectId(source, kOpenAlSourceBase, kOpenAlSourceCount) ||
      !gSources[source].allocated) {
    setAlError(AL_INVALID_NAME);
    return;
  }
  SourceMeta& s = gSources[source];
  const ALenum curState = querySourceStateLocked(source, s);
  const bool hasAudio = s.queueMode ? (s.fifoCount > 0u) : (s.staticBufferId != 0u);
  if (curState == AL_INITIAL || curState == AL_STOPPED || curState == AL_PLAYING) {
    const auto lbPlay = dxca::openal::stepLoopback(
        s.fifoCount, ((curState == AL_STOPPED || curState == AL_PLAYING) ? 0u : s.loopbackQueueIdx),
        static_cast<uint64_t>(std::max(0.0, s.loopbackFramePos)),
        (curState == AL_PLAYING) ? false : s.loopbackSeekPending, 0u, 0u);
    s.loopbackQueueIdx = static_cast<uint32_t>(lbPlay.queueIdx);
    s.loopbackFramePos = static_cast<double>(lbPlay.framePos);
    s.loopbackSeekPending = lbPlay.seekPending;
  }
  if (!isCurrentContextLoopback()) {
    s.playSerial = ++gOalPlaySerial;
    if (hasAudio && s.unixVoiceId == 0u) {
      hydrateUnixVoiceLocked(source, s);
    }
    const uint32_t vid = s.unixVoiceId;
    if (vid != 0u) {
      // OpenAL 1.1 §4.3.6: alSourcePlay on AL_PLAYING restarts from offset 0; replaying a
      // naturally-finished queue (AL_STOPPED with fifoCount > 0) must re-enqueue its buffers.
      const bool needResubmitQueue =
          s.queueMode && s.fifoCount > 0u &&
          (s.unixQueueCleared || curState == AL_STOPPED || curState == AL_PLAYING);
      if (curState == AL_PLAYING || needResubmitQueue) {
        if (s.queueMode) {
          // Clear any already-queued entries in MixerRt before re-enqueuing the FIFO so an
          // underrun-STOPPED source that just received alSourceQueueBuffers does not play twice.
          winedxca_submit_packet(DXCA_CMD_VOICE_STOP, vid, nullptr, 0u, 1, nullptr);
        } else if (curState == AL_PLAYING) {
          DxcaCmdVoiceSeekPayload seek{0u, 0u, 0u};
          winedxca_submit_packet(DXCA_CMD_VOICE_SEEK, vid, &seek, sizeof(seek), 1, nullptr);
        }
      }
      if (needResubmitQueue) {
        s.unqueuedTotal = s.nextQueueSeq;
        for (uint32_t i = 0u; i < s.fifoCount; ++i) {
          const uint32_t idx = (s.fifoHead + i) % kMaxSourceFifo;
          ++s.nextQueueSeq;
          DxcaCmdVoiceBufferPayload q{s.fifo[idx], s.nextQueueSeq, 0u, 0u, 0u, 0u};
          winedxca_submit_packet(DXCA_CMD_VOICE_QUEUE_BUFFER, vid, &q, sizeof(q), 1, nullptr);
        }
        if (s.pendingUnixSeek && curState != AL_PLAYING) {
          DxcaCmdVoiceSeekPayload seek{s.pendingUnixSeekFrame, 0u, 0u};
          winedxca_submit_packet(DXCA_CMD_VOICE_SEEK, vid, &seek, sizeof(seek), 1, nullptr);
        }
      }
      s.pendingUnixSeek = false;
      uint32_t seq = 0u;
      winedxca_submit_packet(DXCA_CMD_VOICE_PLAY, vid, nullptr, 0u, 1, &seq);
      s.lastLifecycleSeq = seq;
    }
  }
  const auto qs =
      dxca::openal::stepQueueShadow(2u, s.fifoCount, s.nextQueueSeq, s.unqueuedTotal,
                                    s.optimisticStop, s.optimisticStopSeq, s.unixQueueCleared, 0u);
  s.optimisticStop = qs.optimisticStop;
  s.optimisticStopSeq = static_cast<uint32_t>(qs.optimisticStopSeq);
  s.unixQueueCleared = qs.unixQueueCleared;
  s.expectedState = static_cast<ALenum>(
      dxca::openal::stepSourceState(static_cast<uint32_t>(curState), 0u, hasAudio));
}

void __cdecl alSourceStop(ALuint source) {
  OalScopedLock oalLock;
  if (!dxca::openal::validateObjectId(source, kOpenAlSourceBase, kOpenAlSourceCount) ||
      !gSources[source].allocated) {
    setAlError(AL_INVALID_NAME);
    return;
  }
  SourceMeta& s = gSources[source];
  if (!isCurrentContextLoopback() && s.unixVoiceId != 0u) {
    releaseSourceUnixVoiceLocked(source, s);
  }
  const auto lbStop = dxca::openal::stepLoopback(
      s.fifoCount, s.loopbackQueueIdx, static_cast<uint64_t>(std::max(0.0, s.loopbackFramePos)),
      s.loopbackSeekPending, 3u, 0u);
  s.loopbackQueueIdx = static_cast<uint32_t>(lbStop.queueIdx);
  s.loopbackFramePos = static_cast<double>(lbStop.framePos);
  s.loopbackSeekPending = lbStop.seekPending;
  s.expectedState = static_cast<ALenum>(
      dxca::openal::stepSourceState(static_cast<uint32_t>(s.expectedState), 1u, false));
  if (s.queueMode) {
    const auto qs = dxca::openal::stepQueueShadow(1u, s.fifoCount, s.nextQueueSeq, s.unqueuedTotal,
                                                  s.optimisticStop, s.optimisticStopSeq,
                                                  s.unixQueueCleared, 0u);
    s.optimisticStop = qs.optimisticStop;
    s.optimisticStopSeq = static_cast<uint32_t>(qs.optimisticStopSeq);
    s.unixQueueCleared = qs.unixQueueCleared;
  }
}

void __cdecl alSourcePause(ALuint source) {
  OalScopedLock oalLock;
  if (!dxca::openal::validateObjectId(source, kOpenAlSourceBase, kOpenAlSourceCount) ||
      !gSources[source].allocated) {
    setAlError(AL_INVALID_NAME);
    return;
  }
  SourceMeta& s = gSources[source];
  const ALenum curState = querySourceStateLocked(source, s);
  if (!isCurrentContextLoopback() && s.unixVoiceId != 0u) {
    uint32_t seq = 0u;
    winedxca_submit_packet(DXCA_CMD_VOICE_PAUSE, s.unixVoiceId, nullptr, 0u, 1, &seq);
    s.lastLifecycleSeq = seq;
  }
  s.expectedState = static_cast<ALenum>(
      dxca::openal::stepSourceState(static_cast<uint32_t>(curState), 2u, false));
}

void __cdecl alSourceRewind(ALuint source) {
  OalScopedLock oalLock;
  if (!dxca::openal::validateObjectId(source, kOpenAlSourceBase, kOpenAlSourceCount) ||
      !gSources[source].allocated) {
    setAlError(AL_INVALID_NAME);
    return;
  }
  SourceMeta& s = gSources[source];
  const auto lbRew = dxca::openal::stepLoopback(
      s.fifoCount, s.loopbackQueueIdx, static_cast<uint64_t>(std::max(0.0, s.loopbackFramePos)),
      s.loopbackSeekPending, 5u, 0u);
  s.loopbackQueueIdx = static_cast<uint32_t>(lbRew.queueIdx);
  s.loopbackFramePos = static_cast<double>(lbRew.framePos);
  s.loopbackSeekPending = lbRew.seekPending;
  if (!isCurrentContextLoopback()) {
    if (s.queueMode) {
      s.unixQueueCleared = true;
      s.unqueuedTotal = s.nextQueueSeq;
    }
    if (s.unixVoiceId != 0u) {
      releaseSourceUnixVoiceLocked(source, s);
    }
  }
  const auto qs =
      dxca::openal::stepQueueShadow(3u, s.fifoCount, s.nextQueueSeq, s.unqueuedTotal,
                                    s.optimisticStop, s.optimisticStopSeq, s.unixQueueCleared, 0u);
  s.optimisticStop = qs.optimisticStop;
  s.optimisticStopSeq = static_cast<uint32_t>(qs.optimisticStopSeq);
  if (!s.queueMode) {
    s.unixQueueCleared = qs.unixQueueCleared;
  }
  s.expectedState = static_cast<ALenum>(
      dxca::openal::stepSourceState(static_cast<uint32_t>(s.expectedState), 3u, false));
}

void __cdecl alSourcePlayv(ALsizei n, const ALuint* sources) {
  const uint32_t bv = dxca::openal::validateBatchCount(n, sources != nullptr);
  if (bv == 2u) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  if (bv == 1u) return;
  OalScopedLock oalLock;
  for (ALsizei i = 0; i < n; ++i) {
    if (!dxca::openal::validateObjectId(sources[i], kOpenAlSourceBase, kOpenAlSourceCount) ||
        !gSources[sources[i]].allocated) {
      setAlError(AL_INVALID_NAME);
      return;
    }
  }
  OalBatchGuard batch;
  for (ALsizei i = 0; i < n; ++i)
    alSourcePlay(sources[i]);
}
void __cdecl alSourceStopv(ALsizei n, const ALuint* sources) {
  const uint32_t bv = dxca::openal::validateBatchCount(n, sources != nullptr);
  if (bv == 2u) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  if (bv == 1u) return;
  OalScopedLock oalLock;
  for (ALsizei i = 0; i < n; ++i) {
    if (!dxca::openal::validateObjectId(sources[i], kOpenAlSourceBase, kOpenAlSourceCount) ||
        !gSources[sources[i]].allocated) {
      setAlError(AL_INVALID_NAME);
      return;
    }
  }
  OalBatchGuard batch;
  for (ALsizei i = 0; i < n; ++i)
    alSourceStop(sources[i]);
}
void __cdecl alSourcePausev(ALsizei n, const ALuint* sources) {
  const uint32_t bv = dxca::openal::validateBatchCount(n, sources != nullptr);
  if (bv == 2u) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  if (bv == 1u) return;
  OalScopedLock oalLock;
  for (ALsizei i = 0; i < n; ++i) {
    if (!dxca::openal::validateObjectId(sources[i], kOpenAlSourceBase, kOpenAlSourceCount) ||
        !gSources[sources[i]].allocated) {
      setAlError(AL_INVALID_NAME);
      return;
    }
  }
  OalBatchGuard batch;
  for (ALsizei i = 0; i < n; ++i)
    alSourcePause(sources[i]);
}
void __cdecl alSourceRewindv(ALsizei n, const ALuint* sources) {
  const uint32_t bv = dxca::openal::validateBatchCount(n, sources != nullptr);
  if (bv == 2u) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  if (bv == 1u) return;
  OalScopedLock oalLock;
  for (ALsizei i = 0; i < n; ++i) {
    if (!dxca::openal::validateObjectId(sources[i], kOpenAlSourceBase, kOpenAlSourceCount) ||
        !gSources[sources[i]].allocated) {
      setAlError(AL_INVALID_NAME);
      return;
    }
  }
  OalBatchGuard batch;
  for (ALsizei i = 0; i < n; ++i)
    alSourceRewind(sources[i]);
}

void __cdecl alSourceQueueBuffers(ALuint source, ALsizei nb, const ALuint* buffers) {
  const uint32_t bv = dxca::openal::validateBatchCount(nb, buffers != nullptr);
  if (bv == 2u) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  OalScopedLock oalLock;
  if (!dxca::openal::validateObjectId(source, kOpenAlSourceBase, kOpenAlSourceCount) ||
      !gSources[source].allocated) {
    setAlError(AL_INVALID_NAME);
    return;
  }
  if (bv == 1u) {
    return;
  }
  SourceMeta& s = gSources[source];
  const uint32_t qv = dxca::openal::validateQueueBuffers(s.queueMode, s.staticBufferId, s.fifoCount,
                                                         static_cast<uint32_t>(nb), kMaxSourceFifo);
  if (qv == 1u) {
    setAlError(AL_INVALID_OPERATION);
    return;
  }
  if (qv == 2u) {
    setAlError(AL_OUT_OF_MEMORY);
    return;
  }
  for (ALsizei i = 0; i < nb; ++i) {
    const ALuint bid = buffers[i];
    if (!dxca::openal::validateObjectId(bid, kOpenAlBufferBase, DXCA_OPENAL_BUFFER_COUNT) ||
        !gBuffers[bid].allocated) {
      setAlError(AL_INVALID_NAME);
      return;
    }
  }

  s.queueMode = true;
  s.staticBufferId = 0u;
  if (s.fifoCount == 0u) {
    s.unixQueueCleared = false;
    s.optimisticStop = false;
    s.optimisticStopSeq = 0u;
  }
  const bool lb = isCurrentContextLoopback();
  const auto qs = dxca::openal::stepQueueShadow(0u, s.fifoCount, s.nextQueueSeq, s.unqueuedTotal,
                                                s.optimisticStop, s.optimisticStopSeq,
                                                s.unixQueueCleared, static_cast<uint32_t>(nb));
  for (ALsizei i = 0; i < nb; ++i) {
    const uint32_t tail = (s.fifoHead + s.fifoCount) % kMaxSourceFifo;
    s.fifo[tail] = buffers[i];
    ++s.fifoCount;
    attachBufferRefLocked(buffers[i]);
    if (!s.unixQueueCleared && !lb) {
      if (s.unixVoiceId != 0u) {
        const uint32_t qSeq = ++s.nextQueueSeq;
        DxcaCmdVoiceBufferPayload q{buffers[i], qSeq, 0u, 0u, 0u, 0u};
        winedxca_submit_packet(DXCA_CMD_VOICE_QUEUE_BUFFER, s.unixVoiceId, &q, sizeof(q), 1,
                               nullptr);
      } else {
        s.unixQueueCleared = true;
      }
    }
  }
  s.optimisticStop = qs.optimisticStop;
  s.optimisticStopSeq = static_cast<uint32_t>(qs.optimisticStopSeq);
  s.unixQueueCleared = qs.unixQueueCleared || (!lb && s.unixVoiceId == 0u);
}

void __cdecl alSourceUnqueueBuffers(ALuint source, ALsizei nb, ALuint* buffers) {
  const uint32_t bv = dxca::openal::validateBatchCount(nb, buffers != nullptr);
  if (bv == 2u) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  OalScopedLock oalLock;
  if (!dxca::openal::validateObjectId(source, kOpenAlSourceBase, kOpenAlSourceCount) ||
      !gSources[source].allocated) {
    setAlError(AL_INVALID_NAME);
    return;
  }
  if (bv == 1u) {
    return;
  }
  SourceMeta& s = gSources[source];
  const uint32_t processed = computeProcessedCountLocked(source, s);
  if (static_cast<uint32_t>(nb) > processed) {
    setAlError(AL_INVALID_VALUE);
    return;
  }

  const uint32_t prevFifoCount = s.fifoCount;
  for (ALsizei i = 0; i < nb; ++i) {
    const ALuint bid = s.fifo[s.fifoHead];
    buffers[i] = bid;
    detachBufferRefLocked(bid);
    s.fifoHead = (s.fifoHead + 1u) % kMaxSourceFifo;
  }
  const auto lbUnq = dxca::openal::stepLoopback(
      prevFifoCount, s.loopbackQueueIdx, static_cast<uint64_t>(std::max(0.0, s.loopbackFramePos)),
      s.loopbackSeekPending, 4u, static_cast<uint64_t>(nb));
  s.loopbackQueueIdx = static_cast<uint32_t>(lbUnq.queueIdx);
  s.loopbackSeekPending = lbUnq.seekPending;
  const auto qs = dxca::openal::stepQueueShadow(4u, prevFifoCount, s.nextQueueSeq, s.unqueuedTotal,
                                                s.optimisticStop, s.optimisticStopSeq,
                                                s.unixQueueCleared, static_cast<uint32_t>(nb));
  s.fifoCount = static_cast<uint32_t>(qs.fifoCount);
  s.unqueuedTotal = static_cast<uint32_t>(qs.unqueuedTotal);
  s.optimisticStop = qs.optimisticStop;
  s.optimisticStopSeq = static_cast<uint32_t>(qs.optimisticStopSeq);
  s.unixQueueCleared = qs.unixQueueCleared || (!isCurrentContextLoopback() && s.unixVoiceId == 0u);
}

}  // extern "C"
