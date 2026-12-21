// @formal-binding: F-DS-1.1, F-DS-2.1 | lean: DxcaCore.CircularCursor, DxcaCore.EfxSchema, DxcaCore.EaxLowering | tla: AudioCircularCursor.tla, DsNotifyProtocol.tla
#pragma once

#include "dxca/generated/frontend_math.generated.hpp"
#include "dxca/generated/pcm_format.generated.hpp"
#include "dxca/protocol/efx_ir.hpp"
#include "dxca/shared_planes.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string_view>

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

inline bool locksOverlapCircular(uint32_t bufBytes,
                                 uint32_t offA,
                                 uint32_t lenA,
                                 uint32_t offB,
                                 uint32_t lenB) noexcept {
  return dxca::generated::frontend_math::locksOverlapCircular(bufBytes, offA, lenA, offB, lenB);
}

inline bool notifyOffsetCrossedSafe(uint32_t prevPos,
                                    uint32_t curPos,
                                    uint32_t targetPos,
                                    uint32_t bufBytes,
                                    bool looping,
                                    bool curPlaying) noexcept {
  return dxca::generated::frontend_math::notifyOffsetCrossedSafe(
      prevPos, curPos, targetPos, bufBytes, looping, curPlaying);
}

inline dxca::generated::frontend_math::CaptureCursorFlat computeCaptureCursors(
    uint32_t readCursor,
    uint32_t blockAlign,
    uint32_t bufBytes,
    bool capturing) noexcept {
  return dxca::generated::frontend_math::computeCaptureCursors(readCursor, blockAlign, bufBytes,
                                                               capturing);
}

inline dxca::generated::efx_schema::Eax50SpeakerMixFlat combineDsPanGainMilli(
    int32_t secPanMb,
    int32_t priPanMb) noexcept {
  return dxca::generated::efx_schema::combineDsPanGainMilli(secPanMb, priPanMb);
}

inline uint32_t validateDsBufferDescFlags(bool isDs8,
                                          bool isPrimary,
                                          uint32_t dwFlags,
                                          uint32_t bufBytes,
                                          uint32_t blockAlign,
                                          uint32_t avgBytesPerSec) noexcept {
  return dxca::generated::frontend_math::validateDsBufferDescFlags(
      isDs8, isPrimary, dwFlags, bufBytes, blockAlign, avgBytesPerSec);
}

inline bool resolveDsBufferQi(bool isDs8,
                              bool isPrimary,
                              uint32_t dwFlags,
                              uint32_t riidKind) noexcept {
  return dxca::generated::frontend_math::resolveDsBufferQi(isDs8, isPrimary, dwFlags, riidKind);
}

inline bool validateDsPlayFlags(bool isPrimary,
                                uint32_t bufFlags,
                                uint32_t dwReserved1,
                                uint32_t dwReserved2,
                                uint32_t dwFlags) noexcept {
  return dxca::generated::frontend_math::validateDsPlayFlags(
      isPrimary, bufFlags, dwReserved1, dwReserved2, dwFlags);
}

inline dxca::generated::frontend_math::DsGetFormatPlanFlat planDsGetFormat(
    bool isExtensible,
    bool hasOutPtr,
    uint32_t allocBytes,
    bool hasWrittenPtr) noexcept {
  return dxca::generated::frontend_math::planDsGetFormat(isExtensible, hasOutPtr, allocBytes,
                                                         hasWrittenPtr);
}

inline bool validateDs3dApply(uint32_t dwApply) noexcept {
  return dxca::generated::frontend_math::validateDs3dApply(dwApply);
}

inline bool validateDs3dBufferScalars(uint32_t inConeDeg,
                                      uint32_t outConeDeg,
                                      uint32_t dwMode,
                                      int64_t minDistMicro,
                                      int64_t maxDistMicro,
                                      int32_t coneVolMb) noexcept {
  return dxca::generated::frontend_math::validateDs3dBufferScalars(
      inConeDeg, outConeDeg, dwMode, minDistMicro, maxDistMicro, coneVolMb);
}

inline bool validateDs3dListenerScalars(int64_t distFactorMicro,
                                        int64_t dopplerMilli,
                                        int64_t rolloffMilli) noexcept {
  return dxca::generated::frontend_math::validateDs3dListenerScalars(distFactorMicro, dopplerMilli,
                                                                     rolloffMilli);
}

inline uint32_t validateSetFxPreconditions(bool isPrimary,
                                           bool hasCtrlFx,
                                           bool isPlaying,
                                           bool hasLocks,
                                           uint32_t effectsCount,
                                           bool hasDescPtr,
                                           bool hasResultPtr) noexcept {
  return dxca::generated::frontend_math::validateSetFxPreconditions(
      isPrimary, hasCtrlFx, isPlaying, hasLocks, effectsCount, hasDescPtr, hasResultPtr);
}

inline uint32_t classifyDsEffectDesc(uint32_t dwSize,
                                     uint32_t expectedSize,
                                     uint32_t dwFlags,
                                     uint32_t dwReserved1,
                                     uint32_t dwReserved2,
                                     bool knownDmo) noexcept {
  return dxca::generated::frontend_math::classifyDsEffectDesc(
      dwSize, expectedSize, dwFlags, dwReserved1, dwReserved2, knownDmo);
}

inline uint32_t validateAcquireResources(bool isPrimary,
                                         bool hasCtrlFx,
                                         bool hasLocDefer,
                                         uint32_t dwFlags,
                                         uint32_t effectsCount,
                                         uint32_t chainLen,
                                         bool hasResultPtr) noexcept {
  return dxca::generated::frontend_math::validateAcquireResources(
      isPrimary, hasCtrlFx, hasLocDefer, dwFlags, effectsCount, chainLen, hasResultPtr);
}

inline uint32_t validateDsCaptureCreate(uint32_t dwFlags,
                                        uint32_t bufBytes,
                                        uint32_t blockAlign,
                                        uint32_t fxCount,
                                        bool hasFxPtr) noexcept {
  return dxca::generated::frontend_math::validateDsCaptureCreate(dwFlags, bufBytes, blockAlign,
                                                                 fxCount, hasFxPtr);
}

struct DsNotifyStepResult {
  std::string_view nextState = "Stopped";
  bool firesOffsetStop = false;
  bool suppressZeroCross = false;
  bool allowsSetNotifies = false;
};

inline DsNotifyStepResult stepDsNotifyProtocol(std::string_view fromState,
                                               std::string_view eventName) noexcept {
#define DXCA_DS_NOTIFY_TRANSITION(FromState, Event, NextState, FiresStop, SuppressZero, AllowSet) \
  if (fromState == std::string_view(FromState) && eventName == std::string_view(Event)) {         \
    return {NextState, FiresStop, SuppressZero, AllowSet};                                        \
  }
#include "dxca/generated/ds_notify_protocol_table.generated.inc"
#undef DXCA_DS_NOTIFY_TRANSITION
  return {fromState, false, false, false};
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

inline bool quantizeScaledFinite(float v, double scale, int64_t& out) noexcept {
  if (!std::isfinite(v)) {
    return false;
  }
  const double scaled = static_cast<double>(v) * scale;
  if (!std::isfinite(scaled) || scaled < -1.0e12 || scaled > 1.0e12) {
    return false;
  }
  out = static_cast<int64_t>(std::llround(scaled));
  return true;
}

inline dxca::generated::efx_schema::EaxEnvPresetFlat lookupI3dl2EnvPreset(
    uint32_t preset) noexcept {
  return dxca::efx_ir::lookupI3dl2EnvPreset(preset);
}

inline bool validateDsfxGargle(uint32_t rateHz, uint32_t waveShape) noexcept {
  return dxca::efx_ir::validateDsfxGargleParams(rateHz, waveShape);
}

inline bool validateDsfxChorus(float wetDryPct,
                               float depthPct,
                               float feedbackPct,
                               float freqHz,
                               int32_t waveform,
                               float delayMs,
                               int32_t phase) noexcept {
  if (waveform < 0) return false;
  int64_t wd = 0, dp = 0, fb = 0, fr = 0, dl = 0;
  if (!quantizeScaledFinite(wetDryPct, 1000.0, wd) ||
      !quantizeScaledFinite(depthPct, 1000.0, dp) ||
      !quantizeScaledFinite(feedbackPct, 1000.0, fb) ||
      !quantizeScaledFinite(freqHz, 1000.0, fr) ||
      !quantizeScaledFinite(delayMs, 1000.0, dl)) {
    return false;
  }
  return dxca::efx_ir::validateDsfxChorusParams(
      wd, dp, fb, fr, static_cast<uint32_t>(waveform), dl, phase);
}

inline bool validateDsfxFlanger(float wetDryPct,
                                float depthPct,
                                float feedbackPct,
                                float freqHz,
                                int32_t waveform,
                                float delayMs,
                                int32_t phase) noexcept {
  if (waveform < 0) return false;
  int64_t wd = 0, dp = 0, fb = 0, fr = 0, dl = 0;
  if (!quantizeScaledFinite(wetDryPct, 1000.0, wd) ||
      !quantizeScaledFinite(depthPct, 1000.0, dp) ||
      !quantizeScaledFinite(feedbackPct, 1000.0, fb) ||
      !quantizeScaledFinite(freqHz, 1000.0, fr) ||
      !quantizeScaledFinite(delayMs, 1000.0, dl)) {
    return false;
  }
  return dxca::efx_ir::validateDsfxFlangerParams(
      wd, dp, fb, fr, static_cast<uint32_t>(waveform), dl, phase);
}

inline bool validateDsfxEcho(float wetDryPct,
                             float feedbackPct,
                             float leftDelayMs,
                             float rightDelayMs,
                             int32_t panDelay) noexcept {
  int64_t wd = 0, fb = 0, lUs = 0, rUs = 0;
  if (!quantizeScaledFinite(wetDryPct, 1000.0, wd) ||
      !quantizeScaledFinite(feedbackPct, 1000.0, fb) ||
      !quantizeScaledFinite(leftDelayMs, 1000.0, lUs) ||
      !quantizeScaledFinite(rightDelayMs, 1000.0, rUs)) {
    return false;
  }
  return dxca::efx_ir::validateDsfxEchoParams(wd, fb, lUs, rUs, panDelay);
}

inline bool validateDsfxDistortion(float gainDb,
                                   float edgePct,
                                   float postEqCenterHz,
                                   float postEqBwHz,
                                   float preLpHz) noexcept {
  int64_t g = 0, e = 0, c = 0, b = 0, lp = 0;
  if (!quantizeScaledFinite(gainDb, 100.0, g) ||
      !quantizeScaledFinite(edgePct, 1000.0, e) ||
      !quantizeScaledFinite(postEqCenterHz, 1.0, c) ||
      !quantizeScaledFinite(postEqBwHz, 1.0, b) ||
      !quantizeScaledFinite(preLpHz, 1.0, lp)) {
    return false;
  }
  return dxca::efx_ir::validateDsfxDistortionParams(g, e, c, b, lp);
}

inline bool validateDsfxCompressor(float gainDb,
                                   float attackMs,
                                   float releaseMs,
                                   float thresholdDb,
                                   float ratio,
                                   float predelayMs) noexcept {
  int64_t g = 0, a = 0, r = 0, t = 0, rat = 0, pd = 0;
  if (!quantizeScaledFinite(gainDb, 100.0, g) ||
      !quantizeScaledFinite(attackMs, 1000.0, a) ||
      !quantizeScaledFinite(releaseMs, 1000.0, r) ||
      !quantizeScaledFinite(thresholdDb, 100.0, t) ||
      !quantizeScaledFinite(ratio, 100.0, rat) ||
      !quantizeScaledFinite(predelayMs, 1000.0, pd)) {
    return false;
  }
  return dxca::efx_ir::validateDsfxCompressorParams(g, a, r, t, rat, pd);
}

inline bool validateDsfxParamEq(float centerHz,
                                float bwSemitones,
                                float gainDb) noexcept {
  int64_t c = 0, bw = 0, g = 0;
  if (!quantizeScaledFinite(centerHz, 1.0, c) ||
      !quantizeScaledFinite(bwSemitones, 100.0, bw) ||
      !quantizeScaledFinite(gainDb, 100.0, g)) {
    return false;
  }
  return dxca::efx_ir::validateDsfxParamEqParams(c, bw, g);
}

inline bool validateDsfxWavesReverb(float inGainDb,
                                    float reverbMixDb,
                                    float reverbTimeMs,
                                    float hfRtRatio) noexcept {
  int64_t ig = 0, mx = 0, tUs = 0, hf = 0;
  if (!quantizeScaledFinite(inGainDb, 100.0, ig) ||
      !quantizeScaledFinite(reverbMixDb, 100.0, mx) ||
      !quantizeScaledFinite(reverbTimeMs, 1000.0, tUs) ||
      !quantizeScaledFinite(hfRtRatio, 1000.0, hf)) {
    return false;
  }
  return dxca::efx_ir::validateDsfxWavesReverbParams(ig, mx, tUs, hf);
}

inline bool validateDsfxI3dl2Reverb(int32_t lRoom,
                                    int32_t lRoomHf,
                                    float roomRolloff,
                                    float decayTime,
                                    float decayHfRatio,
                                    int32_t lReflections,
                                    float reflDelay,
                                    int32_t lReverb,
                                    float revDelay,
                                    float diffusionPct,
                                    float densityPct,
                                    float hfRefHz) noexcept {
  int64_t rr = 0, dt = 0, dhf = 0, rd = 0, rvd = 0, df = 0, dn = 0, hfr = 0;
  if (!quantizeScaledFinite(roomRolloff, 1000.0, rr) ||
      !quantizeScaledFinite(decayTime, 1000.0, dt) ||
      !quantizeScaledFinite(decayHfRatio, 1000.0, dhf) ||
      !quantizeScaledFinite(reflDelay, 1.0e6, rd) ||
      !quantizeScaledFinite(revDelay, 1.0e6, rvd) ||
      !quantizeScaledFinite(diffusionPct, 1000.0, df) ||
      !quantizeScaledFinite(densityPct, 1000.0, dn) ||
      !quantizeScaledFinite(hfRefHz, 1.0, hfr)) {
    return false;
  }
  return dxca::efx_ir::validateDsfxI3dl2ReverbParams(
      lRoom, lRoomHf, rr, dt, dhf, lReflections, rd, lReverb, rvd, df, dn, hfr);
}

inline DxcaCmdEfxEffectPayload lowerDsfxWavesReverb(uint32_t effectId,
                                                    float inGainDb,
                                                    float reverbMixDb,
                                                    float reverbTimeMs,
                                                    float hfRtRatio) noexcept {
  const auto ir = dxca::efx_ir::lowerDsfxWavesReverbIr(
      dxca::efx_ir::quantizeFiniteMb(inGainDb, 0),
      dxca::efx_ir::quantizeFiniteMb(reverbMixDb, 0),
      dxca::efx_ir::quantizeFiniteI64(reverbTimeMs, 1.0, 1000),
      dxca::efx_ir::quantizeFiniteI64(hfRtRatio, 1000.0, 500));
  return dxca::efx_ir::packReverbPayload(effectId, DXCA_EFX_EFFECT_REVERB, ir);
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
  const auto ir = dxca::efx_ir::lowerEaxReverbIr(
      lRoom, lRoomHf, 0, lReflections, lReverb, -5,
      7500, dxca::efx_ir::quantizeFiniteI64(diffusionPct, 10.0, 1000),
      dxca::efx_ir::quantizeFiniteI64(decayTime, 1000.0, 1490),
      dxca::efx_ir::quantizeFiniteI64(decayHfRatio, 1000.0, 830),
      dxca::efx_ir::quantizeFiniteI64(reflDelay, 1.0e6, 7000),
      dxca::efx_ir::quantizeFiniteI64(revDelay, 1.0e6, 11000),
      dxca::efx_ir::quantizeFiniteI64(roomRolloff, 1000.0, 0),
      0x20u, false, dxca::efx_ir::quantizeFiniteI64(densityPct, 10.0, 1000));
  return dxca::efx_ir::packReverbPayload(effectId, DXCA_EFX_EFFECT_EAXREVERB, ir);
}

inline DxcaCmdEfxEffectPayload lowerDsfxEcho(uint32_t effectId,
                                             float wetDryPct,
                                             float feedbackPct,
                                             float leftDelayMs,
                                             float rightDelayMs,
                                             int32_t panDelay) noexcept {
  const auto ir = dxca::efx_ir::lowerDsfxEchoIr(
      dxca::efx_ir::quantizeFiniteI64(leftDelayMs, 1000.0, 500000),
      dxca::efx_ir::quantizeFiniteI64(rightDelayMs, 1000.0, 500000),
      dxca::efx_ir::quantizeFiniteI64(feedbackPct, 10.0, 500),
      panDelay,
      dxca::efx_ir::quantizeFiniteI64(wetDryPct, 10.0, 500));
  return dxca::efx_ir::packEchoPayload(effectId, ir);
}

inline DxcaCmdEfxEffectPayload lowerDsfxChorus(uint32_t effectId,
                                               float wetDryPct,
                                               float depthPct,
                                               float feedbackPct,
                                               float freqHz,
                                               int32_t waveform,
                                               float delayMs,
                                               int32_t phase) noexcept {
  const auto ir = dxca::efx_ir::sanitizeModIr(
      false,
      (waveform == 0) ? 1u : 0u,
      dxca::efx_ir::dsfxChorusPhaseDeg(phase),
      dxca::efx_ir::quantizeFiniteI64(freqHz, 1000.0, 1100),
      dxca::efx_ir::quantizeFiniteI64(depthPct, 10.0, 100),
      dxca::efx_ir::quantizeFiniteI64(feedbackPct, 10.0, 0),
      dxca::efx_ir::quantizeFiniteI64(delayMs, 1000.0, 16000),
      dxca::efx_ir::quantizeFiniteI64(wetDryPct, 10.0, 500));
  return dxca::efx_ir::packModPayload(effectId, false, ir);
}

inline DxcaCmdEfxEffectPayload lowerDsfxFlanger(uint32_t effectId,
                                                float wetDryPct,
                                                float depthPct,
                                                float feedbackPct,
                                                float freqHz,
                                                int32_t waveform,
                                                float delayMs,
                                                int32_t phase) noexcept {
  const auto ir = dxca::efx_ir::sanitizeModIr(
      true,
      (waveform == 0) ? 1u : 0u,
      dxca::efx_ir::dsfxChorusPhaseDeg(phase),
      dxca::efx_ir::quantizeFiniteI64(freqHz, 1000.0, 250),
      dxca::efx_ir::quantizeFiniteI64(depthPct, 10.0, 1000),
      dxca::efx_ir::quantizeFiniteI64(feedbackPct, 10.0, -500),
      dxca::efx_ir::quantizeFiniteI64(delayMs, 1000.0, 2000),
      dxca::efx_ir::quantizeFiniteI64(wetDryPct, 10.0, 500));
  return dxca::efx_ir::packModPayload(effectId, true, ir);
}

inline DxcaCmdEfxEffectPayload lowerDsfxDistortion(uint32_t effectId,
                                                   float gainDb,
                                                   float edgePct,
                                                   float postEqCenterHz,
                                                   float postEqBwHz,
                                                   float preLpHz) noexcept {
  const uint32_t gainM =
      dxca::efx_ir::mbToGainMilli(dxca::efx_ir::quantizeFiniteMb(gainDb, -1800), 1000u);
  const auto ir = dxca::efx_ir::sanitizeDistortionIr(
      dxca::efx_ir::quantizeFiniteI64(edgePct, 10.0, 200),
      static_cast<int64_t>(gainM),
      dxca::efx_ir::quantizeFiniteI64(preLpHz, 1.0, 8000),
      dxca::efx_ir::quantizeFiniteI64(postEqCenterHz, 1.0, 2400),
      dxca::efx_ir::quantizeFiniteI64(postEqBwHz, 1.0, 2400));
  return dxca::efx_ir::packDistortionPayload(effectId, ir);
}

inline DxcaCmdEfxEffectPayload lowerDsfxParamEq(uint32_t effectId,
                                                float centerHz,
                                                float bwSemitones,
                                                float gainDb) noexcept {
  const auto ir = dxca::efx_ir::lowerDsfxParamEqIr(
      dxca::efx_ir::quantizeFiniteI64(centerHz, 1.0, 8000),
      dxca::efx_ir::quantizeFiniteI64(bwSemitones, 100.0, 1200),
      dxca::efx_ir::quantizeFiniteMb(gainDb, 0));
  return dxca::efx_ir::packEqualizerPayload(effectId, ir);
}

inline DxcaCmdEfxEffectPayload lowerDsfxCompressor(uint32_t effectId,
                                                   float gainDb,
                                                   float attackMs,
                                                   float releaseMs,
                                                   float thresholdDb,
                                                   float ratio) noexcept {
  const uint32_t makeupM =
      dxca::efx_ir::mbToGainMilli(dxca::efx_ir::quantizeFiniteMb(gainDb, 0), 100000u);
  const auto ir = dxca::efx_ir::sanitizeCompressorIr(
      1u,
      dxca::efx_ir::quantizeFiniteI64(attackMs, 1000.0, 10000),
      dxca::efx_ir::quantizeFiniteI64(releaseMs, 1000.0, 200000),
      dxca::efx_ir::quantizeFiniteI64(thresholdDb, 100.0, -2000),
      dxca::efx_ir::quantizeFiniteI64(ratio, 100.0, 300),
      static_cast<int64_t>(makeupM));
  return dxca::efx_ir::packCompressorPayload(effectId, ir);
}

inline DxcaCmdEfxEffectPayload lowerDsfxGargle(uint32_t effectId,
                                               uint32_t rateHz,
                                               uint32_t waveShape) noexcept {
  const auto g = dxca::efx_ir::lowerDsfxGargleIr(rateHz, waveShape);
  const auto ir = dxca::efx_ir::sanitizeRingModIr(
      static_cast<int64_t>(g.rateHz) * 1000, 0, static_cast<uint32_t>(g.waveform), 1u);
  return dxca::efx_ir::packRingModPayload(effectId, ir);
}

inline float eax10PresetDecaySeconds(uint32_t env) noexcept {
  return static_cast<float>(dxca::efx_ir::eax10PresetDecayMs(env)) * 0.001f;
}

inline DxcaCmdEfxEffectPayload lowerEax10ToEfx(uint32_t effectId,
                                               uint32_t env,
                                               float volume,
                                               float decayTime,
                                               float damping) noexcept {
  const auto ir = dxca::efx_ir::lowerEax10ReverbIr(
      env,
      dxca::efx_ir::quantizeFiniteI64(volume, 1000.0, 0),
      dxca::efx_ir::quantizeFiniteI64(decayTime, 1000.0, 0),
      dxca::efx_ir::quantizeFiniteI64(damping, 1000.0, 500));
  return dxca::efx_ir::packReverbPayload(effectId, DXCA_EFX_EFFECT_EAXREVERB, ir);
}

}  // namespace dxca::dsound
