// SPDX-License-Identifier: LGPL-2.1-or-later
// @formal-binding: F-SAPI-1.1 | lean: DxcaCore.WireValidate, DxcaCore.UpperStateMachines, DxcaCore.IdSpace
// Layer 3 (Composition Root): SAPI class factory, registry, and DLL exports.
#include "sapi_state.hpp"
#include "sapi_tokens.hpp"
#include "sapi_voice.hpp"

namespace dxca::sapi::com {

namespace {

HINSTANCE gModuleHandle = nullptr;

// ============================================================================
// COM Class Factory & Registry Exports
// ============================================================================

enum class SapiClassKind {
  Voice,
  Category,
  Token,
  EnumTokens,
  DataKey,
};

class SapiClassFactory final : public IClassFactory {
public:
  explicit SapiClassFactory(SapiClassKind kind) : kind_(kind) {
    gActiveObjects.fetch_add(1, std::memory_order_relaxed);
  }
  ~SapiClassFactory() { gActiveObjects.fetch_sub(1, std::memory_order_relaxed); }

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    *ppv = nullptr;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IClassFactory)) {
      *ppv = static_cast<IClassFactory*>(this);
      AddRef();
      return S_OK;
    }
    return E_NOINTERFACE;
  }
  ULONG STDMETHODCALLTYPE AddRef() override {
    return static_cast<ULONG>(ref_.fetch_add(1, std::memory_order_relaxed) + 1);
  }
  ULONG STDMETHODCALLTYPE Release() override {
    const LONG next = ref_.fetch_sub(1, std::memory_order_acq_rel) - 1;
    if (next == 0) delete this;
    return static_cast<ULONG>(next);
  }

  HRESULT STDMETHODCALLTYPE CreateInstance(IUnknown* pUnkOuter, REFIID riid,
                                           void** ppvObject) override {
    if (!ppvObject) return E_POINTER;
    *ppvObject = nullptr;
    if (pUnkOuter) return CLASS_E_NOAGGREGATION;
    switch (kind_) {
      case SapiClassKind::Voice:
        return createSpVoiceInstance(riid, ppvObject);
      case SapiClassKind::Category:
        return createSpObjectTokenCategoryInstance(riid, ppvObject);
      case SapiClassKind::Token:
        return createSpObjectTokenInstance(riid, ppvObject);
      case SapiClassKind::EnumTokens:
        return createEnumSpObjectTokensInstance(riid, ppvObject);
      case SapiClassKind::DataKey:
        return createSpDataKeyInstance(riid, ppvObject);
    }
    return E_FAIL;
  }
  HRESULT STDMETHODCALLTYPE LockServer(BOOL fLock) override {
    if (fLock) {
      gActiveObjects.fetch_add(1, std::memory_order_relaxed);
    } else {
      gActiveObjects.fetch_sub(1, std::memory_order_relaxed);
    }
    return S_OK;
  }

private:
  std::atomic<LONG> ref_{1};
  SapiClassKind kind_;
};

void registerSapiClsid(const GUID& clsid, const wchar_t* desc, const wchar_t* dllPath) {
  wchar_t clsidSub[96]{};
  wchar_t inprocSub[128]{};
  dxca::pe::makeClsidSubkeyW(clsid, nullptr, clsidSub, 96u);
  dxca::pe::makeClsidSubkeyW(clsid, L"\\InprocServer32", inprocSub, 128u);
  (void)dxca::pe::writeRegSzW(HKEY_CLASSES_ROOT, clsidSub, nullptr, desc);
  (void)dxca::pe::writeRegSzW(HKEY_CLASSES_ROOT, inprocSub, nullptr, dllPath);
  (void)dxca::pe::writeRegSzW(HKEY_CLASSES_ROOT, inprocSub, L"ThreadingModel", L"Both");
}

void unregisterSapiClsid(const GUID& clsid) {
  wchar_t inprocSub[128]{};
  wchar_t clsidSub[96]{};
  dxca::pe::makeClsidSubkeyW(clsid, L"\\InprocServer32", inprocSub, 128u);
  dxca::pe::makeClsidSubkeyW(clsid, nullptr, clsidSub, 96u);
  (void)RegDeleteKeyW(HKEY_CLASSES_ROOT, inprocSub);
  (void)RegDeleteKeyW(HKEY_CLASSES_ROOT, clsidSub);
}

}  // namespace

}  // namespace dxca::sapi::com

using namespace dxca::sapi::com;

extern "C" {

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID) {
  if (reason == DLL_PROCESS_ATTACH) {
    gModuleHandle = instance;
    DisableThreadLibraryCalls(instance);
  }
  return TRUE;
}

HRESULT WINAPI DllCanUnloadNow(void) {
  return (gActiveObjects.load(std::memory_order_acquire) == 0) ? S_OK : S_FALSE;
}

HRESULT WINAPI DllGetClassObject(REFCLSID rclsid, REFIID riid, void** ppv) {
  if (!ppv) return E_POINTER;
  *ppv = nullptr;
  SapiClassKind kind;
  if (IsEqualGUID(rclsid, kClsidSpVoice)) {
    kind = SapiClassKind::Voice;
  } else if (IsEqualGUID(rclsid, kClsidSpObjectTokenCategory)) {
    kind = SapiClassKind::Category;
  } else if (IsEqualGUID(rclsid, kClsidSpObjectToken)) {
    kind = SapiClassKind::Token;
  } else if (IsEqualGUID(rclsid, kClsidSpObjectTokenEnum)) {
    kind = SapiClassKind::EnumTokens;
  } else if (IsEqualGUID(rclsid, kClsidSpDataKey)) {
    kind = SapiClassKind::DataKey;
  } else {
    return CLASS_E_CLASSNOTAVAILABLE;
  }
  auto* factory = new (std::nothrow) SapiClassFactory(kind);
  if (!factory) return E_OUTOFMEMORY;
  const HRESULT hr = factory->QueryInterface(riid, ppv);
  factory->Release();
  return hr;
}

HRESULT WINAPI DllRegisterServer(void) {
  wchar_t dllPath[MAX_PATH]{};
  if (!GetModuleFileNameW(gModuleHandle, dllPath, MAX_PATH)) {
    std::wcscpy(dllPath, L"sapi.dll");
  }
  registerSapiClsid(kClsidSpVoice, L"DXCA SAPI SpVoice", dllPath);
  registerSapiClsid(kClsidSpObjectTokenCategory, L"DXCA SAPI SpObjectTokenCategory", dllPath);
  registerSapiClsid(kClsidSpObjectToken, L"DXCA SAPI SpObjectToken", dllPath);
  registerSapiClsid(kClsidSpObjectTokenEnum, L"DXCA SAPI SpObjectTokenEnum", dllPath);
  registerSapiClsid(kClsidSpDataKey, L"DXCA SAPI SpDataKey", dllPath);
  return S_OK;
}

HRESULT WINAPI DllUnregisterServer(void) {
  unregisterSapiClsid(kClsidSpVoice);
  unregisterSapiClsid(kClsidSpObjectTokenCategory);
  unregisterSapiClsid(kClsidSpObjectToken);
  unregisterSapiClsid(kClsidSpObjectTokenEnum);
  unregisterSapiClsid(kClsidSpDataKey);
  return S_OK;
}

}  // extern "C"
