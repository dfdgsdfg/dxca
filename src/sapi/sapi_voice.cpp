// SPDX-License-Identifier: LGPL-2.1-or-later
// Layer 2: SAPI SpVoice implementation and SpObjectToken::CreateInstance.
#include "generated/peripheral_guards.generated.hpp"
#include "generated/peripheral_sem.generated.hpp"
#include "protocol/com_lifecycle.hpp"
#include "sapi_voice.hpp"
#include "sapi_tokens.hpp"

namespace dxca::sapi::com {

// ============================================================================
// SpVoice
// ============================================================================

class SpVoice final : public ISpVoiceCom {
public:
  SpVoice() {
    InitializeCriticalSection(&cs_);
    gActiveObjects.fetch_add(1, std::memory_order_relaxed);
    {
      auto& pool = globalSapiVoicePool();
      dxca::protocol::ScopedHierarchicalLock lock(pool.mu, dxca::protocol::LockLevel::Xapo);
      for (uint32_t i = 0u; i < kSapiVoiceCount; ++i) {
        if (!pool.inUse[i]) {
          pool.inUse[i] = true;
          voiceSlotIdx_ = i;
          ownsVoiceSlot_ = true;
          break;
        }
      }
      voiceId_ = dxca::generated::id_space::slotLeaseId(ownsVoiceSlot_, voiceSlotIdx_,
                                                        kSapiVoiceBase, kSapiVoiceCount);
      bufferSliceBase_ =
          ownsVoiceSlot_ ? (kSapiBufferBase + voiceSlotIdx_ * kSapiBuffersPerVoice) : 0u;
    }
    completeEvent_ = CreateEventW(nullptr, TRUE, TRUE, nullptr);
    notifyEvent_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    workEvent_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);

    char cfgVoice[128] = {};
    if (winedxca_get_tts_voice(cfgVoice, sizeof(cfgVoice)) != 0) {
      selectedVoiceUtf8_ = cfgVoice;
    }
    workerThread_ = CreateThread(nullptr, 0u, &SpVoice::workerEntry, this, 0u, nullptr);
  }

  ~SpVoice() {
    EnterCriticalSection(&cs_);
    shutdown_ = true;
    queue_.purgeAll();
    LeaveCriticalSection(&cs_);

    if (workEvent_) {
      SetEvent(workEvent_);
    }
    if (workerThread_) {
      WaitForSingleObject(workerThread_, INFINITE);
      CloseHandle(workerThread_);
      workerThread_ = nullptr;
    }

    EnterCriticalSection(&cs_);
    if (sessionOpen_) {
      if (voiceId_ != 0u) {
        winedxca_submit_packet(DXCA_CMD_VOICE_STOP, voiceId_, nullptr, 0u, 1, nullptr);
        winedxca_submit_packet(DXCA_CMD_VOICE_DELETE, voiceId_, nullptr, 0u, 1, nullptr);
      }
      if (bufferSliceBase_ != 0u) {
        const uint32_t usedBufs = std::min<uint32_t>(bufferCursor_, kSapiBuffersPerVoice);
        for (uint32_t i = 0u; i < usedBufs; ++i) {
          DxcaCmdBufferDeletePayload delBuf{bufferSliceBase_ + i, 0u};
          winedxca_submit_packet(DXCA_CMD_BUFFER_DELETE, 0u, &delBuf, sizeof(delBuf), 1, nullptr);
        }
      }
      winedxca_flush_sync();
      winedxca_session_close();
      sessionOpen_ = false;
    }
    if (outputStream_) {
      outputStream_->Release();
      outputStream_ = nullptr;
    }
    if (outputToken_) {
      outputToken_->Release();
      outputToken_ = nullptr;
    }
    if (selectedVoiceToken_) {
      selectedVoiceToken_->Release();
      selectedVoiceToken_ = nullptr;
    }
    LeaveCriticalSection(&cs_);

    releaseSapiVoiceSlot(voiceSlotIdx_, ownsVoiceSlot_);
    if (completeEvent_) CloseHandle(completeEvent_);
    if (notifyEvent_) CloseHandle(notifyEvent_);
    if (workEvent_) CloseHandle(workEvent_);
    DeleteCriticalSection(&cs_);
    gActiveObjects.fetch_sub(1, std::memory_order_relaxed);
  }

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    *ppv = nullptr;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, kIidISpVoice) ||
        IsEqualGUID(riid, kIidISpEventSource) || IsEqualGUID(riid, kIidISpNotifySource)) {
      *ppv = static_cast<ISpVoiceCom*>(this);
      AddRef();
      return S_OK;
    }
    return E_NOINTERFACE;
  }
  ULONG STDMETHODCALLTYPE AddRef() override { return static_cast<ULONG>(ref_.addRef()); }
  static DWORD WINAPI reapSelfProc(LPVOID p) {
    delete static_cast<SpVoice*>(p);
    return 0u;
  }

  ULONG STDMETHODCALLTYPE Release() override {
    const int32_t next = ref_.release();
    if (next == 0) {
      if (destroyClaimed_.exchange(true, std::memory_order_acq_rel)) {
        return 0u;
      }
      const DWORD workerTid = workerThreadId_.load(std::memory_order_acquire);
      if (workerTid != 0u && workerTid == GetCurrentThreadId()) {
        // Final Release from inside a SAPI notification callback on workerThread_: pin the DLL
        // and hand off deletion to a helper thread so ~SpVoice joins workerThread_ without
        // self-joining. Never fall back to delete this on workerThread_.
        EnterCriticalSection(&cs_);
        shutdown_ = true;
        LeaveCriticalSection(&cs_);
        if (workEvent_) {
          SetEvent(workEvent_);
        }
        HMODULE pinnedMod = nullptr;
        (void)GetModuleHandleExW(
            GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
            reinterpret_cast<LPCWSTR>(&SpVoice::reapSelfProc), &pinnedMod);
        HANDLE reaper = CreateThread(nullptr, 0u, &SpVoice::reapSelfProc, this, 0u, nullptr);
        if (reaper) {
          CloseHandle(reaper);
        }
        return 0u;
      }
      delete this;
    }
    return static_cast<ULONG>(next);
  }

  // ISpNotifySource (each setter clears prior mutually exclusive notify modes).
  HRESULT STDMETHODCALLTYPE SetNotifySink(void*) override {
    dxca::protocol::ScopedHierarchicalLock cbLock(notifyCbMu_, dxca::protocol::LockLevel::Callback,
                                                  std::defer_lock);
    if (notifyDispatchTid_.load(std::memory_order_acquire) != GetCurrentThreadId()) {
      cbLock.lock();
    }
    dxca::protocol::ScopedHierarchicalCs voiceLock(&cs_, dxca::protocol::LockLevel::Voice);
    ++notifyRegGen_;
    notifyHwnd_ = nullptr;
    notifyFn_ = nullptr;
    notifyIf_ = nullptr;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE SetNotifyWindowMessage(HWND hWnd, UINT Msg, WPARAM wParam,
                                                   LPARAM lParam) override {
    dxca::protocol::ScopedHierarchicalLock cbLock(notifyCbMu_, dxca::protocol::LockLevel::Callback,
                                                  std::defer_lock);
    if (notifyDispatchTid_.load(std::memory_order_acquire) != GetCurrentThreadId()) {
      cbLock.lock();
    }
    dxca::protocol::ScopedHierarchicalCs voiceLock(&cs_, dxca::protocol::LockLevel::Voice);
    ++notifyRegGen_;
    notifyFn_ = nullptr;
    notifyIf_ = nullptr;
    notifyHwnd_ = hWnd;
    notifyMsg_ = Msg;
    notifyWParam_ = wParam;
    notifyLParam_ = lParam;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE SetNotifyCallbackFunction(void* pfnCallback, WPARAM wParam,
                                                      LPARAM lParam) override {
    dxca::protocol::ScopedHierarchicalLock cbLock(notifyCbMu_, dxca::protocol::LockLevel::Callback,
                                                  std::defer_lock);
    if (notifyDispatchTid_.load(std::memory_order_acquire) != GetCurrentThreadId()) {
      cbLock.lock();
    }
    dxca::protocol::ScopedHierarchicalCs voiceLock(&cs_, dxca::protocol::LockLevel::Voice);
    ++notifyRegGen_;
    notifyHwnd_ = nullptr;
    notifyIf_ = nullptr;
    notifyFn_ = reinterpret_cast<void(WINAPI*)(WPARAM, LPARAM)>(pfnCallback);
    notifyCbWParam_ = wParam;
    notifyCbLParam_ = lParam;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE SetNotifyCallbackInterface(void* pSpCallback, WPARAM wParam,
                                                       LPARAM lParam) override {
    dxca::protocol::ScopedHierarchicalLock cbLock(notifyCbMu_, dxca::protocol::LockLevel::Callback,
                                                  std::defer_lock);
    if (notifyDispatchTid_.load(std::memory_order_acquire) != GetCurrentThreadId()) {
      cbLock.lock();
    }
    dxca::protocol::ScopedHierarchicalCs voiceLock(&cs_, dxca::protocol::LockLevel::Voice);
    ++notifyRegGen_;
    notifyHwnd_ = nullptr;
    notifyFn_ = nullptr;
    notifyIf_ = pSpCallback;
    notifyIfWParam_ = wParam;
    notifyIfLParam_ = lParam;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE SetNotifyWin32Event() override {
    dxca::protocol::ScopedHierarchicalLock cbLock(notifyCbMu_, dxca::protocol::LockLevel::Callback,
                                                  std::defer_lock);
    if (notifyDispatchTid_.load(std::memory_order_acquire) != GetCurrentThreadId()) {
      cbLock.lock();
    }
    dxca::protocol::ScopedHierarchicalCs voiceLock(&cs_, dxca::protocol::LockLevel::Voice);
    ++notifyRegGen_;
    notifyHwnd_ = nullptr;
    notifyFn_ = nullptr;
    notifyIf_ = nullptr;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE WaitForNotifyEvent(DWORD dwMilliseconds) override {
    if (!notifyEvent_) return E_FAIL;
    return (WaitForSingleObject(notifyEvent_, dwMilliseconds) == WAIT_OBJECT_0) ? S_OK : S_FALSE;
  }
  HANDLE STDMETHODCALLTYPE GetNotifyEventHandle() override { return notifyEvent_; }

  // ISpEventSource
  HRESULT STDMETHODCALLTYPE SetInterest(ULONGLONG ullEventInterest,
                                        ULONGLONG ullQueuedInterest) override {
    EnterCriticalSection(&cs_);
    eventInterest_ = ullEventInterest;
    queuedInterest_ = ullQueuedInterest;
    LeaveCriticalSection(&cs_);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetEvents(ULONG ulCount, SpEventWin32* pEventArray,
                                      ULONG* pulFetched) override {
    if (!pEventArray) return E_POINTER;
    ULONG fetched = 0u;
    EnterCriticalSection(&cs_);
    const uint32_t toFetch = dxca::generated::peripheral_guards::computeSapiEventFetch(
        ulCount, static_cast<uint32_t>(events_.size()));
    for (uint32_t i = 0u; i < toFetch; ++i) {
      pEventArray[fetched++] = events_.front();
      events_.erase(events_.begin());
    }
    LeaveCriticalSection(&cs_);
    if (pulFetched) *pulFetched = fetched;
    return (fetched == ulCount) ? S_OK : S_FALSE;
  }
  HRESULT STDMETHODCALLTYPE GetInfo(void* pInfo) override {
    if (!pInfo) return E_POINTER;
    SpEventSourceInfoWin32 info{};
    EnterCriticalSection(&cs_);
    info.ullEventInterest = eventInterest_;
    info.ullQueuedInterest = queuedInterest_;
    info.ulCount = static_cast<ULONG>(events_.size());
    LeaveCriticalSection(&cs_);
    std::memcpy(pInfo, &info, sizeof(info));
    return S_OK;
  }

  // ISpVoice
  HRESULT STDMETHODCALLTYPE SetOutput(IUnknown* pUnkOutput, BOOL fAllowFormatChanges) override {
    (void)fAllowFormatChanges;
    // Acquire incoming interfaces BEFORE releasing old pointers (prevents self-assignment UAF
    // and keeps external COM QueryInterface calls outside cs_).
    IStream* newStream = nullptr;
    IUnknown* newToken = nullptr;
    if (pUnkOutput) {
      if (SUCCEEDED(
              pUnkOutput->QueryInterface(IID_IStream, reinterpret_cast<void**>(&newStream))) &&
          newStream) {
      } else if (SUCCEEDED(pUnkOutput->QueryInterface(kIidISpStreamFormat,
                                                      reinterpret_cast<void**>(&newStream))) &&
                 newStream) {
      } else {
        newToken = pUnkOutput;
        newToken->AddRef();
      }
    }
    IStream* oldStream = nullptr;
    IUnknown* oldToken = nullptr;
    EnterCriticalSection(&cs_);
    oldStream = outputStream_;
    oldToken = outputToken_;
    outputStream_ = newStream;
    outputToken_ = newToken;
    LeaveCriticalSection(&cs_);
    if (oldStream) oldStream->Release();
    if (oldToken) oldToken->Release();
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetOutputObjectToken(void** ppObjectToken) override {
    if (!ppObjectToken) return E_POINTER;
    EnterCriticalSection(&cs_);
    *ppObjectToken = outputToken_;
    if (outputToken_) outputToken_->AddRef();
    LeaveCriticalSection(&cs_);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetOutputStream(void** ppStream) override {
    if (!ppStream) return E_POINTER;
    EnterCriticalSection(&cs_);
    *ppStream = outputStream_;
    if (outputStream_) outputStream_->AddRef();
    LeaveCriticalSection(&cs_);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE Pause() override {
    EnterCriticalSection(&cs_);
    const auto st = dxca::generated::peripheral_guards::stepSapiPauseCount(pauseCount_, true);
    pauseCount_ = static_cast<uint32_t>(st.nextCount);
    if (st.emitPause && sessionOpen_ && voiceId_ != 0u) {
      winedxca_submit_packet(DXCA_CMD_VOICE_PAUSE, voiceId_, nullptr, 0u, 1, nullptr);
    }
    LeaveCriticalSection(&cs_);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE Resume() override {
    bool resumed = false;
    EnterCriticalSection(&cs_);
    const auto st = dxca::generated::peripheral_guards::stepSapiPauseCount(pauseCount_, false);
    pauseCount_ = static_cast<uint32_t>(st.nextCount);
    if (st.emitResume) {
      resumed = true;
      if (sessionOpen_ && voiceId_ != 0u && queue_.isSpeaking()) {
        winedxca_submit_packet(DXCA_CMD_VOICE_PLAY, voiceId_, nullptr, 0u, 1, nullptr);
      }
    }
    LeaveCriticalSection(&cs_);
    if (resumed && workEvent_) {
      SetEvent(workEvent_);
    }
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE SetVoice(void* pToken) override {
    ISpObjectTokenCom* newTok = nullptr;
    std::string newVoiceUtf8;
    if (pToken) {
      auto* unk = static_cast<IUnknown*>(pToken);
      if (SUCCEEDED(unk->QueryInterface(kIidISpObjectToken, reinterpret_cast<void**>(&newTok))) &&
          newTok) {
        wchar_t* idW = nullptr;
        wchar_t* nameW = nullptr;
        if (SUCCEEDED(newTok->GetStringValue(L"Id", &idW)) && idW) {
          newVoiceUtf8 = wideToUtf8(idW);
          CoTaskMemFree(idW);
        } else if (SUCCEEDED(newTok->GetStringValue(L"Name", &nameW)) && nameW) {
          newVoiceUtf8 = wideToUtf8(nameW);
          CoTaskMemFree(nameW);
        } else if (SUCCEEDED(newTok->GetStringValue(nullptr, &nameW)) && nameW) {
          newVoiceUtf8 = wideToUtf8(nameW);
          CoTaskMemFree(nameW);
        }
      }
    }
    ISpObjectTokenCom* oldTok = nullptr;
    EnterCriticalSection(&cs_);
    oldTok = selectedVoiceToken_;
    selectedVoiceToken_ = newTok;
    selectedVoiceUtf8_ = std::move(newVoiceUtf8);
    LeaveCriticalSection(&cs_);
    if (oldTok) oldTok->Release();
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetVoice(void** ppToken) override {
    if (!ppToken) return E_POINTER;
    *ppToken = nullptr;
    EnterCriticalSection(&cs_);
    if (selectedVoiceToken_) {
      selectedVoiceToken_->AddRef();
      *ppToken = selectedVoiceToken_;
      LeaveCriticalSection(&cs_);
      return S_OK;
    }
    LeaveCriticalSection(&cs_);

    auto* cat = newSpObjectTokenCategory();
    if (!cat) return E_OUTOFMEMORY;
    wchar_t* defId = nullptr;
    if (SUCCEEDED(cat->GetDefaultTokenId(&defId)) && defId) {
      void* enumRaw = nullptr;
      if (SUCCEEDED(cat->EnumTokens(nullptr, nullptr, &enumRaw)) && enumRaw) {
        auto* en = static_cast<IEnumSpObjectTokensCom*>(enumRaw);
        ULONG cnt = 0u;
        (void)en->GetCount(&cnt);
        for (ULONG i = 0u; i < cnt; ++i) {
          void* tokRaw = nullptr;
          if (SUCCEEDED(en->Item(i, &tokRaw)) && tokRaw) {
            auto* tok = static_cast<SpObjectToken*>(tokRaw);
            if (tok->tokenId() == defId || (i + 1u == cnt && !*ppToken)) {
              if (*ppToken) static_cast<ISpObjectTokenCom*>(*ppToken)->Release();
              tok->AddRef();
              *ppToken = static_cast<ISpObjectTokenCom*>(tok);
              if (tok->tokenId() == defId) {
                tok->Release();
                break;
              }
            }
            tok->Release();
          }
        }
        en->Release();
      }
      CoTaskMemFree(defId);
    }
    cat->Release();
    return (*ppToken) ? S_OK : static_cast<HRESULT>(0x8004503Au);
  }
  HRESULT STDMETHODCALLTYPE Speak(const wchar_t* pwcs, DWORD dwFlags,
                                  ULONG* pulStreamNumber) override {
    const bool purge = ((dwFlags & kSpfPurgeBeforeSpeak) != 0u);
    if (!pwcs) {
      if (purge) {
        EnterCriticalSection(&cs_);
        queue_.purgeAll();
        rawWavQueue_.clear();
        if (sessionOpen_) {
          winedxca_submit_packet(DXCA_CMD_VOICE_STOP, voiceId_, nullptr, 0u, 1, nullptr);
        }
        if (completeEvent_) SetEvent(completeEvent_);
        LeaveCriticalSection(&cs_);
        return S_OK;
      }
      return E_POINTER;
    }

    std::string utf8 = wideToUtf8(pwcs);
    if ((dwFlags & kSpfIsFilename) != 0u) {
      std::FILE* fp = _wfopen(pwcs, L"rb");
      std::string fileText;
      if (fp) {
        char buf[1024];
        while (true) {
          const size_t n = std::fread(buf, 1u, sizeof(buf), fp);
          if (n == 0u) break;
          fileText.append(buf, n);
          if (fileText.size() > 256u * 1024u) break;
        }
        std::fclose(fp);
      }
      utf8 = std::move(fileText);
    }

    EnterCriticalSection(&cs_);
    SapiParseContext ctx{};
    ctx.baseRate = rate_;
    ctx.basePitch = 0;
    ctx.baseVolume = volume_;
    std::vector<SapiSegment> segs = parseSapiMarkup(utf8, dwFlags, ctx);
    if (purge) {
      rawWavQueue_.clear();
      if (sessionOpen_) {
        winedxca_submit_packet(DXCA_CMD_VOICE_STOP, voiceId_, nullptr, 0u, 1, nullptr);
      }
    }
    const uint32_t streamNo = queue_.enqueue(std::move(segs), selectedVoiceUtf8_, purge);
    if (completeEvent_) ResetEvent(completeEvent_);
    if (pulStreamNumber) *pulStreamNumber = streamNo;
    const ULONG syncTimeout = syncSpeakTimeoutMs_;
    LeaveCriticalSection(&cs_);

    if (workEvent_) SetEvent(workEvent_);
    if ((dwFlags & kSpfAsync) == 0u) {
      (void)WaitUntilDone(syncTimeout);
    }
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE SpeakStream(IStream* pStream, DWORD dwFlags,
                                        ULONG* pulStreamNumber) override {
    if (!pStream) return E_INVALIDARG;
    std::vector<uint8_t> bytes;
    uint8_t chunk[4096];
    constexpr size_t kMaxSpeakStreamBytes = 64u * 1024u * 1024u;
    while (bytes.size() < kMaxSpeakStreamBytes) {
      ULONG got = 0u;
      const HRESULT hr = pStream->Read(chunk, sizeof(chunk), &got);
      if (got > 0u) {
        const size_t avail = kMaxSpeakStreamBytes - bytes.size();
        bytes.insert(bytes.end(), chunk, chunk + std::min<size_t>(got, avail));
      }
      if (FAILED(hr) || got == 0u) break;
    }

    if (bytes.size() >= 12u && std::memcmp(bytes.data(), "RIFF", 4u) == 0 &&
        std::memcmp(bytes.data() + 8u, "WAVE", 4u) == 0) {
      uint16_t wavTag = 1u;
      uint16_t wavCh = 1u;
      uint32_t wavRate = 22050u;
      uint16_t wavBits = 16u;
      size_t dataOff = 0u;
      size_t dataLen = 0u;
      uint64_t pos = 12u;
      while (pos + 8u <= bytes.size()) {
        uint32_t csz = 0u;
        std::memcpy(&csz, bytes.data() + pos + 4u, 4u);
        const auto step = dxca::protocol::stepRiffChunk(bytes.size(), pos, csz);
        if (!step.valid) {
          break;
        }
        if (std::memcmp(bytes.data() + pos, "fmt ", 4u) == 0 && step.bodyLen >= 16u) {
          std::memcpy(&wavTag, bytes.data() + step.bodyStart + 0u, 2u);
          std::memcpy(&wavCh, bytes.data() + step.bodyStart + 2u, 2u);
          std::memcpy(&wavRate, bytes.data() + step.bodyStart + 4u, 4u);
          std::memcpy(&wavBits, bytes.data() + step.bodyStart + 14u, 2u);
        } else if (std::memcmp(bytes.data() + pos, "data", 4u) == 0) {
          dataOff = static_cast<size_t>(step.bodyStart);
          dataLen = static_cast<size_t>(step.bodyLen);
        }
        pos = step.nextPos;
      }
      if (dataLen > 0u) {
        const uint32_t ch = std::clamp<uint32_t>(wavCh, 1u, 2u);
        const uint32_t sr = std::clamp<uint32_t>(wavRate, 8000u, 192000u);
        uint32_t dxcaFmt = (ch >= 2u) ? DXCA_FMT_STEREO16 : DXCA_FMT_MONO16;
        uint32_t bpf = ch * 2u;
        if (wavTag == 3u && wavBits == 32u) {
          dxcaFmt = (ch >= 2u) ? DXCA_FMT_STEREO_F32 : DXCA_FMT_MONO_F32;
          bpf = ch * 4u;
        } else if (wavBits == 8u) {
          dxcaFmt = (ch >= 2u) ? DXCA_FMT_STEREO8 : DXCA_FMT_MONO8;
          bpf = ch;
        }
        ULONG syncTimeout = INFINITE;
        EnterCriticalSection(&cs_);
        const bool purge = ((dwFlags & kSpfPurgeBeforeSpeak) != 0u);
        if (purge) {
          rawWavQueue_.clear();
          if (sessionOpen_ && voiceId_ != 0u) {
            winedxca_submit_packet(DXCA_CMD_VOICE_STOP, voiceId_, nullptr, 0u, 1, nullptr);
          }
        }
        if (completeEvent_) ResetEvent(completeEvent_);
        SapiSegment wavSeg{};
        wavSeg.volume = volume_;
        const uint32_t streamNo = queue_.enqueue({wavSeg}, selectedVoiceUtf8_, purge);
        {
          QueuedUtterance wavItem{};
          wavItem.streamNumber = streamNo;
          wavItem.generation = queue_.generation();
          wavItem.isRawWav = true;
          wavItem.rawWavDxcaFmt = dxcaFmt;
          wavItem.rawWavSampleRate = sr;
          wavItem.rawWavBpf = bpf;
          wavItem.rawWavBytes.assign(bytes.data() + dataOff, bytes.data() + dataOff + dataLen);
          rawWavQueue_[streamNo] = std::move(wavItem);
        }
        syncTimeout = syncSpeakTimeoutMs_;
        if (pulStreamNumber) *pulStreamNumber = streamNo;
        LeaveCriticalSection(&cs_);

        if (workEvent_) SetEvent(workEvent_);
        if ((dwFlags & kSpfAsync) == 0u) {
          (void)WaitUntilDone(syncTimeout);
        }
        return S_OK;
      }
      // Never fall through RIFF WAVE binary bytes into text-to-speech synthesis.
      return E_INVALIDARG;
    }

    // Otherwise treat stream bytes as UTF-8 text.
    const std::string text(reinterpret_cast<const char*>(bytes.data()), bytes.size());
    const std::wstring wtext = utf8ToWide(text);
    return Speak(wtext.c_str(), dwFlags, pulStreamNumber);
  }
  HRESULT STDMETHODCALLTYPE GetStatus(SpVoiceStatusWin32* pStatus,
                                      wchar_t** ppszLastBookmark) override {
    if (ppszLastBookmark) *ppszLastBookmark = nullptr;
    if (!pStatus) return E_POINTER;
    EnterCriticalSection(&cs_);
    std::memset(pStatus, 0, sizeof(*pStatus));
    pStatus->ulCurrentStream = queue_.currentStream();
    pStatus->ulLastStreamQueued = queue_.lastStreamQueued();
    pStatus->hrLastResult = lastResult_;
    pStatus->dwRunningState = dxca::generated::peripheral_guards::resolveSapiRunningState(
        pauseCount_, queue_.runningState());
    LeaveCriticalSection(&cs_);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE Skip(const wchar_t*, LONG, ULONG* pulNumSkipped) override {
    if (pulNumSkipped) *pulNumSkipped = 0u;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE SetPriority(int ePriority) override {
    priority_ = ePriority;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetPriority(int* pePriority) override {
    if (!pePriority) return E_POINTER;
    *pePriority = priority_;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE SetAlertBoundary(int eBoundary) override {
    alertBoundary_ = eBoundary;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetAlertBoundary(int* peBoundary) override {
    if (!peBoundary) return E_POINTER;
    *peBoundary = alertBoundary_;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE SetRate(LONG RateAdjust) override {
    EnterCriticalSection(&cs_);
    rate_ = static_cast<int32_t>(
        dxca::generated::peripheral_sem::sanitizeSapiVoiceParams(RateAdjust, 0, volume_).rate);
    LeaveCriticalSection(&cs_);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetRate(LONG* pRateAdjust) override {
    if (!pRateAdjust) return E_POINTER;
    EnterCriticalSection(&cs_);
    *pRateAdjust = rate_;
    LeaveCriticalSection(&cs_);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE SetVolume(USHORT usVolume) override {
    EnterCriticalSection(&cs_);
    volume_ = static_cast<uint32_t>(
        dxca::generated::peripheral_sem::sanitizeSapiVoiceParams(rate_, 0, usVolume).volume);
    LeaveCriticalSection(&cs_);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetVolume(USHORT* pusVolume) override {
    if (!pusVolume) return E_POINTER;
    EnterCriticalSection(&cs_);
    *pusVolume = static_cast<USHORT>(volume_);
    LeaveCriticalSection(&cs_);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE WaitUntilDone(ULONG msTimeout) override {
    if (!completeEvent_) return E_FAIL;
    const DWORD workerTid = workerThreadId_.load(std::memory_order_acquire);
    if (workerTid != 0u && workerTid == GetCurrentThreadId()) {
      // Called re-entrantly from inside a notification callback on the worker thread:
      // waiting on completeEvent_ would deadlock because this thread signals completion.
      EnterCriticalSection(&cs_);
      const bool idle = queue_.isIdle();
      LeaveCriticalSection(&cs_);
      return idle ? S_OK : S_FALSE;
    }
    const DWORD rc = WaitForSingleObject(completeEvent_, msTimeout);
    if (rc == WAIT_OBJECT_0) {
      return S_OK;
    }
    return S_FALSE;
  }
  HRESULT STDMETHODCALLTYPE SetSyncSpeakTimeout(ULONG msTimeout) override {
    EnterCriticalSection(&cs_);
    syncSpeakTimeoutMs_ = msTimeout;
    LeaveCriticalSection(&cs_);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetSyncSpeakTimeout(ULONG* pmsTimeout) override {
    if (!pmsTimeout) return E_POINTER;
    EnterCriticalSection(&cs_);
    *pmsTimeout = syncSpeakTimeoutMs_;
    LeaveCriticalSection(&cs_);
    return S_OK;
  }
  HANDLE STDMETHODCALLTYPE SpeakCompleteEvent() override { return completeEvent_; }
  HRESULT STDMETHODCALLTYPE IsUISupported(const wchar_t*, void*, ULONG,
                                          BOOL* pfSupported) override {
    if (!pfSupported) return E_POINTER;
    *pfSupported = FALSE;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE DisplayUI(HWND, const wchar_t*, const wchar_t* pszTypeOfUI, void*,
                                      ULONG) override {
    if (!pszTypeOfUI) return E_POINTER;
    return S_OK;
  }

private:
  bool ensureSessionLocked() {
    if (sessionOpen_) return true;
    sessionOpen_ = (winedxca_session_open() != 0);
    return sessionOpen_;
  }

  uint32_t allocBufferIdLocked() {
    const uint32_t id = bufferSliceBase_ + (bufferCursor_ % kSapiBuffersPerVoice);
    ++bufferCursor_;
    return id;
  }

  struct PendingNotify {
    void(WINAPI* fn)(WPARAM, LPARAM) = nullptr;
    WPARAM fnW = 0u;
    LPARAM fnL = 0;
    void* iface = nullptr;
    WPARAM ifW = 0u;
    LPARAM ifL = 0;
    uint64_t regGen = 0u;
  };

  PendingNotify pushEventLocked(uint16_t eventId, uint32_t streamNum) {
    PendingNotify out{};
    const ULONGLONG mask = (1ull << eventId);
    if ((queuedInterest_ & mask) != 0ull) {
      SpEventWin32 ev{};
      ev.eEventId = eventId;
      ev.ulStreamNum = streamNum;
      if (dxca::generated::peripheral_guards::canPushSapiEvent(
              static_cast<uint32_t>(events_.size()), 256u)) {
        events_.push_back(ev);
      }
    }
    if ((eventInterest_ & mask) != 0ull) {
      if (notifyEvent_) {
        SetEvent(notifyEvent_);
      }
      if (notifyHwnd_) {
        PostMessageW(notifyHwnd_, notifyMsg_, notifyWParam_, notifyLParam_);
      }
      out.fn = notifyFn_;
      out.fnW = notifyCbWParam_;
      out.fnL = notifyCbLParam_;
      out.iface = notifyIf_;
      out.ifW = notifyIfWParam_;
      out.ifL = notifyIfLParam_;
      out.regGen = notifyRegGen_;
    }
    return out;
  }

  void dispatchPendingNotify(const PendingNotify& pn) {
    if (!pn.fn && !pn.iface) {
      return;
    }
    if (!ref_.tryAddRef()) {
      return;
    }
    {
      dxca::protocol::ScopedHierarchicalLock cbLock(notifyCbMu_,
                                                    dxca::protocol::LockLevel::Callback);
      notifyDispatchTid_.store(GetCurrentThreadId(), std::memory_order_release);
      bool fnStillValid = false;
      bool ifStillValid = false;
      {
        dxca::protocol::ScopedHierarchicalCs voiceLock(&cs_, dxca::protocol::LockLevel::Voice);
        const bool genMatch = !shutdown_ && (pn.regGen == notifyRegGen_);
        fnStillValid = genMatch && (pn.fn != nullptr && pn.fn == notifyFn_);
        ifStillValid = genMatch && (pn.iface != nullptr && pn.iface == notifyIf_);
      }
      if (fnStillValid) {
        pn.fn(pn.fnW, pn.fnL);
      }
      if (ifStillValid) {
        struct MinSpNotifyCb {
          virtual HRESULT STDMETHODCALLTYPE NotifyCallback(WPARAM, LPARAM) = 0;
        };
        (void)static_cast<MinSpNotifyCb*>(pn.iface)->NotifyCallback(pn.ifW, pn.ifL);
      }
      notifyDispatchTid_.store(0u, std::memory_order_release);
    }
    Release();
  }

  static DWORD WINAPI workerEntry(LPVOID param) {
    auto* self = static_cast<SpVoice*>(param);
    self->workerThreadId_.store(GetCurrentThreadId(), std::memory_order_release);
    self->workerLoop();
    return 0u;
  }

  void workerLoop() {
    std::vector<uint8_t> pcmBuf(4u * 1024u * 1024u);
    while (true) {
      QueuedUtterance utt{};
      QueuedUtterance rawWav{};
      bool hasRawWav = false;
      bool hasItem = false;
      bool stopNow = false;
      PendingNotify startNotify{};
      EnterCriticalSection(&cs_);
      if (shutdown_) {
        stopNow = true;
      } else if (pauseCount_ == 0u && queue_.popNext(utt)) {
        hasItem = true;
        auto wit = rawWavQueue_.find(utt.streamNumber);
        if (wit != rawWavQueue_.end()) {
          rawWav = std::move(wit->second);
          rawWavQueue_.erase(wit);
          hasRawWav = true;
        }
        startNotify = pushEventLocked(kSpeiStartInputStream, utt.streamNumber);
      } else if (queue_.isIdle() && completeEvent_) {
        SetEvent(completeEvent_);
      }
      LeaveCriticalSection(&cs_);
      if (hasItem) {
        dispatchPendingNotify(startNotify);
      }

      if (stopNow) {
        break;
      }
      if (!hasItem) {
        WaitForSingleObject(workEvent_, 25u);
        continue;
      }

      HRESULT uttHr = S_OK;
      if (hasRawWav && !rawWav.rawWavBytes.empty()) {
        const uint32_t sr = rawWav.rawWavSampleRate;
        const uint32_t fmt = rawWav.rawWavDxcaFmt;
        const uint32_t frameBytes = std::max<uint32_t>(rawWav.rawWavBpf, 1u);
        const uint64_t rawDurMs = (static_cast<uint64_t>(rawWav.rawWavBytes.size()) * 1000ull) /
                                  std::max<uint64_t>(1ull, static_cast<uint64_t>(sr) * frameBytes);
        const uint32_t durationMs =
            static_cast<uint32_t>(std::clamp<uint64_t>(rawDurMs, 30ull, 3600000ull));
        EnterCriticalSection(&cs_);
        const bool abortPlay = shutdown_ || (queue_.generation() != utt.generation);
        IStream* rawOutStream = outputStream_;
        if (rawOutStream) rawOutStream->AddRef();
        LeaveCriticalSection(&cs_);
        if (!abortPlay && rawOutStream) {
          ULONG written = 0u;
          const HRESULT whr = rawOutStream->Write(
              rawWav.rawWavBytes.data(), static_cast<ULONG>(rawWav.rawWavBytes.size()), &written);
          rawOutStream->Release();
          if (FAILED(whr)) uttHr = whr;
        } else {
          if (rawOutStream) rawOutStream->Release();
          EnterCriticalSection(&cs_);
          const bool abortSpeaker = shutdown_ || (queue_.generation() != utt.generation);
          bool playStarted = false;
          if (!abortSpeaker && voiceId_ != 0u && bufferSliceBase_ != 0u && ensureSessionLocked()) {
            const uint32_t bid = allocBufferIdLocked();
            winedxca_submit_packet(DXCA_CMD_VOICE_CREATE, voiceId_, nullptr, 0u, 1, nullptr);
            if (winedxca_upload_buffer_sync(bid, fmt, sr, rawWav.rawWavBytes.data(),
                                            static_cast<uint32_t>(rawWav.rawWavBytes.size()))) {
              DxcaCmdVoiceBufferPayload vb{bid, 0u, 0u, 0u, 0u, 0u};
              winedxca_submit_packet(DXCA_CMD_VOICE_SET_BUFFER, voiceId_, &vb, sizeof(vb), 0,
                                     nullptr);
              DxcaCmdVoiceParamsPayload vp{};
              vp.gain = static_cast<float>(
                            dxca::generated::peripheral_sem::sapiVolumeToGainMilli(volume_)) *
                        0.001f;
              vp.pitch = 1.0f;
              vp.looping = 0u;
              vp.sourceRelative = 1u;
              vp.paramMask = DXCA_VPARAM_GAIN | DXCA_VPARAM_PITCH | DXCA_VPARAM_LOOPING |
                             DXCA_VPARAM_SOURCE_REL;
              winedxca_submit_packet(DXCA_CMD_VOICE_SET_PARAMS, voiceId_, &vp, sizeof(vp), 0,
                                     nullptr);
              winedxca_submit_packet(DXCA_CMD_VOICE_PLAY, voiceId_, nullptr, 0u, 1, nullptr);
              winedxca_flush_sync();
              playStarted = true;
            }
          }
          LeaveCriticalSection(&cs_);
          if (playStarted) {
            DWORD lastTick = GetTickCount();
            DWORD activeElapsedMs = 0u;
            const DWORD deadlineMs = durationMs + 500u;
            bool sawPlaying = false;
            while (true) {
              EnterCriticalSection(&cs_);
              const bool stopWait = shutdown_ || (queue_.generation() != utt.generation);
              const bool isPaused = (pauseCount_ > 0u);
              LeaveCriticalSection(&cs_);
              if (stopWait) break;
              const DWORD nowTick = GetTickCount();
              if (!isPaused) activeElapsedMs += (nowTick - lastTick);
              lastTick = nowTick;
              if (!isPaused) {
                const DxcaSharedCursorSlot* slot = winedxca_get_cursor_slot(voiceId_);
                if (slot) {
                  DxcaSharedCursorSlot snap{};
                  (void)dxcaReadCursorSlotConsistent(slot, &snap);
                  if (snap.voiceState == DXCA_VOICE_PLAYING)
                    sawPlaying = true;
                  else if (snap.voiceState == DXCA_VOICE_STOPPED && sawPlaying)
                    break;
                }
                if (activeElapsedMs >= deadlineMs) break;
              }
              Sleep(15u);
            }
          }
        }
      } else
        for (const auto& seg : utt.segments) {
          EnterCriticalSection(&cs_);
          const bool aborted = shutdown_ || (queue_.generation() != utt.generation);
          IStream* outStream = outputStream_;
          if (outStream) outStream->AddRef();
          LeaveCriticalSection(&cs_);
          if (aborted) {
            if (outStream) outStream->Release();
            break;
          }

          if (seg.isSilence) {
            if (outStream) {
              const size_t silentSamples = (static_cast<size_t>(seg.silenceMs) * 22050u) / 1000u;
              std::vector<int16_t> zeros(silentSamples, 0);
              ULONG written = 0u;
              (void)outStream->Write(zeros.data(),
                                     static_cast<ULONG>(zeros.size() * sizeof(int16_t)), &written);
              outStream->Release();
            } else {
              const DWORD chunks = std::max<DWORD>(1u, seg.silenceMs / 25u);
              for (DWORD c = 0u; c < chunks;) {
                EnterCriticalSection(&cs_);
                const bool abortSil = shutdown_ || (queue_.generation() != utt.generation);
                const bool silPaused = (pauseCount_ > 0u);
                LeaveCriticalSection(&cs_);
                if (abortSil) break;
                Sleep(25u);
                if (!silPaused) ++c;
              }
            }
            continue;
          }

          DxcaTtsCommandDesc cmd{};
          cmd.action = DXCA_TTS_ACT_SYNTHESIZE;
          cmd.flags = 0x4u;  // Use configured ttsBackend.
          cmd.rate = seg.rate;
          cmd.pitch = seg.pitch;
          cmd.volume = seg.volume;
          cmd.peTextAddr = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(seg.textUtf8.data()));
          cmd.textBytes = static_cast<uint32_t>(seg.textUtf8.size());
          if (!utt.voiceNameOrId.empty()) {
            cmd.peVoiceAddr =
                static_cast<uint64_t>(reinterpret_cast<uintptr_t>(utt.voiceNameOrId.data()));
            cmd.voiceBytes = static_cast<uint32_t>(utt.voiceNameOrId.size());
          }
          cmd.peOutAddr = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(pcmBuf.data()));
          cmd.outCapacityBytes = static_cast<uint32_t>(pcmBuf.size());

          int32_t synthOk = winedxca_tts_command(&cmd);
          if (!synthOk && cmd.outBytes > pcmBuf.size() && cmd.outBytes <= 32u * 1024u * 1024u) {
            pcmBuf.resize(cmd.outBytes);
            cmd.peOutAddr = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(pcmBuf.data()));
            cmd.outCapacityBytes = static_cast<uint32_t>(pcmBuf.size());
            synthOk = winedxca_tts_command(&cmd);
          }

          if (!synthOk || cmd.outBytes == 0u) {
            if (outStream) outStream->Release();
            uttHr = E_FAIL;
            continue;
          }

          if (outStream) {
            ULONG written = 0u;
            const HRESULT whr = outStream->Write(pcmBuf.data(), cmd.outBytes, &written);
            outStream->Release();
            if (FAILED(whr)) uttHr = whr;
            continue;
          }

          // Speaker playback via MixerRt voice slot.
          const uint32_t sr = (cmd.outSampleRate >= 8000u) ? cmd.outSampleRate : 22050u;
          const uint32_t fmt = (cmd.outChannels >= 2u) ? DXCA_FMT_STEREO16 : DXCA_FMT_MONO16;
          const uint32_t frameBytes = (cmd.outChannels >= 2u) ? 4u : 2u;
          const uint64_t synthDurMs =
              (static_cast<uint64_t>(cmd.outBytes) * 1000ull) /
              std::max<uint64_t>(1ull, static_cast<uint64_t>(sr) * frameBytes);
          const uint32_t durationMs =
              static_cast<uint32_t>(std::clamp<uint64_t>(synthDurMs, 30ull, 3600000ull));

          while (true) {
            EnterCriticalSection(&cs_);
            const bool pauseWait =
                !shutdown_ && (queue_.generation() == utt.generation) && (pauseCount_ > 0u);
            LeaveCriticalSection(&cs_);
            if (!pauseWait) break;
            Sleep(15u);
          }

          EnterCriticalSection(&cs_);
          const bool abortPlay = shutdown_ || (queue_.generation() != utt.generation);
          bool playStarted = false;
          if (!abortPlay && voiceId_ != 0u && bufferSliceBase_ != 0u && ensureSessionLocked()) {
            const uint32_t bid = allocBufferIdLocked();
            winedxca_submit_packet(DXCA_CMD_VOICE_CREATE, voiceId_, nullptr, 0u, 1, nullptr);
            if (winedxca_upload_buffer_sync(bid, fmt, sr, pcmBuf.data(), cmd.outBytes)) {
              DxcaCmdVoiceBufferPayload vb{bid, 0u, 0u, 0u, 0u, 0u};
              winedxca_submit_packet(DXCA_CMD_VOICE_SET_BUFFER, voiceId_, &vb, sizeof(vb), 0,
                                     nullptr);
              DxcaCmdVoiceParamsPayload vp{};
              float ttsGain = 1.0f;
              if (const DxcaRuntimeConfig* cfg = winedxca_get_config()) {
                if (cfg->ttsGainCentiDb != 0) {
                  ttsGain =
                      std::clamp(std::pow(10.0f, static_cast<float>(cfg->ttsGainCentiDb) / 2000.0f),
                                 0.001f, 4.0f);
                }
              }
              vp.gain = ttsGain;
              vp.pitch = 1.0f;
              vp.looping = 0u;
              vp.sourceRelative = 1u;
              vp.paramMask = DXCA_VPARAM_GAIN | DXCA_VPARAM_PITCH | DXCA_VPARAM_LOOPING |
                             DXCA_VPARAM_SOURCE_REL;
              winedxca_submit_packet(DXCA_CMD_VOICE_SET_PARAMS, voiceId_, &vp, sizeof(vp), 0,
                                     nullptr);
              winedxca_submit_packet(DXCA_CMD_VOICE_PLAY, voiceId_, nullptr, 0u, 1, nullptr);
              winedxca_flush_sync();
              playStarted = true;
            }
          }
          LeaveCriticalSection(&cs_);

          if (playStarted) {
            DWORD lastTick = GetTickCount();
            DWORD activeElapsedMs = 0u;
            const DWORD deadlineMs = durationMs + 500u;
            bool sawPlaying = false;
            while (true) {
              EnterCriticalSection(&cs_);
              const bool stopWait = shutdown_ || (queue_.generation() != utt.generation);
              const bool isPaused = (pauseCount_ > 0u);
              LeaveCriticalSection(&cs_);
              if (stopWait) {
                break;
              }
              const DWORD nowTick = GetTickCount();
              if (!isPaused) {
                activeElapsedMs += (nowTick - lastTick);
              }
              lastTick = nowTick;
              if (!isPaused) {
                const DxcaSharedCursorSlot* slot = winedxca_get_cursor_slot(voiceId_);
                if (slot) {
                  (void)__atomic_load_n(&slot->completedRenderEpoch, __ATOMIC_ACQUIRE);
                  const uint32_t st = __atomic_load_n(&slot->voiceState, __ATOMIC_RELAXED);
                  if (st == DXCA_VOICE_PLAYING) {
                    sawPlaying = true;
                  } else if (st == DXCA_VOICE_STOPPED && sawPlaying) {
                    break;
                  }
                }
                if (activeElapsedMs >= deadlineMs) {
                  break;
                }
              }
              Sleep(15u);
            }
          }
        }

      PendingNotify endNotify{};
      EnterCriticalSection(&cs_);
      lastResult_ = uttHr;
      queue_.finishCurrent(utt.streamNumber);
      endNotify = pushEventLocked(kSpeiEndInputStream, utt.streamNumber);
      LeaveCriticalSection(&cs_);
      // Deliver END callback before signaling completeEvent_ so synchronous Speak() -> Release()
      // does not race teardown against the End notification dispatch.
      dispatchPendingNotify(endNotify);
      EnterCriticalSection(&cs_);
      if (queue_.isIdle() && completeEvent_) {
        SetEvent(completeEvent_);
      }
      LeaveCriticalSection(&cs_);
    }
  }

  dxca::protocol::TryAddRefCounter ref_{1};
  std::atomic<bool> destroyClaimed_{false};
  CRITICAL_SECTION cs_;
  std::mutex notifyCbMu_{};
  SapiQueueState queue_{};
  int32_t rate_ = 0;
  uint32_t volume_ = 100u;
  int priority_ = 0;
  int alertBoundary_ = 0;
  ULONG syncSpeakTimeoutMs_ = 10000u;
  HRESULT lastResult_ = S_OK;
  ULONGLONG eventInterest_ = 0ull;
  ULONGLONG queuedInterest_ = 0ull;
  std::vector<SpEventWin32> events_;
  std::map<uint32_t, QueuedUtterance> rawWavQueue_;

  std::string selectedVoiceUtf8_;
  ISpObjectTokenCom* selectedVoiceToken_ = nullptr;
  IStream* outputStream_ = nullptr;
  IUnknown* outputToken_ = nullptr;

  bool sessionOpen_ = false;
  uint32_t voiceSlotIdx_ = 0u;
  bool ownsVoiceSlot_ = false;
  uint32_t voiceId_ = kSapiVoiceBase;
  uint32_t bufferSliceBase_ = kSapiBufferBase;
  uint32_t bufferCursor_ = 0u;
  uint32_t pauseCount_ = 0u;
  bool shutdown_ = false;

  HANDLE completeEvent_ = nullptr;
  HANDLE notifyEvent_ = nullptr;
  HWND notifyHwnd_ = nullptr;
  UINT notifyMsg_ = 0u;
  WPARAM notifyWParam_ = 0u;
  LPARAM notifyLParam_ = 0;
  void(WINAPI* notifyFn_)(WPARAM, LPARAM) = nullptr;
  WPARAM notifyCbWParam_ = 0u;
  LPARAM notifyCbLParam_ = 0;
  void* notifyIf_ = nullptr;
  WPARAM notifyIfWParam_ = 0u;
  LPARAM notifyIfLParam_ = 0;
  uint64_t notifyRegGen_ = 0u;
  std::atomic<DWORD> notifyDispatchTid_{0u};
  std::atomic<DWORD> workerThreadId_{0u};
  HANDLE workEvent_ = nullptr;
  HANDLE workerThread_ = nullptr;
};

HRESULT STDMETHODCALLTYPE SpObjectToken::CreateInstance(IUnknown* pUnkOuter, DWORD, REFIID riid,
                                                        void** ppvObject) {
  if (!ppvObject) return E_POINTER;
  *ppvObject = nullptr;
  if (pUnkOuter) return CLASS_E_NOAGGREGATION;
  if (IsEqualGUID(riid, kIidISpVoice) || IsEqualGUID(riid, kIidISpEventSource) ||
      IsEqualGUID(riid, kIidISpNotifySource) || IsEqualGUID(riid, IID_IUnknown)) {
    auto* v = new (std::nothrow) SpVoice();
    if (!v) return E_OUTOFMEMORY;
    v->SetVoice(static_cast<ISpObjectTokenCom*>(this));
    const HRESULT hr = v->QueryInterface(riid, ppvObject);
    v->Release();
    return hr;
  }
  return E_NOINTERFACE;
}

HRESULT createSpVoiceInstance(REFIID riid, void** ppv) {
  auto* obj = new (std::nothrow) SpVoice();
  if (!obj) return E_OUTOFMEMORY;
  const HRESULT hr = obj->QueryInterface(riid, ppv);
  obj->Release();
  return hr;
}

}  // namespace dxca::sapi::com
