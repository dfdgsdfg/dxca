// @formal-binding: F-DS-1.1 | lean: DxcaCore.CircularCursor | tla: AudioCircularCursor.tla
#pragma once

#include "dxca/generated/frontend_math.generated.hpp"
#include "dxca/generated/pcm_format.generated.hpp"
#include "dxca/shared_planes.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace dxca::dsound {

inline constexpr int32_t kDsbVolumeMin = -10000;
inline constexpr int32_t kDsbVolumeMax = 0;
inline constexpr int32_t kDsbPanLeft = -10000;
inline constexpr int32_t kDsbPanRight = 10000;

inline float dsoundVolumeMbToGain(int32_t mb) noexcept {
  if (mb <= kDsbVolumeMin) {
    return 0.0f;
  }
  if (mb >= kDsbVolumeMax) {
    return 1.0f;
  }
  return std::pow(10.0f, static_cast<float>(mb) / 2000.0f);
}

inline float dsoundPanMbToNormalized(int32_t mb) noexcept {
  if (mb == 0) {
    return 0.0f;
  }
  if (mb <= kDsbPanLeft) {
    return -1.0f;
  }
  if (mb >= kDsbPanRight) {
    return 1.0f;
  }
  if (mb < 0) {
    return -std::clamp(1.0f - dsoundVolumeMbToGain(mb), 0.0f, 1.0f);
  }
  return std::clamp(1.0f - dsoundVolumeMbToGain(-mb), 0.0f, 1.0f);
}

inline bool computeCircularLockSlices(uint32_t bufBytes,
                                      uint32_t offset,
                                      uint32_t reqBytes,
                                      bool entireBuffer,
                                      uint32_t* outOff1,
                                      uint32_t* outLen1,
                                      uint32_t* outOff2,
                                      uint32_t* outLen2) noexcept {
  if (!outOff1 || !outLen1 || !outOff2 || !outLen2) {
    return false;
  }
  const auto sl = dxca::generated::frontend_math::computeCircularLockSlices(
      bufBytes, offset, reqBytes, entireBuffer);
  if (!sl.ok) {
    return false;
  }
  *outOff1 = static_cast<uint32_t>(sl.off1);
  *outLen1 = static_cast<uint32_t>(sl.len1);
  *outOff2 = static_cast<uint32_t>(sl.off2);
  *outLen2 = static_cast<uint32_t>(sl.len2);
  return true;
}

inline bool circularOffsetCrossed(uint32_t prevPos,
                                  uint32_t curPos,
                                  uint32_t targetPos,
                                  uint32_t bufBytes) noexcept {
  return dxca::generated::frontend_math::circularOffsetCrossed(prevPos, curPos, targetPos,
                                                               bufBytes);
}

inline bool validateDsStructSize(uint32_t actualSize, uint32_t expectedSize) noexcept {
  return dxca::generated::frontend_math::validateDsStructSize(actualSize, expectedSize);
}

inline uint32_t boundedDsStructWriteBytes(uint32_t actualSize, uint32_t expectedSize) noexcept {
  return dxca::generated::frontend_math::boundedDsStructWriteBytes(actualSize, expectedSize);
}

inline bool validateDsVersionedStructSize(uint32_t actualSize,
                                          uint32_t legacySize,
                                          uint32_t currentSize) noexcept {
  return dxca::generated::frontend_math::validateDsVersionedStructSize(actualSize, legacySize,
                                                                       currentSize);
}

inline bool validateDsSecondaryFlags(bool isDs8, uint32_t dwFlags) noexcept {
  return dxca::generated::frontend_math::validateDsSecondaryFlags(isDs8, dwFlags);
}

inline constexpr uint32_t kPrimaryVirtualRingBytes = 32768u;

inline dxca::generated::frontend_math::DsIfaceReleaseFlat stepDsoundIfaceRelease(
    uint32_t ifaceRef, uint32_t totalRef) noexcept {
  return dxca::generated::frontend_math::stepDsoundIfaceRelease(ifaceRef, totalRef);
}

inline dxca::generated::frontend_math::PrimaryCursorFlat computePrimaryCursor(
    uint64_t elapsedMs,
    uint32_t avgBytesPerSec,
    uint32_t blockAlign,
    uint32_t ringBytes,
    uint32_t leadBytes) noexcept {
  return dxca::generated::frontend_math::computePrimaryCursor(elapsedMs, avgBytesPerSec, blockAlign,
                                                              ringBytes, leadBytes);
}

inline uint32_t validateDsCoopLevel(bool hasHwnd, uint32_t dwLevel) noexcept {
  return dxca::generated::frontend_math::validateDsCoopLevel(hasHwnd, dwLevel);
}

inline uint32_t eax4SendArrayCount(uint32_t cbPropData,
                                   uint32_t elemBytes,
                                   uint32_t maxElems) noexcept {
  return dxca::generated::frontend_math::eax4SendArrayCount(cbPropData, elemBytes, maxElems);
}

inline uint32_t boundedOutCopyBytes(uint32_t callerLen, uint32_t structSize) noexcept {
  return dxca::generated::frontend_math::boundedOutCopyBytes(callerLen, structSize);
}

inline uint32_t waveFormatToDxcaFormat(uint16_t formatTag,
                                       uint16_t channels,
                                       uint16_t bitsPerSample,
                                       bool isIeeeFloat) noexcept {
  constexpr uint16_t kTagPcm = 1u;
  constexpr uint16_t kTagFloat = 3u;
  constexpr uint16_t kTagExtensible = 0xFFFEu;

  if (formatTag == kTagFloat) {
    isIeeeFloat = true;
  } else if (!isIeeeFloat && formatTag != kTagPcm && formatTag != kTagExtensible) {
    return 0u;
  }
  return dxca::generated::findPcmFormat(channels, bitsPerSample, isIeeeFloat);
}

inline float dsfxDbToGain(float db) noexcept {
  if (db <= -100.0f) {
    return 0.0f;
  }
  return std::pow(10.0f, db / 20.0f);
}

inline float dsfxMbToGain(int32_t mb) noexcept {
  if (mb <= -10000) {
    return 0.0f;
  }
  return std::pow(10.0f, static_cast<float>(mb) / 2000.0f);
}

inline DxcaCmdEfxEffectPayload lowerDsfxWavesReverb(uint32_t effectId,
                                                    float inGainDb,
                                                    float reverbMixDb,
                                                    float reverbTimeMs,
                                                    float hfRtRatio) noexcept {
  DxcaCmdEfxEffectPayload eff{};
  eff.effectId = effectId;
  eff.effectType = DXCA_EFX_EFFECT_REVERB;
  eff.density = 1.0f;
  eff.diffusion = 1.0f;
  eff.gain = std::clamp(dsfxDbToGain(inGainDb) * dsfxDbToGain(reverbMixDb), 0.0f, 1.0f);
  eff.gainHf = std::clamp(hfRtRatio, 0.001f, 0.999f);
  eff.gainLf = 1.0f;
  eff.decayTime = std::clamp(reverbTimeMs * 0.001f, 0.1f, 20.0f);
  eff.decayHfRatio = std::clamp(hfRtRatio, 0.1f, 2.0f);
  eff.reflectionsGain = 0.05f;
  eff.reflectionsDelay = 0.007f;
  eff.lateReverbGain = std::clamp(dsfxDbToGain(reverbMixDb), 0.0f, 10.0f);
  eff.lateReverbDelay = 0.011f;
  eff.airAbsorptionGainHf = 0.994f;
  eff.decayHfLimit = 1u;
  return eff;
}

inline DxcaCmdEfxEffectPayload lowerDsfxI3dl2Reverb(uint32_t effectId,
                                                    int32_t lRoom,
                                                    int32_t lRoomHf,
                                                    float roomRolloff,
                                                    float decayTime,
                                                    float decayHfRatio,
                                                    int32_t lReflections,
                                                    float reflDelay,
                                                    int32_t lReverb,
                                                    float revDelay,
                                                    float diffusionPct,
                                                    float densityPct) noexcept {
  DxcaCmdEfxEffectPayload eff{};
  eff.effectId = effectId;
  eff.effectType = DXCA_EFX_EFFECT_EAXREVERB;
  eff.density = std::clamp(densityPct * 0.01f, 0.0f, 1.0f);
  eff.diffusion = std::clamp(diffusionPct * 0.01f, 0.0f, 1.0f);
  eff.gain = std::clamp(dsfxMbToGain(lRoom), 0.0f, 1.0f);
  eff.gainHf = std::clamp(dsfxMbToGain(lRoomHf), 0.0f, 1.0f);
  eff.gainLf = 1.0f;
  eff.decayTime = std::clamp(decayTime, 0.1f, 20.0f);
  eff.decayHfRatio = std::clamp(decayHfRatio, 0.1f, 2.0f);
  eff.reflectionsGain = std::clamp(dsfxMbToGain(lReflections), 0.0f, 3.16f);
  eff.reflectionsDelay = std::clamp(reflDelay, 0.0f, 0.3f);
  eff.lateReverbGain = std::clamp(dsfxMbToGain(lReverb), 0.0f, 10.0f);
  eff.lateReverbDelay = std::clamp(revDelay, 0.0f, 0.1f);
  eff.airAbsorptionGainHf = 0.994f;
  eff.roomRolloffFactor = std::clamp(roomRolloff, 0.0f, 10.0f);
  eff.decayHfLimit = 1u;
  return eff;
}

inline DxcaCmdEfxEffectPayload lowerDsfxEcho(uint32_t effectId,
                                             float wetDryPct,
                                             float feedbackPct,
                                             float leftDelayMs,
                                             float rightDelayMs,
                                             int32_t panDelay) noexcept {
  DxcaCmdEfxEffectPayload eff{};
  eff.effectId = effectId;
  eff.effectType = DXCA_EFX_EFFECT_ECHO;
  const float lSec = std::clamp(leftDelayMs * 0.001f, 0.001f, 0.25f);
  const float rSec = std::clamp(rightDelayMs * 0.001f, 0.001f, 0.65f);
  eff.reflectionsDelay = lSec;
  eff.lateReverbDelay = std::clamp(std::max(0.0f, rSec - lSec), 0.0f, 0.404f);
  eff.reflectionsGain = std::clamp(feedbackPct * 0.01f, 0.0f, 0.98f);
  eff.decayHfRatio = 0.25f;
  eff.diffusion = (panDelay != 0) ? 1.0f : 0.0f;
  eff.gain = std::clamp(wetDryPct * 0.01f, 0.0f, 1.0f);
  return eff;
}

inline DxcaCmdEfxEffectPayload lowerDsfxChorus(uint32_t effectId,
                                               float wetDryPct,
                                               float depthPct,
                                               float feedbackPct,
                                               float freqHz,
                                               int32_t waveform,
                                               float delayMs,
                                               int32_t phase) noexcept {
  DxcaCmdEfxEffectPayload eff{};
  eff.effectId = effectId;
  eff.effectType = DXCA_EFX_EFFECT_CHORUS;
  eff.gain = std::clamp(wetDryPct * 0.01f, 0.0f, 1.0f);
  eff.diffusion = std::clamp(depthPct * 0.01f, 0.0f, 1.0f);
  eff.reflectionsGain = std::clamp(feedbackPct * 0.01f, -0.95f, 0.95f);
  eff.decayTime = std::clamp(freqHz, 0.0f, 10.0f);
  eff.decayHfLimit = (waveform == 0) ? 1u : 0u;
  eff.reflectionsDelay = std::clamp(delayMs * 0.001f, 0.0f, 0.016f);
  static constexpr float kPhaseDeg[5] = {-180.0f, -90.0f, 0.0f, 90.0f, 180.0f};
  const int32_t idx = std::clamp<int32_t>(phase, 0, 4);
  eff.density = kPhaseDeg[idx];
  return eff;
}

inline DxcaCmdEfxEffectPayload lowerDsfxFlanger(uint32_t effectId,
                                                float wetDryPct,
                                                float depthPct,
                                                float feedbackPct,
                                                float freqHz,
                                                int32_t waveform,
                                                float delayMs,
                                                int32_t phase) noexcept {
  DxcaCmdEfxEffectPayload eff =
      lowerDsfxChorus(effectId, wetDryPct, depthPct, feedbackPct, freqHz, waveform, delayMs, phase);
  eff.effectType = DXCA_EFX_EFFECT_FLANGER;
  eff.reflectionsDelay = std::clamp(delayMs * 0.001f, 0.0f, 0.004f);
  return eff;
}

inline DxcaCmdEfxEffectPayload lowerDsfxDistortion(uint32_t effectId,
                                                   float gainDb,
                                                   float edgePct,
                                                   float postEqCenterHz,
                                                   float postEqBwHz,
                                                   float preLpHz) noexcept {
  DxcaCmdEfxEffectPayload eff{};
  eff.effectId = effectId;
  eff.effectType = DXCA_EFX_EFFECT_DISTORTION;
  eff.gain = std::clamp(dsfxDbToGain(gainDb), 0.01f, 1.0f);
  eff.density = std::clamp(edgePct * 0.01f, 0.0f, 1.0f);
  eff.reflectionsDelay = std::clamp(postEqCenterHz, 100.0f, 8000.0f);
  eff.diffusion = std::clamp(postEqBwHz, 100.0f, 8000.0f);
  eff.gainHf = std::clamp(preLpHz, 100.0f, 8000.0f);
  return eff;
}

inline DxcaCmdEfxEffectPayload lowerDsfxParamEq(uint32_t effectId,
                                                float centerHz,
                                                float bwSemitones,
                                                float gainDb) noexcept {
  DxcaCmdEfxEffectPayload eff{};
  eff.effectId = effectId;
  eff.effectType = DXCA_EFX_EFFECT_EQUALIZER;
  eff.gainLf = 1.0f;
  eff.reflectionsDelay = 100.0f;
  eff.decayTime = std::clamp(centerHz, 80.0f, 16000.0f);
  eff.density = std::clamp(bwSemitones / 36.0f, 0.1f, 1.0f);
  eff.gain = std::clamp(dsfxDbToGain(gainDb), 0.125f, 8.0f);
  eff.lateReverbDelay = 3000.0f;
  eff.diffusion = 1.0f;
  eff.lateReverbGain = 1.0f;
  eff.airAbsorptionGainHf = 12000.0f;
  eff.gainHf = 1.0f;
  return eff;
}

inline DxcaCmdEfxEffectPayload lowerDsfxCompressor(uint32_t effectId,
                                                   float gainDb,
                                                   float attackMs,
                                                   float releaseMs,
                                                   float thresholdDb,
                                                   float ratio) noexcept {
  DxcaCmdEfxEffectPayload eff{};
  eff.effectId = effectId;
  eff.effectType = DXCA_EFX_EFFECT_COMPRESSOR;
  eff.decayHfLimit = 1u;
  eff.gain = std::clamp(dsfxDbToGain(gainDb), 0.1f, 10.0f);
  eff.reflectionsDelay = std::clamp(attackMs * 0.001f, 0.0005f, 0.5f);
  eff.lateReverbDelay = std::clamp(releaseMs * 0.001f, 0.01f, 3.0f);
  eff.density = std::clamp(thresholdDb, -60.0f, 0.0f);
  eff.diffusion = std::clamp(ratio, 1.0f, 100.0f);
  return eff;
}

inline DxcaCmdEfxEffectPayload lowerDsfxGargle(uint32_t effectId,
                                               uint32_t rateHz,
                                               uint32_t waveShape) noexcept {
  DxcaCmdEfxEffectPayload eff{};
  eff.effectId = effectId;
  eff.effectType = DXCA_EFX_EFFECT_RING_MODULATOR;
  eff.decayTime = std::clamp(static_cast<float>(rateHz), 1.0f, 1000.0f);
  eff.decayHfLimit = (waveShape == 1u) ? 2u : 1u;
  eff.diffusion = 1.0f;
  eff.gainHf = 0.0f;
  return eff;
}

inline float eax10PresetDecaySeconds(uint32_t env) noexcept {
  static constexpr float kDecays[26] = {
      1.49f, 1.49f, 2.31f, 0.43f, 0.38f, 1.22f, 1.49f, 2.39f, 4.31f,
      3.92f, 2.71f, 4.18f, 2.86f, 2.39f, 1.49f, 2.91f, 7.24f, 1.54f,
      1.69f, 1.99f, 1.38f, 1.72f, 1.49f, 1.80f, 1.65f, 1.50f};
  return (env < 26u) ? kDecays[env] : 1.49f;
}

inline DxcaCmdEfxEffectPayload lowerEax10ToEfx(uint32_t effectId,
                                               uint32_t env,
                                               float volume,
                                               float decayTime,
                                               float damping) noexcept {
  DxcaCmdEfxEffectPayload eff{};
  eff.effectId = effectId;
  eff.effectType = DXCA_EFX_EFFECT_EAXREVERB;
  eff.density = 1.0f;
  eff.diffusion = (env == 0u) ? 0.0f : 1.0f;
  eff.gain = (env == 0u) ? 0.0f : std::clamp(volume * 0.45f, 0.0f, 1.0f);
  eff.gainHf = std::clamp(damping, 0.05f, 1.0f);
  eff.gainLf = 1.0f;
  const float baseDecay = (decayTime > 0.0f) ? decayTime : eax10PresetDecaySeconds(env);
  eff.decayTime = std::clamp(baseDecay, 0.1f, 20.0f);
  eff.decayHfRatio = std::clamp(0.5f + 0.5f * damping, 0.1f, 2.0f);
  eff.reflectionsGain = std::clamp(volume * 0.25f, 0.0f, 3.16f);
  eff.reflectionsDelay = 0.007f;
  eff.lateReverbGain = std::clamp(volume, 0.0f, 10.0f);
  eff.lateReverbDelay = 0.011f;
  eff.airAbsorptionGainHf = 0.994f;
  eff.decayHfLimit = 1u;
  return eff;
}

}  // namespace dxca::dsound
