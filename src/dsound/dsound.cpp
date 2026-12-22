// @formal-binding: F-DS-1.1, F-DS-2.1 | lean: DxcaCore.CircularCursor, DxcaCore.FrontendProtocols, DxcaCore.IdSpace, DxcaCore.EfxSchema, DxcaCore.EaxLowering, DxcaCore.SpatialAndCoreAudio | tla: AudioCircularCursor.tla, EaxDeferredCommit.tla, DsNotifyProtocol.tla, ComLifecycleAndCallback.tla, LockHierarchy.tla
// Layer 4 (Composition Root): INITGUID, DxcaDirectSound core, full-duplex, factory, and DLL exports.
#define INITGUID
#include "dsound_state.hpp"
#include "dsound_objects.hpp"
#include "dsound_capture.hpp"

#define DXCA_ABI_CHECK_DSOUND
#define DXCA_ABI_CHECK_KSMEDIA
#include "generated/abi_constants_check.generated.hpp"

namespace dxca::dsound::detail {

DxcaDirectSound::DxcaDirectSound(bool isDs8) : isDs8_(isDs8) {
  InitializeCriticalSection(&cs_);
  gState.addObjCount();
  listenerCommitted_.dwSize = sizeof(DS3DLISTENER);
  listenerCommitted_.vOrientFront = {0.0f, 0.0f, 1.0f};
  listenerCommitted_.vOrientTop = {0.0f, 1.0f, 0.0f};
  listenerCommitted_.flDistanceFactor = DS3D_DEFAULTDISTANCEFACTOR;
  listenerCommitted_.flRolloffFactor = DS3D_DEFAULTROLLOFFFACTOR;
  listenerCommitted_.flDopplerFactor = DS3D_DEFAULTDOPPLERFACTOR;
  listenerDeferred_ = listenerCommitted_;
}

DxcaDirectSound::~DxcaDirectSound() {
  HANDLE th = nullptr;
  HANDLE ev = nullptr;
  {
    dxca::protocol::ScopedHierarchicalCs devLock(&cs_, dxca::protocol::LockLevel::Lifecycle);
    th = notifyThread_;
    ev = notifyStopEvent_;
    notifyThread_ = nullptr;
    notifyStopEvent_ = nullptr;
  }

  dxca::protocol::joinWorkerThread(th, ev);
  (void)refCount_.finishDestroy(false, th == nullptr);
  if (sessionAcquired_) {
    gState.releaseSession();
    sessionAcquired_ = false;
  }
  DeleteCriticalSection(&cs_);
  gState.decObjCount();
}

HRESULT WINAPI DxcaDirectSound::QueryInterface(REFIID riid, void** ppv) {
  if (!ppv) {
    return E_POINTER;
  }
  const uint32_t riidKind = (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IDirectSound))
                                ? 0u
                                : (IsEqualGUID(riid, IID_IDirectSound8) ? 1u : 2u);
  if (dxca::dsound::resolveDsDeviceQi(isDs8_, riidKind)) {
    *ppv = static_cast<IDirectSound8*>(this);
    AddRef();
    return S_OK;
  }
  *ppv = nullptr;
  return E_NOINTERFACE;
}

ULONG WINAPI DxcaDirectSound::AddRef() {
  return static_cast<ULONG>(refCount_.addRef());
}

static DWORD WINAPI dsoundReapDeviceProc(LPVOID p) {
  delete static_cast<DxcaDirectSound*>(p);
  return 0u;
}

ULONG WINAPI DxcaDirectSound::Release() {
  const int32_t next = refCount_.release();
  if (next == 0) {
    // If the notify watcher thread dropped the last reference via a buffer destructor, hand off
    // final deletion to a helper thread so ~DxcaDirectSound cleanly joins notifyThread_ without
    // self-joining or reading freed memory.
    const DWORD notifyTid = notifyThreadId_.load(std::memory_order_acquire);
    if (notifyTid != 0u && notifyTid == GetCurrentThreadId()) {
      if (notifyStopEvent_) {
        SetEvent(notifyStopEvent_);
      }
      HANDLE reaper = CreateThread(nullptr, 0u, &dsoundReapDeviceProc, this, 0u, nullptr);
      if (reaper) {
        CloseHandle(reaper);
        return 0u;
      }
    }
    delete this;
  }
  return static_cast<ULONG>(next);
}

HRESULT WINAPI DxcaDirectSound::Initialize(LPCGUID lpcGuid) {
  const bool guidAllowed = (lpcGuid == nullptr || IsEqualGUID(*lpcGuid, GUID_NULL) ||
                            IsEqualGUID(*lpcGuid, DSDEVID_DefaultPlayback) ||
                            IsEqualGUID(*lpcGuid, DSDEVID_DefaultVoicePlayback) ||
                            isEnumeratedGuid(*lpcGuid, kDefaultPlaybackGuid));
  const uint32_t iv = dxca::dsound::validateDsInit(initialized_, guidAllowed);
  if (iv == 1u) return DSERR_ALREADYINITIALIZED;
  if (iv == 2u) return DSERR_NODRIVER;
  if (!gState.acquireSession()) {
    return DSERR_NODRIVER;
  }
  sessionAcquired_ = true;
  initialized_ = true;
  pushListenerToUnix();
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSound::SetCooperativeLevel(HWND hwnd, DWORD dwLevel) {
  if (!initialized_) {
    return DSERR_UNINITIALIZED;
  }
  const uint32_t verdict = dxca::dsound::validateDsCoopLevel(hwnd != nullptr, dwLevel);
  if (verdict == 0u) {
    return DSERR_INVALIDPARAM;
  }
  if (verdict == 2u) {
    return DSERR_UNSUPPORTED;
  }
  coopHwnd_ = hwnd;
  coopLevel_ = dwLevel;
  coopSet_ = true;
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSound::GetCaps(LPDSCAPS lpDSCaps) {
  if (!initialized_) {
    return DSERR_UNINITIALIZED;
  }
  if (!lpDSCaps) {
    return DSERR_INVALIDPARAM;
  }
  const uint32_t clearBytes = dxca::dsound::boundedDsStructWriteBytes(
      lpDSCaps->dwSize, static_cast<uint32_t>(sizeof(DSCAPS)));
  if (clearBytes == 0u) {
    return DSERR_INVALIDPARAM;
  }
  std::memset(lpDSCaps, 0, clearBytes);
  lpDSCaps->dwSize = clearBytes;
  lpDSCaps->dwFlags = DSCAPS_PRIMARYMONO | DSCAPS_PRIMARYSTEREO | DSCAPS_PRIMARY8BIT |
                      DSCAPS_PRIMARY16BIT | DSCAPS_CONTINUOUSRATE | DSCAPS_SECONDARYMONO |
                      DSCAPS_SECONDARYSTEREO | DSCAPS_SECONDARY8BIT | DSCAPS_SECONDARY16BIT |
                      DSCAPS_CERTIFIED;
  lpDSCaps->dwMinSecondarySampleRate = DSBFREQUENCY_MIN;
  lpDSCaps->dwMaxSecondarySampleRate = DSBFREQUENCY_MAX;
  lpDSCaps->dwPrimaryBuffers = 1u;
  lpDSCaps->dwMaxHwMixingAllBuffers = DXCA_DSOUND_VOICE_COUNT;
  lpDSCaps->dwMaxHwMixingStaticBuffers = DXCA_DSOUND_VOICE_COUNT;
  lpDSCaps->dwMaxHwMixingStreamingBuffers = DXCA_DSOUND_VOICE_COUNT;
  lpDSCaps->dwFreeHwMixingAllBuffers = DXCA_DSOUND_VOICE_COUNT;
  lpDSCaps->dwFreeHwMixingStaticBuffers = DXCA_DSOUND_VOICE_COUNT;
  lpDSCaps->dwFreeHwMixingStreamingBuffers = DXCA_DSOUND_VOICE_COUNT;
  lpDSCaps->dwMaxHw3DAllBuffers = DXCA_DSOUND_VOICE_COUNT;
  lpDSCaps->dwMaxHw3DStaticBuffers = DXCA_DSOUND_VOICE_COUNT;
  lpDSCaps->dwMaxHw3DStreamingBuffers = DXCA_DSOUND_VOICE_COUNT;
  lpDSCaps->dwFreeHw3DAllBuffers = DXCA_DSOUND_VOICE_COUNT;
  lpDSCaps->dwFreeHw3DStaticBuffers = DXCA_DSOUND_VOICE_COUNT;
  lpDSCaps->dwFreeHw3DStreamingBuffers = DXCA_DSOUND_VOICE_COUNT;
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSound::Compact() {
  const uint32_t pv = dxca::dsound::validateDsPriorityOp(initialized_, coopSet_, coopLevel_);
  if (pv == 1u) return DSERR_UNINITIALIZED;
  if (pv == 2u) return DSERR_PRIOLEVELNEEDED;
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSound::GetSpeakerConfig(LPDWORD lpdwSpeakerConfig) {
  if (!initialized_) {
    return DSERR_UNINITIALIZED;
  }
  if (!lpdwSpeakerConfig) {
    return DSERR_INVALIDPARAM;
  }
  *lpdwSpeakerConfig = speakerConfig_;
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSound::SetSpeakerConfig(DWORD dwSpeakerConfig) {
  if (!initialized_) {
    return DSERR_UNINITIALIZED;
  }
  if (!dxca::dsound::validateDsSpeakerConfig(dwSpeakerConfig)) {
    return DSERR_INVALIDPARAM;
  }
  speakerConfig_ = dwSpeakerConfig;
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSound::VerifyCertification(LPDWORD pdwCertified) {
  if (!initialized_) {
    return DSERR_UNINITIALIZED;
  }
  if (!pdwCertified) {
    return DSERR_INVALIDPARAM;
  }
  *pdwCertified = DS_CERTIFIED;
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSound::CreateSoundBuffer(LPCDSBUFFERDESC lpcDSBufferDesc,
                                                  LPLPDIRECTSOUNDBUFFER lplpDirectSoundBuffer,
                                                  IUnknown* pUnkOuter) {
  if (pUnkOuter != nullptr) {
    return DSERR_NOAGGREGATION;
  }
  if (!initialized_) {
    return DSERR_UNINITIALIZED;
  }
  if (!lpcDSBufferDesc || !lplpDirectSoundBuffer) {
    return DSERR_INVALIDPARAM;
  }
  *lplpDirectSoundBuffer = nullptr;
  if (!dxca::dsound::validateDsVersionedStructSize(lpcDSBufferDesc->dwSize,
                                                   static_cast<uint32_t>(sizeof(DSBUFFERDESC1)),
                                                   static_cast<uint32_t>(sizeof(DSBUFFERDESC)))) {
    return DSERR_INVALIDPARAM;
  }

  const bool isPrimary = (lpcDSBufferDesc->dwFlags & DSBCAPS_PRIMARYBUFFER) != 0u;
  if (isPrimary) {
    if (lpcDSBufferDesc->dwBufferBytes != 0u || lpcDSBufferDesc->lpwfxFormat != nullptr ||
        dxca::dsound::validateDsBufferDescFlags(isDs8_, true, lpcDSBufferDesc->dwFlags, 0u, 0u,
                                                0u) != 0u) {
      return DSERR_INVALIDPARAM;
    }
    // Windows DirectSound maintains a single primary buffer per IDirectSound device.
    {
      dxca::protocol::ScopedHierarchicalCs devLock(&cs_, dxca::protocol::LockLevel::Lifecycle);
      if (primaryBuffer_ && primaryBuffer_->tryAddRefPrimaryExternal()) {
        DxcaDirectSoundBuffer* existing = primaryBuffer_;
        {
          dxca::protocol::ScopedHierarchicalCs bufLock(&existing->cs_,
                                                       dxca::protocol::LockLevel::Voice);
          existing->flags_ |= lpcDSBufferDesc->dwFlags;
        }
        *lplpDirectSoundBuffer =
            static_cast<IDirectSoundBuffer*>(reinterpret_cast<IDirectSoundBuffer*>(existing));
        return DS_OK;
      }
    }

    auto* buf =
        new (std::nothrow) DxcaDirectSoundBuffer(this, true, lpcDSBufferDesc->dwFlags, nullptr, 0u);
    if (!buf) {
      return DSERR_OUTOFMEMORY;
    }
    {
      dxca::protocol::ScopedHierarchicalCs devLock(&cs_, dxca::protocol::LockLevel::Lifecycle);
      if (primaryBuffer_ && primaryBuffer_->tryAddRefPrimaryExternal()) {
        DxcaDirectSoundBuffer* existing = primaryBuffer_;
        {
          dxca::protocol::ScopedHierarchicalCs bufLock(&existing->cs_,
                                                       dxca::protocol::LockLevel::Voice);
          existing->flags_ |= lpcDSBufferDesc->dwFlags;
        }
        devLock.unlock();
        delete buf;
        *lplpDirectSoundBuffer =
            static_cast<IDirectSoundBuffer*>(reinterpret_cast<IDirectSoundBuffer*>(existing));
        return DS_OK;
      }
      buffers_.push_back(buf);
      primaryBuffer_ = buf;
    }
    *lplpDirectSoundBuffer =
        static_cast<IDirectSoundBuffer*>(reinterpret_cast<IDirectSoundBuffer*>(buf));
    return DS_OK;
  }

  // DirectSound 8 rejects CTRL3D | CTRLPAN together; DirectSound 7
  // (DirectSoundCreate / CLSID_DirectSound, e.g. 3DMark2001SE sndmfc.dll) allows it.
  if (!dxca::dsound::validateDsSecondaryFlags(isDs8_, lpcDSBufferDesc->dwFlags)) {
    return DSERR_INVALIDPARAM;
  }

  if (!lpcDSBufferDesc->lpwfxFormat) {
    return DSERR_INVALIDPARAM;
  }
  WAVEFORMATEXTENSIBLE ext{};
  uint32_t dxcaFmt = 0u;
  if (!isValidWaveFormat(lpcDSBufferDesc->lpwfxFormat, &ext, &dxcaFmt)) {
    return DSERR_BADFORMAT;
  }
  const uint32_t descVerdict = dxca::dsound::validateDsBufferDescFlags(
      isDs8_, false, lpcDSBufferDesc->dwFlags, lpcDSBufferDesc->dwBufferBytes,
      ext.Format.nBlockAlign, ext.Format.nAvgBytesPerSec);
  if (descVerdict == 2u) {
    return DSERR_BUFFERTOOSMALL;
  }
  if (descVerdict != 0u) {
    return DSERR_INVALIDPARAM;
  }

  const uint32_t bufId = gState.allocBuffer();
  const uint32_t voiceId = gState.allocVoice();
  if (bufId == 0u || voiceId == 0u) {
    if (bufId != 0u) {
      gState.freeBuffer(bufId);
    }
    if (voiceId != 0u) {
      gState.freeVoice(voiceId);
    }
    return DSERR_OUTOFMEMORY;
  }

  auto* slab = new (std::nothrow) DsBufferSlab();
  if (!slab) {
    gState.freeBuffer(bufId);
    gState.freeVoice(voiceId);
    return DSERR_OUTOFMEMORY;
  }
  slab->bufferId = bufId;
  slab->fmt = ext;
  slab->dxcaFormat = dxcaFmt;
  slab->byteSize = lpcDSBufferDesc->dwBufferBytes;
  slab->bytesPerFrame = ext.Format.nBlockAlign;
  slab->pcmBytes.assign(slab->byteSize, ext.Format.wBitsPerSample == 8u ? 128u : 0u);

  auto* buf = new (std::nothrow)
      DxcaDirectSoundBuffer(this, false, lpcDSBufferDesc->dwFlags, slab, voiceId);
  if (!buf) {
    slab->release();
    gState.freeVoice(voiceId);
    return DSERR_OUTOFMEMORY;
  }

  {
    dxca::protocol::ScopedHierarchicalCs slabLock(&slab->cs, dxca::protocol::LockLevel::Xapo);
    buf->uploadFullSlabLocked();
  }

  winedxca_submit_packet(DXCA_CMD_VOICE_CREATE, voiceId, nullptr, 0u, 1, &buf->lastLifecycleSeq_);
  buf->bindSlabToVoice();
  buf->pushVoiceParams();
  registerBuffer(buf);

  *lplpDirectSoundBuffer =
      static_cast<IDirectSoundBuffer*>(reinterpret_cast<IDirectSoundBuffer*>(buf));
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSound::DuplicateSoundBuffer(LPDIRECTSOUNDBUFFER lpDsbOriginal,
                                                     LPLPDIRECTSOUNDBUFFER lplpDsbDuplicate) {
  if (!initialized_) {
    return DSERR_UNINITIALIZED;
  }
  if (!lpDsbOriginal || !lplpDsbDuplicate) {
    return DSERR_INVALIDPARAM;
  }
  *lplpDsbDuplicate = nullptr;

  // Verify lpDsbOriginal belongs to this DirectSound device before dereferencing.
  DxcaDirectSoundBuffer* orig = nullptr;
  {
    dxca::protocol::ScopedHierarchicalCs devLock(&cs_, dxca::protocol::LockLevel::Lifecycle);
    for (DxcaDirectSoundBuffer* b : buffers_) {
      if (reinterpret_cast<IDirectSoundBuffer*>(b) == lpDsbOriginal) {
        if (b->tryAddRefInternal()) {
          orig = b;
        }
        break;
      }
    }
  }
  const uint32_t dupV = dxca::dsound::validateDsDuplicateBuffer(
      initialized_, orig != nullptr, orig ? orig->isPrimary_ : false,
      orig && orig->slab_ != nullptr, orig ? orig->flags_ : 0u);
  if (dupV != 0u) {
    if (orig) orig->releaseInternal();
    if (dupV == 1u) return DSERR_UNINITIALIZED;
    if (dupV == 3u) return DSERR_INVALIDCALL;
    return DSERR_INVALIDPARAM;
  }
  const uint32_t newVoiceId = gState.allocVoice();
  if (newVoiceId == 0u) {
    orig->releaseInternal();
    return DSERR_OUTOFMEMORY;
  }

  orig->slab_->addRef();
  auto* dup =
      new (std::nothrow) DxcaDirectSoundBuffer(this, false, orig->flags_, orig->slab_, newVoiceId);
  if (!dup) {
    orig->slab_->release();
    gState.freeVoice(newVoiceId);
    orig->releaseInternal();
    return DSERR_OUTOFMEMORY;
  }
  {
    dxca::protocol::ScopedHierarchicalCs origLock(&orig->cs_, dxca::protocol::LockLevel::Voice);
    dup->copyPlayStateFrom(*orig);
  }
  orig->releaseInternal();
  winedxca_submit_packet(DXCA_CMD_VOICE_CREATE, newVoiceId, nullptr, 0u, 1,
                         &dup->lastLifecycleSeq_);
  dup->bindSlabToVoice();
  dup->pushVoiceParams();
  registerBuffer(dup);

  *lplpDsbDuplicate = static_cast<IDirectSoundBuffer*>(reinterpret_cast<IDirectSoundBuffer*>(dup));
  return DS_OK;
}

class DxcaDirectSoundFullDuplex final : public IDirectSoundFullDuplex {
public:
  explicit DxcaDirectSoundFullDuplex(bool initialized) : initialized_(initialized) {
    gState.addObjCount();
  }
  ~DxcaDirectSoundFullDuplex() { gState.decObjCount(); }

  HRESULT WINAPI QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IDirectSoundFullDuplex)) {
      *ppv = static_cast<IDirectSoundFullDuplex*>(this);
      AddRef();
      return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
  }
  ULONG WINAPI AddRef() override { return static_cast<ULONG>(refCount_.addRef()); }
  ULONG WINAPI Release() override {
    const int32_t next = refCount_.release();
    if (next == 0) delete this;
    return static_cast<ULONG>(next);
  }
  HRESULT WINAPI Initialize(LPCGUID pcGuidCapture, LPCGUID pcGuidRender,
                            LPCDSCBUFFERDESC pcDSCBufferDesc, LPCDSBUFFERDESC pcDSBufferDesc,
                            HWND hWnd, DWORD dwLevel, LPLPDIRECTSOUNDCAPTUREBUFFER8 ppDSCBuffer8,
                            LPLPDIRECTSOUNDBUFFER8 ppDSBuffer8) override {
    if (initialized_) return DSERR_ALREADYINITIALIZED;
    const HRESULT hr =
        DirectSoundFullDuplexCreate(pcGuidCapture, pcGuidRender, pcDSCBufferDesc, pcDSBufferDesc,
                                    hWnd, dwLevel, nullptr, ppDSCBuffer8, ppDSBuffer8, nullptr);
    if (SUCCEEDED(hr)) {
      initialized_ = true;
    }
    return hr;
  }

private:
  dxca::protocol::TryAddRefCounter refCount_{1};
  bool initialized_;
};

class DxcaClassFactory final : public IClassFactory {
public:
  enum class Kind { Render7, Render8, Capture7, Capture8, FullDuplex, Private };
  explicit DxcaClassFactory(Kind kind) : kind_(kind) { gState.addObjCount(); }
  ~DxcaClassFactory() { gState.decObjCount(); }

  HRESULT WINAPI QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IClassFactory)) {
      *ppv = static_cast<IClassFactory*>(this);
      AddRef();
      return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
  }
  ULONG WINAPI AddRef() override { return static_cast<ULONG>(refCount_.addRef()); }
  ULONG WINAPI Release() override {
    const int32_t next = refCount_.release();
    if (next == 0) delete this;
    return static_cast<ULONG>(next);
  }
  HRESULT WINAPI CreateInstance(IUnknown* pUnkOuter, REFIID riid, void** ppv) override {
    if (pUnkOuter) return CLASS_E_NOAGGREGATION;
    if (!ppv) return E_POINTER;
    *ppv = nullptr;
    if (kind_ == Kind::Private) {
      return createDirectSoundPrivateInstance(riid, ppv);
    }
    if (kind_ == Kind::FullDuplex) {
      auto* obj = new (std::nothrow) DxcaDirectSoundFullDuplex(false);
      if (!obj) return E_OUTOFMEMORY;
      const HRESULT hr = obj->QueryInterface(riid, ppv);
      obj->Release();
      return hr;
    }
    if (kind_ == Kind::Capture7 || kind_ == Kind::Capture8) {
      return createDirectSoundCaptureInstance(kind_ == Kind::Capture8, riid, ppv);
    }
    auto* obj = new (std::nothrow) DxcaDirectSound(kind_ == Kind::Render8);
    if (!obj) return E_OUTOFMEMORY;
    const HRESULT hr = obj->QueryInterface(riid, ppv);
    obj->Release();
    return hr;
  }
  HRESULT WINAPI LockServer(BOOL fLock) override {
    if (fLock) {
      gState.addObjCount();
    } else {
      gState.decObjCount();
    }
    return S_OK;
  }

private:
  dxca::protocol::TryAddRefCounter refCount_{1};
  Kind kind_;
};

}  // namespace dxca::dsound::detail

using namespace dxca::dsound::detail;

extern "C" {

HRESULT WINAPI DirectSoundCreate(LPCGUID lpcGuid, LPDIRECTSOUND* ppDS, LPUNKNOWN pUnkOuter) {
  if (pUnkOuter) return DSERR_NOAGGREGATION;
  if (!ppDS) return DSERR_INVALIDPARAM;
  *ppDS = nullptr;
  auto* obj = new (std::nothrow) DxcaDirectSound(false);
  if (!obj) return DSERR_OUTOFMEMORY;
  const HRESULT hr = obj->Initialize(lpcGuid);
  if (FAILED(hr)) {
    obj->Release();
    return hr;
  }
  *ppDS = static_cast<IDirectSound*>(reinterpret_cast<IDirectSound*>(obj));
  return DS_OK;
}

HRESULT WINAPI DirectSoundCreate8(LPCGUID lpcGuid, LPDIRECTSOUND8* ppDS8, LPUNKNOWN pUnkOuter) {
  if (pUnkOuter) return DSERR_NOAGGREGATION;
  if (!ppDS8) return DSERR_INVALIDPARAM;
  *ppDS8 = nullptr;
  auto* obj = new (std::nothrow) DxcaDirectSound(true);
  if (!obj) return DSERR_OUTOFMEMORY;
  const HRESULT hr = obj->Initialize(lpcGuid);
  if (FAILED(hr)) {
    obj->Release();
    return hr;
  }
  *ppDS8 = obj;
  return DS_OK;
}

HRESULT WINAPI DirectSoundEnumerateA(LPDSENUMCALLBACKA cb, LPVOID ctx) {
  if (!cb) return DSERR_INVALIDPARAM;
  if (!cb(nullptr, "Primary Sound Driver", "", ctx)) return DS_OK;
  bool foundAny = false;
  char name[128] = {};
  for (uint32_t i = 0u; i < 16u; ++i) {
    if (winedxca_enumerate_device(0u, i, name, sizeof(name)) <= 0) break;
    foundAny = true;
    GUID g = kDefaultPlaybackGuid;
    g.Data4[7] = static_cast<BYTE>(g.Data4[7] + i);
    char mod[32] = {};
    std::snprintf(mod, sizeof(mod), "auhal%u", i);
    if (!cb(&g, name, mod, ctx)) return DS_OK;
  }
  if (!foundAny) {
    GUID g = kDefaultPlaybackGuid;
    cb(&g, "dxca CoreAudio AUHAL", "auhal0", ctx);
  }
  return DS_OK;
}

HRESULT WINAPI DirectSoundEnumerateW(LPDSENUMCALLBACKW cb, LPVOID ctx) {
  if (!cb) return DSERR_INVALIDPARAM;
  if (!cb(nullptr, L"Primary Sound Driver", L"", ctx)) return DS_OK;
  bool foundAny = false;
  char name[128] = {};
  for (uint32_t i = 0u; i < 16u; ++i) {
    if (winedxca_enumerate_device(0u, i, name, sizeof(name)) <= 0) break;
    foundAny = true;
    GUID g = kDefaultPlaybackGuid;
    g.Data4[7] = static_cast<BYTE>(g.Data4[7] + i);
    WCHAR wname[128] = {};
    MultiByteToWideChar(CP_UTF8, 0u, name, -1, wname, 128);
    char mod[32] = {};
    std::snprintf(mod, sizeof(mod), "auhal%u", i);
    WCHAR wmod[32] = {};
    for (size_t k = 0u; mod[k] != '\0' && k + 1u < 32u; ++k) {
      wmod[k] = static_cast<WCHAR>(static_cast<unsigned char>(mod[k]));
    }
    if (!cb(&g, wname, wmod, ctx)) return DS_OK;
  }
  if (!foundAny) {
    GUID g = kDefaultPlaybackGuid;
    cb(&g, L"dxca CoreAudio AUHAL", L"auhal0", ctx);
  }
  return DS_OK;
}

HRESULT WINAPI DirectSoundCaptureCreate(LPCGUID lpcGuid, LPDIRECTSOUNDCAPTURE* ppDSC,
                                        LPUNKNOWN pUnkOuter) {
  if (pUnkOuter) return DSERR_NOAGGREGATION;
  if (!ppDSC) return DSERR_INVALIDPARAM;
  *ppDSC = nullptr;
  void* obj = nullptr;
  const HRESULT hr = createDirectSoundCaptureInit(false, lpcGuid, &obj);
  if (FAILED(hr)) return hr;
  *ppDSC = static_cast<LPDIRECTSOUNDCAPTURE>(obj);
  return DS_OK;
}

HRESULT WINAPI DirectSoundCaptureCreate8(LPCGUID lpcGuid, LPDIRECTSOUNDCAPTURE8* ppDSC8,
                                         LPUNKNOWN pUnkOuter) {
  if (pUnkOuter) return DSERR_NOAGGREGATION;
  if (!ppDSC8) return DSERR_INVALIDPARAM;
  *ppDSC8 = nullptr;
  void* obj = nullptr;
  const HRESULT hr = createDirectSoundCaptureInit(true, lpcGuid, &obj);
  if (FAILED(hr)) return hr;
  *ppDSC8 = static_cast<LPDIRECTSOUNDCAPTURE8>(obj);
  return DS_OK;
}

HRESULT WINAPI DirectSoundCaptureEnumerateA(LPDSENUMCALLBACKA cb, LPVOID ctx) {
  if (!cb) return DSERR_INVALIDPARAM;
  if (!cb(nullptr, "Primary Sound Capture Driver", "", ctx)) return DS_OK;
  bool foundAny = false;
  char name[128] = {};
  for (uint32_t i = 0u; i < 16u; ++i) {
    if (winedxca_enumerate_device(1u, i, name, sizeof(name)) <= 0) break;
    foundAny = true;
    GUID g = kDefaultCaptureGuid;
    g.Data4[7] = static_cast<BYTE>(g.Data4[7] + i);
    char mod[32] = {};
    std::snprintf(mod, sizeof(mod), "capture%u", i);
    if (!cb(&g, name, mod, ctx)) return DS_OK;
  }
  if (!foundAny) {
    GUID g = kDefaultCaptureGuid;
    cb(&g, "dxca CoreAudio Capture", "capture0", ctx);
  }
  return DS_OK;
}

HRESULT WINAPI DirectSoundCaptureEnumerateW(LPDSENUMCALLBACKW cb, LPVOID ctx) {
  if (!cb) return DSERR_INVALIDPARAM;
  if (!cb(nullptr, L"Primary Sound Capture Driver", L"", ctx)) return DS_OK;
  bool foundAny = false;
  char name[128] = {};
  for (uint32_t i = 0u; i < 16u; ++i) {
    if (winedxca_enumerate_device(1u, i, name, sizeof(name)) <= 0) break;
    foundAny = true;
    GUID g = kDefaultCaptureGuid;
    g.Data4[7] = static_cast<BYTE>(g.Data4[7] + i);
    WCHAR wname[128] = {};
    MultiByteToWideChar(CP_UTF8, 0u, name, -1, wname, 128);
    char mod[32] = {};
    std::snprintf(mod, sizeof(mod), "capture%u", i);
    WCHAR wmod[32] = {};
    for (size_t k = 0u; mod[k] != '\0' && k + 1u < 32u; ++k) {
      wmod[k] = static_cast<WCHAR>(static_cast<unsigned char>(mod[k]));
    }
    if (!cb(&g, wname, wmod, ctx)) return DS_OK;
  }
  if (!foundAny) {
    GUID g = kDefaultCaptureGuid;
    cb(&g, L"dxca CoreAudio Capture", L"capture0", ctx);
  }
  return DS_OK;
}

HRESULT WINAPI GetDeviceID(LPCGUID pGuidSrc, LPGUID pGuidDest) {
  if (!pGuidSrc || !pGuidDest) return DSERR_INVALIDPARAM;
  uint32_t srcKind = 0u;
  if (IsEqualGUID(*pGuidSrc, DSDEVID_DefaultPlayback))
    srcKind = 1u;
  else if (IsEqualGUID(*pGuidSrc, DSDEVID_DefaultVoicePlayback))
    srcKind = 2u;
  else if (IsEqualGUID(*pGuidSrc, DSDEVID_DefaultCapture))
    srcKind = 3u;
  else if (IsEqualGUID(*pGuidSrc, DSDEVID_DefaultVoiceCapture))
    srcKind = 4u;
  else if (isEnumeratedGuid(*pGuidSrc, kDefaultPlaybackGuid) ||
           isEnumeratedGuid(*pGuidSrc, kDefaultCaptureGuid))
    srcKind = 5u;
  const uint32_t res = dxca::dsound::resolveDsGetDeviceId(srcKind);
  if (res == 1u) {
    *pGuidDest = kDefaultPlaybackGuid;
    return DS_OK;
  }
  if (res == 2u) {
    *pGuidDest = kDefaultCaptureGuid;
    return DS_OK;
  }
  if (res == 3u) {
    *pGuidDest = *pGuidSrc;
    return DS_OK;
  }
  return DSERR_NODRIVER;
}

HRESULT WINAPI DirectSoundFullDuplexCreate(LPCGUID pcGuidCapture, LPCGUID pcGuidRender,
                                           LPCDSCBUFFERDESC pcDSCBufferDesc,
                                           LPCDSBUFFERDESC pcDSBufferDesc, HWND hWnd, DWORD dwLevel,
                                           LPDIRECTSOUNDFULLDUPLEX* ppDSFD,
                                           LPDIRECTSOUNDCAPTUREBUFFER8* ppDSCBuffer8,
                                           LPDIRECTSOUNDBUFFER8* ppDSBuffer8, LPUNKNOWN pUnkOuter) {
  if (pUnkOuter) return DSERR_NOAGGREGATION;
  if (!pcDSCBufferDesc || !pcDSBufferDesc || !ppDSCBuffer8 || !ppDSBuffer8) {
    return DSERR_INVALIDPARAM;
  }
  *ppDSCBuffer8 = nullptr;
  *ppDSBuffer8 = nullptr;
  if (ppDSFD) *ppDSFD = nullptr;

  LPDIRECTSOUNDCAPTURE8 cap = nullptr;
  HRESULT hr = DirectSoundCaptureCreate8(pcGuidCapture, &cap, nullptr);
  if (FAILED(hr)) return hr;
  LPDIRECTSOUNDCAPTUREBUFFER capBuf = nullptr;
  hr = cap->CreateCaptureBuffer(pcDSCBufferDesc, &capBuf, nullptr);
  cap->Release();
  if (FAILED(hr)) return hr;

  LPDIRECTSOUND8 ds = nullptr;
  hr = DirectSoundCreate8(pcGuidRender, &ds, nullptr);
  if (FAILED(hr)) {
    capBuf->Release();
    return hr;
  }
  hr = ds->SetCooperativeLevel(hWnd, dwLevel);
  if (FAILED(hr)) {
    capBuf->Release();
    ds->Release();
    return hr;
  }
  LPDIRECTSOUNDBUFFER dsBuf = nullptr;
  hr = ds->CreateSoundBuffer(pcDSBufferDesc, &dsBuf, nullptr);
  ds->Release();
  if (FAILED(hr)) {
    capBuf->Release();
    return hr;
  }
  const HRESULT hrCapQi = capBuf->QueryInterface(IID_IDirectSoundCaptureBuffer8,
                                                 reinterpret_cast<void**>(ppDSCBuffer8));
  capBuf->Release();
  const HRESULT hrDsQi =
      dsBuf->QueryInterface(IID_IDirectSoundBuffer8, reinterpret_cast<void**>(ppDSBuffer8));
  dsBuf->Release();
  if (FAILED(hrCapQi) || FAILED(hrDsQi) || !*ppDSCBuffer8 || !*ppDSBuffer8) {
    if (*ppDSCBuffer8) {
      (*ppDSCBuffer8)->Release();
      *ppDSCBuffer8 = nullptr;
    }
    if (*ppDSBuffer8) {
      (*ppDSBuffer8)->Release();
      *ppDSBuffer8 = nullptr;
    }
    return FAILED(hrCapQi) ? hrCapQi : (FAILED(hrDsQi) ? hrDsQi : DSERR_INVALIDPARAM);
  }
  if (ppDSFD) {
    auto* fd = new (std::nothrow) DxcaDirectSoundFullDuplex(true);
    if (!fd) {
      (*ppDSCBuffer8)->Release();
      (*ppDSBuffer8)->Release();
      *ppDSCBuffer8 = nullptr;
      *ppDSBuffer8 = nullptr;
      return DSERR_OUTOFMEMORY;
    }
    *ppDSFD = fd;
  }
  return DS_OK;
}

HRESULT WINAPI DllGetClassObject(REFCLSID rclsid, REFIID riid, LPVOID* ppv) {
  if (!ppv) return E_POINTER;
  *ppv = nullptr;
  DxcaClassFactory::Kind kind{};
  if (IsEqualGUID(rclsid, CLSID_DirectSound)) {
    kind = DxcaClassFactory::Kind::Render7;
  } else if (IsEqualGUID(rclsid, CLSID_DirectSound8)) {
    kind = DxcaClassFactory::Kind::Render8;
  } else if (IsEqualGUID(rclsid, CLSID_DirectSoundCapture)) {
    kind = DxcaClassFactory::Kind::Capture7;
  } else if (IsEqualGUID(rclsid, CLSID_DirectSoundCapture8)) {
    kind = DxcaClassFactory::Kind::Capture8;
  } else if (IsEqualGUID(rclsid, CLSID_DirectSoundFullDuplex)) {
    kind = DxcaClassFactory::Kind::FullDuplex;
  } else if (IsEqualGUID(rclsid, kClsidDirectSoundPrivate)) {
    kind = DxcaClassFactory::Kind::Private;
  } else {
    return CLASS_E_CLASSNOTAVAILABLE;
  }
  auto* cf = new (std::nothrow) DxcaClassFactory(kind);
  if (!cf) return E_OUTOFMEMORY;
  const HRESULT hr = cf->QueryInterface(riid, ppv);
  cf->Release();
  return hr;
}

HRESULT WINAPI DllCanUnloadNow(void) {
  return gState.objCount() == 0 ? S_OK : S_FALSE;
}

}  // extern "C"
