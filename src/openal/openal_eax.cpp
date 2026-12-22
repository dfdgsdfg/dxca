// SPDX-License-Identifier: LGPL-2.1-or-later
// Layer 3: OpenAL EAX 2.0-5.0 property sets and deferred commit lowering.
#include "openal_state.hpp"
#include "openal_efx.hpp"
#include "openal_source.hpp"

namespace dxca::openal::detail {

namespace {

uint32_t resolveOalPrimaryFxSlotIdx(const GUID& primaryGuid) noexcept {
  for (uint32_t i = 0u; i < 4u; ++i) {
    if (oalGuidEq(primaryGuid, kEax40SlotGuids[i]) || oalGuidEq(primaryGuid, kEax50SlotGuids[i])) {
      return dxca::generated::frontend_math::resolveEax45PrimarySlot(i);
    }
  }
  return dxca::generated::frontend_math::resolveEax45PrimarySlot(4u);
}

uint32_t matchOalEax45SlotGuid(const GUID& g, uint32_t primarySlotIdx = 0u) noexcept {
  for (uint32_t i = 0u; i < 4u; ++i) {
    if (oalGuidEq(g, kEax40SlotGuids[i]) || oalGuidEq(g, kEax50SlotGuids[i])) {
      return i;
    }
  }
  if (oalGuidEq(g, kEaxPrimaryFxSlotGuid)) {
    return dxca::generated::frontend_math::resolveEax45PrimarySlot(primarySlotIdx);
  }
  return UINT32_MAX;
}

uint32_t mapOalEaxEffectGuid(const GUID& g) noexcept {
  uint32_t code = 13u;
  if (oalGuidEq(g, kOalGuidNull))
    code = 0u;
  else if (oalGuidEq(g, kEaxEffectReverb))
    code = 1u;
  else if (oalGuidEq(g, kEaxEffectChorus))
    code = 2u;
  else if (oalGuidEq(g, kEaxEffectDistortion))
    code = 3u;
  else if (oalGuidEq(g, kEaxEffectEcho))
    code = 4u;
  else if (oalGuidEq(g, kEaxEffectFlanger))
    code = 5u;
  else if (oalGuidEq(g, kEaxEffectFreqShifter))
    code = 6u;
  else if (oalGuidEq(g, kEaxEffectVocalMorpher))
    code = 7u;
  else if (oalGuidEq(g, kEaxEffectPitchShifter))
    code = 8u;
  else if (oalGuidEq(g, kEaxEffectRingMod))
    code = 9u;
  else if (oalGuidEq(g, kEaxEffectAutoWah))
    code = 10u;
  else if (oalGuidEq(g, kEaxEffectCompressor))
    code = 11u;
  else if (oalGuidEq(g, kEaxEffectEqualizer))
    code = 12u;
  return dxca::openal::resolveEffectGuidKind(code);
}

}  // namespace

void initOalEax45EffectDefaults(Eax45SlotProps& sl) noexcept {
  sl.fxRawWords.fill(0u);
  auto putF32 = [&sl](size_t idx, float v) noexcept {
    std::memcpy(&sl.fxRawWords[idx], &v, sizeof(float));
  };
  auto putI32 = [&sl](size_t idx, int32_t v) noexcept {
    std::memcpy(&sl.fxRawWords[idx], &v, sizeof(int32_t));
  };
  auto putU32 = [&sl](size_t idx, uint32_t v) noexcept { sl.fxRawWords[idx] = v; };
  switch (mapOalEaxEffectGuid(sl.guidLoadEffect)) {
    case DXCA_EFX_EFFECT_EAXREVERB:
    case DXCA_EFX_EFFECT_REVERB:
      sl.reverb = Eax30ListenerProps{};
      break;
    case DXCA_EFX_EFFECT_ECHO:
      putF32(0u, 0.1f);
      putF32(1u, 0.1f);
      putF32(2u, 0.5f);
      putF32(3u, 0.5f);
      putF32(4u, -1.0f);
      break;
    case DXCA_EFX_EFFECT_CHORUS:
      putU32(0u, 1u);
      putI32(1u, 90);
      putF32(2u, 1.1f);
      putF32(3u, 0.1f);
      putF32(4u, 0.25f);
      putF32(5u, 0.016f);
      break;
    case DXCA_EFX_EFFECT_FLANGER:
      putU32(0u, 1u);
      putI32(1u, 0);
      putF32(2u, 0.27f);
      putF32(3u, 1.0f);
      putF32(4u, -0.5f);
      putF32(5u, 0.002f);
      break;
    case DXCA_EFX_EFFECT_DISTORTION:
      putF32(0u, 0.2f);
      putI32(1u, -2600);
      putF32(2u, 8000.0f);
      putF32(3u, 3600.0f);
      putF32(4u, 3600.0f);
      break;
    case DXCA_EFX_EFFECT_EQUALIZER:
      putI32(0u, 0);
      putF32(1u, 200.0f);
      putI32(2u, 0);
      putF32(3u, 500.0f);
      putF32(4u, 1.0f);
      putI32(5u, 0);
      putF32(6u, 3000.0f);
      putF32(7u, 1.0f);
      putI32(8u, 0);
      putF32(9u, 6000.0f);
      break;
    case DXCA_EFX_EFFECT_COMPRESSOR:
      putU32(0u, 1u);
      break;
    case DXCA_EFX_EFFECT_AUTOWAH:
      putF32(0u, 0.06f);
      putF32(1u, 0.06f);
      putI32(2u, 6000);
      putI32(3u, 2100);
      break;
    case DXCA_EFX_EFFECT_RING_MODULATOR:
      putF32(0u, 440.0f);
      putF32(1u, 800.0f);
      putU32(2u, 0u);
      break;
    case DXCA_EFX_EFFECT_FREQUENCY_SHIFTER:
      putF32(0u, 0.0f);
      putU32(1u, 0u);
      putU32(2u, 0u);
      break;
    case DXCA_EFX_EFFECT_VOCAL_MORPHER:
      putU32(0u, 0u);
      putI32(1u, 0);
      putU32(2u, 10u);
      putI32(3u, 0);
      putU32(4u, 0u);
      putF32(5u, 1.41f);
      break;
    case DXCA_EFX_EFFECT_PITCH_SHIFTER:
      putI32(0u, 12);
      putI32(1u, 0);
      break;
    default:
      break;
  }
}

void commitEax20ListenerLocked() {
  EffectMeta& eff = gEffects[kEax20EffectId];
  eff.allocated = true;
  eff.type = AL_EFFECT_EAXREVERB;
  // Canonical Lean-extracted EAX 2.0 reverb lowering (identical to dsound.dll).
  const auto ir = dxca::efx_ir::lowerEaxReverbIr(
      gEaxCommitted.lRoom, gEaxCommitted.lRoomHF, 0, gEaxCommitted.lReflections,
      gEaxCommitted.lReverb,
      static_cast<int32_t>(
          dxca::efx_ir::quantizeFiniteI64(gEaxCommitted.flAirAbsorptionHF, 1.0, -5)),
      dxca::efx_ir::quantizeFiniteI64(gEaxCommitted.flEnvironmentSize, 1000.0, 7500),
      dxca::efx_ir::quantizeFiniteI64(gEaxCommitted.flEnvironmentDiffusion, 1000.0, 1000),
      dxca::efx_ir::quantizeFiniteI64(gEaxCommitted.flDecayTime, 1000.0, 1490),
      dxca::efx_ir::quantizeFiniteI64(gEaxCommitted.flDecayHFRatio, 1000.0, 830),
      dxca::efx_ir::quantizeFiniteI64(gEaxCommitted.flReflectionsDelay, 1.0e6, 7000),
      dxca::efx_ir::quantizeFiniteI64(gEaxCommitted.flReverbDelay, 1.0e6, 11000),
      dxca::efx_ir::quantizeFiniteI64(gEaxCommitted.flRoomRolloffFactor, 1000.0, 0),
      gEaxCommitted.dwFlags, true, 1000);
  const DxcaCmdEfxEffectPayload packed =
      dxca::efx_ir::packReverbPayload(kEax20EffectId, DXCA_EFX_EFFECT_EAXREVERB, ir);
  eff.density = packed.density;
  eff.diffusion = packed.diffusion;
  eff.gain = packed.gain;
  eff.gainHf = packed.gainHf;
  eff.gainLf = packed.gainLf;
  eff.decayTime = packed.decayTime;
  eff.decayHfRatio = packed.decayHfRatio;
  eff.reflectionsGain = packed.reflectionsGain;
  eff.reflectionsDelay = packed.reflectionsDelay;
  eff.lateReverbGain = packed.lateReverbGain;
  eff.lateReverbDelay = packed.lateReverbDelay;
  eff.airAbsorptionGainHf = packed.airAbsorptionGainHf;
  eff.roomRolloffFactor = packed.roomRolloffFactor;
  eff.decayHfLimit = (packed.decayHfLimit != 0u) ? AL_TRUE : AL_FALSE;
  OalBatchGuard batch;
  pushEffectPacketLocked(kEax20EffectId, eff);

  AuxSlotMeta& slot = gAuxSlots[kEax20SlotId];
  slot.allocated = true;
  slot.effectId = kEax20EffectId;
  slot.gain = 1.0f;
  slot.auxSendAuto = AL_TRUE;
  pushSlotPacketLocked(kEax20SlotId, slot);

  gEaxActive = true;
  for (uint32_t i = kOpenAlVoiceBase; i < kOpenAlVoiceBase + DXCA_OPENAL_VOICE_COUNT; ++i) {
    if (gSources[i].allocated && dxca::openal::shouldForceReattachEaxSlot(
                                     gSources[i].auxSlotId[0], gSources[i].eaxRoomMuted)) {
      gSources[i].auxSlotId[0] = kEax20SlotId;
      pushSourceEfxLocked(i, gSources[i], DXCA_VEFX_AUX_SEND);
    }
  }
}

void applyEaxSourceLocked(ALuint sid, SourceMeta& s) {
  OalBatchGuard batch;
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
  int64_t obsLf = dxca::efx_ir::quantizeFiniteI64(s.eaxCommitted.flObstructionLFRatio, 1000.0, 0);
  int64_t occLf = dxca::efx_ir::quantizeFiniteI64(s.eaxCommitted.flOcclusionLFRatio, 1000.0, 250);
  int64_t exclLf = 1000;
  int64_t occDirR = 1000;
  int64_t occRoomR =
      dxca::efx_ir::quantizeFiniteI64(s.eaxCommitted.flOcclusionRoomRatio, 1000.0, 1500);
  int32_t outVolHf = s.eaxCommitted.lOutsideVolumeHF;
  int64_t airAbs =
      dxca::efx_ir::quantizeFiniteI64(s.eaxCommitted.flAirAbsorptionFactor, 1000.0, 1000);
  int64_t roomRoll = dxca::efx_ir::quantizeFiniteI64(s.eaxCommitted.flRoomRolloffFactor, 1000.0, 0);
  if (ver == 4u) {
    dHf = s.eax45Committed.base.lDirectHF;
    rMb = s.eax45Committed.base.lRoom;
    rHf = s.eax45Committed.base.lRoomHF;
    excl = s.eax45Committed.base.lExclusion;
    obsLf = dxca::efx_ir::quantizeFiniteI64(s.eax45Committed.base.flObstructionLFRatio, 1000.0, 0);
    occLf = dxca::efx_ir::quantizeFiniteI64(s.eax45Committed.base.flOcclusionLFRatio, 1000.0, 250);
    exclLf =
        dxca::efx_ir::quantizeFiniteI64(s.eax45Committed.base.flExclusionLFRatio, 1000.0, 1000);
    occDirR =
        dxca::efx_ir::quantizeFiniteI64(s.eax45Committed.base.flOcclusionDirectRatio, 1000.0, 1000);
    occRoomR =
        dxca::efx_ir::quantizeFiniteI64(s.eax45Committed.base.flOcclusionRoomRatio, 1000.0, 1500);
    outVolHf = s.eax45Committed.base.lOutsideVolumeHF;
    airAbs =
        dxca::efx_ir::quantizeFiniteI64(s.eax45Committed.base.flAirAbsorptionFactor, 1000.0, 1000);
    roomRoll =
        dxca::efx_ir::quantizeFiniteI64(s.eax45Committed.base.flRoomRolloffFactor, 1000.0, 0);
  } else if (ver == 3u) {
    dHf = s.eax30Committed.lDirectHF;
    rMb = s.eax30Committed.lRoom;
    rHf = s.eax30Committed.lRoomHF;
    excl = s.eax30Committed.lExclusion;
    obsLf = dxca::efx_ir::quantizeFiniteI64(s.eax30Committed.flObstructionLFRatio, 1000.0, 0);
    occLf = dxca::efx_ir::quantizeFiniteI64(s.eax30Committed.flOcclusionLFRatio, 1000.0, 250);
    exclLf = dxca::efx_ir::quantizeFiniteI64(s.eax30Committed.flExclusionLFRatio, 1000.0, 1000);
    occDirR =
        dxca::efx_ir::quantizeFiniteI64(s.eax30Committed.flOcclusionDirectRatio, 1000.0, 1000);
    occRoomR = dxca::efx_ir::quantizeFiniteI64(s.eax30Committed.flOcclusionRoomRatio, 1000.0, 1500);
    outVolHf = s.eax30Committed.lOutsideVolumeHF;
    airAbs = dxca::efx_ir::quantizeFiniteI64(s.eax30Committed.flAirAbsorptionFactor, 1000.0, 1000);
    roomRoll = dxca::efx_ir::quantizeFiniteI64(s.eax30Committed.flRoomRolloffFactor, 1000.0, 0);
  }
  const auto eaxLowered = dxca::efx_ir::lowerEaxSourceParams(
      static_cast<int32_t>(eaxSrcMb.directMb), dHf, rMb, rHf,
      static_cast<int32_t>(eaxSrcMb.obstructionMb), static_cast<int32_t>(eaxSrcMb.occlusionMb),
      excl, occDirR, occRoomR, outVolHf, airAbs, roomRoll);
  const auto eaxFlt = dxca::efx_ir::computeEaxSourceFilterParams(
      dHf, rHf, static_cast<int32_t>(eaxSrcMb.obstructionMb), obsLf,
      static_cast<int32_t>(eaxSrcMb.occlusionMb), occLf, excl, exclLf);

  s.roomRolloffFactor = static_cast<float>(eaxLowered.roomRolloffMilli) * 0.001f;
  s.airAbsorptionFactor = static_cast<float>(eaxLowered.airAbsMilli) * 0.001f;
  s.coneOuterGainHf = static_cast<float>(eaxLowered.coneOuterGainHfMilli) * 0.001f;

  // Per-voice non-aliasing inline Direct & Aux LPF filters (never overwrites other voices).
  s.inlineFilterFlags = 0u;
  s.directInlineGain = 1.0f;
  s.directInlineGainHf = 1.0f;
  for (uint32_t i = 0u; i < kMaxAuxSends; ++i) {
    s.auxInlineGain[i] = 1.0f;
    s.auxInlineGainHf[i] = 1.0f;
  }
  if (eaxFlt.directLpGainHfMilli < 1000u) {
    s.inlineFilterFlags |= 1u;
    s.directInlineGain = 1.0f;
    s.directInlineGainHf = static_cast<float>(eaxFlt.directLpGainHfMilli) * 0.001f;
  }

  s.eaxRoomMuted = (eaxLowered.roomSendGainMilli == 0u);
  if (ver == 4u) {
    const uint32_t maxSends =
        dxca::generated::frontend_math::clampEax45MaxSends(gEax45ContextCommitted.ulMaxActiveSends);
    const uint32_t priIdx = resolveOalPrimaryFxSlotIdx(gEax45ContextCommitted.guidPrimaryFXSlotID);
    for (uint32_t i = 0u; i < 4u; ++i) {
      s.auxSlotId[i] = 0u;
      s.auxFilterId[i] = 0u;
    }
    uint32_t seenSlotMask = 0u;
    uint32_t sendIdx = 0u;
    for (uint32_t i = 0u; i < maxSends; ++i) {
      const uint32_t slotIdx = matchOalEax45SlotGuid(s.eax45Committed.activeSlots[i], priIdx);
      if (slotIdx >= 4u || (seenSlotMask & (1u << slotIdx)) != 0u) {
        continue;
      }
      seenSlotMask |= (1u << slotIdx);
      const uint32_t sendGainMilli = dxca::efx_ir::computeEax45SendGainMilli(
          s.eax45Committed.sendGain[slotIdx], s.eax45Committed.sendOcclusion[slotIdx],
          s.eax45Committed.sendExclusion[slotIdx]);
      const uint32_t combinedGainMilli = dxca::openal::computeEaxSendProductMilli(
          sendGainMilli, static_cast<uint32_t>(eaxLowered.roomSendGainMilli));
      const uint32_t sendHfMilli = static_cast<uint32_t>(dxca::efx_ir::mbToGainMilli(
          std::clamp<int64_t>(s.eax45Committed.sendHf[slotIdx], -10000, 0), 1000u));
      const uint32_t combinedHfMilli = dxca::openal::computeEaxSendProductMilli(
          sendHfMilli, static_cast<uint32_t>(eaxFlt.roomLpGainHfMilli));
      const auto plan =
          dxca::efx_ir::planVoiceAuxSendSlot(sendIdx, maxSends, combinedGainMilli, combinedHfMilli);
      if (!plan.emit) {
        continue;
      }
      s.auxSlotId[sendIdx] = kEaxAuxSlotBase + slotIdx;
      if (plan.inlineFlagBit != 0u) {
        s.inlineFilterFlags |= static_cast<uint32_t>(plan.inlineFlagBit);
        s.auxInlineGain[sendIdx] = static_cast<float>(combinedGainMilli) * 0.001f;
        s.auxInlineGainHf[sendIdx] = static_cast<float>(combinedHfMilli) * 0.001f;
      }
      sendIdx = static_cast<uint32_t>(plan.nextSendIdx);
    }
  } else if (gEaxActive) {
    if (s.auxSlotId[0] == 0u && eaxLowered.roomSendGainMilli > 0u) {
      s.auxSlotId[0] = kEax20SlotId;
    }
    if (s.auxSlotId[0] == kEax20SlotId) {
      if (eaxLowered.roomSendGainMilli == 0u) {
        s.auxSlotId[0] = 0u;
        s.auxFilterId[0] = 0u;
      } else if (eaxLowered.roomSendGainMilli < 1000u || eaxFlt.roomLpGainHfMilli < 1000u) {
        s.inlineFilterFlags |= (1u << 1u);
        s.auxInlineGain[0] = static_cast<float>(eaxLowered.roomSendGainMilli) * 0.001f;
        s.auxInlineGainHf[0] = static_cast<float>(eaxFlt.roomLpGainHfMilli) * 0.001f;
      }
    }
  }
  const bool curEaxPan =
      (ver == 4u && s.sourceRelative != 0u && s.eax45Committed.hasCustomSpeakerLevels);
  const bool emitPan = curEaxPan || s.hadEaxPan;
  pushSourceParams(sid, s,
                   DXCA_VPARAM_GAIN | DXCA_VPARAM_MAX_GAIN | DXCA_VPARAM_ROLLOFF |
                       DXCA_VPARAM_VELOCITY | (emitPan ? DXCA_VPARAM_PAN : 0u));
  s.hadEaxPan = curEaxPan;
  pushSourceEfxLocked(sid, s,
                      DXCA_VEFX_DIRECT_FILTER | DXCA_VEFX_CONE | DXCA_VEFX_AIR_ROOM |
                          DXCA_VEFX_AUX_SEND | DXCA_VEFX_INLINE_FILTERS);
}

void commitEax30ListenerLocked() {
  OalBatchGuard batch;
  const auto ir = dxca::efx_ir::lowerEax30ReverbIr(
      gEax30Committed.lRoom, gEax30Committed.lRoomHF, gEax30Committed.lRoomLF,
      gEax30Committed.lReflections, gEax30Committed.lReverb,
      static_cast<int32_t>(
          dxca::efx_ir::quantizeFiniteI64(gEax30Committed.flAirAbsorptionHF, 1.0, -5)),
      dxca::efx_ir::quantizeFiniteI64(gEax30Committed.flEnvironmentSize, 1000.0, 7500),
      dxca::efx_ir::quantizeFiniteI64(gEax30Committed.flEnvironmentDiffusion, 1000.0, 1000),
      dxca::efx_ir::quantizeFiniteI64(gEax30Committed.flDecayTime, 1000.0, 1490),
      dxca::efx_ir::quantizeFiniteI64(gEax30Committed.flDecayHFRatio, 1000.0, 830),
      dxca::efx_ir::quantizeFiniteI64(gEax30Committed.flDecayLFRatio, 1000.0, 1000),
      dxca::efx_ir::quantizeFiniteI64(gEax30Committed.flReflectionsDelay, 1.0e6, 7000),
      dxca::efx_ir::quantizeFiniteI64(gEax30Committed.flReverbDelay, 1.0e6, 11000),
      dxca::efx_ir::quantizeFiniteI64(gEax30Committed.flEchoDepth, 1000.0, 0),
      dxca::efx_ir::quantizeFiniteI64(gEax30Committed.flModulationDepth, 1000.0, 0),
      dxca::efx_ir::quantizeFiniteI64(gEax30Committed.flRoomRolloffFactor, 1000.0, 0),
      gEax30Committed.ulFlags);
  const DxcaCmdEfxEffectPayload packed =
      dxca::efx_ir::packReverbPayload(kEaxEffectBase, DXCA_EFX_EFFECT_EAXREVERB, ir);
  EffectMeta& eff = gEffects[kEaxEffectBase];
  eff.allocated = true;
  eff.type = AL_EFFECT_EAXREVERB;
  eff.density = packed.density;
  eff.diffusion = packed.diffusion;
  eff.gain = packed.gain;
  eff.gainHf = packed.gainHf;
  eff.gainLf = packed.gainLf;
  eff.decayTime = packed.decayTime;
  eff.decayHfRatio = packed.decayHfRatio;
  eff.reflectionsGain = packed.reflectionsGain;
  eff.reflectionsDelay = packed.reflectionsDelay;
  eff.lateReverbGain = packed.lateReverbGain;
  eff.lateReverbDelay = packed.lateReverbDelay;
  eff.airAbsorptionGainHf = packed.airAbsorptionGainHf;
  eff.roomRolloffFactor = packed.roomRolloffFactor;
  eff.decayHfLimit = (packed.decayHfLimit != 0u) ? AL_TRUE : AL_FALSE;
  pushEffectPacketLocked(kEaxEffectBase, eff);

  AuxSlotMeta& slot = gAuxSlots[kEax20SlotId];
  slot.allocated = true;
  slot.effectId = kEaxEffectBase;
  slot.gain = 1.0f;
  slot.auxSendAuto = AL_TRUE;
  pushSlotPacketLocked(kEax20SlotId, slot);

  gEaxActive = true;
  for (uint32_t i = kOpenAlVoiceBase; i < kOpenAlVoiceBase + DXCA_OPENAL_VOICE_COUNT; ++i) {
    if (gSources[i].allocated && dxca::openal::shouldForceReattachEaxSlot(
                                     gSources[i].auxSlotId[0], gSources[i].eaxRoomMuted)) {
      gSources[i].auxSlotId[0] = kEax20SlotId;
      pushSourceEfxLocked(i, gSources[i], DXCA_VEFX_AUX_SEND);
    }
  }
}

void commitEax45SlotLocked(uint32_t slotIdx) {
  if (slotIdx >= 4u) return;
  OalBatchGuard batch;
  const auto& st = gEax45SlotsCommitted[slotIdx];
  const ALuint effId = kEaxEffectBase + slotIdx;
  const ALuint auxSlot = kEaxAuxSlotBase + slotIdx;
  const uint32_t effType = mapOalEaxEffectGuid(st.guidLoadEffect);
  DxcaCmdEfxEffectPayload eff{};
  eff.effectId = effId;
  eff.effectType = effType;
  auto readFxF32 = [&st](size_t idx, float defVal) noexcept -> float {
    float v = defVal;
    if (idx < st.fxRawWords.size()) std::memcpy(&v, &st.fxRawWords[idx], sizeof(float));
    return std::isfinite(v) ? v : defVal;
  };
  auto readFxI32 = [&st](size_t idx) noexcept -> int32_t {
    int32_t v = 0;
    if (idx < st.fxRawWords.size()) std::memcpy(&v, &st.fxRawWords[idx], sizeof(int32_t));
    return v;
  };
  auto readFxU32 = [&st](size_t idx) noexcept -> uint32_t {
    return (idx < st.fxRawWords.size()) ? st.fxRawWords[idx] : 0u;
  };
  if (effType == DXCA_EFX_EFFECT_EAXREVERB || effType == DXCA_EFX_EFFECT_REVERB) {
    const auto ir = dxca::efx_ir::lowerEax30ReverbIr(
        st.reverb.lRoom, st.reverb.lRoomHF, st.reverb.lRoomLF, st.reverb.lReflections,
        st.reverb.lReverb,
        static_cast<int32_t>(dxca::efx_ir::quantizeFiniteI64(st.reverb.flAirAbsorptionHF, 1.0, -5)),
        dxca::efx_ir::quantizeFiniteI64(st.reverb.flEnvironmentSize, 1000.0, 7500),
        dxca::efx_ir::quantizeFiniteI64(st.reverb.flEnvironmentDiffusion, 1000.0, 1000),
        dxca::efx_ir::quantizeFiniteI64(st.reverb.flDecayTime, 1000.0, 1490),
        dxca::efx_ir::quantizeFiniteI64(st.reverb.flDecayHFRatio, 1000.0, 830),
        dxca::efx_ir::quantizeFiniteI64(st.reverb.flDecayLFRatio, 1000.0, 1000),
        dxca::efx_ir::quantizeFiniteI64(st.reverb.flReflectionsDelay, 1.0e6, 7000),
        dxca::efx_ir::quantizeFiniteI64(st.reverb.flReverbDelay, 1.0e6, 11000),
        dxca::efx_ir::quantizeFiniteI64(st.reverb.flEchoDepth, 1000.0, 0),
        dxca::efx_ir::quantizeFiniteI64(st.reverb.flModulationDepth, 1000.0, 0),
        dxca::efx_ir::quantizeFiniteI64(st.reverb.flRoomRolloffFactor, 1000.0, 0),
        st.reverb.ulFlags);
    eff = dxca::efx_ir::packReverbPayload(effId, effType, ir);
  } else if (effType != DXCA_EFX_EFFECT_NULL) {
    switch (effType) {
      case DXCA_EFX_EFFECT_ECHO: {
        const auto ir = dxca::efx_ir::sanitizeEchoIr(
            dxca::efx_ir::quantizeFiniteI64(readFxF32(0u, 0.1f), 1.0e6, 100000),
            dxca::efx_ir::quantizeFiniteI64(readFxF32(1u, 0.1f), 1.0e6, 100000),
            dxca::efx_ir::quantizeFiniteI64(readFxF32(2u, 0.5f), 1000.0, 500),
            dxca::efx_ir::quantizeFiniteI64(readFxF32(3u, 0.5f), 1000.0, 500),
            dxca::efx_ir::quantizeFiniteI64(readFxF32(4u, -1.0f), 1000.0, -1000), 1000);
        eff = dxca::efx_ir::packEchoPayload(effId, ir);
        break;
      }
      case DXCA_EFX_EFFECT_CHORUS: {
        const auto ir = dxca::efx_ir::sanitizeModIr(
            false, readFxU32(0u) ? 1u : 0u, readFxI32(1u),
            dxca::efx_ir::quantizeFiniteI64(readFxF32(2u, 1.1f), 1000.0, 1100),
            dxca::efx_ir::quantizeFiniteI64(readFxF32(3u, 0.1f), 1000.0, 100),
            dxca::efx_ir::quantizeFiniteI64(readFxF32(4u, 0.25f), 1000.0, 250),
            dxca::efx_ir::quantizeFiniteI64(readFxF32(5u, 0.016f), 1.0e6, 16000), 1000);
        eff = dxca::efx_ir::packModPayload(effId, false, ir);
        break;
      }
      case DXCA_EFX_EFFECT_FLANGER: {
        const auto ir = dxca::efx_ir::sanitizeModIr(
            true, readFxU32(0u) ? 1u : 0u, readFxI32(1u),
            dxca::efx_ir::quantizeFiniteI64(readFxF32(2u, 0.27f), 1000.0, 270),
            dxca::efx_ir::quantizeFiniteI64(readFxF32(3u, 1.0f), 1000.0, 1000),
            dxca::efx_ir::quantizeFiniteI64(readFxF32(4u, -0.5f), 1000.0, -500),
            dxca::efx_ir::quantizeFiniteI64(readFxF32(5u, 0.002f), 1.0e6, 2000), 1000);
        eff = dxca::efx_ir::packModPayload(effId, true, ir);
        break;
      }
      case DXCA_EFX_EFFECT_DISTORTION: {
        const int32_t gainMb = readFxI32(1u);
        const int64_t gainMilli =
            static_cast<int64_t>(dxca::efx_ir::mbToGainMilli(std::clamp(gainMb, -6000, 0), 1000u));
        const auto ir = dxca::efx_ir::sanitizeDistortionIr(
            dxca::efx_ir::quantizeFiniteI64(readFxF32(0u, 0.2f), 1000.0, 200), gainMilli,
            dxca::efx_ir::quantizeFiniteI64(readFxF32(2u, 8000.0f), 1.0, 8000),
            dxca::efx_ir::quantizeFiniteI64(readFxF32(3u, 3600.0f), 1.0, 3600),
            dxca::efx_ir::quantizeFiniteI64(readFxF32(4u, 3600.0f), 1.0, 3600));
        eff = dxca::efx_ir::packDistortionPayload(effId, ir);
        break;
      }
      case DXCA_EFX_EFFECT_EQUALIZER: {
        const auto ir = dxca::efx_ir::lowerEaxEqualizerIr(
            readFxI32(0u), dxca::efx_ir::quantizeFiniteI64(readFxF32(1u, 200.0f), 1.0, 200),
            readFxI32(2u), dxca::efx_ir::quantizeFiniteI64(readFxF32(3u, 500.0f), 1.0, 500),
            dxca::efx_ir::quantizeFiniteI64(readFxF32(4u, 1.0f), 1000.0, 1000), readFxI32(5u),
            dxca::efx_ir::quantizeFiniteI64(readFxF32(6u, 3000.0f), 1.0, 3000),
            dxca::efx_ir::quantizeFiniteI64(readFxF32(7u, 1.0f), 1000.0, 1000), readFxI32(8u),
            dxca::efx_ir::quantizeFiniteI64(readFxF32(9u, 6000.0f), 1.0, 6000));
        eff = dxca::efx_ir::packEqualizerPayload(effId, ir);
        break;
      }
      case DXCA_EFX_EFFECT_COMPRESSOR: {
        const auto ir = dxca::efx_ir::sanitizeCompressorIr(readFxU32(0u) ? 1u : 0u, 10000, 200000,
                                                           -1200, 300, 1000);
        eff = dxca::efx_ir::packCompressorPayload(effId, ir);
        break;
      }
      case DXCA_EFX_EFFECT_AUTOWAH: {
        const auto ir = dxca::efx_ir::lowerEaxAutoWahIr(
            dxca::efx_ir::quantizeFiniteI64(readFxF32(0u, 0.06f), 1.0e6, 60000),
            dxca::efx_ir::quantizeFiniteI64(readFxF32(1u, 0.06f), 1.0e6, 60000), readFxI32(2u),
            readFxI32(3u));
        eff = dxca::efx_ir::packAutoWahPayload(effId, ir);
        break;
      }
      case DXCA_EFX_EFFECT_RING_MODULATOR: {
        const auto ir = dxca::efx_ir::lowerEaxRingModIr(
            dxca::efx_ir::quantizeFiniteI64(readFxF32(0u, 440.0f), 1000.0, 440000),
            dxca::efx_ir::quantizeFiniteI64(readFxF32(1u, 800.0f), 1.0, 800), readFxU32(2u));
        eff = dxca::efx_ir::packRingModPayload(effId, ir);
        break;
      }
      case DXCA_EFX_EFFECT_FREQUENCY_SHIFTER: {
        const auto ir = dxca::efx_ir::lowerEaxFreqShifterIr(
            dxca::efx_ir::quantizeFiniteI64(readFxF32(0u, 0.0f), 1000.0, 0), readFxU32(1u),
            readFxU32(2u));
        eff = dxca::efx_ir::packFreqShifterPayload(effId, ir);
        break;
      }
      case DXCA_EFX_EFFECT_VOCAL_MORPHER: {
        const auto ir = dxca::efx_ir::sanitizeVocalMorphIr(
            readFxU32(0u), readFxU32(2u), readFxU32(4u),
            dxca::efx_ir::quantizeFiniteI64(readFxF32(5u, 1.41f), 1000.0, 1410));
        eff = dxca::efx_ir::packVocalMorphPayload(effId, ir);
        break;
      }
      case DXCA_EFX_EFFECT_PITCH_SHIFTER: {
        const auto ir = dxca::efx_ir::sanitizePitchShiftIr(readFxI32(0u), readFxI32(1u));
        eff = dxca::efx_ir::packPitchShiftPayload(effId, ir);
        break;
      }
      default:
        eff.effectType = DXCA_EFX_EFFECT_NULL;
        break;
    }
  }
  winedxca_submit_packet(DXCA_CMD_EFX_EFFECT_SET, 0u, &eff, sizeof(eff), 1, nullptr);

  AuxSlotMeta& slot = gAuxSlots[auxSlot];
  slot.allocated = true;
  slot.effectId = (effType == DXCA_EFX_EFFECT_NULL) ? 0u : effId;
  slot.gain =
      static_cast<float>(dxca::efx_ir::computeEax45SlotGainMilli(st.lVolume, st.lOcclusion)) *
      0.001f;
  slot.auxSendAuto = (st.ulFlags & 1u) ? AL_TRUE : AL_FALSE;
  pushSlotPacketLocked(auxSlot, slot);
  gEaxActive = true;
}

namespace {

template <typename T>
bool readVal(const ALvoid* value, ALuint size, T* out) {
  if (!value || size < sizeof(T)) {
    return false;
  }
  std::memcpy(out, value, sizeof(T));
  return true;
}

template <typename T>
bool writeVal(ALvoid* value, ALuint size, const T& in) {
  if (!value || size < sizeof(T)) {
    return false;
  }
  std::memcpy(value, &in, sizeof(T));
  return true;
}

ALenum writeOalEax30ListenerProp(Eax30ListenerProps& dst, ALuint baseProp, const ALvoid* value,
                                 ALuint size) {
  bool ok = true;
  switch (baseProp) {
    case 1u:
      ok = readVal(value, size, &dst);
      break;
    case 2u:
      ok = readVal(value, size, &dst.ulEnvironment);
      if (ok) {
        const auto p = dxca::efx_ir::lookupEaxEnvPreset(dst.ulEnvironment);
        dst.flEnvironmentSize = static_cast<float>(p.envSizeMilli) * 0.001f;
        dst.flEnvironmentDiffusion = static_cast<float>(p.diffusionMilli) * 0.001f;
        dst.lRoom = static_cast<int32_t>(p.roomMb);
        dst.lRoomHF = static_cast<int32_t>(p.roomHfMb);
        dst.flDecayTime = static_cast<float>(p.decayTimeMs) * 0.001f;
        dst.flDecayHFRatio = static_cast<float>(p.decayHfRatioMilli) * 0.001f;
        dst.lReflections = static_cast<int32_t>(p.reflMb);
        dst.flReflectionsDelay = static_cast<float>(p.reflDelayUs) * 1.0e-6f;
        dst.lReverb = static_cast<int32_t>(p.reverbMb);
        dst.flReverbDelay = static_cast<float>(p.reverbDelayUs) * 1.0e-6f;
        dst.flAirAbsorptionHF = static_cast<float>(p.airAbsMb);
      }
      break;
    case 3u: {
      float newSize = dst.flEnvironmentSize;
      ok = readVal(value, size, &newSize);
      if (ok) {
        const auto scaled = dxca::efx_ir::scaleEaxReverbByEnvSize(
            dxca::efx_ir::quantizeFiniteI64(dst.flEnvironmentSize, 1000.0, 7500),
            dxca::efx_ir::quantizeFiniteI64(newSize, 1000.0, 7500),
            dxca::efx_ir::quantizeFiniteI64(dst.flDecayTime, 1000.0, 1490),
            dxca::efx_ir::quantizeFiniteI64(dst.flReflectionsDelay, 1.0e6, 7000),
            dxca::efx_ir::quantizeFiniteI64(dst.flReverbDelay, 1.0e6, 11000), dst.lReflections,
            dst.lReverb, dst.ulFlags);
        dst.flEnvironmentSize = newSize;
        dst.flDecayTime = static_cast<float>(scaled.decayTimeMs) * 0.001f;
        dst.flReflectionsDelay = static_cast<float>(scaled.reflDelayUs) * 1.0e-6f;
        dst.flReverbDelay = static_cast<float>(scaled.reverbDelayUs) * 1.0e-6f;
        dst.lReflections = static_cast<int32_t>(scaled.reflMb);
        dst.lReverb = static_cast<int32_t>(scaled.reverbMb);
      }
      break;
    }
    case 4u:
      ok = readVal(value, size, &dst.flEnvironmentDiffusion);
      break;
    case 5u:
      ok = readVal(value, size, &dst.lRoom);
      break;
    case 6u:
      ok = readVal(value, size, &dst.lRoomHF);
      break;
    case 7u:
      ok = readVal(value, size, &dst.lRoomLF);
      break;
    case 8u:
      ok = readVal(value, size, &dst.flDecayTime);
      break;
    case 9u:
      ok = readVal(value, size, &dst.flDecayHFRatio);
      break;
    case 10u:
      ok = readVal(value, size, &dst.flDecayLFRatio);
      break;
    case 11u:
      ok = readVal(value, size, &dst.lReflections);
      break;
    case 12u:
      ok = readVal(value, size, &dst.flReflectionsDelay);
      break;
    case 13u:
      ok = (value != nullptr && size >= 12u);
      if (ok) std::memcpy(dst.vReflectionsPan, value, 12u);
      break;
    case 14u:
      ok = readVal(value, size, &dst.lReverb);
      break;
    case 15u:
      ok = readVal(value, size, &dst.flReverbDelay);
      break;
    case 16u:
      ok = (value != nullptr && size >= 12u);
      if (ok) std::memcpy(dst.vReverbPan, value, 12u);
      break;
    case 17u:
      ok = readVal(value, size, &dst.flEchoTime);
      break;
    case 18u:
      ok = readVal(value, size, &dst.flEchoDepth);
      break;
    case 19u:
      ok = readVal(value, size, &dst.flModulationTime);
      break;
    case 20u:
      ok = readVal(value, size, &dst.flModulationDepth);
      break;
    case 21u:
      ok = readVal(value, size, &dst.flAirAbsorptionHF);
      break;
    case 22u:
      ok = readVal(value, size, &dst.flHFReference);
      break;
    case 23u:
      ok = readVal(value, size, &dst.flLFReference);
      break;
    case 24u:
      ok = readVal(value, size, &dst.flRoomRolloffFactor);
      break;
    case 25u:
      ok = readVal(value, size, &dst.ulFlags);
      break;
    default:
      return AL_INVALID_ENUM;
  }
  return ok ? AL_NO_ERROR : AL_INVALID_VALUE;
}

ALenum readOalEax30ListenerProp(const Eax30ListenerProps& p, ALuint baseProp, ALvoid* value,
                                ALuint size) {
  bool ok = true;
  switch (baseProp) {
    case 0u:
      return AL_NO_ERROR;
    case 1u:
      ok = writeVal(value, size, p);
      break;
    case 2u:
      ok = writeVal(value, size, p.ulEnvironment);
      break;
    case 3u:
      ok = writeVal(value, size, p.flEnvironmentSize);
      break;
    case 4u:
      ok = writeVal(value, size, p.flEnvironmentDiffusion);
      break;
    case 5u:
      ok = writeVal(value, size, p.lRoom);
      break;
    case 6u:
      ok = writeVal(value, size, p.lRoomHF);
      break;
    case 7u:
      ok = writeVal(value, size, p.lRoomLF);
      break;
    case 8u:
      ok = writeVal(value, size, p.flDecayTime);
      break;
    case 9u:
      ok = writeVal(value, size, p.flDecayHFRatio);
      break;
    case 10u:
      ok = writeVal(value, size, p.flDecayLFRatio);
      break;
    case 11u:
      ok = writeVal(value, size, p.lReflections);
      break;
    case 12u:
      ok = writeVal(value, size, p.flReflectionsDelay);
      break;
    case 13u:
      ok = (value != nullptr && size >= 12u);
      if (ok) std::memcpy(value, p.vReflectionsPan, 12u);
      break;
    case 14u:
      ok = writeVal(value, size, p.lReverb);
      break;
    case 15u:
      ok = writeVal(value, size, p.flReverbDelay);
      break;
    case 16u:
      ok = (value != nullptr && size >= 12u);
      if (ok) std::memcpy(value, p.vReverbPan, 12u);
      break;
    case 17u:
      ok = writeVal(value, size, p.flEchoTime);
      break;
    case 18u:
      ok = writeVal(value, size, p.flEchoDepth);
      break;
    case 19u:
      ok = writeVal(value, size, p.flModulationTime);
      break;
    case 20u:
      ok = writeVal(value, size, p.flModulationDepth);
      break;
    case 21u:
      ok = writeVal(value, size, p.flAirAbsorptionHF);
      break;
    case 22u:
      ok = writeVal(value, size, p.flHFReference);
      break;
    case 23u:
      ok = writeVal(value, size, p.flLFReference);
      break;
    case 24u:
      ok = writeVal(value, size, p.flRoomRolloffFactor);
      break;
    case 25u:
      ok = writeVal(value, size, p.ulFlags);
      break;
    default:
      return AL_INVALID_ENUM;
  }
  return ok ? AL_NO_ERROR : AL_INVALID_VALUE;
}

ALenum handleEaxListenerPropSet(ALuint baseProp, bool deferred, const ALvoid* value, ALuint size) {
  if (baseProp == 0u) {
    if (!deferred) {
      const auto tr = dxca::efx_ir::stepEaxDeferred(gEax20Dirty, "Commit");
      gEax20Dirty = tr.nextDirty;
      if (tr.publishesLive) {
        gEaxCommitted = gEaxDeferred;
        commitEax20ListenerLocked();
      }
    }
    return AL_NO_ERROR;
  }
  Eax20ListenerProps& dst = gEaxDeferred;
  bool ok = true;
  switch (baseProp) {
    case 1u:
      ok = readVal(value, size, &dst);
      break;
    case 2u:
      ok = readVal(value, size, &dst.lRoom);
      break;
    case 3u:
      ok = readVal(value, size, &dst.lRoomHF);
      break;
    case 4u:
      ok = readVal(value, size, &dst.flRoomRolloffFactor);
      break;
    case 5u:
      ok = readVal(value, size, &dst.flDecayTime);
      break;
    case 6u:
      ok = readVal(value, size, &dst.flDecayHFRatio);
      break;
    case 7u:
      ok = readVal(value, size, &dst.lReflections);
      break;
    case 8u:
      ok = readVal(value, size, &dst.flReflectionsDelay);
      break;
    case 9u:
      ok = readVal(value, size, &dst.lReverb);
      break;
    case 10u:
      ok = readVal(value, size, &dst.flReverbDelay);
      break;
    case 11u:
      ok = readVal(value, size, &dst.dwEnvironment);
      if (ok) {
        const auto p = dxca::efx_ir::lookupEaxEnvPreset(dst.dwEnvironment);
        dst.lRoom = static_cast<int32_t>(p.roomMb);
        dst.lRoomHF = static_cast<int32_t>(p.roomHfMb);
        dst.flDecayTime = static_cast<float>(p.decayTimeMs) * 0.001f;
        dst.flDecayHFRatio = static_cast<float>(p.decayHfRatioMilli) * 0.001f;
        dst.lReflections = static_cast<int32_t>(p.reflMb);
        dst.flReflectionsDelay = static_cast<float>(p.reflDelayUs) * 1.0e-6f;
        dst.lReverb = static_cast<int32_t>(p.reverbMb);
        dst.flReverbDelay = static_cast<float>(p.reverbDelayUs) * 1.0e-6f;
        dst.flEnvironmentSize = static_cast<float>(p.envSizeMilli) * 0.001f;
        dst.flEnvironmentDiffusion = static_cast<float>(p.diffusionMilli) * 0.001f;
        dst.flAirAbsorptionHF = static_cast<float>(p.airAbsMb);
      }
      break;
    case 12u: {
      float newSize = dst.flEnvironmentSize;
      ok = readVal(value, size, &newSize);
      if (ok) {
        const auto scaled = dxca::efx_ir::scaleEaxReverbByEnvSize(
            dxca::efx_ir::quantizeFiniteI64(dst.flEnvironmentSize, 1000.0, 7500),
            dxca::efx_ir::quantizeFiniteI64(newSize, 1000.0, 7500),
            dxca::efx_ir::quantizeFiniteI64(dst.flDecayTime, 1000.0, 1490),
            dxca::efx_ir::quantizeFiniteI64(dst.flReflectionsDelay, 1.0e6, 7000),
            dxca::efx_ir::quantizeFiniteI64(dst.flReverbDelay, 1.0e6, 11000), dst.lReflections,
            dst.lReverb, dst.dwFlags);
        dst.flEnvironmentSize = newSize;
        dst.flDecayTime = static_cast<float>(scaled.decayTimeMs) * 0.001f;
        dst.flReflectionsDelay = static_cast<float>(scaled.reflDelayUs) * 1.0e-6f;
        dst.flReverbDelay = static_cast<float>(scaled.reverbDelayUs) * 1.0e-6f;
        dst.lReflections = static_cast<int32_t>(scaled.reflMb);
        dst.lReverb = static_cast<int32_t>(scaled.reverbMb);
      }
      break;
    }
    case 13u:
      ok = readVal(value, size, &dst.flEnvironmentDiffusion);
      break;
    case 14u:
      ok = readVal(value, size, &dst.flAirAbsorptionHF);
      break;
    case 15u:
      ok = readVal(value, size, &dst.dwFlags);
      break;
    default:
      return AL_INVALID_ENUM;
  }
  if (!ok) {
    return AL_INVALID_VALUE;
  }
  const auto tr =
      dxca::efx_ir::stepEaxDeferred(gEax20Dirty, deferred ? "SetDeferred" : "SetImmediate");
  gEax20Dirty = tr.nextDirty;
  if (tr.publishesLive) {
    gEaxCommitted = dst;
    commitEax20ListenerLocked();
  }
  return AL_NO_ERROR;
}

ALenum handleEaxListenerPropGet(ALuint baseProp, ALvoid* value, ALuint size) {
  bool ok = true;
  switch (baseProp) {
    case 0u:
      return AL_NO_ERROR;
    case 1u:
      ok = writeVal(value, size, gEaxCommitted);
      break;
    case 2u:
      ok = writeVal(value, size, gEaxCommitted.lRoom);
      break;
    case 3u:
      ok = writeVal(value, size, gEaxCommitted.lRoomHF);
      break;
    case 4u:
      ok = writeVal(value, size, gEaxCommitted.flRoomRolloffFactor);
      break;
    case 5u:
      ok = writeVal(value, size, gEaxCommitted.flDecayTime);
      break;
    case 6u:
      ok = writeVal(value, size, gEaxCommitted.flDecayHFRatio);
      break;
    case 7u:
      ok = writeVal(value, size, gEaxCommitted.lReflections);
      break;
    case 8u:
      ok = writeVal(value, size, gEaxCommitted.flReflectionsDelay);
      break;
    case 9u:
      ok = writeVal(value, size, gEaxCommitted.lReverb);
      break;
    case 10u:
      ok = writeVal(value, size, gEaxCommitted.flReverbDelay);
      break;
    case 11u:
      ok = writeVal(value, size, gEaxCommitted.dwEnvironment);
      break;
    case 12u:
      ok = writeVal(value, size, gEaxCommitted.flEnvironmentSize);
      break;
    case 13u:
      ok = writeVal(value, size, gEaxCommitted.flEnvironmentDiffusion);
      break;
    case 14u:
      ok = writeVal(value, size, gEaxCommitted.flAirAbsorptionHF);
      break;
    case 15u:
      ok = writeVal(value, size, gEaxCommitted.dwFlags);
      break;
    default:
      return AL_INVALID_ENUM;
  }
  return ok ? AL_NO_ERROR : AL_INVALID_VALUE;
}

ALenum handleEaxBufferPropSet(SourceMeta& s, ALuint sid, ALuint baseProp, bool deferred,
                              const ALvoid* value, ALuint size) {
  if (baseProp == 0u) {
    if (!deferred) {
      const auto tr = dxca::efx_ir::stepEaxDeferred(s.eax20Dirty, "Commit");
      s.eax20Dirty = tr.nextDirty;
      if (tr.publishesLive) {
        s.eaxCommitted = s.eaxDeferred;
        s.activeEaxVersion = 2u;
        applyEaxSourceLocked(sid, s);
      }
    }
    return AL_NO_ERROR;
  }
  Eax20BufferProps& dst = s.eaxDeferred;
  bool ok = true;
  switch (baseProp) {
    case 1u:
      ok = readVal(value, size, &dst);
      break;
    case 2u:
      ok = readVal(value, size, &dst.lDirect);
      break;
    case 3u:
      ok = readVal(value, size, &dst.lDirectHF);
      break;
    case 4u:
      ok = readVal(value, size, &dst.lRoom);
      break;
    case 5u:
      ok = readVal(value, size, &dst.lRoomHF);
      break;
    case 6u:
      ok = readVal(value, size, &dst.flRoomRolloffFactor);
      break;
    case 7u:
      ok = readVal(value, size, &dst.lObstruction);
      break;
    case 8u:
      ok = readVal(value, size, &dst.flObstructionLFRatio);
      break;
    case 9u:
      ok = readVal(value, size, &dst.lOcclusion);
      break;
    case 10u:
      ok = readVal(value, size, &dst.flOcclusionLFRatio);
      break;
    case 11u:
      ok = readVal(value, size, &dst.flOcclusionRoomRatio);
      break;
    case 12u:
      ok = readVal(value, size, &dst.lOutsideVolumeHF);
      break;
    case 13u:
      ok = readVal(value, size, &dst.flAirAbsorptionFactor);
      break;
    case 14u:
      ok = readVal(value, size, &dst.dwFlags);
      break;
    default:
      return AL_INVALID_ENUM;
  }
  if (!ok) {
    return AL_INVALID_VALUE;
  }
  const auto tr =
      dxca::efx_ir::stepEaxDeferred(s.eax20Dirty, deferred ? "SetDeferred" : "SetImmediate");
  s.eax20Dirty = tr.nextDirty;
  if (tr.publishesLive) {
    s.eaxCommitted = dst;
    s.activeEaxVersion = 2u;
    applyEaxSourceLocked(sid, s);
  }
  return AL_NO_ERROR;
}

ALenum handleEaxBufferPropGet(const SourceMeta& s, ALuint baseProp, ALvoid* value, ALuint size) {
  const Eax20BufferProps& src = s.eaxCommitted;
  bool ok = true;
  switch (baseProp) {
    case 0u:
      return AL_NO_ERROR;
    case 1u:
      ok = writeVal(value, size, src);
      break;
    case 2u:
      ok = writeVal(value, size, src.lDirect);
      break;
    case 3u:
      ok = writeVal(value, size, src.lDirectHF);
      break;
    case 4u:
      ok = writeVal(value, size, src.lRoom);
      break;
    case 5u:
      ok = writeVal(value, size, src.lRoomHF);
      break;
    case 6u:
      ok = writeVal(value, size, src.flRoomRolloffFactor);
      break;
    case 7u:
      ok = writeVal(value, size, src.lObstruction);
      break;
    case 8u:
      ok = writeVal(value, size, src.flObstructionLFRatio);
      break;
    case 9u:
      ok = writeVal(value, size, src.lOcclusion);
      break;
    case 10u:
      ok = writeVal(value, size, src.flOcclusionLFRatio);
      break;
    case 11u:
      ok = writeVal(value, size, src.flOcclusionRoomRatio);
      break;
    case 12u:
      ok = writeVal(value, size, src.lOutsideVolumeHF);
      break;
    case 13u:
      ok = writeVal(value, size, src.flAirAbsorptionFactor);
      break;
    case 14u:
      ok = writeVal(value, size, src.dwFlags);
      break;
    default:
      return AL_INVALID_ENUM;
  }
  return ok ? AL_NO_ERROR : AL_INVALID_VALUE;
}

ALenum handleEax30ListenerPropSet(ALuint baseProp, bool deferred, const ALvoid* value,
                                  ALuint size) {
  if (baseProp == 0u) {
    if (!deferred) {
      const auto tr = dxca::efx_ir::stepEaxDeferred(gEax30Dirty, "Commit");
      gEax30Dirty = tr.nextDirty;
      if (tr.publishesLive) {
        gEax30Committed = gEax30Deferred;
        commitEax30ListenerLocked();
      }
    }
    return AL_NO_ERROR;
  }
  const ALenum err = writeOalEax30ListenerProp(gEax30Deferred, baseProp, value, size);
  if (err != AL_NO_ERROR) return err;
  const auto tr =
      dxca::efx_ir::stepEaxDeferred(gEax30Dirty, deferred ? "SetDeferred" : "SetImmediate");
  gEax30Dirty = tr.nextDirty;
  if (tr.publishesLive) {
    gEax30Committed = gEax30Deferred;
    commitEax30ListenerLocked();
  }
  return AL_NO_ERROR;
}

ALenum handleEax30BufferPropSet(SourceMeta& s, ALuint sid, ALuint baseProp, bool deferred,
                                const ALvoid* value, ALuint size) {
  if (baseProp == 0u) {
    if (!deferred) {
      const auto tr = dxca::efx_ir::stepEaxDeferred(s.eax30Dirty, "Commit");
      s.eax30Dirty = tr.nextDirty;
      if (tr.publishesLive) {
        s.eax30Committed = s.eax30Deferred;
        s.activeEaxVersion = 3u;
        applyEaxSourceLocked(sid, s);
      }
    }
    return AL_NO_ERROR;
  }
  auto& dst = s.eax30Deferred;
  bool ok = true;
  switch (baseProp) {
    case 1u:
      ok = readVal(value, size, &dst);
      break;
    case 2u:
      ok = (value != nullptr && size >= 8u);
      if (ok) std::memcpy(&dst.lObstruction, value, 8u);
      break;
    case 3u:
      ok = (value != nullptr && size >= 16u);
      if (ok) std::memcpy(&dst.lOcclusion, value, 16u);
      break;
    case 4u:
      ok = (value != nullptr && size >= 8u);
      if (ok) std::memcpy(&dst.lExclusion, value, 8u);
      break;
    case 5u:
      ok = readVal(value, size, &dst.lDirect);
      break;
    case 6u:
      ok = readVal(value, size, &dst.lDirectHF);
      break;
    case 7u:
      ok = readVal(value, size, &dst.lRoom);
      break;
    case 8u:
      ok = readVal(value, size, &dst.lRoomHF);
      break;
    case 9u:
      ok = readVal(value, size, &dst.lObstruction);
      break;
    case 10u:
      ok = readVal(value, size, &dst.flObstructionLFRatio);
      break;
    case 11u:
      ok = readVal(value, size, &dst.lOcclusion);
      break;
    case 12u:
      ok = readVal(value, size, &dst.flOcclusionLFRatio);
      break;
    case 13u:
      ok = readVal(value, size, &dst.flOcclusionRoomRatio);
      break;
    case 14u:
      ok = readVal(value, size, &dst.flOcclusionDirectRatio);
      break;
    case 15u:
      ok = readVal(value, size, &dst.lExclusion);
      break;
    case 16u:
      ok = readVal(value, size, &dst.flExclusionLFRatio);
      break;
    case 17u:
      ok = readVal(value, size, &dst.lOutsideVolumeHF);
      break;
    case 18u:
      ok = readVal(value, size, &dst.flDopplerFactor);
      break;
    case 19u:
      ok = readVal(value, size, &dst.flRolloffFactor);
      break;
    case 20u:
      ok = readVal(value, size, &dst.flRoomRolloffFactor);
      break;
    case 21u:
      ok = readVal(value, size, &dst.flAirAbsorptionFactor);
      break;
    case 22u:
      ok = readVal(value, size, &dst.ulFlags);
      break;
    default:
      return AL_INVALID_ENUM;
  }
  if (!ok) return AL_INVALID_VALUE;
  const auto tr =
      dxca::efx_ir::stepEaxDeferred(s.eax30Dirty, deferred ? "SetDeferred" : "SetImmediate");
  s.eax30Dirty = tr.nextDirty;
  if (tr.publishesLive) {
    s.eax30Committed = dst;
    s.activeEaxVersion = 3u;
    applyEaxSourceLocked(sid, s);
  }
  return AL_NO_ERROR;
}

ALenum handleEax30BufferPropGet(const SourceMeta& s, ALuint baseProp, ALvoid* value, ALuint size) {
  const auto& src = s.eax30Committed;
  bool ok = true;
  switch (baseProp) {
    case 0u:
      return AL_NO_ERROR;
    case 1u:
      ok = writeVal(value, size, src);
      break;
    case 2u:
      ok = (value != nullptr && size >= 8u);
      if (ok) std::memcpy(value, &src.lObstruction, 8u);
      break;
    case 3u:
      ok = (value != nullptr && size >= 16u);
      if (ok) std::memcpy(value, &src.lOcclusion, 16u);
      break;
    case 4u:
      ok = (value != nullptr && size >= 8u);
      if (ok) std::memcpy(value, &src.lExclusion, 8u);
      break;
    case 5u:
      ok = writeVal(value, size, src.lDirect);
      break;
    case 6u:
      ok = writeVal(value, size, src.lDirectHF);
      break;
    case 7u:
      ok = writeVal(value, size, src.lRoom);
      break;
    case 8u:
      ok = writeVal(value, size, src.lRoomHF);
      break;
    case 9u:
      ok = writeVal(value, size, src.lObstruction);
      break;
    case 10u:
      ok = writeVal(value, size, src.flObstructionLFRatio);
      break;
    case 11u:
      ok = writeVal(value, size, src.lOcclusion);
      break;
    case 12u:
      ok = writeVal(value, size, src.flOcclusionLFRatio);
      break;
    case 13u:
      ok = writeVal(value, size, src.flOcclusionRoomRatio);
      break;
    case 14u:
      ok = writeVal(value, size, src.flOcclusionDirectRatio);
      break;
    case 15u:
      ok = writeVal(value, size, src.lExclusion);
      break;
    case 16u:
      ok = writeVal(value, size, src.flExclusionLFRatio);
      break;
    case 17u:
      ok = writeVal(value, size, src.lOutsideVolumeHF);
      break;
    case 18u:
      ok = writeVal(value, size, src.flDopplerFactor);
      break;
    case 19u:
      ok = writeVal(value, size, src.flRolloffFactor);
      break;
    case 20u:
      ok = writeVal(value, size, src.flRoomRolloffFactor);
      break;
    case 21u:
      ok = writeVal(value, size, src.flAirAbsorptionFactor);
      break;
    case 22u:
      ok = writeVal(value, size, src.ulFlags);
      break;
    default:
      return AL_INVALID_ENUM;
  }
  return ok ? AL_NO_ERROR : AL_INVALID_VALUE;
}

ALenum handleEax45ContextSet(ALuint baseProp, bool deferred, const ALvoid* value, ALuint size) {
  if (baseProp == 0u) {
    if (!deferred) {
      OalBatchGuard batch;
      if (const auto tr = dxca::efx_ir::stepEaxDeferred(gEax45ContextDirty, "Commit");
          tr.publishesLive) {
        gEax45ContextCommitted = gEax45ContextDeferred;
        gEax45ContextDirty = tr.nextDirty;
      }
      for (uint32_t i = 0u; i < 4u; ++i) {
        if (const auto tr = dxca::efx_ir::stepEaxDeferred(gEax45SlotDirty[i], "Commit");
            tr.publishesLive) {
          gEax45SlotsCommitted[i] = gEax45SlotsDeferred[i];
          gEax45SlotDirty[i] = tr.nextDirty;
          commitEax45SlotLocked(i);
        }
      }
    }
    return AL_NO_ERROR;
  }
  auto& ctx = gEax45ContextDeferred;
  bool ok = true;
  switch (baseProp) {
    case 1u: {
      Eax40ContextWire w40{};
      ok = readVal(value, size, &w40);
      if (ok) {
        ctx.guidPrimaryFXSlotID = w40.guidPrimaryFXSlotID;
        ctx.flDistanceFactor = w40.flDistanceFactor;
        ctx.flAirAbsorptionHF = w40.flAirAbsorptionHF;
        ctx.flHFReference = w40.flHFReference;
        if (size >= sizeof(Eax50ContextWire)) {
          float rawMacro = 0.0f;
          std::memcpy(&rawMacro, static_cast<const uint8_t*>(value) + sizeof(Eax40ContextWire),
                      sizeof(float));
          const auto cfg = dxca::efx_ir::sanitizeEax45Session(
              static_cast<int64_t>(ctx.ulEAXVersion), static_cast<int64_t>(ctx.ulMaxActiveSends),
              dxca::efx_ir::quantizeFiniteI64(rawMacro, 1000.0, 0));
          ctx.flMacroFXFactor = static_cast<float>(cfg.macroFxMilli) * 0.001f;
        }
      }
      break;
    }
    case 2u:
      ok = readVal(value, size, &ctx.guidPrimaryFXSlotID);
      break;
    case 3u:
      ok = readVal(value, size, &ctx.flDistanceFactor);
      break;
    case 4u:
      ok = readVal(value, size, &ctx.flAirAbsorptionHF);
      break;
    case 5u:
      ok = readVal(value, size, &ctx.flHFReference);
      break;
    case 7u:
      ok = readVal(value, size, &ctx.speakerConfig);
      break;
    case 8u: {
      EaxSessionWire sess{};
      ok = readVal(value, size, &sess);
      if (ok) {
        const auto cfg = dxca::efx_ir::sanitizeEax45Session(
            static_cast<int64_t>(sess.ulEAXVersion), static_cast<int64_t>(sess.ulMaxActiveSends),
            dxca::efx_ir::quantizeFiniteI64(ctx.flMacroFXFactor, 1000.0, 0));
        if (!cfg.valid) return AL_INVALID_VALUE;
        ctx.ulEAXVersion = static_cast<uint32_t>(cfg.version);
        ctx.ulMaxActiveSends = static_cast<uint32_t>(cfg.maxActiveSends);
        ctx.flMacroFXFactor = static_cast<float>(cfg.macroFxMilli) * 0.001f;
      }
      break;
    }
    case 9u: {
      float rawMacro = 0.0f;
      ok = readVal(value, size, &rawMacro);
      if (ok) {
        const auto cfg = dxca::efx_ir::sanitizeEax45Session(
            static_cast<int64_t>(ctx.ulEAXVersion), static_cast<int64_t>(ctx.ulMaxActiveSends),
            dxca::efx_ir::quantizeFiniteI64(rawMacro, 1000.0, 0));
        ctx.flMacroFXFactor = static_cast<float>(cfg.macroFxMilli) * 0.001f;
      }
      break;
    }
    default:
      return AL_INVALID_ENUM;
  }
  if (!ok) return AL_INVALID_VALUE;
  const auto tr =
      dxca::efx_ir::stepEaxDeferred(gEax45ContextDirty, deferred ? "SetDeferred" : "SetImmediate");
  gEax45ContextDirty = tr.nextDirty;
  if (tr.publishesLive) {
    gEax45ContextCommitted = ctx;
    for (uint32_t i = kOpenAlVoiceBase; i < kOpenAlVoiceBase + DXCA_OPENAL_VOICE_COUNT; ++i) {
      if (gSources[i].allocated && gSources[i].activeEaxVersion == 4u) {
        applyEaxSourceLocked(i, gSources[i]);
      }
    }
  }
  return AL_NO_ERROR;
}

ALenum handleEax45ContextGet(bool is50, ALuint baseProp, ALvoid* value, ALuint size) {
  const auto& ctx = gEax45ContextCommitted;
  bool ok = true;
  switch (baseProp) {
    case 0u:
      return AL_NO_ERROR;
    case 1u:
      if (is50 && size >= sizeof(Eax50ContextWire)) {
        Eax50ContextWire w{ctx.guidPrimaryFXSlotID, ctx.flDistanceFactor, ctx.flAirAbsorptionHF,
                           ctx.flHFReference, ctx.flMacroFXFactor};
        ok = writeVal(value, size, w);
      } else {
        Eax40ContextWire w{ctx.guidPrimaryFXSlotID, ctx.flDistanceFactor, ctx.flAirAbsorptionHF,
                           ctx.flHFReference};
        ok = writeVal(value, size, w);
      }
      break;
    case 2u:
      ok = writeVal(value, size, ctx.guidPrimaryFXSlotID);
      break;
    case 3u:
      ok = writeVal(value, size, ctx.flDistanceFactor);
      break;
    case 4u:
      ok = writeVal(value, size, ctx.flAirAbsorptionHF);
      break;
    case 5u:
      ok = writeVal(value, size, ctx.flHFReference);
      break;
    case 6u:
      ok = writeVal(value, size, ctx.lastError);
      break;
    case 7u:
      ok = writeVal(value, size, ctx.speakerConfig);
      break;
    case 8u: {
      EaxSessionWire sess{ctx.ulEAXVersion, ctx.ulMaxActiveSends};
      ok = writeVal(value, size, sess);
      break;
    }
    case 9u:
      ok = writeVal(value, size, ctx.flMacroFXFactor);
      break;
    default:
      return AL_INVALID_ENUM;
  }
  return ok ? AL_NO_ERROR : AL_INVALID_VALUE;
}

ALenum handleEax45SlotSet(uint32_t slotIdx, ALuint baseProp, bool deferred, const ALvoid* value,
                          ALuint size) {
  auto& sl = gEax45SlotsDeferred[slotIdx];
  if (baseProp == 0u || baseProp == 0x10000u) {
    if (!deferred) {
      const auto tr = dxca::efx_ir::stepEaxDeferred(gEax45SlotDirty[slotIdx], "Commit");
      gEax45SlotDirty[slotIdx] = tr.nextDirty;
      if (tr.publishesLive) {
        gEax45SlotsCommitted[slotIdx] = sl;
        commitEax45SlotLocked(slotIdx);
      }
    }
    return AL_NO_ERROR;
  }
  if (!value) return AL_INVALID_VALUE;
  if (baseProp >= 0x10000u) {
    const uint32_t sub = baseProp & 0xFFFFu;
    switch (sub) {
      case 1u: {
        if (size < sizeof(GUID) + 12u) return AL_INVALID_VALUE;
        GUID newEff{};
        std::memcpy(&newEff, value, sizeof(GUID));
        const bool sameEff = oalGuidEq(newEff, sl.guidLoadEffect);
        const uint32_t v = dxca::openal::validateEax45SlotSubOp(1u, sl.lLock != 0, sameEff, 0);
        if (v == 1u) return AL_INVALID_OPERATION;
        if (v == 2u) return AL_INVALID_VALUE;
        int32_t newLock = 0;
        std::memcpy(&newLock, static_cast<const uint8_t*>(value) + sizeof(GUID) + 4u,
                    sizeof(int32_t));
        if (dxca::openal::validateEax45SlotSubOp(4u, sl.lLock != 0, sameEff, newLock) != 0u) {
          return AL_INVALID_VALUE;
        }
        sl.guidLoadEffect = newEff;
        if (!sameEff) initOalEax45EffectDefaults(sl);
        std::memcpy(&sl.lVolume, static_cast<const uint8_t*>(value) + sizeof(GUID), 12u);
        if (size >= sizeof(GUID) + 20u) {
          std::memcpy(&sl.lOcclusion, static_cast<const uint8_t*>(value) + sizeof(GUID) + 12u, 8u);
        }
        break;
      }
      case 2u: {
        if (size < sizeof(GUID)) return AL_INVALID_VALUE;
        GUID newEff{};
        std::memcpy(&newEff, value, sizeof(GUID));
        const bool sameEff = oalGuidEq(newEff, sl.guidLoadEffect);
        if (dxca::openal::validateEax45SlotSubOp(2u, sl.lLock != 0, sameEff, 0) != 0u) {
          return AL_INVALID_OPERATION;
        }
        sl.guidLoadEffect = newEff;
        if (!sameEff) initOalEax45EffectDefaults(sl);
        break;
      }
      case 3u:
        if (!readVal(value, size, &sl.lVolume)) return AL_INVALID_VALUE;
        break;
      case 4u: {
        int32_t newLock = 0;
        if (!readVal(value, size, &newLock)) return AL_INVALID_VALUE;
        if (dxca::openal::validateEax45SlotSubOp(4u, sl.lLock != 0, true, newLock) != 0u) {
          return AL_INVALID_VALUE;
        }
        sl.lLock = newLock;
        break;
      }
      case 5u:
        if (!readVal(value, size, &sl.ulFlags)) return AL_INVALID_VALUE;
        break;
      case 6u:
        if (!readVal(value, size, &sl.lOcclusion)) return AL_INVALID_VALUE;
        break;
      case 7u:
        if (!readVal(value, size, &sl.flOcclusionLFRatio)) return AL_INVALID_VALUE;
        break;
      default:
        return AL_INVALID_ENUM;
    }
  } else {
    const uint32_t effType = mapOalEaxEffectGuid(sl.guidLoadEffect);
    if (effType == DXCA_EFX_EFFECT_NULL) {
      return AL_INVALID_OPERATION;
    } else if (effType == DXCA_EFX_EFFECT_EAXREVERB || effType == DXCA_EFX_EFFECT_REVERB) {
      const ALenum err = writeOalEax30ListenerProp(sl.reverb, baseProp, value, size);
      if (err != AL_NO_ERROR) return err;
    } else if (baseProp == 1u) {
      const uint32_t cpy = dxca::generated::frontend_math::boundedOutCopyBytes(
          size, static_cast<uint32_t>(sizeof(sl.fxRawWords)));
      if (cpy < sizeof(uint32_t) || (cpy % sizeof(uint32_t)) != 0u) return AL_INVALID_VALUE;
      std::memcpy(sl.fxRawWords.data(), value, cpy);
    } else if (dxca::generated::frontend_math::validateEax45FxPropIndex(baseProp)) {
      if (size < 4u) return AL_INVALID_VALUE;
      std::memcpy(&sl.fxRawWords[baseProp - 2u], value, 4u);
    } else {
      return AL_INVALID_ENUM;
    }
  }
  const auto tr = dxca::efx_ir::stepEaxDeferred(gEax45SlotDirty[slotIdx],
                                                deferred ? "SetDeferred" : "SetImmediate");
  gEax45SlotDirty[slotIdx] = tr.nextDirty;
  if (tr.publishesLive) {
    gEax45SlotsCommitted[slotIdx] = sl;
    commitEax45SlotLocked(slotIdx);
  }
  return AL_NO_ERROR;
}

ALenum handleEax45SlotGet(uint32_t slotIdx, ALuint baseProp, ALvoid* value, ALuint size) {
  const auto& sl = gEax45SlotsCommitted[slotIdx];
  if (baseProp == 0u || baseProp == 0x10000u) return AL_NO_ERROR;
  if (!value) return AL_INVALID_VALUE;
  if (baseProp >= 0x10000u) {
    const uint32_t sub = baseProp & 0xFFFFu;
    switch (sub) {
      case 1u: {
        const uint32_t cpy = dxca::generated::frontend_math::boundedOutCopyBytes(
            size, static_cast<uint32_t>(sizeof(GUID) + 20u));
        if (cpy < sizeof(GUID) + 12u) return AL_INVALID_VALUE;
        std::memcpy(value, &sl, cpy);
        return AL_NO_ERROR;
      }
      case 2u:
        return writeVal(value, size, sl.guidLoadEffect) ? AL_NO_ERROR : AL_INVALID_VALUE;
      case 3u:
        return writeVal(value, size, sl.lVolume) ? AL_NO_ERROR : AL_INVALID_VALUE;
      case 4u:
        return writeVal(value, size, sl.lLock) ? AL_NO_ERROR : AL_INVALID_VALUE;
      case 5u:
        return writeVal(value, size, sl.ulFlags) ? AL_NO_ERROR : AL_INVALID_VALUE;
      case 6u:
        return writeVal(value, size, sl.lOcclusion) ? AL_NO_ERROR : AL_INVALID_VALUE;
      case 7u:
        return writeVal(value, size, sl.flOcclusionLFRatio) ? AL_NO_ERROR : AL_INVALID_VALUE;
      default:
        return AL_INVALID_ENUM;
    }
  }
  const uint32_t effType = mapOalEaxEffectGuid(sl.guidLoadEffect);
  if (effType == DXCA_EFX_EFFECT_EAXREVERB || effType == DXCA_EFX_EFFECT_REVERB ||
      effType == DXCA_EFX_EFFECT_NULL) {
    return readOalEax30ListenerProp(sl.reverb, baseProp, value, size);
  }
  if (baseProp == 1u) {
    const uint32_t cpy = dxca::generated::frontend_math::boundedOutCopyBytes(
        size, static_cast<uint32_t>(sizeof(sl.fxRawWords)));
    if (cpy < sizeof(uint32_t)) return AL_INVALID_VALUE;
    std::memcpy(value, sl.fxRawWords.data(), cpy);
    return AL_NO_ERROR;
  }
  if (dxca::generated::frontend_math::validateEax45FxPropIndex(baseProp)) {
    return writeVal(value, size, sl.fxRawWords[baseProp - 2u]) ? AL_NO_ERROR : AL_INVALID_VALUE;
  }
  return AL_INVALID_ENUM;
}

ALenum handleEax45SourceSet(SourceMeta& s, ALuint sid, ALuint baseProp, bool deferred,
                            const ALvoid* value, ALuint size) {
  if (baseProp == 0u) {
    if (!deferred) {
      const auto tr = dxca::efx_ir::stepEaxDeferred(s.eax45Dirty, "Commit");
      s.eax45Dirty = tr.nextDirty;
      if (tr.publishesLive) {
        s.eax45Committed = s.eax45Deferred;
        s.activeEaxVersion = 4u;
        applyEaxSourceLocked(sid, s);
      }
    }
    return AL_NO_ERROR;
  }
  if (!value) return AL_INVALID_VALUE;
  auto& src = s.eax45Deferred;
  const uint32_t priIdx = resolveOalPrimaryFxSlotIdx(gEax45ContextCommitted.guidPrimaryFXSlotID);
  bool ok = true;
  switch (baseProp) {
    case 1u: {
      const uint32_t cpy = dxca::generated::frontend_math::boundedOutCopyBytes(
          size, static_cast<uint32_t>(sizeof(src.base)));
      if (cpy < sizeof(int32_t)) return AL_INVALID_VALUE;
      std::memcpy(&src.base, value, cpy);
      if (size >= sizeof(Eax50SourceAllWire)) {
        std::memcpy(&src.flMacroFXFactor, static_cast<const uint8_t*>(value) + sizeof(src.base),
                    sizeof(float));
      }
      break;
    }
    case 2u:
      ok = (size >= 8u);
      if (ok) std::memcpy(&src.base.lObstruction, value, 8u);
      break;
    case 3u:
      ok = (size >= 16u);
      if (ok) std::memcpy(&src.base.lOcclusion, value, 16u);
      break;
    case 4u:
      ok = (size >= 8u);
      if (ok) std::memcpy(&src.base.lExclusion, value, 8u);
      break;
    case 5u:
      ok = readVal(value, size, &src.base.lDirect);
      break;
    case 6u:
      ok = readVal(value, size, &src.base.lDirectHF);
      break;
    case 7u:
      ok = readVal(value, size, &src.base.lRoom);
      break;
    case 8u:
      ok = readVal(value, size, &src.base.lRoomHF);
      break;
    case 9u:
      ok = readVal(value, size, &src.base.lObstruction);
      break;
    case 10u:
      ok = readVal(value, size, &src.base.flObstructionLFRatio);
      break;
    case 11u:
      ok = readVal(value, size, &src.base.lOcclusion);
      break;
    case 12u:
      ok = readVal(value, size, &src.base.flOcclusionLFRatio);
      break;
    case 13u:
      ok = readVal(value, size, &src.base.flOcclusionRoomRatio);
      break;
    case 14u:
      ok = readVal(value, size, &src.base.flOcclusionDirectRatio);
      break;
    case 15u:
      ok = readVal(value, size, &src.base.lExclusion);
      break;
    case 16u:
      ok = readVal(value, size, &src.base.flExclusionLFRatio);
      break;
    case 17u:
      ok = readVal(value, size, &src.base.lOutsideVolumeHF);
      break;
    case 18u:
      ok = readVal(value, size, &src.base.flDopplerFactor);
      break;
    case 19u:
      ok = readVal(value, size, &src.base.flRolloffFactor);
      break;
    case 20u:
      ok = readVal(value, size, &src.base.flRoomRolloffFactor);
      break;
    case 21u:
      ok = readVal(value, size, &src.base.flAirAbsorptionFactor);
      break;
    case 22u:
      ok = readVal(value, size, &src.base.ulFlags);
      break;
    case 23u: {
      const uint32_t n = dxca::generated::frontend_math::eax4SendArrayCount(
          size, static_cast<uint32_t>(sizeof(Eax45SourceSendWire)), 4u);
      if (n == 0u) return AL_INVALID_VALUE;
      for (uint32_t i = 0u; i < n; ++i) {
        Eax45SourceSendWire es{};
        std::memcpy(&es, static_cast<const uint8_t*>(value) + i * sizeof(es), sizeof(es));
        const uint32_t idx = matchOalEax45SlotGuid(es.guidReceivingFXSlotID, priIdx);
        if (idx < 4u) {
          src.sendGain[idx] = es.lSend;
          src.sendHf[idx] = es.lSendHF;
        }
      }
      break;
    }
    case 24u: {
      const uint32_t n = dxca::generated::frontend_math::eax4SendArrayCount(
          size, static_cast<uint32_t>(sizeof(Eax45SourceAllSendWire)), 4u);
      if (n == 0u) return AL_INVALID_VALUE;
      for (uint32_t i = 0u; i < n; ++i) {
        Eax45SourceAllSendWire es{};
        std::memcpy(&es, static_cast<const uint8_t*>(value) + i * sizeof(es), sizeof(es));
        const uint32_t idx = matchOalEax45SlotGuid(es.guidReceivingFXSlotID, priIdx);
        if (idx < 4u) {
          src.sendGain[idx] = es.lSend;
          src.sendHf[idx] = es.lSendHF;
          src.sendOcclusion[idx] = es.lOcclusion;
          src.sendOcclusionLfRatio[idx] = es.flOcclusionLFRatio;
          src.sendOcclusionRoomRatio[idx] = es.flOcclusionRoomRatio;
          src.sendOcclusionDirectRatio[idx] = es.flOcclusionDirectRatio;
          src.sendExclusion[idx] = es.lExclusion;
          src.sendExclusionLfRatio[idx] = es.flExclusionLFRatio;
        }
      }
      break;
    }
    case 25u: {
      const uint32_t n = dxca::generated::frontend_math::eax4SendArrayCount(
          size, static_cast<uint32_t>(sizeof(Eax45SourceOcclusionSendWire)), 4u);
      if (n == 0u) return AL_INVALID_VALUE;
      for (uint32_t i = 0u; i < n; ++i) {
        Eax45SourceOcclusionSendWire es{};
        std::memcpy(&es, static_cast<const uint8_t*>(value) + i * sizeof(es), sizeof(es));
        const uint32_t idx = matchOalEax45SlotGuid(es.guidReceivingFXSlotID, priIdx);
        if (idx < 4u) {
          src.sendOcclusion[idx] = es.lOcclusion;
          src.sendOcclusionLfRatio[idx] = es.flOcclusionLFRatio;
          src.sendOcclusionRoomRatio[idx] = es.flOcclusionRoomRatio;
          src.sendOcclusionDirectRatio[idx] = es.flOcclusionDirectRatio;
        }
      }
      break;
    }
    case 26u: {
      const uint32_t n = dxca::generated::frontend_math::eax4SendArrayCount(
          size, static_cast<uint32_t>(sizeof(Eax45SourceExclusionSendWire)), 4u);
      if (n == 0u) return AL_INVALID_VALUE;
      for (uint32_t i = 0u; i < n; ++i) {
        Eax45SourceExclusionSendWire es{};
        std::memcpy(&es, static_cast<const uint8_t*>(value) + i * sizeof(es), sizeof(es));
        const uint32_t idx = matchOalEax45SlotGuid(es.guidReceivingFXSlotID, priIdx);
        if (idx < 4u) {
          src.sendExclusion[idx] = es.lExclusion;
          src.sendExclusionLfRatio[idx] = es.flExclusionLFRatio;
        }
      }
      break;
    }
    case 27u: {
      const uint32_t n = dxca::generated::frontend_math::eax4SendArrayCount(
          size, static_cast<uint32_t>(sizeof(GUID)), 4u);
      if (n == 0u) return AL_INVALID_VALUE;
      for (uint32_t i = 0u; i < n; ++i) {
        std::memcpy(&src.activeSlots[i], static_cast<const uint8_t*>(value) + i * sizeof(GUID),
                    sizeof(GUID));
      }
      for (uint32_t i = n; i < 4u; ++i)
        src.activeSlots[i] = kOalGuidNull;
      break;
    }
    case 28u:
      ok = readVal(value, size, &src.flMacroFXFactor);
      break;
    case 29u: {
      Eax45SourceSpeakerLevelWire w{};
      ok = readVal(value, size, &w);
      if (ok) {
        if (!dxca::generated::frontend_math::validateEax45SpeakerId(w.lSpeakerID)) {
          ok = false;
        } else {
          src.speakerLevels[static_cast<uint32_t>(w.lSpeakerID)] = w.lLevel;
          src.hasCustomSpeakerLevels = true;
        }
      }
      break;
    }
    case 30u: {
      Eax45Source2dWire w{};
      ok = readVal(value, size, &w);
      if (ok) {
        src.base.lDirect = w.lDirect;
        src.base.lDirectHF = w.lDirectHF;
        src.base.lRoom = w.lRoom;
        src.base.lRoomHF = w.lRoomHF;
        src.base.ulFlags = w.ulFlags;
      }
      break;
    }
    default:
      return AL_INVALID_ENUM;
  }
  if (!ok) return AL_INVALID_VALUE;
  const auto tr =
      dxca::efx_ir::stepEaxDeferred(s.eax45Dirty, deferred ? "SetDeferred" : "SetImmediate");
  s.eax45Dirty = tr.nextDirty;
  if (tr.publishesLive) {
    s.eax45Committed = src;
    s.activeEaxVersion = 4u;
    applyEaxSourceLocked(sid, s);
  }
  return AL_NO_ERROR;
}

ALenum handleEax45SourceGet(const SourceMeta& s, bool is50, ALuint baseProp, ALvoid* value,
                            ALuint size) {
  const auto& src = s.eax45Committed;
  const GUID* slotGuids = is50 ? kEax50SlotGuids : kEax40SlotGuids;
  bool ok = true;
  switch (baseProp) {
    case 0u:
      return AL_NO_ERROR;
    case 1u:
      if (is50 && size >= sizeof(Eax50SourceAllWire)) {
        Eax50SourceAllWire w{src.base, src.flMacroFXFactor};
        ok = writeVal(value, size, w);
      } else {
        const uint32_t cpy = dxca::generated::frontend_math::boundedOutCopyBytes(
            size, static_cast<uint32_t>(sizeof(src.base)));
        ok = (value != nullptr && cpy >= sizeof(int32_t));
        if (ok) std::memcpy(value, &src.base, cpy);
      }
      break;
    case 2u:
      ok = (value != nullptr && size >= 8u);
      if (ok) std::memcpy(value, &src.base.lObstruction, 8u);
      break;
    case 3u:
      ok = (value != nullptr && size >= 16u);
      if (ok) std::memcpy(value, &src.base.lOcclusion, 16u);
      break;
    case 4u:
      ok = (value != nullptr && size >= 8u);
      if (ok) std::memcpy(value, &src.base.lExclusion, 8u);
      break;
    case 5u:
      ok = writeVal(value, size, src.base.lDirect);
      break;
    case 6u:
      ok = writeVal(value, size, src.base.lDirectHF);
      break;
    case 7u:
      ok = writeVal(value, size, src.base.lRoom);
      break;
    case 8u:
      ok = writeVal(value, size, src.base.lRoomHF);
      break;
    case 9u:
      ok = writeVal(value, size, src.base.lObstruction);
      break;
    case 10u:
      ok = writeVal(value, size, src.base.flObstructionLFRatio);
      break;
    case 11u:
      ok = writeVal(value, size, src.base.lOcclusion);
      break;
    case 12u:
      ok = writeVal(value, size, src.base.flOcclusionLFRatio);
      break;
    case 13u:
      ok = writeVal(value, size, src.base.flOcclusionRoomRatio);
      break;
    case 14u:
      ok = writeVal(value, size, src.base.flOcclusionDirectRatio);
      break;
    case 15u:
      ok = writeVal(value, size, src.base.lExclusion);
      break;
    case 16u:
      ok = writeVal(value, size, src.base.flExclusionLFRatio);
      break;
    case 17u:
      ok = writeVal(value, size, src.base.lOutsideVolumeHF);
      break;
    case 18u:
      ok = writeVal(value, size, src.base.flDopplerFactor);
      break;
    case 19u:
      ok = writeVal(value, size, src.base.flRolloffFactor);
      break;
    case 20u:
      ok = writeVal(value, size, src.base.flRoomRolloffFactor);
      break;
    case 21u:
      ok = writeVal(value, size, src.base.flAirAbsorptionFactor);
      break;
    case 22u:
      ok = writeVal(value, size, src.base.ulFlags);
      break;
    case 23u: {
      const uint32_t n = dxca::generated::frontend_math::eax4SendArrayCount(
          size, static_cast<uint32_t>(sizeof(Eax45SourceSendWire)), 4u);
      if (!value || n == 0u) return AL_INVALID_VALUE;
      const uint32_t priIdx =
          resolveOalPrimaryFxSlotIdx(gEax45ContextCommitted.guidPrimaryFXSlotID);
      auto* out = static_cast<uint8_t*>(value);
      for (uint32_t i = 0u; i < n; ++i) {
        Eax45SourceSendWire req{};
        std::memcpy(&req, out + i * sizeof(req), sizeof(req));
        const uint32_t m = matchOalEax45SlotGuid(req.guidReceivingFXSlotID, priIdx);
        const uint32_t idx = (m < 4u) ? m : i;
        const GUID outGuid = (m < 4u) ? req.guidReceivingFXSlotID : slotGuids[idx];
        Eax45SourceSendWire w{outGuid, src.sendGain[idx], src.sendHf[idx]};
        std::memcpy(out + i * sizeof(w), &w, sizeof(w));
      }
      return AL_NO_ERROR;
    }
    case 24u: {
      const uint32_t n = dxca::generated::frontend_math::eax4SendArrayCount(
          size, static_cast<uint32_t>(sizeof(Eax45SourceAllSendWire)), 4u);
      if (!value || n == 0u) return AL_INVALID_VALUE;
      const uint32_t priIdx =
          resolveOalPrimaryFxSlotIdx(gEax45ContextCommitted.guidPrimaryFXSlotID);
      auto* out = static_cast<uint8_t*>(value);
      for (uint32_t i = 0u; i < n; ++i) {
        Eax45SourceAllSendWire req{};
        std::memcpy(&req, out + i * sizeof(req), sizeof(req));
        const uint32_t m = matchOalEax45SlotGuid(req.guidReceivingFXSlotID, priIdx);
        const uint32_t idx = (m < 4u) ? m : i;
        const GUID outGuid = (m < 4u) ? req.guidReceivingFXSlotID : slotGuids[idx];
        Eax45SourceAllSendWire w{outGuid,
                                 src.sendGain[idx],
                                 src.sendHf[idx],
                                 src.sendOcclusion[idx],
                                 src.sendOcclusionLfRatio[idx],
                                 src.sendOcclusionRoomRatio[idx],
                                 src.sendOcclusionDirectRatio[idx],
                                 src.sendExclusion[idx],
                                 src.sendExclusionLfRatio[idx]};
        std::memcpy(out + i * sizeof(w), &w, sizeof(w));
      }
      return AL_NO_ERROR;
    }
    case 25u: {
      const uint32_t n = dxca::generated::frontend_math::eax4SendArrayCount(
          size, static_cast<uint32_t>(sizeof(Eax45SourceOcclusionSendWire)), 4u);
      if (!value || n == 0u) return AL_INVALID_VALUE;
      const uint32_t priIdx =
          resolveOalPrimaryFxSlotIdx(gEax45ContextCommitted.guidPrimaryFXSlotID);
      auto* out = static_cast<uint8_t*>(value);
      for (uint32_t i = 0u; i < n; ++i) {
        Eax45SourceOcclusionSendWire req{};
        std::memcpy(&req, out + i * sizeof(req), sizeof(req));
        const uint32_t m = matchOalEax45SlotGuid(req.guidReceivingFXSlotID, priIdx);
        const uint32_t idx = (m < 4u) ? m : i;
        const GUID outGuid = (m < 4u) ? req.guidReceivingFXSlotID : slotGuids[idx];
        Eax45SourceOcclusionSendWire w{
            outGuid, src.sendOcclusion[idx], src.sendOcclusionLfRatio[idx],
            src.sendOcclusionRoomRatio[idx], src.sendOcclusionDirectRatio[idx]};
        std::memcpy(out + i * sizeof(w), &w, sizeof(w));
      }
      return AL_NO_ERROR;
    }
    case 26u: {
      const uint32_t n = dxca::generated::frontend_math::eax4SendArrayCount(
          size, static_cast<uint32_t>(sizeof(Eax45SourceExclusionSendWire)), 4u);
      if (!value || n == 0u) return AL_INVALID_VALUE;
      const uint32_t priIdx =
          resolveOalPrimaryFxSlotIdx(gEax45ContextCommitted.guidPrimaryFXSlotID);
      auto* out = static_cast<uint8_t*>(value);
      for (uint32_t i = 0u; i < n; ++i) {
        Eax45SourceExclusionSendWire req{};
        std::memcpy(&req, out + i * sizeof(req), sizeof(req));
        const uint32_t m = matchOalEax45SlotGuid(req.guidReceivingFXSlotID, priIdx);
        const uint32_t idx = (m < 4u) ? m : i;
        const GUID outGuid = (m < 4u) ? req.guidReceivingFXSlotID : slotGuids[idx];
        Eax45SourceExclusionSendWire w{outGuid, src.sendExclusion[idx],
                                       src.sendExclusionLfRatio[idx]};
        std::memcpy(out + i * sizeof(w), &w, sizeof(w));
      }
      return AL_NO_ERROR;
    }
    case 27u: {
      const uint32_t n = dxca::generated::frontend_math::eax4SendArrayCount(
          size, static_cast<uint32_t>(sizeof(GUID)), 4u);
      if (!value || n == 0u) return AL_INVALID_VALUE;
      std::memcpy(value, src.activeSlots, n * sizeof(GUID));
      return AL_NO_ERROR;
    }
    case 28u:
      ok = writeVal(value, size, src.flMacroFXFactor);
      break;
    case 29u: {
      Eax45SourceSpeakerLevelWire w{};
      ok = readVal(value, size, &w);
      if (ok) {
        if (!dxca::generated::frontend_math::validateEax45SpeakerId(w.lSpeakerID)) {
          ok = false;
        } else {
          w.lLevel = src.speakerLevels[static_cast<uint32_t>(w.lSpeakerID)];
          ok = writeVal(value, size, w);
        }
      }
      break;
    }
    case 30u: {
      Eax45Source2dWire w{src.base.lDirect, src.base.lDirectHF, src.base.lRoom, src.base.lRoomHF,
                          src.base.ulFlags};
      ok = writeVal(value, size, w);
      break;
    }
    default:
      return AL_INVALID_ENUM;
  }
  return ok ? AL_NO_ERROR : AL_INVALID_VALUE;
}

}  // namespace

}  // namespace dxca::openal::detail

using namespace dxca::openal::detail;

extern "C" {

ALenum __cdecl EAXSet(const ALvoid* propertySetID, ALuint property, ALuint source, ALvoid* value,
                      ALuint size) {
  if (!isEaxEnabled()) {
    setAlError(AL_INVALID_OPERATION);
    return AL_INVALID_OPERATION;
  }
  if (!propertySetID) {
    setAlError(AL_INVALID_VALUE);
    return AL_INVALID_VALUE;
  }
  ALenum err = AL_INVALID_VALUE;
  {
    OalScopedLock oalLock;
    const bool deferred = (property & kEax20DeferredBit) != 0u;
    const ALuint baseProp = property & ~kEax20DeferredBit;
    GUID propGuid{};
    std::memcpy(&propGuid, propertySetID, sizeof(GUID));
    const bool validSrc =
        dxca::openal::validateObjectId(source, kOpenAlVoiceBase, DXCA_OPENAL_VOICE_COUNT) &&
        gSources[source].allocated;
    if (oalGuidEq(propGuid, kEax20ListenerGuid)) {
      err = handleEaxListenerPropSet(baseProp, deferred, value, size);
    } else if (oalGuidEq(propGuid, kEax20BufferGuid)) {
      err = validSrc
                ? handleEaxBufferPropSet(gSources[source], source, baseProp, deferred, value, size)
                : AL_INVALID_NAME;
    } else if (oalGuidEq(propGuid, kEax30ListenerGuid)) {
      err = handleEax30ListenerPropSet(baseProp, deferred, value, size);
    } else if (oalGuidEq(propGuid, kEax30BufferGuid)) {
      err = validSrc ? handleEax30BufferPropSet(gSources[source], source, baseProp, deferred, value,
                                                size)
                     : AL_INVALID_NAME;
    } else if (oalGuidEq(propGuid, kEax40ContextGuid) || oalGuidEq(propGuid, kEax50ContextGuid)) {
      err = handleEax45ContextSet(baseProp, deferred, value, size);
    } else if (oalGuidEq(propGuid, kEax40SourceGuid) || oalGuidEq(propGuid, kEax50SourceGuid)) {
      err = validSrc
                ? handleEax45SourceSet(gSources[source], source, baseProp, deferred, value, size)
                : AL_INVALID_NAME;
    } else {
      const uint32_t priIdx =
          resolveOalPrimaryFxSlotIdx(gEax45ContextCommitted.guidPrimaryFXSlotID);
      const uint32_t slotIdx = matchOalEax45SlotGuid(propGuid, priIdx);
      if (slotIdx < 4u) {
        err = handleEax45SlotSet(slotIdx, baseProp, deferred, value, size);
      }
    }
  }
  if (err != AL_NO_ERROR) {
    setAlError(err);
  }
  return err;
}

ALenum __cdecl EAXGet(const ALvoid* propertySetID, ALuint property, ALuint source, ALvoid* value,
                      ALuint size) {
  if (!isEaxEnabled()) {
    setAlError(AL_INVALID_OPERATION);
    return AL_INVALID_OPERATION;
  }
  if (!propertySetID) {
    setAlError(AL_INVALID_VALUE);
    return AL_INVALID_VALUE;
  }
  ALenum err = AL_INVALID_VALUE;
  {
    OalScopedLock oalLock;
    const ALuint baseProp = property & ~kEax20DeferredBit;
    GUID propGuid{};
    std::memcpy(&propGuid, propertySetID, sizeof(GUID));
    const bool validSrc =
        dxca::openal::validateObjectId(source, kOpenAlVoiceBase, DXCA_OPENAL_VOICE_COUNT) &&
        gSources[source].allocated;
    if (oalGuidEq(propGuid, kEax20ListenerGuid)) {
      err = handleEaxListenerPropGet(baseProp, value, size);
    } else if (oalGuidEq(propGuid, kEax20BufferGuid)) {
      err = validSrc ? handleEaxBufferPropGet(gSources[source], baseProp, value, size)
                     : AL_INVALID_NAME;
    } else if (oalGuidEq(propGuid, kEax30ListenerGuid)) {
      err = readOalEax30ListenerProp(gEax30Committed, baseProp, value, size);
    } else if (oalGuidEq(propGuid, kEax30BufferGuid)) {
      err = validSrc ? handleEax30BufferPropGet(gSources[source], baseProp, value, size)
                     : AL_INVALID_NAME;
    } else if (oalGuidEq(propGuid, kEax40ContextGuid) || oalGuidEq(propGuid, kEax50ContextGuid)) {
      err = handleEax45ContextGet(oalGuidEq(propGuid, kEax50ContextGuid), baseProp, value, size);
    } else if (oalGuidEq(propGuid, kEax40SourceGuid) || oalGuidEq(propGuid, kEax50SourceGuid)) {
      err = validSrc ? handleEax45SourceGet(gSources[source], oalGuidEq(propGuid, kEax50SourceGuid),
                                            baseProp, value, size)
                     : AL_INVALID_NAME;
    } else {
      const uint32_t priIdx =
          resolveOalPrimaryFxSlotIdx(gEax45ContextCommitted.guidPrimaryFXSlotID);
      const uint32_t slotIdx = matchOalEax45SlotGuid(propGuid, priIdx);
      if (slotIdx < 4u) {
        err = handleEax45SlotGet(slotIdx, baseProp, value, size);
      }
    }
  }
  if (err != AL_NO_ERROR) {
    setAlError(err);
  }
  return err;
}

}  // extern "C"
