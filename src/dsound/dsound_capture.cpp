// DirectSoundCapture8, capture FX, full-duplex, and KS private property set.
#include "dsound_internal.hpp"

namespace dxca::dsound::detail {

// --- DirectSoundCapture8 ---

#ifndef __IDirectSoundCaptureFXAec_INTERFACE_DEFINED__
#define __IDirectSoundCaptureFXAec_INTERFACE_DEFINED__
struct DSCFXAec {
  BOOL fEnable = TRUE;
  BOOL fNoiseFill = TRUE;
  DWORD dwMode = 0u;
};
constexpr GUID kIidCaptureFxAec = {
    0xad74143du, 0x903du, 0x4ab7u, {0x80u, 0x66u, 0x28u, 0xd3u, 0x63u, 0x03u, 0x6du, 0x65u}};
struct IDirectSoundCaptureFXAec : public IUnknown {
  virtual HRESULT WINAPI SetAllParameters(const DSCFXAec* pDscFxAec) = 0;
  virtual HRESULT WINAPI GetAllParameters(DSCFXAec* pDscFxAec) = 0;
  virtual HRESULT WINAPI GetStatus(DWORD* pdwStatus) = 0;
  virtual HRESULT WINAPI Reset() = 0;
};
#endif

#ifndef __IDirectSoundCaptureFXNoiseSuppress_INTERFACE_DEFINED__
#define __IDirectSoundCaptureFXNoiseSuppress_INTERFACE_DEFINED__
struct DSCFXNoiseSuppress {
  BOOL fEnable = TRUE;
};
constexpr GUID kIidCaptureFxNs = {
    0xed311e41u, 0xfbaeu, 0x4175u, {0x96u, 0x25u, 0xcdu, 0x08u, 0x54u, 0xf6u, 0x93u, 0xcau}};
struct IDirectSoundCaptureFXNoiseSuppress : public IUnknown {
  virtual HRESULT WINAPI SetAllParameters(const DSCFXNoiseSuppress* pDscFxNoiseSuppress) = 0;
  virtual HRESULT WINAPI GetAllParameters(DSCFXNoiseSuppress* pDscFxNoiseSuppress) = 0;
  virtual HRESULT WINAPI Reset() = 0;
};
#endif

class DxcaCaptureFxNode {
 public:
  virtual ~DxcaCaptureFxNode() = default;
  virtual HRESULT queryFx(REFIID riid, void** ppv) = 0;
  virtual ULONG addRefFx() = 0;
  virtual ULONG releaseFx() = 0;
  virtual REFCLSID fxClass() const noexcept = 0;
  virtual REFCLSID fxInstance() const noexcept = 0;
};

class DxcaCaptureFxAec final : public IDirectSoundCaptureFXAec, public DxcaCaptureFxNode {
 public:
  DxcaCaptureFxAec(GUID cls, GUID inst) : cls_(cls), inst_(inst) {}
  HRESULT WINAPI QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, kIidCaptureFxAec)) {
      *ppv = static_cast<IDirectSoundCaptureFXAec*>(this);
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
  HRESULT WINAPI SetAllParameters(const DSCFXAec* p) override {
    if (!p || !dxca::dsound::validateDsCaptureFxAecMode(p->dwMode)) return DSERR_INVALIDPARAM;
    params_ = *p;
    return DS_OK;
  }
  HRESULT WINAPI GetAllParameters(DSCFXAec* p) override {
    if (!p) return DSERR_INVALIDPARAM;
    *p = params_;
    return DS_OK;
  }
  HRESULT WINAPI GetStatus(DWORD* pdwStatus) override {
    if (!pdwStatus) return DSERR_INVALIDPARAM;
    *pdwStatus = dxca::dsound::resolveDsCaptureFxAecStatus(params_.fEnable != FALSE);
    return DS_OK;
  }
  HRESULT WINAPI Reset() override {
    params_ = DSCFXAec{};
    return DS_OK;
  }
  HRESULT queryFx(REFIID riid, void** ppv) override { return QueryInterface(riid, ppv); }
  ULONG addRefFx() override { return AddRef(); }
  ULONG releaseFx() override { return Release(); }
  REFCLSID fxClass() const noexcept override { return cls_; }
  REFCLSID fxInstance() const noexcept override { return inst_; }

 private:
  dxca::protocol::TryAddRefCounter refCount_{1};
  GUID cls_{};
  GUID inst_{};
  DSCFXAec params_{};
};

class DxcaCaptureFxNs final : public IDirectSoundCaptureFXNoiseSuppress, public DxcaCaptureFxNode {
 public:
  DxcaCaptureFxNs(GUID cls, GUID inst) : cls_(cls), inst_(inst) {}
  HRESULT WINAPI QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, kIidCaptureFxNs)) {
      *ppv = static_cast<IDirectSoundCaptureFXNoiseSuppress*>(this);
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
  HRESULT WINAPI SetAllParameters(const DSCFXNoiseSuppress* p) override {
    if (!p) return DSERR_INVALIDPARAM;
    params_ = *p;
    return DS_OK;
  }
  HRESULT WINAPI GetAllParameters(DSCFXNoiseSuppress* p) override {
    if (!p) return DSERR_INVALIDPARAM;
    *p = params_;
    return DS_OK;
  }
  HRESULT WINAPI Reset() override {
    params_ = DSCFXNoiseSuppress{};
    return DS_OK;
  }
  HRESULT queryFx(REFIID riid, void** ppv) override { return QueryInterface(riid, ppv); }
  ULONG addRefFx() override { return AddRef(); }
  ULONG releaseFx() override { return Release(); }
  REFCLSID fxClass() const noexcept override { return cls_; }
  REFCLSID fxInstance() const noexcept override { return inst_; }

 private:
  dxca::protocol::TryAddRefCounter refCount_{1};
  GUID cls_{};
  GUID inst_{};
  DSCFXNoiseSuppress params_{};
};

class DxcaCaptureBuffer final : public IDirectSoundCaptureBuffer8 {
 public:
  class CaptureNotifyTearoff final : public IDirectSoundNotify {
   public:
    explicit CaptureNotifyTearoff(DxcaCaptureBuffer* owner) : owner_(owner) {}
    HRESULT WINAPI QueryInterface(REFIID riid, void** ppv) override {
      return owner_->QueryInterface(riid, ppv);
    }
    ULONG WINAPI AddRef() override { return owner_->addRefInterface(owner_->refNotify_); }
    ULONG WINAPI Release() override { return owner_->releaseInterface(owner_->refNotify_); }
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
    InitializeCriticalSection(&refCs_);
    InitializeCriticalSection(&cs_);
    gState.addObjCount();
    if (parent_) parent_->AddRef();
    pcmBytes_.assign(bufBytes_, fmt_.Format.wBitsPerSample == 8u ? 128u : 0u);
  }

  ~DxcaCaptureBuffer() {
    Stop();
    stopNotifyThread();
    for (DxcaCaptureFxNode* n : fxChain_) {
      if (n) n->releaseFx();
    }
    fxChain_.clear();
    DeleteCriticalSection(&cs_);
    DeleteCriticalSection(&refCs_);
    if (parent_) parent_->Release();
    gState.decObjCount();
  }

  static DWORD WINAPI captureNotifyProc(LPVOID param) {
    auto* self = static_cast<DxcaCaptureBuffer*>(param);
    while (WaitForSingleObject(self->notifyStopEvent_, 10u) == WAIT_TIMEOUT) {
      std::vector<HANDLE> toSignal;
      {
        dxca::protocol::ScopedHierarchicalCs capLock(&self->cs_, dxca::protocol::LockLevel::Voice);
        self->pumpRingLocked(toSignal);
      }
      for (HANDLE ev : toSignal) {
        SetEvent(ev);
      }
    }
    return 0u;
  }

  void ensureNotifyThread() {
    if (!notifyThread_) {
      notifyStopEvent_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
      if (notifyStopEvent_) {
        notifyThread_ = CreateThread(nullptr, 0u, captureNotifyProc, this, 0u, nullptr);
      }
    }
  }

  void stopNotifyThread() {
    dxca::protocol::joinWorkerThread(notifyThread_, notifyStopEvent_);
  }

  void setIsDs8(bool v) noexcept { isDs8_ = v; }

  void attachFxList(DWORD dwFxCount, const DSCEFFECTDESC* descs) {
    if (dwFxCount == 0u || !descs) return;
    for (DWORD i = 0u; i < dwFxCount; ++i) {
      if (descs[i].dwSize < sizeof(DSCEFFECTDESC)) continue;
      if (IsEqualGUID(descs[i].guidDSCFXClass, GUID_DSCFX_CLASS_AEC) ||
          IsEqualGUID(descs[i].guidDSCFXInstance, GUID_DSCFX_MS_AEC) ||
          IsEqualGUID(descs[i].guidDSCFXInstance, GUID_DSCFX_SYSTEM_AEC)) {
        auto* n = new (std::nothrow)
            DxcaCaptureFxAec(descs[i].guidDSCFXClass, descs[i].guidDSCFXInstance);
        if (n) fxChain_.push_back(n);
      } else if (IsEqualGUID(descs[i].guidDSCFXClass, GUID_DSCFX_CLASS_NS) ||
                 IsEqualGUID(descs[i].guidDSCFXInstance, GUID_DSCFX_MS_NS) ||
                 IsEqualGUID(descs[i].guidDSCFXInstance, GUID_DSCFX_SYSTEM_NS)) {
        auto* n = new (std::nothrow)
            DxcaCaptureFxNs(descs[i].guidDSCFXClass, descs[i].guidDSCFXInstance);
        if (n) fxChain_.push_back(n);
      }
    }
  }

  HRESULT WINAPI QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    const uint32_t rk =
        (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IDirectSoundCaptureBuffer))
            ? 0u
            : (IsEqualGUID(riid, IID_IDirectSoundCaptureBuffer8)
                   ? 1u
                   : (IsEqualGUID(riid, IID_IDirectSoundNotify) ? 2u : 3u));
    if (!dxca::dsound::resolveDsCaptureBufferQi(isDs8_, rk)) {
      *ppv = nullptr;
      return E_NOINTERFACE;
    }
    if (rk == 2u) {
      *ppv = &notifyTearoff_;
      addRefInterface(refNotify_);
    } else {
      *ppv = static_cast<IDirectSoundCaptureBuffer8*>(this);
      addRefInterface(refBuf_);
    }
    return S_OK;
  }

  ULONG addRefInterface(uint32_t& ifaceRef) noexcept {
    dxca::protocol::ScopedHierarchicalCs refLock(&refCs_, dxca::protocol::LockLevel::Xapo);
    ++ifaceRef;
    ++refTotal_;
    return static_cast<ULONG>(ifaceRef);
  }

  ULONG releaseInterface(uint32_t& ifaceRef) {
    ULONG res = 0u;
    bool destroy = false;
    {
      dxca::protocol::ScopedHierarchicalCs refLock(&refCs_, dxca::protocol::LockLevel::Xapo);
      const auto step = dxca::dsound::stepDsoundIfaceRelease(ifaceRef, refTotal_);
      ifaceRef = static_cast<uint32_t>(step.nextIfaceRef);
      refTotal_ = static_cast<uint32_t>(step.nextTotalRef);
      res = static_cast<ULONG>(step.nextIfaceRef);
      destroy = step.shouldDestroy;
    }
    if (destroy) delete this;
    return res;
  }

  ULONG WINAPI AddRef() override { return addRefInterface(refBuf_); }
  ULONG WINAPI Release() override { return releaseInterface(refBuf_); }

  HRESULT WINAPI GetCaps(LPDSCBCAPS lpCaps) override {
    if (!lpCaps ||
        !dxca::dsound::validateDsStructSize(lpCaps->dwSize,
                                            static_cast<uint32_t>(sizeof(DSCBCAPS)))) {
      return DSERR_INVALIDPARAM;
    }
    lpCaps->dwFlags = flags_;
    lpCaps->dwBufferBytes = bufBytes_;
    lpCaps->dwReserved = 0u;
    return DS_OK;
  }

  void pumpRingLocked(std::vector<HANDLE>& toSignal) {
    if (!capturing_) return;
    DxcaSharedCaptureRingHeader* hdr = winedxca_get_capture_ring_hdr();
    const uint8_t* ringData = winedxca_get_capture_ring_data();
    if (!hdr || !ringData || hdr->capacityBytes == 0u) return;

    const uint32_t bpf = fmt_.Format.nBlockAlign;
    const uint64_t w = __atomic_load_n(&hdr->writeByteOffset, __ATOMIC_ACQUIRE);
    const uint64_t rawR = __atomic_load_n(&hdr->readByteOffset, __ATOMIC_RELAXED);
    const auto plan = dxca::dsound::stepCaptureRingConsume(w, rawR, hdr->capacityBytes, bpf);
    if (!plan.valid) return;
    uint64_t r = plan.alignedReadOff;
    const uint32_t toRead = static_cast<uint32_t>(plan.toReadBytes);

    const uint32_t prevPos = readCursor_;
    const uint32_t cap = hdr->capacityBytes;
    uint32_t remaining = toRead;
    bool hitEobStop = false;
    while (remaining > 0u) {
      const uint32_t srcOff = static_cast<uint32_t>(r % cap);
      const uint32_t chunk = std::min<uint32_t>(
          {remaining, cap - srcOff, static_cast<uint32_t>(bufBytes_ - writeCursor_)});
      std::memcpy(pcmBytes_.data() + writeCursor_, ringData + srcOff, chunk);
      r += chunk;
      remaining -= chunk;
      writeCursor_ = (writeCursor_ + chunk) % bufBytes_;
      if (!looping_ && writeCursor_ == 0u) {
        const auto tr = dxca::dsound::stepDsNotifyProtocol("PlayingOneShot", "EndOfBuffer");
        capturing_ = (tr.nextState != "Stopped");
        hitEobStop = tr.firesOffsetStop;
        DxcaCmdCaptureControlPayload stopCmd{DXCA_CAPTURE_ACT_STOP, 0u, 0u, 0u};
        winedxca_submit_packet(DXCA_CMD_CAPTURE_CONTROL, 0u, &stopCmd, sizeof(stopCmd), 1, nullptr);
        break;
      }
    }
    readCursor_ = writeCursor_;
    __atomic_store_n(&hdr->readByteOffset, r, __ATOMIC_RELEASE);

    for (const auto& n : notifies_) {
      if (!n.hEventNotify) continue;
      if (n.dwOffset == static_cast<DWORD>(DSBPN_OFFSETSTOP) && hitEobStop) {
        toSignal.push_back(n.hEventNotify);
      } else if (n.dwOffset != static_cast<DWORD>(DSBPN_OFFSETSTOP) &&
                 dxca::dsound::notifyOffsetCrossedSafe(prevPos, readCursor_, n.dwOffset, bufBytes_,
                                                       looping_, capturing_)) {
        toSignal.push_back(n.hEventNotify);
      }
    }
  }

  HRESULT WINAPI GetCurrentPosition(LPDWORD lpdwCapturePos, LPDWORD lpdwReadPos) override {
    std::vector<HANDLE> toSignal;
    DWORD capPos = 0u;
    DWORD readPos = 0u;
    {
      dxca::protocol::ScopedHierarchicalCs capLock(&cs_, dxca::protocol::LockLevel::Voice);
      pumpRingLocked(toSignal);
      const auto cur = dxca::dsound::computeCaptureCursors(readCursor_, fmt_.Format.nBlockAlign,
                                                           bufBytes_, capturing_);
      capPos = static_cast<DWORD>(cur.capturePos);
      readPos = static_cast<DWORD>(cur.readPos);
    }
    for (HANDLE ev : toSignal) {
      SetEvent(ev);
    }
    if (lpdwCapturePos) *lpdwCapturePos = capPos;
    if (lpdwReadPos) *lpdwReadPos = readPos;
    return DS_OK;
  }

  HRESULT WINAPI GetFormat(LPWAVEFORMATEX lpwfx, DWORD cb, LPDWORD pcb) override {
    const bool isExt = (fmt_.Format.wFormatTag == WAVE_FORMAT_EXTENSIBLE);
    const auto plan =
        dxca::dsound::planDsGetFormat(isExt, lpwfx != nullptr, cb, pcb != nullptr);
    if (!plan.ok) {
      if (pcb) *pcb = 0u;
      return DSERR_INVALIDPARAM;
    }
    if (lpwfx && plan.copyBytes > 0u) {
      std::memcpy(lpwfx, &fmt_, static_cast<size_t>(plan.copyBytes));
    }
    if (pcb) *pcb = static_cast<DWORD>(plan.writtenBytes);
    return DS_OK;
  }

  HRESULT WINAPI GetStatus(LPDWORD lpdwStatus) override {
    if (!lpdwStatus) return DSERR_INVALIDPARAM;
    dxca::protocol::ScopedHierarchicalCs capLock(&cs_, dxca::protocol::LockLevel::Voice);
    *lpdwStatus = dxca::dsound::composeDsCaptureStatusFlags(capturing_, looping_);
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
                      DWORD dwFlags) override {
    if (!dxca::dsound::validateDsCaptureLockArgs(dwFlags, pp1 != nullptr, pb1 != nullptr,
                                                 pp2 != nullptr, pb2 != nullptr)) {
      return DSERR_INVALIDPARAM;
    }
    dxca::protocol::ScopedHierarchicalCs capLock(&cs_, dxca::protocol::LockLevel::Voice);
    uint32_t o1 = 0u;
    uint32_t l1 = 0u;
    uint32_t o2 = 0u;
    uint32_t l2 = 0u;
    const bool entire = (dwFlags & 0x00000001u) != 0u;  // DSCBLOCK_ENTIREBUFFER
    if (!dxca::dsound::computeCircularLockSlices(bufBytes_, dwReadCursor, dwReadBytes, entire, &o1,
                                                 &l1, &o2, &l2)) {
      return DSERR_INVALIDPARAM;
    }
    if (l2 > 0u && (!pp2 || !pb2)) {
      return DSERR_INVALIDPARAM;
    }
    const uint32_t totalLen = l1 + l2;
    for (const auto& existing : activeLocks_) {
      if (dxca::dsound::locksOverlapCircular(bufBytes_, o1, totalLen, existing.off1,
                                             existing.len1 + existing.len2)) {
        return DSERR_INVALIDPARAM;
      }
    }
    ActiveLock al{};
    al.off1 = o1;
    al.len1 = l1;
    al.off2 = o2;
    al.len2 = l2;
    al.p1 = pcmBytes_.data() + o1;
    al.p2 = l2 > 0u ? (pcmBytes_.data() + o2) : nullptr;
    activeLocks_.push_back(al);
    *pp1 = al.p1;
    *pb1 = al.len1;
    if (pp2) *pp2 = al.p2;
    if (pb2) *pb2 = al.len2;
    return DS_OK;
  }

  HRESULT WINAPI Start(DWORD dwFlags) override {
    if (!dxca::dsound::validateDsCaptureStart(dwFlags)) {
      return DSERR_INVALIDPARAM;
    }
    dxca::protocol::ScopedHierarchicalCs capLock(&cs_, dxca::protocol::LockLevel::Voice);
    const bool wantLoop = (dwFlags & DSCBSTART_LOOPING) != 0u;
    const std::string_view curSt =
        capturing_ ? (looping_ ? "PlayingLoop" : "PlayingOneShot") : "Stopped";
    const auto tr =
        dxca::dsound::stepDsNotifyProtocol(curSt, wantLoop ? "PlayLoop" : "PlayOneShot");
    if (capturing_) {
      looping_ = (tr.nextState == "PlayingLoop");
      return DS_OK;
    }
    // Flush any stale unread capture ring bytes from a previous capture session.
    if (DxcaSharedCaptureRingHeader* hdr = winedxca_get_capture_ring_hdr()) {
      const uint64_t w = __atomic_load_n(&hdr->writeByteOffset, __ATOMIC_ACQUIRE);
      __atomic_store_n(&hdr->readByteOffset, w, __ATOMIC_RELEASE);
    }
    looping_ = (tr.nextState == "PlayingLoop");
    capturing_ = (tr.nextState != "Stopped");
    DxcaCmdCaptureControlPayload cfgCmd{DXCA_CAPTURE_ACT_CONFIGURE, fmt_.Format.nSamplesPerSec,
                                        fmt_.Format.nChannels, dxcaFmt_};
    winedxca_submit_packet(DXCA_CMD_CAPTURE_CONTROL, 0u, &cfgCmd, sizeof(cfgCmd), 1, nullptr);
    DxcaCmdCaptureControlPayload startCmd{DXCA_CAPTURE_ACT_START, fmt_.Format.nSamplesPerSec,
                                          fmt_.Format.nChannels, dxcaFmt_};
    winedxca_submit_packet(DXCA_CMD_CAPTURE_CONTROL, 0u, &startCmd, sizeof(startCmd), 1, nullptr);
    if (!notifies_.empty()) {
      ensureNotifyThread();
    }
    return DS_OK;
  }

  HRESULT WINAPI Stop() override {
    std::vector<HANDLE> toSignal;
    {
      dxca::protocol::ScopedHierarchicalCs capLock(&cs_, dxca::protocol::LockLevel::Voice);
      const std::string_view curSt =
          capturing_ ? (looping_ ? "PlayingLoop" : "PlayingOneShot") : "Stopped";
      const auto tr = dxca::dsound::stepDsNotifyProtocol(curSt, "StopCall");
      if (capturing_) {
        capturing_ = (tr.nextState != "Stopped");
        DxcaCmdCaptureControlPayload stopCmd{DXCA_CAPTURE_ACT_STOP, 0u, 0u, 0u};
        winedxca_submit_packet(DXCA_CMD_CAPTURE_CONTROL, 0u, &stopCmd, sizeof(stopCmd), 1, nullptr);
        if (tr.firesOffsetStop) {
          for (const auto& n : notifies_) {
            if (n.dwOffset == static_cast<DWORD>(DSBPN_OFFSETSTOP) && n.hEventNotify) {
              toSignal.push_back(n.hEventNotify);
            }
          }
        }
      }
    }
    for (HANDLE ev : toSignal) {
      SetEvent(ev);
    }
    return DS_OK;
  }

  HRESULT WINAPI Unlock(LPVOID pv1, DWORD cb1, LPVOID pv2, DWORD cb2) override {
    dxca::protocol::ScopedHierarchicalCs capLock(&cs_, dxca::protocol::LockLevel::Voice);
    bool found = false;
    for (auto it = activeLocks_.begin(); it != activeLocks_.end(); ++it) {
      if (dxca::dsound::validateDsUnlockMatch(it->p1 == pv1, cb1, it->len1, pv2 == nullptr, cb2,
                                              it->p2 == pv2, it->len2)) {
        activeLocks_.erase(it);
        found = true;
        break;
      }
    }
    return found ? DS_OK : DSERR_INVALIDPARAM;
  }
  HRESULT WINAPI GetObjectInPath(REFGUID rguidObject,
                                 DWORD dwIndex,
                                 REFGUID rguidInterface,
                                 LPVOID* ppObj) override {
    if (!ppObj) return DSERR_INVALIDPARAM;
    *ppObj = nullptr;
    DWORD matchIdx = 0u;
    const bool anyObj = IsEqualGUID(rguidObject, GUID_All_Objects);
    for (DxcaCaptureFxNode* n : fxChain_) {
      if (!n) continue;
      if (anyObj || IsEqualGUID(n->fxClass(), rguidObject) ||
          IsEqualGUID(n->fxInstance(), rguidObject)) {
        if (matchIdx == dwIndex) {
          return n->queryFx(rguidInterface, ppObj);
        }
        ++matchIdx;
      }
    }
    return DSERR_OBJECTNOTFOUND;
  }
  HRESULT WINAPI GetFXStatus(DWORD dwEffectsCount, LPDWORD pdwFXStatus) override {
    if (!dxca::dsound::validateDsCaptureFxStatus(
            dwEffectsCount, static_cast<uint32_t>(fxChain_.size()), pdwFXStatus != nullptr)) {
      return DSERR_INVALIDPARAM;
    }
    for (DWORD i = 0u; i < dwEffectsCount; ++i) {
      pdwFXStatus[i] = fxChain_[i] ? DSCFXR_LOCSOFTWARE : 0u;
    }
    return DS_OK;
  }

  HRESULT setNotifies(DWORD c, LPCDSBPOSITIONNOTIFY p) {
    if ((c > 0u && !p) || (c == 0u && p != nullptr)) return DSERR_INVALIDPARAM;
    for (DWORD i = 0u; i < c; ++i) {
      const DWORD prevOff = (i > 0u) ? p[i - 1u].dwOffset : 0u;
      if (!dxca::dsound::validateDsNotifyOffsetStep(i, p[i].hEventNotify != nullptr, p[i].dwOffset,
                                                    prevOff, bufBytes_)) {
        return DSERR_INVALIDPARAM;
      }
    }
    dxca::protocol::ScopedHierarchicalCs capLock(&cs_, dxca::protocol::LockLevel::Voice);
    const std::string_view curSt =
        capturing_ ? (looping_ ? "PlayingLoop" : "PlayingOneShot") : "Stopped";
    if (!dxca::dsound::stepDsNotifyProtocol(curSt, "SetNotifies").allowsSetNotifies) {
      return DSERR_INVALIDCALL;
    }
    if (c > 0u) {
      notifies_.assign(p, p + c);
      ensureNotifyThread();
    } else {
      notifies_.clear();
    }
    return DS_OK;
  }

 private:
  IDirectSoundCapture* parent_;
  bool isDs8_ = true;
  WAVEFORMATEXTENSIBLE fmt_;
  uint32_t dxcaFmt_;
  DWORD bufBytes_;
  DWORD flags_;
  CRITICAL_SECTION refCs_{};
  uint32_t refTotal_ = 1u;
  uint32_t refBuf_ = 1u;
  uint32_t refNotify_ = 0u;
  CRITICAL_SECTION cs_{};
  HANDLE notifyStopEvent_ = nullptr;
  HANDLE notifyThread_ = nullptr;
  std::vector<uint8_t> pcmBytes_{};
  std::vector<ActiveLock> activeLocks_{};
  std::vector<DSBPOSITIONNOTIFY> notifies_{};
  std::vector<DxcaCaptureFxNode*> fxChain_{};
  DWORD writeCursor_ = 0u;
  DWORD readCursor_ = 0u;
  bool capturing_ = false;
  bool looping_ = false;
  CaptureNotifyTearoff notifyTearoff_{this};
};

class DxcaDirectSoundCapture final : public IDirectSoundCapture8 {
 public:
  explicit DxcaDirectSoundCapture(bool isDs8 = true) : isDs8_(isDs8) { gState.addObjCount(); }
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
  ULONG WINAPI AddRef() override { return static_cast<ULONG>(refCount_.addRef()); }
  ULONG WINAPI Release() override {
    const int32_t next = refCount_.release();
    if (next == 0) delete this;
    return static_cast<ULONG>(next);
  }

  HRESULT WINAPI Initialize(LPCGUID lpcGuid) override {
    const bool guidAllowed =
        (lpcGuid == nullptr || IsEqualGUID(*lpcGuid, GUID_NULL) ||
         IsEqualGUID(*lpcGuid, DSDEVID_DefaultCapture) ||
         IsEqualGUID(*lpcGuid, DSDEVID_DefaultVoiceCapture) ||
         isEnumeratedGuid(*lpcGuid, kDefaultCaptureGuid));
    const uint32_t iv = dxca::dsound::validateDsInit(initialized_, guidAllowed);
    if (iv == 1u) return DSERR_ALREADYINITIALIZED;
    if (iv == 2u) return DSERR_NODRIVER;
    if (!gState.acquireSession()) return DSERR_NODRIVER;
    sessionAcquired_ = true;
    initialized_ = true;
    return DS_OK;
  }

  HRESULT WINAPI GetCaps(LPDSCCAPS lpCaps) override {
    if (!initialized_) return DSERR_UNINITIALIZED;
    if (!lpCaps ||
        !dxca::dsound::validateDsStructSize(lpCaps->dwSize,
                                            static_cast<uint32_t>(sizeof(DSCCAPS)))) {
      return DSERR_INVALIDPARAM;
    }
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
    if (!desc || !ppBuf ||
        !dxca::dsound::validateDsVersionedStructSize(
            desc->dwSize, static_cast<uint32_t>(sizeof(DSCBUFFERDESC1)),
            static_cast<uint32_t>(sizeof(DSCBUFFERDESC))) ||
        !desc->lpwfxFormat) {
      return DSERR_INVALIDPARAM;
    }
    WAVEFORMATEXTENSIBLE ext{};
    uint32_t fmt = 0u;
    if (!isValidWaveFormat(desc->lpwfxFormat, &ext, &fmt)) {
      return DSERR_BADFORMAT;
    }
    const DWORD fxCount = (desc->dwSize >= sizeof(DSCBUFFERDESC)) ? desc->dwFXCount : 0u;
    const DSCEFFECTDESC* fxDescs =
        (desc->dwSize >= sizeof(DSCBUFFERDESC)) ? desc->lpDSCFXDesc : nullptr;
    if (dxca::dsound::validateDsCaptureCreate(desc->dwFlags, desc->dwBufferBytes,
                                              ext.Format.nBlockAlign, fxCount,
                                              fxDescs != nullptr) != 0u) {
      return DSERR_INVALIDPARAM;
    }
    for (DWORD i = 0u; i < fxCount; ++i) {
      if (!dxca::dsound::validateDsStructSize(fxDescs[i].dwSize,
                                              static_cast<uint32_t>(sizeof(DSCEFFECTDESC)))) {
        return DSERR_INVALIDPARAM;
      }
    }
    auto* buf = new (std::nothrow)
        DxcaCaptureBuffer(this, ext, fmt, desc->dwBufferBytes, desc->dwFlags);
    if (!buf) return DSERR_OUTOFMEMORY;
    buf->setIsDs8(isDs8_);
    if (fxCount > 0u && fxDescs) {
      buf->attachFxList(fxCount, fxDescs);
    }
    *ppBuf = static_cast<IDirectSoundCaptureBuffer*>(buf);
    return DS_OK;
  }

 private:
  dxca::protocol::TryAddRefCounter refCount_{1};
  bool isDs8_ = true;
  bool initialized_ = false;
  bool sessionAcquired_ = false;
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
  ULONG WINAPI AddRef() override { return static_cast<ULONG>(refCount_.addRef()); }
  ULONG WINAPI Release() override {
    const int32_t next = refCount_.release();
    if (next == 0) delete this;
    return static_cast<ULONG>(next);
  }
  HRESULT WINAPI Initialize(LPCGUID pcGuidCapture,
                            LPCGUID pcGuidRender,
                            LPCDSCBUFFERDESC pcDSCBufferDesc,
                            LPCDSBUFFERDESC pcDSBufferDesc,
                            HWND hWnd,
                            DWORD dwLevel,
                            LPLPDIRECTSOUNDCAPTUREBUFFER8 ppDSCBuffer8,
                            LPLPDIRECTSOUNDBUFFER8 ppDSBuffer8) override {
    if (initialized_) return DSERR_ALREADYINITIALIZED;
    const HRESULT hr = DirectSoundFullDuplexCreate(
        pcGuidCapture, pcGuidRender, pcDSCBufferDesc, pcDSBufferDesc, hWnd, dwLevel, nullptr,
        ppDSCBuffer8, ppDSBuffer8, nullptr);
    if (SUCCEEDED(hr)) {
      initialized_ = true;
    }
    return hr;
  }

 private:
  dxca::protocol::TryAddRefCounter refCount_{1};
  bool initialized_;
};


constexpr GUID kPropSetDirectSoundDevice = {
    0x84624f82u, 0x25ecu, 0x11d1u, {0xa4u, 0xd8u, 0x00u, 0xc0u, 0x4fu, 0xc2u, 0x8au, 0xcau}};

class DxcaDirectSoundPrivate final : public IKsPropertySet {
 public:
  DxcaDirectSoundPrivate() { gState.addObjCount(); }
  ~DxcaDirectSoundPrivate() { gState.decObjCount(); }

  HRESULT WINAPI QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IKsPropertySet)) {
      *ppv = static_cast<IKsPropertySet*>(this);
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
  HRESULT WINAPI Get(REFGUID guidPropSet,
                     ULONG dwPropID,
                     LPVOID,
                     ULONG,
                     LPVOID pPropData,
                     ULONG cbPropData,
                     PULONG pcbReturned) override {
    if (!IsEqualGUID(guidPropSet, kPropSetDirectSoundDevice)) {
      return DSERR_UNSUPPORTED;
    }
    if (!pPropData || cbPropData == 0u) return DSERR_INVALIDPARAM;
    // Canonical dsconf.h property IDs verified in Lean (`DxcaCore.FrontendProtocols.dsPrivatePropKind`):
    // 1=WAVEDEVICEMAPPING_A, 2=DESCRIPTION_1, 3=ENUMERATE_1, 4=WAVEDEVICEMAPPING_W,
    // 5=DESCRIPTION_A, 6=DESCRIPTION_W, 7=ENUMERATE_A, 8=ENUMERATE_W.
    struct DsPropWaveMapA {
      LPCSTR DeviceName;
      ULONG DataFlow;
      GUID DeviceId;
    };
    struct DsPropWaveMapW {
      LPCWSTR DeviceName;
      ULONG DataFlow;
      GUID DeviceId;
    };
    struct DsPropDesc1 {
      GUID DeviceId;
      CHAR DescriptionA[256];
      WCHAR DescriptionW[256];
      CHAR ModuleA[260];
      WCHAR ModuleW[260];
      ULONG Type;
      ULONG DataFlow;
      ULONG WaveDeviceId;
      ULONG Devnode;
    };
    struct DsPropDescA {
      ULONG Type;
      ULONG DataFlow;
      GUID DeviceId;
      LPSTR Description;
      LPSTR Module;
      LPSTR Interface;
      ULONG WaveDeviceId;
    };
    struct DsPropDescW {
      ULONG Type;
      ULONG DataFlow;
      GUID DeviceId;
      LPWSTR Description;
      LPWSTR Module;
      LPWSTR Interface;
      ULONG WaveDeviceId;
    };
    using EnumCb1 = BOOL(CALLBACK*)(DsPropDesc1*, LPVOID);
    using EnumCbA = BOOL(CALLBACK*)(DsPropDescA*, LPVOID);
    using EnumCbW = BOOL(CALLBACK*)(DsPropDescW*, LPVOID);
    struct DsPropEnum1 {
      EnumCb1 Callback;
      LPVOID Context;
    };
    struct DsPropEnumA {
      EnumCbA Callback;
      LPVOID Context;
    };
    struct DsPropEnumW {
      EnumCbW Callback;
      LPVOID Context;
    };

    const uint32_t kind = dxca::generated::frontend_math::dsPrivatePropKind(dwPropID);
    switch (kind) {
      case 1u: {  // WAVEDEVICEMAPPING_A
        if (!dxca::dsound::validateDsPrivatePropSize(
                kind, cbPropData, static_cast<uint32_t>(sizeof(DsPropWaveMapA)))) {
          return DSERR_INVALIDPARAM;
        }
        auto* d = static_cast<DsPropWaveMapA*>(pPropData);
        d->DeviceId = (d->DataFlow == 1u) ? kDefaultCaptureGuid : kDefaultPlaybackGuid;
        if (pcbReturned) *pcbReturned = sizeof(DsPropWaveMapA);
        return DS_OK;
      }
      case 4u: {  // WAVEDEVICEMAPPING_W
        if (!dxca::dsound::validateDsPrivatePropSize(
                kind, cbPropData, static_cast<uint32_t>(sizeof(DsPropWaveMapW)))) {
          return DSERR_INVALIDPARAM;
        }
        auto* d = static_cast<DsPropWaveMapW*>(pPropData);
        d->DeviceId = (d->DataFlow == 1u) ? kDefaultCaptureGuid : kDefaultPlaybackGuid;
        if (pcbReturned) *pcbReturned = sizeof(DsPropWaveMapW);
        return DS_OK;
      }
      case 2u: {  // DESCRIPTION_1
        if (!dxca::dsound::validateDsPrivatePropSize(
                kind, cbPropData, static_cast<uint32_t>(sizeof(DsPropDesc1)))) {
          return DSERR_INVALIDPARAM;
        }
        auto* d = static_cast<DsPropDesc1*>(pPropData);
        const bool cap = (d->DataFlow == 1u) || IsEqualGUID(d->DeviceId, kDefaultCaptureGuid);
        d->DeviceId = cap ? kDefaultCaptureGuid : kDefaultPlaybackGuid;
        std::snprintf(d->DescriptionA, sizeof(d->DescriptionA), "%s",
                      cap ? "dxca CoreAudio Capture" : "dxca CoreAudio AUHAL");
        for (size_t i = 0; i < 255u && d->DescriptionA[i]; ++i) {
          d->DescriptionW[i] = static_cast<WCHAR>(static_cast<unsigned char>(d->DescriptionA[i]));
          d->DescriptionW[i + 1u] = L'\0';
        }
        std::snprintf(d->ModuleA, sizeof(d->ModuleA), "%s", cap ? "capture0" : "auhal0");
        for (size_t i = 0; i < 259u && d->ModuleA[i]; ++i) {
          d->ModuleW[i] = static_cast<WCHAR>(static_cast<unsigned char>(d->ModuleA[i]));
          d->ModuleW[i + 1u] = L'\0';
        }
        d->Type = 2u;  // DIRECTSOUNDDEVICE_TYPE_WDM
        d->DataFlow = cap ? 1u : 0u;
        d->WaveDeviceId = 0u;
        d->Devnode = 0u;
        if (pcbReturned) *pcbReturned = sizeof(DsPropDesc1);
        return DS_OK;
      }
      case 5u: {  // DESCRIPTION_A
        if (!dxca::dsound::validateDsPrivatePropSize(
                kind, cbPropData, static_cast<uint32_t>(sizeof(DsPropDescA)))) {
          return DSERR_INVALIDPARAM;
        }
        auto* d = static_cast<DsPropDescA*>(pPropData);
        const bool cap = (d->DataFlow == 1u) || IsEqualGUID(d->DeviceId, kDefaultCaptureGuid);
        static char kRenderDescA[] = "dxca CoreAudio AUHAL";
        static char kCapDescA[] = "dxca CoreAudio Capture";
        static char kRenderModA[] = "auhal0";
        static char kCapModA[] = "capture0";
        static char kIfaceA[] = "dxca://coreaudio";
        d->Type = 2u;
        d->DataFlow = cap ? 1u : 0u;
        d->DeviceId = cap ? kDefaultCaptureGuid : kDefaultPlaybackGuid;
        d->Description = cap ? kCapDescA : kRenderDescA;
        d->Module = cap ? kCapModA : kRenderModA;
        d->Interface = kIfaceA;
        d->WaveDeviceId = 0u;
        if (pcbReturned) *pcbReturned = sizeof(DsPropDescA);
        return DS_OK;
      }
      case 6u: {  // DESCRIPTION_W
        if (!dxca::dsound::validateDsPrivatePropSize(
                kind, cbPropData, static_cast<uint32_t>(sizeof(DsPropDescW)))) {
          return DSERR_INVALIDPARAM;
        }
        auto* d = static_cast<DsPropDescW*>(pPropData);
        const bool cap = (d->DataFlow == 1u) || IsEqualGUID(d->DeviceId, kDefaultCaptureGuid);
        static WCHAR kRenderDescW[] = L"dxca CoreAudio AUHAL";
        static WCHAR kCapDescW[] = L"dxca CoreAudio Capture";
        static WCHAR kRenderModW[] = L"auhal0";
        static WCHAR kCapModW[] = L"capture0";
        static WCHAR kIfaceW[] = L"dxca://coreaudio";
        d->Type = 2u;
        d->DataFlow = cap ? 1u : 0u;
        d->DeviceId = cap ? kDefaultCaptureGuid : kDefaultPlaybackGuid;
        d->Description = cap ? kCapDescW : kRenderDescW;
        d->Module = cap ? kCapModW : kRenderModW;
        d->Interface = kIfaceW;
        d->WaveDeviceId = 0u;
        if (pcbReturned) *pcbReturned = sizeof(DsPropDescW);
        return DS_OK;
      }
      case 3u: {  // ENUMERATE_1
        if (!dxca::dsound::validateDsPrivatePropSize(
                kind, cbPropData, static_cast<uint32_t>(sizeof(DsPropEnum1)))) {
          return DSERR_INVALIDPARAM;
        }
        auto* e = static_cast<DsPropEnum1*>(pPropData);
        if (e->Callback) {
          DsPropDesc1 desc{};
          desc.DataFlow = 0u;
          ULONG ret = 0u;
          Get(guidPropSet, 2u, nullptr, 0u, &desc, sizeof(desc), &ret);
          if (e->Callback(&desc, e->Context)) {
            DsPropDesc1 capDesc{};
            capDesc.DataFlow = 1u;
            Get(guidPropSet, 2u, nullptr, 0u, &capDesc, sizeof(capDesc), &ret);
            e->Callback(&capDesc, e->Context);
          }
        }
        if (pcbReturned) *pcbReturned = sizeof(DsPropEnum1);
        return DS_OK;
      }
      case 7u: {  // ENUMERATE_A
        if (!dxca::dsound::validateDsPrivatePropSize(
                kind, cbPropData, static_cast<uint32_t>(sizeof(DsPropEnumA)))) {
          return DSERR_INVALIDPARAM;
        }
        auto* e = static_cast<DsPropEnumA*>(pPropData);
        if (e->Callback) {
          DsPropDescA desc{};
          desc.DataFlow = 0u;
          ULONG ret = 0u;
          Get(guidPropSet, 5u, nullptr, 0u, &desc, sizeof(desc), &ret);
          if (e->Callback(&desc, e->Context)) {
            DsPropDescA capDesc{};
            capDesc.DataFlow = 1u;
            Get(guidPropSet, 5u, nullptr, 0u, &capDesc, sizeof(capDesc), &ret);
            e->Callback(&capDesc, e->Context);
          }
        }
        if (pcbReturned) *pcbReturned = sizeof(DsPropEnumA);
        return DS_OK;
      }
      case 8u: {  // ENUMERATE_W
        if (!dxca::dsound::validateDsPrivatePropSize(
                kind, cbPropData, static_cast<uint32_t>(sizeof(DsPropEnumW)))) {
          return DSERR_INVALIDPARAM;
        }
        auto* e = static_cast<DsPropEnumW*>(pPropData);
        if (e->Callback) {
          DsPropDescW desc{};
          desc.DataFlow = 0u;
          ULONG ret = 0u;
          Get(guidPropSet, 6u, nullptr, 0u, &desc, sizeof(desc), &ret);
          if (e->Callback(&desc, e->Context)) {
            DsPropDescW capDesc{};
            capDesc.DataFlow = 1u;
            Get(guidPropSet, 6u, nullptr, 0u, &capDesc, sizeof(capDesc), &ret);
            e->Callback(&capDesc, e->Context);
          }
        }
        if (pcbReturned) *pcbReturned = sizeof(DsPropEnumW);
        return DS_OK;
      }
      default:
        return DSERR_UNSUPPORTED;
    }
  }
  HRESULT WINAPI Set(REFGUID guidPropSet, ULONG, LPVOID, ULONG, LPVOID, ULONG) override {
    return IsEqualGUID(guidPropSet, kPropSetDirectSoundDevice) ? DSERR_ACCESSDENIED
                                                               : DSERR_UNSUPPORTED;
  }
  HRESULT WINAPI QuerySupport(REFGUID guidPropSet, ULONG dwPropID, PULONG pTypeSupport) override {
    if (!pTypeSupport) return DSERR_INVALIDPARAM;
    if (IsEqualGUID(guidPropSet, kPropSetDirectSoundDevice) &&
        dxca::generated::frontend_math::dsPrivatePropKind(dwPropID) != 0u) {
      *pTypeSupport = KSPROPERTY_SUPPORT_GET;
      return DS_OK;
    }
    *pTypeSupport = 0u;
    return DSERR_UNSUPPORTED;
  }

 private:
  dxca::protocol::TryAddRefCounter refCount_{1};
};

HRESULT createDirectSoundCaptureInstance(bool isDs8, REFIID riid, void** ppv) {
  auto* obj = new (std::nothrow) DxcaDirectSoundCapture(isDs8);
  if (!obj) return E_OUTOFMEMORY;
  const HRESULT hr = obj->QueryInterface(riid, ppv);
  obj->Release();
  return hr;
}

HRESULT createDirectSoundCaptureInit(bool isDs8, LPCGUID lpcGuid, void** ppOut) {
  auto* obj = new (std::nothrow) DxcaDirectSoundCapture(isDs8);
  if (!obj) return E_OUTOFMEMORY;
  const HRESULT hr = obj->Initialize(lpcGuid);
  if (FAILED(hr)) {
    obj->Release();
    return hr;
  }
  *ppOut = static_cast<IDirectSoundCapture8*>(obj);
  return DS_OK;
}

HRESULT createDirectSoundFullDuplexInstance(bool initialized, REFIID riid, void** ppv) {
  auto* obj = new (std::nothrow) DxcaDirectSoundFullDuplex(initialized);
  if (!obj) return E_OUTOFMEMORY;
  const HRESULT hr = obj->QueryInterface(riid, ppv);
  obj->Release();
  return hr;
}

HRESULT createDirectSoundPrivateInstance(REFIID riid, void** ppv) {
  auto* obj = new (std::nothrow) DxcaDirectSoundPrivate();
  if (!obj) return E_OUTOFMEMORY;
  const HRESULT hr = obj->QueryInterface(riid, ppv);
  obj->Release();
  return hr;
}

}  // namespace dxca::dsound::detail
