// @formal-binding: F-WASAPI-1.1 | lean: DxcaCore.FrontendProtocols, DxcaCore.IdSpace | tla: WasapiEventRing.tla
#define WIN32_LEAN_AND_MEAN
#define INITGUID

#include <windows.h>
#include <objbase.h>
#include <mmsystem.h>
#include <mmddk.h>
#include <mmreg.h>
#include <ksmedia.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <audiopolicy.h>
#include <endpointvolume.h>
#include <spatialaudioclient.h>
#include <propsys.h>

#include "dxca/generated/frontend_math.generated.hpp"
#include "dxca/generated/pcm_format.generated.hpp"
#include "dxca/protocol/com_lifecycle.hpp"

#ifndef __IAudioMeterInformation_INTERFACE_DEFINED__
#define __IAudioMeterInformation_INTERFACE_DEFINED__
DEFINE_GUID(IID_IAudioMeterInformation,
            0xc02216f6, 0x8c67, 0x4b5b, 0x9d, 0x00, 0xd0, 0x08, 0xe7, 0x3e, 0x00, 0x64);
MIDL_INTERFACE("c02216f6-8c67-4b5b-9d00-d008e73e0064")
IAudioMeterInformation : public IUnknown {
  virtual HRESULT STDMETHODCALLTYPE GetPeakValue(float* pfPeak) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetMeteringChannelCount(UINT* pnChannels) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetChannelsPeakValues(UINT32 u32ChannelCount,
                                                          float* afPeakValues) = 0;
  virtual HRESULT STDMETHODCALLTYPE QueryHardwareSupport(DWORD* pdwHardwareSupportMask) = 0;
};
#endif
#ifndef __IPolicyConfig_INTERFACE_DEFINED__
#define __IPolicyConfig_INTERFACE_DEFINED__
DEFINE_GUID(CLSID_CPolicyConfigClient,
            0x870af99c, 0x171d, 0x4f9e, 0xaf, 0x0d, 0xe6, 0x3d, 0xf4, 0x0c, 0x2b, 0xc9);
DEFINE_GUID(CLSID_CPolicyConfigVistaClient,
            0x294935ce, 0xf637, 0x4e7c, 0xa4, 0x1b, 0xab, 0x25, 0x54, 0x60, 0xb8, 0x62);
DEFINE_GUID(IID_IPolicyConfig,
            0xf8679f50, 0x850a, 0x41cf, 0x9c, 0x72, 0x43, 0x0f, 0x29, 0x02, 0x90, 0xc8);
DEFINE_GUID(IID_IPolicyConfigVista,
            0x568b9108, 0x44bf, 0x40b4, 0x90, 0x06, 0x86, 0xaf, 0xe5, 0xb5, 0xa6, 0x20);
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
  virtual HRESULT STDMETHODCALLTYPE GetPropertyValue(PCWSTR, BOOL, const PROPERTYKEY*, PROPVARIANT*) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetPropertyValue(PCWSTR, BOOL, const PROPERTYKEY*, PROPVARIANT*) = 0;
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
DEFINE_GUID(IID_ISpatialAudioMetadataItems,
            0xbcd7c78f, 0x3098, 0x422c, 0xb5, 0x47, 0xa2, 0xf2, 0x5a, 0x38, 0x12, 0x69);
DEFINE_GUID(IID_ISpatialAudioMetadataItemsBuffer,
            0x42640a16, 0xe1bd, 0x42d9, 0x9f, 0xf6, 0x03, 0x1a, 0xb7, 0x1a, 0x2d, 0xba);
DEFINE_GUID(IID_ISpatialAudioMetadataWriter,
            0x1b17ca01, 0x2955, 0x444d, 0xa4, 0x30, 0x53, 0x7d, 0xc5, 0x89, 0xa8, 0x44);
DEFINE_GUID(IID_ISpatialAudioMetadataReader,
            0xb78e86a2, 0x31d9, 0x4c32, 0x94, 0xd2, 0x7d, 0xf4, 0x0f, 0xc7, 0xeb, 0xec);
DEFINE_GUID(IID_ISpatialAudioMetadataCopier,
            0xd224b233, 0xe251, 0x4fd0, 0x9c, 0xa2, 0xd5, 0xec, 0xf9, 0xa6, 0x84, 0x04);
DEFINE_GUID(IID_ISpatialAudioMetadataClient,
            0x777d4a3b, 0xf6ff, 0x4a26, 0x85, 0xdc, 0x68, 0xd7, 0xcd, 0xed, 0xa1, 0xd4);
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
  virtual HRESULT STDMETHODCALLTYPE GetFrameCount(UINT16* frameCount) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetItemCount(UINT16* itemCount) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetMaxItemCount(UINT16* maxItemCount) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetMaxValueBufferLength(UINT32* maxValueBufferLength) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetInfo(SpatialAudioMetadataItemsInfo* info) = 0;
};
MIDL_INTERFACE("42640a16-e1bd-42d9-9ff6-031ab71a2dba")
ISpatialAudioMetadataItemsBuffer : public IUnknown {
  virtual HRESULT STDMETHODCALLTYPE AttachToBuffer(BYTE* buffer, UINT32 bufferLength) = 0;
  virtual HRESULT STDMETHODCALLTYPE AttachToPopulatedBuffer(BYTE* buffer, UINT32 bufferLength) = 0;
  virtual HRESULT STDMETHODCALLTYPE DetachBuffer() = 0;
};
MIDL_INTERFACE("1b17ca01-2955-444d-a430-537dc589a844")
ISpatialAudioMetadataWriter : public IUnknown {
  virtual HRESULT STDMETHODCALLTYPE Open(ISpatialAudioMetadataItems* metadataItems) = 0;
  virtual HRESULT STDMETHODCALLTYPE WriteNextItem(UINT16 frameOffset) = 0;
  virtual HRESULT STDMETHODCALLTYPE WriteNextItemCommand(BYTE commandID,
                                                         const void* valueBuffer,
                                                         UINT32 valueBufferLength) = 0;
  virtual HRESULT STDMETHODCALLTYPE Close() = 0;
};
MIDL_INTERFACE("b78e86a2-31d9-4c32-94d2-7df40fc7ebec")
ISpatialAudioMetadataReader : public IUnknown {
  virtual HRESULT STDMETHODCALLTYPE Open(ISpatialAudioMetadataItems* metadataItems) = 0;
  virtual HRESULT STDMETHODCALLTYPE Close() = 0;
  virtual HRESULT STDMETHODCALLTYPE ReadItemCountInFrames(UINT16 readFrameCount,
                                                          UINT16* itemCount) = 0;
  virtual HRESULT STDMETHODCALLTYPE ReadNextItem(UINT8* commandCount, UINT16* frameOffset) = 0;
  virtual HRESULT STDMETHODCALLTYPE ReadNextItemCommand(BYTE* commandID,
                                                        void* valueBuffer,
                                                        UINT32 maxValueBufferLength,
                                                        UINT32* valueBufferLength) = 0;
};
MIDL_INTERFACE("d224b233-e251-4fd0-9ca2-d5ecf9a68404")
ISpatialAudioMetadataCopier : public IUnknown {
  virtual HRESULT STDMETHODCALLTYPE Open(ISpatialAudioMetadataItems* metadataItems) = 0;
  virtual HRESULT STDMETHODCALLTYPE CopyMetadataForFrames(
      UINT16 copyFrameCount,
      SpatialAudioMetadataCopyMode copyMode,
      ISpatialAudioMetadataItems* dstMetadataItems,
      UINT16* itemsCopied) = 0;
  virtual HRESULT STDMETHODCALLTYPE Close() = 0;
};
MIDL_INTERFACE("777d4a3b-f6ff-4a26-85dc-68d7cdeda1d4")
ISpatialAudioMetadataClient : public IUnknown {
  virtual HRESULT STDMETHODCALLTYPE GetSpatialAudioMetadataItemsBufferLength(
      UINT16 maxItemCount,
      UINT32* bufferLength) = 0;
  virtual HRESULT STDMETHODCALLTYPE ActivateSpatialAudioMetadataItems(
      UINT16 maxItemCount,
      UINT16 frameCount,
      ISpatialAudioMetadataItemsBuffer** metadataItemsBuffer,
      ISpatialAudioMetadataItems** metadataItems) = 0;
  virtual HRESULT STDMETHODCALLTYPE ActivateSpatialAudioMetadataWriter(
      SpatialAudioMetadataWriterOverflowMode overflowMode,
      ISpatialAudioMetadataWriter** metadataWriter) = 0;
  virtual HRESULT STDMETHODCALLTYPE ActivateSpatialAudioMetadataReader(
      ISpatialAudioMetadataReader** metadataReader) = 0;
  virtual HRESULT STDMETHODCALLTYPE ActivateSpatialAudioMetadataCopier(
      ISpatialAudioMetadataCopier** metadataCopier) = 0;
};
#endif

#include <functiondiscoverykeys_devpkey.h>

// ISpatialAudioClient2 (Windows 10 1903+) — not yet present in all mingw-w64 headers.
DEFINE_GUID(kIidISpatialAudioClient2,
            0xcaabe452, 0xa66a, 0x4bee, 0xa9, 0x3e, 0xe3, 0x20, 0x46, 0x3f, 0x6a, 0x53);
MIDL_INTERFACE("caabe452-a66a-4bee-a93e-e320463f6a53")
DxcaISpatialAudioClient2 : public ISpatialAudioClient {
  virtual HRESULT STDMETHODCALLTYPE IsOffloadCapable(AUDIO_STREAM_CATEGORY category,
                                                     WINBOOL* isOffloadCapable) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetMaxFrameCountForCategory(
      AUDIO_STREAM_CATEGORY category,
      WINBOOL offloadEnabled,
      const WAVEFORMATEX* objectFormat,
      UINT32* frameCountPerBuffer) = 0;
};

// DirectSound IIDs for IMMDevice::Activate delegation to dsound.dll.
DEFINE_GUID(kIidDirectSound,
            0x279afa83, 0x4981, 0x11ce, 0xa5, 0x21, 0x00, 0x20, 0xaf, 0x0b, 0xe5, 0x60);
DEFINE_GUID(kIidDirectSound8,
            0xc50a7e93, 0xf395, 0x4834, 0x9e, 0xf6, 0x7f, 0xa9, 0x9d, 0xe5, 0x09, 0x66);
DEFINE_GUID(kIidDirectSoundCapture,
            0xb0210781, 0x89cd, 0x11d0, 0xaf, 0x08, 0x00, 0xa0, 0xc9, 0x25, 0xcd, 0x16);
DEFINE_GUID(kIidDirectSoundCapture8,
            0x00990df4, 0x0dbb, 0x4872, 0x83, 0x3e, 0x6d, 0x30, 0x3e, 0x80, 0xae, 0xb6);

#include "dxca/audio_c.h"
#include "dxca/id_space.h"
#include "wasapi_math.hpp"
#include "winedxca_pe.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <new>
#include <vector>

namespace {

constexpr uint32_t kWasapiVoiceBase = DXCA_WASAPI_VOICE_BASE;
constexpr uint32_t kWasapiVoiceCount = DXCA_WASAPI_VOICE_COUNT;
constexpr uint32_t kWasapiBufferBase = DXCA_WASAPI_BUFFER_BASE;
constexpr uint32_t kWasapiBufferCount = DXCA_WASAPI_BUFFER_COUNT;

constexpr GUID kSubformatPcm = {
    0x00000001u, 0x0000u, 0x0010u, {0x80u, 0x00u, 0x00u, 0xaau, 0x00u, 0x38u, 0x9bu, 0x71u}};
constexpr GUID kSubformatIeeeFloat = {
    0x00000003u, 0x0000u, 0x0010u, {0x80u, 0x00u, 0x00u, 0xaau, 0x00u, 0x38u, 0x9bu, 0x71u}};

constexpr uint32_t kDefaultMixRate = 48000u;
constexpr uint16_t kDefaultMixChannels = 2u;
constexpr REFERENCE_TIME kDefaultPeriodHns = 100000;  // 10 ms
constexpr REFERENCE_TIME kMinimumPeriodHns = 53333;   // ~5.33 ms
constexpr uint32_t kMaxEndpointCount = 8u;

bool propKeyEqual(const PROPERTYKEY& a, const PROPERTYKEY& b) noexcept {
  return a.pid == b.pid && IsEqualGUID(a.fmtid, b.fmtid) != 0;
}

LPWSTR dupCoTaskWideString(const wchar_t* src) {
  if (!src) {
    return nullptr;
  }
  const size_t len = std::wcslen(src) + 1u;
  auto* dst = static_cast<wchar_t*>(CoTaskMemAlloc(len * sizeof(wchar_t)));
  if (!dst) {
    return nullptr;
  }
  std::memcpy(dst, src, len * sizeof(wchar_t));
  return dst;
}

void utf8ToWide(const char* src, wchar_t* dst, size_t dstChars) {
  if (!dst || dstChars == 0u) {
    return;
  }
  dst[0] = L'\0';
  if (!src || !*src) {
    return;
  }
  const int written = MultiByteToWideChar(CP_UTF8, 0u, src, -1, dst, static_cast<int>(dstChars));
  if (written <= 0) {
    dst[0] = L'\0';
  }
}

void fillDefaultMixFormat(WAVEFORMATEXTENSIBLE* out) noexcept {
  std::memset(out, 0, sizeof(*out));
  out->Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE;
  out->Format.nChannels = kDefaultMixChannels;
  out->Format.nSamplesPerSec = kDefaultMixRate;
  out->Format.wBitsPerSample = 32u;
  out->Format.nBlockAlign = (kDefaultMixChannels * 32u) / 8u;
  out->Format.nAvgBytesPerSec = kDefaultMixRate * out->Format.nBlockAlign;
  out->Format.cbSize = sizeof(WAVEFORMATEXTENSIBLE) - sizeof(WAVEFORMATEX);
  out->Samples.wValidBitsPerSample = 32u;
  out->dwChannelMask = SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT;
  out->SubFormat = kSubformatIeeeFloat;
}

WAVEFORMATEX* allocMixFormatCoTask() {
  auto* wfx = static_cast<WAVEFORMATEXTENSIBLE*>(CoTaskMemAlloc(sizeof(WAVEFORMATEXTENSIBLE)));
  if (!wfx) {
    return nullptr;
  }
  fillDefaultMixFormat(wfx);
  return &wfx->Format;
}

uint32_t defaultChannelMask(uint16_t channels) noexcept {
  switch (channels) {
    case 1u:
      return SPEAKER_FRONT_CENTER;
    case 2u:
      return SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT;
    case 4u:
      return SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT | SPEAKER_BACK_LEFT | SPEAKER_BACK_RIGHT;
    case 6u:
      return SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT | SPEAKER_FRONT_CENTER |
             SPEAKER_LOW_FREQUENCY | SPEAKER_BACK_LEFT | SPEAKER_BACK_RIGHT;
    case 7u:
      return SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT | SPEAKER_FRONT_CENTER |
             SPEAKER_LOW_FREQUENCY | SPEAKER_BACK_LEFT | SPEAKER_BACK_RIGHT | SPEAKER_BACK_CENTER;
    case 8u:
      return SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT | SPEAKER_FRONT_CENTER |
             SPEAKER_LOW_FREQUENCY | SPEAKER_BACK_LEFT | SPEAKER_BACK_RIGHT |
             SPEAKER_SIDE_LEFT | SPEAKER_SIDE_RIGHT;
    default:
      return 0u;
  }
}

uint32_t mapPcmFormat(uint16_t channels, uint16_t bits, bool isFloat) noexcept {
  return dxca::generated::findPcmFormat(channels, bits, isFloat);
}

bool parseClientWaveFormat(const WAVEFORMATEX* wfx,
                           WAVEFORMATEXTENSIBLE* outExt,
                           uint32_t* outDxcaFmt) noexcept {
  if (!wfx || !outExt || !outDxcaFmt) {
    return false;
  }
  if (!dxca::generated::frontend_math::validateWaveFormatEx(
          wfx->wFormatTag, wfx->nChannels, wfx->nSamplesPerSec, wfx->wBitsPerSample,
          wfx->nBlockAlign, wfx->nAvgBytesPerSec, wfx->cbSize, 8000u, 192000u, 8u)) {
    return false;
  }

  std::memset(outExt, 0, sizeof(*outExt));
  bool isFloat = (wfx->wFormatTag == WAVE_FORMAT_IEEE_FLOAT);
  if (wfx->wFormatTag == WAVE_FORMAT_EXTENSIBLE) {
    const auto* ext = reinterpret_cast<const WAVEFORMATEXTENSIBLE*>(wfx);
    if (ext->Samples.wValidBitsPerSample > wfx->wBitsPerSample) {
      return false;
    }
    if (IsEqualGUID(ext->SubFormat, kSubformatIeeeFloat)) {
      isFloat = true;
    } else if (IsEqualGUID(ext->SubFormat, kSubformatPcm)) {
      isFloat = false;
    } else {
      return false;
    }
    *outExt = *ext;
  } else {
    outExt->Format = *wfx;
    outExt->Format.cbSize = 0u;
    outExt->Samples.wValidBitsPerSample = wfx->wBitsPerSample;
    outExt->dwChannelMask = defaultChannelMask(wfx->nChannels);
    outExt->SubFormat = isFloat ? kSubformatIeeeFloat : kSubformatPcm;
  }

  const uint32_t dxcaFmt = mapPcmFormat(wfx->nChannels, wfx->wBitsPerSample, isFloat);
  if (dxcaFmt == 0u) {
    return false;
  }
  *outDxcaFmt = dxcaFmt;
  return true;
}

uint64_t queryQpcInHns() noexcept {
  LARGE_INTEGER counter{};
  LARGE_INTEGER freq{};
  if (!QueryPerformanceCounter(&counter) || !QueryPerformanceFrequency(&freq) ||
      freq.QuadPart <= 0) {
    return 0u;
  }
  return static_cast<uint64_t>(
      dxca::wasapi::framesToHns(static_cast<uint64_t>(counter.QuadPart),
                                static_cast<uint32_t>(std::min<LONGLONG>(freq.QuadPart, 0xFFFFFFFFLL))));
}

bool stagePoolSlice(const void* srcBytes, uint32_t byteLength, uint32_t* outPoolOffset) {
  uint32_t poolOff = 0u;
  if (!winedxca_alloc_pcm_slice(byteLength, 16u, &poolOff)) {
    return false;
  }
  uint8_t* poolBase = winedxca_pcm_pool_base();
  if (!poolBase) {
    return false;
  }
  std::memcpy(poolBase + poolOff, srcBytes, byteLength);
  *outPoolOffset = poolOff;
  return true;
}

struct EndpointDesc {
  EDataFlow flow = eRender;
  uint32_t index = 0u;
  wchar_t id[96]{};
  wchar_t friendlyName[128]{};
};

class DxcaMMDevice;
class DxcaAudioClient;

struct WasapiGlobalState {
  CRITICAL_SECTION cs{};
  bool csInitialized = false;
  uint32_t openSessions = 0u;
  std::array<bool, kWasapiVoiceCount> voicesUsed{};
  std::array<bool, kWasapiBufferCount> buffersUsed{};
  std::vector<IMMNotificationClient*> notifyClients{};
  std::vector<DxcaMMDevice*> cachedDevices{};
  std::vector<DxcaAudioClient*> activeClients{};
  struct EndpointVolumeState {
    float masterScalar = 1.0f;
    float channelScalar[2] = {1.0f, 1.0f};
    bool muted = false;
    std::vector<IAudioEndpointVolumeCallback*> callbacks{};
  };
  EndpointVolumeState endpointVol[2]{};
  float sessionVolumeScalar = 1.0f;
  bool sessionMuted = false;
  std::atomic<float> peakMeter[2]{};
  std::atomic<LONG> activeComObjects{0};

  void registerClient(DxcaAudioClient* c) {
    ensureInit();
    EnterCriticalSection(&cs);
    if (c && std::find(activeClients.begin(), activeClients.end(), c) == activeClients.end()) {
      activeClients.push_back(c);
    }
    LeaveCriticalSection(&cs);
  }
  void unregisterClient(DxcaAudioClient* c) {
    if (!csInitialized) return;
    EnterCriticalSection(&cs);
    activeClients.erase(std::remove(activeClients.begin(), activeClients.end(), c),
                        activeClients.end());
    LeaveCriticalSection(&cs);
  }
  float effectiveRenderScale() noexcept {
    float g = 1.0f;
    float p = 0.0f;
    effectiveRenderGainPan(g, p);
    return g;
  }
  void effectiveRenderGainPan(float& outGain, float& outPan) noexcept {
    ensureInit();
    EnterCriticalSection(&cs);
    const bool muted = endpointVol[0].muted || sessionMuted;
    const float epCh[2] = {
        std::isfinite(endpointVol[0].channelScalar[0]) ? std::clamp(endpointVol[0].channelScalar[0], 0.0f, 1.0f) : 1.0f,
        std::isfinite(endpointVol[0].channelScalar[1]) ? std::clamp(endpointVol[0].channelScalar[1], 0.0f, 1.0f) : 1.0f,
    };
    const float ses = std::isfinite(sessionVolumeScalar) ? std::clamp(sessionVolumeScalar, 0.0f, 1.0f) : 1.0f;
    LeaveCriticalSection(&cs);
    dxca::wasapi::computeStereoGainPan(epCh, 2u, ses, muted, outGain, outPan);
  }
  void getEndpointAndSessionScalars(float& outEpL, float& outEpR, float& outSes, bool& outMuted) noexcept {
    ensureInit();
    EnterCriticalSection(&cs);
    outMuted = endpointVol[0].muted || sessionMuted;
    outEpL = std::isfinite(endpointVol[0].channelScalar[0]) ? std::clamp(endpointVol[0].channelScalar[0], 0.0f, 1.0f) : 1.0f;
    outEpR = std::isfinite(endpointVol[0].channelScalar[1]) ? std::clamp(endpointVol[0].channelScalar[1], 0.0f, 1.0f) : 1.0f;
    outSes = std::isfinite(sessionVolumeScalar) ? std::clamp(sessionVolumeScalar, 0.0f, 1.0f) : 1.0f;
    LeaveCriticalSection(&cs);
  }
  void refreshAllRenderClients();

  void ensureInit() {
    if (!csInitialized) {
      InitializeCriticalSection(&cs);
      csInitialized = true;
    }
  }

  bool acquireSession() {
    ensureInit();
    EnterCriticalSection(&cs);
    if (openSessions == 0u) {
      if (!winedxca_session_open()) {
        LeaveCriticalSection(&cs);
        return false;
      }
    }
    ++openSessions;
    LeaveCriticalSection(&cs);
    return true;
  }

  void releaseSession() {
    if (!csInitialized) {
      return;
    }
    EnterCriticalSection(&cs);
    if (openSessions > 0u) {
      --openSessions;
      if (openSessions == 0u) {
        winedxca_session_close();
      }
    }
    LeaveCriticalSection(&cs);
  }

  uint32_t allocVoice() {
    ensureInit();
    EnterCriticalSection(&cs);
    for (uint32_t i = 0u; i < kWasapiVoiceCount; ++i) {
      if (!voicesUsed[i]) {
        voicesUsed[i] = true;
        LeaveCriticalSection(&cs);
        return kWasapiVoiceBase + i;
      }
    }
    LeaveCriticalSection(&cs);
    return 0u;
  }

  void freeVoice(uint32_t voiceId) {
    if (!csInitialized || voiceId < kWasapiVoiceBase ||
        voiceId >= kWasapiVoiceBase + kWasapiVoiceCount) {
      return;
    }
    EnterCriticalSection(&cs);
    voicesUsed[voiceId - kWasapiVoiceBase] = false;
    LeaveCriticalSection(&cs);
  }

  uint32_t allocBuffer() {
    ensureInit();
    EnterCriticalSection(&cs);
    for (uint32_t i = 0u; i < kWasapiBufferCount; ++i) {
      if (!buffersUsed[i]) {
        buffersUsed[i] = true;
        LeaveCriticalSection(&cs);
        return kWasapiBufferBase + i;
      }
    }
    LeaveCriticalSection(&cs);
    return 0u;
  }

  void freeBuffer(uint32_t bufferId) {
    if (!csInitialized || bufferId < kWasapiBufferBase ||
        bufferId >= kWasapiBufferBase + kWasapiBufferCount) {
      return;
    }
    EnterCriticalSection(&cs);
    buffersUsed[bufferId - kWasapiBufferBase] = false;
    LeaveCriticalSection(&cs);
  }

  HRESULT registerNotify(IMMNotificationClient* client) {
    if (!client) {
      return E_POINTER;
    }
    ensureInit();
    EnterCriticalSection(&cs);
    for (auto* c : notifyClients) {
      if (c == client) {
        LeaveCriticalSection(&cs);
        return S_OK;
      }
    }
    client->AddRef();
    notifyClients.push_back(client);
    LeaveCriticalSection(&cs);
    return S_OK;
  }

  HRESULT unregisterNotify(IMMNotificationClient* client) {
    if (!client) {
      return E_POINTER;
    }
    ensureInit();
    EnterCriticalSection(&cs);
    for (auto it = notifyClients.begin(); it != notifyClients.end(); ++it) {
      if (*it == client) {
        (*it)->Release();
        notifyClients.erase(it);
        LeaveCriticalSection(&cs);
        return S_OK;
      }
    }
    LeaveCriticalSection(&cs);
    return E_NOTFOUND;
  }
};

WasapiGlobalState gState;

void buildEndpointList(EDataFlow flowFilter, std::vector<EndpointDesc>& out) {
  out.clear();
  auto appendFlow = [&](EDataFlow flow, const wchar_t* prefix, const char* fallbackName) {
    const uint32_t isCapture = (flow == eCapture) ? 1u : 0u;
    uint32_t found = 0u;
    for (uint32_t idx = 0u; idx < kMaxEndpointCount; ++idx) {
      char utf8Name[128]{};
      if (!winedxca_enumerate_device(isCapture, idx, utf8Name, sizeof(utf8Name)) ||
          utf8Name[0] == '\0') {
        break;
      }
      EndpointDesc desc{};
      desc.flow = flow;
      desc.index = idx;
      const size_t idCap = sizeof(desc.id) / sizeof(desc.id[0]);
      _snwprintf(desc.id, idCap - 1u, L"{0.0.%u.00000000}.{%ls-%u}", isCapture, prefix, idx);
      desc.id[idCap - 1u] = L'\0';
      utf8ToWide(utf8Name, desc.friendlyName,
                 sizeof(desc.friendlyName) / sizeof(desc.friendlyName[0]));
      out.push_back(desc);
      ++found;
    }
    if (found == 0u) {
      EndpointDesc desc{};
      desc.flow = flow;
      desc.index = 0u;
      const size_t idCap = sizeof(desc.id) / sizeof(desc.id[0]);
      _snwprintf(desc.id, idCap - 1u, L"{0.0.%u.00000000}.{%ls-0}", isCapture, prefix);
      desc.id[idCap - 1u] = L'\0';
      utf8ToWide(fallbackName, desc.friendlyName,
                 sizeof(desc.friendlyName) / sizeof(desc.friendlyName[0]));
      out.push_back(desc);
    }
  };

  if (flowFilter == eRender || flowFilter == eAll) {
    appendFlow(eRender, L"dxca-render", "dxca CoreAudio Output");
  }
  if (flowFilter == eCapture || flowFilter == eAll) {
    appendFlow(eCapture, L"dxca-capture", "dxca CoreAudio Input");
  }
}

class DxcaPropertyStore final : public IPropertyStore {
 public:
  explicit DxcaPropertyStore(const EndpointDesc& desc) : desc_(desc) {
    gState.activeComObjects.fetch_add(1, std::memory_order_relaxed);
  }

  ~DxcaPropertyStore() {
    gState.activeComObjects.fetch_sub(1, std::memory_order_relaxed);
  }

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) {
      return E_POINTER;
    }
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IPropertyStore)) {
      *ppv = static_cast<IPropertyStore*>(this);
      AddRef();
      return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
  }

  ULONG STDMETHODCALLTYPE AddRef() override {
    return static_cast<ULONG>(refCount_.addRef());
  }

  bool tryAddRef() noexcept {
    return refCount_.tryAddRef();
  }

  ULONG STDMETHODCALLTYPE Release() override {
    const int32_t next = refCount_.release();
    if (next == 0) {
      delete this;
    }
    return static_cast<ULONG>(next);
  }

  HRESULT STDMETHODCALLTYPE GetCount(DWORD* cProps) override {
    if (!cProps) {
      return E_POINTER;
    }
    *cProps = 7u;
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE GetAt(DWORD iProp, PROPERTYKEY* pkey) override {
    if (!pkey) {
      return E_POINTER;
    }
    switch (iProp) {
      case 0u:
        *pkey = PKEY_Device_FriendlyName;
        return S_OK;
      case 1u:
        *pkey = PKEY_DeviceInterface_FriendlyName;
        return S_OK;
      case 2u:
        *pkey = PKEY_AudioEngine_DeviceFormat;
        return S_OK;
      case 3u:
        *pkey = PKEY_Device_DeviceDesc;
        return S_OK;
      case 4u:
        *pkey = PKEY_AudioEndpoint_FormFactor;
        return S_OK;
      case 5u:
        *pkey = PKEY_AudioEndpoint_PhysicalSpeakers;
        return S_OK;
      case 6u:
        *pkey = PKEY_AudioEndpoint_GUID;
        return S_OK;
      default:
        return E_INVALIDARG;
    }
  }

  HRESULT STDMETHODCALLTYPE GetValue(REFPROPERTYKEY key, PROPVARIANT* pv) override {
    if (!pv) {
      return E_POINTER;
    }
    std::memset(pv, 0, sizeof(*pv));
    if (propKeyEqual(key, PKEY_Device_FriendlyName) || propKeyEqual(key, PKEY_Device_DeviceDesc)) {
      pv->vt = VT_LPWSTR;
      pv->pwszVal = dupCoTaskWideString(desc_.friendlyName);
      return pv->pwszVal ? S_OK : E_OUTOFMEMORY;
    }
    if (propKeyEqual(key, PKEY_DeviceInterface_FriendlyName)) {
      pv->vt = VT_LPWSTR;
      pv->pwszVal = dupCoTaskWideString(L"dxca AUHAL");
      return pv->pwszVal ? S_OK : E_OUTOFMEMORY;
    }
    if (propKeyEqual(key, PKEY_AudioEndpoint_FormFactor)) {
      pv->vt = VT_UI4;
      pv->ulVal = (desc_.flow == eCapture) ? 4u : 1u;  // Microphone=4, Speakers=1
      return S_OK;
    }
    if (propKeyEqual(key, PKEY_AudioEndpoint_PhysicalSpeakers)) {
      pv->vt = VT_UI4;
      pv->ulVal = SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT;
      return S_OK;
    }
    if (propKeyEqual(key, PKEY_AudioEndpoint_GUID)) {
      pv->vt = VT_LPWSTR;
      pv->pwszVal = dupCoTaskWideString(
          (desc_.flow == eCapture) ? L"{DEF00001-9C6D-47ED-AAF1-4DDA8F2B5C03}"
                                   : L"{DEF00000-9C6D-47ED-AAF1-4DDA8F2B5C03}");
      return pv->pwszVal ? S_OK : E_OUTOFMEMORY;
    }
    if (propKeyEqual(key, PKEY_AudioEngine_DeviceFormat)) {
      auto* blob = static_cast<BYTE*>(CoTaskMemAlloc(sizeof(WAVEFORMATEXTENSIBLE)));
      if (!blob) {
        return E_OUTOFMEMORY;
      }
      fillDefaultMixFormat(reinterpret_cast<WAVEFORMATEXTENSIBLE*>(blob));
      pv->vt = VT_BLOB;
      pv->blob.cbSize = sizeof(WAVEFORMATEXTENSIBLE);
      pv->blob.pBlobData = blob;
      return S_OK;
    }
    pv->vt = VT_EMPTY;
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE SetValue(REFPROPERTYKEY, REFPROPVARIANT) override {
    return STG_E_ACCESSDENIED;
  }

  HRESULT STDMETHODCALLTYPE Commit() override { return STG_E_ACCESSDENIED; }

 private:
  dxca::protocol::TryAddRefCounter refCount_{1};
  EndpointDesc desc_{};
};

class DxcaAudioClient;

class DxcaAudioSessionControl final : public IAudioSessionControl2 {
 public:
  DxcaAudioSessionControl(GUID sessionGuid) : groupingParam_(sessionGuid) {
    InitializeCriticalSection(&cs_);
    gState.activeComObjects.fetch_add(1, std::memory_order_relaxed);
  }

  ~DxcaAudioSessionControl() {
    DeleteCriticalSection(&cs_);
    gState.activeComObjects.fetch_sub(1, std::memory_order_relaxed);
  }

  void setState(AudioSessionState s) noexcept { state_.store(s, std::memory_order_release); }

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) {
      return E_POINTER;
    }
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IAudioSessionControl) ||
        IsEqualGUID(riid, IID_IAudioSessionControl2)) {
      *ppv = static_cast<IAudioSessionControl2*>(this);
      AddRef();
      return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
  }

  ULONG STDMETHODCALLTYPE AddRef() override {
    return static_cast<ULONG>(refCount_.addRef());
  }

  bool tryAddRef() noexcept {
    return refCount_.tryAddRef();
  }

  ULONG STDMETHODCALLTYPE Release() override {
    const int32_t next = refCount_.release();
    if (next == 0) {
      delete this;
    }
    return static_cast<ULONG>(next);
  }

  HRESULT STDMETHODCALLTYPE GetState(AudioSessionState* pRetVal) override {
    if (!pRetVal) {
      return E_POINTER;
    }
    *pRetVal = state_.load(std::memory_order_acquire);
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE GetDisplayName(LPWSTR* pRetVal) override {
    if (!pRetVal) {
      return E_POINTER;
    }
    EnterCriticalSection(&cs_);
    *pRetVal = dupCoTaskWideString(displayName_);
    LeaveCriticalSection(&cs_);
    return *pRetVal ? S_OK : E_OUTOFMEMORY;
  }

  HRESULT STDMETHODCALLTYPE SetDisplayName(LPCWSTR Value, LPCGUID) override {
    if (!Value) {
      return E_POINTER;
    }
    EnterCriticalSection(&cs_);
    wcsncpy(displayName_, Value, (sizeof(displayName_) / sizeof(displayName_[0])) - 1u);
    displayName_[(sizeof(displayName_) / sizeof(displayName_[0])) - 1u] = L'\0';
    LeaveCriticalSection(&cs_);
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE GetIconPath(LPWSTR* pRetVal) override {
    if (!pRetVal) {
      return E_POINTER;
    }
    EnterCriticalSection(&cs_);
    *pRetVal = dupCoTaskWideString(iconPath_);
    LeaveCriticalSection(&cs_);
    return *pRetVal ? S_OK : E_OUTOFMEMORY;
  }

  HRESULT STDMETHODCALLTYPE SetIconPath(LPCWSTR Value, LPCGUID) override {
    if (!Value) {
      return E_POINTER;
    }
    EnterCriticalSection(&cs_);
    wcsncpy(iconPath_, Value, (sizeof(iconPath_) / sizeof(iconPath_[0])) - 1u);
    iconPath_[(sizeof(iconPath_) / sizeof(iconPath_[0])) - 1u] = L'\0';
    LeaveCriticalSection(&cs_);
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE GetGroupingParam(GUID* pRetVal) override {
    if (!pRetVal) {
      return E_POINTER;
    }
    EnterCriticalSection(&cs_);
    *pRetVal = groupingParam_;
    LeaveCriticalSection(&cs_);
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE SetGroupingParam(LPCGUID Override, LPCGUID) override {
    if (!Override) {
      return E_POINTER;
    }
    EnterCriticalSection(&cs_);
    groupingParam_ = *Override;
    LeaveCriticalSection(&cs_);
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE RegisterAudioSessionNotification(IAudioSessionEvents* n) override {
    return n ? S_OK : E_POINTER;
  }

  HRESULT STDMETHODCALLTYPE UnregisterAudioSessionNotification(IAudioSessionEvents* n) override {
    return n ? S_OK : E_POINTER;
  }

  HRESULT STDMETHODCALLTYPE GetSessionIdentifier(LPWSTR* pRetVal) override {
    if (!pRetVal) {
      return E_POINTER;
    }
    *pRetVal = dupCoTaskWideString(L"{dxca-session}");
    return *pRetVal ? S_OK : E_OUTOFMEMORY;
  }

  HRESULT STDMETHODCALLTYPE GetSessionInstanceIdentifier(LPWSTR* pRetVal) override {
    if (!pRetVal) {
      return E_POINTER;
    }
    *pRetVal = dupCoTaskWideString(L"{dxca-session-instance}");
    return *pRetVal ? S_OK : E_OUTOFMEMORY;
  }

  HRESULT STDMETHODCALLTYPE GetProcessId(DWORD* pRetVal) override {
    if (!pRetVal) {
      return E_POINTER;
    }
    *pRetVal = GetCurrentProcessId();
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE IsSystemSoundsSession() override { return S_FALSE; }
  HRESULT STDMETHODCALLTYPE SetDuckingPreference(WINBOOL) override { return S_OK; }

 private:
  dxca::protocol::TryAddRefCounter refCount_{1};
  CRITICAL_SECTION cs_{};
  std::atomic<AudioSessionState> state_{AudioSessionStateInactive};
  GUID groupingParam_{};
  wchar_t displayName_[128] = L"dxca WASAPI Stream";
  wchar_t iconPath_[128] = L"";
};

class DxcaAudioClient final : public IAudioClient3 {
 public:
  explicit DxcaAudioClient(EDataFlow flow) : flow_(flow) {
    InitializeCriticalSection(&cs_);
    channelVolumes_.fill(1.0f);
    sessionOpen_ = gState.acquireSession();
    gState.registerClient(this);
    gState.activeComObjects.fetch_add(1, std::memory_order_relaxed);
  }

  ~DxcaAudioClient() {
    gState.unregisterClient(this);
    cleanupResources();
    if (sessionControl_) {
      sessionControl_->Release();
      sessionControl_ = nullptr;
    }
    if (sessionOpen_) {
      gState.releaseSession();
      sessionOpen_ = false;
    }
    DeleteCriticalSection(&cs_);
    gState.activeComObjects.fetch_sub(1, std::memory_order_relaxed);
  }

  // Sub-service interfaces delegate directly through private tearoff objects holding parent ref.
  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) {
      return E_POINTER;
    }
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IAudioClient) ||
        IsEqualGUID(riid, IID_IAudioClient2) || IsEqualGUID(riid, IID_IAudioClient3)) {
      *ppv = static_cast<IAudioClient3*>(this);
      AddRef();
      return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
  }

  ULONG STDMETHODCALLTYPE AddRef() override {
    return static_cast<ULONG>(refCount_.addRef());
  }

  bool tryAddRef() noexcept {
    return refCount_.tryAddRef();
  }

  ULONG STDMETHODCALLTYPE Release() override {
    const int32_t next = refCount_.release();
    if (next == 0) {
      delete this;
    }
    return static_cast<ULONG>(next);
  }

  HRESULT STDMETHODCALLTYPE Initialize(AUDCLNT_SHAREMODE ShareMode,
                                       DWORD StreamFlags,
                                       REFERENCE_TIME hnsBufferDuration,
                                       REFERENCE_TIME hnsPeriodicity,
                                       const WAVEFORMATEX* pFormat,
                                       LPCGUID AudioSessionGuid) override {
    if (ShareMode == AUDCLNT_SHAREMODE_SHARED && hnsPeriodicity != 0 &&
        hnsPeriodicity != kDefaultPeriodHns) {
      return AUDCLNT_E_INVALID_DEVICE_PERIOD;
    }
    return initializeInternal(ShareMode, StreamFlags, hnsBufferDuration, hnsPeriodicity, pFormat,
                              AudioSessionGuid);
  }

  HRESULT initializeInternal(AUDCLNT_SHAREMODE ShareMode,
                             DWORD StreamFlags,
                             REFERENCE_TIME hnsBufferDuration,
                             REFERENCE_TIME hnsPeriodicity,
                             const WAVEFORMATEX* pFormat,
                             LPCGUID AudioSessionGuid) {
    if (!pFormat) {
      return E_POINTER;
    }
    if (ShareMode != AUDCLNT_SHAREMODE_SHARED && ShareMode != AUDCLNT_SHAREMODE_EXCLUSIVE) {
      return E_INVALIDARG;
    }

    WAVEFORMATEXTENSIBLE parsedFmt{};
    uint32_t dxcaFmt = 0u;
    if (!parseClientWaveFormat(pFormat, &parsedFmt, &dxcaFmt)) {
      return AUDCLNT_E_UNSUPPORTED_FORMAT;
    }

    const bool reqLoopback = (StreamFlags & AUDCLNT_STREAMFLAGS_LOOPBACK) != 0u;
    if (reqLoopback && ShareMode == AUDCLNT_SHAREMODE_EXCLUSIVE) {
      return E_INVALIDARG;
    }
    if (reqLoopback && flow_ != eRender) {
      return AUDCLNT_E_WRONG_ENDPOINT_TYPE;
    }

    EnterCriticalSection(&cs_);
    if (initialized_) {
      LeaveCriticalSection(&cs_);
      return AUDCLNT_E_ALREADY_INITIALIZED;
    }
    if (!sessionOpen_) {
      LeaveCriticalSection(&cs_);
      return AUDCLNT_E_SERVICE_NOT_RUNNING;
    }

    const uint32_t sampleRate = parsedFmt.Format.nSamplesPerSec;
    const uint32_t blockAlign = parsedFmt.Format.nBlockAlign;
    const REFERENCE_TIME basePerHns =
        (ShareMode == AUDCLNT_SHAREMODE_EXCLUSIVE) ? kMinimumPeriodHns : kDefaultPeriodHns;
    const uint32_t defaultPer =
        std::max<uint32_t>(dxca::wasapi::hnsToFrames(basePerHns, sampleRate), 64u);
    const uint32_t requestedPer =
        (hnsPeriodicity > 0) ? dxca::wasapi::hnsToFrames(hnsPeriodicity, sampleRate) : defaultPer;
    const uint32_t effPeriodFrames = std::max<uint32_t>(requestedPer, 64u);

    uint32_t bufFrames =
        (hnsBufferDuration > 0)
            ? dxca::wasapi::hnsToFrames(hnsBufferDuration, sampleRate)
            : (ShareMode == AUDCLNT_SHAREMODE_EXCLUSIVE ? effPeriodFrames * 2u : effPeriodFrames * 4u);
    bufFrames = std::max<uint32_t>(bufFrames, std::max<uint32_t>(effPeriodFrames * 2u, 512u));
    const uint32_t maxReasonableFrames = sampleRate * 2u;
    if (bufFrames > maxReasonableFrames) {
      bufFrames = maxReasonableFrames;
    }
    const uint32_t bufBytes = bufFrames * blockAlign;

    fmt_ = parsedFmt;
    dxcaFmt_ = dxcaFmt;
    streamFlags_ = StreamFlags;
    loopback_ = reqLoopback;
    periodFrames_ = effPeriodFrames;
    bufferFrames_ = bufFrames;
    bufferBytes_ = bufBytes;
    eventCallback_ = (StreamFlags & AUDCLNT_STREAMFLAGS_EVENTCALLBACK) != 0u;

    if (!isCapturePathLocked()) {
      voiceId_ = gState.allocVoice();
      bufferId_ = gState.allocBuffer();
      if (voiceId_ == 0u || bufferId_ == 0u) {
        gState.freeVoice(voiceId_);
        gState.freeBuffer(bufferId_);
        voiceId_ = 0u;
        bufferId_ = 0u;
        LeaveCriticalSection(&cs_);
        return E_OUTOFMEMORY;
      }

      renderRing_.assign(bufBytes, 0u);
      renderStaging_.assign(bufBytes, 0u);

      if (!uploadFullSilenceLocked()) {
        renderRing_.clear();
        renderStaging_.clear();
        gState.freeVoice(voiceId_);
        gState.freeBuffer(bufferId_);
        voiceId_ = 0u;
        bufferId_ = 0u;
        LeaveCriticalSection(&cs_);
        return E_FAIL;
      }

      winedxca_submit_packet(DXCA_CMD_VOICE_CREATE, voiceId_, nullptr, 0u, 1, nullptr);

      DxcaCmdVoiceBufferPayload setBuf{bufferId_, 0u};
      winedxca_submit_packet(DXCA_CMD_VOICE_SET_BUFFER, voiceId_, &setBuf, sizeof(setBuf), 1,
                             nullptr);

      float extGain = 1.0f;
      float extPan = 0.0f;
      gState.effectiveRenderGainPan(extGain, extPan);
      DxcaCmdVoiceParamsPayload vp{};
      vp.gain = extGain;
      vp.pitch = 1.0f;
      vp.looping = 1u;
      vp.sourceRelative = 1u;
      vp.pan = extPan;
      vp.paramMask = DXCA_VPARAM_GAIN | DXCA_VPARAM_PITCH | DXCA_VPARAM_LOOPING |
                     DXCA_VPARAM_SOURCE_REL | DXCA_VPARAM_PAN;
      winedxca_submit_packet(DXCA_CMD_VOICE_SET_PARAMS, voiceId_, &vp, sizeof(vp), 0, nullptr);
      winedxca_flush_sync();
    } else {
      captureStaging_.assign(bufBytes, 0u);
      DxcaCmdCaptureControlPayload cfg{
          DXCA_CAPTURE_ACT_CONFIGURE, sampleRate, fmt_.Format.nChannels, dxcaFmt_};
      winedxca_submit_packet(DXCA_CMD_CAPTURE_CONTROL, 0u, &cfg, sizeof(cfg), 1, nullptr);
      winedxca_flush_sync();
    }

    tracker_.reset(bufFrames, blockAlign, sampleRate);
    sessionGuid_ = AudioSessionGuid ? *AudioSessionGuid : GUID{};
    if (!sessionControl_) {
      sessionControl_ = new (std::nothrow) DxcaAudioSessionControl(sessionGuid_);
    }
    initialized_ = true;
    LeaveCriticalSection(&cs_);
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE GetBufferSize(UINT32* pNumBufferFrames) override {
    if (!pNumBufferFrames) {
      return E_POINTER;
    }
    EnterCriticalSection(&cs_);
    if (!initialized_) {
      LeaveCriticalSection(&cs_);
      return AUDCLNT_E_NOT_INITIALIZED;
    }
    *pNumBufferFrames = bufferFrames_;
    LeaveCriticalSection(&cs_);
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE GetStreamLatency(REFERENCE_TIME* phnsLatency) override {
    if (!phnsLatency) {
      return E_POINTER;
    }
    EnterCriticalSection(&cs_);
    if (!initialized_) {
      LeaveCriticalSection(&cs_);
      return AUDCLNT_E_NOT_INITIALIZED;
    }
    *phnsLatency = kDefaultPeriodHns;
    LeaveCriticalSection(&cs_);
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE GetCurrentPadding(UINT32* pNumPaddingFrames) override {
    if (!pNumPaddingFrames) {
      return E_POINTER;
    }
    EnterCriticalSection(&cs_);
    if (!initialized_) {
      LeaveCriticalSection(&cs_);
      return AUDCLNT_E_NOT_INITIALIZED;
    }
    if (!isCapturePathLocked()) {
      refreshCursorLocked();
      *pNumPaddingFrames = tracker_.currentPaddingFrames();
    } else {
      *pNumPaddingFrames = availableCaptureFramesLocked();
    }
    LeaveCriticalSection(&cs_);
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE IsFormatSupported(AUDCLNT_SHAREMODE ShareMode,
                                              const WAVEFORMATEX* pFormat,
                                              WAVEFORMATEX** ppClosestMatch) override {
    if (ppClosestMatch) {
      *ppClosestMatch = nullptr;
    }
    if (!pFormat) {
      return E_POINTER;
    }
    if (ShareMode != AUDCLNT_SHAREMODE_SHARED && ShareMode != AUDCLNT_SHAREMODE_EXCLUSIVE) {
      return E_INVALIDARG;
    }
    if (ShareMode == AUDCLNT_SHAREMODE_SHARED && !ppClosestMatch) {
      return E_POINTER;
    }
    WAVEFORMATEXTENSIBLE ext{};
    uint32_t dxcaFmt = 0u;
    if (parseClientWaveFormat(pFormat, &ext, &dxcaFmt)) {
      return S_OK;
    }
    if (ShareMode == AUDCLNT_SHAREMODE_SHARED && ppClosestMatch) {
      *ppClosestMatch = allocMixFormatCoTask();
      return *ppClosestMatch ? S_FALSE : E_OUTOFMEMORY;
    }
    return AUDCLNT_E_UNSUPPORTED_FORMAT;
  }

  HRESULT STDMETHODCALLTYPE GetMixFormat(WAVEFORMATEX** ppDeviceFormat) override {
    if (!ppDeviceFormat) {
      return E_POINTER;
    }
    *ppDeviceFormat = allocMixFormatCoTask();
    return *ppDeviceFormat ? S_OK : E_OUTOFMEMORY;
  }

  HRESULT STDMETHODCALLTYPE GetDevicePeriod(REFERENCE_TIME* phnsDefaultDevicePeriod,
                                            REFERENCE_TIME* phnsMinimumDevicePeriod) override {
    if (!phnsDefaultDevicePeriod && !phnsMinimumDevicePeriod) {
      return E_POINTER;
    }
    if (phnsDefaultDevicePeriod) {
      *phnsDefaultDevicePeriod = kDefaultPeriodHns;
    }
    if (phnsMinimumDevicePeriod) {
      *phnsMinimumDevicePeriod = kMinimumPeriodHns;
    }
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE Start() override {
    EnterCriticalSection(&cs_);
    if (!initialized_) {
      LeaveCriticalSection(&cs_);
      return AUDCLNT_E_NOT_INITIALIZED;
    }
    if (started_) {
      LeaveCriticalSection(&cs_);
      return AUDCLNT_E_NOT_STOPPED;
    }
    if (eventCallback_ && !eventHandle_) {
      LeaveCriticalSection(&cs_);
      return AUDCLNT_E_EVENTHANDLE_NOT_SET;
    }

    if (!isCapturePathLocked()) {
      uint32_t startSeq = 0u;
      winedxca_submit_packet(DXCA_CMD_VOICE_PLAY, voiceId_, nullptr, 0u, 1, &startSeq);
      tracker_.onStart(startSeq);
      // Do not synchronously block caller thread beyond packet enqueue; allow immediate writes.
    } else {
      const uint32_t act =
          loopback_ ? DXCA_CAPTURE_ACT_START_LOOPBACK : DXCA_CAPTURE_ACT_START;
      DxcaCmdCaptureControlPayload capStart{act, 0u, 0u, 0u};
      winedxca_submit_packet(DXCA_CMD_CAPTURE_CONTROL, 0u, &capStart, sizeof(capStart), 1, nullptr);
    }

    started_ = true;
    if (sessionControl_) {
      sessionControl_->setState(AudioSessionStateActive);
    }

    HANDLE evToWake = eventHandle_;
    bool shouldWakeNow = (eventCallback_ && evToWake && !isCapturePathLocked() &&
                          tracker_.availableWriteFrames() > 0u);
    startEventPumpLocked();
    LeaveCriticalSection(&cs_);

    if (shouldWakeNow) {
      SetEvent(evToWake);
    }
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE Stop() override {
    stopEventPump();

    EnterCriticalSection(&cs_);
    if (!initialized_) {
      LeaveCriticalSection(&cs_);
      return AUDCLNT_E_NOT_INITIALIZED;
    }
    if (!started_) {
      LeaveCriticalSection(&cs_);
      return S_FALSE;
    }

    if (!isCapturePathLocked()) {
      refreshCursorLocked();
      winedxca_submit_packet(DXCA_CMD_VOICE_PAUSE, voiceId_, nullptr, 0u, 1, nullptr);
      tracker_.onStop();
    } else {
      DxcaCmdCaptureControlPayload capStop{DXCA_CAPTURE_ACT_STOP, 0u, 0u, 0u};
      winedxca_submit_packet(DXCA_CMD_CAPTURE_CONTROL, 0u, &capStop, sizeof(capStop), 1, nullptr);
    }
    started_ = false;
    if (sessionControl_) {
      sessionControl_->setState(AudioSessionStateInactive);
    }
    LeaveCriticalSection(&cs_);
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE Reset() override {
    EnterCriticalSection(&cs_);
    if (!initialized_) {
      LeaveCriticalSection(&cs_);
      return AUDCLNT_E_NOT_INITIALIZED;
    }
    if (started_) {
      LeaveCriticalSection(&cs_);
      return AUDCLNT_E_NOT_STOPPED;
    }
    if (renderLocked_ || captureLockedFrames_ > 0u) {
      LeaveCriticalSection(&cs_);
      return AUDCLNT_E_BUFFER_OPERATION_PENDING;
    }

    if (!isCapturePathLocked()) {
      winedxca_submit_packet(DXCA_CMD_VOICE_REWIND, voiceId_, nullptr, 0u, 1, nullptr);
      std::fill(renderRing_.begin(), renderRing_.end(), 0u);
      (void)uploadFullSilenceLocked();
      winedxca_flush_sync();
      tracker_.rewind();
    } else {
      DxcaSharedCaptureRingHeader* hdr = winedxca_get_capture_ring_hdr();
      if (hdr) {
        const uint64_t w = __atomic_load_n(&hdr->writeByteOffset, __ATOMIC_ACQUIRE);
        __atomic_store_n(&hdr->readByteOffset, w, __ATOMIC_RELEASE);
      }
      captureDeviceFrames_ = 0u;
    }
    LeaveCriticalSection(&cs_);
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE SetEventHandle(HANDLE eventHandle) override {
    if (!eventHandle) {
      return E_INVALIDARG;
    }
    EnterCriticalSection(&cs_);
    if (!initialized_) {
      LeaveCriticalSection(&cs_);
      return AUDCLNT_E_NOT_INITIALIZED;
    }
    if (!eventCallback_) {
      LeaveCriticalSection(&cs_);
      return AUDCLNT_E_EVENTHANDLE_NOT_EXPECTED;
    }
    if (eventHandle_ && eventHandleOwned_) {
      CloseHandle(eventHandle_);
      eventHandle_ = nullptr;
      eventHandleOwned_ = false;
    }
    HANDLE dup = nullptr;
    if (DuplicateHandle(GetCurrentProcess(), eventHandle, GetCurrentProcess(), &dup, 0u, FALSE,
                        DUPLICATE_SAME_ACCESS)) {
      eventHandle_ = dup;
      eventHandleOwned_ = true;
    } else {
      eventHandle_ = eventHandle;
      eventHandleOwned_ = false;
    }
    LeaveCriticalSection(&cs_);
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE GetService(REFIID riid, void** ppv) override;

  // IAudioClient2 methods.
  HRESULT STDMETHODCALLTYPE IsOffloadCapable(AUDIO_STREAM_CATEGORY,
                                             WINBOOL* pbOffloadCapable) override {
    if (!pbOffloadCapable) {
      return E_POINTER;
    }
    *pbOffloadCapable = FALSE;
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE SetClientProperties(const AudioClientProperties* pProperties) override {
    if (!pProperties) {
      return E_POINTER;
    }
    if (pProperties->cbSize != 16u && pProperties->cbSize != sizeof(AudioClientProperties)) {
      return E_INVALIDARG;
    }
    EnterCriticalSection(&cs_);
    const bool already = initialized_;
    LeaveCriticalSection(&cs_);
    return already ? AUDCLNT_E_ALREADY_INITIALIZED : S_OK;
  }

  HRESULT STDMETHODCALLTYPE GetBufferSizeLimits(const WAVEFORMATEX* pFormat,
                                                WINBOOL,
                                                REFERENCE_TIME* phnsMinBufferDuration,
                                                REFERENCE_TIME* phnsMaxBufferDuration) override {
    if (!pFormat || !phnsMinBufferDuration || !phnsMaxBufferDuration) {
      return E_POINTER;
    }
    WAVEFORMATEXTENSIBLE ext{};
    uint32_t fmt = 0u;
    if (!parseClientWaveFormat(pFormat, &ext, &fmt)) {
      return AUDCLNT_E_UNSUPPORTED_FORMAT;
    }
    *phnsMinBufferDuration = kMinimumPeriodHns;
    *phnsMaxBufferDuration = 20000000LL;  // 2 seconds
    return S_OK;
  }

  // IAudioClient3 methods.
  HRESULT STDMETHODCALLTYPE GetSharedModeEnginePeriod(const WAVEFORMATEX* pFormat,
                                                      UINT32* pDefaultPeriodInFrames,
                                                      UINT32* pFundamentalPeriodInFrames,
                                                      UINT32* pMinPeriodInFrames,
                                                      UINT32* pMaxPeriodInFrames) override {
    if (!pFormat || !pDefaultPeriodInFrames || !pFundamentalPeriodInFrames ||
        !pMinPeriodInFrames || !pMaxPeriodInFrames) {
      return E_POINTER;
    }
    WAVEFORMATEXTENSIBLE ext{};
    uint32_t fmt = 0u;
    if (!parseClientWaveFormat(pFormat, &ext, &fmt)) {
      return AUDCLNT_E_UNSUPPORTED_FORMAT;
    }
    const uint32_t sr = pFormat->nSamplesPerSec;
    const uint32_t fundamental = std::max<uint32_t>(1u, sr / 1000u);  // 48 frames at 48 kHz
    *pFundamentalPeriodInFrames = fundamental;
    *pDefaultPeriodInFrames = fundamental * 10u;  // 480 frames (10 ms)
    *pMinPeriodInFrames = fundamental * 2u;       // 96 frames (2 ms)
    *pMaxPeriodInFrames = fundamental * 20u;      // 960 frames (20 ms)
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE GetCurrentSharedModeEnginePeriod(WAVEFORMATEX** ppFormat,
                                                             UINT32* pCurrentPeriodInFrames) override {
    if (!ppFormat || !pCurrentPeriodInFrames) {
      return E_POINTER;
    }
    EnterCriticalSection(&cs_);
    if (!initialized_) {
      LeaveCriticalSection(&cs_);
      return AUDCLNT_E_NOT_INITIALIZED;
    }
    auto* wfx = static_cast<WAVEFORMATEXTENSIBLE*>(CoTaskMemAlloc(sizeof(WAVEFORMATEXTENSIBLE)));
    if (!wfx) {
      LeaveCriticalSection(&cs_);
      return E_OUTOFMEMORY;
    }
    *wfx = fmt_;
    *ppFormat = &wfx->Format;
    *pCurrentPeriodInFrames = periodFrames_;
    LeaveCriticalSection(&cs_);
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE InitializeSharedAudioStream(DWORD StreamFlags,
                                                        UINT32 PeriodInFrames,
                                                        const WAVEFORMATEX* pFormat,
                                                        LPCGUID AudioSessionGuid) override {
    if (!pFormat || PeriodInFrames == 0u) {
      return E_INVALIDARG;
    }
    const REFERENCE_TIME perHns =
        dxca::wasapi::framesToHns(PeriodInFrames, pFormat->nSamplesPerSec);
    return initializeInternal(AUDCLNT_SHAREMODE_SHARED, StreamFlags, perHns * 2, perHns, pFormat,
                              AudioSessionGuid);
  }

  // Service methods called by nested tearoffs.
  HRESULT renderGetBuffer(UINT32 numFramesRequested, BYTE** ppData) {
    if (!ppData) {
      return E_POINTER;
    }
    *ppData = nullptr;
    EnterCriticalSection(&cs_);
    if (!initialized_) {
      LeaveCriticalSection(&cs_);
      return AUDCLNT_E_NOT_INITIALIZED;
    }
    if (isCapturePathLocked()) {
      LeaveCriticalSection(&cs_);
      return AUDCLNT_E_WRONG_ENDPOINT_TYPE;
    }
    if (renderLocked_) {
      LeaveCriticalSection(&cs_);
      return AUDCLNT_E_OUT_OF_ORDER;
    }
    refreshCursorLocked();
    const uint32_t avail = tracker_.availableWriteFrames();
    if (numFramesRequested > avail) {
      LeaveCriticalSection(&cs_);
      return AUDCLNT_E_BUFFER_TOO_LARGE;
    }
    if (numFramesRequested == 0u) {
      renderLocked_ = true;
      renderDirectRing_ = false;
      renderLockStartFrame_ = tracker_.writeFramePos;
      renderLockFrames_ = 0u;
      *ppData = renderStaging_.data();
      LeaveCriticalSection(&cs_);
      return S_OK;
    }

    const uint32_t blockAlign = fmt_.Format.nBlockAlign;
    const uint32_t startFrame = tracker_.writeFramePos;
    if (startFrame + numFramesRequested <= bufferFrames_) {
      renderDirectRing_ = true;
      *ppData = renderRing_.data() + static_cast<size_t>(startFrame) * blockAlign;
    } else {
      renderDirectRing_ = false;
      *ppData = renderStaging_.data();
    }
    renderLocked_ = true;
    renderLockStartFrame_ = startFrame;
    renderLockFrames_ = numFramesRequested;
    LeaveCriticalSection(&cs_);
    return S_OK;
  }

  HRESULT renderReleaseBuffer(UINT32 numFramesWritten, DWORD dwFlags) {
    EnterCriticalSection(&cs_);
    if (!initialized_) {
      LeaveCriticalSection(&cs_);
      return AUDCLNT_E_NOT_INITIALIZED;
    }
    if (!renderLocked_) {
      LeaveCriticalSection(&cs_);
      return AUDCLNT_E_OUT_OF_ORDER;
    }
    if (numFramesWritten > renderLockFrames_) {
      LeaveCriticalSection(&cs_);
      return AUDCLNT_E_INVALID_SIZE;
    }

    if (numFramesWritten > 0u) {
      const uint32_t blockAlign = fmt_.Format.nBlockAlign;
      const uint8_t silenceByte = (fmt_.Format.wBitsPerSample == 8u) ? 0x80u : 0x00u;
      // If a lock-time underrun advanced the playhead past writtenFramesTotal,
      // re-anchor the committed write to tracker_.lastPlayFrame to preserve ring phase.
      const bool underranDuringLock = (tracker_.playedFramesTotal > tracker_.writtenFramesTotal);
      const uint32_t dstStartFrame = underranDuringLock ? tracker_.lastPlayFrame : renderLockStartFrame_;
      const uint32_t tailFrames = std::min<uint32_t>(numFramesWritten, bufferFrames_ - dstStartFrame);
      const uint32_t headFrames = numFramesWritten - tailFrames;
      const uint32_t off1 = dstStartFrame * blockAlign;
      const uint32_t len1 = tailFrames * blockAlign;
      const uint32_t len2 = headFrames * blockAlign;

      if ((dwFlags & AUDCLNT_BUFFERFLAGS_SILENT) != 0u) {
        std::memset(renderRing_.data() + off1, silenceByte, len1);
        if (len2 > 0u) {
          std::memset(renderRing_.data(), silenceByte, len2);
        }
      } else if (!renderDirectRing_) {
        std::memcpy(renderRing_.data() + off1, renderStaging_.data(), len1);
        if (len2 > 0u) {
          std::memcpy(renderRing_.data(), renderStaging_.data() + len1, len2);
        }
      } else if (underranDuringLock && dstStartFrame != renderLockStartFrame_) {
        const uint32_t srcOff = renderLockStartFrame_ * blockAlign;
        const uint32_t totalBytes = numFramesWritten * blockAlign;
        if (renderStaging_.size() < totalBytes) {
          renderStaging_.resize(totalBytes);
        }
        std::memcpy(renderStaging_.data(), renderRing_.data() + srcOff, totalBytes);
        std::memcpy(renderRing_.data() + off1, renderStaging_.data(), len1);
        if (len2 > 0u) {
          std::memcpy(renderRing_.data(), renderStaging_.data() + len1, len2);
        }
      }

      if (len1 > 0u) {
        patchBufferRangeLocked(off1, len1);
      }
      if (len2 > 0u) {
        patchBufferRangeLocked(0u, len2);
      }
      if ((dwFlags & AUDCLNT_BUFFERFLAGS_SILENT) == 0u) {
        float blockPeak = 0.0f;
        const bool isF32 = (dxcaFmt_ == DXCA_FMT_MONO_F32 || dxcaFmt_ == DXCA_FMT_STEREO_F32 ||
                            dxcaFmt_ == DXCA_FMT_QUAD_F32 || dxcaFmt_ == DXCA_FMT_51CHN_F32 ||
                            dxcaFmt_ == DXCA_FMT_61CHN_F32 || dxcaFmt_ == DXCA_FMT_71CHN_F32);
        const uint8_t* ptr = renderRing_.data() + off1;
        if (isF32) {
          const uint32_t samples = std::min<uint32_t>(len1 / 4u, 256u);
          const auto* fp = reinterpret_cast<const float*>(ptr);
          for (uint32_t i = 0u; i < samples; ++i) {
            blockPeak = std::max(blockPeak, std::min(1.0f, std::fabs(fp[i])));
          }
        } else if (fmt_.Format.wBitsPerSample == 16u) {
          const uint32_t samples = std::min<uint32_t>(len1 / 2u, 256u);
          const auto* sp = reinterpret_cast<const int16_t*>(ptr);
          for (uint32_t i = 0u; i < samples; ++i) {
            blockPeak = std::max(blockPeak, std::fabs(static_cast<float>(sp[i])) / 32768.0f);
          }
        }
        gState.peakMeter[(flow_ == eCapture) ? 1u : 0u].store(blockPeak, std::memory_order_relaxed);
      } else {
        gState.peakMeter[(flow_ == eCapture) ? 1u : 0u].store(0.0f, std::memory_order_relaxed);
      }
      tracker_.onReleaseWrite(numFramesWritten);
    } else if (tracker_.playedFramesTotal > tracker_.writtenFramesTotal) {
      tracker_.onReleaseWrite(0u);
    }

    renderLocked_ = false;
    renderDirectRing_ = false;
    renderLockFrames_ = 0u;
    LeaveCriticalSection(&cs_);
    return S_OK;
  }

  HRESULT captureGetNextPacketSize(UINT32* pNumFramesInNextPacket) {
    if (!pNumFramesInNextPacket) {
      return E_POINTER;
    }
    EnterCriticalSection(&cs_);
    if (!initialized_) {
      LeaveCriticalSection(&cs_);
      return AUDCLNT_E_NOT_INITIALIZED;
    }
    if (!isCapturePathLocked()) {
      LeaveCriticalSection(&cs_);
      return AUDCLNT_E_WRONG_ENDPOINT_TYPE;
    }
    *pNumFramesInNextPacket = availableCaptureFramesLocked();
    LeaveCriticalSection(&cs_);
    return S_OK;
  }

  HRESULT captureGetBuffer(BYTE** ppData,
                           UINT32* pNumFramesToRead,
                           DWORD* pdwFlags,
                           UINT64* pu64DevicePosition,
                           UINT64* pu64QPCPosition) {
    if (!ppData || !pNumFramesToRead || !pdwFlags) {
      return E_POINTER;
    }
    *ppData = nullptr;
    *pNumFramesToRead = 0u;
    *pdwFlags = 0u;

    EnterCriticalSection(&cs_);
    if (!initialized_) {
      LeaveCriticalSection(&cs_);
      return AUDCLNT_E_NOT_INITIALIZED;
    }
    if (!isCapturePathLocked()) {
      LeaveCriticalSection(&cs_);
      return AUDCLNT_E_WRONG_ENDPOINT_TYPE;
    }
    if (captureLockedFrames_ > 0u) {
      LeaveCriticalSection(&cs_);
      return AUDCLNT_E_OUT_OF_ORDER;
    }

    DxcaSharedCaptureRingHeader* hdr = winedxca_get_capture_ring_hdr();
    const uint8_t* ringData = winedxca_get_capture_ring_data();
    const uint32_t blockAlign = fmt_.Format.nBlockAlign;
    if (!hdr || !ringData || hdr->capacityBytes == 0u || blockAlign == 0u) {
      LeaveCriticalSection(&cs_);
      return AUDCLNT_S_BUFFER_EMPTY;
    }

    const uint64_t w = __atomic_load_n(&hdr->writeByteOffset, __ATOMIC_ACQUIRE);
    uint64_t r = __atomic_load_n(&hdr->readByteOffset, __ATOMIC_RELAXED);
    if (w <= r) {
      LeaveCriticalSection(&cs_);
      return AUDCLNT_S_BUFFER_EMPTY;
    }
    bool discontinuity = false;
    if (w - r > hdr->capacityBytes) {
      const uint64_t drop = (w - r) - hdr->capacityBytes;
      const uint64_t alignedDrop = ((drop + blockAlign - 1u) / blockAlign) * blockAlign;
      r = (r + alignedDrop <= w) ? (r + alignedDrop) : w;
      discontinuity = true;
    }
    uint32_t availFrames = static_cast<uint32_t>((w - r) / blockAlign);
    if (availFrames == 0u) {
      if (discontinuity) {
        __atomic_store_n(&hdr->readByteOffset, r, __ATOMIC_RELEASE);
      }
      LeaveCriticalSection(&cs_);
      return AUDCLNT_S_BUFFER_EMPTY;
    }
    if (availFrames > bufferFrames_) {
      availFrames = bufferFrames_;
    }

    const uint32_t bytesToCopy = availFrames * blockAlign;
    const uint32_t cap = hdr->capacityBytes;
    uint32_t remaining = bytesToCopy;
    uint32_t dstOff = 0u;
    uint64_t curR = r;
    while (remaining > 0u) {
      const uint32_t srcOff = static_cast<uint32_t>(curR % cap);
      const uint32_t chunk = std::min<uint32_t>(remaining, cap - srcOff);
      std::memcpy(captureStaging_.data() + dstOff, ringData + srcOff, chunk);
      dstOff += chunk;
      curR += chunk;
      remaining -= chunk;
    }

    bool allZero = true;
    for (uint32_t i = 0u; i < bytesToCopy; ++i) {
      if (captureStaging_[i] != 0u) {
        allZero = false;
        break;
      }
    }

    capturePendingReadCursor_ = r;
    capturePendingReadBytes_ = bytesToCopy;
    captureLockedFrames_ = availFrames;
    float capPeak = 0.0f;
    if (!allZero && bytesToCopy > 0u) {
      if (dxcaFmt_ == DXCA_FMT_MONO_F32 || dxcaFmt_ == DXCA_FMT_STEREO_F32) {
        const auto* pf = reinterpret_cast<const float*>(captureStaging_.data());
        const size_t n = bytesToCopy / sizeof(float);
        for (size_t i = 0u; i < n; ++i) {
          const float v = std::fabs(pf[i]);
          if (std::isfinite(v) && v > capPeak) capPeak = v;
        }
      } else if (dxcaFmt_ == DXCA_FMT_MONO8 || dxcaFmt_ == DXCA_FMT_STEREO8) {
        for (size_t i = 0u; i < bytesToCopy; ++i) {
          const float v = std::fabs((static_cast<float>(captureStaging_[i]) - 128.0f) / 128.0f);
          if (v > capPeak) capPeak = v;
        }
      } else {
        const auto* ps = reinterpret_cast<const int16_t*>(captureStaging_.data());
        const size_t n = bytesToCopy / sizeof(int16_t);
        for (size_t i = 0u; i < n; ++i) {
          const float v = std::fabs(static_cast<float>(ps[i]) / 32768.0f);
          if (v > capPeak) capPeak = v;
        }
      }
    }
    gState.peakMeter[1].store(std::clamp(capPeak, 0.0f, 1.0f), std::memory_order_relaxed);
    *ppData = captureStaging_.data();
    *pNumFramesToRead = availFrames;
    DWORD flags = allZero ? AUDCLNT_BUFFERFLAGS_SILENT : 0u;
    if (discontinuity) {
      flags |= AUDCLNT_BUFFERFLAGS_DATA_DISCONTINUITY;
    }
    *pdwFlags = flags;
    if (pu64DevicePosition) {
      *pu64DevicePosition = captureDeviceFrames_;
    }
    if (pu64QPCPosition) {
      *pu64QPCPosition = queryQpcInHns();
    }
    LeaveCriticalSection(&cs_);
    return S_OK;
  }

  HRESULT captureReleaseBuffer(UINT32 numFramesRead) {
    EnterCriticalSection(&cs_);
    if (!initialized_) {
      LeaveCriticalSection(&cs_);
      return AUDCLNT_E_NOT_INITIALIZED;
    }
    if (captureLockedFrames_ == 0u) {
      LeaveCriticalSection(&cs_);
      return (numFramesRead == 0u) ? S_OK : AUDCLNT_E_OUT_OF_ORDER;
    }
    if (numFramesRead != 0u && numFramesRead != captureLockedFrames_) {
      LeaveCriticalSection(&cs_);
      return AUDCLNT_E_INVALID_SIZE;
    }
    if (numFramesRead > 0u) {
      DxcaSharedCaptureRingHeader* hdr = winedxca_get_capture_ring_hdr();
      if (hdr) {
        __atomic_store_n(&hdr->readByteOffset,
                         capturePendingReadCursor_ + capturePendingReadBytes_,
                         __ATOMIC_RELEASE);
      }
      captureDeviceFrames_ += numFramesRead;
    }
    captureLockedFrames_ = 0u;
    capturePendingReadBytes_ = 0u;
    LeaveCriticalSection(&cs_);
    return S_OK;
  }

  HRESULT clockGetFrequency(UINT64* pu64Frequency) {
    if (!pu64Frequency) {
      return E_POINTER;
    }
    EnterCriticalSection(&cs_);
    if (!initialized_) {
      LeaveCriticalSection(&cs_);
      return AUDCLNT_E_NOT_INITIALIZED;
    }
    *pu64Frequency = (!isCapturePathLocked())
                         ? tracker_.clockFrequencyBytesPerSec()
                         : (static_cast<UINT64>(fmt_.Format.nSamplesPerSec) *
                            fmt_.Format.nBlockAlign);
    LeaveCriticalSection(&cs_);
    return S_OK;
  }

  HRESULT clockGetPosition(UINT64* pu64Position, UINT64* pu64QPCPosition) {
    if (!pu64Position) {
      return E_POINTER;
    }
    EnterCriticalSection(&cs_);
    if (!initialized_) {
      LeaveCriticalSection(&cs_);
      return AUDCLNT_E_NOT_INITIALIZED;
    }
    if (!isCapturePathLocked()) {
      refreshCursorLocked();
      *pu64Position = tracker_.clockPositionBytes();
    } else {
      *pu64Position = captureDeviceFrames_ * fmt_.Format.nBlockAlign;
    }
    LeaveCriticalSection(&cs_);
    if (pu64QPCPosition) {
      *pu64QPCPosition = queryQpcInHns();
    }
    return S_OK;
  }

  HRESULT clockGetDevicePosition(UINT64* pu64DevicePosition, UINT64* pu64QPCPosition) {
    if (!pu64DevicePosition) {
      return E_POINTER;
    }
    EnterCriticalSection(&cs_);
    if (!initialized_) {
      LeaveCriticalSection(&cs_);
      return AUDCLNT_E_NOT_INITIALIZED;
    }
    if (!isCapturePathLocked()) {
      refreshCursorLocked();
      *pu64DevicePosition = tracker_.playedFramesTotal;
    } else {
      *pu64DevicePosition = captureDeviceFrames_;
    }
    LeaveCriticalSection(&cs_);
    if (pu64QPCPosition) {
      *pu64QPCPosition = queryQpcInHns();
    }
    return S_OK;
  }

  HRESULT setMasterVolume(float level) {
    if (!std::isfinite(level) || level < 0.0f || level > 1.0f) {
      return E_INVALIDARG;
    }
    gState.ensureInit();
    EnterCriticalSection(&gState.cs);
    gState.sessionVolumeScalar = level;
    LeaveCriticalSection(&gState.cs);
    gState.refreshAllRenderClients();
    return S_OK;
  }

  HRESULT getMasterVolume(float* outLevel) {
    if (!outLevel) {
      return E_POINTER;
    }
    gState.ensureInit();
    EnterCriticalSection(&gState.cs);
    *outLevel = gState.sessionVolumeScalar;
    LeaveCriticalSection(&gState.cs);
    return S_OK;
  }

  HRESULT setMute(WINBOOL bMute) {
    gState.ensureInit();
    EnterCriticalSection(&gState.cs);
    gState.sessionMuted = (bMute != FALSE);
    LeaveCriticalSection(&gState.cs);
    gState.refreshAllRenderClients();
    return S_OK;
  }

  HRESULT getMute(WINBOOL* pbMute) {
    if (!pbMute) {
      return E_POINTER;
    }
    gState.ensureInit();
    EnterCriticalSection(&gState.cs);
    *pbMute = gState.sessionMuted ? TRUE : FALSE;
    LeaveCriticalSection(&gState.cs);
    return S_OK;
  }

  HRESULT getStreamChannelCount(UINT32* outCount) {
    if (!outCount) {
      return E_POINTER;
    }
    EnterCriticalSection(&cs_);
    *outCount = fmt_.Format.nChannels;
    LeaveCriticalSection(&cs_);
    return S_OK;
  }

  HRESULT setStreamChannelVolume(UINT32 index, float level) {
    if (!std::isfinite(level) || level < 0.0f || level > 1.0f) {
      return E_INVALIDARG;
    }
    EnterCriticalSection(&cs_);
    if (index >= fmt_.Format.nChannels || index >= channelVolumes_.size()) {
      LeaveCriticalSection(&cs_);
      return E_INVALIDARG;
    }
    channelVolumes_[index] = level;
    pushGainPanLocked();
    LeaveCriticalSection(&cs_);
    return S_OK;
  }

  HRESULT getStreamChannelVolume(UINT32 index, float* outLevel) {
    if (!outLevel) {
      return E_POINTER;
    }
    EnterCriticalSection(&cs_);
    if (index >= fmt_.Format.nChannels || index >= channelVolumes_.size()) {
      LeaveCriticalSection(&cs_);
      return E_INVALIDARG;
    }
    *outLevel = channelVolumes_[index];
    LeaveCriticalSection(&cs_);
    return S_OK;
  }

  HRESULT setStreamAllVolumes(UINT32 count, const float* vols) {
    if (!vols) {
      return E_POINTER;
    }
    EnterCriticalSection(&cs_);
    if (count != fmt_.Format.nChannels || count > channelVolumes_.size()) {
      LeaveCriticalSection(&cs_);
      return E_INVALIDARG;
    }
    for (UINT32 i = 0u; i < count; ++i) {
      if (!std::isfinite(vols[i]) || vols[i] < 0.0f || vols[i] > 1.0f) {
        LeaveCriticalSection(&cs_);
        return E_INVALIDARG;
      }
    }
    for (UINT32 i = 0u; i < count; ++i) {
      channelVolumes_[i] = vols[i];
    }
    pushGainPanLocked();
    LeaveCriticalSection(&cs_);
    return S_OK;
  }

  HRESULT getStreamAllVolumes(UINT32 count, float* vols) {
    if (!vols) {
      return E_POINTER;
    }
    EnterCriticalSection(&cs_);
    if (count != fmt_.Format.nChannels || count > channelVolumes_.size()) {
      LeaveCriticalSection(&cs_);
      return E_INVALIDARG;
    }
    for (UINT32 i = 0u; i < count; ++i) {
      vols[i] = channelVolumes_[i];
    }
    LeaveCriticalSection(&cs_);
    return S_OK;
  }

 private:
  static DWORD WINAPI eventPumpProc(LPVOID param) {
    auto* self = static_cast<DxcaAudioClient*>(param);
    return self->runEventPump();
  }

  DWORD runEventPump() {
    uint64_t lastSignaledWriteMarker = UINT64_MAX;
    uint64_t lastSignaledCapWritePos = UINT64_MAX;
    while (!pumpStop_.load(std::memory_order_acquire)) {
      if (stopPumpEvent_) {
        if (WaitForSingleObject(stopPumpEvent_, 4u) == WAIT_OBJECT_0) {
          break;
        }
      } else {
        Sleep(4u);
      }

      EnterCriticalSection(&cs_);
      if (started_ && eventCallback_ && eventHandle_) {
        bool shouldSignal = false;
        if (!isCapturePathLocked()) {
          refreshCursorLocked();
          const uint32_t avail = tracker_.availableWriteFrames();
          if (avail >= periodFrames_ && tracker_.playedFramesTotal != lastSignaledWriteMarker) {
            lastSignaledWriteMarker = tracker_.playedFramesTotal;
            shouldSignal = true;
          }
        } else {
          const DxcaSharedCaptureRingHeader* hdr = winedxca_get_capture_ring_hdr();
          const uint64_t wPos =
              hdr ? __atomic_load_n(&hdr->writeByteOffset, __ATOMIC_ACQUIRE) : 0ull;
          const uint32_t avail = availableCaptureFramesLocked();
          if (avail > 0u && wPos != lastSignaledCapWritePos) {
            lastSignaledCapWritePos = wPos;
            shouldSignal = true;
          }
        }
        if (shouldSignal) {
          // Signal while holding cs_ so SetEventHandle() cannot CloseHandle(eventHandle_) concurrently.
          SetEvent(eventHandle_);
        }
      }
      LeaveCriticalSection(&cs_);
    }
    return 0u;
  }

  void startEventPumpLocked() {
    if (!eventCallback_ || !eventHandle_ || pumpThread_) {
      return;
    }
    pumpStop_.store(false, std::memory_order_release);
    if (!stopPumpEvent_) {
      stopPumpEvent_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    } else {
      ResetEvent(stopPumpEvent_);
    }
    pumpThread_ = CreateThread(nullptr, 0u, &DxcaAudioClient::eventPumpProc, this, 0u, nullptr);
  }

  void stopEventPump() {
    pumpStop_.store(true, std::memory_order_release);
    if (stopPumpEvent_) {
      SetEvent(stopPumpEvent_);
    }
    HANDLE t = nullptr;
    EnterCriticalSection(&cs_);
    t = pumpThread_;
    pumpThread_ = nullptr;
    LeaveCriticalSection(&cs_);
    if (t) {
      WaitForSingleObject(t, INFINITE);
      CloseHandle(t);
    }
  }

  bool uploadFullSilenceLocked() {
    if (bufferBytes_ == 0u || bufferId_ == 0u) {
      return false;
    }
    const uint8_t silenceByte = (fmt_.Format.wBitsPerSample == 8u) ? 0x80u : 0x00u;
    std::vector<uint8_t> zeros(std::min<uint32_t>(bufferBytes_, 512u * 1024u), silenceByte);
    if (bufferBytes_ <= zeros.size()) {
      uint32_t poolOff = 0u;
      if (!stagePoolSlice(zeros.data(), bufferBytes_, &poolOff)) {
        return false;
      }
      DxcaCmdBufferDataPayload data{};
      data.bufferId = bufferId_;
      data.format = dxcaFmt_;
      data.sampleRate = fmt_.Format.nSamplesPerSec;
      data.poolOffset = poolOff;
      data.byteLength = bufferBytes_;
      return winedxca_submit_packet(DXCA_CMD_BUFFER_DATA, 0u, &data, sizeof(data), 1, nullptr) != 0;
    }
    // Larger buffers use sync upload path once at Initialize/Reset.
    return winedxca_upload_buffer_sync(bufferId_, dxcaFmt_, fmt_.Format.nSamplesPerSec,
                                       renderRing_.data(), bufferBytes_) != 0;
  }

  void patchBufferRangeLocked(uint32_t dstByteOffset, uint32_t byteLength) {
    uint32_t remaining = byteLength;
    uint32_t curOff = dstByteOffset;
    while (remaining > 0u) {
      const uint32_t chunk = std::min<uint32_t>(remaining, 256u * 1024u);
      uint32_t poolOff = 0u;
      if (!stagePoolSlice(renderRing_.data() + curOff, chunk, &poolOff)) {
        // Fallback to synchronous full-ring upload when the shared PCM staging pool is full.
        (void)winedxca_upload_buffer_sync(bufferId_, dxcaFmt_, fmt_.Format.nSamplesPerSec,
                                          renderRing_.data(), bufferBytes_);
        break;
      }
      DxcaCmdBufferPatchPayload patch{};
      patch.bufferId = bufferId_;
      patch.format = dxcaFmt_;
      patch.sampleRate = fmt_.Format.nSamplesPerSec;
      patch.poolOffset = poolOff;
      patch.dstByteOffset = curOff;
      patch.byteLength = chunk;
      winedxca_submit_packet(DXCA_CMD_BUFFER_PATCH, 0u, &patch, sizeof(patch), 0, nullptr);
      curOff += chunk;
      remaining -= chunk;
    }
  }

  void refreshCursorLocked() noexcept {
    if (isCapturePathLocked() || voiceId_ == 0u) {
      return;
    }
    const DxcaSharedCursorSlot* slot = winedxca_get_cursor_slot(voiceId_);
    if (!slot) {
      return;
    }
    // Acquire barrier on completedRenderEpoch guarantees coherent playByteOffset/notifyEpoch.
    (void)__atomic_load_n(&slot->completedRenderEpoch, __ATOMIC_ACQUIRE);
    const uint64_t rawPlayBytes = __atomic_load_n(&slot->playByteOffset, __ATOMIC_RELAXED);
    const uint32_t notifyEpoch = __atomic_load_n(&slot->notifyEpoch, __ATOMIC_RELAXED);
    tracker_.observeCursor(rawPlayBytes, notifyEpoch, started_, renderLocked_);
  }

  uint32_t availableCaptureFramesLocked() const noexcept {
    const DxcaSharedCaptureRingHeader* hdr = winedxca_get_capture_ring_hdr();
    const uint32_t blockAlign = fmt_.Format.nBlockAlign;
    if (!hdr || hdr->capacityBytes == 0u || blockAlign == 0u) {
      return 0u;
    }
    const uint64_t w = __atomic_load_n(&hdr->writeByteOffset, __ATOMIC_ACQUIRE);
    const uint64_t r = __atomic_load_n(&hdr->readByteOffset, __ATOMIC_RELAXED);
    if (w <= r) {
      return 0u;
    }
    const uint64_t capped = std::min<uint64_t>(w - r, hdr->capacityBytes);
    const uint32_t frames = static_cast<uint32_t>(capped / blockAlign);
    return std::min<uint32_t>(frames, bufferFrames_);
  }

  void pushGainPanLocked() {
    if (!initialized_ || isCapturePathLocked() || voiceId_ == 0u) {
      return;
    }
    float epL = 1.0f;
    float epR = 1.0f;
    float ses = 1.0f;
    bool extMuted = false;
    gState.getEndpointAndSessionScalars(epL, epR, ses, extMuted);
    const uint32_t chCount = fmt_.Format.nChannels;
    float combinedCh[2] = {epL, epR};
    if (chCount == 1u && !channelVolumes_.empty()) {
      const float s0 = std::isfinite(channelVolumes_[0]) ? std::clamp(channelVolumes_[0], 0.0f, 1.0f) : 1.0f;
      combinedCh[0] = s0 * epL;
      combinedCh[1] = s0 * epR;
    } else if (chCount >= 2u && channelVolumes_.size() >= 2u) {
      const float s0 = std::isfinite(channelVolumes_[0]) ? std::clamp(channelVolumes_[0], 0.0f, 1.0f) : 1.0f;
      const float s1 = std::isfinite(channelVolumes_[1]) ? std::clamp(channelVolumes_[1], 0.0f, 1.0f) : 1.0f;
      combinedCh[0] = s0 * epL;
      combinedCh[1] = s1 * epR;
    }
    float gain = 1.0f;
    float pan = 0.0f;
    dxca::wasapi::computeStereoGainPan(combinedCh, 2u, ses, extMuted, gain, pan);
    DxcaCmdVoiceParamsPayload vp{};
    vp.gain = gain;
    vp.pan = pan;
    vp.paramMask = DXCA_VPARAM_GAIN | DXCA_VPARAM_PAN;
    winedxca_submit_packet(DXCA_CMD_VOICE_SET_PARAMS, voiceId_, &vp, sizeof(vp), 0, nullptr);
  }

  void refreshExternalGain() {
    EnterCriticalSection(&cs_);
    pushGainPanLocked();
    LeaveCriticalSection(&cs_);
  }

  void cleanupResources() {
    stopEventPump();
    if (stopPumpEvent_) {
      CloseHandle(stopPumpEvent_);
      stopPumpEvent_ = nullptr;
    }
    if (eventHandle_ && eventHandleOwned_) {
      CloseHandle(eventHandle_);
      eventHandle_ = nullptr;
      eventHandleOwned_ = false;
    }
    if (initialized_ && sessionOpen_) {
      if (!isCapturePathLocked()) {
        if (voiceId_ != 0u) {
          winedxca_submit_packet(DXCA_CMD_VOICE_DELETE, voiceId_, nullptr, 0u, 1, nullptr);
          gState.freeVoice(voiceId_);
          voiceId_ = 0u;
        }
        if (bufferId_ != 0u) {
          DxcaCmdBufferDeletePayload del{bufferId_, 0u};
          winedxca_submit_packet(DXCA_CMD_BUFFER_DELETE, 0u, &del, sizeof(del), 1, nullptr);
          gState.freeBuffer(bufferId_);
          bufferId_ = 0u;
        }
        winedxca_flush_sync();
      } else if (started_) {
        DxcaCmdCaptureControlPayload capStop{DXCA_CAPTURE_ACT_STOP, 0u, 0u, 0u};
        winedxca_submit_packet(DXCA_CMD_CAPTURE_CONTROL, 0u, &capStop, sizeof(capStop), 1, nullptr);
        winedxca_flush_sync();
      }
    }
    initialized_ = false;
    started_ = false;
  }

  bool isCapturePathLocked() const noexcept { return flow_ == eCapture || loopback_; }

 public:
  bool isCapturePath() {
    EnterCriticalSection(&cs_);
    const bool r = isCapturePathLocked();
    LeaveCriticalSection(&cs_);
    return r;
  }

  HRESULT setClockAdjustedSampleRate(float newRate) {
    EnterCriticalSection(&cs_);
    if (!initialized_) {
      LeaveCriticalSection(&cs_);
      return AUDCLNT_E_NOT_INITIALIZED;
    }
    const float ratio = dxca::wasapi::computeSampleRatePitchRatio(newRate, fmt_.Format.nSamplesPerSec);
    if (ratio <= 0.0f) {
      LeaveCriticalSection(&cs_);
      return E_INVALIDARG;
    }
    if (!isCapturePathLocked() && voiceId_ != 0u) {
      DxcaCmdVoiceParamsPayload vp{};
      vp.pitch = ratio;
      vp.paramMask = DXCA_VPARAM_PITCH;
      winedxca_submit_packet(DXCA_CMD_VOICE_SET_PARAMS, voiceId_, &vp, sizeof(vp), 0, nullptr);
    }
    LeaveCriticalSection(&cs_);
    return S_OK;
  }

 private:
  friend HRESULT STDMETHODCALLTYPE DxcaGetServiceImpl(DxcaAudioClient*, REFIID, void**);
  friend struct WasapiGlobalState;

  dxca::protocol::TryAddRefCounter refCount_{1};
  CRITICAL_SECTION cs_{};
  EDataFlow flow_ = eRender;
  bool loopback_ = false;
  bool sessionOpen_ = false;
  bool initialized_ = false;
  bool started_ = false;
  bool eventCallback_ = false;
  DWORD streamFlags_ = 0u;
  WAVEFORMATEXTENSIBLE fmt_{};
  uint32_t dxcaFmt_ = 0u;
  uint32_t periodFrames_ = 480u;
  uint32_t bufferFrames_ = 0u;
  uint32_t bufferBytes_ = 0u;
  uint32_t voiceId_ = 0u;
  uint32_t bufferId_ = 0u;
  GUID sessionGuid_{};

  std::vector<uint8_t> renderRing_{};
  std::vector<uint8_t> renderStaging_{};
  std::vector<uint8_t> captureStaging_{};
  dxca::wasapi::WasapiRingTracker tracker_{};

  bool renderLocked_ = false;
  bool renderDirectRing_ = false;
  uint32_t renderLockStartFrame_ = 0u;
  uint32_t renderLockFrames_ = 0u;

  uint32_t captureLockedFrames_ = 0u;
  uint64_t capturePendingReadCursor_ = 0u;
  uint32_t capturePendingReadBytes_ = 0u;
  uint64_t captureDeviceFrames_ = 0u;

  std::array<float, 8u> channelVolumes_{};

  HANDLE eventHandle_ = nullptr;
  bool eventHandleOwned_ = false;
  HANDLE stopPumpEvent_ = nullptr;
  HANDLE pumpThread_ = nullptr;
  std::atomic<bool> pumpStop_{false};

  DxcaAudioSessionControl* sessionControl_ = nullptr;
};

template <typename Iface>
class DxcaClientServiceBase : public Iface {
 public:
  explicit DxcaClientServiceBase(DxcaAudioClient* parent) : parent_(parent) {
    parent_->AddRef();
    gState.activeComObjects.fetch_add(1, std::memory_order_relaxed);
  }

  virtual ~DxcaClientServiceBase() {
    parent_->Release();
    gState.activeComObjects.fetch_sub(1, std::memory_order_relaxed);
  }

  ULONG STDMETHODCALLTYPE AddRef() override {
    return static_cast<ULONG>(refCount_.addRef());
  }

  bool tryAddRef() noexcept {
    return refCount_.tryAddRef();
  }

  ULONG STDMETHODCALLTYPE Release() override {
    const int32_t next = refCount_.release();
    if (next == 0) {
      delete this;
    }
    return static_cast<ULONG>(next);
  }

 protected:
  dxca::protocol::TryAddRefCounter refCount_{1};
  DxcaAudioClient* parent_ = nullptr;
};

class DxcaAudioRenderClient final : public DxcaClientServiceBase<IAudioRenderClient> {
 public:
  using DxcaClientServiceBase::DxcaClientServiceBase;

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IAudioRenderClient)) {
      *ppv = static_cast<IAudioRenderClient*>(this);
      AddRef();
      return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
  }

  HRESULT STDMETHODCALLTYPE GetBuffer(UINT32 NumFramesRequested, BYTE** ppData) override {
    return parent_->renderGetBuffer(NumFramesRequested, ppData);
  }

  HRESULT STDMETHODCALLTYPE ReleaseBuffer(UINT32 NumFramesWritten, DWORD dwFlags) override {
    return parent_->renderReleaseBuffer(NumFramesWritten, dwFlags);
  }
};

class DxcaAudioCaptureClient final : public DxcaClientServiceBase<IAudioCaptureClient> {
 public:
  using DxcaClientServiceBase::DxcaClientServiceBase;

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IAudioCaptureClient)) {
      *ppv = static_cast<IAudioCaptureClient*>(this);
      AddRef();
      return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
  }

  HRESULT STDMETHODCALLTYPE GetBuffer(BYTE** ppData,
                                      UINT32* pNumFramesToRead,
                                      DWORD* pdwFlags,
                                      UINT64* pu64DevicePosition,
                                      UINT64* pu64QPCPosition) override {
    return parent_->captureGetBuffer(ppData, pNumFramesToRead, pdwFlags, pu64DevicePosition,
                                     pu64QPCPosition);
  }

  HRESULT STDMETHODCALLTYPE ReleaseBuffer(UINT32 NumFramesRead) override {
    return parent_->captureReleaseBuffer(NumFramesRead);
  }

  HRESULT STDMETHODCALLTYPE GetNextPacketSize(UINT32* pNumFramesInNextPacket) override {
    return parent_->captureGetNextPacketSize(pNumFramesInNextPacket);
  }
};

class DxcaAudioClock final : public DxcaClientServiceBase<IAudioClock>, public IAudioClock2 {
 public:
  using DxcaClientServiceBase::DxcaClientServiceBase;

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IAudioClock)) {
      *ppv = static_cast<IAudioClock*>(this);
      AddRef();
      return S_OK;
    }
    if (IsEqualGUID(riid, IID_IAudioClock2)) {
      *ppv = static_cast<IAudioClock2*>(this);
      AddRef();
      return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
  }

  ULONG STDMETHODCALLTYPE AddRef() override { return DxcaClientServiceBase::AddRef(); }
  ULONG STDMETHODCALLTYPE Release() override { return DxcaClientServiceBase::Release(); }

  HRESULT STDMETHODCALLTYPE GetFrequency(UINT64* pu64Frequency) override {
    return parent_->clockGetFrequency(pu64Frequency);
  }

  HRESULT STDMETHODCALLTYPE GetPosition(UINT64* pu64Position, UINT64* pu64QPCPosition) override {
    return parent_->clockGetPosition(pu64Position, pu64QPCPosition);
  }

  HRESULT STDMETHODCALLTYPE GetCharacteristics(DWORD* pdwCharacteristics) override {
    if (!pdwCharacteristics) return E_POINTER;
    *pdwCharacteristics = AUDIOCLOCK_CHARACTERISTIC_FIXED_FREQ;
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE GetDevicePosition(UINT64* DevicePosition,
                                            UINT64* QPCPosition) override {
    return parent_->clockGetDevicePosition(DevicePosition, QPCPosition);
  }
};

class DxcaSimpleAudioVolume final : public DxcaClientServiceBase<ISimpleAudioVolume> {
 public:
  using DxcaClientServiceBase::DxcaClientServiceBase;

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_ISimpleAudioVolume)) {
      *ppv = static_cast<ISimpleAudioVolume*>(this);
      AddRef();
      return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
  }

  HRESULT STDMETHODCALLTYPE SetMasterVolume(float fLevel, LPCGUID) override {
    return parent_->setMasterVolume(fLevel);
  }

  HRESULT STDMETHODCALLTYPE GetMasterVolume(float* pfLevel) override {
    return parent_->getMasterVolume(pfLevel);
  }

  HRESULT STDMETHODCALLTYPE SetMute(const WINBOOL bMute, LPCGUID) override {
    return parent_->setMute(bMute);
  }

  HRESULT STDMETHODCALLTYPE GetMute(WINBOOL* pbMute) override {
    return parent_->getMute(pbMute);
  }
};

class DxcaAudioStreamVolume final : public DxcaClientServiceBase<IAudioStreamVolume>,
                                    public IChannelAudioVolume {
 public:
  using DxcaClientServiceBase::DxcaClientServiceBase;

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IAudioStreamVolume)) {
      *ppv = static_cast<IAudioStreamVolume*>(this);
      AddRef();
      return S_OK;
    }
    if (IsEqualGUID(riid, IID_IChannelAudioVolume)) {
      *ppv = static_cast<IChannelAudioVolume*>(this);
      AddRef();
      return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
  }

  ULONG STDMETHODCALLTYPE AddRef() override { return DxcaClientServiceBase::AddRef(); }
  ULONG STDMETHODCALLTYPE Release() override { return DxcaClientServiceBase::Release(); }

  HRESULT STDMETHODCALLTYPE GetChannelCount(UINT32* pdwCount) override {
    return parent_->getStreamChannelCount(pdwCount);
  }

  HRESULT STDMETHODCALLTYPE SetChannelVolume(UINT32 dwIndex, const float fLevel) override {
    return parent_->setStreamChannelVolume(dwIndex, fLevel);
  }

  HRESULT STDMETHODCALLTYPE SetChannelVolume(UINT32 dwIndex,
                                             const float fLevel,
                                             LPCGUID) override {
    return parent_->setStreamChannelVolume(dwIndex, fLevel);
  }

  HRESULT STDMETHODCALLTYPE GetChannelVolume(UINT32 dwIndex, float* pfLevel) override {
    return parent_->getStreamChannelVolume(dwIndex, pfLevel);
  }

  HRESULT STDMETHODCALLTYPE SetAllVolumes(UINT32 dwCount, const float* pfVolumes) override {
    return parent_->setStreamAllVolumes(dwCount, pfVolumes);
  }

  HRESULT STDMETHODCALLTYPE SetAllVolumes(UINT32 dwCount,
                                          const float* pfVolumes,
                                          LPCGUID) override {
    return parent_->setStreamAllVolumes(dwCount, pfVolumes);
  }

  HRESULT STDMETHODCALLTYPE GetAllVolumes(UINT32 dwCount, float* pfVolumes) override {
    return parent_->getStreamAllVolumes(dwCount, pfVolumes);
  }
};

HRESULT STDMETHODCALLTYPE DxcaGetServiceImpl(DxcaAudioClient* client, REFIID riid, void** ppv) {
  if (!ppv) {
    return E_POINTER;
  }
  *ppv = nullptr;
  EnterCriticalSection(&client->cs_);
  const bool ready = client->initialized_;
  const bool isCap = client->isCapturePathLocked();
  DxcaAudioSessionControl* sc = client->sessionControl_;
  LeaveCriticalSection(&client->cs_);
  if (!ready) {
    return AUDCLNT_E_NOT_INITIALIZED;
  }

  if (IsEqualGUID(riid, IID_IAudioRenderClient)) {
    if (isCap) {
      return AUDCLNT_E_WRONG_ENDPOINT_TYPE;
    }
    auto* obj = new (std::nothrow) DxcaAudioRenderClient(client);
    *ppv = static_cast<IAudioRenderClient*>(obj);
    return obj ? S_OK : E_OUTOFMEMORY;
  }
  if (IsEqualGUID(riid, IID_IAudioCaptureClient)) {
    if (!isCap) {
      return AUDCLNT_E_WRONG_ENDPOINT_TYPE;
    }
    auto* obj = new (std::nothrow) DxcaAudioCaptureClient(client);
    *ppv = static_cast<IAudioCaptureClient*>(obj);
    return obj ? S_OK : E_OUTOFMEMORY;
  }
  if (IsEqualGUID(riid, IID_IAudioClock) || IsEqualGUID(riid, IID_IAudioClock2)) {
    auto* obj = new (std::nothrow) DxcaAudioClock(client);
    if (!obj) {
      return E_OUTOFMEMORY;
    }
    const HRESULT hr = obj->QueryInterface(riid, ppv);
    obj->Release();
    return hr;
  }
  if (IsEqualGUID(riid, IID_ISimpleAudioVolume)) {
    auto* obj = new (std::nothrow) DxcaSimpleAudioVolume(client);
    *ppv = static_cast<ISimpleAudioVolume*>(obj);
    return obj ? S_OK : E_OUTOFMEMORY;
  }
  if (IsEqualGUID(riid, IID_IAudioStreamVolume) || IsEqualGUID(riid, IID_IChannelAudioVolume)) {
    auto* obj = new (std::nothrow) DxcaAudioStreamVolume(client);
    if (!obj) {
      return E_OUTOFMEMORY;
    }
    const HRESULT hr = obj->QueryInterface(riid, ppv);
    obj->Release();
    return hr;
  }
  if (IsEqualGUID(riid, IID_IAudioSessionControl) || IsEqualGUID(riid, IID_IAudioSessionControl2)) {
    if (!sc) {
      return E_NOINTERFACE;
    }
    return sc->QueryInterface(riid, ppv);
  }
  if (IsEqualGUID(riid, IID_IAudioClockAdjustment)) {
    class DxcaAudioClockAdjustment final : public DxcaClientServiceBase<IAudioClockAdjustment> {
     public:
      explicit DxcaAudioClockAdjustment(DxcaAudioClient* parent)
          : DxcaClientServiceBase(parent) {}
      HRESULT STDMETHODCALLTYPE QueryInterface(REFIID qriid, void** qppv) override {
        if (!qppv) return E_POINTER;
        if (IsEqualGUID(qriid, IID_IUnknown) || IsEqualGUID(qriid, IID_IAudioClockAdjustment)) {
          *qppv = static_cast<IAudioClockAdjustment*>(this);
          AddRef();
          return S_OK;
        }
        *qppv = nullptr;
        return E_NOINTERFACE;
      }
      HRESULT STDMETHODCALLTYPE SetSampleRate(float flSampleRate) override {
        return parent_->setClockAdjustedSampleRate(flSampleRate);
      }
    };
    auto* obj = new (std::nothrow) DxcaAudioClockAdjustment(client);
    *ppv = static_cast<IAudioClockAdjustment*>(obj);
    return obj ? S_OK : E_OUTOFMEMORY;
  }
  return E_NOINTERFACE;
}

HRESULT STDMETHODCALLTYPE DxcaAudioClient::GetService(REFIID riid, void** ppv) {
  return DxcaGetServiceImpl(this, riid, ppv);
}

class DxcaStandaloneSessionVolume final : public ISimpleAudioVolume {
 public:
  DxcaStandaloneSessionVolume() {
    gState.activeComObjects.fetch_add(1, std::memory_order_relaxed);
  }
  ~DxcaStandaloneSessionVolume() {
    gState.activeComObjects.fetch_sub(1, std::memory_order_relaxed);
  }

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_ISimpleAudioVolume)) {
      *ppv = static_cast<ISimpleAudioVolume*>(this);
      AddRef();
      return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
  }
  ULONG STDMETHODCALLTYPE AddRef() override {
    return static_cast<ULONG>(InterlockedIncrement(&refCount_));
  }
  ULONG STDMETHODCALLTYPE Release() override {
    const LONG next = InterlockedDecrement(&refCount_);
    if (next == 0) delete this;
    return static_cast<ULONG>(next);
  }
  HRESULT STDMETHODCALLTYPE SetMasterVolume(float fLevel, LPCGUID) override {
    if (!std::isfinite(fLevel) || fLevel < 0.0f || fLevel > 1.0f) return E_INVALIDARG;
    gState.ensureInit();
    EnterCriticalSection(&gState.cs);
    gState.sessionVolumeScalar = fLevel;
    LeaveCriticalSection(&gState.cs);
    gState.refreshAllRenderClients();
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetMasterVolume(float* pfLevel) override {
    if (!pfLevel) return E_POINTER;
    gState.ensureInit();
    EnterCriticalSection(&gState.cs);
    *pfLevel = gState.sessionVolumeScalar;
    LeaveCriticalSection(&gState.cs);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE SetMute(const WINBOOL bMute, LPCGUID) override {
    gState.ensureInit();
    EnterCriticalSection(&gState.cs);
    gState.sessionMuted = (bMute != FALSE);
    LeaveCriticalSection(&gState.cs);
    gState.refreshAllRenderClients();
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetMute(WINBOOL* pbMute) override {
    if (!pbMute) return E_POINTER;
    gState.ensureInit();
    EnterCriticalSection(&gState.cs);
    *pbMute = gState.sessionMuted ? TRUE : FALSE;
    LeaveCriticalSection(&gState.cs);
    return S_OK;
  }

 private:
  LONG refCount_ = 1;
};

void WasapiGlobalState::refreshAllRenderClients() {
  if (!csInitialized) return;
  std::vector<DxcaAudioClient*> snapshot;
  EnterCriticalSection(&cs);
  snapshot.reserve(activeClients.size());
  for (auto* c : activeClients) {
    if (c && c->tryAddRef()) {
      snapshot.push_back(c);
    }
  }
  LeaveCriticalSection(&cs);
  for (auto* c : snapshot) {
    c->refreshExternalGain();
    c->Release();
  }
}

class DxcaSessionEnumerator final : public IAudioSessionEnumerator {
 public:
  explicit DxcaSessionEnumerator(IAudioSessionControl* ctrl) : ctrl_(ctrl) {
    if (ctrl_) ctrl_->AddRef();
    gState.activeComObjects.fetch_add(1, std::memory_order_relaxed);
  }
  ~DxcaSessionEnumerator() {
    if (ctrl_) ctrl_->Release();
    gState.activeComObjects.fetch_sub(1, std::memory_order_relaxed);
  }

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IAudioSessionEnumerator)) {
      *ppv = static_cast<IAudioSessionEnumerator*>(this);
      AddRef();
      return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
  }
  ULONG STDMETHODCALLTYPE AddRef() override {
    return static_cast<ULONG>(InterlockedIncrement(&refCount_));
  }
  ULONG STDMETHODCALLTYPE Release() override {
    const LONG next = InterlockedDecrement(&refCount_);
    if (next == 0) delete this;
    return static_cast<ULONG>(next);
  }
  HRESULT STDMETHODCALLTYPE GetCount(int* SessionCount) override {
    if (!SessionCount) return E_POINTER;
    *SessionCount = ctrl_ ? 1 : 0;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetSession(int SessionCount, IAudioSessionControl** Session) override {
    if (!Session) return E_POINTER;
    if (SessionCount != 0 || !ctrl_) {
      *Session = nullptr;
      return E_INVALIDARG;
    }
    ctrl_->AddRef();
    *Session = ctrl_;
    return S_OK;
  }

 private:
  LONG refCount_ = 1;
  IAudioSessionControl* ctrl_ = nullptr;
};

class DxcaAudioSessionManager final : public IAudioSessionManager2 {
 public:
  DxcaAudioSessionManager() {
    defaultControl_ = new (std::nothrow) DxcaAudioSessionControl(GUID{});
    gState.activeComObjects.fetch_add(1, std::memory_order_relaxed);
  }
  ~DxcaAudioSessionManager() {
    if (defaultControl_) defaultControl_->Release();
    gState.activeComObjects.fetch_sub(1, std::memory_order_relaxed);
  }

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IAudioSessionManager) ||
        IsEqualGUID(riid, IID_IAudioSessionManager2)) {
      *ppv = static_cast<IAudioSessionManager2*>(this);
      AddRef();
      return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
  }
  ULONG STDMETHODCALLTYPE AddRef() override {
    return static_cast<ULONG>(InterlockedIncrement(&refCount_));
  }
  ULONG STDMETHODCALLTYPE Release() override {
    const LONG next = InterlockedDecrement(&refCount_);
    if (next == 0) delete this;
    return static_cast<ULONG>(next);
  }
  HRESULT STDMETHODCALLTYPE GetAudioSessionControl(LPCGUID,
                                                   DWORD,
                                                   IAudioSessionControl** SessionControl) override {
    if (!SessionControl) return E_POINTER;
    if (!defaultControl_) return E_OUTOFMEMORY;
    defaultControl_->AddRef();
    *SessionControl = defaultControl_;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetSimpleAudioVolume(LPCGUID,
                                                 DWORD,
                                                 ISimpleAudioVolume** AudioVolume) override {
    if (!AudioVolume) return E_POINTER;
    auto* vol = new (std::nothrow) DxcaStandaloneSessionVolume();
    *AudioVolume = vol;
    return vol ? S_OK : E_OUTOFMEMORY;
  }
  HRESULT STDMETHODCALLTYPE GetSessionEnumerator(IAudioSessionEnumerator** SessionEnum) override {
    if (!SessionEnum) return E_POINTER;
    auto* e = new (std::nothrow) DxcaSessionEnumerator(defaultControl_);
    *SessionEnum = e;
    return e ? S_OK : E_OUTOFMEMORY;
  }
  HRESULT STDMETHODCALLTYPE RegisterSessionNotification(IAudioSessionNotification* n) override {
    return n ? S_OK : E_POINTER;
  }
  HRESULT STDMETHODCALLTYPE UnregisterSessionNotification(IAudioSessionNotification* n) override {
    return n ? S_OK : E_POINTER;
  }
  HRESULT STDMETHODCALLTYPE RegisterDuckNotification(LPCWSTR, IAudioVolumeDuckNotification* d) override {
    return d ? S_OK : E_POINTER;
  }
  HRESULT STDMETHODCALLTYPE UnregisterDuckNotification(IAudioVolumeDuckNotification* d) override {
    return d ? S_OK : E_POINTER;
  }

 private:
  LONG refCount_ = 1;
  DxcaAudioSessionControl* defaultControl_ = nullptr;
};

class DxcaAudioEndpointVolume final : public IAudioEndpointVolumeEx {
 public:
  explicit DxcaAudioEndpointVolume(EDataFlow flow) : flow_(flow) {
    gState.ensureInit();
    gState.activeComObjects.fetch_add(1, std::memory_order_relaxed);
  }
  ~DxcaAudioEndpointVolume() {
    gState.activeComObjects.fetch_sub(1, std::memory_order_relaxed);
  }

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IAudioEndpointVolume) ||
        IsEqualGUID(riid, IID_IAudioEndpointVolumeEx)) {
      *ppv = static_cast<IAudioEndpointVolumeEx*>(this);
      AddRef();
      return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
  }
  ULONG STDMETHODCALLTYPE AddRef() override {
    return static_cast<ULONG>(InterlockedIncrement(&refCount_));
  }
  ULONG STDMETHODCALLTYPE Release() override {
    const LONG next = InterlockedDecrement(&refCount_);
    if (next == 0) delete this;
    return static_cast<ULONG>(next);
  }

  HRESULT STDMETHODCALLTYPE RegisterControlChangeNotify(
      IAudioEndpointVolumeCallback* pNotify) override {
    if (!pNotify) return E_POINTER;
    EnterCriticalSection(&gState.cs);
    auto& vec = stateLocked().callbacks;
    if (std::find(vec.begin(), vec.end(), pNotify) == vec.end()) {
      pNotify->AddRef();
      vec.push_back(pNotify);
    }
    LeaveCriticalSection(&gState.cs);
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE UnregisterControlChangeNotify(
      IAudioEndpointVolumeCallback* pNotify) override {
    if (!pNotify) return E_POINTER;
    EnterCriticalSection(&gState.cs);
    auto& vec = stateLocked().callbacks;
    auto it = std::find(vec.begin(), vec.end(), pNotify);
    if (it != vec.end()) {
      (*it)->Release();
      vec.erase(it);
    }
    LeaveCriticalSection(&gState.cs);
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE GetChannelCount(UINT* pnChannelCount) override {
    if (!pnChannelCount) return E_POINTER;
    *pnChannelCount = 2u;
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE SetMasterVolumeLevel(FLOAT fLevelDB,
                                                 LPCGUID pguidEventContext) override {
    if (!std::isfinite(fLevelDB) || fLevelDB < dxca::wasapi::kEndpointMinDb ||
        fLevelDB > dxca::wasapi::kEndpointMaxDb) {
      return E_INVALIDARG;
    }
    return SetMasterVolumeLevelScalar(dxca::wasapi::dbToScalar(fLevelDB), pguidEventContext);
  }

  HRESULT STDMETHODCALLTYPE SetMasterVolumeLevelScalar(FLOAT fLevel,
                                                       LPCGUID pguidEventContext) override {
    if (!std::isfinite(fLevel) || fLevel < 0.0f || fLevel > 1.0f) return E_INVALIDARG;
    applyAndNotify([&](WasapiGlobalState::EndpointVolumeState& s) {
      s.masterScalar = fLevel;
      s.channelScalar[0] = fLevel;
      s.channelScalar[1] = fLevel;
    }, pguidEventContext);
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE GetMasterVolumeLevel(FLOAT* pfLevelDB) override {
    if (!pfLevelDB) return E_POINTER;
    EnterCriticalSection(&gState.cs);
    const float s = stateLocked().masterScalar;
    LeaveCriticalSection(&gState.cs);
    *pfLevelDB = dxca::wasapi::scalarToDb(s);
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE GetMasterVolumeLevelScalar(FLOAT* pfLevel) override {
    if (!pfLevel) return E_POINTER;
    EnterCriticalSection(&gState.cs);
    *pfLevel = stateLocked().masterScalar;
    LeaveCriticalSection(&gState.cs);
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE SetChannelVolumeLevel(UINT nChannel,
                                                  FLOAT fLevelDB,
                                                  LPCGUID pguidEventContext) override {
    if (!std::isfinite(fLevelDB) || fLevelDB < dxca::wasapi::kEndpointMinDb ||
        fLevelDB > dxca::wasapi::kEndpointMaxDb) {
      return E_INVALIDARG;
    }
    return SetChannelVolumeLevelScalar(nChannel, dxca::wasapi::dbToScalar(fLevelDB),
                                       pguidEventContext);
  }

  HRESULT STDMETHODCALLTYPE SetChannelVolumeLevelScalar(UINT nChannel,
                                                        FLOAT fLevel,
                                                        LPCGUID pguidEventContext) override {
    if (nChannel >= 2u || !std::isfinite(fLevel) || fLevel < 0.0f || fLevel > 1.0f) {
      return E_INVALIDARG;
    }
    applyAndNotify([&](WasapiGlobalState::EndpointVolumeState& s) {
      s.channelScalar[nChannel] = fLevel;
      s.masterScalar = std::max(s.channelScalar[0], s.channelScalar[1]);
    }, pguidEventContext);
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE GetChannelVolumeLevel(UINT nChannel, FLOAT* pfLevelDB) override {
    if (!pfLevelDB) return E_POINTER;
    if (nChannel >= 2u) return E_INVALIDARG;
    EnterCriticalSection(&gState.cs);
    const float s = stateLocked().channelScalar[nChannel];
    LeaveCriticalSection(&gState.cs);
    *pfLevelDB = dxca::wasapi::scalarToDb(s);
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE GetChannelVolumeLevelScalar(UINT nChannel, FLOAT* pfLevel) override {
    if (!pfLevel) return E_POINTER;
    if (nChannel >= 2u) return E_INVALIDARG;
    EnterCriticalSection(&gState.cs);
    *pfLevel = stateLocked().channelScalar[nChannel];
    LeaveCriticalSection(&gState.cs);
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE SetMute(WINBOOL bMute, LPCGUID pguidEventContext) override {
    applyAndNotify([&](WasapiGlobalState::EndpointVolumeState& s) { s.muted = (bMute != FALSE); },
                   pguidEventContext);
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE GetMute(WINBOOL* pbMute) override {
    if (!pbMute) return E_POINTER;
    EnterCriticalSection(&gState.cs);
    *pbMute = stateLocked().muted ? TRUE : FALSE;
    LeaveCriticalSection(&gState.cs);
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE GetVolumeStepInfo(UINT* pnStep, UINT* pnStepCount) override {
    if (!pnStep || !pnStepCount) return E_POINTER;
    EnterCriticalSection(&gState.cs);
    const float s = stateLocked().masterScalar;
    LeaveCriticalSection(&gState.cs);
    *pnStepCount = dxca::wasapi::kEndpointStepCount;
    *pnStep = dxca::wasapi::scalarToVolumeStep(s, dxca::wasapi::kEndpointStepCount);
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE VolumeStepUp(LPCGUID pguidEventContext) override {
    applyAndNotify([&](WasapiGlobalState::EndpointVolumeState& s) {
      const uint32_t cur =
          dxca::wasapi::scalarToVolumeStep(s.masterScalar, dxca::wasapi::kEndpointStepCount);
      const uint32_t next = std::min(cur + 1u, dxca::wasapi::kEndpointStepCount - 1u);
      const float sc = dxca::wasapi::volumeStepToScalar(next, dxca::wasapi::kEndpointStepCount);
      s.masterScalar = sc;
      s.channelScalar[0] = sc;
      s.channelScalar[1] = sc;
    }, pguidEventContext);
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE VolumeStepDown(LPCGUID pguidEventContext) override {
    applyAndNotify([&](WasapiGlobalState::EndpointVolumeState& s) {
      const uint32_t cur =
          dxca::wasapi::scalarToVolumeStep(s.masterScalar, dxca::wasapi::kEndpointStepCount);
      const uint32_t next = cur > 0u ? (cur - 1u) : 0u;
      const float sc = dxca::wasapi::volumeStepToScalar(next, dxca::wasapi::kEndpointStepCount);
      s.masterScalar = sc;
      s.channelScalar[0] = sc;
      s.channelScalar[1] = sc;
    }, pguidEventContext);
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE QueryHardwareSupport(DWORD* pdwHardwareSupportMask) override {
    if (!pdwHardwareSupportMask) return E_POINTER;
    *pdwHardwareSupportMask = ENDPOINT_HARDWARE_SUPPORT_VOLUME | ENDPOINT_HARDWARE_SUPPORT_MUTE;
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE GetVolumeRange(FLOAT* pflVolumeMindB,
                                           FLOAT* pflVolumeMaxdB,
                                           FLOAT* pflVolumeIncrementdB) override {
    if (!pflVolumeMindB || !pflVolumeMaxdB || !pflVolumeIncrementdB) return E_POINTER;
    *pflVolumeMindB = dxca::wasapi::kEndpointMinDb;
    *pflVolumeMaxdB = dxca::wasapi::kEndpointMaxDb;
    *pflVolumeIncrementdB = dxca::wasapi::kEndpointStepDb;
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE GetVolumeRangeChannel(UINT iChannel,
                                                  FLOAT* pflVolumeMindB,
                                                  FLOAT* pflVolumeMaxdB,
                                                  FLOAT* pflVolumeIncrementdB) override {
    if (iChannel >= 2u) return E_INVALIDARG;
    return GetVolumeRange(pflVolumeMindB, pflVolumeMaxdB, pflVolumeIncrementdB);
  }

 private:
  WasapiGlobalState::EndpointVolumeState& stateLocked() noexcept {
    return gState.endpointVol[(flow_ == eCapture) ? 1u : 0u];
  }

  template <typename MutateFn>
  void applyAndNotify(MutateFn&& fn, LPCGUID ctx) {
    struct {
      GUID guidEventContext;
      WINBOOL bMuted;
      FLOAT fMasterVolume;
      UINT nChannels;
      FLOAT afChannelVolumes[2];
    } notif{};
    std::vector<IAudioEndpointVolumeCallback*> cbs{};
    float effGain = 1.0f;

    EnterCriticalSection(&gState.cs);
    auto& st = stateLocked();
    fn(st);
    notif.guidEventContext = ctx ? *ctx : GUID{};
    notif.bMuted = st.muted ? TRUE : FALSE;
    notif.fMasterVolume = st.masterScalar;
    notif.nChannels = 2u;
    notif.afChannelVolumes[0] = st.channelScalar[0];
    notif.afChannelVolumes[1] = st.channelScalar[1];
    effGain = st.muted ? 0.0f : st.masterScalar;
    cbs = st.callbacks;
    for (auto* cb : cbs) {
      if (cb) cb->AddRef();
    }
    const bool openSess = (gState.openSessions > 0u);
    LeaveCriticalSection(&gState.cs);

    if (flow_ == eRender && openSess) {
      (void)effGain;
      gState.refreshAllRenderClients();
    }

    for (auto* cb : cbs) {
      if (cb) {
        cb->OnNotify(reinterpret_cast<PAUDIO_VOLUME_NOTIFICATION_DATA>(&notif));
        cb->Release();
      }
    }
  }

  LONG refCount_ = 1;
  EDataFlow flow_ = eRender;
};

class DxcaAudioMeterInformation final : public IAudioMeterInformation {
 public:
  explicit DxcaAudioMeterInformation(EDataFlow flow) : flow_(flow) {
    gState.activeComObjects.fetch_add(1, std::memory_order_relaxed);
  }
  ~DxcaAudioMeterInformation() {
    gState.activeComObjects.fetch_sub(1, std::memory_order_relaxed);
  }

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IAudioMeterInformation)) {
      *ppv = static_cast<IAudioMeterInformation*>(this);
      AddRef();
      return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
  }
  ULONG STDMETHODCALLTYPE AddRef() override {
    return static_cast<ULONG>(InterlockedIncrement(&refCount_));
  }
  ULONG STDMETHODCALLTYPE Release() override {
    const LONG next = InterlockedDecrement(&refCount_);
    if (next == 0) delete this;
    return static_cast<ULONG>(next);
  }
  HRESULT STDMETHODCALLTYPE GetPeakValue(float* pfPeak) override {
    if (!pfPeak) return E_POINTER;
    *pfPeak = gState.peakMeter[(flow_ == eCapture) ? 1u : 0u].load(std::memory_order_relaxed);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetMeteringChannelCount(UINT* pnChannels) override {
    if (!pnChannels) return E_POINTER;
    *pnChannels = 2u;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetChannelsPeakValues(UINT32 u32ChannelCount,
                                                  float* afPeakValues) override {
    if (!afPeakValues) return E_POINTER;
    if (u32ChannelCount != 2u) return E_INVALIDARG;
    const float pk =
        gState.peakMeter[(flow_ == eCapture) ? 1u : 0u].load(std::memory_order_relaxed);
    afPeakValues[0] = pk;
    afPeakValues[1] = pk;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE QueryHardwareSupport(DWORD* pdwHardwareSupportMask) override {
    if (!pdwHardwareSupportMask) return E_POINTER;
    *pdwHardwareSupportMask = ENDPOINT_HARDWARE_SUPPORT_METER;
    return S_OK;
  }

 private:
  LONG refCount_ = 1;
  EDataFlow flow_ = eRender;
};

class DxcaAudioFormatEnumerator final : public IAudioFormatEnumerator {
 public:
  DxcaAudioFormatEnumerator() { gState.activeComObjects.fetch_add(1, std::memory_order_relaxed); }
  ~DxcaAudioFormatEnumerator() { gState.activeComObjects.fetch_sub(1, std::memory_order_relaxed); }
  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IAudioFormatEnumerator)) {
      *ppv = static_cast<IAudioFormatEnumerator*>(this);
      AddRef();
      return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
  }
  ULONG STDMETHODCALLTYPE AddRef() override { return static_cast<ULONG>(InterlockedIncrement(&refCount_)); }
  ULONG STDMETHODCALLTYPE Release() override {
    const LONG next = InterlockedDecrement(&refCount_);
    if (next == 0) delete this;
    return static_cast<ULONG>(next);
  }
  HRESULT STDMETHODCALLTYPE GetCount(UINT32* count) override {
    if (!count) return E_POINTER;
    *count = 1u;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetFormat(UINT32 index, WAVEFORMATEX** format) override {
    if (!format) return E_POINTER;
    if (index != 0u) return E_INVALIDARG;
    auto* wfx = static_cast<WAVEFORMATEX*>(CoTaskMemAlloc(sizeof(WAVEFORMATEX)));
    if (!wfx) return E_OUTOFMEMORY;
    std::memset(wfx, 0, sizeof(*wfx));
    wfx->wFormatTag = WAVE_FORMAT_IEEE_FLOAT;
    wfx->nChannels = 1u;
    wfx->nSamplesPerSec = 48000u;
    wfx->wBitsPerSample = 32u;
    wfx->nBlockAlign = 4u;
    wfx->nAvgBytesPerSec = 48000u * 4u;
    *format = wfx;
    return S_OK;
  }

 private:
  LONG refCount_ = 1;
};

class DxcaSpatialAudioObject final : public ISpatialAudioObject {
 public:
  DxcaSpatialAudioObject(AudioObjectType type, uint32_t sampleRate, uint32_t periodFrames)
      : type_(type), sampleRate_(sampleRate), periodFrames_(periodFrames) {
    gState.activeComObjects.fetch_add(1, std::memory_order_relaxed);
    dxca::wasapi::spatialObjectTypeToPosition(static_cast<uint32_t>(type), posX_, posY_, posZ_);
    pcmStaging_.assign(static_cast<size_t>(periodFrames_) * 4u, 0u);
    voiceId_ = gState.allocVoice();
    bufferIds_[0] = gState.allocBuffer();
    bufferIds_[1] = gState.allocBuffer();
    if (voiceId_ != 0u && bufferIds_[0] != 0u && bufferIds_[1] != 0u) {
      winedxca_submit_packet(DXCA_CMD_VOICE_CREATE, voiceId_, nullptr, 0u, 1, nullptr);
      pushParamsLocked();
    }
  }
  ~DxcaSpatialAudioObject() {
    if (voiceId_ != 0u) {
      winedxca_submit_packet(DXCA_CMD_VOICE_DELETE, voiceId_, nullptr, 0u, 1, nullptr);
      gState.freeVoice(voiceId_);
    }
    for (uint32_t& bid : bufferIds_) {
      if (bid != 0u) {
        DxcaCmdBufferDeletePayload del{bid, 0u};
        winedxca_submit_packet(DXCA_CMD_BUFFER_DELETE, 0u, &del, sizeof(del), 1, nullptr);
        gState.freeBuffer(bid);
        bid = 0u;
      }
    }
    gState.activeComObjects.fetch_sub(1, std::memory_order_relaxed);
  }

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_ISpatialAudioObjectBase) ||
        IsEqualGUID(riid, IID_ISpatialAudioObject)) {
      *ppv = static_cast<ISpatialAudioObject*>(this);
      AddRef();
      return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
  }
  ULONG STDMETHODCALLTYPE AddRef() override { return static_cast<ULONG>(InterlockedIncrement(&refCount_)); }
  ULONG STDMETHODCALLTYPE Release() override {
    const LONG next = InterlockedDecrement(&refCount_);
    if (next == 0) delete this;
    return static_cast<ULONG>(next);
  }

  HRESULT STDMETHODCALLTYPE GetBuffer(BYTE** buffer, UINT32* bytes) override {
    if (!buffer || !bytes) return E_POINTER;
    if (!active_) return SPTLAUDCLNT_E_RESOURCES_INVALIDATED;
    *buffer = pcmStaging_.data();
    *bytes = static_cast<UINT32>(pcmStaging_.size());
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE SetEndOfStream(UINT32 frameCount) override {
    endOfStreamPending_ = true;
    endOfStreamFrames_ = std::min<uint32_t>(frameCount, periodFrames_);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE IsActive(WINBOOL* active) override {
    if (!active) return E_POINTER;
    *active = active_;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetAudioObjectType(AudioObjectType* type) override {
    if (!type) return E_POINTER;
    *type = type_;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE SetPosition(float x, float y, float z) override {
    if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z)) return E_INVALIDARG;
    posX_ = x;
    posY_ = y;
    posZ_ = z;
    pushParamsLocked();
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE SetVolume(float vol) override {
    if (!std::isfinite(vol)) return E_INVALIDARG;
    gain_ = std::clamp(vol, 0.0f, 1.0f);
    pushParamsLocked();
    return S_OK;
  }
  bool hasValidResources() const noexcept {
    return voiceId_ != 0u && bufferIds_[0] != 0u && bufferIds_[1] != 0u;
  }
  bool isActive() const noexcept { return active_ != FALSE; }
  bool isDynamic() const noexcept { return type_ == AudioObjectType_Dynamic; }

  void pauseVoice() {
    if (voiceId_ != 0u && started_) {
      started_ = false;
      winedxca_submit_packet(DXCA_CMD_VOICE_PAUSE, voiceId_, nullptr, 0u, 0, nullptr);
    }
  }

  void resumeVoice() {
    if (voiceId_ != 0u && active_ && !started_) {
      started_ = true;
      winedxca_submit_packet(DXCA_CMD_VOICE_PLAY, voiceId_, nullptr, 0u, 0, nullptr);
    }
  }

  void submitFrameIfActive(bool running) {
    if (!active_ || voiceId_ == 0u || bufferIds_[0] == 0u || bufferIds_[1] == 0u) return;
    const uint32_t framesToSubmit = endOfStreamPending_ ? endOfStreamFrames_ : periodFrames_;
    const uint32_t sz = framesToSubmit * 4u;
    const uint32_t bid = bufferIds_[nextBufIdx_ & 1u];
    nextBufIdx_ ^= 1u;
    uint32_t poolOff = 0u;
    if (sz > 0u && sz <= pcmStaging_.size() && stagePoolSlice(pcmStaging_.data(), sz, &poolOff)) {
      DxcaCmdBufferDataPayload bd{bid, DXCA_FMT_MONO_F32, sampleRate_, poolOff, sz, 0u};
      winedxca_submit_packet(DXCA_CMD_BUFFER_DATA, 0u, &bd, sizeof(bd), 0, nullptr);
      DxcaCmdVoiceBufferPayload vb{bid, 0u};
      winedxca_submit_packet(DXCA_CMD_VOICE_QUEUE_BUFFER, voiceId_, &vb, sizeof(vb), 0, nullptr);
      if (running && !started_) {
        started_ = true;
        winedxca_submit_packet(DXCA_CMD_VOICE_PLAY, voiceId_, nullptr, 0u, 0, nullptr);
      }
    }
    if (endOfStreamPending_) {
      active_ = FALSE;
      endOfStreamPending_ = false;
    }
  }

 private:
  void pushParamsLocked() const {
    if (voiceId_ == 0u) return;
    DxcaCmdVoiceParamsPayload vp{};
    vp.gain = gain_;
    vp.pitch = 1.0f;
    vp.pos[0] = posX_;
    vp.pos[1] = posY_;
    vp.pos[2] = posZ_;
    vp.sourceRelative = 0u;
    vp.paramMask = DXCA_VPARAM_GAIN | DXCA_VPARAM_PITCH | DXCA_VPARAM_POSITION | DXCA_VPARAM_SOURCE_REL;
    winedxca_submit_packet(DXCA_CMD_VOICE_SET_PARAMS, voiceId_, &vp, sizeof(vp), 0, nullptr);
  }

  LONG refCount_ = 1;
  AudioObjectType type_ = AudioObjectType_Dynamic;
  uint32_t sampleRate_ = 48000u;
  uint32_t periodFrames_ = 480u;
  uint32_t voiceId_ = 0u;
  std::array<uint32_t, 2u> bufferIds_{0u, 0u};
  uint32_t nextBufIdx_ = 0u;
  WINBOOL active_ = TRUE;
  bool endOfStreamPending_ = false;
  uint32_t endOfStreamFrames_ = 0u;
  bool started_ = false;
  float gain_ = 1.0f;
  float posX_ = 0.0f;
  float posY_ = 0.0f;
  float posZ_ = -1.0f;
  std::vector<uint8_t> pcmStaging_{};
};

class DxcaSpatialAudioObjectRenderStream final : public ISpatialAudioObjectRenderStream {
 public:
  class SpatialClockTearoff final : public IAudioClock, public IAudioClock2 {
   public:
    explicit SpatialClockTearoff(DxcaSpatialAudioObjectRenderStream* owner) : owner_(owner) {
      owner_->AddRef();
      gState.activeComObjects.fetch_add(1, std::memory_order_relaxed);
    }
    ~SpatialClockTearoff() {
      owner_->Release();
      gState.activeComObjects.fetch_sub(1, std::memory_order_relaxed);
    }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
      if (!ppv) return E_POINTER;
      if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IAudioClock)) {
        *ppv = static_cast<IAudioClock*>(this);
        AddRef();
        return S_OK;
      }
      if (IsEqualGUID(riid, IID_IAudioClock2)) {
        *ppv = static_cast<IAudioClock2*>(this);
        AddRef();
        return S_OK;
      }
      *ppv = nullptr;
      return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override {
      return static_cast<ULONG>(InterlockedIncrement(&refCount_));
    }
    ULONG STDMETHODCALLTYPE Release() override {
      const LONG next = InterlockedDecrement(&refCount_);
      if (next == 0) delete this;
      return static_cast<ULONG>(next);
    }
    HRESULT STDMETHODCALLTYPE GetFrequency(UINT64* freq) override {
      if (!freq) return E_POINTER;
      *freq = owner_->sampleRate_;
      return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetPosition(UINT64* pos, UINT64* qpc) override {
      if (!pos) return E_POINTER;
      *pos = owner_->renderedFrames_.load(std::memory_order_acquire);
      if (qpc) *qpc = queryQpcInHns();
      return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetCharacteristics(DWORD* ch) override {
      if (!ch) return E_POINTER;
      *ch = AUDIOCLOCK_CHARACTERISTIC_FIXED_FREQ;
      return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetDevicePosition(UINT64* pos, UINT64* qpc) override {
      return GetPosition(pos, qpc);
    }

   private:
    LONG refCount_ = 1;
    DxcaSpatialAudioObjectRenderStream* owner_;
  };

  DxcaSpatialAudioObjectRenderStream(uint32_t sampleRate,
                                     uint32_t periodFrames,
                                     uint32_t maxDynamic,
                                     HANDLE eventHandle)
      : sampleRate_(sampleRate),
        periodFrames_(periodFrames),
        maxDynamic_(maxDynamic) {
    InitializeCriticalSection(&cs_);
    if (eventHandle) {
      HANDLE dup = nullptr;
      if (DuplicateHandle(GetCurrentProcess(), eventHandle, GetCurrentProcess(), &dup, 0u, FALSE,
                          DUPLICATE_SAME_ACCESS)) {
        eventHandle_ = dup;
        eventHandleOwned_ = true;
      } else {
        eventHandle_ = eventHandle;
      }
    }
    sessionOpen_ = gState.acquireSession();
    gState.activeComObjects.fetch_add(1, std::memory_order_relaxed);
  }
  ~DxcaSpatialAudioObjectRenderStream() {
    Stop();
    EnterCriticalSection(&cs_);
    for (auto* o : objects_) {
      if (o) o->Release();
    }
    objects_.clear();
    LeaveCriticalSection(&cs_);
    if (eventHandle_ && eventHandleOwned_) {
      CloseHandle(eventHandle_);
      eventHandle_ = nullptr;
      eventHandleOwned_ = false;
    }
    DeleteCriticalSection(&cs_);
    if (sessionOpen_) gState.releaseSession();
    gState.activeComObjects.fetch_sub(1, std::memory_order_relaxed);
  }

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) ||
        IsEqualGUID(riid, IID_ISpatialAudioObjectRenderStreamBase) ||
        IsEqualGUID(riid, IID_ISpatialAudioObjectRenderStream)) {
      *ppv = static_cast<ISpatialAudioObjectRenderStream*>(this);
      AddRef();
      return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
  }
  ULONG STDMETHODCALLTYPE AddRef() override { return static_cast<ULONG>(InterlockedIncrement(&refCount_)); }
  ULONG STDMETHODCALLTYPE Release() override {
    const LONG next = InterlockedDecrement(&refCount_);
    if (next == 0) delete this;
    return static_cast<ULONG>(next);
  }

  uint32_t activeDynamicCountLocked() const noexcept {
    uint32_t used = 0u;
    for (const auto* o : objects_) {
      if (o && o->isDynamic() && o->isActive()) {
        ++used;
      }
    }
    return used;
  }

  HRESULT STDMETHODCALLTYPE GetAvailableDynamicObjectCount(UINT32* value) override {
    if (!value) return E_POINTER;
    EnterCriticalSection(&cs_);
    const uint32_t used = activeDynamicCountLocked();
    LeaveCriticalSection(&cs_);
    *value = (maxDynamic_ > used) ? (maxDynamic_ - used) : 0u;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetService(REFIID riid, void** service) override {
    if (!service) return E_POINTER;
    *service = nullptr;
    if (IsEqualGUID(riid, IID_IAudioClock) || IsEqualGUID(riid, IID_IAudioClock2)) {
      auto* clk = new (std::nothrow) SpatialClockTearoff(this);
      if (!clk) return E_OUTOFMEMORY;
      const HRESULT hr = clk->QueryInterface(riid, service);
      clk->Release();
      return hr;
    }
    return E_NOINTERFACE;
  }
  static DWORD WINAPI spatialPumpProc(LPVOID param) {
    auto* self = static_cast<DxcaSpatialAudioObjectRenderStream*>(param);
    const DWORD periodMs = std::clamp<DWORD>(
        (self->sampleRate_ > 0u) ? ((self->periodFrames_ * 1000u) / self->sampleRate_) : 10u,
        2u, 50u);
    while (WaitForSingleObject(self->pumpStopEvent_, periodMs) == WAIT_TIMEOUT) {
      if (self->eventHandle_) {
        SetEvent(self->eventHandle_);
      }
    }
    return 0u;
  }
  HRESULT STDMETHODCALLTYPE Start() override {
    EnterCriticalSection(&cs_);
    running_ = true;
    for (auto* o : objects_) {
      if (o) o->resumeVoice();
    }
    if (eventHandle_) {
      SetEvent(eventHandle_);
      if (!pumpThread_) {
        pumpStopEvent_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        if (pumpStopEvent_) {
          pumpThread_ = CreateThread(nullptr, 0u, spatialPumpProc, this, 0u, nullptr);
        }
      }
    }
    LeaveCriticalSection(&cs_);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE Stop() override {
    HANDLE th = nullptr;
    HANDLE ev = nullptr;
    EnterCriticalSection(&cs_);
    running_ = false;
    for (auto* o : objects_) {
      if (o) o->pauseVoice();
    }
    th = pumpThread_;
    ev = pumpStopEvent_;
    pumpThread_ = nullptr;
    pumpStopEvent_ = nullptr;
    LeaveCriticalSection(&cs_);
    dxca::protocol::joinWorkerThread(th, ev);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE Reset() override {
    EnterCriticalSection(&cs_);
    for (auto* o : objects_) {
      if (o) o->Release();
    }
    objects_.clear();
    renderedFrames_.store(0u, std::memory_order_release);
    LeaveCriticalSection(&cs_);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE BeginUpdatingAudioObjects(UINT32* availableDynamicObjectCount,
                                                      UINT32* frameCountPerBuffer) override {
    if (!availableDynamicObjectCount || !frameCountPerBuffer) return E_POINTER;
    EnterCriticalSection(&cs_);
    const uint32_t used = activeDynamicCountLocked();
    *availableDynamicObjectCount = (maxDynamic_ > used) ? (maxDynamic_ - used) : 0u;
    *frameCountPerBuffer = periodFrames_;
    updating_ = true;
    LeaveCriticalSection(&cs_);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE EndUpdatingAudioObjects() override {
    EnterCriticalSection(&cs_);
    if (!updating_) {
      LeaveCriticalSection(&cs_);
      return SPTLAUDCLNT_E_OUT_OF_ORDER;
    }
    updating_ = false;
    for (auto it = objects_.begin(); it != objects_.end();) {
      DxcaSpatialAudioObject* o = *it;
      if (!o || !o->isActive()) {
        if (o) {
          o->pauseVoice();
          o->Release();
        }
        it = objects_.erase(it);
      } else {
        o->submitFrameIfActive(running_);
        if (!o->isActive()) {
          o->Release();
          it = objects_.erase(it);
        } else {
          ++it;
        }
      }
    }
    if (running_) {
      renderedFrames_.fetch_add(periodFrames_, std::memory_order_acq_rel);
    }
    LeaveCriticalSection(&cs_);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE ActivateSpatialAudioObject(AudioObjectType type,
                                                       ISpatialAudioObject** object) override {
    if (!object) return E_POINTER;
    *object = nullptr;
    EnterCriticalSection(&cs_);
    if (type == AudioObjectType_Dynamic && activeDynamicCountLocked() >= maxDynamic_) {
      LeaveCriticalSection(&cs_);
      return SPTLAUDCLNT_E_NO_MORE_OBJECTS;
    }
    auto* obj = new (std::nothrow) DxcaSpatialAudioObject(type, sampleRate_, periodFrames_);
    if (!obj) {
      LeaveCriticalSection(&cs_);
      return E_OUTOFMEMORY;
    }
    if (!obj->hasValidResources()) {
      obj->Release();
      LeaveCriticalSection(&cs_);
      return SPTLAUDCLNT_E_NO_MORE_OBJECTS;
    }
    obj->AddRef();
    objects_.push_back(obj);
    LeaveCriticalSection(&cs_);
    *object = obj;
    return S_OK;
  }

 private:
  LONG refCount_ = 1;
  CRITICAL_SECTION cs_{};
  bool sessionOpen_ = false;
  bool running_ = false;
  bool updating_ = false;
  uint32_t sampleRate_ = 48000u;
  uint32_t periodFrames_ = 480u;
  uint32_t maxDynamic_ = 16u;
  HANDLE eventHandle_ = nullptr;
  bool eventHandleOwned_ = false;
  HANDLE pumpStopEvent_ = nullptr;
  HANDLE pumpThread_ = nullptr;
  std::atomic<uint64_t> renderedFrames_{0u};
  std::vector<DxcaSpatialAudioObject*> objects_{};
};

class DxcaSpatialAudioMetadataItems final : public ISpatialAudioMetadataItems {
 public:
  struct Command {
    BYTE id = 0u;
    std::vector<uint8_t> data{};
  };
  struct Item {
    UINT16 frameOffset = 0u;
    std::vector<Command> commands{};
  };

  DxcaSpatialAudioMetadataItems(UINT16 maxItemCount, UINT16 frameCount, UINT32 maxValBytes)
      : maxItemCount_(maxItemCount), frameCount_(frameCount), maxValueBytes_(maxValBytes) {
    InitializeCriticalSection(&cs_);
    gState.activeComObjects.fetch_add(1, std::memory_order_relaxed);
  }
  ~DxcaSpatialAudioMetadataItems() {
    DeleteCriticalSection(&cs_);
    gState.activeComObjects.fetch_sub(1, std::memory_order_relaxed);
  }

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_ISpatialAudioMetadataItems)) {
      *ppv = static_cast<ISpatialAudioMetadataItems*>(this);
      AddRef();
      return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
  }
  ULONG STDMETHODCALLTYPE AddRef() override { return static_cast<ULONG>(InterlockedIncrement(&refCount_)); }
  ULONG STDMETHODCALLTYPE Release() override {
    const LONG next = InterlockedDecrement(&refCount_);
    if (next == 0) delete this;
    return static_cast<ULONG>(next);
  }
  HRESULT STDMETHODCALLTYPE GetFrameCount(UINT16* fc) override {
    if (!fc) return E_POINTER;
    *fc = frameCount_;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetItemCount(UINT16* ic) override {
    if (!ic) return E_POINTER;
    EnterCriticalSection(&cs_);
    *ic = static_cast<UINT16>(std::min<size_t>(items_.size(), 0xFFFFu));
    LeaveCriticalSection(&cs_);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetMaxItemCount(UINT16* mic) override {
    if (!mic) return E_POINTER;
    *mic = maxItemCount_;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetMaxValueBufferLength(UINT32* mvb) override {
    if (!mvb) return E_POINTER;
    *mvb = maxValueBytes_;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetInfo(SpatialAudioMetadataItemsInfo* info) override {
    if (!info) return E_POINTER;
    EnterCriticalSection(&cs_);
    info->FrameCount = frameCount_;
    info->ItemCount = static_cast<UINT16>(std::min<size_t>(items_.size(), 0xFFFFu));
    info->MaxItemCount = maxItemCount_;
    info->MaxValueBufferLength = maxValueBytes_;
    LeaveCriticalSection(&cs_);
    return S_OK;
  }

  CRITICAL_SECTION cs_{};
  std::vector<Item> items_{};
  UINT16 maxItemCount_ = 0u;
  UINT16 frameCount_ = 0u;
  UINT32 maxValueBytes_ = 64u;
  LONG refCount_ = 1;
};

class DxcaSpatialAudioMetadataWriter final : public ISpatialAudioMetadataWriter {
 public:
  explicit DxcaSpatialAudioMetadataWriter(SpatialAudioMetadataWriterOverflowMode mode)
      : overflowMode_(mode) {
    gState.activeComObjects.fetch_add(1, std::memory_order_relaxed);
  }
  ~DxcaSpatialAudioMetadataWriter() {
    if (items_) items_->Release();
    gState.activeComObjects.fetch_sub(1, std::memory_order_relaxed);
  }

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_ISpatialAudioMetadataWriter)) {
      *ppv = static_cast<ISpatialAudioMetadataWriter*>(this);
      AddRef();
      return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
  }
  ULONG STDMETHODCALLTYPE AddRef() override { return static_cast<ULONG>(InterlockedIncrement(&refCount_)); }
  ULONG STDMETHODCALLTYPE Release() override {
    const LONG next = InterlockedDecrement(&refCount_);
    if (next == 0) delete this;
    return static_cast<ULONG>(next);
  }
  HRESULT STDMETHODCALLTYPE Open(ISpatialAudioMetadataItems* metadataItems) override {
    if (!metadataItems) return E_POINTER;
    if (items_) items_->Release();
    items_ = static_cast<DxcaSpatialAudioMetadataItems*>(metadataItems);
    items_->AddRef();
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE WriteNextItem(UINT16 frameOffset) override {
    if (!items_) return E_UNEXPECTED;
    EnterCriticalSection(&items_->cs_);
    if (items_->items_.size() >= items_->maxItemCount_) {
      if (overflowMode_ == SpatialAudioMetadataWriterOverflow_Fail || items_->items_.empty()) {
        LeaveCriticalSection(&items_->cs_);
        return HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER);
      }
      items_->items_.back().frameOffset = frameOffset;
      LeaveCriticalSection(&items_->cs_);
      return S_OK;
    }
    items_->items_.push_back({frameOffset, {}});
    LeaveCriticalSection(&items_->cs_);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE WriteNextItemCommand(BYTE commandID,
                                                 const void* valueBuffer,
                                                 UINT32 valueBufferLength) override {
    if (!items_) return E_UNEXPECTED;
    EnterCriticalSection(&items_->cs_);
    if (items_->items_.empty()) {
      LeaveCriticalSection(&items_->cs_);
      return E_UNEXPECTED;
    }
    DxcaSpatialAudioMetadataItems::Command cmd{};
    cmd.id = commandID;
    if (valueBuffer && valueBufferLength > 0u) {
      const auto* b = static_cast<const uint8_t*>(valueBuffer);
      const size_t n = std::min<size_t>(valueBufferLength, items_->maxValueBytes_);
      cmd.data.assign(b, b + n);
    }
    items_->items_.back().commands.push_back(std::move(cmd));
    LeaveCriticalSection(&items_->cs_);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE Close() override {
    if (items_) {
      items_->Release();
      items_ = nullptr;
    }
    return S_OK;
  }

 private:
  SpatialAudioMetadataWriterOverflowMode overflowMode_;
  DxcaSpatialAudioMetadataItems* items_ = nullptr;
  LONG refCount_ = 1;
};

class DxcaSpatialAudioMetadataReader final : public ISpatialAudioMetadataReader {
 public:
  DxcaSpatialAudioMetadataReader() { gState.activeComObjects.fetch_add(1, std::memory_order_relaxed); }
  ~DxcaSpatialAudioMetadataReader() {
    if (items_) items_->Release();
    gState.activeComObjects.fetch_sub(1, std::memory_order_relaxed);
  }

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_ISpatialAudioMetadataReader)) {
      *ppv = static_cast<ISpatialAudioMetadataReader*>(this);
      AddRef();
      return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
  }
  ULONG STDMETHODCALLTYPE AddRef() override { return static_cast<ULONG>(InterlockedIncrement(&refCount_)); }
  ULONG STDMETHODCALLTYPE Release() override {
    const LONG next = InterlockedDecrement(&refCount_);
    if (next == 0) delete this;
    return static_cast<ULONG>(next);
  }
  HRESULT STDMETHODCALLTYPE Open(ISpatialAudioMetadataItems* metadataItems) override {
    if (!metadataItems) return E_POINTER;
    if (items_) items_->Release();
    items_ = static_cast<DxcaSpatialAudioMetadataItems*>(metadataItems);
    items_->AddRef();
    itemIdx_ = 0u;
    cmdIdx_ = 0u;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE Close() override {
    if (items_) {
      items_->Release();
      items_ = nullptr;
    }
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE ReadItemCountInFrames(UINT16, UINT16* itemCount) override {
    if (!items_) return E_UNEXPECTED;
    if (!itemCount) return E_POINTER;
    EnterCriticalSection(&items_->cs_);
    const size_t remaining = (itemIdx_ < items_->items_.size())
                                 ? (items_->items_.size() - itemIdx_)
                                 : 0u;
    *itemCount = static_cast<UINT16>(std::min<size_t>(remaining, 0xFFFFu));
    LeaveCriticalSection(&items_->cs_);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE ReadNextItem(UINT8* commandCount, UINT16* frameOffset) override {
    if (!items_) return E_UNEXPECTED;
    if (!commandCount || !frameOffset) return E_POINTER;
    EnterCriticalSection(&items_->cs_);
    if (itemIdx_ >= items_->items_.size()) {
      LeaveCriticalSection(&items_->cs_);
      return S_FALSE;
    }
    const auto& it = items_->items_[itemIdx_++];
    cmdIdx_ = 0u;
    *commandCount = static_cast<UINT8>(std::min<size_t>(it.commands.size(), 255u));
    *frameOffset = it.frameOffset;
    LeaveCriticalSection(&items_->cs_);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE ReadNextItemCommand(BYTE* commandID,
                                                void* valueBuffer,
                                                UINT32 maxValueBufferLength,
                                                UINT32* valueBufferLength) override {
    if (!items_) return E_UNEXPECTED;
    if (!commandID || !valueBufferLength) return E_POINTER;
    EnterCriticalSection(&items_->cs_);
    if (itemIdx_ == 0u || itemIdx_ > items_->items_.size()) {
      LeaveCriticalSection(&items_->cs_);
      return E_UNEXPECTED;
    }
    const auto& cmds = items_->items_[itemIdx_ - 1u].commands;
    if (cmdIdx_ >= cmds.size()) {
      LeaveCriticalSection(&items_->cs_);
      return S_FALSE;
    }
    const auto& cmd = cmds[cmdIdx_++];
    *commandID = cmd.id;
    *valueBufferLength = static_cast<UINT32>(cmd.data.size());
    if (valueBuffer && maxValueBufferLength > 0u && !cmd.data.empty()) {
      std::memcpy(valueBuffer, cmd.data.data(),
                  std::min<size_t>(maxValueBufferLength, cmd.data.size()));
    }
    LeaveCriticalSection(&items_->cs_);
    return S_OK;
  }

 private:
  DxcaSpatialAudioMetadataItems* items_ = nullptr;
  size_t itemIdx_ = 0u;
  size_t cmdIdx_ = 0u;
  LONG refCount_ = 1;
};

class DxcaSpatialAudioMetadataItemsBuffer final : public ISpatialAudioMetadataItemsBuffer {
 public:
  DxcaSpatialAudioMetadataItemsBuffer() {
    gState.activeComObjects.fetch_add(1, std::memory_order_relaxed);
  }
  ~DxcaSpatialAudioMetadataItemsBuffer() {
    gState.activeComObjects.fetch_sub(1, std::memory_order_relaxed);
  }
  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) ||
        IsEqualGUID(riid, IID_ISpatialAudioMetadataItemsBuffer)) {
      *ppv = static_cast<ISpatialAudioMetadataItemsBuffer*>(this);
      AddRef();
      return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
  }
  ULONG STDMETHODCALLTYPE AddRef() override { return static_cast<ULONG>(InterlockedIncrement(&refCount_)); }
  ULONG STDMETHODCALLTYPE Release() override {
    const LONG next = InterlockedDecrement(&refCount_);
    if (next == 0) delete this;
    return static_cast<ULONG>(next);
  }
  HRESULT STDMETHODCALLTYPE AttachToBuffer(BYTE* buffer, UINT32 bufferLength) override {
    return (buffer && bufferLength > 0u) ? S_OK : E_INVALIDARG;
  }
  HRESULT STDMETHODCALLTYPE AttachToPopulatedBuffer(BYTE* buffer, UINT32 bufferLength) override {
    return (buffer && bufferLength > 0u) ? S_OK : E_INVALIDARG;
  }
  HRESULT STDMETHODCALLTYPE DetachBuffer() override { return S_OK; }

 private:
  LONG refCount_ = 1;
};

class DxcaSpatialAudioMetadataCopier final : public ISpatialAudioMetadataCopier {
 public:
  DxcaSpatialAudioMetadataCopier() { gState.activeComObjects.fetch_add(1, std::memory_order_relaxed); }
  ~DxcaSpatialAudioMetadataCopier() {
    if (src_) src_->Release();
    gState.activeComObjects.fetch_sub(1, std::memory_order_relaxed);
  }
  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_ISpatialAudioMetadataCopier)) {
      *ppv = static_cast<ISpatialAudioMetadataCopier*>(this);
      AddRef();
      return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
  }
  ULONG STDMETHODCALLTYPE AddRef() override { return static_cast<ULONG>(InterlockedIncrement(&refCount_)); }
  ULONG STDMETHODCALLTYPE Release() override {
    const LONG next = InterlockedDecrement(&refCount_);
    if (next == 0) delete this;
    return static_cast<ULONG>(next);
  }
  HRESULT STDMETHODCALLTYPE Open(ISpatialAudioMetadataItems* metadataItems) override {
    if (!metadataItems) return E_POINTER;
    if (src_) src_->Release();
    src_ = static_cast<DxcaSpatialAudioMetadataItems*>(metadataItems);
    src_->AddRef();
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE CopyMetadataForFrames(UINT16,
                                                  SpatialAudioMetadataCopyMode copyMode,
                                                  ISpatialAudioMetadataItems* dstMetadataItems,
                                                  UINT16* itemsCopied) override {
    if (!src_) return E_UNEXPECTED;
    if (!dstMetadataItems || !itemsCopied) return E_POINTER;
    auto* dst = static_cast<DxcaSpatialAudioMetadataItems*>(dstMetadataItems);
    dxca::protocol::enterOrderedCriticalSections(&src_->cs_, &dst->cs_);
    if (copyMode == SpatialAudioMetadataCopy_Overwrite) {
      dst->items_ = src_->items_;
    } else {
      dst->items_.insert(dst->items_.end(), src_->items_.begin(), src_->items_.end());
    }
    *itemsCopied = static_cast<UINT16>(std::min<size_t>(src_->items_.size(), 0xFFFFu));
    dxca::protocol::leaveOrderedCriticalSections(&src_->cs_, &dst->cs_);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE Close() override {
    if (src_) {
      src_->Release();
      src_ = nullptr;
    }
    return S_OK;
  }

 private:
  DxcaSpatialAudioMetadataItems* src_ = nullptr;
  LONG refCount_ = 1;
};

class DxcaSpatialAudioMetadataClient final : public ISpatialAudioMetadataClient {
 public:
  DxcaSpatialAudioMetadataClient() { gState.activeComObjects.fetch_add(1, std::memory_order_relaxed); }
  ~DxcaSpatialAudioMetadataClient() { gState.activeComObjects.fetch_sub(1, std::memory_order_relaxed); }

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_ISpatialAudioMetadataClient)) {
      *ppv = static_cast<ISpatialAudioMetadataClient*>(this);
      AddRef();
      return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
  }
  ULONG STDMETHODCALLTYPE AddRef() override { return static_cast<ULONG>(InterlockedIncrement(&refCount_)); }
  ULONG STDMETHODCALLTYPE Release() override {
    const LONG next = InterlockedDecrement(&refCount_);
    if (next == 0) delete this;
    return static_cast<ULONG>(next);
  }
  HRESULT STDMETHODCALLTYPE GetSpatialAudioMetadataItemsBufferLength(
      UINT16 maxItemCount,
      UINT32* bufferLength) override {
    if (!bufferLength) return E_POINTER;
    *bufferLength = static_cast<UINT32>(maxItemCount) * 80u + 64u;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE ActivateSpatialAudioMetadataItems(
      UINT16 maxItemCount,
      UINT16 frameCount,
      ISpatialAudioMetadataItemsBuffer** metadataItemsBuffer,
      ISpatialAudioMetadataItems** metadataItems) override {
    if (!metadataItems) return E_POINTER;
    auto* items = new (std::nothrow) DxcaSpatialAudioMetadataItems(maxItemCount, frameCount, 64u);
    if (!items) return E_OUTOFMEMORY;
    if (metadataItemsBuffer) {
      *metadataItemsBuffer = new (std::nothrow) DxcaSpatialAudioMetadataItemsBuffer();
    }
    *metadataItems = items;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE ActivateSpatialAudioMetadataWriter(
      SpatialAudioMetadataWriterOverflowMode overflowMode,
      ISpatialAudioMetadataWriter** metadataWriter) override {
    if (!metadataWriter) return E_POINTER;
    *metadataWriter = new (std::nothrow) DxcaSpatialAudioMetadataWriter(overflowMode);
    return *metadataWriter ? S_OK : E_OUTOFMEMORY;
  }
  HRESULT STDMETHODCALLTYPE ActivateSpatialAudioMetadataReader(
      ISpatialAudioMetadataReader** metadataReader) override {
    if (!metadataReader) return E_POINTER;
    *metadataReader = new (std::nothrow) DxcaSpatialAudioMetadataReader();
    return *metadataReader ? S_OK : E_OUTOFMEMORY;
  }
  HRESULT STDMETHODCALLTYPE ActivateSpatialAudioMetadataCopier(
      ISpatialAudioMetadataCopier** metadataCopier) override {
    if (!metadataCopier) return E_POINTER;
    *metadataCopier = new (std::nothrow) DxcaSpatialAudioMetadataCopier();
    return *metadataCopier ? S_OK : E_OUTOFMEMORY;
  }

 private:
  LONG refCount_ = 1;
};

class DxcaPolicyConfig final : public IPolicyConfig, public IPolicyConfigVista {
 public:
  DxcaPolicyConfig() { gState.activeComObjects.fetch_add(1, std::memory_order_relaxed); }
  ~DxcaPolicyConfig() { gState.activeComObjects.fetch_sub(1, std::memory_order_relaxed); }

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IPolicyConfig)) {
      *ppv = static_cast<IPolicyConfig*>(this);
      AddRef();
      return S_OK;
    }
    if (IsEqualGUID(riid, IID_IPolicyConfigVista)) {
      *ppv = static_cast<IPolicyConfigVista*>(this);
      AddRef();
      return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
  }
  ULONG STDMETHODCALLTYPE AddRef() override { return static_cast<ULONG>(InterlockedIncrement(&refCount_)); }
  ULONG STDMETHODCALLTYPE Release() override {
    const LONG next = InterlockedDecrement(&refCount_);
    if (next == 0) delete this;
    return static_cast<ULONG>(next);
  }
  HRESULT STDMETHODCALLTYPE GetMixFormat(PCWSTR, WAVEFORMATEX** ppFormat) override {
    if (!ppFormat) return E_POINTER;
    *ppFormat = allocMixFormatCoTask();
    return *ppFormat ? S_OK : E_OUTOFMEMORY;
  }
  HRESULT STDMETHODCALLTYPE GetDeviceFormat(PCWSTR, INT, WAVEFORMATEX** ppFormat) override {
    return GetMixFormat(nullptr, ppFormat);
  }
  HRESULT STDMETHODCALLTYPE ResetDeviceFormat(PCWSTR) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE SetDeviceFormat(PCWSTR, WAVEFORMATEX* fmt, WAVEFORMATEX*) override {
    return fmt ? S_OK : E_POINTER;
  }
  HRESULT STDMETHODCALLTYPE GetProcessingPeriod(PCWSTR,
                                                INT,
                                                INT64* defPeriod,
                                                INT64* minPeriod) override {
    if (defPeriod) *defPeriod = kDefaultPeriodHns;
    if (minPeriod) *minPeriod = kMinimumPeriodHns;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE SetProcessingPeriod(PCWSTR, INT64* period) override {
    return period ? S_OK : E_POINTER;
  }
  HRESULT STDMETHODCALLTYPE GetShareMode(PCWSTR, DeviceShareMode* mode) override {
    if (!mode) return E_POINTER;
    mode->value = 0u;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE SetShareMode(PCWSTR, DeviceShareMode* mode) override {
    return mode ? S_OK : E_POINTER;
  }
  HRESULT STDMETHODCALLTYPE GetPropertyValue(PCWSTR,
                                             BOOL,
                                             const PROPERTYKEY*,
                                             PROPVARIANT* value) override {
    if (!value) return E_POINTER;
    PropVariantInit(value);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetPropertyValue(PCWSTR,
                                             const PROPERTYKEY*,
                                             PROPVARIANT* value) override {
    if (!value) return E_POINTER;
    PropVariantInit(value);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE SetPropertyValue(PCWSTR, BOOL, const PROPERTYKEY*, PROPVARIANT*) override {
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE SetPropertyValue(PCWSTR, const PROPERTYKEY*, PROPVARIANT*) override {
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE SetDefaultEndpoint(PCWSTR deviceId, ERole) override {
    return deviceId ? S_OK : E_POINTER;
  }
  HRESULT STDMETHODCALLTYPE SetEndpointVisibility(PCWSTR deviceId, INT) override {
    return deviceId ? S_OK : E_POINTER;
  }

 private:
  LONG refCount_ = 1;
};

class DxcaSpatialAudioClient final : public DxcaISpatialAudioClient2 {
 public:
  DxcaSpatialAudioClient() { gState.activeComObjects.fetch_add(1, std::memory_order_relaxed); }
  ~DxcaSpatialAudioClient() { gState.activeComObjects.fetch_sub(1, std::memory_order_relaxed); }

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_ISpatialAudioClient) ||
        IsEqualGUID(riid, kIidISpatialAudioClient2)) {
      *ppv = static_cast<DxcaISpatialAudioClient2*>(this);
      AddRef();
      return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
  }
  HRESULT STDMETHODCALLTYPE IsOffloadCapable(AUDIO_STREAM_CATEGORY,
                                             WINBOOL* isOffloadCapable) override {
    if (!isOffloadCapable) return E_POINTER;
    *isOffloadCapable = FALSE;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetMaxFrameCountForCategory(AUDIO_STREAM_CATEGORY,
                                                        WINBOOL,
                                                        const WAVEFORMATEX* objectFormat,
                                                        UINT32* frameCountPerBuffer) override {
    if (!objectFormat || !frameCountPerBuffer) return E_POINTER;
    const uint32_t sr = objectFormat->nSamplesPerSec > 0u ? objectFormat->nSamplesPerSec : 48000u;
    *frameCountPerBuffer = std::max<uint32_t>(sr / 100u, 64u);
    return S_OK;
  }
  ULONG STDMETHODCALLTYPE AddRef() override { return static_cast<ULONG>(InterlockedIncrement(&refCount_)); }
  ULONG STDMETHODCALLTYPE Release() override {
    const LONG next = InterlockedDecrement(&refCount_);
    if (next == 0) delete this;
    return static_cast<ULONG>(next);
  }
  HRESULT STDMETHODCALLTYPE GetStaticObjectPosition(AudioObjectType type,
                                                    float* x,
                                                    float* y,
                                                    float* z) override {
    if (!x || !y || !z) return E_POINTER;
    dxca::wasapi::spatialObjectTypeToPosition(static_cast<uint32_t>(type), *x, *y, *z);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetNativeStaticObjectTypeMask(AudioObjectType* mask) override {
    if (!mask) return E_POINTER;
    *mask = static_cast<AudioObjectType>(
        AudioObjectType_FrontLeft | AudioObjectType_FrontRight | AudioObjectType_FrontCenter |
        AudioObjectType_LowFrequency | AudioObjectType_BackLeft | AudioObjectType_BackRight |
        AudioObjectType_SideLeft | AudioObjectType_SideRight);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetMaxDynamicObjectCount(UINT32* value) override {
    if (!value) return E_POINTER;
    *value = DXCA_WASAPI_VOICE_COUNT;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetSupportedAudioObjectFormatEnumerator(
      IAudioFormatEnumerator** enumerator) override {
    if (!enumerator) return E_POINTER;
    auto* e = new (std::nothrow) DxcaAudioFormatEnumerator();
    *enumerator = e;
    return e ? S_OK : E_OUTOFMEMORY;
  }
  HRESULT STDMETHODCALLTYPE GetMaxFrameCount(const WAVEFORMATEX* format, UINT32* count) override {
    if (!format || !count) return E_POINTER;
    const uint32_t sr = format->nSamplesPerSec > 0u ? format->nSamplesPerSec : kDefaultMixRate;
    *count = dxca::wasapi::hnsToFrames(kDefaultPeriodHns, sr);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE IsAudioObjectFormatSupported(const WAVEFORMATEX* format) override {
    if (!format) return E_POINTER;
    if (format->nChannels != 1u || format->wBitsPerSample != 32u) {
      return AUDCLNT_E_UNSUPPORTED_FORMAT;
    }
    if (format->wFormatTag == WAVE_FORMAT_IEEE_FLOAT) {
      return S_OK;
    }
    if (format->wFormatTag == WAVE_FORMAT_EXTENSIBLE && format->cbSize >= 22u) {
      const auto* ext = reinterpret_cast<const WAVEFORMATEXTENSIBLE*>(format);
      if (IsEqualGUID(ext->SubFormat, kSubformatIeeeFloat)) {
        return S_OK;
      }
    }
    return AUDCLNT_E_UNSUPPORTED_FORMAT;
  }
  HRESULT STDMETHODCALLTYPE IsSpatialAudioStreamAvailable(REFIID streamUuid,
                                                          const PROPVARIANT*) override {
    return (IsEqualGUID(streamUuid, IID_ISpatialAudioObjectRenderStream) ||
            IsEqualGUID(streamUuid, IID_ISpatialAudioObjectRenderStreamBase))
               ? S_OK
               : SPTLAUDCLNT_E_STREAM_NOT_AVAILABLE;
  }
  HRESULT STDMETHODCALLTYPE ActivateSpatialAudioStream(const PROPVARIANT* params,
                                                       REFIID riid,
                                                       void** stream) override {
    if (!stream || !params) return E_POINTER;
    *stream = nullptr;
    if (params->vt != VT_BLOB ||
        params->blob.cbSize < sizeof(SpatialAudioObjectRenderStreamActivationParams) ||
        !params->blob.pBlobData) {
      return E_INVALIDARG;
    }
    const auto* ap =
        reinterpret_cast<const SpatialAudioObjectRenderStreamActivationParams*>(params->blob.pBlobData);
    const uint32_t sr = (ap->ObjectFormat && ap->ObjectFormat->nSamplesPerSec > 0u)
                            ? ap->ObjectFormat->nSamplesPerSec
                            : kDefaultMixRate;
    const uint32_t pf = std::max<uint32_t>(dxca::wasapi::hnsToFrames(kDefaultPeriodHns, sr), 64u);
    auto* rs = new (std::nothrow)
        DxcaSpatialAudioObjectRenderStream(sr, pf, std::max<UINT32>(ap->MaxDynamicObjectCount, 1u),
                                           ap->EventHandle);
    if (!rs) return E_OUTOFMEMORY;
    const HRESULT hr = rs->QueryInterface(riid, stream);
    rs->Release();
    return hr;
  }

 private:
  LONG refCount_ = 1;
};

class DxcaMMDevice final : public IMMDevice, public IMMEndpoint {
 public:
  explicit DxcaMMDevice(const EndpointDesc& desc) : desc_(desc) {
    gState.activeComObjects.fetch_add(1, std::memory_order_relaxed);
  }
  ~DxcaMMDevice() {
    gState.activeComObjects.fetch_sub(1, std::memory_order_relaxed);
  }

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) {
      return E_POINTER;
    }
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IMMDevice)) {
      *ppv = static_cast<IMMDevice*>(this);
      AddRef();
      return S_OK;
    }
    if (IsEqualGUID(riid, IID_IMMEndpoint)) {
      *ppv = static_cast<IMMEndpoint*>(this);
      AddRef();
      return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
  }

  ULONG STDMETHODCALLTYPE AddRef() override {
    return static_cast<ULONG>(refCount_.addRef());
  }

  bool tryAddRef() noexcept {
    return refCount_.tryAddRef();
  }

  ULONG STDMETHODCALLTYPE Release() override {
    const int32_t next = refCount_.release();
    if (next == 0) {
      delete this;
    }
    return static_cast<ULONG>(next);
  }

  HRESULT STDMETHODCALLTYPE Activate(REFIID iid,
                                     DWORD,
                                     PROPVARIANT*,
                                     void** ppv) override {
    if (!ppv) {
      return E_POINTER;
    }
    *ppv = nullptr;
    if (IsEqualGUID(iid, IID_IAudioClient) || IsEqualGUID(iid, IID_IAudioClient2) ||
        IsEqualGUID(iid, IID_IAudioClient3)) {
      auto* client = new (std::nothrow) DxcaAudioClient(desc_.flow);
      if (!client) {
        return E_OUTOFMEMORY;
      }
      const HRESULT hr = client->QueryInterface(iid, ppv);
      client->Release();
      return hr;
    }
    if (IsEqualGUID(iid, IID_IAudioSessionManager) ||
        IsEqualGUID(iid, IID_IAudioSessionManager2)) {
      auto* mgr = new (std::nothrow) DxcaAudioSessionManager();
      if (!mgr) {
        return E_OUTOFMEMORY;
      }
      const HRESULT hr = mgr->QueryInterface(iid, ppv);
      mgr->Release();
      return hr;
    }
    if (IsEqualGUID(iid, IID_IAudioEndpointVolume) ||
        IsEqualGUID(iid, IID_IAudioEndpointVolumeEx)) {
      auto* ev = new (std::nothrow) DxcaAudioEndpointVolume(desc_.flow);
      if (!ev) {
        return E_OUTOFMEMORY;
      }
      const HRESULT hr = ev->QueryInterface(iid, ppv);
      ev->Release();
      return hr;
    }
    if (IsEqualGUID(iid, IID_IAudioMeterInformation)) {
      auto* meter = new (std::nothrow) DxcaAudioMeterInformation(desc_.flow);
      if (!meter) {
        return E_OUTOFMEMORY;
      }
      const HRESULT hr = meter->QueryInterface(iid, ppv);
      meter->Release();
      return hr;
    }
    if (IsEqualGUID(iid, IID_ISpatialAudioClient) || IsEqualGUID(iid, kIidISpatialAudioClient2)) {
      if (desc_.flow != eRender) {
        return AUDCLNT_E_WRONG_ENDPOINT_TYPE;
      }
      auto* sp = new (std::nothrow) DxcaSpatialAudioClient();
      if (!sp) {
        return E_OUTOFMEMORY;
      }
      const HRESULT hr = sp->QueryInterface(iid, ppv);
      sp->Release();
      return hr;
    }
    if (IsEqualGUID(iid, kIidDirectSound) || IsEqualGUID(iid, kIidDirectSound8) ||
        IsEqualGUID(iid, kIidDirectSoundCapture) || IsEqualGUID(iid, kIidDirectSoundCapture8)) {
      const bool wantCap =
          IsEqualGUID(iid, kIidDirectSoundCapture) || IsEqualGUID(iid, kIidDirectSoundCapture8);
      if (wantCap && desc_.flow != eCapture) return AUDCLNT_E_WRONG_ENDPOINT_TYPE;
      if (!wantCap && desc_.flow != eRender) return AUDCLNT_E_WRONG_ENDPOINT_TYPE;
      static std::atomic<HMODULE> sDsoundMod{nullptr};
      HMODULE dsMod = dxca::protocol::loadCachedSystemModule(sDsoundMod, L"dsound.dll");
      if (!dsMod) return E_FAIL;
      using FnDsCreate = HRESULT(WINAPI*)(LPCGUID, void**, IUnknown*);
      const char* sym = IsEqualGUID(iid, kIidDirectSound)         ? "DirectSoundCreate"
                        : IsEqualGUID(iid, kIidDirectSound8)      ? "DirectSoundCreate8"
                        : IsEqualGUID(iid, kIidDirectSoundCapture) ? "DirectSoundCaptureCreate"
                                                                   : "DirectSoundCaptureCreate8";
      auto fn = reinterpret_cast<FnDsCreate>(GetProcAddress(dsMod, sym));
      if (!fn) return E_NOINTERFACE;
      return fn(nullptr, ppv, nullptr);
    }
    if (IsEqualGUID(iid, IID_ISpatialAudioMetadataClient)) {
      if (desc_.flow != eRender) {
        return AUDCLNT_E_WRONG_ENDPOINT_TYPE;
      }
      auto* md = new (std::nothrow) DxcaSpatialAudioMetadataClient();
      if (!md) {
        return E_OUTOFMEMORY;
      }
      const HRESULT hr = md->QueryInterface(iid, ppv);
      md->Release();
      return hr;
    }
    return E_NOINTERFACE;
  }

  HRESULT STDMETHODCALLTYPE OpenPropertyStore(DWORD, IPropertyStore** ppProperties) override {
    if (!ppProperties) {
      return E_POINTER;
    }
    auto* store = new (std::nothrow) DxcaPropertyStore(desc_);
    *ppProperties = store;
    return store ? S_OK : E_OUTOFMEMORY;
  }

  HRESULT STDMETHODCALLTYPE GetId(LPWSTR* ppstrId) override {
    if (!ppstrId) {
      return E_POINTER;
    }
    *ppstrId = dupCoTaskWideString(desc_.id);
    return *ppstrId ? S_OK : E_OUTOFMEMORY;
  }

  HRESULT STDMETHODCALLTYPE GetState(DWORD* pdwState) override {
    if (!pdwState) {
      return E_POINTER;
    }
    *pdwState = DEVICE_STATE_ACTIVE;
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE GetDataFlow(EDataFlow* pDataFlow) override {
    if (!pDataFlow) {
      return E_POINTER;
    }
    *pDataFlow = desc_.flow;
    return S_OK;
  }

  const wchar_t* id() const noexcept { return desc_.id; }

 private:
  dxca::protocol::TryAddRefCounter refCount_{1};
  EndpointDesc desc_{};
};

// Reuse canonical IMMDevice instances per endpoint ID so pointer equality (device == def_dev) holds.
DxcaMMDevice* getOrCreateCanonicalDevice(const EndpointDesc& desc) {
  gState.ensureInit();
  EnterCriticalSection(&gState.cs);
  for (DxcaMMDevice* dev : gState.cachedDevices) {
    if (dev && wcscmp(dev->id(), desc.id) == 0) {
      dev->AddRef();
      LeaveCriticalSection(&gState.cs);
      return dev;
    }
  }
  auto* dev = new (std::nothrow) DxcaMMDevice(desc);
  if (dev) {
    gState.cachedDevices.push_back(dev);
    dev->AddRef();
  }
  LeaveCriticalSection(&gState.cs);
  return dev;
}

class DxcaDeviceCollection final : public IMMDeviceCollection {
 public:
  explicit DxcaDeviceCollection(std::vector<EndpointDesc> endpoints)
      : endpoints_(std::move(endpoints)) {
    gState.activeComObjects.fetch_add(1, std::memory_order_relaxed);
  }
  ~DxcaDeviceCollection() {
    gState.activeComObjects.fetch_sub(1, std::memory_order_relaxed);
  }

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IMMDeviceCollection)) {
      *ppv = static_cast<IMMDeviceCollection*>(this);
      AddRef();
      return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
  }

  ULONG STDMETHODCALLTYPE AddRef() override {
    return static_cast<ULONG>(InterlockedIncrement(&refCount_));
  }

  ULONG STDMETHODCALLTYPE Release() override {
    const LONG next = InterlockedDecrement(&refCount_);
    if (next == 0) delete this;
    return static_cast<ULONG>(next);
  }

  HRESULT STDMETHODCALLTYPE GetCount(UINT* pcDevices) override {
    if (!pcDevices) return E_POINTER;
    *pcDevices = static_cast<UINT>(endpoints_.size());
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE Item(UINT nDevice, IMMDevice** ppdevice) override {
    if (!ppdevice) return E_POINTER;
    if (nDevice >= endpoints_.size()) {
      *ppdevice = nullptr;
      return E_INVALIDARG;
    }
    auto* dev = getOrCreateCanonicalDevice(endpoints_[nDevice]);
    *ppdevice = dev;
    return dev ? S_OK : E_OUTOFMEMORY;
  }

 private:
  LONG refCount_ = 1;
  std::vector<EndpointDesc> endpoints_{};
};

class DxcaDeviceEnumerator final : public IMMDeviceEnumerator {
 public:
  DxcaDeviceEnumerator() {
    gState.activeComObjects.fetch_add(1, std::memory_order_relaxed);
  }
  ~DxcaDeviceEnumerator() {
    gState.activeComObjects.fetch_sub(1, std::memory_order_relaxed);
  }

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IMMDeviceEnumerator)) {
      *ppv = static_cast<IMMDeviceEnumerator*>(this);
      AddRef();
      return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
  }

  ULONG STDMETHODCALLTYPE AddRef() override {
    return static_cast<ULONG>(InterlockedIncrement(&refCount_));
  }

  ULONG STDMETHODCALLTYPE Release() override {
    const LONG next = InterlockedDecrement(&refCount_);
    if (next == 0) delete this;
    return static_cast<ULONG>(next);
  }

  HRESULT STDMETHODCALLTYPE EnumAudioEndpoints(EDataFlow dataFlow,
                                               DWORD dwStateMask,
                                               IMMDeviceCollection** ppDevices) override {
    if (!ppDevices) return E_POINTER;
    *ppDevices = nullptr;
    if (dataFlow != eRender && dataFlow != eCapture && dataFlow != eAll) {
      return E_INVALIDARG;
    }
    std::vector<EndpointDesc> list{};
    if ((dwStateMask & DEVICE_STATE_ACTIVE) != 0u) {
      buildEndpointList(dataFlow, list);
    }
    auto* col = new (std::nothrow) DxcaDeviceCollection(std::move(list));
    *ppDevices = col;
    return col ? S_OK : E_OUTOFMEMORY;
  }

  HRESULT STDMETHODCALLTYPE GetDefaultAudioEndpoint(EDataFlow dataFlow,
                                                    ERole role,
                                                    IMMDevice** ppEndpoint) override {
    if (!ppEndpoint) return E_POINTER;
    *ppEndpoint = nullptr;
    if ((dataFlow != eRender && dataFlow != eCapture) ||
        (role != eConsole && role != eMultimedia && role != eCommunications)) {
      return E_INVALIDARG;
    }
    std::vector<EndpointDesc> list{};
    buildEndpointList(dataFlow, list);
    if (list.empty()) {
      return E_NOTFOUND;
    }
    auto* dev = getOrCreateCanonicalDevice(list[0]);
    *ppEndpoint = dev;
    return dev ? S_OK : E_OUTOFMEMORY;
  }

  HRESULT STDMETHODCALLTYPE GetDevice(LPCWSTR pwstrId, IMMDevice** ppDevice) override {
    if (!ppDevice) return E_POINTER;
    *ppDevice = nullptr;
    if (!pwstrId) return E_POINTER;
    std::vector<EndpointDesc> list{};
    buildEndpointList(eAll, list);
    for (const auto& ep : list) {
      if (wcscmp(ep.id, pwstrId) == 0) {
        auto* dev = getOrCreateCanonicalDevice(ep);
        *ppDevice = dev;
        return dev ? S_OK : E_OUTOFMEMORY;
      }
    }
    return E_NOTFOUND;
  }

  HRESULT STDMETHODCALLTYPE RegisterEndpointNotificationCallback(
      IMMNotificationClient* pClient) override {
    return gState.registerNotify(pClient);
  }

  HRESULT STDMETHODCALLTYPE UnregisterEndpointNotificationCallback(
      IMMNotificationClient* pClient) override {
    return gState.unregisterNotify(pClient);
  }

 private:
  LONG refCount_ = 1;
};

class DxcaClassFactory final : public IClassFactory {
 public:
  explicit DxcaClassFactory(bool policyConfig = false) : policyConfig_(policyConfig) {
    gState.activeComObjects.fetch_add(1, std::memory_order_relaxed);
  }
  ~DxcaClassFactory() {
    gState.activeComObjects.fetch_sub(1, std::memory_order_relaxed);
  }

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
    return static_cast<ULONG>(InterlockedIncrement(&refCount_));
  }

  ULONG STDMETHODCALLTYPE Release() override {
    const LONG next = InterlockedDecrement(&refCount_);
    if (next == 0) delete this;
    return static_cast<ULONG>(next);
  }

  HRESULT STDMETHODCALLTYPE CreateInstance(IUnknown* pUnkOuter,
                                           REFIID riid,
                                           void** ppvObject) override {
    if (!ppvObject) return E_POINTER;
    *ppvObject = nullptr;
    if (pUnkOuter) return CLASS_E_NOAGGREGATION;
    if (policyConfig_) {
      auto* pc = new (std::nothrow) DxcaPolicyConfig();
      if (!pc) return E_OUTOFMEMORY;
      const HRESULT hr = pc->QueryInterface(riid, ppvObject);
      pc->Release();
      return hr;
    }
    auto* enumerator = new (std::nothrow) DxcaDeviceEnumerator();
    if (!enumerator) return E_OUTOFMEMORY;
    const HRESULT hr = enumerator->QueryInterface(riid, ppvObject);
    enumerator->Release();
    return hr;
  }

  HRESULT STDMETHODCALLTYPE LockServer(WINBOOL) override { return S_OK; }

 private:
  bool policyConfig_ = false;
  LONG refCount_ = 1;
};

class DxcaActivateAsyncOp final : public IActivateAudioInterfaceAsyncOperation {
 public:
  DxcaActivateAsyncOp(HRESULT hr, IUnknown* iface) : activateHr_(hr), iface_(iface) {
    if (iface_) iface_->AddRef();
    gState.activeComObjects.fetch_add(1, std::memory_order_relaxed);
  }
  ~DxcaActivateAsyncOp() {
    if (iface_) iface_->Release();
    gState.activeComObjects.fetch_sub(1, std::memory_order_relaxed);
  }

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) ||
        IsEqualGUID(riid, IID_IActivateAudioInterfaceAsyncOperation)) {
      *ppv = static_cast<IActivateAudioInterfaceAsyncOperation*>(this);
      AddRef();
      return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
  }

  ULONG STDMETHODCALLTYPE AddRef() override {
    return static_cast<ULONG>(InterlockedIncrement(&refCount_));
  }

  ULONG STDMETHODCALLTYPE Release() override {
    const LONG next = InterlockedDecrement(&refCount_);
    if (next == 0) delete this;
    return static_cast<ULONG>(next);
  }

  HRESULT STDMETHODCALLTYPE GetActivateResult(HRESULT* activateResult,
                                              IUnknown** activatedInterface) override {
    if (!activateResult || !activatedInterface) {
      return E_POINTER;
    }
    *activateResult = activateHr_;
    if (SUCCEEDED(activateHr_) && iface_) {
      iface_->AddRef();
      *activatedInterface = iface_;
    } else {
      *activatedInterface = nullptr;
    }
    return S_OK;
  }

 private:
  LONG refCount_ = 1;
  HRESULT activateHr_ = E_FAIL;
  IUnknown* iface_ = nullptr;
};

}  // namespace

extern "C" {

static HMODULE gDllModule = nullptr;

BOOL WINAPI DllMain(HINSTANCE hinstDLL, DWORD fdwReason, LPVOID) {
  if (fdwReason == DLL_PROCESS_ATTACH) {
    gDllModule = hinstDLL;
    DisableThreadLibraryCalls(hinstDLL);
    gState.ensureInit();
  }
  return TRUE;
}

HRESULT WINAPI DllGetClassObject(REFCLSID rclsid, REFIID riid, void** ppv) {
  if (!ppv) {
    return E_POINTER;
  }
  *ppv = nullptr;
  const bool isMmdev = IsEqualGUID(rclsid, CLSID_MMDeviceEnumerator);
  const bool isPolicy = IsEqualGUID(rclsid, CLSID_CPolicyConfigClient) ||
                        IsEqualGUID(rclsid, CLSID_CPolicyConfigVistaClient);
  if (!isMmdev && !isPolicy) {
    return CLASS_E_CLASSNOTAVAILABLE;
  }
  auto* factory = new (std::nothrow) DxcaClassFactory(isPolicy);
  if (!factory) {
    return E_OUTOFMEMORY;
  }
  const HRESULT hr = factory->QueryInterface(riid, ppv);
  factory->Release();
  return hr;
}

HRESULT WINAPI DllCanUnloadNow(void) {
  gState.ensureInit();
  EnterCriticalSection(&gState.cs);
  const LONG cached = static_cast<LONG>(gState.cachedDevices.size());
  LeaveCriticalSection(&gState.cs);
  return (gState.activeComObjects.load(std::memory_order_acquire) <= cached) ? S_OK : S_FALSE;
}

static HRESULT registerComInprocClass(const wchar_t* clsidStr,
                                      const wchar_t* classDesc,
                                      const wchar_t* modPath) {
  wchar_t clsidSubkey[96]{};
  wchar_t inprocSubkey[128]{};
  _snwprintf(clsidSubkey, 95u, L"CLSID\\%ls", clsidStr);
  _snwprintf(inprocSubkey, 127u, L"CLSID\\%ls\\InprocServer32", clsidStr);
  static constexpr wchar_t kThreadingModel[] = L"Both";

  HKEY clsidKey = nullptr;
  LONG rc = RegCreateKeyExW(HKEY_CLASSES_ROOT, clsidSubkey, 0u, nullptr, 0u, KEY_WRITE, nullptr,
                            &clsidKey, nullptr);
  if (rc != ERROR_SUCCESS) {
    return HRESULT_FROM_WIN32(static_cast<DWORD>(rc));
  }
  rc = RegSetValueExW(clsidKey, nullptr, 0u, REG_SZ, reinterpret_cast<const BYTE*>(classDesc),
                      static_cast<DWORD>((std::wcslen(classDesc) + 1u) * sizeof(wchar_t)));
  RegCloseKey(clsidKey);
  if (rc != ERROR_SUCCESS) {
    return HRESULT_FROM_WIN32(static_cast<DWORD>(rc));
  }

  HKEY inprocKey = nullptr;
  rc = RegCreateKeyExW(HKEY_CLASSES_ROOT, inprocSubkey, 0u, nullptr, 0u, KEY_WRITE, nullptr,
                       &inprocKey, nullptr);
  if (rc != ERROR_SUCCESS) {
    return HRESULT_FROM_WIN32(static_cast<DWORD>(rc));
  }
  rc = RegSetValueExW(inprocKey, nullptr, 0u, REG_SZ, reinterpret_cast<const BYTE*>(modPath),
                      static_cast<DWORD>((std::wcslen(modPath) + 1u) * sizeof(wchar_t)));
  if (rc == ERROR_SUCCESS) {
    rc = RegSetValueExW(inprocKey, L"ThreadingModel", 0u, REG_SZ,
                        reinterpret_cast<const BYTE*>(kThreadingModel),
                        static_cast<DWORD>((std::wcslen(kThreadingModel) + 1u) * sizeof(wchar_t)));
  }
  RegCloseKey(inprocKey);
  return (rc == ERROR_SUCCESS) ? S_OK : HRESULT_FROM_WIN32(static_cast<DWORD>(rc));
}

HRESULT WINAPI DllRegisterServer(void) {
  wchar_t modPath[MAX_PATH] = L"C:\\windows\\system32\\mmdevapi.dll";
  if (gDllModule) {
    wchar_t queried[MAX_PATH]{};
    const DWORD len = GetModuleFileNameW(gDllModule, queried, MAX_PATH);
    if (len > 0u && len < MAX_PATH) {
      wcsncpy(modPath, queried, MAX_PATH - 1u);
      modPath[MAX_PATH - 1u] = L'\0';
    }
  }
  HRESULT hr = registerComInprocClass(
      L"{BCDE0395-E52F-467C-8E3D-C4579291692E}", L"MMDeviceEnumerator class", modPath);
  if (FAILED(hr)) {
    return hr;
  }
  hr = registerComInprocClass(
      L"{870AF99C-171D-4F9E-AF0D-E63DF40C2BC9}", L"CPolicyConfigClient class", modPath);
  if (FAILED(hr)) {
    return hr;
  }
  return registerComInprocClass(
      L"{294935CE-F637-4E7C-A41B-AB255460B862}", L"CPolicyConfigVistaClient class", modPath);
}

HRESULT WINAPI DllUnregisterServer(void) {
  RegDeleteKeyW(HKEY_CLASSES_ROOT,
                L"CLSID\\{BCDE0395-E52F-467C-8E3D-C4579291692E}\\InprocServer32");
  RegDeleteKeyW(HKEY_CLASSES_ROOT, L"CLSID\\{BCDE0395-E52F-467C-8E3D-C4579291692E}");
  RegDeleteKeyW(HKEY_CLASSES_ROOT,
                L"CLSID\\{870AF99C-171D-4F9E-AF0D-E63DF40C2BC9}\\InprocServer32");
  RegDeleteKeyW(HKEY_CLASSES_ROOT, L"CLSID\\{870AF99C-171D-4F9E-AF0D-E63DF40C2BC9}");
  RegDeleteKeyW(HKEY_CLASSES_ROOT,
                L"CLSID\\{294935CE-F637-4E7C-A41B-AB255460B862}\\InprocServer32");
  RegDeleteKeyW(HKEY_CLASSES_ROOT, L"CLSID\\{294935CE-F637-4E7C-A41B-AB255460B862}");
  return S_OK;
}

HRESULT WINAPI ActivateAudioInterfaceAsync(
    const WCHAR* deviceInterfacePath,
    REFIID riid,
    PROPVARIANT* activationParams,
    IActivateAudioInterfaceCompletionHandler* completionHandler,
    IActivateAudioInterfaceAsyncOperation** activationOperation) {
  if (!deviceInterfacePath || !activationOperation || !completionHandler) {
    return E_POINTER;
  }
  *activationOperation = nullptr;

  EDataFlow flow = eRender;
  if (wcsstr(deviceInterfacePath, L"capture") != nullptr ||
      wcsstr(deviceInterfacePath, L"CAPTURE") != nullptr ||
      wcsstr(deviceInterfacePath, L"{0.0.1.") != nullptr ||
      wcsstr(deviceInterfacePath, L"2eef81be-33fa-4800-9670-1cd474972c3f") != nullptr ||
      wcsstr(deviceInterfacePath, L"2EEF81BE-33FA-4800-9670-1CD474972C3F") != nullptr) {
    flow = eCapture;
  }
  (void)activationParams;

  std::vector<EndpointDesc> eps{};
  buildEndpointList(flow, eps);
  if (eps.empty()) {
    return E_NOTFOUND;
  }
  DxcaMMDevice dev(eps[0]);
  IUnknown* activated = nullptr;
  const HRESULT actHr = dev.Activate(riid, CLSCTX_ALL, activationParams,
                                     reinterpret_cast<void**>(&activated));
  auto* op = new (std::nothrow) DxcaActivateAsyncOp(actHr, activated);
  if (activated) {
    activated->Release();
  }
  if (!op) {
    return E_OUTOFMEMORY;
  }
  op->AddRef();
  *activationOperation = op;
  completionHandler->ActivateCompleted(op);
  op->Release();
  return S_OK;
}

LRESULT WINAPI DriverProc(DWORD_PTR, HDRVR, UINT uMsg, LPARAM, LPARAM) {
  switch (uMsg) {
    case DRV_LOAD:
    case DRV_ENABLE:
    case DRV_OPEN:
    case DRV_CLOSE:
    case DRV_DISABLE:
    case DRV_FREE:
      return 1;
    case DRV_QUERYCONFIGURE:
      return 0;
    default:
      return 0;
  }
}

DWORD WINAPI auxMessage(UINT, UINT uMsg, DWORD_PTR, DWORD_PTR, DWORD_PTR) {
  return (uMsg == AUXDM_GETNUMDEVS) ? 0u : MMSYSERR_NOTSUPPORTED;
}

struct MidiOpenState {
  HMIDI hMidi = nullptr;
  DWORD_PTR callback = 0u;
  DWORD_PTR instance = 0u;
  DWORD flags = 0u;
  bool isCoreMidiOut = false;
  uint32_t coreMidiSlot = 0u;
};

void invokeMidiCallback(const MidiOpenState* state,
                        UINT msg,
                        DWORD_PTR param1,
                        DWORD_PTR param2) noexcept {
  if (!state || state->callback == 0u) {
    return;
  }
  const DWORD type = state->flags & CALLBACK_TYPEMASK;
  if (type == CALLBACK_FUNCTION) {
    using MidiCb = void(CALLBACK*)(HMIDI, UINT, DWORD_PTR, DWORD_PTR, DWORD_PTR);
    auto fn = reinterpret_cast<MidiCb>(state->callback);
    fn(state->hMidi, msg, state->instance, param1, param2);
  } else if (type == CALLBACK_EVENT) {
    SetEvent(reinterpret_cast<HANDLE>(state->callback));
  } else if (type == CALLBACK_WINDOW) {
    PostMessageW(reinterpret_cast<HWND>(state->callback), msg,
                 reinterpret_cast<WPARAM>(state->hMidi), static_cast<LPARAM>(param1));
  } else if (type == CALLBACK_THREAD) {
    PostThreadMessageW(static_cast<DWORD>(state->callback), msg,
                       reinterpret_cast<WPARAM>(state->hMidi), static_cast<LPARAM>(param1));
  }
}

struct MidiInOpenState {
  MidiOpenState cb{};
  CRITICAL_SECTION cs{};
  std::vector<MIDIHDR*> buffers{};
  std::atomic<bool> started{false};
  std::atomic<bool> stopThread{false};
  HANDLE pollThread = nullptr;
};

DWORD WINAPI midiInPollThreadProc(LPVOID param) {
  auto* st = static_cast<MidiInOpenState*>(param);
  if (!st) {
    return 0u;
  }
  while (!st->stopThread.load(std::memory_order_acquire)) {
    if (!st->started.load(std::memory_order_acquire)) {
      Sleep(4u);
      continue;
    }
    bool drainedAny = false;
    for (;;) {
      DxcaMidiInEvent ev{};
      uint32_t hasEv = 0u;
      if (!winedxca_midi_command(DXCA_MIDI_ACT_IN_POLL, 0u, &ev, sizeof(ev), &hasEv) ||
          hasEv == 0u) {
        break;
      }
      drainedAny = true;
      if (st->stopThread.load(std::memory_order_acquire) ||
          !st->started.load(std::memory_order_acquire)) {
        break;
      }
      if (!ev.isSysEx) {
        invokeMidiCallback(&st->cb, MIM_DATA, static_cast<DWORD_PTR>(ev.shortMsg),
                           static_cast<DWORD_PTR>(ev.timestampMs));
      } else {
        MIDIHDR* hdr = nullptr;
        EnterCriticalSection(&st->cs);
        if (!st->buffers.empty()) {
          hdr = st->buffers.front();
          st->buffers.erase(st->buffers.begin());
        }
        if (hdr && hdr->lpData && hdr->dwBufferLength > 0u) {
          const uint32_t copyLen =
              std::min<uint32_t>(ev.dataBytes, static_cast<uint32_t>(hdr->dwBufferLength));
          std::memcpy(hdr->lpData, ev.data, copyLen);
          hdr->dwBytesRecorded = copyLen;
          hdr->dwFlags &= ~static_cast<DWORD>(MHDR_INQUEUE);
          hdr->dwFlags |= MHDR_DONE;
        }
        LeaveCriticalSection(&st->cs);
        if (hdr) {
          invokeMidiCallback(&st->cb, MIM_LONGDATA, reinterpret_cast<DWORD_PTR>(hdr),
                             static_cast<DWORD_PTR>(ev.timestampMs));
        }
      }
    }
    if (!drainedAny) {
      Sleep(2u);
    }
  }
  return 0u;
}

DWORD WINAPI midMessage(UINT uDeviceID,
                        UINT uMsg,
                        DWORD_PTR dwUser,
                        DWORD_PTR dwParam1,
                        DWORD_PTR dwParam2) {
  if (uMsg == MIDM_INIT || uMsg == MIDM_INIT_EX || uMsg == DRVM_EXIT ||
      uMsg == DRVM_ENABLE || uMsg == DRVM_DISABLE) {
    return MMSYSERR_NOERROR;
  }
  if (uMsg == MIDM_GETNUMDEVS) {
    uint32_t count = 1u;
    if (winedxca_midi_command(DXCA_MIDI_ACT_IN_GET_NUM_DEVS, 0u, nullptr, 0u, &count)) {
      return count;
    }
    return 1u;
  }

  switch (uMsg) {
    case MIDM_GETDEVCAPS: {
      if (!dwParam1) {
        return MMSYSERR_INVALPARAM;
      }
      uint32_t count = 1u;
      (void)winedxca_midi_command(DXCA_MIDI_ACT_IN_GET_NUM_DEVS, 0u, nullptr, 0u, &count);
      if (uDeviceID >= count) {
        return MMSYSERR_BADDEVICEID;
      }
      char nameUtf8[128] = "dxca CoreMIDI In";
      (void)winedxca_midi_command(DXCA_MIDI_ACT_IN_GET_NAME, uDeviceID, nameUtf8,
                                  sizeof(nameUtf8), nullptr);
      const auto plan = dxca::generated::frontend_math::selectWinmmCapsWrite(
          static_cast<uint32_t>(std::min<DWORD_PTR>(dwParam2, UINT32_MAX)),
          static_cast<uint32_t>(sizeof(MIDIINCAPSA)), static_cast<uint32_t>(sizeof(MIDIINCAPSW)));
      if (plan.mode == 2u) {
        auto* caps = reinterpret_cast<MIDIINCAPSW*>(dwParam1);
        std::memset(caps, 0, static_cast<size_t>(plan.writeBytes));
        caps->wMid = 0xFFFFu;
        caps->wPid = 0xFFFFu;
        caps->vDriverVersion = 0x0100u;
        utf8ToWide(nameUtf8, caps->szPname, MAXPNAMELEN);
        caps->dwSupport = 0u;
        return MMSYSERR_NOERROR;
      }
      if (plan.mode == 1u) {
        auto* caps = reinterpret_cast<MIDIINCAPSA*>(dwParam1);
        std::memset(caps, 0, static_cast<size_t>(plan.writeBytes));
        caps->wMid = 0xFFFFu;
        caps->wPid = 0xFFFFu;
        caps->vDriverVersion = 0x0100u;
        std::snprintf(caps->szPname, MAXPNAMELEN, "%s", nameUtf8);
        caps->dwSupport = 0u;
        return MMSYSERR_NOERROR;
      }
      return MMSYSERR_INVALPARAM;
    }

    case MIDM_OPEN: {
      if (!dwUser || !dwParam1) {
        return MMSYSERR_INVALPARAM;
      }
      if (!winedxca_midi_command(DXCA_MIDI_ACT_IN_OPEN, uDeviceID, nullptr, 0u, nullptr)) {
        return MMSYSERR_BADDEVICEID;
      }
      const auto* desc = reinterpret_cast<const MIDIOPENDESC*>(dwParam1);
      auto* state = new (std::nothrow) MidiInOpenState{};
      if (!state) {
        (void)winedxca_midi_command(DXCA_MIDI_ACT_IN_CLOSE, 0u, nullptr, 0u, nullptr);
        return MMSYSERR_NOMEM;
      }
      state->cb.hMidi = desc->hMidi;
      state->cb.callback = desc->dwCallback;
      state->cb.instance = desc->dwInstance;
      state->cb.flags = static_cast<DWORD>(dwParam2);
      InitializeCriticalSection(&state->cs);
      state->pollThread =
          CreateThread(nullptr, 0u, midiInPollThreadProc, state, 0u, nullptr);
      if (!state->pollThread) {
        DeleteCriticalSection(&state->cs);
        delete state;
        (void)winedxca_midi_command(DXCA_MIDI_ACT_IN_CLOSE, 0u, nullptr, 0u, nullptr);
        return MMSYSERR_NOMEM;
      }
      *reinterpret_cast<DWORD_PTR*>(dwUser) = reinterpret_cast<DWORD_PTR>(state);
      invokeMidiCallback(&state->cb, MIM_OPEN, 0u, 0u);
      return MMSYSERR_NOERROR;
    }

    case MIDM_CLOSE: {
      auto* state = reinterpret_cast<MidiInOpenState*>(dwUser);
      if (state) {
        EnterCriticalSection(&state->cs);
        const bool hasQueued = !state->buffers.empty();
        LeaveCriticalSection(&state->cs);
        if (hasQueued) {
          return MIDIERR_STILLPLAYING;
        }
        state->started.store(false, std::memory_order_release);
        state->stopThread.store(true, std::memory_order_release);
        if (state->pollThread) {
          WaitForSingleObject(state->pollThread, INFINITE);
          CloseHandle(state->pollThread);
          state->pollThread = nullptr;
        }
      }
      (void)winedxca_midi_command(DXCA_MIDI_ACT_IN_CLOSE, 0u, nullptr, 0u, nullptr);
      if (state) {
        invokeMidiCallback(&state->cb, MIM_CLOSE, 0u, 0u);
        DeleteCriticalSection(&state->cs);
        delete state;
      }
      return MMSYSERR_NOERROR;
    }

    case MIDM_PREPARE: {
      auto* hdr = reinterpret_cast<MIDIHDR*>(dwParam1);
      if (!hdr || !hdr->lpData) {
        return MMSYSERR_INVALPARAM;
      }
      hdr->dwBytesRecorded = 0u;
      hdr->dwFlags |= MHDR_PREPARED;
      return MMSYSERR_NOERROR;
    }

    case MIDM_UNPREPARE: {
      auto* hdr = reinterpret_cast<MIDIHDR*>(dwParam1);
      if (!hdr) {
        return MMSYSERR_INVALPARAM;
      }
      if ((hdr->dwFlags & MHDR_INQUEUE) != 0u) {
        return MIDIERR_STILLPLAYING;
      }
      hdr->dwFlags &= ~static_cast<DWORD>(MHDR_PREPARED);
      return MMSYSERR_NOERROR;
    }

    case MIDM_ADDBUFFER: {
      auto* state = reinterpret_cast<MidiInOpenState*>(dwUser);
      auto* hdr = reinterpret_cast<MIDIHDR*>(dwParam1);
      if (!state || !hdr || !hdr->lpData || hdr->dwBufferLength == 0u) {
        return MMSYSERR_INVALPARAM;
      }
      if ((hdr->dwFlags & MHDR_PREPARED) == 0u) {
        return MIDIERR_UNPREPARED;
      }
      if ((hdr->dwFlags & MHDR_INQUEUE) != 0u) {
        return MIDIERR_STILLPLAYING;
      }
      hdr->dwBytesRecorded = 0u;
      hdr->dwFlags &= ~static_cast<DWORD>(MHDR_DONE);
      hdr->dwFlags |= MHDR_INQUEUE;
      EnterCriticalSection(&state->cs);
      state->buffers.push_back(hdr);
      LeaveCriticalSection(&state->cs);
      return MMSYSERR_NOERROR;
    }

    case MIDM_START: {
      auto* state = reinterpret_cast<MidiInOpenState*>(dwUser);
      if (!state) {
        return MMSYSERR_INVALHANDLE;
      }
      if (!winedxca_midi_command(DXCA_MIDI_ACT_IN_START, 0u, nullptr, 0u, nullptr)) {
        return MMSYSERR_ERROR;
      }
      state->started.store(true, std::memory_order_release);
      return MMSYSERR_NOERROR;
    }

    case MIDM_STOP: {
      auto* state = reinterpret_cast<MidiInOpenState*>(dwUser);
      if (!state) {
        return MMSYSERR_INVALHANDLE;
      }
      state->started.store(false, std::memory_order_release);
      return winedxca_midi_command(DXCA_MIDI_ACT_IN_STOP, 0u, nullptr, 0u, nullptr)
                 ? MMSYSERR_NOERROR
                 : MMSYSERR_ERROR;
    }

    case MIDM_RESET: {
      auto* state = reinterpret_cast<MidiInOpenState*>(dwUser);
      if (!state) {
        return MMSYSERR_INVALHANDLE;
      }
      state->started.store(false, std::memory_order_release);
      (void)winedxca_midi_command(DXCA_MIDI_ACT_IN_RESET, 0u, nullptr, 0u, nullptr);
      std::vector<MIDIHDR*> returned;
      EnterCriticalSection(&state->cs);
      for (MIDIHDR* hdr : state->buffers) {
        if (hdr) {
          hdr->dwBytesRecorded = 0u;
          hdr->dwFlags &= ~static_cast<DWORD>(MHDR_INQUEUE);
          hdr->dwFlags |= MHDR_DONE;
          returned.push_back(hdr);
        }
      }
      state->buffers.clear();
      LeaveCriticalSection(&state->cs);
      for (MIDIHDR* hdr : returned) {
        invokeMidiCallback(&state->cb, MIM_LONGDATA, reinterpret_cast<DWORD_PTR>(hdr), 0u);
      }
      return MMSYSERR_NOERROR;
    }

    default:
      return MMSYSERR_NOTSUPPORTED;
  }
}

DWORD WINAPI modMessage(UINT uDeviceID,
                        UINT uMsg,
                        DWORD_PTR dwUser,
                        DWORD_PTR dwParam1,
                        DWORD_PTR dwParam2) {
  const DxcaRuntimeConfig* cfg = winedxca_get_config();
  const bool midiEnabled = (!cfg || cfg->midiSynthEnabled != 0u);
  const uint32_t synthCount = midiEnabled ? 1u : 0u;
  uint32_t coreOutCount = 0u;
  (void)winedxca_midi_command(DXCA_MIDI_ACT_OUT_GET_NUM_DEVS, 0u, nullptr, 0u, &coreOutCount);
  const uint32_t totalDevs = synthCount + coreOutCount;

  if (uMsg == MODM_GETNUMDEVS) {
    return totalDevs;
  }
  if (uMsg == MODM_INIT || uMsg == MODM_INIT_EX || uMsg == DRVM_EXIT ||
      uMsg == DRVM_ENABLE || uMsg == DRVM_DISABLE ||
      uMsg == MODM_CACHEPATCHES || uMsg == MODM_CACHEDRUMPATCHES) {
    return MMSYSERR_NOERROR;
  }

  switch (uMsg) {
    case MODM_GETDEVCAPS: {
      if (uDeviceID >= totalDevs) {
        return MMSYSERR_BADDEVICEID;
      }
      if (!dwParam1) {
        return MMSYSERR_INVALPARAM;
      }
      const bool isSynth = (uDeviceID < synthCount);
      char nameUtf8[MAXPNAMELEN * 3]{};
      if (isSynth) {
        std::snprintf(nameUtf8, sizeof(nameUtf8), "dxca macOS DLSSynth");
      } else {
        const uint32_t coreIdx = uDeviceID - synthCount;
        if (!winedxca_midi_command(DXCA_MIDI_ACT_OUT_GET_NAME, coreIdx, nameUtf8,
                                   sizeof(nameUtf8), nullptr)) {
          std::snprintf(nameUtf8, sizeof(nameUtf8), "CoreMIDI Output %u", coreIdx);
        }
      }
      const WORD tech = isSynth ? MOD_SYNTH : MOD_MIDIPORT;
      const WORD voices = isSynth ? 64u : 0u;
      const WORD notes = isSynth ? 64u : 0u;
      const DWORD support = isSynth ? (MIDICAPS_VOLUME | MIDICAPS_LRVOLUME | MIDICAPS_CACHE) : 0u;

      const auto plan = dxca::generated::frontend_math::selectWinmmCapsWrite(
          static_cast<uint32_t>(std::min<DWORD_PTR>(dwParam2, UINT32_MAX)),
          static_cast<uint32_t>(sizeof(MIDIOUTCAPSA)), static_cast<uint32_t>(sizeof(MIDIOUTCAPSW)));
      if (plan.mode == 2u) {
        auto* caps = reinterpret_cast<MIDIOUTCAPSW*>(dwParam1);
        std::memset(caps, 0, static_cast<size_t>(plan.writeBytes));
        caps->wMid = 0xFFFFu;
        caps->wPid = 0xFFFFu;
        caps->vDriverVersion = 0x0100u;
        if (MultiByteToWideChar(CP_UTF8, 0u, nameUtf8, -1, caps->szPname, MAXPNAMELEN) == 0) {
          wcsncpy(caps->szPname, L"CoreMIDI Output", MAXPNAMELEN - 1u);
        }
        caps->szPname[MAXPNAMELEN - 1u] = L'\0';
        caps->wTechnology = tech;
        caps->wVoices = voices;
        caps->wNotes = notes;
        caps->wChannelMask = 0xFFFFu;
        caps->dwSupport = support;
        return MMSYSERR_NOERROR;
      }
      if (plan.mode == 1u) {
        auto* caps = reinterpret_cast<MIDIOUTCAPSA*>(dwParam1);
        std::memset(caps, 0, static_cast<size_t>(plan.writeBytes));
        caps->wMid = 0xFFFFu;
        caps->wPid = 0xFFFFu;
        caps->vDriverVersion = 0x0100u;
        std::snprintf(caps->szPname, MAXPNAMELEN, "%s", nameUtf8);
        caps->szPname[MAXPNAMELEN - 1u] = '\0';
        caps->wTechnology = tech;
        caps->wVoices = voices;
        caps->wNotes = notes;
        caps->wChannelMask = 0xFFFFu;
        caps->dwSupport = support;
        return MMSYSERR_NOERROR;
      }
      return MMSYSERR_INVALPARAM;
    }

    case MODM_OPEN: {
      if (uDeviceID >= totalDevs) {
        return MMSYSERR_BADDEVICEID;
      }
      if (!dwUser || !dwParam1) {
        return MMSYSERR_INVALPARAM;
      }
      const auto* desc = reinterpret_cast<const MIDIOPENDESC*>(dwParam1);
      const bool isSynth = (uDeviceID < synthCount);
      uint32_t coreSlot = 0u;
      if (isSynth) {
        if (!winedxca_midi_command(DXCA_MIDI_ACT_OPEN, 0u, nullptr, 0u, nullptr)) {
          return MMSYSERR_NODRIVER;
        }
      } else {
        const uint32_t coreIdx = uDeviceID - synthCount;
        if (!winedxca_midi_command(DXCA_MIDI_ACT_OUT_OPEN, coreIdx, nullptr, 0u, &coreSlot) ||
            coreSlot == 0u) {
          return MMSYSERR_NODRIVER;
        }
      }
      auto* state = new (std::nothrow) MidiOpenState{};
      if (!state) {
        if (isSynth) {
          (void)winedxca_midi_command(DXCA_MIDI_ACT_CLOSE, 0u, nullptr, 0u, nullptr);
        } else {
          (void)winedxca_midi_command(DXCA_MIDI_ACT_OUT_CLOSE, coreSlot, nullptr, 0u, nullptr);
        }
        return MMSYSERR_NOMEM;
      }
      state->hMidi = desc->hMidi;
      state->callback = desc->dwCallback;
      state->instance = desc->dwInstance;
      state->flags = static_cast<DWORD>(dwParam2);
      state->isCoreMidiOut = !isSynth;
      state->coreMidiSlot = coreSlot;
      *reinterpret_cast<DWORD_PTR*>(dwUser) = reinterpret_cast<DWORD_PTR>(state);
      invokeMidiCallback(state, MOM_OPEN, 0u, 0u);
      return MMSYSERR_NOERROR;
    }

    case MODM_CLOSE: {
      auto* state = reinterpret_cast<MidiOpenState*>(dwUser);
      if (state && state->isCoreMidiOut) {
        (void)winedxca_midi_command(DXCA_MIDI_ACT_OUT_CLOSE, state->coreMidiSlot, nullptr, 0u,
                                    nullptr);
      } else {
        (void)winedxca_midi_command(DXCA_MIDI_ACT_CLOSE, 0u, nullptr, 0u, nullptr);
      }
      if (state) {
        invokeMidiCallback(state, MOM_CLOSE, 0u, 0u);
        delete state;
      }
      return MMSYSERR_NOERROR;
    }

    case MODM_PREPARE: {
      auto* hdr = reinterpret_cast<MIDIHDR*>(dwParam1);
      if (!hdr) {
        return MMSYSERR_INVALPARAM;
      }
      hdr->dwFlags |= MHDR_PREPARED;
      return MMSYSERR_NOERROR;
    }

    case MODM_UNPREPARE: {
      auto* hdr = reinterpret_cast<MIDIHDR*>(dwParam1);
      if (!hdr) {
        return MMSYSERR_INVALPARAM;
      }
      hdr->dwFlags &= ~static_cast<DWORD>(MHDR_PREPARED);
      return MMSYSERR_NOERROR;
    }

    case MODM_DATA: {
      auto* state = reinterpret_cast<MidiOpenState*>(dwUser);
      const uint32_t msg = static_cast<uint32_t>(dwParam1);
      if (state && state->isCoreMidiOut) {
        const uint32_t packed = ((state->coreMidiSlot & 0xFFu) << 24u) | (msg & 0x00FFFFFFu);
        return winedxca_midi_command(DXCA_MIDI_ACT_OUT_SHORT_MSG, packed, nullptr, 0u, nullptr)
                   ? MMSYSERR_NOERROR
                   : MMSYSERR_ERROR;
      }
      return winedxca_midi_command(DXCA_MIDI_ACT_SHORT_MSG, msg, nullptr, 0u, nullptr)
                 ? MMSYSERR_NOERROR
                 : MMSYSERR_ERROR;
    }

    case MODM_LONGDATA: {
      auto* state = reinterpret_cast<MidiOpenState*>(dwUser);
      auto* hdr = reinterpret_cast<MIDIHDR*>(dwParam1);
      if (!hdr || !hdr->lpData || hdr->dwBufferLength == 0u) {
        return MMSYSERR_INVALPARAM;
      }
      if ((hdr->dwFlags & MHDR_PREPARED) == 0u) {
        return MIDIERR_UNPREPARED;
      }
      const bool ok = (state && state->isCoreMidiOut)
                          ? (winedxca_midi_command(DXCA_MIDI_ACT_OUT_SYSEX, state->coreMidiSlot,
                                                   hdr->lpData, hdr->dwBufferLength, nullptr) != 0)
                          : (winedxca_midi_command(DXCA_MIDI_ACT_SYSEX, 0u, hdr->lpData,
                                                   hdr->dwBufferLength, nullptr) != 0);
      if (!ok) {
        return MMSYSERR_ERROR;
      }
      hdr->dwFlags |= MHDR_DONE;
      invokeMidiCallback(state, MOM_DONE, reinterpret_cast<DWORD_PTR>(hdr), 0u);
      return MMSYSERR_NOERROR;
    }

    case MODM_RESET: {
      auto* state = reinterpret_cast<MidiOpenState*>(dwUser);
      if (state && state->isCoreMidiOut) {
        return winedxca_midi_command(DXCA_MIDI_ACT_OUT_RESET, state->coreMidiSlot, nullptr, 0u,
                                    nullptr)
                   ? MMSYSERR_NOERROR
                   : MMSYSERR_ERROR;
      }
      return winedxca_midi_command(DXCA_MIDI_ACT_RESET, 0u, nullptr, 0u, nullptr)
                 ? MMSYSERR_NOERROR
                 : MMSYSERR_ERROR;
    }

    case MODM_SETVOLUME: {
      auto* state = reinterpret_cast<MidiOpenState*>(dwUser);
      if (state && state->isCoreMidiOut) {
        return MMSYSERR_NOTSUPPORTED;
      }
      return winedxca_midi_command(DXCA_MIDI_ACT_SET_VOLUME, static_cast<uint32_t>(dwParam1),
                                   nullptr, 0u, nullptr)
                 ? MMSYSERR_NOERROR
                 : MMSYSERR_ERROR;
    }

    case MODM_GETVOLUME: {
      auto* state = reinterpret_cast<MidiOpenState*>(dwUser);
      if (state && state->isCoreMidiOut) {
        return MMSYSERR_NOTSUPPORTED;
      }
      if (!dwParam1) {
        return MMSYSERR_INVALPARAM;
      }
      uint32_t vol = 0xFFFFFFFFu;
      if (!winedxca_midi_command(DXCA_MIDI_ACT_GET_VOLUME, 0u, nullptr, 0u, &vol)) {
        return MMSYSERR_ERROR;
      }
      *reinterpret_cast<DWORD*>(dwParam1) = vol;
      return MMSYSERR_NOERROR;
    }

    default:
      return MMSYSERR_NOTSUPPORTED;
  }
}

}  // extern "C"
