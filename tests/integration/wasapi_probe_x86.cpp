#define WIN32_LEAN_AND_MEAN
#define INITGUID

#include <windows.h>
#include <objbase.h>
#include <mmsystem.h>
#include <mmreg.h>
#include <ksmedia.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <audiopolicy.h>
#include <propsys.h>
#include <functiondiscoverykeys_devpkey.h>

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

namespace {

bool check(bool cond, const char* msg) {
  if (!cond) {
    std::fprintf(stderr, "[wasapi-probe] FAIL: %s\n", msg);
    return false;
  }
  return true;
}

class DummyNotifyClient final : public IMMNotificationClient {
 public:
  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IMMNotificationClient)) {
      *ppv = static_cast<IMMNotificationClient*>(this);
      AddRef();
      return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
  }
  ULONG STDMETHODCALLTYPE AddRef() override {
    return static_cast<ULONG>(InterlockedIncrement(&ref_));
  }
  ULONG STDMETHODCALLTYPE Release() override {
    return static_cast<ULONG>(InterlockedDecrement(&ref_));
  }
  HRESULT STDMETHODCALLTYPE OnDeviceStateChanged(LPCWSTR, DWORD) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE OnDeviceAdded(LPCWSTR) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE OnDeviceRemoved(LPCWSTR) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE OnDefaultDeviceChanged(EDataFlow, ERole, LPCWSTR) override {
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE OnPropertyValueChanged(LPCWSTR, const PROPERTYKEY) override {
    return S_OK;
  }

 private:
  LONG ref_ = 1;
};

class AsyncActivateHandler final : public IActivateAudioInterfaceCompletionHandler {
 public:
  explicit AsyncActivateHandler(HANDLE ev) : ev_(ev) {}

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) ||
        IsEqualGUID(riid, IID_IActivateAudioInterfaceCompletionHandler)) {
      *ppv = static_cast<IActivateAudioInterfaceCompletionHandler*>(this);
      AddRef();
      return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
  }
  ULONG STDMETHODCALLTYPE AddRef() override {
    return static_cast<ULONG>(InterlockedIncrement(&ref_));
  }
  ULONG STDMETHODCALLTYPE Release() override {
    return static_cast<ULONG>(InterlockedDecrement(&ref_));
  }
  HRESULT STDMETHODCALLTYPE ActivateCompleted(IActivateAudioInterfaceAsyncOperation* op) override {
    HRESULT actHr = E_FAIL;
    IUnknown* unk = nullptr;
    if (op && SUCCEEDED(op->GetActivateResult(&actHr, &unk))) {
      hr = actHr;
      if (unk) unk->Release();
    }
    completed = true;
    if (ev_) SetEvent(ev_);
    return S_OK;
  }

  bool completed = false;
  HRESULT hr = E_FAIL;

 private:
  LONG ref_ = 1;
  HANDLE ev_ = nullptr;
};

void fillSineStereo16(int16_t* dst,
                      uint32_t frames,
                      uint32_t startPhaseFrame,
                      double hz,
                      uint32_t sampleRate,
                      double amp) {
  for (uint32_t i = 0u; i < frames; ++i) {
    const double t = static_cast<double>(startPhaseFrame + i) / static_cast<double>(sampleRate);
    const int16_t s =
        static_cast<int16_t>(std::sin(2.0 * 3.14159265358979323846 * hz * t) * 32767.0 * amp);
    dst[i * 2u] = s;
    dst[i * 2u + 1u] = s;
  }
}

using FnDllGetClassObject = HRESULT(WINAPI*)(REFCLSID, REFIID, void**);
using FnActivateAsync = HRESULT(WINAPI*)(const WCHAR*,
                                         REFIID,
                                         PROPVARIANT*,
                                         IActivateAudioInterfaceCompletionHandler*,
                                         IActivateAudioInterfaceAsyncOperation**);
using FnUnixCallCount = uint64_t(__cdecl*)(void);

}  // namespace

int main() {
  SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
  HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
  if (!check(SUCCEEDED(hr) || hr == RPC_E_CHANGED_MODE, "CoInitializeEx failed")) {
    return 1;
  }

  HMODULE mmdevapiMod = LoadLibraryA("mmdevapi.dll");
  if (!check(mmdevapiMod != nullptr, "LoadLibraryA(mmdevapi.dll) failed")) {
    CoUninitialize();
    return 1;
  }

  // 1. Direct DllGetClassObject and COM CoCreateInstance check.
  auto pDllGetClassObject =
      reinterpret_cast<FnDllGetClassObject>(GetProcAddress(mmdevapiMod, "DllGetClassObject"));
  if (!check(pDllGetClassObject != nullptr, "GetProcAddress(DllGetClassObject) failed")) {
    CoUninitialize();
    return 1;
  }
  IClassFactory* factory = nullptr;
  hr = pDllGetClassObject(CLSID_MMDeviceEnumerator, IID_IClassFactory,
                          reinterpret_cast<void**>(&factory));
  if (!check(SUCCEEDED(hr) && factory != nullptr, "DllGetClassObject failed")) {
    CoUninitialize();
    return 1;
  }
  IMMDeviceEnumerator* directEnum = nullptr;
  hr = factory->CreateInstance(nullptr, IID_IMMDeviceEnumerator,
                               reinterpret_cast<void**>(&directEnum));
  factory->Release();
  if (!check(SUCCEEDED(hr) && directEnum != nullptr, "IClassFactory::CreateInstance failed")) {
    CoUninitialize();
    return 1;
  }
  directEnum->Release();

  IMMDeviceEnumerator* enumerator = nullptr;
  hr = CoCreateInstance(CLSID_MMDeviceEnumerator, nullptr, CLSCTX_INPROC_SERVER,
                        IID_IMMDeviceEnumerator, reinterpret_cast<void**>(&enumerator));
  if (!check(SUCCEEDED(hr) && enumerator != nullptr, "CoCreateInstance(MMDeviceEnumerator) failed")) {
    CoUninitialize();
    return 1;
  }

  // 2. Notification registration & endpoint enumeration.
  DummyNotifyClient notifyClient;
  if (!check(SUCCEEDED(enumerator->RegisterEndpointNotificationCallback(&notifyClient)),
             "RegisterEndpointNotificationCallback failed")) {
    return 1;
  }

  IMMDeviceCollection* colAll = nullptr;
  UINT countAll = 0u;
  if (!check(SUCCEEDED(enumerator->EnumAudioEndpoints(eAll, DEVICE_STATE_ACTIVE, &colAll)) &&
                 colAll != nullptr && SUCCEEDED(colAll->GetCount(&countAll)) && countAll >= 2u,
             "EnumAudioEndpoints(eAll) failed")) {
    return 1;
  }
  colAll->Release();

  IMMDevice* renderDev = nullptr;
  if (!check(SUCCEEDED(enumerator->GetDefaultAudioEndpoint(eRender, eConsole, &renderDev)) &&
                 renderDev != nullptr,
             "GetDefaultAudioEndpoint(eRender) failed")) {
    return 1;
  }

  LPWSTR devId = nullptr;
  DWORD devState = 0u;
  EDataFlow devFlow = eAll;
  IMMEndpoint* ep = nullptr;
  IPropertyStore* propStore = nullptr;
  PROPVARIANT pvName{};
  if (!check(SUCCEEDED(renderDev->GetId(&devId)) && devId != nullptr && devId[0] != L'\0',
             "IMMDevice::GetId failed") ||
      !check(SUCCEEDED(renderDev->GetState(&devState)) && devState == DEVICE_STATE_ACTIVE,
             "IMMDevice::GetState failed") ||
      !check(SUCCEEDED(renderDev->QueryInterface(IID_IMMEndpoint, reinterpret_cast<void**>(&ep))) &&
                 SUCCEEDED(ep->GetDataFlow(&devFlow)) && devFlow == eRender,
             "IMMEndpoint::GetDataFlow failed") ||
      !check(SUCCEEDED(renderDev->OpenPropertyStore(STGM_READ, &propStore)) && propStore != nullptr,
             "IMMDevice::OpenPropertyStore failed") ||
      !check(SUCCEEDED(propStore->GetValue(PKEY_Device_FriendlyName, &pvName)) &&
                 pvName.vt == VT_LPWSTR && pvName.pwszVal != nullptr,
             "IPropertyStore::GetValue(FriendlyName) failed")) {
    return 1;
  }
  if (pvName.pwszVal) CoTaskMemFree(pvName.pwszVal);
  propStore->Release();
  ep->Release();

  // Verify GetDevice round-trip by endpoint ID AND canonical pointer identity.
  IMMDevice* devById = nullptr;
  if (!check(SUCCEEDED(enumerator->GetDevice(devId, &devById)) && devById == renderDev,
             "IMMDeviceEnumerator::GetDevice round-trip failed")) {
    return 1;
  }
  devById->Release();
  CoTaskMemFree(devId);

  // 3. Activate IAudioClient / IAudioClient2 / IAudioClient3 & format checks.
  IAudioClient* audioClient = nullptr;
  if (!check(SUCCEEDED(renderDev->Activate(IID_IAudioClient, CLSCTX_ALL, nullptr,
                                           reinterpret_cast<void**>(&audioClient))) &&
                 audioClient != nullptr,
             "IMMDevice::Activate(IAudioClient) failed")) {
    return 1;
  }
  IAudioClient2* client2 = nullptr;
  IAudioClient3* client3 = nullptr;
  WINBOOL offloadCap = TRUE;
  if (!check(SUCCEEDED(audioClient->QueryInterface(IID_IAudioClient2,
                                                   reinterpret_cast<void**>(&client2))) &&
                 SUCCEEDED(client2->IsOffloadCapable(AudioCategory_GameEffects, &offloadCap)) &&
                 offloadCap == FALSE,
             "IAudioClient2 checks failed") ||
      !check(SUCCEEDED(audioClient->QueryInterface(IID_IAudioClient3,
                                                   reinterpret_cast<void**>(&client3))),
             "IAudioClient3 QI failed")) {
    return 1;
  }
  client3->Release();
  client2->Release();

  WAVEFORMATEX* mixFmt = nullptr;
  REFERENCE_TIME defPer = 0;
  REFERENCE_TIME minPer = 0;
  if (!check(SUCCEEDED(audioClient->GetMixFormat(&mixFmt)) && mixFmt != nullptr &&
                 mixFmt->nChannels >= 2u && mixFmt->nSamplesPerSec >= 44100u,
             "GetMixFormat failed") ||
      !check(SUCCEEDED(audioClient->GetDevicePeriod(&defPer, &minPer)) && defPer > 0 && minPer > 0,
             "GetDevicePeriod failed")) {
    return 1;
  }
  CoTaskMemFree(mixFmt);

  // Test rate conversion (44100 Hz 16-bit stereo PCM) with EVENTCALLBACK | AUTOCONVERTPCM.
  WAVEFORMATEX pcm44{};
  pcm44.wFormatTag = WAVE_FORMAT_PCM;
  pcm44.nChannels = 2u;
  pcm44.nSamplesPerSec = 44100u;
  pcm44.wBitsPerSample = 16u;
  pcm44.nBlockAlign = 4u;
  pcm44.nAvgBytesPerSec = 44100u * 4u;
  pcm44.cbSize = 0u;

  WAVEFORMATEX* closest = nullptr;
  hr = audioClient->IsFormatSupported(AUDCLNT_SHAREMODE_SHARED, &pcm44, &closest);
  if (closest) CoTaskMemFree(closest);
  if (!check(SUCCEEDED(hr), "IsFormatSupported(SHARED, 44.1k PCM16) failed")) {
    return 1;
  }

  const DWORD initFlags = AUDCLNT_STREAMFLAGS_EVENTCALLBACK | AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM;
  hr = audioClient->Initialize(AUDCLNT_SHAREMODE_SHARED, initFlags, 400000, 100000, &pcm44, nullptr);
  if (!check(SUCCEEDED(hr), "IAudioClient::Initialize(44.1k EVENTCALLBACK) failed")) {
    return 1;
  }

  UINT32 bufferFrames = 0u;
  if (!check(SUCCEEDED(audioClient->GetBufferSize(&bufferFrames)) && bufferFrames >= 512u,
             "GetBufferSize failed")) {
    return 1;
  }

  HANDLE hEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
  if (!check(hEvent != nullptr && SUCCEEDED(audioClient->SetEventHandle(hEvent)),
             "SetEventHandle failed")) {
    return 1;
  }

  IAudioRenderClient* renderClient = nullptr;
  IAudioClock* audioClock = nullptr;
  ISimpleAudioVolume* simpleVol = nullptr;
  IAudioStreamVolume* streamVol = nullptr;
  IAudioSessionControl* sessionCtrl = nullptr;
  if (!check(SUCCEEDED(audioClient->GetService(IID_IAudioRenderClient,
                                               reinterpret_cast<void**>(&renderClient))) &&
                 SUCCEEDED(audioClient->GetService(IID_IAudioClock,
                                                   reinterpret_cast<void**>(&audioClock))) &&
                 SUCCEEDED(audioClient->GetService(IID_ISimpleAudioVolume,
                                                   reinterpret_cast<void**>(&simpleVol))) &&
                 SUCCEEDED(audioClient->GetService(IID_IAudioStreamVolume,
                                                   reinterpret_cast<void**>(&streamVol))) &&
                 SUCCEEDED(audioClient->GetService(IID_IAudioSessionControl,
                                                   reinterpret_cast<void**>(&sessionCtrl))),
             "IAudioClient::GetService failed")) {
    return 1;
  }

  // Pre-roll buffer before Start().
  BYTE* pData = nullptr;
  if (!check(SUCCEEDED(renderClient->GetBuffer(bufferFrames, &pData)) && pData != nullptr,
             "Pre-roll GetBuffer failed")) {
    return 1;
  }
  fillSineStereo16(reinterpret_cast<int16_t*>(pData), bufferFrames, 0u, 440.0, 44100u, 0.25);
  uint32_t totalPhase = bufferFrames;
  if (!check(SUCCEEDED(renderClient->ReleaseBuffer(bufferFrames, 0u)),
             "Pre-roll ReleaseBuffer failed")) {
    return 1;
  }

  UINT64 clockFreq = 0u;
  if (!check(SUCCEEDED(audioClock->GetFrequency(&clockFreq)) && clockFreq == 44100ULL * 4ULL,
             "IAudioClock::GetFrequency mismatch")) {
    return 1;
  }

  if (!check(SUCCEEDED(simpleVol->SetMasterVolume(0.85f, nullptr)) &&
                 SUCCEEDED(simpleVol->SetMute(FALSE, nullptr)),
             "ISimpleAudioVolume calls failed")) {
    return 1;
  }

  if (!check(SUCCEEDED(audioClient->Start()), "IAudioClient::Start failed")) {
    return 1;
  }

  // Event-driven playback (~300 ms, wrapping across ring multiple times).
  uint32_t chunksWritten = 0u;
  for (int iter = 0; iter < 30; ++iter) {
    const DWORD w = WaitForSingleObject(hEvent, 200u);
    if (!check(w == WAIT_OBJECT_0, "EVENTCALLBACK wait timed out")) {
      return 1;
    }
    UINT32 padding = 0u;
    if (!check(SUCCEEDED(audioClient->GetCurrentPadding(&padding)), "GetCurrentPadding failed")) {
      return 1;
    }
    const UINT32 avail = (bufferFrames > padding) ? (bufferFrames - padding) : 0u;
    if (avail > 0u) {
      BYTE* chunkPtr = nullptr;
      if (!check(SUCCEEDED(renderClient->GetBuffer(avail, &chunkPtr)) && chunkPtr != nullptr,
                 "Playback GetBuffer failed")) {
        return 1;
      }
      fillSineStereo16(reinterpret_cast<int16_t*>(chunkPtr), avail, totalPhase, 440.0, 44100u, 0.25);
      totalPhase += avail;
      if (!check(SUCCEEDED(renderClient->ReleaseBuffer(avail, 0u)), "Playback ReleaseBuffer failed")) {
        return 1;
      }
      ++chunksWritten;
    }
    if (totalPhase >= 44100u / 3u) {
      break;
    }
  }
  if (!check(chunksWritten >= 3u, "expected multiple event-driven buffer cycles")) {
    return 1;
  }

  // 4. Zero-syscall check on GetCurrentPadding & IAudioClock::GetPosition under dxca.
  HMODULE winedxcaMod = GetModuleHandleA("winedxca.dll");
  FnUnixCallCount pGetUnixCalls =
      winedxcaMod ? reinterpret_cast<FnUnixCallCount>(
                        GetProcAddress(winedxcaMod, "winedxca_get_pe_unix_call_count"))
                  : nullptr;
  const uint64_t callsBefore = pGetUnixCalls ? pGetUnixCalls() : 0u;
  UINT64 prevClockPos = 0u;
  for (int i = 0; i < 20; ++i) {
    UINT32 pad = 0u;
    UINT64 pos = 0u;
    UINT64 qpc = 0u;
    if (!check(SUCCEEDED(audioClient->GetCurrentPadding(&pad)) &&
                   SUCCEEDED(audioClock->GetPosition(&pos, &qpc)),
               "Zero-syscall padding/clock query failed")) {
      return 1;
    }
    if (!check(pos >= prevClockPos, "IAudioClock::GetPosition moved backwards")) {
      return 1;
    }
    prevClockPos = pos;
  }
  const uint64_t callsAfter = pGetUnixCalls ? pGetUnixCalls() : 0u;
  if (!check(callsAfter == callsBefore, "GetCurrentPadding/GetPosition issued unix calls!")) {
    return 1;
  }
  if (!check(prevClockPos > 0u, "IAudioClock::GetPosition did not advance during playback")) {
    return 1;
  }

  if (!check(SUCCEEDED(audioClient->Stop()) && SUCCEEDED(audioClient->Reset()),
             "Stop/Reset failed")) {
    return 1;
  }
  UINT32 postResetPad = 999u;
  if (!check(SUCCEEDED(audioClient->GetCurrentPadding(&postResetPad)) && postResetPad == 0u,
             "Reset did not clear padding to 0")) {
    return 1;
  }

  sessionCtrl->Release();
  streamVol->Release();
  simpleVol->Release();
  audioClock->Release();
  renderClient->Release();
  CloseHandle(hEvent);
  audioClient->Release();
  renderDev->Release();

  // 5. Capture endpoint & IAudioCaptureClient check.
  IMMDevice* capDev = nullptr;
  if (!check(SUCCEEDED(enumerator->GetDefaultAudioEndpoint(eCapture, eConsole, &capDev)) &&
                 capDev != nullptr,
             "GetDefaultAudioEndpoint(eCapture) failed")) {
    return 1;
  }
  IAudioClient* capClient = nullptr;
  if (!check(SUCCEEDED(capDev->Activate(IID_IAudioClient, CLSCTX_ALL, nullptr,
                                        reinterpret_cast<void**>(&capClient))) &&
                 capClient != nullptr,
             "Capture Activate failed")) {
    return 1;
  }
  if (!check(SUCCEEDED(capClient->Initialize(AUDCLNT_SHAREMODE_SHARED, 0u, 400000, 0, &pcm44,
                                             nullptr)),
             "Capture Initialize failed")) {
    return 1;
  }
  IAudioCaptureClient* capService = nullptr;
  if (!check(SUCCEEDED(capClient->GetService(IID_IAudioCaptureClient,
                                             reinterpret_cast<void**>(&capService))) &&
                 capService != nullptr,
             "Capture GetService failed")) {
    return 1;
  }
  if (!check(SUCCEEDED(capClient->Start()), "Capture Start failed")) {
    return 1;
  }
  Sleep(40u);
  UINT32 capFrames = 0u;
  (void)capService->GetNextPacketSize(&capFrames);
  BYTE* capPtr = nullptr;
  UINT32 readFrames = 0u;
  DWORD capFlags = 0u;
  HRESULT capHr = capService->GetBuffer(&capPtr, &readFrames, &capFlags, nullptr, nullptr);
  if (capHr == S_OK && readFrames > 0u) {
    if (!check(SUCCEEDED(capService->ReleaseBuffer(readFrames)), "Capture ReleaseBuffer failed")) {
      return 1;
    }
  }
  (void)capClient->Stop();
  capService->Release();
  capClient->Release();
  capDev->Release();

  // 6. ActivateAudioInterfaceAsync check.
  auto pActivateAsync = reinterpret_cast<FnActivateAsync>(
      GetProcAddress(mmdevapiMod, "ActivateAudioInterfaceAsync"));
  if (!check(pActivateAsync != nullptr, "GetProcAddress(ActivateAudioInterfaceAsync) failed")) {
    return 1;
  }
  HANDLE asyncEv = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  AsyncActivateHandler asyncHandler(asyncEv);
  IActivateAudioInterfaceAsyncOperation* asyncOp = nullptr;
  hr = pActivateAsync(L"dxca-render", IID_IAudioClient, nullptr, &asyncHandler, &asyncOp);
  if (!check(SUCCEEDED(hr) && WaitForSingleObject(asyncEv, 1000u) == WAIT_OBJECT_0 &&
                 asyncHandler.completed && SUCCEEDED(asyncHandler.hr),
             "ActivateAudioInterfaceAsync failed")) {
    return 1;
  }
  if (asyncOp) asyncOp->Release();
  CloseHandle(asyncEv);

  enumerator->UnregisterEndpointNotificationCallback(&notifyClient);
  enumerator->Release();

  // 7. WinMM waveOut* delegation check through active mmdevapi.
  if (!check(waveOutGetNumDevs() >= 1u, "waveOutGetNumDevs returned 0")) {
    return 1;
  }
  HANDLE waveEv = CreateEventW(nullptr, FALSE, FALSE, nullptr);
  HWAVEOUT hWaveOut = nullptr;
  WAVEFORMATEX waveFmt = pcm44;
  MMRESULT mmr = waveOutOpen(&hWaveOut, WAVE_MAPPER, &waveFmt,
                             reinterpret_cast<DWORD_PTR>(waveEv), 0u, CALLBACK_EVENT);
  if (!check(mmr == MMSYSERR_NOERROR && hWaveOut != nullptr, "waveOutOpen failed")) {
    return 1;
  }
  std::vector<int16_t> waveBuf0(2205u * 2u, 0);
  std::vector<int16_t> waveBuf1(2205u * 2u, 0);
  fillSineStereo16(waveBuf0.data(), 2205u, 0u, 523.25, 44100u, 0.2);
  fillSineStereo16(waveBuf1.data(), 2205u, 2205u, 523.25, 44100u, 0.2);

  WAVEHDR hdr0{};
  hdr0.lpData = reinterpret_cast<LPSTR>(waveBuf0.data());
  hdr0.dwBufferLength = static_cast<DWORD>(waveBuf0.size() * sizeof(int16_t));
  WAVEHDR hdr1{};
  hdr1.lpData = reinterpret_cast<LPSTR>(waveBuf1.data());
  hdr1.dwBufferLength = static_cast<DWORD>(waveBuf1.size() * sizeof(int16_t));

  if (!check(waveOutPrepareHeader(hWaveOut, &hdr0, sizeof(hdr0)) == MMSYSERR_NOERROR &&
                 waveOutPrepareHeader(hWaveOut, &hdr1, sizeof(hdr1)) == MMSYSERR_NOERROR &&
                 waveOutWrite(hWaveOut, &hdr0, sizeof(hdr0)) == MMSYSERR_NOERROR &&
                 waveOutWrite(hWaveOut, &hdr1, sizeof(hdr1)) == MMSYSERR_NOERROR,
             "waveOutPrepareHeader/waveOutWrite failed")) {
    return 1;
  }

  for (int spin = 0; spin < 40 && ((hdr0.dwFlags & WHDR_DONE) == 0u); ++spin) {
    WaitForSingleObject(waveEv, 50u);
  }
  MMTIME mmt{};
  mmt.wType = TIME_SAMPLES;
  if (!check((hdr0.dwFlags & WHDR_DONE) != 0u, "waveOut WOM_DONE / WHDR_DONE not signaled") ||
      !check(waveOutGetPosition(hWaveOut, &mmt, sizeof(mmt)) == MMSYSERR_NOERROR &&
                 mmt.u.sample > 0u,
             "waveOutGetPosition(TIME_SAMPLES) did not advance")) {
    return 1;
  }

  if (!check(waveOutPause(hWaveOut) == MMSYSERR_NOERROR &&
                 waveOutRestart(hWaveOut) == MMSYSERR_NOERROR &&
                 waveOutReset(hWaveOut) == MMSYSERR_NOERROR &&
                 waveOutUnprepareHeader(hWaveOut, &hdr0, sizeof(hdr0)) == MMSYSERR_NOERROR &&
                 waveOutUnprepareHeader(hWaveOut, &hdr1, sizeof(hdr1)) == MMSYSERR_NOERROR &&
                 waveOutClose(hWaveOut) == MMSYSERR_NOERROR,
             "waveOutPause/Restart/Reset/Close failed")) {
    return 1;
  }
  CloseHandle(waveEv);

  CoUninitialize();
  std::printf(
      "[wasapi-probe] PASS (44.1kHz convert + EVENTCALLBACK + 0-syscall clockPos=%llu + "
      "waveOut samples=%lu)\n",
      static_cast<unsigned long long>(prevClockPos), static_cast<unsigned long>(mmt.u.sample));
  return 0;
}
