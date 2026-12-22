// Layer 1: WASAPI IAudioClient3, render/capture clients, clock, and stream volume.
#include "wasapi_client.hpp"

namespace dxca::wasapi::detail {

class DxcaAudioClient final : public IAudioClient3 {
public:
  explicit DxcaAudioClient(EDataFlow flow) : flow_(flow) {
    channelVolumes_.fill(1.0f);
    sessionOpen_ = gState.acquireSession();
    gState.registerClient(this);
    gState.activeComObjects.fetch_add(1, std::memory_order_relaxed);
  }

  ~DxcaAudioClient() {
    gState.unregisterClient(this);
    cleanupResources();
    (void)refCount_.finishDestroy(false, true);
    if (sessionControl_) {
      sessionControl_->Release();
      sessionControl_ = nullptr;
    }
    if (sessionOpen_) {
      gState.releaseSession();
      sessionOpen_ = false;
    }
    gState.activeComObjects.fetch_sub(1, std::memory_order_relaxed);
  }

  // Sub-service interfaces delegate directly through private tearoff objects holding parent ref.
  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) {
      return E_POINTER;
    }
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IAudioClient) ||
        IsEqualGUID(riid, IID_IAudioClient2) || IsEqualGUID(riid, IID_IAudioClient3)) {
      *ppv = static_cast<IAudioClient3*>(this);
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

  HRESULT STDMETHODCALLTYPE Initialize(AUDCLNT_SHAREMODE ShareMode, DWORD StreamFlags,
                                       REFERENCE_TIME hnsBufferDuration,
                                       REFERENCE_TIME hnsPeriodicity, const WAVEFORMATEX* pFormat,
                                       LPCGUID AudioSessionGuid) override {
    return initializeInternal(ShareMode, StreamFlags, hnsBufferDuration, hnsPeriodicity, pFormat,
                              AudioSessionGuid, true);
  }

  HRESULT initializeInternal(AUDCLNT_SHAREMODE ShareMode, DWORD StreamFlags,
                             REFERENCE_TIME hnsBufferDuration, REFERENCE_TIME hnsPeriodicity,
                             const WAVEFORMATEX* pFormat, LPCGUID AudioSessionGuid,
                             bool checkSharedPeriod = false) {
    WAVEFORMATEXTENSIBLE parsedFmt{};
    uint32_t dxcaFmt = 0u;
    const bool formatOk =
        (pFormat != nullptr) && parseClientWaveFormat(pFormat, &parsedFmt, &dxcaFmt);
    const bool reqLoopback = (StreamFlags & AUDCLNT_STREAMFLAGS_LOOPBACK) != 0u;

    cs_.enter();
    const uint32_t iv = dxca::generated::wasapi_guards::validateWasapiInitArgs(
        pFormat != nullptr, static_cast<uint32_t>(ShareMode), formatOk, reqLoopback,
        flow_ == eRender, initialized_, sessionOpen_, hnsPeriodicity, kDefaultPeriodHns,
        checkSharedPeriod);
    if (iv != 0u) {
      cs_.leave();
      switch (iv) {
        case 1u:
          return E_POINTER;
        case 2u:
          return E_INVALIDARG;
        case 3u:
          return AUDCLNT_E_UNSUPPORTED_FORMAT;
        case 4u:
          return AUDCLNT_E_WRONG_ENDPOINT_TYPE;
        case 5u:
          return AUDCLNT_E_ALREADY_INITIALIZED;
        case 6u:
          return AUDCLNT_E_SERVICE_NOT_RUNNING;
        case 7u:
          return AUDCLNT_E_INVALID_DEVICE_PERIOD;
        default:
          return E_INVALIDARG;
      }
    }

    const uint32_t sampleRate = parsedFmt.Format.nSamplesPerSec;
    const uint32_t blockAlign = parsedFmt.Format.nBlockAlign;
    const bool isExclusive = (ShareMode == AUDCLNT_SHAREMODE_EXCLUSIVE);
    const REFERENCE_TIME basePerHns = isExclusive ? kMinimumPeriodHns : kDefaultPeriodHns;
    const uint32_t defaultPer = dxca::wasapi::hnsToFrames(basePerHns, sampleRate);
    const uint32_t requestedPer =
        (hnsPeriodicity > 0) ? dxca::wasapi::hnsToFrames(hnsPeriodicity, sampleRate) : 0u;
    const uint32_t requestedBuf =
        (hnsBufferDuration > 0) ? dxca::wasapi::hnsToFrames(hnsBufferDuration, sampleRate) : 0u;
    const auto plan = dxca::generated::wasapi_guards::computeWasapiBufferPlan(
        sampleRate, defaultPer, requestedPer, requestedBuf, isExclusive);
    const uint32_t effPeriodFrames = static_cast<uint32_t>(plan.effPeriodFrames);
    const uint32_t bufFrames = static_cast<uint32_t>(plan.bufferFrames);
    // Exclusive event-driven render clients write one full client buffer per wake; back with a
    // double-sized internal ring so the event fires with one full period free while audio plays.
    const uint32_t ringFrames = (isExclusive && !reqLoopback) ? (bufFrames * 2u) : bufFrames;
    const uint32_t bufBytes = ringFrames * blockAlign;

    fmt_ = parsedFmt;
    dxcaFmt_ = dxcaFmt;
    streamFlags_ = StreamFlags;
    isExclusive_ = isExclusive;
    loopback_ = reqLoopback;
    periodFrames_ = effPeriodFrames;
    bufferFrames_ = bufFrames;
    ringFrames_ = ringFrames;
    bufferBytes_ = bufBytes;
    ringSilencedOnUnderrun_ = false;
    eventCallback_ = (StreamFlags & AUDCLNT_STREAMFLAGS_EVENTCALLBACK) != 0u;

    if (!isCapturePathLocked()) {
      voiceId_ = gState.allocVoice();
      bufferId_ = gState.allocBuffer();
      if (voiceId_ == 0u || bufferId_ == 0u) {
        gState.freeVoice(voiceId_);
        gState.freeBuffer(bufferId_);
        voiceId_ = 0u;
        bufferId_ = 0u;
        cs_.leave();
        return E_OUTOFMEMORY;
      }

      renderRing_.assign(bufBytes, 0u);
      renderStaging_.assign(bufBytes, 0u);

      if (!uploadFullSilenceLocked()) {
        renderRing_.clear();
        renderStaging_.clear();
        gState.freeVoice(voiceId_);
        gState.freeBuffer(bufferId_);
        voiceId_ = 0u;
        bufferId_ = 0u;
        cs_.leave();
        return E_FAIL;
      }

      winedxca_submit_packet(DXCA_CMD_VOICE_CREATE, voiceId_, nullptr, 0u, 1, nullptr);

      DxcaCmdVoiceBufferPayload setBuf{bufferId_, 0u, 0u, 0u, 0u, 0u};
      winedxca_submit_packet(DXCA_CMD_VOICE_SET_BUFFER, voiceId_, &setBuf, sizeof(setBuf), 1,
                             nullptr);

      float extGain = 1.0f;
      float extPan = 0.0f;
      gState.effectiveRenderGainPan(extGain, extPan);
      DxcaCmdVoiceParamsPayload vp{};
      vp.gain = extGain;
      vp.pitch = 1.0f;
      vp.looping = 1u;
      vp.sourceRelative = 1u;
      vp.pan = extPan;
      vp.paramMask = DXCA_VPARAM_GAIN | DXCA_VPARAM_PITCH | DXCA_VPARAM_LOOPING |
                     DXCA_VPARAM_SOURCE_REL | DXCA_VPARAM_PAN;
      winedxca_submit_packet(DXCA_CMD_VOICE_SET_PARAMS, voiceId_, &vp, sizeof(vp), 0, nullptr);
      winedxca_flush_sync();
    } else {
      captureStaging_.assign(bufBytes, 0u);
      DxcaCmdCaptureControlPayload cfg{DXCA_CAPTURE_ACT_CONFIGURE, sampleRate,
                                       fmt_.Format.nChannels, dxcaFmt_};
      winedxca_submit_packet(DXCA_CMD_CAPTURE_CONTROL, 0u, &cfg, sizeof(cfg), 1, nullptr);
      winedxca_flush_sync();
    }

    tracker_.reset(ringFrames_, blockAlign, sampleRate);
    sessionGuid_ = AudioSessionGuid ? *AudioSessionGuid : GUID{};
    if (!sessionControl_) {
      sessionControl_ = new (std::nothrow) DxcaAudioSessionControl(sessionGuid_);
    }
    initialized_ = true;
    cs_.leave();
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE GetBufferSize(UINT32* pNumBufferFrames) override {
    if (!pNumBufferFrames) {
      return E_POINTER;
    }
    cs_.enter();
    if (!initialized_) {
      cs_.leave();
      return AUDCLNT_E_NOT_INITIALIZED;
    }
    *pNumBufferFrames = bufferFrames_;
    cs_.leave();
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE GetStreamLatency(REFERENCE_TIME* phnsLatency) override {
    if (!phnsLatency) {
      return E_POINTER;
    }
    cs_.enter();
    if (!initialized_) {
      cs_.leave();
      return AUDCLNT_E_NOT_INITIALIZED;
    }
    *phnsLatency = kDefaultPeriodHns;
    cs_.leave();
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE GetCurrentPadding(UINT32* pNumPaddingFrames) override {
    if (!pNumPaddingFrames) {
      return E_POINTER;
    }
    cs_.enter();
    if (!initialized_) {
      cs_.leave();
      return AUDCLNT_E_NOT_INITIALIZED;
    }
    if (!isCapturePathLocked()) {
      refreshCursorLocked();
      *pNumPaddingFrames = tracker_.currentPaddingFrames();
    } else {
      *pNumPaddingFrames = availableCaptureFramesLocked();
    }
    cs_.leave();
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE IsFormatSupported(AUDCLNT_SHAREMODE ShareMode,
                                              const WAVEFORMATEX* pFormat,
                                              WAVEFORMATEX** ppClosestMatch) override {
    if (ppClosestMatch) {
      *ppClosestMatch = nullptr;
    }
    WAVEFORMATEXTENSIBLE ext{};
    uint32_t dxcaFmt = 0u;
    const bool ok = (pFormat != nullptr) && parseClientWaveFormat(pFormat, &ext, &dxcaFmt);
    const uint32_t verdict = dxca::generated::wasapi_guards::validateWasapiIsFormatSupported(
        pFormat != nullptr, static_cast<uint32_t>(ShareMode), ppClosestMatch != nullptr, ok);
    switch (verdict) {
      case 0u:
        return S_OK;
      case 1u:
        return E_POINTER;
      case 2u:
        return E_INVALIDARG;
      case 3u:
        *ppClosestMatch = allocMixFormatCoTask();
        return *ppClosestMatch ? S_FALSE : E_OUTOFMEMORY;
      default:
        return AUDCLNT_E_UNSUPPORTED_FORMAT;
    }
  }

  HRESULT STDMETHODCALLTYPE GetMixFormat(WAVEFORMATEX** ppDeviceFormat) override {
    if (!ppDeviceFormat) {
      return E_POINTER;
    }
    *ppDeviceFormat = allocMixFormatCoTask();
    return *ppDeviceFormat ? S_OK : E_OUTOFMEMORY;
  }

  HRESULT STDMETHODCALLTYPE GetDevicePeriod(REFERENCE_TIME* phnsDefaultDevicePeriod,
                                            REFERENCE_TIME* phnsMinimumDevicePeriod) override {
    if (!phnsDefaultDevicePeriod && !phnsMinimumDevicePeriod) {
      return E_POINTER;
    }
    if (phnsDefaultDevicePeriod) {
      *phnsDefaultDevicePeriod = kDefaultPeriodHns;
    }
    if (phnsMinimumDevicePeriod) {
      *phnsMinimumDevicePeriod = kMinimumPeriodHns;
    }
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE Start() override {
    cs_.enter();
    const uint32_t sv = dxca::generated::wasapi_guards::validateWasapiStart(
        initialized_, started_, eventCallback_, eventHandle_ != nullptr);
    if (sv != 0u) {
      cs_.leave();
      return (sv == 1u) ? AUDCLNT_E_NOT_INITIALIZED
                        : ((sv == 2u) ? AUDCLNT_E_NOT_STOPPED : AUDCLNT_E_EVENTHANDLE_NOT_SET);
    }

    if (!isCapturePathLocked()) {
      uint32_t startSeq = 0u;
      winedxca_submit_packet(DXCA_CMD_VOICE_PLAY, voiceId_, nullptr, 0u, 1, &startSeq);
      tracker_.onStart(startSeq);
      // Do not synchronously block caller thread beyond packet enqueue; allow immediate writes.
    } else {
      const uint32_t act = loopback_ ? DXCA_CAPTURE_ACT_START_LOOPBACK : DXCA_CAPTURE_ACT_START;
      DxcaCmdCaptureControlPayload capStart{act, 0u, 0u, 0u};
      winedxca_submit_packet(DXCA_CMD_CAPTURE_CONTROL, 0u, &capStart, sizeof(capStart), 1, nullptr);
    }

    started_ = true;
    if (sessionControl_) {
      sessionControl_->setState(AudioSessionStateActive);
    }

    HANDLE evToWake = eventHandle_;
    bool shouldWakeNow = (eventCallback_ && evToWake && !isCapturePathLocked() &&
                          tracker_.availableWriteFrames() > 0u);
    startEventPumpLocked();
    cs_.leave();

    if (shouldWakeNow) {
      SetEvent(evToWake);
    }
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE Stop() override {
    stopEventPump();

    cs_.enter();
    const uint32_t stv = dxca::generated::wasapi_guards::validateWasapiStop(initialized_, started_);
    if (stv != 0u) {
      cs_.leave();
      return (stv == 1u) ? AUDCLNT_E_NOT_INITIALIZED : S_FALSE;
    }

    if (!isCapturePathLocked()) {
      refreshCursorLocked();
      winedxca_submit_packet(DXCA_CMD_VOICE_PAUSE, voiceId_, nullptr, 0u, 1, nullptr);
      tracker_.onStop();
    } else {
      DxcaCmdCaptureControlPayload capStop{DXCA_CAPTURE_ACT_STOP, 0u, 0u, 0u};
      winedxca_submit_packet(DXCA_CMD_CAPTURE_CONTROL, 0u, &capStop, sizeof(capStop), 1, nullptr);
    }
    started_ = false;
    if (sessionControl_) {
      sessionControl_->setState(AudioSessionStateInactive);
    }
    cs_.leave();
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE Reset() override {
    cs_.enter();
    const uint32_t rv = dxca::generated::wasapi_guards::validateWasapiReset(
        initialized_, started_, renderLocked_, captureLockedFrames_);
    if (rv != 0u) {
      cs_.leave();
      return (rv == 1u) ? AUDCLNT_E_NOT_INITIALIZED
                        : ((rv == 2u) ? AUDCLNT_E_NOT_STOPPED : AUDCLNT_E_BUFFER_OPERATION_PENDING);
    }

    if (!isCapturePathLocked()) {
      winedxca_submit_packet(DXCA_CMD_VOICE_REWIND, voiceId_, nullptr, 0u, 1, nullptr);
      std::fill(renderRing_.begin(), renderRing_.end(), 0u);
      (void)uploadFullSilenceLocked();
      winedxca_flush_sync();
      tracker_.rewind();
      ringSilencedOnUnderrun_ = false;
    } else {
      DxcaSharedCaptureRingHeader* hdr = winedxca_get_capture_ring_hdr();
      if (hdr) {
        const uint64_t w = __atomic_load_n(&hdr->writeByteOffset, __ATOMIC_ACQUIRE);
        __atomic_store_n(&hdr->readByteOffset, w, __ATOMIC_RELEASE);
      }
      captureDeviceFrames_ = 0u;
    }
    cs_.leave();
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE SetEventHandle(HANDLE eventHandle) override {
    cs_.enter();
    const uint32_t ev = dxca::generated::wasapi_guards::validateWasapiSetEventHandle(
        eventHandle != nullptr, initialized_, eventCallback_);
    if (ev != 0u) {
      cs_.leave();
      return (ev == 1u)
                 ? E_INVALIDARG
                 : ((ev == 2u) ? AUDCLNT_E_NOT_INITIALIZED : AUDCLNT_E_EVENTHANDLE_NOT_EXPECTED);
    }
    if (eventHandle_ && eventHandleOwned_) {
      CloseHandle(eventHandle_);
      eventHandle_ = nullptr;
      eventHandleOwned_ = false;
    }
    HANDLE dup = nullptr;
    if (DuplicateHandle(GetCurrentProcess(), eventHandle, GetCurrentProcess(), &dup, 0u, FALSE,
                        DUPLICATE_SAME_ACCESS)) {
      eventHandle_ = dup;
      eventHandleOwned_ = true;
    } else {
      eventHandle_ = eventHandle;
      eventHandleOwned_ = false;
    }
    cs_.leave();
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE GetService(REFIID riid, void** ppv) override;

  // IAudioClient2 methods.
  HRESULT STDMETHODCALLTYPE IsOffloadCapable(AUDIO_STREAM_CATEGORY,
                                             WINBOOL* pbOffloadCapable) override {
    if (!pbOffloadCapable) {
      return E_POINTER;
    }
    *pbOffloadCapable = FALSE;
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE SetClientProperties(const AudioClientProperties* pProperties) override {
    cs_.enter();
    const uint32_t pv = dxca::generated::wasapi_guards::validateWasapiClientProps(
        pProperties != nullptr, pProperties ? pProperties->cbSize : 0u,
        static_cast<uint32_t>(sizeof(AudioClientProperties)), initialized_);
    cs_.leave();
    return (pv == 0u) ? S_OK
                      : ((pv == 1u) ? E_POINTER
                                    : ((pv == 2u) ? E_INVALIDARG : AUDCLNT_E_ALREADY_INITIALIZED));
  }

  HRESULT STDMETHODCALLTYPE GetBufferSizeLimits(const WAVEFORMATEX* pFormat, WINBOOL,
                                                REFERENCE_TIME* phnsMinBufferDuration,
                                                REFERENCE_TIME* phnsMaxBufferDuration) override {
    if (!pFormat || !phnsMinBufferDuration || !phnsMaxBufferDuration) {
      return E_POINTER;
    }
    WAVEFORMATEXTENSIBLE ext{};
    uint32_t fmt = 0u;
    if (!parseClientWaveFormat(pFormat, &ext, &fmt)) {
      return AUDCLNT_E_UNSUPPORTED_FORMAT;
    }
    *phnsMinBufferDuration = kMinimumPeriodHns;
    *phnsMaxBufferDuration = 20000000LL;  // 2 seconds
    return S_OK;
  }

  // IAudioClient3 methods.
  HRESULT STDMETHODCALLTYPE GetSharedModeEnginePeriod(const WAVEFORMATEX* pFormat,
                                                      UINT32* pDefaultPeriodInFrames,
                                                      UINT32* pFundamentalPeriodInFrames,
                                                      UINT32* pMinPeriodInFrames,
                                                      UINT32* pMaxPeriodInFrames) override {
    if (!pFormat || !pDefaultPeriodInFrames || !pFundamentalPeriodInFrames || !pMinPeriodInFrames ||
        !pMaxPeriodInFrames) {
      return E_POINTER;
    }
    WAVEFORMATEXTENSIBLE ext{};
    uint32_t fmt = 0u;
    if (!parseClientWaveFormat(pFormat, &ext, &fmt)) {
      return AUDCLNT_E_UNSUPPORTED_FORMAT;
    }
    const auto sp =
        dxca::generated::wasapi_guards::computeWasapiSharedPeriods(pFormat->nSamplesPerSec);
    *pFundamentalPeriodInFrames = static_cast<UINT32>(sp.fundamental);
    *pDefaultPeriodInFrames = static_cast<UINT32>(sp.defaultFrames);
    *pMinPeriodInFrames = static_cast<UINT32>(sp.minFrames);
    *pMaxPeriodInFrames = static_cast<UINT32>(sp.maxFrames);
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE GetCurrentSharedModeEnginePeriod(
      WAVEFORMATEX** ppFormat, UINT32* pCurrentPeriodInFrames) override {
    if (!ppFormat || !pCurrentPeriodInFrames) {
      return E_POINTER;
    }
    cs_.enter();
    if (!initialized_) {
      cs_.leave();
      return AUDCLNT_E_NOT_INITIALIZED;
    }
    auto* wfx = static_cast<WAVEFORMATEXTENSIBLE*>(CoTaskMemAlloc(sizeof(WAVEFORMATEXTENSIBLE)));
    if (!wfx) {
      cs_.leave();
      return E_OUTOFMEMORY;
    }
    *wfx = fmt_;
    *ppFormat = &wfx->Format;
    *pCurrentPeriodInFrames = periodFrames_;
    cs_.leave();
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE InitializeSharedAudioStream(DWORD StreamFlags, UINT32 PeriodInFrames,
                                                        const WAVEFORMATEX* pFormat,
                                                        LPCGUID AudioSessionGuid) override {
    if (!pFormat || PeriodInFrames == 0u) {
      return E_INVALIDARG;
    }
    const REFERENCE_TIME perHns =
        dxca::wasapi::framesToHns(PeriodInFrames, pFormat->nSamplesPerSec);
    return initializeInternal(AUDCLNT_SHAREMODE_SHARED, StreamFlags, perHns * 2, perHns, pFormat,
                              AudioSessionGuid);
  }

  // Service methods called by nested tearoffs.
  HRESULT renderGetBuffer(UINT32 numFramesRequested, BYTE** ppData) {
    if (!ppData) {
      return E_POINTER;
    }
    *ppData = nullptr;
    cs_.enter();
    if (initialized_ && !isCapturePathLocked() && !renderLocked_) {
      refreshCursorLocked();
    }
    const uint32_t avail = initialized_ ? tracker_.availableWriteFrames() : 0u;
    const uint32_t startFrame = tracker_.writeFramePos;
    const auto plan = dxca::generated::wasapi_guards::planWasapiRenderGetBuffer(
        initialized_, isCapturePathLocked(), renderLocked_, numFramesRequested, avail, startFrame,
        ringFrames_);
    if (plan.code != 0u) {
      cs_.leave();
      switch (plan.code) {
        case 1u:
          return AUDCLNT_E_NOT_INITIALIZED;
        case 2u:
          return AUDCLNT_E_WRONG_ENDPOINT_TYPE;
        case 3u:
          return AUDCLNT_E_OUT_OF_ORDER;
        default:
          return AUDCLNT_E_BUFFER_TOO_LARGE;
      }
    }
    const uint32_t blockAlign = fmt_.Format.nBlockAlign;
    renderDirectRing_ = plan.useDirectRing;
    *ppData = plan.useDirectRing
                  ? (renderRing_.data() + static_cast<size_t>(startFrame) * blockAlign)
                  : renderStaging_.data();
    renderLocked_ = true;
    renderLockStartFrame_ = startFrame;
    renderLockFrames_ = static_cast<uint32_t>(plan.lockFrames);
    cs_.leave();
    return S_OK;
  }

  HRESULT renderReleaseBuffer(UINT32 numFramesWritten, DWORD dwFlags) {
    cs_.enter();
    const auto plan = dxca::generated::wasapi_guards::planWasapiRenderRelease(
        initialized_, renderLocked_, numFramesWritten, renderLockFrames_, renderLockStartFrame_,
        tracker_.lastPlayFrame, ringFrames_, tracker_.playedFramesTotal,
        tracker_.writtenFramesTotal);
    if (plan.code != 0u) {
      cs_.leave();
      return (plan.code == 1u)
                 ? AUDCLNT_E_NOT_INITIALIZED
                 : ((plan.code == 2u) ? AUDCLNT_E_OUT_OF_ORDER : AUDCLNT_E_INVALID_SIZE);
    }

    if (numFramesWritten > 0u) {
      ringSilencedOnUnderrun_ = false;
      const uint32_t blockAlign = fmt_.Format.nBlockAlign;
      const uint8_t silenceByte = (fmt_.Format.wBitsPerSample == 8u) ? 0x80u : 0x00u;
      const bool underranDuringLock = plan.underran;
      const uint32_t dstStartFrame = static_cast<uint32_t>(plan.dstStartFrame);
      const uint32_t tailFrames = static_cast<uint32_t>(plan.tailFrames);
      const uint32_t headFrames = static_cast<uint32_t>(plan.headFrames);
      const uint32_t off1 = dstStartFrame * blockAlign;
      const uint32_t len1 = tailFrames * blockAlign;
      const uint32_t len2 = headFrames * blockAlign;

      if ((dwFlags & AUDCLNT_BUFFERFLAGS_SILENT) != 0u) {
        std::memset(renderRing_.data() + off1, silenceByte, len1);
        if (len2 > 0u) {
          std::memset(renderRing_.data(), silenceByte, len2);
        }
      } else if (!renderDirectRing_) {
        std::memcpy(renderRing_.data() + off1, renderStaging_.data(), len1);
        if (len2 > 0u) {
          std::memcpy(renderRing_.data(), renderStaging_.data() + len1, len2);
        }
      } else if (underranDuringLock && dstStartFrame != renderLockStartFrame_) {
        const uint32_t srcOff = renderLockStartFrame_ * blockAlign;
        const uint32_t totalBytes = numFramesWritten * blockAlign;
        if (renderStaging_.size() < totalBytes) {
          renderStaging_.resize(totalBytes);
        }
        std::memcpy(renderStaging_.data(), renderRing_.data() + srcOff, totalBytes);
        std::memcpy(renderRing_.data() + off1, renderStaging_.data(), len1);
        if (len2 > 0u) {
          std::memcpy(renderRing_.data(), renderStaging_.data() + len1, len2);
        }
      }

      if (len1 > 0u) {
        patchBufferRangeLocked(off1, len1);
      }
      if (len2 > 0u) {
        patchBufferRangeLocked(0u, len2);
      }
      if ((dwFlags & AUDCLNT_BUFFERFLAGS_SILENT) == 0u) {
        float blockPeak = 0.0f;
        const bool isF32 = (dxcaFmt_ == DXCA_FMT_MONO_F32 || dxcaFmt_ == DXCA_FMT_STEREO_F32 ||
                            dxcaFmt_ == DXCA_FMT_QUAD_F32 || dxcaFmt_ == DXCA_FMT_51CHN_F32 ||
                            dxcaFmt_ == DXCA_FMT_61CHN_F32 || dxcaFmt_ == DXCA_FMT_71CHN_F32);
        const uint8_t* ptr = renderRing_.data() + off1;
        if (isF32) {
          const uint32_t samples = std::min<uint32_t>(len1 / 4u, 256u);
          const auto* fp = reinterpret_cast<const float*>(ptr);
          for (uint32_t i = 0u; i < samples; ++i) {
            blockPeak = std::max(blockPeak, std::min(1.0f, std::fabs(fp[i])));
          }
        } else if (fmt_.Format.wBitsPerSample == 16u) {
          const uint32_t samples = std::min<uint32_t>(len1 / 2u, 256u);
          const auto* sp = reinterpret_cast<const int16_t*>(ptr);
          for (uint32_t i = 0u; i < samples; ++i) {
            blockPeak = std::max(blockPeak, std::fabs(static_cast<float>(sp[i])) / 32768.0f);
          }
        }
        gState.peakMeter[(flow_ == eCapture) ? 1u : 0u].store(blockPeak, std::memory_order_relaxed);
      } else {
        gState.peakMeter[(flow_ == eCapture) ? 1u : 0u].store(0.0f, std::memory_order_relaxed);
      }
      tracker_.onReleaseWrite(numFramesWritten);
    } else if (tracker_.playedFramesTotal > tracker_.writtenFramesTotal) {
      tracker_.onReleaseWrite(0u);
    }

    renderLocked_ = false;
    renderDirectRing_ = false;
    renderLockFrames_ = 0u;
    cs_.leave();
    return S_OK;
  }

  HRESULT captureGetNextPacketSize(UINT32* pNumFramesInNextPacket) {
    if (!pNumFramesInNextPacket) {
      return E_POINTER;
    }
    cs_.enter();
    if (!initialized_) {
      cs_.leave();
      return AUDCLNT_E_NOT_INITIALIZED;
    }
    if (!isCapturePathLocked()) {
      cs_.leave();
      return AUDCLNT_E_WRONG_ENDPOINT_TYPE;
    }
    *pNumFramesInNextPacket = availableCaptureFramesLocked();
    cs_.leave();
    return S_OK;
  }

  HRESULT captureGetBuffer(BYTE** ppData, UINT32* pNumFramesToRead, DWORD* pdwFlags,
                           UINT64* pu64DevicePosition, UINT64* pu64QPCPosition) {
    if (!ppData || !pNumFramesToRead || !pdwFlags) {
      return E_POINTER;
    }
    *ppData = nullptr;
    *pNumFramesToRead = 0u;
    *pdwFlags = 0u;

    cs_.enter();
    DxcaSharedCaptureRingHeader* hdr = winedxca_get_capture_ring_hdr();
    const uint8_t* ringData = winedxca_get_capture_ring_data();
    const uint32_t blockAlign = fmt_.Format.nBlockAlign;
    const uint32_t cap = (hdr && ringData) ? hdr->capacityBytes : 0u;
    const uint64_t w =
        (hdr && ringData) ? __atomic_load_n(&hdr->writeByteOffset, __ATOMIC_ACQUIRE) : 0ull;
    const uint64_t r0 =
        (hdr && ringData) ? __atomic_load_n(&hdr->readByteOffset, __ATOMIC_RELAXED) : 0ull;
    const auto plan = dxca::generated::wasapi_guards::planWasapiCaptureGetBuffer(
        initialized_, isCapturePathLocked(), captureLockedFrames_, w, r0, cap, blockAlign,
        bufferFrames_);
    if (plan.code != 0u) {
      if (plan.code == 4u && plan.discontinuity && hdr) {
        __atomic_store_n(&hdr->readByteOffset, plan.alignedReadOff, __ATOMIC_RELEASE);
      }
      cs_.leave();
      switch (plan.code) {
        case 1u:
          return AUDCLNT_E_NOT_INITIALIZED;
        case 2u:
          return AUDCLNT_E_WRONG_ENDPOINT_TYPE;
        case 3u:
          return AUDCLNT_E_OUT_OF_ORDER;
        default:
          return AUDCLNT_S_BUFFER_EMPTY;
      }
    }

    const bool discontinuity = plan.discontinuity;
    const uint64_t r = plan.alignedReadOff;
    const uint32_t availFrames = static_cast<uint32_t>(plan.availFrames);
    const uint32_t bytesToCopy = static_cast<uint32_t>(plan.bytesToCopy);
    uint32_t remaining = bytesToCopy;
    uint32_t dstOff = 0u;
    uint64_t curR = r;
    while (remaining > 0u) {
      const uint32_t srcOff = static_cast<uint32_t>(curR % cap);
      const uint32_t chunk = std::min<uint32_t>(remaining, cap - srcOff);
      std::memcpy(captureStaging_.data() + dstOff, ringData + srcOff, chunk);
      dstOff += chunk;
      curR += chunk;
      remaining -= chunk;
    }

    bool allZero = true;
    for (uint32_t i = 0u; i < bytesToCopy; ++i) {
      if (captureStaging_[i] != 0u) {
        allZero = false;
        break;
      }
    }

    capturePendingReadCursor_ = r;
    capturePendingReadBytes_ = bytesToCopy;
    captureLockedFrames_ = availFrames;
    float capPeak = 0.0f;
    if (!allZero && bytesToCopy > 0u) {
      if (dxcaFmt_ == DXCA_FMT_MONO_F32 || dxcaFmt_ == DXCA_FMT_STEREO_F32) {
        const auto* pf = reinterpret_cast<const float*>(captureStaging_.data());
        const size_t n = bytesToCopy / sizeof(float);
        for (size_t i = 0u; i < n; ++i) {
          const float v = std::fabs(pf[i]);
          if (std::isfinite(v) && v > capPeak) capPeak = v;
        }
      } else if (dxcaFmt_ == DXCA_FMT_MONO8 || dxcaFmt_ == DXCA_FMT_STEREO8) {
        for (size_t i = 0u; i < bytesToCopy; ++i) {
          const float v = std::fabs((static_cast<float>(captureStaging_[i]) - 128.0f) / 128.0f);
          if (v > capPeak) capPeak = v;
        }
      } else {
        const auto* ps = reinterpret_cast<const int16_t*>(captureStaging_.data());
        const size_t n = bytesToCopy / sizeof(int16_t);
        for (size_t i = 0u; i < n; ++i) {
          const float v = std::fabs(static_cast<float>(ps[i]) / 32768.0f);
          if (v > capPeak) capPeak = v;
        }
      }
    }
    gState.peakMeter[1].store(std::clamp(capPeak, 0.0f, 1.0f), std::memory_order_relaxed);
    *ppData = captureStaging_.data();
    *pNumFramesToRead = availFrames;
    DWORD flags = allZero ? AUDCLNT_BUFFERFLAGS_SILENT : 0u;
    if (discontinuity) {
      flags |= AUDCLNT_BUFFERFLAGS_DATA_DISCONTINUITY;
    }
    *pdwFlags = flags;
    if (pu64DevicePosition) {
      *pu64DevicePosition = captureDeviceFrames_;
    }
    if (pu64QPCPosition) {
      *pu64QPCPosition = queryQpcInHns();
    }
    cs_.leave();
    return S_OK;
  }

  HRESULT captureReleaseBuffer(UINT32 numFramesRead) {
    cs_.enter();
    const uint32_t cv = dxca::generated::wasapi_guards::validateWasapiCaptureRelease(
        initialized_, captureLockedFrames_, numFramesRead);
    if (cv != 0u) {
      cs_.leave();
      if (cv == 4u) return S_OK;
      return (cv == 1u) ? AUDCLNT_E_NOT_INITIALIZED
                        : ((cv == 2u) ? AUDCLNT_E_OUT_OF_ORDER : AUDCLNT_E_INVALID_SIZE);
    }
    if (numFramesRead > 0u) {
      DxcaSharedCaptureRingHeader* hdr = winedxca_get_capture_ring_hdr();
      if (hdr) {
        __atomic_store_n(&hdr->readByteOffset, capturePendingReadCursor_ + capturePendingReadBytes_,
                         __ATOMIC_RELEASE);
      }
      captureDeviceFrames_ += numFramesRead;
    }
    captureLockedFrames_ = 0u;
    capturePendingReadBytes_ = 0u;
    cs_.leave();
    return S_OK;
  }

  HRESULT clockGetFrequency(UINT64* pu64Frequency) {
    if (!pu64Frequency) {
      return E_POINTER;
    }
    cs_.enter();
    if (!initialized_) {
      cs_.leave();
      return AUDCLNT_E_NOT_INITIALIZED;
    }
    *pu64Frequency =
        (!isCapturePathLocked())
            ? tracker_.clockFrequencyBytesPerSec()
            : (static_cast<UINT64>(fmt_.Format.nSamplesPerSec) * fmt_.Format.nBlockAlign);
    cs_.leave();
    return S_OK;
  }

  HRESULT clockGetPosition(UINT64* pu64Position, UINT64* pu64QPCPosition) {
    if (!pu64Position) {
      return E_POINTER;
    }
    cs_.enter();
    if (!initialized_) {
      cs_.leave();
      return AUDCLNT_E_NOT_INITIALIZED;
    }
    if (!isCapturePathLocked()) {
      refreshCursorLocked();
      *pu64Position = tracker_.clockPositionBytes();
    } else {
      *pu64Position = captureDeviceFrames_ * fmt_.Format.nBlockAlign;
    }
    cs_.leave();
    if (pu64QPCPosition) {
      *pu64QPCPosition = queryQpcInHns();
    }
    return S_OK;
  }

  HRESULT clockGetDevicePosition(UINT64* pu64DevicePosition, UINT64* pu64QPCPosition) {
    if (!pu64DevicePosition) {
      return E_POINTER;
    }
    cs_.enter();
    if (!initialized_) {
      cs_.leave();
      return AUDCLNT_E_NOT_INITIALIZED;
    }
    if (!isCapturePathLocked()) {
      refreshCursorLocked();
      *pu64DevicePosition = tracker_.playedFramesTotal;
    } else {
      *pu64DevicePosition = captureDeviceFrames_;
    }
    cs_.leave();
    if (pu64QPCPosition) {
      *pu64QPCPosition = queryQpcInHns();
    }
    return S_OK;
  }

  HRESULT setMasterVolume(float level) {
    if (!std::isfinite(level) || level < 0.0f || level > 1.0f) {
      return E_INVALIDARG;
    }
    gState.ensureInit();
    EnterCriticalSection(&gState.cs);
    gState.sessionVolumeScalar = level;
    LeaveCriticalSection(&gState.cs);
    refreshAllRenderClients();
    return S_OK;
  }

  HRESULT getMasterVolume(float* outLevel) {
    if (!outLevel) {
      return E_POINTER;
    }
    gState.ensureInit();
    EnterCriticalSection(&gState.cs);
    *outLevel = gState.sessionVolumeScalar;
    LeaveCriticalSection(&gState.cs);
    return S_OK;
  }

  HRESULT setMute(WINBOOL bMute) {
    gState.ensureInit();
    EnterCriticalSection(&gState.cs);
    gState.sessionMuted = (bMute != FALSE);
    LeaveCriticalSection(&gState.cs);
    refreshAllRenderClients();
    return S_OK;
  }

  HRESULT getMute(WINBOOL* pbMute) {
    if (!pbMute) {
      return E_POINTER;
    }
    gState.ensureInit();
    EnterCriticalSection(&gState.cs);
    *pbMute = gState.sessionMuted ? TRUE : FALSE;
    LeaveCriticalSection(&gState.cs);
    return S_OK;
  }

  HRESULT getStreamChannelCount(UINT32* outCount) {
    if (!outCount) {
      return E_POINTER;
    }
    cs_.enter();
    *outCount = fmt_.Format.nChannels;
    cs_.leave();
    return S_OK;
  }

  HRESULT setStreamChannelVolume(UINT32 index, float level) {
    if (!std::isfinite(level) || level < 0.0f || level > 1.0f) {
      return E_INVALIDARG;
    }
    cs_.enter();
    if (index >= fmt_.Format.nChannels || index >= channelVolumes_.size()) {
      cs_.leave();
      return E_INVALIDARG;
    }
    channelVolumes_[index] = level;
    pushGainPanLocked();
    cs_.leave();
    return S_OK;
  }

  HRESULT getStreamChannelVolume(UINT32 index, float* outLevel) {
    if (!outLevel) {
      return E_POINTER;
    }
    cs_.enter();
    if (index >= fmt_.Format.nChannels || index >= channelVolumes_.size()) {
      cs_.leave();
      return E_INVALIDARG;
    }
    *outLevel = channelVolumes_[index];
    cs_.leave();
    return S_OK;
  }

  HRESULT setStreamAllVolumes(UINT32 count, const float* vols) {
    if (!vols) {
      return E_POINTER;
    }
    cs_.enter();
    if (count != fmt_.Format.nChannels || count > channelVolumes_.size()) {
      cs_.leave();
      return E_INVALIDARG;
    }
    for (UINT32 i = 0u; i < count; ++i) {
      if (!std::isfinite(vols[i]) || vols[i] < 0.0f || vols[i] > 1.0f) {
        cs_.leave();
        return E_INVALIDARG;
      }
    }
    for (UINT32 i = 0u; i < count; ++i) {
      channelVolumes_[i] = vols[i];
    }
    pushGainPanLocked();
    cs_.leave();
    return S_OK;
  }

  HRESULT getStreamAllVolumes(UINT32 count, float* vols) {
    if (!vols) {
      return E_POINTER;
    }
    cs_.enter();
    if (count != fmt_.Format.nChannels || count > channelVolumes_.size()) {
      cs_.leave();
      return E_INVALIDARG;
    }
    for (UINT32 i = 0u; i < count; ++i) {
      vols[i] = channelVolumes_[i];
    }
    cs_.leave();
    return S_OK;
  }

private:
  static DWORD WINAPI eventPumpProc(LPVOID param) {
    auto* self = static_cast<DxcaAudioClient*>(param);
    return self->runEventPump();
  }

  DWORD runEventPump() {
    uint64_t lastSignaledWriteMarker = UINT64_MAX;
    uint64_t lastSignaledCapWritePos = UINT64_MAX;
    while (!pumpStop_.load(std::memory_order_acquire)) {
      cs_.enter();
      HANDLE stopEv = stopPumpEvent_;
      cs_.leave();
      if (stopEv) {
        if (WaitForSingleObject(stopEv, 4u) == WAIT_OBJECT_0) {
          break;
        }
      } else {
        Sleep(4u);
      }

      cs_.enter();
      if (started_) {
        bool shouldSignal = false;
        if (!isCapturePathLocked()) {
          // Always refresh render cursor for both polling and event-driven clients so underruns
          // silence stale ring PCM and clock laps never wrap silently.
          refreshCursorLocked();
          if (eventCallback_ && eventHandle_) {
            const uint32_t avail = tracker_.availableWriteFrames();
            // Exclusive event-driven callers request bufferFrames_ per wake (MSDN contract);
            // with ringFrames_ == 2 * bufferFrames_, this wakes while one full buffer still plays.
            const uint32_t wakeThreshold = isExclusive_ ? bufferFrames_ : periodFrames_;
            if (avail >= wakeThreshold && tracker_.playedFramesTotal != lastSignaledWriteMarker) {
              lastSignaledWriteMarker = tracker_.playedFramesTotal;
              shouldSignal = true;
            }
          }
        } else if (eventCallback_ && eventHandle_) {
          const DxcaSharedCaptureRingHeader* hdr = winedxca_get_capture_ring_hdr();
          const uint64_t wPos =
              hdr ? __atomic_load_n(&hdr->writeByteOffset, __ATOMIC_ACQUIRE) : 0ull;
          const uint32_t avail = availableCaptureFramesLocked();
          if (avail > 0u && wPos != lastSignaledCapWritePos) {
            lastSignaledCapWritePos = wPos;
            shouldSignal = true;
          }
        }
        if (shouldSignal && eventCallback_ && eventHandle_) {
          // Signal while holding cs_ so SetEventHandle() cannot CloseHandle(eventHandle_) concurrently.
          SetEvent(eventHandle_);
        }
      }
      cs_.leave();
    }
    return 0u;
  }

  void startEventPumpLocked() DXCA_REQUIRES(cs_) {
    if (pumpThread_) {
      return;
    }
    // Always run the cursor pump for render clients (even polling clients without EVENTCALLBACK)
    // so underruns silence stale ring audio and clock laps never wrap silently; capture clients
    // only need the pump when event-driven.
    if (isCapturePathLocked() && (!eventCallback_ || !eventHandle_)) {
      return;
    }
    if (!isCapturePathLocked() && eventCallback_ && !eventHandle_) {
      // Allow polling silence refresh even before SetEventHandle; event signaling checks eventHandle_.
    }
    pumpStop_.store(false, std::memory_order_release);
    if (!stopPumpEvent_) {
      stopPumpEvent_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    } else {
      ResetEvent(stopPumpEvent_);
    }
    pumpThread_ = CreateThread(nullptr, 0u, &DxcaAudioClient::eventPumpProc, this, 0u, nullptr);
  }

  void stopEventPump() {
    HANDLE t = nullptr;
    cs_.enter();
    pumpStop_.store(true, std::memory_order_release);
    if (stopPumpEvent_) {
      SetEvent(stopPumpEvent_);
    }
    t = pumpThread_;
    pumpThread_ = nullptr;
    cs_.leave();
    if (t) {
      WaitForSingleObject(t, INFINITE);
      CloseHandle(t);
    }
  }

  bool uploadFullSilenceLocked() {
    if (bufferBytes_ == 0u || bufferId_ == 0u) {
      return false;
    }
    const uint8_t silenceByte = (fmt_.Format.wBitsPerSample == 8u) ? 0x80u : 0x00u;
    std::vector<uint8_t> zeros(std::min<uint32_t>(bufferBytes_, 512u * 1024u), silenceByte);
    if (bufferBytes_ <= zeros.size()) {
      uint32_t poolOff = 0u;
      if (!stagePoolSlice(zeros.data(), bufferBytes_, &poolOff)) {
        return false;
      }
      DxcaCmdBufferDataPayload data{};
      data.bufferId = bufferId_;
      data.format = dxcaFmt_;
      data.sampleRate = fmt_.Format.nSamplesPerSec;
      data.poolOffset = poolOff;
      data.byteLength = bufferBytes_;
      return winedxca_submit_packet(DXCA_CMD_BUFFER_DATA, 0u, &data, sizeof(data), 1, nullptr) != 0;
    }
    // Larger buffers use sync upload path once at Initialize/Reset.
    return winedxca_upload_buffer_sync(bufferId_, dxcaFmt_, fmt_.Format.nSamplesPerSec,
                                       renderRing_.data(), bufferBytes_) != 0;
  }

  void patchBufferRangeLocked(uint32_t dstByteOffset, uint32_t byteLength) DXCA_REQUIRES(cs_) {
    uint32_t remaining = byteLength;
    uint32_t curOff = dstByteOffset;
    while (remaining > 0u) {
      const uint32_t chunk = std::min<uint32_t>(remaining, 256u * 1024u);
      uint32_t poolOff = 0u;
      if (!stagePoolSlice(renderRing_.data() + curOff, chunk, &poolOff)) {
        // Fallback to synchronous full-ring upload when the shared PCM staging pool is full.
        (void)winedxca_upload_buffer_sync(bufferId_, dxcaFmt_, fmt_.Format.nSamplesPerSec,
                                          renderRing_.data(), bufferBytes_);
        break;
      }
      DxcaCmdBufferPatchPayload patch{};
      patch.bufferId = bufferId_;
      patch.format = dxcaFmt_;
      patch.sampleRate = fmt_.Format.nSamplesPerSec;
      patch.poolOffset = poolOff;
      patch.dstByteOffset = curOff;
      patch.byteLength = chunk;
      winedxca_submit_packet(DXCA_CMD_BUFFER_PATCH, 0u, &patch, sizeof(patch), 0, nullptr);
      curOff += chunk;
      remaining -= chunk;
    }
  }

  void refreshCursorLocked() noexcept DXCA_REQUIRES(cs_) {
    if (isCapturePathLocked() || voiceId_ == 0u) {
      return;
    }
    const DxcaSharedCursorSlot* slot = winedxca_get_cursor_slot(voiceId_);
    if (!slot) {
      return;
    }
    DxcaSharedCursorSlot snap{};
    (void)dxcaReadCursorSlotConsistent(slot, &snap);
    const uint64_t prevWritten = tracker_.writtenFramesTotal;
    tracker_.observeCursor(snap.playByteOffset, snap.notifyEpoch, started_, renderLocked_);
    // On render underrun (writtenFramesTotal jumped forward by observeCursor), zero stale PCM
    // in the ring once so looping AUHAL playback does not repeat old frames in a stutter loop.
    if (tracker_.writtenFramesTotal > prevWritten && !renderRing_.empty() &&
        !ringSilencedOnUnderrun_) {
      const uint8_t silenceByte = (fmt_.Format.wBitsPerSample == 8u) ? 0x80u : 0x00u;
      std::fill(renderRing_.begin(), renderRing_.end(), silenceByte);
      patchBufferRangeLocked(0u, bufferBytes_);
      ringSilencedOnUnderrun_ = true;
    }
  }

  uint32_t availableCaptureFramesLocked() const noexcept DXCA_REQUIRES(cs_) {
    const DxcaSharedCaptureRingHeader* hdr = winedxca_get_capture_ring_hdr();
    const uint32_t blockAlign = fmt_.Format.nBlockAlign;
    if (!hdr || hdr->capacityBytes == 0u || blockAlign == 0u) {
      return 0u;
    }
    const uint64_t w = __atomic_load_n(&hdr->writeByteOffset, __ATOMIC_ACQUIRE);
    const uint64_t r = __atomic_load_n(&hdr->readByteOffset, __ATOMIC_RELAXED);
    if (w <= r) {
      return 0u;
    }
    const uint64_t capped = std::min<uint64_t>(w - r, hdr->capacityBytes);
    const uint32_t frames = static_cast<uint32_t>(capped / blockAlign);
    return std::min<uint32_t>(frames, bufferFrames_);
  }

  void pushGainPanLocked() DXCA_REQUIRES(cs_) {
    if (!initialized_ || isCapturePathLocked() || voiceId_ == 0u) {
      return;
    }
    float epL = 1.0f;
    float epR = 1.0f;
    float ses = 1.0f;
    bool extMuted = false;
    gState.getEndpointAndSessionScalars(epL, epR, ses, extMuted);
    const uint32_t chCount = fmt_.Format.nChannels;
    float combinedCh[2] = {epL, epR};
    if (chCount == 1u && !channelVolumes_.empty()) {
      const float s0 =
          std::isfinite(channelVolumes_[0]) ? std::clamp(channelVolumes_[0], 0.0f, 1.0f) : 1.0f;
      combinedCh[0] = s0 * epL;
      combinedCh[1] = s0 * epR;
    } else if (chCount >= 2u && channelVolumes_.size() >= 2u) {
      const float s0 =
          std::isfinite(channelVolumes_[0]) ? std::clamp(channelVolumes_[0], 0.0f, 1.0f) : 1.0f;
      const float s1 =
          std::isfinite(channelVolumes_[1]) ? std::clamp(channelVolumes_[1], 0.0f, 1.0f) : 1.0f;
      combinedCh[0] = s0 * epL;
      combinedCh[1] = s1 * epR;
    }
    float gain = 1.0f;
    float pan = 0.0f;
    dxca::wasapi::computeStereoGainPan(combinedCh, 2u, ses, extMuted, gain, pan);
    DxcaCmdVoiceParamsPayload vp{};
    vp.gain = gain;
    vp.pan = pan;
    vp.paramMask = DXCA_VPARAM_GAIN | DXCA_VPARAM_PAN;
    winedxca_submit_packet(DXCA_CMD_VOICE_SET_PARAMS, voiceId_, &vp, sizeof(vp), 0, nullptr);
  }

  void refreshExternalGain() {
    cs_.enter();
    pushGainPanLocked();
    cs_.leave();
  }

  void cleanupResources() DXCA_NO_THREAD_SAFETY_ANALYSIS {
    stopEventPump();
    if (stopPumpEvent_) {
      CloseHandle(stopPumpEvent_);
      stopPumpEvent_ = nullptr;
    }
    if (eventHandle_ && eventHandleOwned_) {
      CloseHandle(eventHandle_);
      eventHandle_ = nullptr;
      eventHandleOwned_ = false;
    }
    if (initialized_ && sessionOpen_) {
      if (!isCapturePathLocked()) {
        if (voiceId_ != 0u) {
          winedxca_submit_packet(DXCA_CMD_VOICE_DELETE, voiceId_, nullptr, 0u, 1, nullptr);
          gState.freeVoice(voiceId_);
          voiceId_ = 0u;
        }
        if (bufferId_ != 0u) {
          DxcaCmdBufferDeletePayload del{bufferId_, 0u};
          winedxca_submit_packet(DXCA_CMD_BUFFER_DELETE, 0u, &del, sizeof(del), 1, nullptr);
          gState.freeBuffer(bufferId_);
          bufferId_ = 0u;
        }
        winedxca_flush_sync();
      } else if (started_) {
        DxcaCmdCaptureControlPayload capStop{DXCA_CAPTURE_ACT_STOP, 0u, 0u, 0u};
        winedxca_submit_packet(DXCA_CMD_CAPTURE_CONTROL, 0u, &capStop, sizeof(capStop), 1, nullptr);
        winedxca_flush_sync();
      }
    }
    initialized_ = false;
    started_ = false;
  }

  bool isCapturePathLocked() const noexcept DXCA_REQUIRES(cs_) {
    return flow_ == eCapture || loopback_;
  }

public:
  bool isCapturePath() {
    cs_.enter();
    const bool r = isCapturePathLocked();
    cs_.leave();
    return r;
  }

  HRESULT setClockAdjustedSampleRate(float newRate) {
    cs_.enter();
    if (!initialized_) {
      cs_.leave();
      return AUDCLNT_E_NOT_INITIALIZED;
    }
    const float ratio =
        dxca::wasapi::computeSampleRatePitchRatio(newRate, fmt_.Format.nSamplesPerSec);
    if (ratio <= 0.0f) {
      cs_.leave();
      return E_INVALIDARG;
    }
    if (!isCapturePathLocked() && voiceId_ != 0u) {
      DxcaCmdVoiceParamsPayload vp{};
      vp.pitch = ratio;
      vp.paramMask = DXCA_VPARAM_PITCH;
      winedxca_submit_packet(DXCA_CMD_VOICE_SET_PARAMS, voiceId_, &vp, sizeof(vp), 0, nullptr);
    }
    cs_.leave();
    return S_OK;
  }

private:
  friend HRESULT STDMETHODCALLTYPE DxcaGetServiceImpl(DxcaAudioClient*, REFIID, void**);
  friend void refreshAllRenderClients();
  friend struct WasapiGlobalState;

  dxca::protocol::TryAddRefCounter refCount_{1};
  dxca::protocol::CriticalSection cs_{};
  EDataFlow flow_ = eRender;
  bool loopback_ = false;
  bool sessionOpen_ = false;
  bool initialized_ DXCA_GUARDED_BY(cs_) = false;
  bool started_ DXCA_GUARDED_BY(cs_) = false;
  bool eventCallback_ = false;
  DWORD streamFlags_ = 0u;
  WAVEFORMATEXTENSIBLE fmt_{};
  uint32_t dxcaFmt_ = 0u;
  uint32_t periodFrames_ = 480u;
  uint32_t bufferFrames_ = 0u;
  uint32_t ringFrames_ = 0u;
  uint32_t bufferBytes_ = 0u;
  bool ringSilencedOnUnderrun_ DXCA_GUARDED_BY(cs_) = false;
  uint32_t voiceId_ = 0u;
  uint32_t bufferId_ = 0u;
  GUID sessionGuid_{};

  std::vector<uint8_t> renderRing_{};
  std::vector<uint8_t> renderStaging_{};
  std::vector<uint8_t> captureStaging_{};
  dxca::wasapi::WasapiRingTracker tracker_ DXCA_GUARDED_BY(cs_){};

  bool renderLocked_ DXCA_GUARDED_BY(cs_) = false;
  bool isExclusive_ = false;
  bool renderDirectRing_ = false;
  uint32_t renderLockStartFrame_ = 0u;
  uint32_t renderLockFrames_ = 0u;

  uint32_t captureLockedFrames_ DXCA_GUARDED_BY(cs_) = 0u;
  uint64_t capturePendingReadCursor_ = 0u;
  uint32_t capturePendingReadBytes_ = 0u;
  uint64_t captureDeviceFrames_ = 0u;

  std::array<float, 8u> channelVolumes_{};

  HANDLE eventHandle_ DXCA_GUARDED_BY(cs_) = nullptr;
  bool eventHandleOwned_ DXCA_GUARDED_BY(cs_) = false;
  HANDLE stopPumpEvent_ DXCA_GUARDED_BY(cs_) = nullptr;
  HANDLE pumpThread_ DXCA_GUARDED_BY(cs_) = nullptr;
  std::atomic<bool> pumpStop_{false};

  DxcaAudioSessionControl* sessionControl_ = nullptr;
};

template <typename Iface>
class DxcaClientServiceBase : public Iface {
public:
  explicit DxcaClientServiceBase(DxcaAudioClient* parent) : parent_(parent) {
    parent_->AddRef();
    gState.activeComObjects.fetch_add(1, std::memory_order_relaxed);
  }

  virtual ~DxcaClientServiceBase() {
    parent_->Release();
    gState.activeComObjects.fetch_sub(1, std::memory_order_relaxed);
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

protected:
  dxca::protocol::TryAddRefCounter refCount_{1};
  DxcaAudioClient* parent_ = nullptr;
};

class DxcaAudioRenderClient final : public DxcaClientServiceBase<IAudioRenderClient> {
public:
  using DxcaClientServiceBase::DxcaClientServiceBase;

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IAudioRenderClient)) {
      *ppv = static_cast<IAudioRenderClient*>(this);
      AddRef();
      return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
  }

  HRESULT STDMETHODCALLTYPE GetBuffer(UINT32 NumFramesRequested, BYTE** ppData) override {
    return parent_->renderGetBuffer(NumFramesRequested, ppData);
  }

  HRESULT STDMETHODCALLTYPE ReleaseBuffer(UINT32 NumFramesWritten, DWORD dwFlags) override {
    return parent_->renderReleaseBuffer(NumFramesWritten, dwFlags);
  }
};

class DxcaAudioCaptureClient final : public DxcaClientServiceBase<IAudioCaptureClient> {
public:
  using DxcaClientServiceBase::DxcaClientServiceBase;

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IAudioCaptureClient)) {
      *ppv = static_cast<IAudioCaptureClient*>(this);
      AddRef();
      return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
  }

  HRESULT STDMETHODCALLTYPE GetBuffer(BYTE** ppData, UINT32* pNumFramesToRead, DWORD* pdwFlags,
                                      UINT64* pu64DevicePosition,
                                      UINT64* pu64QPCPosition) override {
    return parent_->captureGetBuffer(ppData, pNumFramesToRead, pdwFlags, pu64DevicePosition,
                                     pu64QPCPosition);
  }

  HRESULT STDMETHODCALLTYPE ReleaseBuffer(UINT32 NumFramesRead) override {
    return parent_->captureReleaseBuffer(NumFramesRead);
  }

  HRESULT STDMETHODCALLTYPE GetNextPacketSize(UINT32* pNumFramesInNextPacket) override {
    return parent_->captureGetNextPacketSize(pNumFramesInNextPacket);
  }
};

class DxcaAudioClock final : public DxcaClientServiceBase<IAudioClock>, public IAudioClock2 {
public:
  using DxcaClientServiceBase::DxcaClientServiceBase;

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IAudioClock)) {
      *ppv = static_cast<IAudioClock*>(this);
      AddRef();
      return S_OK;
    }
    if (IsEqualGUID(riid, IID_IAudioClock2)) {
      *ppv = static_cast<IAudioClock2*>(this);
      AddRef();
      return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
  }

  ULONG STDMETHODCALLTYPE AddRef() override { return DxcaClientServiceBase::AddRef(); }
  ULONG STDMETHODCALLTYPE Release() override { return DxcaClientServiceBase::Release(); }

  HRESULT STDMETHODCALLTYPE GetFrequency(UINT64* pu64Frequency) override {
    return parent_->clockGetFrequency(pu64Frequency);
  }

  HRESULT STDMETHODCALLTYPE GetPosition(UINT64* pu64Position, UINT64* pu64QPCPosition) override {
    return parent_->clockGetPosition(pu64Position, pu64QPCPosition);
  }

  HRESULT STDMETHODCALLTYPE GetCharacteristics(DWORD* pdwCharacteristics) override {
    if (!pdwCharacteristics) return E_POINTER;
    *pdwCharacteristics = AUDIOCLOCK_CHARACTERISTIC_FIXED_FREQ;
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE GetDevicePosition(UINT64* DevicePosition,
                                              UINT64* QPCPosition) override {
    return parent_->clockGetDevicePosition(DevicePosition, QPCPosition);
  }
};

class DxcaSimpleAudioVolume final : public DxcaClientServiceBase<ISimpleAudioVolume> {
public:
  using DxcaClientServiceBase::DxcaClientServiceBase;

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

  HRESULT STDMETHODCALLTYPE SetMasterVolume(float fLevel, LPCGUID) override {
    return parent_->setMasterVolume(fLevel);
  }

  HRESULT STDMETHODCALLTYPE GetMasterVolume(float* pfLevel) override {
    return parent_->getMasterVolume(pfLevel);
  }

  HRESULT STDMETHODCALLTYPE SetMute(const WINBOOL bMute, LPCGUID) override {
    return parent_->setMute(bMute);
  }

  HRESULT STDMETHODCALLTYPE GetMute(WINBOOL* pbMute) override { return parent_->getMute(pbMute); }
};

class DxcaAudioStreamVolume final : public DxcaClientServiceBase<IAudioStreamVolume>,
                                    public IChannelAudioVolume {
public:
  using DxcaClientServiceBase::DxcaClientServiceBase;

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IAudioStreamVolume)) {
      *ppv = static_cast<IAudioStreamVolume*>(this);
      AddRef();
      return S_OK;
    }
    if (IsEqualGUID(riid, IID_IChannelAudioVolume)) {
      *ppv = static_cast<IChannelAudioVolume*>(this);
      AddRef();
      return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
  }

  ULONG STDMETHODCALLTYPE AddRef() override { return DxcaClientServiceBase::AddRef(); }
  ULONG STDMETHODCALLTYPE Release() override { return DxcaClientServiceBase::Release(); }

  HRESULT STDMETHODCALLTYPE GetChannelCount(UINT32* pdwCount) override {
    return parent_->getStreamChannelCount(pdwCount);
  }

  HRESULT STDMETHODCALLTYPE SetChannelVolume(UINT32 dwIndex, const float fLevel) override {
    return parent_->setStreamChannelVolume(dwIndex, fLevel);
  }

  HRESULT STDMETHODCALLTYPE SetChannelVolume(UINT32 dwIndex, const float fLevel, LPCGUID) override {
    return parent_->setStreamChannelVolume(dwIndex, fLevel);
  }

  HRESULT STDMETHODCALLTYPE GetChannelVolume(UINT32 dwIndex, float* pfLevel) override {
    return parent_->getStreamChannelVolume(dwIndex, pfLevel);
  }

  HRESULT STDMETHODCALLTYPE SetAllVolumes(UINT32 dwCount, const float* pfVolumes) override {
    return parent_->setStreamAllVolumes(dwCount, pfVolumes);
  }

  HRESULT STDMETHODCALLTYPE SetAllVolumes(UINT32 dwCount, const float* pfVolumes,
                                          LPCGUID) override {
    return parent_->setStreamAllVolumes(dwCount, pfVolumes);
  }

  HRESULT STDMETHODCALLTYPE GetAllVolumes(UINT32 dwCount, float* pfVolumes) override {
    return parent_->getStreamAllVolumes(dwCount, pfVolumes);
  }
};

HRESULT STDMETHODCALLTYPE DxcaGetServiceImpl(DxcaAudioClient* client, REFIID riid, void** ppv) {
  if (!ppv) {
    return E_POINTER;
  }
  *ppv = nullptr;
  client->cs_.enter();
  const bool ready = client->initialized_;
  const bool isCap = client->isCapturePathLocked();
  DxcaAudioSessionControl* sc = client->sessionControl_;
  client->cs_.leave();
  const uint32_t svcKind =
      IsEqualGUID(riid, IID_IAudioRenderClient)
          ? 1u
          : (IsEqualGUID(riid, IID_IAudioCaptureClient)
                 ? 2u
                 : ((IsEqualGUID(riid, IID_IAudioClock) || IsEqualGUID(riid, IID_IAudioClock2) ||
                     IsEqualGUID(riid, IID_ISimpleAudioVolume) ||
                     IsEqualGUID(riid, IID_IAudioStreamVolume) ||
                     IsEqualGUID(riid, IID_IChannelAudioVolume) ||
                     IsEqualGUID(riid, IID_IAudioSessionControl) ||
                     IsEqualGUID(riid, IID_IAudioSessionControl2) ||
                     IsEqualGUID(riid, IID_IAudioClockAdjustment))
                        ? 3u
                        : 0u));
  const uint32_t sv =
      dxca::generated::wasapi_guards::validateWasapiGetService(ready, isCap, svcKind);
  if (sv != 0u) {
    return (sv == 1u) ? AUDCLNT_E_NOT_INITIALIZED
                      : ((sv == 2u) ? AUDCLNT_E_WRONG_ENDPOINT_TYPE : E_NOINTERFACE);
  }

  if (IsEqualGUID(riid, IID_IAudioRenderClient)) {
    auto* obj = new (std::nothrow) DxcaAudioRenderClient(client);
    *ppv = static_cast<IAudioRenderClient*>(obj);
    return obj ? S_OK : E_OUTOFMEMORY;
  }
  if (IsEqualGUID(riid, IID_IAudioCaptureClient)) {
    auto* obj = new (std::nothrow) DxcaAudioCaptureClient(client);
    *ppv = static_cast<IAudioCaptureClient*>(obj);
    return obj ? S_OK : E_OUTOFMEMORY;
  }
  if (IsEqualGUID(riid, IID_IAudioClock) || IsEqualGUID(riid, IID_IAudioClock2)) {
    auto* obj = new (std::nothrow) DxcaAudioClock(client);
    if (!obj) {
      return E_OUTOFMEMORY;
    }
    const HRESULT hr = obj->QueryInterface(riid, ppv);
    obj->Release();
    return hr;
  }
  if (IsEqualGUID(riid, IID_ISimpleAudioVolume)) {
    auto* obj = new (std::nothrow) DxcaSimpleAudioVolume(client);
    *ppv = static_cast<ISimpleAudioVolume*>(obj);
    return obj ? S_OK : E_OUTOFMEMORY;
  }
  if (IsEqualGUID(riid, IID_IAudioStreamVolume) || IsEqualGUID(riid, IID_IChannelAudioVolume)) {
    auto* obj = new (std::nothrow) DxcaAudioStreamVolume(client);
    if (!obj) {
      return E_OUTOFMEMORY;
    }
    const HRESULT hr = obj->QueryInterface(riid, ppv);
    obj->Release();
    return hr;
  }
  if (IsEqualGUID(riid, IID_IAudioSessionControl) || IsEqualGUID(riid, IID_IAudioSessionControl2)) {
    if (!sc) {
      return E_NOINTERFACE;
    }
    return sc->QueryInterface(riid, ppv);
  }
  if (IsEqualGUID(riid, IID_IAudioClockAdjustment)) {
    class DxcaAudioClockAdjustment final : public DxcaClientServiceBase<IAudioClockAdjustment> {
    public:
      explicit DxcaAudioClockAdjustment(DxcaAudioClient* parent) : DxcaClientServiceBase(parent) {}
      HRESULT STDMETHODCALLTYPE QueryInterface(REFIID qriid, void** qppv) override {
        if (!qppv) return E_POINTER;
        if (IsEqualGUID(qriid, IID_IUnknown) || IsEqualGUID(qriid, IID_IAudioClockAdjustment)) {
          *qppv = static_cast<IAudioClockAdjustment*>(this);
          AddRef();
          return S_OK;
        }
        *qppv = nullptr;
        return E_NOINTERFACE;
      }
      HRESULT STDMETHODCALLTYPE SetSampleRate(float flSampleRate) override {
        return parent_->setClockAdjustedSampleRate(flSampleRate);
      }
    };
    auto* obj = new (std::nothrow) DxcaAudioClockAdjustment(client);
    *ppv = static_cast<IAudioClockAdjustment*>(obj);
    return obj ? S_OK : E_OUTOFMEMORY;
  }
  return E_NOINTERFACE;
}

HRESULT STDMETHODCALLTYPE DxcaAudioClient::GetService(REFIID riid, void** ppv) {
  return DxcaGetServiceImpl(this, riid, ppv);
}

void refreshAllRenderClients() {
  if (!gState.csInitialized) return;
  std::vector<DxcaAudioClient*> snapshot;
  EnterCriticalSection(&gState.cs);
  snapshot.reserve(gState.activeClients.size());
  for (auto* c : gState.activeClients) {
    if (c && c->tryAddRef()) {
      snapshot.push_back(c);
    }
  }
  LeaveCriticalSection(&gState.cs);
  for (auto* c : snapshot) {
    c->refreshExternalGain();
    c->Release();
  }
}

HRESULT createAudioClientInstance(EDataFlow flow, REFIID iid, void** ppv) {
  auto* client = new (std::nothrow) DxcaAudioClient(flow);
  if (!client) {
    return E_OUTOFMEMORY;
  }
  const HRESULT hr = client->QueryInterface(iid, ppv);
  client->Release();
  return hr;
}

}  // namespace dxca::wasapi::detail
