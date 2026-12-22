// SPDX-License-Identifier: LGPL-2.1-or-later
#define WIN32_LEAN_AND_MEAN
#define INITGUID

#include <windows.h>
#include <objbase.h>
#include <mmreg.h>
#include <ksmedia.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <audiopolicy.h>
#include <endpointvolume.h>
#include <spatialaudioclient.h>
#include <propsys.h>

#ifndef __IAudioMeterInformation_INTERFACE_DEFINED__
#define __IAudioMeterInformation_INTERFACE_DEFINED__
DEFINE_GUID(IID_IAudioMeterInformation, 0xc02216f6, 0x8c67, 0x4b5b, 0x9d, 0x00, 0xd0, 0x08, 0xe7,
            0x3e, 0x00, 0x64);
MIDL_INTERFACE("c02216f6-8c67-4b5b-9d00-d008e73e0064")
IAudioMeterInformation : public IUnknown {
  virtual HRESULT STDMETHODCALLTYPE GetPeakValue(float* pfPeak) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetMeteringChannelCount(UINT * pnChannels) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetChannelsPeakValues(UINT32 u32ChannelCount,
                                                          float* afPeakValues) = 0;
  virtual HRESULT STDMETHODCALLTYPE QueryHardwareSupport(DWORD * pdwHardwareSupportMask) = 0;
};
#endif

#ifndef __IPolicyConfig_INTERFACE_DEFINED__
#define __IPolicyConfig_INTERFACE_DEFINED__
DEFINE_GUID(CLSID_CPolicyConfigClient, 0x870af99c, 0x171d, 0x4f9e, 0xaf, 0x0d, 0xe6, 0x3d, 0xf4,
            0x0c, 0x2b, 0xc9);
DEFINE_GUID(IID_IPolicyConfig, 0xf8679f50, 0x850a, 0x41cf, 0x9c, 0x72, 0x43, 0x0f, 0x29, 0x02, 0x90,
            0xc8);
DEFINE_GUID(IID_IPolicyConfigVista, 0x568b9108, 0x44bf, 0x40b4, 0x90, 0x06, 0x86, 0xaf, 0xe5, 0xb5,
            0xa6, 0x20);
typedef struct _DeviceShareMode {
  UINT32 value;
} DeviceShareMode;
MIDL_INTERFACE("f8679f50-850a-41cf-9c72-430f290290c8")
IPolicyConfig : public IUnknown {
  virtual HRESULT STDMETHODCALLTYPE GetMixFormat(PCWSTR, WAVEFORMATEX**) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetDeviceFormat(PCWSTR, INT, WAVEFORMATEX**) = 0;
  virtual HRESULT STDMETHODCALLTYPE ResetDeviceFormat(PCWSTR) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetDeviceFormat(PCWSTR, WAVEFORMATEX*, WAVEFORMATEX*) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetProcessingPeriod(PCWSTR, INT, INT64*, INT64*) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetProcessingPeriod(PCWSTR, INT64*) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetShareMode(PCWSTR, DeviceShareMode*) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetShareMode(PCWSTR, DeviceShareMode*) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetPropertyValue(PCWSTR, BOOL, const PROPERTYKEY*,
                                                     PROPVARIANT*) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetPropertyValue(PCWSTR, BOOL, const PROPERTYKEY*,
                                                     PROPVARIANT*) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetDefaultEndpoint(PCWSTR, ERole) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetEndpointVisibility(PCWSTR, INT) = 0;
};
MIDL_INTERFACE("568b9108-44bf-40b4-9006-86afe5b5a620")
IPolicyConfigVista : public IUnknown {
  virtual HRESULT STDMETHODCALLTYPE GetMixFormat(PCWSTR, WAVEFORMATEX**) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetDeviceFormat(PCWSTR, INT, WAVEFORMATEX**) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetDeviceFormat(PCWSTR, WAVEFORMATEX*, WAVEFORMATEX*) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetProcessingPeriod(PCWSTR, INT, INT64*, INT64*) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetProcessingPeriod(PCWSTR, INT64*) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetShareMode(PCWSTR, DeviceShareMode*) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetShareMode(PCWSTR, DeviceShareMode*) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetPropertyValue(PCWSTR, const PROPERTYKEY*, PROPVARIANT*) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetPropertyValue(PCWSTR, const PROPERTYKEY*, PROPVARIANT*) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetDefaultEndpoint(PCWSTR, ERole) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetEndpointVisibility(PCWSTR, INT) = 0;
};
#endif

#ifndef __ISpatialAudioMetadataClient_INTERFACE_DEFINED__
#define __ISpatialAudioMetadataClient_INTERFACE_DEFINED__
DEFINE_GUID(IID_ISpatialAudioMetadataItems, 0xbcd7c78f, 0x3098, 0x422c, 0xb5, 0x47, 0xa2, 0xf2,
            0x5a, 0x38, 0x12, 0x69);
DEFINE_GUID(IID_ISpatialAudioMetadataItemsBuffer, 0x42640a16, 0xe1bd, 0x42d9, 0x9f, 0xf6, 0x03,
            0x1a, 0xb7, 0x1a, 0x2d, 0xba);
DEFINE_GUID(IID_ISpatialAudioMetadataWriter, 0x1b17ca01, 0x2955, 0x444d, 0xa4, 0x30, 0x53, 0x7d,
            0xc5, 0x89, 0xa8, 0x44);
DEFINE_GUID(IID_ISpatialAudioMetadataReader, 0xb78e86a2, 0x31d9, 0x4c32, 0x94, 0xd2, 0x7d, 0xf4,
            0x0f, 0xc7, 0xeb, 0xec);
DEFINE_GUID(IID_ISpatialAudioMetadataCopier, 0xd224b233, 0xe251, 0x4fd0, 0x9c, 0xa2, 0xd5, 0xec,
            0xf9, 0xa6, 0x84, 0x04);
DEFINE_GUID(IID_ISpatialAudioMetadataClient, 0x777d4a3b, 0xf6ff, 0x4a26, 0x85, 0xdc, 0x68, 0xd7,
            0xcd, 0xed, 0xa1, 0xd4);
typedef enum SpatialAudioMetadataWriterOverflowMode {
  SpatialAudioMetadataWriterOverflow_Fail = 0,
  SpatialAudioMetadataWriterOverflow_MergeWithNew = 1,
  SpatialAudioMetadataWriterOverflow_MergeWithLast = 2,
} SpatialAudioMetadataWriterOverflowMode;
typedef enum SpatialAudioMetadataCopyMode {
  SpatialAudioMetadataCopy_Overwrite = 0,
  SpatialAudioMetadataCopy_Append = 1,
  SpatialAudioMetadataCopy_AppendMergeWithLast = 2,
  SpatialAudioMetadataCopy_AppendMergeWithFirst = 3,
} SpatialAudioMetadataCopyMode;
typedef struct SpatialAudioMetadataItemsInfo {
  UINT16 FrameCount;
  UINT16 ItemCount;
  UINT16 MaxItemCount;
  UINT32 MaxValueBufferLength;
} SpatialAudioMetadataItemsInfo;
MIDL_INTERFACE("bcd7c78f-3098-422c-b547-a2f25a381269")
ISpatialAudioMetadataItems : public IUnknown {
  virtual HRESULT STDMETHODCALLTYPE GetFrameCount(UINT16 * frameCount) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetItemCount(UINT16 * itemCount) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetMaxItemCount(UINT16 * maxItemCount) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetMaxValueBufferLength(UINT32 * maxValueBufferLength) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetInfo(SpatialAudioMetadataItemsInfo * info) = 0;
};
MIDL_INTERFACE("42640a16-e1bd-42d9-9ff6-031ab71a2dba")
ISpatialAudioMetadataItemsBuffer : public IUnknown {
  virtual HRESULT STDMETHODCALLTYPE AttachToBuffer(BYTE * buffer, UINT32 bufferLength) = 0;
  virtual HRESULT STDMETHODCALLTYPE AttachToPopulatedBuffer(BYTE * buffer, UINT32 bufferLength) = 0;
  virtual HRESULT STDMETHODCALLTYPE DetachBuffer() = 0;
};
MIDL_INTERFACE("1b17ca01-2955-444d-a430-537dc589a844")
ISpatialAudioMetadataWriter : public IUnknown {
  virtual HRESULT STDMETHODCALLTYPE Open(ISpatialAudioMetadataItems * metadataItems) = 0;
  virtual HRESULT STDMETHODCALLTYPE WriteNextItem(UINT16 frameOffset) = 0;
  virtual HRESULT STDMETHODCALLTYPE WriteNextItemCommand(BYTE commandID, const void* valueBuffer,
                                                         UINT32 valueBufferLength) = 0;
  virtual HRESULT STDMETHODCALLTYPE Close() = 0;
};
MIDL_INTERFACE("b78e86a2-31d9-4c32-94d2-7df40fc7ebec")
ISpatialAudioMetadataReader : public IUnknown {
  virtual HRESULT STDMETHODCALLTYPE Open(ISpatialAudioMetadataItems * metadataItems) = 0;
  virtual HRESULT STDMETHODCALLTYPE Close() = 0;
  virtual HRESULT STDMETHODCALLTYPE ReadItemCountInFrames(UINT16 readFrameCount,
                                                          UINT16 * itemCount) = 0;
  virtual HRESULT STDMETHODCALLTYPE ReadNextItem(UINT8 * commandCount, UINT16 * frameOffset) = 0;
  virtual HRESULT STDMETHODCALLTYPE ReadNextItemCommand(BYTE * commandID, void* valueBuffer,
                                                        UINT32 maxValueBufferLength,
                                                        UINT32* valueBufferLength) = 0;
};
MIDL_INTERFACE("d224b233-e251-4fd0-9ca2-d5ecf9a68404")
ISpatialAudioMetadataCopier : public IUnknown {
  virtual HRESULT STDMETHODCALLTYPE Open(ISpatialAudioMetadataItems * metadataItems) = 0;
  virtual HRESULT STDMETHODCALLTYPE CopyMetadataForFrames(
      UINT16 copyFrameCount, SpatialAudioMetadataCopyMode copyMode,
      ISpatialAudioMetadataItems * dstMetadataItems, UINT16 * itemsCopied) = 0;
  virtual HRESULT STDMETHODCALLTYPE Close() = 0;
};
MIDL_INTERFACE("777d4a3b-f6ff-4a26-85dc-68d7cdeda1d4")
ISpatialAudioMetadataClient : public IUnknown {
  virtual HRESULT STDMETHODCALLTYPE GetSpatialAudioMetadataItemsBufferLength(
      UINT16 maxItemCount, UINT32 * bufferLength) = 0;
  virtual HRESULT STDMETHODCALLTYPE ActivateSpatialAudioMetadataItems(
      UINT16 maxItemCount, UINT16 frameCount,
      ISpatialAudioMetadataItemsBuffer * *metadataItemsBuffer,
      ISpatialAudioMetadataItems * *metadataItems) = 0;
  virtual HRESULT STDMETHODCALLTYPE ActivateSpatialAudioMetadataWriter(
      SpatialAudioMetadataWriterOverflowMode overflowMode,
      ISpatialAudioMetadataWriter * *metadataWriter) = 0;
  virtual HRESULT STDMETHODCALLTYPE ActivateSpatialAudioMetadataReader(ISpatialAudioMetadataReader *
                                                                       *metadataReader) = 0;
  virtual HRESULT STDMETHODCALLTYPE ActivateSpatialAudioMetadataCopier(ISpatialAudioMetadataCopier *
                                                                       *metadataCopier) = 0;
};
#endif

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

namespace {

bool check(bool cond, const char* msg) {
  if (!cond) {
    std::fprintf(stderr, "[wasapi-mmcss-harness] FAIL: %s\n", msg);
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

struct AvrtApi {
  using FnSetCharW = HANDLE(WINAPI*)(LPCWSTR, LPDWORD);
  using FnSetPrio = WINBOOL(WINAPI*)(HANDLE, int32_t);
  using FnRevert = WINBOOL(WINAPI*)(HANDLE);
  using FnQueryResp = WINBOOL(WINAPI*)(HANDLE, PULONG);
  using FnCreateGrp = WINBOOL(WINAPI*)(PHANDLE, PLARGE_INTEGER, GUID*, PLARGE_INTEGER);
  using FnJoinGrp = WINBOOL(WINAPI*)(PHANDLE, GUID*, WINBOOL);
  using FnWaitGrp = WINBOOL(WINAPI*)(HANDLE);
  using FnLeaveGrp = WINBOOL(WINAPI*)(HANDLE);
  using FnDelGrp = WINBOOL(WINAPI*)(HANDLE);

  HMODULE mod = nullptr;
  FnSetCharW setCharW = nullptr;
  FnSetPrio setPrio = nullptr;
  FnRevert revert = nullptr;
  FnQueryResp queryResp = nullptr;
  FnCreateGrp createGrp = nullptr;
  FnJoinGrp joinGrp = nullptr;
  FnWaitGrp waitGrp = nullptr;
  FnLeaveGrp leaveGrp = nullptr;
  FnDelGrp delGrp = nullptr;

  bool load() {
    mod = LoadLibraryA("avrt.dll");
    if (!mod) {
      return false;
    }
    setCharW = reinterpret_cast<FnSetCharW>(GetProcAddress(mod, "AvSetMmThreadCharacteristicsW"));
    setPrio = reinterpret_cast<FnSetPrio>(GetProcAddress(mod, "AvSetMmThreadPriority"));
    revert = reinterpret_cast<FnRevert>(GetProcAddress(mod, "AvRevertMmThreadCharacteristics"));
    queryResp = reinterpret_cast<FnQueryResp>(GetProcAddress(mod, "AvQuerySystemResponsiveness"));
    createGrp = reinterpret_cast<FnCreateGrp>(GetProcAddress(mod, "AvRtCreateThreadOrderingGroup"));
    joinGrp = reinterpret_cast<FnJoinGrp>(GetProcAddress(mod, "AvRtJoinThreadOrderingGroup"));
    waitGrp = reinterpret_cast<FnWaitGrp>(GetProcAddress(mod, "AvRtWaitOnThreadOrderingGroup"));
    leaveGrp = reinterpret_cast<FnLeaveGrp>(GetProcAddress(mod, "AvRtLeaveThreadOrderingGroup"));
    delGrp = reinterpret_cast<FnDelGrp>(GetProcAddress(mod, "AvRtDeleteThreadOrderingGroup"));
    return setCharW && setPrio && revert && queryResp && createGrp && joinGrp && waitGrp &&
           leaveGrp && delGrp;
  }
};

class EndpointVolumeCallback final : public IAudioEndpointVolumeCallback {
public:
  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IAudioEndpointVolumeCallback)) {
      *ppv = static_cast<IAudioEndpointVolumeCallback*>(this);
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
  HRESULT STDMETHODCALLTYPE OnNotify(PAUDIO_VOLUME_NOTIFICATION_DATA pNotify) override {
    if (pNotify) {
      lastVol_ = pNotify->fMasterVolume;
    }
    notifyCount.fetch_add(1u, std::memory_order_acq_rel);
    return S_OK;
  }

  std::atomic<uint32_t> notifyCount{0u};
  float lastVol_ = 0.0f;

private:
  LONG ref_ = 1;
};

struct CpuBurnCtx {
  std::atomic<bool> stop{false};
};

DWORD WINAPI cpuBurnProc(LPVOID param) {
  auto* ctx = static_cast<CpuBurnCtx*>(param);
  volatile double acc = 1.0;
  uint32_t iter = 0u;
  while (!ctx->stop.load(std::memory_order_acquire)) {
    acc = std::sin(acc + 0.1234567) * 1.0001 + 0.5;
    ++iter;
    if ((iter & 0xFFFu) == 0u) {
      Sleep(0u);
    }
  }
  return static_cast<DWORD>(acc);
}

void writeRenderFloat32(float* dst, uint32_t frames, uint32_t channels, uint32_t& phaseFrame,
                        uint32_t sr) {
  constexpr double kTwoPi = 6.28318530717958647692;
  for (uint32_t i = 0u; i < frames; ++i) {
    const double t = static_cast<double>(phaseFrame + i) / static_cast<double>(sr);
    const float v = static_cast<float>(0.32 * std::sin(kTwoPi * 330.0 * t) +
                                       0.16 * std::sin(kTwoPi * 495.0 * t));
    for (uint32_t c = 0u; c < channels; ++c) {
      dst[i * channels + c] = v;
    }
  }
  phaseFrame += frames;
}

void writeRenderPcm16(int16_t* dst, uint32_t frames, uint32_t channels, uint32_t& phaseFrame,
                      uint32_t sr) {
  constexpr double kTwoPi = 6.28318530717958647692;
  for (uint32_t i = 0u; i < frames; ++i) {
    const double t = static_cast<double>(phaseFrame + i) / static_cast<double>(sr);
    const int16_t v = static_cast<int16_t>(std::lround(
        (0.32 * std::sin(kTwoPi * 330.0 * t) + 0.16 * std::sin(kTwoPi * 495.0 * t)) * 32767.0));
    for (uint32_t c = 0u; c < channels; ++c) {
      dst[i * channels + c] = v;
    }
  }
  phaseFrame += frames;
}

using FnDllGetClassObject = HRESULT(WINAPI*)(REFCLSID, REFIID, void**);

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

  HMODULE mmdevapiMod = LoadLibraryA("mmdevapi.dll");
  if (!check(mmdevapiMod != nullptr, "LoadLibraryA(mmdevapi.dll) failed")) {
    CoUninitialize();
    return 1;
  }
  const bool isDxca = (GetModuleHandleA("winedxca.dll") != nullptr);
  if (!check(!expectDxca || isDxca, "DXCA_METRICS=1 set but winedxca.dll not loaded")) {
    CoUninitialize();
    return 1;
  }

  // 1. avrt.dll MMCSS lifecycle + ordering groups.
  AvrtApi avrt{};
  const bool avrtOk = avrt.load();
  if (isDxca && !check(avrtOk, "avrt.dll missing exports under dxca")) {
    return 1;
  }
  HANDLE avrtTask = nullptr;
  DWORD taskIndex = 0u;
  if (avrtOk) {
    avrtTask = avrt.setCharW(L"Pro Audio", &taskIndex);
    if (isDxca) {
      if (!check(avrtTask != nullptr && taskIndex > 0u, "AvSetMmThreadCharacteristicsW failed") ||
          !check(avrt.setPrio(avrtTask, 2 /* AVRT_PRIORITY_CRITICAL */) != FALSE,
                 "AvSetMmThreadPriority failed")) {
        return 1;
      }
      ULONG resp = 0u;
      if (!check(avrt.queryResp(avrtTask, &resp) != FALSE && resp > 0u,
                 "AvQuerySystemResponsiveness failed")) {
        return 1;
      }
      LARGE_INTEGER period{};
      period.QuadPart = 100000;
      LARGE_INTEGER timeout{};
      timeout.QuadPart = 500000;
      GUID grpGuid{};
      HANDLE hGrp = nullptr;
      HANDLE hJoin = nullptr;
      if (!check(avrt.createGrp(&hGrp, &period, &grpGuid, &timeout) != FALSE && hGrp != nullptr,
                 "AvRtCreateThreadOrderingGroup failed") ||
          !check(avrt.joinGrp(&hJoin, &grpGuid, FALSE) != FALSE && hJoin != nullptr,
                 "AvRtJoinThreadOrderingGroup failed") ||
          !check(avrt.waitGrp(hJoin) != FALSE, "AvRtWaitOnThreadOrderingGroup failed") ||
          !check(avrt.leaveGrp(hJoin) != FALSE, "AvRtLeaveThreadOrderingGroup failed") ||
          !check(avrt.delGrp(hGrp) != FALSE, "AvRtDeleteThreadOrderingGroup failed")) {
        return 1;
      }
    } else if (!avrtTask) {
      std::printf("[skip-baseline] AvSetMmThreadCharacteristicsW unavailable\n");
    }
  } else {
    std::printf("[skip-baseline] avrt.dll missing exports\n");
  }

  // 2. Enumerator & default render endpoint.
  IMMDeviceEnumerator* enumerator = nullptr;
  if (!check(SUCCEEDED(CoCreateInstance(CLSID_MMDeviceEnumerator, nullptr, CLSCTX_INPROC_SERVER,
                                        IID_IMMDeviceEnumerator,
                                        reinterpret_cast<void**>(&enumerator))) &&
                 enumerator != nullptr,
             "CoCreateInstance(MMDeviceEnumerator) failed")) {
    return 1;
  }
  if (isDxca) {
    HMODULE hMm = GetModuleHandleA("mmdevapi.dll");
    const struct {
      WORD ord;
      const char* name;
    } mmExports[] = {
        {17, "ActivateAudioInterfaceAsync"},
        {18, "DllCanUnloadNow"},
        {19, "DllGetClassObject"},
        {20, "DllRegisterServer"},
        {21, "DllUnregisterServer"},
        {22, "DriverProc"},
        {23, "auxMessage"},
        {24, "midMessage"},
        {25, "modMessage"},
    };
    for (const auto& ex : mmExports) {
      FARPROC byName = hMm ? GetProcAddress(hMm, ex.name) : nullptr;
      FARPROC byOrd = hMm ? GetProcAddress(hMm, MAKEINTRESOURCEA(ex.ord)) : nullptr;
      if (!check(byName != nullptr && byOrd == byName, "mmdevapi.dll ordinal @17..@25 mismatch")) {
        return 1;
      }
    }
  }
  IMMDevice* renderDev = nullptr;
  if (!check(SUCCEEDED(enumerator->GetDefaultAudioEndpoint(eRender, eConsole, &renderDev)) &&
                 renderDev != nullptr,
             "GetDefaultAudioEndpoint(eRender) failed")) {
    return 1;
  }
  LPWSTR renderId = nullptr;
  if (!check(SUCCEEDED(renderDev->GetId(&renderId)) && renderId != nullptr, "GetId failed")) {
    return 1;
  }

  // 3. FMOD/Wwise-style Event-Driven Shared Render under CPU contention.
  IAudioClient* renderClientDev = nullptr;
  if (!check(SUCCEEDED(renderDev->Activate(IID_IAudioClient, CLSCTX_ALL, nullptr,
                                           reinterpret_cast<void**>(&renderClientDev))) &&
                 renderClientDev != nullptr,
             "Activate(IAudioClient) failed")) {
    return 1;
  }

  WAVEFORMATEX* mixFmt = nullptr;
  if (!check(SUCCEEDED(renderClientDev->GetMixFormat(&mixFmt)) && mixFmt != nullptr,
             "GetMixFormat failed")) {
    return 1;
  }
  const uint32_t sr = mixFmt->nSamplesPerSec;
  const uint32_t ch = mixFmt->nChannels;
  const bool isFloat =
      (mixFmt->wFormatTag == WAVE_FORMAT_IEEE_FLOAT) ||
      (mixFmt->wFormatTag == WAVE_FORMAT_EXTENSIBLE && mixFmt->wBitsPerSample == 32u);

  hr = renderClientDev->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_EVENTCALLBACK,
                                   400000, 100000, mixFmt, nullptr);
  if (!check(SUCCEEDED(hr), "Shared EVENTCALLBACK Initialize failed")) {
    return 1;
  }
  UINT32 bufFrames = 0u;
  if (!check(SUCCEEDED(renderClientDev->GetBufferSize(&bufFrames)) && bufFrames >= 256u,
             "GetBufferSize failed")) {
    return 1;
  }
  HANDLE hRenderEv = CreateEventW(nullptr, FALSE, FALSE, nullptr);
  if (!check(hRenderEv != nullptr && SUCCEEDED(renderClientDev->SetEventHandle(hRenderEv)),
             "SetEventHandle failed")) {
    return 1;
  }
  IAudioRenderClient* rc = nullptr;
  IAudioClock* clock = nullptr;
  if (!check(SUCCEEDED(renderClientDev->GetService(IID_IAudioRenderClient,
                                                   reinterpret_cast<void**>(&rc))) &&
                 SUCCEEDED(renderClientDev->GetService(IID_IAudioClock,
                                                       reinterpret_cast<void**>(&clock))),
             "GetService(RenderClient/Clock) failed")) {
    return 1;
  }

  // Test IAudioClockAdjustment when present.
  IAudioClockAdjustment* clockAdj = nullptr;
  if (SUCCEEDED(renderClientDev->GetService(IID_IAudioClockAdjustment,
                                            reinterpret_cast<void**>(&clockAdj))) &&
      clockAdj) {
    const HRESULT hrAdj = clockAdj->SetSampleRate(static_cast<float>(sr));
    if (isDxca && !check(SUCCEEDED(hrAdj), "IAudioClockAdjustment::SetSampleRate failed")) {
      return 1;
    }
    clockAdj->Release();
  } else if (isDxca) {
    check(false, "IAudioClockAdjustment missing under dxca");
    return 1;
  } else {
    std::printf("[skip-baseline] IAudioClockAdjustment not implemented\n");
  }

  // Pre-roll buffer.
  BYTE* pInit = nullptr;
  uint32_t phaseFrame = 0u;
  if (!check(SUCCEEDED(rc->GetBuffer(bufFrames, &pInit)) && pInit != nullptr,
             "Pre-roll GetBuffer")) {
    return 1;
  }
  if (isFloat) {
    writeRenderFloat32(reinterpret_cast<float*>(pInit), bufFrames, ch, phaseFrame, sr);
  } else {
    writeRenderPcm16(reinterpret_cast<int16_t*>(pInit), bufFrames, ch, phaseFrame, sr);
  }
  if (!check(SUCCEEDED(rc->ReleaseBuffer(bufFrames, 0u)), "Pre-roll ReleaseBuffer")) {
    return 1;
  }

  // Launch 2 CPU contention threads while streaming WASAPI for ~2.5s.
  CpuBurnCtx burnCtx{};
  HANDLE burnThreads[2] = {
      CreateThread(nullptr, 0u, cpuBurnProc, &burnCtx, 0u, nullptr),
      CreateThread(nullptr, 0u, cpuBurnProc, &burnCtx, 0u, nullptr),
  };

  if (!check(SUCCEEDED(renderClientDev->Start()), "IAudioClient::Start failed")) {
    return 1;
  }

  // Activate IAudioEndpointVolume / Ex & IAudioMeterInformation while stream is live.
  IAudioEndpointVolume* epVol = nullptr;
  EndpointVolumeCallback epCb{};
  bool epVolRegistered = false;
  if (SUCCEEDED(renderDev->Activate(IID_IAudioEndpointVolume, CLSCTX_ALL, nullptr,
                                    reinterpret_cast<void**>(&epVol))) &&
      epVol) {
    IAudioEndpointVolumeEx* epVolEx = nullptr;
    const HRESULT hrEx =
        epVol->QueryInterface(IID_IAudioEndpointVolumeEx, reinterpret_cast<void**>(&epVolEx));
    if (isDxca &&
        !check(SUCCEEDED(hrEx) && epVolEx != nullptr, "QI IAudioEndpointVolumeEx failed")) {
      return 1;
    }
    if (SUCCEEDED(epVol->RegisterControlChangeNotify(&epCb))) {
      epVolRegistered = true;
    }
    float origVol = 1.0f;
    (void)epVol->GetMasterVolumeLevelScalar(&origVol);
    const HRESULT hrSet = epVol->SetMasterVolumeLevelScalar(0.85f, nullptr);
    float gotVol = 0.0f;
    (void)epVol->GetMasterVolumeLevelScalar(&gotVol);
    (void)epVol->SetMasterVolumeLevelScalar(origVol > 0.1f ? origVol : 1.0f, nullptr);
    if (isDxca &&
        (!check(SUCCEEDED(hrSet) && std::fabs(gotVol - 0.85f) < 0.02f,
                "IAudioEndpointVolume scalar round-trip failed") ||
         !check(epCb.notifyCount.load() >= 1u, "IAudioEndpointVolumeCallback did not fire"))) {
      return 1;
    }
    if (epVolEx) epVolEx->Release();
  } else if (isDxca) {
    check(false, "IAudioEndpointVolume activation failed under dxca");
    return 1;
  } else {
    std::printf("[skip-baseline] IAudioEndpointVolume unavailable\n");
  }

  IAudioMeterInformation* meterInfo = nullptr;
  if (SUCCEEDED(renderDev->Activate(IID_IAudioMeterInformation, CLSCTX_ALL, nullptr,
                                    reinterpret_cast<void**>(&meterInfo))) &&
      meterInfo) {
    UINT meterCh = 0u;
    float peak = 0.0f;
    if (isDxca && !check(SUCCEEDED(meterInfo->GetMeteringChannelCount(&meterCh)) && meterCh == 2u &&
                             SUCCEEDED(meterInfo->GetPeakValue(&peak)),
                         "IAudioMeterInformation query failed")) {
      return 1;
    }
  } else if (isDxca) {
    check(false, "IAudioMeterInformation activation failed under dxca");
    return 1;
  } else {
    std::printf("[skip-baseline] IAudioMeterInformation unavailable\n");
  }

  // Open secondary loopback client while primary render plays.
  IAudioClient* loopbackClient = nullptr;
  IAudioCaptureClient* loopbackCap = nullptr;
  bool loopbackReady = false;
  if (SUCCEEDED(renderDev->Activate(IID_IAudioClient, CLSCTX_ALL, nullptr,
                                    reinterpret_cast<void**>(&loopbackClient))) &&
      loopbackClient) {
    if (SUCCEEDED(loopbackClient->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_LOOPBACK,
                                             400000, 0, mixFmt, nullptr)) &&
        SUCCEEDED(loopbackClient->GetService(IID_IAudioCaptureClient,
                                             reinterpret_cast<void**>(&loopbackCap))) &&
        loopbackCap && SUCCEEDED(loopbackClient->Start())) {
      loopbackReady = true;
    } else if (isDxca) {
      check(false, "AUDCLNT_STREAMFLAGS_LOOPBACK setup failed under dxca");
      return 1;
    } else {
      std::printf("[skip-baseline] Loopback client setup skipped\n");
    }
  }

  // Stream event-driven WASAPI for ~2.2 seconds under CPU burn.
  std::vector<double> wakeGapUs;
  wakeGapUs.reserve(240u);
  double loopSumSq = 0.0;
  uint64_t loopSamples = 0u;
  float maxMeterPeak = 0.0f;

  LARGE_INTEGER prevWake{};
  QueryPerformanceCounter(&prevWake);
  UINT64 prevClockPos = 0u;

  for (int iter = 0; iter < 220; ++iter) {
    const DWORD w = WaitForSingleObject(hRenderEv, 500u);
    if (!check(w == WAIT_OBJECT_0, "WASAPI EVENTCALLBACK timed out")) {
      burnCtx.stop.store(true, std::memory_order_release);
      return 1;
    }
    LARGE_INTEGER nowWake{};
    QueryPerformanceCounter(&nowWake);
    if (iter > 0) {
      wakeGapUs.push_back(qpcToUs(nowWake.QuadPart - prevWake.QuadPart, qpcFreq));
    }
    prevWake = nowWake;

    UINT32 padding = 0u;
    if (!check(SUCCEEDED(renderClientDev->GetCurrentPadding(&padding)),
               "GetCurrentPadding failed")) {
      return 1;
    }
    const UINT32 avail = (bufFrames > padding) ? (bufFrames - padding) : 0u;
    if (avail > 0u) {
      BYTE* pBuf = nullptr;
      if (!check(SUCCEEDED(rc->GetBuffer(avail, &pBuf)) && pBuf != nullptr, "Render GetBuffer")) {
        return 1;
      }
      if (isFloat) {
        writeRenderFloat32(reinterpret_cast<float*>(pBuf), avail, ch, phaseFrame, sr);
      } else {
        writeRenderPcm16(reinterpret_cast<int16_t*>(pBuf), avail, ch, phaseFrame, sr);
      }
      if (!check(SUCCEEDED(rc->ReleaseBuffer(avail, 0u)), "Render ReleaseBuffer")) {
        return 1;
      }
    }

    UINT64 pos = 0u;
    if (SUCCEEDED(clock->GetPosition(&pos, nullptr))) {
      if (!check(pos >= prevClockPos, "IAudioClock::GetPosition regressed")) {
        return 1;
      }
      prevClockPos = pos;
    }
    if (meterInfo) {
      float pk = 0.0f;
      if (SUCCEEDED(meterInfo->GetPeakValue(&pk)) && pk > maxMeterPeak) {
        maxMeterPeak = pk;
      }
    }
    if (loopbackReady) {
      UINT32 pktFrames = 0u;
      if (SUCCEEDED(loopbackCap->GetNextPacketSize(&pktFrames)) && pktFrames > 0u) {
        BYTE* capPtr = nullptr;
        UINT32 readFrames = 0u;
        DWORD capFlags = 0u;
        if (SUCCEEDED(loopbackCap->GetBuffer(&capPtr, &readFrames, &capFlags, nullptr, nullptr)) &&
            readFrames > 0u) {
          if (capPtr && (capFlags & AUDCLNT_BUFFERFLAGS_SILENT) == 0u) {
            const size_t nSamp = static_cast<size_t>(readFrames) * ch;
            if (isFloat) {
              const auto* fp = reinterpret_cast<const float*>(capPtr);
              for (size_t i = 0; i < nSamp; ++i) {
                loopSumSq += static_cast<double>(fp[i]) * static_cast<double>(fp[i]);
              }
            } else {
              const auto* s16 = reinterpret_cast<const int16_t*>(capPtr);
              for (size_t i = 0; i < nSamp; ++i) {
                const double v = static_cast<double>(s16[i]) / 32768.0;
                loopSumSq += v * v;
              }
            }
            loopSamples += nSamp;
          }
          (void)loopbackCap->ReleaseBuffer(readFrames);
        }
      }
    }
  }

  burnCtx.stop.store(true, std::memory_order_release);
  WaitForMultipleObjects(2u, burnThreads, TRUE, 2000u);
  CloseHandle(burnThreads[0]);
  CloseHandle(burnThreads[1]);

  if (loopbackReady) {
    (void)loopbackClient->Stop();
  }
  const double loopbackRms =
      (loopSamples > 0u) ? std::sqrt(loopSumSq / static_cast<double>(loopSamples)) : 0.0;
  if (isDxca && !check(loopSamples > 0u && loopbackRms > 0.005,
                       "Loopback capture RMS too low / no samples")) {
    return 1;
  }
  if (isDxca && !check(maxMeterPeak > 0.01f, "IAudioMeterInformation peak stayed near 0")) {
    return 1;
  }

  (void)renderClientDev->Stop();
  if (loopbackCap) loopbackCap->Release();
  if (loopbackClient) loopbackClient->Release();
  if (meterInfo) meterInfo->Release();
  if (epVol) {
    if (epVolRegistered) epVol->UnregisterControlChangeNotify(&epCb);
    epVol->Release();
  }
  clock->Release();
  rc->Release();
  CloseHandle(hRenderEv);

  // 4. AUDCLNT_SHAREMODE_EXCLUSIVE sanity pass (kept inside same active AudioSession).
  IAudioClient* exclClient = nullptr;
  if (SUCCEEDED(renderDev->Activate(IID_IAudioClient, CLSCTX_ALL, nullptr,
                                    reinterpret_cast<void**>(&exclClient))) &&
      exclClient) {
    REFERENCE_TIME defPer = 0;
    REFERENCE_TIME minPer = 0;
    (void)exclClient->GetDevicePeriod(&defPer, &minPer);
    const HRESULT hrExcl = exclClient->Initialize(AUDCLNT_SHAREMODE_EXCLUSIVE, 0u, minPer * 2,
                                                  minPer, mixFmt, nullptr);
    UINT32 exclFrames = 0u;
    IAudioRenderClient* exclRc = nullptr;
    if (SUCCEEDED(hrExcl) && SUCCEEDED(exclClient->GetBufferSize(&exclFrames)) &&
        exclFrames >= 128u &&
        SUCCEEDED(
            exclClient->GetService(IID_IAudioRenderClient, reinterpret_cast<void**>(&exclRc))) &&
        exclRc) {
      BYTE* pEx = nullptr;
      uint32_t exPhase = 0u;
      if (SUCCEEDED(exclRc->GetBuffer(exclFrames, &pEx)) && pEx) {
        if (isFloat) {
          writeRenderFloat32(reinterpret_cast<float*>(pEx), exclFrames, ch, exPhase, sr);
        } else {
          writeRenderPcm16(reinterpret_cast<int16_t*>(pEx), exclFrames, ch, exPhase, sr);
        }
        (void)exclRc->ReleaseBuffer(exclFrames, 0u);
      }
      (void)exclClient->Start();
      Sleep(80u);
      (void)exclClient->Stop();
      exclRc->Release();
    } else if (isDxca) {
      check(false, "AUDCLNT_SHAREMODE_EXCLUSIVE Initialize/GetService failed under dxca");
      return 1;
    } else {
      std::printf("[skip-baseline] Exclusive mode unsupported on baseline\n");
    }
    exclClient->Release();
  }

  // 5. IPolicyConfig & IPolicyConfigVista.
  IPolicyConfig* policyCfg = nullptr;
  HRESULT hrPol = CoCreateInstance(CLSID_CPolicyConfigClient, nullptr, CLSCTX_INPROC_SERVER,
                                   IID_IPolicyConfig, reinterpret_cast<void**>(&policyCfg));
  if (FAILED(hrPol)) {
    auto pDgc =
        reinterpret_cast<FnDllGetClassObject>(GetProcAddress(mmdevapiMod, "DllGetClassObject"));
    if (pDgc) {
      IClassFactory* pFac = nullptr;
      if (SUCCEEDED(pDgc(CLSID_CPolicyConfigClient, IID_IClassFactory,
                         reinterpret_cast<void**>(&pFac))) &&
          pFac) {
        hrPol =
            pFac->CreateInstance(nullptr, IID_IPolicyConfig, reinterpret_cast<void**>(&policyCfg));
        pFac->Release();
      }
    }
  }
  if (SUCCEEDED(hrPol) && policyCfg) {
    WAVEFORMATEX* polMix = nullptr;
    WAVEFORMATEX* polDev = nullptr;
    IPolicyConfigVista* polVista = nullptr;
    const bool polOk = SUCCEEDED(policyCfg->GetMixFormat(renderId, &polMix)) && polMix != nullptr &&
                       SUCCEEDED(policyCfg->GetDeviceFormat(renderId, 0, &polDev)) &&
                       polDev != nullptr &&
                       SUCCEEDED(policyCfg->SetDefaultEndpoint(renderId, eConsole)) &&
                       SUCCEEDED(policyCfg->QueryInterface(IID_IPolicyConfigVista,
                                                           reinterpret_cast<void**>(&polVista))) &&
                       polVista != nullptr;
    if (polMix) CoTaskMemFree(polMix);
    if (polDev) CoTaskMemFree(polDev);
    if (polVista) polVista->Release();
    policyCfg->Release();
    if (isDxca && !check(polOk, "IPolicyConfig/IPolicyConfigVista calls failed")) {
      return 1;
    }
  } else if (isDxca) {
    check(false, "IPolicyConfig missing under dxca");
    return 1;
  } else {
    std::printf("[skip-baseline] IPolicyConfig not registered\n");
  }

  // 6. ISpatialAudioClient + ISpatialAudioObjectRenderStream + ISpatialAudioMetadataClient.
  ISpatialAudioClient* spatialClient = nullptr;
  if (SUCCEEDED(renderDev->Activate(IID_ISpatialAudioClient, CLSCTX_ALL, nullptr,
                                    reinterpret_cast<void**>(&spatialClient))) &&
      spatialClient) {
    UINT32 maxDyn = 0u;
    if (isDxca &&
        !check(SUCCEEDED(spatialClient->GetMaxDynamicObjectCount(&maxDyn)) && maxDyn >= 1u,
               "GetMaxDynamicObjectCount failed")) {
      return 1;
    }

    WAVEFORMATEX spFmt{};
    spFmt.wFormatTag = WAVE_FORMAT_IEEE_FLOAT;
    spFmt.nChannels = 1u;
    spFmt.nSamplesPerSec = 48000u;
    spFmt.wBitsPerSample = 32u;
    spFmt.nBlockAlign = 4u;
    spFmt.nAvgBytesPerSec = 48000u * 4u;

    HANDLE hSpEv = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    SpatialAudioObjectRenderStreamActivationParams actParams{};
    actParams.ObjectFormat = &spFmt;
    actParams.StaticObjectTypeMask =
        static_cast<AudioObjectType>(AudioObjectType_FrontLeft | AudioObjectType_FrontRight);
    actParams.MaxDynamicObjectCount = 4u;
    actParams.Category = AudioCategory_GameEffects;
    actParams.EventHandle = hSpEv;

    PROPVARIANT pv{};
    PropVariantInit(&pv);
    pv.vt = VT_BLOB;
    pv.blob.cbSize = sizeof(actParams);
    pv.blob.pBlobData = reinterpret_cast<BYTE*>(&actParams);

    ISpatialAudioObjectRenderStream* spStream = nullptr;
    if (SUCCEEDED(spatialClient->ActivateSpatialAudioStream(
            &pv, IID_ISpatialAudioObjectRenderStream, reinterpret_cast<void**>(&spStream))) &&
        spStream) {
      UINT32 availObj = 0u;
      UINT32 spFrames = 0u;
      ISpatialAudioObject* dynObj = nullptr;
      BYTE* objBuf = nullptr;
      UINT32 objBytes = 0u;
      const bool spOk =
          SUCCEEDED(spStream->Start()) &&
          SUCCEEDED(spStream->BeginUpdatingAudioObjects(&availObj, &spFrames)) &&
          SUCCEEDED(spStream->ActivateSpatialAudioObject(AudioObjectType_Dynamic, &dynObj)) &&
          dynObj != nullptr && SUCCEEDED(dynObj->SetPosition(1.5f, 0.0f, -1.0f)) &&
          SUCCEEDED(dynObj->SetVolume(0.4f)) && SUCCEEDED(dynObj->GetBuffer(&objBuf, &objBytes)) &&
          objBuf != nullptr && SUCCEEDED(spStream->EndUpdatingAudioObjects()) &&
          SUCCEEDED(spStream->Stop());
      if (dynObj) dynObj->Release();
      spStream->Release();
      if (isDxca && !check(spOk, "ISpatialAudioObjectRenderStream cycle failed")) {
        return 1;
      }
    } else if (isDxca) {
      check(false, "ActivateSpatialAudioStream failed under dxca");
      return 1;
    }
    CloseHandle(hSpEv);
    spatialClient->Release();
  } else if (isDxca) {
    check(false, "ISpatialAudioClient activation failed under dxca");
    return 1;
  } else {
    std::printf("[skip-baseline] ISpatialAudioClient unavailable\n");
  }

  ISpatialAudioMetadataClient* mdClient = nullptr;
  if (SUCCEEDED(renderDev->Activate(IID_ISpatialAudioMetadataClient, CLSCTX_ALL, nullptr,
                                    reinterpret_cast<void**>(&mdClient))) &&
      mdClient) {
    ISpatialAudioMetadataItemsBuffer* mdBuf = nullptr;
    ISpatialAudioMetadataItems* mdItems = nullptr;
    ISpatialAudioMetadataWriter* mdWriter = nullptr;
    ISpatialAudioMetadataReader* mdReader = nullptr;
    uint32_t payload = 0x12345678u;
    uint32_t readBack = 0u;
    uint32_t readBytes = 0u;
    UINT16 itemCnt = 0u;
    UINT8 cmdCnt = 0u;
    UINT16 frameOff = 0u;
    BYTE cmdId = 0u;
    const bool mdOk =
        SUCCEEDED(mdClient->ActivateSpatialAudioMetadataItems(4u, 480u, &mdBuf, &mdItems)) &&
        mdItems &&
        SUCCEEDED(mdClient->ActivateSpatialAudioMetadataWriter(
            SpatialAudioMetadataWriterOverflow_Fail, &mdWriter)) &&
        mdWriter && SUCCEEDED(mdClient->ActivateSpatialAudioMetadataReader(&mdReader)) &&
        mdReader && SUCCEEDED(mdWriter->Open(mdItems)) && SUCCEEDED(mdWriter->WriteNextItem(12u)) &&
        SUCCEEDED(mdWriter->WriteNextItemCommand(7u, &payload, sizeof(payload))) &&
        SUCCEEDED(mdWriter->Close()) && SUCCEEDED(mdReader->Open(mdItems)) &&
        SUCCEEDED(mdReader->ReadItemCountInFrames(480u, &itemCnt)) && itemCnt == 1u &&
        SUCCEEDED(mdReader->ReadNextItem(&cmdCnt, &frameOff)) && cmdCnt == 1u && frameOff == 12u &&
        SUCCEEDED(mdReader->ReadNextItemCommand(&cmdId, &readBack, sizeof(readBack), &readBytes)) &&
        cmdId == 7u && readBack == payload && SUCCEEDED(mdReader->Close());
    if (mdReader) mdReader->Release();
    if (mdWriter) mdWriter->Release();
    if (mdItems) mdItems->Release();
    if (mdBuf) mdBuf->Release();
    mdClient->Release();
    if (isDxca && !check(mdOk, "ISpatialAudioMetadataClient round-trip failed")) {
      return 1;
    }
  } else if (isDxca) {
    check(false, "ISpatialAudioMetadataClient activation failed under dxca");
    return 1;
  } else {
    std::printf("[skip-baseline] ISpatialAudioMetadataClient unavailable\n");
  }

  if (avrtOk && avrtTask) {
    (void)avrt.revert(avrtTask);
  }
  renderClientDev->Release();
  CoTaskMemFree(renderId);
  CoTaskMemFree(mixFmt);
  renderDev->Release();
  enumerator->Release();
  CoUninitialize();

  std::sort(wakeGapUs.begin(), wakeGapUs.end());
  std::printf(
      "[wasapi-mmcss-harness] PASS dxca=%d wake_p50=%.1fus wake_p99=%.1fus wake_max=%.1fus "
      "clock_pos=%llu loopback_rms=%.4f meter_peak=%.3f\n",
      isDxca ? 1 : 0, percentileSorted(wakeGapUs, 0.50), percentileSorted(wakeGapUs, 0.99),
      wakeGapUs.empty() ? 0.0 : wakeGapUs.back(), static_cast<unsigned long long>(prevClockPos),
      loopbackRms, static_cast<double>(maxMeterPeak));
  return 0;
}
