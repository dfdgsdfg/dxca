// Layer 1: WASAPI Spatial Audio client, object render streams, and metadata interfaces.
#include "wasapi_spatial.hpp"

namespace dxca::wasapi::detail {

class DxcaAudioFormatEnumerator final : public IAudioFormatEnumerator {
public:
  DxcaAudioFormatEnumerator() { gState.activeComObjects.fetch_add(1, std::memory_order_relaxed); }
  ~DxcaAudioFormatEnumerator() { gState.activeComObjects.fetch_sub(1, std::memory_order_relaxed); }
  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IAudioFormatEnumerator)) {
      *ppv = static_cast<IAudioFormatEnumerator*>(this);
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
  HRESULT STDMETHODCALLTYPE GetCount(UINT32* count) override {
    if (!count) return E_POINTER;
    *count = 1u;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetFormat(UINT32 index, WAVEFORMATEX** format) override {
    if (!format) return E_POINTER;
    if (index != 0u) return E_INVALIDARG;
    auto* wfx = static_cast<WAVEFORMATEX*>(CoTaskMemAlloc(sizeof(WAVEFORMATEX)));
    if (!wfx) return E_OUTOFMEMORY;
    std::memset(wfx, 0, sizeof(*wfx));
    wfx->wFormatTag = WAVE_FORMAT_IEEE_FLOAT;
    wfx->nChannels = 1u;
    wfx->nSamplesPerSec = 48000u;
    wfx->wBitsPerSample = 32u;
    wfx->nBlockAlign = 4u;
    wfx->nAvgBytesPerSec = 48000u * 4u;
    *format = wfx;
    return S_OK;
  }

private:
  LONG refCount_ = 1;
};

class DxcaSpatialAudioObject final : public ISpatialAudioObject {
public:
  DxcaSpatialAudioObject(AudioObjectType type, uint32_t sampleRate, uint32_t periodFrames)
      : type_(type), sampleRate_(sampleRate), periodFrames_(periodFrames) {
    gState.activeComObjects.fetch_add(1, std::memory_order_relaxed);
    dxca::wasapi::spatialObjectTypeToPosition(static_cast<uint32_t>(type), posX_, posY_, posZ_);
    pcmStaging_.assign(static_cast<size_t>(periodFrames_) * 4u, 0u);
    voiceId_ = gState.allocVoice();
    bufferIds_[0] = gState.allocBuffer();
    bufferIds_[1] = gState.allocBuffer();
    if (voiceId_ != 0u && bufferIds_[0] != 0u && bufferIds_[1] != 0u) {
      winedxca_submit_packet(DXCA_CMD_VOICE_CREATE, voiceId_, nullptr, 0u, 1, nullptr);
      pushParamsLocked();
    }
  }
  ~DxcaSpatialAudioObject() {
    if (voiceId_ != 0u) {
      winedxca_submit_packet(DXCA_CMD_VOICE_DELETE, voiceId_, nullptr, 0u, 1, nullptr);
      gState.freeVoice(voiceId_);
    }
    for (uint32_t& bid : bufferIds_) {
      if (bid != 0u) {
        DxcaCmdBufferDeletePayload del{bid, 0u};
        winedxca_submit_packet(DXCA_CMD_BUFFER_DELETE, 0u, &del, sizeof(del), 1, nullptr);
        gState.freeBuffer(bid);
        bid = 0u;
      }
    }
    gState.activeComObjects.fetch_sub(1, std::memory_order_relaxed);
  }

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_ISpatialAudioObjectBase) ||
        IsEqualGUID(riid, IID_ISpatialAudioObject)) {
      *ppv = static_cast<ISpatialAudioObject*>(this);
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

  HRESULT STDMETHODCALLTYPE GetBuffer(BYTE** buffer, UINT32* bytes) override {
    if (!buffer || !bytes) return E_POINTER;
    if (!active_) return SPTLAUDCLNT_E_RESOURCES_INVALIDATED;
    *buffer = pcmStaging_.data();
    *bytes = static_cast<UINT32>(pcmStaging_.size());
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE SetEndOfStream(UINT32 frameCount) override {
    endOfStreamPending_ = true;
    endOfStreamFrames_ = std::min<uint32_t>(frameCount, periodFrames_);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE IsActive(WINBOOL* active) override {
    if (!active) return E_POINTER;
    *active = active_;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetAudioObjectType(AudioObjectType* type) override {
    if (!type) return E_POINTER;
    *type = type_;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE SetPosition(float x, float y, float z) override {
    if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z)) return E_INVALIDARG;
    posX_ = x;
    posY_ = y;
    posZ_ = z;
    pushParamsLocked();
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE SetVolume(float vol) override {
    if (!std::isfinite(vol)) return E_INVALIDARG;
    gain_ = std::clamp(vol, 0.0f, 1.0f);
    pushParamsLocked();
    return S_OK;
  }
  bool hasValidResources() const noexcept {
    return voiceId_ != 0u && bufferIds_[0] != 0u && bufferIds_[1] != 0u;
  }
  bool isActive() const noexcept { return active_ != FALSE; }
  bool isDynamic() const noexcept { return type_ == AudioObjectType_Dynamic; }

  void pauseVoice() {
    if (voiceId_ != 0u && started_) {
      started_ = false;
      winedxca_submit_packet(DXCA_CMD_VOICE_PAUSE, voiceId_, nullptr, 0u, 0, nullptr);
    }
  }

  void resumeVoice() {
    if (voiceId_ != 0u && active_ && !started_) {
      started_ = true;
      winedxca_submit_packet(DXCA_CMD_VOICE_PLAY, voiceId_, nullptr, 0u, 0, nullptr);
    }
  }

  void submitFrameIfActive(bool running) {
    if (!active_ || voiceId_ == 0u || bufferIds_[0] == 0u || bufferIds_[1] == 0u) return;
    const uint32_t framesToSubmit = endOfStreamPending_ ? endOfStreamFrames_ : periodFrames_;
    const uint32_t sz = framesToSubmit * 4u;
    const uint32_t bid = bufferIds_[nextBufIdx_ & 1u];
    nextBufIdx_ ^= 1u;
    uint32_t poolOff = 0u;
    if (sz > 0u && sz <= pcmStaging_.size() && stagePoolSlice(pcmStaging_.data(), sz, &poolOff)) {
      DxcaCmdBufferDataPayload bd{bid, DXCA_FMT_MONO_F32, sampleRate_, poolOff, sz, 0u};
      winedxca_submit_packet(DXCA_CMD_BUFFER_DATA, 0u, &bd, sizeof(bd), 0, nullptr);
      DxcaCmdVoiceBufferPayload vb{bid, 0u, 0u, 0u, 0u, 0u};
      winedxca_submit_packet(DXCA_CMD_VOICE_QUEUE_BUFFER, voiceId_, &vb, sizeof(vb), 0, nullptr);
      if (running) {
        bool needPlay = !started_;
        if (!needPlay) {
          if (const DxcaSharedCursorSlot* slot = winedxca_get_cursor_slot(voiceId_)) {
            DxcaSharedCursorSlot snap{};
            (void)dxcaReadCursorSlotConsistent(slot, &snap);
            if (snap.voiceState == DXCA_VOICE_STOPPED) {
              needPlay = true;
            }
          }
        }
        if (needPlay) {
          started_ = true;
          winedxca_submit_packet(DXCA_CMD_VOICE_PLAY, voiceId_, nullptr, 0u, 0, nullptr);
        }
      }
    }
    if (endOfStreamPending_) {
      active_ = FALSE;
      endOfStreamPending_ = false;
    }
  }

private:
  void pushParamsLocked() const {
    if (voiceId_ == 0u) return;
    DxcaCmdVoiceParamsPayload vp{};
    vp.gain = gain_;
    vp.pitch = 1.0f;
    vp.pos[0] = posX_;
    vp.pos[1] = posY_;
    vp.pos[2] = posZ_;
    vp.sourceRelative = 0u;
    vp.paramMask =
        DXCA_VPARAM_GAIN | DXCA_VPARAM_PITCH | DXCA_VPARAM_POSITION | DXCA_VPARAM_SOURCE_REL;
    winedxca_submit_packet(DXCA_CMD_VOICE_SET_PARAMS, voiceId_, &vp, sizeof(vp), 0, nullptr);
  }

  LONG refCount_ = 1;
  AudioObjectType type_ = AudioObjectType_Dynamic;
  uint32_t sampleRate_ = 48000u;
  uint32_t periodFrames_ = 480u;
  uint32_t voiceId_ = 0u;
  std::array<uint32_t, 2u> bufferIds_{0u, 0u};
  uint32_t nextBufIdx_ = 0u;
  WINBOOL active_ = TRUE;
  bool endOfStreamPending_ = false;
  uint32_t endOfStreamFrames_ = 0u;
  bool started_ = false;
  float gain_ = 1.0f;
  float posX_ = 0.0f;
  float posY_ = 0.0f;
  float posZ_ = -1.0f;
  std::vector<uint8_t> pcmStaging_{};
};

class DxcaSpatialAudioObjectRenderStream final : public ISpatialAudioObjectRenderStream {
public:
  class SpatialClockTearoff final : public IAudioClock, public IAudioClock2 {
  public:
    explicit SpatialClockTearoff(DxcaSpatialAudioObjectRenderStream* owner) : owner_(owner) {
      owner_->AddRef();
      gState.activeComObjects.fetch_add(1, std::memory_order_relaxed);
    }
    ~SpatialClockTearoff() {
      owner_->Release();
      gState.activeComObjects.fetch_sub(1, std::memory_order_relaxed);
    }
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
    ULONG STDMETHODCALLTYPE AddRef() override {
      return static_cast<ULONG>(InterlockedIncrement(&refCount_));
    }
    ULONG STDMETHODCALLTYPE Release() override {
      const LONG next = InterlockedDecrement(&refCount_);
      if (next == 0) delete this;
      return static_cast<ULONG>(next);
    }
    HRESULT STDMETHODCALLTYPE GetFrequency(UINT64* freq) override {
      if (!freq) return E_POINTER;
      *freq = owner_->sampleRate_;
      return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetPosition(UINT64* pos, UINT64* qpc) override {
      if (!pos) return E_POINTER;
      *pos = owner_->renderedFrames_.load(std::memory_order_acquire);
      if (qpc) *qpc = queryQpcInHns();
      return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetCharacteristics(DWORD* ch) override {
      if (!ch) return E_POINTER;
      *ch = AUDIOCLOCK_CHARACTERISTIC_FIXED_FREQ;
      return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetDevicePosition(UINT64* pos, UINT64* qpc) override {
      return GetPosition(pos, qpc);
    }

  private:
    LONG refCount_ = 1;
    DxcaSpatialAudioObjectRenderStream* owner_;
  };

  DxcaSpatialAudioObjectRenderStream(uint32_t sampleRate, uint32_t periodFrames,
                                     uint32_t maxDynamic, HANDLE eventHandle)
      : sampleRate_(sampleRate), periodFrames_(periodFrames), maxDynamic_(maxDynamic) {
    InitializeCriticalSection(&cs_);
    if (eventHandle) {
      HANDLE dup = nullptr;
      if (DuplicateHandle(GetCurrentProcess(), eventHandle, GetCurrentProcess(), &dup, 0u, FALSE,
                          DUPLICATE_SAME_ACCESS)) {
        eventHandle_ = dup;
        eventHandleOwned_ = true;
      } else {
        eventHandle_ = eventHandle;
      }
    }
    sessionOpen_ = gState.acquireSession();
    gState.activeComObjects.fetch_add(1, std::memory_order_relaxed);
  }
  ~DxcaSpatialAudioObjectRenderStream() {
    Stop();
    EnterCriticalSection(&cs_);
    for (auto* o : objects_) {
      if (o) o->Release();
    }
    objects_.clear();
    LeaveCriticalSection(&cs_);
    if (eventHandle_ && eventHandleOwned_) {
      CloseHandle(eventHandle_);
      eventHandle_ = nullptr;
      eventHandleOwned_ = false;
    }
    DeleteCriticalSection(&cs_);
    if (sessionOpen_) gState.releaseSession();
    gState.activeComObjects.fetch_sub(1, std::memory_order_relaxed);
  }

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) ||
        IsEqualGUID(riid, IID_ISpatialAudioObjectRenderStreamBase) ||
        IsEqualGUID(riid, IID_ISpatialAudioObjectRenderStream)) {
      *ppv = static_cast<ISpatialAudioObjectRenderStream*>(this);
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

  uint32_t activeDynamicCountLocked() const noexcept {
    uint32_t used = 0u;
    for (const auto* o : objects_) {
      if (o && o->isDynamic() && o->isActive()) {
        ++used;
      }
    }
    return used;
  }

  HRESULT STDMETHODCALLTYPE GetAvailableDynamicObjectCount(UINT32* value) override {
    if (!value) return E_POINTER;
    EnterCriticalSection(&cs_);
    const uint32_t used = activeDynamicCountLocked();
    LeaveCriticalSection(&cs_);
    *value = (maxDynamic_ > used) ? (maxDynamic_ - used) : 0u;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetService(REFIID riid, void** service) override {
    if (!service) return E_POINTER;
    *service = nullptr;
    if (IsEqualGUID(riid, IID_IAudioClock) || IsEqualGUID(riid, IID_IAudioClock2)) {
      auto* clk = new (std::nothrow) SpatialClockTearoff(this);
      if (!clk) return E_OUTOFMEMORY;
      const HRESULT hr = clk->QueryInterface(riid, service);
      clk->Release();
      return hr;
    }
    return E_NOINTERFACE;
  }
  static DWORD WINAPI spatialPumpProc(LPVOID param) {
    auto* self = static_cast<DxcaSpatialAudioObjectRenderStream*>(param);
    const DWORD fallbackPeriodMs = dxca::generated::wasapi_guards::computeWasapiSpatialPeriodMs(
        self->sampleRate_, self->periodFrames_);
    LARGE_INTEGER freq{}, nextDeadline{};
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&nextDeadline);
    const double periodTicks =
        (static_cast<double>(self->periodFrames_) * static_cast<double>(freq.QuadPart)) /
        static_cast<double>(std::max<uint32_t>(self->sampleRate_, 8000u));
    uint64_t tickIndex = 1u;
    const int64_t baseQpc = nextDeadline.QuadPart;
    const double maxWaitMs = static_cast<double>(std::max<DWORD>(50u, fallbackPeriodMs * 2u));
    for (;;) {
      const int64_t targetQpc =
          baseQpc +
          static_cast<int64_t>(std::llround(static_cast<double>(tickIndex) * periodTicks));
      LARGE_INTEGER now{};
      QueryPerformanceCounter(&now);
      DWORD waitMs = fallbackPeriodMs;
      if (freq.QuadPart > 0) {
        if (targetQpc > now.QuadPart) {
          const double remMs = (static_cast<double>(targetQpc - now.QuadPart) * 1000.0) /
                               static_cast<double>(freq.QuadPart);
          waitMs = static_cast<DWORD>(std::clamp(std::ceil(remMs), 1.0, maxWaitMs));
        } else {
          waitMs = 0u;
        }
      }
      if (WaitForSingleObject(self->pumpStopEvent_, waitMs) != WAIT_TIMEOUT) {
        break;
      }
      ++tickIndex;
      if (self->eventHandle_) {
        SetEvent(self->eventHandle_);
      }
    }
    return 0u;
  }
  HRESULT STDMETHODCALLTYPE Start() override {
    EnterCriticalSection(&cs_);
    running_ = true;
    for (auto* o : objects_) {
      if (o) o->resumeVoice();
    }
    if (eventHandle_) {
      SetEvent(eventHandle_);
      if (!pumpThread_) {
        pumpStopEvent_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        if (pumpStopEvent_) {
          pumpThread_ = CreateThread(nullptr, 0u, spatialPumpProc, this, 0u, nullptr);
        }
      }
    }
    LeaveCriticalSection(&cs_);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE Stop() override {
    HANDLE th = nullptr;
    HANDLE ev = nullptr;
    EnterCriticalSection(&cs_);
    running_ = false;
    for (auto* o : objects_) {
      if (o) o->pauseVoice();
    }
    th = pumpThread_;
    ev = pumpStopEvent_;
    pumpThread_ = nullptr;
    pumpStopEvent_ = nullptr;
    LeaveCriticalSection(&cs_);
    dxca::protocol::joinWorkerThread(th, ev);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE Reset() override {
    EnterCriticalSection(&cs_);
    for (auto* o : objects_) {
      if (o) o->Release();
    }
    objects_.clear();
    renderedFrames_.store(0u, std::memory_order_release);
    LeaveCriticalSection(&cs_);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE BeginUpdatingAudioObjects(UINT32* availableDynamicObjectCount,
                                                      UINT32* frameCountPerBuffer) override {
    if (!availableDynamicObjectCount || !frameCountPerBuffer) return E_POINTER;
    EnterCriticalSection(&cs_);
    const uint32_t used = activeDynamicCountLocked();
    *availableDynamicObjectCount = (maxDynamic_ > used) ? (maxDynamic_ - used) : 0u;
    *frameCountPerBuffer = periodFrames_;
    updating_ = true;
    LeaveCriticalSection(&cs_);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE EndUpdatingAudioObjects() override {
    EnterCriticalSection(&cs_);
    if (!updating_) {
      LeaveCriticalSection(&cs_);
      return SPTLAUDCLNT_E_OUT_OF_ORDER;
    }
    updating_ = false;
    for (auto it = objects_.begin(); it != objects_.end();) {
      DxcaSpatialAudioObject* o = *it;
      if (!o || !o->isActive()) {
        if (o) {
          o->pauseVoice();
          o->Release();
        }
        it = objects_.erase(it);
      } else {
        o->submitFrameIfActive(running_);
        if (!o->isActive()) {
          o->Release();
          it = objects_.erase(it);
        } else {
          ++it;
        }
      }
    }
    if (running_) {
      renderedFrames_.fetch_add(periodFrames_, std::memory_order_acq_rel);
    }
    LeaveCriticalSection(&cs_);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE ActivateSpatialAudioObject(AudioObjectType type,
                                                       ISpatialAudioObject** object) override {
    if (!object) return E_POINTER;
    *object = nullptr;
    EnterCriticalSection(&cs_);
    if (!dxca::generated::wasapi_guards::canActivateWasapiSpatialObj(
            type == AudioObjectType_Dynamic, activeDynamicCountLocked(), maxDynamic_)) {
      LeaveCriticalSection(&cs_);
      return SPTLAUDCLNT_E_NO_MORE_OBJECTS;
    }
    auto* obj = new (std::nothrow) DxcaSpatialAudioObject(type, sampleRate_, periodFrames_);
    if (!obj) {
      LeaveCriticalSection(&cs_);
      return E_OUTOFMEMORY;
    }
    if (!obj->hasValidResources()) {
      obj->Release();
      LeaveCriticalSection(&cs_);
      return SPTLAUDCLNT_E_NO_MORE_OBJECTS;
    }
    obj->AddRef();
    objects_.push_back(obj);
    LeaveCriticalSection(&cs_);
    *object = obj;
    return S_OK;
  }

private:
  LONG refCount_ = 1;
  CRITICAL_SECTION cs_{};
  bool sessionOpen_ = false;
  bool running_ = false;
  bool updating_ = false;
  uint32_t sampleRate_ = 48000u;
  uint32_t periodFrames_ = 480u;
  uint32_t maxDynamic_ = 16u;
  HANDLE eventHandle_ = nullptr;
  bool eventHandleOwned_ = false;
  HANDLE pumpStopEvent_ = nullptr;
  HANDLE pumpThread_ = nullptr;
  std::atomic<uint64_t> renderedFrames_{0u};
  std::vector<DxcaSpatialAudioObject*> objects_{};
};

class DxcaSpatialAudioMetadataItems final : public ISpatialAudioMetadataItems {
public:
  struct Command {
    BYTE id = 0u;
    std::vector<uint8_t> data{};
  };
  struct Item {
    UINT16 frameOffset = 0u;
    std::vector<Command> commands{};
  };

  DxcaSpatialAudioMetadataItems(UINT16 maxItemCount, UINT16 frameCount, UINT32 maxValBytes)
      : maxItemCount_(maxItemCount), frameCount_(frameCount), maxValueBytes_(maxValBytes) {
    InitializeCriticalSection(&cs_);
    gState.activeComObjects.fetch_add(1, std::memory_order_relaxed);
  }
  ~DxcaSpatialAudioMetadataItems() {
    DeleteCriticalSection(&cs_);
    gState.activeComObjects.fetch_sub(1, std::memory_order_relaxed);
  }

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_ISpatialAudioMetadataItems)) {
      *ppv = static_cast<ISpatialAudioMetadataItems*>(this);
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
  HRESULT STDMETHODCALLTYPE GetFrameCount(UINT16* fc) override {
    if (!fc) return E_POINTER;
    *fc = frameCount_;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetItemCount(UINT16* ic) override {
    if (!ic) return E_POINTER;
    EnterCriticalSection(&cs_);
    *ic = static_cast<UINT16>(std::min<size_t>(items_.size(), 0xFFFFu));
    LeaveCriticalSection(&cs_);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetMaxItemCount(UINT16* mic) override {
    if (!mic) return E_POINTER;
    *mic = maxItemCount_;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetMaxValueBufferLength(UINT32* mvb) override {
    if (!mvb) return E_POINTER;
    *mvb = maxValueBytes_;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetInfo(SpatialAudioMetadataItemsInfo* info) override {
    if (!info) return E_POINTER;
    EnterCriticalSection(&cs_);
    info->FrameCount = frameCount_;
    info->ItemCount = static_cast<UINT16>(std::min<size_t>(items_.size(), 0xFFFFu));
    info->MaxItemCount = maxItemCount_;
    info->MaxValueBufferLength = maxValueBytes_;
    LeaveCriticalSection(&cs_);
    return S_OK;
  }

  CRITICAL_SECTION cs_{};
  std::vector<Item> items_{};
  UINT16 maxItemCount_ = 0u;
  UINT16 frameCount_ = 0u;
  UINT32 maxValueBytes_ = 64u;
  LONG refCount_ = 1;
};

class DxcaSpatialAudioMetadataWriter final : public ISpatialAudioMetadataWriter {
public:
  explicit DxcaSpatialAudioMetadataWriter(SpatialAudioMetadataWriterOverflowMode mode)
      : overflowMode_(mode) {
    gState.activeComObjects.fetch_add(1, std::memory_order_relaxed);
  }
  ~DxcaSpatialAudioMetadataWriter() {
    if (items_) items_->Release();
    gState.activeComObjects.fetch_sub(1, std::memory_order_relaxed);
  }

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_ISpatialAudioMetadataWriter)) {
      *ppv = static_cast<ISpatialAudioMetadataWriter*>(this);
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
  HRESULT STDMETHODCALLTYPE Open(ISpatialAudioMetadataItems* metadataItems) override {
    if (!metadataItems) return E_POINTER;
    if (items_) items_->Release();
    items_ = static_cast<DxcaSpatialAudioMetadataItems*>(metadataItems);
    items_->AddRef();
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE WriteNextItem(UINT16 frameOffset) override {
    if (!items_) return E_UNEXPECTED;
    EnterCriticalSection(&items_->cs_);
    const uint32_t plan = dxca::generated::wasapi_guards::planWasapiMetadataWrite(
        static_cast<uint32_t>(items_->items_.size()), items_->maxItemCount_,
        static_cast<uint32_t>(overflowMode_));
    if (plan == 2u) {
      LeaveCriticalSection(&items_->cs_);
      return HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER);
    }
    if (plan == 1u) {
      items_->items_.back().frameOffset = frameOffset;
      LeaveCriticalSection(&items_->cs_);
      return S_OK;
    }
    items_->items_.push_back({frameOffset, {}});
    LeaveCriticalSection(&items_->cs_);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE WriteNextItemCommand(BYTE commandID, const void* valueBuffer,
                                                 UINT32 valueBufferLength) override {
    if (!items_) return E_UNEXPECTED;
    EnterCriticalSection(&items_->cs_);
    if (items_->items_.empty()) {
      LeaveCriticalSection(&items_->cs_);
      return E_UNEXPECTED;
    }
    DxcaSpatialAudioMetadataItems::Command cmd{};
    cmd.id = commandID;
    if (valueBuffer && valueBufferLength > 0u) {
      const auto* b = static_cast<const uint8_t*>(valueBuffer);
      const size_t n = std::min<size_t>(valueBufferLength, items_->maxValueBytes_);
      cmd.data.assign(b, b + n);
    }
    items_->items_.back().commands.push_back(std::move(cmd));
    LeaveCriticalSection(&items_->cs_);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE Close() override {
    if (items_) {
      items_->Release();
      items_ = nullptr;
    }
    return S_OK;
  }

private:
  SpatialAudioMetadataWriterOverflowMode overflowMode_;
  DxcaSpatialAudioMetadataItems* items_ = nullptr;
  LONG refCount_ = 1;
};

class DxcaSpatialAudioMetadataReader final : public ISpatialAudioMetadataReader {
public:
  DxcaSpatialAudioMetadataReader() {
    gState.activeComObjects.fetch_add(1, std::memory_order_relaxed);
  }
  ~DxcaSpatialAudioMetadataReader() {
    if (items_) items_->Release();
    gState.activeComObjects.fetch_sub(1, std::memory_order_relaxed);
  }

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_ISpatialAudioMetadataReader)) {
      *ppv = static_cast<ISpatialAudioMetadataReader*>(this);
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
  HRESULT STDMETHODCALLTYPE Open(ISpatialAudioMetadataItems* metadataItems) override {
    if (!metadataItems) return E_POINTER;
    if (items_) items_->Release();
    items_ = static_cast<DxcaSpatialAudioMetadataItems*>(metadataItems);
    items_->AddRef();
    itemIdx_ = 0u;
    cmdIdx_ = 0u;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE Close() override {
    if (items_) {
      items_->Release();
      items_ = nullptr;
    }
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE ReadItemCountInFrames(UINT16, UINT16* itemCount) override {
    if (!items_) return E_UNEXPECTED;
    if (!itemCount) return E_POINTER;
    EnterCriticalSection(&items_->cs_);
    const size_t remaining =
        (itemIdx_ < items_->items_.size()) ? (items_->items_.size() - itemIdx_) : 0u;
    *itemCount = static_cast<UINT16>(std::min<size_t>(remaining, 0xFFFFu));
    LeaveCriticalSection(&items_->cs_);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE ReadNextItem(UINT8* commandCount, UINT16* frameOffset) override {
    if (!items_) return E_UNEXPECTED;
    if (!commandCount || !frameOffset) return E_POINTER;
    EnterCriticalSection(&items_->cs_);
    if (itemIdx_ >= items_->items_.size()) {
      LeaveCriticalSection(&items_->cs_);
      return S_FALSE;
    }
    const auto& it = items_->items_[itemIdx_++];
    cmdIdx_ = 0u;
    *commandCount = static_cast<UINT8>(std::min<size_t>(it.commands.size(), 255u));
    *frameOffset = it.frameOffset;
    LeaveCriticalSection(&items_->cs_);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE ReadNextItemCommand(BYTE* commandID, void* valueBuffer,
                                                UINT32 maxValueBufferLength,
                                                UINT32* valueBufferLength) override {
    if (!items_) return E_UNEXPECTED;
    if (!commandID || !valueBufferLength) return E_POINTER;
    EnterCriticalSection(&items_->cs_);
    if (itemIdx_ == 0u || itemIdx_ > items_->items_.size()) {
      LeaveCriticalSection(&items_->cs_);
      return E_UNEXPECTED;
    }
    const auto& cmds = items_->items_[itemIdx_ - 1u].commands;
    if (cmdIdx_ >= cmds.size()) {
      LeaveCriticalSection(&items_->cs_);
      return S_FALSE;
    }
    const auto& cmd = cmds[cmdIdx_++];
    *commandID = cmd.id;
    *valueBufferLength = static_cast<UINT32>(cmd.data.size());
    if (valueBuffer && maxValueBufferLength > 0u && !cmd.data.empty()) {
      std::memcpy(valueBuffer, cmd.data.data(),
                  std::min<size_t>(maxValueBufferLength, cmd.data.size()));
    }
    LeaveCriticalSection(&items_->cs_);
    return S_OK;
  }

private:
  DxcaSpatialAudioMetadataItems* items_ = nullptr;
  size_t itemIdx_ = 0u;
  size_t cmdIdx_ = 0u;
  LONG refCount_ = 1;
};

class DxcaSpatialAudioMetadataItemsBuffer final : public ISpatialAudioMetadataItemsBuffer {
public:
  DxcaSpatialAudioMetadataItemsBuffer() {
    gState.activeComObjects.fetch_add(1, std::memory_order_relaxed);
  }
  ~DxcaSpatialAudioMetadataItemsBuffer() {
    gState.activeComObjects.fetch_sub(1, std::memory_order_relaxed);
  }
  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) ||
        IsEqualGUID(riid, IID_ISpatialAudioMetadataItemsBuffer)) {
      *ppv = static_cast<ISpatialAudioMetadataItemsBuffer*>(this);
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
  HRESULT STDMETHODCALLTYPE AttachToBuffer(BYTE* buffer, UINT32 bufferLength) override {
    return (buffer && bufferLength > 0u) ? S_OK : E_INVALIDARG;
  }
  HRESULT STDMETHODCALLTYPE AttachToPopulatedBuffer(BYTE* buffer, UINT32 bufferLength) override {
    return (buffer && bufferLength > 0u) ? S_OK : E_INVALIDARG;
  }
  HRESULT STDMETHODCALLTYPE DetachBuffer() override { return S_OK; }

private:
  LONG refCount_ = 1;
};

class DxcaSpatialAudioMetadataCopier final : public ISpatialAudioMetadataCopier {
public:
  DxcaSpatialAudioMetadataCopier() {
    gState.activeComObjects.fetch_add(1, std::memory_order_relaxed);
  }
  ~DxcaSpatialAudioMetadataCopier() {
    if (src_) src_->Release();
    gState.activeComObjects.fetch_sub(1, std::memory_order_relaxed);
  }
  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_ISpatialAudioMetadataCopier)) {
      *ppv = static_cast<ISpatialAudioMetadataCopier*>(this);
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
  HRESULT STDMETHODCALLTYPE Open(ISpatialAudioMetadataItems* metadataItems) override {
    if (!metadataItems) return E_POINTER;
    if (src_) src_->Release();
    src_ = static_cast<DxcaSpatialAudioMetadataItems*>(metadataItems);
    src_->AddRef();
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE CopyMetadataForFrames(UINT16, SpatialAudioMetadataCopyMode copyMode,
                                                  ISpatialAudioMetadataItems* dstMetadataItems,
                                                  UINT16* itemsCopied) override {
    if (!src_) return E_UNEXPECTED;
    if (!dstMetadataItems || !itemsCopied) return E_POINTER;
    auto* dst = static_cast<DxcaSpatialAudioMetadataItems*>(dstMetadataItems);
    dxca::protocol::enterOrderedCriticalSections(&src_->cs_, &dst->cs_);
    const bool overwrite = (copyMode == SpatialAudioMetadataCopy_Overwrite);
    const uint32_t take = dxca::generated::wasapi_guards::computeWasapiMetadataCopyCount(
        static_cast<uint32_t>(src_->items_.size()), static_cast<uint32_t>(dst->items_.size()),
        dst->maxItemCount_, overwrite);
    if (overwrite) {
      dst->items_.assign(src_->items_.begin(), src_->items_.begin() + take);
    } else {
      dst->items_.insert(dst->items_.end(), src_->items_.begin(), src_->items_.begin() + take);
    }
    *itemsCopied = static_cast<UINT16>(std::min<uint32_t>(take, 0xFFFFu));
    dxca::protocol::leaveOrderedCriticalSections(&src_->cs_, &dst->cs_);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE Close() override {
    if (src_) {
      src_->Release();
      src_ = nullptr;
    }
    return S_OK;
  }

private:
  DxcaSpatialAudioMetadataItems* src_ = nullptr;
  LONG refCount_ = 1;
};

class DxcaSpatialAudioMetadataClient final : public ISpatialAudioMetadataClient {
public:
  DxcaSpatialAudioMetadataClient() {
    gState.activeComObjects.fetch_add(1, std::memory_order_relaxed);
  }
  ~DxcaSpatialAudioMetadataClient() {
    gState.activeComObjects.fetch_sub(1, std::memory_order_relaxed);
  }

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_ISpatialAudioMetadataClient)) {
      *ppv = static_cast<ISpatialAudioMetadataClient*>(this);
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
  HRESULT STDMETHODCALLTYPE
  GetSpatialAudioMetadataItemsBufferLength(UINT16 maxItemCount, UINT32* bufferLength) override {
    if (!bufferLength) return E_POINTER;
    *bufferLength = static_cast<UINT32>(maxItemCount) * 80u + 64u;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE
  ActivateSpatialAudioMetadataItems(UINT16 maxItemCount, UINT16 frameCount,
                                    ISpatialAudioMetadataItemsBuffer** metadataItemsBuffer,
                                    ISpatialAudioMetadataItems** metadataItems) override {
    if (!metadataItems) return E_POINTER;
    auto* items = new (std::nothrow) DxcaSpatialAudioMetadataItems(maxItemCount, frameCount, 64u);
    if (!items) return E_OUTOFMEMORY;
    if (metadataItemsBuffer) {
      *metadataItemsBuffer = new (std::nothrow) DxcaSpatialAudioMetadataItemsBuffer();
    }
    *metadataItems = items;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE
  ActivateSpatialAudioMetadataWriter(SpatialAudioMetadataWriterOverflowMode overflowMode,
                                     ISpatialAudioMetadataWriter** metadataWriter) override {
    if (!metadataWriter) return E_POINTER;
    *metadataWriter = new (std::nothrow) DxcaSpatialAudioMetadataWriter(overflowMode);
    return *metadataWriter ? S_OK : E_OUTOFMEMORY;
  }
  HRESULT STDMETHODCALLTYPE
  ActivateSpatialAudioMetadataReader(ISpatialAudioMetadataReader** metadataReader) override {
    if (!metadataReader) return E_POINTER;
    *metadataReader = new (std::nothrow) DxcaSpatialAudioMetadataReader();
    return *metadataReader ? S_OK : E_OUTOFMEMORY;
  }
  HRESULT STDMETHODCALLTYPE
  ActivateSpatialAudioMetadataCopier(ISpatialAudioMetadataCopier** metadataCopier) override {
    if (!metadataCopier) return E_POINTER;
    *metadataCopier = new (std::nothrow) DxcaSpatialAudioMetadataCopier();
    return *metadataCopier ? S_OK : E_OUTOFMEMORY;
  }

private:
  LONG refCount_ = 1;
};

class DxcaSpatialAudioClient final : public DxcaISpatialAudioClient2 {
public:
  DxcaSpatialAudioClient() { gState.activeComObjects.fetch_add(1, std::memory_order_relaxed); }
  ~DxcaSpatialAudioClient() { gState.activeComObjects.fetch_sub(1, std::memory_order_relaxed); }

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_ISpatialAudioClient) ||
        IsEqualGUID(riid, kIidISpatialAudioClient2)) {
      *ppv = static_cast<DxcaISpatialAudioClient2*>(this);
      AddRef();
      return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
  }
  HRESULT STDMETHODCALLTYPE IsOffloadCapable(AUDIO_STREAM_CATEGORY,
                                             WINBOOL* isOffloadCapable) override {
    if (!isOffloadCapable) return E_POINTER;
    *isOffloadCapable = FALSE;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetMaxFrameCountForCategory(AUDIO_STREAM_CATEGORY, WINBOOL,
                                                        const WAVEFORMATEX* objectFormat,
                                                        UINT32* frameCountPerBuffer) override {
    if (!objectFormat || !frameCountPerBuffer) return E_POINTER;
    const uint32_t sr = objectFormat->nSamplesPerSec > 0u ? objectFormat->nSamplesPerSec : 48000u;
    *frameCountPerBuffer = std::max<uint32_t>(sr / 100u, 64u);
    return S_OK;
  }
  ULONG STDMETHODCALLTYPE AddRef() override {
    return static_cast<ULONG>(InterlockedIncrement(&refCount_));
  }
  ULONG STDMETHODCALLTYPE Release() override {
    const LONG next = InterlockedDecrement(&refCount_);
    if (next == 0) delete this;
    return static_cast<ULONG>(next);
  }
  HRESULT STDMETHODCALLTYPE GetStaticObjectPosition(AudioObjectType type, float* x, float* y,
                                                    float* z) override {
    if (!x || !y || !z) return E_POINTER;
    dxca::wasapi::spatialObjectTypeToPosition(static_cast<uint32_t>(type), *x, *y, *z);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetNativeStaticObjectTypeMask(AudioObjectType* mask) override {
    if (!mask) return E_POINTER;
    *mask = static_cast<AudioObjectType>(
        AudioObjectType_FrontLeft | AudioObjectType_FrontRight | AudioObjectType_FrontCenter |
        AudioObjectType_LowFrequency | AudioObjectType_BackLeft | AudioObjectType_BackRight |
        AudioObjectType_SideLeft | AudioObjectType_SideRight);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetMaxDynamicObjectCount(UINT32* value) override {
    if (!value) return E_POINTER;
    *value = DXCA_WASAPI_VOICE_COUNT;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE
  GetSupportedAudioObjectFormatEnumerator(IAudioFormatEnumerator** enumerator) override {
    if (!enumerator) return E_POINTER;
    auto* e = new (std::nothrow) DxcaAudioFormatEnumerator();
    *enumerator = e;
    return e ? S_OK : E_OUTOFMEMORY;
  }
  HRESULT STDMETHODCALLTYPE GetMaxFrameCount(const WAVEFORMATEX* format, UINT32* count) override {
    if (!format || !count) return E_POINTER;
    const uint32_t sr = format->nSamplesPerSec > 0u ? format->nSamplesPerSec : kDefaultMixRate;
    *count = dxca::wasapi::hnsToFrames(kDefaultPeriodHns, sr);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE IsAudioObjectFormatSupported(const WAVEFORMATEX* format) override {
    if (!format) return E_POINTER;
    bool isFloatSub = false;
    if (format->wFormatTag == WAVE_FORMAT_EXTENSIBLE && format->cbSize >= 22u) {
      const auto* ext = reinterpret_cast<const WAVEFORMATEXTENSIBLE*>(format);
      isFloatSub = (IsEqualGUID(ext->SubFormat, kSubformatIeeeFloat) != 0);
    }
    return dxca::generated::wasapi_guards::validateWasapiSpatialFormat(
               format->wFormatTag, format->nChannels, format->wBitsPerSample, format->cbSize,
               isFloatSub)
               ? S_OK
               : AUDCLNT_E_UNSUPPORTED_FORMAT;
  }
  HRESULT STDMETHODCALLTYPE IsSpatialAudioStreamAvailable(REFIID streamUuid,
                                                          const PROPVARIANT*) override {
    return (IsEqualGUID(streamUuid, IID_ISpatialAudioObjectRenderStream) ||
            IsEqualGUID(streamUuid, IID_ISpatialAudioObjectRenderStreamBase))
               ? S_OK
               : SPTLAUDCLNT_E_STREAM_NOT_AVAILABLE;
  }
  HRESULT STDMETHODCALLTYPE ActivateSpatialAudioStream(const PROPVARIANT* params, REFIID riid,
                                                       void** stream) override {
    if (!stream || !params) return E_POINTER;
    *stream = nullptr;
    if (params->vt != VT_BLOB ||
        params->blob.cbSize < sizeof(SpatialAudioObjectRenderStreamActivationParams) ||
        !params->blob.pBlobData) {
      return E_INVALIDARG;
    }
    const auto* ap = reinterpret_cast<const SpatialAudioObjectRenderStreamActivationParams*>(
        params->blob.pBlobData);
    const uint32_t sr = (ap->ObjectFormat && ap->ObjectFormat->nSamplesPerSec > 0u)
                            ? ap->ObjectFormat->nSamplesPerSec
                            : kDefaultMixRate;
    const uint32_t pf = std::max<uint32_t>(dxca::wasapi::hnsToFrames(kDefaultPeriodHns, sr), 64u);
    auto* rs = new (std::nothrow) DxcaSpatialAudioObjectRenderStream(
        sr, pf, std::max<UINT32>(ap->MaxDynamicObjectCount, 1u), ap->EventHandle);
    if (!rs) return E_OUTOFMEMORY;
    const HRESULT hr = rs->QueryInterface(riid, stream);
    rs->Release();
    return hr;
  }

private:
  LONG refCount_ = 1;
};

HRESULT createSpatialAudioClientInstance(REFIID iid, void** ppv) {
  auto* sp = new (std::nothrow) DxcaSpatialAudioClient();
  if (!sp) {
    return E_OUTOFMEMORY;
  }
  const HRESULT hr = sp->QueryInterface(iid, ppv);
  sp->Release();
  return hr;
}

HRESULT createSpatialAudioMetadataClientInstance(REFIID iid, void** ppv) {
  auto* md = new (std::nothrow) DxcaSpatialAudioMetadataClient();
  if (!md) {
    return E_OUTOFMEMORY;
  }
  const HRESULT hr = md->QueryInterface(iid, ppv);
  md->Release();
  return hr;
}

}  // namespace dxca::wasapi::detail
