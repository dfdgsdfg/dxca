// SPDX-License-Identifier: LGPL-2.1-or-later
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mmreg.h>
#include <objbase.h>
extern "C" {
#include <x3daudio.h>
}
#include <xapo.h>
#include <xaudio2.h>
#include <xaudio2fx.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

namespace {

constexpr GUID kClsidFXReverb27 = {
    0xa90bc001, 0xe897, 0xe897, {0x74, 0x39, 0x43, 0x55, 0x00, 0x00, 0x00, 0x02}};
constexpr GUID kClsidFXReverb29 = {
    0x7d9aca56, 0xcb68, 0x4807, {0xb6, 0x32, 0xb1, 0x37, 0x35, 0x2e, 0x85, 0x96}};
constexpr GUID kClsidFXEq29 = {
    0xf5e01117, 0xd6c4, 0x485a, {0xa3, 0xf5, 0x69, 0x51, 0x96, 0xf3, 0xdb, 0xfa}};
constexpr GUID kClsidFXEcho27 = {
    0xa90bc001, 0xe897, 0xe897, {0x74, 0x39, 0x43, 0x55, 0x00, 0x00, 0x00, 0x03}};
constexpr GUID kClsidFXLimiter27 = {
    0xa90bc001, 0xe897, 0xe897, {0x74, 0x39, 0x43, 0x55, 0x00, 0x00, 0x00, 0x01}};
constexpr GUID kClsidAudioReverb29 = {
    0xc2633b16, 0x471b, 0x4498, {0xb8, 0xc5, 0x4f, 0x09, 0x59, 0xe2, 0xec, 0x09}};
constexpr GUID kClsidAudioVolumeMeter29 = {
    0x4fc3b166, 0x972a, 0x40cf, {0xbc, 0x37, 0x7d, 0xb0, 0x3d, 0xb2, 0xfb, 0xa3}};

constexpr GUID kIidIXAudio2_27 = {
    0x8bcf1f58, 0x9fe7, 0x4583, {0x8a, 0xc6, 0xe2, 0xad, 0xc4, 0x65, 0xc8, 0xbb}};
constexpr GUID kIidIXAPO = {
    0xa410b984, 0x9839, 0x4819, {0xa0, 0xbe, 0x28, 0x56, 0xae, 0x6b, 0x3a, 0xdb}};
constexpr GUID kIidIXAPO27 = {
    0xa90bc001, 0xe897, 0xe897, {0x55, 0xe4, 0x9e, 0x47, 0x00, 0x00, 0x00, 0x00}};
constexpr GUID kClsidCustomGainXapo = {
    0x6b8d2101, 0x55aa, 0x49c1, {0x81, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88}};

bool check(bool cond, const char* msg) {
  if (!cond) {
    std::fprintf(stderr, "[xaudio2-scene-harness] FAIL: %s\n", msg);
    return false;
  }
  return true;
}

double qpcToUs(int64_t ticks, int64_t freq) {
  return (static_cast<double>(ticks) * 1.0e6) / static_cast<double>(freq);
}

double percentileSorted(const std::vector<double>& v, double q) {
  if (v.empty()) {
    return 0.0;
  }
  const size_t idx = std::min<size_t>(
      v.size() - 1u, static_cast<size_t>(std::ceil(static_cast<double>(v.size()) * q)) - 1u);
  return v[idx];
}

// Custom user-authored IXAPO COM processor verifying submix/source chain invocation.
class CustomGainXapo final : public IXAPO {
public:
  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, kIidIXAPO) ||
        IsEqualGUID(riid, kIidIXAPO27)) {
      *ppv = static_cast<IXAPO*>(this);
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
    const LONG next = InterlockedDecrement(&ref_);
    if (next == 0) delete this;
    return static_cast<ULONG>(next);
  }
  HRESULT STDMETHODCALLTYPE
  GetRegistrationProperties(XAPO_REGISTRATION_PROPERTIES** props) override {
    if (!props) return E_POINTER;
    auto* p = static_cast<XAPO_REGISTRATION_PROPERTIES*>(
        CoTaskMemAlloc(sizeof(XAPO_REGISTRATION_PROPERTIES)));
    if (!p) return E_OUTOFMEMORY;
    std::memset(p, 0, sizeof(*p));
    p->clsid = kClsidCustomGainXapo;
    p->MajorVersion = 1;
    p->MinorVersion = 0;
    p->Flags = XAPO_FLAG_INPLACE_SUPPORTED | XAPO_FLAG_CHANNELS_MUST_MATCH |
               XAPO_FLAG_FRAMERATE_MUST_MATCH | XAPO_FLAG_BITSPERSAMPLE_MUST_MATCH;
    p->MinInputBufferCount = 1;
    p->MaxInputBufferCount = 1;
    p->MinOutputBufferCount = 1;
    p->MaxOutputBufferCount = 1;
    *props = p;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE IsInputFormatSupported(const WAVEFORMATEX*, const WAVEFORMATEX* inFmt,
                                                   WAVEFORMATEX**) override {
    return inFmt ? S_OK : E_POINTER;
  }
  HRESULT STDMETHODCALLTYPE IsOutputFormatSupported(const WAVEFORMATEX*, const WAVEFORMATEX* outFmt,
                                                    WAVEFORMATEX**) override {
    return outFmt ? S_OK : E_POINTER;
  }
  HRESULT STDMETHODCALLTYPE Initialize(const void*, UINT32) override { return S_OK; }
  void STDMETHODCALLTYPE Reset() override {}
  HRESULT STDMETHODCALLTYPE LockForProcess(UINT32,
                                           const XAPO_LOCKFORPROCESS_BUFFER_PARAMETERS* inParams,
                                           UINT32,
                                           const XAPO_LOCKFORPROCESS_BUFFER_PARAMETERS*) override {
    if (inParams && inParams->pFormat) {
      ch_ = inParams->pFormat->nChannels;
    }
    return S_OK;
  }
  void STDMETHODCALLTYPE UnlockForProcess() override {}
  void STDMETHODCALLTYPE Process(UINT32, const XAPO_PROCESS_BUFFER_PARAMETERS* inParams, UINT32,
                                 XAPO_PROCESS_BUFFER_PARAMETERS* outParams,
                                 WINBOOL enabled) override {
    processCalls.fetch_add(1u, std::memory_order_acq_rel);
    if (!enabled || !inParams || !inParams->pBuffer || inParams->ValidFrameCount == 0u) {
      return;
    }
    float* dst =
        (outParams && outParams->pBuffer) ? static_cast<float*>(outParams->pBuffer) : nullptr;
    const float* src = static_cast<const float*>(inParams->pBuffer);
    if (!dst) {
      return;
    }
    const size_t total =
        static_cast<size_t>(inParams->ValidFrameCount) * std::max<uint32_t>(ch_, 1u);
    for (size_t i = 0; i < total; ++i) {
      dst[i] = src[i] * 0.90f;
    }
    outParams->ValidFrameCount = inParams->ValidFrameCount;
    outParams->BufferFlags = inParams->BufferFlags;
  }
  UINT32 STDMETHODCALLTYPE CalcInputFrames(UINT32 outFrames) override { return outFrames; }
  UINT32 STDMETHODCALLTYPE CalcOutputFrames(UINT32 inFrames) override { return inFrames; }

  std::atomic<uint32_t> processCalls{0u};

private:
  ~CustomGainXapo() = default;
  LONG ref_ = 1;
  uint32_t ch_ = 2u;
};

void buildSineS16(std::vector<int16_t>& dst, uint32_t frames, double freqHz, uint32_t sr,
                  double amp) {
  dst.resize(static_cast<size_t>(frames) * 2u);
  constexpr double kTwoPi = 6.28318530717958647692;
  for (uint32_t i = 0u; i < frames; ++i) {
    const double t = static_cast<double>(i) / static_cast<double>(sr);
    const int16_t s =
        static_cast<int16_t>(std::lround(std::sin(kTwoPi * freqHz * t) * amp * 32767.0));
    dst[i * 2u] = s;
    dst[i * 2u + 1u] = s;
  }
}

void buildSineFloat(std::vector<float>& dst, uint32_t frames, double freqHz, uint32_t sr,
                    float amp) {
  dst.resize(static_cast<size_t>(frames) * 2u);
  constexpr double kTwoPi = 6.28318530717958647692;
  for (uint32_t i = 0u; i < frames; ++i) {
    const double t = static_cast<double>(i) / static_cast<double>(sr);
    const float s = static_cast<float>(std::sin(kTwoPi * freqHz * t)) * amp;
    dst[i * 2u] = s;
    dst[i * 2u + 1u] = s;
  }
}

// Synthesize valid mono MS-ADPCM data (256-byte blockAlign, 500 samples/block).
void buildMsAdpcmMono(std::vector<uint8_t>& outBytes, std::vector<uint8_t>& wfxBytes,
                      uint32_t numBlocks, uint32_t sampleRate) {
  static constexpr int16_t kCoefs[7][2] = {
      {256, 0}, {512, -256}, {0, 0}, {192, 64}, {240, 0}, {460, -208}, {392, -232},
  };
  const uint16_t blockAlign = 256u;
  const uint16_t samplesPerBlock = 500u;

  wfxBytes.resize(sizeof(WAVEFORMATEX) + 32u, 0u);
  auto* wfx = reinterpret_cast<WAVEFORMATEX*>(wfxBytes.data());
  wfx->wFormatTag = WAVE_FORMAT_ADPCM;
  wfx->nChannels = 1u;
  wfx->nSamplesPerSec = sampleRate;
  wfx->nBlockAlign = blockAlign;
  wfx->wBitsPerSample = 4u;
  wfx->nAvgBytesPerSec = (sampleRate * blockAlign) / samplesPerBlock;
  wfx->cbSize = 32u;

  uint8_t* extra = wfxBytes.data() + sizeof(WAVEFORMATEX);
  std::memcpy(extra, &samplesPerBlock, 2u);
  const uint16_t numCoef = 7u;
  std::memcpy(extra + 2u, &numCoef, 2u);
  std::memcpy(extra + 4u, kCoefs, sizeof(kCoefs));

  outBytes.assign(static_cast<size_t>(numBlocks) * blockAlign, 0u);
  for (uint32_t b = 0u; b < numBlocks; ++b) {
    uint8_t* blk = outBytes.data() + static_cast<size_t>(b) * blockAlign;
    blk[0] = 0u;  // predictor 0: coef1=256, coef2=0
    const int16_t delta = 320;
    const int16_t s1 = 1200;
    const int16_t s2 = -1200;
    std::memcpy(blk + 1u, &delta, 2u);
    std::memcpy(blk + 3u, &s1, 2u);
    std::memcpy(blk + 5u, &s2, 2u);
    for (size_t p = 7u; p < blockAlign; ++p) {
      // Alternate signed nibble +3 / -3 to keep clean oscillation.
      blk[p] = ((p & 1u) == 0u) ? 0x3Du : 0xD3u;
    }
  }
}

using FnXAudio2Create = HRESULT(WINAPI*)(IXAudio2**, UINT32, XAUDIO2_PROCESSOR);
using FnCreateFX2Arg = HRESULT(__cdecl*)(REFCLSID, IUnknown**);
using FnX3dInitCdecl = HRESULT(__cdecl*)(UINT32, float, X3DAUDIO_HANDLE);
using FnX3dCalcCdecl = void(__cdecl*)(const X3DAUDIO_HANDLE, const X3DAUDIO_LISTENER*,
                                      const X3DAUDIO_EMITTER*, UINT32, X3DAUDIO_DSP_SETTINGS*);
using FnX3dInitStd = HRESULT(WINAPI*)(UINT32, float, X3DAUDIO_HANDLE);
using FnX3dCalcStd = void(WINAPI*)(const X3DAUDIO_HANDLE, const X3DAUDIO_LISTENER*,
                                   const X3DAUDIO_EMITTER*, UINT32, X3DAUDIO_DSP_SETTINGS*);

using FnCreateAudioXapo = HRESULT(WINAPI*)(IUnknown**);
using FnGetClassObject = HRESULT(WINAPI*)(REFCLSID, REFIID, void**);

// Clean 17-slot IXAudio2Voice (XAudio2 2.0..2.3, without 2.4+ Set/GetOutputFilterParameters).
struct IXAudio2Voice20Com {
  virtual void STDMETHODCALLTYPE GetVoiceDetails(void* pVoiceDetails) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetOutputVoices(const void* pSendList) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetEffectChain(const void* pEffectChain) = 0;
  virtual HRESULT STDMETHODCALLTYPE EnableEffect(UINT32 EffectIndex, UINT32 OperationSet) = 0;
  virtual HRESULT STDMETHODCALLTYPE DisableEffect(UINT32 EffectIndex, UINT32 OperationSet) = 0;
  virtual void STDMETHODCALLTYPE GetEffectState(UINT32 EffectIndex, BOOL* pEnabled) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetEffectParameters(UINT32 EffectIndex, const void* pParameters,
                                                        UINT32 ParametersByteSize,
                                                        UINT32 OperationSet) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetEffectParameters(UINT32 EffectIndex, void* pParameters,
                                                        UINT32 ParametersByteSize) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetFilterParameters(const void* pParameters,
                                                        UINT32 OperationSet) = 0;
  virtual void STDMETHODCALLTYPE GetFilterParameters(void* pParameters) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetVolume(float Volume, UINT32 OperationSet) = 0;
  virtual void STDMETHODCALLTYPE GetVolume(float* pVolume) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetChannelVolumes(UINT32 Channels, const float* pVolumes,
                                                      UINT32 OperationSet) = 0;
  virtual void STDMETHODCALLTYPE GetChannelVolumes(UINT32 Channels, float* pVolumes) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetOutputMatrix(IXAudio2Voice20Com* pDestinationVoice,
                                                    UINT32 SourceChannels,
                                                    UINT32 DestinationChannels,
                                                    const float* pLevelMatrix,
                                                    UINT32 OperationSet) = 0;
  virtual void STDMETHODCALLTYPE GetOutputMatrix(IXAudio2Voice20Com* pDestinationVoice,
                                                 UINT32 SourceChannels, UINT32 DestinationChannels,
                                                 float* pLevelMatrix) = 0;
  virtual void STDMETHODCALLTYPE DestroyVoice() = 0;
};

struct IXAudio2SourceVoice20Com : public IXAudio2Voice20Com {
  virtual HRESULT STDMETHODCALLTYPE Start(UINT32 Flags, UINT32 OperationSet) = 0;
  virtual HRESULT STDMETHODCALLTYPE Stop(UINT32 Flags, UINT32 OperationSet) = 0;
  virtual HRESULT STDMETHODCALLTYPE SubmitSourceBuffer(const void* pBuffer,
                                                       const void* pBufferWMA) = 0;
  virtual HRESULT STDMETHODCALLTYPE FlushSourceBuffers() = 0;
  virtual HRESULT STDMETHODCALLTYPE Discontinuity() = 0;
  virtual HRESULT STDMETHODCALLTYPE ExitLoop(UINT32 OperationSet) = 0;
  virtual void STDMETHODCALLTYPE GetState(void* pVoiceState) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetFrequencyRatio(float Ratio, UINT32 OperationSet) = 0;
  virtual void STDMETHODCALLTYPE GetFrequencyRatio(float* pRatio) = 0;
};

struct IXAudio2_20Com : public IUnknown {
  virtual HRESULT STDMETHODCALLTYPE GetDeviceCount(UINT32* pCount) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetDeviceDetails(UINT32 Index, void* pDeviceDetails) = 0;
  virtual HRESULT STDMETHODCALLTYPE Initialize(UINT32 Flags, UINT32 XAudio2Processor) = 0;
  virtual HRESULT STDMETHODCALLTYPE RegisterForCallbacks(void* pCallback) = 0;
  virtual void STDMETHODCALLTYPE UnregisterForCallbacks(void* pCallback) = 0;
  virtual HRESULT STDMETHODCALLTYPE CreateSourceVoice(IXAudio2SourceVoice20Com** ppSourceVoice,
                                                      const WAVEFORMATEX* pSourceFormat,
                                                      UINT32 Flags, float MaxFrequencyRatio,
                                                      void* pCallback, const void* pSendList,
                                                      const void* pEffectChain) = 0;
  virtual HRESULT STDMETHODCALLTYPE CreateSubmixVoice(IXAudio2Voice20Com** ppSubmixVoice,
                                                      UINT32 InputChannels, UINT32 InputSampleRate,
                                                      UINT32 Flags, UINT32 ProcessingStage,
                                                      const void* pSendList,
                                                      const void* pEffectChain) = 0;
  virtual HRESULT STDMETHODCALLTYPE CreateMasteringVoice(IXAudio2Voice20Com** ppMasteringVoice,
                                                         UINT32 InputChannels,
                                                         UINT32 InputSampleRate, UINT32 Flags,
                                                         UINT32 DeviceIndex,
                                                         const void* pEffectChain) = 0;
  virtual HRESULT STDMETHODCALLTYPE StartEngine() = 0;
  virtual void STDMETHODCALLTYPE StopEngine() = 0;
  virtual HRESULT STDMETHODCALLTYPE CommitChanges(UINT32 OperationSet) = 0;
  virtual void STDMETHODCALLTYPE GetPerformanceData(void* pPerfData) = 0;
  virtual void STDMETHODCALLTYPE SetDebugConfiguration(const void* pDebugConfiguration,
                                                       void* pReserved) = 0;
};

bool verifyXapoRegClsid(IUnknown* obj, const GUID& expected) {
  IXAPO* xapo = nullptr;
  if (!obj || FAILED(obj->QueryInterface(kIidIXAPO, reinterpret_cast<void**>(&xapo))) || !xapo) {
    return false;
  }
  XAPO_REGISTRATION_PROPERTIES* props = nullptr;
  const HRESULT hr = xapo->GetRegistrationProperties(&props);
  const bool ok = SUCCEEDED(hr) && props != nullptr && IsEqualGUID(props->clsid, expected);
  if (props) CoTaskMemFree(props);
  xapo->Release();
  return ok;
}

}  // namespace

int main() {
  SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);

  char envBuf[16] = {};
  const bool expectDxca =
      (GetEnvironmentVariableA("DXCA_METRICS", envBuf, sizeof(envBuf)) > 0 && envBuf[0] == '1');

  HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
  if (!check(SUCCEEDED(hr) || hr == RPC_E_CHANGED_MODE, "CoInitializeEx failed")) {
    return 1;
  }

  LARGE_INTEGER freqLi{};
  QueryPerformanceFrequency(&freqLi);
  const int64_t qpcFreq = freqLi.QuadPart;

  HMODULE mod9 = LoadLibraryA("xaudio2_9.dll");
  if (!check(mod9 != nullptr, "LoadLibraryA(xaudio2_9.dll) failed")) {
    CoUninitialize();
    return 1;
  }
  const bool isDxca = (GetModuleHandleA("winedxca.dll") != nullptr);
  if (!check(!expectDxca || isDxca, "DXCA_METRICS=1 set but winedxca.dll not loaded")) {
    FreeLibrary(mod9);
    CoUninitialize();
    return 1;
  }

  // 1. Legacy DLL matrix & xapofx1_0..1_5 + x3daudio1_0..1_7 ABI checks.
  if (isDxca) {
    for (int v = 0; v <= 9; ++v) {
      char dllName[32]{};
      std::snprintf(dllName, sizeof(dllName), "xaudio2_%d.dll", v);
      HMODULE hm = LoadLibraryA(dllName);
      if (!check(hm != nullptr, "legacy xaudio2_X.dll failed to load")) {
        return 1;
      }
      FreeLibrary(hm);
    }

    // Exercise xaudio2_0 and xaudio2_3 17/26-slot voices and versioned CLSIDs via DllGetClassObject.
    {
      const struct {
        const char* dll;
        GUID clsidEng;
        GUID clsidDbg;
        GUID clsidRev;
        GUID clsidMeter;
      } xa20Cases[] = {
          {"xaudio2_0.dll",
           {0xfac23f48u,
            0x31f5u,
            0x45a8u,
            {0xb4u, 0x9bu, 0x52u, 0x25u, 0xd6u, 0x14u, 0x01u, 0xaau}},
           {0xfac23f48u,
            0x31f5u,
            0x45a8u,
            {0xb4u, 0x9bu, 0x52u, 0x25u, 0xd6u, 0x14u, 0x01u, 0xdbu}},
           {0x6f6ea3a9u,
            0x2cf5u,
            0x41cfu,
            {0x91u, 0xc1u, 0x21u, 0x70u, 0xb1u, 0x54u, 0x00u, 0x63u}},
           {0xc0c56f46u,
            0x29b1u,
            0x44e9u,
            {0x99u, 0x39u, 0xa3u, 0x2cu, 0xe8u, 0x68u, 0x67u, 0xe2u}}},
          {"xaudio2_3.dll",
           {0x4c5e637au,
            0x16c7u,
            0x4de3u,
            {0x9cu, 0x46u, 0x5eu, 0xd2u, 0x21u, 0x81u, 0x96u, 0x2du}},
           {0xef0aa05du,
            0x8075u,
            0x4e5du,
            {0xbeu, 0xadu, 0x45u, 0xbeu, 0x0cu, 0x3cu, 0xcbu, 0xb3u}},
           {0x9cab402cu,
            0x1d37u,
            0x44b4u,
            {0x88u, 0x6du, 0xfau, 0x4fu, 0x36u, 0x17u, 0x0au, 0x4cu}},
           {0xe180344bu,
            0xac83u,
            0x4483u,
            {0x95u, 0x9eu, 0x18u, 0xa5u, 0xc5u, 0x6au, 0x5eu, 0x19u}}},
      };
      for (const auto& c : xa20Cases) {
        HMODULE hm = LoadLibraryA(c.dll);
        auto gco = hm ? reinterpret_cast<FnGetClassObject>(GetProcAddress(hm, "DllGetClassObject"))
                      : nullptr;
        IClassFactory* cfEng = nullptr;
        IClassFactory* cfDbg = nullptr;
        IClassFactory* cfRev = nullptr;
        IClassFactory* cfMeter = nullptr;
        IUnknown* revObj = nullptr;
        IUnknown* meterObj = nullptr;
        IXAudio2_20Com* engDbg = nullptr;
        IXAudio2_20Com* eng = nullptr;
        IXAudio2Voice20Com* mv = nullptr;
        IXAudio2SourceVoice20Com* sv = nullptr;
        WAVEFORMATEX pcmWfx{};
        pcmWfx.wFormatTag = WAVE_FORMAT_PCM;
        pcmWfx.nChannels = 1u;
        pcmWfx.nSamplesPerSec = 48000u;
        pcmWfx.wBitsPerSample = 16u;
        pcmWfx.nBlockAlign = 2u;
        pcmWfx.nAvgBytesPerSec = 96000u;
        float mvVol = 0.0f;
        float svVol = 0.0f;
        float svFreq = 0.0f;
        const bool ok20 =
            gco != nullptr &&
            SUCCEEDED(gco(c.clsidEng, IID_IClassFactory, reinterpret_cast<void**>(&cfEng))) &&
            SUCCEEDED(gco(c.clsidDbg, IID_IClassFactory, reinterpret_cast<void**>(&cfDbg))) &&
            SUCCEEDED(gco(c.clsidRev, IID_IClassFactory, reinterpret_cast<void**>(&cfRev))) &&
            SUCCEEDED(gco(c.clsidMeter, IID_IClassFactory, reinterpret_cast<void**>(&cfMeter))) &&
            SUCCEEDED(
                cfRev->CreateInstance(nullptr, IID_IUnknown, reinterpret_cast<void**>(&revObj))) &&
            SUCCEEDED(cfMeter->CreateInstance(nullptr, IID_IUnknown,
                                              reinterpret_cast<void**>(&meterObj))) &&
            verifyXapoRegClsid(revObj, c.clsidRev) && verifyXapoRegClsid(meterObj, c.clsidMeter) &&
            SUCCEEDED(cfDbg->CreateInstance(nullptr, kIidIXAudio2_27,
                                            reinterpret_cast<void**>(&engDbg))) &&
            engDbg != nullptr &&
            SUCCEEDED(
                cfEng->CreateInstance(nullptr, kIidIXAudio2_27, reinterpret_cast<void**>(&eng))) &&
            eng != nullptr && SUCCEEDED(eng->Initialize(0u, 1u)) &&
            SUCCEEDED(eng->CreateMasteringVoice(&mv, 2u, 48000u, 0u, 0u, nullptr)) &&
            SUCCEEDED(mv->SetVolume(0.75f, 0u)) &&
            (mv->GetVolume(&mvVol), std::fabs(mvVol - 0.75f) < 0.01f) &&
            SUCCEEDED(eng->CreateSourceVoice(&sv, &pcmWfx, 0u, 2.0f, nullptr, nullptr, nullptr)) &&
            SUCCEEDED(sv->SetVolume(0.5f, 0u)) &&
            (sv->GetVolume(&svVol), std::fabs(svVol - 0.5f) < 0.01f) &&
            (sv->GetFrequencyRatio(&svFreq), std::fabs(svFreq - 1.0f) < 0.01f);
        if (sv) sv->DestroyVoice();
        if (mv) mv->DestroyVoice();
        if (eng) eng->Release();
        if (engDbg) engDbg->Release();
        if (meterObj) meterObj->Release();
        if (revObj) revObj->Release();
        if (cfMeter) cfMeter->Release();
        if (cfRev) cfRev->Release();
        if (cfDbg) cfDbg->Release();
        if (cfEng) cfEng->Release();
        if (hm) FreeLibrary(hm);
        if (!check(ok20, "xaudio2_0..2_3 17/26-slot voice ABI or versioned CLSID check failed")) {
          return 1;
        }
      }

      // Check xaudio2_9 CreateAudioReverb / CreateAudioVolumeMeter CLSIDs.
      auto fnRev9 = reinterpret_cast<FnCreateAudioXapo>(GetProcAddress(mod9, "CreateAudioReverb"));
      auto fnMeter9 =
          reinterpret_cast<FnCreateAudioXapo>(GetProcAddress(mod9, "CreateAudioVolumeMeter"));
      IUnknown* rev9 = nullptr;
      IUnknown* meter9 = nullptr;
      const bool ok29Clsid = fnRev9 != nullptr && fnMeter9 != nullptr && SUCCEEDED(fnRev9(&rev9)) &&
                             verifyXapoRegClsid(rev9, kClsidAudioReverb29) &&
                             SUCCEEDED(fnMeter9(&meter9)) &&
                             verifyXapoRegClsid(meter9, kClsidAudioVolumeMeter29);
      if (meter9) meter9->Release();
      if (rev9) rev9->Release();
      if (!check(ok29Clsid,
                 "xaudio2_9 CreateAudioReverb / CreateAudioVolumeMeter CLSID check failed")) {
        return 1;
      }

      // Exercise xaudio2_8.dll and xaudio2_9redist.dll XAudio2Create + MasteringVoice + 2_9redist XAPO factories.
      for (const char* redistDll : {"xaudio2_8.dll", "xaudio2_9redist.dll"}) {
        HMODULE hm = LoadLibraryA(redistDll);
        auto fnCr =
            hm ? reinterpret_cast<FnXAudio2Create>(GetProcAddress(hm, "XAudio2Create")) : nullptr;
        IXAudio2* xaRedist = nullptr;
        IXAudio2MasteringVoice* mvRedist = nullptr;
        float gotVol = 0.0f;
        bool okRedist =
            fnCr != nullptr && SUCCEEDED(fnCr(&xaRedist, 0u, XAUDIO2_DEFAULT_PROCESSOR)) &&
            xaRedist != nullptr &&
            SUCCEEDED(xaRedist->CreateMasteringVoice(&mvRedist, 2u, 48000u, 0u, nullptr, nullptr,
                                                     AudioCategory_GameEffects)) &&
            mvRedist != nullptr && SUCCEEDED(mvRedist->SetVolume(0.8f, XAUDIO2_COMMIT_NOW)) &&
            (mvRedist->GetVolume(&gotVol), std::fabs(gotVol - 0.8f) < 0.01f);
        if (mvRedist) mvRedist->DestroyVoice();
        if (xaRedist) xaRedist->Release();
        if (okRedist && std::strcmp(redistDll, "xaudio2_9redist.dll") == 0) {
          auto fnR = reinterpret_cast<FnCreateAudioXapo>(GetProcAddress(hm, "CreateAudioReverb"));
          auto fnM =
              reinterpret_cast<FnCreateAudioXapo>(GetProcAddress(hm, "CreateAudioVolumeMeter"));
          IUnknown* rObj = nullptr;
          IUnknown* mObj = nullptr;
          okRedist = fnR && fnM && SUCCEEDED(fnR(&rObj)) &&
                     verifyXapoRegClsid(rObj, kClsidAudioReverb29) && SUCCEEDED(fnM(&mObj)) &&
                     verifyXapoRegClsid(mObj, kClsidAudioVolumeMeter29);
          if (mObj) mObj->Release();
          if (rObj) rObj->Release();
        }
        if (hm) FreeLibrary(hm);
        if (!check(okRedist, "xaudio2_8 / xaudio2_9redist XAudio2Create check failed")) {
          return 1;
        }
      }
    }

    for (int v = 0; v <= 5; ++v) {
      char dllName[32]{};
      std::snprintf(dllName, sizeof(dllName), "xapofx1_%d.dll", v);
      HMODULE hm = LoadLibraryA(dllName);
      if (!check(hm != nullptr, "xapofx1_X.dll failed to load")) {
        return 1;
      }
      auto pCreateFX = reinterpret_cast<FnCreateFX2Arg>(GetProcAddress(hm, "CreateFX"));
      IUnknown* fx = nullptr;
      if (!check(
              pCreateFX != nullptr && SUCCEEDED(pCreateFX(kClsidFXReverb29, &fx)) && fx != nullptr,
              "xapofx CreateFX(FXReverb) failed")) {
        return 1;
      }
      fx->Release();
      FreeLibrary(hm);
    }

    X3DAUDIO_LISTENER lCheck{};
    lCheck.OrientFront = {0.0f, 0.0f, 1.0f};
    lCheck.OrientTop = {0.0f, 1.0f, 0.0f};
    X3DAUDIO_EMITTER eCheck{};
    eCheck.OrientFront = {0.0f, 0.0f, 1.0f};
    eCheck.OrientTop = {0.0f, 1.0f, 0.0f};
    eCheck.Position = {3.0f, 0.0f, 1.0f};
    eCheck.ChannelCount = 1u;
    eCheck.CurveDistanceScaler = 1.0f;
    eCheck.DopplerScaler = 1.0f;
    float cMat[2]{};
    X3DAUDIO_DSP_SETTINGS dspCheck{};
    dspCheck.pMatrixCoefficients = cMat;
    dspCheck.SrcChannelCount = 1u;
    dspCheck.DstChannelCount = 2u;

    for (int v = 0; v <= 7; ++v) {
      char dllName[32]{};
      std::snprintf(dllName, sizeof(dllName), "x3daudio1_%d.dll", v);
      HMODULE hm = LoadLibraryA(dllName);
      if (!check(hm != nullptr, "x3daudio1_X.dll failed to load")) {
        return 1;
      }
      X3DAUDIO_HANDLE h3d{};
      cMat[0] = cMat[1] = 0.0f;
      if (v <= 2) {
#if defined(__i386__)
        auto pInit = reinterpret_cast<FnX3dInitStd>(GetProcAddress(hm, "_X3DAudioInitialize@12"));
        auto pCalc = reinterpret_cast<FnX3dCalcStd>(GetProcAddress(hm, "_X3DAudioCalculate@20"));
#else
        auto pInit = reinterpret_cast<FnX3dInitStd>(GetProcAddress(hm, "X3DAudioInitialize"));
        auto pCalc = reinterpret_cast<FnX3dCalcStd>(GetProcAddress(hm, "X3DAudioCalculate"));
#endif
        if (!check(pInit && pCalc && SUCCEEDED(pInit(SPEAKER_STEREO, X3DAUDIO_SPEED_OF_SOUND, h3d)),
                   "x3daudio1_0..2 stdcall initialize failed")) {
          return 1;
        }
        pCalc(h3d, &lCheck, &eCheck, X3DAUDIO_CALCULATE_MATRIX, &dspCheck);
      } else {
        auto pInit = reinterpret_cast<FnX3dInitCdecl>(GetProcAddress(hm, "X3DAudioInitialize"));
        auto pCalc = reinterpret_cast<FnX3dCalcCdecl>(GetProcAddress(hm, "X3DAudioCalculate"));
        if (!check(pInit && pCalc && SUCCEEDED(pInit(SPEAKER_STEREO, X3DAUDIO_SPEED_OF_SOUND, h3d)),
                   "x3daudio1_3..7 cdecl initialize failed")) {
          return 1;
        }
        pCalc(h3d, &lCheck, &eCheck, X3DAUDIO_CALCULATE_MATRIX, &dspCheck);
      }
      if (!check(cMat[1] > cMat[0], "legacy x3daudio1_X matrix pan failed")) {
        return 1;
      }
      FreeLibrary(hm);
    }
  } else {
    std::printf("[skip-baseline] Legacy xaudio2/xapofx/x3daudio DLL matrix check\n");
  }

  // 2. XAudio2.9 32-voice 3D moving scene + Submix XAPOFX + custom IXAPO::Process.
  auto fnCreate9 = reinterpret_cast<FnXAudio2Create>(GetProcAddress(mod9, "XAudio2Create"));
  if (!check(fnCreate9 != nullptr, "missing XAudio2Create in xaudio2_9.dll")) {
    return 1;
  }

  IXAudio2* xa = nullptr;
  if (!check(SUCCEEDED(fnCreate9(&xa, 0u, XAUDIO2_DEFAULT_PROCESSOR)) && xa != nullptr,
             "XAudio2Create failed")) {
    return 1;
  }

  IXAudio2MasteringVoice* master = nullptr;
  if (!check(SUCCEEDED(xa->CreateMasteringVoice(&master, 2u, 48000u, 0u, nullptr, nullptr,
                                                AudioCategory_GameEffects)) &&
                 master != nullptr,
             "CreateMasteringVoice failed")) {
    return 1;
  }

  // Prepare submix FX chain: optional xapofx FXReverb + FXEq + CustomGainXapo.
  HMODULE modFx = LoadLibraryA("xapofx1_5.dll");
  IUnknown* fxReverb = nullptr;
  IUnknown* fxEq = nullptr;
  if (modFx) {
    auto fnCreateFx = reinterpret_cast<FnCreateFX2Arg>(GetProcAddress(modFx, "CreateFX"));
    if (fnCreateFx) {
      (void)fnCreateFx(kClsidFXReverb29, &fxReverb);
      (void)fnCreateFx(kClsidFXEq29, &fxEq);
    }
  }
  auto* customXapo = new CustomGainXapo();

  std::vector<XAUDIO2_EFFECT_DESCRIPTOR> descs;
  if (fxReverb) descs.push_back({fxReverb, TRUE, 2u});
  if (fxEq) descs.push_back({fxEq, TRUE, 2u});
  descs.push_back({static_cast<IXAPO*>(customXapo), TRUE, 2u});
  XAUDIO2_EFFECT_CHAIN submixChain{static_cast<UINT32>(descs.size()), descs.data()};

  IXAudio2SubmixVoice* submix = nullptr;
  if (!check(SUCCEEDED(xa->CreateSubmixVoice(&submix, 2u, 48000u, 0u, 0u, nullptr, &submixChain)) &&
                 submix != nullptr,
             "CreateSubmixVoice with XAPOFX + Custom IXAPO failed")) {
    return 1;
  }
  if (fxReverb) fxReverb->Release();
  if (fxEq) fxEq->Release();

  // Build buffers: PCM16 stereo, Float32 stereo, and MS-ADPCM mono.
  constexpr uint32_t kRate = 48000u;
  constexpr uint32_t kFrames = 48000u;  // 1.0 s
  std::vector<int16_t> pcmBase;
  std::vector<float> floatBase;
  std::vector<uint8_t> adpcmBytes;
  std::vector<uint8_t> adpcmWfxBytes;
  buildSineS16(pcmBase, kFrames, 261.63, kRate, 0.14);
  buildSineFloat(floatBase, kFrames, 392.00, kRate, 0.14f);
  buildMsAdpcmMono(adpcmBytes, adpcmWfxBytes, 96u, kRate);

  WAVEFORMATEX wfxPcm{};
  wfxPcm.wFormatTag = WAVE_FORMAT_PCM;
  wfxPcm.nChannels = 2u;
  wfxPcm.nSamplesPerSec = kRate;
  wfxPcm.wBitsPerSample = 16u;
  wfxPcm.nBlockAlign = 4u;
  wfxPcm.nAvgBytesPerSec = kRate * 4u;

  WAVEFORMATEX wfxFloat{};
  wfxFloat.wFormatTag = WAVE_FORMAT_IEEE_FLOAT;
  wfxFloat.nChannels = 2u;
  wfxFloat.nSamplesPerSec = kRate;
  wfxFloat.wBitsPerSample = 32u;
  wfxFloat.nBlockAlign = 8u;
  wfxFloat.nAvgBytesPerSec = kRate * 8u;

  const auto* wfxAdpcm = reinterpret_cast<const WAVEFORMATEX*>(adpcmWfxBytes.data());

  XAUDIO2_SEND_DESCRIPTOR sendDesc{0u, submix};
  XAUDIO2_VOICE_SENDS sendList{1u, &sendDesc};

  constexpr int kVoices = 32;
  std::vector<IXAudio2SourceVoice*> voices(kVoices, nullptr);
  for (int i = 0; i < kVoices; ++i) {
    const bool useFloat = (i >= 24 && i < 28);
    const bool useAdpcm = (i >= 28);
    const WAVEFORMATEX* fmt = useFloat ? &wfxFloat : (useAdpcm ? wfxAdpcm : &wfxPcm);
    if (!check(SUCCEEDED(
                   xa->CreateSourceVoice(&voices[i], fmt, 0u, 2.0f, nullptr, &sendList, nullptr)) &&
                   voices[i] != nullptr,
               "CreateSourceVoice failed")) {
      return 1;
    }

    XAUDIO2_BUFFER xb{};
    xb.LoopCount = XAUDIO2_LOOP_INFINITE;
    if (useFloat) {
      xb.AudioBytes = static_cast<UINT32>(floatBase.size() * sizeof(float));
      xb.pAudioData = reinterpret_cast<const BYTE*>(floatBase.data());
    } else if (useAdpcm) {
      xb.AudioBytes = static_cast<UINT32>(adpcmBytes.size());
      xb.pAudioData = adpcmBytes.data();
    } else {
      xb.AudioBytes = static_cast<UINT32>(pcmBase.size() * sizeof(int16_t));
      xb.pAudioData = reinterpret_cast<const BYTE*>(pcmBase.data());
    }
    if (!check(SUCCEEDED(voices[i]->SetVolume(0.18f / 4.0f, XAUDIO2_COMMIT_NOW)) &&
                   SUCCEEDED(voices[i]->SubmitSourceBuffer(&xb, nullptr)) &&
                   SUCCEEDED(voices[i]->Start(0u, XAUDIO2_COMMIT_NOW)),
               "SubmitSourceBuffer/Start failed")) {
      return 1;
    }
  }

  // Optional xWMA voice check under dxca.
  IXAudio2SourceVoice* wmaVoice = nullptr;
  if (isDxca) {
    WAVEFORMATEX wfxWma{};
    wfxWma.wFormatTag = 0x0161u;  // WAVE_FORMAT_WMAUDIO2
    wfxWma.nChannels = 2u;
    wfxWma.nSamplesPerSec = kRate;
    wfxWma.nBlockAlign = 512u;
    wfxWma.nAvgBytesPerSec = 16000u;
    wfxWma.wBitsPerSample = 16u;
    if (SUCCEEDED(
            xa->CreateSourceVoice(&wmaVoice, &wfxWma, 0u, 2.0f, nullptr, &sendList, nullptr)) &&
        wmaVoice) {
      std::vector<uint8_t> wmaData(1024u, 0x5Au);
      UINT32 cumBytes[2] = {48000u, 96000u};
      XAUDIO2_BUFFER wb{};
      wb.Flags = XAUDIO2_END_OF_STREAM;
      wb.AudioBytes = static_cast<UINT32>(wmaData.size());
      wb.pAudioData = wmaData.data();
      XAUDIO2_BUFFER_WMA xwma{};
      xwma.pDecodedPacketCumulativeBytes = cumBytes;
      xwma.PacketCount = 2u;
      if (!check(SUCCEEDED(wmaVoice->SubmitSourceBuffer(&wb, &xwma)) &&
                     SUCCEEDED(wmaVoice->Start(0u, XAUDIO2_COMMIT_NOW)),
                 "xWMA voice SubmitSourceBuffer failed")) {
        return 1;
      }
    } else {
      check(false, "xWMA CreateSourceVoice failed under dxca");
      return 1;
    }
  }

  // Load x3daudio1_7 for live 60Hz scene panning + Doppler simulation (~2.2 seconds = 135 ticks).
  HMODULE mod3d7 = LoadLibraryA("x3daudio1_7.dll");
  auto fn3dInit7 =
      mod3d7 ? reinterpret_cast<FnX3dInitCdecl>(GetProcAddress(mod3d7, "X3DAudioInitialize"))
             : nullptr;
  auto fn3dCalc7 =
      mod3d7 ? reinterpret_cast<FnX3dCalcCdecl>(GetProcAddress(mod3d7, "X3DAudioCalculate"))
             : nullptr;
  X3DAUDIO_HANDLE h3d7{};
  if (fn3dInit7) {
    (void)fn3dInit7(SPEAKER_STEREO, X3DAUDIO_SPEED_OF_SOUND, h3d7);
  }

  XAUDIO2_VOICE_DETAILS vDet{};
  voices[0]->GetVoiceDetails(&vDet);
  const UINT32 dstCh = 2u;

  std::vector<double> tickUs;
  tickUs.reserve(135u);
  constexpr int kTicks = 135;

  for (int tick = 0; tick < kTicks; ++tick) {
    LARGE_INTEGER t0{};
    QueryPerformanceCounter(&t0);

    const float phase = static_cast<float>(tick) * 0.045f;
    X3DAUDIO_LISTENER listener{};
    listener.OrientFront = {std::sin(phase * 0.3f), 0.0f, std::cos(phase * 0.3f)};
    listener.OrientTop = {0.0f, 1.0f, 0.0f};
    listener.Position = {0.4f * std::sin(phase * 0.2f), 0.0f, 0.4f * std::cos(phase * 0.2f)};

    for (int i = 0; i < kVoices; ++i) {
      const float ang =
          (6.2831853f * static_cast<float>(i)) / static_cast<float>(kVoices) + phase * 0.4f;
      const float r = 2.5f + 0.1f * static_cast<float>(i);
      float mat[4]{0.7f, 0.7f, 0.7f, 0.7f};
      float doppler = 1.0f;
      const UINT32 srcCh = (i >= 28) ? 1u : 2u;

      if (fn3dCalc7) {
        static constexpr float kStereoAzimuths[2] = {0.0f, 3.14159265f};
        X3DAUDIO_EMITTER em{};
        em.OrientFront = {0.0f, 0.0f, 1.0f};
        em.OrientTop = {0.0f, 1.0f, 0.0f};
        em.Position = {r * std::cos(ang), 0.0f, r * std::sin(ang)};
        em.Velocity = {-0.8f * std::sin(ang), 0.0f, 0.8f * std::cos(ang)};
        em.ChannelCount = srcCh;
        em.ChannelRadius = 1.0f;
        em.pChannelAzimuths = (srcCh > 1u) ? const_cast<float*>(kStereoAzimuths) : nullptr;
        em.CurveDistanceScaler = 1.0f;
        em.DopplerScaler = 1.0f;
        float delays[4]{};
        X3DAUDIO_DSP_SETTINGS dsp{};
        dsp.pMatrixCoefficients = mat;
        dsp.pDelayTimes = delays;
        dsp.SrcChannelCount = srcCh;
        dsp.DstChannelCount = dstCh;
        fn3dCalc7(h3d7, &listener, &em, X3DAUDIO_CALCULATE_MATRIX | X3DAUDIO_CALCULATE_DOPPLER,
                  &dsp);
        doppler = std::clamp(dsp.DopplerFactor, 0.5f, 2.0f);
      }

      (void)voices[i]->SetOutputMatrix(submix, srcCh, dstCh, mat, XAUDIO2_COMMIT_NOW);
      (void)voices[i]->SetFrequencyRatio(doppler, XAUDIO2_COMMIT_NOW);
    }

    LARGE_INTEGER t1{};
    QueryPerformanceCounter(&t1);
    tickUs.push_back(qpcToUs(t1.QuadPart - t0.QuadPart, qpcFreq));
    Sleep(16u);
  }

  XAUDIO2_VOICE_STATE vState{};
  voices[0]->GetState(&vState, 0u);
  if (!check(vState.SamplesPlayed > 0u, "XAudio2 source voice SamplesPlayed stayed 0")) {
    return 1;
  }
  const uint32_t customXapoCalls = customXapo->processCalls.load();
  if (isDxca && !check(customXapoCalls >= static_cast<uint32_t>(kVoices),
                       "Custom IXAPO::Process was not invoked for scene voices")) {
    return 1;
  }

  for (int i = 0; i < kVoices; ++i) {
    (void)voices[i]->Stop(0u, XAUDIO2_COMMIT_NOW);
    voices[i]->DestroyVoice();
  }
  if (wmaVoice) {
    (void)wmaVoice->Stop(0u, XAUDIO2_COMMIT_NOW);
    wmaVoice->DestroyVoice();
  }

  // Lazy voice/filter pool exhaustion regression check (128 created, 70 concurrent Play).
  {
    constexpr int kLazyTotal = 128;
    constexpr int kLazyConcurrent = 70;
    std::vector<IXAudio2SourceVoice*> lazyVoices(kLazyTotal, nullptr);
    auto cleanupLazy = [&]() {
      for (int j = 0; j < kLazyTotal; ++j) {
        if (lazyVoices[j]) {
          (void)lazyVoices[j]->Stop(0u, XAUDIO2_COMMIT_NOW);
          lazyVoices[j]->DestroyVoice();
          lazyVoices[j] = nullptr;
        }
      }
    };
    auto cleanupAll = [&]() {
      cleanupLazy();
      submix->DestroyVoice();
      master->DestroyVoice();
      xa->Release();
      customXapo->Release();
      if (mod3d7) FreeLibrary(mod3d7);
      if (modFx) FreeLibrary(modFx);
      FreeLibrary(mod9);
      CoUninitialize();
    };

    for (int i = 0; i < kLazyTotal; ++i) {
      const UINT32 flags = (i >= 16) ? XAUDIO2_VOICE_USEFILTER : 0u;
      const HRESULT hr =
          xa->CreateSourceVoice(&lazyVoices[i], &wfxPcm, flags, 2.0f, nullptr, &sendList, nullptr);
      if (FAILED(hr) || lazyVoices[i] == nullptr) {
        std::fprintf(stderr,
                     "[xaudio2-scene-harness] FAIL: lazy CreateSourceVoice failed at i=%d "
                     "hr=0x%08lx\n",
                     i, static_cast<unsigned long>(hr));
        cleanupAll();
        return 1;
      }
    }

    // 17th voice must retain a working filter slot even after 16 non-filter voices.
    XAUDIO2_FILTER_PARAMETERS lp{LowPassFilter, 0.25f, 1.0f};
    const HRESULT hrFilt = lazyVoices[16]->SetFilterParameters(&lp, XAUDIO2_COMMIT_NOW);
    XAUDIO2_FILTER_PARAMETERS lpOut{};
    lazyVoices[16]->GetFilterParameters(&lpOut);
    if (!check(SUCCEEDED(hrFilt) && lpOut.Type == LowPassFilter &&
                   std::fabs(lpOut.Frequency - 0.25f) < 1e-4f,
               "lazy voice 16 SetFilterParameters/GetFilterParameters round-trip failed")) {
      cleanupAll();
      return 1;
    }

    XAUDIO2_BUFFER xbLazy{};
    xbLazy.LoopCount = XAUDIO2_LOOP_INFINITE;
    xbLazy.AudioBytes = static_cast<UINT32>(pcmBase.size() * sizeof(int16_t));
    xbLazy.pAudioData = reinterpret_cast<const BYTE*>(pcmBase.data());
    for (int i = 0; i < kLazyConcurrent; ++i) {
      (void)lazyVoices[i]->SetVolume(0.01f, XAUDIO2_COMMIT_NOW);
      const HRESULT hrSub = lazyVoices[i]->SubmitSourceBuffer(&xbLazy, nullptr);
      const HRESULT hrStart = lazyVoices[i]->Start(0u, XAUDIO2_COMMIT_NOW);
      if (FAILED(hrSub) || FAILED(hrStart)) {
        std::fprintf(stderr,
                     "[xaudio2-scene-harness] FAIL: lazy voice Submit/Start failed at i=%d "
                     "sub=0x%08lx start=0x%08lx\n",
                     i, static_cast<unsigned long>(hrSub), static_cast<unsigned long>(hrStart));
        cleanupAll();
        return 1;
      }
    }
    Sleep(40u);
    XAUDIO2_VOICE_STATE lazySt{};
    lazyVoices[kLazyConcurrent - 1]->GetState(&lazySt, 0u);
    if (!check(lazySt.SamplesPlayed > 0u,
               "lazy concurrent voice kLazyConcurrent-1 SamplesPlayed stayed 0")) {
      cleanupAll();
      return 1;
    }
    cleanupLazy();
  }

  submix->DestroyVoice();
  master->DestroyVoice();
  xa->Release();
  customXapo->Release();

  if (mod3d7) FreeLibrary(mod3d7);
  if (modFx) FreeLibrary(modFx);
  FreeLibrary(mod9);

  // Brief check of xaudio2_7 FX CLSIDs (kClsidFXEcho27 / kClsidFXLimiter27) when under dxca.
  if (isDxca) {
    HMODULE modFx4 = LoadLibraryA("xapofx1_4.dll");
    if (!check(modFx4 != nullptr, "LoadLibraryA(xapofx1_4.dll) failed")) {
      return 1;
    }
    auto fnCreateFx4 = reinterpret_cast<FnCreateFX2Arg>(GetProcAddress(modFx4, "CreateFX"));
    IUnknown* fxRev27 = nullptr;
    IUnknown* fxEcho = nullptr;
    IUnknown* fxLim = nullptr;
    if (!check(fnCreateFx4 != nullptr && SUCCEEDED(fnCreateFx4(kClsidFXReverb27, &fxRev27)) &&
                   fxRev27 != nullptr && SUCCEEDED(fnCreateFx4(kClsidFXEcho27, &fxEcho)) &&
                   fxEcho != nullptr && SUCCEEDED(fnCreateFx4(kClsidFXLimiter27, &fxLim)) &&
                   fxLim != nullptr,
               "xapofx1_4 2.7 Reverb/Echo/Limiter CreateFX failed")) {
      return 1;
    }
    fxRev27->Release();
    fxEcho->Release();
    fxLim->Release();
    FreeLibrary(modFx4);
  }

  CoUninitialize();

  std::sort(tickUs.begin(), tickUs.end());
  std::printf(
      "[xaudio2-scene-harness] PASS dxca=%d voices=%d samples_v0=%llu custom_xapo_calls=%u "
      "tick_p50=%.1fus tick_p99=%.1fus tick_max=%.1fus\n",
      isDxca ? 1 : 0, kVoices, static_cast<unsigned long long>(vState.SamplesPlayed),
      static_cast<unsigned>(customXapoCalls), percentileSorted(tickUs, 0.50),
      percentileSorted(tickUs, 0.99), tickUs.empty() ? 0.0 : tickUs.back());
  return 0;
}
