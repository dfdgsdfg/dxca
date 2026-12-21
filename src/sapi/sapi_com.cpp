// SPDX-License-Identifier: LGPL-2.1-or-later
// @formal-binding: F-SAPI-1.1 | lean: DxcaCore.WireValidate, DxcaCore.UpperStateMachines, DxcaCore.IdSpace
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mmsystem.h>
#include <objbase.h>

#include "dxca/audio_c.h"
#include "dxca/generated/id_space.generated.hpp"
#include "dxca/id_space.h"
#include "dxca/protocol/wire_validate.hpp"
#include "dxca/shared_planes.h"
#include "pe_com_reg.hpp"
#include "sapi/sapi_core.hpp"
#include "winedxca_pe.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <array>
#include <cwchar>
#include <map>
#include <memory>
#include <mutex>
#include <new>
#include <string>
#include <utility>
#include <vector>

namespace {

using namespace dxca::sapi;

constexpr uint32_t kSapiVoiceBase = DXCA_SAPI_VOICE_BASE;
constexpr uint32_t kSapiVoiceCount = DXCA_SAPI_VOICE_COUNT;
constexpr uint32_t kSapiBufferBase = DXCA_SAPI_BUFFER_BASE;
constexpr uint32_t kSapiBuffersPerVoice = DXCA_SAPI_BUFFER_COUNT / DXCA_SAPI_VOICE_COUNT;
static_assert(kSapiBuffersPerVoice >= 1u &&
                  kSapiVoiceCount * kSapiBuffersPerVoice <= DXCA_SAPI_BUFFER_COUNT,
              "SAPI per-voice buffer slices must fit within DXCA_SAPI_BUFFER_COUNT");

struct SapiVoicePool {
  std::mutex mu;
  std::array<bool, kSapiVoiceCount> inUse{};
};

SapiVoicePool& globalSapiVoicePool() {
  static SapiVoicePool pool;
  return pool;
}

void releaseSapiVoiceSlot(uint32_t slotIdx, bool owned) noexcept {
  if (!owned || slotIdx >= kSapiVoiceCount) {
    return;
  }
  auto& pool = globalSapiVoicePool();
  std::lock_guard<std::mutex> lock(pool.mu);
  pool.inUse[slotIdx] = false;
}

// Exact CLSIDs from Windows / Wine SAPI 5.4 ABI.
constexpr GUID kClsidSpVoice = {
    0x96749377u, 0x3391u, 0x11d2u, {0x9eu, 0xe3u, 0x00u, 0xc0u, 0x4fu, 0x79u, 0x73u, 0x96u}};
constexpr GUID kClsidSpObjectTokenCategory = {
    0xa910187fu, 0x0c7au, 0x45acu, {0x92u, 0xccu, 0x59u, 0xedu, 0xafu, 0xb7u, 0x7bu, 0x53u}};
constexpr GUID kClsidSpObjectToken = {
    0xef411752u, 0x3736u, 0x4cb4u, {0x9cu, 0x8cu, 0x8eu, 0xf4u, 0xccu, 0xb5u, 0x8eu, 0xfeu}};
constexpr GUID kClsidSpObjectTokenEnum = {
    0x3918d75fu, 0x0acbu, 0x41f2u, {0xb7u, 0x33u, 0x92u, 0xaau, 0x15u, 0xbcu, 0xecu, 0xf6u}};
constexpr GUID kClsidSpDataKey = {
    0xd9f6ee60u, 0x58c9u, 0x458bu, {0x88u, 0xe1u, 0x2fu, 0x90u, 0x8fu, 0xd7u, 0xf8u, 0x7cu}};

// Exact IIDs from Windows / Wine SAPI 5.4 ABI.
constexpr GUID kIidISpNotifySource = {
    0x5eff4aefu, 0x8487u, 0x11d2u, {0x96u, 0x1cu, 0x00u, 0xc0u, 0x4fu, 0x8eu, 0xe6u, 0x28u}};
constexpr GUID kIidISpEventSource = {
    0xbe7a9cceu, 0x5f9eu, 0x11d2u, {0x96u, 0x0fu, 0x00u, 0xc0u, 0x4fu, 0x8eu, 0xe6u, 0x28u}};
constexpr GUID kIidISpVoice = {
    0x6c44df74u, 0x72b9u, 0x4992u, {0xa1u, 0xecu, 0xefu, 0x99u, 0x6eu, 0x04u, 0x22u, 0xd4u}};
constexpr GUID kIidISpDataKey = {
    0x14056581u, 0xe16cu, 0x11d2u, {0xbbu, 0x90u, 0x00u, 0xc0u, 0x4fu, 0x8eu, 0xe6u, 0xc0u}};
constexpr GUID kIidISpObjectTokenCategory = {
    0x2d3d3845u, 0x39afu, 0x4850u, {0xbbu, 0xf9u, 0x40u, 0xb4u, 0x97u, 0x80u, 0x01u, 0x1du}};
constexpr GUID kIidISpObjectToken = {
    0x14056589u, 0xe16cu, 0x11d2u, {0xbbu, 0x90u, 0x00u, 0xc0u, 0x4fu, 0x8eu, 0xe6u, 0xc0u}};
constexpr GUID kIidIEnumSpObjectTokens = {
    0x06b64f9eu, 0x7fdau, 0x11d2u, {0xb4u, 0xf2u, 0x00u, 0xc0u, 0x4fu, 0x79u, 0x73u, 0x96u}};
constexpr GUID kIidISpStreamFormat = {
    0xbed530beu, 0x2606u, 0x4f4du, {0xa1u, 0xc0u, 0x54u, 0xc5u, 0xcdu, 0xa5u, 0x56u, 0x6fu}};

HINSTANCE gModuleHandle = nullptr;
std::atomic<LONG> gActiveObjects{0};

std::string wideToUtf8(const wchar_t* ws) {
  if (!ws) {
    return {};
  }
  const size_t len = std::wcslen(ws);
  std::u16string u16(len, u'\0');
  for (size_t i = 0u; i < len; ++i) {
    u16[i] = static_cast<char16_t>(ws[i]);
  }
  return utf16ToUtf8(u16);
}

std::wstring utf8ToWide(std::string_view utf8) {
  const std::u16string u16 = utf8ToUtf16(utf8);
  std::wstring out(u16.size(), L'\0');
  for (size_t i = 0u; i < u16.size(); ++i) {
    out[i] = static_cast<wchar_t>(u16[i]);
  }
  return out;
}

wchar_t* dupCoTaskW(const std::wstring& s) {
  const size_t bytes = (s.size() + 1u) * sizeof(wchar_t);
  auto* mem = static_cast<wchar_t*>(CoTaskMemAlloc(bytes));
  if (mem) {
    std::memcpy(mem, s.c_str(), bytes);
  }
  return mem;
}

std::wstring toLowerW(std::wstring s) {
  for (wchar_t& c : s) {
    c = static_cast<wchar_t>(towlower(c));
  }
  return s;
}

std::wstring languageHexFromBcp47(std::string_view lang) {
  const std::string low = detail::toLowerAscii(lang);
  if (low.rfind("ko", 0u) == 0u) {
    return L"412";
  }
  if (low.rfind("ja", 0u) == 0u) {
    return L"411";
  }
  if (low.rfind("zh-cn", 0u) == 0u || low.rfind("zh_hans", 0u) == 0u) {
    return L"804";
  }
  if (low.rfind("zh", 0u) == 0u) {
    return L"404";
  }
  if (low.rfind("fr", 0u) == 0u) {
    return L"40C";
  }
  if (low.rfind("de", 0u) == 0u) {
    return L"407";
  }
  if (low.rfind("es", 0u) == 0u) {
    return L"40A";
  }
  return L"409";
}

// ============================================================================
// COM Interface declarations matching exact Windows / Wine SAPI 5 vtables
// ============================================================================

struct SpVoiceStatusWin32 {
  ULONG ulCurrentStream;
  ULONG ulLastStreamQueued;
  HRESULT hrLastResult;
  DWORD dwRunningState;
  ULONG ulInputWordPos;
  ULONG ulInputWordLen;
  ULONG ulInputSentPos;
  ULONG ulInputSentLen;
  LONG lBookmarkId;
  USHORT PhonemeId;
  ULONG VisemeId;
  DWORD dwReserved1;
  DWORD dwReserved2;
};
static_assert(sizeof(SpVoiceStatusWin32) == 52u);

struct SpEventSourceInfoWin32 {
  ULONGLONG ullEventInterest;
  ULONGLONG ullQueuedInterest;
  ULONG ulCount;
};
static_assert(sizeof(SpEventSourceInfoWin32) == 24u);

struct SpEventWin32 {
  WORD eEventId;
  WORD elParamType;
  ULONG ulStreamNum;
  ULONGLONG ullAudioStreamOffset;
  WPARAM wParam;
  LPARAM lParam;
};

struct ISpNotifySourceCom : public IUnknown {
  virtual HRESULT STDMETHODCALLTYPE SetNotifySink(void* pNotifySink) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetNotifyWindowMessage(
      HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetNotifyCallbackFunction(
      void* pfnCallback, WPARAM wParam, LPARAM lParam) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetNotifyCallbackInterface(
      void* pSpCallback, WPARAM wParam, LPARAM lParam) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetNotifyWin32Event() = 0;
  virtual HRESULT STDMETHODCALLTYPE WaitForNotifyEvent(DWORD dwMilliseconds) = 0;
  virtual HANDLE STDMETHODCALLTYPE GetNotifyEventHandle() = 0;
};

struct ISpEventSourceCom : public ISpNotifySourceCom {
  virtual HRESULT STDMETHODCALLTYPE SetInterest(
      ULONGLONG ullEventInterest, ULONGLONG ullQueuedInterest) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetEvents(
      ULONG ulCount, SpEventWin32* pEventArray, ULONG* pulFetched) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetInfo(void* pInfo) = 0;
};

struct ISpVoiceCom : public ISpEventSourceCom {
  virtual HRESULT STDMETHODCALLTYPE SetOutput(
      IUnknown* pUnkOutput, BOOL fAllowFormatChanges) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetOutputObjectToken(void** ppObjectToken) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetOutputStream(void** ppStream) = 0;
  virtual HRESULT STDMETHODCALLTYPE Pause() = 0;
  virtual HRESULT STDMETHODCALLTYPE Resume() = 0;
  virtual HRESULT STDMETHODCALLTYPE SetVoice(void* pToken) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetVoice(void** ppToken) = 0;
  virtual HRESULT STDMETHODCALLTYPE Speak(
      const wchar_t* pwcs, DWORD dwFlags, ULONG* pulStreamNumber) = 0;
  virtual HRESULT STDMETHODCALLTYPE SpeakStream(
      IStream* pStream, DWORD dwFlags, ULONG* pulStreamNumber) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetStatus(
      SpVoiceStatusWin32* pStatus, wchar_t** ppszLastBookmark) = 0;
  virtual HRESULT STDMETHODCALLTYPE Skip(
      const wchar_t* pItemType, LONG lNumItems, ULONG* pulNumSkipped) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetPriority(int ePriority) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetPriority(int* pePriority) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetAlertBoundary(int eBoundary) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetAlertBoundary(int* peBoundary) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetRate(LONG RateAdjust) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetRate(LONG* pRateAdjust) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetVolume(USHORT usVolume) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetVolume(USHORT* pusVolume) = 0;
  virtual HRESULT STDMETHODCALLTYPE WaitUntilDone(ULONG msTimeout) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetSyncSpeakTimeout(ULONG msTimeout) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetSyncSpeakTimeout(ULONG* pmsTimeout) = 0;
  virtual HANDLE STDMETHODCALLTYPE SpeakCompleteEvent() = 0;
  virtual HRESULT STDMETHODCALLTYPE IsUISupported(
      const wchar_t* pszTypeOfUI, void* pvExtraData, ULONG cbExtraData, BOOL* pfSupported) = 0;
  virtual HRESULT STDMETHODCALLTYPE DisplayUI(
      HWND hwndParent,
      const wchar_t* pszTitle,
      const wchar_t* pszTypeOfUI,
      void* pvExtraData,
      ULONG cbExtraData) = 0;
};

struct ISpDataKeyCom : public IUnknown {
  virtual HRESULT STDMETHODCALLTYPE SetData(
      const wchar_t* pszValueName, ULONG cbData, const BYTE* pData) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetData(
      const wchar_t* pszValueName, ULONG* pcbData, BYTE* pData) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetStringValue(
      const wchar_t* pszValueName, const wchar_t* pszValue) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetStringValue(
      const wchar_t* pszValueName, wchar_t** ppszValue) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetDWORD(
      const wchar_t* pszValueName, DWORD dwValue) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetDWORD(
      const wchar_t* pszValueName, DWORD* pdwValue) = 0;
  virtual HRESULT STDMETHODCALLTYPE OpenKey(
      const wchar_t* pszSubKeyName, void** ppSubKey) = 0;
  virtual HRESULT STDMETHODCALLTYPE CreateKey(
      const wchar_t* pszSubKey, void** ppSubKey) = 0;
  virtual HRESULT STDMETHODCALLTYPE DeleteKey(const wchar_t* pszSubKey) = 0;
  virtual HRESULT STDMETHODCALLTYPE DeleteValue(const wchar_t* pszValueName) = 0;
  virtual HRESULT STDMETHODCALLTYPE EnumKeys(
      ULONG Index, wchar_t** ppszSubKeyName) = 0;
  virtual HRESULT STDMETHODCALLTYPE EnumValues(
      ULONG Index, wchar_t** ppszValueName) = 0;
};

struct ISpObjectTokenCategoryCom : public ISpDataKeyCom {
  virtual HRESULT STDMETHODCALLTYPE SetId(
      const wchar_t* pszCategoryId, BOOL fCreateIfNotExist) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetId(wchar_t** ppszCoMemCategoryId) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetDataKey(int spdkl, void** ppDataKey) = 0;
  virtual HRESULT STDMETHODCALLTYPE EnumTokens(
      const wchar_t* pszReqAttribs, const wchar_t* pszOptAttribs, void** ppEnum) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetDefaultTokenId(const wchar_t* pszTokenId) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetDefaultTokenId(wchar_t** ppszTokenId) = 0;
};

struct ISpObjectTokenCom : public ISpDataKeyCom {
  virtual HRESULT STDMETHODCALLTYPE SetId(
      const wchar_t* pszCategoryId, const wchar_t* pszTokenId, BOOL fCreateIfNotExist) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetId(wchar_t** ppszCoMemTokenId) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetCategory(void** ppTokenCategory) = 0;
  virtual HRESULT STDMETHODCALLTYPE CreateInstance(
      IUnknown* pUnkOuter, DWORD dwClsContext, REFIID riid, void** ppvObject) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetStorageFileName(
      REFCLSID clsidCaller,
      const wchar_t* pszValueName,
      const wchar_t* pszFileNameSpecifier,
      ULONG nFolder,
      wchar_t** ppszFilePath) = 0;
  virtual HRESULT STDMETHODCALLTYPE RemoveStorageFileName(
      REFCLSID clsidCaller, const wchar_t* pszKeyName, BOOL fDeleteFile) = 0;
  virtual HRESULT STDMETHODCALLTYPE Remove(const CLSID* pclsidCaller) = 0;
  virtual HRESULT STDMETHODCALLTYPE IsUISupported(
      const wchar_t* pszTypeOfUI,
      void* pvExtraData,
      ULONG cbExtraData,
      IUnknown* pUnkObject,
      BOOL* pfSupported) = 0;
  virtual HRESULT STDMETHODCALLTYPE DisplayUI(
      HWND hwndParent,
      const wchar_t* pszTitle,
      const wchar_t* pszTypeOfUI,
      void* pvExtraData,
      ULONG cbExtraData,
      IUnknown* pUnkObject) = 0;
  virtual HRESULT STDMETHODCALLTYPE MatchesAttributes(
      const wchar_t* pszAttributes, BOOL* pfMatches) = 0;
};

struct IEnumSpObjectTokensCom : public IUnknown {
  virtual HRESULT STDMETHODCALLTYPE Next(
      ULONG celt, void** pelt, ULONG* pceltFetched) = 0;
  virtual HRESULT STDMETHODCALLTYPE Skip(ULONG celt) = 0;
  virtual HRESULT STDMETHODCALLTYPE Reset() = 0;
  virtual HRESULT STDMETHODCALLTYPE Clone(void** ppEnum) = 0;
  virtual HRESULT STDMETHODCALLTYPE Item(ULONG Index, void** ppToken) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetCount(ULONG* pCount) = 0;
};

struct ISpStreamFormatCom : public IStream {
  virtual HRESULT STDMETHODCALLTYPE GetFormat(
      GUID* pguidFormatId, WAVEFORMATEX** ppCoMemWaveFormatEx) = 0;
};

class SpVoice;
class SpObjectTokenCategory;

// ============================================================================
// In-memory ISpDataKey store
// ============================================================================

struct DataKeyNode {
  std::map<std::wstring, std::wstring> strings;
  std::map<std::wstring, DWORD> dwords;
  std::map<std::wstring, std::vector<BYTE>> blobs;
  std::map<std::wstring, std::shared_ptr<DataKeyNode>> subkeys;

  std::shared_ptr<DataKeyNode> findSubkey(const wchar_t* name, bool create) {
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

  HRESULT STDMETHODCALLTYPE SetData(
      const wchar_t* pszValueName, ULONG cbData, const BYTE* pData) override {
    if (cbData > 0u && !pData) return E_INVALIDARG;
    EnterCriticalSection(&cs_);
    const std::wstring key = pszValueName ? toLowerW(pszValueName) : std::wstring{};
    node_->blobs[key] =
        (cbData > 0u) ? std::vector<BYTE>(pData, pData + cbData) : std::vector<BYTE>{};
    LeaveCriticalSection(&cs_);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetData(
      const wchar_t* pszValueName, ULONG* pcbData, BYTE* pData) override {
    if (!pcbData) return E_POINTER;
    EnterCriticalSection(&cs_);
    const std::wstring key = pszValueName ? toLowerW(pszValueName) : std::wstring{};
    auto it = node_->blobs.find(key);
    if (it == node_->blobs.end()) {
      LeaveCriticalSection(&cs_);
      return SPERR_NOT_FOUND_FALLBACK;
    }
    const ULONG need = static_cast<ULONG>(it->second.size());
    if (!pData) {
      *pcbData = need;
      LeaveCriticalSection(&cs_);
      return S_OK;
    }
    const ULONG n = std::min(*pcbData, need);
    if (n > 0u) {
      std::memcpy(pData, it->second.data(), n);
    }
    *pcbData = need;
    LeaveCriticalSection(&cs_);
    return (n < need) ? HRESULT_FROM_WIN32(ERROR_MORE_DATA) : S_OK;
  }
  HRESULT STDMETHODCALLTYPE SetStringValue(
      const wchar_t* pszValueName, const wchar_t* pszValue) override {
    if (!pszValue) return E_INVALIDARG;
    EnterCriticalSection(&cs_);
    const std::wstring key = pszValueName ? toLowerW(pszValueName) : std::wstring{};
    node_->strings[key] = pszValue;
    LeaveCriticalSection(&cs_);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetStringValue(
      const wchar_t* pszValueName, wchar_t** ppszValue) override {
    if (!ppszValue) return E_POINTER;
    *ppszValue = nullptr;
    EnterCriticalSection(&cs_);
    const std::wstring key = pszValueName ? toLowerW(pszValueName) : std::wstring{};
    auto it = node_->strings.find(key);
    if (it == node_->strings.end()) {
      LeaveCriticalSection(&cs_);
      return SPERR_NOT_FOUND_FALLBACK;
    }
    *ppszValue = dupCoTaskW(it->second);
    LeaveCriticalSection(&cs_);
    return (*ppszValue) ? S_OK : E_OUTOFMEMORY;
  }
  HRESULT STDMETHODCALLTYPE SetDWORD(const wchar_t* pszValueName, DWORD dwValue) override {
    EnterCriticalSection(&cs_);
    const std::wstring key = pszValueName ? toLowerW(pszValueName) : std::wstring{};
    node_->dwords[key] = dwValue;
    LeaveCriticalSection(&cs_);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetDWORD(const wchar_t* pszValueName, DWORD* pdwValue) override {
    if (!pdwValue) return E_POINTER;
    EnterCriticalSection(&cs_);
    const std::wstring key = pszValueName ? toLowerW(pszValueName) : std::wstring{};
    auto it = node_->dwords.find(key);
    if (it == node_->dwords.end()) {
      LeaveCriticalSection(&cs_);
      return SPERR_NOT_FOUND_FALLBACK;
    }
    *pdwValue = it->second;
    LeaveCriticalSection(&cs_);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE OpenKey(const wchar_t* pszSubKeyName, void** ppSubKey) override {
    if (!pszSubKeyName || !ppSubKey) return E_POINTER;
    *ppSubKey = nullptr;
    EnterCriticalSection(&cs_);
    auto sub = (pszSubKeyName[0] == L'\0') ? node_ : node_->findSubkey(pszSubKeyName, false);
    if (!sub) {
      LeaveCriticalSection(&cs_);
      return SPERR_NOT_FOUND_FALLBACK;
    }
    auto* child = new (std::nothrow) SpDataKey(std::move(sub));
    LeaveCriticalSection(&cs_);
    if (!child) return E_OUTOFMEMORY;
    *ppSubKey = static_cast<ISpDataKeyCom*>(child);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE CreateKey(const wchar_t* pszSubKey, void** ppSubKey) override {
    if (!pszSubKey || !ppSubKey) return E_POINTER;
    *ppSubKey = nullptr;
    EnterCriticalSection(&cs_);
    auto sub = (pszSubKey[0] == L'\0') ? node_ : node_->findSubkey(pszSubKey, true);
    auto* child = sub ? new (std::nothrow) SpDataKey(std::move(sub)) : nullptr;
    LeaveCriticalSection(&cs_);
    if (!child) return E_OUTOFMEMORY;
    *ppSubKey = static_cast<ISpDataKeyCom*>(child);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE DeleteKey(const wchar_t* pszSubKey) override {
    if (!pszSubKey) return E_INVALIDARG;
    EnterCriticalSection(&cs_);
    const std::wstring norm = toLowerW(pszSubKey);
    bool erased = false;
    for (auto it = node_->subkeys.begin(); it != node_->subkeys.end(); ++it) {
      if (toLowerW(it->first) == norm) {
        node_->subkeys.erase(it);
        erased = true;
        break;
      }
    }
    LeaveCriticalSection(&cs_);
    return erased ? S_OK : SPERR_NOT_FOUND_FALLBACK;
  }
  HRESULT STDMETHODCALLTYPE DeleteValue(const wchar_t* pszValueName) override {
    EnterCriticalSection(&cs_);
    const std::wstring key = pszValueName ? toLowerW(pszValueName) : std::wstring{};
    const size_t n =
        node_->strings.erase(key) + node_->dwords.erase(key) + node_->blobs.erase(key);
    LeaveCriticalSection(&cs_);
    return (n > 0u) ? S_OK : SPERR_NOT_FOUND_FALLBACK;
  }
  HRESULT STDMETHODCALLTYPE EnumKeys(ULONG Index, wchar_t** ppszSubKeyName) override {
    if (!ppszSubKeyName) return E_POINTER;
    *ppszSubKeyName = nullptr;
    EnterCriticalSection(&cs_);
    if (Index >= node_->subkeys.size()) {
      LeaveCriticalSection(&cs_);
      return SPERR_NO_MORE_ITEMS_FALLBACK;
    }
    auto it = node_->subkeys.begin();
    std::advance(it, Index);
    *ppszSubKeyName = dupCoTaskW(it->first);
    LeaveCriticalSection(&cs_);
    return (*ppszSubKeyName) ? S_OK : E_OUTOFMEMORY;
  }
  HRESULT STDMETHODCALLTYPE EnumValues(ULONG Index, wchar_t** ppszValueName) override {
    if (!ppszValueName) return E_POINTER;
    *ppszValueName = nullptr;
    EnterCriticalSection(&cs_);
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
      LeaveCriticalSection(&cs_);
      return SPERR_NO_MORE_ITEMS_FALLBACK;
    }
    LeaveCriticalSection(&cs_);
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
  SpObjectToken() {
    InitializeCriticalSection(&cs_);
    gActiveObjects.fetch_add(1, std::memory_order_relaxed);
  }
  SpObjectToken(std::wstring categoryId,
                std::wstring tokenId,
                const DxcaTtsVoiceInfo& voice)
      : categoryId_(std::move(categoryId)),
        tokenId_(std::move(tokenId)),
        voice_(voice) {
    InitializeCriticalSection(&cs_);
    gActiveObjects.fetch_add(1, std::memory_order_relaxed);
    const std::wstring wName = utf8ToWide(voice_.nameUtf8);
    const std::wstring wId = utf8ToWide(voice_.idUtf8);
    const std::wstring wLangHex = languageHexFromBcp47(voice_.langUtf8);
    const std::wstring wLangCode = utf8ToWide(voice_.langUtf8);
    const wchar_t* wGender = (voice_.gender == 1u)
                                 ? L"Male"
                                 : ((voice_.gender == 2u) ? L"Female" : L"Neutral");

    dataKey_.strings[L""] = wName;
    dataKey_.strings[L"name"] = wName;
    dataKey_.strings[L"id"] = wId;
    dataKey_.strings[L"clsid"] = L"{96749377-3391-11D2-9EE3-00C04F797396}";
    auto attrs = dataKey_.findSubkey(L"Attributes", true);
    attrs->strings[L"name"] = wName;
    attrs->strings[L"language"] = wLangHex;
    attrs->strings[L"languagecode"] = wLangCode;
    attrs->strings[L"gender"] = wGender;
    attrs->strings[L"vendor"] = L"DXCA";
  }
  ~SpObjectToken() {
    DeleteCriticalSection(&cs_);
    gActiveObjects.fetch_sub(1, std::memory_order_relaxed);
  }

  const DxcaTtsVoiceInfo& voiceInfo() const noexcept { return voice_; }
  const std::wstring& tokenId() const noexcept { return tokenId_; }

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

  HRESULT STDMETHODCALLTYPE SetData(
      const wchar_t* pszValueName, ULONG cbData, const BYTE* pData) override {
    if (cbData > 0u && !pData) return E_INVALIDARG;
    EnterCriticalSection(&cs_);
    const std::wstring key = pszValueName ? toLowerW(pszValueName) : std::wstring{};
    dataKey_.blobs[key] =
        (cbData > 0u) ? std::vector<BYTE>(pData, pData + cbData) : std::vector<BYTE>{};
    LeaveCriticalSection(&cs_);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetData(
      const wchar_t* pszValueName, ULONG* pcbData, BYTE* pData) override {
    if (!pcbData) return E_POINTER;
    EnterCriticalSection(&cs_);
    const std::wstring key = pszValueName ? toLowerW(pszValueName) : std::wstring{};
    auto it = dataKey_.blobs.find(key);
    if (it == dataKey_.blobs.end()) {
      LeaveCriticalSection(&cs_);
      return static_cast<HRESULT>(0x8004503Au);
    }
    const ULONG need = static_cast<ULONG>(it->second.size());
    if (!pData) {
      *pcbData = need;
      LeaveCriticalSection(&cs_);
      return S_OK;
    }
    if (*pcbData < need) {
      const ULONG n = *pcbData;
      if (n > 0u) std::memcpy(pData, it->second.data(), n);
      *pcbData = need;
      LeaveCriticalSection(&cs_);
      return HRESULT_FROM_WIN32(ERROR_MORE_DATA);
    }
    if (need > 0u) std::memcpy(pData, it->second.data(), need);
    *pcbData = need;
    LeaveCriticalSection(&cs_);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE SetStringValue(
      const wchar_t* pszValueName, const wchar_t* pszValue) override {
    if (!pszValue) return E_INVALIDARG;
    EnterCriticalSection(&cs_);
    dataKey_.strings[pszValueName ? toLowerW(pszValueName) : std::wstring{}] = pszValue;
    LeaveCriticalSection(&cs_);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetStringValue(
      const wchar_t* pszValueName, wchar_t** ppszValue) override {
    if (!ppszValue) return E_POINTER;
    *ppszValue = nullptr;
    EnterCriticalSection(&cs_);
    const std::wstring key = pszValueName ? toLowerW(pszValueName) : std::wstring{};
    auto it = dataKey_.strings.find(key);
    if (it == dataKey_.strings.end()) {
      LeaveCriticalSection(&cs_);
      return static_cast<HRESULT>(0x8004503Au);
    }
    *ppszValue = dupCoTaskW(it->second);
    LeaveCriticalSection(&cs_);
    return (*ppszValue) ? S_OK : E_OUTOFMEMORY;
  }
  HRESULT STDMETHODCALLTYPE SetDWORD(const wchar_t* pszValueName, DWORD dwValue) override {
    EnterCriticalSection(&cs_);
    dataKey_.dwords[pszValueName ? toLowerW(pszValueName) : std::wstring{}] = dwValue;
    LeaveCriticalSection(&cs_);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetDWORD(const wchar_t* pszValueName, DWORD* pdwValue) override {
    if (!pdwValue) return E_POINTER;
    EnterCriticalSection(&cs_);
    auto it = dataKey_.dwords.find(pszValueName ? toLowerW(pszValueName) : std::wstring{});
    if (it == dataKey_.dwords.end()) {
      LeaveCriticalSection(&cs_);
      return static_cast<HRESULT>(0x8004503Au);
    }
    *pdwValue = it->second;
    LeaveCriticalSection(&cs_);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE OpenKey(const wchar_t* pszSubKeyName, void** ppSubKey) override {
    if (!pszSubKeyName || !ppSubKey) return E_POINTER;
    *ppSubKey = nullptr;
    EnterCriticalSection(&cs_);
    auto sub = dataKey_.findSubkey(pszSubKeyName, false);
    if (!sub) {
      LeaveCriticalSection(&cs_);
      return static_cast<HRESULT>(0x8004503Au);
    }
    auto* child = new (std::nothrow) SpDataKey(std::move(sub));
    LeaveCriticalSection(&cs_);
    if (!child) return E_OUTOFMEMORY;
    *ppSubKey = static_cast<ISpDataKeyCom*>(child);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE CreateKey(const wchar_t* pszSubKey, void** ppSubKey) override {
    if (!pszSubKey || !ppSubKey) return E_POINTER;
    *ppSubKey = nullptr;
    EnterCriticalSection(&cs_);
    auto sub = dataKey_.findSubkey(pszSubKey, true);
    auto* child = sub ? new (std::nothrow) SpDataKey(std::move(sub)) : nullptr;
    LeaveCriticalSection(&cs_);
    if (!child) return E_OUTOFMEMORY;
    *ppSubKey = static_cast<ISpDataKeyCom*>(child);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE DeleteKey(const wchar_t* pszSubKey) override {
    if (!pszSubKey) return E_INVALIDARG;
    EnterCriticalSection(&cs_);
    const std::wstring norm = toLowerW(pszSubKey);
    bool erased = false;
    for (auto it = dataKey_.subkeys.begin(); it != dataKey_.subkeys.end(); ++it) {
      if (toLowerW(it->first) == norm) {
        dataKey_.subkeys.erase(it);
        erased = true;
        break;
      }
    }
    LeaveCriticalSection(&cs_);
    return erased ? S_OK : static_cast<HRESULT>(0x8004503Au);
  }
  HRESULT STDMETHODCALLTYPE DeleteValue(const wchar_t* pszValueName) override {
    EnterCriticalSection(&cs_);
    const std::wstring key = pszValueName ? toLowerW(pszValueName) : std::wstring{};
    const size_t n =
        dataKey_.strings.erase(key) + dataKey_.dwords.erase(key) + dataKey_.blobs.erase(key);
    LeaveCriticalSection(&cs_);
    return (n > 0u) ? S_OK : static_cast<HRESULT>(0x8004503Au);
  }
  HRESULT STDMETHODCALLTYPE EnumKeys(ULONG Index, wchar_t** ppszSubKeyName) override {
    if (!ppszSubKeyName) return E_POINTER;
    *ppszSubKeyName = nullptr;
    EnterCriticalSection(&cs_);
    if (Index >= dataKey_.subkeys.size()) {
      LeaveCriticalSection(&cs_);
      return static_cast<HRESULT>(0x80045039u);
    }
    auto it = dataKey_.subkeys.begin();
    std::advance(it, Index);
    *ppszSubKeyName = dupCoTaskW(it->first);
    LeaveCriticalSection(&cs_);
    return (*ppszSubKeyName) ? S_OK : E_OUTOFMEMORY;
  }
  HRESULT STDMETHODCALLTYPE EnumValues(ULONG Index, wchar_t** ppszValueName) override {
    if (!ppszValueName) return E_POINTER;
    *ppszValueName = nullptr;
    EnterCriticalSection(&cs_);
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
      LeaveCriticalSection(&cs_);
      return static_cast<HRESULT>(0x80045039u);
    }
    LeaveCriticalSection(&cs_);
    return (*ppszValueName) ? S_OK : E_OUTOFMEMORY;
  }

  HRESULT STDMETHODCALLTYPE SetId(
      const wchar_t* pszCategoryId, const wchar_t* pszTokenId, BOOL) override {
    EnterCriticalSection(&cs_);
    if (pszCategoryId) categoryId_ = pszCategoryId;
    if (pszTokenId) tokenId_ = pszTokenId;
    LeaveCriticalSection(&cs_);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetId(wchar_t** ppszCoMemTokenId) override {
    if (!ppszCoMemTokenId) return E_POINTER;
    EnterCriticalSection(&cs_);
    *ppszCoMemTokenId = dupCoTaskW(tokenId_);
    LeaveCriticalSection(&cs_);
    return (*ppszCoMemTokenId) ? S_OK : E_OUTOFMEMORY;
  }
  HRESULT STDMETHODCALLTYPE GetCategory(void** ppTokenCategory) override;
  HRESULT STDMETHODCALLTYPE CreateInstance(
      IUnknown* pUnkOuter, DWORD, REFIID riid, void** ppvObject) override;
  HRESULT STDMETHODCALLTYPE GetStorageFileName(
      REFCLSID, const wchar_t*, const wchar_t*, ULONG, wchar_t** ppszFilePath) override {
    if (ppszFilePath) *ppszFilePath = nullptr;
    return E_NOTIMPL;
  }
  HRESULT STDMETHODCALLTYPE RemoveStorageFileName(
      REFCLSID, const wchar_t*, BOOL) override {
    return E_NOTIMPL;
  }
  HRESULT STDMETHODCALLTYPE Remove(const CLSID*) override { return E_NOTIMPL; }
  HRESULT STDMETHODCALLTYPE IsUISupported(
      const wchar_t*, void*, ULONG, IUnknown*, BOOL* pfSupported) override {
    if (!pfSupported) return E_POINTER;
    *pfSupported = FALSE;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE DisplayUI(
      HWND, const wchar_t*, const wchar_t*, void*, ULONG, IUnknown*) override {
    return E_NOTIMPL;
  }
  HRESULT STDMETHODCALLTYPE MatchesAttributes(
      const wchar_t* pszAttributes, BOOL* pfMatches) override {
    if (!pfMatches) return E_POINTER;
    if (!pszAttributes || !*pszAttributes) {
      *pfMatches = TRUE;
      return S_OK;
    }
    EnterCriticalSection(&cs_);
    auto attrs = dataKey_.findSubkey(L"Attributes", false);
    if (!attrs) {
      LeaveCriticalSection(&cs_);
      *pfMatches = FALSE;
      return S_OK;
    }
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
      if (it == attrs->strings.end() || toLowerW(it->second).find(v) == std::wstring::npos) {
        allMatch = false;
      }
    }
    LeaveCriticalSection(&cs_);
    *pfMatches = allMatch ? TRUE : FALSE;
    return S_OK;
  }

 private:
  std::atomic<LONG> ref_{1};
  CRITICAL_SECTION cs_;
  std::wstring categoryId_;
  std::wstring tokenId_;
  DxcaTtsVoiceInfo voice_{};
  DataKeyNode dataKey_{};
};

// ============================================================================
// EnumSpObjectTokens
// ============================================================================

class EnumSpObjectTokens final : public IEnumSpObjectTokensCom {
 public:
  explicit EnumSpObjectTokens(std::vector<SpObjectToken*> items)
      : items_(std::move(items)) {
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

  // ISpDataKey methods delegate to backing DataKeyNode.
  HRESULT STDMETHODCALLTYPE SetData(
      const wchar_t* pszValueName, ULONG cbData, const BYTE* pData) override {
    if (cbData > 0u && !pData) return E_INVALIDARG;
    EnterCriticalSection(&cs_);
    const std::wstring key = pszValueName ? toLowerW(pszValueName) : std::wstring{};
    dataKey_->blobs[key] =
        (cbData > 0u) ? std::vector<BYTE>(pData, pData + cbData) : std::vector<BYTE>{};
    LeaveCriticalSection(&cs_);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetData(
      const wchar_t* pszValueName, ULONG* pcbData, BYTE* pData) override {
    if (!pcbData) return E_POINTER;
    EnterCriticalSection(&cs_);
    const std::wstring key = pszValueName ? toLowerW(pszValueName) : std::wstring{};
    auto it = dataKey_->blobs.find(key);
    if (it == dataKey_->blobs.end()) {
      LeaveCriticalSection(&cs_);
      return kNotFoundHr;
    }
    const ULONG need = static_cast<ULONG>(it->second.size());
    if (!pData) {
      *pcbData = need;
      LeaveCriticalSection(&cs_);
      return S_OK;
    }
    const ULONG n = std::min(*pcbData, need);
    if (n > 0u) std::memcpy(pData, it->second.data(), n);
    *pcbData = need;
    LeaveCriticalSection(&cs_);
    return (n < need) ? HRESULT_FROM_WIN32(ERROR_MORE_DATA) : S_OK;
  }
  HRESULT STDMETHODCALLTYPE SetStringValue(
      const wchar_t* pszValueName, const wchar_t* pszValue) override {
    if (!pszValue) return E_INVALIDARG;
    EnterCriticalSection(&cs_);
    dataKey_->strings[pszValueName ? toLowerW(pszValueName) : std::wstring{}] = pszValue;
    LeaveCriticalSection(&cs_);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetStringValue(
      const wchar_t* pszValueName, wchar_t** ppszValue) override {
    if (!ppszValue) return E_POINTER;
    *ppszValue = nullptr;
    EnterCriticalSection(&cs_);
    auto it = dataKey_->strings.find(pszValueName ? toLowerW(pszValueName) : std::wstring{});
    if (it == dataKey_->strings.end()) {
      LeaveCriticalSection(&cs_);
      return kNotFoundHr;
    }
    *ppszValue = dupCoTaskW(it->second);
    LeaveCriticalSection(&cs_);
    return (*ppszValue) ? S_OK : E_OUTOFMEMORY;
  }
  HRESULT STDMETHODCALLTYPE SetDWORD(const wchar_t* pszValueName, DWORD dwValue) override {
    EnterCriticalSection(&cs_);
    dataKey_->dwords[pszValueName ? toLowerW(pszValueName) : std::wstring{}] = dwValue;
    LeaveCriticalSection(&cs_);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetDWORD(const wchar_t* pszValueName, DWORD* pdwValue) override {
    if (!pdwValue) return E_POINTER;
    EnterCriticalSection(&cs_);
    auto it = dataKey_->dwords.find(pszValueName ? toLowerW(pszValueName) : std::wstring{});
    if (it == dataKey_->dwords.end()) {
      LeaveCriticalSection(&cs_);
      return kNotFoundHr;
    }
    *pdwValue = it->second;
    LeaveCriticalSection(&cs_);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE OpenKey(const wchar_t* pszSubKeyName, void** ppSubKey) override {
    if (!pszSubKeyName || !ppSubKey) return E_POINTER;
    *ppSubKey = nullptr;
    EnterCriticalSection(&cs_);
    auto sub = (pszSubKeyName[0] == L'\0') ? dataKey_ : dataKey_->findSubkey(pszSubKeyName, false);
    if (!sub) {
      LeaveCriticalSection(&cs_);
      return kNotFoundHr;
    }
    auto* child = new (std::nothrow) SpDataKey(std::move(sub));
    LeaveCriticalSection(&cs_);
    if (!child) return E_OUTOFMEMORY;
    *ppSubKey = static_cast<ISpDataKeyCom*>(child);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE CreateKey(const wchar_t* pszSubKey, void** ppSubKey) override {
    if (!pszSubKey || !ppSubKey) return E_POINTER;
    *ppSubKey = nullptr;
    EnterCriticalSection(&cs_);
    auto sub = (pszSubKey[0] == L'\0') ? dataKey_ : dataKey_->findSubkey(pszSubKey, true);
    auto* child = sub ? new (std::nothrow) SpDataKey(std::move(sub)) : nullptr;
    LeaveCriticalSection(&cs_);
    if (!child) return E_OUTOFMEMORY;
    *ppSubKey = static_cast<ISpDataKeyCom*>(child);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE DeleteKey(const wchar_t* pszSubKey) override {
    if (!pszSubKey) return E_INVALIDARG;
    EnterCriticalSection(&cs_);
    const std::wstring norm = toLowerW(pszSubKey);
    bool erased = false;
    for (auto it = dataKey_->subkeys.begin(); it != dataKey_->subkeys.end(); ++it) {
      if (toLowerW(it->first) == norm) {
        dataKey_->subkeys.erase(it);
        erased = true;
        break;
      }
    }
    LeaveCriticalSection(&cs_);
    return erased ? S_OK : kNotFoundHr;
  }
  HRESULT STDMETHODCALLTYPE DeleteValue(const wchar_t* pszValueName) override {
    EnterCriticalSection(&cs_);
    const std::wstring key = pszValueName ? toLowerW(pszValueName) : std::wstring{};
    const size_t n =
        dataKey_->strings.erase(key) + dataKey_->dwords.erase(key) + dataKey_->blobs.erase(key);
    LeaveCriticalSection(&cs_);
    return (n > 0u) ? S_OK : kNotFoundHr;
  }
  HRESULT STDMETHODCALLTYPE EnumKeys(ULONG Index, wchar_t** p) override {
    if (!p) return E_POINTER;
    *p = nullptr;
    EnterCriticalSection(&cs_);
    if (Index >= dataKey_->subkeys.size()) {
      LeaveCriticalSection(&cs_);
      return kNoMoreItemsHr;
    }
    auto it = dataKey_->subkeys.begin();
    std::advance(it, Index);
    *p = dupCoTaskW(it->first);
    LeaveCriticalSection(&cs_);
    return (*p) ? S_OK : E_OUTOFMEMORY;
  }
  HRESULT STDMETHODCALLTYPE EnumValues(ULONG Index, wchar_t** p) override {
    if (!p) return E_POINTER;
    *p = nullptr;
    EnterCriticalSection(&cs_);
    ULONG cur = 0u;
    for (const auto& kv : dataKey_->strings) {
      if (cur++ == Index) { *p = dupCoTaskW(kv.first); LeaveCriticalSection(&cs_); return (*p) ? S_OK : E_OUTOFMEMORY; }
    }
    for (const auto& kv : dataKey_->dwords) {
      if (cur++ == Index) { *p = dupCoTaskW(kv.first); LeaveCriticalSection(&cs_); return (*p) ? S_OK : E_OUTOFMEMORY; }
    }
    for (const auto& kv : dataKey_->blobs) {
      if (cur++ == Index) { *p = dupCoTaskW(kv.first); LeaveCriticalSection(&cs_); return (*p) ? S_OK : E_OUTOFMEMORY; }
    }
    LeaveCriticalSection(&cs_);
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
  HRESULT STDMETHODCALLTYPE EnumTokens(
      const wchar_t* pszReqAttribs, const wchar_t* pszOptAttribs, void** ppEnum) override {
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
      const std::wstring tokId = catId + L"\\Tokens\\DXCA_" + std::to_wstring(i) + L"_" +
                                 utf8ToWide(info.nameUtf8);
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

// ============================================================================
// SpVoice
// ============================================================================

class SpVoice final : public ISpVoiceCom {
 public:
  SpVoice() {
    InitializeCriticalSection(&cs_);
    gActiveObjects.fetch_add(1, std::memory_order_relaxed);
    {
      auto& pool = globalSapiVoicePool();
      std::lock_guard<std::mutex> lock(pool.mu);
      for (uint32_t i = 0u; i < kSapiVoiceCount; ++i) {
        if (!pool.inUse[i]) {
          pool.inUse[i] = true;
          voiceSlotIdx_ = i;
          ownsVoiceSlot_ = true;
          break;
        }
      }
      voiceId_ = dxca::generated::id_space::slotLeaseId(
          ownsVoiceSlot_, voiceSlotIdx_, kSapiVoiceBase, kSapiVoiceCount);
      bufferSliceBase_ =
          ownsVoiceSlot_ ? (kSapiBufferBase + voiceSlotIdx_ * kSapiBuffersPerVoice) : 0u;
    }
    completeEvent_ = CreateEventW(nullptr, TRUE, TRUE, nullptr);
    notifyEvent_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    workEvent_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);

    char cfgVoice[128] = {};
    if (winedxca_get_tts_voice(cfgVoice, sizeof(cfgVoice)) != 0) {
      selectedVoiceUtf8_ = cfgVoice;
    }
    workerThread_ = CreateThread(nullptr, 0u, &SpVoice::workerEntry, this, 0u, nullptr);
  }

  ~SpVoice() {
    EnterCriticalSection(&cs_);
    shutdown_ = true;
    queue_.purgeAll();
    LeaveCriticalSection(&cs_);

    if (workEvent_) {
      SetEvent(workEvent_);
    }
    if (workerThread_) {
      WaitForSingleObject(workerThread_, INFINITE);
      CloseHandle(workerThread_);
      workerThread_ = nullptr;
    }

    EnterCriticalSection(&cs_);
    if (sessionOpen_) {
      if (voiceId_ != 0u) {
        winedxca_submit_packet(DXCA_CMD_VOICE_STOP, voiceId_, nullptr, 0u, 1, nullptr);
        winedxca_submit_packet(DXCA_CMD_VOICE_DELETE, voiceId_, nullptr, 0u, 1, nullptr);
      }
      if (bufferSliceBase_ != 0u) {
        const uint32_t usedBufs = std::min<uint32_t>(bufferCursor_, kSapiBuffersPerVoice);
        for (uint32_t i = 0u; i < usedBufs; ++i) {
          DxcaCmdBufferDeletePayload delBuf{bufferSliceBase_ + i, 0u};
          winedxca_submit_packet(DXCA_CMD_BUFFER_DELETE, 0u, &delBuf, sizeof(delBuf), 1, nullptr);
        }
      }
      winedxca_flush_sync();
      winedxca_session_close();
      sessionOpen_ = false;
    }
    if (outputStream_) {
      outputStream_->Release();
      outputStream_ = nullptr;
    }
    if (outputToken_) {
      outputToken_->Release();
      outputToken_ = nullptr;
    }
    if (selectedVoiceToken_) {
      selectedVoiceToken_->Release();
      selectedVoiceToken_ = nullptr;
    }
    LeaveCriticalSection(&cs_);

    releaseSapiVoiceSlot(voiceSlotIdx_, ownsVoiceSlot_);
    if (completeEvent_) CloseHandle(completeEvent_);
    if (notifyEvent_) CloseHandle(notifyEvent_);
    if (workEvent_) CloseHandle(workEvent_);
    DeleteCriticalSection(&cs_);
    gActiveObjects.fetch_sub(1, std::memory_order_relaxed);
  }

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    *ppv = nullptr;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, kIidISpVoice) ||
        IsEqualGUID(riid, kIidISpEventSource) || IsEqualGUID(riid, kIidISpNotifySource)) {
      *ppv = static_cast<ISpVoiceCom*>(this);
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

  // ISpNotifySource (each setter clears prior mutually exclusive notify modes).
  HRESULT STDMETHODCALLTYPE SetNotifySink(void*) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE SetNotifyWindowMessage(
      HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam) override {
    EnterCriticalSection(&cs_);
    notifyFn_ = nullptr;
    notifyIf_ = nullptr;
    notifyHwnd_ = hWnd;
    notifyMsg_ = Msg;
    notifyWParam_ = wParam;
    notifyLParam_ = lParam;
    LeaveCriticalSection(&cs_);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE SetNotifyCallbackFunction(
      void* pfnCallback, WPARAM wParam, LPARAM lParam) override {
    EnterCriticalSection(&cs_);
    notifyHwnd_ = nullptr;
    notifyIf_ = nullptr;
    notifyFn_ = reinterpret_cast<void(WINAPI*)(WPARAM, LPARAM)>(pfnCallback);
    notifyCbWParam_ = wParam;
    notifyCbLParam_ = lParam;
    LeaveCriticalSection(&cs_);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE SetNotifyCallbackInterface(
      void* pSpCallback, WPARAM wParam, LPARAM lParam) override {
    EnterCriticalSection(&cs_);
    notifyHwnd_ = nullptr;
    notifyFn_ = nullptr;
    notifyIf_ = pSpCallback;
    notifyIfWParam_ = wParam;
    notifyIfLParam_ = lParam;
    LeaveCriticalSection(&cs_);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE SetNotifyWin32Event() override {
    EnterCriticalSection(&cs_);
    notifyHwnd_ = nullptr;
    notifyFn_ = nullptr;
    notifyIf_ = nullptr;
    LeaveCriticalSection(&cs_);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE WaitForNotifyEvent(DWORD dwMilliseconds) override {
    if (!notifyEvent_) return E_FAIL;
    return (WaitForSingleObject(notifyEvent_, dwMilliseconds) == WAIT_OBJECT_0) ? S_OK : S_FALSE;
  }
  HANDLE STDMETHODCALLTYPE GetNotifyEventHandle() override { return notifyEvent_; }

  // ISpEventSource
  HRESULT STDMETHODCALLTYPE SetInterest(ULONGLONG ullEventInterest, ULONGLONG ullQueuedInterest) override {
    EnterCriticalSection(&cs_);
    eventInterest_ = ullEventInterest;
    queuedInterest_ = ullQueuedInterest;
    LeaveCriticalSection(&cs_);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetEvents(
      ULONG ulCount, SpEventWin32* pEventArray, ULONG* pulFetched) override {
    if (!pEventArray) return E_POINTER;
    ULONG fetched = 0u;
    EnterCriticalSection(&cs_);
    while (fetched < ulCount && !events_.empty()) {
      pEventArray[fetched++] = events_.front();
      events_.erase(events_.begin());
    }
    LeaveCriticalSection(&cs_);
    if (pulFetched) *pulFetched = fetched;
    return (fetched == ulCount) ? S_OK : S_FALSE;
  }
  HRESULT STDMETHODCALLTYPE GetInfo(void* pInfo) override {
    if (!pInfo) return E_POINTER;
    SpEventSourceInfoWin32 info{};
    EnterCriticalSection(&cs_);
    info.ullEventInterest = eventInterest_;
    info.ullQueuedInterest = queuedInterest_;
    info.ulCount = static_cast<ULONG>(events_.size());
    LeaveCriticalSection(&cs_);
    std::memcpy(pInfo, &info, sizeof(info));
    return S_OK;
  }

  // ISpVoice
  HRESULT STDMETHODCALLTYPE SetOutput(IUnknown* pUnkOutput, BOOL fAllowFormatChanges) override {
    (void)fAllowFormatChanges;
    EnterCriticalSection(&cs_);
    if (outputStream_) {
      outputStream_->Release();
      outputStream_ = nullptr;
    }
    if (outputToken_) {
      outputToken_->Release();
      outputToken_ = nullptr;
    }
    if (pUnkOutput) {
      IStream* stream = nullptr;
      if (SUCCEEDED(pUnkOutput->QueryInterface(IID_IStream, reinterpret_cast<void**>(&stream))) &&
          stream) {
        outputStream_ = stream;
      } else if (SUCCEEDED(pUnkOutput->QueryInterface(kIidISpStreamFormat,
                                                      reinterpret_cast<void**>(&stream))) &&
                 stream) {
        outputStream_ = stream;
      } else {
        outputToken_ = pUnkOutput;
        outputToken_->AddRef();
      }
    }
    LeaveCriticalSection(&cs_);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetOutputObjectToken(void** ppObjectToken) override {
    if (!ppObjectToken) return E_POINTER;
    EnterCriticalSection(&cs_);
    *ppObjectToken = outputToken_;
    if (outputToken_) outputToken_->AddRef();
    LeaveCriticalSection(&cs_);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetOutputStream(void** ppStream) override {
    if (!ppStream) return E_POINTER;
    EnterCriticalSection(&cs_);
    *ppStream = outputStream_;
    if (outputStream_) outputStream_->AddRef();
    LeaveCriticalSection(&cs_);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE Pause() override {
    EnterCriticalSection(&cs_);
    ++pauseCount_;
    if (sessionOpen_ && voiceId_ != 0u) {
      winedxca_submit_packet(DXCA_CMD_VOICE_PAUSE, voiceId_, nullptr, 0u, 1, nullptr);
    }
    LeaveCriticalSection(&cs_);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE Resume() override {
    bool resumed = false;
    EnterCriticalSection(&cs_);
    if (pauseCount_ > 0u) {
      --pauseCount_;
      if (pauseCount_ == 0u) {
        resumed = true;
        if (sessionOpen_ && voiceId_ != 0u && queue_.isSpeaking()) {
          winedxca_submit_packet(DXCA_CMD_VOICE_PLAY, voiceId_, nullptr, 0u, 1, nullptr);
        }
      }
    }
    LeaveCriticalSection(&cs_);
    if (resumed && workEvent_) {
      SetEvent(workEvent_);
    }
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE SetVoice(void* pToken) override {
    EnterCriticalSection(&cs_);
    if (selectedVoiceToken_) {
      selectedVoiceToken_->Release();
      selectedVoiceToken_ = nullptr;
    }
    selectedVoiceUtf8_.clear();
    if (pToken) {
      auto* unk = static_cast<IUnknown*>(pToken);
      ISpObjectTokenCom* tokCom = nullptr;
      if (SUCCEEDED(unk->QueryInterface(kIidISpObjectToken, reinterpret_cast<void**>(&tokCom))) &&
          tokCom) {
        selectedVoiceToken_ = tokCom;
        wchar_t* idW = nullptr;
        wchar_t* nameW = nullptr;
        if (SUCCEEDED(tokCom->GetStringValue(L"Id", &idW)) && idW) {
          selectedVoiceUtf8_ = wideToUtf8(idW);
          CoTaskMemFree(idW);
        } else if (SUCCEEDED(tokCom->GetStringValue(L"Name", &nameW)) && nameW) {
          selectedVoiceUtf8_ = wideToUtf8(nameW);
          CoTaskMemFree(nameW);
        } else if (SUCCEEDED(tokCom->GetStringValue(nullptr, &nameW)) && nameW) {
          selectedVoiceUtf8_ = wideToUtf8(nameW);
          CoTaskMemFree(nameW);
        }
      }
    }
    LeaveCriticalSection(&cs_);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetVoice(void** ppToken) override {
    if (!ppToken) return E_POINTER;
    *ppToken = nullptr;
    EnterCriticalSection(&cs_);
    if (selectedVoiceToken_) {
      selectedVoiceToken_->AddRef();
      *ppToken = selectedVoiceToken_;
      LeaveCriticalSection(&cs_);
      return S_OK;
    }
    LeaveCriticalSection(&cs_);

    auto* cat = new (std::nothrow) SpObjectTokenCategory();
    if (!cat) return E_OUTOFMEMORY;
    wchar_t* defId = nullptr;
    if (SUCCEEDED(cat->GetDefaultTokenId(&defId)) && defId) {
      void* enumRaw = nullptr;
      if (SUCCEEDED(cat->EnumTokens(nullptr, nullptr, &enumRaw)) && enumRaw) {
        auto* en = static_cast<IEnumSpObjectTokensCom*>(enumRaw);
        ULONG cnt = 0u;
        (void)en->GetCount(&cnt);
        for (ULONG i = 0u; i < cnt; ++i) {
          void* tokRaw = nullptr;
          if (SUCCEEDED(en->Item(i, &tokRaw)) && tokRaw) {
            auto* tok = static_cast<SpObjectToken*>(tokRaw);
            if (tok->tokenId() == defId || (i + 1u == cnt && !*ppToken)) {
              if (*ppToken) static_cast<ISpObjectTokenCom*>(*ppToken)->Release();
              tok->AddRef();
              *ppToken = static_cast<ISpObjectTokenCom*>(tok);
              if (tok->tokenId() == defId) {
                tok->Release();
                break;
              }
            }
            tok->Release();
          }
        }
        en->Release();
      }
      CoTaskMemFree(defId);
    }
    cat->Release();
    return (*ppToken) ? S_OK : static_cast<HRESULT>(0x8004503Au);
  }
  HRESULT STDMETHODCALLTYPE Speak(
      const wchar_t* pwcs, DWORD dwFlags, ULONG* pulStreamNumber) override {
    const bool purge = ((dwFlags & kSpfPurgeBeforeSpeak) != 0u);
    if (!pwcs) {
      if (purge) {
        EnterCriticalSection(&cs_);
        queue_.purgeAll();
        if (sessionOpen_) {
          winedxca_submit_packet(DXCA_CMD_VOICE_STOP, voiceId_, nullptr, 0u, 1, nullptr);
        }
        if (completeEvent_) SetEvent(completeEvent_);
        LeaveCriticalSection(&cs_);
        return S_OK;
      }
      return E_POINTER;
    }

    std::string utf8 = wideToUtf8(pwcs);
    if ((dwFlags & kSpfIsFilename) != 0u) {
      std::FILE* fp = _wfopen(pwcs, L"rb");
      std::string fileText;
      if (fp) {
        char buf[1024];
        while (true) {
          const size_t n = std::fread(buf, 1u, sizeof(buf), fp);
          if (n == 0u) break;
          fileText.append(buf, n);
          if (fileText.size() > 256u * 1024u) break;
        }
        std::fclose(fp);
      }
      utf8 = std::move(fileText);
    }

    EnterCriticalSection(&cs_);
    SapiParseContext ctx{};
    ctx.baseRate = rate_;
    ctx.basePitch = 0;
    ctx.baseVolume = volume_;
    std::vector<SapiSegment> segs = parseSapiMarkup(utf8, dwFlags, ctx);
    if (purge && sessionOpen_) {
      winedxca_submit_packet(DXCA_CMD_VOICE_STOP, voiceId_, nullptr, 0u, 1, nullptr);
    }
    const uint32_t streamNo = queue_.enqueue(std::move(segs), selectedVoiceUtf8_, purge);
    if (completeEvent_) ResetEvent(completeEvent_);
    if (pulStreamNumber) *pulStreamNumber = streamNo;
    const ULONG syncTimeout = syncSpeakTimeoutMs_;
    LeaveCriticalSection(&cs_);

    if (workEvent_) SetEvent(workEvent_);
    if ((dwFlags & kSpfAsync) == 0u) {
      (void)WaitUntilDone(syncTimeout);
    }
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE SpeakStream(
      IStream* pStream, DWORD dwFlags, ULONG* pulStreamNumber) override {
    if (!pStream) return E_INVALIDARG;
    std::vector<uint8_t> bytes;
    uint8_t chunk[4096];
    while (bytes.size() < 4u * 1024u * 1024u) {
      ULONG got = 0u;
      const HRESULT hr = pStream->Read(chunk, sizeof(chunk), &got);
      if (got > 0u) {
        bytes.insert(bytes.end(), chunk, chunk + got);
      }
      if (FAILED(hr) || got == 0u) break;
    }

    if (bytes.size() >= 12u && std::memcmp(bytes.data(), "RIFF", 4u) == 0 &&
        std::memcmp(bytes.data() + 8u, "WAVE", 4u) == 0) {
      uint16_t wavTag = 1u;
      uint16_t wavCh = 1u;
      uint32_t wavRate = 22050u;
      uint16_t wavBits = 16u;
      size_t dataOff = 0u;
      size_t dataLen = 0u;
      uint64_t pos = 12u;
      while (pos + 8u <= bytes.size()) {
        uint32_t csz = 0u;
        std::memcpy(&csz, bytes.data() + pos + 4u, 4u);
        const auto step = dxca::protocol::stepRiffChunk(bytes.size(), pos, csz);
        if (!step.valid) {
          break;
        }
        if (std::memcmp(bytes.data() + pos, "fmt ", 4u) == 0 && step.bodyLen >= 16u) {
          std::memcpy(&wavTag, bytes.data() + step.bodyStart + 0u, 2u);
          std::memcpy(&wavCh, bytes.data() + step.bodyStart + 2u, 2u);
          std::memcpy(&wavRate, bytes.data() + step.bodyStart + 4u, 4u);
          std::memcpy(&wavBits, bytes.data() + step.bodyStart + 14u, 2u);
        } else if (std::memcmp(bytes.data() + pos, "data", 4u) == 0) {
          dataOff = static_cast<size_t>(step.bodyStart);
          dataLen = static_cast<size_t>(step.bodyLen);
        }
        pos = step.nextPos;
      }
      if (dataLen > 0u) {
        const uint32_t ch = std::clamp<uint32_t>(wavCh, 1u, 2u);
        const uint32_t sr = std::clamp<uint32_t>(wavRate, 8000u, 192000u);
        uint32_t dxcaFmt = (ch >= 2u) ? DXCA_FMT_STEREO16 : DXCA_FMT_MONO16;
        uint32_t bpf = ch * 2u;
        if (wavTag == 3u && wavBits == 32u) {
          dxcaFmt = (ch >= 2u) ? DXCA_FMT_STEREO_F32 : DXCA_FMT_MONO_F32;
          bpf = ch * 4u;
        } else if (wavBits == 8u) {
          dxcaFmt = (ch >= 2u) ? DXCA_FMT_STEREO8 : DXCA_FMT_MONO8;
          bpf = ch;
        }
        ULONG syncTimeout = INFINITE;
        EnterCriticalSection(&cs_);
        const bool purge = ((dwFlags & kSpfPurgeBeforeSpeak) != 0u);
        if (purge && sessionOpen_ && voiceId_ != 0u) {
          winedxca_submit_packet(DXCA_CMD_VOICE_STOP, voiceId_, nullptr, 0u, 1, nullptr);
        }
        if (completeEvent_) ResetEvent(completeEvent_);
        SapiSegment wavSeg{};
        wavSeg.volume = volume_;
        const uint32_t streamNo = queue_.enqueue({wavSeg}, selectedVoiceUtf8_, purge);
        {
          QueuedUtterance wavItem{};
          wavItem.streamNumber = streamNo;
          wavItem.generation = queue_.generation();
          wavItem.isRawWav = true;
          wavItem.rawWavDxcaFmt = dxcaFmt;
          wavItem.rawWavSampleRate = sr;
          wavItem.rawWavBpf = bpf;
          wavItem.rawWavBytes.assign(bytes.data() + dataOff, bytes.data() + dataOff + dataLen);
          rawWavQueue_[streamNo] = std::move(wavItem);
        }
        syncTimeout = syncSpeakTimeoutMs_;
        if (pulStreamNumber) *pulStreamNumber = streamNo;
        LeaveCriticalSection(&cs_);

        if (workEvent_) SetEvent(workEvent_);
        if ((dwFlags & kSpfAsync) == 0u) {
          (void)WaitUntilDone(syncTimeout);
        }
        return S_OK;
      }
    }

    // Otherwise treat stream bytes as UTF-8 text.
    const std::string text(reinterpret_cast<const char*>(bytes.data()), bytes.size());
    const std::wstring wtext = utf8ToWide(text);
    return Speak(wtext.c_str(), dwFlags, pulStreamNumber);
  }
  HRESULT STDMETHODCALLTYPE GetStatus(
      SpVoiceStatusWin32* pStatus, wchar_t** ppszLastBookmark) override {
    if (ppszLastBookmark) *ppszLastBookmark = nullptr;
    if (!pStatus) return E_POINTER;
    EnterCriticalSection(&cs_);
    std::memset(pStatus, 0, sizeof(*pStatus));
    pStatus->ulCurrentStream = queue_.currentStream();
    pStatus->ulLastStreamQueued = queue_.lastStreamQueued();
    pStatus->hrLastResult = lastResult_;
    pStatus->dwRunningState =
        (pauseCount_ > 0u && queue_.runningState() == 2u) ? 0u : queue_.runningState();
    LeaveCriticalSection(&cs_);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE Skip(
      const wchar_t*, LONG, ULONG* pulNumSkipped) override {
    if (pulNumSkipped) *pulNumSkipped = 0u;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE SetPriority(int ePriority) override {
    priority_ = ePriority;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetPriority(int* pePriority) override {
    if (!pePriority) return E_POINTER;
    *pePriority = priority_;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE SetAlertBoundary(int eBoundary) override {
    alertBoundary_ = eBoundary;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetAlertBoundary(int* peBoundary) override {
    if (!peBoundary) return E_POINTER;
    *peBoundary = alertBoundary_;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE SetRate(LONG RateAdjust) override {
    EnterCriticalSection(&cs_);
    rate_ = std::clamp<int32_t>(RateAdjust, -10, 10);
    LeaveCriticalSection(&cs_);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetRate(LONG* pRateAdjust) override {
    if (!pRateAdjust) return E_POINTER;
    EnterCriticalSection(&cs_);
    *pRateAdjust = rate_;
    LeaveCriticalSection(&cs_);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE SetVolume(USHORT usVolume) override {
    EnterCriticalSection(&cs_);
    volume_ = std::min<uint32_t>(usVolume, 100u);
    LeaveCriticalSection(&cs_);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetVolume(USHORT* pusVolume) override {
    if (!pusVolume) return E_POINTER;
    EnterCriticalSection(&cs_);
    *pusVolume = static_cast<USHORT>(volume_);
    LeaveCriticalSection(&cs_);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE WaitUntilDone(ULONG msTimeout) override {
    if (!completeEvent_) return E_FAIL;
    const DWORD rc = WaitForSingleObject(completeEvent_, msTimeout);
    if (rc == WAIT_OBJECT_0) {
      return S_OK;
    }
    return S_FALSE;
  }
  HRESULT STDMETHODCALLTYPE SetSyncSpeakTimeout(ULONG msTimeout) override {
    EnterCriticalSection(&cs_);
    syncSpeakTimeoutMs_ = msTimeout;
    LeaveCriticalSection(&cs_);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetSyncSpeakTimeout(ULONG* pmsTimeout) override {
    if (!pmsTimeout) return E_POINTER;
    EnterCriticalSection(&cs_);
    *pmsTimeout = syncSpeakTimeoutMs_;
    LeaveCriticalSection(&cs_);
    return S_OK;
  }
  HANDLE STDMETHODCALLTYPE SpeakCompleteEvent() override { return completeEvent_; }
  HRESULT STDMETHODCALLTYPE IsUISupported(
      const wchar_t*, void*, ULONG, BOOL* pfSupported) override {
    if (!pfSupported) return E_POINTER;
    *pfSupported = FALSE;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE DisplayUI(
      HWND, const wchar_t*, const wchar_t*, void*, ULONG) override {
    return E_NOTIMPL;
  }

 private:
  bool ensureSessionLocked() {
    if (sessionOpen_) return true;
    sessionOpen_ = (winedxca_session_open() != 0);
    return sessionOpen_;
  }

  uint32_t allocBufferIdLocked() {
    const uint32_t id = bufferSliceBase_ + (bufferCursor_ % kSapiBuffersPerVoice);
    ++bufferCursor_;
    return id;
  }

  struct PendingNotify {
    void(WINAPI* fn)(WPARAM, LPARAM) = nullptr;
    WPARAM fnW = 0u;
    LPARAM fnL = 0;
    void* iface = nullptr;
    WPARAM ifW = 0u;
    LPARAM ifL = 0;
  };

  PendingNotify pushEventLocked(uint16_t eventId, uint32_t streamNum) {
    PendingNotify out{};
    const ULONGLONG mask = (1ull << eventId);
    if ((queuedInterest_ & mask) != 0ull) {
      SpEventWin32 ev{};
      ev.eEventId = eventId;
      ev.ulStreamNum = streamNum;
      if (events_.size() < 256u) {
        events_.push_back(ev);
      }
    }
    if ((eventInterest_ & mask) != 0ull) {
      if (notifyEvent_) {
        SetEvent(notifyEvent_);
      }
      if (notifyHwnd_) {
        PostMessageW(notifyHwnd_, notifyMsg_, notifyWParam_, notifyLParam_);
      }
      out.fn = notifyFn_;
      out.fnW = notifyCbWParam_;
      out.fnL = notifyCbLParam_;
      out.iface = notifyIf_;
      out.ifW = notifyIfWParam_;
      out.ifL = notifyIfLParam_;
    }
    return out;
  }

  static void dispatchPendingNotify(const PendingNotify& pn) {
    if (pn.fn) {
      pn.fn(pn.fnW, pn.fnL);
    }
    if (pn.iface) {
      struct MinSpNotifyCb {
        virtual HRESULT STDMETHODCALLTYPE NotifyCallback(WPARAM, LPARAM) = 0;
      };
      (void)static_cast<MinSpNotifyCb*>(pn.iface)->NotifyCallback(pn.ifW, pn.ifL);
    }
  }

  static DWORD WINAPI workerEntry(LPVOID param) {
    static_cast<SpVoice*>(param)->workerLoop();
    return 0u;
  }

  void workerLoop() {
    std::vector<uint8_t> pcmBuf(4u * 1024u * 1024u);
    while (true) {
      QueuedUtterance utt{};
      QueuedUtterance rawWav{};
      bool hasRawWav = false;
      bool hasItem = false;
      bool stopNow = false;
      PendingNotify startNotify{};
      EnterCriticalSection(&cs_);
      if (shutdown_) {
        stopNow = true;
      } else if (pauseCount_ == 0u && queue_.popNext(utt)) {
        hasItem = true;
        auto wit = rawWavQueue_.find(utt.streamNumber);
        if (wit != rawWavQueue_.end()) {
          rawWav = std::move(wit->second);
          rawWavQueue_.erase(wit);
          hasRawWav = true;
        }
        startNotify = pushEventLocked(kSpeiStartInputStream, utt.streamNumber);
      } else if (queue_.isIdle() && completeEvent_) {
        SetEvent(completeEvent_);
      }
      LeaveCriticalSection(&cs_);
      if (hasItem) {
        dispatchPendingNotify(startNotify);
      }

      if (stopNow) {
        break;
      }
      if (!hasItem) {
        WaitForSingleObject(workEvent_, 25u);
        continue;
      }

      HRESULT uttHr = S_OK;
      if (hasRawWav && !rawWav.rawWavBytes.empty()) {
        const uint32_t sr = rawWav.rawWavSampleRate;
        const uint32_t fmt = rawWav.rawWavDxcaFmt;
        const uint32_t frameBytes = std::max<uint32_t>(rawWav.rawWavBpf, 1u);
        const uint32_t durationMs = std::clamp<uint32_t>(
            static_cast<uint32_t>((static_cast<uint64_t>(rawWav.rawWavBytes.size()) * 1000ull) /
                                  (static_cast<uint64_t>(sr) * frameBytes)),
            30u, 30000u);
        EnterCriticalSection(&cs_);
        const bool abortPlay = shutdown_ || (queue_.generation() != utt.generation);
        bool playStarted = false;
        if (!abortPlay && voiceId_ != 0u && bufferSliceBase_ != 0u && ensureSessionLocked()) {
          const uint32_t bid = allocBufferIdLocked();
          winedxca_submit_packet(DXCA_CMD_VOICE_CREATE, voiceId_, nullptr, 0u, 1, nullptr);
          if (winedxca_upload_buffer_sync(bid, fmt, sr, rawWav.rawWavBytes.data(),
                                          static_cast<uint32_t>(rawWav.rawWavBytes.size()))) {
            DxcaCmdVoiceBufferPayload vb{bid, 0u};
            winedxca_submit_packet(DXCA_CMD_VOICE_SET_BUFFER, voiceId_, &vb, sizeof(vb), 0, nullptr);
            DxcaCmdVoiceParamsPayload vp{};
            vp.gain = std::clamp(static_cast<float>(volume_) * 0.01f, 0.0f, 1.0f);
            vp.pitch = 1.0f;
            vp.looping = 0u;
            vp.sourceRelative = 1u;
            vp.paramMask = DXCA_VPARAM_GAIN | DXCA_VPARAM_PITCH | DXCA_VPARAM_LOOPING |
                           DXCA_VPARAM_SOURCE_REL;
            winedxca_submit_packet(DXCA_CMD_VOICE_SET_PARAMS, voiceId_, &vp, sizeof(vp), 0, nullptr);
            winedxca_submit_packet(DXCA_CMD_VOICE_PLAY, voiceId_, nullptr, 0u, 1, nullptr);
            winedxca_flush_sync();
            playStarted = true;
          }
        }
        LeaveCriticalSection(&cs_);
        if (playStarted) {
          DWORD lastTick = GetTickCount();
          DWORD activeElapsedMs = 0u;
          const DWORD deadlineMs = durationMs + 500u;
          bool sawPlaying = false;
          while (true) {
            EnterCriticalSection(&cs_);
            const bool stopWait = shutdown_ || (queue_.generation() != utt.generation);
            const bool isPaused = (pauseCount_ > 0u);
            LeaveCriticalSection(&cs_);
            if (stopWait) break;
            const DWORD nowTick = GetTickCount();
            if (!isPaused) activeElapsedMs += (nowTick - lastTick);
            lastTick = nowTick;
            if (!isPaused) {
              const DxcaSharedCursorSlot* slot = winedxca_get_cursor_slot(voiceId_);
              if (slot) {
                (void)__atomic_load_n(&slot->completedRenderEpoch, __ATOMIC_ACQUIRE);
                const uint32_t st = __atomic_load_n(&slot->voiceState, __ATOMIC_RELAXED);
                if (st == DXCA_VOICE_PLAYING) sawPlaying = true;
                else if (st == DXCA_VOICE_STOPPED && sawPlaying) break;
              }
              if (activeElapsedMs >= deadlineMs) break;
            }
            Sleep(15u);
          }
        }
      } else for (const auto& seg : utt.segments) {
        EnterCriticalSection(&cs_);
        const bool aborted = shutdown_ || (queue_.generation() != utt.generation);
        IStream* outStream = outputStream_;
        if (outStream) outStream->AddRef();
        LeaveCriticalSection(&cs_);
        if (aborted) {
          if (outStream) outStream->Release();
          break;
        }

        if (seg.isSilence) {
          if (outStream) {
            const size_t silentSamples = (static_cast<size_t>(seg.silenceMs) * 22050u) / 1000u;
            std::vector<int16_t> zeros(silentSamples, 0);
            ULONG written = 0u;
            (void)outStream->Write(zeros.data(),
                                   static_cast<ULONG>(zeros.size() * sizeof(int16_t)), &written);
            outStream->Release();
          } else {
            const DWORD chunks = std::max<DWORD>(1u, seg.silenceMs / 25u);
            for (DWORD c = 0u; c < chunks;) {
              EnterCriticalSection(&cs_);
              const bool abortSil = shutdown_ || (queue_.generation() != utt.generation);
              const bool silPaused = (pauseCount_ > 0u);
              LeaveCriticalSection(&cs_);
              if (abortSil) break;
              Sleep(25u);
              if (!silPaused) ++c;
            }
          }
          continue;
        }

        DxcaTtsCommandDesc cmd{};
        cmd.action = DXCA_TTS_ACT_SYNTHESIZE;
        cmd.flags = 0x4u;  // Use configured ttsBackend.
        cmd.rate = seg.rate;
        cmd.pitch = seg.pitch;
        cmd.volume = seg.volume;
        cmd.peTextAddr = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(seg.textUtf8.data()));
        cmd.textBytes = static_cast<uint32_t>(seg.textUtf8.size());
        if (!utt.voiceNameOrId.empty()) {
          cmd.peVoiceAddr =
              static_cast<uint64_t>(reinterpret_cast<uintptr_t>(utt.voiceNameOrId.data()));
          cmd.voiceBytes = static_cast<uint32_t>(utt.voiceNameOrId.size());
        }
        cmd.peOutAddr = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(pcmBuf.data()));
        cmd.outCapacityBytes = static_cast<uint32_t>(pcmBuf.size());

        int32_t synthOk = winedxca_tts_command(&cmd);
        if (!synthOk && cmd.outBytes > pcmBuf.size() && cmd.outBytes <= 32u * 1024u * 1024u) {
          pcmBuf.resize(cmd.outBytes);
          cmd.peOutAddr = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(pcmBuf.data()));
          cmd.outCapacityBytes = static_cast<uint32_t>(pcmBuf.size());
          synthOk = winedxca_tts_command(&cmd);
        }

        if (!synthOk || cmd.outBytes == 0u) {
          if (outStream) outStream->Release();
          uttHr = E_FAIL;
          continue;
        }

        if (outStream) {
          ULONG written = 0u;
          const HRESULT whr = outStream->Write(pcmBuf.data(), cmd.outBytes, &written);
          outStream->Release();
          if (FAILED(whr)) uttHr = whr;
          continue;
        }

        // Speaker playback via MixerRt voice slot.
        const uint32_t sr = (cmd.outSampleRate >= 8000u) ? cmd.outSampleRate : 22050u;
        const uint32_t fmt = (cmd.outChannels >= 2u) ? DXCA_FMT_STEREO16 : DXCA_FMT_MONO16;
        const uint32_t frameBytes = (cmd.outChannels >= 2u) ? 4u : 2u;
        const uint32_t durationMs = std::clamp<uint32_t>(
            static_cast<uint32_t>((static_cast<uint64_t>(cmd.outBytes) * 1000ull) /
                                  (static_cast<uint64_t>(sr) * frameBytes)),
            30u, 30000u);

        while (true) {
          EnterCriticalSection(&cs_);
          const bool pauseWait = !shutdown_ && (queue_.generation() == utt.generation) &&
                                 (pauseCount_ > 0u);
          LeaveCriticalSection(&cs_);
          if (!pauseWait) break;
          Sleep(15u);
        }

        EnterCriticalSection(&cs_);
        const bool abortPlay = shutdown_ || (queue_.generation() != utt.generation);
        bool playStarted = false;
        if (!abortPlay && voiceId_ != 0u && bufferSliceBase_ != 0u && ensureSessionLocked()) {
          const uint32_t bid = allocBufferIdLocked();
          winedxca_submit_packet(DXCA_CMD_VOICE_CREATE, voiceId_, nullptr, 0u, 1, nullptr);
          if (winedxca_upload_buffer_sync(bid, fmt, sr, pcmBuf.data(), cmd.outBytes)) {
            DxcaCmdVoiceBufferPayload vb{bid, 0u};
            winedxca_submit_packet(DXCA_CMD_VOICE_SET_BUFFER, voiceId_, &vb, sizeof(vb), 0, nullptr);
            DxcaCmdVoiceParamsPayload vp{};
            float ttsGain = 1.0f;
            if (const DxcaRuntimeConfig* cfg = winedxca_get_config()) {
              if (cfg->ttsGainCentiDb != 0) {
                ttsGain = std::clamp(
                    std::pow(10.0f, static_cast<float>(cfg->ttsGainCentiDb) / 2000.0f),
                    0.001f, 4.0f);
              }
            }
            vp.gain = ttsGain;
            vp.pitch = 1.0f;
            vp.looping = 0u;
            vp.sourceRelative = 1u;
            vp.paramMask = DXCA_VPARAM_GAIN | DXCA_VPARAM_PITCH | DXCA_VPARAM_LOOPING |
                           DXCA_VPARAM_SOURCE_REL;
            winedxca_submit_packet(DXCA_CMD_VOICE_SET_PARAMS, voiceId_, &vp, sizeof(vp), 0, nullptr);
            winedxca_submit_packet(DXCA_CMD_VOICE_PLAY, voiceId_, nullptr, 0u, 1, nullptr);
            winedxca_flush_sync();
            playStarted = true;
          }
        }
        LeaveCriticalSection(&cs_);

        if (playStarted) {
          DWORD lastTick = GetTickCount();
          DWORD activeElapsedMs = 0u;
          const DWORD deadlineMs = durationMs + 500u;
          bool sawPlaying = false;
          while (true) {
            EnterCriticalSection(&cs_);
            const bool stopWait = shutdown_ || (queue_.generation() != utt.generation);
            const bool isPaused = (pauseCount_ > 0u);
            LeaveCriticalSection(&cs_);
            if (stopWait) {
              break;
            }
            const DWORD nowTick = GetTickCount();
            if (!isPaused) {
              activeElapsedMs += (nowTick - lastTick);
            }
            lastTick = nowTick;
            if (!isPaused) {
              const DxcaSharedCursorSlot* slot = winedxca_get_cursor_slot(voiceId_);
              if (slot) {
                (void)__atomic_load_n(&slot->completedRenderEpoch, __ATOMIC_ACQUIRE);
                const uint32_t st = __atomic_load_n(&slot->voiceState, __ATOMIC_RELAXED);
                if (st == DXCA_VOICE_PLAYING) {
                  sawPlaying = true;
                } else if (st == DXCA_VOICE_STOPPED && sawPlaying) {
                  break;
                }
              }
              if (activeElapsedMs >= deadlineMs) {
                break;
              }
            }
            Sleep(15u);
          }
        }
      }

      PendingNotify endNotify{};
      EnterCriticalSection(&cs_);
      lastResult_ = uttHr;
      queue_.finishCurrent(utt.streamNumber);
      endNotify = pushEventLocked(kSpeiEndInputStream, utt.streamNumber);
      if (queue_.isIdle() && completeEvent_) {
        SetEvent(completeEvent_);
      }
      LeaveCriticalSection(&cs_);
      dispatchPendingNotify(endNotify);
    }
  }

  std::atomic<LONG> ref_{1};
  CRITICAL_SECTION cs_;
  SapiQueueState queue_{};
  int32_t rate_ = 0;
  uint32_t volume_ = 100u;
  int priority_ = 0;
  int alertBoundary_ = 0;
  ULONG syncSpeakTimeoutMs_ = 10000u;
  HRESULT lastResult_ = S_OK;
  ULONGLONG eventInterest_ = 0ull;
  ULONGLONG queuedInterest_ = 0ull;
  std::vector<SpEventWin32> events_;
  std::map<uint32_t, QueuedUtterance> rawWavQueue_;

  std::string selectedVoiceUtf8_;
  ISpObjectTokenCom* selectedVoiceToken_ = nullptr;
  IStream* outputStream_ = nullptr;
  IUnknown* outputToken_ = nullptr;

  bool sessionOpen_ = false;
  uint32_t voiceSlotIdx_ = 0u;
  bool ownsVoiceSlot_ = false;
  uint32_t voiceId_ = kSapiVoiceBase;
  uint32_t bufferSliceBase_ = kSapiBufferBase;
  uint32_t bufferCursor_ = 0u;
  uint32_t pauseCount_ = 0u;
  bool shutdown_ = false;

  HANDLE completeEvent_ = nullptr;
  HANDLE notifyEvent_ = nullptr;
  HWND notifyHwnd_ = nullptr;
  UINT notifyMsg_ = 0u;
  WPARAM notifyWParam_ = 0u;
  LPARAM notifyLParam_ = 0;
  void(WINAPI* notifyFn_)(WPARAM, LPARAM) = nullptr;
  WPARAM notifyCbWParam_ = 0u;
  LPARAM notifyCbLParam_ = 0;
  void* notifyIf_ = nullptr;
  WPARAM notifyIfWParam_ = 0u;
  LPARAM notifyIfLParam_ = 0;
  HANDLE workEvent_ = nullptr;
  HANDLE workerThread_ = nullptr;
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

HRESULT STDMETHODCALLTYPE SpObjectToken::CreateInstance(
    IUnknown* pUnkOuter, DWORD, REFIID riid, void** ppvObject) {
  if (!ppvObject) return E_POINTER;
  *ppvObject = nullptr;
  if (pUnkOuter) return CLASS_E_NOAGGREGATION;
  if (IsEqualGUID(riid, kIidISpVoice) || IsEqualGUID(riid, kIidISpEventSource) ||
      IsEqualGUID(riid, kIidISpNotifySource) || IsEqualGUID(riid, IID_IUnknown)) {
    auto* v = new (std::nothrow) SpVoice();
    if (!v) return E_OUTOFMEMORY;
    v->SetVoice(static_cast<ISpObjectTokenCom*>(this));
    const HRESULT hr = v->QueryInterface(riid, ppvObject);
    v->Release();
    return hr;
  }
  return E_NOINTERFACE;
}

// ============================================================================
// COM Class Factory & Registry Exports
// ============================================================================

enum class SapiClassKind {
  Voice,
  Category,
  Token,
  EnumTokens,
  DataKey,
};

class SapiClassFactory final : public IClassFactory {
 public:
  explicit SapiClassFactory(SapiClassKind kind) : kind_(kind) {
    gActiveObjects.fetch_add(1, std::memory_order_relaxed);
  }
  ~SapiClassFactory() { gActiveObjects.fetch_sub(1, std::memory_order_relaxed); }

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    *ppv = nullptr;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IClassFactory)) {
      *ppv = static_cast<IClassFactory*>(this);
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
    if (next == 0) delete this;
    return static_cast<ULONG>(next);
  }

  HRESULT STDMETHODCALLTYPE CreateInstance(
      IUnknown* pUnkOuter, REFIID riid, void** ppvObject) override {
    if (!ppvObject) return E_POINTER;
    *ppvObject = nullptr;
    if (pUnkOuter) return CLASS_E_NOAGGREGATION;
    switch (kind_) {
      case SapiClassKind::Voice: {
        auto* obj = new (std::nothrow) SpVoice();
        if (!obj) return E_OUTOFMEMORY;
        const HRESULT hr = obj->QueryInterface(riid, ppvObject);
        obj->Release();
        return hr;
      }
      case SapiClassKind::Category: {
        auto* obj = new (std::nothrow) SpObjectTokenCategory();
        if (!obj) return E_OUTOFMEMORY;
        const HRESULT hr = obj->QueryInterface(riid, ppvObject);
        obj->Release();
        return hr;
      }
      case SapiClassKind::Token: {
        auto* obj = new (std::nothrow) SpObjectToken();
        if (!obj) return E_OUTOFMEMORY;
        const HRESULT hr = obj->QueryInterface(riid, ppvObject);
        obj->Release();
        return hr;
      }
      case SapiClassKind::EnumTokens: {
        auto* obj = new (std::nothrow) EnumSpObjectTokens({});
        if (!obj) return E_OUTOFMEMORY;
        const HRESULT hr = obj->QueryInterface(riid, ppvObject);
        obj->Release();
        return hr;
      }
      case SapiClassKind::DataKey: {
        auto* obj = new (std::nothrow) SpDataKey();
        if (!obj) return E_OUTOFMEMORY;
        const HRESULT hr = obj->QueryInterface(riid, ppvObject);
        obj->Release();
        return hr;
      }
    }
    return E_FAIL;
  }
  HRESULT STDMETHODCALLTYPE LockServer(BOOL fLock) override {
    if (fLock) {
      gActiveObjects.fetch_add(1, std::memory_order_relaxed);
    } else {
      gActiveObjects.fetch_sub(1, std::memory_order_relaxed);
    }
    return S_OK;
  }

 private:
  std::atomic<LONG> ref_{1};
  SapiClassKind kind_;
};

void registerSapiClsid(const GUID& clsid, const wchar_t* desc, const wchar_t* dllPath) {
  wchar_t clsidSub[96]{};
  wchar_t inprocSub[128]{};
  dxca::pe::makeClsidSubkeyW(clsid, nullptr, clsidSub, 96u);
  dxca::pe::makeClsidSubkeyW(clsid, L"\\InprocServer32", inprocSub, 128u);
  (void)dxca::pe::writeRegSzW(HKEY_CLASSES_ROOT, clsidSub, nullptr, desc);
  (void)dxca::pe::writeRegSzW(HKEY_CLASSES_ROOT, inprocSub, nullptr, dllPath);
  (void)dxca::pe::writeRegSzW(HKEY_CLASSES_ROOT, inprocSub, L"ThreadingModel", L"Both");
}

void unregisterSapiClsid(const GUID& clsid) {
  wchar_t inprocSub[128]{};
  wchar_t clsidSub[96]{};
  dxca::pe::makeClsidSubkeyW(clsid, L"\\InprocServer32", inprocSub, 128u);
  dxca::pe::makeClsidSubkeyW(clsid, nullptr, clsidSub, 96u);
  (void)RegDeleteKeyW(HKEY_CLASSES_ROOT, inprocSub);
  (void)RegDeleteKeyW(HKEY_CLASSES_ROOT, clsidSub);
}

}  // namespace

extern "C" {

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID) {
  if (reason == DLL_PROCESS_ATTACH) {
    gModuleHandle = instance;
    DisableThreadLibraryCalls(instance);
  }
  return TRUE;
}

HRESULT WINAPI DllCanUnloadNow(void) {
  return (gActiveObjects.load(std::memory_order_acquire) == 0) ? S_OK : S_FALSE;
}

HRESULT WINAPI DllGetClassObject(REFCLSID rclsid, REFIID riid, void** ppv) {
  if (!ppv) return E_POINTER;
  *ppv = nullptr;
  SapiClassKind kind;
  if (IsEqualGUID(rclsid, kClsidSpVoice)) {
    kind = SapiClassKind::Voice;
  } else if (IsEqualGUID(rclsid, kClsidSpObjectTokenCategory)) {
    kind = SapiClassKind::Category;
  } else if (IsEqualGUID(rclsid, kClsidSpObjectToken)) {
    kind = SapiClassKind::Token;
  } else if (IsEqualGUID(rclsid, kClsidSpObjectTokenEnum)) {
    kind = SapiClassKind::EnumTokens;
  } else if (IsEqualGUID(rclsid, kClsidSpDataKey)) {
    kind = SapiClassKind::DataKey;
  } else {
    return CLASS_E_CLASSNOTAVAILABLE;
  }
  auto* factory = new (std::nothrow) SapiClassFactory(kind);
  if (!factory) return E_OUTOFMEMORY;
  const HRESULT hr = factory->QueryInterface(riid, ppv);
  factory->Release();
  return hr;
}

HRESULT WINAPI DllRegisterServer(void) {
  wchar_t dllPath[MAX_PATH]{};
  if (!GetModuleFileNameW(gModuleHandle, dllPath, MAX_PATH)) {
    std::wcscpy(dllPath, L"sapi.dll");
  }
  registerSapiClsid(kClsidSpVoice, L"DXCA SAPI SpVoice", dllPath);
  registerSapiClsid(kClsidSpObjectTokenCategory, L"DXCA SAPI SpObjectTokenCategory", dllPath);
  registerSapiClsid(kClsidSpObjectToken, L"DXCA SAPI SpObjectToken", dllPath);
  registerSapiClsid(kClsidSpObjectTokenEnum, L"DXCA SAPI SpObjectTokenEnum", dllPath);
  registerSapiClsid(kClsidSpDataKey, L"DXCA SAPI SpDataKey", dllPath);
  return S_OK;
}

HRESULT WINAPI DllUnregisterServer(void) {
  unregisterSapiClsid(kClsidSpVoice);
  unregisterSapiClsid(kClsidSpObjectTokenCategory);
  unregisterSapiClsid(kClsidSpObjectToken);
  unregisterSapiClsid(kClsidSpObjectTokenEnum);
  unregisterSapiClsid(kClsidSpDataKey);
  return S_OK;
}

}  // extern "C"
