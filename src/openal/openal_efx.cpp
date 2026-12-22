// SPDX-License-Identifier: LGPL-2.1-or-later
// Layer 1: OpenAL ALC_EXT_EFX effects, filters, and auxiliary effect slots.
#include "openal_efx.hpp"

namespace dxca::openal::detail {

void pushEffectPacketLocked(ALuint eid, const EffectMeta& e) {
  DxcaCmdEfxEffectPayload p{};
  p.effectId = eid;
  switch (e.type) {
    case AL_EFFECT_REVERB:
    case AL_EFFECT_EAXREVERB: {
      const auto ir = dxca::efx_ir::sanitizeReverbIr(
          dxca::efx_ir::quantizeFiniteI64(e.density, 1000.0, 1000),
          dxca::efx_ir::quantizeFiniteI64(e.diffusion, 1000.0, 1000),
          dxca::efx_ir::quantizeFiniteI64(e.gain, 1000.0, 320),
          dxca::efx_ir::quantizeFiniteI64(e.gainHf, 1000.0, 890),
          dxca::efx_ir::quantizeFiniteI64(e.gainLf, 1000.0, 1000),
          dxca::efx_ir::quantizeFiniteI64(e.decayTime, 1000.0, 1490),
          dxca::efx_ir::quantizeFiniteI64(e.decayHfRatio, 1000.0, 830),
          dxca::efx_ir::quantizeFiniteI64(e.reflectionsGain, 1000.0, 50),
          dxca::efx_ir::quantizeFiniteI64(e.reflectionsDelay, 1.0e6, 7000),
          dxca::efx_ir::quantizeFiniteI64(e.lateReverbGain, 1000.0, 1260),
          dxca::efx_ir::quantizeFiniteI64(e.lateReverbDelay, 1.0e6, 11000),
          dxca::efx_ir::quantizeFiniteI64(e.airAbsorptionGainHf, 1000.0, 994),
          dxca::efx_ir::quantizeFiniteI64(e.roomRolloffFactor, 1000.0, 0),
          e.decayHfLimit ? 1u : 0u);
      p = dxca::efx_ir::packReverbPayload(
          eid, (e.type == AL_EFFECT_EAXREVERB) ? DXCA_EFX_EFFECT_EAXREVERB : DXCA_EFX_EFFECT_REVERB,
          ir);
      break;
    }
    case AL_EFFECT_ECHO: {
      const auto ir = dxca::efx_ir::sanitizeEchoIr(
          dxca::efx_ir::quantizeFiniteI64(e.echoDelay, 1.0e6, 100000),
          dxca::efx_ir::quantizeFiniteI64(e.echoLrDelay, 1.0e6, 100000),
          dxca::efx_ir::quantizeFiniteI64(e.echoDamping, 1000.0, 500),
          dxca::efx_ir::quantizeFiniteI64(e.echoFeedback, 1000.0, 500),
          dxca::efx_ir::quantizeFiniteI64(e.echoSpread, 1000.0, -1000), 1000);
      p = dxca::efx_ir::packEchoPayload(eid, ir);
      break;
    }
    case AL_EFFECT_CHORUS: {
      const auto ir = dxca::efx_ir::sanitizeModIr(
          false, e.chorusWaveform ? 1u : 0u, e.chorusPhase,
          dxca::efx_ir::quantizeFiniteI64(e.chorusRate, 1000.0, 1100),
          dxca::efx_ir::quantizeFiniteI64(e.chorusDepth, 1000.0, 100),
          dxca::efx_ir::quantizeFiniteI64(e.chorusFeedback, 1000.0, 250),
          dxca::efx_ir::quantizeFiniteI64(e.chorusDelay, 1.0e6, 16000), 1000);
      p = dxca::efx_ir::packModPayload(eid, false, ir);
      break;
    }
    case AL_EFFECT_FLANGER: {
      const auto ir = dxca::efx_ir::sanitizeModIr(
          true, e.flangerWaveform ? 1u : 0u, e.flangerPhase,
          dxca::efx_ir::quantizeFiniteI64(e.flangerRate, 1000.0, 270),
          dxca::efx_ir::quantizeFiniteI64(e.flangerDepth, 1000.0, 1000),
          dxca::efx_ir::quantizeFiniteI64(e.flangerFeedback, 1000.0, -500),
          dxca::efx_ir::quantizeFiniteI64(e.flangerDelay, 1.0e6, 2000), 1000);
      p = dxca::efx_ir::packModPayload(eid, true, ir);
      break;
    }
    case AL_EFFECT_DISTORTION: {
      const auto ir = dxca::efx_ir::sanitizeDistortionIr(
          dxca::efx_ir::quantizeFiniteI64(e.distEdge, 1000.0, 200),
          dxca::efx_ir::quantizeFiniteI64(e.distGain, 1000.0, 50),
          dxca::efx_ir::quantizeFiniteI64(e.distLowpassCutoff, 1.0, 8000),
          dxca::efx_ir::quantizeFiniteI64(e.distEqCenter, 1.0, 3600),
          dxca::efx_ir::quantizeFiniteI64(e.distEqBandwidth, 1.0, 3600));
      p = dxca::efx_ir::packDistortionPayload(eid, ir);
      break;
    }
    case AL_EFFECT_EQUALIZER: {
      const auto ir = dxca::efx_ir::sanitizeEqualizerIr(
          dxca::efx_ir::quantizeFiniteI64(e.eqLowGain, 1000.0, 1000),
          dxca::efx_ir::quantizeFiniteI64(e.eqLowCutoff, 1.0, 200),
          dxca::efx_ir::quantizeFiniteI64(e.eqMid1Gain, 1000.0, 1000),
          dxca::efx_ir::quantizeFiniteI64(e.eqMid1Center, 1.0, 500),
          dxca::efx_ir::quantizeFiniteI64(e.eqMid1Width, 1000.0, 1000),
          dxca::efx_ir::quantizeFiniteI64(e.eqMid2Gain, 1000.0, 1000),
          dxca::efx_ir::quantizeFiniteI64(e.eqMid2Center, 1.0, 3000),
          dxca::efx_ir::quantizeFiniteI64(e.eqMid2Width, 1000.0, 1000),
          dxca::efx_ir::quantizeFiniteI64(e.eqHighGain, 1000.0, 1000),
          dxca::efx_ir::quantizeFiniteI64(e.eqHighCutoff, 1.0, 6000));
      p = dxca::efx_ir::packEqualizerPayload(eid, ir);
      break;
    }
    case AL_EFFECT_COMPRESSOR: {
      const auto ir = dxca::efx_ir::sanitizeCompressorIr(e.compressorOnOff ? 1u : 0u, 10000, 200000,
                                                         -1200, 300, 1000);
      p = dxca::efx_ir::packCompressorPayload(eid, ir);
      break;
    }
    case AL_EFFECT_AUTOWAH: {
      const auto ir = dxca::efx_ir::sanitizeAutoWahIr(
          dxca::efx_ir::quantizeFiniteI64(e.autowahAttack, 1.0e6, 60000),
          dxca::efx_ir::quantizeFiniteI64(e.autowahRelease, 1.0e6, 60000),
          dxca::efx_ir::quantizeFiniteI64(e.autowahResonance, 100.0, 100000),
          dxca::efx_ir::quantizeFiniteI64(e.autowahPeakGain, 1.0e6, 11220000));
      p = dxca::efx_ir::packAutoWahPayload(eid, ir);
      break;
    }
    case AL_EFFECT_RING_MODULATOR: {
      const auto ir = dxca::efx_ir::sanitizeRingModIr(
          dxca::efx_ir::quantizeFiniteI64(e.ringModFreq, 1000.0, 440000),
          dxca::efx_ir::quantizeFiniteI64(e.ringModHighpassCutoff, 1.0, 800),
          static_cast<uint32_t>(std::max<ALint>(0, e.ringModWaveform)), 0u);
      p = dxca::efx_ir::packRingModPayload(eid, ir);
      break;
    }
    case AL_EFFECT_FREQUENCY_SHIFTER: {
      const auto ir = dxca::efx_ir::sanitizeFreqShifterIr(
          dxca::efx_ir::quantizeFiniteI64(e.freqShifterFreq, 1000.0, 0),
          static_cast<uint32_t>(std::max<ALint>(0, e.freqShifterLeftDir)),
          static_cast<uint32_t>(std::max<ALint>(0, e.freqShifterRightDir)));
      p = dxca::efx_ir::packFreqShifterPayload(eid, ir);
      break;
    }
    case AL_EFFECT_VOCAL_MORPHER: {
      const auto ir = dxca::efx_ir::sanitizeVocalMorphIr(
          static_cast<uint32_t>(std::max<ALint>(0, e.vocalMorpherPhonemeA)),
          static_cast<uint32_t>(std::max<ALint>(0, e.vocalMorpherPhonemeB)),
          static_cast<uint32_t>(std::max<ALint>(0, e.vocalMorpherWaveform)),
          dxca::efx_ir::quantizeFiniteI64(e.vocalMorpherRate, 1000.0, 1410));
      p = dxca::efx_ir::packVocalMorphPayload(eid, ir);
      break;
    }
    case AL_EFFECT_PITCH_SHIFTER: {
      const auto ir =
          dxca::efx_ir::sanitizePitchShiftIr(e.pitchShifterCoarseTune, e.pitchShifterFineTune);
      p = dxca::efx_ir::packPitchShiftPayload(eid, ir);
      break;
    }
    case AL_EFFECT_DEDICATED_LOW_FREQUENCY_EFFECT:
      p.effectType = DXCA_EFX_EFFECT_DEDICATED_LFE;
      p.gain = dxca::openal::sanitizeDedicatedGain(e.dedicatedGain);
      break;
    case AL_EFFECT_DEDICATED_DIALOGUE:
      p.effectType = DXCA_EFX_EFFECT_DEDICATED_DIALOGUE;
      p.gain = dxca::openal::sanitizeDedicatedGain(e.dedicatedGain);
      break;
    default:
      p.effectType = DXCA_EFX_EFFECT_NULL;
      break;
  }
  if (isCurrentContextLoopback()) {
    return;
  }
  winedxca_submit_packet(DXCA_CMD_EFX_EFFECT_SET, 0u, &p, sizeof(p), 1, nullptr);
}

void pushFilterPacketLocked(ALuint fid, const FilterMeta& f) {
  if (isCurrentContextLoopback()) {
    return;
  }
  DxcaCmdEfxFilterPayload p{};
  p.filterId = fid;
  switch (f.type) {
    case AL_FILTER_LOWPASS:
      p.filterType = DXCA_EFX_FILTER_LOWPASS;
      break;
    case AL_FILTER_HIGHPASS:
      p.filterType = DXCA_EFX_FILTER_HIGHPASS;
      break;
    case AL_FILTER_BANDPASS:
      p.filterType = DXCA_EFX_FILTER_BANDPASS;
      break;
    default:
      p.filterType = DXCA_EFX_FILTER_NULL;
      break;
  }
  p.gain = f.gain;
  p.gainHf = f.gainHf;
  p.gainLf = f.gainLf;
  winedxca_submit_packet(DXCA_CMD_EFX_FILTER_SET, 0u, &p, sizeof(p), 1, nullptr);
}

void pushSlotPacketLocked(ALuint slotId, const AuxSlotMeta& slot) {
  if (isCurrentContextLoopback()) {
    return;
  }
  DxcaCmdEfxSlotPayload p{};
  p.slotId = slotId;
  p.effectId = slot.effectId;
  p.gain = slot.gain;
  p.auxSendAuto = slot.auxSendAuto ? 1u : 0u;
  winedxca_submit_packet(DXCA_CMD_EFX_SLOT_SET, 0u, &p, sizeof(p), 1, nullptr);
}

}  // namespace dxca::openal::detail

using namespace dxca::openal::detail;

extern "C" {

void __cdecl alGenEffects(ALsizei n, ALuint* effects) {
  OalScopedLock oalLock;
  ALsizei avail = 0;
  for (uint32_t i = kOpenAlEffectBase; i < kOpenAlEffectEnd && avail < n; ++i) {
    if (!gEffects[i].allocated) ++avail;
  }
  const uint32_t gv = dxca::openal::validateGenCount(n, avail, effects != nullptr);
  if (gv == 1u) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  if (gv == 2u) {
    setAlError(AL_OUT_OF_MEMORY);
    return;
  }
  ALsizei found = 0;
  for (uint32_t i = kOpenAlEffectBase; i < kOpenAlEffectEnd && found < n; ++i) {
    if (!gEffects[i].allocated) {
      gEffects[i] = EffectMeta{};
      gEffects[i].allocated = true;
      effects[found++] = i;
    }
  }
}

void __cdecl alDeleteEffects(ALsizei n, const ALuint* effects) {
  const uint32_t bv = dxca::openal::validateBatchCount(n, effects != nullptr);
  if (bv == 2u) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  if (bv == 1u) {
    return;
  }
  OalScopedLock oalLock;
  for (ALsizei i = 0; i < n; ++i) {
    const ALuint eid = effects[i];
    if (eid == 0u) {
      continue;
    }
    const bool inRange =
        dxca::openal::validateObjectId(eid, kOpenAlEffectBase, DXCA_OPENAL_EFFECT_COUNT);
    bool inUse = false;
    for (uint32_t s = kOpenAlAuxSlotBase; s < kOpenAlAuxSlotEnd && !inUse; ++s) {
      if (gAuxSlots[s].allocated && gAuxSlots[s].effectId == eid) inUse = true;
    }
    const uint32_t dv =
        dxca::openal::validateDeleteResource(eid, kOpenAlEffectBase, DXCA_OPENAL_EFFECT_COUNT,
                                             inRange ? gEffects[eid].allocated : false, inUse);
    if (dv == 1u) {
      setAlError(AL_INVALID_NAME);
      return;
    }
    if (dv == 2u) {
      setAlError(AL_INVALID_OPERATION);
      return;
    }
    for (ALsizei j = 0; j < i; ++j) {
      if (effects[j] == eid) {
        setAlError(AL_INVALID_NAME);
        return;
      }
    }
  }
  for (ALsizei i = 0; i < n; ++i) {
    const ALuint eid = effects[i];
    if (eid == 0u || !gEffects[eid].allocated) {
      continue;
    }
    gEffects[eid] = EffectMeta{};
    pushEffectPacketLocked(eid, gEffects[eid]);
  }
}

ALboolean __cdecl alIsEffect(ALuint effect) {
  OalScopedLock oalLock;
  return (dxca::openal::validateObjectId(effect, kOpenAlEffectBase, DXCA_OPENAL_EFFECT_COUNT) &&
          gEffects[effect].allocated)
             ? AL_TRUE
             : AL_FALSE;
}

void __cdecl alEffecti(ALuint effect, ALenum param, ALint iValue) {
  OalScopedLock oalLock;
  if (!dxca::openal::validateObjectId(effect, kOpenAlEffectBase, DXCA_OPENAL_EFFECT_COUNT) ||
      !gEffects[effect].allocated) {
    setAlError(AL_INVALID_NAME);
    return;
  }
  EffectMeta& e = gEffects[effect];
  if (param == AL_EFFECT_TYPE) {
    if (!dxca::openal::validateEffectType(static_cast<uint32_t>(iValue))) {
      setAlError(AL_INVALID_VALUE);
      return;
    }
    e = EffectMeta{};
    e.allocated = true;
    e.type = iValue;
    pushEffectPacketLocked(effect, e);
    return;
  }
  const auto ev = dxca::openal::validateEffectIntParam(static_cast<uint32_t>(e.type),
                                                       static_cast<uint32_t>(param), iValue);
  if (ev.code == 1u) {
    setAlError(AL_INVALID_ENUM);
    return;
  }
  if (ev.code == 2u) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  const ALint v = static_cast<ALint>(ev.clampedVal);
  if ((e.type == AL_EFFECT_REVERB && param == AL_REVERB_DECAY_HFLIMIT) ||
      (e.type == AL_EFFECT_EAXREVERB && param == AL_EAXREVERB_DECAY_HFLIMIT)) {
    e.decayHfLimit = v ? AL_TRUE : AL_FALSE;
  } else if (e.type == AL_EFFECT_CHORUS && param == AL_CHORUS_WAVEFORM) {
    e.chorusWaveform = v;
  } else if (e.type == AL_EFFECT_CHORUS && param == AL_CHORUS_PHASE) {
    e.chorusPhase = v;
  } else if (e.type == AL_EFFECT_FLANGER && param == AL_FLANGER_WAVEFORM) {
    e.flangerWaveform = v;
  } else if (e.type == AL_EFFECT_FLANGER && param == AL_FLANGER_PHASE) {
    e.flangerPhase = v;
  } else if (e.type == AL_EFFECT_RING_MODULATOR && param == AL_RING_MODULATOR_WAVEFORM) {
    e.ringModWaveform = v;
  } else if (e.type == AL_EFFECT_COMPRESSOR && param == AL_COMPRESSOR_ONOFF) {
    e.compressorOnOff = v;
  } else if (e.type == AL_EFFECT_FREQUENCY_SHIFTER &&
             param == AL_FREQUENCY_SHIFTER_LEFT_DIRECTION) {
    e.freqShifterLeftDir = v;
  } else if (e.type == AL_EFFECT_FREQUENCY_SHIFTER &&
             param == AL_FREQUENCY_SHIFTER_RIGHT_DIRECTION) {
    e.freqShifterRightDir = v;
  } else if (e.type == AL_EFFECT_VOCAL_MORPHER && param == AL_VOCAL_MORPHER_PHONEMEA) {
    e.vocalMorpherPhonemeA = v;
  } else if (e.type == AL_EFFECT_VOCAL_MORPHER &&
             param == AL_VOCAL_MORPHER_PHONEMEA_COARSE_TUNING) {
    e.vocalMorpherPhonemeACoarse = v;
  } else if (e.type == AL_EFFECT_VOCAL_MORPHER && param == AL_VOCAL_MORPHER_PHONEMEB) {
    e.vocalMorpherPhonemeB = v;
  } else if (e.type == AL_EFFECT_VOCAL_MORPHER &&
             param == AL_VOCAL_MORPHER_PHONEMEB_COARSE_TUNING) {
    e.vocalMorpherPhonemeBCoarse = v;
  } else if (e.type == AL_EFFECT_VOCAL_MORPHER && param == AL_VOCAL_MORPHER_WAVEFORM) {
    e.vocalMorpherWaveform = v;
  } else if (e.type == AL_EFFECT_PITCH_SHIFTER && param == AL_PITCH_SHIFTER_COARSE_TUNE) {
    e.pitchShifterCoarseTune = v;
  } else if (e.type == AL_EFFECT_PITCH_SHIFTER && param == AL_PITCH_SHIFTER_FINE_TUNE) {
    e.pitchShifterFineTune = v;
  }
  pushEffectPacketLocked(effect, e);
}

void __cdecl alEffectiv(ALuint effect, ALenum param, const ALint* piValues) {
  if (!piValues) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  alEffecti(effect, param, piValues[0]);
}

void __cdecl alEffectf(ALuint effect, ALenum param, ALfloat flValue) {
  OalScopedLock oalLock;
  if (!dxca::openal::validateObjectId(effect, kOpenAlEffectBase, DXCA_OPENAL_EFFECT_COUNT) ||
      !gEffects[effect].allocated) {
    setAlError(AL_INVALID_NAME);
    return;
  }
  EffectMeta& e = gEffects[effect];
  const uint32_t fv = dxca::openal::validateEffectFloatParam(static_cast<uint32_t>(e.type),
                                                             static_cast<uint32_t>(param), flValue);
  if (fv == 1u) {
    setAlError(AL_INVALID_ENUM);
    return;
  }
  if (fv == 2u) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  if (e.type == AL_EFFECT_REVERB) {
    switch (param) {
      case AL_REVERB_DENSITY:
        e.density = flValue;
        break;
      case AL_REVERB_DIFFUSION:
        e.diffusion = flValue;
        break;
      case AL_REVERB_GAIN:
        e.gain = flValue;
        break;
      case AL_REVERB_GAINHF:
        e.gainHf = flValue;
        break;
      case AL_REVERB_DECAY_TIME:
        e.decayTime = flValue;
        break;
      case AL_REVERB_DECAY_HFRATIO:
        e.decayHfRatio = flValue;
        break;
      case AL_REVERB_REFLECTIONS_GAIN:
        e.reflectionsGain = flValue;
        break;
      case AL_REVERB_REFLECTIONS_DELAY:
        e.reflectionsDelay = flValue;
        break;
      case AL_REVERB_LATE_REVERB_GAIN:
        e.lateReverbGain = flValue;
        break;
      case AL_REVERB_LATE_REVERB_DELAY:
        e.lateReverbDelay = flValue;
        break;
      case AL_REVERB_AIR_ABSORPTION_GAINHF:
        e.airAbsorptionGainHf = flValue;
        break;
      case AL_REVERB_ROOM_ROLLOFF_FACTOR:
        e.roomRolloffFactor = flValue;
        break;
      default:
        setAlError(AL_INVALID_ENUM);
        return;
    }
  } else if (e.type == AL_EFFECT_EAXREVERB) {
    switch (param) {
      case AL_EAXREVERB_DENSITY:
        e.density = flValue;
        break;
      case AL_EAXREVERB_DIFFUSION:
        e.diffusion = flValue;
        break;
      case AL_EAXREVERB_GAIN:
        e.gain = flValue;
        break;
      case AL_EAXREVERB_GAINHF:
        e.gainHf = flValue;
        break;
      case AL_EAXREVERB_GAINLF:
        e.gainLf = flValue;
        break;
      case AL_EAXREVERB_DECAY_TIME:
        e.decayTime = flValue;
        break;
      case AL_EAXREVERB_DECAY_HFRATIO:
        e.decayHfRatio = flValue;
        break;
      case AL_EAXREVERB_DECAY_LFRATIO:
        e.decayLfRatio = flValue;
        break;
      case AL_EAXREVERB_REFLECTIONS_GAIN:
        e.reflectionsGain = flValue;
        break;
      case AL_EAXREVERB_REFLECTIONS_DELAY:
        e.reflectionsDelay = flValue;
        break;
      case AL_EAXREVERB_LATE_REVERB_GAIN:
        e.lateReverbGain = flValue;
        break;
      case AL_EAXREVERB_LATE_REVERB_DELAY:
        e.lateReverbDelay = flValue;
        break;
      case AL_EAXREVERB_ECHO_TIME:
        e.echoTime = flValue;
        break;
      case AL_EAXREVERB_ECHO_DEPTH:
        e.echoDepth = flValue;
        break;
      case AL_EAXREVERB_MODULATION_TIME:
        e.modTime = flValue;
        break;
      case AL_EAXREVERB_MODULATION_DEPTH:
        e.modDepth = flValue;
        break;
      case AL_EAXREVERB_AIR_ABSORPTION_GAINHF:
        e.airAbsorptionGainHf = flValue;
        break;
      case AL_EAXREVERB_HFREFERENCE:
        e.hfReference = flValue;
        break;
      case AL_EAXREVERB_LFREFERENCE:
        e.lfReference = flValue;
        break;
      case AL_EAXREVERB_ROOM_ROLLOFF_FACTOR:
        e.roomRolloffFactor = flValue;
        break;
      default:
        setAlError(AL_INVALID_ENUM);
        return;
    }
  } else if (e.type == AL_EFFECT_ECHO) {
    switch (param) {
      case AL_ECHO_DELAY:
        e.echoDelay = flValue;
        break;
      case AL_ECHO_LRDELAY:
        e.echoLrDelay = flValue;
        break;
      case AL_ECHO_DAMPING:
        e.echoDamping = flValue;
        break;
      case AL_ECHO_FEEDBACK:
        e.echoFeedback = flValue;
        break;
      case AL_ECHO_SPREAD:
        e.echoSpread = flValue;
        break;
      default:
        setAlError(AL_INVALID_ENUM);
        return;
    }
  } else if (e.type == AL_EFFECT_CHORUS) {
    switch (param) {
      case AL_CHORUS_RATE:
        e.chorusRate = flValue;
        break;
      case AL_CHORUS_DEPTH:
        e.chorusDepth = flValue;
        break;
      case AL_CHORUS_FEEDBACK:
        e.chorusFeedback = flValue;
        break;
      case AL_CHORUS_DELAY:
        e.chorusDelay = flValue;
        break;
      default:
        setAlError(AL_INVALID_ENUM);
        return;
    }
  } else if (e.type == AL_EFFECT_FLANGER) {
    switch (param) {
      case AL_FLANGER_RATE:
        e.flangerRate = flValue;
        break;
      case AL_FLANGER_DEPTH:
        e.flangerDepth = flValue;
        break;
      case AL_FLANGER_FEEDBACK:
        e.flangerFeedback = flValue;
        break;
      case AL_FLANGER_DELAY:
        e.flangerDelay = flValue;
        break;
      default:
        setAlError(AL_INVALID_ENUM);
        return;
    }
  } else if (e.type == AL_EFFECT_DISTORTION) {
    switch (param) {
      case AL_DISTORTION_EDGE:
        e.distEdge = flValue;
        break;
      case AL_DISTORTION_GAIN:
        e.distGain = flValue;
        break;
      case AL_DISTORTION_LOWPASS_CUTOFF:
        e.distLowpassCutoff = flValue;
        break;
      case AL_DISTORTION_EQCENTER:
        e.distEqCenter = flValue;
        break;
      case AL_DISTORTION_EQBANDWIDTH:
        e.distEqBandwidth = flValue;
        break;
      default:
        setAlError(AL_INVALID_ENUM);
        return;
    }
  } else if (e.type == AL_EFFECT_EQUALIZER) {
    switch (param) {
      case AL_EQUALIZER_LOW_GAIN:
        e.eqLowGain = flValue;
        break;
      case AL_EQUALIZER_LOW_CUTOFF:
        e.eqLowCutoff = flValue;
        break;
      case AL_EQUALIZER_MID1_GAIN:
        e.eqMid1Gain = flValue;
        break;
      case AL_EQUALIZER_MID1_CENTER:
        e.eqMid1Center = flValue;
        break;
      case AL_EQUALIZER_MID1_WIDTH:
        e.eqMid1Width = flValue;
        break;
      case AL_EQUALIZER_MID2_GAIN:
        e.eqMid2Gain = flValue;
        break;
      case AL_EQUALIZER_MID2_CENTER:
        e.eqMid2Center = flValue;
        break;
      case AL_EQUALIZER_MID2_WIDTH:
        e.eqMid2Width = flValue;
        break;
      case AL_EQUALIZER_HIGH_GAIN:
        e.eqHighGain = flValue;
        break;
      case AL_EQUALIZER_HIGH_CUTOFF:
        e.eqHighCutoff = flValue;
        break;
      default:
        setAlError(AL_INVALID_ENUM);
        return;
    }
  } else if (e.type == AL_EFFECT_AUTOWAH) {
    switch (param) {
      case AL_AUTOWAH_ATTACK_TIME:
        e.autowahAttack = flValue;
        break;
      case AL_AUTOWAH_RELEASE_TIME:
        e.autowahRelease = flValue;
        break;
      case AL_AUTOWAH_RESONANCE:
        e.autowahResonance = flValue;
        break;
      case AL_AUTOWAH_PEAK_GAIN:
        e.autowahPeakGain = flValue;
        break;
      default:
        setAlError(AL_INVALID_ENUM);
        return;
    }
  } else if (e.type == AL_EFFECT_RING_MODULATOR) {
    switch (param) {
      case AL_RING_MODULATOR_FREQUENCY:
        e.ringModFreq = flValue;
        break;
      case AL_RING_MODULATOR_HIGHPASS_CUTOFF:
        e.ringModHighpassCutoff = flValue;
        break;
      default:
        setAlError(AL_INVALID_ENUM);
        return;
    }
  } else if (e.type == AL_EFFECT_FREQUENCY_SHIFTER && param == AL_FREQUENCY_SHIFTER_FREQUENCY) {
    e.freqShifterFreq = flValue;
  } else if (e.type == AL_EFFECT_VOCAL_MORPHER && param == AL_VOCAL_MORPHER_RATE) {
    e.vocalMorpherRate = flValue;
  } else if ((e.type == AL_EFFECT_DEDICATED_LOW_FREQUENCY_EFFECT ||
              e.type == AL_EFFECT_DEDICATED_DIALOGUE) &&
             param == AL_DEDICATED_GAIN) {
    e.dedicatedGain = flValue;
  } else {
    setAlError(AL_INVALID_ENUM);
    return;
  }
  pushEffectPacketLocked(effect, e);
}

void __cdecl alEffectfv(ALuint effect, ALenum param, const ALfloat* pflValues) {
  if (!pflValues) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  {
    OalScopedLock oalLock;
    if (!dxca::openal::validateObjectId(effect, kOpenAlEffectBase, DXCA_OPENAL_EFFECT_COUNT) ||
        !gEffects[effect].allocated) {
      setAlError(AL_INVALID_NAME);
      return;
    }
    EffectMeta& e = gEffects[effect];
    if (e.type == AL_EFFECT_EAXREVERB &&
        (param == AL_EAXREVERB_REFLECTIONS_PAN || param == AL_EAXREVERB_LATE_REVERB_PAN)) {
      if (!std::isfinite(pflValues[0]) || !std::isfinite(pflValues[1]) ||
          !std::isfinite(pflValues[2])) {
        setAlError(AL_INVALID_VALUE);
        return;
      }
      float* dst = (param == AL_EAXREVERB_REFLECTIONS_PAN) ? e.reflectionsPan : e.lateReverbPan;
      std::memcpy(dst, pflValues, sizeof(float) * 3u);
      pushEffectPacketLocked(effect, e);
      return;
    }
  }
  alEffectf(effect, param, pflValues[0]);
}

void __cdecl alGetEffecti(ALuint effect, ALenum param, ALint* piValue) {
  if (!piValue) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  EffectMeta e{};
  {
    OalScopedLock oalLock;
    if (!dxca::openal::validateObjectId(effect, kOpenAlEffectBase, DXCA_OPENAL_EFFECT_COUNT) ||
        !gEffects[effect].allocated) {
      setAlError(AL_INVALID_NAME);
      return;
    }
    e = gEffects[effect];
  }
  if (param == AL_EFFECT_TYPE) {
    *piValue = e.type;
  } else if ((e.type == AL_EFFECT_REVERB && param == AL_REVERB_DECAY_HFLIMIT) ||
             (e.type == AL_EFFECT_EAXREVERB && param == AL_EAXREVERB_DECAY_HFLIMIT)) {
    *piValue = e.decayHfLimit;
  } else if (e.type == AL_EFFECT_CHORUS && param == AL_CHORUS_WAVEFORM) {
    *piValue = e.chorusWaveform;
  } else if (e.type == AL_EFFECT_CHORUS && param == AL_CHORUS_PHASE) {
    *piValue = e.chorusPhase;
  } else if (e.type == AL_EFFECT_FLANGER && param == AL_FLANGER_WAVEFORM) {
    *piValue = e.flangerWaveform;
  } else if (e.type == AL_EFFECT_FLANGER && param == AL_FLANGER_PHASE) {
    *piValue = e.flangerPhase;
  } else if (e.type == AL_EFFECT_RING_MODULATOR && param == AL_RING_MODULATOR_WAVEFORM) {
    *piValue = e.ringModWaveform;
  } else if (e.type == AL_EFFECT_COMPRESSOR && param == AL_COMPRESSOR_ONOFF) {
    *piValue = e.compressorOnOff;
  } else if (e.type == AL_EFFECT_FREQUENCY_SHIFTER &&
             param == AL_FREQUENCY_SHIFTER_LEFT_DIRECTION) {
    *piValue = e.freqShifterLeftDir;
  } else if (e.type == AL_EFFECT_FREQUENCY_SHIFTER &&
             param == AL_FREQUENCY_SHIFTER_RIGHT_DIRECTION) {
    *piValue = e.freqShifterRightDir;
  } else if (e.type == AL_EFFECT_VOCAL_MORPHER && param == AL_VOCAL_MORPHER_PHONEMEA) {
    *piValue = e.vocalMorpherPhonemeA;
  } else if (e.type == AL_EFFECT_VOCAL_MORPHER &&
             param == AL_VOCAL_MORPHER_PHONEMEA_COARSE_TUNING) {
    *piValue = e.vocalMorpherPhonemeACoarse;
  } else if (e.type == AL_EFFECT_VOCAL_MORPHER && param == AL_VOCAL_MORPHER_PHONEMEB) {
    *piValue = e.vocalMorpherPhonemeB;
  } else if (e.type == AL_EFFECT_VOCAL_MORPHER &&
             param == AL_VOCAL_MORPHER_PHONEMEB_COARSE_TUNING) {
    *piValue = e.vocalMorpherPhonemeBCoarse;
  } else if (e.type == AL_EFFECT_VOCAL_MORPHER && param == AL_VOCAL_MORPHER_WAVEFORM) {
    *piValue = e.vocalMorpherWaveform;
  } else if (e.type == AL_EFFECT_PITCH_SHIFTER && param == AL_PITCH_SHIFTER_COARSE_TUNE) {
    *piValue = e.pitchShifterCoarseTune;
  } else if (e.type == AL_EFFECT_PITCH_SHIFTER && param == AL_PITCH_SHIFTER_FINE_TUNE) {
    *piValue = e.pitchShifterFineTune;
  } else {
    setAlError(AL_INVALID_ENUM);
  }
}

void __cdecl alGetEffectiv(ALuint effect, ALenum param, ALint* piValues) {
  alGetEffecti(effect, param, piValues);
}

void __cdecl alGetEffectf(ALuint effect, ALenum param, ALfloat* pflValue) {
  if (!pflValue) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  EffectMeta e{};
  {
    OalScopedLock oalLock;
    if (!dxca::openal::validateObjectId(effect, kOpenAlEffectBase, DXCA_OPENAL_EFFECT_COUNT) ||
        !gEffects[effect].allocated) {
      setAlError(AL_INVALID_NAME);
      return;
    }
    e = gEffects[effect];
  }
  if (e.type == AL_EFFECT_REVERB) {
    switch (param) {
      case AL_REVERB_DENSITY:
        *pflValue = e.density;
        return;
      case AL_REVERB_DIFFUSION:
        *pflValue = e.diffusion;
        return;
      case AL_REVERB_GAIN:
        *pflValue = e.gain;
        return;
      case AL_REVERB_GAINHF:
        *pflValue = e.gainHf;
        return;
      case AL_REVERB_DECAY_TIME:
        *pflValue = e.decayTime;
        return;
      case AL_REVERB_DECAY_HFRATIO:
        *pflValue = e.decayHfRatio;
        return;
      case AL_REVERB_REFLECTIONS_GAIN:
        *pflValue = e.reflectionsGain;
        return;
      case AL_REVERB_REFLECTIONS_DELAY:
        *pflValue = e.reflectionsDelay;
        return;
      case AL_REVERB_LATE_REVERB_GAIN:
        *pflValue = e.lateReverbGain;
        return;
      case AL_REVERB_LATE_REVERB_DELAY:
        *pflValue = e.lateReverbDelay;
        return;
      case AL_REVERB_AIR_ABSORPTION_GAINHF:
        *pflValue = e.airAbsorptionGainHf;
        return;
      case AL_REVERB_ROOM_ROLLOFF_FACTOR:
        *pflValue = e.roomRolloffFactor;
        return;
      default:
        break;
    }
  } else if (e.type == AL_EFFECT_EAXREVERB) {
    switch (param) {
      case AL_EAXREVERB_DENSITY:
        *pflValue = e.density;
        return;
      case AL_EAXREVERB_DIFFUSION:
        *pflValue = e.diffusion;
        return;
      case AL_EAXREVERB_GAIN:
        *pflValue = e.gain;
        return;
      case AL_EAXREVERB_GAINHF:
        *pflValue = e.gainHf;
        return;
      case AL_EAXREVERB_GAINLF:
        *pflValue = e.gainLf;
        return;
      case AL_EAXREVERB_DECAY_TIME:
        *pflValue = e.decayTime;
        return;
      case AL_EAXREVERB_DECAY_HFRATIO:
        *pflValue = e.decayHfRatio;
        return;
      case AL_EAXREVERB_DECAY_LFRATIO:
        *pflValue = e.decayLfRatio;
        return;
      case AL_EAXREVERB_REFLECTIONS_GAIN:
        *pflValue = e.reflectionsGain;
        return;
      case AL_EAXREVERB_REFLECTIONS_DELAY:
        *pflValue = e.reflectionsDelay;
        return;
      case AL_EAXREVERB_LATE_REVERB_GAIN:
        *pflValue = e.lateReverbGain;
        return;
      case AL_EAXREVERB_LATE_REVERB_DELAY:
        *pflValue = e.lateReverbDelay;
        return;
      case AL_EAXREVERB_ECHO_TIME:
        *pflValue = e.echoTime;
        return;
      case AL_EAXREVERB_ECHO_DEPTH:
        *pflValue = e.echoDepth;
        return;
      case AL_EAXREVERB_MODULATION_TIME:
        *pflValue = e.modTime;
        return;
      case AL_EAXREVERB_MODULATION_DEPTH:
        *pflValue = e.modDepth;
        return;
      case AL_EAXREVERB_AIR_ABSORPTION_GAINHF:
        *pflValue = e.airAbsorptionGainHf;
        return;
      case AL_EAXREVERB_HFREFERENCE:
        *pflValue = e.hfReference;
        return;
      case AL_EAXREVERB_LFREFERENCE:
        *pflValue = e.lfReference;
        return;
      case AL_EAXREVERB_ROOM_ROLLOFF_FACTOR:
        *pflValue = e.roomRolloffFactor;
        return;
      default:
        break;
    }
  } else if (e.type == AL_EFFECT_ECHO) {
    switch (param) {
      case AL_ECHO_DELAY:
        *pflValue = e.echoDelay;
        return;
      case AL_ECHO_LRDELAY:
        *pflValue = e.echoLrDelay;
        return;
      case AL_ECHO_DAMPING:
        *pflValue = e.echoDamping;
        return;
      case AL_ECHO_FEEDBACK:
        *pflValue = e.echoFeedback;
        return;
      case AL_ECHO_SPREAD:
        *pflValue = e.echoSpread;
        return;
      default:
        break;
    }
  } else if (e.type == AL_EFFECT_CHORUS) {
    switch (param) {
      case AL_CHORUS_RATE:
        *pflValue = e.chorusRate;
        return;
      case AL_CHORUS_DEPTH:
        *pflValue = e.chorusDepth;
        return;
      case AL_CHORUS_FEEDBACK:
        *pflValue = e.chorusFeedback;
        return;
      case AL_CHORUS_DELAY:
        *pflValue = e.chorusDelay;
        return;
      default:
        break;
    }
  } else if (e.type == AL_EFFECT_FLANGER) {
    switch (param) {
      case AL_FLANGER_RATE:
        *pflValue = e.flangerRate;
        return;
      case AL_FLANGER_DEPTH:
        *pflValue = e.flangerDepth;
        return;
      case AL_FLANGER_FEEDBACK:
        *pflValue = e.flangerFeedback;
        return;
      case AL_FLANGER_DELAY:
        *pflValue = e.flangerDelay;
        return;
      default:
        break;
    }
  } else if (e.type == AL_EFFECT_DISTORTION) {
    switch (param) {
      case AL_DISTORTION_EDGE:
        *pflValue = e.distEdge;
        return;
      case AL_DISTORTION_GAIN:
        *pflValue = e.distGain;
        return;
      case AL_DISTORTION_LOWPASS_CUTOFF:
        *pflValue = e.distLowpassCutoff;
        return;
      case AL_DISTORTION_EQCENTER:
        *pflValue = e.distEqCenter;
        return;
      case AL_DISTORTION_EQBANDWIDTH:
        *pflValue = e.distEqBandwidth;
        return;
      default:
        break;
    }
  } else if (e.type == AL_EFFECT_EQUALIZER) {
    switch (param) {
      case AL_EQUALIZER_LOW_GAIN:
        *pflValue = e.eqLowGain;
        return;
      case AL_EQUALIZER_LOW_CUTOFF:
        *pflValue = e.eqLowCutoff;
        return;
      case AL_EQUALIZER_MID1_GAIN:
        *pflValue = e.eqMid1Gain;
        return;
      case AL_EQUALIZER_MID1_CENTER:
        *pflValue = e.eqMid1Center;
        return;
      case AL_EQUALIZER_MID1_WIDTH:
        *pflValue = e.eqMid1Width;
        return;
      case AL_EQUALIZER_MID2_GAIN:
        *pflValue = e.eqMid2Gain;
        return;
      case AL_EQUALIZER_MID2_CENTER:
        *pflValue = e.eqMid2Center;
        return;
      case AL_EQUALIZER_MID2_WIDTH:
        *pflValue = e.eqMid2Width;
        return;
      case AL_EQUALIZER_HIGH_GAIN:
        *pflValue = e.eqHighGain;
        return;
      case AL_EQUALIZER_HIGH_CUTOFF:
        *pflValue = e.eqHighCutoff;
        return;
      default:
        break;
    }
  } else if (e.type == AL_EFFECT_AUTOWAH) {
    switch (param) {
      case AL_AUTOWAH_ATTACK_TIME:
        *pflValue = e.autowahAttack;
        return;
      case AL_AUTOWAH_RELEASE_TIME:
        *pflValue = e.autowahRelease;
        return;
      case AL_AUTOWAH_RESONANCE:
        *pflValue = e.autowahResonance;
        return;
      case AL_AUTOWAH_PEAK_GAIN:
        *pflValue = e.autowahPeakGain;
        return;
      default:
        break;
    }
  } else if (e.type == AL_EFFECT_RING_MODULATOR) {
    switch (param) {
      case AL_RING_MODULATOR_FREQUENCY:
        *pflValue = e.ringModFreq;
        return;
      case AL_RING_MODULATOR_HIGHPASS_CUTOFF:
        *pflValue = e.ringModHighpassCutoff;
        return;
      default:
        break;
    }
  } else if (e.type == AL_EFFECT_FREQUENCY_SHIFTER && param == AL_FREQUENCY_SHIFTER_FREQUENCY) {
    *pflValue = e.freqShifterFreq;
    return;
  } else if (e.type == AL_EFFECT_VOCAL_MORPHER && param == AL_VOCAL_MORPHER_RATE) {
    *pflValue = e.vocalMorpherRate;
    return;
  } else if ((e.type == AL_EFFECT_DEDICATED_LOW_FREQUENCY_EFFECT ||
              e.type == AL_EFFECT_DEDICATED_DIALOGUE) &&
             param == AL_DEDICATED_GAIN) {
    *pflValue = e.dedicatedGain;
    return;
  }
  setAlError(AL_INVALID_ENUM);
}

void __cdecl alGetEffectfv(ALuint effect, ALenum param, ALfloat* pflValues) {
  if (!pflValues) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  EffectMeta e{};
  {
    OalScopedLock oalLock;
    if (!dxca::openal::validateObjectId(effect, kOpenAlEffectBase, DXCA_OPENAL_EFFECT_COUNT) ||
        !gEffects[effect].allocated) {
      setAlError(AL_INVALID_NAME);
      return;
    }
    e = gEffects[effect];
  }
  if (e.type == AL_EFFECT_EAXREVERB && param == AL_EAXREVERB_REFLECTIONS_PAN) {
    std::memcpy(pflValues, e.reflectionsPan, sizeof(e.reflectionsPan));
    return;
  }
  if (e.type == AL_EFFECT_EAXREVERB && param == AL_EAXREVERB_LATE_REVERB_PAN) {
    std::memcpy(pflValues, e.lateReverbPan, sizeof(e.lateReverbPan));
    return;
  }
  alGetEffectf(effect, param, pflValues);
}

void __cdecl alGenFilters(ALsizei n, ALuint* filters) {
  OalScopedLock oalLock;
  ALsizei avail = 0;
  for (uint32_t i = kOpenAlFilterBase; i < kOpenAlFilterEnd && avail < n; ++i) {
    if (!gFilters[i].allocated) ++avail;
  }
  const uint32_t gv = dxca::openal::validateGenCount(n, avail, filters != nullptr);
  if (gv == 1u) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  if (gv == 2u) {
    setAlError(AL_OUT_OF_MEMORY);
    return;
  }
  ALsizei found = 0;
  for (uint32_t i = kOpenAlFilterBase; i < kOpenAlFilterEnd && found < n; ++i) {
    if (!gFilters[i].allocated) {
      gFilters[i] = FilterMeta{};
      gFilters[i].allocated = true;
      filters[found++] = i;
    }
  }
}

void __cdecl alDeleteFilters(ALsizei n, const ALuint* filters) {
  const uint32_t bv = dxca::openal::validateBatchCount(n, filters != nullptr);
  if (bv == 2u) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  if (bv == 1u) {
    return;
  }
  OalScopedLock oalLock;
  for (ALsizei i = 0; i < n; ++i) {
    const ALuint fid = filters[i];
    if (fid == 0u) continue;
    const bool inRange =
        dxca::openal::validateObjectId(fid, kOpenAlFilterBase, DXCA_OPENAL_FILTER_COUNT);
    bool inUse = false;
    for (uint32_t s = kOpenAlVoiceBase; s < kOpenAlVoiceBase + DXCA_OPENAL_VOICE_COUNT && !inUse;
         ++s) {
      if (!gSources[s].allocated) continue;
      if (gSources[s].directFilterId == fid) inUse = true;
      for (uint32_t k = 0u; k < kMaxAuxSends && !inUse; ++k) {
        if (gSources[s].auxFilterId[k] == fid) inUse = true;
      }
    }
    const uint32_t dv =
        dxca::openal::validateDeleteResource(fid, kOpenAlFilterBase, DXCA_OPENAL_FILTER_COUNT,
                                             inRange ? gFilters[fid].allocated : false, inUse);
    if (dv == 1u) {
      setAlError(AL_INVALID_NAME);
      return;
    }
    if (dv == 2u) {
      setAlError(AL_INVALID_OPERATION);
      return;
    }
    for (ALsizei j = 0; j < i; ++j) {
      if (filters[j] == fid) {
        setAlError(AL_INVALID_NAME);
        return;
      }
    }
  }
  for (ALsizei i = 0; i < n; ++i) {
    const ALuint fid = filters[i];
    if (fid == 0u || !gFilters[fid].allocated) continue;
    gFilters[fid] = FilterMeta{};
    pushFilterPacketLocked(fid, gFilters[fid]);
  }
}

ALboolean __cdecl alIsFilter(ALuint filter) {
  OalScopedLock oalLock;
  return (dxca::openal::validateObjectId(filter, kOpenAlFilterBase, DXCA_OPENAL_FILTER_COUNT) &&
          gFilters[filter].allocated)
             ? AL_TRUE
             : AL_FALSE;
}

void __cdecl alFilteri(ALuint filter, ALenum param, ALint iValue) {
  OalScopedLock oalLock;
  if (!dxca::openal::validateObjectId(filter, kOpenAlFilterBase, DXCA_OPENAL_FILTER_COUNT) ||
      !gFilters[filter].allocated) {
    setAlError(AL_INVALID_NAME);
    return;
  }
  if (param != AL_FILTER_TYPE) {
    setAlError(AL_INVALID_ENUM);
    return;
  }
  if (!dxca::openal::validateFilterType(static_cast<uint32_t>(iValue))) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  gFilters[filter] = FilterMeta{};
  gFilters[filter].allocated = true;
  gFilters[filter].type = iValue;
  pushFilterPacketLocked(filter, gFilters[filter]);
}

void __cdecl alFilteriv(ALuint filter, ALenum param, const ALint* piValues) {
  if (!piValues) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  alFilteri(filter, param, piValues[0]);
}

void __cdecl alFilterf(ALuint filter, ALenum param, ALfloat flValue) {
  OalScopedLock oalLock;
  if (!dxca::openal::validateObjectId(filter, kOpenAlFilterBase, DXCA_OPENAL_FILTER_COUNT) ||
      !gFilters[filter].allocated) {
    setAlError(AL_INVALID_NAME);
    return;
  }
  FilterMeta& f = gFilters[filter];
  const uint32_t fv = dxca::openal::validateFilterParam(static_cast<uint32_t>(f.type),
                                                        static_cast<uint32_t>(param), flValue);
  if (fv == 1u) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  if (fv == 2u) {
    setAlError(AL_INVALID_ENUM);
    return;
  }
  if (param == AL_LOWPASS_GAIN) {
    f.gain = flValue;
  } else if ((f.type == AL_FILTER_LOWPASS && param == AL_LOWPASS_GAINHF) ||
             (f.type == AL_FILTER_BANDPASS && param == AL_BANDPASS_GAINHF)) {
    f.gainHf = flValue;
  } else if ((f.type == AL_FILTER_HIGHPASS && param == AL_HIGHPASS_GAINLF) ||
             (f.type == AL_FILTER_BANDPASS && param == AL_BANDPASS_GAINLF)) {
    f.gainLf = flValue;
  }
  pushFilterPacketLocked(filter, f);
}

void __cdecl alFilterfv(ALuint filter, ALenum param, const ALfloat* pflValues) {
  if (!pflValues) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  alFilterf(filter, param, pflValues[0]);
}

void __cdecl alGetFilteri(ALuint filter, ALenum param, ALint* piValue) {
  if (!piValue) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  FilterMeta f{};
  {
    OalScopedLock oalLock;
    if (!dxca::openal::validateObjectId(filter, kOpenAlFilterBase, DXCA_OPENAL_FILTER_COUNT) ||
        !gFilters[filter].allocated) {
      setAlError(AL_INVALID_NAME);
      return;
    }
    f = gFilters[filter];
  }
  if (param == AL_FILTER_TYPE) {
    *piValue = f.type;
  } else {
    setAlError(AL_INVALID_ENUM);
  }
}

void __cdecl alGetFilteriv(ALuint filter, ALenum param, ALint* piValues) {
  alGetFilteri(filter, param, piValues);
}

void __cdecl alGetFilterf(ALuint filter, ALenum param, ALfloat* pflValue) {
  if (!pflValue) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  FilterMeta f{};
  {
    OalScopedLock oalLock;
    if (!dxca::openal::validateObjectId(filter, kOpenAlFilterBase, DXCA_OPENAL_FILTER_COUNT) ||
        !gFilters[filter].allocated) {
      setAlError(AL_INVALID_NAME);
      return;
    }
    f = gFilters[filter];
  }
  if (f.type == AL_FILTER_NULL) {
    setAlError(AL_INVALID_ENUM);
    return;
  }
  if (param == AL_LOWPASS_GAIN) {
    *pflValue = f.gain;
  } else if ((f.type == AL_FILTER_LOWPASS && param == AL_LOWPASS_GAINHF) ||
             (f.type == AL_FILTER_BANDPASS && param == AL_BANDPASS_GAINHF)) {
    *pflValue = f.gainHf;
  } else if ((f.type == AL_FILTER_HIGHPASS && param == AL_HIGHPASS_GAINLF) ||
             (f.type == AL_FILTER_BANDPASS && param == AL_BANDPASS_GAINLF)) {
    *pflValue = f.gainLf;
  } else {
    setAlError(AL_INVALID_ENUM);
  }
}

void __cdecl alGetFilterfv(ALuint filter, ALenum param, ALfloat* pflValues) {
  alGetFilterf(filter, param, pflValues);
}

void __cdecl alGenAuxiliaryEffectSlots(ALsizei n, ALuint* effectslots) {
  OalScopedLock oalLock;
  ALsizei avail = 0;
  for (uint32_t i = kOpenAlAuxSlotBase; i < kOpenAlAuxSlotEnd && avail < n; ++i) {
    if (!gAuxSlots[i].allocated) ++avail;
  }
  const uint32_t gv = dxca::openal::validateGenCount(n, avail, effectslots != nullptr);
  if (gv == 1u) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  if (gv == 2u) {
    setAlError(AL_OUT_OF_MEMORY);
    return;
  }
  ALsizei found = 0;
  // Allocate exclusively from Lean-partitioned OpenAL user EFX slots [1..4], disjoint from EAX [5..8].
  for (uint32_t i = kOpenAlAuxSlotBase; i < kOpenAlAuxSlotEnd && found < n; ++i) {
    if (!gAuxSlots[i].allocated) {
      gAuxSlots[i] = AuxSlotMeta{};
      gAuxSlots[i].allocated = true;
      effectslots[found++] = i;
    }
  }
}

void __cdecl alDeleteAuxiliaryEffectSlots(ALsizei n, const ALuint* effectslots) {
  const uint32_t bv = dxca::openal::validateBatchCount(n, effectslots != nullptr);
  if (bv == 2u) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  if (bv == 1u) {
    return;
  }
  OalScopedLock oalLock;
  for (ALsizei i = 0; i < n; ++i) {
    const ALuint sid = effectslots[i];
    if (sid == 0u) continue;
    const bool inRange =
        dxca::openal::validateObjectId(sid, kOpenAlAuxSlotBase, DXCA_OPENAL_AUX_SLOT_COUNT);
    bool inUse = false;
    for (uint32_t s = kOpenAlVoiceBase; s < kOpenAlVoiceBase + DXCA_OPENAL_VOICE_COUNT && !inUse;
         ++s) {
      if (!gSources[s].allocated) continue;
      for (uint32_t k = 0u; k < kMaxAuxSends; ++k) {
        if (gSources[s].auxSlotId[k] == sid) inUse = true;
      }
    }
    const uint32_t dv =
        dxca::openal::validateDeleteResource(sid, kOpenAlAuxSlotBase, DXCA_OPENAL_AUX_SLOT_COUNT,
                                             inRange ? gAuxSlots[sid].allocated : false, inUse);
    if (dv == 1u) {
      setAlError(AL_INVALID_NAME);
      return;
    }
    if (dv == 2u) {
      setAlError(AL_INVALID_OPERATION);
      return;
    }
    for (ALsizei j = 0; j < i; ++j) {
      if (effectslots[j] == sid) {
        setAlError(AL_INVALID_NAME);
        return;
      }
    }
  }
  for (ALsizei i = 0; i < n; ++i) {
    const ALuint sid = effectslots[i];
    if (sid == 0u || !gAuxSlots[sid].allocated) continue;
    gAuxSlots[sid] = AuxSlotMeta{};
    pushSlotPacketLocked(sid, gAuxSlots[sid]);
  }
}

ALboolean __cdecl alIsAuxiliaryEffectSlot(ALuint effectslot) {
  OalScopedLock oalLock;
  return (dxca::openal::validateObjectId(effectslot, kOpenAlAuxSlotBase,
                                         DXCA_OPENAL_AUX_SLOT_COUNT) &&
          gAuxSlots[effectslot].allocated)
             ? AL_TRUE
             : AL_FALSE;
}

void __cdecl alAuxiliaryEffectSloti(ALuint effectslot, ALenum param, ALint iValue) {
  OalScopedLock oalLock;
  if (!dxca::openal::validateObjectId(effectslot, kOpenAlAuxSlotBase, DXCA_OPENAL_AUX_SLOT_COUNT) ||
      !gAuxSlots[effectslot].allocated) {
    setAlError(AL_INVALID_NAME);
    return;
  }
  AuxSlotMeta& slot = gAuxSlots[effectslot];
  if (param == AL_EFFECTSLOT_EFFECT) {
    const ALuint eid = static_cast<ALuint>(iValue);
    if (eid != 0u &&
        (!dxca::openal::validateObjectId(eid, kOpenAlEffectBase, DXCA_OPENAL_EFFECT_COUNT) ||
         !gEffects[eid].allocated)) {
      setAlError(AL_INVALID_VALUE);
      return;
    }
    slot.effectId = eid;
    pushSlotPacketLocked(effectslot, slot);
  } else if (param == AL_EFFECTSLOT_AUXILIARY_SEND_AUTO) {
    if (!dxca::openal::validateBoolInt(iValue)) {
      setAlError(AL_INVALID_VALUE);
      return;
    }
    slot.auxSendAuto = iValue;
    pushSlotPacketLocked(effectslot, slot);
  } else {
    setAlError(AL_INVALID_ENUM);
  }
}

void __cdecl alAuxiliaryEffectSlotiv(ALuint effectslot, ALenum param, const ALint* piValues) {
  if (!piValues) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  alAuxiliaryEffectSloti(effectslot, param, piValues[0]);
}

void __cdecl alAuxiliaryEffectSlotf(ALuint effectslot, ALenum param, ALfloat flValue) {
  OalScopedLock oalLock;
  if (!dxca::openal::validateObjectId(effectslot, kOpenAlAuxSlotBase, DXCA_OPENAL_AUX_SLOT_COUNT) ||
      !gAuxSlots[effectslot].allocated) {
    setAlError(AL_INVALID_NAME);
    return;
  }
  if (param != AL_EFFECTSLOT_GAIN) {
    setAlError(AL_INVALID_ENUM);
    return;
  }
  if (!dxca::openal::validateAuxSlotGain(flValue)) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  gAuxSlots[effectslot].gain = flValue;
  pushSlotPacketLocked(effectslot, gAuxSlots[effectslot]);
}

void __cdecl alAuxiliaryEffectSlotfv(ALuint effectslot, ALenum param, const ALfloat* pflValues) {
  if (!pflValues) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  alAuxiliaryEffectSlotf(effectslot, param, pflValues[0]);
}

void __cdecl alGetAuxiliaryEffectSloti(ALuint effectslot, ALenum param, ALint* piValue) {
  if (!piValue) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  AuxSlotMeta sl{};
  {
    OalScopedLock oalLock;
    if (!dxca::openal::validateObjectId(effectslot, kOpenAlAuxSlotBase,
                                        DXCA_OPENAL_AUX_SLOT_COUNT) ||
        !gAuxSlots[effectslot].allocated) {
      setAlError(AL_INVALID_NAME);
      return;
    }
    sl = gAuxSlots[effectslot];
  }
  if (param == AL_EFFECTSLOT_EFFECT) {
    *piValue = static_cast<ALint>(sl.effectId);
  } else if (param == AL_EFFECTSLOT_AUXILIARY_SEND_AUTO) {
    *piValue = sl.auxSendAuto;
  } else {
    setAlError(AL_INVALID_ENUM);
  }
}

void __cdecl alGetAuxiliaryEffectSlotiv(ALuint effectslot, ALenum param, ALint* piValues) {
  alGetAuxiliaryEffectSloti(effectslot, param, piValues);
}

void __cdecl alGetAuxiliaryEffectSlotf(ALuint effectslot, ALenum param, ALfloat* pflValue) {
  if (!pflValue) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  float g = 1.0f;
  {
    OalScopedLock oalLock;
    if (!dxca::openal::validateObjectId(effectslot, kOpenAlAuxSlotBase,
                                        DXCA_OPENAL_AUX_SLOT_COUNT) ||
        !gAuxSlots[effectslot].allocated) {
      setAlError(AL_INVALID_NAME);
      return;
    }
    g = gAuxSlots[effectslot].gain;
  }
  if (param == AL_EFFECTSLOT_GAIN) {
    *pflValue = g;
  } else {
    setAlError(AL_INVALID_ENUM);
  }
}

void __cdecl alGetAuxiliaryEffectSlotfv(ALuint effectslot, ALenum param, ALfloat* pflValues) {
  alGetAuxiliaryEffectSlotf(effectslot, param, pflValues);
}

}  // extern "C"
