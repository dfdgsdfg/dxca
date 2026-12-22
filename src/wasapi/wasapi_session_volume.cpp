// Layer 2: WASAPI session manager, endpoint volume, peak meter, and IPolicyConfig.
#include "wasapi_session_volume.hpp"
#include "wasapi_client.hpp"

namespace dxca::wasapi::detail {

class DxcaStandaloneSessionVolume final : public ISimpleAudioVolume {
 public:
  DxcaStandaloneSessionVolume() {
    gState.activeComObjects.fetch_add(1, std::memory_order_relaxed);
  }
  ~DxcaStandaloneSessionVolume() {
    gState.activeComObjects.fetch_sub(1, std::memory_order_relaxed);
  }

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_ISimpleAudioVolume)) {
      *ppv = static_cast<ISimpleAudioVolume*>(this);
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
  HRESULT STDMETHODCALLTYPE SetMasterVolume(float fLevel, LPCGUID) override {
    if (!std::isfinite(fLevel) || fLevel < 0.0f || fLevel > 1.0f) return E_INVALIDARG;
    gState.ensureInit();
    EnterCriticalSection(&gState.cs);
    gState.sessionVolumeScalar = fLevel;
    LeaveCriticalSection(&gState.cs);
    refreshAllRenderClients();
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetMasterVolume(float* pfLevel) override {
    if (!pfLevel) return E_POINTER;
    gState.ensureInit();
    EnterCriticalSection(&gState.cs);
    *pfLevel = gState.sessionVolumeScalar;
    LeaveCriticalSection(&gState.cs);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE SetMute(const WINBOOL bMute, LPCGUID) override {
    gState.ensureInit();
    EnterCriticalSection(&gState.cs);
    gState.sessionMuted = (bMute != FALSE);
    LeaveCriticalSection(&gState.cs);
    refreshAllRenderClients();
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetMute(WINBOOL* pbMute) override {
    if (!pbMute) return E_POINTER;
    gState.ensureInit();
    EnterCriticalSection(&gState.cs);
    *pbMute = gState.sessionMuted ? TRUE : FALSE;
    LeaveCriticalSection(&gState.cs);
    return S_OK;
  }

 private:
  LONG refCount_ = 1;
};

class DxcaSessionEnumerator final : public IAudioSessionEnumerator {
 public:
  explicit DxcaSessionEnumerator(IAudioSessionControl* ctrl) : ctrl_(ctrl) {
    if (ctrl_) ctrl_->AddRef();
    gState.activeComObjects.fetch_add(1, std::memory_order_relaxed);
  }
  ~DxcaSessionEnumerator() {
    if (ctrl_) ctrl_->Release();
    gState.activeComObjects.fetch_sub(1, std::memory_order_relaxed);
  }

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IAudioSessionEnumerator)) {
      *ppv = static_cast<IAudioSessionEnumerator*>(this);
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
  HRESULT STDMETHODCALLTYPE GetCount(int* SessionCount) override {
    if (!SessionCount) return E_POINTER;
    *SessionCount = ctrl_ ? 1 : 0;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetSession(int SessionCount, IAudioSessionControl** Session) override {
    if (!Session) return E_POINTER;
    if (SessionCount != 0 || !ctrl_) {
      *Session = nullptr;
      return E_INVALIDARG;
    }
    ctrl_->AddRef();
    *Session = ctrl_;
    return S_OK;
  }

 private:
  LONG refCount_ = 1;
  IAudioSessionControl* ctrl_ = nullptr;
};

class DxcaAudioSessionManager final : public IAudioSessionManager2 {
 public:
  DxcaAudioSessionManager() {
    defaultControl_ = new (std::nothrow) DxcaAudioSessionControl(GUID{});
    gState.activeComObjects.fetch_add(1, std::memory_order_relaxed);
  }
  ~DxcaAudioSessionManager() {
    if (defaultControl_) defaultControl_->Release();
    gState.activeComObjects.fetch_sub(1, std::memory_order_relaxed);
  }

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IAudioSessionManager) ||
        IsEqualGUID(riid, IID_IAudioSessionManager2)) {
      *ppv = static_cast<IAudioSessionManager2*>(this);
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
  HRESULT STDMETHODCALLTYPE GetAudioSessionControl(LPCGUID,
                                                   DWORD,
                                                   IAudioSessionControl** SessionControl) override {
    if (!SessionControl) return E_POINTER;
    if (!defaultControl_) return E_OUTOFMEMORY;
    defaultControl_->AddRef();
    *SessionControl = defaultControl_;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetSimpleAudioVolume(LPCGUID,
                                                 DWORD,
                                                 ISimpleAudioVolume** AudioVolume) override {
    if (!AudioVolume) return E_POINTER;
    auto* vol = new (std::nothrow) DxcaStandaloneSessionVolume();
    *AudioVolume = vol;
    return vol ? S_OK : E_OUTOFMEMORY;
  }
  HRESULT STDMETHODCALLTYPE GetSessionEnumerator(IAudioSessionEnumerator** SessionEnum) override {
    if (!SessionEnum) return E_POINTER;
    auto* e = new (std::nothrow) DxcaSessionEnumerator(defaultControl_);
    *SessionEnum = e;
    return e ? S_OK : E_OUTOFMEMORY;
  }
  HRESULT STDMETHODCALLTYPE RegisterSessionNotification(IAudioSessionNotification* n) override {
    return n ? S_OK : E_POINTER;
  }
  HRESULT STDMETHODCALLTYPE UnregisterSessionNotification(IAudioSessionNotification* n) override {
    return n ? S_OK : E_POINTER;
  }
  HRESULT STDMETHODCALLTYPE RegisterDuckNotification(LPCWSTR, IAudioVolumeDuckNotification* d) override {
    return d ? S_OK : E_POINTER;
  }
  HRESULT STDMETHODCALLTYPE UnregisterDuckNotification(IAudioVolumeDuckNotification* d) override {
    return d ? S_OK : E_POINTER;
  }

 private:
  LONG refCount_ = 1;
  DxcaAudioSessionControl* defaultControl_ = nullptr;
};

class DxcaAudioEndpointVolume final : public IAudioEndpointVolumeEx {
 public:
  explicit DxcaAudioEndpointVolume(EDataFlow flow) : flow_(flow) {
    gState.ensureInit();
    gState.activeComObjects.fetch_add(1, std::memory_order_relaxed);
  }
  ~DxcaAudioEndpointVolume() {
    gState.activeComObjects.fetch_sub(1, std::memory_order_relaxed);
  }

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IAudioEndpointVolume) ||
        IsEqualGUID(riid, IID_IAudioEndpointVolumeEx)) {
      *ppv = static_cast<IAudioEndpointVolumeEx*>(this);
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

  HRESULT STDMETHODCALLTYPE RegisterControlChangeNotify(
      IAudioEndpointVolumeCallback* pNotify) override {
    if (!pNotify) return E_POINTER;
    EnterCriticalSection(&gState.cs);
    auto& vec = stateLocked().callbacks;
    if (std::find(vec.begin(), vec.end(), pNotify) == vec.end()) {
      pNotify->AddRef();
      vec.push_back(pNotify);
    }
    LeaveCriticalSection(&gState.cs);
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE UnregisterControlChangeNotify(
      IAudioEndpointVolumeCallback* pNotify) override {
    if (!pNotify) return E_POINTER;
    EnterCriticalSection(&gState.cs);
    auto& vec = stateLocked().callbacks;
    auto it = std::find(vec.begin(), vec.end(), pNotify);
    if (it != vec.end()) {
      (*it)->Release();
      vec.erase(it);
    }
    LeaveCriticalSection(&gState.cs);
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE GetChannelCount(UINT* pnChannelCount) override {
    if (!pnChannelCount) return E_POINTER;
    *pnChannelCount = 2u;
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE SetMasterVolumeLevel(FLOAT fLevelDB,
                                                 LPCGUID pguidEventContext) override {
    if (!std::isfinite(fLevelDB) ||
        !dxca::generated::wasapi_guards::validateWasapiRangeMilli(
            static_cast<int64_t>(std::llround(static_cast<double>(fLevelDB) * 1000.0)), -65250, 0)) {
      return E_INVALIDARG;
    }
    return SetMasterVolumeLevelScalar(dxca::wasapi::dbToScalar(fLevelDB), pguidEventContext);
  }

  HRESULT STDMETHODCALLTYPE SetMasterVolumeLevelScalar(FLOAT fLevel,
                                                       LPCGUID pguidEventContext) override {
    if (!std::isfinite(fLevel) ||
        !dxca::generated::wasapi_guards::validateWasapiRangeMilli(
            static_cast<int64_t>(std::llround(static_cast<double>(fLevel) * 1000.0)), 0, 1000)) {
      return E_INVALIDARG;
    }
    applyAndNotify([&](WasapiGlobalState::EndpointVolumeState& s) {
      s.masterScalar = fLevel;
      s.channelScalar[0] = fLevel;
      s.channelScalar[1] = fLevel;
    }, pguidEventContext);
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE GetMasterVolumeLevel(FLOAT* pfLevelDB) override {
    if (!pfLevelDB) return E_POINTER;
    EnterCriticalSection(&gState.cs);
    const float s = stateLocked().masterScalar;
    LeaveCriticalSection(&gState.cs);
    *pfLevelDB = dxca::wasapi::scalarToDb(s);
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE GetMasterVolumeLevelScalar(FLOAT* pfLevel) override {
    if (!pfLevel) return E_POINTER;
    EnterCriticalSection(&gState.cs);
    *pfLevel = stateLocked().masterScalar;
    LeaveCriticalSection(&gState.cs);
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE SetChannelVolumeLevel(UINT nChannel,
                                                  FLOAT fLevelDB,
                                                  LPCGUID pguidEventContext) override {
    if (!std::isfinite(fLevelDB) ||
        !dxca::generated::wasapi_guards::validateWasapiRangeMilli(
            static_cast<int64_t>(std::llround(static_cast<double>(fLevelDB) * 1000.0)), -65250, 0)) {
      return E_INVALIDARG;
    }
    return SetChannelVolumeLevelScalar(nChannel, dxca::wasapi::dbToScalar(fLevelDB),
                                       pguidEventContext);
  }

  HRESULT STDMETHODCALLTYPE SetChannelVolumeLevelScalar(UINT nChannel,
                                                        FLOAT fLevel,
                                                        LPCGUID pguidEventContext) override {
    if (nChannel >= 2u || !std::isfinite(fLevel) ||
        !dxca::generated::wasapi_guards::validateWasapiRangeMilli(
            static_cast<int64_t>(std::llround(static_cast<double>(fLevel) * 1000.0)), 0, 1000)) {
      return E_INVALIDARG;
    }
    applyAndNotify([&](WasapiGlobalState::EndpointVolumeState& s) {
      s.channelScalar[nChannel] = fLevel;
      s.masterScalar = std::max(s.channelScalar[0], s.channelScalar[1]);
    }, pguidEventContext);
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE GetChannelVolumeLevel(UINT nChannel, FLOAT* pfLevelDB) override {
    if (!pfLevelDB) return E_POINTER;
    if (nChannel >= 2u) return E_INVALIDARG;
    EnterCriticalSection(&gState.cs);
    const float s = stateLocked().channelScalar[nChannel];
    LeaveCriticalSection(&gState.cs);
    *pfLevelDB = dxca::wasapi::scalarToDb(s);
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE GetChannelVolumeLevelScalar(UINT nChannel, FLOAT* pfLevel) override {
    if (!pfLevel) return E_POINTER;
    if (nChannel >= 2u) return E_INVALIDARG;
    EnterCriticalSection(&gState.cs);
    *pfLevel = stateLocked().channelScalar[nChannel];
    LeaveCriticalSection(&gState.cs);
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE SetMute(WINBOOL bMute, LPCGUID pguidEventContext) override {
    applyAndNotify([&](WasapiGlobalState::EndpointVolumeState& s) { s.muted = (bMute != FALSE); },
                   pguidEventContext);
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE GetMute(WINBOOL* pbMute) override {
    if (!pbMute) return E_POINTER;
    EnterCriticalSection(&gState.cs);
    *pbMute = stateLocked().muted ? TRUE : FALSE;
    LeaveCriticalSection(&gState.cs);
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE GetVolumeStepInfo(UINT* pnStep, UINT* pnStepCount) override {
    if (!pnStep || !pnStepCount) return E_POINTER;
    EnterCriticalSection(&gState.cs);
    const float s = stateLocked().masterScalar;
    LeaveCriticalSection(&gState.cs);
    *pnStepCount = dxca::wasapi::kEndpointStepCount;
    *pnStep = dxca::wasapi::scalarToVolumeStep(s, dxca::wasapi::kEndpointStepCount);
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE VolumeStepUp(LPCGUID pguidEventContext) override {
    applyAndNotify([&](WasapiGlobalState::EndpointVolumeState& s) {
      const uint32_t cur =
          dxca::wasapi::scalarToVolumeStep(s.masterScalar, dxca::wasapi::kEndpointStepCount);
      const uint32_t next = dxca::generated::wasapi_guards::stepWasapiVolumeStep(
          cur, dxca::wasapi::kEndpointStepCount, true);
      const float sc = dxca::wasapi::volumeStepToScalar(next, dxca::wasapi::kEndpointStepCount);
      s.masterScalar = sc;
      s.channelScalar[0] = sc;
      s.channelScalar[1] = sc;
    }, pguidEventContext);
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE VolumeStepDown(LPCGUID pguidEventContext) override {
    applyAndNotify([&](WasapiGlobalState::EndpointVolumeState& s) {
      const uint32_t cur =
          dxca::wasapi::scalarToVolumeStep(s.masterScalar, dxca::wasapi::kEndpointStepCount);
      const uint32_t next = dxca::generated::wasapi_guards::stepWasapiVolumeStep(
          cur, dxca::wasapi::kEndpointStepCount, false);
      const float sc = dxca::wasapi::volumeStepToScalar(next, dxca::wasapi::kEndpointStepCount);
      s.masterScalar = sc;
      s.channelScalar[0] = sc;
      s.channelScalar[1] = sc;
    }, pguidEventContext);
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE QueryHardwareSupport(DWORD* pdwHardwareSupportMask) override {
    if (!pdwHardwareSupportMask) return E_POINTER;
    *pdwHardwareSupportMask = ENDPOINT_HARDWARE_SUPPORT_VOLUME | ENDPOINT_HARDWARE_SUPPORT_MUTE;
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE GetVolumeRange(FLOAT* pflVolumeMindB,
                                           FLOAT* pflVolumeMaxdB,
                                           FLOAT* pflVolumeIncrementdB) override {
    if (!pflVolumeMindB || !pflVolumeMaxdB || !pflVolumeIncrementdB) return E_POINTER;
    *pflVolumeMindB = dxca::wasapi::kEndpointMinDb;
    *pflVolumeMaxdB = dxca::wasapi::kEndpointMaxDb;
    *pflVolumeIncrementdB = dxca::wasapi::kEndpointStepDb;
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE GetVolumeRangeChannel(UINT iChannel,
                                                  FLOAT* pflVolumeMindB,
                                                  FLOAT* pflVolumeMaxdB,
                                                  FLOAT* pflVolumeIncrementdB) override {
    if (iChannel >= 2u) return E_INVALIDARG;
    return GetVolumeRange(pflVolumeMindB, pflVolumeMaxdB, pflVolumeIncrementdB);
  }

 private:
  WasapiGlobalState::EndpointVolumeState& stateLocked() noexcept {
    return gState.endpointVol[(flow_ == eCapture) ? 1u : 0u];
  }

  template <typename MutateFn>
  void applyAndNotify(MutateFn&& fn, LPCGUID ctx) {
    struct {
      GUID guidEventContext;
      WINBOOL bMuted;
      FLOAT fMasterVolume;
      UINT nChannels;
      FLOAT afChannelVolumes[2];
    } notif{};
    std::vector<IAudioEndpointVolumeCallback*> cbs{};
    float effGain = 1.0f;

    EnterCriticalSection(&gState.cs);
    auto& st = stateLocked();
    fn(st);
    notif.guidEventContext = ctx ? *ctx : GUID{};
    notif.bMuted = st.muted ? TRUE : FALSE;
    notif.fMasterVolume = st.masterScalar;
    notif.nChannels = 2u;
    notif.afChannelVolumes[0] = st.channelScalar[0];
    notif.afChannelVolumes[1] = st.channelScalar[1];
    effGain = st.muted ? 0.0f : st.masterScalar;
    cbs = st.callbacks;
    for (auto* cb : cbs) {
      if (cb) cb->AddRef();
    }
    const bool openSess = (gState.openSessions > 0u);
    LeaveCriticalSection(&gState.cs);

    if (flow_ == eRender && openSess) {
      (void)effGain;
      refreshAllRenderClients();
    }

    for (auto* cb : cbs) {
      if (cb) {
        cb->OnNotify(reinterpret_cast<PAUDIO_VOLUME_NOTIFICATION_DATA>(&notif));
        cb->Release();
      }
    }
  }

  LONG refCount_ = 1;
  EDataFlow flow_ = eRender;
};

class DxcaAudioMeterInformation final : public IAudioMeterInformation {
 public:
  explicit DxcaAudioMeterInformation(EDataFlow flow) : flow_(flow) {
    gState.activeComObjects.fetch_add(1, std::memory_order_relaxed);
  }
  ~DxcaAudioMeterInformation() {
    gState.activeComObjects.fetch_sub(1, std::memory_order_relaxed);
  }

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IAudioMeterInformation)) {
      *ppv = static_cast<IAudioMeterInformation*>(this);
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
  HRESULT STDMETHODCALLTYPE GetPeakValue(float* pfPeak) override {
    if (!pfPeak) return E_POINTER;
    *pfPeak = gState.peakMeter[(flow_ == eCapture) ? 1u : 0u].load(std::memory_order_relaxed);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetMeteringChannelCount(UINT* pnChannels) override {
    if (!pnChannels) return E_POINTER;
    *pnChannels = 2u;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetChannelsPeakValues(UINT32 u32ChannelCount,
                                                  float* afPeakValues) override {
    if (!afPeakValues) return E_POINTER;
    if (u32ChannelCount != 2u) return E_INVALIDARG;
    const float pk =
        gState.peakMeter[(flow_ == eCapture) ? 1u : 0u].load(std::memory_order_relaxed);
    afPeakValues[0] = pk;
    afPeakValues[1] = pk;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE QueryHardwareSupport(DWORD* pdwHardwareSupportMask) override {
    if (!pdwHardwareSupportMask) return E_POINTER;
    *pdwHardwareSupportMask = ENDPOINT_HARDWARE_SUPPORT_METER;
    return S_OK;
  }

 private:
  LONG refCount_ = 1;
  EDataFlow flow_ = eRender;
};

class DxcaPolicyConfig final : public IPolicyConfig, public IPolicyConfigVista {
 public:
  DxcaPolicyConfig() { gState.activeComObjects.fetch_add(1, std::memory_order_relaxed); }
  ~DxcaPolicyConfig() { gState.activeComObjects.fetch_sub(1, std::memory_order_relaxed); }

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IPolicyConfig)) {
      *ppv = static_cast<IPolicyConfig*>(this);
      AddRef();
      return S_OK;
    }
    if (IsEqualGUID(riid, IID_IPolicyConfigVista)) {
      *ppv = static_cast<IPolicyConfigVista*>(this);
      AddRef();
      return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
  }
  ULONG STDMETHODCALLTYPE AddRef() override { return static_cast<ULONG>(InterlockedIncrement(&refCount_)); }
  ULONG STDMETHODCALLTYPE Release() override {
    const LONG next = InterlockedDecrement(&refCount_);
    if (next == 0) delete this;
    return static_cast<ULONG>(next);
  }
  HRESULT STDMETHODCALLTYPE GetMixFormat(PCWSTR, WAVEFORMATEX** ppFormat) override {
    if (!ppFormat) return E_POINTER;
    *ppFormat = allocMixFormatCoTask();
    return *ppFormat ? S_OK : E_OUTOFMEMORY;
  }
  HRESULT STDMETHODCALLTYPE GetDeviceFormat(PCWSTR, INT, WAVEFORMATEX** ppFormat) override {
    return GetMixFormat(nullptr, ppFormat);
  }
  HRESULT STDMETHODCALLTYPE ResetDeviceFormat(PCWSTR) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE SetDeviceFormat(PCWSTR, WAVEFORMATEX* fmt, WAVEFORMATEX*) override {
    return fmt ? S_OK : E_POINTER;
  }
  HRESULT STDMETHODCALLTYPE GetProcessingPeriod(PCWSTR,
                                                INT,
                                                INT64* defPeriod,
                                                INT64* minPeriod) override {
    if (defPeriod) *defPeriod = kDefaultPeriodHns;
    if (minPeriod) *minPeriod = kMinimumPeriodHns;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE SetProcessingPeriod(PCWSTR, INT64* period) override {
    return period ? S_OK : E_POINTER;
  }
  HRESULT STDMETHODCALLTYPE GetShareMode(PCWSTR, DeviceShareMode* mode) override {
    if (!mode) return E_POINTER;
    mode->value = 0u;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE SetShareMode(PCWSTR, DeviceShareMode* mode) override {
    return mode ? S_OK : E_POINTER;
  }
  HRESULT STDMETHODCALLTYPE GetPropertyValue(PCWSTR,
                                             BOOL,
                                             const PROPERTYKEY*,
                                             PROPVARIANT* value) override {
    if (!value) return E_POINTER;
    PropVariantInit(value);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetPropertyValue(PCWSTR,
                                             const PROPERTYKEY*,
                                             PROPVARIANT* value) override {
    if (!value) return E_POINTER;
    PropVariantInit(value);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE SetPropertyValue(PCWSTR, BOOL, const PROPERTYKEY*, PROPVARIANT*) override {
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE SetPropertyValue(PCWSTR, const PROPERTYKEY*, PROPVARIANT*) override {
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE SetDefaultEndpoint(PCWSTR deviceId, ERole) override {
    return deviceId ? S_OK : E_POINTER;
  }
  HRESULT STDMETHODCALLTYPE SetEndpointVisibility(PCWSTR deviceId, INT) override {
    return deviceId ? S_OK : E_POINTER;
  }

 private:
  LONG refCount_ = 1;
};

HRESULT createAudioSessionManagerInstance(REFIID iid, void** ppv) {
  auto* mgr = new (std::nothrow) DxcaAudioSessionManager();
  if (!mgr) {
    return E_OUTOFMEMORY;
  }
  const HRESULT hr = mgr->QueryInterface(iid, ppv);
  mgr->Release();
  return hr;
}

HRESULT createAudioEndpointVolumeInstance(EDataFlow flow, REFIID iid, void** ppv) {
  auto* ev = new (std::nothrow) DxcaAudioEndpointVolume(flow);
  if (!ev) {
    return E_OUTOFMEMORY;
  }
  const HRESULT hr = ev->QueryInterface(iid, ppv);
  ev->Release();
  return hr;
}

HRESULT createAudioMeterInformationInstance(EDataFlow flow, REFIID iid, void** ppv) {
  auto* meter = new (std::nothrow) DxcaAudioMeterInformation(flow);
  if (!meter) {
    return E_OUTOFMEMORY;
  }
  const HRESULT hr = meter->QueryInterface(iid, ppv);
  meter->Release();
  return hr;
}

HRESULT createPolicyConfigInstance(REFIID iid, void** ppv) {
  auto* pc = new (std::nothrow) DxcaPolicyConfig();
  if (!pc) {
    return E_OUTOFMEMORY;
  }
  const HRESULT hr = pc->QueryInterface(iid, ppv);
  pc->Release();
  return hr;
}

}  // namespace dxca::wasapi::detail
