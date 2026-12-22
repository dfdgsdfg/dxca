// SPDX-License-Identifier: LGPL-2.1-or-later
// Layer 1: DirectMusic Collection, DirectMusic8, Loader, and content factories.
#include "generated/peripheral_guards.generated.hpp"
#include "dmusic_content.hpp"

namespace dxca::dmusic::com {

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
  HRESULT STDMETHODCALLTYPE GetInstrument(DWORD, IUnknown** pp) override {
    if (pp) *pp = nullptr;
    return E_NOTIMPL;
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
  HRESULT STDMETHODCALLTYPE CreateMusicBuffer(void*, IUnknown** pp, IUnknown*) override {
    if (pp) *pp = nullptr;
    return E_NOTIMPL;
  }
  HRESULT STDMETHODCALLTYPE CreatePort(REFGUID, void*, IUnknown** pp, IUnknown*) override {
    if (pp) *pp = nullptr;
    return E_NOTIMPL;
  }
  HRESULT STDMETHODCALLTYPE EnumMasterClock(DWORD, void*) override { return S_FALSE; }
  HRESULT STDMETHODCALLTYPE GetMasterClock(GUID* g, IUnknown** pp) override {
    if (g) *g = GUID{};
    if (pp) {
      *pp = nullptr;
      return E_NOTIMPL;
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
