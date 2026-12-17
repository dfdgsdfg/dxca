#define WIN32_LEAN_AND_MEAN
#define INITGUID

#include <windows.h>
#include <mmsystem.h>
#include <mmreg.h>
#include <ksmedia.h>
#include <dsound.h>

#include "dsound_math.hpp"
#include "winedxca_pe.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <new>
#include <vector>

namespace {

constexpr uint32_t kMaxVoices = 256u;
constexpr uint32_t kMaxBuffers = 4096u;
constexpr uint32_t kEaxEffectId = 63u;
constexpr uint32_t kEaxAuxSlotId = 1u;
constexpr uint32_t kMaxInlinePoolUpload = 4u * 1024u * 1024u;
constexpr uint32_t kEaxDeferredFlag = 0x80000000u;

constexpr GUID kEax20ListenerGuid = {
    0x0306A6A8u, 0xB224u, 0x11d2u, {0x99u, 0xE5u, 0x00u, 0x00u, 0xE8u, 0xD8u, 0xC7u, 0x22u}};
constexpr GUID kEax20BufferGuid = {
    0x0306A6A7u, 0xB224u, 0x11d2u, {0x99u, 0xE5u, 0x00u, 0x00u, 0xE8u, 0xD8u, 0xC7u, 0x22u}};

constexpr GUID kSubformatPcm = {
    0x00000001u, 0x0000u, 0x0010u, {0x80u, 0x00u, 0x00u, 0xaau, 0x00u, 0x38u, 0x9bu, 0x71u}};
constexpr GUID kSubformatIeeeFloat = {
    0x00000003u, 0x0000u, 0x0010u, {0x80u, 0x00u, 0x00u, 0xaau, 0x00u, 0x38u, 0x9bu, 0x71u}};

constexpr GUID kDefaultPlaybackGuid = {
    0xDEF00000u, 0x9C6Du, 0x47EDu, {0xAAu, 0xF1u, 0x4Du, 0xDAu, 0x8Fu, 0x2Bu, 0x5Cu, 0x03u}};
constexpr GUID kDefaultCaptureGuid = {
    0xDEF00001u, 0x9C6Du, 0x47EDu, {0xAAu, 0xF1u, 0x4Du, 0xDAu, 0x8Fu, 0x2Bu, 0x5Cu, 0x03u}};

struct Eax20ListenerProps {
  int32_t lRoom = -10000;
  int32_t lRoomHF = 0;
  float flRoomRolloffFactor = 0.0f;
  float flDecayTime = 1.49f;
  float flDecayHFRatio = 0.83f;
  int32_t lReflections = -2602;
  float flReflectionsDelay = 0.007f;
  int32_t lReverb = 200;
  float flReverbDelay = 0.011f;
  float flEnvironmentSize = 7.5f;
  float flEnvironmentDiffusion = 1.0f;
  float flAirAbsorptionHF = -5.0f;
  uint32_t dwFlags = 0x3Fu;
};

struct Eax20BufferProps {
  int32_t lDirect = 0;
  int32_t lDirectHF = 0;
  int32_t lRoom = 0;
  int32_t lRoomHF = 0;
  float flRoomRolloffFactor = 0.0f;
  int32_t lObstruction = 0;
  float flObstructionLFRatio = 0.0f;
  int32_t lOcclusion = 0;
  float flOcclusionLFRatio = 0.25f;
  float flOcclusionRoomRatio = 1.5f;
  int32_t lOutsideVolumeHF = 0;
  float flAirAbsorptionFactor = 1.0f;
  uint32_t dwFlags = 0x0Fu;
};

float eaxMbToGain(int32_t mb) noexcept {
  if (mb <= -10000) {
    return 0.0f;
  }
  return std::pow(10.0f, static_cast<float>(mb) / 2000.0f);
}

bool stagePoolSlice(const void* srcBytes, uint32_t byteLength, uint32_t* outPoolOffset) {
  uint32_t poolOff = 0u;
  if (!winedxca_alloc_pcm_slice(byteLength, 16u, &poolOff)) {
    return false;
  }
  uint8_t* poolBase = winedxca_pcm_pool_base();
  if (!poolBase) {
    return false;
  }
  std::memcpy(poolBase + poolOff, srcBytes, byteLength);
  *outPoolOffset = poolOff;
  return true;
}

bool isValidWaveFormat(const WAVEFORMATEX* wfx,
                       WAVEFORMATEXTENSIBLE* outExt,
                       uint32_t* outDxcaFmt) {
  if (!wfx || !outExt || !outDxcaFmt) {
    return false;
  }
  if (wfx->nChannels == 0u || wfx->nSamplesPerSec < 100u || wfx->nSamplesPerSec > 200000u ||
      wfx->wBitsPerSample == 0u || wfx->nBlockAlign == 0u) {
    return false;
  }
  const uint32_t expectedAlign =
      (static_cast<uint32_t>(wfx->nChannels) * static_cast<uint32_t>(wfx->wBitsPerSample)) / 8u;
  if (wfx->nBlockAlign != expectedAlign ||
      wfx->nAvgBytesPerSec != static_cast<DWORD>(wfx->nSamplesPerSec) * expectedAlign) {
    return false;
  }

  std::memset(outExt, 0, sizeof(*outExt));
  bool isFloat = (wfx->wFormatTag == WAVE_FORMAT_IEEE_FLOAT);
  if (wfx->wFormatTag == WAVE_FORMAT_EXTENSIBLE) {
    if (wfx->cbSize < sizeof(WAVEFORMATEXTENSIBLE) - sizeof(WAVEFORMATEX)) {
      return false;
    }
    std::memcpy(outExt, wfx, sizeof(WAVEFORMATEXTENSIBLE));
    if (IsEqualGUID(outExt->SubFormat, kSubformatIeeeFloat)) {
      isFloat = true;
    } else if (!IsEqualGUID(outExt->SubFormat, kSubformatPcm)) {
      return false;
    }
  } else {
    std::memcpy(&outExt->Format, wfx, sizeof(WAVEFORMATEX));
    outExt->Format.cbSize = 0u;
  }

  const uint32_t fmt = dxca::dsound::waveFormatToDxcaFormat(wfx->wFormatTag, wfx->nChannels,
                                                            wfx->wBitsPerSample, isFloat);
  if (fmt == 0u) {
    return false;
  }
  *outDxcaFmt = fmt;
  return true;
}

class DsGlobalState {
 public:
  void ensureInit() {
    if (!csReady_) {
      InitializeCriticalSection(&cs_);
      csReady_ = true;
    }
  }

  bool acquireSession() {
    ensureInit();
    EnterCriticalSection(&cs_);
    if (sessionRefs_ == 0u) {
      if (!winedxca_session_open()) {
        LeaveCriticalSection(&cs_);
        return false;
      }
      voicesUsed_.fill(false);
      buffersUsed_.fill(false);
      voicesUsed_[0] = true;
      buffersUsed_[0] = true;
    }
    ++sessionRefs_;
    LeaveCriticalSection(&cs_);
    return true;
  }

  void releaseSession() {
    if (!csReady_) {
      return;
    }
    EnterCriticalSection(&cs_);
    if (sessionRefs_ > 0u) {
      --sessionRefs_;
      if (sessionRefs_ == 0u) {
        winedxca_session_close();
      }
    }
    LeaveCriticalSection(&cs_);
  }

  uint32_t allocVoice() {
    EnterCriticalSection(&cs_);
    uint32_t found = 0u;
    for (uint32_t i = 1u; i < kMaxVoices; ++i) {
      if (!voicesUsed_[i]) {
        voicesUsed_[i] = true;
        found = i;
        break;
      }
    }
    LeaveCriticalSection(&cs_);
    return found;
  }

  void freeVoice(uint32_t id) {
    if (!csReady_ || id == 0u || id >= kMaxVoices) {
      return;
    }
    EnterCriticalSection(&cs_);
    voicesUsed_[id] = false;
    LeaveCriticalSection(&cs_);
  }

  uint32_t allocBuffer() {
    EnterCriticalSection(&cs_);
    uint32_t found = 0u;
    for (uint32_t i = 1u; i < kMaxBuffers; ++i) {
      if (!buffersUsed_[i]) {
        buffersUsed_[i] = true;
        found = i;
        break;
      }
    }
    LeaveCriticalSection(&cs_);
    return found;
  }

  void freeBuffer(uint32_t id) {
    if (!csReady_ || id == 0u || id >= kMaxBuffers) {
      return;
    }
    EnterCriticalSection(&cs_);
    buffersUsed_[id] = false;
    LeaveCriticalSection(&cs_);
  }

  LONG addObjCount() noexcept { return InterlockedIncrement(&activeObjects_); }
  LONG decObjCount() noexcept { return InterlockedDecrement(&activeObjects_); }
  LONG objCount() const noexcept { return activeObjects_; }

  CRITICAL_SECTION cs_{};
  bool csReady_ = false;
  uint32_t sessionRefs_ = 0u;
  LONG activeObjects_ = 0;
  std::array<bool, kMaxVoices> voicesUsed_{};
  std::array<bool, kMaxBuffers> buffersUsed_{};
};

DsGlobalState gState;

struct DsBufferSlab {
  LONG refCount = 1;
  uint32_t bufferId = 0u;
  WAVEFORMATEXTENSIBLE fmt{};
  uint32_t dxcaFormat = 0u;
  uint32_t byteSize = 0u;
  uint32_t bytesPerFrame = 0u;
  bool uploadedOnce = false;
  std::vector<uint8_t> pcmBytes{};
  CRITICAL_SECTION cs{};

  DsBufferSlab() { InitializeCriticalSection(&cs); }
  ~DsBufferSlab() { DeleteCriticalSection(&cs); }

  void addRef() noexcept { InterlockedIncrement(&refCount); }
  void release() {
    if (InterlockedDecrement(&refCount) == 0) {
      if (bufferId != 0u) {
        DxcaCmdBufferDeletePayload del{bufferId, 0u};
        winedxca_submit_packet(DXCA_CMD_BUFFER_DELETE, 0u, &del, sizeof(del), 1, nullptr);
        gState.freeBuffer(bufferId);
      }
      delete this;
    }
  }
};

class DxcaDirectSound;
class DxcaDirectSoundBuffer;

struct ActiveLock {
  void* p1 = nullptr;
  DWORD len1 = 0u;
  void* p2 = nullptr;
  DWORD len2 = 0u;
  uint32_t off1 = 0u;
  uint32_t off2 = 0u;
};

class DxcaDirectSoundBuffer final : public IDirectSoundBuffer8 {
 public:
  class ListenerTearoff final : public IDirectSound3DListener {
   public:
    explicit ListenerTearoff(DxcaDirectSoundBuffer* owner) : owner_(owner) {}
    HRESULT WINAPI QueryInterface(REFIID riid, void** ppv) override;
    ULONG WINAPI AddRef() override;
    ULONG WINAPI Release() override;
    HRESULT WINAPI GetAllParameters(LPDS3DLISTENER lpListener) override;
    HRESULT WINAPI GetDistanceFactor(LPD3DVALUE lpflDistanceFactor) override;
    HRESULT WINAPI GetDopplerFactor(LPD3DVALUE lpflDopplerFactor) override;
    HRESULT WINAPI GetOrientation(LPD3DVECTOR lpvOrientFront, LPD3DVECTOR lpvOrientTop) override;
    HRESULT WINAPI GetPosition(LPD3DVECTOR lpvPosition) override;
    HRESULT WINAPI GetRolloffFactor(LPD3DVALUE lpflRolloffFactor) override;
    HRESULT WINAPI GetVelocity(LPD3DVECTOR lpvVelocity) override;
    HRESULT WINAPI SetAllParameters(LPCDS3DLISTENER lpcListener, DWORD dwApply) override;
    HRESULT WINAPI SetDistanceFactor(D3DVALUE flDistanceFactor, DWORD dwApply) override;
    HRESULT WINAPI SetDopplerFactor(D3DVALUE flDopplerFactor, DWORD dwApply) override;
    HRESULT WINAPI SetOrientation(D3DVALUE xFront,
                                  D3DVALUE yFront,
                                  D3DVALUE zFront,
                                  D3DVALUE xTop,
                                  D3DVALUE yTop,
                                  D3DVALUE zTop,
                                  DWORD dwApply) override;
    HRESULT WINAPI SetPosition(D3DVALUE x, D3DVALUE y, D3DVALUE z, DWORD dwApply) override;
    HRESULT WINAPI SetRolloffFactor(D3DVALUE flRolloffFactor, DWORD dwApply) override;
    HRESULT WINAPI SetVelocity(D3DVALUE x, D3DVALUE y, D3DVALUE z, DWORD dwApply) override;
    HRESULT WINAPI CommitDeferredSettings() override;

   private:
    DxcaDirectSoundBuffer* owner_;
  };

  class Buffer3DTearoff final : public IDirectSound3DBuffer {
   public:
    explicit Buffer3DTearoff(DxcaDirectSoundBuffer* owner) : owner_(owner) {}
    HRESULT WINAPI QueryInterface(REFIID riid, void** ppv) override;
    ULONG WINAPI AddRef() override;
    ULONG WINAPI Release() override;
    HRESULT WINAPI GetAllParameters(LPDS3DBUFFER lpDs3dBuffer) override;
    HRESULT WINAPI GetConeAngles(LPDWORD lpdwInsideConeAngle,
                                 LPDWORD lpdwOutsideConeAngle) override;
    HRESULT WINAPI GetConeOrientation(LPD3DVECTOR lpvOrientation) override;
    HRESULT WINAPI GetConeOutsideVolume(LPLONG lplConeOutsideVolume) override;
    HRESULT WINAPI GetMaxDistance(LPD3DVALUE lpflMaxDistance) override;
    HRESULT WINAPI GetMinDistance(LPD3DVALUE lpflMinDistance) override;
    HRESULT WINAPI GetMode(LPDWORD lpwdMode) override;
    HRESULT WINAPI GetPosition(LPD3DVECTOR lpvPosition) override;
    HRESULT WINAPI GetVelocity(LPD3DVECTOR lpvVelocity) override;
    HRESULT WINAPI SetAllParameters(LPCDS3DBUFFER lpcDs3dBuffer, DWORD dwApply) override;
    HRESULT WINAPI SetConeAngles(DWORD dwInsideConeAngle,
                                 DWORD dwOutsideConeAngle,
                                 DWORD dwApply) override;
    HRESULT WINAPI SetConeOrientation(D3DVALUE x,
                                      D3DVALUE y,
                                      D3DVALUE z,
                                      DWORD dwApply) override;
    HRESULT WINAPI SetConeOutsideVolume(LONG lConeOutsideVolume, DWORD dwApply) override;
    HRESULT WINAPI SetMaxDistance(D3DVALUE flMaxDistance, DWORD dwApply) override;
    HRESULT WINAPI SetMinDistance(D3DVALUE flMinDistance, DWORD dwApply) override;
    HRESULT WINAPI SetMode(DWORD dwMode, DWORD dwApply) override;
    HRESULT WINAPI SetPosition(D3DVALUE x, D3DVALUE y, D3DVALUE z, DWORD dwApply) override;
    HRESULT WINAPI SetVelocity(D3DVALUE x, D3DVALUE y, D3DVALUE z, DWORD dwApply) override;

   private:
    DxcaDirectSoundBuffer* owner_;
  };

  class NotifyTearoff final : public IDirectSoundNotify {
   public:
    explicit NotifyTearoff(DxcaDirectSoundBuffer* owner) : owner_(owner) {}
    HRESULT WINAPI QueryInterface(REFIID riid, void** ppv) override;
    ULONG WINAPI AddRef() override;
    ULONG WINAPI Release() override;
    HRESULT WINAPI SetNotificationPositions(DWORD cPositionNotifies,
                                            LPCDSBPOSITIONNOTIFY lpcPositionNotifies) override;

   private:
    DxcaDirectSoundBuffer* owner_;
  };

  class KsPropertyTearoff final : public IKsPropertySet {
   public:
    explicit KsPropertyTearoff(DxcaDirectSoundBuffer* owner) : owner_(owner) {}
    HRESULT WINAPI QueryInterface(REFIID riid, void** ppv) override;
    ULONG WINAPI AddRef() override;
    ULONG WINAPI Release() override;
    HRESULT WINAPI Get(REFGUID guidPropSet,
                       ULONG dwPropID,
                       LPVOID pInstanceData,
                       ULONG cbInstanceData,
                       LPVOID pPropData,
                       ULONG cbPropData,
                       ULONG* pcbReturned) override;
    HRESULT WINAPI Set(REFGUID guidPropSet,
                       ULONG dwPropID,
                       LPVOID pInstanceData,
                       ULONG cbInstanceData,
                       LPVOID pPropData,
                       ULONG cbPropData) override;
    HRESULT WINAPI QuerySupport(REFGUID guidPropSet, ULONG dwPropID, ULONG* pTypeSupport) override;

   private:
    DxcaDirectSoundBuffer* owner_;
  };

  DxcaDirectSoundBuffer(DxcaDirectSound* device,
                        bool isPrimary,
                        DWORD flags,
                        DsBufferSlab* slab,
                        uint32_t voiceId);
  ~DxcaDirectSoundBuffer();

  // IUnknown + IDirectSoundBuffer8
  HRESULT WINAPI QueryInterface(REFIID riid, void** ppv) override;
  ULONG WINAPI AddRef() override;
  ULONG WINAPI Release() override;
  HRESULT WINAPI GetCaps(LPDSBCAPS lpDSBufferCaps) override;
  HRESULT WINAPI GetCurrentPosition(LPDWORD lpdwCurrentPlayCursor,
                                    LPDWORD lpdwCurrentWriteCursor) override;
  HRESULT WINAPI GetFormat(LPWAVEFORMATEX lpwfxFormat,
                           DWORD dwSizeAllocated,
                           LPDWORD lpdwSizeWritten) override;
  HRESULT WINAPI GetVolume(LPLONG lplVolume) override;
  HRESULT WINAPI GetPan(LPLONG lplpan) override;
  HRESULT WINAPI GetFrequency(LPDWORD lpdwFrequency) override;
  HRESULT WINAPI GetStatus(LPDWORD lpdwStatus) override;
  HRESULT WINAPI Initialize(LPDIRECTSOUND lpDirectSound, LPCDSBUFFERDESC lpcDSBufferDesc) override;
  HRESULT WINAPI Lock(DWORD dwOffset,
                      DWORD dwBytes,
                      LPVOID* ppvAudioPtr1,
                      LPDWORD pdwAudioBytes1,
                      LPVOID* ppvAudioPtr2,
                      LPDWORD pdwAudioBytes2,
                      DWORD dwFlags) override;
  HRESULT WINAPI Play(DWORD dwReserved1, DWORD dwReserved2, DWORD dwFlags) override;
  HRESULT WINAPI SetCurrentPosition(DWORD dwNewPosition) override;
  HRESULT WINAPI SetFormat(LPCWAVEFORMATEX lpcfxFormat) override;
  HRESULT WINAPI SetVolume(LONG lVolume) override;
  HRESULT WINAPI SetPan(LONG lPan) override;
  HRESULT WINAPI SetFrequency(DWORD dwFrequency) override;
  HRESULT WINAPI Stop() override;
  HRESULT WINAPI Unlock(LPVOID pvAudioPtr1,
                        DWORD dwAudioBytes1,
                        LPVOID pvAudioPtr2,
                        DWORD dwAudioBytes2) override;
  HRESULT WINAPI Restore() override;
  HRESULT WINAPI SetFX(DWORD dwEffectsCount,
                       LPDSEFFECTDESC pDSFXDesc,
                       LPDWORD pdwResultCodes) override;
  HRESULT WINAPI AcquireResources(DWORD dwFlags,
                                  DWORD dwEffectsCount,
                                  LPDWORD pdwResultCodes) override;
  HRESULT WINAPI GetObjectInPath(REFGUID rguidObject,
                                 DWORD dwIndex,
                                 REFGUID rguidInterface,
                                 LPVOID* ppObject) override;

  void pollNotifyTick();
  void flushDeferred3D();
  bool pushVoiceParams();
  bool uploadFullSlabLocked();
  bool patchSlabSliceLocked(uint32_t dstOff, uint32_t bytes);
  void bindSlabToVoice();
  void copyPlayStateFrom(const DxcaDirectSoundBuffer& src);

  DxcaDirectSound* device_;
  bool isPrimary_;
  DWORD flags_;
  DsBufferSlab* slab_;
  uint32_t voiceId_;

  LONG refCount_ = 1;
  CRITICAL_SECTION cs_{};

  LONG volumeMb_ = 0;
  LONG panMb_ = 0;
  DWORD frequency_ = 48000u;
  bool playing_ = false;
  bool looping_ = false;
  uint32_t trackedPlayByte_ = 0u;
  uint32_t lastLifecycleSeq_ = 0u;
  uint32_t lastNotifyPos_ = 0u;
  bool notifyWasPlaying_ = false;

  WAVEFORMATEXTENSIBLE primaryFmt_{};
  std::vector<ActiveLock> activeLocks_{};
  std::vector<DSBPOSITIONNOTIFY> notifies_{};

  DS3DBUFFER ds3dCommitted_{};
  DS3DBUFFER ds3dDeferred_{};
  bool ds3dDirty_ = false;

  Eax20BufferProps eaxBufCommitted_{};
  Eax20BufferProps eaxBufDeferred_{};

  ListenerTearoff listenerTearoff_{this};
  Buffer3DTearoff buffer3dTearoff_{this};
  NotifyTearoff notifyTearoff_{this};
  KsPropertyTearoff ksTearoff_{this};
};

class DxcaDirectSound final : public IDirectSound8 {
 public:
  DxcaDirectSound();
  ~DxcaDirectSound();

  HRESULT WINAPI QueryInterface(REFIID riid, void** ppv) override;
  ULONG WINAPI AddRef() override;
  ULONG WINAPI Release() override;
  HRESULT WINAPI CreateSoundBuffer(LPCDSBUFFERDESC lpcDSBufferDesc,
                                   LPLPDIRECTSOUNDBUFFER lplpDirectSoundBuffer,
                                   IUnknown* pUnkOuter) override;
  HRESULT WINAPI GetCaps(LPDSCAPS lpDSCaps) override;
  HRESULT WINAPI DuplicateSoundBuffer(LPDIRECTSOUNDBUFFER lpDsbOriginal,
                                      LPLPDIRECTSOUNDBUFFER lplpDsbDuplicate) override;
  HRESULT WINAPI SetCooperativeLevel(HWND hwnd, DWORD dwLevel) override;
  HRESULT WINAPI Compact() override;
  HRESULT WINAPI GetSpeakerConfig(LPDWORD lpdwSpeakerConfig) override;
  HRESULT WINAPI SetSpeakerConfig(DWORD dwSpeakerConfig) override;
  HRESULT WINAPI Initialize(LPCGUID lpcGuid) override;
  HRESULT WINAPI VerifyCertification(LPDWORD pdwCertified) override;

  void registerBuffer(DxcaDirectSoundBuffer* buf);
  void unregisterBuffer(DxcaDirectSoundBuffer* buf);
  void ensureNotifyThread();
  void commitAllDeferred3D();
  void pushListenerToUnix();
  void commitEaxListenerToUnix();

  LONG refCount_ = 1;
  bool initialized_ = false;
  bool sessionAcquired_ = false;
  bool coopSet_ = false;
  DWORD coopLevel_ = DSSCL_NORMAL;
  HWND coopHwnd_ = nullptr;
  DWORD speakerConfig_ = DSSPEAKER_STEREO;

  CRITICAL_SECTION cs_{};
  std::vector<DxcaDirectSoundBuffer*> buffers_{};
  DxcaDirectSoundBuffer* primaryBuffer_ = nullptr;

  HANDLE notifyStopEvent_ = nullptr;
  HANDLE notifyThread_ = nullptr;

  DS3DLISTENER listenerCommitted_{};
  DS3DLISTENER listenerDeferred_{};
  bool listenerDirty_ = false;

  Eax20ListenerProps eaxCommitted_{};
  Eax20ListenerProps eaxDeferred_{};
};

DWORD WINAPI notifyWatcherProc(LPVOID param) {
  auto* ds = static_cast<DxcaDirectSound*>(param);
  while (WaitForSingleObject(ds->notifyStopEvent_, 2u) == WAIT_TIMEOUT) {
    EnterCriticalSection(&ds->cs_);
    std::vector<DxcaDirectSoundBuffer*> snapshot = ds->buffers_;
    for (auto* b : snapshot) {
      b->AddRef();
    }
    LeaveCriticalSection(&ds->cs_);

    for (auto* b : snapshot) {
      b->pollNotifyTick();
      b->Release();
    }
  }
  return 0u;
}

DxcaDirectSound::DxcaDirectSound() {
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
  EnterCriticalSection(&cs_);
  th = notifyThread_;
  ev = notifyStopEvent_;
  notifyThread_ = nullptr;
  notifyStopEvent_ = nullptr;
  LeaveCriticalSection(&cs_);

  if (ev) {
    SetEvent(ev);
  }
  if (th) {
    WaitForSingleObject(th, 2000u);
    CloseHandle(th);
  }
  if (ev) {
    CloseHandle(ev);
  }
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
  if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IDirectSound) ||
      IsEqualGUID(riid, IID_IDirectSound8)) {
    *ppv = static_cast<IDirectSound8*>(this);
    AddRef();
    return S_OK;
  }
  *ppv = nullptr;
  return E_NOINTERFACE;
}

ULONG WINAPI DxcaDirectSound::AddRef() {
  return static_cast<ULONG>(InterlockedIncrement(&refCount_));
}

ULONG WINAPI DxcaDirectSound::Release() {
  const LONG next = InterlockedDecrement(&refCount_);
  if (next == 0) {
    delete this;
  }
  return static_cast<ULONG>(next);
}

HRESULT WINAPI DxcaDirectSound::Initialize(LPCGUID lpcGuid) {
  if (initialized_) {
    return DSERR_ALREADYINITIALIZED;
  }
  if (lpcGuid != nullptr && !IsEqualGUID(*lpcGuid, GUID_NULL) &&
      !IsEqualGUID(*lpcGuid, DSDEVID_DefaultPlayback) &&
      !IsEqualGUID(*lpcGuid, DSDEVID_DefaultVoicePlayback) &&
      !IsEqualGUID(*lpcGuid, kDefaultPlaybackGuid)) {
    return DSERR_NODRIVER;
  }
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
  if (dwLevel < DSSCL_NORMAL || dwLevel > DSSCL_WRITEPRIMARY) {
    return DSERR_INVALIDPARAM;
  }
  if (!hwnd && dwLevel != DSSCL_NORMAL) {
    return DSERR_INVALIDPARAM;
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
  if (!lpDSCaps || lpDSCaps->dwSize < sizeof(DSCAPS)) {
    return DSERR_INVALIDPARAM;
  }
  const DWORD sz = lpDSCaps->dwSize;
  std::memset(lpDSCaps, 0, sz);
  lpDSCaps->dwSize = sz;
  lpDSCaps->dwFlags = DSCAPS_PRIMARYMONO | DSCAPS_PRIMARYSTEREO | DSCAPS_PRIMARY8BIT |
                      DSCAPS_PRIMARY16BIT | DSCAPS_CONTINUOUSRATE | DSCAPS_SECONDARYMONO |
                      DSCAPS_SECONDARYSTEREO | DSCAPS_SECONDARY8BIT | DSCAPS_SECONDARY16BIT;
  lpDSCaps->dwMinSecondarySampleRate = DSBFREQUENCY_MIN;
  lpDSCaps->dwMaxSecondarySampleRate = DSBFREQUENCY_MAX;
  lpDSCaps->dwPrimaryBuffers = 1u;
  lpDSCaps->dwMaxHwMixingAllBuffers = 128u;
  lpDSCaps->dwMaxHwMixingStaticBuffers = 128u;
  lpDSCaps->dwMaxHwMixingStreamingBuffers = 128u;
  lpDSCaps->dwFreeHwMixingAllBuffers = 120u;
  lpDSCaps->dwFreeHwMixingStaticBuffers = 120u;
  lpDSCaps->dwFreeHwMixingStreamingBuffers = 120u;
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSound::Compact() {
  if (!initialized_) {
    return DSERR_UNINITIALIZED;
  }
  if (!coopSet_ || coopLevel_ < DSSCL_PRIORITY) {
    return DSERR_PRIOLEVELNEEDED;
  }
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

void DxcaDirectSound::registerBuffer(DxcaDirectSoundBuffer* buf) {
  EnterCriticalSection(&cs_);
  buffers_.push_back(buf);
  if (buf->isPrimary_) {
    primaryBuffer_ = buf;
  }
  LeaveCriticalSection(&cs_);
}

void DxcaDirectSound::unregisterBuffer(DxcaDirectSoundBuffer* buf) {
  EnterCriticalSection(&cs_);
  buffers_.erase(std::remove(buffers_.begin(), buffers_.end(), buf), buffers_.end());
  if (primaryBuffer_ == buf) {
    primaryBuffer_ = nullptr;
  }
  LeaveCriticalSection(&cs_);
}

void DxcaDirectSound::ensureNotifyThread() {
  EnterCriticalSection(&cs_);
  if (!notifyThread_) {
    notifyStopEvent_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (notifyStopEvent_) {
      notifyThread_ = CreateThread(nullptr, 0u, notifyWatcherProc, this, 0u, nullptr);
    }
  }
  LeaveCriticalSection(&cs_);
}

void DxcaDirectSound::pushListenerToUnix() {
  DxcaCmdListenerPayload lp{};
  lp.pos[0] = listenerCommitted_.vPosition.x;
  lp.pos[1] = listenerCommitted_.vPosition.y;
  lp.pos[2] = -listenerCommitted_.vPosition.z;
  lp.vel[0] = listenerCommitted_.vVelocity.x;
  lp.vel[1] = listenerCommitted_.vVelocity.y;
  lp.vel[2] = -listenerCommitted_.vVelocity.z;
  lp.at[0] = listenerCommitted_.vOrientFront.x;
  lp.at[1] = listenerCommitted_.vOrientFront.y;
  lp.at[2] = -listenerCommitted_.vOrientFront.z;
  lp.up[0] = listenerCommitted_.vOrientTop.x;
  lp.up[1] = listenerCommitted_.vOrientTop.y;
  lp.up[2] = -listenerCommitted_.vOrientTop.z;
  lp.gain = 1.0f;
  winedxca_submit_packet(DXCA_CMD_SET_LISTENER, 0u, &lp, sizeof(lp), 0, nullptr);

  const DxcaRuntimeConfig* cfg = winedxca_get_config();
  DxcaCmdGlobalModelPayload gm{};
  gm.distanceModel = DXCA_DIST_INVERSE_CLAMPED;
  gm.dopplerFactor = listenerCommitted_.flDopplerFactor;
  gm.dopplerVelocity = 1.0f;
  gm.speedOfSound = 343.3f * (listenerCommitted_.flDistanceFactor > 0.0f
                                  ? (1.0f / listenerCommitted_.flDistanceFactor)
                                  : 1.0f);
  gm.resamplerMode = cfg ? cfg->resamplerMode : DXCA_RESAMPLER_LINEAR;
  gm.eaxEnabled = cfg ? cfg->eaxEnabled : 1u;
  winedxca_submit_packet(DXCA_CMD_SET_GLOBAL_MODEL, 0u, &gm, sizeof(gm), 0, nullptr);
}

void DxcaDirectSound::commitEaxListenerToUnix() {
  const DxcaRuntimeConfig* cfg = winedxca_get_config();
  if (cfg && cfg->eaxEnabled == 0u) {
    return;
  }
  const float roomGain = eaxMbToGain(eaxCommitted_.lRoom);
  DxcaCmdEfxEffectPayload eff{};
  eff.effectId = kEaxEffectId;
  eff.effectType = DXCA_EFX_EFFECT_EAXREVERB;
  eff.density = 1.0f;
  eff.diffusion = std::clamp(eaxCommitted_.flEnvironmentDiffusion, 0.0f, 1.0f);
  eff.gain = std::clamp(roomGain * 0.45f, 0.0f, 1.0f);
  eff.gainHf = std::clamp(eaxMbToGain(eaxCommitted_.lRoomHF), 0.0f, 1.0f);
  eff.gainLf = 1.0f;
  eff.decayTime = std::clamp(eaxCommitted_.flDecayTime, 0.1f, 20.0f);
  eff.decayHfRatio = std::clamp(eaxCommitted_.flDecayHFRatio, 0.1f, 2.0f);
  eff.reflectionsGain = std::clamp(eaxMbToGain(eaxCommitted_.lReflections), 0.0f, 3.16f);
  eff.reflectionsDelay = std::clamp(eaxCommitted_.flReflectionsDelay, 0.0f, 0.3f);
  eff.lateReverbGain = std::clamp(eaxMbToGain(eaxCommitted_.lReverb), 0.0f, 10.0f);
  eff.lateReverbDelay = std::clamp(eaxCommitted_.flReverbDelay, 0.0f, 0.1f);
  eff.airAbsorptionGainHf = std::clamp(eaxMbToGain(static_cast<int32_t>(
      std::lround(eaxCommitted_.flAirAbsorptionHF))), 0.892f, 1.0f);
  eff.roomRolloffFactor = std::clamp(eaxCommitted_.flRoomRolloffFactor, 0.0f, 10.0f);
  eff.decayHfLimit = (eaxCommitted_.dwFlags & 0x20u) ? 1u : 0u;
  winedxca_submit_packet(DXCA_CMD_EFX_EFFECT_SET, 0u, &eff, sizeof(eff), 1, nullptr);

  DxcaCmdEfxSlotPayload slot{kEaxAuxSlotId, kEaxEffectId, 1.0f, 1u};
  winedxca_submit_packet(DXCA_CMD_EFX_SLOT_SET, 0u, &slot, sizeof(slot), 1, nullptr);
}

void DxcaDirectSound::commitAllDeferred3D() {
  if (listenerDirty_) {
    listenerCommitted_ = listenerDeferred_;
    listenerDirty_ = false;
  }
  pushListenerToUnix();

  EnterCriticalSection(&cs_);
  std::vector<DxcaDirectSoundBuffer*> snapshot = buffers_;
  for (auto* b : snapshot) {
    b->AddRef();
  }
  LeaveCriticalSection(&cs_);

  for (auto* b : snapshot) {
    b->flushDeferred3D();
    b->Release();
  }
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
  if (lpcDSBufferDesc->dwSize < sizeof(DSBUFFERDESC1)) {
    return DSERR_INVALIDPARAM;
  }

  const bool isPrimary = (lpcDSBufferDesc->dwFlags & DSBCAPS_PRIMARYBUFFER) != 0u;
  if (isPrimary) {
    if (lpcDSBufferDesc->dwBufferBytes != 0u || lpcDSBufferDesc->lpwfxFormat != nullptr ||
        (lpcDSBufferDesc->dwFlags & (DSBCAPS_CTRLFREQUENCY | DSBCAPS_CTRLPOSITIONNOTIFY)) != 0u) {
      return DSERR_INVALIDPARAM;
    }
    auto* buf = new (std::nothrow)
        DxcaDirectSoundBuffer(this, true, lpcDSBufferDesc->dwFlags, nullptr, 0u);
    if (!buf) {
      return DSERR_OUTOFMEMORY;
    }
    registerBuffer(buf);
    *lplpDirectSoundBuffer = static_cast<IDirectSoundBuffer*>(
        reinterpret_cast<IDirectSoundBuffer*>(buf));
    return DS_OK;
  }

  if ((lpcDSBufferDesc->dwFlags & (DSBCAPS_CTRL3D | DSBCAPS_CTRLPAN)) ==
      (DSBCAPS_CTRL3D | DSBCAPS_CTRLPAN)) {
    return DSERR_INVALIDPARAM;
  }

  if (!lpcDSBufferDesc->lpwfxFormat || lpcDSBufferDesc->dwBufferBytes < DSBSIZE_MIN ||
      lpcDSBufferDesc->dwBufferBytes > DSBSIZE_MAX) {
    return DSERR_INVALIDPARAM;
  }
  WAVEFORMATEXTENSIBLE ext{};
  uint32_t dxcaFmt = 0u;
  if (!isValidWaveFormat(lpcDSBufferDesc->lpwfxFormat, &ext, &dxcaFmt)) {
    return DSERR_BADFORMAT;
  }
  if ((lpcDSBufferDesc->dwBufferBytes % ext.Format.nBlockAlign) != 0u) {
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

  EnterCriticalSection(&slab->cs);
  buf->uploadFullSlabLocked();
  LeaveCriticalSection(&slab->cs);

  winedxca_submit_packet(DXCA_CMD_VOICE_CREATE, voiceId, nullptr, 0u, 1, &buf->lastLifecycleSeq_);
  buf->bindSlabToVoice();
  buf->pushVoiceParams();
  registerBuffer(buf);

  *lplpDirectSoundBuffer = static_cast<IDirectSoundBuffer*>(
      reinterpret_cast<IDirectSoundBuffer*>(buf));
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

  auto* orig = static_cast<DxcaDirectSoundBuffer*>(
      reinterpret_cast<DxcaDirectSoundBuffer*>(lpDsbOriginal));
  if (orig->isPrimary_ || !orig->slab_) {
    return DSERR_INVALIDPARAM;
  }
  const uint32_t newVoiceId = gState.allocVoice();
  if (newVoiceId == 0u) {
    return DSERR_OUTOFMEMORY;
  }

  orig->slab_->addRef();
  auto* dup = new (std::nothrow)
      DxcaDirectSoundBuffer(this, false, orig->flags_, orig->slab_, newVoiceId);
  if (!dup) {
    orig->slab_->release();
    gState.freeVoice(newVoiceId);
    return DSERR_OUTOFMEMORY;
  }
  dup->copyPlayStateFrom(*orig);
  winedxca_submit_packet(DXCA_CMD_VOICE_CREATE, newVoiceId, nullptr, 0u, 1,
                         &dup->lastLifecycleSeq_);
  dup->bindSlabToVoice();
  dup->pushVoiceParams();
  registerBuffer(dup);

  *lplpDsbDuplicate = static_cast<IDirectSoundBuffer*>(
      reinterpret_cast<IDirectSoundBuffer*>(dup));
  return DS_OK;
}

DxcaDirectSoundBuffer::DxcaDirectSoundBuffer(DxcaDirectSound* device,
                                             bool isPrimary,
                                             DWORD flags,
                                             DsBufferSlab* slab,
                                             uint32_t voiceId)
    : device_(device), isPrimary_(isPrimary), flags_(flags), slab_(slab), voiceId_(voiceId) {
  InitializeCriticalSection(&cs_);
  gState.addObjCount();
  if (device_) {
    device_->AddRef();
  }
  if (slab_) {
    frequency_ = slab_->fmt.Format.nSamplesPerSec;
  }
  primaryFmt_.Format.wFormatTag = WAVE_FORMAT_PCM;
  primaryFmt_.Format.nChannels = 2u;
  primaryFmt_.Format.nSamplesPerSec = 44100u;
  primaryFmt_.Format.wBitsPerSample = 16u;
  primaryFmt_.Format.nBlockAlign = 4u;
  primaryFmt_.Format.nAvgBytesPerSec = 44100u * 4u;

  ds3dCommitted_.dwSize = sizeof(DS3DBUFFER);
  ds3dCommitted_.dwInsideConeAngle = DS3D_DEFAULTCONEANGLE;
  ds3dCommitted_.dwOutsideConeAngle = DS3D_DEFAULTCONEANGLE;
  ds3dCommitted_.vConeOrientation = {0.0f, 0.0f, 1.0f};
  ds3dCommitted_.lConeOutsideVolume = DS3D_DEFAULTCONEOUTSIDEVOLUME;
  ds3dCommitted_.flMinDistance = DS3D_DEFAULTMINDISTANCE;
  ds3dCommitted_.flMaxDistance = DS3D_DEFAULTMAXDISTANCE;
  ds3dCommitted_.dwMode = (flags_ & DSBCAPS_CTRL3D) ? DS3DMODE_NORMAL : DS3DMODE_DISABLE;
  ds3dDeferred_ = ds3dCommitted_;
}

DxcaDirectSoundBuffer::~DxcaDirectSoundBuffer() {
  if (device_) {
    device_->unregisterBuffer(this);
  }
  if (voiceId_ != 0u) {
    winedxca_submit_packet(DXCA_CMD_VOICE_DELETE, voiceId_, nullptr, 0u, 1, nullptr);
    gState.freeVoice(voiceId_);
  }
  if (slab_) {
    slab_->release();
    slab_ = nullptr;
  }
  DeleteCriticalSection(&cs_);
  if (device_) {
    device_->Release();
    device_ = nullptr;
  }
  gState.decObjCount();
}

HRESULT WINAPI DxcaDirectSoundBuffer::QueryInterface(REFIID riid, void** ppv) {
  if (!ppv) {
    return E_POINTER;
  }
  if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IDirectSoundBuffer) ||
      (!isPrimary_ && IsEqualGUID(riid, IID_IDirectSoundBuffer8))) {
    *ppv = static_cast<IDirectSoundBuffer8*>(this);
    AddRef();
    return S_OK;
  }
  if (isPrimary_ && IsEqualGUID(riid, IID_IDirectSound3DListener)) {
    *ppv = &listenerTearoff_;
    AddRef();
    return S_OK;
  }
  if (!isPrimary_ && (flags_ & DSBCAPS_CTRL3D) && IsEqualGUID(riid, IID_IDirectSound3DBuffer)) {
    *ppv = &buffer3dTearoff_;
    AddRef();
    return S_OK;
  }
  if (!isPrimary_ && (flags_ & DSBCAPS_CTRLPOSITIONNOTIFY) &&
      IsEqualGUID(riid, IID_IDirectSoundNotify)) {
    *ppv = &notifyTearoff_;
    AddRef();
    return S_OK;
  }
  if (IsEqualGUID(riid, IID_IKsPropertySet)) {
    *ppv = &ksTearoff_;
    AddRef();
    return S_OK;
  }
  *ppv = nullptr;
  return E_NOINTERFACE;
}

ULONG WINAPI DxcaDirectSoundBuffer::AddRef() {
  return static_cast<ULONG>(InterlockedIncrement(&refCount_));
}

ULONG WINAPI DxcaDirectSoundBuffer::Release() {
  const LONG next = InterlockedDecrement(&refCount_);
  if (next == 0) {
    delete this;
  }
  return static_cast<ULONG>(next);
}

bool DxcaDirectSoundBuffer::uploadFullSlabLocked() {
  if (!slab_) {
    return false;
  }
  if (slab_->byteSize <= kMaxInlinePoolUpload) {
    uint32_t poolOff = 0u;
    if (stagePoolSlice(slab_->pcmBytes.data(), slab_->byteSize, &poolOff)) {
      DxcaCmdBufferDataPayload p{};
      p.bufferId = slab_->bufferId;
      p.format = slab_->dxcaFormat;
      p.sampleRate = slab_->fmt.Format.nSamplesPerSec;
      p.poolOffset = poolOff;
      p.byteLength = slab_->byteSize;
      if (winedxca_submit_packet(DXCA_CMD_BUFFER_DATA, 0u, &p, sizeof(p), 1, nullptr)) {
        slab_->uploadedOnce = true;
        return true;
      }
    }
  }
  if (winedxca_upload_buffer_sync(slab_->bufferId, slab_->dxcaFormat,
                                  slab_->fmt.Format.nSamplesPerSec, slab_->pcmBytes.data(),
                                  slab_->byteSize)) {
    slab_->uploadedOnce = true;
    return true;
  }
  return false;
}

bool DxcaDirectSoundBuffer::patchSlabSliceLocked(uint32_t dstOff, uint32_t bytes) {
  if (!slab_ || bytes == 0u) {
    return false;
  }
  if (!slab_->uploadedOnce || (dstOff == 0u && bytes == slab_->byteSize) ||
      bytes > kMaxInlinePoolUpload) {
    return uploadFullSlabLocked();
  }
  uint32_t poolOff = 0u;
  if (!stagePoolSlice(slab_->pcmBytes.data() + dstOff, bytes, &poolOff)) {
    return uploadFullSlabLocked();
  }
  DxcaCmdBufferPatchPayload patch{};
  patch.bufferId = slab_->bufferId;
  patch.format = slab_->dxcaFormat;
  patch.sampleRate = slab_->fmt.Format.nSamplesPerSec;
  patch.poolOffset = poolOff;
  patch.dstByteOffset = dstOff;
  patch.byteLength = bytes;
  return winedxca_submit_packet(DXCA_CMD_BUFFER_PATCH, 0u, &patch, sizeof(patch), 1, nullptr) != 0;
}

void DxcaDirectSoundBuffer::bindSlabToVoice() {
  if (!slab_ || voiceId_ == 0u) {
    return;
  }
  DxcaCmdVoiceBufferPayload vb{slab_->bufferId, 0u};
  winedxca_submit_packet(DXCA_CMD_VOICE_SET_BUFFER, voiceId_, &vb, sizeof(vb), 1,
                         &lastLifecycleSeq_);
}

void DxcaDirectSoundBuffer::copyPlayStateFrom(const DxcaDirectSoundBuffer& src) {
  volumeMb_ = src.volumeMb_;
  panMb_ = src.panMb_;
  frequency_ = src.frequency_;
  ds3dCommitted_ = src.ds3dCommitted_;
  ds3dDeferred_ = src.ds3dDeferred_;
  eaxBufCommitted_ = src.eaxBufCommitted_;
  eaxBufDeferred_ = src.eaxBufDeferred_;
}

bool DxcaDirectSoundBuffer::pushVoiceParams() {
  if (isPrimary_ || voiceId_ == 0u || !slab_) {
    return false;
  }
  DxcaCmdVoiceParamsPayload vp{};
  vp.gain = dxca::dsound::dsoundVolumeMbToGain(volumeMb_);
  const uint32_t baseRate = slab_->fmt.Format.nSamplesPerSec;
  vp.pitch = baseRate > 0u ? (static_cast<float>(frequency_) / static_cast<float>(baseRate)) : 1.0f;
  vp.looping = looping_ ? 1u : 0u;
  vp.pan = dxca::dsound::dsoundPanMbToNormalized(panMb_);
  vp.minGain = 0.0f;
  vp.maxGain = 1.0f;

  uint32_t mask = DXCA_VPARAM_GAIN | DXCA_VPARAM_PITCH | DXCA_VPARAM_LOOPING | DXCA_VPARAM_PAN |
                  DXCA_VPARAM_MIN_GAIN | DXCA_VPARAM_MAX_GAIN;

  const bool use3D = (flags_ & DSBCAPS_CTRL3D) && (ds3dCommitted_.dwMode != DS3DMODE_DISABLE);
  if (use3D) {
    vp.refDist = std::max(0.01f, ds3dCommitted_.flMinDistance);
    vp.maxDist = std::max(vp.refDist, ds3dCommitted_.flMaxDistance);
    vp.rolloff = device_ ? device_->listenerCommitted_.flRolloffFactor : 1.0f;
    vp.pos[0] = ds3dCommitted_.vPosition.x;
    vp.pos[1] = ds3dCommitted_.vPosition.y;
    vp.pos[2] = -ds3dCommitted_.vPosition.z;
    vp.vel[0] = ds3dCommitted_.vVelocity.x;
    vp.vel[1] = ds3dCommitted_.vVelocity.y;
    vp.vel[2] = -ds3dCommitted_.vVelocity.z;
    vp.sourceRelative = (ds3dCommitted_.dwMode == DS3DMODE_HEADRELATIVE) ? 1u : 0u;
  } else {
    vp.refDist = 1.0f;
    vp.maxDist = 1.0e6f;
    vp.rolloff = 0.0f;
    vp.sourceRelative = 1u;
  }
  mask |= DXCA_VPARAM_REF_DIST | DXCA_VPARAM_MAX_DIST | DXCA_VPARAM_ROLLOFF |
          DXCA_VPARAM_POSITION | DXCA_VPARAM_VELOCITY | DXCA_VPARAM_SOURCE_REL;
  vp.paramMask = mask;
  winedxca_submit_packet(DXCA_CMD_VOICE_SET_PARAMS, voiceId_, &vp, sizeof(vp), 0, nullptr);

  if (use3D) {
    DxcaCmdVoiceEfxPayload vefx{};
    vefx.direction[0] = ds3dCommitted_.vConeOrientation.x;
    vefx.direction[1] = ds3dCommitted_.vConeOrientation.y;
    vefx.direction[2] = -ds3dCommitted_.vConeOrientation.z;
    constexpr float kDegToRad = 3.14159265358979f / 180.0f;
    vefx.coneInnerCos =
        std::cos(static_cast<float>(ds3dCommitted_.dwInsideConeAngle) * 0.5f * kDegToRad);
    vefx.coneOuterCos =
        std::cos(static_cast<float>(ds3dCommitted_.dwOutsideConeAngle) * 0.5f * kDegToRad);
    vefx.coneOuterGain = dxca::dsound::dsoundVolumeMbToGain(ds3dCommitted_.lConeOutsideVolume);
    vefx.coneOuterGainHf = 1.0f;
    vefx.auxSlotId[0] = kEaxAuxSlotId;
    vefx.airAbsorptionFactor = std::clamp(eaxBufCommitted_.flAirAbsorptionFactor, 0.0f, 10.0f);
    vefx.roomRolloffFactor = std::clamp(eaxBufCommitted_.flRoomRolloffFactor, 0.0f, 10.0f);
    vefx.updateMask =
        DXCA_VEFX_DIRECTION | DXCA_VEFX_CONE | DXCA_VEFX_AUX_SEND | DXCA_VEFX_AIR_ROOM;
    winedxca_submit_packet(DXCA_CMD_VOICE_SET_EFX, voiceId_, &vefx, sizeof(vefx), 0, nullptr);
  } else if (eaxBufCommitted_.lRoom > -10000) {
    DxcaCmdVoiceEfxPayload vefx{};
    vefx.auxSlotId[0] = kEaxAuxSlotId;
    vefx.updateMask = DXCA_VEFX_AUX_SEND;
    winedxca_submit_packet(DXCA_CMD_VOICE_SET_EFX, voiceId_, &vefx, sizeof(vefx), 0, nullptr);
  }
  return true;
}

void DxcaDirectSoundBuffer::flushDeferred3D() {
  EnterCriticalSection(&cs_);
  if (ds3dDirty_) {
    ds3dCommitted_ = ds3dDeferred_;
    ds3dDirty_ = false;
  }
  const bool needPush = !isPrimary_ && (flags_ & DSBCAPS_CTRL3D);
  LeaveCriticalSection(&cs_);
  if (needPush) {
    pushVoiceParams();
  }
}

HRESULT WINAPI DxcaDirectSoundBuffer::GetCaps(LPDSBCAPS lpDSBufferCaps) {
  if (!lpDSBufferCaps || lpDSBufferCaps->dwSize < sizeof(DSBCAPS)) {
    return DSERR_INVALIDPARAM;
  }
  lpDSBufferCaps->dwFlags = flags_;
  lpDSBufferCaps->dwBufferBytes = slab_ ? slab_->byteSize : 0u;
  lpDSBufferCaps->dwUnlockTransferRate = 0u;
  lpDSBufferCaps->dwPlayCpuOverhead = 0u;
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSoundBuffer::GetCurrentPosition(LPDWORD lpdwCurrentPlayCursor,
                                                         LPDWORD lpdwCurrentWriteCursor) {
  if (isPrimary_ || !slab_) {
    if (lpdwCurrentPlayCursor) {
      *lpdwCurrentPlayCursor = 0u;
    }
    if (lpdwCurrentWriteCursor) {
      *lpdwCurrentWriteCursor = 0u;
    }
    return DS_OK;
  }

  winedxca_inc_cursor_poll();
  const DxcaSharedCursorSlot* slot = winedxca_get_cursor_slot(voiceId_);
  DWORD playPos = trackedPlayByte_;
  DWORD writePos = trackedPlayByte_;
  bool curPlaying = playing_;

  if (slot != nullptr) {
    const uint32_t epochSeq = __atomic_load_n(&slot->notifyEpoch, __ATOMIC_ACQUIRE);
    if (epochSeq >= lastLifecycleSeq_) {
      playPos = static_cast<DWORD>(
          __atomic_load_n(&slot->playByteOffset, __ATOMIC_RELAXED) % slab_->byteSize);
      writePos = static_cast<DWORD>(
          __atomic_load_n(&slot->writeSafeByteOffset, __ATOMIC_RELAXED) % slab_->byteSize);
      const uint32_t st = __atomic_load_n(&slot->voiceState, __ATOMIC_RELAXED);
      curPlaying = (st == DXCA_VOICE_PLAYING);
      trackedPlayByte_ = playPos;
      playing_ = curPlaying;
    } else if (curPlaying && slab_->byteSize > slab_->bytesPerFrame) {
      const uint32_t lead = std::min<uint32_t>(slab_->byteSize - slab_->bytesPerFrame,
                                               slab_->bytesPerFrame * 256u);
      writePos = (playPos + lead) % slab_->byteSize;
    }
  } else if (curPlaying && slab_->byteSize > slab_->bytesPerFrame) {
    const uint32_t lead = std::min<uint32_t>(slab_->byteSize - slab_->bytesPerFrame,
                                             slab_->bytesPerFrame * 256u);
    writePos = (playPos + lead) % slab_->byteSize;
  }

  if (lpdwCurrentPlayCursor) {
    *lpdwCurrentPlayCursor = playPos;
  }
  if (lpdwCurrentWriteCursor) {
    *lpdwCurrentWriteCursor = writePos;
  }
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSoundBuffer::GetFormat(LPWAVEFORMATEX lpwfxFormat,
                                                DWORD dwSizeAllocated,
                                                LPDWORD lpdwSizeWritten) {
  const WAVEFORMATEX& src = isPrimary_ ? primaryFmt_.Format : slab_->fmt.Format;
  const DWORD need =
      (src.wFormatTag == WAVE_FORMAT_EXTENSIBLE) ? sizeof(WAVEFORMATEXTENSIBLE) : sizeof(WAVEFORMATEX);
  if (lpdwSizeWritten) {
    *lpdwSizeWritten = need;
  }
  if (!lpwfxFormat) {
    return lpdwSizeWritten ? DS_OK : DSERR_INVALIDPARAM;
  }
  if (dwSizeAllocated < sizeof(PCMWAVEFORMAT)) {
    return DSERR_INVALIDPARAM;
  }
  const DWORD copyBytes = std::min(dwSizeAllocated, need);
  std::memcpy(lpwfxFormat, &src, copyBytes);
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSoundBuffer::SetFormat(LPCWAVEFORMATEX lpcfxFormat) {
  if (!isPrimary_) {
    return DSERR_INVALIDCALL;
  }
  if (!device_ || !device_->coopSet_ || device_->coopLevel_ < DSSCL_PRIORITY) {
    return DSERR_PRIOLEVELNEEDED;
  }
  if (!lpcfxFormat) {
    return DSERR_INVALIDPARAM;
  }
  WAVEFORMATEXTENSIBLE ext{};
  uint32_t fmt = 0u;
  if (!isValidWaveFormat(lpcfxFormat, &ext, &fmt)) {
    return DSERR_BADFORMAT;
  }
  primaryFmt_ = ext;
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSoundBuffer::GetVolume(LPLONG lplVolume) {
  if (!isPrimary_ && !(flags_ & DSBCAPS_CTRLVOLUME)) {
    return DSERR_CONTROLUNAVAIL;
  }
  if (!lplVolume) {
    return DSERR_INVALIDPARAM;
  }
  *lplVolume = volumeMb_;
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSoundBuffer::SetVolume(LONG lVolume) {
  if (!isPrimary_ && !(flags_ & DSBCAPS_CTRLVOLUME)) {
    return DSERR_CONTROLUNAVAIL;
  }
  if (lVolume < DSBVOLUME_MIN || lVolume > DSBVOLUME_MAX) {
    return DSERR_INVALIDPARAM;
  }
  volumeMb_ = lVolume;
  pushVoiceParams();
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSoundBuffer::GetPan(LPLONG lplpan) {
  if (!isPrimary_ && !(flags_ & DSBCAPS_CTRLPAN)) {
    return DSERR_CONTROLUNAVAIL;
  }
  if (!lplpan) {
    return DSERR_INVALIDPARAM;
  }
  *lplpan = panMb_;
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSoundBuffer::SetPan(LONG lPan) {
  if (!isPrimary_ && !(flags_ & DSBCAPS_CTRLPAN)) {
    return DSERR_CONTROLUNAVAIL;
  }
  if (lPan < DSBPAN_LEFT || lPan > DSBPAN_RIGHT) {
    return DSERR_INVALIDPARAM;
  }
  panMb_ = lPan;
  pushVoiceParams();
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSoundBuffer::GetFrequency(LPDWORD lpdwFrequency) {
  if (isPrimary_ || !slab_ || !(flags_ & DSBCAPS_CTRLFREQUENCY)) {
    return DSERR_CONTROLUNAVAIL;
  }
  if (!lpdwFrequency) {
    return DSERR_INVALIDPARAM;
  }
  *lpdwFrequency = frequency_;
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSoundBuffer::SetFrequency(DWORD dwFrequency) {
  if (isPrimary_ || !slab_ || !(flags_ & DSBCAPS_CTRLFREQUENCY)) {
    return DSERR_CONTROLUNAVAIL;
  }
  if (dwFrequency == DSBFREQUENCY_ORIGINAL) {
    frequency_ = slab_->fmt.Format.nSamplesPerSec;
  } else if (dwFrequency < DSBFREQUENCY_MIN || dwFrequency > DSBFREQUENCY_MAX) {
    return DSERR_INVALIDPARAM;
  } else {
    frequency_ = dwFrequency;
  }
  pushVoiceParams();
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSoundBuffer::GetStatus(LPDWORD lpdwStatus) {
  if (!lpdwStatus) {
    return DSERR_INVALIDPARAM;
  }
  if (isPrimary_) {
    *lpdwStatus = playing_ ? (DSBSTATUS_PLAYING | DSBSTATUS_LOOPING) : 0u;
    return DS_OK;
  }
  DWORD st = 0u;
  const DxcaSharedCursorSlot* slot = winedxca_get_cursor_slot(voiceId_);
  bool curPlaying = playing_;
  if (slot != nullptr) {
    const uint32_t epochSeq = __atomic_load_n(&slot->notifyEpoch, __ATOMIC_ACQUIRE);
    if (epochSeq >= lastLifecycleSeq_) {
      curPlaying = (__atomic_load_n(&slot->voiceState, __ATOMIC_RELAXED) == DXCA_VOICE_PLAYING);
      playing_ = curPlaying;
    }
  }
  if (curPlaying) {
    st |= DSBSTATUS_PLAYING;
    if (looping_) {
      st |= DSBSTATUS_LOOPING;
    }
  }
  *lpdwStatus = st;
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSoundBuffer::Initialize(LPDIRECTSOUND, LPCDSBUFFERDESC) {
  return DSERR_ALREADYINITIALIZED;
}

HRESULT WINAPI DxcaDirectSoundBuffer::Lock(DWORD dwOffset,
                                           DWORD dwBytes,
                                           LPVOID* ppvAudioPtr1,
                                           LPDWORD pdwAudioBytes1,
                                           LPVOID* ppvAudioPtr2,
                                           LPDWORD pdwAudioBytes2,
                                           DWORD dwFlags) {
  if (isPrimary_ || !slab_) {
    return DSERR_INVALIDCALL;
  }
  if (!ppvAudioPtr1 || !pdwAudioBytes1) {
    return DSERR_INVALIDPARAM;
  }
  const bool entire = (dwFlags & DSBLOCK_ENTIREBUFFER) != 0u;
  DWORD startOff = dwOffset;
  if ((dwFlags & DSBLOCK_FROMWRITECURSOR) != 0u) {
    GetCurrentPosition(nullptr, &startOff);
  }

  uint32_t off1 = 0u;
  uint32_t len1 = 0u;
  uint32_t off2 = 0u;
  uint32_t len2 = 0u;
  if (!dxca::dsound::computeCircularLockSlices(slab_->byteSize, startOff, dwBytes, entire, &off1,
                                               &len1, &off2, &len2)) {
    return DSERR_INVALIDPARAM;
  }

  EnterCriticalSection(&cs_);
  uint8_t* base = slab_->pcmBytes.data();
  ActiveLock al{};
  al.off1 = off1;
  al.len1 = len1;
  al.off2 = off2;
  al.len2 = len2;
  al.p1 = base + off1;
  al.p2 = len2 > 0u ? (base + off2) : nullptr;
  activeLocks_.push_back(al);
  LeaveCriticalSection(&cs_);

  *ppvAudioPtr1 = al.p1;
  *pdwAudioBytes1 = al.len1;
  if (ppvAudioPtr2) {
    *ppvAudioPtr2 = al.p2;
  }
  if (pdwAudioBytes2) {
    *pdwAudioBytes2 = al.len2;
  }
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSoundBuffer::Unlock(LPVOID pvAudioPtr1,
                                             DWORD dwAudioBytes1,
                                             LPVOID pvAudioPtr2,
                                             DWORD dwAudioBytes2) {
  if (isPrimary_ || !slab_) {
    return DSERR_INVALIDCALL;
  }
  EnterCriticalSection(&cs_);
  ActiveLock matched{};
  bool found = false;
  for (auto it = activeLocks_.begin(); it != activeLocks_.end(); ++it) {
    if (it->p1 == pvAudioPtr1 && dwAudioBytes1 <= it->len1 &&
        ((pvAudioPtr2 == nullptr && dwAudioBytes2 == 0u) ||
         (it->p2 == pvAudioPtr2 && dwAudioBytes2 <= it->len2))) {
      matched = *it;
      activeLocks_.erase(it);
      found = true;
      break;
    }
  }
  LeaveCriticalSection(&cs_);
  if (!found) {
    return DSERR_INVALIDPARAM;
  }

  EnterCriticalSection(&slab_->cs);
  if (dwAudioBytes1 > 0u && dwAudioBytes2 > 0u) {
    if (!slab_->uploadedOnce) {
      uploadFullSlabLocked();
    } else {
      patchSlabSliceLocked(matched.off1, dwAudioBytes1);
      patchSlabSliceLocked(matched.off2, dwAudioBytes2);
    }
  } else if (dwAudioBytes1 > 0u) {
    patchSlabSliceLocked(matched.off1, dwAudioBytes1);
  }
  LeaveCriticalSection(&slab_->cs);
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSoundBuffer::Play(DWORD dwReserved1, DWORD dwReserved2, DWORD dwFlags) {
  if (dwReserved1 != 0u || dwReserved2 != 0u) {
    return DSERR_INVALIDPARAM;
  }
  if (isPrimary_) {
    playing_ = true;
    return DS_OK;
  }
  looping_ = (dwFlags & DSBPLAY_LOOPING) != 0u;
  playing_ = true;
  notifyWasPlaying_ = true;
  pushVoiceParams();
  winedxca_submit_packet(DXCA_CMD_VOICE_PLAY, voiceId_, nullptr, 0u, 1, &lastLifecycleSeq_);
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSoundBuffer::Stop() {
  if (isPrimary_) {
    playing_ = false;
    return DS_OK;
  }
  DWORD tmpPlay = 0u;
  GetCurrentPosition(&tmpPlay, nullptr);
  trackedPlayByte_ = static_cast<uint32_t>(tmpPlay);
  playing_ = false;
  winedxca_submit_packet(DXCA_CMD_VOICE_PAUSE, voiceId_, nullptr, 0u, 1, &lastLifecycleSeq_);

  EnterCriticalSection(&cs_);
  const bool hadPlaying = notifyWasPlaying_;
  notifyWasPlaying_ = false;
  for (const auto& n : notifies_) {
    if (n.dwOffset == static_cast<DWORD>(DSBPN_OFFSETSTOP) && hadPlaying && n.hEventNotify) {
      SetEvent(n.hEventNotify);
    }
  }
  LeaveCriticalSection(&cs_);
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSoundBuffer::SetCurrentPosition(DWORD dwNewPosition) {
  if (isPrimary_ || !slab_) {
    return DSERR_INVALIDCALL;
  }
  if (dwNewPosition >= slab_->byteSize) {
    return DSERR_INVALIDPARAM;
  }
  trackedPlayByte_ = dwNewPosition;
  lastNotifyPos_ = dwNewPosition;
  DxcaCmdVoiceSeekPayload seek{};
  seek.frameOffset = slab_->bytesPerFrame > 0u ? (dwNewPosition / slab_->bytesPerFrame) : 0u;
  winedxca_submit_packet(DXCA_CMD_VOICE_SEEK, voiceId_, &seek, sizeof(seek), 1, &lastLifecycleSeq_);
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSoundBuffer::Restore() {
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSoundBuffer::SetFX(DWORD dwEffectsCount, LPDSEFFECTDESC, LPDWORD) {
  if (dwEffectsCount == 0u) {
    return DS_OK;
  }
  return E_NOTIMPL;
}

HRESULT WINAPI DxcaDirectSoundBuffer::AcquireResources(DWORD, DWORD, LPDWORD) {
  return E_NOTIMPL;
}

HRESULT WINAPI DxcaDirectSoundBuffer::GetObjectInPath(REFGUID, DWORD, REFGUID, LPVOID* ppObject) {
  if (ppObject) {
    *ppObject = nullptr;
  }
  return DSERR_OBJECTNOTFOUND;
}

void DxcaDirectSoundBuffer::pollNotifyTick() {
  EnterCriticalSection(&cs_);
  if (notifies_.empty() || !slab_ || isPrimary_) {
    LeaveCriticalSection(&cs_);
    return;
  }
  const std::vector<DSBPOSITIONNOTIFY> list = notifies_;
  const uint32_t prevPos = lastNotifyPos_;
  const bool wasPlaying = notifyWasPlaying_;
  LeaveCriticalSection(&cs_);

  DWORD curPos = prevPos;
  DWORD st = 0u;
  GetCurrentPosition(&curPos, nullptr);
  GetStatus(&st);
  const bool curPlaying = (st & DSBSTATUS_PLAYING) != 0u;

  if (wasPlaying || curPlaying) {
    for (const auto& n : list) {
      if (!n.hEventNotify) {
        continue;
      }
      if (n.dwOffset == static_cast<DWORD>(DSBPN_OFFSETSTOP)) {
        if (wasPlaying && !curPlaying) {
          SetEvent(n.hEventNotify);
        }
      } else if (curPos != prevPos &&
                 dxca::dsound::circularOffsetCrossed(prevPos, curPos, n.dwOffset, slab_->byteSize)) {
        SetEvent(n.hEventNotify);
      }
    }
  }

  EnterCriticalSection(&cs_);
  lastNotifyPos_ = curPos;
  notifyWasPlaying_ = curPlaying;
  LeaveCriticalSection(&cs_);
}

// --- COM tearoffs forwarding to DxcaDirectSoundBuffer / DxcaDirectSound ---

HRESULT WINAPI DxcaDirectSoundBuffer::ListenerTearoff::QueryInterface(REFIID riid, void** ppv) {
  return owner_->QueryInterface(riid, ppv);
}
ULONG WINAPI DxcaDirectSoundBuffer::ListenerTearoff::AddRef() { return owner_->AddRef(); }
ULONG WINAPI DxcaDirectSoundBuffer::ListenerTearoff::Release() { return owner_->Release(); }

HRESULT WINAPI DxcaDirectSoundBuffer::ListenerTearoff::GetAllParameters(LPDS3DLISTENER lp) {
  if (!lp || lp->dwSize < sizeof(DS3DLISTENER)) {
    return DSERR_INVALIDPARAM;
  }
  *lp = owner_->device_->listenerCommitted_;
  return DS_OK;
}
HRESULT WINAPI DxcaDirectSoundBuffer::ListenerTearoff::GetDistanceFactor(LPD3DVALUE v) {
  if (!v) return DSERR_INVALIDPARAM;
  *v = owner_->device_->listenerCommitted_.flDistanceFactor;
  return DS_OK;
}
HRESULT WINAPI DxcaDirectSoundBuffer::ListenerTearoff::GetDopplerFactor(LPD3DVALUE v) {
  if (!v) return DSERR_INVALIDPARAM;
  *v = owner_->device_->listenerCommitted_.flDopplerFactor;
  return DS_OK;
}
HRESULT WINAPI DxcaDirectSoundBuffer::ListenerTearoff::GetOrientation(LPD3DVECTOR f,
                                                                      LPD3DVECTOR t) {
  if (f) *f = owner_->device_->listenerCommitted_.vOrientFront;
  if (t) *t = owner_->device_->listenerCommitted_.vOrientTop;
  return DS_OK;
}
HRESULT WINAPI DxcaDirectSoundBuffer::ListenerTearoff::GetPosition(LPD3DVECTOR p) {
  if (!p) return DSERR_INVALIDPARAM;
  *p = owner_->device_->listenerCommitted_.vPosition;
  return DS_OK;
}
HRESULT WINAPI DxcaDirectSoundBuffer::ListenerTearoff::GetRolloffFactor(LPD3DVALUE v) {
  if (!v) return DSERR_INVALIDPARAM;
  *v = owner_->device_->listenerCommitted_.flRolloffFactor;
  return DS_OK;
}
HRESULT WINAPI DxcaDirectSoundBuffer::ListenerTearoff::GetVelocity(LPD3DVECTOR v) {
  if (!v) return DSERR_INVALIDPARAM;
  *v = owner_->device_->listenerCommitted_.vVelocity;
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSoundBuffer::ListenerTearoff::SetAllParameters(LPCDS3DLISTENER lp,
                                                                        DWORD dwApply) {
  if (!lp || lp->dwSize < sizeof(DS3DLISTENER)) {
    return DSERR_INVALIDPARAM;
  }
  auto* ds = owner_->device_;
  ds->listenerDeferred_ = *lp;
  if (dwApply == DS3D_DEFERRED) {
    ds->listenerDirty_ = true;
  } else {
    ds->listenerCommitted_ = *lp;
    ds->listenerDirty_ = false;
    ds->pushListenerToUnix();
  }
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSoundBuffer::ListenerTearoff::SetDistanceFactor(D3DVALUE v,
                                                                         DWORD dwApply) {
  if (v <= 0.0f) return DSERR_INVALIDPARAM;
  auto* ds = owner_->device_;
  ds->listenerDeferred_.flDistanceFactor = v;
  if (dwApply == DS3D_DEFERRED) {
    ds->listenerDirty_ = true;
  } else {
    ds->listenerCommitted_.flDistanceFactor = v;
    ds->pushListenerToUnix();
  }
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSoundBuffer::ListenerTearoff::SetDopplerFactor(D3DVALUE v, DWORD dwApply) {
  if (v < DS3D_MINDOPPLERFACTOR || v > DS3D_MAXDOPPLERFACTOR) return DSERR_INVALIDPARAM;
  auto* ds = owner_->device_;
  ds->listenerDeferred_.flDopplerFactor = v;
  if (dwApply == DS3D_DEFERRED) {
    ds->listenerDirty_ = true;
  } else {
    ds->listenerCommitted_.flDopplerFactor = v;
    ds->pushListenerToUnix();
  }
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSoundBuffer::ListenerTearoff::SetOrientation(
    D3DVALUE xf, D3DVALUE yf, D3DVALUE zf, D3DVALUE xt, D3DVALUE yt, D3DVALUE zt, DWORD dwApply) {
  auto* ds = owner_->device_;
  ds->listenerDeferred_.vOrientFront = {xf, yf, zf};
  ds->listenerDeferred_.vOrientTop = {xt, yt, zt};
  if (dwApply == DS3D_DEFERRED) {
    ds->listenerDirty_ = true;
  } else {
    ds->listenerCommitted_.vOrientFront = {xf, yf, zf};
    ds->listenerCommitted_.vOrientTop = {xt, yt, zt};
    ds->pushListenerToUnix();
  }
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSoundBuffer::ListenerTearoff::SetPosition(D3DVALUE x,
                                                                   D3DVALUE y,
                                                                   D3DVALUE z,
                                                                   DWORD dwApply) {
  auto* ds = owner_->device_;
  ds->listenerDeferred_.vPosition = {x, y, z};
  if (dwApply == DS3D_DEFERRED) {
    ds->listenerDirty_ = true;
  } else {
    ds->listenerCommitted_.vPosition = {x, y, z};
    ds->pushListenerToUnix();
  }
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSoundBuffer::ListenerTearoff::SetRolloffFactor(D3DVALUE v, DWORD dwApply) {
  if (v < DS3D_MINROLLOFFFACTOR || v > DS3D_MAXROLLOFFFACTOR) return DSERR_INVALIDPARAM;
  auto* ds = owner_->device_;
  ds->listenerDeferred_.flRolloffFactor = v;
  if (dwApply == DS3D_DEFERRED) {
    ds->listenerDirty_ = true;
  } else {
    ds->listenerCommitted_.flRolloffFactor = v;
    ds->pushListenerToUnix();
  }
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSoundBuffer::ListenerTearoff::SetVelocity(D3DVALUE x,
                                                                   D3DVALUE y,
                                                                   D3DVALUE z,
                                                                   DWORD dwApply) {
  auto* ds = owner_->device_;
  ds->listenerDeferred_.vVelocity = {x, y, z};
  if (dwApply == DS3D_DEFERRED) {
    ds->listenerDirty_ = true;
  } else {
    ds->listenerCommitted_.vVelocity = {x, y, z};
    ds->pushListenerToUnix();
  }
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSoundBuffer::ListenerTearoff::CommitDeferredSettings() {
  owner_->device_->commitAllDeferred3D();
  return DS_OK;
}

// --- IDirectSound3DBuffer ---

HRESULT WINAPI DxcaDirectSoundBuffer::Buffer3DTearoff::QueryInterface(REFIID riid, void** ppv) {
  return owner_->QueryInterface(riid, ppv);
}
ULONG WINAPI DxcaDirectSoundBuffer::Buffer3DTearoff::AddRef() { return owner_->AddRef(); }
ULONG WINAPI DxcaDirectSoundBuffer::Buffer3DTearoff::Release() { return owner_->Release(); }

HRESULT WINAPI DxcaDirectSoundBuffer::Buffer3DTearoff::GetAllParameters(LPDS3DBUFFER lp) {
  if (!lp || lp->dwSize < sizeof(DS3DBUFFER)) return DSERR_INVALIDPARAM;
  *lp = owner_->ds3dCommitted_;
  return DS_OK;
}
HRESULT WINAPI DxcaDirectSoundBuffer::Buffer3DTearoff::GetConeAngles(LPDWORD i, LPDWORD o) {
  if (i) *i = owner_->ds3dCommitted_.dwInsideConeAngle;
  if (o) *o = owner_->ds3dCommitted_.dwOutsideConeAngle;
  return DS_OK;
}
HRESULT WINAPI DxcaDirectSoundBuffer::Buffer3DTearoff::GetConeOrientation(LPD3DVECTOR v) {
  if (!v) return DSERR_INVALIDPARAM;
  *v = owner_->ds3dCommitted_.vConeOrientation;
  return DS_OK;
}
HRESULT WINAPI DxcaDirectSoundBuffer::Buffer3DTearoff::GetConeOutsideVolume(LPLONG v) {
  if (!v) return DSERR_INVALIDPARAM;
  *v = owner_->ds3dCommitted_.lConeOutsideVolume;
  return DS_OK;
}
HRESULT WINAPI DxcaDirectSoundBuffer::Buffer3DTearoff::GetMaxDistance(LPD3DVALUE v) {
  if (!v) return DSERR_INVALIDPARAM;
  *v = owner_->ds3dCommitted_.flMaxDistance;
  return DS_OK;
}
HRESULT WINAPI DxcaDirectSoundBuffer::Buffer3DTearoff::GetMinDistance(LPD3DVALUE v) {
  if (!v) return DSERR_INVALIDPARAM;
  *v = owner_->ds3dCommitted_.flMinDistance;
  return DS_OK;
}
HRESULT WINAPI DxcaDirectSoundBuffer::Buffer3DTearoff::GetMode(LPDWORD v) {
  if (!v) return DSERR_INVALIDPARAM;
  *v = owner_->ds3dCommitted_.dwMode;
  return DS_OK;
}
HRESULT WINAPI DxcaDirectSoundBuffer::Buffer3DTearoff::GetPosition(LPD3DVECTOR v) {
  if (!v) return DSERR_INVALIDPARAM;
  *v = owner_->ds3dCommitted_.vPosition;
  return DS_OK;
}
HRESULT WINAPI DxcaDirectSoundBuffer::Buffer3DTearoff::GetVelocity(LPD3DVECTOR v) {
  if (!v) return DSERR_INVALIDPARAM;
  *v = owner_->ds3dCommitted_.vVelocity;
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSoundBuffer::Buffer3DTearoff::SetAllParameters(LPCDS3DBUFFER lp,
                                                                        DWORD dwApply) {
  if (!lp || lp->dwSize < sizeof(DS3DBUFFER)) return DSERR_INVALIDPARAM;
  owner_->ds3dDeferred_ = *lp;
  if (dwApply == DS3D_DEFERRED) {
    owner_->ds3dDirty_ = true;
  } else {
    owner_->ds3dCommitted_ = *lp;
    owner_->ds3dDirty_ = false;
    owner_->pushVoiceParams();
  }
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSoundBuffer::Buffer3DTearoff::SetConeAngles(DWORD inDeg,
                                                                     DWORD outDeg,
                                                                     DWORD dwApply) {
  if (inDeg > 360u || outDeg > 360u) return DSERR_INVALIDPARAM;
  owner_->ds3dDeferred_.dwInsideConeAngle = inDeg;
  owner_->ds3dDeferred_.dwOutsideConeAngle = outDeg;
  if (dwApply == DS3D_DEFERRED) {
    owner_->ds3dDirty_ = true;
  } else {
    owner_->ds3dCommitted_.dwInsideConeAngle = inDeg;
    owner_->ds3dCommitted_.dwOutsideConeAngle = outDeg;
    owner_->pushVoiceParams();
  }
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSoundBuffer::Buffer3DTearoff::SetConeOrientation(D3DVALUE x,
                                                                          D3DVALUE y,
                                                                          D3DVALUE z,
                                                                          DWORD dwApply) {
  owner_->ds3dDeferred_.vConeOrientation = {x, y, z};
  if (dwApply == DS3D_DEFERRED) {
    owner_->ds3dDirty_ = true;
  } else {
    owner_->ds3dCommitted_.vConeOrientation = {x, y, z};
    owner_->pushVoiceParams();
  }
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSoundBuffer::Buffer3DTearoff::SetConeOutsideVolume(LONG v, DWORD dwApply) {
  if (v < DSBVOLUME_MIN || v > DSBVOLUME_MAX) return DSERR_INVALIDPARAM;
  owner_->ds3dDeferred_.lConeOutsideVolume = v;
  if (dwApply == DS3D_DEFERRED) {
    owner_->ds3dDirty_ = true;
  } else {
    owner_->ds3dCommitted_.lConeOutsideVolume = v;
    owner_->pushVoiceParams();
  }
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSoundBuffer::Buffer3DTearoff::SetMaxDistance(D3DVALUE v, DWORD dwApply) {
  if (v <= 0.0f) return DSERR_INVALIDPARAM;
  owner_->ds3dDeferred_.flMaxDistance = v;
  if (dwApply == DS3D_DEFERRED) {
    owner_->ds3dDirty_ = true;
  } else {
    owner_->ds3dCommitted_.flMaxDistance = v;
    owner_->pushVoiceParams();
  }
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSoundBuffer::Buffer3DTearoff::SetMinDistance(D3DVALUE v, DWORD dwApply) {
  if (v <= 0.0f) return DSERR_INVALIDPARAM;
  owner_->ds3dDeferred_.flMinDistance = v;
  if (dwApply == DS3D_DEFERRED) {
    owner_->ds3dDirty_ = true;
  } else {
    owner_->ds3dCommitted_.flMinDistance = v;
    owner_->pushVoiceParams();
  }
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSoundBuffer::Buffer3DTearoff::SetMode(DWORD m, DWORD dwApply) {
  if (m > DS3DMODE_DISABLE) return DSERR_INVALIDPARAM;
  owner_->ds3dDeferred_.dwMode = m;
  if (dwApply == DS3D_DEFERRED) {
    owner_->ds3dDirty_ = true;
  } else {
    owner_->ds3dCommitted_.dwMode = m;
    owner_->pushVoiceParams();
  }
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSoundBuffer::Buffer3DTearoff::SetPosition(D3DVALUE x,
                                                                   D3DVALUE y,
                                                                   D3DVALUE z,
                                                                   DWORD dwApply) {
  owner_->ds3dDeferred_.vPosition = {x, y, z};
  if (dwApply == DS3D_DEFERRED) {
    owner_->ds3dDirty_ = true;
  } else {
    owner_->ds3dCommitted_.vPosition = {x, y, z};
    owner_->pushVoiceParams();
  }
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSoundBuffer::Buffer3DTearoff::SetVelocity(D3DVALUE x,
                                                                   D3DVALUE y,
                                                                   D3DVALUE z,
                                                                   DWORD dwApply) {
  owner_->ds3dDeferred_.vVelocity = {x, y, z};
  if (dwApply == DS3D_DEFERRED) {
    owner_->ds3dDirty_ = true;
  } else {
    owner_->ds3dCommitted_.vVelocity = {x, y, z};
    owner_->pushVoiceParams();
  }
  return DS_OK;
}

// --- IDirectSoundNotify ---

HRESULT WINAPI DxcaDirectSoundBuffer::NotifyTearoff::QueryInterface(REFIID riid, void** ppv) {
  return owner_->QueryInterface(riid, ppv);
}
ULONG WINAPI DxcaDirectSoundBuffer::NotifyTearoff::AddRef() { return owner_->AddRef(); }
ULONG WINAPI DxcaDirectSoundBuffer::NotifyTearoff::Release() { return owner_->Release(); }

HRESULT WINAPI DxcaDirectSoundBuffer::NotifyTearoff::SetNotificationPositions(
    DWORD cPositionNotifies, LPCDSBPOSITIONNOTIFY lpcPositionNotifies) {
  if (!owner_->slab_) {
    return DSERR_INVALIDCALL;
  }
  DWORD st = 0u;
  owner_->GetStatus(&st);
  if (st & DSBSTATUS_PLAYING) {
    return DSERR_INVALIDCALL;
  }
  if (cPositionNotifies > 0u && !lpcPositionNotifies) {
    return DSERR_INVALIDPARAM;
  }
  for (DWORD i = 0u; i < cPositionNotifies; ++i) {
    const DWORD off = lpcPositionNotifies[i].dwOffset;
    if (off != static_cast<DWORD>(DSBPN_OFFSETSTOP) && off >= owner_->slab_->byteSize) {
      return DSERR_INVALIDPARAM;
    }
  }
  EnterCriticalSection(&owner_->cs_);
  owner_->notifies_.assign(lpcPositionNotifies, lpcPositionNotifies + cPositionNotifies);
  owner_->lastNotifyPos_ = owner_->trackedPlayByte_;
  owner_->notifyWasPlaying_ = false;
  LeaveCriticalSection(&owner_->cs_);
  if (cPositionNotifies > 0u && owner_->device_) {
    owner_->device_->ensureNotifyThread();
  }
  return DS_OK;
}

// --- IKsPropertySet (EAX 2.0 Listener & Buffer) ---

HRESULT WINAPI DxcaDirectSoundBuffer::KsPropertyTearoff::QueryInterface(REFIID riid, void** ppv) {
  return owner_->QueryInterface(riid, ppv);
}
ULONG WINAPI DxcaDirectSoundBuffer::KsPropertyTearoff::AddRef() { return owner_->AddRef(); }
ULONG WINAPI DxcaDirectSoundBuffer::KsPropertyTearoff::Release() { return owner_->Release(); }

HRESULT WINAPI DxcaDirectSoundBuffer::KsPropertyTearoff::QuerySupport(REFGUID guidPropSet,
                                                                      ULONG dwPropID,
                                                                      ULONG* pTypeSupport) {
  if (!pTypeSupport) {
    return DSERR_INVALIDPARAM;
  }
  const uint32_t prop = dwPropID & ~kEaxDeferredFlag;
  if (IsEqualGUID(guidPropSet, kEax20ListenerGuid) && prop <= 15u) {
    *pTypeSupport = KSPROPERTY_SUPPORT_GET | KSPROPERTY_SUPPORT_SET;
    return DS_OK;
  }
  if (IsEqualGUID(guidPropSet, kEax20BufferGuid) && prop <= 14u) {
    *pTypeSupport = KSPROPERTY_SUPPORT_GET | KSPROPERTY_SUPPORT_SET;
    return DS_OK;
  }
  *pTypeSupport = 0u;
  return DSERR_UNSUPPORTED;
}

HRESULT WINAPI DxcaDirectSoundBuffer::KsPropertyTearoff::Get(REFGUID guidPropSet,
                                                             ULONG dwPropID,
                                                             LPVOID,
                                                             ULONG,
                                                             LPVOID pPropData,
                                                             ULONG cbPropData,
                                                             ULONG* pcbReturned) {
  if (!pPropData) {
    return DSERR_INVALIDPARAM;
  }
  const uint32_t prop = dwPropID & ~kEaxDeferredFlag;
  auto retVal = [&](const void* src, ULONG sz) -> HRESULT {
    if (cbPropData < sz) return DSERR_INVALIDPARAM;
    std::memcpy(pPropData, src, sz);
    if (pcbReturned) *pcbReturned = sz;
    return DS_OK;
  };

  if (IsEqualGUID(guidPropSet, kEax20ListenerGuid) && owner_->device_) {
    const auto& p = owner_->device_->eaxCommitted_;
    switch (prop) {
      case 1u: return retVal(&p, sizeof(p));
      case 2u: return retVal(&p.lRoom, sizeof(int32_t));
      case 3u: return retVal(&p.lRoomHF, sizeof(int32_t));
      case 4u: return retVal(&p.flRoomRolloffFactor, sizeof(float));
      case 5u: return retVal(&p.flDecayTime, sizeof(float));
      case 6u: return retVal(&p.flDecayHFRatio, sizeof(float));
      case 7u: return retVal(&p.lReflections, sizeof(int32_t));
      case 8u: return retVal(&p.flReflectionsDelay, sizeof(float));
      case 9u: return retVal(&p.lReverb, sizeof(int32_t));
      case 10u: return retVal(&p.flReverbDelay, sizeof(float));
      case 12u: return retVal(&p.flEnvironmentSize, sizeof(float));
      case 13u: return retVal(&p.flEnvironmentDiffusion, sizeof(float));
      case 14u: return retVal(&p.flAirAbsorptionHF, sizeof(float));
      case 15u: return retVal(&p.dwFlags, sizeof(uint32_t));
      default: return DSERR_UNSUPPORTED;
    }
  }
  if (IsEqualGUID(guidPropSet, kEax20BufferGuid)) {
    const auto& p = owner_->eaxBufCommitted_;
    switch (prop) {
      case 1u: return retVal(&p, sizeof(p));
      case 2u: return retVal(&p.lDirect, sizeof(int32_t));
      case 3u: return retVal(&p.lDirectHF, sizeof(int32_t));
      case 4u: return retVal(&p.lRoom, sizeof(int32_t));
      case 5u: return retVal(&p.lRoomHF, sizeof(int32_t));
      case 6u: return retVal(&p.flRoomRolloffFactor, sizeof(float));
      case 13u: return retVal(&p.flAirAbsorptionFactor, sizeof(float));
      case 14u: return retVal(&p.dwFlags, sizeof(uint32_t));
      default: return DSERR_UNSUPPORTED;
    }
  }
  return DSERR_UNSUPPORTED;
}

HRESULT WINAPI DxcaDirectSoundBuffer::KsPropertyTearoff::Set(REFGUID guidPropSet,
                                                             ULONG dwPropID,
                                                             LPVOID,
                                                             ULONG,
                                                             LPVOID pPropData,
                                                             ULONG cbPropData) {
  const bool deferred = (dwPropID & kEaxDeferredFlag) != 0u;
  const uint32_t prop = dwPropID & ~kEaxDeferredFlag;
  if (IsEqualGUID(guidPropSet, kEax20ListenerGuid) && owner_->device_) {
    auto* ds = owner_->device_;
    if (prop == 0u) {
      ds->eaxCommitted_ = ds->eaxDeferred_;
      ds->commitEaxListenerToUnix();
      return DS_OK;
    }
    if (!pPropData) return DSERR_INVALIDPARAM;
    auto& dst = ds->eaxDeferred_;
    switch (prop) {
      case 1u:
        if (cbPropData < sizeof(dst)) return DSERR_INVALIDPARAM;
        std::memcpy(&dst, pPropData, sizeof(dst));
        break;
      case 2u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&dst.lRoom, pPropData, 4u); break;
      case 3u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&dst.lRoomHF, pPropData, 4u); break;
      case 4u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&dst.flRoomRolloffFactor, pPropData, 4u); break;
      case 5u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&dst.flDecayTime, pPropData, 4u); break;
      case 6u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&dst.flDecayHFRatio, pPropData, 4u); break;
      case 7u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&dst.lReflections, pPropData, 4u); break;
      case 8u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&dst.flReflectionsDelay, pPropData, 4u); break;
      case 9u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&dst.lReverb, pPropData, 4u); break;
      case 10u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&dst.flReverbDelay, pPropData, 4u); break;
      case 11u: {
        if (cbPropData < 4u) return DSERR_INVALIDPARAM;
        uint32_t env = 0u;
        std::memcpy(&env, pPropData, 4u);
        dst.lRoom = (env == 0u) ? -10000 : -1000;
        break;
      }
      case 12u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&dst.flEnvironmentSize, pPropData, 4u); break;
      case 13u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&dst.flEnvironmentDiffusion, pPropData, 4u); break;
      case 14u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&dst.flAirAbsorptionHF, pPropData, 4u); break;
      case 15u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&dst.dwFlags, pPropData, 4u); break;
      default: return DSERR_UNSUPPORTED;
    }
    if (!deferred) {
      ds->eaxCommitted_ = dst;
      ds->commitEaxListenerToUnix();
    }
    return DS_OK;
  }
  if (IsEqualGUID(guidPropSet, kEax20BufferGuid)) {
    if (prop == 0u) {
      owner_->eaxBufCommitted_ = owner_->eaxBufDeferred_;
      owner_->pushVoiceParams();
      return DS_OK;
    }
    if (!pPropData) return DSERR_INVALIDPARAM;
    auto& dst = owner_->eaxBufDeferred_;
    switch (prop) {
      case 1u:
        if (cbPropData < sizeof(dst)) return DSERR_INVALIDPARAM;
        std::memcpy(&dst, pPropData, sizeof(dst));
        break;
      case 2u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&dst.lDirect, pPropData, 4u); break;
      case 3u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&dst.lDirectHF, pPropData, 4u); break;
      case 4u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&dst.lRoom, pPropData, 4u); break;
      case 5u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&dst.lRoomHF, pPropData, 4u); break;
      case 6u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&dst.flRoomRolloffFactor, pPropData, 4u); break;
      case 13u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&dst.flAirAbsorptionFactor, pPropData, 4u); break;
      case 14u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&dst.dwFlags, pPropData, 4u); break;
      default: return DSERR_UNSUPPORTED;
    }
    if (!deferred) {
      owner_->eaxBufCommitted_ = dst;
      owner_->pushVoiceParams();
    }
    return DS_OK;
  }
  return DSERR_UNSUPPORTED;
}

// --- DirectSoundCapture8 ---

class DxcaCaptureBuffer final : public IDirectSoundCaptureBuffer8 {
 public:
  class CaptureNotifyTearoff final : public IDirectSoundNotify {
   public:
    explicit CaptureNotifyTearoff(DxcaCaptureBuffer* owner) : owner_(owner) {}
    HRESULT WINAPI QueryInterface(REFIID riid, void** ppv) override {
      return owner_->QueryInterface(riid, ppv);
    }
    ULONG WINAPI AddRef() override { return owner_->AddRef(); }
    ULONG WINAPI Release() override { return owner_->Release(); }
    HRESULT WINAPI SetNotificationPositions(DWORD c, LPCDSBPOSITIONNOTIFY p) override {
      return owner_->setNotifies(c, p);
    }

   private:
    DxcaCaptureBuffer* owner_;
  };

  DxcaCaptureBuffer(IDirectSoundCapture* parent,
                    const WAVEFORMATEXTENSIBLE& fmt,
                    uint32_t dxcaFmt,
                    DWORD bufBytes,
                    DWORD flags)
      : parent_(parent), fmt_(fmt), dxcaFmt_(dxcaFmt), bufBytes_(bufBytes), flags_(flags) {
    InitializeCriticalSection(&cs_);
    gState.addObjCount();
    if (parent_) parent_->AddRef();
    pcmBytes_.assign(bufBytes_, fmt_.Format.wBitsPerSample == 8u ? 128u : 0u);
  }

  ~DxcaCaptureBuffer() {
    Stop();
    DeleteCriticalSection(&cs_);
    if (parent_) parent_->Release();
    gState.decObjCount();
  }

  HRESULT WINAPI QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IDirectSoundCaptureBuffer) ||
        IsEqualGUID(riid, IID_IDirectSoundCaptureBuffer8)) {
      *ppv = static_cast<IDirectSoundCaptureBuffer8*>(this);
      AddRef();
      return S_OK;
    }
    if (IsEqualGUID(riid, IID_IDirectSoundNotify)) {
      *ppv = &notifyTearoff_;
      AddRef();
      return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
  }

  ULONG WINAPI AddRef() override { return static_cast<ULONG>(InterlockedIncrement(&refCount_)); }
  ULONG WINAPI Release() override {
    const LONG next = InterlockedDecrement(&refCount_);
    if (next == 0) delete this;
    return static_cast<ULONG>(next);
  }

  HRESULT WINAPI GetCaps(LPDSCBCAPS lpCaps) override {
    if (!lpCaps || lpCaps->dwSize < sizeof(DSCBCAPS)) return DSERR_INVALIDPARAM;
    lpCaps->dwFlags = flags_;
    lpCaps->dwBufferBytes = bufBytes_;
    lpCaps->dwReserved = 0u;
    return DS_OK;
  }

  void pumpRingLocked() {
    if (!capturing_) return;
    DxcaSharedCaptureRingHeader* hdr = winedxca_get_capture_ring_hdr();
    const uint8_t* ringData = winedxca_get_capture_ring_data();
    if (!hdr || !ringData || hdr->capacityBytes == 0u) return;

    const uint64_t w = __atomic_load_n(&hdr->writeByteOffset, __ATOMIC_ACQUIRE);
    uint64_t r = __atomic_load_n(&hdr->readByteOffset, __ATOMIC_RELAXED);
    if (w <= r) return;
    if (w - r > hdr->capacityBytes) {
      r = w - hdr->capacityBytes;
    }
    const uint64_t avail = w - r;
    const uint32_t bpf = fmt_.Format.nBlockAlign;
    const uint32_t toRead = static_cast<uint32_t>((avail / bpf) * bpf);
    if (toRead == 0u) return;

    const uint32_t prevPos = readCursor_;
    const uint32_t cap = hdr->capacityBytes;
    uint32_t remaining = toRead;
    while (remaining > 0u) {
      const uint32_t srcOff = static_cast<uint32_t>(r % cap);
      const uint32_t chunk = std::min<uint32_t>(
          {remaining, cap - srcOff, static_cast<uint32_t>(bufBytes_ - writeCursor_)});
      std::memcpy(pcmBytes_.data() + writeCursor_, ringData + srcOff, chunk);
      r += chunk;
      remaining -= chunk;
      writeCursor_ = (writeCursor_ + chunk) % bufBytes_;
      if (!looping_ && writeCursor_ == 0u) {
        capturing_ = false;
        DxcaCmdCaptureControlPayload stopCmd{DXCA_CAPTURE_ACT_STOP, 0u, 0u, 0u};
        winedxca_submit_packet(DXCA_CMD_CAPTURE_CONTROL, 0u, &stopCmd, sizeof(stopCmd), 1, nullptr);
        break;
      }
    }
    readCursor_ = writeCursor_;
    __atomic_store_n(&hdr->readByteOffset, r, __ATOMIC_RELEASE);

    for (const auto& n : notifies_) {
      if (!n.hEventNotify) continue;
      if (n.dwOffset == static_cast<DWORD>(DSBPN_OFFSETSTOP) && !capturing_) {
        SetEvent(n.hEventNotify);
      } else if (n.dwOffset != static_cast<DWORD>(DSBPN_OFFSETSTOP) &&
                 dxca::dsound::circularOffsetCrossed(prevPos, readCursor_, n.dwOffset, bufBytes_)) {
        SetEvent(n.hEventNotify);
      }
    }
  }

  HRESULT WINAPI GetCurrentPosition(LPDWORD lpdwCapturePos, LPDWORD lpdwReadPos) override {
    EnterCriticalSection(&cs_);
    pumpRingLocked();
    const DWORD rp = readCursor_;
    const DWORD cp = capturing_ ? ((rp + std::min<DWORD>(fmt_.Format.nBlockAlign * 64u,
                                                         bufBytes_ / 4u)) %
                                   bufBytes_)
                                : rp;
    LeaveCriticalSection(&cs_);
    if (lpdwCapturePos) *lpdwCapturePos = cp;
    if (lpdwReadPos) *lpdwReadPos = rp;
    return DS_OK;
  }

  HRESULT WINAPI GetFormat(LPWAVEFORMATEX lpwfx, DWORD cb, LPDWORD pcb) override {
    if (pcb) *pcb = sizeof(WAVEFORMATEX);
    if (!lpwfx) return pcb ? DS_OK : DSERR_INVALIDPARAM;
    if (cb < sizeof(PCMWAVEFORMAT)) return DSERR_INVALIDPARAM;
    std::memcpy(lpwfx, &fmt_.Format, std::min<DWORD>(cb, sizeof(WAVEFORMATEX)));
    return DS_OK;
  }

  HRESULT WINAPI GetStatus(LPDWORD lpdwStatus) override {
    if (!lpdwStatus) return DSERR_INVALIDPARAM;
    DWORD st = 0u;
    if (capturing_) {
      st |= DSCBSTATUS_CAPTURING;
      if (looping_) st |= DSCBSTATUS_LOOPING;
    }
    *lpdwStatus = st;
    return DS_OK;
  }

  HRESULT WINAPI Initialize(LPDIRECTSOUNDCAPTURE, LPCDSCBUFFERDESC) override {
    return DSERR_ALREADYINITIALIZED;
  }

  HRESULT WINAPI Lock(DWORD dwReadCursor,
                      DWORD dwReadBytes,
                      LPVOID* pp1,
                      LPDWORD pb1,
                      LPVOID* pp2,
                      LPDWORD pb2,
                      DWORD) override {
    if (!pp1 || !pb1) return DSERR_INVALIDPARAM;
    uint32_t o1 = 0u;
    uint32_t l1 = 0u;
    uint32_t o2 = 0u;
    uint32_t l2 = 0u;
    if (!dxca::dsound::computeCircularLockSlices(bufBytes_, dwReadCursor, dwReadBytes, false, &o1,
                                                 &l1, &o2, &l2)) {
      return DSERR_INVALIDPARAM;
    }
    *pp1 = pcmBytes_.data() + o1;
    *pb1 = l1;
    if (pp2) *pp2 = l2 > 0u ? (pcmBytes_.data() + o2) : nullptr;
    if (pb2) *pb2 = l2;
    return DS_OK;
  }

  HRESULT WINAPI Start(DWORD dwFlags) override {
    EnterCriticalSection(&cs_);
    looping_ = (dwFlags & DSCBSTART_LOOPING) != 0u;
    capturing_ = true;
    DxcaCmdCaptureControlPayload cfgCmd{DXCA_CAPTURE_ACT_CONFIGURE, fmt_.Format.nSamplesPerSec,
                                        fmt_.Format.nChannels, dxcaFmt_};
    winedxca_submit_packet(DXCA_CMD_CAPTURE_CONTROL, 0u, &cfgCmd, sizeof(cfgCmd), 1, nullptr);
    DxcaCmdCaptureControlPayload startCmd{DXCA_CAPTURE_ACT_START, fmt_.Format.nSamplesPerSec,
                                          fmt_.Format.nChannels, dxcaFmt_};
    winedxca_submit_packet(DXCA_CMD_CAPTURE_CONTROL, 0u, &startCmd, sizeof(startCmd), 1, nullptr);
    LeaveCriticalSection(&cs_);
    return DS_OK;
  }

  HRESULT WINAPI Stop() override {
    EnterCriticalSection(&cs_);
    if (capturing_) {
      capturing_ = false;
      DxcaCmdCaptureControlPayload stopCmd{DXCA_CAPTURE_ACT_STOP, 0u, 0u, 0u};
      winedxca_submit_packet(DXCA_CMD_CAPTURE_CONTROL, 0u, &stopCmd, sizeof(stopCmd), 1, nullptr);
      for (const auto& n : notifies_) {
        if (n.dwOffset == static_cast<DWORD>(DSBPN_OFFSETSTOP) && n.hEventNotify) {
          SetEvent(n.hEventNotify);
        }
      }
    }
    LeaveCriticalSection(&cs_);
    return DS_OK;
  }

  HRESULT WINAPI Unlock(LPVOID, DWORD, LPVOID, DWORD) override { return DS_OK; }
  HRESULT WINAPI GetObjectInPath(REFGUID, DWORD, REFGUID, LPVOID* ppObj) override {
    if (ppObj) *ppObj = nullptr;
    return DSERR_OBJECTNOTFOUND;
  }
  HRESULT WINAPI GetFXStatus(DWORD, LPDWORD) override { return E_NOTIMPL; }

  HRESULT setNotifies(DWORD c, LPCDSBPOSITIONNOTIFY p) {
    if (capturing_) return DSERR_INVALIDCALL;
    if (c > 0u && !p) return DSERR_INVALIDPARAM;
    EnterCriticalSection(&cs_);
    notifies_.assign(p, p + c);
    LeaveCriticalSection(&cs_);
    return DS_OK;
  }

 private:
  IDirectSoundCapture* parent_;
  WAVEFORMATEXTENSIBLE fmt_;
  uint32_t dxcaFmt_;
  DWORD bufBytes_;
  DWORD flags_;
  LONG refCount_ = 1;
  CRITICAL_SECTION cs_{};
  std::vector<uint8_t> pcmBytes_{};
  std::vector<DSBPOSITIONNOTIFY> notifies_{};
  DWORD writeCursor_ = 0u;
  DWORD readCursor_ = 0u;
  bool capturing_ = false;
  bool looping_ = false;
  CaptureNotifyTearoff notifyTearoff_{this};
};

class DxcaDirectSoundCapture final : public IDirectSoundCapture8 {
 public:
  DxcaDirectSoundCapture() { gState.addObjCount(); }
  ~DxcaDirectSoundCapture() {
    if (sessionAcquired_) gState.releaseSession();
    gState.decObjCount();
  }

  HRESULT WINAPI QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IDirectSoundCapture)) {
      *ppv = static_cast<IDirectSoundCapture*>(this);
      AddRef();
      return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
  }
  ULONG WINAPI AddRef() override { return static_cast<ULONG>(InterlockedIncrement(&refCount_)); }
  ULONG WINAPI Release() override {
    const LONG next = InterlockedDecrement(&refCount_);
    if (next == 0) delete this;
    return static_cast<ULONG>(next);
  }

  HRESULT WINAPI Initialize(LPCGUID lpcGuid) override {
    if (initialized_) return DSERR_ALREADYINITIALIZED;
    if (lpcGuid != nullptr && !IsEqualGUID(*lpcGuid, GUID_NULL) &&
        !IsEqualGUID(*lpcGuid, DSDEVID_DefaultCapture) &&
        !IsEqualGUID(*lpcGuid, DSDEVID_DefaultVoiceCapture) &&
        !IsEqualGUID(*lpcGuid, kDefaultCaptureGuid)) {
      return DSERR_NODRIVER;
    }
    if (!gState.acquireSession()) return DSERR_NODRIVER;
    sessionAcquired_ = true;
    initialized_ = true;
    return DS_OK;
  }

  HRESULT WINAPI GetCaps(LPDSCCAPS lpCaps) override {
    if (!initialized_) return DSERR_UNINITIALIZED;
    if (!lpCaps || lpCaps->dwSize < sizeof(DSCCAPS)) return DSERR_INVALIDPARAM;
    lpCaps->dwFlags = 0u;
    lpCaps->dwFormats = WAVE_FORMAT_4S16 | WAVE_FORMAT_4M16 | WAVE_FORMAT_2S16 | WAVE_FORMAT_2M16;
    lpCaps->dwChannels = 2u;
    return DS_OK;
  }

  HRESULT WINAPI CreateCaptureBuffer(LPCDSCBUFFERDESC desc,
                                     LPDIRECTSOUNDCAPTUREBUFFER* ppBuf,
                                     LPUNKNOWN pUnkOuter) override {
    if (pUnkOuter) return DSERR_NOAGGREGATION;
    if (!initialized_) return DSERR_UNINITIALIZED;
    if (!desc || !ppBuf || desc->dwSize < sizeof(DSCBUFFERDESC1) || !desc->lpwfxFormat ||
        desc->dwBufferBytes == 0u) {
      return DSERR_INVALIDPARAM;
    }
    WAVEFORMATEXTENSIBLE ext{};
    uint32_t fmt = 0u;
    if (!isValidWaveFormat(desc->lpwfxFormat, &ext, &fmt) ||
        (desc->dwBufferBytes % ext.Format.nBlockAlign) != 0u) {
      return DSERR_BADFORMAT;
    }
    auto* buf = new (std::nothrow)
        DxcaCaptureBuffer(this, ext, fmt, desc->dwBufferBytes, desc->dwFlags);
    if (!buf) return DSERR_OUTOFMEMORY;
    *ppBuf = static_cast<IDirectSoundCaptureBuffer*>(buf);
    return DS_OK;
  }

 private:
  LONG refCount_ = 1;
  bool initialized_ = false;
  bool sessionAcquired_ = false;
};

class DxcaClassFactory final : public IClassFactory {
 public:
  explicit DxcaClassFactory(bool isCapture) : isCapture_(isCapture) { gState.addObjCount(); }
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
  ULONG WINAPI AddRef() override { return static_cast<ULONG>(InterlockedIncrement(&refCount_)); }
  ULONG WINAPI Release() override {
    const LONG next = InterlockedDecrement(&refCount_);
    if (next == 0) delete this;
    return static_cast<ULONG>(next);
  }
  HRESULT WINAPI CreateInstance(IUnknown* pUnkOuter, REFIID riid, void** ppv) override {
    if (pUnkOuter) return CLASS_E_NOAGGREGATION;
    if (!ppv) return E_POINTER;
    *ppv = nullptr;
    if (isCapture_) {
      auto* obj = new (std::nothrow) DxcaDirectSoundCapture();
      if (!obj) return E_OUTOFMEMORY;
      const HRESULT hr = obj->QueryInterface(riid, ppv);
      obj->Release();
      return hr;
    }
    auto* obj = new (std::nothrow) DxcaDirectSound();
    if (!obj) return E_OUTOFMEMORY;
    const HRESULT hr = obj->QueryInterface(riid, ppv);
    obj->Release();
    return hr;
  }
  HRESULT WINAPI LockServer(BOOL) override { return S_OK; }

 private:
  LONG refCount_ = 1;
  bool isCapture_;
};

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
  ULONG WINAPI AddRef() override { return static_cast<ULONG>(InterlockedIncrement(&refCount_)); }
  ULONG WINAPI Release() override {
    const LONG next = InterlockedDecrement(&refCount_);
    if (next == 0) delete this;
    return static_cast<ULONG>(next);
  }
  HRESULT WINAPI Initialize(LPCGUID,
                            LPCGUID,
                            LPCDSCBUFFERDESC,
                            LPCDSBUFFERDESC,
                            HWND,
                            DWORD,
                            LPLPDIRECTSOUNDCAPTUREBUFFER8,
                            LPLPDIRECTSOUNDBUFFER8) override {
    return initialized_ ? DSERR_ALREADYINITIALIZED : DS_OK;
  }

 private:
  LONG refCount_ = 1;
  bool initialized_;
};

}  // namespace

extern "C" {

HRESULT WINAPI DirectSoundCreate(LPCGUID lpcGuid, LPDIRECTSOUND* ppDS, LPUNKNOWN pUnkOuter) {
  if (pUnkOuter) return DSERR_NOAGGREGATION;
  if (!ppDS) return DSERR_INVALIDPARAM;
  *ppDS = nullptr;
  auto* obj = new (std::nothrow) DxcaDirectSound();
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
  auto* obj = new (std::nothrow) DxcaDirectSound();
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
  cb(nullptr, "Primary Sound Driver", "", ctx);
  GUID g = kDefaultPlaybackGuid;
  cb(&g, "dxca CoreAudio AUHAL", "auhal0", ctx);
  return DS_OK;
}

HRESULT WINAPI DirectSoundEnumerateW(LPDSENUMCALLBACKW cb, LPVOID ctx) {
  if (!cb) return DSERR_INVALIDPARAM;
  cb(nullptr, L"Primary Sound Driver", L"", ctx);
  GUID g = kDefaultPlaybackGuid;
  cb(&g, L"dxca CoreAudio AUHAL", L"auhal0", ctx);
  return DS_OK;
}

HRESULT WINAPI DirectSoundCaptureCreate(LPCGUID lpcGuid,
                                        LPDIRECTSOUNDCAPTURE* ppDSC,
                                        LPUNKNOWN pUnkOuter) {
  if (pUnkOuter) return DSERR_NOAGGREGATION;
  if (!ppDSC) return DSERR_INVALIDPARAM;
  *ppDSC = nullptr;
  auto* obj = new (std::nothrow) DxcaDirectSoundCapture();
  if (!obj) return DSERR_OUTOFMEMORY;
  const HRESULT hr = obj->Initialize(lpcGuid);
  if (FAILED(hr)) {
    obj->Release();
    return hr;
  }
  *ppDSC = obj;
  return DS_OK;
}

HRESULT WINAPI DirectSoundCaptureCreate8(LPCGUID lpcGuid,
                                         LPDIRECTSOUNDCAPTURE8* ppDSC8,
                                         LPUNKNOWN pUnkOuter) {
  return DirectSoundCaptureCreate(lpcGuid, ppDSC8, pUnkOuter);
}

HRESULT WINAPI DirectSoundCaptureEnumerateA(LPDSENUMCALLBACKA cb, LPVOID ctx) {
  if (!cb) return DSERR_INVALIDPARAM;
  cb(nullptr, "Primary Sound Capture Driver", "", ctx);
  GUID g = kDefaultCaptureGuid;
  cb(&g, "dxca CoreAudio Capture", "capture0", ctx);
  return DS_OK;
}

HRESULT WINAPI DirectSoundCaptureEnumerateW(LPDSENUMCALLBACKW cb, LPVOID ctx) {
  if (!cb) return DSERR_INVALIDPARAM;
  cb(nullptr, L"Primary Sound Capture Driver", L"", ctx);
  GUID g = kDefaultCaptureGuid;
  cb(&g, L"dxca CoreAudio Capture", L"capture0", ctx);
  return DS_OK;
}

HRESULT WINAPI GetDeviceID(LPCGUID pGuidSrc, LPGUID pGuidDest) {
  if (!pGuidDest) return DSERR_INVALIDPARAM;
  if (!pGuidSrc || IsEqualGUID(*pGuidSrc, DSDEVID_DefaultPlayback) ||
      IsEqualGUID(*pGuidSrc, DSDEVID_DefaultVoicePlayback) ||
      IsEqualGUID(*pGuidSrc, kDefaultPlaybackGuid)) {
    *pGuidDest = kDefaultPlaybackGuid;
    return DS_OK;
  }
  if (IsEqualGUID(*pGuidSrc, DSDEVID_DefaultCapture) ||
      IsEqualGUID(*pGuidSrc, DSDEVID_DefaultVoiceCapture) ||
      IsEqualGUID(*pGuidSrc, kDefaultCaptureGuid)) {
    *pGuidDest = kDefaultCaptureGuid;
    return DS_OK;
  }
  *pGuidDest = *pGuidSrc;
  return DS_OK;
}

HRESULT WINAPI DirectSoundFullDuplexCreate(LPCGUID pcGuidCapture,
                                           LPCGUID pcGuidRender,
                                           LPCDSCBUFFERDESC pcDSCBufferDesc,
                                           LPCDSBUFFERDESC pcDSBufferDesc,
                                           HWND hWnd,
                                           DWORD dwLevel,
                                           LPDIRECTSOUNDFULLDUPLEX* ppDSFD,
                                           LPDIRECTSOUNDCAPTUREBUFFER8* ppDSCBuffer8,
                                           LPDIRECTSOUNDBUFFER8* ppDSBuffer8,
                                           LPUNKNOWN pUnkOuter) {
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
  capBuf->QueryInterface(IID_IDirectSoundCaptureBuffer8, reinterpret_cast<void**>(ppDSCBuffer8));
  capBuf->Release();
  dsBuf->QueryInterface(IID_IDirectSoundBuffer8, reinterpret_cast<void**>(ppDSBuffer8));
  dsBuf->Release();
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
  const bool isRender =
      IsEqualGUID(rclsid, CLSID_DirectSound) || IsEqualGUID(rclsid, CLSID_DirectSound8);
  const bool isCapture = IsEqualGUID(rclsid, CLSID_DirectSoundCapture) ||
                         IsEqualGUID(rclsid, CLSID_DirectSoundCapture8);
  if (!isRender && !isCapture) return CLASS_E_CLASSNOTAVAILABLE;
  auto* cf = new (std::nothrow) DxcaClassFactory(isCapture);
  if (!cf) return E_OUTOFMEMORY;
  const HRESULT hr = cf->QueryInterface(riid, ppv);
  cf->Release();
  return hr;
}

HRESULT WINAPI DllCanUnloadNow(void) {
  return gState.objCount() == 0 ? S_OK : S_FALSE;
}

}  // extern "C"
