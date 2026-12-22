#pragma once

#define WIN32_LEAN_AND_MEAN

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

namespace dxca::wasapi::detail {

inline constexpr uint32_t kWasapiVoiceBase = DXCA_WASAPI_VOICE_BASE;
inline constexpr uint32_t kWasapiVoiceCount = DXCA_WASAPI_VOICE_COUNT;
inline constexpr uint32_t kWasapiBufferBase = DXCA_WASAPI_BUFFER_BASE;
inline constexpr uint32_t kWasapiBufferCount = DXCA_WASAPI_BUFFER_COUNT;

inline constexpr GUID kSubformatPcm = {
    0x00000001u, 0x0000u, 0x0010u, {0x80u, 0x00u, 0x00u, 0xaau, 0x00u, 0x38u, 0x9bu, 0x71u}};
inline constexpr GUID kSubformatIeeeFloat = {
    0x00000003u, 0x0000u, 0x0010u, {0x80u, 0x00u, 0x00u, 0xaau, 0x00u, 0x38u, 0x9bu, 0x71u}};

inline constexpr uint32_t kDefaultMixRate = 48000u;
inline constexpr uint16_t kDefaultMixChannels = 2u;
inline constexpr REFERENCE_TIME kDefaultPeriodHns = 100000;  // 10 ms
inline constexpr REFERENCE_TIME kMinimumPeriodHns = 53333;   // ~5.33 ms
inline constexpr uint32_t kMaxEndpointCount = 8u;

// Shared helpers defined in mmdevapi.cpp
bool propKeyEqual(const PROPERTYKEY& a, const PROPERTYKEY& b) noexcept;
LPWSTR dupCoTaskWideString(const wchar_t* src);
void utf8ToWide(const char* src, wchar_t* dst, size_t dstChars);
void fillDefaultMixFormat(WAVEFORMATEXTENSIBLE* out) noexcept;
WAVEFORMATEX* allocMixFormatCoTask();
uint32_t defaultChannelMask(uint16_t channels) noexcept;
uint32_t mapPcmFormat(uint16_t channels, uint16_t bits, bool isFloat) noexcept;
bool parseClientWaveFormat(const WAVEFORMATEX* wfx,
                           WAVEFORMATEXTENSIBLE* outExt,
                           uint32_t* outDxcaFmt) noexcept;
uint64_t queryQpcInHns() noexcept;
bool stagePoolSlice(const void* srcBytes, uint32_t byteLength, uint32_t* outPoolOffset);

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

extern WasapiGlobalState gState;

void buildEndpointList(EDataFlow flowFilter, std::vector<EndpointDesc>& out);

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

// Cross-TU factories
HRESULT createAudioClientInstance(EDataFlow flow, REFIID iid, void** ppv);
HRESULT createAudioSessionManagerInstance(REFIID iid, void** ppv);
HRESULT createAudioEndpointVolumeInstance(EDataFlow flow, REFIID iid, void** ppv);
HRESULT createAudioMeterInformationInstance(EDataFlow flow, REFIID iid, void** ppv);
HRESULT createPolicyConfigInstance(REFIID iid, void** ppv);
HRESULT createSpatialAudioClientInstance(REFIID iid, void** ppv);
HRESULT createSpatialAudioMetadataClientInstance(REFIID iid, void** ppv);

}  // namespace dxca::wasapi::detail
