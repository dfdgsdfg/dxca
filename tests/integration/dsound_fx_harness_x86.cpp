// SPDX-License-Identifier: LGPL-2.1-or-later
#define WIN32_LEAN_AND_MEAN
#define INITGUID

#include <windows.h>
#include <objbase.h>
#include <mmsystem.h>
#include <mmreg.h>
#include <ksmedia.h>
#include <mediaobj.h>
#include <dsound.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

namespace {

constexpr GUID kMtAudio = {
    0x73647561u, 0x0000u, 0x0010u, {0x80u, 0x00u, 0x00u, 0xAAu, 0x00u, 0x38u, 0x9Bu, 0x71u}};
constexpr GUID kStFloat = {
    0x00000003u, 0x0000u, 0x0010u, {0x80u, 0x00u, 0x00u, 0xAAu, 0x00u, 0x38u, 0x9Bu, 0x71u}};
constexpr GUID kFmtWfx = {
    0x05589F81u, 0xC356u, 0x11CEu, {0xBFu, 0x01u, 0x00u, 0xAAu, 0x00u, 0x55u, 0x59u, 0x5Au}};

constexpr GUID kEax50ContextGuid = {
    0x57e13437u, 0xb932u, 0x4ab2u, {0xb8u, 0xbdu, 0x52u, 0x66u, 0xc1u, 0xa8u, 0x87u, 0xeeu}};
constexpr GUID kEax50SlotGuids[4] = {
    {0x91f9590fu, 0xc388u, 0x407au, {0x84u, 0xb0u, 0x1bu, 0xaeu, 0x0eu, 0xf7u, 0x1au, 0xbcu}},
    {0x8f5f7acau, 0x9608u, 0x4965u, {0x81u, 0x37u, 0x82u, 0x13u, 0xc7u, 0xb9u, 0xd9u, 0xdeu}},
    {0x3c0f5252u, 0x9834u, 0x46f0u, {0xa1u, 0xd8u, 0x5bu, 0x95u, 0xc4u, 0xa0u, 0x0au, 0x30u}},
    {0xe2eb0eaau, 0xe806u, 0x45e7u, {0x9fu, 0x86u, 0x06u, 0xc1u, 0x57u, 0x1au, 0x6fu, 0xa3u}},
};
constexpr GUID kEax50SourceGuid = {
    0x5edf82f0u, 0x24a7u, 0x4f38u, {0x8eu, 0x64u, 0x2fu, 0x09u, 0xcau, 0x05u, 0xdeu, 0xe1u}};

constexpr GUID kEaxEffectReverb = {
    0x0cf95c8fu, 0xa3ccu, 0x4849u, {0xb0u, 0xb6u, 0x83u, 0x2eu, 0xccu, 0x18u, 0x22u, 0xdfu}};
constexpr GUID kEaxEffectEcho = {
    0x0e9f1bc0u, 0xac82u, 0x11d2u, {0x88u, 0xddu, 0x00u, 0xa0u, 0x24u, 0xd1u, 0x3cu, 0xe1u}};
constexpr GUID kEaxEffectChorus = {
    0xde6d6fe0u, 0xac79u, 0x11d2u, {0x88u, 0xddu, 0x00u, 0xa0u, 0x24u, 0xd1u, 0x3cu, 0xe1u}};
constexpr GUID kEaxEffectFlanger = {
    0xa70007c0u, 0x07d2u, 0x11d3u, {0x9bu, 0x1eu, 0x00u, 0xa0u, 0x24u, 0xd1u, 0x3cu, 0xe1u}};

constexpr GUID kCustomDmoClsid = {
    0x7e4d1201u, 0x3344u, 0x4567u, {0x89u, 0xabu, 0x12u, 0x34u, 0x56u, 0x78u, 0x9au, 0xbcu}};

bool check(bool cond, const char* msg) {
  if (!cond) {
    std::fprintf(stderr, "[dsound-fx-harness] FAIL: %s\n", msg);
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

void fillSineStereo16(int16_t* dst, uint32_t frames, uint32_t startPhaseFrame, double hz,
                      uint32_t sr, double amp) {
  constexpr double kTwoPi = 6.28318530717958647692;
  for (uint32_t i = 0u; i < frames; ++i) {
    const double t = static_cast<double>(startPhaseFrame + i) / static_cast<double>(sr);
    const int16_t s = static_cast<int16_t>(std::lround(std::sin(kTwoPi * hz * t) * amp * 32767.0));
    dst[i * 2u] = s;
    dst[i * 2u + 1u] = s;
  }
}

class CustomInProcDmo final : public IMediaObject, public IMediaObjectInPlace {
public:
  explicit CustomInProcDmo(std::atomic<uint32_t>* counter) : counter_(counter) {}

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IMediaObject)) {
      *ppv = static_cast<IMediaObject*>(this);
      AddRef();
      return S_OK;
    }
    if (IsEqualGUID(riid, IID_IMediaObjectInPlace)) {
      *ppv = static_cast<IMediaObjectInPlace*>(this);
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

  HRESULT STDMETHODCALLTYPE GetStreamCount(DWORD* pcIn, DWORD* pcOut) override {
    if (pcIn) *pcIn = 1u;
    if (pcOut) *pcOut = 1u;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetInputStreamInfo(DWORD, DWORD* f) override {
    if (f) *f = 0u;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetOutputStreamInfo(DWORD, DWORD* f) override {
    if (f) *f = 0u;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetInputType(DWORD, DWORD, DMO_MEDIA_TYPE*) override { return S_FALSE; }
  HRESULT STDMETHODCALLTYPE GetOutputType(DWORD, DWORD, DMO_MEDIA_TYPE*) override {
    return S_FALSE;
  }
  HRESULT STDMETHODCALLTYPE SetInputType(DWORD, const DMO_MEDIA_TYPE*, DWORD) override {
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE SetOutputType(DWORD, const DMO_MEDIA_TYPE*, DWORD) override {
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetInputCurrentType(DWORD, DMO_MEDIA_TYPE*) override {
    return E_NOTIMPL;
  }
  HRESULT STDMETHODCALLTYPE GetOutputCurrentType(DWORD, DMO_MEDIA_TYPE*) override {
    return E_NOTIMPL;
  }
  HRESULT STDMETHODCALLTYPE GetInputSizeInfo(DWORD, DWORD* a, DWORD* b, DWORD* c) override {
    if (a) *a = 4u;
    if (b) *b = 0u;
    if (c) *c = 4u;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetOutputSizeInfo(DWORD, DWORD* a, DWORD* b) override {
    if (a) *a = 4u;
    if (b) *b = 4u;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetInputMaxLatency(DWORD, REFERENCE_TIME* lat) override {
    if (lat) *lat = 0;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE SetInputMaxLatency(DWORD, REFERENCE_TIME) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE Flush() override { return S_OK; }
  HRESULT STDMETHODCALLTYPE Discontinuity(DWORD) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE AllocateStreamingResources() override { return S_OK; }
  HRESULT STDMETHODCALLTYPE FreeStreamingResources() override { return S_OK; }
  HRESULT STDMETHODCALLTYPE GetInputStatus(DWORD, DWORD* flags) override {
    if (flags) *flags = 1u;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE ProcessInput(DWORD, IMediaBuffer*, DWORD, REFERENCE_TIME,
                                         REFERENCE_TIME) override {
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE ProcessOutput(DWORD, DWORD, DMO_OUTPUT_DATA_BUFFER*, DWORD*) override {
    return S_FALSE;
  }
  HRESULT STDMETHODCALLTYPE Lock(LONG) override { return S_OK; }

  HRESULT STDMETHODCALLTYPE Process(ULONG ulSize, BYTE* pData, REFERENCE_TIME, DWORD) override {
    if (counter_) {
      counter_->fetch_add(1u, std::memory_order_acq_rel);
    }
    if (pData && ulSize >= 2u) {
      auto* s16 = reinterpret_cast<int16_t*>(pData);
      const size_t n = ulSize / sizeof(int16_t);
      for (size_t i = 0; i < n; ++i) {
        s16[i] = static_cast<int16_t>((static_cast<int32_t>(s16[i]) * 9) / 10);
      }
    }
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE Clone(IMediaObjectInPlace** ppObj) override {
    if (!ppObj) return E_POINTER;
    *ppObj = new CustomInProcDmo(counter_);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetLatency(REFERENCE_TIME* pLat) override {
    if (pLat) *pLat = 0;
    return S_OK;
  }

private:
  ~CustomInProcDmo() = default;
  LONG ref_ = 1;
  std::atomic<uint32_t>* counter_ = nullptr;
};

class CustomDmoFactory final : public IClassFactory {
public:
  explicit CustomDmoFactory(std::atomic<uint32_t>* counter) : counter_(counter) {}

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IClassFactory)) {
      *ppv = static_cast<IClassFactory*>(this);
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
  HRESULT STDMETHODCALLTYPE CreateInstance(IUnknown* outer, REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    *ppv = nullptr;
    if (outer) return CLASS_E_NOAGGREGATION;
    auto* obj = new CustomInProcDmo(counter_);
    const HRESULT hr = obj->QueryInterface(riid, ppv);
    obj->Release();
    return hr;
  }
  HRESULT STDMETHODCALLTYPE LockServer(BOOL) override { return S_OK; }

private:
  LONG ref_ = 1;
  std::atomic<uint32_t>* counter_ = nullptr;
};

using FnDllGetClassObject = HRESULT(WINAPI*)(REFCLSID, REFIID, void**);
using FnDirectSoundCreate8 = HRESULT(WINAPI*)(LPCGUID, LPDIRECTSOUND8*, LPUNKNOWN);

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

  HMODULE modDs = LoadLibraryA("dsound.dll");
  if (!modDs) {
    if (expectDxca) {
      check(false, "LoadLibraryA(dsound.dll) failed under dxca");
      CoUninitialize();
      return 1;
    }
    std::printf("[skip-baseline] dsound.dll not present in baseline prefix\n");
    CoUninitialize();
    return 0;
  }
  auto pDirectSoundCreate8 =
      reinterpret_cast<FnDirectSoundCreate8>(GetProcAddress(modDs, "DirectSoundCreate8"));
  if (!check(pDirectSoundCreate8 != nullptr, "missing DirectSoundCreate8 export in dsound.dll")) {
    FreeLibrary(modDs);
    CoUninitialize();
    return 1;
  }
  const bool isDxca = (GetModuleHandleA("winedxca.dll") != nullptr);
  if (!check(!expectDxca || isDxca, "DXCA_METRICS=1 set but winedxca.dll not loaded")) {
    FreeLibrary(modDs);
    CoUninitialize();
    return 1;
  }

  // 1. Standalone dsdmo.dll instantiation & IMediaObjectInPlace DSP across all 9 DMOs.
  static const GUID kAllDmoClsids[9] = {
      GUID_DSFX_STANDARD_GARGLE,  GUID_DSFX_STANDARD_CHORUS,     GUID_DSFX_STANDARD_FLANGER,
      GUID_DSFX_STANDARD_ECHO,    GUID_DSFX_STANDARD_DISTORTION, GUID_DSFX_STANDARD_COMPRESSOR,
      GUID_DSFX_STANDARD_PARAMEQ, GUID_DSFX_WAVES_REVERB,        GUID_DSFX_STANDARD_I3DL2REVERB,
  };
  HMODULE modDmo = LoadLibraryA("dsdmo.dll");
  if (modDmo) {
    auto pDgc = reinterpret_cast<FnDllGetClassObject>(GetProcAddress(modDmo, "DllGetClassObject"));
    if (pDgc) {
      WAVEFORMATEX wfxF32{};
      wfxF32.wFormatTag = WAVE_FORMAT_IEEE_FLOAT;
      wfxF32.nChannels = 2u;
      wfxF32.nSamplesPerSec = 48000u;
      wfxF32.wBitsPerSample = 32u;
      wfxF32.nBlockAlign = 8u;
      wfxF32.nAvgBytesPerSec = 48000u * 8u;

      DMO_MEDIA_TYPE mt{};
      mt.majortype = kMtAudio;
      mt.subtype = kStFloat;
      mt.bFixedSizeSamples = TRUE;
      mt.lSampleSize = 8u;
      mt.formattype = kFmtWfx;
      mt.cbFormat = sizeof(wfxF32);
      mt.pbFormat = reinterpret_cast<BYTE*>(&wfxF32);

      int dmoPass = 0;
      for (int i = 0; i < 9; ++i) {
        IClassFactory* fac = nullptr;
        if (FAILED(pDgc(kAllDmoClsids[i], IID_IClassFactory, reinterpret_cast<void**>(&fac))) ||
            !fac) {
          continue;
        }
        IMediaObject* dmo = nullptr;
        IMediaObjectInPlace* ip = nullptr;
        if (SUCCEEDED(
                fac->CreateInstance(nullptr, IID_IMediaObject, reinterpret_cast<void**>(&dmo))) &&
            dmo &&
            SUCCEEDED(
                dmo->QueryInterface(IID_IMediaObjectInPlace, reinterpret_cast<void**>(&ip))) &&
            ip) {
          std::vector<float> buf(1024u * 2u, 0.0f);
          for (uint32_t f = 0u; f < 1024u; ++f) {
            const float s =
                0.25f * std::sin(6.2831853f * 440.0f * static_cast<float>(f) / 48000.0f);
            buf[f * 2u] = s;
            buf[f * 2u + 1u] = s;
          }
          if (SUCCEEDED(dmo->SetInputType(0u, &mt, 0u)) &&
              SUCCEEDED(dmo->SetOutputType(0u, &mt, 0u)) &&
              SUCCEEDED(ip->Process(static_cast<ULONG>(buf.size() * sizeof(float)),
                                    reinterpret_cast<BYTE*>(buf.data()), 0, DMO_INPLACE_NORMAL))) {
            double sumSq = 0.0;
            bool finite = true;
            for (float v : buf) {
              if (!std::isfinite(v)) finite = false;
              sumSq += static_cast<double>(v) * static_cast<double>(v);
            }
            if (finite && sumSq > 1.0e-5) {
              ++dmoPass;
            }
          }
        }
        if (ip) ip->Release();
        if (dmo) dmo->Release();
        fac->Release();
      }
      if (isDxca && !check(dmoPass == 9, "dsdmo.dll did not pass all 9 standard DMOs")) {
        return 1;
      }
      if (!isDxca && dmoPass < 9) {
        std::printf("[skip-baseline] dsdmo.dll passed %d/9 DMOs\n", dmoPass);
      }
    }
    FreeLibrary(modDmo);
  } else if (isDxca) {
    check(false, "LoadLibraryA(dsdmo.dll) failed under dxca");
    return 1;
  }

  // 2. DirectSound8 device + primary buffer + EAX 5.0 multi-slot setup.
  LPDIRECTSOUND8 ds = nullptr;
  if (!check(SUCCEEDED(pDirectSoundCreate8(nullptr, &ds, nullptr)) && ds != nullptr,
             "DirectSoundCreate8 failed") ||
      !check(SUCCEEDED(ds->SetCooperativeLevel(GetDesktopWindow(), DSSCL_PRIORITY)),
             "SetCooperativeLevel failed")) {
    return 1;
  }

  DSBUFFERDESC primDesc{};
  primDesc.dwSize = sizeof(DSBUFFERDESC);
  primDesc.dwFlags = DSBCAPS_PRIMARYBUFFER | DSBCAPS_CTRL3D;
  LPDIRECTSOUNDBUFFER primBuf = nullptr;
  LPDIRECTSOUND3DLISTENER listener = nullptr;
  if (!check(SUCCEEDED(ds->CreateSoundBuffer(&primDesc, &primBuf, nullptr)) && primBuf != nullptr,
             "CreateSoundBuffer(PRIMARY) failed") ||
      !check(SUCCEEDED(primBuf->QueryInterface(IID_IDirectSound3DListener,
                                               reinterpret_cast<void**>(&listener))) &&
                 listener != nullptr,
             "QI IDirectSound3DListener failed")) {
    return 1;
  }

  LPKSPROPERTYSET ksPrimary = nullptr;
  bool eax5Supported = false;
  if (SUCCEEDED(
          primBuf->QueryInterface(IID_IKsPropertySet, reinterpret_cast<void**>(&ksPrimary))) &&
      ksPrimary) {
    ULONG sup = 0u;
    if (SUCCEEDED(ksPrimary->QuerySupport(kEax50SlotGuids[0], 0x10002u, &sup)) &&
        (sup & KSPROPERTY_SUPPORT_SET) != 0u) {
      const GUID slotEffs[4] = {kEaxEffectReverb, kEaxEffectEcho, kEaxEffectChorus,
                                kEaxEffectFlanger};
      HRESULT eaxHr = DS_OK;
      for (int s = 0; s < 4; ++s) {
        eaxHr |= ksPrimary->Set(kEax50SlotGuids[s], 0x10002u, nullptr, 0u,
                                const_cast<GUID*>(&slotEffs[s]), sizeof(GUID));
      }
      GUID primarySlot = kEax50SlotGuids[0];
      eaxHr |= ksPrimary->Set(kEax50ContextGuid, 2u, nullptr, 0u, &primarySlot, sizeof(GUID));
      if (SUCCEEDED(eaxHr)) {
        eax5Supported = true;
      }
    }
    if (isDxca && !check(eax5Supported, "EAX 5.0 4-slot setup failed under dxca")) {
      return 1;
    }
    if (!isDxca && !eax5Supported) {
      std::printf("[skip-baseline] EAX 5.0 slots unavailable\n");
    }
  }

  // 3. DirectSound SetFX (all 9 DMOs in 2 batches) + AcquireResources + GetObjectInPath + Custom DMO.
  constexpr uint32_t kRate = 48000u;
  constexpr uint32_t kBufFrames = 24000u;  // 0.5 s
  WAVEFORMATEX wfx{};
  wfx.wFormatTag = WAVE_FORMAT_PCM;
  wfx.nChannels = 2u;
  wfx.nSamplesPerSec = kRate;
  wfx.wBitsPerSample = 16u;
  wfx.nBlockAlign = 4u;
  wfx.nAvgBytesPerSec = kRate * 4u;

  std::vector<int16_t> baseTone(kBufFrames * 2u, 0);
  fillSineStereo16(baseTone.data(), kBufFrames, 0u, 330.0, kRate, 0.20);

  DSBUFFERDESC fxDesc{};
  fxDesc.dwSize = sizeof(DSBUFFERDESC);
  fxDesc.dwFlags = DSBCAPS_CTRLFX | DSBCAPS_CTRLVOLUME | DSBCAPS_GLOBALFOCUS;
  fxDesc.dwBufferBytes = kBufFrames * 4u;
  fxDesc.lpwfxFormat = &wfx;

  LPDIRECTSOUNDBUFFER fxBase = nullptr;
  LPDIRECTSOUNDBUFFER8 fxBuf8 = nullptr;
  if (SUCCEEDED(ds->CreateSoundBuffer(&fxDesc, &fxBase, nullptr)) && fxBase &&
      SUCCEEDED(
          fxBase->QueryInterface(IID_IDirectSoundBuffer8, reinterpret_cast<void**>(&fxBuf8))) &&
      fxBuf8) {
    LPVOID p1 = nullptr;
    DWORD n1 = 0u;
    if (SUCCEEDED(fxBuf8->Lock(0u, fxDesc.dwBufferBytes, &p1, &n1, nullptr, nullptr, 0u)) && p1) {
      std::memcpy(p1, baseTone.data(), n1);
      (void)fxBuf8->Unlock(p1, n1, nullptr, 0u);
    }

    DSEFFECTDESC batch1[4]{};
    DWORD res1[4]{};
    for (int i = 0; i < 4; ++i) {
      batch1[i].dwSize = sizeof(DSEFFECTDESC);
      batch1[i].guidDSFXClass = kAllDmoClsids[i];
    }
    const HRESULT hrSet1 = fxBuf8->SetFX(4u, batch1, res1);
    if (SUCCEEDED(hrSet1)) {
      DWORD acq1[4]{};
      (void)fxBuf8->AcquireResources(DSBPLAY_LOCSOFTWARE, 4u, acq1);
      IDirectSoundFXChorus* fxChorus = nullptr;
      IDirectSoundFXEcho* fxEcho = nullptr;
      if (SUCCEEDED(fxBuf8->GetObjectInPath(GUID_DSFX_STANDARD_CHORUS, 0u, IID_IDirectSoundFXChorus,
                                            reinterpret_cast<void**>(&fxChorus))) &&
          fxChorus) {
        DSFXChorus chP{};
        if (SUCCEEDED(fxChorus->GetAllParameters(&chP))) {
          chP.fWetDryMix = 35.0f;
          chP.fFrequency = 1.5f;
          (void)fxChorus->SetAllParameters(&chP);
        }
        fxChorus->Release();
      } else if (isDxca) {
        check(false, "GetObjectInPath(Chorus) failed");
        return 1;
      }
      if (SUCCEEDED(fxBuf8->GetObjectInPath(GUID_DSFX_STANDARD_ECHO, 0u, IID_IDirectSoundFXEcho,
                                            reinterpret_cast<void**>(&fxEcho))) &&
          fxEcho) {
        DSFXEcho ecP{};
        if (SUCCEEDED(fxEcho->GetAllParameters(&ecP))) {
          ecP.fWetDryMix = 30.0f;
          (void)fxEcho->SetAllParameters(&ecP);
        }
        fxEcho->Release();
      } else if (isDxca) {
        check(false, "GetObjectInPath(Echo) failed");
        return 1;
      }
    } else if (isDxca) {
      check(false, "SetFX batch 1 failed under dxca");
      return 1;
    } else {
      std::printf("[skip-baseline] SetFX batch 1 unavailable (hr=0x%08lx)\n",
                  static_cast<unsigned long>(hrSet1));
    }

    DSEFFECTDESC batch2[5]{};
    DWORD res2[5]{};
    for (int i = 0; i < 5; ++i) {
      batch2[i].dwSize = sizeof(DSEFFECTDESC);
      batch2[i].guidDSFXClass = kAllDmoClsids[4 + i];
    }
    const HRESULT hrSet2 = fxBuf8->SetFX(5u, batch2, res2);
    if (SUCCEEDED(hrSet2)) {
      IDirectSoundFXParamEq* fxEq = nullptr;
      IDirectSoundFXI3DL2Reverb* fxI3d = nullptr;
      if (SUCCEEDED(fxBuf8->GetObjectInPath(GUID_DSFX_STANDARD_PARAMEQ, 0u,
                                            IID_IDirectSoundFXParamEq,
                                            reinterpret_cast<void**>(&fxEq))) &&
          fxEq) {
        DSFXParamEq eqP{1200.0f, 12.0f, 2.5f};
        (void)fxEq->SetAllParameters(&eqP);
        fxEq->Release();
      } else if (isDxca) {
        check(false, "GetObjectInPath(ParamEq) failed");
        return 1;
      }
      if (SUCCEEDED(fxBuf8->GetObjectInPath(GUID_DSFX_STANDARD_I3DL2REVERB, 0u,
                                            IID_IDirectSoundFXI3DL2Reverb,
                                            reinterpret_cast<void**>(&fxI3d))) &&
          fxI3d) {
        (void)fxI3d->SetPreset(1u);
        fxI3d->Release();
      } else if (isDxca) {
        check(false, "GetObjectInPath(I3DL2Reverb) failed");
        return 1;
      }
    } else if (isDxca) {
      check(false, "SetFX batch 2 failed under dxca");
      return 1;
    }

    // Custom in-process COM DMO registered with CoRegisterClassObject + triggered by Lock/Unlock.
    std::atomic<uint32_t> customDmoCalls{0u};
    CustomDmoFactory customFactory(&customDmoCalls);
    DWORD regCookie = 0u;
    if (SUCCEEDED(CoRegisterClassObject(kCustomDmoClsid, &customFactory, CLSCTX_INPROC_SERVER,
                                        REGCLS_MULTIPLEUSE, &regCookie))) {
      DSEFFECTDESC custDesc{};
      custDesc.dwSize = sizeof(DSEFFECTDESC);
      custDesc.guidDSFXClass = kCustomDmoClsid;
      DWORD custRes = 0u;
      if (SUCCEEDED(fxBuf8->SetFX(1u, &custDesc, &custRes))) {
        LPVOID cp1 = nullptr;
        DWORD cn1 = 0u;
        if (SUCCEEDED(fxBuf8->Lock(0u, fxDesc.dwBufferBytes, &cp1, &cn1, nullptr, nullptr, 0u)) &&
            cp1) {
          std::memcpy(cp1, baseTone.data(), cn1);
          (void)fxBuf8->Unlock(cp1, cn1, nullptr, 0u);
        }
        if (isDxca &&
            !check(customDmoCalls.load() >= 1u, "Custom COM DMO Process was not called")) {
          CoRevokeClassObject(regCookie);
          return 1;
        }
      } else if (isDxca) {
        CoRevokeClassObject(regCookie);
        check(false, "SetFX custom COM DMO failed under dxca");
        return 1;
      }
      (void)fxBuf8->SetFX(0u, nullptr, nullptr);
      CoRevokeClassObject(regCookie);
    }

    (void)fxBuf8->Play(0u, 0u, DSBPLAY_LOOPING);
    Sleep(80u);
    (void)fxBuf8->Stop();
    fxBuf8->Release();
  }
  if (fxBase) fxBase->Release();

  // 4. 16-voice workload: 4 streaming circular Notify voices + 12 moving 3D voices (~2.2 seconds).
  struct StreamVoice {
    LPDIRECTSOUNDBUFFER buf = nullptr;
    LPDIRECTSOUNDNOTIFY notify = nullptr;
    HANDLE events[2]{nullptr, nullptr};
    uint32_t nextHalf = 0u;
    uint32_t phase = 0u;
    double freq = 220.0;
    uint32_t notifiesFired = 0u;
  };
  constexpr uint32_t kStreamCount = 4u;
  constexpr uint32_t k3dCount = 12u;
  constexpr uint32_t kStreamFrames = 4800u * 2u;  // 200 ms circular (100 ms per half)
  constexpr uint32_t kStreamBytes = kStreamFrames * 4u;
  constexpr uint32_t kHalfBytes = kStreamBytes / 2u;

  StreamVoice streams[kStreamCount]{};
  for (uint32_t i = 0u; i < kStreamCount; ++i) {
    streams[i].freq = 220.0 + static_cast<double>(i) * 55.0;
    streams[i].events[0] = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    streams[i].events[1] = CreateEventW(nullptr, FALSE, FALSE, nullptr);

    DSBUFFERDESC sd{};
    sd.dwSize = sizeof(DSBUFFERDESC);
    sd.dwFlags = DSBCAPS_CTRLVOLUME | DSBCAPS_CTRLPOSITIONNOTIFY | DSBCAPS_GLOBALFOCUS;
    sd.dwBufferBytes = kStreamBytes;
    sd.lpwfxFormat = &wfx;
    if (!check(SUCCEEDED(ds->CreateSoundBuffer(&sd, &streams[i].buf, nullptr)) && streams[i].buf,
               "CreateSoundBuffer(stream) failed")) {
      return 1;
    }
    if (!check(SUCCEEDED(streams[i].buf->QueryInterface(
                   IID_IDirectSoundNotify, reinterpret_cast<void**>(&streams[i].notify))) &&
                   streams[i].notify,
               "QI IDirectSoundNotify failed")) {
      return 1;
    }
    DSBPOSITIONNOTIFY posN[2] = {
        {kHalfBytes - 4u, streams[i].events[0]},
        {kStreamBytes - 4u, streams[i].events[1]},
    };
    if (!check(SUCCEEDED(streams[i].notify->SetNotificationPositions(2u, posN)),
               "SetNotificationPositions failed")) {
      return 1;
    }
    LPVOID p1 = nullptr;
    DWORD n1 = 0u;
    if (SUCCEEDED(streams[i].buf->Lock(0u, kStreamBytes, &p1, &n1, nullptr, nullptr, 0u)) && p1) {
      fillSineStereo16(static_cast<int16_t*>(p1), kStreamFrames, streams[i].phase, streams[i].freq,
                       kRate, 0.08);
      streams[i].phase += kStreamFrames;
      (void)streams[i].buf->Unlock(p1, n1, nullptr, 0u);
    }
    (void)streams[i].buf->SetVolume(-600);
    (void)streams[i].buf->Play(0u, 0u, DSBPLAY_LOOPING);
  }

  WAVEFORMATEX wfxMono = wfx;
  wfxMono.nChannels = 1u;
  wfxMono.nBlockAlign = 2u;
  wfxMono.nAvgBytesPerSec = kRate * 2u;
  std::vector<int16_t> monoTone(kBufFrames, 0);
  for (uint32_t f = 0u; f < kBufFrames; ++f) {
    const double t = static_cast<double>(f) / static_cast<double>(kRate);
    monoTone[f] =
        static_cast<int16_t>(std::lround(std::sin(6.283185307179586 * 440.0 * t) * 4000.0));
  }

  LPDIRECTSOUNDBUFFER ds3dBufs[k3dCount]{};
  LPDIRECTSOUND3DBUFFER ds3dIfs[k3dCount]{};
  LPKSPROPERTYSET ds3dKs[k3dCount]{};
  for (uint32_t i = 0u; i < k3dCount; ++i) {
    DSBUFFERDESC d3{};
    d3.dwSize = sizeof(DSBUFFERDESC);
    d3.dwFlags = DSBCAPS_CTRL3D | DSBCAPS_CTRLVOLUME | DSBCAPS_CTRLFREQUENCY | DSBCAPS_GLOBALFOCUS;
    d3.dwBufferBytes = kBufFrames * 2u;
    d3.lpwfxFormat = &wfxMono;
    if (!check(SUCCEEDED(ds->CreateSoundBuffer(&d3, &ds3dBufs[i], nullptr)) && ds3dBufs[i],
               "CreateSoundBuffer(3D) failed") ||
        !check(SUCCEEDED(ds3dBufs[i]->QueryInterface(IID_IDirectSound3DBuffer,
                                                     reinterpret_cast<void**>(&ds3dIfs[i]))) &&
                   ds3dIfs[i],
               "QI IDirectSound3DBuffer failed")) {
      return 1;
    }
    LPVOID p1 = nullptr;
    DWORD n1 = 0u;
    if (SUCCEEDED(ds3dBufs[i]->Lock(0u, d3.dwBufferBytes, &p1, &n1, nullptr, nullptr, 0u)) && p1) {
      std::memcpy(p1, monoTone.data(), n1);
      (void)ds3dBufs[i]->Unlock(p1, n1, nullptr, 0u);
    }
    if (eax5Supported &&
        SUCCEEDED(ds3dBufs[i]->QueryInterface(IID_IKsPropertySet,
                                              reinterpret_cast<void**>(&ds3dKs[i]))) &&
        ds3dKs[i]) {
      (void)ds3dKs[i]->Set(kEax50SourceGuid, 0x1Bu, nullptr, 0u,
                           const_cast<GUID*>(&kEax50SlotGuids[i % 4u]), sizeof(GUID));
    }
    (void)ds3dBufs[i]->SetVolume(-900);
    (void)ds3dBufs[i]->Play(0u, 0u, DSBPLAY_LOOPING);
  }

  std::vector<double> tickUs;
  tickUs.reserve(125u);
  for (int tick = 0; tick < 125; ++tick) {
    LARGE_INTEGER t0{};
    QueryPerformanceCounter(&t0);

    const float phase = static_cast<float>(tick) * 0.05f;
    (void)listener->SetPosition(0.3f * std::sin(phase * 0.25f), 0.0f,
                                0.3f * std::cos(phase * 0.25f), DS3D_DEFERRED);
    for (uint32_t i = 0u; i < k3dCount; ++i) {
      const float ang =
          (6.2831853f * static_cast<float>(i)) / static_cast<float>(k3dCount) + phase * 0.4f;
      const float r = 2.0f + 0.2f * static_cast<float>(i);
      (void)ds3dIfs[i]->SetPosition(r * std::cos(ang), 0.0f, r * std::sin(ang), DS3D_DEFERRED);
    }
    (void)listener->CommitDeferredSettings();

    if (eax5Supported && ksPrimary && (tick % 15) == 0) {
      const int32_t roomMb = -1200 + ((tick * 17) % 800);
      (void)ksPrimary->Set(kEax50SlotGuids[0], 5u, nullptr, 0u, const_cast<int32_t*>(&roomMb),
                           sizeof(roomMb));
      const float echoDelay = 0.08f + 0.02f * static_cast<float>((tick / 15) % 5);
      (void)ksPrimary->Set(kEax50SlotGuids[1], 2u, nullptr, 0u, const_cast<float*>(&echoDelay),
                           sizeof(echoDelay));
    }

    // Service circular Notify streaming buffers.
    for (uint32_t i = 0u; i < kStreamCount; ++i) {
      for (int h = 0; h < 2; ++h) {
        if (WaitForSingleObject(streams[i].events[h], 0u) == WAIT_OBJECT_0) {
          ++streams[i].notifiesFired;
          const DWORD offset = (h == 0) ? 0u : kHalfBytes;
          LPVOID p1 = nullptr;
          DWORD n1 = 0u;
          if (SUCCEEDED(streams[i].buf->Lock(offset, kHalfBytes, &p1, &n1, nullptr, nullptr, 0u)) &&
              p1) {
            fillSineStereo16(static_cast<int16_t*>(p1), n1 / 4u, streams[i].phase, streams[i].freq,
                             kRate, 0.08);
            streams[i].phase += n1 / 4u;
            (void)streams[i].buf->Unlock(p1, n1, nullptr, 0u);
          }
        }
      }
    }

    LARGE_INTEGER t1{};
    QueryPerformanceCounter(&t1);
    tickUs.push_back(qpcToUs(t1.QuadPart - t0.QuadPart, qpcFreq));
    Sleep(18u);
  }

  uint32_t totalNotifies = 0u;
  for (uint32_t i = 0u; i < kStreamCount; ++i) {
    totalNotifies += streams[i].notifiesFired;
    (void)streams[i].buf->Stop();
    streams[i].notify->Release();
    streams[i].buf->Release();
    CloseHandle(streams[i].events[0]);
    CloseHandle(streams[i].events[1]);
  }
  if (!check(totalNotifies >= 8u,
             "DirectSound circular IDirectSoundNotify events did not advance")) {
    return 1;
  }

  for (uint32_t i = 0u; i < k3dCount; ++i) {
    (void)ds3dBufs[i]->Stop();
    if (ds3dKs[i]) ds3dKs[i]->Release();
    ds3dIfs[i]->Release();
    ds3dBufs[i]->Release();
  }
  if (ksPrimary) ksPrimary->Release();
  listener->Release();
  primBuf->Release();
  ds->Release();
  FreeLibrary(modDs);
  CoUninitialize();

  std::sort(tickUs.begin(), tickUs.end());
  std::printf(
      "[dsound-fx-harness] PASS dxca=%d eax5=%d notifies=%u tick_p50=%.1fus "
      "tick_p99=%.1fus tick_max=%.1fus\n",
      isDxca ? 1 : 0, eax5Supported ? 1 : 0, static_cast<unsigned>(totalNotifies),
      percentileSorted(tickUs, 0.50), percentileSorted(tickUs, 0.99),
      tickUs.empty() ? 0.0 : tickUs.back());
  return 0;
}
