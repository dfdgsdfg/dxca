// SPDX-License-Identifier: LGPL-2.1-or-later
#include <windows.h>
#include <objbase.h>
#include <unknwn.h>

#include "xaudio2/dxca_xapo.hpp"

extern "C" {

HRESULT __cdecl CreateFX(REFCLSID clsid, IUnknown** pEffect) {
  return dxca::xaudio2::createDxcaFxObject(clsid, pEffect, nullptr, 0u);
}

BOOL WINAPI DllMain(HINSTANCE, DWORD, LPVOID) {
  return TRUE;
}

}  // extern "C"
