// SPDX-License-Identifier: LGPL-2.1-or-later
// @formal-binding: F-XA2-2.2 | lean: DxcaCore.X3dAudio, DxcaCore.SpatialAndCoreAudio
#pragma once

#include <windows.h>
extern "C" {
#include <x3daudio.h>
}

#include <cstring>

#include "xaudio2_math.hpp"

namespace dxca::xaudio2 {

static_assert(sizeof(X3dHandleState) <= X3DAUDIO_HANDLE_BYTESIZE,
              "X3dHandleState fits in X3DAUDIO_HANDLE");
static_assert(sizeof(X3DAUDIO_DISTANCE_CURVE_POINT) == sizeof(X3dDistancePoint),
              "X3DAUDIO_DISTANCE_CURVE_POINT layout must match X3dDistancePoint");

// X3DAudio 1.0..1.2 legacy structs lacked Listener::pCone and Emitter::InnerRadius/InnerRadiusAngle.
#pragma pack(push, 1)
struct X3dAudioListenerLegacy12 {
  X3DAUDIO_VECTOR OrientFront;
  X3DAUDIO_VECTOR OrientTop;
  X3DAUDIO_VECTOR Position;
  X3DAUDIO_VECTOR Velocity;
};
struct X3dAudioEmitterLegacy12 {
  const X3DAUDIO_CONE* pCone;
  X3DAUDIO_VECTOR OrientFront;
  X3DAUDIO_VECTOR OrientTop;
  X3DAUDIO_VECTOR Position;
  X3DAUDIO_VECTOR Velocity;
  UINT32 ChannelCount;
  float ChannelRadius;
  float* pChannelAzimuths;
  const X3DAUDIO_DISTANCE_CURVE* pVolumeCurve;
  const X3DAUDIO_DISTANCE_CURVE* pLFECurve;
  const X3DAUDIO_DISTANCE_CURVE* pLPFDirectCurve;
  const X3DAUDIO_DISTANCE_CURVE* pLPFReverbCurve;
  const X3DAUDIO_DISTANCE_CURVE* pReverbCurve;
  float CurveDistanceScaler;
  float DopplerScaler;
};
#pragma pack(pop)
static_assert(sizeof(X3dAudioListenerLegacy12) == 48u);

inline HRESULT x3dAudioInitializeImpl(UINT32 speakerChannelMask, float speedOfSound,
                                      X3DAUDIO_HANDLE instance) {
  const int64_t speedMmPerSec =
      (std::isfinite(speedOfSound) && speedOfSound > 0.0f)
          ? std::max<int64_t>(1, dxca::efx_ir::quantizeFiniteI64(speedOfSound, 1000.0, 1))
          : 0;
  if (dxca::generated::spatial_ca::x3dValidateInitArgs(instance != nullptr, speakerChannelMask,
                                                       speedMmPerSec) == 0u) {
    return E_INVALIDARG;
  }
  X3dHandleState state{};
  if (!x3dAudioInit(speakerChannelMask, speedOfSound, state)) {
    return E_INVALIDARG;
  }
  std::memset(instance, 0, X3DAUDIO_HANDLE_BYTESIZE);
  std::memcpy(instance, &state, sizeof(state));
  return S_OK;
}

inline void x3dAudioDispatchCalc(const X3DAUDIO_HANDLE instance, const X3dListenerDesc& lDesc,
                                 const X3dEmitterDesc& eDesc, UINT32 flags,
                                 X3DAUDIO_DSP_SETTINGS* pDspSettings) {
  X3dHandleState state{};
  std::memcpy(&state, instance, sizeof(state));
  const int64_t rawSpeedMm =
      (std::isfinite(state.speedOfSound) && state.speedOfSound > 0.0f)
          ? std::max<int64_t>(1, dxca::efx_ir::quantizeFiniteI64(state.speedOfSound, 1000.0, 1))
          : 0;
  const int64_t sanitizedSpeedMm =
      dxca::generated::spatial_ca::x3dSanitizeSpeedOfSoundMm(rawSpeedMm);
  if (sanitizedSpeedMm != rawSpeedMm) {
    state.speedOfSound = static_cast<float>(sanitizedSpeedMm) * 0.001f;
  }

  X3dSettingsOut out{};
  out.matrixCoefficients = pDspSettings->pMatrixCoefficients;
  out.delayTimes = pDspSettings->pDelayTimes;
  out.srcChannelCount = pDspSettings->SrcChannelCount;
  out.dstChannelCount = pDspSettings->DstChannelCount;
  out.lpfDirectCoefficient = pDspSettings->LPFDirectCoefficient;
  out.lpfReverbCoefficient = pDspSettings->LPFReverbCoefficient;
  out.reverbLevel = pDspSettings->ReverbLevel;
  out.dopplerFactor = pDspSettings->DopplerFactor;
  out.emitterToListenerAngle = pDspSettings->EmitterToListenerAngle;

  x3dAudioCalculate(state, lDesc, eDesc, flags, out);

  pDspSettings->LPFDirectCoefficient = out.lpfDirectCoefficient;
  pDspSettings->LPFReverbCoefficient = out.lpfReverbCoefficient;
  pDspSettings->ReverbLevel = out.reverbLevel;
  pDspSettings->DopplerFactor = out.dopplerFactor;
  if (dxca::generated::spatial_ca::x3dShouldWriteEmitterAngle(flags, eDesc.cone != nullptr)) {
    pDspSettings->EmitterToListenerAngle = out.emitterToListenerAngle;
  }
  pDspSettings->EmitterToListenerDistance = out.emitterToListenerDistance;
  pDspSettings->EmitterVelocityComponent = out.emitterVelocityComponent;
  pDspSettings->ListenerVelocityComponent = out.listenerVelocityComponent;
}

inline void bindCurveView(const X3DAUDIO_DISTANCE_CURVE* c, const X3dDistancePoint*& outPtr,
                          uint32_t& outCount) noexcept {
  if (c && c->pPoints && c->PointCount > 0u) {
    outPtr = reinterpret_cast<const X3dDistancePoint*>(c->pPoints);
    outCount = c->PointCount;
  } else {
    outPtr = nullptr;
    outCount = 0u;
  }
}

inline void x3dAudioCalculateImpl(const X3DAUDIO_HANDLE instance,
                                  const X3DAUDIO_LISTENER* pListener,
                                  const X3DAUDIO_EMITTER* pEmitter, UINT32 flags,
                                  X3DAUDIO_DSP_SETTINGS* pDspSettings) {
  if (!dxca::generated::spatial_ca::x3dValidateCalcArgs(instance != nullptr, pListener != nullptr,
                                                        pEmitter != nullptr,
                                                        pDspSettings != nullptr)) {
    return;
  }

  X3dCone listenerCone{};
  X3dListenerDesc lDesc{};
  lDesc.orientFront = {pListener->OrientFront.x, pListener->OrientFront.y,
                       pListener->OrientFront.z};
  lDesc.orientTop = {pListener->OrientTop.x, pListener->OrientTop.y, pListener->OrientTop.z};
  lDesc.position = {pListener->Position.x, pListener->Position.y, pListener->Position.z};
  lDesc.velocity = {pListener->Velocity.x, pListener->Velocity.y, pListener->Velocity.z};
  if (pListener->pCone) {
    listenerCone.innerAngle = pListener->pCone->InnerAngle;
    listenerCone.outerAngle = pListener->pCone->OuterAngle;
    listenerCone.innerVolume = pListener->pCone->InnerVolume;
    listenerCone.outerVolume = pListener->pCone->OuterVolume;
    listenerCone.innerLpf = pListener->pCone->InnerLPF;
    listenerCone.outerLpf = pListener->pCone->OuterLPF;
    listenerCone.innerReverb = pListener->pCone->InnerReverb;
    listenerCone.outerReverb = pListener->pCone->OuterReverb;
    lDesc.cone = &listenerCone;
  }

  X3dCone emitterCone{};
  X3dEmitterDesc eDesc{};
  if (pEmitter->pCone) {
    emitterCone.innerAngle = pEmitter->pCone->InnerAngle;
    emitterCone.outerAngle = pEmitter->pCone->OuterAngle;
    emitterCone.innerVolume = pEmitter->pCone->InnerVolume;
    emitterCone.outerVolume = pEmitter->pCone->OuterVolume;
    emitterCone.innerLpf = pEmitter->pCone->InnerLPF;
    emitterCone.outerLpf = pEmitter->pCone->OuterLPF;
    emitterCone.innerReverb = pEmitter->pCone->InnerReverb;
    emitterCone.outerReverb = pEmitter->pCone->OuterReverb;
    eDesc.cone = &emitterCone;
  }
  eDesc.orientFront = {pEmitter->OrientFront.x, pEmitter->OrientFront.y, pEmitter->OrientFront.z};
  eDesc.orientTop = {pEmitter->OrientTop.x, pEmitter->OrientTop.y, pEmitter->OrientTop.z};
  eDesc.position = {pEmitter->Position.x, pEmitter->Position.y, pEmitter->Position.z};
  eDesc.velocity = {pEmitter->Velocity.x, pEmitter->Velocity.y, pEmitter->Velocity.z};
  eDesc.innerRadius = pEmitter->InnerRadius;
  eDesc.innerRadiusAngle = pEmitter->InnerRadiusAngle;
  eDesc.channelCount = pEmitter->ChannelCount;
  eDesc.channelRadius = pEmitter->ChannelRadius;
  eDesc.channelAzimuths = pEmitter->pChannelAzimuths;
  eDesc.curveDistanceScaler = pEmitter->CurveDistanceScaler;
  eDesc.dopplerScaler = pEmitter->DopplerScaler;

  bindCurveView(pEmitter->pVolumeCurve, eDesc.volumeCurve, eDesc.volumeCurveCount);
  bindCurveView(pEmitter->pLFECurve, eDesc.lfeCurve, eDesc.lfeCurveCount);
  bindCurveView(pEmitter->pLPFDirectCurve, eDesc.lpfDirectCurve, eDesc.lpfDirectCurveCount);
  bindCurveView(pEmitter->pLPFReverbCurve, eDesc.lpfReverbCurve, eDesc.lpfReverbCurveCount);
  bindCurveView(pEmitter->pReverbCurve, eDesc.reverbCurve, eDesc.reverbCurveCount);

  x3dAudioDispatchCalc(instance, lDesc, eDesc, flags, pDspSettings);
}

inline void x3dAudioCalculateLegacy12Impl(const X3DAUDIO_HANDLE instance,
                                          const X3dAudioListenerLegacy12* pListener,
                                          const X3dAudioEmitterLegacy12* pEmitter, UINT32 flags,
                                          X3DAUDIO_DSP_SETTINGS* pDspSettings) {
  if (!dxca::generated::spatial_ca::x3dValidateCalcArgs(instance != nullptr, pListener != nullptr,
                                                        pEmitter != nullptr,
                                                        pDspSettings != nullptr)) {
    return;
  }
  X3dListenerDesc lDesc{};
  lDesc.orientFront = {pListener->OrientFront.x, pListener->OrientFront.y,
                       pListener->OrientFront.z};
  lDesc.orientTop = {pListener->OrientTop.x, pListener->OrientTop.y, pListener->OrientTop.z};
  lDesc.position = {pListener->Position.x, pListener->Position.y, pListener->Position.z};
  lDesc.velocity = {pListener->Velocity.x, pListener->Velocity.y, pListener->Velocity.z};

  X3dCone emitterCone{};
  X3dEmitterDesc eDesc{};
  if (pEmitter->pCone) {
    emitterCone.innerAngle = pEmitter->pCone->InnerAngle;
    emitterCone.outerAngle = pEmitter->pCone->OuterAngle;
    emitterCone.innerVolume = pEmitter->pCone->InnerVolume;
    emitterCone.outerVolume = pEmitter->pCone->OuterVolume;
    emitterCone.innerLpf = pEmitter->pCone->InnerLPF;
    emitterCone.outerLpf = pEmitter->pCone->OuterLPF;
    emitterCone.innerReverb = pEmitter->pCone->InnerReverb;
    emitterCone.outerReverb = pEmitter->pCone->OuterReverb;
    eDesc.cone = &emitterCone;
  }
  eDesc.orientFront = {pEmitter->OrientFront.x, pEmitter->OrientFront.y, pEmitter->OrientFront.z};
  eDesc.orientTop = {pEmitter->OrientTop.x, pEmitter->OrientTop.y, pEmitter->OrientTop.z};
  eDesc.position = {pEmitter->Position.x, pEmitter->Position.y, pEmitter->Position.z};
  eDesc.velocity = {pEmitter->Velocity.x, pEmitter->Velocity.y, pEmitter->Velocity.z};
  eDesc.channelCount = pEmitter->ChannelCount;
  eDesc.channelRadius = pEmitter->ChannelRadius;
  eDesc.channelAzimuths = pEmitter->pChannelAzimuths;
  eDesc.curveDistanceScaler = pEmitter->CurveDistanceScaler;
  eDesc.dopplerScaler = pEmitter->DopplerScaler;

  bindCurveView(pEmitter->pVolumeCurve, eDesc.volumeCurve, eDesc.volumeCurveCount);
  bindCurveView(pEmitter->pLFECurve, eDesc.lfeCurve, eDesc.lfeCurveCount);
  bindCurveView(pEmitter->pLPFDirectCurve, eDesc.lpfDirectCurve, eDesc.lpfDirectCurveCount);
  bindCurveView(pEmitter->pLPFReverbCurve, eDesc.lpfReverbCurve, eDesc.lpfReverbCurveCount);
  bindCurveView(pEmitter->pReverbCurve, eDesc.reverbCurve, eDesc.reverbCurveCount);

  x3dAudioDispatchCalc(instance, lDesc, eDesc, flags, pDspSettings);
}

}  // namespace dxca::xaudio2
