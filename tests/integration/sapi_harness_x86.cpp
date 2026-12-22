// SPDX-License-Identifier: LGPL-2.1-or-later
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mmsystem.h>
#include <objbase.h>

#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

namespace {

constexpr GUID kClsidSpVoice = {
    0x96749377u, 0x3391u, 0x11d2u, {0x9eu, 0xe3u, 0x00u, 0xc0u, 0x4fu, 0x79u, 0x73u, 0x96u}};
constexpr GUID kClsidSpObjectTokenCategory = {
    0xa910187fu, 0x0c7au, 0x45acu, {0x92u, 0xccu, 0x59u, 0xedu, 0xafu, 0xb7u, 0x7bu, 0x53u}};

constexpr GUID kIidISpVoice = {
    0x6c44df74u, 0x72b9u, 0x4992u, {0xa1u, 0xecu, 0xefu, 0x99u, 0x6eu, 0x04u, 0x22u, 0xd4u}};
constexpr GUID kIidISpObjectTokenCategory = {
    0x2d3d3845u, 0x39afu, 0x4850u, {0xbbu, 0xf9u, 0x40u, 0xb4u, 0x97u, 0x80u, 0x01u, 0x1du}};
constexpr GUID kIidISpObjectToken = {
    0x14056589u, 0xe16cu, 0x11d2u, {0xbbu, 0x90u, 0x00u, 0xc0u, 0x4fu, 0x8eu, 0xe6u, 0xc0u}};
constexpr GUID kIidIEnumSpObjectTokens = {
    0x06b64f9eu, 0x7fdau, 0x11d2u, {0xb4u, 0xf2u, 0x00u, 0xc0u, 0x4fu, 0x79u, 0x73u, 0x96u}};
constexpr GUID kIidISpStreamFormat = {
    0xbed530beu, 0x2606u, 0x4f4du, {0xa1u, 0xc0u, 0x54u, 0xc5u, 0xcdu, 0xa5u, 0x56u, 0x6fu}};
constexpr GUID kSpdfidWaveFormatEx = {
    0xc31adbaeu, 0x527fu, 0x4ff5u, {0xa2u, 0x30u, 0xf6u, 0x2bu, 0xb6u, 0x1fu, 0xf7u, 0x0cu}};

constexpr DWORD kSpfDefault = 0u;
constexpr DWORD kSpfAsync = 1u << 0;
constexpr DWORD kSpfPurgeBeforeSpeak = 1u << 1;
constexpr DWORD kSpfIsXml = 1u << 3;
constexpr DWORD kSprsDone = 1u << 0;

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

struct ISpNotifySource : public IUnknown {
  virtual HRESULT STDMETHODCALLTYPE SetNotifySink(void*) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetNotifyWindowMessage(HWND, UINT, WPARAM, LPARAM) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetNotifyCallbackFunction(void*, WPARAM, LPARAM) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetNotifyCallbackInterface(void*, WPARAM, LPARAM) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetNotifyWin32Event() = 0;
  virtual HRESULT STDMETHODCALLTYPE WaitForNotifyEvent(DWORD) = 0;
  virtual HANDLE STDMETHODCALLTYPE GetNotifyEventHandle() = 0;
};

struct ISpEventSource : public ISpNotifySource {
  virtual HRESULT STDMETHODCALLTYPE SetInterest(ULONGLONG, ULONGLONG) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetEvents(ULONG, void*, ULONG*) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetInfo(void*) = 0;
};

struct ISpVoice : public ISpEventSource {
  virtual HRESULT STDMETHODCALLTYPE SetOutput(IUnknown*, BOOL) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetOutputObjectToken(void**) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetOutputStream(void**) = 0;
  virtual HRESULT STDMETHODCALLTYPE Pause() = 0;
  virtual HRESULT STDMETHODCALLTYPE Resume() = 0;
  virtual HRESULT STDMETHODCALLTYPE SetVoice(void*) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetVoice(void**) = 0;
  virtual HRESULT STDMETHODCALLTYPE Speak(const wchar_t*, DWORD, ULONG*) = 0;
  virtual HRESULT STDMETHODCALLTYPE SpeakStream(IStream*, DWORD, ULONG*) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetStatus(SpVoiceStatusWin32*, wchar_t**) = 0;
  virtual HRESULT STDMETHODCALLTYPE Skip(const wchar_t*, LONG, ULONG*) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetPriority(int) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetPriority(int*) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetAlertBoundary(int) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetAlertBoundary(int*) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetRate(LONG) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetRate(LONG*) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetVolume(USHORT) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetVolume(USHORT*) = 0;
  virtual HRESULT STDMETHODCALLTYPE WaitUntilDone(ULONG) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetSyncSpeakTimeout(ULONG) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetSyncSpeakTimeout(ULONG*) = 0;
  virtual HANDLE STDMETHODCALLTYPE SpeakCompleteEvent() = 0;
  virtual HRESULT STDMETHODCALLTYPE IsUISupported(const wchar_t*, void*, ULONG, BOOL*) = 0;
  virtual HRESULT STDMETHODCALLTYPE DisplayUI(HWND, const wchar_t*, const wchar_t*, void*,
                                              ULONG) = 0;
};

struct ISpDataKey : public IUnknown {
  virtual HRESULT STDMETHODCALLTYPE SetData(const wchar_t*, ULONG, const BYTE*) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetData(const wchar_t*, ULONG*, BYTE*) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetStringValue(const wchar_t*, const wchar_t*) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetStringValue(const wchar_t*, wchar_t**) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetDWORD(const wchar_t*, DWORD) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetDWORD(const wchar_t*, DWORD*) = 0;
  virtual HRESULT STDMETHODCALLTYPE OpenKey(const wchar_t*, void**) = 0;
  virtual HRESULT STDMETHODCALLTYPE CreateKey(const wchar_t*, void**) = 0;
  virtual HRESULT STDMETHODCALLTYPE DeleteKey(const wchar_t*) = 0;
  virtual HRESULT STDMETHODCALLTYPE DeleteValue(const wchar_t*) = 0;
  virtual HRESULT STDMETHODCALLTYPE EnumKeys(ULONG, wchar_t**) = 0;
  virtual HRESULT STDMETHODCALLTYPE EnumValues(ULONG, wchar_t**) = 0;
};

struct ISpObjectTokenCategory : public ISpDataKey {
  virtual HRESULT STDMETHODCALLTYPE SetId(const wchar_t*, BOOL) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetId(wchar_t**) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetDataKey(int, void**) = 0;
  virtual HRESULT STDMETHODCALLTYPE EnumTokens(const wchar_t*, const wchar_t*, void**) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetDefaultTokenId(const wchar_t*) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetDefaultTokenId(wchar_t**) = 0;
};

struct ISpObjectToken : public ISpDataKey {
  virtual HRESULT STDMETHODCALLTYPE SetId(const wchar_t*, const wchar_t*, BOOL) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetId(wchar_t**) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetCategory(void**) = 0;
  virtual HRESULT STDMETHODCALLTYPE CreateInstance(IUnknown*, DWORD, REFIID, void**) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetStorageFileName(REFCLSID, const wchar_t*, const wchar_t*,
                                                       ULONG, wchar_t**) = 0;
  virtual HRESULT STDMETHODCALLTYPE RemoveStorageFileName(REFCLSID, const wchar_t*, BOOL) = 0;
  virtual HRESULT STDMETHODCALLTYPE Remove(const CLSID*) = 0;
  virtual HRESULT STDMETHODCALLTYPE IsUISupported(const wchar_t*, void*, ULONG, IUnknown*,
                                                  BOOL*) = 0;
  virtual HRESULT STDMETHODCALLTYPE DisplayUI(HWND, const wchar_t*, const wchar_t*, void*, ULONG,
                                              IUnknown*) = 0;
  virtual HRESULT STDMETHODCALLTYPE MatchesAttributes(const wchar_t*, BOOL*) = 0;
};

struct IEnumSpObjectTokens : public IUnknown {
  virtual HRESULT STDMETHODCALLTYPE Next(ULONG, void**, ULONG*) = 0;
  virtual HRESULT STDMETHODCALLTYPE Skip(ULONG) = 0;
  virtual HRESULT STDMETHODCALLTYPE Reset() = 0;
  virtual HRESULT STDMETHODCALLTYPE Clone(void**) = 0;
  virtual HRESULT STDMETHODCALLTYPE Item(ULONG, void**) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetCount(ULONG*) = 0;
};

struct ISpStreamFormat : public IStream {
  virtual HRESULT STDMETHODCALLTYPE GetFormat(GUID*, WAVEFORMATEX**) = 0;
};

class MemorySpStream final : public ISpStreamFormat {
public:
  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    *ppv = nullptr;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IStream) ||
        IsEqualGUID(riid, IID_ISequentialStream) || IsEqualGUID(riid, kIidISpStreamFormat)) {
      *ppv = static_cast<ISpStreamFormat*>(this);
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
  HRESULT STDMETHODCALLTYPE Read(void*, ULONG, ULONG* pcbRead) override {
    if (pcbRead) *pcbRead = 0u;
    return S_FALSE;
  }
  HRESULT STDMETHODCALLTYPE Write(const void* pv, ULONG cb, ULONG* pcbWritten) override {
    if (pv && cb > 0u) {
      const auto* b = static_cast<const uint8_t*>(pv);
      bytes_.insert(bytes_.end(), b, b + cb);
    }
    if (pcbWritten) *pcbWritten = cb;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE Seek(LARGE_INTEGER, DWORD, ULARGE_INTEGER*) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE SetSize(ULARGE_INTEGER) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE CopyTo(IStream*, ULARGE_INTEGER, ULARGE_INTEGER*,
                                   ULARGE_INTEGER*) override {
    return E_NOTIMPL;
  }
  HRESULT STDMETHODCALLTYPE Commit(DWORD) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE Revert() override { return E_NOTIMPL; }
  HRESULT STDMETHODCALLTYPE LockRegion(ULARGE_INTEGER, ULARGE_INTEGER, DWORD) override {
    return E_NOTIMPL;
  }
  HRESULT STDMETHODCALLTYPE UnlockRegion(ULARGE_INTEGER, ULARGE_INTEGER, DWORD) override {
    return E_NOTIMPL;
  }
  HRESULT STDMETHODCALLTYPE Stat(STATSTG*, DWORD) override { return E_NOTIMPL; }
  HRESULT STDMETHODCALLTYPE Clone(IStream**) override { return E_NOTIMPL; }
  HRESULT STDMETHODCALLTYPE GetFormat(GUID* pguid, WAVEFORMATEX** ppWf) override {
    if (!pguid || !ppWf) return E_POINTER;
    *pguid = kSpdfidWaveFormatEx;
    auto* wf = static_cast<WAVEFORMATEX*>(CoTaskMemAlloc(sizeof(WAVEFORMATEX)));
    if (!wf) return E_OUTOFMEMORY;
    wf->wFormatTag = WAVE_FORMAT_PCM;
    wf->nChannels = 1u;
    wf->nSamplesPerSec = 22050u;
    wf->wBitsPerSample = 16u;
    wf->nBlockAlign = 2u;
    wf->nAvgBytesPerSec = 44100u;
    wf->cbSize = 0u;
    *ppWf = wf;
    return S_OK;
  }

  const std::vector<uint8_t>& bytes() const noexcept { return bytes_; }

private:
  std::atomic<LONG> ref_{1};
  std::vector<uint8_t> bytes_;
};

using DllGetClassObjectFn = HRESULT(WINAPI*)(REFCLSID, REFIID, void**);

HRESULT createSapiClass(HMODULE mod, REFCLSID clsid, REFIID iid, void** ppv) {
  HRESULT hr = CoCreateInstance(clsid, nullptr, CLSCTX_INPROC_SERVER, iid, ppv);
  if (SUCCEEDED(hr)) {
    return hr;
  }
  auto getClassObj = reinterpret_cast<DllGetClassObjectFn>(
      reinterpret_cast<void*>(GetProcAddress(mod, "DllGetClassObject")));
  if (!getClassObj) {
    return E_FAIL;
  }
  IClassFactory* cf = nullptr;
  hr = getClassObj(clsid, IID_IClassFactory, reinterpret_cast<void**>(&cf));
  if (FAILED(hr) || !cf) {
    return hr;
  }
  hr = cf->CreateInstance(nullptr, iid, ppv);
  cf->Release();
  return hr;
}

bool check(bool cond, const char* msg) {
  if (!cond) {
    std::fprintf(stderr, "[sapi-harness] FAIL: %s\n", msg);
    return false;
  }
  return true;
}

}  // namespace

int main() {
  if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) {
    std::fprintf(stderr, "[sapi-harness] CoInitializeEx failed\n");
    return 1;
  }

  HMODULE sapiMod = LoadLibraryW(L"C:\\windows\\system32\\Speech\\Common\\sapi.dll");
  if (!sapiMod) {
    sapiMod = LoadLibraryW(L"sapi.dll");
  }
  if (!check(sapiMod != nullptr, "LoadLibraryW(Speech\\Common\\sapi.dll / sapi.dll)")) {
    CoUninitialize();
    return 1;
  }

  using RegFn = HRESULT(WINAPI*)();
  auto regServer = reinterpret_cast<RegFn>(
      reinterpret_cast<void*>(GetProcAddress(sapiMod, "DllRegisterServer")));
  if (!check(regServer != nullptr && SUCCEEDED(regServer()), "DllRegisterServer(sapi.dll)")) {
    FreeLibrary(sapiMod);
    CoUninitialize();
    return 1;
  }

  // 1. Enumerate voices via ISpObjectTokenCategory -> IEnumSpObjectTokens -> ISpObjectToken.
  ISpObjectTokenCategory* cat = nullptr;
  HRESULT hr = CoCreateInstance(kClsidSpObjectTokenCategory, nullptr, CLSCTX_INPROC_SERVER,
                                kIidISpObjectTokenCategory, reinterpret_cast<void**>(&cat));
  if (!check(SUCCEEDED(hr) && cat != nullptr, "CoCreateInstance(CLSID_SpObjectTokenCategory)")) {
    hr = createSapiClass(sapiMod, kClsidSpObjectTokenCategory, kIidISpObjectTokenCategory,
                         reinterpret_cast<void**>(&cat));
  }
  if (!check(SUCCEEDED(hr) && cat != nullptr, "create CLSID_SpObjectTokenCategory")) {
    return 1;
  }
  hr = cat->SetId(L"HKEY_LOCAL_MACHINE\\SOFTWARE\\Microsoft\\Speech\\Voices", FALSE);
  if (!check(SUCCEEDED(hr), "ISpObjectTokenCategory::SetId")) {
    return 1;
  }
  void* enumRaw = nullptr;
  hr = cat->EnumTokens(nullptr, nullptr, &enumRaw);
  if (!check(SUCCEEDED(hr) && enumRaw != nullptr, "ISpObjectTokenCategory::EnumTokens")) {
    return 1;
  }
  auto* en = static_cast<IEnumSpObjectTokens*>(enumRaw);
  IEnumSpObjectTokens* enQi = nullptr;
  if (!check(
          SUCCEEDED(en->QueryInterface(kIidIEnumSpObjectTokens, reinterpret_cast<void**>(&enQi))) &&
              enQi != nullptr,
          "QueryInterface(IID_IEnumSpObjectTokens)")) {
    return 1;
  }
  enQi->Release();

  ULONG count = 0u;
  hr = en->GetCount(&count);
  if (!check(SUCCEEDED(hr) && count > 0u, "IEnumSpObjectTokens::GetCount > 0")) {
    return 1;
  }

  void* firstTokRaw = nullptr;
  ULONG fetched = 0u;
  hr = en->Next(1u, &firstTokRaw, &fetched);
  if (!check(SUCCEEDED(hr) && fetched == 1u && firstTokRaw != nullptr,
             "IEnumSpObjectTokens::Next")) {
    return 1;
  }
  auto* firstTok = static_cast<ISpObjectToken*>(firstTokRaw);
  ISpObjectToken* tokQi = nullptr;
  if (!check(SUCCEEDED(
                 firstTok->QueryInterface(kIidISpObjectToken, reinterpret_cast<void**>(&tokQi))) &&
                 tokQi != nullptr,
             "QueryInterface(IID_ISpObjectToken)")) {
    return 1;
  }
  tokQi->Release();
  wchar_t* tokName = nullptr;
  wchar_t* tokId = nullptr;
  (void)firstTok->GetStringValue(L"Name", &tokName);
  (void)firstTok->GetId(&tokId);
  std::printf("[sapi-harness] voices=%lu first=%ls id=%ls\n", static_cast<unsigned long>(count),
              tokName ? tokName : L"(null)", tokId ? tokId : L"(null)");
  if (tokName) CoTaskMemFree(tokName);
  if (tokId) CoTaskMemFree(tokId);

  // 2. Create ISpVoice via CoCreateInstance, verify Rate/Volume/SetVoice.
  ISpVoice* voice = nullptr;
  hr = CoCreateInstance(kClsidSpVoice, nullptr, CLSCTX_INPROC_SERVER, kIidISpVoice,
                        reinterpret_cast<void**>(&voice));
  if (!check(SUCCEEDED(hr) && voice != nullptr, "CoCreateInstance(CLSID_SpVoice)")) {
    hr = createSapiClass(sapiMod, kClsidSpVoice, kIidISpVoice, reinterpret_cast<void**>(&voice));
  }
  if (!check(SUCCEEDED(hr) && voice != nullptr, "create CLSID_SpVoice")) {
    return 1;
  }
  std::printf("[sapi-harness] CoCreateInstance(CLSID_SpVoice + SpObjectTokenCategory) ok\n");
  voice->SetRate(2);
  LONG gotRate = -99;
  voice->GetRate(&gotRate);
  voice->SetVolume(90u);
  USHORT gotVol = 0u;
  voice->GetVolume(&gotVol);
  if (!check(gotRate == 2 && gotVol == 90u, "SetRate/GetRate and SetVolume/GetVolume")) {
    return 1;
  }

  // 3. Offline SetOutput capture test verifying actual rendered PCM bytes.
  auto* memStream = new MemorySpStream();
  hr = voice->SetOutput(static_cast<ISpStreamFormat*>(memStream), FALSE);
  if (!check(SUCCEEDED(hr), "ISpVoice::SetOutput(MemorySpStream)")) {
    return 1;
  }
  ULONG streamNo = 0u;
  hr = voice->Speak(L"Stream capture test", kSpfDefault, &streamNo);
  if (!check(SUCCEEDED(hr) && memStream->bytes().size() > 2000u,
             "Speak to SetOutput stream writes > 2000 PCM bytes")) {
    return 1;
  }
  double sumSq = 0.0;
  const size_t nSamp = memStream->bytes().size() / 2u;
  for (size_t i = 0u; i < nSamp; ++i) {
    int16_t s = 0;
    std::memcpy(&s, memStream->bytes().data() + i * 2u, 2u);
    const double n = static_cast<double>(s) / 32768.0;
    sumSq += n * n;
  }
  const double streamRms = std::sqrt(sumSq / static_cast<double>(nSamp));
  if (!check(streamRms > 0.005, "captured TTS stream is non-silent")) {
    return 1;
  }

  // 4. Switch back to live speaker output through MixerRt + AUHAL + WAV tap.
  hr = voice->SetOutput(nullptr, TRUE);
  if (!check(SUCCEEDED(hr), "ISpVoice::SetOutput(nullptr)")) {
    return 1;
  }
  hr = voice->Speak(L"<rate absspeed=\"2\">DXCA voice test <silence msec=\"80\"/> ready</rate>",
                    kSpfIsXml, &streamNo);
  if (!check(SUCCEEDED(hr), "Sync XML Speak on speaker output")) {
    return 1;
  }

  // 5. Async + Pause/Resume + SPF_PURGEBEFORESPEAK + WaitUntilDone + GetStatus.
  hr = voice->Speak(L"Async queue entry to be purged immediately", kSpfAsync, &streamNo);
  if (!check(SUCCEEDED(hr), "SPF_ASYNC Speak")) {
    return 1;
  }
  hr = voice->Pause();
  if (!check(SUCCEEDED(hr), "ISpVoice::Pause")) {
    return 1;
  }
  hr = voice->Resume();
  if (!check(SUCCEEDED(hr), "ISpVoice::Resume")) {
    return 1;
  }
  hr = voice->Speak(L"Final line", kSpfAsync | kSpfPurgeBeforeSpeak, &streamNo);
  if (!check(SUCCEEDED(hr), "SPF_ASYNC | SPF_PURGEBEFORESPEAK")) {
    return 1;
  }
  hr = voice->WaitUntilDone(10000u);
  if (!check(hr == S_OK, "WaitUntilDone completes within timeout")) {
    return 1;
  }
  SpVoiceStatusWin32 st{};
  hr = voice->GetStatus(&st, nullptr);
  if (!check(SUCCEEDED(hr) && (st.dwRunningState & kSprsDone) != 0u,
             "GetStatus reports SPRS_DONE after WaitUntilDone")) {
    return 1;
  }

  HANDLE ev = voice->SpeakCompleteEvent();
  if (!check(ev != nullptr && WaitForSingleObject(ev, 0u) == WAIT_OBJECT_0,
             "SpeakCompleteEvent signalled")) {
    return 1;
  }

  // 6. Token storage file & UI methods (zero E_NOTIMPL).
  wchar_t* storagePath = nullptr;
  const HRESULT hrStor =
      firstTok->GetStorageFileName(GUID{}, L"testkey", L"dxca_sapi_test.dat", 0u, &storagePath);
  const bool storOk = SUCCEEDED(hrStor) && storagePath != nullptr && storagePath[0] != L'\0';
  if (storagePath) CoTaskMemFree(storagePath);
  const bool uiAndRemOk =
      SUCCEEDED(firstTok->RemoveStorageFileName(GUID{}, L"testkey", TRUE)) &&
      SUCCEEDED(firstTok->DisplayUI(nullptr, L"Title", L"Type", nullptr, 0u, nullptr)) &&
      (firstTok->DisplayUI(nullptr, L"Title", nullptr, nullptr, 0u, nullptr) == E_POINTER) &&
      SUCCEEDED(voice->DisplayUI(nullptr, L"Title", L"Type", nullptr, 0u)) &&
      (voice->DisplayUI(nullptr, L"Title", nullptr, nullptr, 0u) == E_POINTER);
  if (!check(storOk && uiAndRemOk, "ISpObjectToken storage/UI and ISpVoice::DisplayUI failed")) {
    return 1;
  }

  std::printf("[sapi-harness] PASS stream_bytes=%zu stream_rms=%.4f last_stream=%lu\n",
              memStream->bytes().size(), streamRms,
              static_cast<unsigned long>(st.ulLastStreamQueued));

  voice->Release();
  memStream->Release();
  firstTok->Release();
  en->Release();
  cat->Release();
  FreeLibrary(sapiMod);
  CoUninitialize();
  return 0;
}
