// @formal-binding: F-WASAPI-1.1 | lean: DxcaCore.FrontendProtocols, DxcaCore.IdSpace | tla: WasapiEventRing.tla
// Layer 3 (Composition Root): INITGUID, device enumerator, factory, and COM DLL exports.
#define INITGUID
#include "wasapi_state.hpp"
#include "wasapi_client.hpp"
#include "wasapi_session_volume.hpp"
#include "wasapi_spatial.hpp"

#define DXCA_ABI_CHECK_KSMEDIA
#include "generated/abi_constants_check.generated.hpp"

namespace dxca::wasapi::detail {

class DxcaPropertyStore final : public IPropertyStore {
public:
  explicit DxcaPropertyStore(const EndpointDesc& desc) : desc_(desc) {
    gState.activeComObjects.fetch_add(1, std::memory_order_relaxed);
  }

  ~DxcaPropertyStore() { gState.activeComObjects.fetch_sub(1, std::memory_order_relaxed); }

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) {
      return E_POINTER;
    }
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IPropertyStore)) {
      *ppv = static_cast<IPropertyStore*>(this);
      AddRef();
      return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
  }

  ULONG STDMETHODCALLTYPE AddRef() override { return static_cast<ULONG>(refCount_.addRef()); }

  bool tryAddRef() noexcept { return refCount_.tryAddRef(); }

  ULONG STDMETHODCALLTYPE Release() override {
    const int32_t next = refCount_.release();
    if (next == 0) {
      delete this;
    }
    return static_cast<ULONG>(next);
  }

  HRESULT STDMETHODCALLTYPE GetCount(DWORD* cProps) override {
    if (!cProps) {
      return E_POINTER;
    }
    *cProps = 7u;
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE GetAt(DWORD iProp, PROPERTYKEY* pkey) override {
    if (!pkey) {
      return E_POINTER;
    }
    switch (iProp) {
      case 0u:
        *pkey = PKEY_Device_FriendlyName;
        return S_OK;
      case 1u:
        *pkey = PKEY_DeviceInterface_FriendlyName;
        return S_OK;
      case 2u:
        *pkey = PKEY_AudioEngine_DeviceFormat;
        return S_OK;
      case 3u:
        *pkey = PKEY_Device_DeviceDesc;
        return S_OK;
      case 4u:
        *pkey = PKEY_AudioEndpoint_FormFactor;
        return S_OK;
      case 5u:
        *pkey = PKEY_AudioEndpoint_PhysicalSpeakers;
        return S_OK;
      case 6u:
        *pkey = PKEY_AudioEndpoint_GUID;
        return S_OK;
      default:
        return E_INVALIDARG;
    }
  }

  HRESULT STDMETHODCALLTYPE GetValue(REFPROPERTYKEY key, PROPVARIANT* pv) override {
    if (!pv) {
      return E_POINTER;
    }
    std::memset(pv, 0, sizeof(*pv));
    if (propKeyEqual(key, PKEY_Device_FriendlyName) || propKeyEqual(key, PKEY_Device_DeviceDesc)) {
      pv->vt = VT_LPWSTR;
      pv->pwszVal = dupCoTaskWideString(desc_.friendlyName);
      return pv->pwszVal ? S_OK : E_OUTOFMEMORY;
    }
    if (propKeyEqual(key, PKEY_DeviceInterface_FriendlyName)) {
      pv->vt = VT_LPWSTR;
      pv->pwszVal = dupCoTaskWideString(L"dxca AUHAL");
      return pv->pwszVal ? S_OK : E_OUTOFMEMORY;
    }
    if (propKeyEqual(key, PKEY_AudioEndpoint_FormFactor)) {
      pv->vt = VT_UI4;
      pv->ulVal = (desc_.flow == eCapture) ? 4u : 1u;  // Microphone=4, Speakers=1
      return S_OK;
    }
    if (propKeyEqual(key, PKEY_AudioEndpoint_PhysicalSpeakers)) {
      pv->vt = VT_UI4;
      pv->ulVal = SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT;
      return S_OK;
    }
    if (propKeyEqual(key, PKEY_AudioEndpoint_GUID)) {
      pv->vt = VT_LPWSTR;
      pv->pwszVal =
          dupCoTaskWideString((desc_.flow == eCapture) ? L"{DEF00001-9C6D-47ED-AAF1-4DDA8F2B5C03}"
                                                       : L"{DEF00000-9C6D-47ED-AAF1-4DDA8F2B5C03}");
      return pv->pwszVal ? S_OK : E_OUTOFMEMORY;
    }
    if (propKeyEqual(key, PKEY_AudioEngine_DeviceFormat)) {
      auto* blob = static_cast<BYTE*>(CoTaskMemAlloc(sizeof(WAVEFORMATEXTENSIBLE)));
      if (!blob) {
        return E_OUTOFMEMORY;
      }
      fillDefaultMixFormat(reinterpret_cast<WAVEFORMATEXTENSIBLE*>(blob));
      pv->vt = VT_BLOB;
      pv->blob.cbSize = sizeof(WAVEFORMATEXTENSIBLE);
      pv->blob.pBlobData = blob;
      return S_OK;
    }
    pv->vt = VT_EMPTY;
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE SetValue(REFPROPERTYKEY, REFPROPVARIANT) override {
    return STG_E_ACCESSDENIED;
  }

  HRESULT STDMETHODCALLTYPE Commit() override { return STG_E_ACCESSDENIED; }

private:
  dxca::protocol::TryAddRefCounter refCount_{1};
  EndpointDesc desc_{};
};

class DxcaMMDevice final : public IMMDevice, public IMMEndpoint {
public:
  explicit DxcaMMDevice(const EndpointDesc& desc) : desc_(desc) {
    gState.activeComObjects.fetch_add(1, std::memory_order_relaxed);
  }
  ~DxcaMMDevice() { gState.activeComObjects.fetch_sub(1, std::memory_order_relaxed); }

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) {
      return E_POINTER;
    }
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IMMDevice)) {
      *ppv = static_cast<IMMDevice*>(this);
      AddRef();
      return S_OK;
    }
    if (IsEqualGUID(riid, IID_IMMEndpoint)) {
      *ppv = static_cast<IMMEndpoint*>(this);
      AddRef();
      return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
  }

  ULONG STDMETHODCALLTYPE AddRef() override { return static_cast<ULONG>(refCount_.addRef()); }

  bool tryAddRef() noexcept { return refCount_.tryAddRef(); }

  ULONG STDMETHODCALLTYPE Release() override {
    const int32_t next = refCount_.release();
    if (next == 0) {
      delete this;
    }
    return static_cast<ULONG>(next);
  }
  HRESULT STDMETHODCALLTYPE Activate(REFIID iid, DWORD, PROPVARIANT*, void** ppv) override {
    if (!ppv) {
      return E_POINTER;
    }
    *ppv = nullptr;
    if (IsEqualGUID(iid, IID_IAudioClient) || IsEqualGUID(iid, IID_IAudioClient2) ||
        IsEqualGUID(iid, IID_IAudioClient3)) {
      return createAudioClientInstance(desc_.flow, iid, ppv);
    }
    if (IsEqualGUID(iid, IID_IAudioSessionManager) || IsEqualGUID(iid, IID_IAudioSessionManager2)) {
      return createAudioSessionManagerInstance(iid, ppv);
    }
    if (IsEqualGUID(iid, IID_IAudioEndpointVolume) ||
        IsEqualGUID(iid, IID_IAudioEndpointVolumeEx)) {
      return createAudioEndpointVolumeInstance(desc_.flow, iid, ppv);
    }
    if (IsEqualGUID(iid, IID_IAudioMeterInformation)) {
      return createAudioMeterInformationInstance(desc_.flow, iid, ppv);
    }
    if (IsEqualGUID(iid, IID_ISpatialAudioClient) || IsEqualGUID(iid, kIidISpatialAudioClient2)) {
      if (!dxca::generated::wasapi_guards::validateWasapiEndpointActivate(desc_.flow == eCapture,
                                                                          1u)) {
        return AUDCLNT_E_WRONG_ENDPOINT_TYPE;
      }
      return createSpatialAudioClientInstance(iid, ppv);
    }
    if (IsEqualGUID(iid, kIidDirectSound) || IsEqualGUID(iid, kIidDirectSound8) ||
        IsEqualGUID(iid, kIidDirectSoundCapture) || IsEqualGUID(iid, kIidDirectSoundCapture8)) {
      const bool wantCap =
          IsEqualGUID(iid, kIidDirectSoundCapture) || IsEqualGUID(iid, kIidDirectSoundCapture8);
      if (!dxca::generated::wasapi_guards::validateWasapiEndpointActivate(desc_.flow == eCapture,
                                                                          wantCap ? 3u : 2u)) {
        return AUDCLNT_E_WRONG_ENDPOINT_TYPE;
      }
      static std::atomic<HMODULE> sDsoundMod{nullptr};
      HMODULE dsMod = dxca::protocol::loadCachedSystemModule(sDsoundMod, L"dsound.dll");
      if (!dsMod) return E_FAIL;
      using FnDsCreate = HRESULT(WINAPI*)(LPCGUID, void**, IUnknown*);
      const char* sym = IsEqualGUID(iid, kIidDirectSound)          ? "DirectSoundCreate"
                        : IsEqualGUID(iid, kIidDirectSound8)       ? "DirectSoundCreate8"
                        : IsEqualGUID(iid, kIidDirectSoundCapture) ? "DirectSoundCaptureCreate"
                                                                   : "DirectSoundCaptureCreate8";
      auto fn = reinterpret_cast<FnDsCreate>(GetProcAddress(dsMod, sym));
      if (!fn) return E_NOINTERFACE;
      return fn(nullptr, ppv, nullptr);
    }
    if (IsEqualGUID(iid, IID_ISpatialAudioMetadataClient)) {
      if (!dxca::generated::wasapi_guards::validateWasapiEndpointActivate(desc_.flow == eCapture,
                                                                          1u)) {
        return AUDCLNT_E_WRONG_ENDPOINT_TYPE;
      }
      return createSpatialAudioMetadataClientInstance(iid, ppv);
    }
    return E_NOINTERFACE;
  }

  HRESULT STDMETHODCALLTYPE OpenPropertyStore(DWORD, IPropertyStore** ppProperties) override {
    if (!ppProperties) {
      return E_POINTER;
    }
    auto* store = new (std::nothrow) DxcaPropertyStore(desc_);
    *ppProperties = store;
    return store ? S_OK : E_OUTOFMEMORY;
  }

  HRESULT STDMETHODCALLTYPE GetId(LPWSTR* ppstrId) override {
    if (!ppstrId) {
      return E_POINTER;
    }
    *ppstrId = dupCoTaskWideString(desc_.id);
    return *ppstrId ? S_OK : E_OUTOFMEMORY;
  }

  HRESULT STDMETHODCALLTYPE GetState(DWORD* pdwState) override {
    if (!pdwState) {
      return E_POINTER;
    }
    *pdwState = DEVICE_STATE_ACTIVE;
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE GetDataFlow(EDataFlow* pDataFlow) override {
    if (!pDataFlow) {
      return E_POINTER;
    }
    *pDataFlow = desc_.flow;
    return S_OK;
  }

  const wchar_t* id() const noexcept { return desc_.id; }
  int32_t currentRefCount() const noexcept { return refCount_.load(); }

private:
  dxca::protocol::TryAddRefCounter refCount_{1};
  EndpointDesc desc_{};
};

// Reuse canonical IMMDevice instances per endpoint ID so pointer equality (device == def_dev) holds.
DxcaMMDevice* getOrCreateCanonicalDevice(const EndpointDesc& desc) {
  gState.ensureInit();
  EnterCriticalSection(&gState.cs);
  for (DxcaMMDevice* dev : gState.cachedDevices) {
    if (dev && wcscmp(dev->id(), desc.id) == 0) {
      dev->AddRef();
      LeaveCriticalSection(&gState.cs);
      return dev;
    }
  }
  auto* dev = new (std::nothrow) DxcaMMDevice(desc);
  if (dev) {
    gState.cachedDevices.push_back(dev);
    dev->AddRef();
  }
  LeaveCriticalSection(&gState.cs);
  return dev;
}

class DxcaDeviceCollection final : public IMMDeviceCollection {
public:
  explicit DxcaDeviceCollection(std::vector<EndpointDesc> endpoints)
      : endpoints_(std::move(endpoints)) {
    gState.activeComObjects.fetch_add(1, std::memory_order_relaxed);
  }
  ~DxcaDeviceCollection() { gState.activeComObjects.fetch_sub(1, std::memory_order_relaxed); }

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IMMDeviceCollection)) {
      *ppv = static_cast<IMMDeviceCollection*>(this);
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

  HRESULT STDMETHODCALLTYPE GetCount(UINT* pcDevices) override {
    if (!pcDevices) return E_POINTER;
    *pcDevices = static_cast<UINT>(endpoints_.size());
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE Item(UINT nDevice, IMMDevice** ppdevice) override {
    if (!ppdevice) return E_POINTER;
    if (nDevice >= endpoints_.size()) {
      *ppdevice = nullptr;
      return E_INVALIDARG;
    }
    auto* dev = getOrCreateCanonicalDevice(endpoints_[nDevice]);
    *ppdevice = dev;
    return dev ? S_OK : E_OUTOFMEMORY;
  }

private:
  LONG refCount_ = 1;
  std::vector<EndpointDesc> endpoints_{};
};

class DxcaDeviceEnumerator final : public IMMDeviceEnumerator {
public:
  DxcaDeviceEnumerator() { gState.activeComObjects.fetch_add(1, std::memory_order_relaxed); }
  ~DxcaDeviceEnumerator() { gState.activeComObjects.fetch_sub(1, std::memory_order_relaxed); }

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IMMDeviceEnumerator)) {
      *ppv = static_cast<IMMDeviceEnumerator*>(this);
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

  HRESULT STDMETHODCALLTYPE EnumAudioEndpoints(EDataFlow dataFlow, DWORD dwStateMask,
                                               IMMDeviceCollection** ppDevices) override {
    if (!ppDevices) return E_POINTER;
    *ppDevices = nullptr;
    if (!dxca::generated::wasapi_guards::validateWasapiEndpointEnum(static_cast<uint32_t>(dataFlow),
                                                                    0u, false)) {
      return E_INVALIDARG;
    }
    std::vector<EndpointDesc> list{};
    if ((dwStateMask & DEVICE_STATE_ACTIVE) != 0u) {
      buildEndpointList(dataFlow, list);
    }
    auto* col = new (std::nothrow) DxcaDeviceCollection(std::move(list));
    *ppDevices = col;
    return col ? S_OK : E_OUTOFMEMORY;
  }

  HRESULT STDMETHODCALLTYPE GetDefaultAudioEndpoint(EDataFlow dataFlow, ERole role,
                                                    IMMDevice** ppEndpoint) override {
    if (!ppEndpoint) return E_POINTER;
    *ppEndpoint = nullptr;
    if (!dxca::generated::wasapi_guards::validateWasapiEndpointEnum(
            static_cast<uint32_t>(dataFlow), static_cast<uint32_t>(role), true)) {
      return E_INVALIDARG;
    }
    std::vector<EndpointDesc> list{};
    buildEndpointList(dataFlow, list);
    if (list.empty()) {
      return E_NOTFOUND;
    }
    auto* dev = getOrCreateCanonicalDevice(list[0]);
    *ppEndpoint = dev;
    return dev ? S_OK : E_OUTOFMEMORY;
  }

  HRESULT STDMETHODCALLTYPE GetDevice(LPCWSTR pwstrId, IMMDevice** ppDevice) override {
    if (!ppDevice) return E_POINTER;
    *ppDevice = nullptr;
    if (!pwstrId) return E_POINTER;
    std::vector<EndpointDesc> list{};
    buildEndpointList(eAll, list);
    for (const auto& ep : list) {
      if (wcscmp(ep.id, pwstrId) == 0) {
        auto* dev = getOrCreateCanonicalDevice(ep);
        *ppDevice = dev;
        return dev ? S_OK : E_OUTOFMEMORY;
      }
    }
    return E_NOTFOUND;
  }

  HRESULT STDMETHODCALLTYPE
  RegisterEndpointNotificationCallback(IMMNotificationClient* pClient) override {
    return gState.registerNotify(pClient);
  }

  HRESULT STDMETHODCALLTYPE
  UnregisterEndpointNotificationCallback(IMMNotificationClient* pClient) override {
    return gState.unregisterNotify(pClient);
  }

private:
  LONG refCount_ = 1;
};

class DxcaClassFactory final : public IClassFactory {
public:
  explicit DxcaClassFactory(bool policyConfig = false) : policyConfig_(policyConfig) {
    gState.activeComObjects.fetch_add(1, std::memory_order_relaxed);
  }
  ~DxcaClassFactory() { gState.activeComObjects.fetch_sub(1, std::memory_order_relaxed); }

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

  HRESULT STDMETHODCALLTYPE CreateInstance(IUnknown* pUnkOuter, REFIID riid,
                                           void** ppvObject) override {
    if (!ppvObject) return E_POINTER;
    *ppvObject = nullptr;
    if (pUnkOuter) return CLASS_E_NOAGGREGATION;
    if (policyConfig_) {
      return createPolicyConfigInstance(riid, ppvObject);
    }
    auto* enumerator = new (std::nothrow) DxcaDeviceEnumerator();
    if (!enumerator) return E_OUTOFMEMORY;
    const HRESULT hr = enumerator->QueryInterface(riid, ppvObject);
    enumerator->Release();
    return hr;
  }

  HRESULT STDMETHODCALLTYPE LockServer(WINBOOL) override { return S_OK; }

private:
  bool policyConfig_ = false;
  LONG refCount_ = 1;
};

class DxcaActivateAsyncOp final : public IActivateAudioInterfaceAsyncOperation {
public:
  DxcaActivateAsyncOp(HRESULT hr, IUnknown* iface) : activateHr_(hr), iface_(iface) {
    if (iface_) iface_->AddRef();
    gState.activeComObjects.fetch_add(1, std::memory_order_relaxed);
  }
  ~DxcaActivateAsyncOp() {
    if (iface_) iface_->Release();
    gState.activeComObjects.fetch_sub(1, std::memory_order_relaxed);
  }

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) ||
        IsEqualGUID(riid, IID_IActivateAudioInterfaceAsyncOperation)) {
      *ppv = static_cast<IActivateAudioInterfaceAsyncOperation*>(this);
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

  HRESULT STDMETHODCALLTYPE GetActivateResult(HRESULT* activateResult,
                                              IUnknown** activatedInterface) override {
    if (!activateResult || !activatedInterface) {
      return E_POINTER;
    }
    *activateResult = activateHr_;
    if (SUCCEEDED(activateHr_) && iface_) {
      iface_->AddRef();
      *activatedInterface = iface_;
    } else {
      *activatedInterface = nullptr;
    }
    return S_OK;
  }

private:
  LONG refCount_ = 1;
  HRESULT activateHr_ = E_FAIL;
  IUnknown* iface_ = nullptr;
};

}  // namespace dxca::wasapi::detail

using namespace dxca::wasapi::detail;

extern "C" {

static HMODULE gDllModule = nullptr;

BOOL WINAPI DllMain(HINSTANCE hinstDLL, DWORD fdwReason, LPVOID) {
  if (fdwReason == DLL_PROCESS_ATTACH) {
    gDllModule = hinstDLL;
    DisableThreadLibraryCalls(hinstDLL);
    gState.ensureInit();
  }
  return TRUE;
}

HRESULT WINAPI DllGetClassObject(REFCLSID rclsid, REFIID riid, void** ppv) {
  if (!ppv) {
    return E_POINTER;
  }
  *ppv = nullptr;
  const bool isMmdev = IsEqualGUID(rclsid, CLSID_MMDeviceEnumerator);
  const bool isPolicy = IsEqualGUID(rclsid, CLSID_CPolicyConfigClient) ||
                        IsEqualGUID(rclsid, CLSID_CPolicyConfigVistaClient);
  if (!isMmdev && !isPolicy) {
    return CLASS_E_CLASSNOTAVAILABLE;
  }
  auto* factory = new (std::nothrow) DxcaClassFactory(isPolicy);
  if (!factory) {
    return E_OUTOFMEMORY;
  }
  const HRESULT hr = factory->QueryInterface(riid, ppv);
  factory->Release();
  return hr;
}

HRESULT WINAPI DllCanUnloadNow(void) {
  gState.ensureInit();
  EnterCriticalSection(&gState.cs);
  const LONG cached = static_cast<LONG>(gState.cachedDevices.size());
  bool anyExternallyHeld = false;
  for (DxcaMMDevice* dev : gState.cachedDevices) {
    if (dev && dev->currentRefCount() > 1) {
      anyExternallyHeld = true;
      break;
    }
  }
  LeaveCriticalSection(&gState.cs);
  if (anyExternallyHeld) {
    return S_FALSE;
  }
  return (gState.activeComObjects.load(std::memory_order_acquire) <= cached) ? S_OK : S_FALSE;
}

static HRESULT registerComInprocClass(const wchar_t* clsidStr, const wchar_t* classDesc,
                                      const wchar_t* modPath) {
  wchar_t clsidSubkey[96]{};
  wchar_t inprocSubkey[128]{};
  _snwprintf(clsidSubkey, 95u, L"CLSID\\%ls", clsidStr);
  _snwprintf(inprocSubkey, 127u, L"CLSID\\%ls\\InprocServer32", clsidStr);
  static constexpr wchar_t kThreadingModel[] = L"Both";

  HKEY clsidKey = nullptr;
  LONG rc = RegCreateKeyExW(HKEY_CLASSES_ROOT, clsidSubkey, 0u, nullptr, 0u, KEY_WRITE, nullptr,
                            &clsidKey, nullptr);
  if (rc != ERROR_SUCCESS) {
    return HRESULT_FROM_WIN32(static_cast<DWORD>(rc));
  }
  rc = RegSetValueExW(clsidKey, nullptr, 0u, REG_SZ, reinterpret_cast<const BYTE*>(classDesc),
                      static_cast<DWORD>((std::wcslen(classDesc) + 1u) * sizeof(wchar_t)));
  RegCloseKey(clsidKey);
  if (rc != ERROR_SUCCESS) {
    return HRESULT_FROM_WIN32(static_cast<DWORD>(rc));
  }

  HKEY inprocKey = nullptr;
  rc = RegCreateKeyExW(HKEY_CLASSES_ROOT, inprocSubkey, 0u, nullptr, 0u, KEY_WRITE, nullptr,
                       &inprocKey, nullptr);
  if (rc != ERROR_SUCCESS) {
    return HRESULT_FROM_WIN32(static_cast<DWORD>(rc));
  }
  rc = RegSetValueExW(inprocKey, nullptr, 0u, REG_SZ, reinterpret_cast<const BYTE*>(modPath),
                      static_cast<DWORD>((std::wcslen(modPath) + 1u) * sizeof(wchar_t)));
  if (rc == ERROR_SUCCESS) {
    rc = RegSetValueExW(inprocKey, L"ThreadingModel", 0u, REG_SZ,
                        reinterpret_cast<const BYTE*>(kThreadingModel),
                        static_cast<DWORD>((std::wcslen(kThreadingModel) + 1u) * sizeof(wchar_t)));
  }
  RegCloseKey(inprocKey);
  return (rc == ERROR_SUCCESS) ? S_OK : HRESULT_FROM_WIN32(static_cast<DWORD>(rc));
}

HRESULT WINAPI DllRegisterServer(void) {
  wchar_t modPath[MAX_PATH] = L"C:\\windows\\system32\\mmdevapi.dll";
  if (gDllModule) {
    wchar_t queried[MAX_PATH]{};
    const DWORD len = GetModuleFileNameW(gDllModule, queried, MAX_PATH);
    if (len > 0u && len < MAX_PATH) {
      wcsncpy(modPath, queried, MAX_PATH - 1u);
      modPath[MAX_PATH - 1u] = L'\0';
    }
  }
  HRESULT hr = registerComInprocClass(L"{BCDE0395-E52F-467C-8E3D-C4579291692E}",
                                      L"MMDeviceEnumerator class", modPath);
  if (FAILED(hr)) {
    return hr;
  }
  hr = registerComInprocClass(L"{870AF99C-171D-4F9E-AF0D-E63DF40C2BC9}",
                              L"CPolicyConfigClient class", modPath);
  if (FAILED(hr)) {
    return hr;
  }
  return registerComInprocClass(L"{294935CE-F637-4E7C-A41B-AB255460B862}",
                                L"CPolicyConfigVistaClient class", modPath);
}

HRESULT WINAPI DllUnregisterServer(void) {
  RegDeleteKeyW(HKEY_CLASSES_ROOT,
                L"CLSID\\{BCDE0395-E52F-467C-8E3D-C4579291692E}\\InprocServer32");
  RegDeleteKeyW(HKEY_CLASSES_ROOT, L"CLSID\\{BCDE0395-E52F-467C-8E3D-C4579291692E}");
  RegDeleteKeyW(HKEY_CLASSES_ROOT,
                L"CLSID\\{870AF99C-171D-4F9E-AF0D-E63DF40C2BC9}\\InprocServer32");
  RegDeleteKeyW(HKEY_CLASSES_ROOT, L"CLSID\\{870AF99C-171D-4F9E-AF0D-E63DF40C2BC9}");
  RegDeleteKeyW(HKEY_CLASSES_ROOT,
                L"CLSID\\{294935CE-F637-4E7C-A41B-AB255460B862}\\InprocServer32");
  RegDeleteKeyW(HKEY_CLASSES_ROOT, L"CLSID\\{294935CE-F637-4E7C-A41B-AB255460B862}");
  return S_OK;
}

HRESULT WINAPI ActivateAudioInterfaceAsync(
    const WCHAR* deviceInterfacePath, REFIID riid, PROPVARIANT* activationParams,
    IActivateAudioInterfaceCompletionHandler* completionHandler,
    IActivateAudioInterfaceAsyncOperation** activationOperation) {
  if (!deviceInterfacePath || !activationOperation || !completionHandler) {
    return E_POINTER;
  }
  *activationOperation = nullptr;

  EDataFlow flow = eRender;
  if (wcsstr(deviceInterfacePath, L"capture") != nullptr ||
      wcsstr(deviceInterfacePath, L"CAPTURE") != nullptr ||
      wcsstr(deviceInterfacePath, L"{0.0.1.") != nullptr ||
      wcsstr(deviceInterfacePath, L"2eef81be-33fa-4800-9670-1cd474972c3f") != nullptr ||
      wcsstr(deviceInterfacePath, L"2EEF81BE-33FA-4800-9670-1CD474972C3F") != nullptr) {
    flow = eCapture;
  }
  (void)activationParams;

  std::vector<EndpointDesc> eps{};
  buildEndpointList(flow, eps);
  if (eps.empty()) {
    return E_NOTFOUND;
  }
  DxcaMMDevice dev(eps[0]);
  IUnknown* activated = nullptr;
  const HRESULT actHr =
      dev.Activate(riid, CLSCTX_ALL, activationParams, reinterpret_cast<void**>(&activated));
  auto* op = new (std::nothrow) DxcaActivateAsyncOp(actHr, activated);
  if (activated) {
    activated->Release();
  }
  if (!op) {
    return E_OUTOFMEMORY;
  }
  op->AddRef();
  *activationOperation = op;
  completionHandler->ActivateCompleted(op);
  op->Release();
  return S_OK;
}

LRESULT WINAPI DriverProc(DWORD_PTR, HDRVR, UINT uMsg, LPARAM, LPARAM) {
  switch (uMsg) {
    case DRV_LOAD:
    case DRV_ENABLE:
    case DRV_OPEN:
    case DRV_CLOSE:
    case DRV_DISABLE:
    case DRV_FREE:
      return 1;
    case DRV_QUERYCONFIGURE:
      return 0;
    default:
      return 0;
  }
}

}  // extern "C"
