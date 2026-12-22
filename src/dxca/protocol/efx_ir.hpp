// SPDX-License-Identifier: LGPL-2.1-or-later
// @formal-binding: F-BACK-2.1, F-DS-2.1, F-OAL-2.1, F-XA2-2.1 | lean: DxcaCore.EfxSchema, DxcaCore.EaxLowering
#pragma once

#include "generated/efx_schema.generated.hpp"
#include "dxca/shared_planes.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace dxca::efx_ir {

using namespace dxca::generated::efx_schema;

inline int64_t quantizeFiniteI64(float v, double scale, int64_t fallback) noexcept {
  if (!std::isfinite(v)) {
    return fallback;
  }
  const double scaled = static_cast<double>(v) * scale;
  if (!std::isfinite(scaled)) {
    return fallback;
  }
  const double clamped = std::clamp(scaled, -1.0e12, 1.0e12);
  return static_cast<int64_t>(std::llround(clamped));
}

inline int32_t quantizeFiniteMb(float db, int32_t fallbackMb) noexcept {
  if (!std::isfinite(db)) {
    return fallbackMb;
  }
  const double mb = std::clamp(static_cast<double>(db) * 100.0, -100000.0, 100000.0);
  return static_cast<int32_t>(std::llround(mb));
}

inline float mbToGainFloat(int32_t mb, uint32_t maxMicro = 1000000u) noexcept {
  return static_cast<float>(mbToGainMicro(mb, maxMicro)) * 1.0e-6f;
}

inline DxcaCmdEfxEffectPayload packReverbPayload(uint32_t effectId, uint32_t effectType,
                                                 const ReverbIrFlat& ir) noexcept {
  DxcaCmdEfxEffectPayload p{};
  p.effectId = effectId;
  p.effectType = effectType;
  p.density = static_cast<float>(ir.densityMilli) * 0.001f;
  p.diffusion = static_cast<float>(ir.diffusionMilli) * 0.001f;
  p.gain = static_cast<float>(ir.gainMilli) * 0.001f;
  p.gainHf = static_cast<float>(ir.gainHfMilli) * 0.001f;
  p.gainLf = static_cast<float>(ir.gainLfMilli) * 0.001f;
  p.decayTime = static_cast<float>(ir.decayTimeMs) * 0.001f;
  p.decayHfRatio = static_cast<float>(ir.decayHfRatioMilli) * 0.001f;
  p.reflectionsGain = static_cast<float>(ir.reflGainMilli) * 0.001f;
  p.reflectionsDelay = static_cast<float>(ir.reflDelayUs) * 1.0e-6f;
  p.lateReverbGain = static_cast<float>(ir.lateGainMilli) * 0.001f;
  p.lateReverbDelay = static_cast<float>(ir.lateDelayUs) * 1.0e-6f;
  p.airAbsorptionGainHf = static_cast<float>(ir.airAbsMilli) * 0.001f;
  p.roomRolloffFactor = static_cast<float>(ir.roomRolloffMilli) * 0.001f;
  p.decayHfLimit = static_cast<uint32_t>(ir.decayHfLimit);
  return p;
}

inline ReverbIrFlat unpackReverbPayload(const DxcaCmdEfxEffectPayload& p) noexcept {
  return sanitizeReverbIr(
      quantizeFiniteI64(p.density, 1000.0, 1000), quantizeFiniteI64(p.diffusion, 1000.0, 1000),
      quantizeFiniteI64(p.gain, 1000.0, 0), quantizeFiniteI64(p.gainHf, 1000.0, 890),
      quantizeFiniteI64(p.gainLf, 1000.0, 1000), quantizeFiniteI64(p.decayTime, 1000.0, 1490),
      quantizeFiniteI64(p.decayHfRatio, 1000.0, 830),
      quantizeFiniteI64(p.reflectionsGain, 1000.0, 50),
      quantizeFiniteI64(p.reflectionsDelay, 1.0e6, 7000),
      quantizeFiniteI64(p.lateReverbGain, 1000.0, 1260),
      quantizeFiniteI64(p.lateReverbDelay, 1.0e6, 11000),
      quantizeFiniteI64(p.airAbsorptionGainHf, 1000.0, 994),
      quantizeFiniteI64(p.roomRolloffFactor, 1000.0, 0), p.decayHfLimit);
}

inline DxcaCmdEfxEffectPayload packEchoPayload(uint32_t effectId, const EchoIrFlat& ir) noexcept {
  DxcaCmdEfxEffectPayload p{};
  p.effectId = effectId;
  p.effectType = DXCA_EFX_EFFECT_ECHO;
  p.reflectionsDelay = static_cast<float>(ir.delayUs) * 1.0e-6f;
  p.lateReverbDelay = static_cast<float>(ir.lrDelayUs) * 1.0e-6f;
  p.decayHfRatio = static_cast<float>(ir.dampingMilli) * 0.001f;
  p.reflectionsGain = static_cast<float>(ir.feedbackMilli) * 0.001f;
  p.diffusion = static_cast<float>(ir.spreadMilli) * 0.001f;
  p.gain = static_cast<float>(ir.gainMilli) * 0.001f;
  return p;
}

inline EchoIrFlat unpackEchoPayload(const DxcaCmdEfxEffectPayload& p) noexcept {
  return sanitizeEchoIr(quantizeFiniteI64(p.reflectionsDelay, 1.0e6, 100000),
                        quantizeFiniteI64(p.lateReverbDelay, 1.0e6, 100000),
                        quantizeFiniteI64(p.decayHfRatio, 1000.0, 500),
                        quantizeFiniteI64(p.reflectionsGain, 1000.0, 500),
                        quantizeFiniteI64(p.diffusion, 1000.0, 0),
                        quantizeFiniteI64(p.gain, 1000.0, 1000));
}

inline DxcaCmdEfxEffectPayload packModPayload(uint32_t effectId, bool isFlanger,
                                              const ModIrFlat& ir) noexcept {
  DxcaCmdEfxEffectPayload p{};
  p.effectId = effectId;
  p.effectType = isFlanger ? DXCA_EFX_EFFECT_FLANGER : DXCA_EFX_EFFECT_CHORUS;
  p.decayHfLimit = static_cast<uint32_t>(ir.triangleWave);
  p.density = static_cast<float>(ir.phaseDeg);
  p.decayTime = static_cast<float>(ir.rateMilliHz) * 0.001f;
  p.diffusion = static_cast<float>(ir.depthMilli) * 0.001f;
  p.reflectionsGain = static_cast<float>(ir.feedbackMilli) * 0.001f;
  p.reflectionsDelay = static_cast<float>(ir.delayUs) * 1.0e-6f;
  p.gain = static_cast<float>(ir.gainMilli) * 0.001f;
  return p;
}

inline ModIrFlat unpackModPayload(const DxcaCmdEfxEffectPayload& p) noexcept {
  const bool isFlanger = (p.effectType == DXCA_EFX_EFFECT_FLANGER);
  return sanitizeModIr(isFlanger, p.decayHfLimit, quantizeFiniteI64(p.density, 1.0, 0),
                       quantizeFiniteI64(p.decayTime, 1000.0, isFlanger ? 270 : 1100),
                       quantizeFiniteI64(p.diffusion, 1000.0, isFlanger ? 1000 : 100),
                       quantizeFiniteI64(p.reflectionsGain, 1000.0, 0),
                       quantizeFiniteI64(p.reflectionsDelay, 1.0e6, isFlanger ? 2000 : 16000),
                       quantizeFiniteI64(p.gain, 1000.0, 1000));
}

inline DxcaCmdEfxEffectPayload packDistortionPayload(uint32_t effectId,
                                                     const DistortionIrFlat& ir) noexcept {
  DxcaCmdEfxEffectPayload p{};
  p.effectId = effectId;
  p.effectType = DXCA_EFX_EFFECT_DISTORTION;
  p.density = static_cast<float>(ir.edgeMilli) * 0.001f;
  p.gain = static_cast<float>(ir.gainMilli) * 0.001f;
  p.gainHf = static_cast<float>(ir.lpCutHz);
  p.reflectionsDelay = static_cast<float>(ir.eqCenterHz);
  p.diffusion = static_cast<float>(ir.eqBwHz);
  return p;
}

inline DistortionIrFlat unpackDistortionPayload(const DxcaCmdEfxEffectPayload& p) noexcept {
  return sanitizeDistortionIr(
      quantizeFiniteI64(p.density, 1000.0, 200), quantizeFiniteI64(p.gain, 1000.0, 50),
      quantizeFiniteI64(p.gainHf, 1.0, 8000), quantizeFiniteI64(p.reflectionsDelay, 1.0, 3600),
      quantizeFiniteI64(p.diffusion, 1.0, 3600));
}

inline DxcaCmdEfxEffectPayload packCompressorPayload(uint32_t effectId,
                                                     const CompressorIrFlat& ir) noexcept {
  DxcaCmdEfxEffectPayload p{};
  p.effectId = effectId;
  p.effectType = DXCA_EFX_EFFECT_COMPRESSOR;
  p.decayHfLimit = static_cast<uint32_t>(ir.onOff);
  p.reflectionsDelay = static_cast<float>(ir.attackUs) * 1.0e-6f;
  p.lateReverbDelay = static_cast<float>(ir.releaseUs) * 1.0e-6f;
  p.density = static_cast<float>(ir.threshCentiDb) * 0.01f;
  p.diffusion = static_cast<float>(ir.ratioCenti) * 0.01f;
  p.gain = static_cast<float>(ir.makeupMilli) * 0.001f;
  return p;
}

inline CompressorIrFlat unpackCompressorPayload(const DxcaCmdEfxEffectPayload& p) noexcept {
  return sanitizeCompressorIr(p.decayHfLimit, quantizeFiniteI64(p.reflectionsDelay, 1.0e6, 10000),
                              quantizeFiniteI64(p.lateReverbDelay, 1.0e6, 200000),
                              quantizeFiniteI64(p.density, 100.0, -1200),
                              quantizeFiniteI64(p.diffusion, 100.0, 300),
                              quantizeFiniteI64(p.gain, 1000.0, 1000));
}

inline DxcaCmdEfxEffectPayload packVocalMorphPayload(uint32_t effectId,
                                                     const VocalMorphIrFlat& ir) noexcept {
  DxcaCmdEfxEffectPayload p{};
  p.effectId = effectId;
  p.effectType = DXCA_EFX_EFFECT_VOCAL_MORPHER;
  p.density = static_cast<float>(ir.phonemeA);
  p.diffusion = static_cast<float>(ir.phonemeB);
  p.decayHfLimit = static_cast<uint32_t>(ir.waveform);
  p.decayTime = static_cast<float>(ir.rateMilliHz) * 0.001f;
  return p;
}

inline VocalMorphIrFlat unpackVocalMorphPayload(const DxcaCmdEfxEffectPayload& p) noexcept {
  const int64_t a = std::max<int64_t>(0, quantizeFiniteI64(p.density, 1.0, 0));
  const int64_t b = std::max<int64_t>(0, quantizeFiniteI64(p.diffusion, 1.0, 10));
  return sanitizeVocalMorphIr(static_cast<uint32_t>(a), static_cast<uint32_t>(b), p.decayHfLimit,
                              quantizeFiniteI64(p.decayTime, 1000.0, 1410));
}

inline DxcaCmdEfxEffectPayload packPitchShiftPayload(uint32_t effectId,
                                                     const PitchShiftIrFlat& ir) noexcept {
  DxcaCmdEfxEffectPayload p{};
  p.effectId = effectId;
  p.effectType = DXCA_EFX_EFFECT_PITCH_SHIFTER;
  p.density = static_cast<float>(ir.coarseSemitones);
  p.diffusion = static_cast<float>(ir.fineCents);
  return p;
}

inline PitchShiftIrFlat unpackPitchShiftPayload(const DxcaCmdEfxEffectPayload& p) noexcept {
  return sanitizePitchShiftIr(quantizeFiniteI64(p.density, 1.0, 0),
                              quantizeFiniteI64(p.diffusion, 1.0, 0));
}

inline DxcaCmdEfxEffectPayload packEqualizerPayload(uint32_t effectId,
                                                    const EqualizerIrFlat& ir) noexcept {
  DxcaCmdEfxEffectPayload p{};
  p.effectId = effectId;
  p.effectType = DXCA_EFX_EFFECT_EQUALIZER;
  p.gainLf = static_cast<float>(ir.lowGainMilli) * 0.001f;
  p.reflectionsDelay = static_cast<float>(ir.lowCutHz);
  p.gain = static_cast<float>(ir.mid1GainMilli) * 0.001f;
  p.decayTime = static_cast<float>(ir.mid1CenterHz);
  p.density = static_cast<float>(ir.mid1WidthMilli) * 0.001f;
  p.lateReverbGain = static_cast<float>(ir.mid2GainMilli) * 0.001f;
  p.lateReverbDelay = static_cast<float>(ir.mid2CenterHz);
  p.diffusion = static_cast<float>(ir.mid2WidthMilli) * 0.001f;
  p.gainHf = static_cast<float>(ir.highGainMilli) * 0.001f;
  p.airAbsorptionGainHf = static_cast<float>(ir.highCutHz);
  return p;
}

inline EqualizerIrFlat unpackEqualizerPayload(const DxcaCmdEfxEffectPayload& p) noexcept {
  return sanitizeEqualizerIr(
      quantizeFiniteI64(p.gainLf, 1000.0, 1000), quantizeFiniteI64(p.reflectionsDelay, 1.0, 200),
      quantizeFiniteI64(p.gain, 1000.0, 1000), quantizeFiniteI64(p.decayTime, 1.0, 500),
      quantizeFiniteI64(p.density, 1000.0, 1000), quantizeFiniteI64(p.lateReverbGain, 1000.0, 1000),
      quantizeFiniteI64(p.lateReverbDelay, 1.0, 3000), quantizeFiniteI64(p.diffusion, 1000.0, 1000),
      quantizeFiniteI64(p.gainHf, 1000.0, 1000),
      quantizeFiniteI64(p.airAbsorptionGainHf, 1.0, 6000));
}

inline DxcaCmdEfxEffectPayload packAutoWahPayload(uint32_t effectId,
                                                  const AutoWahIrFlat& ir) noexcept {
  DxcaCmdEfxEffectPayload p{};
  p.effectId = effectId;
  p.effectType = DXCA_EFX_EFFECT_AUTOWAH;
  p.reflectionsDelay = static_cast<float>(ir.attackUs) * 1.0e-6f;
  p.lateReverbDelay = static_cast<float>(ir.releaseUs) * 1.0e-6f;
  p.density = static_cast<float>(ir.resonanceCenti) * 0.01f;
  p.gain = static_cast<float>(ir.peakGainMicro) * 1.0e-6f;
  return p;
}

inline AutoWahIrFlat unpackAutoWahPayload(const DxcaCmdEfxEffectPayload& p) noexcept {
  return sanitizeAutoWahIr(quantizeFiniteI64(p.reflectionsDelay, 1.0e6, 60000),
                           quantizeFiniteI64(p.lateReverbDelay, 1.0e6, 60000),
                           quantizeFiniteI64(p.density, 100.0, 100000),
                           quantizeFiniteI64(p.gain, 1.0e6, 11220000));
}

inline DxcaCmdEfxEffectPayload packRingModPayload(uint32_t effectId,
                                                  const RingModIrFlat& ir) noexcept {
  DxcaCmdEfxEffectPayload p{};
  p.effectId = effectId;
  p.effectType = DXCA_EFX_EFFECT_RING_MODULATOR;
  p.decayTime = static_cast<float>(ir.freqMilliHz) * 0.001f;
  p.gainHf = static_cast<float>(ir.hpCutHz);
  p.decayHfLimit = static_cast<uint32_t>(ir.waveform);
  p.diffusion = (ir.unipolarAm != 0u) ? 1.0f : 0.0f;
  return p;
}

inline RingModIrFlat unpackRingModPayload(const DxcaCmdEfxEffectPayload& p) noexcept {
  return sanitizeRingModIr(quantizeFiniteI64(p.decayTime, 1000.0, 440000),
                           quantizeFiniteI64(p.gainHf, 1.0, 800), p.decayHfLimit,
                           (std::isfinite(p.diffusion) && p.diffusion > 0.5f) ? 1u : 0u);
}

inline DxcaCmdEfxEffectPayload packFreqShifterPayload(uint32_t effectId,
                                                      const FreqShifterIrFlat& ir) noexcept {
  DxcaCmdEfxEffectPayload p{};
  p.effectId = effectId;
  p.effectType = DXCA_EFX_EFFECT_FREQUENCY_SHIFTER;
  p.decayTime = static_cast<float>(ir.freqMilliHz) * 0.001f;
  p.decayHfLimit = static_cast<uint32_t>(ir.packedDirs);
  return p;
}

inline FreqShifterIrFlat unpackFreqShifterPayload(const DxcaCmdEfxEffectPayload& p) noexcept {
  return sanitizeFreqShifterIr(quantizeFiniteI64(p.decayTime, 1000.0, 0),
                               unpackFreqShifterDirL(p.decayHfLimit),
                               unpackFreqShifterDirR(p.decayHfLimit));
}

namespace detail {
inline constexpr bool eaxStrEq(const char* a, const char* b) noexcept {
  while (*a != '\0' && *b != '\0') {
    if (*a != *b) return false;
    ++a;
    ++b;
  }
  return *a == *b;
}
}  // namespace detail

struct EaxDeferredTransition {
  bool nextDirty = false;
  bool publishesLive = false;
  bool updatesStaged = false;
};

// Bidirectional deferred-commit transition table generated from formal/specs/protocol_tables.toml
// (SSOT with formal/tla/generated/EaxDeferredCommitTable.tla & EaxDeferredCommit.tla).
inline constexpr EaxDeferredTransition stepEaxDeferred(bool isDirty, const char* evt) noexcept {
  const char* from = isDirty ? "Dirty" : "Clean";
#define DXCA_EAX_DEFERRED_TRANSITION(FROM, EVT, NEXT, PUB, STG)                  \
  if (detail::eaxStrEq(FROM, from) && detail::eaxStrEq(EVT, evt)) {              \
    return EaxDeferredTransition{detail::eaxStrEq(NEXT, "Dirty"), (PUB), (STG)}; \
  }
#include "generated/eax_deferred_commit_table.generated.inc"
#undef DXCA_EAX_DEFERRED_TRANSITION
  return EaxDeferredTransition{isDirty, false, false};
}

static_assert(stepEaxDeferred(false, "SetDeferred").nextDirty &&
              !stepEaxDeferred(false, "SetDeferred").publishesLive);
static_assert(!stepEaxDeferred(true, "Commit").nextDirty &&
              stepEaxDeferred(true, "Commit").publishesLive);
static_assert(!stepEaxDeferred(false, "Commit").publishesLive);
static_assert(!stepEaxDeferred(true, "SetImmediate").nextDirty &&
              stepEaxDeferred(true, "SetImmediate").publishesLive);

}  // namespace dxca::efx_ir
