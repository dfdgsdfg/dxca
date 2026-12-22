// SPDX-License-Identifier: LGPL-2.1-or-later
// Layer 2: DirectMusic Performance8 implementation.
#include "generated/id_space.generated.hpp"
#include "generated/peripheral_guards.generated.hpp"
#include "dmusic_performance.hpp"
#include "dmusic_content.hpp"
#include <memory>

namespace dxca::dmusic::com {

namespace {
std::array<std::atomic<bool>, DXCA_DMUS_VOICE_COUNT> gDmusVoiceSlotsLeased{};

bool leaseDmusVoiceSlot(uint32_t& outSlot) noexcept {
  for (uint32_t i = 0u; i < DXCA_DMUS_VOICE_COUNT; ++i) {
    bool expected = false;
    if (gDmusVoiceSlotsLeased[i].compare_exchange_strong(expected, true,
                                                         std::memory_order_acq_rel)) {
      outSlot = i;
      return true;
    }
  }
  return false;
}

void releaseDmusVoiceSlot(uint32_t slot, bool owned) noexcept {
  if (owned && slot < DXCA_DMUS_VOICE_COUNT) {
    gDmusVoiceSlotsLeased[slot].store(false, std::memory_order_release);
  }
}
}  // namespace

class DxcaPerformance final : public IDirectMusicPerformance8Com {
public:
  DxcaPerformance() {
    InitializeCriticalSection(&seqStartCs_);
    InitializeCriticalSection(&cs_);
    primarySlotOwned_ = leaseDmusVoiceSlot(primarySlot_);
    defaultPath_ = new (std::nothrow) DxcaAudioPath();
    gActiveObjects.fetch_add(1, std::memory_order_relaxed);
  }
  ~DxcaPerformance() {
    CloseDown();
    releaseDmusVoiceSlot(primarySlot_, primarySlotOwned_);
    primarySlotOwned_ = false;
    if (defaultPath_) defaultPath_->Release();
    DeleteCriticalSection(&cs_);
    DeleteCriticalSection(&seqStartCs_);
    gActiveObjects.fetch_sub(1, std::memory_order_relaxed);
  }

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, kIidIDirectMusicPerformance) ||
        IsEqualGUID(riid, kIidIDirectMusicPerformance2) ||
        IsEqualGUID(riid, kIidIDirectMusicPerformance8)) {
      *ppv = static_cast<IDirectMusicPerformance8Com*>(this);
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

  HRESULT STDMETHODCALLTYPE Init(void** ppDirectMusic, void*, HWND) override {
    EnterCriticalSection(&cs_);
    if (!initialized_) {
      (void)winedxca_midi_command(DXCA_MIDI_ACT_OPEN, 0u, nullptr, 0u, nullptr);
      sessionOpen_ = (winedxca_session_open() != 0);
      initialized_ = true;
    }
    LeaveCriticalSection(&cs_);
    if (ppDirectMusic && *ppDirectMusic == nullptr) {
      auto* dm = newDmusDirectMusic8();
      *ppDirectMusic = dm;
    }
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE InitAudio(void** ppDirectMusic, void** ppDirectSound, HWND hWnd, DWORD,
                                      DWORD, DWORD, void*) override {
    if (ppDirectSound && *ppDirectSound == nullptr) {
      static std::atomic<HMODULE> sDsoundMod{nullptr};
      HMODULE dsMod = dxca::protocol::loadCachedSystemModule(sDsoundMod, L"dsound.dll");
      if (dsMod) {
        using FnDsCreate8 = HRESULT(WINAPI*)(LPCGUID, void**, IUnknown*);
        auto fn = reinterpret_cast<FnDsCreate8>(GetProcAddress(dsMod, "DirectSoundCreate8"));
        if (fn) {
          void* dsObj = nullptr;
          if (SUCCEEDED(fn(nullptr, &dsObj, nullptr)) && dsObj) {
            struct MinDsCoop : public IUnknown {
              virtual HRESULT STDMETHODCALLTYPE CreateSoundBuffer(const void*, IUnknown**,
                                                                  IUnknown*) = 0;
              virtual HRESULT STDMETHODCALLTYPE GetCaps(void*) = 0;
              virtual HRESULT STDMETHODCALLTYPE DuplicateSoundBuffer(IUnknown*, IUnknown**) = 0;
              virtual HRESULT STDMETHODCALLTYPE SetCooperativeLevel(HWND, DWORD) = 0;
            };
            (void)static_cast<MinDsCoop*>(dsObj)->SetCooperativeLevel(
                hWnd ? hWnd : GetDesktopWindow(), 2u /*DSSCL_PRIORITY*/);
            *ppDirectSound = dsObj;
          }
        }
      }
    }
    return Init(ppDirectMusic, nullptr, hWnd);
  }

  HRESULT STDMETHODCALLTYPE PlaySegment(IDirectMusicSegment8Com* pSegment, DWORD dwFlags, int64_t,
                                        IDirectMusicSegmentState8Com** ppSegmentState) override {
    if (!pSegment) return E_INVALIDARG;
    auto* seg = static_cast<DxcaSegment*>(pSegment);
    (void)Init(nullptr, nullptr, nullptr);
    const bool isSecondary = (dwFlags & kDmusSegfSecondary) != 0u;
    const DmusSegmentData& data = seg->data();
    auto* state = new (std::nothrow) DxcaSegmentState(seg);
    if (!state) return E_OUTOFMEMORY;

    if (data.kind == SegmentKind::RiffWave && !data.wavePcmBytes.empty() && sessionOpen_) {
      uint32_t fmt = (data.waveChannels >= 2u) ? DXCA_FMT_STEREO16 : DXCA_FMT_MONO16;
      if (data.waveBitsPerSample == 8u) {
        fmt = (data.waveChannels >= 2u) ? DXCA_FMT_STEREO8 : DXCA_FMT_MONO8;
      }
      uint32_t slot = primarySlot_;
      bool slotOwnedByState = false;
      bool haveSlot = primarySlotOwned_;
      if (isSecondary && DXCA_DMUS_VOICE_COUNT > 1u) {
        EnterCriticalSection(&cs_);
        reapFinishedSecondaryLocked();
        const auto sp = dxca::generated::peripheral_guards::selectDmusSegmentSlot(
            true, nextSecondarySlot_, DXCA_DMUS_VOICE_COUNT);
        nextSecondarySlot_ = static_cast<uint32_t>(sp.nextSecSlot);
        LeaveCriticalSection(&cs_);
        slotOwnedByState = leaseDmusVoiceSlot(slot);
        haveSlot = slotOwnedByState;
      } else {
        stopSequencerThread();
        (void)winedxca_midi_command(DXCA_MIDI_ACT_RESET, 0u, nullptr, 0u, nullptr);
      }
      if (!haveSlot) {
        state->setPlaying(false);
        state->Release();
        return E_OUTOFMEMORY;
      }
      const uint32_t vid =
          dxca::generated::id_space::slotLeaseId(true, slot, kDmusVoiceBase, DXCA_DMUS_VOICE_COUNT);
      const uint32_t bid = dxca::generated::id_space::slotLeaseId(true, slot, kDmusBufferBase,
                                                                  DXCA_DMUS_BUFFER_COUNT);
      winedxca_submit_packet(DXCA_CMD_VOICE_CREATE, vid, nullptr, 0u, 1, nullptr);
      (void)winedxca_upload_buffer_sync(bid, fmt, data.waveSampleRate, data.wavePcmBytes.data(),
                                        static_cast<uint32_t>(data.wavePcmBytes.size()));
      DxcaCmdVoiceBufferPayload vb{bid, 0u, 0u, 0u, 0u, 0u};
      winedxca_submit_packet(DXCA_CMD_VOICE_SET_BUFFER, vid, &vb, sizeof(vb), 0, nullptr);
      DxcaCmdVoiceParamsPayload vp{};
      vp.gain = masterVolLinear_;
      vp.pitch = 1.0f;
      vp.looping = (data.repeats == kDmusRepeatInfinite) ? 1u : 0u;
      vp.sourceRelative = 1u;
      vp.paramMask =
          DXCA_VPARAM_GAIN | DXCA_VPARAM_PITCH | DXCA_VPARAM_LOOPING | DXCA_VPARAM_SOURCE_REL;
      winedxca_submit_packet(DXCA_CMD_VOICE_SET_PARAMS, vid, &vp, sizeof(vp), 0, nullptr);
      uint32_t playSeq = 0u;
      winedxca_submit_packet(DXCA_CMD_VOICE_PLAY, vid, nullptr, 0u, 1, &playSeq);
      state->setVoiceSlot(vid, bid, slot, slotOwnedByState, playSeq);
      EnterCriticalSection(&cs_);
      if (isSecondary) {
        state->AddRef();
        secondaryStates_.push_back(state);
      } else {
        waveVoiceActive_ = true;
        waveVoiceId_ = vid;
        waveBufferId_ = bid;
        wavePlaySeq_ = playSeq;
        if (activeState_) {
          activeState_->setPlaying(false);
          activeState_->Release();
        }
        activeState_ = state;
        activeState_->AddRef();
      }
      LeaveCriticalSection(&cs_);
    } else if (!data.midiEvents.empty()) {
      // Serialize stop+create under seqStartCs_ with a per-thread stopFlag so concurrent Stop()
      // and PlaySegment() can never lose a stop signal or leave two sequencers running.
      EnterCriticalSection(&seqStartCs_);
      stopSequencerThreadLocked();
      (void)winedxca_midi_command(DXCA_MIDI_ACT_RESET, 0u, nullptr, 0u, nullptr);
      auto stopFlag = std::make_shared<std::atomic<bool>>(false);
      auto* ctx = new (std::nothrow) SeqThreadCtx{this, data, stopFlag};
      if (!ctx) {
        LeaveCriticalSection(&seqStartCs_);
        state->Release();
        return E_OUTOFMEMORY;
      }
      EnterCriticalSection(&cs_);
      if (!isSecondary && waveVoiceActive_ && waveVoiceId_ != 0u) {
        // Stop primary WAVE music when transitioning to a primary MIDI segment.
        winedxca_submit_packet(DXCA_CMD_VOICE_STOP, waveVoiceId_, nullptr, 0u, 1, nullptr);
        winedxca_submit_packet(DXCA_CMD_VOICE_DELETE, waveVoiceId_, nullptr, 0u, 1, nullptr);
        waveVoiceActive_ = false;
      }
      if (activeState_) {
        activeState_->setPlaying(false);
        activeState_->Release();
      }
      activeState_ = state;
      activeState_->AddRef();
      seqStopFlag_ = stopFlag;
      seqThread_ = CreateThread(nullptr, 0u, &DxcaPerformance::sequencerEntry, ctx, 0u, nullptr);
      if (!seqThread_) {
        seqStopFlag_.reset();
        activeState_->setPlaying(false);
        delete ctx;
      }
      LeaveCriticalSection(&cs_);
      LeaveCriticalSection(&seqStartCs_);
    } else {
      state->setPlaying(false);
    }

    if (ppSegmentState) {
      *ppSegmentState = state;
    } else {
      state->Release();
    }
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE PlaySegmentEx(IUnknown* pSource, const wchar_t*, IUnknown*,
                                          DWORD dwFlags, int64_t i64StartTime,
                                          IDirectMusicSegmentState8Com** ppSegmentState, IUnknown*,
                                          IUnknown*) override {
    IDirectMusicSegment8Com* seg = nullptr;
    if (!pSource ||
        FAILED(pSource->QueryInterface(kIidIDirectMusicSegment8, reinterpret_cast<void**>(&seg)))) {
      return E_INVALIDARG;
    }
    const HRESULT hr = PlaySegment(seg, dwFlags, i64StartTime, ppSegmentState);
    seg->Release();
    return hr;
  }

  HRESULT STDMETHODCALLTYPE Stop(IDirectMusicSegment8Com* pSegment,
                                 IDirectMusicSegmentState8Com* pSegState, int32_t, DWORD) override {
    const bool stopAll = (pSegment == nullptr && pSegState == nullptr);
    bool shouldStopPrimary = stopAll;
    EnterCriticalSection(&cs_);
    if (!stopAll && activeState_) {
      if ((pSegState && activeState_ == pSegState) ||
          (pSegment && activeState_->segment() == pSegment)) {
        shouldStopPrimary = true;
      }
    }
    for (auto it = secondaryStates_.begin(); it != secondaryStates_.end();) {
      DxcaSegmentState* st = *it;
      const bool match = stopAll || (pSegState && st == pSegState) ||
                         (pSegment && st && st->segment() == pSegment);
      if (match) {
        if (st) {
          if (st->voiceId() != 0u) {
            winedxca_submit_packet(DXCA_CMD_VOICE_STOP, st->voiceId(), nullptr, 0u, 1, nullptr);
            winedxca_submit_packet(DXCA_CMD_VOICE_DELETE, st->voiceId(), nullptr, 0u, 1, nullptr);
            DxcaCmdBufferDeletePayload delBuf{st->bufferId(), 0u};
            winedxca_submit_packet(DXCA_CMD_BUFFER_DELETE, 0u, &delBuf, sizeof(delBuf), 1, nullptr);
          }
          if (st->slotOwned()) {
            releaseDmusVoiceSlot(st->slotIdx(), true);
            st->clearSlotOwned();
          }
          st->setPlaying(false);
          st->Release();
        }
        it = secondaryStates_.erase(it);
      } else {
        ++it;
      }
    }
    LeaveCriticalSection(&cs_);

    if (shouldStopPrimary) {
      stopSequencerThread();
      EnterCriticalSection(&cs_);
      if (waveVoiceActive_ && waveVoiceId_ != 0u) {
        winedxca_submit_packet(DXCA_CMD_VOICE_STOP, waveVoiceId_, nullptr, 0u, 1, nullptr);
        winedxca_submit_packet(DXCA_CMD_VOICE_DELETE, waveVoiceId_, nullptr, 0u, 1, nullptr);
        DxcaCmdBufferDeletePayload delBuf{waveBufferId_, 0u};
        winedxca_submit_packet(DXCA_CMD_BUFFER_DELETE, 0u, &delBuf, sizeof(delBuf), 1, nullptr);
        waveVoiceActive_ = false;
      }
      if (activeState_) {
        activeState_->setPlaying(false);
      }
      LeaveCriticalSection(&cs_);
      (void)winedxca_midi_command(DXCA_MIDI_ACT_RESET, 0u, nullptr, 0u, nullptr);
    }
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE StopEx(IUnknown* pObjToStop, int64_t, DWORD dwFlags) override {
    if (!pObjToStop) {
      return Stop(nullptr, nullptr, 0, dwFlags);
    }
    IDirectMusicSegment8Com* seg = nullptr;
    if (SUCCEEDED(
            pObjToStop->QueryInterface(kIidIDirectMusicSegment8, reinterpret_cast<void**>(&seg))) &&
        seg) {
      const HRESULT hr = Stop(seg, nullptr, 0, dwFlags);
      seg->Release();
      return hr;
    }
    IDirectMusicSegmentState8Com* st = nullptr;
    if (SUCCEEDED(pObjToStop->QueryInterface(kIidIDirectMusicSegmentState8,
                                             reinterpret_cast<void**>(&st))) &&
        st) {
      const HRESULT hr = Stop(nullptr, st, 0, dwFlags);
      st->Release();
      return hr;
    }
    return Stop(nullptr, nullptr, 0, dwFlags);
  }

  HRESULT STDMETHODCALLTYPE IsPlaying(IDirectMusicSegment8Com* pSeg,
                                      IDirectMusicSegmentState8Com* pState) override {
    if (pState) {
      EnterCriticalSection(&cs_);
      reapFinishedSecondaryLocked();
      LeaveCriticalSection(&cs_);
      return static_cast<DxcaSegmentState*>(pState)->isPlaying() ? S_OK : S_FALSE;
    }
    EnterCriticalSection(&cs_);
    reapFinishedSecondaryLocked();
    bool playing =
        activeState_ && activeState_->isPlaying() && (!pSeg || activeState_->segment() == pSeg);
    if (!playing) {
      for (DxcaSegmentState* st : secondaryStates_) {
        if (st && st->isPlaying() && (!pSeg || st->segment() == pSeg)) {
          playing = true;
          break;
        }
      }
    }
    LeaveCriticalSection(&cs_);
    return playing ? S_OK : S_FALSE;
  }

  HRESULT STDMETHODCALLTYPE MusicToReferenceTime(int32_t mtTime, int64_t* prtTime) override {
    if (!prtTime) return E_POINTER;
    const float scale = masterTempoScale_.load(std::memory_order_acquire);
    *prtTime = static_cast<int64_t>(musicTimeToMicros(mtTime, 120.0 * scale) * 10ull);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE ReferenceToMusicTime(int64_t rtTime, int32_t* pmtTime) override {
    if (!pmtTime) return E_POINTER;
    const float scale = masterTempoScale_.load(std::memory_order_acquire);
    *pmtTime = static_cast<int32_t>(microsToMusicTime(rtTime / 10, 120.0 * scale));
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetTime(int64_t* prtNow, int32_t* pmtNow) override {
    LARGE_INTEGER freq{};
    LARGE_INTEGER now{};
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&now);
    const int64_t rt =
        (freq.QuadPart > 0 && now.QuadPart >= 0)
            ? static_cast<int64_t>(dxca::generated::frontend_math::framesToHns(
                  static_cast<uint64_t>(now.QuadPart),
                  static_cast<uint32_t>(std::min<int64_t>(freq.QuadPart, 0xFFFFFFFFLL))))
            : 0LL;
    if (prtNow) *prtNow = rt;
    if (pmtNow) (void)ReferenceToMusicTime(rt, pmtNow);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE SetGlobalParam(REFGUID rguidType, const void* pParam,
                                           DWORD dwSize) override {
    const uint32_t pk = IsEqualGUID(rguidType, kGuidPerfMasterTempo)
                            ? 1u
                            : (IsEqualGUID(rguidType, kGuidPerfMasterVolume)
                                   ? 2u
                                   : (IsEqualGUID(rguidType, kGuidPerfAutoDownload) ? 3u : 0u));
    const uint32_t minSz = (pk == 1u) ? static_cast<uint32_t>(sizeof(float))
                                      : ((pk == 2u) ? static_cast<uint32_t>(sizeof(int32_t))
                                                    : static_cast<uint32_t>(sizeof(BOOL)));
    const uint32_t gv = dxca::generated::peripheral_guards::validateDmusGlobalParam(
        pk, dwSize, minSz, pParam != nullptr);
    if (gv != 0u) {
      return (gv == 1u) ? E_POINTER : ((gv == 2u) ? E_INVALIDARG : kDmusErrTypeUnsupported);
    }
    if (pk == 1u) {
      float scale = 1.0f;
      std::memcpy(&scale, pParam, sizeof(scale));
      const int64_t scaleMilli =
          std::isfinite(scale)
              ? static_cast<int64_t>(std::llround(std::clamp(scale, -1000.0f, 1000.0f) * 1000.0f))
              : 1000;
      const uint32_t clampedMilli =
          dxca::generated::peripheral_sem::clampDmusTempoMilli(scaleMilli);
      masterTempoScale_.store(static_cast<float>(clampedMilli) * 0.001f, std::memory_order_release);
      return S_OK;
    }
    if (pk == 2u) {
      int32_t mb = 0;
      std::memcpy(&mb, pParam, sizeof(mb));
      masterVolMb_ = mb;
      masterVolLinear_ = dmusAttenuationMbToLinear(mb);
      (void)winedxca_midi_command(DXCA_MIDI_ACT_SET_VOLUME, dmusAttenuationMbToWinmmVol(mb),
                                  nullptr, 0u, nullptr);
      return S_OK;
    }
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetGlobalParam(REFGUID rguidType, void* pParam, DWORD dwSize) override {
    const uint32_t pk = IsEqualGUID(rguidType, kGuidPerfMasterTempo)
                            ? 1u
                            : (IsEqualGUID(rguidType, kGuidPerfMasterVolume)
                                   ? 2u
                                   : (IsEqualGUID(rguidType, kGuidPerfAutoDownload) ? 3u : 0u));
    const uint32_t minSz = (pk == 1u) ? static_cast<uint32_t>(sizeof(float))
                                      : ((pk == 2u) ? static_cast<uint32_t>(sizeof(int32_t))
                                                    : static_cast<uint32_t>(sizeof(BOOL)));
    const uint32_t gv = dxca::generated::peripheral_guards::validateDmusGlobalParam(
        pk, dwSize, minSz, pParam != nullptr);
    if (gv != 0u) {
      return (gv == 1u) ? E_POINTER : ((gv == 2u) ? E_INVALIDARG : kDmusErrTypeUnsupported);
    }
    if (pk == 1u) {
      const float scale = masterTempoScale_.load(std::memory_order_acquire);
      std::memcpy(pParam, &scale, sizeof(float));
      return S_OK;
    }
    if (pk == 2u) {
      std::memcpy(pParam, &masterVolMb_, sizeof(int32_t));
      return S_OK;
    }
    const BOOL v = TRUE;
    std::memcpy(pParam, &v, sizeof(v));
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE CloseDown() override {
    (void)Stop(nullptr, nullptr, 0, 0u);
    EnterCriticalSection(&cs_);
    if (activeState_) {
      activeState_->Release();
      activeState_ = nullptr;
    }
    if (initialized_) {
      (void)winedxca_midi_command(DXCA_MIDI_ACT_CLOSE, 0u, nullptr, 0u, nullptr);
      if (sessionOpen_) {
        winedxca_session_close();
        sessionOpen_ = false;
      }
      initialized_ = false;
    }
    LeaveCriticalSection(&cs_);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE CreateAudioPath(IUnknown*, BOOL fActivate,
                                            IDirectMusicAudioPath8Com** ppNewPath) override {
    return CreateStandardAudioPath(0u, 16u, fActivate, ppNewPath);
  }
  HRESULT STDMETHODCALLTYPE CreateStandardAudioPath(
      DWORD, DWORD, BOOL fActivate, IDirectMusicAudioPath8Com** ppNewPath) override {
    if (!ppNewPath) return E_POINTER;
    auto* ap = new (std::nothrow) DxcaAudioPath();
    if (!ap) return E_OUTOFMEMORY;
    ap->Activate(fActivate);
    *ppNewPath = ap;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE SetDefaultAudioPath(IDirectMusicAudioPath8Com* pPath) override {
    if (pPath) pPath->AddRef();
    DxcaAudioPath* oldPath = nullptr;
    EnterCriticalSection(&cs_);
    oldPath = defaultPath_;
    defaultPath_ = static_cast<DxcaAudioPath*>(pPath);
    LeaveCriticalSection(&cs_);
    if (oldPath) oldPath->Release();
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetDefaultAudioPath(IDirectMusicAudioPath8Com** ppPath) override {
    if (!ppPath) return E_POINTER;
    EnterCriticalSection(&cs_);
    *ppPath = defaultPath_;
    if (defaultPath_) defaultPath_->AddRef();
    LeaveCriticalSection(&cs_);
    return *ppPath ? S_OK : E_FAIL;
  }

  HRESULT STDMETHODCALLTYPE GetSegmentState(IDirectMusicSegmentState8Com** ppSegState,
                                            int32_t) override {
    if (!ppSegState) return E_POINTER;
    *ppSegState = nullptr;
    EnterCriticalSection(&cs_);
    if (activeState_ && activeState_->isPlaying()) {
      activeState_->AddRef();
      *ppSegState = activeState_;
      LeaveCriticalSection(&cs_);
      return S_OK;
    }
    LeaveCriticalSection(&cs_);
    return kDmusErrNotFound;
  }
  HRESULT STDMETHODCALLTYPE SetPrepareTime(DWORD) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE GetPrepareTime(DWORD* p) override {
    if (p) *p = 0u;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE SetBumperLength(DWORD) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE GetBumperLength(DWORD* p) override {
    if (p) *p = 50u;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE SendPMsg(void* pPMsg) override {
    // DirectMusic SendPMsg takes ownership of messages allocated via AllocPMsg.
    if (pPMsg) {
      CoTaskMemFree(pPMsg);
    }
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE AllocPMsg(ULONG cb, void** ppPMsg) override {
    if (!ppPMsg) return E_POINTER;
    *ppPMsg = nullptr;
    if (cb < sizeof(DWORD) || cb > 65536u) return E_INVALIDARG;
    void* mem = CoTaskMemAlloc(cb);
    if (!mem) return E_OUTOFMEMORY;
    std::memset(mem, 0, cb);
    const DWORD sz = static_cast<DWORD>(cb);
    std::memcpy(mem, &sz, sizeof(DWORD));
    *ppPMsg = mem;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE FreePMsg(void* pPMsg) override {
    if (!pPMsg) return E_POINTER;
    CoTaskMemFree(pPMsg);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetGraph(IUnknown** pp) override {
    if (pp) *pp = nullptr;
    return E_NOINTERFACE;
  }
  HRESULT STDMETHODCALLTYPE SetGraph(IUnknown*) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE SetNotificationHandle(HANDLE, int64_t) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE GetNotificationPMsg(void**) override { return S_FALSE; }
  HRESULT STDMETHODCALLTYPE AddNotificationType(REFGUID) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE RemoveNotificationType(REFGUID) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE AddPort(IUnknown*) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE RemovePort(IUnknown*) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE AssignPChannelBlock(DWORD, IUnknown*, DWORD) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE AssignPChannel(DWORD, IUnknown*, DWORD, DWORD) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE PChannelInfo(DWORD dwPChannel, IUnknown** ppPort, DWORD* pdwGroup,
                                         DWORD* pdwMChannel) override {
    if (ppPort) *ppPort = nullptr;
    if (pdwGroup) *pdwGroup = dwPChannel / 16u;
    if (pdwMChannel) *pdwMChannel = dwPChannel % 16u;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE DownloadInstrument(IUnknown* pInst, DWORD dwPChannel,
                                               IUnknown** ppDownInst, void*, DWORD,
                                               IUnknown** ppPort, DWORD* pdwGroup,
                                               DWORD* pdwMChannel) override {
    if (ppDownInst) *ppDownInst = nullptr;
    if (ppPort) *ppPort = nullptr;
    if (!pInst || !ppDownInst) return E_POINTER;
    *ppDownInst = newDmusDownloadedInstrument();
    if (!*ppDownInst) return E_OUTOFMEMORY;
    if (ppPort) {
      *ppPort = newDmusPort();
    }
    if (pdwGroup) *pdwGroup = dwPChannel / 16u;
    if (pdwMChannel) *pdwMChannel = dwPChannel % 16u;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE Invalidate(int32_t, DWORD) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE GetParam(REFGUID, DWORD, DWORD, int32_t, int32_t*, void*) override {
    return kDmusErrNotFound;
  }
  HRESULT STDMETHODCALLTYPE SetParam(REFGUID, DWORD, DWORD, int32_t, void*) override {
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetLatencyTime(int64_t* p) override { return GetTime(p, nullptr); }
  HRESULT STDMETHODCALLTYPE GetQueueTime(int64_t* p) override { return GetTime(p, nullptr); }
  HRESULT STDMETHODCALLTYPE AdjustTime(int64_t) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE GetResolvedTime(int64_t rtTime, int64_t* prtResolved, DWORD) override {
    if (prtResolved) *prtResolved = rtTime;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE MIDIToMusic(BYTE bMIDIValue, void* pChord, BYTE bPlayMode, BYTE,
                                        WORD* pwMusicValue) override {
    if (!pwMusicValue) return E_POINTER;
    int val = static_cast<int>(bMIDIValue);
    if (pChord && bPlayMode != 0u) {
      // DMUS_CHORD_KEY: wszName[16] (32B) + wMeasure(2) + bBeat(1) + bSubChordCount(1) +
      // SubChordList[0]{dwChordPattern(4), dwScalePattern(4), dwInversionPoints(4), dwLevels(4),
      // bChordRoot(1) at offset 52}.
      const uint8_t root = static_cast<const uint8_t*>(pChord)[52u] % 12u;
      val = std::clamp(val - static_cast<int>(root), 0, 127);
    }
    *pwMusicValue = static_cast<WORD>(val);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE MusicToMIDI(WORD wMusicValue, void* pChord, BYTE bPlayMode, BYTE,
                                        BYTE* pbMIDIValue) override {
    if (!pbMIDIValue) return E_POINTER;
    int val = static_cast<int>(wMusicValue);
    if (pChord && bPlayMode != 0u) {
      const uint8_t root = static_cast<const uint8_t*>(pChord)[52u] % 12u;
      val += static_cast<int>(root);
    }
    *pbMIDIValue = static_cast<BYTE>(std::clamp(val, 0, 127));
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE TimeToRhythm(int32_t mtTime, void* pTimeSig, WORD* pwMeasure,
                                         BYTE* pbBeat, BYTE* pbGrid, short* pnOffset) override {
    if (!pTimeSig) return E_POINTER;
    struct DmusTimeSigWire {
      int32_t mtTime;
      uint8_t bBeatsPerMeasure;
      uint8_t bBeat;
      uint16_t wGridsPerBeat;
    } ts{};
    std::memcpy(&ts, pTimeSig, sizeof(ts));
    const int32_t beatTicks =
        (ts.bBeat == 0u) ? 768 : std::max<int32_t>(1, (768 * 4) / static_cast<int32_t>(ts.bBeat));
    const int32_t beatsPerMeas = (ts.bBeatsPerMeasure == 0u) ? 256 : ts.bBeatsPerMeasure;
    const int32_t gridsPerBeat = (ts.wGridsPerBeat == 0u) ? 1 : ts.wGridsPerBeat;
    const int32_t gridTicks = std::max<int32_t>(1, beatTicks / gridsPerBeat);
    const int32_t measTicks = beatTicks * beatsPerMeas;
    int32_t rel = mtTime - ts.mtTime;
    int32_t meas = (rel >= 0) ? (rel / measTicks) : 0;
    if (rel < 0) rel = 0;
    int32_t rem = rel - meas * measTicks;
    const int32_t beat = rem / beatTicks;
    rem -= beat * beatTicks;
    const int32_t grid = std::min<int32_t>(gridsPerBeat - 1, rem / gridTicks);
    const int32_t off = rem - grid * gridTicks;
    if (pwMeasure) *pwMeasure = static_cast<WORD>(std::clamp<int32_t>(meas, 0, 65535));
    if (pbBeat) *pbBeat = static_cast<BYTE>(std::clamp<int32_t>(beat, 0, 255));
    if (pbGrid) *pbGrid = static_cast<BYTE>(std::clamp<int32_t>(grid, 0, 255));
    if (pnOffset) *pnOffset = static_cast<short>(std::clamp<int32_t>(off, -32768, 32767));
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE RhythmToTime(WORD wMeasure, BYTE bBeat, BYTE bGrid, short nOffset,
                                         void* pTimeSig, int32_t* pmtTime) override {
    if (!pTimeSig || !pmtTime) return E_POINTER;
    struct DmusTimeSigWire {
      int32_t mtTime;
      uint8_t bBeatsPerMeasure;
      uint8_t bBeat;
      uint16_t wGridsPerBeat;
    } ts{};
    std::memcpy(&ts, pTimeSig, sizeof(ts));
    const int32_t beatTicks =
        (ts.bBeat == 0u) ? 768 : std::max<int32_t>(1, (768 * 4) / static_cast<int32_t>(ts.bBeat));
    const int32_t beatsPerMeas = (ts.bBeatsPerMeasure == 0u) ? 256 : ts.bBeatsPerMeasure;
    const int32_t gridsPerBeat = (ts.wGridsPerBeat == 0u) ? 1 : ts.wGridsPerBeat;
    const int32_t gridTicks = std::max<int32_t>(1, beatTicks / gridsPerBeat);
    const int32_t measTicks = beatTicks * beatsPerMeas;
    const int64_t total = static_cast<int64_t>(ts.mtTime) +
                          static_cast<int64_t>(wMeasure) * measTicks +
                          static_cast<int64_t>(bBeat) * beatTicks +
                          static_cast<int64_t>(bGrid) * gridTicks + static_cast<int64_t>(nOffset);
    *pmtTime = static_cast<int32_t>(std::clamp<int64_t>(total, INT32_MIN, INT32_MAX));
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE ClonePMsg(void* pSourcePMsg, void** ppCopyPMsg) override {
    if (!pSourcePMsg || !ppCopyPMsg) return E_POINTER;
    *ppCopyPMsg = nullptr;
    DWORD cb = 0u;
    std::memcpy(&cb, pSourcePMsg, sizeof(DWORD));
    if (cb < sizeof(DWORD) || cb > 65536u) return E_INVALIDARG;
    void* copy = CoTaskMemAlloc(cb);
    if (!copy) return E_OUTOFMEMORY;
    std::memcpy(copy, pSourcePMsg, cb);
    *ppCopyPMsg = copy;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetParamEx(REFGUID, DWORD, DWORD, DWORD, void*, int32_t*,
                                       void*) override {
    return kDmusErrNotFound;
  }

private:
  struct SeqThreadCtx {
    DxcaPerformance* self = nullptr;
    DmusSegmentData segData{};
    std::shared_ptr<std::atomic<bool>> stopFlag{};
  };

  static DWORD WINAPI sequencerEntry(LPVOID param) {
    auto* ctx = static_cast<SeqThreadCtx*>(param);
    if (ctx && ctx->self) {
      ctx->self->sequencerLoop(ctx->segData, ctx->stopFlag);
    }
    delete ctx;
    return 0u;
  }

  void reapFinishedSecondaryLocked() {
    if (waveVoiceActive_ && waveVoiceId_ != 0u && activeState_ && activeState_->isPlaying()) {
      if (const DxcaSharedCursorSlot* slot = winedxca_get_cursor_slot(waveVoiceId_)) {
        DxcaSharedCursorSlot snap{};
        (void)dxcaReadCursorSlotConsistent(slot, &snap);
        if (snap.notifyEpoch >= wavePlaySeq_ && snap.voiceState == DXCA_VOICE_STOPPED) {
          activeState_->setPlaying(false);
          waveVoiceActive_ = false;
        }
      }
    }
    for (auto it = secondaryStates_.begin(); it != secondaryStates_.end();) {
      DxcaSegmentState* st = *it;
      if (!st || !st->isPlaying()) {
        if (st) {
          if (st->slotOwned()) {
            releaseDmusVoiceSlot(st->slotIdx(), true);
            st->clearSlotOwned();
          }
          st->Release();
        }
        it = secondaryStates_.erase(it);
        continue;
      }
      if (st->voiceId() != 0u) {
        if (const DxcaSharedCursorSlot* slot = winedxca_get_cursor_slot(st->voiceId())) {
          DxcaSharedCursorSlot snap{};
          (void)dxcaReadCursorSlotConsistent(slot, &snap);
          if (snap.notifyEpoch >= st->playSeq() && snap.voiceState == DXCA_VOICE_STOPPED) {
            winedxca_submit_packet(DXCA_CMD_VOICE_DELETE, st->voiceId(), nullptr, 0u, 1, nullptr);
            DxcaCmdBufferDeletePayload delBuf{st->bufferId(), 0u};
            winedxca_submit_packet(DXCA_CMD_BUFFER_DELETE, 0u, &delBuf, sizeof(delBuf), 1, nullptr);
            if (st->slotOwned()) {
              releaseDmusVoiceSlot(st->slotIdx(), true);
              st->clearSlotOwned();
            }
            st->setPlaying(false);
            st->Release();
            it = secondaryStates_.erase(it);
            continue;
          }
        }
      }
      ++it;
    }
  }

  void stopSequencerThreadLocked() {
    HANDLE th = nullptr;
    std::shared_ptr<std::atomic<bool>> flag;
    EnterCriticalSection(&cs_);
    th = seqThread_;
    seqThread_ = nullptr;
    flag = std::move(seqStopFlag_);
    if (flag) {
      flag->store(true, std::memory_order_release);
    }
    LeaveCriticalSection(&cs_);
    if (th) {
      WaitForSingleObject(th, INFINITE);
      CloseHandle(th);
    }
  }

  void stopSequencerThread() {
    EnterCriticalSection(&seqStartCs_);
    stopSequencerThreadLocked();
    LeaveCriticalSection(&seqStartCs_);
  }

  void sequencerLoop(const DmusSegmentData& segData,
                     const std::shared_ptr<std::atomic<bool>>& stopFlag) {
    (void)winedxca_set_thread_qos(DXCA_THREAD_QOS_USER_INTERACTIVE, 0, 2000u);
    DmusTimelinePlayer player;
    player.load(&segData, segData.repeats);

    LARGE_INTEGER freq{}, prev{};
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&prev);
    double accumUs = 0.0;

    while ((!stopFlag || !stopFlag->load(std::memory_order_acquire)) && !player.isFinished()) {
      LARGE_INTEGER now{};
      QueryPerformanceCounter(&now);
      if (freq.QuadPart > 0 && now.QuadPart > prev.QuadPart) {
        const double deltaWallUs = (static_cast<double>(now.QuadPart - prev.QuadPart) * 1000000.0) /
                                   static_cast<double>(freq.QuadPart);
        const float scale = masterTempoScale_.load(std::memory_order_acquire);
        accumUs += deltaWallUs * static_cast<double>(scale);
      }
      prev = now;
      const uint64_t elapsedUs = static_cast<uint64_t>(accumUs);
      player.advanceTo(elapsedUs, [](const DmusMidiEvent& ev) {
        if (!ev.sysEx.empty()) {
          (void)winedxca_midi_command(DXCA_MIDI_ACT_SYSEX, 0u, ev.sysEx.data(),
                                      static_cast<uint32_t>(ev.sysEx.size()), nullptr);
        } else if (ev.shortMsg != 0u) {
          (void)winedxca_midi_command(DXCA_MIDI_ACT_SHORT_MSG, ev.shortMsg, nullptr, 0u, nullptr);
        }
      });
      if (!player.isFinished()) {
        Sleep(2u);
      }
    }
    EnterCriticalSection(&cs_);
    if (activeState_) {
      activeState_->setPlaying(false);
    }
    LeaveCriticalSection(&cs_);
    (void)winedxca_set_thread_qos(DXCA_THREAD_QOS_DEFAULT, 0, 0u);
  }

  LONG refCount_ = 1;
  CRITICAL_SECTION seqStartCs_{};
  CRITICAL_SECTION cs_{};
  bool initialized_ = false;
  bool sessionOpen_ = false;
  bool waveVoiceActive_ = false;
  uint32_t primarySlot_ = 0u;
  bool primarySlotOwned_ = false;
  uint32_t waveVoiceId_ = kDmusVoiceBase;
  uint32_t waveBufferId_ = kDmusBufferBase;
  uint32_t wavePlaySeq_ = 0u;
  int32_t masterVolMb_ = 0;
  float masterVolLinear_ = 1.0f;
  std::atomic<float> masterTempoScale_{1.0f};
  DxcaAudioPath* defaultPath_ = nullptr;
  DxcaSegmentState* activeState_ = nullptr;
  std::vector<DxcaSegmentState*> secondaryStates_{};
  uint32_t nextSecondarySlot_ = 0u;
  DmusSegmentData activeSegData_{};
  std::shared_ptr<std::atomic<bool>> seqStopFlag_{};
  HANDLE seqThread_ = nullptr;
};

HRESULT createDmusPerformanceObject(IUnknown** out) {
  *out = new (std::nothrow) DxcaPerformance();
  return *out ? S_OK : E_OUTOFMEMORY;
}

}  // namespace dxca::dmusic::com
