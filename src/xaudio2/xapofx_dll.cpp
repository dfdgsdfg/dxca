// SPDX-License-Identifier: LGPL-2.1-or-later
#include <windows.h>
#include <objbase.h>
#include <unknwn.h>

#include "dxca_xapo.hpp"

extern "C" {

__attribute__((used)) const char kDxcaBinaryMarker[] = "DXCA_BINARY_V1";

#if defined(DXCA_XAPOFX_MINOR_VER) && DXCA_XAPOFX_MINOR_VER >= 5
HRESULT __cdecl CreateFX(REFCLSID clsid, IUnknown** pEffect, const void* pInitDat,
                         UINT32 initDataByteSize) {
  return dxca::xaudio2::createDxcaFxObject(clsid, pEffect, pInitDat, initDataByteSize);
}
#else
HRESULT __cdecl CreateFX(REFCLSID clsid, IUnknown** pEffect) {
  return dxca::xaudio2::createDxcaFxObject(clsid, pEffect, nullptr, 0u);
}
#endif

BOOL WINAPI DllMain(HINSTANCE, DWORD, LPVOID) {
  return TRUE;
}

}  // extern "C"
