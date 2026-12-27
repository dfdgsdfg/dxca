// SPDX-License-Identifier: LGPL-2.1-or-later
// @formal-binding: F-XA2-1.2, F-XA2-1.3, F-XA2-2.1, F-XA2-2.2 | lean: DxcaCore.PoolAndQueue, DxcaCore.AssetCodecs, DxcaCore.EfxSchema, DxcaCore.EaxLowering, DxcaCore.SpatialAndCoreAudio | tla: Xa2OperationSet.tla
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <span>
#include <vector>

#include "generated/frontend_math.generated.hpp"
#include "generated/spatial_ca.generated.hpp"
#include "protocol/adpcm_decode.hpp"
#include "protocol/efx_ir.hpp"
#include "protocol/wire_validate.hpp"
#include "dxca/shared_planes.h"

namespace dxca::xaudio2 {

inline constexpr uint16_t kWaveFormatPcm = 0x0001u;
inline constexpr uint16_t kWaveFormatMsAdpcm = 0x0002u;
inline constexpr uint16_t kWaveFormatIeeeFloat = 0x0003u;
inline constexpr uint16_t kWaveFormatImaAdpcm = 0x0011u;
inline constexpr uint16_t kWaveFormatExtensible = 0xFFFEu;

inline constexpr uint32_t kX3dCalculateMatrix = dxca::generated::frontend_math::kX3dCalcMatrix;
inline constexpr uint32_t kX3dCalculateDelay = dxca::generated::frontend_math::kX3dCalcDelay;
inline constexpr uint32_t kX3dCalculateLpfDirect =
    dxca::generated::frontend_math::kX3dCalcLpfDirect;
inline constexpr uint32_t kX3dCalculateLpfReverb =
    dxca::generated::frontend_math::kX3dCalcLpfReverb;
inline constexpr uint32_t kX3dCalculateReverb = dxca::generated::frontend_math::kX3dCalcReverb;
inline constexpr uint32_t kX3dCalculateDoppler = dxca::generated::frontend_math::kX3dCalcDoppler;
inline constexpr uint32_t kX3dCalculateEmitterAngle =
    dxca::generated::frontend_math::kX3dCalcEmitterAngle;
inline constexpr uint32_t kX3dCalculateZeroCenter =
    dxca::generated::frontend_math::kX3dCalcZeroCenter;
inline constexpr uint32_t kX3dCalculateRedirectToLfe =
    dxca::generated::frontend_math::kX3dCalcRedirectToLfe;

using dxca::protocol::clampS16;
using dxca::protocol::decodeImaAdpcmToS16;
using dxca::protocol::decodeMsAdpcmToS16;
using dxca::protocol::ImaAdpcmConfig;
using dxca::protocol::kDefaultMsAdpcmCoefs;
using dxca::protocol::kImaIndexTable;
using dxca::protocol::kImaStepTable;
using dxca::protocol::kMsAdpcmAdaptationTable;
using dxca::protocol::MsAdpcmConfig;
using dxca::protocol::readLeI16;

struct X3dVec3 {
  float x = 0.0f;
  float y = 0.0f;
  float z = 0.0f;
};

struct X3dCone {
  float innerAngle = 0.0f;
  float outerAngle = 0.0f;
  float innerVolume = 1.0f;
  float outerVolume = 1.0f;
  float innerLpf = 0.0f;
  float outerLpf = 1.0f;
  float innerReverb = 0.0f;
  float outerReverb = 1.0f;
};

struct X3dDistancePoint {
  float distance = 0.0f;
  float dspSetting = 1.0f;
};

struct X3dListenerDesc {
  X3dVec3 orientFront{0.0f, 0.0f, 1.0f};
  X3dVec3 orientTop{0.0f, 1.0f, 0.0f};
  X3dVec3 position{0.0f, 0.0f, 0.0f};
  X3dVec3 velocity{0.0f, 0.0f, 0.0f};
  const X3dCone* cone = nullptr;
};

struct X3dEmitterDesc {
  const X3dCone* cone = nullptr;
  X3dVec3 orientFront{0.0f, 0.0f, 1.0f};
  X3dVec3 orientTop{0.0f, 1.0f, 0.0f};
  X3dVec3 position{0.0f, 0.0f, 0.0f};
  X3dVec3 velocity{0.0f, 0.0f, 0.0f};
  float innerRadius = 0.0f;
  float innerRadiusAngle = 0.0f;
  uint32_t channelCount = 1;
  float channelRadius = 0.0f;
  const float* channelAzimuths = nullptr;
  const X3dDistancePoint* volumeCurve = nullptr;
  uint32_t volumeCurveCount = 0;
  const X3dDistancePoint* lfeCurve = nullptr;
  uint32_t lfeCurveCount = 0;
  const X3dDistancePoint* lpfDirectCurve = nullptr;
  uint32_t lpfDirectCurveCount = 0;
  const X3dDistancePoint* lpfReverbCurve = nullptr;
  uint32_t lpfReverbCurveCount = 0;
  const X3dDistancePoint* reverbCurve = nullptr;
  uint32_t reverbCurveCount = 0;
  float curveDistanceScaler = 1.0f;
  float dopplerScaler = 1.0f;
};

struct X3dHandleState {
  uint32_t speakerChannelMask = 0x3u;
  float speedOfSound = 343.5f;
};

struct X3dSettingsOut {
  float* matrixCoefficients = nullptr;
  float* delayTimes = nullptr;
  uint32_t srcChannelCount = 1;
  uint32_t dstChannelCount = 2;
  float lpfDirectCoefficient = 1.0f;
  float lpfReverbCoefficient = 1.0f;
  float reverbLevel = 0.0f;
  float dopplerFactor = 1.0f;
  float emitterToListenerAngle = 0.0f;
  float emitterToListenerDistance = 0.0f;
  float emitterVelocityComponent = 0.0f;
  float listenerVelocityComponent = 0.0f;
};

inline X3dVec3 normalizeOr(X3dVec3 v, X3dVec3 fallback) {
  const float lenSq = v.x * v.x + v.y * v.y + v.z * v.z;
  if (!std::isfinite(lenSq) || lenSq < 1e-12f) {
    return fallback;
  }
  const float inv = 1.0f / std::sqrt(lenSq);
  return {v.x * inv, v.y * inv, v.z * inv};
}

inline float dot3(X3dVec3 a, X3dVec3 b) {
  return a.x * b.x + a.y * b.y + a.z * b.z;
}

inline X3dVec3 cross3(X3dVec3 a, X3dVec3 b) {
  return {
      a.y * b.z - a.z * b.y,
      a.z * b.x - a.x * b.z,
      a.x * b.y - a.y * b.x,
  };
}

inline uint64_t x3dToNonnegMilli(float v, uint64_t fallback) noexcept {
  if (!std::isfinite(v)) return fallback;
  if (v <= 0.0f) return 0u;
  const double scaled = std::min(static_cast<double>(v) * 1000.0, 1.0e9);
  return static_cast<uint64_t>(std::llround(scaled));
}

inline float evalCurve(const X3dDistancePoint* pts, uint32_t count, float normDist, float fallback,
                       uint64_t maxValMilli = 2000u) {
  if (!pts || count == 0u || !std::isfinite(normDist)) {
    return fallback;
  }
  const uint64_t fbMilli = x3dToNonnegMilli(fallback, 0u);
  const uint64_t ndMilli = x3dToNonnegMilli(normDist, 0u);
  const uint64_t d0 = x3dToNonnegMilli(pts[0].distance, 0u);
  const uint64_t v0 = x3dToNonnegMilli(pts[0].dspSetting, fbMilli);
  if (count == 1u || dxca::generated::spatial_ca::x3dCurveSegmentMatches(ndMilli, d0)) {
    return static_cast<float>(dxca::generated::spatial_ca::x3dLerpCurveSegmentMilli(
               d0, v0, d0, v0, ndMilli, maxValMilli)) *
           0.001f;
  }
  for (uint32_t i = 1; i < count; ++i) {
    const uint64_t segD0 = x3dToNonnegMilli(pts[i - 1].distance, 0u);
    const uint64_t segD1 = x3dToNonnegMilli(pts[i].distance, segD0);
    if (dxca::generated::spatial_ca::x3dCurveSegmentMatches(ndMilli, segD1)) {
      const uint64_t segV0 = x3dToNonnegMilli(pts[i - 1].dspSetting, fbMilli);
      const uint64_t segV1 = x3dToNonnegMilli(pts[i].dspSetting, fbMilli);
      return static_cast<float>(dxca::generated::spatial_ca::x3dLerpCurveSegmentMilli(
                 segD0, segV0, segD1, segV1, ndMilli, maxValMilli)) *
             0.001f;
    }
  }
  const uint64_t dLast = x3dToNonnegMilli(pts[count - 1].distance, 0u);
  const uint64_t vLast = x3dToNonnegMilli(pts[count - 1].dspSetting, fbMilli);
  return static_cast<float>(dxca::generated::spatial_ca::x3dLerpCurveSegmentMilli(
             dLast, vLast, dLast, vLast, ndMilli, maxValMilli)) *
         0.001f;
}

inline float evalConeGain(const X3dCone& cone, float cosAngle, bool isLpf, bool isReverb) {
  const float safeCos = std::isfinite(cosAngle) ? std::clamp(cosAngle, -1.0f, 1.0f) : 1.0f;
  const float angle = std::acos(safeCos) * 2.0f;
  const float innerVal = isLpf ? cone.innerLpf : (isReverb ? cone.innerReverb : cone.innerVolume);
  const float outerVal = isLpf ? cone.outerLpf : (isReverb ? cone.outerReverb : cone.outerVolume);
  const uint64_t maxMilli = isLpf ? 1000u : 2000u;
  const uint32_t resMilli = dxca::generated::spatial_ca::x3dEvalConeMilli(
      x3dToNonnegMilli(angle, 0u), x3dToNonnegMilli(cone.innerAngle, 0u),
      x3dToNonnegMilli(cone.outerAngle, 0u), x3dToNonnegMilli(innerVal, isLpf ? 0u : 1000u),
      x3dToNonnegMilli(outerVal, isLpf ? 0u : 1000u), maxMilli);
  return static_cast<float>(resMilli) * 0.001f;
}

inline bool x3dAudioInit(uint32_t speakerChannelMask, float speedOfSound,
                         X3dHandleState& outState) {
  const int64_t speedMmPerSec =
      (std::isfinite(speedOfSound) && speedOfSound > 0.0f)
          ? std::max<int64_t>(1, dxca::efx_ir::quantizeFiniteI64(speedOfSound, 1000.0, 1))
          : 0;
  const uint32_t resolvedMask =
      dxca::generated::spatial_ca::x3dResolveInitMask(speakerChannelMask, speedMmPerSec);
  if (resolvedMask == 0u) {
    return false;
  }
  outState.speakerChannelMask = resolvedMask;
  outState.speedOfSound = speedOfSound;
  return true;
}

inline void x3dAudioCalculate(const X3dHandleState& state, const X3dListenerDesc& listener,
                              const X3dEmitterDesc& emitter, uint32_t flags, X3dSettingsOut& out) {
  const X3dVec3 delta{
      (std::isfinite(emitter.position.x) ? emitter.position.x : 0.0f) -
          (std::isfinite(listener.position.x) ? listener.position.x : 0.0f),
      (std::isfinite(emitter.position.y) ? emitter.position.y : 0.0f) -
          (std::isfinite(listener.position.y) ? listener.position.y : 0.0f),
      (std::isfinite(emitter.position.z) ? emitter.position.z : 0.0f) -
          (std::isfinite(listener.position.z) ? listener.position.z : 0.0f),
  };
  const float rawDistSq = dot3(delta, delta);
  const float dist = (std::isfinite(rawDistSq) && rawDistSq > 0.0f) ? std::sqrt(rawDistSq) : 0.0f;
  const float scaler =
      (std::isfinite(emitter.curveDistanceScaler) && emitter.curveDistanceScaler > 0.0f)
          ? emitter.curveDistanceScaler
          : 1.0f;
  const float normDist = dist / scaler;
  const uint64_t normDistMilli = x3dToNonnegMilli(normDist, 0u);
  const uint64_t distMm = x3dToNonnegMilli(dist, 0u);
  const X3dVec3 forward = normalizeOr(listener.orientFront, {0.0f, 0.0f, 1.0f});
  const X3dVec3 top = normalizeOr(listener.orientTop, {0.0f, 1.0f, 0.0f});
  const X3dVec3 right = normalizeOr(cross3(top, forward), {1.0f, 0.0f, 0.0f});
  const X3dVec3 toEmitter =
      dist > 1e-6f ? X3dVec3{delta.x / dist, delta.y / dist, delta.z / dist} : forward;

  const X3dVec3 safeEmVel{
      std::isfinite(emitter.velocity.x) ? emitter.velocity.x : 0.0f,
      std::isfinite(emitter.velocity.y) ? emitter.velocity.y : 0.0f,
      std::isfinite(emitter.velocity.z) ? emitter.velocity.z : 0.0f,
  };
  const X3dVec3 safeLisVel{
      std::isfinite(listener.velocity.x) ? listener.velocity.x : 0.0f,
      std::isfinite(listener.velocity.y) ? listener.velocity.y : 0.0f,
      std::isfinite(listener.velocity.z) ? listener.velocity.z : 0.0f,
  };
  out.emitterToListenerDistance = dist;
  out.emitterVelocityComponent = dot3(safeEmVel, toEmitter);
  out.listenerVelocityComponent = dot3(safeLisVel, toEmitter);

  float emitterAngle = 0.0f;
  if (dxca::generated::spatial_ca::x3dShouldWriteEmitterAngle(flags, emitter.cone != nullptr)) {
    const X3dVec3 emFront = normalizeOr(emitter.orientFront, {0.0f, 0.0f, 1.0f});
    const X3dVec3 emToListener{-toEmitter.x, -toEmitter.y, -toEmitter.z};
    emitterAngle = std::acos(std::clamp(dot3(emFront, emToListener), -1.0f, 1.0f));
    out.emitterToListenerAngle = emitterAngle;
  }

  // Lean-proved X3DAudio default curves: inverse-distance Volume, linear LFE,
  // (0,1)->(1,0.75) LPFDirect, flat 0.75 LPFReverb, and (0,0)->(1,0.25) Reverb.
  const float defaultVol =
      static_cast<float>(dxca::generated::spatial_ca::x3dDefaultVolumeGainMilli(normDistMilli)) *
      0.001f;
  const float defaultLfe =
      static_cast<float>(dxca::generated::spatial_ca::x3dDefaultLfeGainMilli(normDistMilli)) *
      0.001f;
  const float defaultLpfDirect =
      static_cast<float>(dxca::generated::spatial_ca::x3dDefaultLpfDirectMilli(normDistMilli)) *
      0.001f;
  const float defaultLpfReverb =
      static_cast<float>(dxca::generated::spatial_ca::x3dDefaultLpfReverbMilli(normDistMilli)) *
      0.001f;
  const float defaultReverb =
      static_cast<float>(dxca::generated::spatial_ca::x3dDefaultReverbGainMilli(normDistMilli)) *
      0.001f;

  uint32_t distGainMilli = static_cast<uint32_t>(x3dToNonnegMilli(
      evalCurve(emitter.volumeCurve, emitter.volumeCurveCount, normDist, defaultVol, 2000u), 0u));
  uint32_t lpfDirectMilli = static_cast<uint32_t>(
      x3dToNonnegMilli(evalCurve(emitter.lpfDirectCurve, emitter.lpfDirectCurveCount, normDist,
                                 defaultLpfDirect, 1000u),
                       1000u));
  uint32_t lpfReverbMilli = static_cast<uint32_t>(
      x3dToNonnegMilli(evalCurve(emitter.lpfReverbCurve, emitter.lpfReverbCurveCount, normDist,
                                 defaultLpfReverb, 1000u),
                       750u));
  uint32_t reverbLevelMilli = static_cast<uint32_t>(x3dToNonnegMilli(
      evalCurve(emitter.reverbCurve, emitter.reverbCurveCount, normDist, defaultReverb, 2000u),
      0u));

  auto applyCone = [&](const X3dCone& cone, float cosAngle) {
    const uint64_t volConeM = x3dToNonnegMilli(evalConeGain(cone, cosAngle, false, false), 1000u);
    const uint64_t lpfRawM = x3dToNonnegMilli(evalConeGain(cone, cosAngle, true, false), 0u);
    const uint32_t lpfFactorM = dxca::generated::spatial_ca::x3dCombineConeLpfMilli(lpfRawM);
    const uint64_t revConeM = x3dToNonnegMilli(evalConeGain(cone, cosAngle, false, true), 1000u);
    distGainMilli =
        dxca::generated::spatial_ca::x3dCombineGainMilli(distGainMilli, volConeM, 2000u);
    lpfDirectMilli =
        dxca::generated::spatial_ca::x3dCombineGainMilli(lpfDirectMilli, lpfFactorM, 1000u);
    lpfReverbMilli =
        dxca::generated::spatial_ca::x3dCombineGainMilli(lpfReverbMilli, lpfFactorM, 1000u);
    reverbLevelMilli =
        dxca::generated::spatial_ca::x3dCombineGainMilli(reverbLevelMilli, revConeM, 2000u);
  };

  if (emitter.cone != nullptr) {
    const X3dVec3 emFront = normalizeOr(emitter.orientFront, {0.0f, 0.0f, 1.0f});
    const X3dVec3 emToListener{-toEmitter.x, -toEmitter.y, -toEmitter.z};
    applyCone(*emitter.cone, dot3(emFront, emToListener));
  }
  if (listener.cone != nullptr) {
    applyCone(*listener.cone, dot3(forward, toEmitter));
  }
  const float distGain = static_cast<float>(std::min(distGainMilli, 2000u)) * 0.001f;

  if (dxca::generated::spatial_ca::x3dShouldWriteFlaggedOutput(flags, 0u)) {
    out.lpfDirectCoefficient = static_cast<float>(std::min(lpfDirectMilli, 1000u)) * 0.001f;
  }
  if (dxca::generated::spatial_ca::x3dShouldWriteFlaggedOutput(flags, 1u)) {
    out.lpfReverbCoefficient = static_cast<float>(std::min(lpfReverbMilli, 1000u)) * 0.001f;
  }
  if (dxca::generated::spatial_ca::x3dShouldWriteFlaggedOutput(flags, 2u)) {
    out.reverbLevel = static_cast<float>(std::min(reverbLevelMilli, 2000u)) * 0.001f;
  }

  if (dxca::generated::spatial_ca::x3dShouldWriteFlaggedOutput(flags, 3u)) {
    const uint32_t dopplerM = dxca::generated::spatial_ca::x3dComputeDopplerMilli(
        dxca::efx_ir::quantizeFiniteI64(state.speedOfSound, 1000.0, 343500),
        dxca::efx_ir::quantizeFiniteI64(emitter.dopplerScaler, 1000.0, 0),
        dxca::efx_ir::quantizeFiniteI64(out.listenerVelocityComponent, 1000.0, 0),
        dxca::efx_ir::quantizeFiniteI64(out.emitterVelocityComponent, 1000.0, 0));
    out.dopplerFactor = static_cast<float>(dopplerM) * 0.001f;
  }

  // Strict Lean-proved 0-channel OOB guards for matrixCoefficients and delayTimes.
  const uint32_t srcCh = out.srcChannelCount;
  const uint32_t dstCh = out.dstChannelCount;
  const float basePan = dist > 1e-6f ? std::clamp(dot3(toEmitter, right), -1.0f, 1.0f) : 0.0f;
  const float baseFront = dist > 1e-6f ? std::clamp(dot3(toEmitter, forward), -1.0f, 1.0f) : 1.0f;

  if (dxca::generated::spatial_ca::x3dShouldWriteMatrix(flags, srcCh, dstCh) &&
      out.matrixCoefficients != nullptr) {
    const uint64_t lfeGainMilli = x3dToNonnegMilli(
        evalCurve(emitter.lfeCurve, emitter.lfeCurveCount, normDist, defaultLfe, 2000u), 0u);
    const uint32_t innerSpreadMilli = dxca::generated::spatial_ca::x3dComputeInnerSpreadMilli(
        distMm, x3dToNonnegMilli(emitter.innerRadius, 0u),
        x3dToNonnegMilli(emitter.innerRadiusAngle, 0u));
    const float innerSpread = static_cast<float>(innerSpreadMilli) * 0.001f;
    const bool hasSurround =
        dxca::generated::spatial_ca::x3dHasSurroundSpeakers(state.speakerChannelMask);

    std::fill(out.matrixCoefficients, out.matrixCoefficients + static_cast<size_t>(srcCh) * dstCh,
              0.0f);
    for (uint32_t s = 0; s < srcCh; ++s) {
      // X3DAudio / XAudio2 SetOutputMatrix layout: destination-major matrix[d * srcCh + s].
      const bool isDedicatedLfeSrc = (srcCh > 1u && emitter.channelAzimuths != nullptr &&
                                      std::isfinite(emitter.channelAzimuths[s]) &&
                                      dxca::generated::spatial_ca::x3dIsDedicatedLfeAzimuth(
                                          x3dToNonnegMilli(emitter.channelAzimuths[s], 0u)));
      if (isDedicatedLfeSrc) {
        for (uint32_t d = 0u; d < dstCh; ++d) {
          const uint32_t role = dxca::generated::spatial_ca::x3dSpeakerRoleForSlot(
              state.speakerChannelMask, d, dstCh);
          out.matrixCoefficients[static_cast<size_t>(d) * srcCh + s] =
              static_cast<float>(dxca::generated::spatial_ca::x3dComputeDedicatedLfeSlotGainMilli(
                  role, lfeGainMilli)) *
              0.001f;
        }
        continue;
      }

      float pan = basePan * innerSpread;
      float frontDot = baseFront;
      if (srcCh > 1u && emitter.channelAzimuths != nullptr) {
        const float az = emitter.channelAzimuths[s];
        if (std::isfinite(az)) {
          const uint32_t radWeightM =
              dxca::generated::spatial_ca::x3dComputeChannelRadiusWeightMilli(
                  distMm, x3dToNonnegMilli(emitter.channelRadius, 0u));
          const float radWeight = static_cast<float>(radWeightM) * 0.001f;
          pan = std::clamp(pan * (1.0f - radWeight) + std::sin(az) * radWeight, -1.0f, 1.0f);
          frontDot =
              std::clamp(frontDot * (1.0f - radWeight) + std::cos(az) * radWeight, -1.0f, 1.0f);
        }
      }

      const float theta = (pan + 1.0f) * 0.25f * 3.14159265358979323846f;
      const uint64_t lBaseMilli = x3dToNonnegMilli(std::cos(theta) * distGain, 0u);
      const uint64_t rBaseMilli = x3dToNonnegMilli(std::sin(theta) * distGain, 0u);
      const int64_t panMilli = dxca::efx_ir::quantizeFiniteI64(pan, 1000.0, 0);
      const int64_t frontDotMilli = dxca::efx_ir::quantizeFiniteI64(frontDot, 1000.0, 0);

      for (uint32_t d = 0u; d < dstCh; ++d) {
        const uint32_t role =
            dxca::generated::spatial_ca::x3dSpeakerRoleForSlot(state.speakerChannelMask, d, dstCh);
        const uint32_t slotGainM = dxca::generated::spatial_ca::x3dComputeSpeakerSlotGainMilli(
            role, flags, emitter.lfeCurve != nullptr, hasSurround, distGainMilli, lBaseMilli,
            rBaseMilli, lfeGainMilli, panMilli, frontDotMilli);
        out.matrixCoefficients[static_cast<size_t>(d) * srcCh + s] =
            static_cast<float>(slotGainM) * 0.001f;
      }
    }
  }

  // Relative inter-channel delay (ITD) in [0.0, 0.6] ms via Lean-proved x3dComputeRelativeDelayMicro.
  if (dxca::generated::spatial_ca::x3dShouldWriteDelay(flags, dstCh) && out.delayTimes != nullptr) {
    const int64_t panMilli = dxca::efx_ir::quantizeFiniteI64(basePan, 1000.0, 0);
    for (uint32_t d = 0u; d < dstCh; ++d) {
      const uint32_t role =
          dxca::generated::spatial_ca::x3dSpeakerRoleForSlot(state.speakerChannelMask, d, dstCh);
      const bool isLeft = dxca::generated::spatial_ca::x3dRoleIsLeft(role);
      const bool isRight = dxca::generated::spatial_ca::x3dRoleIsRight(role);
      const uint32_t delayUs =
          dxca::generated::spatial_ca::x3dComputeRelativeDelayMicro(panMilli, isLeft, isRight);
      out.delayTimes[d] = static_cast<float>(delayUs) * 0.001f;
    }
  }
}

#pragma pack(push, 1)
struct DxcaXAudio2FxReverbParams {
  float wetDryMix = 100.0f;
  uint32_t reflectionsDelay = 5u;
  uint8_t reverbDelay = 5u;
  uint8_t rearDelay = 5u;
  uint8_t positionLeft = 6u;
  uint8_t positionRight = 6u;
  uint8_t positionMatrixLeft = 27u;
  uint8_t positionMatrixRight = 27u;
  uint8_t earlyDiffusion = 8u;
  uint8_t lateDiffusion = 8u;
  uint8_t lowEqGain = 8u;
  uint8_t lowEqCutoff = 4u;
  uint8_t highEqGain = 8u;
  uint8_t highEqCutoff = 4u;
  float roomFilterFreq = 5000.0f;
  float roomFilterMain = 0.0f;
  float roomFilterHf = 0.0f;
  float reflectionsGain = 0.0f;
  float reverbGain = 0.0f;
  float decayTime = 1.0f;
  float density = 100.0f;
  float roomSize = 100.0f;
};
static_assert(sizeof(DxcaXAudio2FxReverbParams) == 52u);

struct DxcaXAudio2FxReverbParams28 {
  float wetDryMix = 100.0f;
  uint32_t reflectionsDelay = 5u;
  uint8_t reverbDelay = 5u;
  uint8_t rearDelay = 5u;
  uint8_t sideDelay = 5u;
  uint8_t positionLeft = 6u;
  uint8_t positionRight = 6u;
  uint8_t positionMatrixLeft = 27u;
  uint8_t positionMatrixRight = 27u;
  uint8_t earlyDiffusion = 8u;
  uint8_t lateDiffusion = 8u;
  uint8_t lowEqGain = 8u;
  uint8_t lowEqCutoff = 4u;
  uint8_t highEqGain = 8u;
  uint8_t highEqCutoff = 4u;
  float roomFilterFreq = 5000.0f;
  float roomFilterMain = 0.0f;
  float roomFilterHf = 0.0f;
  float reflectionsGain = 0.0f;
  float reverbGain = 0.0f;
  float decayTime = 1.0f;
  float density = 100.0f;
  float roomSize = 100.0f;
};
static_assert(sizeof(DxcaXAudio2FxReverbParams28) == 53u);

struct DxcaXAudio2FxReverbParams29 {
  float wetDryMix = 100.0f;
  uint32_t reflectionsDelay = 5u;
  uint8_t reverbDelay = 5u;
  uint8_t rearDelay = 5u;
  uint8_t sideDelay = 5u;
  uint8_t positionLeft = 6u;
  uint8_t positionRight = 6u;
  uint8_t positionMatrixLeft = 27u;
  uint8_t positionMatrixRight = 27u;
  uint8_t earlyDiffusion = 8u;
  uint8_t lateDiffusion = 8u;
  uint8_t lowEqGain = 8u;
  uint8_t lowEqCutoff = 4u;
  uint8_t highEqGain = 8u;
  uint8_t highEqCutoff = 4u;
  float roomFilterFreq = 5000.0f;
  float roomFilterMain = 0.0f;
  float roomFilterHf = 0.0f;
  float reflectionsGain = 0.0f;
  float reverbGain = 0.0f;
  float decayTime = 1.0f;
  float density = 100.0f;
  float roomSize = 100.0f;
  int32_t disableLateField = 0;
};
static_assert(sizeof(DxcaXAudio2FxReverbParams29) == 57u);
#pragma pack(pop)

struct EfxReverbScalarParams {
  float density = 1.0f;
  float diffusion = 1.0f;
  float gain = 0.32f;
  float gainHf = 0.89f;
  float decayTime = 1.49f;
  float decayHfRatio = 0.83f;
  float reflectionsGain = 0.05f;
  float reflectionsDelay = 0.007f;
  float lateReverbGain = 1.26f;
  float lateReverbDelay = 0.011f;
  float hfReference = 5000.0f;
  float wetGain = 1.0f;
};

inline float mbToLinearClamped(float db, float minLin, float maxLin) {
  if (!std::isfinite(db)) {
    return minLin;
  }
  const float lin = std::pow(10.0f, db / 20.0f);
  return std::clamp(lin, minLin, maxLin);
}

inline EfxReverbScalarParams reverbParamsToEfx(const DxcaXAudio2FxReverbParams& in,
                                               bool disableLateField = false) {
  const auto xr = dxca::efx_ir::lowerXa2ReverbIr(
      dxca::efx_ir::quantizeFiniteI64(in.wetDryMix, 1000.0, 100000),
      dxca::efx_ir::quantizeFiniteI64(in.density, 1000.0, 100000),
      static_cast<int64_t>(in.lateDiffusion), static_cast<int64_t>(in.highEqGain),
      dxca::efx_ir::quantizeFiniteMb(in.roomFilterMain, -10000),
      dxca::efx_ir::quantizeFiniteMb(in.roomFilterHf, -10000),
      dxca::efx_ir::quantizeFiniteMb(in.reflectionsGain, -10000),
      dxca::efx_ir::quantizeFiniteMb(in.reverbGain, -10000),
      static_cast<int64_t>(in.reflectionsDelay), static_cast<int64_t>(in.reverbDelay),
      dxca::efx_ir::quantizeFiniteI64(in.decayTime, 1000.0, 1000),
      dxca::efx_ir::quantizeFiniteI64(in.roomFilterFreq, 1.0, 5000), disableLateField);
  const auto& r = xr.reverb;
  EfxReverbScalarParams out{};
  out.density = static_cast<float>(r.densityMilli) * 0.001f;
  out.diffusion = static_cast<float>(r.diffusionMilli) * 0.001f;
  out.gain = static_cast<float>(r.gainMilli) * 0.001f;
  out.gainHf = static_cast<float>(r.gainHfMilli) * 0.001f;
  out.decayTime = static_cast<float>(r.decayTimeMs) * 0.001f;
  out.decayHfRatio = static_cast<float>(r.decayHfRatioMilli) * 0.001f;
  out.reflectionsGain = static_cast<float>(r.reflGainMilli) * 0.001f;
  out.reflectionsDelay = static_cast<float>(r.reflDelayUs) * 1.0e-6f;
  out.lateReverbGain = static_cast<float>(r.lateGainMilli) * 0.001f;
  out.lateReverbDelay = static_cast<float>(r.lateDelayUs) * 1.0e-6f;
  out.hfReference = static_cast<float>(xr.hfRefHz);
  out.wetGain = static_cast<float>(xr.wetGainMilli) * 0.001f;
  return out;
}

enum class XaFilterType : uint32_t {
  LowPass = 0,
  BandPass = 1,
  HighPass = 2,
  Notch = 3,
  LowPassOnePole = 4,
  HighPassOnePole = 5,
};

struct EfxFilterScalarParams {
  uint32_t filterType = 0u;  // 0=none, 1=lowpass, 2=highpass, 3=bandpass
  float gain = 1.0f;
  float gainHf = 1.0f;
  float gainLf = 1.0f;
};

inline EfxFilterScalarParams filterParamsToEfx(XaFilterType type, float omegaRadians,
                                               float oneOverQ) {
  const auto f = dxca::efx_ir::lowerXa2FilterIr(
      static_cast<uint32_t>(type), dxca::efx_ir::quantizeFiniteI64(omegaRadians, 1000.0, 1000),
      dxca::efx_ir::quantizeFiniteI64(oneOverQ, 1000.0, 1000));
  EfxFilterScalarParams out{};
  out.filterType = static_cast<uint32_t>(f.filterType);
  out.gain = static_cast<float>(f.gainMilli) * 0.001f;
  out.gainHf = static_cast<float>(f.gainHfMilli) * 0.001f;
  out.gainLf = static_cast<float>(f.gainLfMilli) * 0.001f;
  return out;
}

inline void computeMatrixGainPan(uint32_t srcChannels, uint32_t dstChannels, const float* matrix,
                                 float voiceVolume, float& outLinearGain, float& outPan) {
  const float clampedVol = std::isfinite(voiceVolume) ? std::max(0.0f, voiceVolume) : 1.0f;
  if (!matrix || srcChannels == 0u || dstChannels == 0u) {
    outLinearGain = clampedVol;
    outPan = 0.0f;
    return;
  }
  auto safeMag = [](float v) noexcept -> float { return std::isfinite(v) ? std::fabs(v) : 0.0f; };
  if (dstChannels == 1u) {
    float sum = 0.0f;
    for (uint32_t s = 0; s < srcChannels; ++s) {
      sum += safeMag(matrix[s]);
    }
    const uint64_t sumM = static_cast<uint64_t>(
        std::max<int64_t>(0, dxca::efx_ir::quantizeFiniteI64(sum, 1000.0, 0)));
    const auto gp = dxca::generated::spatial_ca::computeMatrixGainPanMilli(sumM, sumM, 16000u);
    outLinearGain = clampedVol * (static_cast<float>(gp.gainMilli) * 0.001f);
    outPan = 0.0f;
    return;
  }
  float leftSum = 0.0f;
  float rightSum = 0.0f;
  // XAudio2/XACT level matrix layout: matrix[dst * srcChannels + src] (dst rows x src cols).
  auto matAt = [matrix, srcChannels](uint32_t d, uint32_t s) noexcept -> float {
    return matrix[static_cast<size_t>(d) * srcChannels + s];
  };
  for (uint32_t s = 0u; s < srcChannels; ++s) {
    leftSum += safeMag(matAt(0u, s));
    rightSum += safeMag(matAt(1u, s));
    if (dstChannels == 3u) {
      const float c = safeMag(matAt(2u, s)) * 0.70710678f;
      leftSum += c;
      rightSum += c;
    } else if (dstChannels == 4u) {
      leftSum += safeMag(matAt(2u, s)) * 0.70710678f;
      rightSum += safeMag(matAt(3u, s)) * 0.70710678f;
    } else if (dstChannels >= 5u) {
      const float c = safeMag(matAt(2u, s)) * 0.70710678f;
      leftSum += c;
      rightSum += c;
      if (dstChannels >= 6u) {
        const float lfe = safeMag(matAt(3u, s)) * 0.5f;
        leftSum += lfe;
        rightSum += lfe;
        leftSum += safeMag(matAt(4u, s)) * 0.70710678f;
        rightSum += safeMag(matAt(5u, s)) * 0.70710678f;
        if (dstChannels >= 8u) {
          leftSum += safeMag(matAt(6u, s)) * 0.70710678f;
          rightSum += safeMag(matAt(7u, s)) * 0.70710678f;
        }
      } else {
        leftSum += safeMag(matAt(3u, s)) * 0.70710678f;
        rightSum += safeMag(matAt(4u, s)) * 0.70710678f;
      }
    }
  }
  const uint64_t lM = static_cast<uint64_t>(
      std::max<int64_t>(0, dxca::efx_ir::quantizeFiniteI64(leftSum, 1000.0, 0)));
  const uint64_t rM = static_cast<uint64_t>(
      std::max<int64_t>(0, dxca::efx_ir::quantizeFiniteI64(rightSum, 1000.0, 0)));
  const auto gp = dxca::generated::spatial_ca::computeMatrixGainPanMilli(lM, rM, 16000u);
  outLinearGain = clampedVol * (static_cast<float>(gp.gainMilli) * 0.001f);
  outPan = static_cast<float>(gp.panMilli) * 0.001f;
}

struct XaQueuedBufferDesc {
  uintptr_t context = 0u;
  uint64_t decodedFrames = 0u;
  uint64_t decodedBytes = 0u;
  uint64_t effectiveFrames = 0u;
  bool endOfStream = false;
  uint32_t loopCount = 0u;
  uint32_t bufferId = 0u;
  bool infiniteLoop = false;
  uint32_t loopStartFrame = 0u;
  uint32_t loopLengthFrames = 0u;
};

struct XaCallbackEvent {
  enum class Kind {
    BufferStart,
    BufferEnd,
    LoopEnd,
    StreamEnd,
  };
  Kind kind = Kind::BufferStart;
  uintptr_t context = 0u;
};

class XAudio2QueueShadow {
public:
  void reset() {
    entries_.clear();
    baseCompletedSamples_ = 0u;
    nextCumulativeByte_ = 0u;
    lastRawPlayBytes_ = 0u;
    totalBytesPerFrame_ = 4u;
    processedBeforeQueueReset_ = 0u;
    eosResetPending_ = false;
  }

  void setBytesPerFrame(uint32_t bytesPerFrame) {
    totalBytesPerFrame_ = std::max(1u, bytesPerFrame);
  }

  bool enqueue(const XaQueuedBufferDesc& desc) {
    bool didResetForNewStream = false;
    if (eosResetPending_ && entries_.empty()) {
      baseCompletedSamples_ = 0u;
      eosResetPending_ = false;
      didResetForNewStream = true;
    }
    Entry e{};
    e.desc = desc;
    const uint64_t effFrames =
        desc.effectiveFrames > 0u ? desc.effectiveFrames : desc.decodedFrames;
    e.effectiveFrames = effFrames;
    e.startCumulativeByte = nextCumulativeByte_;
    const uint64_t spanBytes = effFrames * static_cast<uint64_t>(totalBytesPerFrame_);
    e.endCumulativeByte = nextCumulativeByte_ + spanBytes;
    nextCumulativeByte_ = e.endCumulativeByte;
    entries_.push_back(e);
    return didResetForNewStream;
  }

  uint32_t advanceCursor(uint64_t rawPlayByteOffset, uint32_t rawBuffersProcessed,
                         std::vector<XaCallbackEvent>& outEvents) {
    outEvents.clear();
    lastRawPlayBytes_ = rawPlayByteOffset;
    if (entries_.empty()) {
      return 0u;
    }

    const auto countPlan = dxca::generated::frontend_math::queueAdvance(
        static_cast<uint32_t>(entries_.size()), processedBeforeQueueReset_, rawBuffersProcessed);
    size_t completedCount = 0u;
    for (size_t i = 0u; i < entries_.size(); ++i) {
      auto& e = entries_[i];
      const bool doneByBufferCount = i < static_cast<size_t>(countPlan.completed);
      const bool doneByByte =
          e.endCumulativeByte > e.startCumulativeByte && rawPlayByteOffset >= e.endCumulativeByte;
      const bool done = doneByBufferCount || doneByByte;

      if (!e.started && (rawPlayByteOffset >= e.startCumulativeByte || done || i == 0u)) {
        e.started = true;
        outEvents.push_back({XaCallbackEvent::Kind::BufferStart, e.desc.context});
      }
      if (done && !e.ended) {
        e.ended = true;
        if (e.desc.loopCount > 0u) {
          outEvents.push_back({XaCallbackEvent::Kind::LoopEnd, e.desc.context});
        }
        outEvents.push_back({XaCallbackEvent::Kind::BufferEnd, e.desc.context});
        if (e.desc.endOfStream) {
          outEvents.push_back({XaCallbackEvent::Kind::StreamEnd, e.desc.context});
          eosResetPending_ = true;
        }
        baseCompletedSamples_ += e.effectiveFrames;
        ++completedCount;
      }
    }

    if (completedCount > 0u) {
      processedBeforeQueueReset_ =
          (completedCount == static_cast<size_t>(countPlan.completed))
              ? static_cast<uint32_t>(countPlan.nextWatermark)
              : (processedBeforeQueueReset_ + static_cast<uint32_t>(completedCount));
      entries_.erase(entries_.begin(), entries_.begin() + static_cast<ptrdiff_t>(completedCount));
    }
    return static_cast<uint32_t>(entries_.size());
  }

  uint32_t flush(std::vector<XaCallbackEvent>& outEvents) {
    outEvents.clear();
    const auto plan = dxca::generated::frontend_math::queueFlush(
        static_cast<uint32_t>(entries_.size()), processedBeforeQueueReset_);
    uint32_t flushed = 0u;
    for (const auto& e : entries_) {
      if (!e.ended) {
        outEvents.push_back({XaCallbackEvent::Kind::BufferEnd, e.desc.context});
        ++flushed;
      }
    }
    processedBeforeQueueReset_ = (flushed == static_cast<uint32_t>(plan.flushed))
                                     ? static_cast<uint32_t>(plan.nextWatermark)
                                     : (processedBeforeQueueReset_ + flushed);
    entries_.clear();
    return flushed;
  }

  // Watermark-based FIFO advance used by live SourceVoiceCore (where SharedCursorSlot::playByteOffset
  // is per-buffer rather than cumulative across queued buffers).
  void syncBaseCompletedSamples(uint64_t samples) noexcept {
    baseCompletedSamples_ = samples;
    eosResetPending_ = false;
  }

  uint32_t advanceByProcessed(uint32_t rawBuffersProcessed, bool voicePlaying,
                              std::vector<XaCallbackEvent>& outEvents,
                              std::vector<uint32_t>& outCompletedBufferIds,
                              bool* outResetHighWater = nullptr) {
    if (outResetHighWater) {
      *outResetHighWater = false;
    }
    if (entries_.empty()) {
      return 0u;
    }
    const auto plan = dxca::generated::frontend_math::queueAdvance(
        static_cast<uint32_t>(entries_.size()), processedBeforeQueueReset_, rawBuffersProcessed);
    const size_t completedTarget = static_cast<size_t>(plan.completed);
    size_t completedCount = 0u;
    for (size_t i = 0u; i < entries_.size(); ++i) {
      auto& e = entries_[i];
      const bool completed = i < completedTarget;
      if (!e.started && (completed || (i == 0u && voicePlaying))) {
        e.started = true;
        outEvents.push_back({XaCallbackEvent::Kind::BufferStart, e.desc.context});
      }
      if (completed && !e.ended) {
        e.ended = true;
        if (e.desc.loopCount > 0u) {
          outEvents.push_back({XaCallbackEvent::Kind::LoopEnd, e.desc.context});
        }
        outEvents.push_back({XaCallbackEvent::Kind::BufferEnd, e.desc.context});
        if (e.desc.endOfStream) {
          outEvents.push_back({XaCallbackEvent::Kind::StreamEnd, e.desc.context});
          eosResetPending_ = true;
        }
        baseCompletedSamples_ += e.effectiveFrames;
        if (e.desc.bufferId != 0u) {
          outCompletedBufferIds.push_back(e.desc.bufferId);
        }
        ++completedCount;
      } else if (!completed) {
        break;
      }
    }
    if (completedCount > 0u) {
      processedBeforeQueueReset_ = static_cast<uint32_t>(plan.nextWatermark);
      entries_.erase(entries_.begin(), entries_.begin() + static_cast<ptrdiff_t>(completedCount));
      // XAudio2 spec: once an END_OF_STREAM buffer completes and a subsequent buffer is already
      // queued behind it, the new stream starts SamplesPlayed from 0 immediately.
      if (eosResetPending_ && !entries_.empty()) {
        baseCompletedSamples_ = 0u;
        eosResetPending_ = false;
        if (outResetHighWater) {
          *outResetHighWater = true;
        }
      }
    }
    return static_cast<uint32_t>(entries_.size());
  }

  uint32_t flushWithBufferIds(std::vector<XaCallbackEvent>& outEvents,
                              std::vector<uint32_t>& outFlushedBufferIds) {
    outEvents.clear();
    const auto plan = dxca::generated::frontend_math::queueFlush(
        static_cast<uint32_t>(entries_.size()), processedBeforeQueueReset_);
    uint32_t flushed = 0u;
    for (const auto& e : entries_) {
      if (!e.ended) {
        outEvents.push_back({XaCallbackEvent::Kind::BufferEnd, e.desc.context});
        ++flushed;
      }
      if (e.desc.bufferId != 0u) {
        outFlushedBufferIds.push_back(e.desc.bufferId);
      }
    }
    processedBeforeQueueReset_ = (flushed == static_cast<uint32_t>(plan.flushed))
                                     ? static_cast<uint32_t>(plan.nextWatermark)
                                     : (processedBeforeQueueReset_ + flushed);
    entries_.clear();
    return flushed;
  }

  void clearHeadLoopCount() noexcept {
    if (!entries_.empty()) {
      entries_.front().desc.loopCount = 0u;
    }
  }

  uint64_t baseCompletedSamples() const noexcept { return baseCompletedSamples_; }
  uint64_t headEffectiveFrames() const noexcept {
    return entries_.empty() ? 0u : entries_.front().effectiveFrames;
  }

  void syncProcessedWatermark(uint32_t rawBuffersProcessed) {
    processedBeforeQueueReset_ = rawBuffersProcessed;
  }

  uint32_t processedWatermark() const noexcept { return processedBeforeQueueReset_; }

  uint32_t buffersQueued() const { return static_cast<uint32_t>(entries_.size()); }

  bool hasInfiniteLoop() const noexcept {
    for (const auto& e : entries_) {
      if (!e.ended && e.desc.infiniteLoop) {
        return true;
      }
    }
    return false;
  }

  template <typename Fn>
  void forEachQueued(Fn&& fn) const {
    for (const auto& e : entries_) {
      if (!e.ended) {
        fn(e.desc);
      }
    }
  }

  uintptr_t currentBufferContext() const {
    return entries_.empty() ? 0u : entries_.front().desc.context;
  }

  uint64_t samplesPlayed(uint64_t rawPlayByteOffset) const {
    if (entries_.empty()) {
      return baseCompletedSamples_;
    }
    const auto& head = entries_.front();
    if (rawPlayByteOffset <= head.startCumulativeByte) {
      return baseCompletedSamples_;
    }
    const uint64_t relBytes =
        std::min(rawPlayByteOffset, head.endCumulativeByte) - head.startCumulativeByte;
    const uint64_t relFrames = relBytes / static_cast<uint64_t>(totalBytesPerFrame_);
    return baseCompletedSamples_ + relFrames;
  }

private:
  struct Entry {
    XaQueuedBufferDesc desc{};
    uint64_t effectiveFrames = 0u;
    uint64_t startCumulativeByte = 0u;
    uint64_t endCumulativeByte = 0u;
    bool started = false;
    bool ended = false;
  };

  std::vector<Entry> entries_;
  uint64_t baseCompletedSamples_ = 0u;
  uint64_t nextCumulativeByte_ = 0u;
  uint64_t lastRawPlayBytes_ = 0u;
  uint32_t totalBytesPerFrame_ = 4u;
  uint32_t processedBeforeQueueReset_ = 0u;
  bool eosResetPending_ = false;
};

// Binary-compatible POD mirrors of Windows XAPOFX parameter structs (natural 4-byte alignment).
struct DxcaFxEqParams {
  float frequencyCenter0 = 100.0f;
  float gain0 = 1.0f;
  float bandwidth0 = 1.0f;
  float frequencyCenter1 = 800.0f;
  float gain1 = 1.0f;
  float bandwidth1 = 1.0f;
  float frequencyCenter2 = 2000.0f;
  float gain2 = 1.0f;
  float bandwidth2 = 1.0f;
  float frequencyCenter3 = 10000.0f;
  float gain3 = 1.0f;
  float bandwidth3 = 1.0f;
};
static_assert(sizeof(DxcaFxEqParams) == 48u);

struct DxcaFxEchoParams {
  float wetDryMix = 0.5f;
  float feedback = 0.5f;
  float delay = 500.0f;
};
static_assert(sizeof(DxcaFxEchoParams) == 12u);

struct DxcaFxLimiterParams {
  uint32_t release = 6u;
  uint32_t loudness = 1000u;
};
static_assert(sizeof(DxcaFxLimiterParams) == 8u);

struct DxcaFxReverbSimpleParams {
  float diffusion = 0.9f;
  float roomSize = 0.6f;
};
static_assert(sizeof(DxcaFxReverbSimpleParams) == 8u);

struct FxEffectEfxMapping {
  DxcaCmdEfxEffectPayload effect{};
  float wetGain = 1.0f;
};

inline float clampFiniteOr(float v, float lo, float hi, float fallback) {
  return std::isfinite(v) ? std::clamp(v, lo, hi) : fallback;
}

inline FxEffectEfxMapping fxEqParamsToEfx(const DxcaFxEqParams& in) {
  const auto ir =
      dxca::efx_ir::lowerXa2FxEqIr(dxca::efx_ir::quantizeFiniteI64(in.frequencyCenter0, 1.0, 100),
                                   dxca::efx_ir::quantizeFiniteI64(in.gain0, 1000.0, 1000),
                                   dxca::efx_ir::quantizeFiniteI64(in.bandwidth0, 1000.0, 1000),
                                   dxca::efx_ir::quantizeFiniteI64(in.frequencyCenter1, 1.0, 800),
                                   dxca::efx_ir::quantizeFiniteI64(in.gain1, 1000.0, 1000),
                                   dxca::efx_ir::quantizeFiniteI64(in.bandwidth1, 1000.0, 1000),
                                   dxca::efx_ir::quantizeFiniteI64(in.frequencyCenter2, 1.0, 2000),
                                   dxca::efx_ir::quantizeFiniteI64(in.gain2, 1000.0, 1000),
                                   dxca::efx_ir::quantizeFiniteI64(in.bandwidth2, 1000.0, 1000),
                                   dxca::efx_ir::quantizeFiniteI64(in.frequencyCenter3, 1.0, 10000),
                                   dxca::efx_ir::quantizeFiniteI64(in.gain3, 1000.0, 1000),
                                   dxca::efx_ir::quantizeFiniteI64(in.bandwidth3, 1000.0, 1000));
  FxEffectEfxMapping out{};
  out.effect = dxca::efx_ir::packEqualizerPayload(0u, ir);
  out.wetGain = 1.0f;
  return out;
}

inline FxEffectEfxMapping fxEchoParamsToEfx(const DxcaFxEchoParams& in) {
  const auto xe =
      dxca::efx_ir::lowerXa2FxEchoIr(dxca::efx_ir::quantizeFiniteI64(in.delay, 1000.0, 500000),
                                     dxca::efx_ir::quantizeFiniteI64(in.feedback, 1000.0, 500),
                                     dxca::efx_ir::quantizeFiniteI64(in.wetDryMix, 1000.0, 500));
  FxEffectEfxMapping out{};
  out.effect = dxca::efx_ir::packEchoPayload(0u, xe.echo);
  out.wetGain = static_cast<float>(xe.wetGainMilli) * 0.001f;
  return out;
}

inline FxEffectEfxMapping fxLimiterParamsToEfx(const DxcaFxLimiterParams& in) {
  const auto ir = dxca::efx_ir::lowerXa2FxLimiterIr(in.release, in.loudness);
  FxEffectEfxMapping out{};
  out.effect = dxca::efx_ir::packCompressorPayload(0u, ir);
  out.wetGain = 1.0f;
  return out;
}

inline FxEffectEfxMapping fxReverbSimpleToEfx(const DxcaFxReverbSimpleParams& in) {
  const auto xr =
      dxca::efx_ir::lowerXa2FxReverbIr(dxca::efx_ir::quantizeFiniteI64(in.diffusion, 1000.0, 900),
                                       dxca::efx_ir::quantizeFiniteI64(in.roomSize, 1000.0, 600));
  FxEffectEfxMapping out{};
  out.effect = dxca::efx_ir::packReverbPayload(0u, DXCA_EFX_EFFECT_REVERB, xr.reverb);
  out.wetGain = static_cast<float>(xr.wetGainMilli) * 0.001f;
  return out;
}

// Binary-compatible POD mirror of `XAUDIO2FX_REVERB_I3DL2_PARAMETERS` (52 bytes).
#pragma pack(push, 1)
struct DxcaXAudio2FxReverbI3dl2Params {
  float wetDryMix = 100.0f;
  int32_t room = -1000;
  int32_t roomHf = -100;
  float roomRolloffFactor = 0.0f;
  float decayTime = 1.49f;
  float decayHfRatio = 0.83f;
  int32_t reflections = -2602;
  float reflectionsDelay = 0.007f;
  int32_t reverb = 200;
  float reverbDelay = 0.011f;
  float diffusion = 100.0f;
  float density = 100.0f;
  float hfReference = 5000.0f;
};
#pragma pack(pop)
static_assert(sizeof(DxcaXAudio2FxReverbI3dl2Params) == 52u);

inline void reverbConvertI3dl2ToNative(const DxcaXAudio2FxReverbI3dl2Params& in,
                                       DxcaXAudio2FxReverbParams29& out,
                                       bool sevenDotOneReverb = false) noexcept {
  const auto n = dxca::efx_ir::convertI3dl2ToXa2Reverb(
      dxca::efx_ir::quantizeFiniteI64(in.wetDryMix, 1000.0, 100000), in.room, in.roomHf,
      dxca::efx_ir::quantizeFiniteI64(in.decayTime, 1000.0, 1490),
      dxca::efx_ir::quantizeFiniteI64(in.decayHfRatio, 1000.0, 830), in.reflections,
      dxca::efx_ir::quantizeFiniteI64(in.reflectionsDelay, 1000000.0, 7000), in.reverb,
      dxca::efx_ir::quantizeFiniteI64(in.reverbDelay, 1000000.0, 11000),
      dxca::efx_ir::quantizeFiniteI64(in.diffusion, 1000.0, 100000),
      dxca::efx_ir::quantizeFiniteI64(in.density, 1000.0, 100000),
      dxca::efx_ir::quantizeFiniteI64(in.hfReference, 1.0, 5000), sevenDotOneReverb);
  out = DxcaXAudio2FxReverbParams29{};
  out.wetDryMix = static_cast<float>(n.wetDryMixMilli) * 0.001f;
  out.reflectionsDelay = static_cast<uint32_t>(n.reflectionsDelayMs);
  out.reverbDelay = static_cast<uint8_t>(n.reverbDelayMs);
  out.rearDelay = static_cast<uint8_t>(n.rearDelayMs);
  out.sideDelay = static_cast<uint8_t>(n.sideDelayMs);
  out.earlyDiffusion = static_cast<uint8_t>(n.earlyDiffusion);
  out.lateDiffusion = static_cast<uint8_t>(n.lateDiffusion);
  out.lowEqGain = static_cast<uint8_t>(n.lowEqGain);
  out.lowEqCutoff = static_cast<uint8_t>(n.lowEqCutoff);
  out.highEqGain = static_cast<uint8_t>(n.highEqGain);
  out.highEqCutoff = static_cast<uint8_t>(n.highEqCutoff);
  out.roomFilterFreq = static_cast<float>(n.roomFilterFreqHz);
  out.roomFilterMain = static_cast<float>(n.roomFilterMainCentiDb) * 0.01f;
  out.roomFilterHf = static_cast<float>(n.roomFilterHfCentiDb) * 0.01f;
  out.reflectionsGain = static_cast<float>(n.reflectionsGainCentiDb) * 0.01f;
  out.reverbGain = static_cast<float>(n.reverbGainCentiDb) * 0.01f;
  out.decayTime = static_cast<float>(n.decayTimeMs) * 0.001f;
  out.density = static_cast<float>(n.densityPctMilli) * 0.001f;
  out.roomSize = static_cast<float>(n.roomSizeFeetMilli) * 0.001f;
  out.disableLateField = n.disableLateField ? 1u : 0u;
}

inline void reverbConvertI3dl2ToNative(const DxcaXAudio2FxReverbI3dl2Params& in,
                                       DxcaXAudio2FxReverbParams& out) noexcept {
  DxcaXAudio2FxReverbParams29 full{};
  reverbConvertI3dl2ToNative(in, full, false);
  out.wetDryMix = full.wetDryMix;
  out.reflectionsDelay = full.reflectionsDelay;
  out.reverbDelay = full.reverbDelay;
  out.rearDelay = full.rearDelay;
  out.positionLeft = full.positionLeft;
  out.positionRight = full.positionRight;
  out.positionMatrixLeft = full.positionMatrixLeft;
  out.positionMatrixRight = full.positionMatrixRight;
  out.earlyDiffusion = full.earlyDiffusion;
  out.lateDiffusion = full.lateDiffusion;
  out.lowEqGain = full.lowEqGain;
  out.lowEqCutoff = full.lowEqCutoff;
  out.highEqGain = full.highEqGain;
  out.highEqCutoff = full.highEqCutoff;
  out.roomFilterFreq = full.roomFilterFreq;
  out.roomFilterMain = full.roomFilterMain;
  out.roomFilterHf = full.roomFilterHf;
  out.reflectionsGain = full.reflectionsGain;
  out.reverbGain = full.reverbGain;
  out.decayTime = full.decayTime;
  out.density = full.density;
  out.roomSize = full.roomSize;
}

// Bidirectional TLA+<->C++ OperationSet staging/commit transition table
// (`formal/specs/protocol_tables.toml` -> `Xa2OperationSetTable.tla` + `xa2_opset_table.generated.inc`).
struct Xa2OpSetTransitionRow {
  const char* fromState;
  const char* event;
  const char* nextState;
  bool publishesLive;
  bool clearsStaged;
};

inline constexpr Xa2OpSetTransitionRow kXa2OpSetTransitions[] = {
#define DXCA_XA2_OPSET_TRANSITION(FromState, Event, NextState, PubLive, ClrStaged) \
  {FromState, Event, NextState, PubLive, ClrStaged},
#include "generated/xa2_opset_table.generated.inc"
#undef DXCA_XA2_OPSET_TRANSITION
};

struct Xa2OpSetStepResult {
  bool nextStaged = false;
  bool publishesLive = false;
  bool clearsStaged = false;
};

inline Xa2OpSetStepResult stepXa2OpSet(bool hasStaged, const char* event) noexcept {
  const char* cur = hasStaged ? "Staged" : "Empty";
  for (const auto& row : kXa2OpSetTransitions) {
    if (std::strcmp(row.fromState, cur) == 0 && std::strcmp(row.event, event) == 0) {
      return {std::strcmp(row.nextState, "Staged") == 0, row.publishesLive, row.clearsStaged};
    }
  }
  return {hasStaged, false, false};
}

}  // namespace dxca::xaudio2
