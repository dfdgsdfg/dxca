// SPDX-License-Identifier: LGPL-2.1-or-later
// Layer 2: DirectMusic Synth, Band, ChordMap, Style, and Script stub COM objects.
#include "dmusic_stubs.hpp"
#include "dmusic_content.hpp"

namespace dxca::dmusic::com {

class DxcaStubSynth final : public IDirectMusicSynth8Com, public IDirectMusicObjectCom {
public:
  DxcaStubSynth() { gActiveObjects.fetch_add(1, std::memory_order_relaxed); }
  ~DxcaStubSynth() { gActiveObjects.fetch_sub(1, std::memory_order_relaxed); }

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, kIidIDirectMusicSynth) ||
        IsEqualGUID(riid, kIidIDirectMusicSynth8)) {
      *ppv = static_cast<IDirectMusicSynth8Com*>(this);
      AddRef();
      return S_OK;
    }
    if (IsEqualGUID(riid, kIidIDirectMusicObject)) {
      *ppv = static_cast<IDirectMusicObjectCom*>(this);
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

  // IDirectMusicSynth8Com
  HRESULT STDMETHODCALLTYPE Open(void*) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE Close() override { return S_OK; }
  HRESULT STDMETHODCALLTYPE SetNumChannelGroups(DWORD) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE Download(HANDLE* ph, void*, BOOL* pbFree) override {
    if (ph) *ph = reinterpret_cast<HANDLE>(static_cast<uintptr_t>(1u));
    if (pbFree) *pbFree = TRUE;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE Unload(HANDLE, void*, HANDLE) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE PlayBuffer(int64_t, uint8_t*, DWORD) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE GetRunningStats(void* pStats) override {
    if (!pStats) return E_POINTER;
    DWORD dwSize = 0u;
    std::memcpy(&dwSize, pStats, sizeof(DWORD));
    if (dwSize < sizeof(DWORD)) return E_INVALIDARG;
    const DWORD clearLen = std::min<DWORD>(dwSize, 32u);
    if (clearLen > sizeof(DWORD)) {
      std::memset(static_cast<uint8_t*>(pStats) + sizeof(DWORD), 0, clearLen - sizeof(DWORD));
    }
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetPortCaps(void* pCaps) override {
    if (!pCaps) return E_POINTER;
    DWORD dwSize = 0u;
    std::memcpy(&dwSize, pCaps, sizeof(DWORD));
    if (dwSize < sizeof(DWORD)) return E_INVALIDARG;
    const DWORD clearLen = std::min<DWORD>(dwSize, 320u);
    if (clearLen > sizeof(DWORD)) {
      std::memset(static_cast<uint8_t*>(pCaps) + sizeof(DWORD), 0, clearLen - sizeof(DWORD));
    }
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE SetMasterClock(IUnknown*) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE GetLatencyClock(IUnknown** ppClock) override {
    if (!ppClock) return E_POINTER;
    *ppClock = newDmusReferenceClock();
    return *ppClock ? S_OK : E_OUTOFMEMORY;
  }
  HRESULT STDMETHODCALLTYPE Activate(BOOL) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE SetSynthSink(IUnknown*) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE Render(int16_t* pBuf, DWORD dwLen, int64_t) override {
    if (pBuf && dwLen > 0u) std::memset(pBuf, 0, static_cast<size_t>(dwLen) * 4u);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE SetChannelPriority(DWORD, DWORD, DWORD) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE GetChannelPriority(DWORD, DWORD, DWORD* pdwPrio) override {
    if (!pdwPrio) return E_POINTER;
    *pdwPrio = 0u;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetFormat(void* pWfx, DWORD* pdwSize) override {
    if (!pdwSize) return E_POINTER;
    if (!pWfx) {
      *pdwSize = 18u;
      return S_OK;
    }
    if (*pdwSize < 18u) return E_INVALIDARG;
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
    *pdwSize = sizeof(fmt);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetAppend(DWORD* pdwAppend) override {
    if (!pdwAppend) return E_POINTER;
    *pdwAppend = 0u;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE PlayVoice(int64_t, DWORD, DWORD, DWORD, DWORD, LONG, LONG, int64_t,
                                      int64_t, int64_t) override {
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE StopVoice(int64_t, DWORD) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE GetVoiceState(DWORD*, DWORD cbVoice, void* pState) override {
    if (cbVoice > 0u && !pState) return E_POINTER;
    if (pState && cbVoice > 0u) {
      const size_t n = std::min<size_t>(cbVoice, 256u);
      std::memset(pState, 0, n * 16u);
    }
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE Refresh(DWORD, DWORD) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE AssignChannelToBuses(DWORD, DWORD, DWORD*, DWORD) override {
    return S_OK;
  }

  // IDirectMusicObjectCom
  HRESULT STDMETHODCALLTYPE GetDescriptor(DmusObjectDesc* pDesc) override {
    if (!pDesc) return E_POINTER;
    pDesc->guidClass = kClsidDirectMusicSynth;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE SetDescriptor(DmusObjectDesc*) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE ParseDescriptor(IStream*, DmusObjectDesc*) override { return S_OK; }

private:
  LONG refCount_ = 1;
};

class DxcaStubBand final : public IDirectMusicBandCom, public IDirectMusicObjectCom {
public:
  DxcaStubBand() { gActiveObjects.fetch_add(1, std::memory_order_relaxed); }
  ~DxcaStubBand() { gActiveObjects.fetch_sub(1, std::memory_order_relaxed); }

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, kIidIDirectMusicBand)) {
      *ppv = static_cast<IDirectMusicBandCom*>(this);
      AddRef();
      return S_OK;
    }
    if (IsEqualGUID(riid, kIidIDirectMusicObject)) {
      *ppv = static_cast<IDirectMusicObjectCom*>(this);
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

  HRESULT STDMETHODCALLTYPE CreateSegment(IDirectMusicSegment8Com** ppSeg) override {
    if (!ppSeg) return E_POINTER;
    *ppSeg = newDmusEmptySegment();
    return *ppSeg ? S_OK : E_OUTOFMEMORY;
  }
  HRESULT STDMETHODCALLTYPE Download(IUnknown*) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE Unload(IUnknown*) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE GetDescriptor(DmusObjectDesc* pDesc) override {
    if (!pDesc) return E_POINTER;
    pDesc->guidClass = kClsidDirectMusicBand;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE SetDescriptor(DmusObjectDesc*) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE ParseDescriptor(IStream*, DmusObjectDesc*) override { return S_OK; }

private:
  LONG refCount_ = 1;
};

class DxcaStubChordMap final : public IDirectMusicChordMapCom, public IDirectMusicObjectCom {
public:
  DxcaStubChordMap() { gActiveObjects.fetch_add(1, std::memory_order_relaxed); }
  ~DxcaStubChordMap() { gActiveObjects.fetch_sub(1, std::memory_order_relaxed); }

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, kIidIDirectMusicChordMap)) {
      *ppv = static_cast<IDirectMusicChordMapCom*>(this);
      AddRef();
      return S_OK;
    }
    if (IsEqualGUID(riid, kIidIDirectMusicObject)) {
      *ppv = static_cast<IDirectMusicObjectCom*>(this);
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
  HRESULT STDMETHODCALLTYPE GetScale(DWORD* pdwScale) override {
    if (!pdwScale) return E_POINTER;
    *pdwScale = 0x00AB5AB5u;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetDescriptor(DmusObjectDesc* pDesc) override {
    if (!pDesc) return E_POINTER;
    pDesc->guidClass = kClsidDirectMusicChordMap;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE SetDescriptor(DmusObjectDesc*) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE ParseDescriptor(IStream*, DmusObjectDesc*) override { return S_OK; }

private:
  LONG refCount_ = 1;
};

class DxcaStubStyle final : public IDirectMusicStyle8Com, public IDirectMusicObjectCom {
public:
  DxcaStubStyle() { gActiveObjects.fetch_add(1, std::memory_order_relaxed); }
  ~DxcaStubStyle() { gActiveObjects.fetch_sub(1, std::memory_order_relaxed); }

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, kIidIDirectMusicStyle) ||
        IsEqualGUID(riid, kIidIDirectMusicStyle8)) {
      *ppv = static_cast<IDirectMusicStyle8Com*>(this);
      AddRef();
      return S_OK;
    }
    if (IsEqualGUID(riid, kIidIDirectMusicObject)) {
      *ppv = static_cast<IDirectMusicObjectCom*>(this);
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
  HRESULT STDMETHODCALLTYPE GetBand(wchar_t*, IDirectMusicBandCom** ppBand) override {
    if (!ppBand) return E_POINTER;
    *ppBand = new (std::nothrow) DxcaStubBand();
    return *ppBand ? S_OK : E_OUTOFMEMORY;
  }
  HRESULT STDMETHODCALLTYPE EnumBand(DWORD, wchar_t*) override { return S_FALSE; }
  HRESULT STDMETHODCALLTYPE GetDefaultBand(IDirectMusicBandCom** ppBand) override {
    if (!ppBand) return E_POINTER;
    *ppBand = new (std::nothrow) DxcaStubBand();
    return *ppBand ? S_OK : E_OUTOFMEMORY;
  }
  HRESULT STDMETHODCALLTYPE EnumMotif(DWORD, wchar_t*) override { return S_FALSE; }
  HRESULT STDMETHODCALLTYPE GetMotif(wchar_t*, IDirectMusicSegment8Com** ppSeg) override {
    if (!ppSeg) return E_POINTER;
    *ppSeg = nullptr;
    return S_FALSE;
  }
  HRESULT STDMETHODCALLTYPE GetDefaultChordMap(IUnknown** ppCm) override {
    if (!ppCm) return E_POINTER;
    *ppCm = static_cast<IDirectMusicChordMapCom*>(new (std::nothrow) DxcaStubChordMap());
    return *ppCm ? S_OK : E_OUTOFMEMORY;
  }
  HRESULT STDMETHODCALLTYPE EnumChordMap(DWORD, wchar_t*) override { return S_FALSE; }
  HRESULT STDMETHODCALLTYPE GetChordMap(wchar_t*, IUnknown** ppCm) override {
    if (!ppCm) return E_POINTER;
    *ppCm = nullptr;
    return S_FALSE;
  }
  HRESULT STDMETHODCALLTYPE GetTimeSignature(void* pTimeSig) override {
    if (!pTimeSig) return E_POINTER;
    struct Ts {
      uint32_t mtTime;
      uint8_t bBeatsPerMeasure;
      uint8_t bBeat;
      uint16_t wGridsPerBeat;
    } ts{0u, 4u, 4u, 4u};
    std::memcpy(pTimeSig, &ts, sizeof(ts));
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetEmbellishmentLength(DWORD, DWORD, DWORD* pdwMin,
                                                   DWORD* pdwMax) override {
    if (pdwMin) *pdwMin = 0u;
    if (pdwMax) *pdwMax = 0u;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetTempo(double* pTempo) override {
    if (!pTempo) return E_POINTER;
    *pTempo = 120.0;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE EnumPattern(DWORD, DWORD, wchar_t*) override { return S_FALSE; }
  HRESULT STDMETHODCALLTYPE GetDescriptor(DmusObjectDesc* pDesc) override {
    if (!pDesc) return E_POINTER;
    pDesc->guidClass = kClsidDirectMusicStyle;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE SetDescriptor(DmusObjectDesc*) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE ParseDescriptor(IStream*, DmusObjectDesc*) override { return S_OK; }

private:
  LONG refCount_ = 1;
};

class DxcaStubScript final : public IDirectMusicScriptCom, public IDirectMusicObjectCom {
public:
  DxcaStubScript() { gActiveObjects.fetch_add(1, std::memory_order_relaxed); }
  ~DxcaStubScript() { gActiveObjects.fetch_sub(1, std::memory_order_relaxed); }

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, kIidIDirectMusicScript)) {
      *ppv = static_cast<IDirectMusicScriptCom*>(this);
      AddRef();
      return S_OK;
    }
    if (IsEqualGUID(riid, kIidIDirectMusicObject)) {
      *ppv = static_cast<IDirectMusicObjectCom*>(this);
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
  HRESULT STDMETHODCALLTYPE Init(IUnknown*, void*) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE CallRoutine(wchar_t*, void*) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE SetVariableVariant(wchar_t*, VARIANT, BOOL, void*) override {
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetVariableVariant(wchar_t*, VARIANT* pvar, void*) override {
    if (!pvar) return E_POINTER;
    VariantInit(pvar);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE SetVariableNumber(wchar_t*, LONG, void*) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE GetVariableNumber(wchar_t*, LONG* plVal, void*) override {
    if (!plVal) return E_POINTER;
    *plVal = 0;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE SetVariableObject(wchar_t*, IUnknown*, void*) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE GetVariableObject(wchar_t*, REFIID, void** ppv, void*) override {
    if (!ppv) return E_POINTER;
    *ppv = nullptr;
    return E_NOINTERFACE;
  }
  HRESULT STDMETHODCALLTYPE EnumRoutine(DWORD, wchar_t*) override { return S_FALSE; }
  HRESULT STDMETHODCALLTYPE EnumVariable(DWORD, wchar_t*) override { return S_FALSE; }
  HRESULT STDMETHODCALLTYPE GetDescriptor(DmusObjectDesc* pDesc) override {
    if (!pDesc) return E_POINTER;
    pDesc->guidClass = kClsidDirectMusicScript;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE SetDescriptor(DmusObjectDesc*) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE ParseDescriptor(IStream*, DmusObjectDesc*) override { return S_OK; }

private:
  LONG refCount_ = 1;
};

HRESULT createDmusSynthObject(IUnknown** out) {
  *out = static_cast<IDirectMusicSynth8Com*>(new (std::nothrow) DxcaStubSynth());
  return *out ? S_OK : E_OUTOFMEMORY;
}
HRESULT createDmusBandObject(IUnknown** out) {
  *out = static_cast<IDirectMusicBandCom*>(new (std::nothrow) DxcaStubBand());
  return *out ? S_OK : E_OUTOFMEMORY;
}
HRESULT createDmusStyleObject(IUnknown** out) {
  *out = static_cast<IDirectMusicStyle8Com*>(new (std::nothrow) DxcaStubStyle());
  return *out ? S_OK : E_OUTOFMEMORY;
}
HRESULT createDmusChordMapObject(IUnknown** out) {
  *out = static_cast<IDirectMusicChordMapCom*>(new (std::nothrow) DxcaStubChordMap());
  return *out ? S_OK : E_OUTOFMEMORY;
}
HRESULT createDmusScriptObject(IUnknown** out) {
  *out = static_cast<IDirectMusicScriptCom*>(new (std::nothrow) DxcaStubScript());
  return *out ? S_OK : E_OUTOFMEMORY;
}

}  // namespace dxca::dmusic::com
