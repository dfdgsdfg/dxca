// SPDX-License-Identifier: LGPL-2.1-or-later
// Layer 1: SAPI EnumSpObjectTokens, SpObjectTokenCategory, and token factories.
#include "sapi_tokens.hpp"

namespace dxca::sapi::com {

// ============================================================================
// EnumSpObjectTokens
// ============================================================================

class EnumSpObjectTokens final : public IEnumSpObjectTokensCom {
public:
  explicit EnumSpObjectTokens(std::vector<SpObjectToken*> items) : items_(std::move(items)) {
    gActiveObjects.fetch_add(1, std::memory_order_relaxed);
    for (auto* t : items_) {
      if (t) t->AddRef();
    }
  }
  ~EnumSpObjectTokens() {
    for (auto* t : items_) {
      if (t) t->Release();
    }
    gActiveObjects.fetch_sub(1, std::memory_order_relaxed);
  }

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    *ppv = nullptr;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, kIidIEnumSpObjectTokens)) {
      *ppv = static_cast<IEnumSpObjectTokensCom*>(this);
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

  HRESULT STDMETHODCALLTYPE Next(ULONG celt, void** pelt, ULONG* pceltFetched) override {
    if (!pelt) return E_POINTER;
    if (celt != 1u && !pceltFetched) return E_INVALIDARG;
    ULONG fetched = 0u;
    while (fetched < celt && cursor_ < items_.size()) {
      SpObjectToken* tok = items_[cursor_++];
      tok->AddRef();
      pelt[fetched++] = static_cast<ISpObjectTokenCom*>(tok);
    }
    if (pceltFetched) *pceltFetched = fetched;
    return (fetched == celt) ? S_OK : S_FALSE;
  }
  HRESULT STDMETHODCALLTYPE Skip(ULONG celt) override {
    const size_t avail = (cursor_ < items_.size()) ? (items_.size() - cursor_) : 0u;
    const size_t step = std::min<size_t>(celt, avail);
    cursor_ += step;
    return (step == celt) ? S_OK : S_FALSE;
  }
  HRESULT STDMETHODCALLTYPE Reset() override {
    cursor_ = 0u;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE Clone(void** ppEnum) override {
    if (!ppEnum) return E_POINTER;
    auto* c = new (std::nothrow) EnumSpObjectTokens(items_);
    if (!c) return E_OUTOFMEMORY;
    c->cursor_ = cursor_;
    *ppEnum = static_cast<IEnumSpObjectTokensCom*>(c);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE Item(ULONG Index, void** ppToken) override {
    if (!ppToken) return E_POINTER;
    *ppToken = nullptr;
    if (Index >= items_.size()) return E_INVALIDARG;
    items_[Index]->AddRef();
    *ppToken = static_cast<ISpObjectTokenCom*>(items_[Index]);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetCount(ULONG* pCount) override {
    if (!pCount) return E_POINTER;
    *pCount = static_cast<ULONG>(items_.size());
    return S_OK;
  }

private:
  std::atomic<LONG> ref_{1};
  std::vector<SpObjectToken*> items_;
  size_t cursor_ = 0u;
};

// ============================================================================
// SpObjectTokenCategory
// ============================================================================

class SpObjectTokenCategory final : public ISpObjectTokenCategoryCom {
public:
  SpObjectTokenCategory()
      : categoryId_(L"HKEY_LOCAL_MACHINE\\SOFTWARE\\Microsoft\\Speech\\Voices"),
        dataKey_(std::make_shared<DataKeyNode>()) {
    InitializeCriticalSection(&cs_);
    gActiveObjects.fetch_add(1, std::memory_order_relaxed);
  }
  ~SpObjectTokenCategory() {
    DeleteCriticalSection(&cs_);
    gActiveObjects.fetch_sub(1, std::memory_order_relaxed);
  }

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    *ppv = nullptr;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, kIidISpObjectTokenCategory)) {
      *ppv = static_cast<ISpObjectTokenCategoryCom*>(this);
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

  static constexpr HRESULT kNotFoundHr = static_cast<HRESULT>(0x8004503Au);
  static constexpr HRESULT kNoMoreItemsHr = static_cast<HRESULT>(0x80045039u);

  // ISpDataKey methods delegate to backing DataKeyNode under dataKey_->cs so child SpDataKey
  // handles opened via OpenKey/CreateKey share the exact same critical section.
  HRESULT STDMETHODCALLTYPE SetData(const wchar_t* pszValueName, ULONG cbData,
                                    const BYTE* pData) override {
    if (cbData > 0u && !pData) return E_INVALIDARG;
    EnterCriticalSection(&dataKey_->cs);
    const std::wstring key = pszValueName ? toLowerW(pszValueName) : std::wstring{};
    dataKey_->blobs[key] =
        (cbData > 0u) ? std::vector<BYTE>(pData, pData + cbData) : std::vector<BYTE>{};
    LeaveCriticalSection(&dataKey_->cs);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetData(const wchar_t* pszValueName, ULONG* pcbData,
                                    BYTE* pData) override {
    if (!pcbData) return E_POINTER;
    EnterCriticalSection(&dataKey_->cs);
    const std::wstring key = pszValueName ? toLowerW(pszValueName) : std::wstring{};
    auto it = dataKey_->blobs.find(key);
    if (it == dataKey_->blobs.end()) {
      LeaveCriticalSection(&dataKey_->cs);
      return kNotFoundHr;
    }
    const ULONG need = static_cast<ULONG>(it->second.size());
    if (!pData) {
      *pcbData = need;
      LeaveCriticalSection(&dataKey_->cs);
      return S_OK;
    }
    const ULONG n = std::min(*pcbData, need);
    if (n > 0u) std::memcpy(pData, it->second.data(), n);
    *pcbData = need;
    LeaveCriticalSection(&dataKey_->cs);
    return (n < need) ? HRESULT_FROM_WIN32(ERROR_MORE_DATA) : S_OK;
  }
  HRESULT STDMETHODCALLTYPE SetStringValue(const wchar_t* pszValueName,
                                           const wchar_t* pszValue) override {
    if (!pszValue) return E_INVALIDARG;
    EnterCriticalSection(&dataKey_->cs);
    dataKey_->strings[pszValueName ? toLowerW(pszValueName) : std::wstring{}] = pszValue;
    LeaveCriticalSection(&dataKey_->cs);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetStringValue(const wchar_t* pszValueName,
                                           wchar_t** ppszValue) override {
    if (!ppszValue) return E_POINTER;
    *ppszValue = nullptr;
    EnterCriticalSection(&dataKey_->cs);
    auto it = dataKey_->strings.find(pszValueName ? toLowerW(pszValueName) : std::wstring{});
    if (it == dataKey_->strings.end()) {
      LeaveCriticalSection(&dataKey_->cs);
      return kNotFoundHr;
    }
    *ppszValue = dupCoTaskW(it->second);
    LeaveCriticalSection(&dataKey_->cs);
    return (*ppszValue) ? S_OK : E_OUTOFMEMORY;
  }
  HRESULT STDMETHODCALLTYPE SetDWORD(const wchar_t* pszValueName, DWORD dwValue) override {
    EnterCriticalSection(&dataKey_->cs);
    dataKey_->dwords[pszValueName ? toLowerW(pszValueName) : std::wstring{}] = dwValue;
    LeaveCriticalSection(&dataKey_->cs);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetDWORD(const wchar_t* pszValueName, DWORD* pdwValue) override {
    if (!pdwValue) return E_POINTER;
    EnterCriticalSection(&dataKey_->cs);
    auto it = dataKey_->dwords.find(pszValueName ? toLowerW(pszValueName) : std::wstring{});
    if (it == dataKey_->dwords.end()) {
      LeaveCriticalSection(&dataKey_->cs);
      return kNotFoundHr;
    }
    *pdwValue = it->second;
    LeaveCriticalSection(&dataKey_->cs);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE OpenKey(const wchar_t* pszSubKeyName, void** ppSubKey) override {
    if (!pszSubKeyName || !ppSubKey) return E_POINTER;
    *ppSubKey = nullptr;
    EnterCriticalSection(&dataKey_->cs);
    auto sub = (pszSubKeyName[0] == L'\0') ? dataKey_ : dataKey_->findSubkey(pszSubKeyName, false);
    if (!sub) {
      LeaveCriticalSection(&dataKey_->cs);
      return kNotFoundHr;
    }
    auto* child = new (std::nothrow) SpDataKey(std::move(sub));
    LeaveCriticalSection(&dataKey_->cs);
    if (!child) return E_OUTOFMEMORY;
    *ppSubKey = static_cast<ISpDataKeyCom*>(child);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE CreateKey(const wchar_t* pszSubKey, void** ppSubKey) override {
    if (!pszSubKey || !ppSubKey) return E_POINTER;
    *ppSubKey = nullptr;
    EnterCriticalSection(&dataKey_->cs);
    auto sub = (pszSubKey[0] == L'\0') ? dataKey_ : dataKey_->findSubkey(pszSubKey, true);
    auto* child = sub ? new (std::nothrow) SpDataKey(std::move(sub)) : nullptr;
    LeaveCriticalSection(&dataKey_->cs);
    if (!child) return E_OUTOFMEMORY;
    *ppSubKey = static_cast<ISpDataKeyCom*>(child);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE DeleteKey(const wchar_t* pszSubKey) override {
    if (!pszSubKey) return E_INVALIDARG;
    EnterCriticalSection(&dataKey_->cs);
    const std::wstring norm = toLowerW(pszSubKey);
    bool erased = false;
    for (auto it = dataKey_->subkeys.begin(); it != dataKey_->subkeys.end(); ++it) {
      if (toLowerW(it->first) == norm) {
        dataKey_->subkeys.erase(it);
        erased = true;
        break;
      }
    }
    LeaveCriticalSection(&dataKey_->cs);
    return erased ? S_OK : kNotFoundHr;
  }
  HRESULT STDMETHODCALLTYPE DeleteValue(const wchar_t* pszValueName) override {
    EnterCriticalSection(&dataKey_->cs);
    const std::wstring key = pszValueName ? toLowerW(pszValueName) : std::wstring{};
    const size_t n =
        dataKey_->strings.erase(key) + dataKey_->dwords.erase(key) + dataKey_->blobs.erase(key);
    LeaveCriticalSection(&dataKey_->cs);
    return (n > 0u) ? S_OK : kNotFoundHr;
  }
  HRESULT STDMETHODCALLTYPE EnumKeys(ULONG Index, wchar_t** p) override {
    if (!p) return E_POINTER;
    *p = nullptr;
    EnterCriticalSection(&dataKey_->cs);
    if (Index >= dataKey_->subkeys.size()) {
      LeaveCriticalSection(&dataKey_->cs);
      return kNoMoreItemsHr;
    }
    auto it = dataKey_->subkeys.begin();
    std::advance(it, Index);
    *p = dupCoTaskW(it->first);
    LeaveCriticalSection(&dataKey_->cs);
    return (*p) ? S_OK : E_OUTOFMEMORY;
  }
  HRESULT STDMETHODCALLTYPE EnumValues(ULONG Index, wchar_t** p) override {
    if (!p) return E_POINTER;
    *p = nullptr;
    EnterCriticalSection(&dataKey_->cs);
    ULONG cur = 0u;
    for (const auto& kv : dataKey_->strings) {
      if (cur++ == Index) {
        *p = dupCoTaskW(kv.first);
        LeaveCriticalSection(&dataKey_->cs);
        return (*p) ? S_OK : E_OUTOFMEMORY;
      }
    }
    for (const auto& kv : dataKey_->dwords) {
      if (cur++ == Index) {
        *p = dupCoTaskW(kv.first);
        LeaveCriticalSection(&dataKey_->cs);
        return (*p) ? S_OK : E_OUTOFMEMORY;
      }
    }
    for (const auto& kv : dataKey_->blobs) {
      if (cur++ == Index) {
        *p = dupCoTaskW(kv.first);
        LeaveCriticalSection(&dataKey_->cs);
        return (*p) ? S_OK : E_OUTOFMEMORY;
      }
    }
    LeaveCriticalSection(&dataKey_->cs);
    return kNoMoreItemsHr;
  }

  HRESULT STDMETHODCALLTYPE SetId(const wchar_t* pszCategoryId, BOOL) override {
    if (!pszCategoryId) return E_INVALIDARG;
    EnterCriticalSection(&cs_);
    categoryId_ = pszCategoryId;
    LeaveCriticalSection(&cs_);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetId(wchar_t** ppszCoMemCategoryId) override {
    if (!ppszCoMemCategoryId) return E_POINTER;
    EnterCriticalSection(&cs_);
    *ppszCoMemCategoryId = dupCoTaskW(categoryId_);
    LeaveCriticalSection(&cs_);
    return (*ppszCoMemCategoryId) ? S_OK : E_OUTOFMEMORY;
  }
  HRESULT STDMETHODCALLTYPE GetDataKey(int, void** ppDataKey) override {
    if (!ppDataKey) return E_POINTER;
    *ppDataKey = static_cast<ISpDataKeyCom*>(this);
    AddRef();
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE EnumTokens(const wchar_t* pszReqAttribs, const wchar_t* pszOptAttribs,
                                       void** ppEnum) override {
    if (!ppEnum) return E_POINTER;
    *ppEnum = nullptr;

    DxcaTtsCommandDesc enumCmd{};
    enumCmd.action = DXCA_TTS_ACT_ENUM_VOICES;
    enumCmd.flags = 0x4u;  // Use configured ttsBackend.
    uint32_t count = 0u;
    if (winedxca_tts_command(&enumCmd)) {
      count = enumCmd.outValue;
    }

    EnterCriticalSection(&cs_);
    const std::wstring catId = categoryId_;
    LeaveCriticalSection(&cs_);

    std::vector<SpObjectToken*> matching;
    const uint32_t cap = std::min<uint32_t>(count, 256u);
    for (uint32_t i = 0u; i < cap; ++i) {
      DxcaTtsVoiceInfo info{};
      DxcaTtsCommandDesc getCmd{};
      getCmd.action = DXCA_TTS_ACT_GET_VOICE_INFO;
      getCmd.index = i;
      getCmd.flags = 0x4u;
      getCmd.peOutAddr = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(&info));
      getCmd.outCapacityBytes = sizeof(info);
      if (!winedxca_tts_command(&getCmd)) {
        continue;
      }
      const std::wstring tokId =
          catId + L"\\Tokens\\DXCA_" + std::to_wstring(i) + L"_" + utf8ToWide(info.nameUtf8);
      auto* tok = new (std::nothrow) SpObjectToken(catId, tokId, info);
      if (!tok) continue;
      BOOL reqOk = TRUE;
      if (pszReqAttribs && *pszReqAttribs) {
        tok->MatchesAttributes(pszReqAttribs, &reqOk);
      }
      if (reqOk) {
        matching.push_back(tok);
      } else {
        tok->Release();
      }
    }

    if (matching.empty() && (!pszReqAttribs || !*pszReqAttribs)) {
      DxcaTtsVoiceInfo defInfo{};
      std::snprintf(defInfo.idUtf8, sizeof(defInfo.idUtf8), "com.dxca.tts.default");
      std::snprintf(defInfo.nameUtf8, sizeof(defInfo.nameUtf8), "DXCA Default Voice");
      std::snprintf(defInfo.langUtf8, sizeof(defInfo.langUtf8), "en-US");
      const std::wstring tokId = catId + L"\\Tokens\\DXCA_Default";
      if (auto* tok = new (std::nothrow) SpObjectToken(catId, tokId, defInfo)) {
        matching.push_back(tok);
      }
    }

    if (pszOptAttribs && *pszOptAttribs && matching.size() > 1u) {
      std::stable_partition(matching.begin(), matching.end(), [&](SpObjectToken* t) {
        BOOL optOk = FALSE;
        t->MatchesAttributes(pszOptAttribs, &optOk);
        return optOk == TRUE;
      });
    }

    auto* en = new (std::nothrow) EnumSpObjectTokens(matching);
    for (auto* t : matching) {
      t->Release();
    }
    if (!en) return E_OUTOFMEMORY;
    *ppEnum = static_cast<IEnumSpObjectTokensCom*>(en);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE SetDefaultTokenId(const wchar_t* pszTokenId) override {
    if (!pszTokenId) return E_INVALIDARG;
    EnterCriticalSection(&cs_);
    defaultTokenId_ = pszTokenId;
    LeaveCriticalSection(&cs_);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetDefaultTokenId(wchar_t** ppszTokenId) override {
    if (!ppszTokenId) return E_POINTER;
    *ppszTokenId = nullptr;
    EnterCriticalSection(&cs_);
    if (!defaultTokenId_.empty()) {
      *ppszTokenId = dupCoTaskW(defaultTokenId_);
      LeaveCriticalSection(&cs_);
      return (*ppszTokenId) ? S_OK : E_OUTOFMEMORY;
    }
    LeaveCriticalSection(&cs_);

    void* enumRaw = nullptr;
    if (SUCCEEDED(EnumTokens(nullptr, nullptr, &enumRaw)) && enumRaw) {
      auto* en = static_cast<IEnumSpObjectTokensCom*>(enumRaw);
      char cfgVoice[128] = {};
      const bool hasCfgVoice = (winedxca_get_tts_voice(cfgVoice, sizeof(cfgVoice)) != 0);
      ULONG cnt = 0u;
      (void)en->GetCount(&cnt);
      std::wstring chosen;
      for (ULONG i = 0u; i < cnt; ++i) {
        void* tokRaw = nullptr;
        if (SUCCEEDED(en->Item(i, &tokRaw)) && tokRaw) {
          auto* tok = static_cast<SpObjectToken*>(tokRaw);
          if (i == 0u) {
            chosen = tok->tokenId();
          }
          if (hasCfgVoice &&
              (detail::toLowerAscii(tok->voiceInfo().nameUtf8) == detail::toLowerAscii(cfgVoice) ||
               detail::toLowerAscii(tok->voiceInfo().idUtf8) == detail::toLowerAscii(cfgVoice))) {
            chosen = tok->tokenId();
            tok->Release();
            break;
          }
          tok->Release();
        }
      }
      en->Release();
      if (!chosen.empty()) {
        *ppszTokenId = dupCoTaskW(chosen);
        return (*ppszTokenId) ? S_OK : E_OUTOFMEMORY;
      }
    }
    return static_cast<HRESULT>(0x8004503Au);
  }

private:
  std::atomic<LONG> ref_{1};
  CRITICAL_SECTION cs_;
  std::wstring categoryId_;
  std::wstring defaultTokenId_;
  std::shared_ptr<DataKeyNode> dataKey_;
};

HRESULT STDMETHODCALLTYPE SpObjectToken::GetCategory(void** ppTokenCategory) {
  if (!ppTokenCategory) return E_POINTER;
  *ppTokenCategory = nullptr;
  auto* cat = new (std::nothrow) SpObjectTokenCategory();
  if (!cat) return E_OUTOFMEMORY;
  EnterCriticalSection(&cs_);
  const std::wstring cid = categoryId_;
  LeaveCriticalSection(&cs_);
  if (!cid.empty()) {
    (void)cat->SetId(cid.c_str(), FALSE);
  }
  *ppTokenCategory = static_cast<ISpObjectTokenCategoryCom*>(cat);
  return S_OK;
}

HRESULT createSpDataKeyInstance(REFIID riid, void** ppv) {
  auto* obj = new (std::nothrow) SpDataKey();
  if (!obj) return E_OUTOFMEMORY;
  const HRESULT hr = obj->QueryInterface(riid, ppv);
  obj->Release();
  return hr;
}

HRESULT createSpObjectTokenInstance(REFIID riid, void** ppv) {
  auto* obj = new (std::nothrow) SpObjectToken();
  if (!obj) return E_OUTOFMEMORY;
  const HRESULT hr = obj->QueryInterface(riid, ppv);
  obj->Release();
  return hr;
}

HRESULT createEnumSpObjectTokensInstance(REFIID riid, void** ppv) {
  auto* obj = new (std::nothrow) EnumSpObjectTokens({});
  if (!obj) return E_OUTOFMEMORY;
  const HRESULT hr = obj->QueryInterface(riid, ppv);
  obj->Release();
  return hr;
}

HRESULT createSpObjectTokenCategoryInstance(REFIID riid, void** ppv) {
  auto* obj = new (std::nothrow) SpObjectTokenCategory();
  if (!obj) return E_OUTOFMEMORY;
  const HRESULT hr = obj->QueryInterface(riid, ppv);
  obj->Release();
  return hr;
}

ISpObjectTokenCategoryCom* newSpObjectTokenCategory() {
  return new (std::nothrow) SpObjectTokenCategory();
}

}  // namespace dxca::sapi::com
