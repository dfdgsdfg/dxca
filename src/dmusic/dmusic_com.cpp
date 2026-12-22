// SPDX-License-Identifier: LGPL-2.1-or-later
// @formal-binding: F-DMUS-1.1, F-DMUS-2.1 | lean: DxcaCore.AssetCodecs, DxcaCore.UpperStateMachines, DxcaCore.IdSpace, DxcaCore.PeripheralSemantics
// Layer 3 (Composition Root): per-DLL DirectMusic class factory, registry, and DLL exports.
#include "dmusic_state.hpp"
#include "dmusic_content.hpp"
#include "dmusic_stubs.hpp"
#include "dmusic_performance.hpp"

namespace dxca::dmusic::com {

namespace {

HINSTANCE gModuleHandle = nullptr;

class DxcaDmusClassFactory final : public IClassFactory {
 public:
  explicit DxcaDmusClassFactory(REFCLSID clsid) : clsid_(clsid) {
    gActiveObjects.fetch_add(1, std::memory_order_relaxed);
  }
  ~DxcaDmusClassFactory() { gActiveObjects.fetch_sub(1, std::memory_order_relaxed); }

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IClassFactory)) {
      *ppv = static_cast<IClassFactory*>(this);
      AddRef();
      return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
  }
  ULONG STDMETHODCALLTYPE AddRef() override {
    return static_cast<ULONG>(InterlockedIncrement(&refCount_));
  }
  ULONG STDMETHODCALLTYPE Release() override {
    const LONG next = InterlockedDecrement(&refCount_);
    if (next == 0) delete this;
    return static_cast<ULONG>(next);
  }
  HRESULT STDMETHODCALLTYPE CreateInstance(IUnknown* outer, REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    *ppv = nullptr;
    if (outer) return CLASS_E_NOAGGREGATION;
    IUnknown* obj = nullptr;    HRESULT createHr = E_FAIL;
    if (IsEqualGUID(clsid_, kClsidDirectMusicPerformance)) {
      createHr = createDmusPerformanceObject(&obj);
    } else if (IsEqualGUID(clsid_, kClsidDirectMusicLoader)) {
      createHr = createDmusLoaderObject(&obj);
    } else if (IsEqualGUID(clsid_, kClsidDirectMusicSegment)) {
      createHr = createDmusSegmentObject(&obj);
    } else if (IsEqualGUID(clsid_, kClsidDirectMusicCollection)) {
      createHr = createDmusCollectionObject(&obj);
    } else if (IsEqualGUID(clsid_, kClsidDirectMusic)) {
      createHr = createDmusDirectMusic8Object(&obj);
    } else if (IsEqualGUID(clsid_, kClsidDirectMusicSynth)) {
      createHr = createDmusSynthObject(&obj);
    } else if (IsEqualGUID(clsid_, kClsidDirectMusicBand)) {
      createHr = createDmusBandObject(&obj);
    } else if (IsEqualGUID(clsid_, kClsidDirectMusicStyle)) {
      createHr = createDmusStyleObject(&obj);
    } else if (IsEqualGUID(clsid_, kClsidDirectMusicChordMap)) {
      createHr = createDmusChordMapObject(&obj);
    } else if (IsEqualGUID(clsid_, kClsidDirectMusicScript)) {
      createHr = createDmusScriptObject(&obj);
    } else {
      return CLASS_E_CLASSNOTAVAILABLE;
    }
    if (FAILED(createHr) || !obj) return E_OUTOFMEMORY;
    const HRESULT hr = obj->QueryInterface(riid, ppv);
    obj->Release();
    return hr;
  }
  HRESULT STDMETHODCALLTYPE LockServer(BOOL) override { return S_OK; }

 private:
  LONG refCount_ = 1;
  GUID clsid_{};
};

bool isKnownDmusClsid(REFCLSID r) noexcept {
  return IsEqualGUID(r, kClsidDirectMusic) || IsEqualGUID(r, kClsidDirectMusicPerformance) ||
         IsEqualGUID(r, kClsidDirectMusicLoader) || IsEqualGUID(r, kClsidDirectMusicSegment) ||
         IsEqualGUID(r, kClsidDirectMusicCollection) || IsEqualGUID(r, kClsidDirectMusicSynth) ||
         IsEqualGUID(r, kClsidDirectMusicBand) || IsEqualGUID(r, kClsidDirectMusicStyle) ||
         IsEqualGUID(r, kClsidDirectMusicChordMap) || IsEqualGUID(r, kClsidDirectMusicScript);
}

const GUID* primaryModuleClsids(size_t* outCount) noexcept {
#if defined(DXCA_DMUS_MOD_DMIME)
  static constexpr GUID kIds[] = {kClsidDirectMusicPerformance, kClsidDirectMusicSegment};
  *outCount = 2u;
  return kIds;
#elif defined(DXCA_DMUS_MOD_DMLOADER)
  static constexpr GUID kIds[] = {kClsidDirectMusicLoader};
  *outCount = 1u;
  return kIds;
#elif defined(DXCA_DMUS_MOD_DMSYNTH)
  static constexpr GUID kIds[] = {kClsidDirectMusicSynth};
  *outCount = 1u;
  return kIds;
#elif defined(DXCA_DMUS_MOD_DMBAND)
  static constexpr GUID kIds[] = {kClsidDirectMusicBand};
  *outCount = 1u;
  return kIds;
#elif defined(DXCA_DMUS_MOD_DMSTYLE)
  static constexpr GUID kIds[] = {kClsidDirectMusicStyle};
  *outCount = 1u;
  return kIds;
#elif defined(DXCA_DMUS_MOD_DMCOMPOS)
  static constexpr GUID kIds[] = {kClsidDirectMusicChordMap};
  *outCount = 1u;
  return kIds;
#elif defined(DXCA_DMUS_MOD_DMSCRIPT)
  static constexpr GUID kIds[] = {kClsidDirectMusicScript};
  *outCount = 1u;
  return kIds;
#else
  static constexpr GUID kIds[] = {kClsidDirectMusic, kClsidDirectMusicCollection};
  *outCount = 2u;
  return kIds;
#endif
}

}  // namespace

}  // namespace dxca::dmusic::com

using namespace dxca::dmusic::com;

extern "C" {

BOOL WINAPI DllMain(HINSTANCE hinstDLL, DWORD reason, LPVOID) {
  if (reason == DLL_PROCESS_ATTACH) {
    gModuleHandle = hinstDLL;
    DisableThreadLibraryCalls(hinstDLL);
  }
  return TRUE;
}

HRESULT WINAPI DllGetClassObject(REFCLSID rclsid, REFIID riid, void** ppv) {
  if (!ppv) return E_POINTER;
  *ppv = nullptr;
  if (!isKnownDmusClsid(rclsid)) {
    return CLASS_E_CLASSNOTAVAILABLE;
  }
  auto* fac = new (std::nothrow) DxcaDmusClassFactory(rclsid);
  if (!fac) return E_OUTOFMEMORY;
  const HRESULT hr = fac->QueryInterface(riid, ppv);
  fac->Release();
  return hr;
}

HRESULT WINAPI DllCanUnloadNow(void) {
  return (gActiveObjects.load(std::memory_order_acquire) == 0) ? S_OK : S_FALSE;
}

HRESULT WINAPI DllRegisterServer(void) {
  wchar_t modPath[MAX_PATH] = L"C:\\windows\\system32\\dmusic.dll";
  if (gModuleHandle) {
    wchar_t queried[MAX_PATH]{};
    const DWORD len = GetModuleFileNameW(gModuleHandle, queried, MAX_PATH);
    if (len > 0u && len < MAX_PATH) {
      wcsncpy(modPath, queried, MAX_PATH - 1u);
      modPath[MAX_PATH - 1u] = L'\0';
    }
  }
  size_t count = 0u;
  const GUID* ids = primaryModuleClsids(&count);
  bool ok = true;
  for (size_t i = 0u; i < count; ++i) {
    wchar_t sub[128]{};
    wchar_t inproc[128]{};
    dxca::pe::makeClsidSubkeyW(ids[i], nullptr, sub, 128u);
    dxca::pe::makeClsidSubkeyW(ids[i], L"\\InprocServer32", inproc, 128u);
    ok &= dxca::pe::writeRegSzW(HKEY_CLASSES_ROOT, sub, nullptr, L"dxca DirectMusic");
    ok &= dxca::pe::writeRegSzW(HKEY_CLASSES_ROOT, inproc, nullptr, modPath);
    ok &= dxca::pe::writeRegSzW(HKEY_CLASSES_ROOT, inproc, L"ThreadingModel", L"Both");
  }
  return ok ? S_OK : E_FAIL;
}

HRESULT WINAPI DllUnregisterServer(void) {
  size_t count = 0u;
  const GUID* ids = primaryModuleClsids(&count);
  for (size_t i = 0u; i < count; ++i) {
    wchar_t sub[128]{};
    dxca::pe::makeClsidSubkeyW(ids[i], nullptr, sub, 128u);
    (void)RegDeleteTreeW(HKEY_CLASSES_ROOT, sub);
  }
  return S_OK;
}

}  // extern "C"
