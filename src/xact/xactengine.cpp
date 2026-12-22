// SPDX-License-Identifier: LGPL-2.1-or-later
// @formal-binding: F-XACT-1.1 | lean: DxcaCore.WireValidate, DxcaCore.AssetCodecs, DxcaCore.UpperStateMachines, DxcaCore.IdSpace
// Layer 3 (Composition Root): XACT class factory, registry, and DLL exports.
#include "xact_objects.hpp"

namespace dxca::xact::com {

namespace {

HINSTANCE gModuleHandle = nullptr;

class DxcaXactClassFactory final : public IClassFactory {
 public:
  DxcaXactClassFactory() { gActiveObjects.fetch_add(1, std::memory_order_relaxed); }
  ~DxcaXactClassFactory() { gActiveObjects.fetch_sub(1, std::memory_order_relaxed); }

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
    auto* eng = new (std::nothrow) DxcaXactEngine();
    if (!eng) return E_OUTOFMEMORY;
    const HRESULT hr = eng->QueryInterface(riid, ppv);
    eng->Release();
    return hr;
  }
  HRESULT STDMETHODCALLTYPE LockServer(BOOL) override { return S_OK; }

 private:
  LONG refCount_ = 1;
};

}  // namespace

}  // namespace dxca::xact::com

using namespace dxca::xact::com;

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
  if (!isKnownXactClsid(rclsid)) {
    return CLASS_E_CLASSNOTAVAILABLE;
  }
  auto* fac = new (std::nothrow) DxcaXactClassFactory();
  if (!fac) return E_OUTOFMEMORY;
  const HRESULT hr = fac->QueryInterface(riid, ppv);
  fac->Release();
  return hr;
}

HRESULT WINAPI DllCanUnloadNow(void) {
  return (gActiveObjects.load(std::memory_order_acquire) == 0) ? S_OK : S_FALSE;
}

HRESULT WINAPI DllRegisterServer(void) {
  wchar_t modPath[MAX_PATH] = L"C:\\windows\\system32\\xactengine3_7.dll";
  if (gModuleHandle) {
    wchar_t queried[MAX_PATH]{};
    const DWORD len = GetModuleFileNameW(gModuleHandle, queried, MAX_PATH);
    if (len > 0u && len < MAX_PATH) {
      wcsncpy(modPath, queried, MAX_PATH - 1u);
      modPath[MAX_PATH - 1u] = L'\0';
    }
  }
  constexpr XactVersionIds ids = currentVersionIds();
  const GUID clsids[] = {ids.engineClsid, ids.auditionClsid, ids.debugClsid};
  bool ok = true;
  for (const GUID& g : clsids) {
    wchar_t clsidSubkey[128]{};
    wchar_t inprocSubkey[128]{};
    dxca::pe::makeClsidSubkeyW(g, nullptr, clsidSubkey, 128u);
    dxca::pe::makeClsidSubkeyW(g, L"\\InprocServer32", inprocSubkey, 128u);
    ok &= dxca::pe::writeRegSzW(HKEY_CLASSES_ROOT, clsidSubkey, nullptr, L"dxca XACT Engine");
    ok &= dxca::pe::writeRegSzW(HKEY_CLASSES_ROOT, inprocSubkey, nullptr, modPath);
    ok &= dxca::pe::writeRegSzW(HKEY_CLASSES_ROOT, inprocSubkey, L"ThreadingModel", L"Both");
  }
  return ok ? S_OK : E_FAIL;
}

HRESULT WINAPI DllUnregisterServer(void) {
  constexpr XactVersionIds ids = currentVersionIds();
  const GUID clsids[] = {ids.engineClsid, ids.auditionClsid, ids.debugClsid};
  for (const GUID& g : clsids) {
    wchar_t clsidSubkey[128]{};
    dxca::pe::makeClsidSubkeyW(g, nullptr, clsidSubkey, 128u);
    (void)RegDeleteTreeW(HKEY_CLASSES_ROOT, clsidSubkey);
  }
  return S_OK;
}

}  // extern "C"
