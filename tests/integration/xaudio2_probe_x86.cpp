// SPDX-License-Identifier: LGPL-2.1-or-later
#include <windows.h>
#include <mmreg.h>
#include <objbase.h>
extern "C" {
#include <x3daudio.h>
}
#include <xaudio2.h>
#include <xaudio2fx.h>

#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

namespace {

bool check(bool cond, const char* msg) {
  if (!cond) {
    std::fprintf(stderr, "[xaudio2-probe] FAIL: %s\n", msg);
    return false;
  }
  return true;
}

void fillSineStereo16(std::vector<int16_t>& dst, uint32_t frames, double freqHz,
                      uint32_t sampleRate, double amp) {
  dst.resize(frames * 2u);
  constexpr double kTwoPi = 6.28318530717958647692;
  for (uint32_t i = 0u; i < frames; ++i) {
    const double phase = kTwoPi * freqHz * static_cast<double>(i) / static_cast<double>(sampleRate);
    const int16_t s = static_cast<int16_t>(std::lround(std::sin(phase) * amp * 32767.0));
    dst[i * 2u] = s;
    dst[i * 2u + 1u] = s;
  }
}

class ProbeVoiceCallback final : public IXAudio2VoiceCallback {
public:
  void STDMETHODCALLTYPE OnVoiceProcessingPassStart(UINT32) override {}
  void STDMETHODCALLTYPE OnVoiceProcessingPassEnd() override {}
  void STDMETHODCALLTYPE OnStreamEnd() override {
    streamEndCount.fetch_add(1, std::memory_order_acq_rel);
  }
  void STDMETHODCALLTYPE OnBufferStart(void*) override {
    startCount.fetch_add(1, std::memory_order_acq_rel);
  }
  void STDMETHODCALLTYPE OnBufferEnd(void* ctx) override {
    const uint32_t idx = endCount.fetch_add(1, std::memory_order_acq_rel);
    if (idx < 8u) {
      endedContexts[idx].store(reinterpret_cast<uintptr_t>(ctx), std::memory_order_release);
    }
  }
  void STDMETHODCALLTYPE OnLoopEnd(void*) override {}
  void STDMETHODCALLTYPE OnVoiceError(void*, HRESULT) override {
    errorCount.fetch_add(1, std::memory_order_acq_rel);
  }

  std::atomic<uint32_t> startCount{0};
  std::atomic<uint32_t> endCount{0};
  std::atomic<uint32_t> streamEndCount{0};
  std::atomic<uint32_t> errorCount{0};
  std::atomic<uintptr_t> endedContexts[8]{};
};

// Clean-room 2.7 COM interface mirror matching XAUDIO2_VER == 7 contract.
#pragma pack(push, 1)
struct XA27DeviceDetails {
  WCHAR DeviceID[256];
  WCHAR DisplayName[256];
  UINT32 Role;
  WAVEFORMATEXTENSIBLE OutputFormat;
};
struct XA27VoiceDetails {
  UINT32 CreationFlags;
  UINT32 InputChannels;
  UINT32 InputSampleRate;
};
struct XA27VoiceState {
  void* pCurrentBufferContext;
  UINT32 BuffersQueued;
  UINT64 SamplesPlayed;
};
struct IXA27Voice {
  virtual void STDMETHODCALLTYPE GetVoiceDetails(XA27VoiceDetails*) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetOutputVoices(const void*) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetEffectChain(const void*) = 0;
  virtual HRESULT STDMETHODCALLTYPE EnableEffect(UINT32, UINT32) = 0;
  virtual HRESULT STDMETHODCALLTYPE DisableEffect(UINT32, UINT32) = 0;
  virtual void STDMETHODCALLTYPE GetEffectState(UINT32, BOOL*) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetEffectParameters(UINT32, const void*, UINT32, UINT32) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetEffectParameters(UINT32, void*, UINT32) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetFilterParameters(const void*, UINT32) = 0;
  virtual void STDMETHODCALLTYPE GetFilterParameters(void*) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetOutputFilterParameters(IXA27Voice*, const void*, UINT32) = 0;
  virtual void STDMETHODCALLTYPE GetOutputFilterParameters(IXA27Voice*, void*) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetVolume(float, UINT32) = 0;
  virtual void STDMETHODCALLTYPE GetVolume(float*) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetChannelVolumes(UINT32, const float*, UINT32) = 0;
  virtual void STDMETHODCALLTYPE GetChannelVolumes(UINT32, float*) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetOutputMatrix(IXA27Voice*, UINT32, UINT32, const float*,
                                                    UINT32) = 0;
  virtual void STDMETHODCALLTYPE GetOutputMatrix(IXA27Voice*, UINT32, UINT32, float*) = 0;
  virtual void STDMETHODCALLTYPE DestroyVoice() = 0;
};
struct IXA27SourceVoice : public IXA27Voice {
  virtual HRESULT STDMETHODCALLTYPE Start(UINT32, UINT32) = 0;
  virtual HRESULT STDMETHODCALLTYPE Stop(UINT32, UINT32) = 0;
  virtual HRESULT STDMETHODCALLTYPE SubmitSourceBuffer(const XAUDIO2_BUFFER*, const void*) = 0;
  virtual HRESULT STDMETHODCALLTYPE FlushSourceBuffers() = 0;
  virtual HRESULT STDMETHODCALLTYPE Discontinuity() = 0;
  virtual HRESULT STDMETHODCALLTYPE ExitLoop(UINT32) = 0;
  virtual void STDMETHODCALLTYPE GetState(XA27VoiceState*) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetFrequencyRatio(float, UINT32) = 0;
  virtual void STDMETHODCALLTYPE GetFrequencyRatio(float*) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetSourceSampleRate(UINT32) = 0;
};
struct IXA27MasteringVoice : public IXA27Voice {};
struct IXA27 : public IUnknown {
  virtual HRESULT STDMETHODCALLTYPE GetDeviceCount(UINT32*) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetDeviceDetails(UINT32, XA27DeviceDetails*) = 0;
  virtual HRESULT STDMETHODCALLTYPE Initialize(UINT32, UINT32) = 0;
  virtual HRESULT STDMETHODCALLTYPE RegisterForCallbacks(void*) = 0;
  virtual void STDMETHODCALLTYPE UnregisterForCallbacks(void*) = 0;
  virtual HRESULT STDMETHODCALLTYPE CreateSourceVoice(IXA27SourceVoice**, const WAVEFORMATEX*,
                                                      UINT32, float, void*, const void*,
                                                      const void*) = 0;
  virtual HRESULT STDMETHODCALLTYPE CreateSubmixVoice(IXA27Voice**, UINT32, UINT32, UINT32, UINT32,
                                                      const void*, const void*) = 0;
  virtual HRESULT STDMETHODCALLTYPE CreateMasteringVoice(IXA27MasteringVoice**, UINT32, UINT32,
                                                         UINT32, UINT32, const void*) = 0;
  virtual HRESULT STDMETHODCALLTYPE StartEngine() = 0;
  virtual void STDMETHODCALLTYPE StopEngine() = 0;
  virtual HRESULT STDMETHODCALLTYPE CommitChanges(UINT32) = 0;
  virtual void STDMETHODCALLTYPE GetPerformanceData(void*) = 0;
  virtual void STDMETHODCALLTYPE SetDebugConfiguration(const void*, void*) = 0;
};
#pragma pack(pop)

using FnXAudio2Create = HRESULT(WINAPI*)(IXAudio2**, UINT32, XAUDIO2_PROCESSOR);
using FnCreateReverb = HRESULT(__stdcall*)(IUnknown**);
using FnX3dInit = HRESULT(CDECL*)(UINT32, float, X3DAUDIO_HANDLE);
using FnX3dCalc = void(CDECL*)(const X3DAUDIO_HANDLE, const X3DAUDIO_LISTENER*,
                               const X3DAUDIO_EMITTER*, UINT32, X3DAUDIO_DSP_SETTINGS*);
using FnDllRegisterServer = HRESULT(WINAPI*)(void);
using FnGetPeCalls = uint64_t(__cdecl*)(void);

}  // namespace

int main() {
  CoInitializeEx(nullptr, COINIT_MULTITHREADED);

  // 1. xaudio2_9.dll mastering + reverb submix + FIFO queued source + 0-syscall GetState.
  HMODULE mod9 = LoadLibraryA("xaudio2_9.dll");
  if (!check(mod9 != nullptr, "LoadLibraryA(xaudio2_9.dll) failed")) return 1;
  auto fnCreate9 = reinterpret_cast<FnXAudio2Create>(GetProcAddress(mod9, "XAudio2Create"));
  auto fnReverb9 = reinterpret_cast<FnCreateReverb>(GetProcAddress(mod9, "CreateAudioReverb"));
  if (!check(fnCreate9 && fnReverb9, "missing xaudio2_9 exports")) return 1;

  IXAudio2* xa9 = nullptr;
  if (!check(SUCCEEDED(fnCreate9(&xa9, 0u, XAUDIO2_DEFAULT_PROCESSOR)) && xa9 != nullptr,
             "XAudio2Create failed")) {
    return 1;
  }

  IXAudio2MasteringVoice* master9 = nullptr;
  if (!check(SUCCEEDED(xa9->CreateMasteringVoice(&master9, 2u, 48000u, 0u, nullptr, nullptr,
                                                 AudioCategory_GameEffects)) &&
                 master9 != nullptr,
             "CreateMasteringVoice(2.9) failed")) {
    return 1;
  }

  IUnknown* reverbUnk = nullptr;
  if (!check(SUCCEEDED(fnReverb9(&reverbUnk)) && reverbUnk != nullptr,
             "CreateAudioReverb failed")) {
    return 1;
  }
  XAUDIO2_EFFECT_DESCRIPTOR effDesc{};
  effDesc.pEffect = reverbUnk;
  effDesc.InitialState = TRUE;
  effDesc.OutputChannels = 2u;
  XAUDIO2_EFFECT_CHAIN effChain{1u, &effDesc};

  IXAudio2SubmixVoice* submix9 = nullptr;
  if (!check(SUCCEEDED(xa9->CreateSubmixVoice(&submix9, 2u, 48000u, 0u, 0u, nullptr, &effChain)) &&
                 submix9 != nullptr,
             "CreateSubmixVoice with reverb failed")) {
    return 1;
  }
  reverbUnk->Release();

  ProbeVoiceCallback cb;
  WAVEFORMATEX wfx{};
  wfx.wFormatTag = WAVE_FORMAT_PCM;
  wfx.nChannels = 2u;
  wfx.nSamplesPerSec = 48000u;
  wfx.wBitsPerSample = 16u;
  wfx.nBlockAlign = 4u;
  wfx.nAvgBytesPerSec = 48000u * 4u;

  XAUDIO2_SEND_DESCRIPTOR sendDesc{0u, submix9};
  XAUDIO2_VOICE_SENDS sendList{1u, &sendDesc};
  IXAudio2SourceVoice* src9 = nullptr;
  if (!check(SUCCEEDED(xa9->CreateSourceVoice(&src9, &wfx, 0u, 2.0f, &cb, &sendList, nullptr)) &&
                 src9 != nullptr,
             "CreateSourceVoice(2.9) failed")) {
    return 1;
  }

  std::vector<int16_t> sineA, sineB;
  fillSineStereo16(sineA, 4800u, 440.0, 48000u, 0.25);
  fillSineStereo16(sineB, 4800u, 660.0, 48000u, 0.25);

  XAUDIO2_BUFFER buf0{};
  buf0.AudioBytes = static_cast<UINT32>(sineA.size() * sizeof(int16_t));
  buf0.pAudioData = reinterpret_cast<const BYTE*>(sineA.data());
  buf0.pContext = reinterpret_cast<void*>(static_cast<uintptr_t>(0x101u));

  XAUDIO2_BUFFER buf1{};
  buf1.Flags = XAUDIO2_END_OF_STREAM;
  buf1.AudioBytes = static_cast<UINT32>(sineB.size() * sizeof(int16_t));
  buf1.pAudioData = reinterpret_cast<const BYTE*>(sineB.data());
  buf1.pContext = reinterpret_cast<void*>(static_cast<uintptr_t>(0x202u));

  if (!check(SUCCEEDED(src9->SubmitSourceBuffer(&buf0, nullptr)) &&
                 SUCCEEDED(src9->SubmitSourceBuffer(&buf1, nullptr)) &&
                 SUCCEEDED(src9->Start(0u, 0u)),
             "SubmitSourceBuffer / Start failed")) {
    return 1;
  }

  // Zero-syscall check for GetState when winedxca.dll is active.
  HMODULE modWinedxca = GetModuleHandleA("winedxca.dll");
  auto fnUnixCount = modWinedxca ? reinterpret_cast<FnGetPeCalls>(GetProcAddress(
                                       modWinedxca, "winedxca_get_pe_unix_call_count"))
                                 : nullptr;
  if (fnUnixCount) {
    XAUDIO2_VOICE_STATE stCheck{};
    const uint64_t callsBefore = fnUnixCount();
    for (int i = 0; i < 64; ++i) {
      src9->GetState(&stCheck, 0u);
    }
    const uint64_t callsAfter = fnUnixCount();
    if (!check(callsAfter == callsBefore, "GetState invoked unexpected wine_unix_call")) {
      return 1;
    }
    XAUDIO2_VOICE_STATE stNoSamples{};
    src9->GetState(&stNoSamples, XAUDIO2_VOICE_NOSAMPLESPLAYED);
    if (!check(stNoSamples.SamplesPlayed == 0u, "NOSAMPLESPLAYED did not return 0")) {
      return 1;
    }
  }

  uint64_t maxSamplesPlayed9 = 0u;
  for (int spin = 0; spin < 80; ++spin) {
    XAUDIO2_VOICE_STATE st{};
    src9->GetState(&st, 0u);
    if (st.SamplesPlayed > maxSamplesPlayed9) {
      maxSamplesPlayed9 = st.SamplesPlayed;
    }
    if (cb.endCount.load(std::memory_order_acquire) >= 2u &&
        cb.streamEndCount.load(std::memory_order_acquire) >= 1u) {
      break;
    }
    Sleep(15u);
  }

  if (!check(maxSamplesPlayed9 > 0u, "xaudio2_9 SamplesPlayed did not advance")) return 1;
  if (!check(
          cb.startCount.load() >= 1u && cb.endCount.load() >= 2u && cb.streamEndCount.load() >= 1u,
          "xaudio2_9 FIFO callbacks did not complete")) {
    return 1;
  }
  if (!check(cb.endedContexts[0].load() == 0x101u && cb.endedContexts[1].load() == 0x202u,
             "xaudio2_9 OnBufferEnd order not FIFO")) {
    return 1;
  }

  src9->DestroyVoice();
  submix9->DestroyVoice();
  master9->DestroyVoice();
  xa9->Release();
  FreeLibrary(mod9);

  // 2. x3daudio1_7.dll spatial matrix & Doppler test.
  HMODULE mod3d = LoadLibraryA("x3daudio1_7.dll");
  if (!check(mod3d != nullptr, "LoadLibraryA(x3daudio1_7.dll) failed")) return 1;
  auto fn3dInit = reinterpret_cast<FnX3dInit>(GetProcAddress(mod3d, "X3DAudioInitialize"));
  auto fn3dCalc = reinterpret_cast<FnX3dCalc>(GetProcAddress(mod3d, "X3DAudioCalculate"));
  if (!check(fn3dInit && fn3dCalc, "missing x3daudio1_7 exports")) return 1;

  X3DAUDIO_HANDLE x3dHandle{};
  if (!check(SUCCEEDED(fn3dInit(SPEAKER_STEREO, X3DAUDIO_SPEED_OF_SOUND, x3dHandle)),
             "X3DAudioInitialize failed")) {
    return 1;
  }
  X3DAUDIO_LISTENER listener{};
  listener.OrientFront = {0.0f, 0.0f, 1.0f};
  listener.OrientTop = {0.0f, 1.0f, 0.0f};
  X3DAUDIO_EMITTER emitter{};
  emitter.OrientFront = {0.0f, 0.0f, 1.0f};
  emitter.OrientTop = {0.0f, 1.0f, 0.0f};
  emitter.Position = {4.0f, 0.0f, 1.0f};
  emitter.Velocity = {0.0f, 0.0f, -50.0f};
  emitter.ChannelCount = 1u;
  emitter.CurveDistanceScaler = 1.0f;
  emitter.DopplerScaler = 1.0f;
  float mat[2] = {};
  float delays[2] = {};
  X3DAUDIO_DSP_SETTINGS dsp{};
  dsp.pMatrixCoefficients = mat;
  dsp.pDelayTimes = delays;
  dsp.SrcChannelCount = 1u;
  dsp.DstChannelCount = 2u;
  fn3dCalc(x3dHandle, &listener, &emitter,
           X3DAUDIO_CALCULATE_MATRIX | X3DAUDIO_CALCULATE_DELAY | X3DAUDIO_CALCULATE_DOPPLER, &dsp);
  if (!check(mat[1] > mat[0], "X3DAudioCalculate +X emitter failed right pan")) return 1;
  emitter.Position = {0.0f, 0.0f, 10.0f};
  emitter.Velocity = {0.0f, 0.0f, -60.0f};
  fn3dCalc(x3dHandle, &listener, &emitter, X3DAUDIO_CALCULATE_DOPPLER, &dsp);
  const float dopplerApproach = dsp.DopplerFactor;
  emitter.Velocity = {0.0f, 0.0f, 60.0f};
  fn3dCalc(x3dHandle, &listener, &emitter, X3DAUDIO_CALCULATE_DOPPLER, &dsp);
  if (!check(dopplerApproach > 1.05f && dsp.DopplerFactor < 0.95f, "X3DAudio Doppler mismatch")) {
    return 1;
  }
  FreeLibrary(mod3d);

  // 3. xaudio2_7.dll COM CoCreateInstance + Initialize + playback test.
  HMODULE mod7 = LoadLibraryA("xaudio2_7.dll");
  if (!check(mod7 != nullptr, "LoadLibraryA(xaudio2_7.dll) failed")) return 1;
  auto fnReg7 = reinterpret_cast<FnDllRegisterServer>(GetProcAddress(mod7, "DllRegisterServer"));
  if (fnReg7) {
    fnReg7();
  }
  static constexpr CLSID kClsidXa27 = {
      0x5a508685, 0xa254, 0x4fba, {0x9b, 0x82, 0x9a, 0x24, 0xb0, 0x03, 0x06, 0xaf}};
  static constexpr IID kIidXa27 = {
      0x8bcf1f58, 0x9fe7, 0x4583, {0x8a, 0xc6, 0xe2, 0xad, 0xc4, 0x65, 0xc8, 0xbb}};
  IXA27* xa7 = nullptr;
  HRESULT hr7 = CoCreateInstance(kClsidXa27, nullptr, CLSCTX_INPROC_SERVER, kIidXa27,
                                 reinterpret_cast<void**>(&xa7));
  if (!check(SUCCEEDED(hr7) && xa7 != nullptr, "CoCreateInstance(CLSID_XAudio2_27) failed")) {
    return 1;
  }
  UINT32 devCount = 0u;
  XA27DeviceDetails det{};
  if (!check(SUCCEEDED(xa7->Initialize(0u, 1u)), "IXAudio2_27::Initialize failed") ||
      !check(SUCCEEDED(xa7->GetDeviceCount(&devCount)) && devCount >= 1u,
             "GetDeviceCount failed") ||
      !check(SUCCEEDED(xa7->GetDeviceDetails(0u, &det)) && det.DisplayName[0] != L'\0',
             "GetDeviceDetails failed")) {
    return 1;
  }
  IXA27MasteringVoice* master7 = nullptr;
  IXA27SourceVoice* src7 = nullptr;
  if (!check(SUCCEEDED(xa7->CreateMasteringVoice(&master7, 2u, 48000u, 0u, 0u, nullptr)) && master7,
             "IXAudio2_27::CreateMasteringVoice failed") ||
      !check(SUCCEEDED(xa7->CreateSourceVoice(&src7, &wfx, 0u, 2.0f, nullptr, nullptr, nullptr)) &&
                 src7,
             "IXAudio2_27::CreateSourceVoice failed")) {
    return 1;
  }
  XA27VoiceDetails vd7{};
  src7->GetVoiceDetails(&vd7);
  if (!check(vd7.InputChannels == 2u && vd7.InputSampleRate == 48000u,
             "2.7 GetVoiceDetails mismatch")) {
    return 1;
  }
  XAUDIO2_BUFFER buf7{};
  buf7.Flags = XAUDIO2_END_OF_STREAM;
  buf7.AudioBytes = static_cast<UINT32>(sineA.size() * sizeof(int16_t));
  buf7.pAudioData = reinterpret_cast<const BYTE*>(sineA.data());
  if (!check(SUCCEEDED(src7->SubmitSourceBuffer(&buf7, nullptr)) && SUCCEEDED(src7->Start(0u, 0u)),
             "2.7 SubmitSourceBuffer/Start failed")) {
    return 1;
  }
  uint64_t samples7 = 0u;
  for (int spin = 0; spin < 40; ++spin) {
    XA27VoiceState st7{};
    src7->GetState(&st7);
    if (st7.SamplesPlayed > samples7) samples7 = st7.SamplesPlayed;
    if (samples7 > 0u) break;
    Sleep(10u);
  }
  if (!check(samples7 > 0u, "2.7 SamplesPlayed did not advance")) return 1;

  src7->DestroyVoice();
  master7->DestroyVoice();
  xa7->Release();
  FreeLibrary(mod7);

  CoUninitialize();
  std::printf(
      "[xaudio2-probe] PASS (2.9 samples=%llu callbacks=%u, x3d R=%.3f>L=%.3f dop=%.3f, 2.7 "
      "devs=%u samples=%llu)\n",
      static_cast<unsigned long long>(maxSamplesPlayed9), static_cast<unsigned>(cb.endCount.load()),
      mat[1], mat[0], dopplerApproach, static_cast<unsigned>(devCount),
      static_cast<unsigned long long>(samples7));
  return 0;
}
