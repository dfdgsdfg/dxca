#pragma once

#include "dsound_state.hpp"
#include "dsound_eax_types.hpp"

namespace dxca::dsound::detail {

class DxcaDirectSoundBuffer;

class DxcaFxNode {
 public:
  virtual ~DxcaFxNode() = default;
  virtual HRESULT QueryFxInterface(REFIID riid, void** ppv) = 0;
  virtual ULONG AddRefFx() = 0;
  virtual ULONG ReleaseFx() = 0;
  virtual REFCLSID clsid() const noexcept = 0;
  virtual uint32_t auxSlot() const noexcept = 0;
  virtual void setAuxSlot(uint32_t slot) noexcept = 0;
  virtual void pushToUnix() = 0;
  virtual void processInPlace(uint8_t*, uint32_t, uint64_t) {}
  virtual void detachOwner() noexcept = 0;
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
  ULONG addRefInterface(uint32_t& ifaceRef) noexcept;
  ULONG releaseInterface(uint32_t& ifaceRef);
  bool tryAddRefInternal() noexcept;
  bool tryAddRefPrimaryExternal() noexcept;
  void releaseInternal();
  void readCursorAndStateLocked(DWORD& outPlay, DWORD& outWrite, bool& outPlaying) noexcept;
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
  void clearFxChain();

  DxcaDirectSound* device_;
  bool isPrimary_;
  DWORD flags_;
  DsBufferSlab* slab_;
  uint32_t voiceId_;

  CRITICAL_SECTION refCs_{};
  uint32_t refTotal_ = 1u;
  uint32_t refBuf_ = 1u;
  uint32_t refListener_ = 0u;
  uint32_t ref3d_ = 0u;
  uint32_t refNotify_ = 0u;
  uint32_t refKs_ = 0u;
  CRITICAL_SECTION cs_{};

  LONG volumeMb_ = 0;
  LONG panMb_ = 0;
  DWORD frequency_ = 48000u;
  bool playing_ = false;
  bool looping_ = false;
  uint64_t primaryStartMs_ = 0u;
  uint64_t primaryAccumMs_ = 0u;
  uint32_t trackedPlayByte_ = 0u;
  uint32_t lastLifecycleSeq_ = 0u;
  uint32_t lastNotifyPos_ = 0u;
  bool notifyWasPlaying_ = false;

  WAVEFORMATEXTENSIBLE primaryFmt_{};
  std::vector<DSBPOSITIONNOTIFY> notifies_{};
  std::vector<DxcaFxNode*> fxChain_{};

  DS3DBUFFER ds3dCommitted_{};
  DS3DBUFFER ds3dDeferred_{};
  bool ds3dDirty_ = false;

  Eax20BufferProps eaxBufCommitted_{};
  Eax20BufferProps eaxBufDeferred_{};
  bool eaxBufDirty_ = false;
  Eax30BufferProps eax30BufCommitted_{};
  Eax30BufferProps eax30BufDeferred_{};
  bool eax30BufDirty_ = false;
  Eax45SourceProps eax45Source_{};
  Eax45SourceProps eax45SourceDeferred_{};
  bool eax45SourceDirty_ = false;
  uint8_t activeEaxVersion_ = 0u;
  float eax10ReverbMix_ = 0.0f;
  uint32_t voiceManagerMode_ = 0u;
  uint32_t voiceManagerPriority_ = 0u;

  ListenerTearoff listenerTearoff_{this};
  Buffer3DTearoff buffer3dTearoff_{this};
  NotifyTearoff notifyTearoff_{this};
  KsPropertyTearoff ksTearoff_{this};
};

class DxcaDirectSound final : public IDirectSound8 {
 public:
  explicit DxcaDirectSound(bool isDs8 = true);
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
  void refresh3DBuffers();
  void pushListenerToUnix();
  void commitEaxListenerToUnix();
  void commitEax10ToUnix();
  void commitEax30ToUnix();
  void commitEax45SlotToUnix(uint32_t slotIdx);

  dxca::protocol::TryAddRefCounter refCount_{1};
  bool isDs8_ = true;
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

  Eax10ListenerProps eax10Committed_{};
  Eax10ListenerProps eax10Deferred_{};
  bool eax10Dirty_ = false;
  Eax20ListenerProps eaxCommitted_{};
  Eax20ListenerProps eaxDeferred_{};
  bool eax20Dirty_ = false;
  Eax30ListenerProps eax30Committed_{};
  Eax30ListenerProps eax30Deferred_{};
  bool eax30Dirty_ = false;
  Eax45ContextProps eax45Context_{};
  Eax45ContextProps eax45ContextDeferred_{};
  bool eax45ContextDirty_ = false;
  Eax45SlotProps eax45Slots_[4]{};
  Eax45SlotProps eax45SlotsDeferred_[4]{};
  bool eax45SlotDirty_[4]{};
};

DWORD WINAPI notifyWatcherProc(LPVOID param);

}  // namespace dxca::dsound::detail
