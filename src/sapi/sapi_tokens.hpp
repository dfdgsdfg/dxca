// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once

#include "protocol/com_lifecycle.hpp"
#include "sapi_state.hpp"

namespace dxca::sapi::com {

// ============================================================================
// In-memory ISpDataKey store
// ============================================================================

struct DataKeyNode {
  dxca::protocol::CriticalSection cs{};
  std::map<std::wstring, std::wstring> strings DXCA_GUARDED_BY(cs);
  std::map<std::wstring, DWORD> dwords DXCA_GUARDED_BY(cs);
  std::map<std::wstring, std::vector<BYTE>> blobs DXCA_GUARDED_BY(cs);
  std::map<std::wstring, std::shared_ptr<DataKeyNode>> subkeys DXCA_GUARDED_BY(cs);

  DataKeyNode() = default;
  ~DataKeyNode() = default;
  DataKeyNode(const DataKeyNode&) = delete;
  DataKeyNode& operator=(const DataKeyNode&) = delete;

  std::shared_ptr<DataKeyNode> findSubkey(const wchar_t* name, bool create) DXCA_REQUIRES(cs) {
    if (!name || !*name) {
      return {};
    }
    const std::wstring norm = toLowerW(name);
    for (auto& [k, v] : subkeys) {
      if (toLowerW(k) == norm) {
        return v;
      }
    }
    if (!create) {
      return {};
    }
    auto child = std::make_shared<DataKeyNode>();
    subkeys[std::wstring(name)] = child;
    return child;
  }
};

class SpDataKey final : public ISpDataKeyCom {
public:
  SpDataKey() : node_(std::make_shared<DataKeyNode>()) {
    InitializeCriticalSection(&cs_);
    gActiveObjects.fetch_add(1, std::memory_order_relaxed);
  }
  explicit SpDataKey(std::shared_ptr<DataKeyNode> sharedNode)
      : node_(sharedNode ? std::move(sharedNode) : std::make_shared<DataKeyNode>()) {
    InitializeCriticalSection(&cs_);
    gActiveObjects.fetch_add(1, std::memory_order_relaxed);
  }
  ~SpDataKey() {
    DeleteCriticalSection(&cs_);
    gActiveObjects.fetch_sub(1, std::memory_order_relaxed);
  }

  DataKeyNode& node() { return *node_; }

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    *ppv = nullptr;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, kIidISpDataKey)) {
      *ppv = static_cast<ISpDataKeyCom*>(this);
      AddRef();
      return S_OK;
    }
    return E_NOINTERFACE;
  }
  ULONG STDMETHODCALLTYPE AddRef() override {
    return static_cast<ULONG>(ref_.fetch_add(1, std::memory_order_relaxed) + 1);
  }
  ULONG STDMETHODCALLTYPE Release() override {
    const LONG next = ref_.fetch_sub(1, std::memory_order_acq_rel) - 1;
    if (next == 0) {
      delete this;
    }
    return static_cast<ULONG>(next);
  }

  HRESULT STDMETHODCALLTYPE SetData(const wchar_t* pszValueName, ULONG cbData,
                                    const BYTE* pData) override {
    if (cbData > 0u && !pData) return E_INVALIDARG;
    node_->cs.enter();
    const std::wstring key = pszValueName ? toLowerW(pszValueName) : std::wstring{};
    node_->blobs[key] =
        (cbData > 0u) ? std::vector<BYTE>(pData, pData + cbData) : std::vector<BYTE>{};
    node_->cs.leave();
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetData(const wchar_t* pszValueName, ULONG* pcbData,
                                    BYTE* pData) override {
    if (!pcbData) return E_POINTER;
    node_->cs.enter();
    const std::wstring key = pszValueName ? toLowerW(pszValueName) : std::wstring{};
    auto it = node_->blobs.find(key);
    if (it == node_->blobs.end()) {
      node_->cs.leave();
      return SPERR_NOT_FOUND_FALLBACK;
    }
    const ULONG need = static_cast<ULONG>(it->second.size());
    if (!pData) {
      *pcbData = need;
      node_->cs.leave();
      return S_OK;
    }
    const ULONG n = std::min(*pcbData, need);
    if (n > 0u) {
      std::memcpy(pData, it->second.data(), n);
    }
    *pcbData = need;
    node_->cs.leave();
    return (n < need) ? HRESULT_FROM_WIN32(ERROR_MORE_DATA) : S_OK;
  }
  HRESULT STDMETHODCALLTYPE SetStringValue(const wchar_t* pszValueName,
                                           const wchar_t* pszValue) override {
    if (!pszValue) return E_INVALIDARG;
    node_->cs.enter();
    const std::wstring key = pszValueName ? toLowerW(pszValueName) : std::wstring{};
    node_->strings[key] = pszValue;
    node_->cs.leave();
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetStringValue(const wchar_t* pszValueName,
                                           wchar_t** ppszValue) override {
    if (!ppszValue) return E_POINTER;
    *ppszValue = nullptr;
    node_->cs.enter();
    const std::wstring key = pszValueName ? toLowerW(pszValueName) : std::wstring{};
    auto it = node_->strings.find(key);
    if (it == node_->strings.end()) {
      node_->cs.leave();
      return SPERR_NOT_FOUND_FALLBACK;
    }
    *ppszValue = dupCoTaskW(it->second);
    node_->cs.leave();
    return (*ppszValue) ? S_OK : E_OUTOFMEMORY;
  }
  HRESULT STDMETHODCALLTYPE SetDWORD(const wchar_t* pszValueName, DWORD dwValue) override {
    node_->cs.enter();
    const std::wstring key = pszValueName ? toLowerW(pszValueName) : std::wstring{};
    node_->dwords[key] = dwValue;
    node_->cs.leave();
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetDWORD(const wchar_t* pszValueName, DWORD* pdwValue) override {
    if (!pdwValue) return E_POINTER;
    node_->cs.enter();
    const std::wstring key = pszValueName ? toLowerW(pszValueName) : std::wstring{};
    auto it = node_->dwords.find(key);
    if (it == node_->dwords.end()) {
      node_->cs.leave();
      return SPERR_NOT_FOUND_FALLBACK;
    }
    *pdwValue = it->second;
    node_->cs.leave();
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE OpenKey(const wchar_t* pszSubKeyName, void** ppSubKey) override {
    if (!pszSubKeyName || !ppSubKey) return E_POINTER;
    *ppSubKey = nullptr;
    node_->cs.enter();
    auto sub = (pszSubKeyName[0] == L'\0') ? node_ : node_->findSubkey(pszSubKeyName, false);
    if (!sub) {
      node_->cs.leave();
      return SPERR_NOT_FOUND_FALLBACK;
    }
    auto* child = new (std::nothrow) SpDataKey(std::move(sub));
    node_->cs.leave();
    if (!child) return E_OUTOFMEMORY;
    *ppSubKey = static_cast<ISpDataKeyCom*>(child);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE CreateKey(const wchar_t* pszSubKey, void** ppSubKey) override {
    if (!pszSubKey || !ppSubKey) return E_POINTER;
    *ppSubKey = nullptr;
    node_->cs.enter();
    auto sub = (pszSubKey[0] == L'\0') ? node_ : node_->findSubkey(pszSubKey, true);
    auto* child = sub ? new (std::nothrow) SpDataKey(std::move(sub)) : nullptr;
    node_->cs.leave();
    if (!child) return E_OUTOFMEMORY;
    *ppSubKey = static_cast<ISpDataKeyCom*>(child);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE DeleteKey(const wchar_t* pszSubKey) override {
    if (!pszSubKey) return E_INVALIDARG;
    node_->cs.enter();
    const std::wstring norm = toLowerW(pszSubKey);
    bool erased = false;
    for (auto it = node_->subkeys.begin(); it != node_->subkeys.end(); ++it) {
      if (toLowerW(it->first) == norm) {
        node_->subkeys.erase(it);
        erased = true;
        break;
      }
    }
    node_->cs.leave();
    return erased ? S_OK : SPERR_NOT_FOUND_FALLBACK;
  }
  HRESULT STDMETHODCALLTYPE DeleteValue(const wchar_t* pszValueName) override {
    node_->cs.enter();
    const std::wstring key = pszValueName ? toLowerW(pszValueName) : std::wstring{};
    const size_t n = node_->strings.erase(key) + node_->dwords.erase(key) + node_->blobs.erase(key);
    node_->cs.leave();
    return (n > 0u) ? S_OK : SPERR_NOT_FOUND_FALLBACK;
  }
  HRESULT STDMETHODCALLTYPE EnumKeys(ULONG Index, wchar_t** ppszSubKeyName) override {
    if (!ppszSubKeyName) return E_POINTER;
    *ppszSubKeyName = nullptr;
    node_->cs.enter();
    if (Index >= node_->subkeys.size()) {
      node_->cs.leave();
      return SPERR_NO_MORE_ITEMS_FALLBACK;
    }
    auto it = node_->subkeys.begin();
    std::advance(it, Index);
    *ppszSubKeyName = dupCoTaskW(it->first);
    node_->cs.leave();
    return (*ppszSubKeyName) ? S_OK : E_OUTOFMEMORY;
  }
  HRESULT STDMETHODCALLTYPE EnumValues(ULONG Index, wchar_t** ppszValueName) override {
    if (!ppszValueName) return E_POINTER;
    *ppszValueName = nullptr;
    node_->cs.enter();
    const size_t nStr = node_->strings.size();
    const size_t nDw = node_->dwords.size();
    const size_t nBlob = node_->blobs.size();
    if (Index < nStr) {
      auto it = node_->strings.begin();
      std::advance(it, Index);
      *ppszValueName = dupCoTaskW(it->first);
    } else if (Index < nStr + nDw) {
      auto it = node_->dwords.begin();
      std::advance(it, Index - nStr);
      *ppszValueName = dupCoTaskW(it->first);
    } else if (Index < nStr + nDw + nBlob) {
      auto it = node_->blobs.begin();
      std::advance(it, Index - nStr - nDw);
      *ppszValueName = dupCoTaskW(it->first);
    } else {
      node_->cs.leave();
      return SPERR_NO_MORE_ITEMS_FALLBACK;
    }
    node_->cs.leave();
    return (*ppszValueName) ? S_OK : E_OUTOFMEMORY;
  }

private:
  static constexpr HRESULT SPERR_NOT_FOUND_FALLBACK = static_cast<HRESULT>(0x8004503Au);
  static constexpr HRESULT SPERR_NO_MORE_ITEMS_FALLBACK = static_cast<HRESULT>(0x80045039u);

  std::atomic<LONG> ref_{1};
  CRITICAL_SECTION cs_;
  std::shared_ptr<DataKeyNode> node_;
};

// ============================================================================
// SpObjectToken
// ============================================================================

class SpObjectToken final : public ISpObjectTokenCom {
public:
  SpObjectToken() { gActiveObjects.fetch_add(1, std::memory_order_relaxed); }
  SpObjectToken(std::wstring categoryId, std::wstring tokenId, const DxcaTtsVoiceInfo& voice)
      : categoryId_(std::move(categoryId)), tokenId_(std::move(tokenId)), voice_(voice) {
    gActiveObjects.fetch_add(1, std::memory_order_relaxed);
    const std::wstring wName = utf8ToWide(voice_.nameUtf8);
    const std::wstring wId = utf8ToWide(voice_.idUtf8);
    const std::wstring wLangHex = languageHexFromBcp47(voice_.langUtf8);
    const std::wstring wLangCode = utf8ToWide(voice_.langUtf8);
    const wchar_t* wGender =
        (voice_.gender == 1u) ? L"Male" : ((voice_.gender == 2u) ? L"Female" : L"Neutral");

    std::shared_ptr<DataKeyNode> attrs;
    {
      dxca::protocol::ScopedHierarchicalLock dkLock(dataKey_.cs, dxca::protocol::LockLevel::Voice);
      dataKey_.strings[L""] = wName;
      dataKey_.strings[L"name"] = wName;
      dataKey_.strings[L"id"] = wId;
      dataKey_.strings[L"clsid"] = L"{96749377-3391-11D2-9EE3-00C04F797396}";
      attrs = dataKey_.findSubkey(L"Attributes", true);
    }
    if (attrs) {
      dxca::protocol::ScopedHierarchicalLock attrLock(attrs->cs, dxca::protocol::LockLevel::Xapo);
      attrs->strings[L"name"] = wName;
      attrs->strings[L"language"] = wLangHex;
      attrs->strings[L"languagecode"] = wLangCode;
      attrs->strings[L"gender"] = wGender;
      attrs->strings[L"vendor"] = L"DXCA";
    }
  }
  ~SpObjectToken() { gActiveObjects.fetch_sub(1, std::memory_order_relaxed); }

  const DxcaTtsVoiceInfo& voiceInfo() const noexcept { return voice_; }
  std::wstring tokenId() const {
    dxca::protocol::ScopedHierarchicalLock lock(cs_, dxca::protocol::LockLevel::Voice);
    return tokenId_;
  }

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    *ppv = nullptr;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, kIidISpObjectToken)) {
      *ppv = static_cast<ISpObjectTokenCom*>(this);
      AddRef();
      return S_OK;
    }
    if (IsEqualGUID(riid, kIidISpDataKey)) {
      *ppv = static_cast<ISpDataKeyCom*>(this);
      AddRef();
      return S_OK;
    }
    return E_NOINTERFACE;
  }
  ULONG STDMETHODCALLTYPE AddRef() override {
    return static_cast<ULONG>(ref_.fetch_add(1, std::memory_order_relaxed) + 1);
  }
  ULONG STDMETHODCALLTYPE Release() override {
    const LONG next = ref_.fetch_sub(1, std::memory_order_acq_rel) - 1;
    if (next == 0) {
      delete this;
    }
    return static_cast<ULONG>(next);
  }

  HRESULT STDMETHODCALLTYPE SetData(const wchar_t* pszValueName, ULONG cbData,
                                    const BYTE* pData) override {
    if (cbData > 0u && !pData) return E_INVALIDARG;
    dxca::protocol::ScopedHierarchicalLock dkLock(dataKey_.cs, dxca::protocol::LockLevel::Voice);
    const std::wstring key = pszValueName ? toLowerW(pszValueName) : std::wstring{};
    dataKey_.blobs[key] =
        (cbData > 0u) ? std::vector<BYTE>(pData, pData + cbData) : std::vector<BYTE>{};
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetData(const wchar_t* pszValueName, ULONG* pcbData,
                                    BYTE* pData) override {
    if (!pcbData) return E_POINTER;
    dxca::protocol::ScopedHierarchicalLock dkLock(dataKey_.cs, dxca::protocol::LockLevel::Voice);
    const std::wstring key = pszValueName ? toLowerW(pszValueName) : std::wstring{};
    auto it = dataKey_.blobs.find(key);
    if (it == dataKey_.blobs.end()) {
      return static_cast<HRESULT>(0x8004503Au);
    }
    const ULONG need = static_cast<ULONG>(it->second.size());
    if (!pData) {
      *pcbData = need;
      return S_OK;
    }
    if (*pcbData < need) {
      const ULONG n = *pcbData;
      if (n > 0u) std::memcpy(pData, it->second.data(), n);
      *pcbData = need;
      return HRESULT_FROM_WIN32(ERROR_MORE_DATA);
    }
    if (need > 0u) std::memcpy(pData, it->second.data(), need);
    *pcbData = need;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE SetStringValue(const wchar_t* pszValueName,
                                           const wchar_t* pszValue) override {
    if (!pszValue) return E_INVALIDARG;
    dxca::protocol::ScopedHierarchicalLock dkLock(dataKey_.cs, dxca::protocol::LockLevel::Voice);
    dataKey_.strings[pszValueName ? toLowerW(pszValueName) : std::wstring{}] = pszValue;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetStringValue(const wchar_t* pszValueName,
                                           wchar_t** ppszValue) override {
    if (!ppszValue) return E_POINTER;
    *ppszValue = nullptr;
    dxca::protocol::ScopedHierarchicalLock dkLock(dataKey_.cs, dxca::protocol::LockLevel::Voice);
    const std::wstring key = pszValueName ? toLowerW(pszValueName) : std::wstring{};
    auto it = dataKey_.strings.find(key);
    if (it == dataKey_.strings.end()) {
      return static_cast<HRESULT>(0x8004503Au);
    }
    *ppszValue = dupCoTaskW(it->second);
    return (*ppszValue) ? S_OK : E_OUTOFMEMORY;
  }
  HRESULT STDMETHODCALLTYPE SetDWORD(const wchar_t* pszValueName, DWORD dwValue) override {
    dxca::protocol::ScopedHierarchicalLock dkLock(dataKey_.cs, dxca::protocol::LockLevel::Voice);
    dataKey_.dwords[pszValueName ? toLowerW(pszValueName) : std::wstring{}] = dwValue;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetDWORD(const wchar_t* pszValueName, DWORD* pdwValue) override {
    if (!pdwValue) return E_POINTER;
    dxca::protocol::ScopedHierarchicalLock dkLock(dataKey_.cs, dxca::protocol::LockLevel::Voice);
    auto it = dataKey_.dwords.find(pszValueName ? toLowerW(pszValueName) : std::wstring{});
    if (it == dataKey_.dwords.end()) {
      return static_cast<HRESULT>(0x8004503Au);
    }
    *pdwValue = it->second;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE OpenKey(const wchar_t* pszSubKeyName, void** ppSubKey) override {
    if (!pszSubKeyName || !ppSubKey) return E_POINTER;
    *ppSubKey = nullptr;
    dxca::protocol::ScopedHierarchicalLock dkLock(dataKey_.cs, dxca::protocol::LockLevel::Voice);
    auto sub = dataKey_.findSubkey(pszSubKeyName, false);
    if (!sub) {
      return static_cast<HRESULT>(0x8004503Au);
    }
    auto* child = new (std::nothrow) SpDataKey(std::move(sub));
    if (!child) return E_OUTOFMEMORY;
    *ppSubKey = static_cast<ISpDataKeyCom*>(child);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE CreateKey(const wchar_t* pszSubKey, void** ppSubKey) override {
    if (!pszSubKey || !ppSubKey) return E_POINTER;
    *ppSubKey = nullptr;
    dxca::protocol::ScopedHierarchicalLock dkLock(dataKey_.cs, dxca::protocol::LockLevel::Voice);
    auto sub = dataKey_.findSubkey(pszSubKey, true);
    auto* child = sub ? new (std::nothrow) SpDataKey(std::move(sub)) : nullptr;
    if (!child) return E_OUTOFMEMORY;
    *ppSubKey = static_cast<ISpDataKeyCom*>(child);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE DeleteKey(const wchar_t* pszSubKey) override {
    if (!pszSubKey) return E_INVALIDARG;
    dxca::protocol::ScopedHierarchicalLock dkLock(dataKey_.cs, dxca::protocol::LockLevel::Voice);
    const std::wstring norm = toLowerW(pszSubKey);
    bool erased = false;
    for (auto it = dataKey_.subkeys.begin(); it != dataKey_.subkeys.end(); ++it) {
      if (toLowerW(it->first) == norm) {
        dataKey_.subkeys.erase(it);
        erased = true;
        break;
      }
    }
    return erased ? S_OK : static_cast<HRESULT>(0x8004503Au);
  }
  HRESULT STDMETHODCALLTYPE DeleteValue(const wchar_t* pszValueName) override {
    dxca::protocol::ScopedHierarchicalLock dkLock(dataKey_.cs, dxca::protocol::LockLevel::Voice);
    const std::wstring key = pszValueName ? toLowerW(pszValueName) : std::wstring{};
    const size_t n =
        dataKey_.strings.erase(key) + dataKey_.dwords.erase(key) + dataKey_.blobs.erase(key);
    return (n > 0u) ? S_OK : static_cast<HRESULT>(0x8004503Au);
  }
  HRESULT STDMETHODCALLTYPE EnumKeys(ULONG Index, wchar_t** ppszSubKeyName) override {
    if (!ppszSubKeyName) return E_POINTER;
    *ppszSubKeyName = nullptr;
    dxca::protocol::ScopedHierarchicalLock dkLock(dataKey_.cs, dxca::protocol::LockLevel::Voice);
    if (Index >= dataKey_.subkeys.size()) {
      return static_cast<HRESULT>(0x80045039u);
    }
    auto it = dataKey_.subkeys.begin();
    std::advance(it, Index);
    *ppszSubKeyName = dupCoTaskW(it->first);
    return (*ppszSubKeyName) ? S_OK : E_OUTOFMEMORY;
  }
  HRESULT STDMETHODCALLTYPE EnumValues(ULONG Index, wchar_t** ppszValueName) override {
    if (!ppszValueName) return E_POINTER;
    *ppszValueName = nullptr;
    dxca::protocol::ScopedHierarchicalLock dkLock(dataKey_.cs, dxca::protocol::LockLevel::Voice);
    const size_t nStr = dataKey_.strings.size();
    const size_t nDw = dataKey_.dwords.size();
    const size_t nBlob = dataKey_.blobs.size();
    if (Index < nStr) {
      auto it = dataKey_.strings.begin();
      std::advance(it, Index);
      *ppszValueName = dupCoTaskW(it->first);
    } else if (Index < nStr + nDw) {
      auto it = dataKey_.dwords.begin();
      std::advance(it, Index - nStr);
      *ppszValueName = dupCoTaskW(it->first);
    } else if (Index < nStr + nDw + nBlob) {
      auto it = dataKey_.blobs.begin();
      std::advance(it, Index - nStr - nDw);
      *ppszValueName = dupCoTaskW(it->first);
    } else {
      return static_cast<HRESULT>(0x80045039u);
    }
    return (*ppszValueName) ? S_OK : E_OUTOFMEMORY;
  }

  HRESULT STDMETHODCALLTYPE SetId(const wchar_t* pszCategoryId, const wchar_t* pszTokenId,
                                  BOOL) override {
    dxca::protocol::ScopedHierarchicalLock lock(cs_, dxca::protocol::LockLevel::Voice);
    if (pszCategoryId) categoryId_ = pszCategoryId;
    if (pszTokenId) tokenId_ = pszTokenId;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetId(wchar_t** ppszCoMemTokenId) override {
    if (!ppszCoMemTokenId) return E_POINTER;
    dxca::protocol::ScopedHierarchicalLock lock(cs_, dxca::protocol::LockLevel::Voice);
    *ppszCoMemTokenId = dupCoTaskW(tokenId_);
    return (*ppszCoMemTokenId) ? S_OK : E_OUTOFMEMORY;
  }
  HRESULT STDMETHODCALLTYPE GetCategory(void** ppTokenCategory) override;
  HRESULT STDMETHODCALLTYPE CreateInstance(IUnknown* pUnkOuter, DWORD, REFIID riid,
                                           void** ppvObject) override;
  static std::wstring sanitizeStorageLeaf(const std::wstring& raw, const wchar_t* fallback) {
    std::wstring out;
    out.reserve(raw.size());
    for (wchar_t ch : raw) {
      const bool ok = (ch >= L'a' && ch <= L'z') || (ch >= L'A' && ch <= L'Z') ||
                      (ch >= L'0' && ch <= L'9') || ch == L'_' || ch == L'-' || ch == L'.';
      out.push_back(ok ? ch : L'_');
    }
    // Strip any traversal patterns ("..") or empty names.
    while (out.find(L"..") != std::wstring::npos) {
      const size_t p = out.find(L"..");
      out.replace(p, 2u, L"_");
    }
    while (!out.empty() && out.front() == L'.') {
      out.erase(out.begin());
    }
    if (out.empty()) {
      return std::wstring(fallback);
    }
    // Guard reserved Win32 DOS device stems (CON, PRN, AUX, NUL, COM1..9, LPT1..9).
    const size_t dotPos = out.find(L'.');
    const std::wstring stem = toLowerW(dotPos == std::wstring::npos ? out : out.substr(0u, dotPos));
    const bool isReservedDevice =
        (stem == L"con" || stem == L"prn" || stem == L"aux" || stem == L"nul" ||
         (stem.size() == 4u && (stem.rfind(L"com", 0u) == 0u || stem.rfind(L"lpt", 0u) == 0u) &&
          stem[3] >= L'1' && stem[3] <= L'9'));
    if (isReservedDevice) {
      out = L"sapi_" + out;
    }
    return out;
  }

  static std::wstring sapiStorageDir() {
    wchar_t tempDir[MAX_PATH] = {};
    const DWORD n = GetTempPathW(MAX_PATH, tempDir);
    std::wstring dir((n > 0u && n < MAX_PATH) ? tempDir : L"C:\\");
    if (!dir.empty() && dir.back() != L'\\' && dir.back() != L'/') {
      dir.push_back(L'\\');
    }
    dir += L"dxca_sapi\\";
    CreateDirectoryW(dir.c_str(), nullptr);
    return dir;
  }

  HRESULT STDMETHODCALLTYPE GetStorageFileName(REFCLSID, const wchar_t* pszValueName,
                                               const wchar_t* pszFileNameSpecifier, ULONG,
                                               wchar_t** ppszFilePath) override {
    if (!ppszFilePath || !pszValueName) {
      if (ppszFilePath) *ppszFilePath = nullptr;
      return E_POINTER;
    }
    *ppszFilePath = nullptr;
    std::shared_ptr<DataKeyNode> filesKey;
    {
      dxca::protocol::ScopedHierarchicalLock dkLock(dataKey_.cs, dxca::protocol::LockLevel::Voice);
      filesKey = dataKey_.findSubkey(L"Files", true);
    }
    const std::wstring keyLow = toLowerW(pszValueName);
    const std::wstring baseDir = sapiStorageDir();
    std::wstring path;
    filesKey->cs.enter();
    auto it = filesKey->strings.find(keyLow);
    if (it != filesKey->strings.end() && it->second.rfind(baseDir, 0u) == 0u &&
        it->second.find(L"..") == std::wstring::npos) {
      path = it->second;
    } else {
      const std::wstring leaf =
          (pszFileNameSpecifier && *pszFileNameSpecifier)
              ? sanitizeStorageLeaf(pszFileNameSpecifier, L"storage.dat")
              : (L"dxca_sapi_" + sanitizeStorageLeaf(keyLow, L"item") + L".dat");
      path = baseDir + leaf;
      filesKey->strings[keyLow] = path;
    }
    filesKey->cs.leave();
    *ppszFilePath = dupCoTaskW(path);
    return (*ppszFilePath) ? S_OK : E_OUTOFMEMORY;
  }
  HRESULT STDMETHODCALLTYPE RemoveStorageFileName(REFCLSID, const wchar_t* pszKeyName,
                                                  BOOL fDeleteFile) override {
    if (!pszKeyName) return E_POINTER;
    std::wstring pathToDelete;
    std::shared_ptr<DataKeyNode> filesKey;
    {
      dxca::protocol::ScopedHierarchicalLock dkLock(dataKey_.cs, dxca::protocol::LockLevel::Voice);
      filesKey = dataKey_.findSubkey(L"Files", false);
    }
    if (filesKey) {
      filesKey->cs.enter();
      const std::wstring keyLow = toLowerW(pszKeyName);
      auto it = filesKey->strings.find(keyLow);
      if (it != filesKey->strings.end()) {
        pathToDelete = it->second;
        filesKey->strings.erase(it);
      }
      filesKey->cs.leave();
    }
    if (fDeleteFile && !pathToDelete.empty()) {
      const std::wstring baseDir = sapiStorageDir();
      if (pathToDelete.rfind(baseDir, 0u) == 0u && pathToDelete.find(L"..") == std::wstring::npos) {
        DeleteFileW(pathToDelete.c_str());
      }
    }
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE Remove(const CLSID*) override {
    dxca::protocol::ScopedHierarchicalLock dkLock(dataKey_.cs, dxca::protocol::LockLevel::Voice);
    dataKey_.strings.clear();
    dataKey_.dwords.clear();
    dataKey_.blobs.clear();
    dataKey_.subkeys.clear();
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE IsUISupported(const wchar_t*, void*, ULONG, IUnknown*,
                                          BOOL* pfSupported) override {
    if (!pfSupported) return E_POINTER;
    *pfSupported = FALSE;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE DisplayUI(HWND, const wchar_t*, const wchar_t* pszTypeOfUI, void*,
                                      ULONG, IUnknown*) override {
    if (!pszTypeOfUI) return E_POINTER;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE MatchesAttributes(const wchar_t* pszAttributes,
                                              BOOL* pfMatches) override {
    if (!pfMatches) return E_POINTER;
    if (!pszAttributes || !*pszAttributes) {
      *pfMatches = TRUE;
      return S_OK;
    }
    std::shared_ptr<DataKeyNode> attrs;
    {
      dxca::protocol::ScopedHierarchicalLock dkLock(dataKey_.cs, dxca::protocol::LockLevel::Voice);
      attrs = dataKey_.findSubkey(L"Attributes", false);
    }
    if (!attrs) {
      *pfMatches = FALSE;
      return S_OK;
    }
    attrs->cs.enter();
    bool allMatch = true;
    const std::wstring query(pszAttributes);
    size_t pos = 0u;
    while (pos < query.size() && allMatch) {
      size_t semi = query.find(L';', pos);
      if (semi == std::wstring::npos) semi = query.size();
      std::wstring item = query.substr(pos, semi - pos);
      pos = semi + 1u;
      const size_t eq = item.find(L'=');
      if (eq == std::wstring::npos) {
        const std::wstring keyLow = toLowerW(item);
        if (!keyLow.empty() && attrs->strings.find(keyLow) == attrs->strings.end()) {
          allMatch = false;
        }
        continue;
      }
      const std::wstring k = toLowerW(item.substr(0u, eq));
      const std::wstring v = toLowerW(item.substr(eq + 1u));
      auto it = attrs->strings.find(k);
      if (it == attrs->strings.end()) {
        allMatch = false;
      } else {
        // Match whole ';'-delimited attribute values so "Gender=Male" never matches "Female".
        const std::wstring valLow = toLowerW(it->second);
        bool tokenMatched = false;
        size_t vp = 0u;
        while (vp <= valLow.size()) {
          size_t vsemi = valLow.find(L';', vp);
          if (vsemi == std::wstring::npos) vsemi = valLow.size();
          if (valLow.substr(vp, vsemi - vp) == v) {
            tokenMatched = true;
            break;
          }
          if (vsemi == valLow.size()) break;
          vp = vsemi + 1u;
        }
        if (!tokenMatched) {
          allMatch = false;
        }
      }
    }
    attrs->cs.leave();
    *pfMatches = allMatch ? TRUE : FALSE;
    return S_OK;
  }

private:
  std::atomic<LONG> ref_{1};
  mutable dxca::protocol::CriticalSection cs_{};
  std::wstring categoryId_ DXCA_GUARDED_BY(cs_);
  std::wstring tokenId_ DXCA_GUARDED_BY(cs_);
  DxcaTtsVoiceInfo voice_{};
  DataKeyNode dataKey_{};
};

HRESULT createSpDataKeyInstance(REFIID riid, void** ppv);
HRESULT createSpObjectTokenInstance(REFIID riid, void** ppv);
HRESULT createEnumSpObjectTokensInstance(REFIID riid, void** ppv);
HRESULT createSpObjectTokenCategoryInstance(REFIID riid, void** ppv);
ISpObjectTokenCategoryCom* newSpObjectTokenCategory();

}  // namespace dxca::sapi::com
