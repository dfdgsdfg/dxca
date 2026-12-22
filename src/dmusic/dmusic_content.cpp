// SPDX-License-Identifier: LGPL-2.1-or-later
// Layer 1: DirectMusic Collection, DirectMusic8, Loader, and content factories.
#include "generated/peripheral_guards.generated.hpp"
#include "dmusic_content.hpp"

namespace dxca::dmusic::com {

struct IReferenceClockCom : public IUnknown {
  virtual HRESULT STDMETHODCALLTYPE GetTime(int64_t* pTime) = 0;
  virtual HRESULT STDMETHODCALLTYPE AdviseTime(int64_t baseTime, int64_t streamTime, HANDLE hEvent,
                                               DWORD_PTR* pdwAdviseCookie) = 0;
  virtual HRESULT STDMETHODCALLTYPE AdvisePeriodic(int64_t startTime, int64_t periodTime,
                                                   HANDLE hSemaphore,
                                                   DWORD_PTR* pdwAdviseCookie) = 0;
  virtual HRESULT STDMETHODCALLTYPE Unadvise(DWORD_PTR dwAdviseCookie) = 0;
};

class DxcaReferenceClock final : public IReferenceClockCom {
public:
  DxcaReferenceClock() { gActiveObjects.fetch_add(1, std::memory_order_relaxed); }
  ~DxcaReferenceClock() { gActiveObjects.fetch_sub(1, std::memory_order_relaxed); }

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, kIidIReferenceClock)) {
      *ppv = static_cast<IReferenceClockCom*>(this);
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
  HRESULT STDMETHODCALLTYPE GetTime(int64_t* pTime) override {
    if (!pTime) return E_POINTER;
    LARGE_INTEGER freq{};
    LARGE_INTEGER now{};
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&now);
    *pTime = (freq.QuadPart > 0 && now.QuadPart >= 0)
                 ? static_cast<int64_t>(dxca::generated::frontend_math::framesToHns(
                       static_cast<uint64_t>(now.QuadPart),
                       static_cast<uint32_t>(std::min<int64_t>(freq.QuadPart, 0xFFFFFFFFLL))))
                 : 0LL;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE AdviseTime(int64_t, int64_t, HANDLE hEvent,
                                       DWORD_PTR* pdwAdviseCookie) override {
    if (!pdwAdviseCookie) return E_POINTER;
    *pdwAdviseCookie = static_cast<DWORD_PTR>(InterlockedIncrement(&nextCookie_));
    if (hEvent) SetEvent(hEvent);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE AdvisePeriodic(int64_t, int64_t, HANDLE,
                                           DWORD_PTR* pdwAdviseCookie) override {
    if (!pdwAdviseCookie) return E_POINTER;
    *pdwAdviseCookie = static_cast<DWORD_PTR>(InterlockedIncrement(&nextCookie_));
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE Unadvise(DWORD_PTR) override { return S_OK; }

private:
  LONG refCount_ = 1;
  LONG nextCookie_ = 1;
};

struct IDirectMusicInstrumentCom : public IUnknown {
  virtual HRESULT STDMETHODCALLTYPE GetPatch(DWORD* pdwPatch) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetPatch(DWORD dwPatch) = 0;
};

class DxcaInstrument final : public IDirectMusicInstrumentCom {
public:
  explicit DxcaInstrument(DWORD patch) : patch_(patch) {
    gActiveObjects.fetch_add(1, std::memory_order_relaxed);
  }
  ~DxcaInstrument() { gActiveObjects.fetch_sub(1, std::memory_order_relaxed); }

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, kIidIDirectMusicInstrument)) {
      *ppv = static_cast<IDirectMusicInstrumentCom*>(this);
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
  HRESULT STDMETHODCALLTYPE GetPatch(DWORD* pdwPatch) override {
    if (!pdwPatch) return E_POINTER;
    *pdwPatch = patch_;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE SetPatch(DWORD dwPatch) override {
    patch_ = dwPatch;
    return S_OK;
  }

private:
  LONG refCount_ = 1;
  DWORD patch_ = 0u;
};

class DxcaDownloadedInstrument final : public IUnknown {
public:
  DxcaDownloadedInstrument() { gActiveObjects.fetch_add(1, std::memory_order_relaxed); }
  ~DxcaDownloadedInstrument() { gActiveObjects.fetch_sub(1, std::memory_order_relaxed); }

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) ||
        IsEqualGUID(riid, kIidIDirectMusicDownloadedInstrument)) {
      *ppv = static_cast<IUnknown*>(this);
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

private:
  LONG refCount_ = 1;
};

struct IDirectMusicBufferCom : public IUnknown {
  virtual HRESULT STDMETHODCALLTYPE Flush() = 0;
  virtual HRESULT STDMETHODCALLTYPE TotalTime(int64_t* prtTime) = 0;
  virtual HRESULT STDMETHODCALLTYPE PackStructured(int64_t rt, DWORD dwChannelGroup,
                                                   DWORD dwChannelMessage) = 0;
  virtual HRESULT STDMETHODCALLTYPE PackUnstructured(int64_t rt, DWORD dwChannelGroup, DWORD cb,
                                                     uint8_t* lpb) = 0;
  virtual HRESULT STDMETHODCALLTYPE ResetReadPtr() = 0;
  virtual HRESULT STDMETHODCALLTYPE GetNextEvent(int64_t* prt, DWORD* pdwChannelGroup,
                                                 DWORD* pdwLength, uint8_t** ppData) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetRawBufferPtr(uint8_t** ppData) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetStartTime(int64_t* prt) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetUsedBytes(DWORD* pcb) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetMaxBytes(DWORD* pcb) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetBufferFormat(GUID* pGuidFormat) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetStartTime(int64_t rt) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetUsedBytes(DWORD cb) = 0;
};

class DxcaMusicBuffer final : public IDirectMusicBufferCom {
public:
  explicit DxcaMusicBuffer(DWORD maxBytes) : data_(std::clamp<DWORD>(maxBytes, 1024u, 65536u), 0u) {
    gActiveObjects.fetch_add(1, std::memory_order_relaxed);
  }
  ~DxcaMusicBuffer() { gActiveObjects.fetch_sub(1, std::memory_order_relaxed); }

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, kIidIDirectMusicBuffer)) {
      *ppv = static_cast<IDirectMusicBufferCom*>(this);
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
  HRESULT STDMETHODCALLTYPE Flush() override {
    usedBytes_ = 0u;
    readPos_ = 0u;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE TotalTime(int64_t* prtTime) override {
    if (!prtTime) return E_POINTER;
    *prtTime = 0;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE PackStructured(int64_t, DWORD, DWORD dwMsg) override {
    if (usedBytes_ + 4u > data_.size()) return E_FAIL;
    std::memcpy(data_.data() + usedBytes_, &dwMsg, 4u);
    usedBytes_ += 4u;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE PackUnstructured(int64_t, DWORD, DWORD cb, uint8_t* lpb) override {
    if (!lpb && cb > 0u) return E_POINTER;
    if (cb > data_.size() - usedBytes_) return E_FAIL;
    if (cb > 0u) std::memcpy(data_.data() + usedBytes_, lpb, cb);
    usedBytes_ += cb;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE ResetReadPtr() override {
    readPos_ = 0u;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetNextEvent(int64_t* prt, DWORD* pdwGroup, DWORD* pdwLen,
                                         uint8_t** ppData) override {
    if (readPos_ >= usedBytes_) return S_FALSE;
    if (prt) *prt = startTime_;
    if (pdwGroup) *pdwGroup = 0u;
    if (pdwLen) *pdwLen = usedBytes_ - readPos_;
    if (ppData) *ppData = data_.data() + readPos_;
    readPos_ = usedBytes_;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetRawBufferPtr(uint8_t** ppData) override {
    if (!ppData) return E_POINTER;
    *ppData = data_.data();
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetStartTime(int64_t* prt) override {
    if (!prt) return E_POINTER;
    *prt = startTime_;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetUsedBytes(DWORD* pcb) override {
    if (!pcb) return E_POINTER;
    *pcb = usedBytes_;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetMaxBytes(DWORD* pcb) override {
    if (!pcb) return E_POINTER;
    *pcb = static_cast<DWORD>(data_.size());
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetBufferFormat(GUID* pGuidFormat) override {
    if (!pGuidFormat) return E_POINTER;
    *pGuidFormat = GUID{};
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE SetStartTime(int64_t rt) override {
    startTime_ = rt;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE SetUsedBytes(DWORD cb) override {
    if (cb > data_.size()) return E_INVALIDARG;
    usedBytes_ = cb;
    return S_OK;
  }

private:
  LONG refCount_ = 1;
  std::vector<uint8_t> data_{};
  DWORD usedBytes_ = 0u;
  DWORD readPos_ = 0u;
  int64_t startTime_ = 0;
};

struct IDirectMusicPortCom : public IUnknown {
  virtual HRESULT STDMETHODCALLTYPE PlayBuffer(IUnknown* pBuffer) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetReadNotificationHandle(HANDLE hEvent) = 0;
  virtual HRESULT STDMETHODCALLTYPE Read(IUnknown* pBuffer) = 0;
  virtual HRESULT STDMETHODCALLTYPE DownloadInstrument(IUnknown* pInstrument,
                                                       IUnknown** ppDownloadedInstrument,
                                                       void* pNoteRanges,
                                                       DWORD dwNumNoteRanges) = 0;
  virtual HRESULT STDMETHODCALLTYPE UnloadInstrument(IUnknown* pDownloadedInstrument) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetLatencyClock(IUnknown** ppClock) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetRunningStats(void* pStats) = 0;
  virtual HRESULT STDMETHODCALLTYPE Compact() = 0;
  virtual HRESULT STDMETHODCALLTYPE GetCaps(void* pPortCaps) = 0;
  virtual HRESULT STDMETHODCALLTYPE DeviceIoControl(DWORD, void*, DWORD, void*, DWORD, DWORD*,
                                                    void*) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetNumChannelGroups(DWORD dwChannelGroups) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetNumChannelGroups(DWORD* pdwChannelGroups) = 0;
  virtual HRESULT STDMETHODCALLTYPE Activate(BOOL fActive) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetChannelPriority(DWORD, DWORD, DWORD) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetChannelPriority(DWORD, DWORD, DWORD* pdwPriority) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetDirectSound(IUnknown*, IUnknown*) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetFormat(void* pWfx, DWORD* pdwWfxSize,
                                              DWORD* pdwBufferSize) = 0;
};

class DxcaMusicPort final : public IDirectMusicPortCom {
public:
  DxcaMusicPort() { gActiveObjects.fetch_add(1, std::memory_order_relaxed); }
  ~DxcaMusicPort() { gActiveObjects.fetch_sub(1, std::memory_order_relaxed); }

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, kIidIDirectMusicPort)) {
      *ppv = static_cast<IDirectMusicPortCom*>(this);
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
  HRESULT STDMETHODCALLTYPE PlayBuffer(IUnknown*) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE SetReadNotificationHandle(HANDLE) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE Read(IUnknown*) override { return S_FALSE; }
  HRESULT STDMETHODCALLTYPE DownloadInstrument(IUnknown* pInst, IUnknown** ppDown, void*,
                                               DWORD) override {
    if (ppDown) *ppDown = nullptr;
    if (!pInst || !ppDown) return E_POINTER;
    *ppDown = newDmusDownloadedInstrument();
    return *ppDown ? S_OK : E_OUTOFMEMORY;
  }
  HRESULT STDMETHODCALLTYPE UnloadInstrument(IUnknown*) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE GetLatencyClock(IUnknown** ppClock) override {
    if (!ppClock) return E_POINTER;
    *ppClock = newDmusReferenceClock();
    return *ppClock ? S_OK : E_OUTOFMEMORY;
  }
  HRESULT STDMETHODCALLTYPE GetRunningStats(void* pStats) override {
    if (!pStats) return E_POINTER;
    DWORD sz = 0u;
    std::memcpy(&sz, pStats, sizeof(DWORD));
    if (sz < sizeof(DWORD)) return E_INVALIDARG;
    const DWORD clearLen = std::min<DWORD>(sz, 32u);
    if (clearLen > sizeof(DWORD)) {
      std::memset(static_cast<uint8_t*>(pStats) + sizeof(DWORD), 0, clearLen - sizeof(DWORD));
    }
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE Compact() override { return S_OK; }
  HRESULT STDMETHODCALLTYPE GetCaps(void* pCaps) override {
    if (!pCaps) return E_POINTER;
    DWORD sz = 0u;
    std::memcpy(&sz, pCaps, sizeof(DWORD));
    if (sz < sizeof(DWORD)) return E_INVALIDARG;
    const DWORD clearLen = std::min<DWORD>(sz, 320u);
    if (clearLen > sizeof(DWORD)) {
      std::memset(static_cast<uint8_t*>(pCaps) + sizeof(DWORD), 0, clearLen - sizeof(DWORD));
    }
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE DeviceIoControl(DWORD, void*, DWORD, void*, DWORD, DWORD* pRet,
                                            void*) override {
    if (pRet) *pRet = 0u;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE SetNumChannelGroups(DWORD n) override {
    channelGroups_ = std::max<DWORD>(1u, n);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetNumChannelGroups(DWORD* p) override {
    if (!p) return E_POINTER;
    *p = channelGroups_;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE Activate(BOOL) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE SetChannelPriority(DWORD, DWORD, DWORD) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE GetChannelPriority(DWORD, DWORD, DWORD* p) override {
    if (!p) return E_POINTER;
    *p = 0u;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE SetDirectSound(IUnknown*, IUnknown*) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE GetFormat(void* pWfx, DWORD* pdwWfxSize, DWORD* pdwBufSize) override {
    if (pdwBufSize) *pdwBufSize = 44100u * 4u;
    if (!pdwWfxSize) return E_POINTER;
    if (!pWfx) {
      *pdwWfxSize = 18u;
      return S_OK;
    }
    if (*pdwWfxSize < 18u) return E_INVALIDARG;
#pragma pack(push, 1)
    struct PcmFmt {
      uint16_t tag, ch;
      uint32_t rate, avgBytes;
      uint16_t align, bits, cbSize;
    };
#pragma pack(pop)
    static_assert(sizeof(PcmFmt) == 18u, "WAVEFORMATEX must be 18 bytes");
    const PcmFmt fmt{1u, 2u, 44100u, 176400u, 4u, 16u, 0u};
    std::memcpy(pWfx, &fmt, sizeof(fmt));
    *pdwWfxSize = sizeof(fmt);
    return S_OK;
  }

private:
  LONG refCount_ = 1;
  DWORD channelGroups_ = 1u;
};

IUnknown* newDmusReferenceClock() {
  return new (std::nothrow) DxcaReferenceClock();
}
IUnknown* newDmusDownloadedInstrument() {
  return new (std::nothrow) DxcaDownloadedInstrument();
}
IUnknown* newDmusPort() {
  return new (std::nothrow) DxcaMusicPort();
}

HRESULT STDMETHODCALLTYPE DxcaSegment::InitPlay(IUnknown** ppSegState, IUnknown*, DWORD) {
  if (!ppSegState) return E_POINTER;
  auto* st = new (std::nothrow) DxcaSegmentState(this);
  if (!st) {
    *ppSegState = nullptr;
    return E_OUTOFMEMORY;
  }
  *ppSegState = static_cast<IDirectMusicSegmentState8Com*>(st);
  return S_OK;
}

class DxcaCollection final : public IDirectMusicCollection8Com {
public:
  explicit DxcaCollection(std::vector<uint8_t> dlsBytes) : dlsBytes_(std::move(dlsBytes)) {
    gActiveObjects.fetch_add(1, std::memory_order_relaxed);
    if (!dlsBytes_.empty()) {
      (void)winedxca_midi_command(DXCA_MIDI_ACT_LOAD_BANK, 0u, dlsBytes_.data(),
                                  static_cast<uint32_t>(dlsBytes_.size()), nullptr);
    }
  }
  ~DxcaCollection() { gActiveObjects.fetch_sub(1, std::memory_order_relaxed); }

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, kIidIDirectMusicCollection)) {
      *ppv = static_cast<IDirectMusicCollection8Com*>(this);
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
  HRESULT STDMETHODCALLTYPE GetInstrument(DWORD dwPatch, IUnknown** pp) override {
    if (!pp) return E_POINTER;
    auto* inst = new (std::nothrow) DxcaInstrument(dwPatch);
    if (!inst) {
      *pp = nullptr;
      return E_OUTOFMEMORY;
    }
    *pp = static_cast<IDirectMusicInstrumentCom*>(inst);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE EnumInstrument(DWORD, DWORD*, wchar_t*, DWORD) override {
    return S_FALSE;
  }

private:
  LONG refCount_ = 1;
  std::vector<uint8_t> dlsBytes_{};
};

class DxcaDirectMusic8 final : public IDirectMusic8Com {
public:
  DxcaDirectMusic8() { gActiveObjects.fetch_add(1, std::memory_order_relaxed); }
  ~DxcaDirectMusic8() { gActiveObjects.fetch_sub(1, std::memory_order_relaxed); }

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, kIidIDirectMusic) ||
        IsEqualGUID(riid, kIidIDirectMusic2) || IsEqualGUID(riid, kIidIDirectMusic8) ||
        IsEqualGUID(riid, kClsidDirectMusic)) {
      *ppv = static_cast<IDirectMusic8Com*>(this);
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
  HRESULT STDMETHODCALLTYPE EnumPort(DWORD, void*) override { return S_FALSE; }
  HRESULT STDMETHODCALLTYPE CreateMusicBuffer(void* pDesc, IUnknown** pp,
                                              IUnknown* pUnkOuter) override {
    if (!pp) return E_POINTER;
    *pp = nullptr;
    if (pUnkOuter) return CLASS_E_NOAGGREGATION;
    DWORD cbBuf = 4096u;
    if (pDesc) {
      // DMUS_BUFFERDESC: dwSize (0), dwFlags (4), guidBufferFormat (8..23), cbBuffer (24).
      DWORD sz = 0u;
      std::memcpy(&sz, pDesc, sizeof(DWORD));
      if (sz >= 28u) {
        std::memcpy(&cbBuf, static_cast<const uint8_t*>(pDesc) + 24u, sizeof(DWORD));
      }
    }
    auto* buf = new (std::nothrow) DxcaMusicBuffer(cbBuf);
    if (!buf) return E_OUTOFMEMORY;
    *pp = static_cast<IDirectMusicBufferCom*>(buf);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE CreatePort(REFGUID, void*, IUnknown** pp,
                                       IUnknown* pUnkOuter) override {
    if (!pp) return E_POINTER;
    *pp = nullptr;
    if (pUnkOuter) return CLASS_E_NOAGGREGATION;
    *pp = newDmusPort();
    return *pp ? S_OK : E_OUTOFMEMORY;
  }
  HRESULT STDMETHODCALLTYPE EnumMasterClock(DWORD, void*) override { return S_FALSE; }
  HRESULT STDMETHODCALLTYPE GetMasterClock(GUID* g, IUnknown** pp) override {
    if (g) *g = kGuidSysClock;
    if (pp) {
      *pp = newDmusReferenceClock();
      return *pp ? S_OK : E_OUTOFMEMORY;
    }
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE SetMasterClock(REFGUID) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE Activate(BOOL) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE GetDefaultPort(GUID* g) override {
    if (g) *g = kClsidDirectMusicSynth;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE SetDirectSound(IUnknown*, HWND) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE SetExternalMasterClock(IUnknown*) override { return S_OK; }

private:
  LONG refCount_ = 1;
};

class DxcaLoader final : public IDirectMusicLoader8Com {
public:
  DxcaLoader() { gActiveObjects.fetch_add(1, std::memory_order_relaxed); }
  ~DxcaLoader() { gActiveObjects.fetch_sub(1, std::memory_order_relaxed); }

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, kIidIDirectMusicLoader) ||
        IsEqualGUID(riid, kIidIDirectMusicLoader8)) {
      *ppv = static_cast<IDirectMusicLoader8Com*>(this);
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

  HRESULT STDMETHODCALLTYPE GetObject(DmusObjectDesc* pDesc, REFIID riid, void** ppv) override {
    if (!pDesc || !ppv) return E_POINTER;
    *ppv = nullptr;
    if (!dxca::generated::frontend_math::validateDsStructSize(
            pDesc->dwSize, static_cast<uint32_t>(sizeof(DmusObjectDesc)))) {
      return E_INVALIDARG;
    }

    const bool hasDefObj = (pDesc->dwValidData & kDmusObjObject) != 0u &&
                           IsEqualGUID(pDesc->guidObject, kGuidDefaultGmCollection) != 0;
    const bool hasMem =
        (pDesc->dwValidData & kDmusObjMemory) != 0u && pDesc->pbMemData && pDesc->llMemLength > 0;
    const bool hasStream = (pDesc->dwValidData & kDmusObjStream) != 0u && pDesc->pStream != nullptr;
    const bool hasFile = (pDesc->dwValidData & (kDmusObjFilename | kDmusObjFullpath)) != 0u &&
                         pDesc->wszFileName[0] != L'\0';
    const uint32_t srcKind = dxca::generated::peripheral_guards::selectDmusLoaderSource(
        hasDefObj, hasMem, hasStream, hasFile);

    if (srcKind == 1u) {
      auto* col = new (std::nothrow) DxcaCollection({});
      if (!col) return E_OUTOFMEMORY;
      const HRESULT hr = col->QueryInterface(riid, ppv);
      col->Release();
      return hr;
    }

    std::vector<uint8_t> bytes;
    if (srcKind == 2u) {
      const size_t sz =
          static_cast<size_t>(std::min<int64_t>(pDesc->llMemLength, 64LL * 1024 * 1024));
      bytes.assign(pDesc->pbMemData, pDesc->pbMemData + sz);
    } else if (srcKind == 3u) {
      uint8_t chunk[8192];
      while (bytes.size() < 64u * 1024u * 1024u) {
        ULONG got = 0u;
        const HRESULT rhr = pDesc->pStream->Read(chunk, sizeof(chunk), &got);
        if (got > 0u) {
          bytes.insert(bytes.end(), chunk, chunk + got);
        }
        if (FAILED(rhr) || got == 0u) break;
      }
      if (bytes.empty()) {
        return E_FAIL;
      }
    } else if (srcKind == 4u) {
      if (!readFileBytes(pDesc->wszFileName, bytes)) {
        return E_FAIL;
      }
    } else {
      return E_INVALIDARG;
    }

    DmusSegmentData parsed{};
    if (!parseSegmentContent(bytes, parsed)) {
      return E_FAIL;
    }
    if (parsed.kind == SegmentKind::RiffDls &&
        (IsEqualGUID(riid, kIidIDirectMusicCollection) ||
         IsEqualGUID(pDesc->guidClass, kClsidDirectMusicCollection))) {
      auto* col = new (std::nothrow) DxcaCollection(std::move(parsed.dlsBytes));
      if (!col) return E_OUTOFMEMORY;
      const HRESULT hr = col->QueryInterface(riid, ppv);
      col->Release();
      return hr;
    }

    auto* seg = new (std::nothrow) DxcaSegment(std::move(parsed));
    if (!seg) return E_OUTOFMEMORY;
    const HRESULT hr = seg->QueryInterface(riid, ppv);
    seg->Release();
    return hr;
  }
  HRESULT STDMETHODCALLTYPE SetObject(DmusObjectDesc*) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE SetSearchDirectory(REFGUID, const wchar_t* pwzPath, BOOL) override {
    searchDir_ = pwzPath ? pwzPath : L"";
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE ScanDirectory(REFGUID, const wchar_t*, const wchar_t*) override {
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE CacheObject(IUnknown*) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE ReleaseObject(IUnknown*) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE ClearCache(REFGUID) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE EnableCache(REFGUID, BOOL) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE EnumObject(REFGUID, DWORD, DmusObjectDesc*) override { return S_FALSE; }
  void STDMETHODCALLTYPE CollectGarbage() override {}
  HRESULT STDMETHODCALLTYPE ReleaseObjectByUnknown(IUnknown*) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE LoadObjectFromFile(REFGUID rguidClassID, REFIID iidInterfaceID,
                                               const wchar_t* pwzFilePath,
                                               void** ppObject) override {
    if (!pwzFilePath || !ppObject) return E_INVALIDARG;
    DmusObjectDesc desc{};
    desc.dwSize = sizeof(desc);
    desc.dwValidData = kDmusObjFilename;
    desc.guidClass = rguidClassID;
    wcsncpy(desc.wszFileName, pwzFilePath, MAX_PATH - 1u);
    return GetObject(&desc, iidInterfaceID, ppObject);
  }

private:
  bool readFileBytes(const wchar_t* filePath, std::vector<uint8_t>& out) const {
    std::wstring candidate = filePath;
    HANDLE hFile = CreateFileW(candidate.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                               OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hFile == INVALID_HANDLE_VALUE && !searchDir_.empty()) {
      candidate = searchDir_ + L"\\" + filePath;
      hFile = CreateFileW(candidate.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                          FILE_ATTRIBUTE_NORMAL, nullptr);
    }
    if (hFile == INVALID_HANDLE_VALUE) {
      return false;
    }
    LARGE_INTEGER sz{};
    if (!GetFileSizeEx(hFile, &sz) || sz.QuadPart <= 0 || sz.QuadPart > 64LL * 1024 * 1024) {
      CloseHandle(hFile);
      return false;
    }
    out.resize(static_cast<size_t>(sz.QuadPart));
    DWORD got = 0u;
    const BOOL ok = ReadFile(hFile, out.data(), static_cast<DWORD>(out.size()), &got, nullptr);
    CloseHandle(hFile);
    return ok && got == out.size();
  }

  LONG refCount_ = 1;
  std::wstring searchDir_{};
};

IDirectMusicSegment8Com* newDmusEmptySegment() {
  return new (std::nothrow) DxcaSegment(DmusSegmentData{});
}
IDirectMusic8Com* newDmusDirectMusic8() {
  return new (std::nothrow) DxcaDirectMusic8();
}
HRESULT createDmusLoaderObject(IUnknown** out) {
  *out = new (std::nothrow) DxcaLoader();
  return *out ? S_OK : E_OUTOFMEMORY;
}
HRESULT createDmusSegmentObject(IUnknown** out) {
  *out = new (std::nothrow) DxcaSegment(DmusSegmentData{});
  return *out ? S_OK : E_OUTOFMEMORY;
}
HRESULT createDmusCollectionObject(IUnknown** out) {
  *out = new (std::nothrow) DxcaCollection({});
  return *out ? S_OK : E_OUTOFMEMORY;
}
HRESULT createDmusDirectMusic8Object(IUnknown** out) {
  *out = new (std::nothrow) DxcaDirectMusic8();
  return *out ? S_OK : E_OUTOFMEMORY;
}

}  // namespace dxca::dmusic::com
