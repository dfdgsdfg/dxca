// SPDX-License-Identifier: LGPL-2.1-or-later
// Layer 0: DirectMusic shared object counter and DirectSound audio-path bridge.
#include "dmusic_state.hpp"

namespace dxca::dmusic::com {

std::atomic<LONG> gActiveObjects{0};

HRESULT createDsoundObjectForPath(REFIID riid, void** ppv) {
  if (!ppv) return E_POINTER;
  *ppv = nullptr;
  const bool wantListener = IsEqualGUID(riid, kIidDs3DListener);
  const bool wantBuf = IsEqualGUID(riid, kIidDsBuffer) || IsEqualGUID(riid, kIidDsBuffer8) ||
                       IsEqualGUID(riid, kIidDs3DBuffer);
  if (!wantListener && !wantBuf) {
    return E_NOINTERFACE;
  }
  static std::atomic<HMODULE> sDsoundMod{nullptr};
  HMODULE dsMod = dxca::protocol::loadCachedSystemModule(sDsoundMod, L"dsound.dll");
  if (!dsMod) return E_NOINTERFACE;
  using FnDsCreate8 = HRESULT(WINAPI*)(LPCGUID, void**, IUnknown*);
  auto fn = reinterpret_cast<FnDsCreate8>(GetProcAddress(dsMod, "DirectSoundCreate8"));
  if (!fn) return E_NOINTERFACE;

  struct MinDs8 : public IUnknown {
    virtual HRESULT STDMETHODCALLTYPE CreateSoundBuffer(const void*, IUnknown**, IUnknown*) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetCaps(void*) = 0;
    virtual HRESULT STDMETHODCALLTYPE DuplicateSoundBuffer(IUnknown*, IUnknown**) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetCooperativeLevel(HWND, DWORD) = 0;
  };
  MinDs8* ds = nullptr;
  if (FAILED(fn(nullptr, reinterpret_cast<void**>(&ds), nullptr)) || !ds) {
    return E_NOINTERFACE;
  }
  (void)ds->SetCooperativeLevel(GetDesktopWindow(), 2u /*DSSCL_PRIORITY*/);
  struct MinWfx {
    uint16_t tag, ch;
    uint32_t rate, avgBytes;
    uint16_t align, bits, cbSize;
  } wfx{1u, 1u, 44100u, 88200u, 2u, 16u, 0u};
  struct MinDsDesc {
    uint32_t dwSize;
    uint32_t dwFlags;
    uint32_t dwBufferBytes;
    uint32_t dwReserved;
    void* lpwfxFormat;
    GUID guid3DAlgorithm;
  } desc{};
  desc.dwSize = sizeof(desc);
  if (wantListener) {
    desc.dwFlags = 0x00000001u | 0x00000010u;  // DSBCAPS_PRIMARYBUFFER | DSBCAPS_CTRL3D
  } else {
    desc.dwFlags = 0x00000010u | 0x00000080u | 0x00000020u;  // CTRL3D | CTRLVOLUME | CTRLFREQUENCY
    desc.dwBufferBytes = 4096u;
    desc.lpwfxFormat = &wfx;
  }
  IUnknown* buf = nullptr;
  HRESULT hr = ds->CreateSoundBuffer(&desc, &buf, nullptr);
  ds->Release();
  if (FAILED(hr) || !buf) {
    return E_NOINTERFACE;
  }
  hr = buf->QueryInterface(riid, ppv);
  buf->Release();
  return hr;
}

}  // namespace dxca::dmusic::com
