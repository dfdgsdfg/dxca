// SPDX-License-Identifier: LGPL-2.1-or-later
// @formal-binding: F-XA2-2.2 | lean: DxcaCore.X3dAudio, DxcaCore.SpatialAndCoreAudio
#include <windows.h>
extern "C" {
#include <x3daudio.h>
}

#include "x3daudio_bridge.hpp"

extern "C" {

__attribute__((used)) const char kDxcaBinaryMarker[] = "DXCA_BINARY_V1";

HRESULT WINAPI LEGACY_X3DAudioInitialize(UINT32 SpeakerChannelMask, float SpeedOfSound,
                                         X3DAUDIO_HANDLE Instance) {
  return dxca::xaudio2::x3dAudioInitializeImpl(SpeakerChannelMask, SpeedOfSound, Instance);
}

void WINAPI LEGACY_X3DAudioCalculate(const X3DAUDIO_HANDLE Instance,
                                     const dxca::xaudio2::X3dAudioListenerLegacy12* pListener,
                                     const dxca::xaudio2::X3dAudioEmitterLegacy12* pEmitter,
                                     UINT32 Flags, X3DAUDIO_DSP_SETTINGS* pDSPSettings) {
  dxca::xaudio2::x3dAudioCalculateLegacy12Impl(Instance, pListener, pEmitter, Flags, pDSPSettings);
}

BOOL WINAPI DllMain(HINSTANCE, DWORD reason, LPVOID) {
  (void)reason;
  return TRUE;
}

}  // extern "C"
