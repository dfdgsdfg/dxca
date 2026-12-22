// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mmsystem.h>
#include <objbase.h>

#include "dxca/audio_c.h"
#include "generated/id_space.generated.hpp"
#include "dxca/id_space.h"
#include "protocol/wire_validate.hpp"
#include "dxca/shared_planes.h"
#include "pe_com_reg.hpp"
#include "sapi_core.hpp"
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

namespace dxca::sapi::com {

using namespace dxca::sapi;

inline constexpr uint32_t kSapiVoiceBase = DXCA_SAPI_VOICE_BASE;
inline constexpr uint32_t kSapiVoiceCount = DXCA_SAPI_VOICE_COUNT;
inline constexpr uint32_t kSapiBufferBase = DXCA_SAPI_BUFFER_BASE;
inline constexpr uint32_t kSapiBuffersPerVoice = DXCA_SAPI_BUFFER_COUNT / DXCA_SAPI_VOICE_COUNT;
static_assert(kSapiBuffersPerVoice >= 1u &&
                  kSapiVoiceCount * kSapiBuffersPerVoice <= DXCA_SAPI_BUFFER_COUNT,
              "SAPI per-voice buffer slices must fit within DXCA_SAPI_BUFFER_COUNT");

struct SapiVoicePool {
  std::mutex mu;
  std::array<bool, kSapiVoiceCount> inUse{};
};

SapiVoicePool& globalSapiVoicePool();
void releaseSapiVoiceSlot(uint32_t slotIdx, bool owned) noexcept;

// Exact CLSIDs from Windows / Wine SAPI 5.4 ABI.
inline constexpr GUID kClsidSpVoice = {
    0x96749377u, 0x3391u, 0x11d2u, {0x9eu, 0xe3u, 0x00u, 0xc0u, 0x4fu, 0x79u, 0x73u, 0x96u}};
inline constexpr GUID kClsidSpObjectTokenCategory = {
    0xa910187fu, 0x0c7au, 0x45acu, {0x92u, 0xccu, 0x59u, 0xedu, 0xafu, 0xb7u, 0x7bu, 0x53u}};
inline constexpr GUID kClsidSpObjectToken = {
    0xef411752u, 0x3736u, 0x4cb4u, {0x9cu, 0x8cu, 0x8eu, 0xf4u, 0xccu, 0xb5u, 0x8eu, 0xfeu}};
inline constexpr GUID kClsidSpObjectTokenEnum = {
    0x3918d75fu, 0x0acbu, 0x41f2u, {0xb7u, 0x33u, 0x92u, 0xaau, 0x15u, 0xbcu, 0xecu, 0xf6u}};
inline constexpr GUID kClsidSpDataKey = {
    0xd9f6ee60u, 0x58c9u, 0x458bu, {0x88u, 0xe1u, 0x2fu, 0x90u, 0x8fu, 0xd7u, 0xf8u, 0x7cu}};

// Exact IIDs from Windows / Wine SAPI 5.4 ABI.
inline constexpr GUID kIidISpNotifySource = {
    0x5eff4aefu, 0x8487u, 0x11d2u, {0x96u, 0x1cu, 0x00u, 0xc0u, 0x4fu, 0x8eu, 0xe6u, 0x28u}};
inline constexpr GUID kIidISpEventSource = {
    0xbe7a9cceu, 0x5f9eu, 0x11d2u, {0x96u, 0x0fu, 0x00u, 0xc0u, 0x4fu, 0x8eu, 0xe6u, 0x28u}};
inline constexpr GUID kIidISpVoice = {
    0x6c44df74u, 0x72b9u, 0x4992u, {0xa1u, 0xecu, 0xefu, 0x99u, 0x6eu, 0x04u, 0x22u, 0xd4u}};
inline constexpr GUID kIidISpDataKey = {
    0x14056581u, 0xe16cu, 0x11d2u, {0xbbu, 0x90u, 0x00u, 0xc0u, 0x4fu, 0x8eu, 0xe6u, 0xc0u}};
inline constexpr GUID kIidISpObjectTokenCategory = {
    0x2d3d3845u, 0x39afu, 0x4850u, {0xbbu, 0xf9u, 0x40u, 0xb4u, 0x97u, 0x80u, 0x01u, 0x1du}};
inline constexpr GUID kIidISpObjectToken = {
    0x14056589u, 0xe16cu, 0x11d2u, {0xbbu, 0x90u, 0x00u, 0xc0u, 0x4fu, 0x8eu, 0xe6u, 0xc0u}};
inline constexpr GUID kIidIEnumSpObjectTokens = {
    0x06b64f9eu, 0x7fdau, 0x11d2u, {0xb4u, 0xf2u, 0x00u, 0xc0u, 0x4fu, 0x79u, 0x73u, 0x96u}};
inline constexpr GUID kIidISpStreamFormat = {
    0xbed530beu, 0x2606u, 0x4f4du, {0xa1u, 0xc0u, 0x54u, 0xc5u, 0xcdu, 0xa5u, 0x56u, 0x6fu}};

extern std::atomic<LONG> gActiveObjects;

std::string wideToUtf8(const wchar_t* ws);
std::wstring utf8ToWide(std::string_view utf8);
wchar_t* dupCoTaskW(const std::wstring& s);
std::wstring toLowerW(std::wstring s);
std::wstring languageHexFromBcp47(std::string_view lang);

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
  virtual HRESULT STDMETHODCALLTYPE SetNotifyWindowMessage(HWND hWnd, UINT Msg, WPARAM wParam,
                                                           LPARAM lParam) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetNotifyCallbackFunction(void* pfnCallback, WPARAM wParam,
                                                              LPARAM lParam) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetNotifyCallbackInterface(void* pSpCallback, WPARAM wParam,
                                                               LPARAM lParam) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetNotifyWin32Event() = 0;
  virtual HRESULT STDMETHODCALLTYPE WaitForNotifyEvent(DWORD dwMilliseconds) = 0;
  virtual HANDLE STDMETHODCALLTYPE GetNotifyEventHandle() = 0;
};

struct ISpEventSourceCom : public ISpNotifySourceCom {
  virtual HRESULT STDMETHODCALLTYPE SetInterest(ULONGLONG ullEventInterest,
                                                ULONGLONG ullQueuedInterest) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetEvents(ULONG ulCount, SpEventWin32* pEventArray,
                                              ULONG* pulFetched) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetInfo(void* pInfo) = 0;
};

struct ISpVoiceCom : public ISpEventSourceCom {
  virtual HRESULT STDMETHODCALLTYPE SetOutput(IUnknown* pUnkOutput, BOOL fAllowFormatChanges) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetOutputObjectToken(void** ppObjectToken) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetOutputStream(void** ppStream) = 0;
  virtual HRESULT STDMETHODCALLTYPE Pause() = 0;
  virtual HRESULT STDMETHODCALLTYPE Resume() = 0;
  virtual HRESULT STDMETHODCALLTYPE SetVoice(void* pToken) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetVoice(void** ppToken) = 0;
  virtual HRESULT STDMETHODCALLTYPE Speak(const wchar_t* pwcs, DWORD dwFlags,
                                          ULONG* pulStreamNumber) = 0;
  virtual HRESULT STDMETHODCALLTYPE SpeakStream(IStream* pStream, DWORD dwFlags,
                                                ULONG* pulStreamNumber) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetStatus(SpVoiceStatusWin32* pStatus,
                                              wchar_t** ppszLastBookmark) = 0;
  virtual HRESULT STDMETHODCALLTYPE Skip(const wchar_t* pItemType, LONG lNumItems,
                                         ULONG* pulNumSkipped) = 0;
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
  virtual HRESULT STDMETHODCALLTYPE IsUISupported(const wchar_t* pszTypeOfUI, void* pvExtraData,
                                                  ULONG cbExtraData, BOOL* pfSupported) = 0;
  virtual HRESULT STDMETHODCALLTYPE DisplayUI(HWND hwndParent, const wchar_t* pszTitle,
                                              const wchar_t* pszTypeOfUI, void* pvExtraData,
                                              ULONG cbExtraData) = 0;
};

struct ISpDataKeyCom : public IUnknown {
  virtual HRESULT STDMETHODCALLTYPE SetData(const wchar_t* pszValueName, ULONG cbData,
                                            const BYTE* pData) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetData(const wchar_t* pszValueName, ULONG* pcbData,
                                            BYTE* pData) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetStringValue(const wchar_t* pszValueName,
                                                   const wchar_t* pszValue) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetStringValue(const wchar_t* pszValueName,
                                                   wchar_t** ppszValue) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetDWORD(const wchar_t* pszValueName, DWORD dwValue) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetDWORD(const wchar_t* pszValueName, DWORD* pdwValue) = 0;
  virtual HRESULT STDMETHODCALLTYPE OpenKey(const wchar_t* pszSubKeyName, void** ppSubKey) = 0;
  virtual HRESULT STDMETHODCALLTYPE CreateKey(const wchar_t* pszSubKey, void** ppSubKey) = 0;
  virtual HRESULT STDMETHODCALLTYPE DeleteKey(const wchar_t* pszSubKey) = 0;
  virtual HRESULT STDMETHODCALLTYPE DeleteValue(const wchar_t* pszValueName) = 0;
  virtual HRESULT STDMETHODCALLTYPE EnumKeys(ULONG Index, wchar_t** ppszSubKeyName) = 0;
  virtual HRESULT STDMETHODCALLTYPE EnumValues(ULONG Index, wchar_t** ppszValueName) = 0;
};

struct ISpObjectTokenCategoryCom : public ISpDataKeyCom {
  virtual HRESULT STDMETHODCALLTYPE SetId(const wchar_t* pszCategoryId, BOOL fCreateIfNotExist) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetId(wchar_t** ppszCoMemCategoryId) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetDataKey(int spdkl, void** ppDataKey) = 0;
  virtual HRESULT STDMETHODCALLTYPE EnumTokens(const wchar_t* pszReqAttribs,
                                               const wchar_t* pszOptAttribs, void** ppEnum) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetDefaultTokenId(const wchar_t* pszTokenId) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetDefaultTokenId(wchar_t** ppszTokenId) = 0;
};

struct ISpObjectTokenCom : public ISpDataKeyCom {
  virtual HRESULT STDMETHODCALLTYPE SetId(const wchar_t* pszCategoryId, const wchar_t* pszTokenId,
                                          BOOL fCreateIfNotExist) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetId(wchar_t** ppszCoMemTokenId) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetCategory(void** ppTokenCategory) = 0;
  virtual HRESULT STDMETHODCALLTYPE CreateInstance(IUnknown* pUnkOuter, DWORD dwClsContext,
                                                   REFIID riid, void** ppvObject) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetStorageFileName(REFCLSID clsidCaller,
                                                       const wchar_t* pszValueName,
                                                       const wchar_t* pszFileNameSpecifier,
                                                       ULONG nFolder, wchar_t** ppszFilePath) = 0;
  virtual HRESULT STDMETHODCALLTYPE RemoveStorageFileName(REFCLSID clsidCaller,
                                                          const wchar_t* pszKeyName,
                                                          BOOL fDeleteFile) = 0;
  virtual HRESULT STDMETHODCALLTYPE Remove(const CLSID* pclsidCaller) = 0;
  virtual HRESULT STDMETHODCALLTYPE IsUISupported(const wchar_t* pszTypeOfUI, void* pvExtraData,
                                                  ULONG cbExtraData, IUnknown* pUnkObject,
                                                  BOOL* pfSupported) = 0;
  virtual HRESULT STDMETHODCALLTYPE DisplayUI(HWND hwndParent, const wchar_t* pszTitle,
                                              const wchar_t* pszTypeOfUI, void* pvExtraData,
                                              ULONG cbExtraData, IUnknown* pUnkObject) = 0;
  virtual HRESULT STDMETHODCALLTYPE MatchesAttributes(const wchar_t* pszAttributes,
                                                      BOOL* pfMatches) = 0;
};

struct IEnumSpObjectTokensCom : public IUnknown {
  virtual HRESULT STDMETHODCALLTYPE Next(ULONG celt, void** pelt, ULONG* pceltFetched) = 0;
  virtual HRESULT STDMETHODCALLTYPE Skip(ULONG celt) = 0;
  virtual HRESULT STDMETHODCALLTYPE Reset() = 0;
  virtual HRESULT STDMETHODCALLTYPE Clone(void** ppEnum) = 0;
  virtual HRESULT STDMETHODCALLTYPE Item(ULONG Index, void** ppToken) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetCount(ULONG* pCount) = 0;
};

struct ISpStreamFormatCom : public IStream {
  virtual HRESULT STDMETHODCALLTYPE GetFormat(GUID* pguidFormatId,
                                              WAVEFORMATEX** ppCoMemWaveFormatEx) = 0;
};

class SpVoice;
class SpObjectTokenCategory;

}  // namespace dxca::sapi::com
