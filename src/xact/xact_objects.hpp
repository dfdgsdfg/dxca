// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once

#include "generated/frontend_math.generated.hpp"
#include "generated/id_space.generated.hpp"
#include "generated/peripheral_guards.generated.hpp"
#include "xact_types.hpp"

namespace dxca::xact::com {

extern std::atomic<LONG> gActiveObjects;

class DxcaXactWave final : public IXact3WaveCom {
public:
  DxcaXactWave(DxcaXactEngine* engine, DxcaXactWaveBank* waveBank, uint16_t waveIndex,
               std::string waveName, WaveFormatInfo fmtInfo, uint32_t loopStart,
               uint32_t loopLength, std::vector<int16_t> pcm16, uint8_t loopCount)
      : engine_(engine),
        waveBank_(waveBank),
        waveIndex_(waveIndex),
        waveName_(std::move(waveName)),
        fmtInfo_(fmtInfo),
        loopStart_(loopStart),
        loopLength_(loopLength),
        pcm16_(std::move(pcm16)),
        channels_(std::max<uint16_t>(1u, fmtInfo.channels)),
        sampleRate_(fmtInfo.sampleRate != 0u ? fmtInfo.sampleRate : 48000u),
        loopCount_(loopCount) {}

  DxcaXactWaveBank* waveBank() const noexcept { return waveBank_; }
  uint16_t waveIndex() const noexcept { return waveIndex_; }

  HRESULT STDMETHODCALLTYPE Destroy() override;
  HRESULT STDMETHODCALLTYPE Play() override;
  HRESULT STDMETHODCALLTYPE Stop(DWORD dwFlags) override;
  HRESULT STDMETHODCALLTYPE Pause(BOOL fPause) override;
  HRESULT STDMETHODCALLTYPE GetState(DWORD* pdwState) override {
    if (!pdwState) return E_POINTER;
    *pdwState = state_;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE SetPitch(int16_t pitch) override;
  HRESULT STDMETHODCALLTYPE SetVolume(float volume) override;
  HRESULT STDMETHODCALLTYPE SetMatrixCoefficients(uint32_t srcCh, uint32_t dstCh,
                                                  float* mat) override;
  HRESULT STDMETHODCALLTYPE GetProperties(void* pProperties) override;

  void pollState();
  void evictVoiceLeaseLocked();
  uint32_t leasedVoiceId() const noexcept { return voiceId_; }
  bool isLoopingVoice() const noexcept { return loopCount_ == 255u; }
  bool isPlayingState() const noexcept { return state_ == kXactStatePlaying; }
  uint64_t playSerial() const noexcept { return playSerial_; }
  void setPlaySerial(uint64_t s) noexcept { playSerial_ = s; }
  void setAutoReclaim(bool v) noexcept { autoReclaim_ = v; }
  bool isAutoReclaim() const noexcept { return autoReclaim_; }
  bool isStopped() const noexcept { return state_ == kXactStateStopped; }
  void detachWaveBank() noexcept { waveBank_ = nullptr; }

private:
  DxcaXactEngine* engine_ = nullptr;
  DxcaXactWaveBank* waveBank_ = nullptr;
  uint16_t waveIndex_ = 0u;
  std::string waveName_{};
  WaveFormatInfo fmtInfo_{};
  uint32_t loopStart_ = 0u;
  uint32_t loopLength_ = 0u;
  std::vector<int16_t> pcm16_{};
  uint16_t channels_ = 1u;
  uint32_t sampleRate_ = 48000u;
  uint8_t loopCount_ = 0u;
  uint32_t voiceId_ = 0u;
  uint32_t playLifecycleSeq_ = 0u;
  uint64_t playSerial_ = 0u;
  float volume_ = 1.0f;
  float matrixGain_ = 1.0f;
  float pan_ = 0.0f;
  float pitchCents_ = 0.0f;
  DWORD state_ = kXactStatePrepared;
  bool autoReclaim_ = false;
};

class DxcaXactWaveBank final : public IXact3WaveBankCom {
public:
  DxcaXactWaveBank(DxcaXactEngine* engine, std::vector<uint8_t> raw, ParsedWaveBank parsed)
      : engine_(engine), raw_(std::move(raw)), parsed_(std::move(parsed)) {}

  const ParsedWaveBank& parsed() const noexcept { return parsed_; }
  const std::vector<uint8_t>& rawBytes() const noexcept { return raw_; }

  HRESULT STDMETHODCALLTYPE Destroy() override;
#if !DXCA_XACT_LEGACY20
  HRESULT STDMETHODCALLTYPE GetNumWaves(uint16_t* pnNumWaves) override {
    if (!pnNumWaves) return E_POINTER;
    *pnNumWaves = static_cast<uint16_t>(parsed_.entries.size());
    return S_OK;
  }
  uint16_t STDMETHODCALLTYPE GetWaveIndex(const char* szFriendlyName) override {
    if (!szFriendlyName) return 0xFFFFu;
    for (size_t i = 0u; i < parsed_.entries.size(); ++i) {
      if (_stricmp(parsed_.entries[i].name.c_str(), szFriendlyName) == 0) {
        return static_cast<uint16_t>(i);
      }
    }
    return 0xFFFFu;
  }
  HRESULT STDMETHODCALLTYPE GetWaveProperties(uint16_t nWaveIndex, void* pWaveProperties) override;
  HRESULT STDMETHODCALLTYPE Prepare(uint16_t nWaveIndex, DWORD, DWORD, uint8_t nLoopCount,
                                    IXact3WaveCom** ppWave) override;
  HRESULT STDMETHODCALLTYPE Play(uint16_t nWaveIndex, DWORD, DWORD, uint8_t nLoopCount,
                                 IXact3WaveCom** ppWave) override;
  HRESULT STDMETHODCALLTYPE Stop(uint16_t nWaveIndex, DWORD dwFlags) override;
#else
  HRESULT STDMETHODCALLTYPE Prepare(uint16_t nWaveIndex, DWORD, DWORD, uint8_t nLoopCount,
                                    IXact3WaveCom** ppWave);
  HRESULT STDMETHODCALLTYPE Play(uint16_t nWaveIndex, DWORD, DWORD, uint8_t nLoopCount,
                                 IXact3WaveCom** ppWave);
#endif
  HRESULT STDMETHODCALLTYPE GetState(DWORD* pdwState) override {
    if (!pdwState) return E_POINTER;
    *pdwState = kXactStatePrepared;
    return S_OK;
  }

private:
  DxcaXactEngine* engine_ = nullptr;
  std::vector<uint8_t> raw_{};
  ParsedWaveBank parsed_{};
};

class DxcaXactSoundBank;

class DxcaXactCue final : public IXact3CueCom {
public:
  DxcaXactCue(DxcaXactEngine* engine, DxcaXactSoundBank* soundBank, uint16_t cueIndex,
              ParsedCue meta)
      : engine_(engine), soundBank_(soundBank), cueIndex_(cueIndex), meta_(std::move(meta)) {}

  uint16_t cueIndex() const noexcept { return cueIndex_; }
  uint16_t category() const noexcept { return meta_.category; }
  uint32_t instanceId() const noexcept { return instanceId_; }
  void setInstanceId(uint32_t id) noexcept { instanceId_ = id; }
  DxcaXactSoundBank* soundBank() const noexcept { return soundBank_; }

  HRESULT STDMETHODCALLTYPE Play() override;
  HRESULT STDMETHODCALLTYPE Stop(DWORD dwFlags) override;
  HRESULT STDMETHODCALLTYPE GetState(DWORD* pdwState) override {
    if (!pdwState) return E_POINTER;
    *pdwState = state_;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE Destroy() override;
#if !DXCA_XACT_IS_V3
  HRESULT STDMETHODCALLTYPE GetChannelMap(void*, DWORD, DWORD* pRequiredSize) override {
    if (pRequiredSize) *pRequiredSize = 0u;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE SetChannelMap(const void*) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE GetChannelVolume(void*) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE SetChannelVolume(const void*) override { return S_OK; }
#endif
  HRESULT STDMETHODCALLTYPE SetMatrixCoefficients(uint32_t srcCh, uint32_t dstCh,
                                                  float* mat) override;
  uint16_t STDMETHODCALLTYPE GetVariableIndex(const char* szFriendlyName) override;
  HRESULT STDMETHODCALLTYPE SetVariable(uint16_t nIndex, float nValue) override;
  HRESULT STDMETHODCALLTYPE GetVariable(uint16_t nIndex, float* nValue) override;
  HRESULT STDMETHODCALLTYPE Pause(BOOL fPause) override;
#if !DXCA_XACT_LEGACY20
  HRESULT STDMETHODCALLTYPE GetProperties(XactCueInstanceProperties** ppProperties) override {
    if (!ppProperties) return E_POINTER;
    auto* props =
        static_cast<XactCueInstanceProperties*>(CoTaskMemAlloc(sizeof(XactCueInstanceProperties)));
    if (!props) {
      *ppProperties = nullptr;
      return E_OUTOFMEMORY;
    }
    std::memset(props, 0, sizeof(*props));
    std::snprintf(props->cueProperties.friendlyName, sizeof(props->cueProperties.friendlyName),
                  "%s", meta_.name.c_str());
    props->cueProperties.numVariations = static_cast<uint16_t>(meta_.variations.size());
    props->cueProperties.maxInstances = meta_.maxInstances;
    props->cueProperties.currentInstances = (state_ == kXactStatePlaying) ? 1u : 0u;
    *ppProperties = props;
    return S_OK;
  }
#endif
#if DXCA_XACT_V3_HAS_OUTPUT_VOICES
  HRESULT STDMETHODCALLTYPE SetOutputVoices(const void*) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE SetOutputVoiceMatrix(const void*, uint32_t, uint32_t,
                                                 const float*) override {
    return S_OK;
  }
#endif

  void pollState();
  void evictVoiceLeaseLocked();
  uint32_t leasedVoiceId() const noexcept { return voiceId_; }
  bool isLoopingVoice() const noexcept { return looping_; }
  bool isPlayingState() const noexcept { return state_ == kXactStatePlaying; }
  uint64_t playSerial() const noexcept { return playSerial_; }
  void setPlaySerial(uint64_t s) noexcept { playSerial_ = s; }
  void refreshVoiceParams();
  void setAutoReclaim(bool v) noexcept { autoReclaim_ = v; }
  bool isAutoReclaim() const noexcept { return autoReclaim_; }
  bool isStopped() const noexcept { return state_ == kXactStateStopped; }
  void detachSoundBank() noexcept { soundBank_ = nullptr; }

private:
  DxcaXactEngine* engine_ = nullptr;
  DxcaXactSoundBank* soundBank_ = nullptr;
  uint16_t cueIndex_ = 0u;
  ParsedCue meta_{};
  uint32_t instanceId_ = 0u;
  uint32_t voiceId_ = 0u;
  uint32_t playLifecycleSeq_ = 0u;
  uint64_t playSerial_ = 0u;
  bool looping_ = false;
  float matrixGain_ = 1.0f;
  float pan_ = 0.0f;
  std::array<float, kMaxVariables> localVars_{};
  std::array<bool, kMaxVariables> localVarSet_{};
  DWORD state_ = kXactStatePrepared;
  bool autoReclaim_ = false;
};

class DxcaXactSoundBank final : public IXact3SoundBankCom {
public:
  DxcaXactSoundBank(DxcaXactEngine* engine, ParsedSoundBank parsed)
      : engine_(engine), parsed_(std::move(parsed)) {}

  const ParsedSoundBank& parsed() const noexcept { return parsed_; }

  uint16_t STDMETHODCALLTYPE GetCueIndex(const char* szFriendlyName) override {
    if (!szFriendlyName) return 0xFFFFu;
    for (size_t i = 0u; i < parsed_.cues.size(); ++i) {
      if (_stricmp(parsed_.cues[i].name.c_str(), szFriendlyName) == 0) {
        return static_cast<uint16_t>(i);
      }
    }
    return 0xFFFFu;
  }
#if !DXCA_XACT_LEGACY20
  HRESULT STDMETHODCALLTYPE GetNumCues(uint16_t* pnNumCues) override {
    if (!pnNumCues) return E_POINTER;
    *pnNumCues = static_cast<uint16_t>(parsed_.cues.size());
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetCueProperties(uint16_t nCueIndex,
                                             XactCueProperties* pProperties) override {
    if (!pProperties) return E_POINTER;
    if (nCueIndex >= parsed_.cues.size()) return E_INVALIDARG;
    const ParsedCue& c = parsed_.cues[nCueIndex];
    std::memset(pProperties, 0, sizeof(*pProperties));
    std::snprintf(pProperties->friendlyName, sizeof(pProperties->friendlyName), "%s",
                  c.name.c_str());
    pProperties->numVariations = static_cast<uint16_t>(c.variations.size());
    pProperties->maxInstances = c.maxInstances;
    return S_OK;
  }
#endif
  HRESULT STDMETHODCALLTYPE Prepare(uint16_t nCueIndex, DWORD, LONG, IXact3CueCom** ppCue) override;
  HRESULT STDMETHODCALLTYPE Play(uint16_t nCueIndex, DWORD, LONG, IXact3CueCom** ppCue) override;
  HRESULT STDMETHODCALLTYPE Stop(uint16_t nCueIndex, DWORD dwFlags) override;
  HRESULT STDMETHODCALLTYPE Destroy() override;
  HRESULT STDMETHODCALLTYPE GetState(DWORD* pdwState) override {
    if (!pdwState) return E_POINTER;
    *pdwState = kXactStatePrepared;
    return S_OK;
  }

private:
  DxcaXactEngine* engine_ = nullptr;
  ParsedSoundBank parsed_{};
};

class DxcaXactEngine final : public IXact3EngineCom {
public:
  DxcaXactEngine() {
    InitializeCriticalSection(&cs_);
    gActiveObjects.fetch_add(1, std::memory_order_relaxed);
  }
  ~DxcaXactEngine() {
    ShutDown();
    DeleteCriticalSection(&cs_);
    gActiveObjects.fetch_sub(1, std::memory_order_relaxed);
  }

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || isKnownXactEngineIid(riid) || isKnownXactClsid(riid)) {
      *ppv = static_cast<IXact3EngineCom*>(this);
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

  HRESULT STDMETHODCALLTYPE GetRendererCount(uint16_t* pnRendererCount) override {
    if (!pnRendererCount) return E_POINTER;
    *pnRendererCount = 1u;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetRendererDetails(uint16_t nRendererIndex,
                                               XactRendererDetails* pDetails) override {
    if (!pDetails) return E_POINTER;
    if (nRendererIndex != 0u) return E_INVALIDARG;
    std::memset(pDetails, 0, sizeof(*pDetails));
    wcsncpy(pDetails->rendererID, L"dxca-auhal-0", 254u);
    wcsncpy(pDetails->displayName, L"dxca macOS CoreAudio", 254u);
    pDetails->defaultDevice = TRUE;
    return S_OK;
  }
#if !DXCA_XACT_LEGACY20
  HRESULT STDMETHODCALLTYPE GetFinalMixFormat(WAVEFORMATEXTENSIBLE* pFmt) override {
    if (!pFmt) return E_POINTER;
    static constexpr GUID kSubIeeeFloat = {
        0x00000003u, 0x0000u, 0x0010u, {0x80u, 0x00u, 0x00u, 0xaau, 0x00u, 0x38u, 0x9bu, 0x71u}};
    std::memset(pFmt, 0, sizeof(*pFmt));
    pFmt->Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE;
    pFmt->Format.nChannels = 2u;
    pFmt->Format.nSamplesPerSec = 48000u;
    pFmt->Format.wBitsPerSample = 32u;
    pFmt->Format.nBlockAlign = 8u;
    pFmt->Format.nAvgBytesPerSec = 48000u * 8u;
    pFmt->Format.cbSize = 22u;
    pFmt->Samples.wValidBitsPerSample = 32u;
    pFmt->dwChannelMask = 0x3u;  // SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT
    pFmt->SubFormat = kSubIeeeFloat;
    return S_OK;
  }
#endif

  HRESULT STDMETHODCALLTYPE Initialize(const XactRuntimeParams* pParams) override {
    EnterCriticalSection(&cs_);
    if (initialized_) {
      LeaveCriticalSection(&cs_);
      return kXactErrAlreadyInitialized;
    }
    if (!winedxca_session_open()) {
      LeaveCriticalSection(&cs_);
      return E_FAIL;
    }
    sessionOpen_ = true;
    notifyCb_ = pParams ? pParams->fnNotificationCallback : nullptr;
    categoryVolumes_.fill(1.0f);
    globalVars_.fill(0.0f);
    if (pParams && pParams->pGlobalSettingsBuffer && pParams->globalSettingsBufferSize > 0u) {
      const auto bytes =
          std::span<const uint8_t>(static_cast<const uint8_t*>(pParams->pGlobalSettingsBuffer),
                                   pParams->globalSettingsBufferSize);
      if (!parseGlobalSettings(bytes, xgs_)) {
        winedxca_session_close();
        sessionOpen_ = false;
        LeaveCriticalSection(&cs_);
        return E_FAIL;
      }
      for (size_t i = 0u; i < xgs_.categories.size() && i < kMaxCategories; ++i) {
        categoryVolumes_[i] = xactDbToLinear(xgs_.categories[i].volumeDb);
      }
      for (size_t i = 0u; i < xgs_.variables.size() && i < kMaxVariables; ++i) {
        globalVars_[i] = xgs_.variables[i].initValue;
      }
    }
    initialized_ = true;
    LeaveCriticalSection(&cs_);
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE ShutDown() override {
    EnterCriticalSection(&cs_);
    for (uint32_t i = 0u; i < kXactMaxVoices; ++i) {
      if (voiceUsed_[i]) {
        const uint32_t vid = kXactVoiceBase + i;
        winedxca_submit_packet(DXCA_CMD_VOICE_STOP, vid, nullptr, 0u, 0, nullptr);
        winedxca_submit_packet(DXCA_CMD_VOICE_DELETE, vid, nullptr, 0u, 1, nullptr);
        voiceUsed_[i] = false;
      }
    }
    if (sessionOpen_) {
      winedxca_session_close();
      sessionOpen_ = false;
    }
    for (auto* w : waves_)
      delete w;
    waves_.clear();
    for (auto* c : cues_)
      delete c;
    cues_.clear();
    for (auto* sb : soundBanks_)
      delete sb;
    soundBanks_.clear();
    for (auto* wb : waveBanks_)
      delete wb;
    waveBanks_.clear();
    for (auto& slots : categorySlots_) {
      slots.clear();
    }
    notifHooks_.clear();
    initialized_ = false;
    LeaveCriticalSection(&cs_);
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE DoWork() override {
    std::vector<QueuedNotif> pendingNotifs;
    std::vector<DxcaXactCue*> deadCues;
    std::vector<DxcaXactWave*> deadWaves;
    EnterCriticalSection(&cs_);
    ++deferNotifDepth_;
    std::vector<DxcaXactCue*> cueSnap = cues_;
    std::vector<DxcaXactWave*> waveSnap = waves_;

    for (auto* c : cueSnap) {
      if (std::find(cues_.begin(), cues_.end(), c) != cues_.end()) {
        c->pollState();
      }
    }
    for (auto* w : waveSnap) {
      if (std::find(waves_.begin(), waves_.end(), w) != waves_.end()) {
        w->pollState();
      }
    }

    // Reclaim fire-and-forget cues/waves (Play(..., nullptr)) once stopped.
    // Untrack + queue notifications now, deliver while pointers are still valid, then delete.
    for (auto it = cues_.begin(); it != cues_.end();) {
      DxcaXactCue* c = *it;
      if (c && c->isAutoReclaim() && c->isStopped()) {
        releaseCueCategorySlot(c->category(), c->instanceId());
        it = cues_.erase(it);
        emitNotification(kNotifyCueDestroyed, c->cueIndex(), c->soundBank(), nullptr, c, nullptr);
        deadCues.push_back(c);
      } else {
        ++it;
      }
    }
    for (auto it = waves_.begin(); it != waves_.end();) {
      DxcaXactWave* w = *it;
      if (w && w->isAutoReclaim() && w->isStopped()) {
        it = waves_.erase(it);
        deadWaves.push_back(w);
      } else {
        ++it;
      }
    }
    --deferNotifDepth_;
    if (deferNotifDepth_ == 0u) {
      pendingNotifs.swap(deferredNotifs_);
    }
    LeaveCriticalSection(&cs_);
    deliverQueuedNotifs(pendingNotifs);
    for (auto* c : deadCues) {
      delete c;
    }
    for (auto* w : deadWaves) {
      delete w;
    }
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE CreateSoundBank(const void* pvBuffer, DWORD dwSize, DWORD, DWORD,
                                            IXact3SoundBankCom** ppSoundBank) override {
    if (!pvBuffer || !ppSoundBank || dwSize == 0u) return E_INVALIDARG;
    ParsedSoundBank parsed{};
    if (!parseSoundBank({static_cast<const uint8_t*>(pvBuffer), dwSize}, parsed)) {
      return E_FAIL;
    }
    auto* sb = new (std::nothrow) DxcaXactSoundBank(this, std::move(parsed));
    if (!sb) return E_OUTOFMEMORY;
    EnterCriticalSection(&cs_);
    soundBanks_.push_back(sb);
    LeaveCriticalSection(&cs_);
    *ppSoundBank = sb;
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE CreateInMemoryWaveBank(const void* pvBuffer, DWORD dwSize, DWORD, DWORD,
                                                   IXact3WaveBankCom** ppWaveBank) override {
    if (!pvBuffer || !ppWaveBank || dwSize == 0u) return E_INVALIDARG;
    std::vector<uint8_t> raw(static_cast<const uint8_t*>(pvBuffer),
                             static_cast<const uint8_t*>(pvBuffer) + dwSize);
    ParsedWaveBank parsed{};
    if (!parseWaveBank(raw, parsed)) {
      return E_FAIL;
    }
    auto* wb = new (std::nothrow) DxcaXactWaveBank(this, std::move(raw), std::move(parsed));
    if (!wb) return E_OUTOFMEMORY;
    EnterCriticalSection(&cs_);
    waveBanks_.push_back(wb);
    LeaveCriticalSection(&cs_);
    emitNotification(kNotifyWaveBankPrepared, 0u, nullptr, wb, nullptr, nullptr);
    *ppWaveBank = wb;
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE CreateStreamingWaveBank(const void* pParams,
                                                    IXact3WaveBankCom** ppWaveBank) override {
    if (!ppWaveBank) return E_POINTER;
    std::vector<uint8_t> raw;
    ParsedWaveBank parsed{};
    if (pParams) {
      struct XactStreamParamsWire {
        HANDLE file;
        DWORD offset;
      };
      XactStreamParamsWire sp{};
      std::memcpy(&sp, pParams, sizeof(sp));
      if (sp.file && sp.file != INVALID_HANDLE_VALUE) {
        LARGE_INTEGER fileSz{};
        if (GetFileSizeEx(sp.file, &fileSz) && fileSz.QuadPart > static_cast<LONGLONG>(sp.offset)) {
          const uint64_t avail = static_cast<uint64_t>(fileSz.QuadPart) - sp.offset;
          const size_t readLen =
              static_cast<size_t>(std::min<uint64_t>(avail, 64ull * 1024u * 1024u));
          raw.resize(readLen);
          LARGE_INTEGER origPos{};
          LARGE_INTEGER zero{};
          const bool hasOrig = SetFilePointerEx(sp.file, zero, &origPos, FILE_CURRENT) != FALSE;
          HANDLE ovEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
          size_t gotTotal = 0u;
          while (gotTotal < readLen) {
            DWORD got = 0u;
            const DWORD chunk = static_cast<DWORD>(std::min<size_t>(readLen - gotTotal, 1u << 20));
            const uint64_t absOff = static_cast<uint64_t>(sp.offset) + gotTotal;
            OVERLAPPED ov{};
            ov.Offset = static_cast<DWORD>(absOff & 0xFFFFFFFFull);
            ov.OffsetHigh = static_cast<DWORD>(absOff >> 32u);
            ov.hEvent = ovEvent;
            if (ovEvent) ResetEvent(ovEvent);
            BOOL ok = ReadFile(sp.file, raw.data() + gotTotal, chunk, &got, &ov);
            if (!ok) {
              const DWORD err = GetLastError();
              if (err == ERROR_IO_PENDING) {
                ok = GetOverlappedResult(sp.file, &ov, &got, TRUE);
              } else {
                // Fallback for non-overlapped handles that reject OVERLAPPED.
                LARGE_INTEGER target{};
                target.QuadPart = static_cast<LONGLONG>(absOff);
                if (SetFilePointerEx(sp.file, target, nullptr, FILE_BEGIN)) {
                  ok = ReadFile(sp.file, raw.data() + gotTotal, chunk, &got, nullptr);
                }
              }
            }
            if (!ok || got == 0u) {
              break;
            }
            gotTotal += got;
          }
          if (ovEvent) CloseHandle(ovEvent);
          raw.resize(gotTotal);
          if (hasOrig) {
            SetFilePointerEx(sp.file, origPos, nullptr, FILE_BEGIN);
          }
          if (!raw.empty()) {
            (void)parseWaveBank(raw, parsed);
          }
        }
      }
    }
    auto* wb = new (std::nothrow) DxcaXactWaveBank(this, std::move(raw), std::move(parsed));
    if (!wb) return E_OUTOFMEMORY;
    EnterCriticalSection(&cs_);
    waveBanks_.push_back(wb);
    LeaveCriticalSection(&cs_);
    emitNotification(kNotifyWaveBankPrepared, 0u, nullptr, wb, nullptr, nullptr);
    *ppWaveBank = wb;
    return S_OK;
  }

#if !DXCA_XACT_LEGACY20
  HRESULT STDMETHODCALLTYPE PrepareWave(DWORD, const char*, WORD, DWORD, DWORD, uint8_t,
                                        IXact3WaveCom** ppWave) override {
    if (!ppWave) return E_POINTER;
    WaveFormatInfo defFmt{};
    defFmt.channels = 2u;
    defFmt.sampleRate = 48000u;
    auto* w = new (std::nothrow) DxcaXactWave(this, nullptr, 0u, {}, defFmt, 0u, 0u, {}, 0u);
    if (!w) return E_OUTOFMEMORY;
    EnterCriticalSection(&cs_);
    waves_.push_back(w);
    LeaveCriticalSection(&cs_);
    *ppWave = w;
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE PrepareInMemoryWave(DWORD dwFlags, XactWaveBankEntryArg entry, DWORD*,
                                                uint8_t* pbWaveData, DWORD dwPlayOffset,
                                                uint8_t nLoopCount,
                                                IXact3WaveCom** ppWave) override {
    if (ppWave) *ppWave = nullptr;
    const WaveFormatInfo fmt = decodePackedWaveFormat(entry.words[1], entry.words[0] >> 4u);
    const uint32_t verdict = dxca::generated::peripheral_guards::validateXactDirectWaveArgs(
        ppWave != nullptr, pbWaveData != nullptr, entry.words[3], fmt.channels, fmt.sampleRate,
        64u * 1024u * 1024u);
    if (verdict == 1u) return E_POINTER;
    if (verdict != 0u) return E_INVALIDARG;
    return prepareDirectWaveFromBytes(dwFlags, entry, fmt,
                                      std::span<const uint8_t>(pbWaveData, entry.words[3]),
                                      dwPlayOffset, nLoopCount, ppWave);
  }

  HRESULT STDMETHODCALLTYPE PrepareStreamingWave(DWORD dwFlags, XactWaveBankEntryArg entry,
                                                 XactStreamingParamsArg streamingParams, DWORD,
                                                 DWORD*, DWORD dwPlayOffset, uint8_t nLoopCount,
                                                 IXact3WaveCom** ppWave) override {
    if (ppWave) *ppWave = nullptr;
    HANDLE file = streamingParams.file;
    DWORD baseOffset = streamingParams.offset;
    const WaveFormatInfo fmt = decodePackedWaveFormat(entry.words[1], entry.words[0] >> 4u);
    const bool validHandle = (file != nullptr && file != INVALID_HANDLE_VALUE);
    const uint32_t verdict = dxca::generated::peripheral_guards::validateXactDirectWaveArgs(
        ppWave != nullptr, validHandle, entry.words[3], fmt.channels, fmt.sampleRate,
        64u * 1024u * 1024u);
    if (verdict == 1u) return E_POINTER;
    if (verdict != 0u) return E_INVALIDARG;

    const uint64_t startAbsOff = static_cast<uint64_t>(baseOffset) + entry.words[2];
    const size_t readLen = entry.words[3];
    LARGE_INTEGER fileSz{};
    if (!GetFileSizeEx(file, &fileSz) || fileSz.QuadPart <= 0 ||
        startAbsOff >= static_cast<uint64_t>(fileSz.QuadPart)) {
      return E_FAIL;
    }
    const size_t availLen = static_cast<size_t>(
        std::min<uint64_t>(readLen, static_cast<uint64_t>(fileSz.QuadPart) - startAbsOff));
    if (availLen == 0u) return E_FAIL;

    std::vector<uint8_t> raw(availLen);
    LARGE_INTEGER origPos{};
    LARGE_INTEGER zero{};
    const bool hasOrig = SetFilePointerEx(file, zero, &origPos, FILE_CURRENT) != FALSE;
    HANDLE ovEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    size_t gotTotal = 0u;
    while (gotTotal < availLen) {
      DWORD got = 0u;
      const DWORD chunk = static_cast<DWORD>(std::min<size_t>(availLen - gotTotal, 1u << 20));
      const uint64_t absOff = startAbsOff + gotTotal;
      OVERLAPPED ov{};
      ov.Offset = static_cast<DWORD>(absOff & 0xFFFFFFFFull);
      ov.OffsetHigh = static_cast<DWORD>(absOff >> 32u);
      ov.hEvent = ovEvent;
      if (ovEvent) ResetEvent(ovEvent);
      BOOL ok = ReadFile(file, raw.data() + gotTotal, chunk, &got, &ov);
      if (!ok) {
        const DWORD err = GetLastError();
        if (err == ERROR_IO_PENDING) {
          ok = GetOverlappedResult(file, &ov, &got, TRUE);
        } else {
          LARGE_INTEGER target{};
          target.QuadPart = static_cast<LONGLONG>(absOff);
          if (SetFilePointerEx(file, target, nullptr, FILE_BEGIN)) {
            ok = ReadFile(file, raw.data() + gotTotal, chunk, &got, nullptr);
          }
        }
      }
      if (!ok || got == 0u) break;
      gotTotal += got;
    }
    if (ovEvent) CloseHandle(ovEvent);
    if (hasOrig) SetFilePointerEx(file, origPos, nullptr, FILE_BEGIN);
    raw.resize(gotTotal);
    if (raw.empty()) return E_FAIL;

    return prepareDirectWaveFromBytes(dwFlags, entry, fmt, raw, dwPlayOffset, nLoopCount, ppWave);
  }

private:
  HRESULT prepareDirectWaveFromBytes(DWORD dwFlags, XactWaveBankEntryArg entry,
                                     const WaveFormatInfo& fmt, std::span<const uint8_t> waveBytes,
                                     DWORD dwPlayOffset, uint8_t nLoopCount,
                                     IXact3WaveCom** ppWave) {
    ParsedWaveBank synth{};
    synth.waveDataBaseOffset = 0u;
    synth.waveDataLength = static_cast<uint32_t>(waveBytes.size());
    WaveEntry we{};
    we.name = "direct";
    we.format = fmt;
    we.playOffset = 0u;
    we.playLength = static_cast<uint32_t>(waveBytes.size());
    we.loopStart = entry.words[4];
    we.loopLength = entry.words[5];
    synth.entries.push_back(std::move(we));

    std::vector<int16_t> pcm16;
    if (!decodeWaveEntryPcm16(waveBytes, synth, 0u, pcm16)) {
      return E_FAIL;
    }
    applyPlayOffsetToPcm16(pcm16, fmt, dwFlags, dwPlayOffset);
    auto* w = new (std::nothrow) DxcaXactWave(this, nullptr, 0u, "direct", fmt, entry.words[4],
                                              entry.words[5], std::move(pcm16), nLoopCount);
    if (!w) return E_OUTOFMEMORY;
    EnterCriticalSection(&cs_);
    waves_.push_back(w);
    LeaveCriticalSection(&cs_);
    *ppWave = w;
    return S_OK;
  }

public:
#endif

  static void applyPlayOffsetToPcm16(std::vector<int16_t>& pcm16, const WaveFormatInfo& fmt,
                                     DWORD dwFlags, DWORD dwPlayOffset) {
    if (dwPlayOffset == 0u || pcm16.empty()) return;
    // XACT_FLAG_UNITS_MS = 0x00000004, XACT_FLAG_UNITS_SAMPLES = 0x00000008 (default).
    const uint64_t skipFrames = ((dwFlags & 0x00000004u) != 0u)
                                    ? (static_cast<uint64_t>(dwPlayOffset) * fmt.sampleRate) / 1000u
                                    : static_cast<uint64_t>(dwPlayOffset);
    const uint64_t skipSamples = skipFrames * std::max<uint16_t>(1u, fmt.channels);
    if (skipSamples < pcm16.size()) {
      pcm16.erase(pcm16.begin(), pcm16.begin() + static_cast<ptrdiff_t>(skipSamples));
    } else {
      pcm16.clear();
    }
  }

  HRESULT STDMETHODCALLTYPE RegisterNotification(const XactNotificationDesc* desc) override {
    if (!desc) return E_INVALIDARG;
    EnterCriticalSection(&cs_);
    notifHooks_.push_back(*desc);
    LeaveCriticalSection(&cs_);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE UnRegisterNotification(const XactNotificationDesc* desc) override {
    if (!desc) return E_INVALIDARG;
    EnterCriticalSection(&cs_);
    notifHooks_.erase(std::remove_if(notifHooks_.begin(), notifHooks_.end(),
                                     [desc](const XactNotificationDesc& d) {
                                       return d.type == desc->type && d.pCue == desc->pCue &&
                                              d.pSoundBank == desc->pSoundBank &&
                                              d.pWaveBank == desc->pWaveBank &&
                                              d.pWave == desc->pWave &&
                                              d.cueIndex == desc->cueIndex &&
                                              d.pvContext == desc->pvContext;
                                     }),
                      notifHooks_.end());
    LeaveCriticalSection(&cs_);
    return S_OK;
  }

  uint16_t STDMETHODCALLTYPE GetCategory(const char* szFriendlyName) override {
    if (!szFriendlyName) return 0xFFFFu;
    for (size_t i = 0u; i < xgs_.categories.size(); ++i) {
      if (_stricmp(xgs_.categories[i].name.c_str(), szFriendlyName) == 0) {
        return static_cast<uint16_t>(i);
      }
    }
    return (_stricmp(szFriendlyName, "Default") == 0) ? 1u : 0xFFFFu;
  }
  HRESULT STDMETHODCALLTYPE Stop(uint16_t nCategory, DWORD dwFlags) override {
    std::vector<QueuedNotif> pendingNotifs;
    EnterCriticalSection(&cs_);
    ++deferNotifDepth_;
    std::vector<DxcaXactCue*> toStop;
    for (auto* c : cues_) {
      if (c && (nCategory == 0u || c->category() == nCategory)) {
        toStop.push_back(c);
      }
    }
    for (auto* c : toStop) {
      if (std::find(cues_.begin(), cues_.end(), c) != cues_.end()) {
        c->Stop(dwFlags);
      }
    }
    --deferNotifDepth_;
    if (deferNotifDepth_ == 0u) {
      pendingNotifs.swap(deferredNotifs_);
    }
    LeaveCriticalSection(&cs_);
    deliverQueuedNotifs(pendingNotifs);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE SetVolume(uint16_t nCategory, float nVolume) override {
    EnterCriticalSection(&cs_);
    if (nCategory < kMaxCategories) {
      categoryVolumes_[nCategory] = std::clamp(nVolume, 0.0f, 4.0f);
    }
    std::vector<DxcaXactCue*> toRefresh;
    for (auto* c : cues_) {
      if (c && (nCategory == 0u || c->category() == nCategory)) {
        toRefresh.push_back(c);
      }
    }
    for (auto* c : toRefresh) {
      if (std::find(cues_.begin(), cues_.end(), c) != cues_.end()) {
        c->refreshVoiceParams();
      }
    }
    LeaveCriticalSection(&cs_);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE Pause(uint16_t nCategory, BOOL fPause) override {
    EnterCriticalSection(&cs_);
    std::vector<DxcaXactCue*> toPause;
    for (auto* c : cues_) {
      if (c && (nCategory == 0u || c->category() == nCategory)) {
        toPause.push_back(c);
      }
    }
    for (auto* c : toPause) {
      if (std::find(cues_.begin(), cues_.end(), c) != cues_.end()) {
        c->Pause(fPause);
      }
    }
    LeaveCriticalSection(&cs_);
    return S_OK;
  }
  uint16_t STDMETHODCALLTYPE GetGlobalVariableIndex(const char* szFriendlyName) override {
    if (!szFriendlyName) return 0xFFFFu;
    for (size_t i = 0u; i < xgs_.variables.size(); ++i) {
      if (_stricmp(xgs_.variables[i].name.c_str(), szFriendlyName) == 0) {
        return static_cast<uint16_t>(i);
      }
    }
    return 0xFFFFu;
  }
  HRESULT STDMETHODCALLTYPE SetGlobalVariable(uint16_t nIndex, float nValue) override {
    if (!dxca::generated::peripheral_guards::validateXactVarIndex(nIndex, kMaxVariables) ||
        !std::isfinite(nValue)) {
      return E_INVALIDARG;
    }
    EnterCriticalSection(&cs_);
    float clampedVal = nValue;
    if (nIndex < xgs_.variables.size()) {
      const auto& vMeta = xgs_.variables[nIndex];
      if (vMeta.maxValue >= vMeta.minValue) {
        clampedVal = std::clamp(nValue, vMeta.minValue, vMeta.maxValue);
      }
    }
    globalVars_[nIndex] = clampedVal;
    std::vector<DxcaXactCue*> toRefresh;
    if (!xgs_.rpcCurves.empty()) {
      toRefresh = cues_;
    }
    for (auto* c : toRefresh) {
      if (std::find(cues_.begin(), cues_.end(), c) != cues_.end()) {
        c->refreshVoiceParams();
      }
    }
    LeaveCriticalSection(&cs_);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetGlobalVariable(uint16_t nIndex, float* nValue) override {
    if (!nValue) return E_POINTER;
    if (!dxca::generated::peripheral_guards::validateXactVarIndex(nIndex, kMaxVariables)) {
      return E_INVALIDARG;
    }
    EnterCriticalSection(&cs_);
    *nValue = globalVars_[nIndex];
    LeaveCriticalSection(&cs_);
    return S_OK;
  }

  // Helpers invoked by child COM objects.
  uint64_t nextPlaySerial() noexcept { return ++playSerial_; }
  uint32_t allocateVoice(const void* excludeOwner = nullptr);

  void releaseVoice(uint32_t voiceId) {
    if (voiceId < kXactVoiceBase || voiceId >= kXactVoiceBase + kXactMaxVoices) {
      return;
    }
    winedxca_submit_packet(DXCA_CMD_VOICE_STOP, voiceId, nullptr, 0u, 0, nullptr);
    winedxca_submit_packet(DXCA_CMD_VOICE_DELETE, voiceId, nullptr, 0u, 1, nullptr);
    EnterCriticalSection(&cs_);
    voiceUsed_[voiceId - kXactVoiceBase] = false;
    LeaveCriticalSection(&cs_);
  }

  bool submitPcmToVoice(uint32_t voiceId, const int16_t* pcm16, size_t sampleCount,
                        uint16_t channels, uint32_t sampleRate, float gain, float pitchRatio,
                        bool looping, uint32_t* outPlaySeq = nullptr) {
    if (voiceId == 0u || !pcm16 || sampleCount == 0u || !sessionOpen_) {
      return false;
    }
    std::vector<int16_t> stereoDownmix;
    const int16_t* uploadSamples = pcm16;
    size_t uploadSampleCount = sampleCount;
    if (channels > 2u) {
      const size_t frames = sampleCount / channels;
      stereoDownmix.resize(frames * 2u, 0);
      const auto w = dxca::generated::spatial_ca::lookupDownmixWeights(channels);
      const float wFront = static_cast<float>(static_cast<double>(w.frontNano) * 1.0e-9);
      const float wCenter = static_cast<float>(static_cast<double>(w.centerNano) * 1.0e-9);
      const float wLfe = static_cast<float>(static_cast<double>(w.lfeNano) * 1.0e-9);
      const float wRear = static_cast<float>(static_cast<double>(w.rearNano) * 1.0e-9);
      const float wSide = static_cast<float>(static_cast<double>(w.sideNano) * 1.0e-9);
      const float wBackC = static_cast<float>(static_cast<double>(w.backCenterNano) * 1.0e-9);
      for (size_t f = 0u; f < frames; ++f) {
        const int16_t* fr = pcm16 + f * channels;
        const auto sAt = [&](uint32_t c) noexcept -> float {
          return static_cast<float>(fr[c]) / 32768.0f;
        };
        float l = 0.0f;
        float r = 0.0f;
        if (channels == 4u) {
          l = sAt(0u) * wFront + sAt(2u) * wRear;
          r = sAt(1u) * wFront + sAt(3u) * wRear;
        } else if (channels == 6u) {
          const float c = sAt(2u) * wCenter + sAt(3u) * wLfe;
          l = sAt(0u) * wFront + c + sAt(4u) * wRear;
          r = sAt(1u) * wFront + c + sAt(5u) * wRear;
        } else if (channels == 7u) {
          const float c = sAt(2u) * wCenter + sAt(3u) * wLfe + sAt(6u) * wBackC;
          l = sAt(0u) * wFront + c + sAt(4u) * wSide;
          r = sAt(1u) * wFront + c + sAt(5u) * wSide;
        } else if (channels >= 8u) {
          const float c = sAt(2u) * wCenter + sAt(3u) * wLfe;
          l = sAt(0u) * wFront + c + sAt(4u) * wRear + sAt(6u) * wSide;
          r = sAt(1u) * wFront + c + sAt(5u) * wRear + sAt(7u) * wSide;
        } else if (channels == 5u) {
          // 5.0 (FL, FR, FC, BL, BR): peak-normalized 1/(1 + 2*0.7071) = 0.41421356
          const float c = sAt(2u) * 0.29289322f;
          l = sAt(0u) * 0.41421356f + c + sAt(3u) * 0.29289322f;
          r = sAt(1u) * 0.41421356f + c + sAt(4u) * 0.29289322f;
        } else {
          // 3.0 (FL, FR, FC): peak-normalized 1/(1 + 0.7071) = 0.58578644
          const float c = sAt(2u) * 0.41421356f;
          l = sAt(0u) * 0.58578644f + c;
          r = sAt(1u) * 0.58578644f + c;
        }
        stereoDownmix[f * 2u] = static_cast<int16_t>(
            std::clamp(std::lround(std::clamp(l, -1.0f, 1.0f) * 32767.0f), -32768l, 32767l));
        stereoDownmix[f * 2u + 1u] = static_cast<int16_t>(
            std::clamp(std::lround(std::clamp(r, -1.0f, 1.0f) * 32767.0f), -32768l, 32767l));
      }
      uploadSamples = stereoDownmix.data();
      uploadSampleCount = stereoDownmix.size();
    }
    // Bind a dedicated buffer ID per voice slot so playing/looping tracks can never have their
    // buffer overwritten by 200+ short SFX plays wrapping a shared ring.
    const uint32_t voiceSlotOff =
        (voiceId >= kXactVoiceBase) ? ((voiceId - kXactVoiceBase) % kXactBufferPoolCount) : 0u;
    const uint32_t bufId = kXactBufferBase + voiceSlotOff;
    const uint32_t fmt = (channels >= 2u) ? DXCA_FMT_STEREO16 : DXCA_FMT_MONO16;
    const uint32_t byteSize = static_cast<uint32_t>(uploadSampleCount * sizeof(int16_t));
    uint32_t poolOff = 0u;
    if (winedxca_alloc_pcm_slice(byteSize, 16u, &poolOff)) {
      if (uint8_t* base = winedxca_pcm_pool_base()) {
        std::memcpy(base + poolOff, uploadSamples, byteSize);
        DxcaCmdBufferDataPayload bd{};
        bd.bufferId = bufId;
        bd.format = fmt;
        bd.sampleRate = sampleRate;
        bd.poolOffset = poolOff;
        bd.byteLength = byteSize;
        winedxca_submit_packet(DXCA_CMD_BUFFER_DATA, 0u, &bd, sizeof(bd), 0, nullptr);
      } else {
        winedxca_upload_buffer_sync(bufId, fmt, sampleRate, uploadSamples, byteSize);
      }
    } else {
      winedxca_upload_buffer_sync(bufId, fmt, sampleRate, uploadSamples, byteSize);
    }

    DxcaCmdVoiceBufferPayload vb{bufId, 0u, 0u, 0u, 0u, 0u};
    winedxca_submit_packet(DXCA_CMD_VOICE_SET_BUFFER, voiceId, &vb, sizeof(vb), 0, nullptr);

    DxcaCmdVoiceParamsPayload vp{};
    vp.gain = dxca::xact::clampXactLinearGain(gain);
    vp.pitch = std::clamp(pitchRatio, 0.25f, 4.0f);
    vp.minGain = 0.0f;
    vp.maxGain = 4.0f;
    vp.looping = looping ? 1u : 0u;
    vp.sourceRelative = 1u;
    vp.paramMask =
        DXCA_VPARAM_GAIN | DXCA_VPARAM_PITCH | DXCA_VPARAM_LOOPING | DXCA_VPARAM_SOURCE_REL;
    winedxca_submit_packet(DXCA_CMD_VOICE_SET_PARAMS, voiceId, &vp, sizeof(vp), 0, nullptr);
    winedxca_submit_packet(DXCA_CMD_VOICE_PLAY, voiceId, nullptr, 0u, 1, outPlaySeq);
    return true;
  }

  float categoryVolume(uint16_t cat) noexcept {
    EnterCriticalSection(&cs_);
    const float globalMaster = categoryVolumes_[0];
    const float catVol = (cat > 0u && cat < kMaxCategories) ? categoryVolumes_[cat] : 1.0f;
    LeaveCriticalSection(&cs_);
    return globalMaster * catVol;
  }

  void computeRpcDeltas(float& outVolDb, float& outPitchCents,
                        const std::array<float, kMaxVariables>* localVars = nullptr,
                        const std::array<bool, kMaxVariables>* localSet = nullptr) {
    outVolDb = 0.0f;
    outPitchCents = 0.0f;
    EnterCriticalSection(&cs_);
    for (const auto& curve : xgs_.rpcCurves) {
      if (curve.variableIndex < kMaxVariables) {
        const float varVal = (localVars && localSet && (*localSet)[curve.variableIndex])
                                 ? (*localVars)[curve.variableIndex]
                                 : globalVars_[curve.variableIndex];
        const float val = evaluateRpcCurve(curve, varVal);
        if (curve.property == 0u) {
          // Real packed XACT3 XGSF RPC volume curves are expressed in 1/100 dB (millibels/10).
          outVolDb += xgs_.isRealPacked ? (val * 0.01f) : val;
        } else if (curve.property == 1u) {
          outPitchCents += val;
        }
      }
    }
    LeaveCriticalSection(&cs_);
  }

  bool decodeWaveFromBanks(const std::string& preferredBankName, uint8_t wbIdx, uint16_t waveIdx,
                           std::vector<int16_t>& outPcm, uint16_t* outChannels, uint32_t* outRate,
                           bool* outHasLoop = nullptr) {
    EnterCriticalSection(&cs_);
    DxcaXactWaveBank* wb = nullptr;
    if (!preferredBankName.empty()) {
      for (auto* cand : waveBanks_) {
        if (cand && _stricmp(cand->parsed().name.c_str(), preferredBankName.c_str()) == 0) {
          wb = cand;
          break;
        }
      }
    }
    if (!wb && wbIdx < waveBanks_.size()) {
      wb = waveBanks_[wbIdx];
    }
    if (!wb) {
      LeaveCriticalSection(&cs_);
      return false;
    }
    const ParsedWaveBank& parsed = wb->parsed();
    if (waveIdx >= parsed.entries.size()) {
      LeaveCriticalSection(&cs_);
      return false;
    }
    *outChannels = parsed.entries[waveIdx].format.channels;
    *outRate = parsed.entries[waveIdx].format.sampleRate;
    if (outHasLoop) {
      *outHasLoop = (parsed.entries[waveIdx].loopLength > 0u);
    }
    const bool ok = decodeWaveEntryPcm16(wb->rawBytes(), parsed, waveIdx, outPcm);
    LeaveCriticalSection(&cs_);
    return ok;
  }

  void stopWavesForBank(DxcaXactWaveBank* wb, uint16_t waveIndex, DWORD flags) {
    std::vector<QueuedNotif> pendingNotifs;
    EnterCriticalSection(&cs_);
    ++deferNotifDepth_;
    std::vector<DxcaXactWave*> matching;
    for (auto* w : waves_) {
      if (w && w->waveBank() == wb && (waveIndex == 0xFFFFu || w->waveIndex() == waveIndex)) {
        matching.push_back(w);
      }
    }
    for (auto* w : matching) {
      if (std::find(waves_.begin(), waves_.end(), w) != waves_.end()) {
        w->Stop(flags);
      }
    }
    --deferNotifDepth_;
    if (deferNotifDepth_ == 0u) {
      pendingNotifs.swap(deferredNotifs_);
    }
    LeaveCriticalSection(&cs_);
    deliverQueuedNotifs(pendingNotifs);
  }

  void trackWave(DxcaXactWave* w) {
    EnterCriticalSection(&cs_);
    waves_.push_back(w);
    LeaveCriticalSection(&cs_);
  }
  void lockEngine() noexcept { EnterCriticalSection(&cs_); }
  void unlockEngine() noexcept { LeaveCriticalSection(&cs_); }
  void beginDeferNotifsLocked() noexcept { ++deferNotifDepth_; }
  void endDeferNotifsAndUnlock() {
    std::vector<QueuedNotif> pendingNotifs;
    if (deferNotifDepth_ > 0u) {
      --deferNotifDepth_;
    }
    if (deferNotifDepth_ == 0u) {
      pendingNotifs.swap(deferredNotifs_);
    }
    LeaveCriticalSection(&cs_);
    deliverQueuedNotifs(pendingNotifs);
  }

  void untrackAndDeleteWave(DxcaXactWave* w) {
    EnterCriticalSection(&cs_);
    auto it = std::find(waves_.begin(), waves_.end(), w);
    if (it == waves_.end()) {
      LeaveCriticalSection(&cs_);
      return;
    }
    waves_.erase(it);
    LeaveCriticalSection(&cs_);
    delete w;
  }
  void untrackAndDeleteWaveBank(DxcaXactWaveBank* wb) {
    std::vector<QueuedNotif> pendingNotifs;
    EnterCriticalSection(&cs_);
    auto it = std::find(waveBanks_.begin(), waveBanks_.end(), wb);
    if (it == waveBanks_.end()) {
      LeaveCriticalSection(&cs_);
      return;
    }
    // Remove from tracking before stopping/notifying so re-entrant Destroy()/ShutDown()
    // inside a callback cannot double-delete `wb`.
    waveBanks_.erase(it);
    ++deferNotifDepth_;
    std::vector<DxcaXactWave*> matching;
    for (auto* w : waves_) {
      if (w && w->waveBank() == wb) {
        matching.push_back(w);
      }
    }
    for (auto* w : matching) {
      (void)w->Stop(0u);
      w->detachWaveBank();
    }
    emitNotification(kNotifyWaveBankDestroyed, 0u, nullptr, wb, nullptr, nullptr);
    --deferNotifDepth_;
    if (deferNotifDepth_ == 0u) {
      pendingNotifs.swap(deferredNotifs_);
    }
    LeaveCriticalSection(&cs_);
    deliverQueuedNotifs(pendingNotifs);
    delete wb;
  }
  void trackCue(DxcaXactCue* c) {
    EnterCriticalSection(&cs_);
    if (c && c->instanceId() == 0u) {
      c->setInstanceId(nextCueInstanceId_.fetch_add(1u, std::memory_order_relaxed));
    }
    cues_.push_back(c);
    LeaveCriticalSection(&cs_);
  }
  bool acquireCueCategorySlot(uint16_t category, uint32_t cueInstanceId, float gainLinear,
                              DxcaXactCue* callerCue) {
    if (category >= kMaxCategories) {
      return true;
    }
    std::vector<QueuedNotif> pendingNotifs;
    EnterCriticalSection(&cs_);
    ++deferNotifDepth_;
    uint8_t maxInstances = 255u;
    StealPolicy policy = StealPolicy::ReplaceOldest;
    if (category < xgs_.categories.size()) {
      maxInstances = xgs_.categories[category].maxInstances;
      policy = xgs_.categories[category].stealPolicy;
    }
    auto& slots = categorySlots_[category];
    slots.erase(std::remove_if(slots.begin(), slots.end(),
                               [cueInstanceId](const CategorySlotState& s) {
                                 return s.cueInstanceId == cueInstanceId;
                               }),
                slots.end());
    const uint64_t seq = nextCueStartSeq_.fetch_add(1u, std::memory_order_relaxed);
    const CategoryAcquireResult res =
        acquireCategorySlot(slots, maxInstances, policy, cueInstanceId, gainLinear, seq);
    if (res.allowed && res.stolenCueId != 0u) {
      // Stop stolen victim while holding cs_ so DoWork cannot destroy it before Stop().
      for (auto* c : cues_) {
        if (c && c != callerCue && c->instanceId() == res.stolenCueId) {
          (void)c->Stop(0u);
          break;
        }
      }
    }
    --deferNotifDepth_;
    if (deferNotifDepth_ == 0u) {
      pendingNotifs.swap(deferredNotifs_);
    }
    LeaveCriticalSection(&cs_);
    deliverQueuedNotifs(pendingNotifs);
    return res.allowed;
  }
  void releaseCueCategorySlot(uint16_t category, uint32_t cueInstanceId) {
    if (category >= kMaxCategories || cueInstanceId == 0u) {
      return;
    }
    EnterCriticalSection(&cs_);
    auto& slots = categorySlots_[category];
    slots.erase(std::remove_if(slots.begin(), slots.end(),
                               [cueInstanceId](const CategorySlotState& s) {
                                 return s.cueInstanceId == cueInstanceId;
                               }),
                slots.end());
    LeaveCriticalSection(&cs_);
  }
  void untrackAndDeleteCue(DxcaXactCue* c) {
    std::vector<QueuedNotif> pendingNotifs;
    EnterCriticalSection(&cs_);
    auto it = std::find(cues_.begin(), cues_.end(), c);
    if (it == cues_.end()) {
      LeaveCriticalSection(&cs_);
      return;
    }
    cues_.erase(it);
    if (c) {
      releaseCueCategorySlot(c->category(), c->instanceId());
    }
    ++deferNotifDepth_;
    emitNotification(kNotifyCueDestroyed, c->cueIndex(), c->soundBank(), nullptr, c, nullptr);
    --deferNotifDepth_;
    if (deferNotifDepth_ == 0u) {
      pendingNotifs.swap(deferredNotifs_);
    }
    LeaveCriticalSection(&cs_);
    deliverQueuedNotifs(pendingNotifs);
    delete c;
  }
  void untrackAndDeleteSoundBank(DxcaXactSoundBank* sb) {
    std::vector<QueuedNotif> pendingNotifs;
    EnterCriticalSection(&cs_);
    auto it = std::find(soundBanks_.begin(), soundBanks_.end(), sb);
    if (it == soundBanks_.end()) {
      LeaveCriticalSection(&cs_);
      return;
    }
    // Remove before notifying so a callback calling ShutDown() or sb->Destroy() cannot double-free.
    soundBanks_.erase(it);
    ++deferNotifDepth_;
    std::vector<DxcaXactCue*> matching;
    for (auto* c : cues_) {
      if (c && c->soundBank() == sb) {
        matching.push_back(c);
      }
    }
    for (auto* c : matching) {
      (void)c->Stop(0u);
      c->detachSoundBank();
    }
    emitNotification(kNotifySoundBankDestroyed, 0u, sb, nullptr, nullptr, nullptr);
    --deferNotifDepth_;
    if (deferNotifDepth_ == 0u) {
      pendingNotifs.swap(deferredNotifs_);
    }
    LeaveCriticalSection(&cs_);
    deliverQueuedNotifs(pendingNotifs);
    delete sb;
  }
  void stopCuesForSoundBank(DxcaXactSoundBank* sb, uint16_t cueIndex, DWORD flags) {
    std::vector<QueuedNotif> pendingNotifs;
    EnterCriticalSection(&cs_);
    ++deferNotifDepth_;
    std::vector<DxcaXactCue*> matching;
    for (auto* c : cues_) {
      if (c && c->soundBank() == sb && (cueIndex == 0xFFFFu || c->cueIndex() == cueIndex)) {
        matching.push_back(c);
      }
    }
    for (auto* c : matching) {
      if (std::find(cues_.begin(), cues_.end(), c) != cues_.end()) {
        c->Stop(flags);
      }
    }
    --deferNotifDepth_;
    if (deferNotifDepth_ == 0u) {
      pendingNotifs.swap(deferredNotifs_);
    }
    LeaveCriticalSection(&cs_);
    deliverQueuedNotifs(pendingNotifs);
  }

  struct QueuedNotif {
    XactNotificationCallback cb = nullptr;
    XactNotification notif{};
  };

  static void deliverQueuedNotifs(const std::vector<QueuedNotif>& list) {
    for (const auto& q : list) {
      if (q.cb) {
        q.cb(&q.notif);
      }
    }
  }

  void emitNotification(uint8_t type, uint16_t cueIndex, void* pSoundBank, void* pWaveBank,
                        void* pCue, void* pWave) {
    std::vector<QueuedNotif> immediate;
    EnterCriticalSection(&cs_);
    const XactNotificationCallback cb = notifyCb_;
    if (!cb) {
      LeaveCriticalSection(&cs_);
      return;
    }
    std::vector<void*> matchedContexts;
    for (auto it = notifHooks_.begin(); it != notifHooks_.end();) {
      const auto& h = *it;
      if (dxca::generated::peripheral_guards::matchXactNotification(
              h.type, type, h.cueIndex, cueIndex, h.pCue != nullptr, h.pCue == pCue,
              h.pSoundBank != nullptr, h.pSoundBank == pSoundBank, h.pWaveBank != nullptr,
              h.pWaveBank == pWaveBank) &&
          (!h.pWave || h.pWave == pWave)) {
        matchedContexts.push_back(h.pvContext);
        if ((h.flags & 0x01u) == 0u) {
          it = notifHooks_.erase(it);
          continue;
        }
      }
      ++it;
    }
    if (!matchedContexts.empty()) {
      XactNotification notif{};
      notif.type = type;
      notif.timeStamp = static_cast<int32_t>(GetTickCount());
      if (pCue != nullptr || type == kNotifyCueStop || type == kNotifyCueDestroyed) {
#pragma pack(push, 1)
        struct CueNotifPayload {
          uint16_t cueIndex;
          void* pSoundBank;
          void* pCue;
        };
#pragma pack(pop)
        CueNotifPayload cp{cueIndex, pSoundBank, pCue};
        std::memcpy(notif.payload, &cp, std::min(sizeof(cp), sizeof(notif.payload)));
      } else if (pWaveBank != nullptr) {
        std::memcpy(notif.payload, &pWaveBank, sizeof(pWaveBank));
      } else if (pSoundBank != nullptr) {
        std::memcpy(notif.payload, &pSoundBank, sizeof(pSoundBank));
      } else if (pWave != nullptr) {
        std::memcpy(notif.payload, &pWave, sizeof(pWave));
      }
      auto& dst = (deferNotifDepth_ > 0u) ? deferredNotifs_ : immediate;
      for (void* ctx : matchedContexts) {
        notif.pvContext = ctx;
        dst.push_back(QueuedNotif{cb, notif});
      }
    }
    LeaveCriticalSection(&cs_);
    deliverQueuedNotifs(immediate);
  }

private:
  LONG refCount_ = 1;
  CRITICAL_SECTION cs_{};
  uint32_t deferNotifDepth_ = 0u;
  std::vector<QueuedNotif> deferredNotifs_{};
  bool initialized_ = false;
  bool sessionOpen_ = false;
  XactNotificationCallback notifyCb_ = nullptr;
  ParsedGlobalSettings xgs_{};
  std::array<float, kMaxCategories> categoryVolumes_{};
  std::array<std::vector<CategorySlotState>, kMaxCategories> categorySlots_{};
  std::array<float, kMaxVariables> globalVars_{};
  std::array<bool, kXactMaxVoices> voiceUsed_{};
  uint64_t playSerial_ = 0u;
  std::atomic<uint32_t> nextBufferSeq_{0u};
  std::atomic<uint32_t> nextCueInstanceId_{1u};
  std::atomic<uint64_t> nextCueStartSeq_{1u};
  std::vector<DxcaXactWaveBank*> waveBanks_{};
  std::vector<DxcaXactSoundBank*> soundBanks_{};
  std::vector<DxcaXactCue*> cues_{};
  std::vector<DxcaXactWave*> waves_{};
  std::vector<XactNotificationDesc> notifHooks_{};
};

}  // namespace dxca::xact::com
