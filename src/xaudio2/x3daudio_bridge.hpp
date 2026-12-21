// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once

#include <windows.h>
extern "C" {
#include <x3daudio.h>
}

#include <cstring>
#include <vector>

#include "xaudio2/xaudio2_math.hpp"

namespace dxca::xaudio2 {

static_assert(sizeof(X3dHandleState) <= X3DAUDIO_HANDLE_BYTESIZE, "X3dHandleState fits in X3DAUDIO_HANDLE");

inline HRESULT x3dAudioInitializeImpl(UINT32 speakerChannelMask, float speedOfSound, X3DAUDIO_HANDLE instance) {
  if (!instance) {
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

inline void x3dAudioCalculateImpl(
    const X3DAUDIO_HANDLE instance,
    const X3DAUDIO_LISTENER* pListener,
    const X3DAUDIO_EMITTER* pEmitter,
    UINT32 flags,
    X3DAUDIO_DSP_SETTINGS* pDspSettings) {
  if (!instance || !pListener || !pEmitter || !pDspSettings) {
    return;
  }
  X3dHandleState state{};
  std::memcpy(&state, instance, sizeof(state));
  if (!std::isfinite(state.speedOfSound) || state.speedOfSound <= 0.0f) {
    state.speedOfSound = X3DAUDIO_SPEED_OF_SOUND;
  }

  X3dCone listenerCone{};
  X3dListenerDesc lDesc{};
  lDesc.orientFront = {pListener->OrientFront.x, pListener->OrientFront.y, pListener->OrientFront.z};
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

  auto copyCurve = [](const X3DAUDIO_DISTANCE_CURVE* c, std::vector<X3dDistancePoint>& dst) {
    if (c && c->pPoints && c->PointCount > 0u) {
      dst.resize(c->PointCount);
      for (UINT32 i = 0u; i < c->PointCount; ++i) {
        dst[i] = {c->pPoints[i].Distance, c->pPoints[i].DSPSetting};
      }
    }
  };

  std::vector<X3dDistancePoint> volCurve, lfeCurve, lpfDirectCurve, lpfReverbCurve, reverbCurve;
  copyCurve(pEmitter->pVolumeCurve, volCurve);
  copyCurve(pEmitter->pLFECurve, lfeCurve);
  copyCurve(pEmitter->pLPFDirectCurve, lpfDirectCurve);
  copyCurve(pEmitter->pLPFReverbCurve, lpfReverbCurve);
  copyCurve(pEmitter->pReverbCurve, reverbCurve);

  eDesc.volumeCurve = volCurve.empty() ? nullptr : volCurve.data();
  eDesc.volumeCurveCount = static_cast<uint32_t>(volCurve.size());
  eDesc.lfeCurve = lfeCurve.empty() ? nullptr : lfeCurve.data();
  eDesc.lfeCurveCount = static_cast<uint32_t>(lfeCurve.size());
  eDesc.lpfDirectCurve = lpfDirectCurve.empty() ? nullptr : lpfDirectCurve.data();
  eDesc.lpfDirectCurveCount = static_cast<uint32_t>(lpfDirectCurve.size());
  eDesc.lpfReverbCurve = lpfReverbCurve.empty() ? nullptr : lpfReverbCurve.data();
  eDesc.lpfReverbCurveCount = static_cast<uint32_t>(lpfReverbCurve.size());
  eDesc.reverbCurve = reverbCurve.empty() ? nullptr : reverbCurve.data();
  eDesc.reverbCurveCount = static_cast<uint32_t>(reverbCurve.size());

  X3dSettingsOut out{};
  out.matrixCoefficients = pDspSettings->pMatrixCoefficients;
  out.delayTimes = pDspSettings->pDelayTimes;
  out.srcChannelCount = pDspSettings->SrcChannelCount;
  out.dstChannelCount = pDspSettings->DstChannelCount;
  out.lpfDirectCoefficient = pDspSettings->LPFDirectCoefficient;
  out.lpfReverbCoefficient = pDspSettings->LPFReverbCoefficient;
  out.reverbLevel = pDspSettings->ReverbLevel;
  out.dopplerFactor = pDspSettings->DopplerFactor;

  x3dAudioCalculate(state, lDesc, eDesc, flags, out);

  pDspSettings->LPFDirectCoefficient = out.lpfDirectCoefficient;
  pDspSettings->LPFReverbCoefficient = out.lpfReverbCoefficient;
  pDspSettings->ReverbLevel = out.reverbLevel;
  pDspSettings->DopplerFactor = out.dopplerFactor;
  pDspSettings->EmitterToListenerAngle = out.emitterToListenerAngle;
  pDspSettings->EmitterToListenerDistance = out.emitterToListenerDistance;
  pDspSettings->EmitterVelocityComponent = out.emitterVelocityComponent;
  pDspSettings->ListenerVelocityComponent = out.listenerVelocityComponent;
}

}  // namespace dxca::xaudio2
