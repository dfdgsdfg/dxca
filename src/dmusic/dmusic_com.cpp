// SPDX-License-Identifier: LGPL-2.1-or-later
// @formal-binding: F-DMUS-1.1, F-DMUS-2.1 | lean: DxcaCore.AssetCodecs, DxcaCore.UpperStateMachines, DxcaCore.IdSpace, DxcaCore.PeripheralSemantics
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <objbase.h>
#include <oleauto.h>

#include "dmusic/dmusic_core.hpp"
#include "dxca/audio_c.h"
#include "dxca/generated/frontend_math.generated.hpp"
#include "dxca/id_space.h"
#include "dxca/protocol/com_lifecycle.hpp"
#include "dxca/shared_planes.h"
#include "pe_com_reg.hpp"
#include "winedxca_pe.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <new>
#include <string>
#include <vector>

namespace {

using namespace dxca::dmusic;

constexpr uint32_t kDmusVoiceBase = DXCA_DMUS_VOICE_BASE;
constexpr uint32_t kDmusBufferBase = DXCA_DMUS_BUFFER_BASE;

constexpr GUID kClsidDirectMusic = {
    0x636b9f10u, 0x0c7du, 0x11d1u, {0x95u, 0xb2u, 0x00u, 0x20u, 0xafu, 0xdcu, 0x74u, 0x21u}};
constexpr GUID kClsidDirectMusicCollection = {
    0x480ff4b0u, 0x28b2u, 0x11d1u, {0xbeu, 0xf7u, 0x00u, 0xc0u, 0x4fu, 0xbfu, 0x8fu, 0xefu}};
constexpr GUID kClsidDirectMusicSynth = {
    0x58c2b4d0u, 0x46e7u, 0x11d1u, {0x89u, 0xacu, 0x00u, 0xa0u, 0xc9u, 0x05u, 0x41u, 0x29u}};
constexpr GUID kClsidDirectMusicLoader = {
    0xd2ac2892u, 0xb39bu, 0x11d1u, {0x87u, 0x04u, 0x00u, 0x60u, 0x08u, 0x93u, 0xb1u, 0xbdu}};
constexpr GUID kClsidDirectMusicPerformance = {
    0xd2ac2881u, 0xb39bu, 0x11d1u, {0x87u, 0x04u, 0x00u, 0x60u, 0x08u, 0x93u, 0xb1u, 0xbdu}};
constexpr GUID kClsidDirectMusicSegment = {
    0xd2ac2882u, 0xb39bu, 0x11d1u, {0x87u, 0x04u, 0x00u, 0x60u, 0x08u, 0x93u, 0xb1u, 0xbdu}};
constexpr GUID kClsidDirectMusicBand = {
    0x79ba9e00u, 0xb6eeu, 0x11d1u, {0x86u, 0xbeu, 0x00u, 0xc0u, 0x4fu, 0xbfu, 0x8fu, 0xefu}};
constexpr GUID kClsidDirectMusicStyle = {
    0xd2ac288au, 0xb39bu, 0x11d1u, {0x87u, 0x04u, 0x00u, 0x60u, 0x08u, 0x93u, 0xb1u, 0xbdu}};
constexpr GUID kClsidDirectMusicChordMap = {
    0xd2ac288fu, 0xb39bu, 0x11d1u, {0x87u, 0x04u, 0x00u, 0x60u, 0x08u, 0x93u, 0xb1u, 0xbdu}};
constexpr GUID kClsidDirectMusicScript = {
    0x810b5013u, 0xe88du, 0x11d2u, {0x8bu, 0xc1u, 0x00u, 0x60u, 0x08u, 0x93u, 0xb1u, 0xb6u}};

constexpr GUID kIidIDirectMusic = {
    0x6536115au, 0x7b2du, 0x11d2u, {0xbau, 0x18u, 0x00u, 0x00u, 0xf8u, 0x75u, 0xacu, 0x12u}};
constexpr GUID kIidIDirectMusic2 = {
    0x6fc2cae1u, 0xbc78u, 0x11d2u, {0xafu, 0xa6u, 0x00u, 0xaau, 0x00u, 0x24u, 0xd8u, 0xb6u}};
constexpr GUID kIidIDirectMusicLoader = {
    0x2ffaaca2u, 0x5dcau, 0x11d2u, {0xafu, 0xa6u, 0x00u, 0xaau, 0x00u, 0x24u, 0xd8u, 0xb6u}};
constexpr GUID kIidIDirectMusicLoader8 = {
    0x19e7c08cu, 0x0a44u, 0x4e6au, {0xa1u, 0x16u, 0x59u, 0x5au, 0x7cu, 0xd5u, 0xdeu, 0x8cu}};
constexpr GUID kIidIDirectMusicSegment = {
    0xf96029a2u, 0x4282u, 0x11d2u, {0x87u, 0x17u, 0x00u, 0x60u, 0x08u, 0x93u, 0xb1u, 0xbdu}};
constexpr GUID kIidIDirectMusicSegment2 = {
    0xd38894d1u, 0xc052u, 0x11d2u, {0x87u, 0x2fu, 0x00u, 0x60u, 0x08u, 0x93u, 0xb1u, 0xbdu}};
constexpr GUID kIidIDirectMusicSegment8 = {
    0xc6784488u, 0x41a3u, 0x418fu, {0xaau, 0x15u, 0xb3u, 0x50u, 0x93u, 0xbau, 0x42u, 0xd4u}};
constexpr GUID kIidIDirectMusicSegmentState = {
    0xa3afdcc7u, 0xd3eeu, 0x11d1u, {0xbcu, 0x8du, 0x00u, 0xa0u, 0xc9u, 0x22u, 0xe6u, 0xebu}};
constexpr GUID kIidIDirectMusicSegmentState8 = {
    0xa50e4730u, 0x0ae4u, 0x48a7u, {0x98u, 0x39u, 0xbcu, 0x04u, 0xbfu, 0xe0u, 0x77u, 0x72u}};
constexpr GUID kIidIDirectMusicPerformance = {
    0x07d43d03u, 0x6523u, 0x11d2u, {0x87u, 0x1du, 0x00u, 0x60u, 0x08u, 0x93u, 0xb1u, 0xbdu}};
constexpr GUID kIidIDirectMusicPerformance2 = {
    0x6fc2cae0u, 0xbc78u, 0x11d2u, {0xafu, 0xa6u, 0x00u, 0xaau, 0x00u, 0x24u, 0xd8u, 0xb6u}};
constexpr GUID kIidIDirectMusicPerformance8 = {
    0x679c4137u, 0xc62eu, 0x4147u, {0xb2u, 0xb4u, 0x9du, 0x56u, 0x9au, 0xcbu, 0x25u, 0x4cu}};
constexpr GUID kIidIDirectMusicAudioPath = {
    0xc87631f5u, 0x23beu, 0x4986u, {0x88u, 0x36u, 0x05u, 0x83u, 0x2fu, 0xccu, 0x48u, 0xf9u}};
constexpr GUID kIidIDirectMusicCollection = {
    0xd2ac287cu, 0xb39bu, 0x11d1u, {0x87u, 0x04u, 0x00u, 0x60u, 0x08u, 0x93u, 0xb1u, 0xbdu}};
constexpr GUID kIidIDirectMusic8 = {
    0x2d3629f7u, 0x813du, 0x4939u, {0x85u, 0x08u, 0xf0u, 0x5cu, 0x6bu, 0x75u, 0xfdu, 0x97u}};
constexpr GUID kIidIDirectMusicSynth = {
    0x09823661u, 0x5c85u, 0x11d2u, {0xafu, 0xa6u, 0x00u, 0xaau, 0x00u, 0x24u, 0xd8u, 0xb6u}};
constexpr GUID kIidIDirectMusicSynth8 = {
    0x53cab625u, 0x2711u, 0x4c9fu, {0x9du, 0xe7u, 0x1bu, 0x7fu, 0x92u, 0x5fu, 0x6fu, 0xc8u}};
constexpr GUID kIidIDirectMusicObject = {
    0xd2ac28b5u, 0xb39bu, 0x11d1u, {0x87u, 0x04u, 0x00u, 0x60u, 0x08u, 0x93u, 0xb1u, 0xbdu}};
constexpr GUID kIidIDirectMusicBand = {
    0xd2ac28c0u, 0xb39bu, 0x11d1u, {0x87u, 0x04u, 0x00u, 0x60u, 0x08u, 0x93u, 0xb1u, 0xbdu}};
constexpr GUID kIidIDirectMusicStyle = {
    0xd2ac28bdu, 0xb39bu, 0x11d1u, {0x87u, 0x04u, 0x00u, 0x60u, 0x08u, 0x93u, 0xb1u, 0xbdu}};
constexpr GUID kIidIDirectMusicStyle8 = {
    0xfd24ad8au, 0xa260u, 0x453du, {0xbfu, 0x50u, 0x6fu, 0x93u, 0x84u, 0xf7u, 0x09u, 0x85u}};
constexpr GUID kIidIDirectMusicChordMap = {
    0xd2ac28beu, 0xb39bu, 0x11d1u, {0x87u, 0x04u, 0x00u, 0x60u, 0x08u, 0x93u, 0xb1u, 0xbdu}};
constexpr GUID kIidIDirectMusicScript = {
    0x2252373au, 0x5814u, 0x489bu, {0x82u, 0x09u, 0x31u, 0xfeu, 0xdeu, 0xbau, 0xf1u, 0x37u}};
constexpr GUID kGuidPerfMasterTempo = {
    0xd2ac28b0u, 0xb39bu, 0x11d1u, {0x87u, 0x04u, 0x00u, 0x60u, 0x08u, 0x93u, 0xb1u, 0xbdu}};
constexpr GUID kGuidPerfMasterVolume = {
    0xd2ac28b1u, 0xb39bu, 0x11d1u, {0x87u, 0x04u, 0x00u, 0x60u, 0x08u, 0x93u, 0xb1u, 0xbdu}};
constexpr GUID kGuidPerfAutoDownload = {
    0xfb09565bu, 0x3631u, 0x11d2u, {0xa2u, 0x05u, 0x00u, 0x00u, 0xf8u, 0x75u, 0xacu, 0x12u}};
constexpr HRESULT kDmusErrTypeUnsupported = static_cast<HRESULT>(0x88781023u);
constexpr HRESULT kDmusErrNotFound = static_cast<HRESULT>(0x88781192u);
constexpr GUID kGuidDefaultGmCollection = {
    0xf17e8673u, 0xc3b4u, 0x11d1u, {0x87u, 0x0bu, 0x00u, 0x60u, 0x08u, 0x93u, 0xb1u, 0xbdu}};
constexpr GUID kIidDsBuffer = {
    0x279afa85u, 0x4981u, 0x11ceu, {0xa5u, 0x21u, 0x00u, 0x20u, 0xafu, 0x0bu, 0xe5u, 0x60u}};
constexpr GUID kIidDsBuffer8 = {
    0x6825a449u, 0x7524u, 0x4d82u, {0x92u, 0x0fu, 0x50u, 0xe3u, 0x6au, 0xb3u, 0xabu, 0x1eu}};
constexpr GUID kIidDs3DBuffer = {
    0x279afa86u, 0x4981u, 0x11ceu, {0xa5u, 0x21u, 0x00u, 0x20u, 0xafu, 0x0bu, 0xe5u, 0x60u}};
constexpr GUID kIidDs3DListener = {
    0x279afa84u, 0x4981u, 0x11ceu, {0xa5u, 0x21u, 0x00u, 0x20u, 0xafu, 0x0bu, 0xe5u, 0x60u}};

constexpr DWORD kDmusObjObject = 1u << 0;
constexpr DWORD kDmusObjFilename = 1u << 4;
constexpr DWORD kDmusObjFullpath = 1u << 5;
constexpr DWORD kDmusObjMemory = 1u << 10;
constexpr DWORD kDmusObjStream = 1u << 11;
constexpr DWORD kDmusSegfSecondary = 0x00000080u;

HRESULT createDsoundObjectForPath(REFIID riid, void** ppv) {
  if (!ppv) return E_POINTER;
  *ppv = nullptr;
  const bool wantListener = IsEqualGUID(riid, kIidDs3DListener);
  const bool wantBuf = IsEqualGUID(riid, kIidDsBuffer) || IsEqualGUID(riid, kIidDsBuffer8) ||
                       IsEqualGUID(riid, kIidDs3DBuffer);
  if (!wantListener && !wantBuf) {
    return E_NOINTERFACE;
  }
  static std::atomic<HMODULE> sDsoundMod{nullptr};
  HMODULE dsMod = dxca::protocol::loadCachedSystemModule(sDsoundMod, L"dsound.dll");
  if (!dsMod) return E_NOINTERFACE;
  using FnDsCreate8 = HRESULT(WINAPI*)(LPCGUID, void**, IUnknown*);
  auto fn = reinterpret_cast<FnDsCreate8>(GetProcAddress(dsMod, "DirectSoundCreate8"));
  if (!fn) return E_NOINTERFACE;

  struct MinDs8 : public IUnknown {
    virtual HRESULT STDMETHODCALLTYPE CreateSoundBuffer(const void*, IUnknown**, IUnknown*) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetCaps(void*) = 0;
    virtual HRESULT STDMETHODCALLTYPE DuplicateSoundBuffer(IUnknown*, IUnknown**) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetCooperativeLevel(HWND, DWORD) = 0;
  };
  MinDs8* ds = nullptr;
  if (FAILED(fn(nullptr, reinterpret_cast<void**>(&ds), nullptr)) || !ds) {
    return E_NOINTERFACE;
  }
  (void)ds->SetCooperativeLevel(GetDesktopWindow(), 2u /*DSSCL_PRIORITY*/);
  struct MinWfx {
    uint16_t tag, ch;
    uint32_t rate, avgBytes;
    uint16_t align, bits, cbSize;
  } wfx{1u, 1u, 44100u, 88200u, 2u, 16u, 0u};
  struct MinDsDesc {
    uint32_t dwSize;
    uint32_t dwFlags;
    uint32_t dwBufferBytes;
    uint32_t dwReserved;
    void* lpwfxFormat;
    GUID guid3DAlgorithm;
  } desc{};
  desc.dwSize = sizeof(desc);
  if (wantListener) {
    desc.dwFlags = 0x00000001u | 0x00000010u;  // DSBCAPS_PRIMARYBUFFER | DSBCAPS_CTRL3D
  } else {
    desc.dwFlags = 0x00000010u | 0x00000080u | 0x00000020u;  // CTRL3D | CTRLVOLUME | CTRLFREQUENCY
    desc.dwBufferBytes = 4096u;
    desc.lpwfxFormat = &wfx;
  }
  IUnknown* buf = nullptr;
  HRESULT hr = ds->CreateSoundBuffer(&desc, &buf, nullptr);
  ds->Release();
  if (FAILED(hr) || !buf) {
    return E_NOINTERFACE;
  }
  hr = buf->QueryInterface(riid, ppv);
  buf->Release();
  return hr;
}

struct DmusObjectDesc {
  DWORD dwSize;
  DWORD dwValidData;
  GUID guidObject;
  GUID guidClass;
  FILETIME ftDate;
  uint64_t vVersion;
  wchar_t wszName[64];
  wchar_t wszCategory[64];
  wchar_t wszFileName[MAX_PATH];
  int64_t llMemLength;
  uint8_t* pbMemData;
  IStream* pStream;
};

HINSTANCE gModuleHandle = nullptr;
std::atomic<LONG> gActiveObjects{0};

struct IDirectMusicSegment8Com : public IUnknown {
  virtual HRESULT STDMETHODCALLTYPE GetLength(int32_t* pmtLength) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetLength(int32_t mtLength) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetRepeats(DWORD* pdwRepeats) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetRepeats(DWORD dwRepeats) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetDefaultResolution(DWORD* pdwResolution) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetDefaultResolution(DWORD dwResolution) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetTrack(REFGUID, DWORD, DWORD, void**) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetTrackGroup(IUnknown*, DWORD*) = 0;
  virtual HRESULT STDMETHODCALLTYPE InsertTrack(IUnknown*, DWORD) = 0;
  virtual HRESULT STDMETHODCALLTYPE RemoveTrack(IUnknown*) = 0;
  virtual HRESULT STDMETHODCALLTYPE InitPlay(IUnknown**, IUnknown*, DWORD) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetGraph(IUnknown**) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetGraph(IUnknown*) = 0;
  virtual HRESULT STDMETHODCALLTYPE AddNotificationType(REFGUID) = 0;
  virtual HRESULT STDMETHODCALLTYPE RemoveNotificationType(REFGUID) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetParam(REFGUID, DWORD, DWORD, int32_t, int32_t*, void*) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetParam(REFGUID, DWORD, DWORD, int32_t, void*) = 0;
  virtual HRESULT STDMETHODCALLTYPE Clone(int32_t, int32_t, IDirectMusicSegment8Com**) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetStartPoint(int32_t) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetStartPoint(int32_t*) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetLoopPoints(int32_t, int32_t) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetLoopPoints(int32_t*, int32_t*) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetPChannelsUsed(DWORD, DWORD*) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetTrackConfig(REFGUID, DWORD, DWORD, DWORD, DWORD) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetAudioPathConfig(IUnknown**) = 0;
  virtual HRESULT STDMETHODCALLTYPE Compose(int32_t, IUnknown*, IUnknown*, IUnknown**) = 0;
  virtual HRESULT STDMETHODCALLTYPE Download(IUnknown* pAudioPath) = 0;
  virtual HRESULT STDMETHODCALLTYPE Unload(IUnknown* pAudioPath) = 0;
};

struct IDirectMusicSegmentState8Com : public IUnknown {
  virtual HRESULT STDMETHODCALLTYPE GetRepeats(DWORD* pdwRepeats) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetSegment(IDirectMusicSegment8Com** ppSegment) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetStartTime(int32_t* pmtStart) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetSeek(int32_t* pmtSeek) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetStartPoint(int32_t* pmtStart) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetTrackConfig(REFGUID, DWORD, DWORD, DWORD, DWORD) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetObjectInPath(
      DWORD, DWORD, DWORD, REFGUID, DWORD, REFIID, void**) = 0;
};

struct IDirectMusicAudioPath8Com : public IUnknown {
  virtual HRESULT STDMETHODCALLTYPE GetObjectInPath(
      DWORD, DWORD, DWORD, REFGUID, DWORD, REFIID, void**) = 0;
  virtual HRESULT STDMETHODCALLTYPE Activate(BOOL fActivate) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetVolume(LONG lVolume, DWORD dwDuration) = 0;
  virtual HRESULT STDMETHODCALLTYPE ConvertPChannel(DWORD, DWORD*) = 0;
};

struct IDirectMusicLoader8Com : public IUnknown {
  virtual HRESULT STDMETHODCALLTYPE GetObject(DmusObjectDesc* pDesc,
                                              REFIID riid,
                                              void** ppv) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetObject(DmusObjectDesc*) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetSearchDirectory(REFGUID, const wchar_t* pwzPath, BOOL) = 0;
  virtual HRESULT STDMETHODCALLTYPE ScanDirectory(REFGUID, const wchar_t*, const wchar_t*) = 0;
  virtual HRESULT STDMETHODCALLTYPE CacheObject(IUnknown*) = 0;
  virtual HRESULT STDMETHODCALLTYPE ReleaseObject(IUnknown*) = 0;
  virtual HRESULT STDMETHODCALLTYPE ClearCache(REFGUID) = 0;
  virtual HRESULT STDMETHODCALLTYPE EnableCache(REFGUID, BOOL) = 0;
  virtual HRESULT STDMETHODCALLTYPE EnumObject(REFGUID, DWORD, DmusObjectDesc*) = 0;
  virtual void STDMETHODCALLTYPE CollectGarbage() = 0;
  virtual HRESULT STDMETHODCALLTYPE ReleaseObjectByUnknown(IUnknown*) = 0;
  virtual HRESULT STDMETHODCALLTYPE LoadObjectFromFile(
      REFGUID rguidClassID, REFIID iidInterfaceID, const wchar_t* pwzFilePath, void** ppObject) = 0;
};

struct IDirectMusicPerformance8Com : public IUnknown {
  virtual HRESULT STDMETHODCALLTYPE Init(void** ppDirectMusic, void*, HWND hWnd) = 0;
  virtual HRESULT STDMETHODCALLTYPE PlaySegment(
      IDirectMusicSegment8Com* pSegment, DWORD dwFlags, int64_t i64StartTime,
      IDirectMusicSegmentState8Com** ppSegmentState) = 0;
  virtual HRESULT STDMETHODCALLTYPE Stop(
      IDirectMusicSegment8Com* pSegment, IDirectMusicSegmentState8Com* pSegState, int32_t mtTime,
      DWORD dwFlags) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetSegmentState(
      IDirectMusicSegmentState8Com**, int32_t) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetPrepareTime(DWORD) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetPrepareTime(DWORD*) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetBumperLength(DWORD) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetBumperLength(DWORD*) = 0;
  virtual HRESULT STDMETHODCALLTYPE SendPMsg(void*) = 0;
  virtual HRESULT STDMETHODCALLTYPE MusicToReferenceTime(int32_t mtTime, int64_t* prtTime) = 0;
  virtual HRESULT STDMETHODCALLTYPE ReferenceToMusicTime(int64_t rtTime, int32_t* pmtTime) = 0;
  virtual HRESULT STDMETHODCALLTYPE IsPlaying(
      IDirectMusicSegment8Com* pSegment, IDirectMusicSegmentState8Com* pSegState) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetTime(int64_t* prtNow, int32_t* pmtNow) = 0;
  virtual HRESULT STDMETHODCALLTYPE AllocPMsg(ULONG, void**) = 0;
  virtual HRESULT STDMETHODCALLTYPE FreePMsg(void*) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetGraph(IUnknown**) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetGraph(IUnknown*) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetNotificationHandle(HANDLE, int64_t) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetNotificationPMsg(void**) = 0;
  virtual HRESULT STDMETHODCALLTYPE AddNotificationType(REFGUID) = 0;
  virtual HRESULT STDMETHODCALLTYPE RemoveNotificationType(REFGUID) = 0;
  virtual HRESULT STDMETHODCALLTYPE AddPort(IUnknown*) = 0;
  virtual HRESULT STDMETHODCALLTYPE RemovePort(IUnknown*) = 0;
  virtual HRESULT STDMETHODCALLTYPE AssignPChannelBlock(DWORD, IUnknown*, DWORD) = 0;
  virtual HRESULT STDMETHODCALLTYPE AssignPChannel(DWORD, IUnknown*, DWORD, DWORD) = 0;
  virtual HRESULT STDMETHODCALLTYPE PChannelInfo(DWORD, IUnknown**, DWORD*, DWORD*) = 0;
  virtual HRESULT STDMETHODCALLTYPE DownloadInstrument(
      IUnknown* pInst, DWORD dwPChannel, IUnknown** ppDownInst, void* pNoteRanges,
      DWORD dwNumNoteRanges, IUnknown** ppPort, DWORD* pdwGroup, DWORD* pdwMChannel) = 0;
  virtual HRESULT STDMETHODCALLTYPE Invalidate(int32_t, DWORD) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetParam(REFGUID, DWORD, DWORD, int32_t, int32_t*, void*) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetParam(REFGUID, DWORD, DWORD, int32_t, void*) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetGlobalParam(REFGUID, void* pParam, DWORD dwSize) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetGlobalParam(REFGUID, const void* pParam, DWORD dwSize) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetLatencyTime(int64_t* prtTime) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetQueueTime(int64_t* prtTime) = 0;
  virtual HRESULT STDMETHODCALLTYPE AdjustTime(int64_t) = 0;
  virtual HRESULT STDMETHODCALLTYPE CloseDown() = 0;
  virtual HRESULT STDMETHODCALLTYPE GetResolvedTime(int64_t, int64_t*, DWORD) = 0;
  virtual HRESULT STDMETHODCALLTYPE MIDIToMusic(BYTE, void*, BYTE, WORD, int32_t*) = 0;
  virtual HRESULT STDMETHODCALLTYPE MusicToMIDI(int32_t, void*, BYTE, BYTE, BYTE*) = 0;
  virtual HRESULT STDMETHODCALLTYPE TimeToRhythm(int32_t, void*, WORD*, BYTE*, BYTE*, short*) = 0;
  virtual HRESULT STDMETHODCALLTYPE RhythmToTime(WORD, BYTE, BYTE, short, void*, int32_t*) = 0;
  // IDirectMusicPerformance8 additions:
  virtual HRESULT STDMETHODCALLTYPE InitAudio(
      void** ppDirectMusic, void** ppDirectSound, HWND hWnd, DWORD dwDefaultPathType,
      DWORD dwPChannelCount, DWORD dwFlags, void* pParams) = 0;
  virtual HRESULT STDMETHODCALLTYPE PlaySegmentEx(
      IUnknown* pSource, const wchar_t*, IUnknown*, DWORD dwFlags, int64_t i64StartTime,
      IDirectMusicSegmentState8Com** ppSegmentState, IUnknown* pFrom, IUnknown* pAudioPath) = 0;
  virtual HRESULT STDMETHODCALLTYPE StopEx(
      IUnknown* pObjectToStop, int64_t i64StopTime, DWORD dwFlags) = 0;
  virtual HRESULT STDMETHODCALLTYPE ClonePMsg(void*, void**) = 0;
  virtual HRESULT STDMETHODCALLTYPE CreateAudioPath(IUnknown*, BOOL, IDirectMusicAudioPath8Com**) = 0;
  virtual HRESULT STDMETHODCALLTYPE CreateStandardAudioPath(
      DWORD dwType, DWORD dwPChannelCount, BOOL fActivate,
      IDirectMusicAudioPath8Com** ppNewPath) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetDefaultAudioPath(IDirectMusicAudioPath8Com* pPath) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetDefaultAudioPath(IDirectMusicAudioPath8Com** ppPath) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetParamEx(
      REFGUID, DWORD, DWORD, DWORD, void*, int32_t*, void*) = 0;
};

struct IDirectMusicCollection8Com : public IUnknown {
  virtual HRESULT STDMETHODCALLTYPE GetInstrument(DWORD, IUnknown**) = 0;
  virtual HRESULT STDMETHODCALLTYPE EnumInstrument(DWORD, DWORD*, wchar_t*, DWORD) = 0;
};

struct IDirectMusic8Com : public IUnknown {
  virtual HRESULT STDMETHODCALLTYPE EnumPort(DWORD, void*) = 0;
  virtual HRESULT STDMETHODCALLTYPE CreateMusicBuffer(void*, IUnknown**, IUnknown*) = 0;
  virtual HRESULT STDMETHODCALLTYPE CreatePort(REFGUID, void*, IUnknown**, IUnknown*) = 0;
  virtual HRESULT STDMETHODCALLTYPE EnumMasterClock(DWORD, void*) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetMasterClock(GUID*, IUnknown**) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetMasterClock(REFGUID) = 0;
  virtual HRESULT STDMETHODCALLTYPE Activate(BOOL) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetDefaultPort(GUID*) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetDirectSound(IUnknown*, HWND) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetExternalMasterClock(IUnknown*) = 0;
};

class DxcaSegment final : public IDirectMusicSegment8Com {
 public:
  explicit DxcaSegment(DmusSegmentData data) : data_(std::move(data)) {
    gActiveObjects.fetch_add(1, std::memory_order_relaxed);
  }
  ~DxcaSegment() { gActiveObjects.fetch_sub(1, std::memory_order_relaxed); }

  const DmusSegmentData& data() const noexcept { return data_; }
  uint32_t repeats() const noexcept { return data_.repeats; }

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, kIidIDirectMusicSegment) ||
        IsEqualGUID(riid, kIidIDirectMusicSegment2) ||
        IsEqualGUID(riid, kIidIDirectMusicSegment8)) {
      *ppv = static_cast<IDirectMusicSegment8Com*>(this);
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

  HRESULT STDMETHODCALLTYPE GetLength(int32_t* pmtLength) override {
    if (!pmtLength) return E_POINTER;
    *pmtLength = static_cast<int32_t>(data_.lengthMusicTime);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE SetLength(int32_t mtLength) override {
    data_.lengthMusicTime = std::max<int32_t>(0, mtLength);
    data_.durationUs = musicTimeToMicros(data_.lengthMusicTime, data_.defaultTempoBpm);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetRepeats(DWORD* pdwRepeats) override {
    if (!pdwRepeats) return E_POINTER;
    *pdwRepeats = data_.repeats;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE SetRepeats(DWORD dwRepeats) override {
    data_.repeats = dwRepeats;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetDefaultResolution(DWORD* p) override {
    if (p) *p = 0u;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE SetDefaultResolution(DWORD) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE GetTrack(REFGUID, DWORD, DWORD, void** pp) override {
    if (pp) *pp = nullptr;
    return E_NOINTERFACE;
  }
  HRESULT STDMETHODCALLTYPE GetTrackGroup(IUnknown*, DWORD*) override { return E_NOTIMPL; }
  HRESULT STDMETHODCALLTYPE InsertTrack(IUnknown*, DWORD) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE RemoveTrack(IUnknown*) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE InitPlay(IUnknown**, IUnknown*, DWORD) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE GetGraph(IUnknown** pp) override {
    if (pp) *pp = nullptr;
    return E_NOINTERFACE;
  }
  HRESULT STDMETHODCALLTYPE SetGraph(IUnknown*) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE AddNotificationType(REFGUID) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE RemoveNotificationType(REFGUID) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE GetParam(REFGUID, DWORD, DWORD, int32_t, int32_t*, void*) override {
    return kDmusErrNotFound;
  }
  HRESULT STDMETHODCALLTYPE SetParam(REFGUID, DWORD, DWORD, int32_t, void*) override {
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE Clone(int32_t, int32_t, IDirectMusicSegment8Com** pp) override {
    if (!pp) return E_POINTER;
    *pp = new (std::nothrow) DxcaSegment(data_);
    return *pp ? S_OK : E_OUTOFMEMORY;
  }
  HRESULT STDMETHODCALLTYPE SetStartPoint(int32_t) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE GetStartPoint(int32_t* p) override {
    if (p) *p = 0;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE SetLoopPoints(int32_t, int32_t) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE GetLoopPoints(int32_t* a, int32_t* b) override {
    if (a) *a = 0;
    if (b) *b = static_cast<int32_t>(data_.lengthMusicTime);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE SetPChannelsUsed(DWORD, DWORD*) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE SetTrackConfig(REFGUID, DWORD, DWORD, DWORD, DWORD) override {
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetAudioPathConfig(IUnknown** pp) override {
    if (pp) *pp = nullptr;
    return E_NOINTERFACE;
  }
  HRESULT STDMETHODCALLTYPE Compose(int32_t, IUnknown*, IUnknown*, IUnknown** pp) override {
    if (pp) *pp = nullptr;
    return E_NOTIMPL;
  }
  HRESULT STDMETHODCALLTYPE Download(IUnknown*) override {
    if (!data_.dlsBytes.empty()) {
      (void)winedxca_midi_command(DXCA_MIDI_ACT_LOAD_BANK, 0u, data_.dlsBytes.data(),
                                  static_cast<uint32_t>(data_.dlsBytes.size()), nullptr);
    }
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE Unload(IUnknown*) override { return S_OK; }

 private:
  LONG refCount_ = 1;
  DmusSegmentData data_{};
};

class DxcaSegmentState final : public IDirectMusicSegmentState8Com {
 public:
  explicit DxcaSegmentState(DxcaSegment* seg) : segment_(seg) {
    if (segment_) segment_->AddRef();
    gActiveObjects.fetch_add(1, std::memory_order_relaxed);
  }
  ~DxcaSegmentState() {
    if (segment_) segment_->Release();
    gActiveObjects.fetch_sub(1, std::memory_order_relaxed);
  }

  void setPlaying(bool v) noexcept { playing_.store(v, std::memory_order_release); }
  bool isPlaying() const noexcept { return playing_.load(std::memory_order_acquire); }
  DxcaSegment* segment() const noexcept { return segment_; }

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, kIidIDirectMusicSegmentState) ||
        IsEqualGUID(riid, kIidIDirectMusicSegmentState8)) {
      *ppv = static_cast<IDirectMusicSegmentState8Com*>(this);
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

  HRESULT STDMETHODCALLTYPE GetRepeats(DWORD* pdwRepeats) override {
    return segment_ ? segment_->GetRepeats(pdwRepeats) : E_FAIL;
  }
  HRESULT STDMETHODCALLTYPE GetSegment(IDirectMusicSegment8Com** ppSegment) override {
    if (!ppSegment) return E_POINTER;
    *ppSegment = segment_;
    if (segment_) segment_->AddRef();
    return segment_ ? S_OK : E_FAIL;
  }
  HRESULT STDMETHODCALLTYPE GetStartTime(int32_t* p) override {
    if (p) *p = 0;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetSeek(int32_t* p) override {
    if (p) *p = 0;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetStartPoint(int32_t* p) override {
    if (p) *p = 0;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE SetTrackConfig(REFGUID, DWORD, DWORD, DWORD, DWORD) override {
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetObjectInPath(
      DWORD, DWORD, DWORD, REFGUID, DWORD, REFIID riid, void** pp) override {
    return createDsoundObjectForPath(riid, pp);
  }

  void setVoiceSlot(uint32_t voiceId, uint32_t bufferId) noexcept {
    voiceId_ = voiceId;
    bufferId_ = bufferId;
  }
  uint32_t voiceId() const noexcept { return voiceId_; }
  uint32_t bufferId() const noexcept { return bufferId_; }

 private:
  LONG refCount_ = 1;
  DxcaSegment* segment_ = nullptr;
  std::atomic<bool> playing_{true};
  uint32_t voiceId_ = 0u;
  uint32_t bufferId_ = 0u;
};

class DxcaAudioPath final : public IDirectMusicAudioPath8Com {
 public:
  DxcaAudioPath() { gActiveObjects.fetch_add(1, std::memory_order_relaxed); }
  ~DxcaAudioPath() { gActiveObjects.fetch_sub(1, std::memory_order_relaxed); }

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, kIidIDirectMusicAudioPath)) {
      *ppv = static_cast<IDirectMusicAudioPath8Com*>(this);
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

  HRESULT STDMETHODCALLTYPE GetObjectInPath(
      DWORD, DWORD, DWORD, REFGUID, DWORD, REFIID riid, void** pp) override {
    return createDsoundObjectForPath(riid, pp);
  }
  HRESULT STDMETHODCALLTYPE Activate(BOOL fActivate) override {
    active_ = (fActivate != FALSE);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE SetVolume(LONG lVolume, DWORD) override {
    volumeMb_ = lVolume;
    (void)winedxca_midi_command(DXCA_MIDI_ACT_SET_VOLUME, dmusAttenuationMbToWinmmVol(lVolume),
                                nullptr, 0u, nullptr);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE ConvertPChannel(DWORD inCh, DWORD* outCh) override {
    if (!outCh) return E_POINTER;
    *outCh = inCh;
    return S_OK;
  }

 private:
  LONG refCount_ = 1;
  bool active_ = true;
  LONG volumeMb_ = 0;
};

class DxcaCollection final : public IDirectMusicCollection8Com {
 public:
  explicit DxcaCollection(std::vector<uint8_t> dlsBytes) : dlsBytes_(std::move(dlsBytes)) {
    gActiveObjects.fetch_add(1, std::memory_order_relaxed);
    if (!dlsBytes_.empty()) {
      (void)winedxca_midi_command(DXCA_MIDI_ACT_LOAD_BANK, 0u, dlsBytes_.data(),
                                  static_cast<uint32_t>(dlsBytes_.size()), nullptr);
    }
  }
  ~DxcaCollection() { gActiveObjects.fetch_sub(1, std::memory_order_relaxed); }

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, kIidIDirectMusicCollection)) {
      *ppv = static_cast<IDirectMusicCollection8Com*>(this);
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
  HRESULT STDMETHODCALLTYPE GetInstrument(DWORD, IUnknown** pp) override {
    if (pp) *pp = nullptr;
    return E_NOTIMPL;
  }
  HRESULT STDMETHODCALLTYPE EnumInstrument(DWORD, DWORD*, wchar_t*, DWORD) override {
    return S_FALSE;
  }

 private:
  LONG refCount_ = 1;
  std::vector<uint8_t> dlsBytes_{};
};

class DxcaDirectMusic8 final : public IDirectMusic8Com {
 public:
  DxcaDirectMusic8() { gActiveObjects.fetch_add(1, std::memory_order_relaxed); }
  ~DxcaDirectMusic8() { gActiveObjects.fetch_sub(1, std::memory_order_relaxed); }

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, kIidIDirectMusic) ||
        IsEqualGUID(riid, kIidIDirectMusic2) || IsEqualGUID(riid, kIidIDirectMusic8) ||
        IsEqualGUID(riid, kClsidDirectMusic)) {
      *ppv = static_cast<IDirectMusic8Com*>(this);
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
  HRESULT STDMETHODCALLTYPE EnumPort(DWORD, void*) override { return S_FALSE; }
  HRESULT STDMETHODCALLTYPE CreateMusicBuffer(void*, IUnknown** pp, IUnknown*) override {
    if (pp) *pp = nullptr;
    return E_NOTIMPL;
  }
  HRESULT STDMETHODCALLTYPE CreatePort(REFGUID, void*, IUnknown** pp, IUnknown*) override {
    if (pp) *pp = nullptr;
    return E_NOTIMPL;
  }
  HRESULT STDMETHODCALLTYPE EnumMasterClock(DWORD, void*) override { return S_FALSE; }
  HRESULT STDMETHODCALLTYPE GetMasterClock(GUID* g, IUnknown** pp) override {
    if (g) *g = GUID{};
    if (pp) {
      *pp = nullptr;
      return E_NOTIMPL;
    }
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE SetMasterClock(REFGUID) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE Activate(BOOL) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE GetDefaultPort(GUID* g) override {
    if (g) *g = kClsidDirectMusicSynth;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE SetDirectSound(IUnknown*, HWND) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE SetExternalMasterClock(IUnknown*) override { return S_OK; }

 private:
  LONG refCount_ = 1;
};

class DxcaLoader final : public IDirectMusicLoader8Com {
 public:
  DxcaLoader() { gActiveObjects.fetch_add(1, std::memory_order_relaxed); }
  ~DxcaLoader() { gActiveObjects.fetch_sub(1, std::memory_order_relaxed); }

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, kIidIDirectMusicLoader) ||
        IsEqualGUID(riid, kIidIDirectMusicLoader8)) {
      *ppv = static_cast<IDirectMusicLoader8Com*>(this);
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

  HRESULT STDMETHODCALLTYPE GetObject(DmusObjectDesc* pDesc, REFIID riid, void** ppv) override {
    if (!pDesc || !ppv) return E_POINTER;
    *ppv = nullptr;
    if (!dxca::generated::frontend_math::validateDsStructSize(
            pDesc->dwSize, static_cast<uint32_t>(sizeof(DmusObjectDesc)))) {
      return E_INVALIDARG;
    }

    if ((pDesc->dwValidData & kDmusObjObject) != 0u &&
        IsEqualGUID(pDesc->guidObject, kGuidDefaultGmCollection)) {
      auto* col = new (std::nothrow) DxcaCollection({});
      if (!col) return E_OUTOFMEMORY;
      const HRESULT hr = col->QueryInterface(riid, ppv);
      col->Release();
      return hr;
    }

    std::vector<uint8_t> bytes;
    if ((pDesc->dwValidData & kDmusObjMemory) != 0u && pDesc->pbMemData && pDesc->llMemLength > 0) {
      const size_t sz = static_cast<size_t>(std::min<int64_t>(pDesc->llMemLength, 64LL * 1024 * 1024));
      bytes.assign(pDesc->pbMemData, pDesc->pbMemData + sz);
    } else if ((pDesc->dwValidData & kDmusObjStream) != 0u && pDesc->pStream != nullptr) {
      uint8_t chunk[8192];
      while (bytes.size() < 64u * 1024u * 1024u) {
        ULONG got = 0u;
        const HRESULT rhr = pDesc->pStream->Read(chunk, sizeof(chunk), &got);
        if (got > 0u) {
          bytes.insert(bytes.end(), chunk, chunk + got);
        }
        if (FAILED(rhr) || got == 0u) break;
      }
      if (bytes.empty()) {
        return E_FAIL;
      }
    } else if ((pDesc->dwValidData & (kDmusObjFilename | kDmusObjFullpath)) != 0u &&
               pDesc->wszFileName[0] != L'\0') {
      if (!readFileBytes(pDesc->wszFileName, bytes)) {
        return E_FAIL;
      }
    } else {
      return E_INVALIDARG;
    }

    DmusSegmentData parsed{};
    if (!parseSegmentContent(bytes, parsed)) {
      return E_FAIL;
    }
    if (parsed.kind == SegmentKind::RiffDls &&
        (IsEqualGUID(riid, kIidIDirectMusicCollection) ||
         IsEqualGUID(pDesc->guidClass, kClsidDirectMusicCollection))) {
      auto* col = new (std::nothrow) DxcaCollection(std::move(parsed.dlsBytes));
      if (!col) return E_OUTOFMEMORY;
      const HRESULT hr = col->QueryInterface(riid, ppv);
      col->Release();
      return hr;
    }

    auto* seg = new (std::nothrow) DxcaSegment(std::move(parsed));
    if (!seg) return E_OUTOFMEMORY;
    const HRESULT hr = seg->QueryInterface(riid, ppv);
    seg->Release();
    return hr;
  }
  HRESULT STDMETHODCALLTYPE SetObject(DmusObjectDesc*) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE SetSearchDirectory(REFGUID, const wchar_t* pwzPath, BOOL) override {
    searchDir_ = pwzPath ? pwzPath : L"";
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE ScanDirectory(REFGUID, const wchar_t*, const wchar_t*) override {
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE CacheObject(IUnknown*) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE ReleaseObject(IUnknown*) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE ClearCache(REFGUID) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE EnableCache(REFGUID, BOOL) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE EnumObject(REFGUID, DWORD, DmusObjectDesc*) override {
    return S_FALSE;
  }
  void STDMETHODCALLTYPE CollectGarbage() override {}
  HRESULT STDMETHODCALLTYPE ReleaseObjectByUnknown(IUnknown*) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE LoadObjectFromFile(
      REFGUID rguidClassID, REFIID iidInterfaceID, const wchar_t* pwzFilePath, void** ppObject) override {
    if (!pwzFilePath || !ppObject) return E_INVALIDARG;
    DmusObjectDesc desc{};
    desc.dwSize = sizeof(desc);
    desc.dwValidData = kDmusObjFilename;
    desc.guidClass = rguidClassID;
    wcsncpy(desc.wszFileName, pwzFilePath, MAX_PATH - 1u);
    return GetObject(&desc, iidInterfaceID, ppObject);
  }

 private:
  bool readFileBytes(const wchar_t* filePath, std::vector<uint8_t>& out) const {
    std::wstring candidate = filePath;
    HANDLE hFile = CreateFileW(candidate.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                               OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hFile == INVALID_HANDLE_VALUE && !searchDir_.empty()) {
      candidate = searchDir_ + L"\\" + filePath;
      hFile = CreateFileW(candidate.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                          FILE_ATTRIBUTE_NORMAL, nullptr);
    }
    if (hFile == INVALID_HANDLE_VALUE) {
      return false;
    }
    LARGE_INTEGER sz{};
    if (!GetFileSizeEx(hFile, &sz) || sz.QuadPart <= 0 || sz.QuadPart > 64LL * 1024 * 1024) {
      CloseHandle(hFile);
      return false;
    }
    out.resize(static_cast<size_t>(sz.QuadPart));
    DWORD got = 0u;
    const BOOL ok = ReadFile(hFile, out.data(), static_cast<DWORD>(out.size()), &got, nullptr);
    CloseHandle(hFile);
    return ok && got == out.size();
  }

  LONG refCount_ = 1;
  std::wstring searchDir_{};
};

class DxcaPerformance final : public IDirectMusicPerformance8Com {
 public:
  DxcaPerformance() {
    InitializeCriticalSection(&cs_);
    defaultPath_ = new (std::nothrow) DxcaAudioPath();
    gActiveObjects.fetch_add(1, std::memory_order_relaxed);
  }
  ~DxcaPerformance() {
    CloseDown();
    if (defaultPath_) defaultPath_->Release();
    DeleteCriticalSection(&cs_);
    gActiveObjects.fetch_sub(1, std::memory_order_relaxed);
  }

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, kIidIDirectMusicPerformance) ||
        IsEqualGUID(riid, kIidIDirectMusicPerformance2) ||
        IsEqualGUID(riid, kIidIDirectMusicPerformance8)) {
      *ppv = static_cast<IDirectMusicPerformance8Com*>(this);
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

  HRESULT STDMETHODCALLTYPE Init(void** ppDirectMusic, void*, HWND) override {
    EnterCriticalSection(&cs_);
    if (!initialized_) {
      (void)winedxca_midi_command(DXCA_MIDI_ACT_OPEN, 0u, nullptr, 0u, nullptr);
      sessionOpen_ = (winedxca_session_open() != 0);
      initialized_ = true;
    }
    LeaveCriticalSection(&cs_);
    if (ppDirectMusic && *ppDirectMusic == nullptr) {
      auto* dm = new (std::nothrow) DxcaDirectMusic8();
      *ppDirectMusic = dm;
    }
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE InitAudio(
      void** ppDirectMusic, void** ppDirectSound, HWND hWnd, DWORD, DWORD, DWORD, void*) override {
    if (ppDirectSound && *ppDirectSound == nullptr) {
      static std::atomic<HMODULE> sDsoundMod{nullptr};
      HMODULE dsMod = dxca::protocol::loadCachedSystemModule(sDsoundMod, L"dsound.dll");
      if (dsMod) {
        using FnDsCreate8 = HRESULT(WINAPI*)(LPCGUID, void**, IUnknown*);
        auto fn = reinterpret_cast<FnDsCreate8>(GetProcAddress(dsMod, "DirectSoundCreate8"));
        if (fn) {
          void* dsObj = nullptr;
          if (SUCCEEDED(fn(nullptr, &dsObj, nullptr)) && dsObj) {
            struct MinDsCoop : public IUnknown {
              virtual HRESULT STDMETHODCALLTYPE CreateSoundBuffer(const void*, IUnknown**, IUnknown*) = 0;
              virtual HRESULT STDMETHODCALLTYPE GetCaps(void*) = 0;
              virtual HRESULT STDMETHODCALLTYPE DuplicateSoundBuffer(IUnknown*, IUnknown**) = 0;
              virtual HRESULT STDMETHODCALLTYPE SetCooperativeLevel(HWND, DWORD) = 0;
            };
            (void)static_cast<MinDsCoop*>(dsObj)->SetCooperativeLevel(
                hWnd ? hWnd : GetDesktopWindow(), 2u /*DSSCL_PRIORITY*/);
            *ppDirectSound = dsObj;
          }
        }
      }
    }
    return Init(ppDirectMusic, nullptr, hWnd);
  }

  HRESULT STDMETHODCALLTYPE PlaySegment(IDirectMusicSegment8Com* pSegment,
                                        DWORD dwFlags,
                                        int64_t,
                                        IDirectMusicSegmentState8Com** ppSegmentState) override {
    if (!pSegment) return E_INVALIDARG;
    auto* seg = static_cast<DxcaSegment*>(pSegment);
    (void)Init(nullptr, nullptr, nullptr);
    const bool isSecondary = (dwFlags & kDmusSegfSecondary) != 0u;
    const DmusSegmentData& data = seg->data();
    auto* state = new (std::nothrow) DxcaSegmentState(seg);
    if (!state) return E_OUTOFMEMORY;

    if (data.kind == SegmentKind::RiffWave && !data.wavePcmBytes.empty() && sessionOpen_) {
      uint32_t fmt = (data.waveChannels >= 2u) ? DXCA_FMT_STEREO16 : DXCA_FMT_MONO16;
      if (data.waveBitsPerSample == 8u) {
        fmt = (data.waveChannels >= 2u) ? DXCA_FMT_STEREO8 : DXCA_FMT_MONO8;
      }
      uint32_t slot = 0u;
      if (isSecondary && DXCA_DMUS_VOICE_COUNT > 1u) {
        EnterCriticalSection(&cs_);
        reapFinishedSecondaryLocked();
        slot = 1u + (nextSecondarySlot_++ % (DXCA_DMUS_VOICE_COUNT - 1u));
        LeaveCriticalSection(&cs_);
      } else {
        stopSequencerThread();
      }
      const uint32_t vid = kDmusVoiceBase + slot;
      const uint32_t bid = kDmusBufferBase + slot;
      state->setVoiceSlot(vid, bid);
      winedxca_submit_packet(DXCA_CMD_VOICE_CREATE, vid, nullptr, 0u, 1, nullptr);
      (void)winedxca_upload_buffer_sync(bid, fmt, data.waveSampleRate, data.wavePcmBytes.data(),
                                        static_cast<uint32_t>(data.wavePcmBytes.size()));
      DxcaCmdVoiceBufferPayload vb{bid, 0u};
      winedxca_submit_packet(DXCA_CMD_VOICE_SET_BUFFER, vid, &vb, sizeof(vb), 0, nullptr);
      DxcaCmdVoiceParamsPayload vp{};
      vp.gain = masterVolLinear_;
      vp.pitch = 1.0f;
      vp.looping = (data.repeats == kDmusRepeatInfinite) ? 1u : 0u;
      vp.sourceRelative = 1u;
      vp.paramMask = DXCA_VPARAM_GAIN | DXCA_VPARAM_PITCH | DXCA_VPARAM_LOOPING |
                     DXCA_VPARAM_SOURCE_REL;
      winedxca_submit_packet(DXCA_CMD_VOICE_SET_PARAMS, vid, &vp, sizeof(vp), 0, nullptr);
      winedxca_submit_packet(DXCA_CMD_VOICE_PLAY, vid, nullptr, 0u, 1, nullptr);
      EnterCriticalSection(&cs_);
      if (isSecondary) {
        state->AddRef();
        secondaryStates_.push_back(state);
      } else {
        waveVoiceActive_ = true;
        if (activeState_) activeState_->Release();
        activeState_ = state;
        activeState_->AddRef();
      }
      LeaveCriticalSection(&cs_);
    } else if (!data.midiEvents.empty()) {
      // Always stop the previous sequencer thread before overwriting activeSegData_/seqThread_.
      stopSequencerThread();
      EnterCriticalSection(&cs_);
      if (activeState_) activeState_->Release();
      activeState_ = state;
      activeState_->AddRef();
      activeSegData_ = data;
      stopSeq_.store(false, std::memory_order_release);
      LeaveCriticalSection(&cs_);
      seqThread_ = CreateThread(nullptr, 0u, &DxcaPerformance::sequencerEntry, this, 0u, nullptr);
    } else {
      state->setPlaying(false);
    }

    if (ppSegmentState) {
      *ppSegmentState = state;
    } else {
      state->Release();
    }
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE PlaySegmentEx(IUnknown* pSource,
                                          const wchar_t*,
                                          IUnknown*,
                                          DWORD dwFlags,
                                          int64_t i64StartTime,
                                          IDirectMusicSegmentState8Com** ppSegmentState,
                                          IUnknown*,
                                          IUnknown*) override {
    IDirectMusicSegment8Com* seg = nullptr;
    if (!pSource || FAILED(pSource->QueryInterface(kIidIDirectMusicSegment8,
                                                   reinterpret_cast<void**>(&seg)))) {
      return E_INVALIDARG;
    }
    const HRESULT hr = PlaySegment(seg, dwFlags, i64StartTime, ppSegmentState);
    seg->Release();
    return hr;
  }

  HRESULT STDMETHODCALLTYPE Stop(
      IDirectMusicSegment8Com* pSegment,
      IDirectMusicSegmentState8Com* pSegState,
      int32_t,
      DWORD) override {
    const bool stopAll = (pSegment == nullptr && pSegState == nullptr);
    bool shouldStopPrimary = stopAll;
    EnterCriticalSection(&cs_);
    if (!stopAll && activeState_) {
      if ((pSegState && activeState_ == pSegState) ||
          (pSegment && activeState_->segment() == pSegment)) {
        shouldStopPrimary = true;
      }
    }
    for (auto it = secondaryStates_.begin(); it != secondaryStates_.end();) {
      DxcaSegmentState* st = *it;
      const bool match = stopAll || (pSegState && st == pSegState) ||
                         (pSegment && st && st->segment() == pSegment);
      if (match) {
        if (st) {
          if (st->voiceId() != 0u) {
            winedxca_submit_packet(DXCA_CMD_VOICE_STOP, st->voiceId(), nullptr, 0u, 1, nullptr);
            winedxca_submit_packet(DXCA_CMD_VOICE_DELETE, st->voiceId(), nullptr, 0u, 1, nullptr);
            DxcaCmdBufferDeletePayload delBuf{st->bufferId(), 0u};
            winedxca_submit_packet(DXCA_CMD_BUFFER_DELETE, 0u, &delBuf, sizeof(delBuf), 1, nullptr);
          }
          st->setPlaying(false);
          st->Release();
        }
        it = secondaryStates_.erase(it);
      } else {
        ++it;
      }
    }
    LeaveCriticalSection(&cs_);

    if (shouldStopPrimary) {
      stopSequencerThread();
      EnterCriticalSection(&cs_);
      if (waveVoiceActive_) {
        winedxca_submit_packet(DXCA_CMD_VOICE_STOP, kDmusVoiceBase, nullptr, 0u, 1, nullptr);
        winedxca_submit_packet(DXCA_CMD_VOICE_DELETE, kDmusVoiceBase, nullptr, 0u, 1, nullptr);
        DxcaCmdBufferDeletePayload delBuf{kDmusBufferBase, 0u};
        winedxca_submit_packet(DXCA_CMD_BUFFER_DELETE, 0u, &delBuf, sizeof(delBuf), 1, nullptr);
        waveVoiceActive_ = false;
      }
      if (activeState_) {
        activeState_->setPlaying(false);
      }
      LeaveCriticalSection(&cs_);
      (void)winedxca_midi_command(DXCA_MIDI_ACT_RESET, 0u, nullptr, 0u, nullptr);
    }
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE StopEx(IUnknown* pObjToStop, int64_t, DWORD dwFlags) override {
    if (!pObjToStop) {
      return Stop(nullptr, nullptr, 0, dwFlags);
    }
    IDirectMusicSegment8Com* seg = nullptr;
    if (SUCCEEDED(pObjToStop->QueryInterface(kIidIDirectMusicSegment8,
                                             reinterpret_cast<void**>(&seg))) &&
        seg) {
      const HRESULT hr = Stop(seg, nullptr, 0, dwFlags);
      seg->Release();
      return hr;
    }
    IDirectMusicSegmentState8Com* st = nullptr;
    if (SUCCEEDED(pObjToStop->QueryInterface(kIidIDirectMusicSegmentState8,
                                             reinterpret_cast<void**>(&st))) &&
        st) {
      const HRESULT hr = Stop(nullptr, st, 0, dwFlags);
      st->Release();
      return hr;
    }
    return Stop(nullptr, nullptr, 0, dwFlags);
  }

  HRESULT STDMETHODCALLTYPE IsPlaying(IDirectMusicSegment8Com* pSeg,
                                      IDirectMusicSegmentState8Com* pState) override {
    if (pState) {
      EnterCriticalSection(&cs_);
      reapFinishedSecondaryLocked();
      LeaveCriticalSection(&cs_);
      return static_cast<DxcaSegmentState*>(pState)->isPlaying() ? S_OK : S_FALSE;
    }
    EnterCriticalSection(&cs_);
    reapFinishedSecondaryLocked();
    bool playing =
        activeState_ && activeState_->isPlaying() && (!pSeg || activeState_->segment() == pSeg);
    if (!playing) {
      for (DxcaSegmentState* st : secondaryStates_) {
        if (st && st->isPlaying() && (!pSeg || st->segment() == pSeg)) {
          playing = true;
          break;
        }
      }
    }
    LeaveCriticalSection(&cs_);
    return playing ? S_OK : S_FALSE;
  }

  HRESULT STDMETHODCALLTYPE MusicToReferenceTime(int32_t mtTime, int64_t* prtTime) override {
    if (!prtTime) return E_POINTER;
    const float scale = masterTempoScale_.load(std::memory_order_acquire);
    *prtTime = static_cast<int64_t>(musicTimeToMicros(mtTime, 120.0 * scale) * 10ull);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE ReferenceToMusicTime(int64_t rtTime, int32_t* pmtTime) override {
    if (!pmtTime) return E_POINTER;
    const float scale = masterTempoScale_.load(std::memory_order_acquire);
    *pmtTime = static_cast<int32_t>(microsToMusicTime(rtTime / 10, 120.0 * scale));
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetTime(int64_t* prtNow, int32_t* pmtNow) override {
    LARGE_INTEGER freq{};
    LARGE_INTEGER now{};
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&now);
    const int64_t rt =
        (freq.QuadPart > 0 && now.QuadPart >= 0)
            ? static_cast<int64_t>(dxca::generated::frontend_math::framesToHns(
                  static_cast<uint64_t>(now.QuadPart), static_cast<uint32_t>(
                      std::min<int64_t>(freq.QuadPart, 0xFFFFFFFFLL))))
            : 0LL;
    if (prtNow) *prtNow = rt;
    if (pmtNow) (void)ReferenceToMusicTime(rt, pmtNow);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE SetGlobalParam(REFGUID rguidType, const void* pParam, DWORD dwSize) override {
    if (!pParam) return E_POINTER;
    if (IsEqualGUID(rguidType, kGuidPerfMasterTempo)) {
      if (dwSize < sizeof(float)) return E_INVALIDARG;
      float scale = 1.0f;
      std::memcpy(&scale, pParam, sizeof(scale));
      const int64_t scaleMilli = std::isfinite(scale)
                                     ? static_cast<int64_t>(std::llround(std::clamp(scale, -1000.0f, 1000.0f) * 1000.0f))
                                     : 1000;
      const uint32_t clampedMilli = dxca::generated::peripheral_sem::clampDmusTempoMilli(scaleMilli);
      masterTempoScale_.store(static_cast<float>(clampedMilli) * 0.001f, std::memory_order_release);
      return S_OK;
    }
    if (IsEqualGUID(rguidType, kGuidPerfMasterVolume)) {
      if (dwSize < sizeof(int32_t)) return E_INVALIDARG;
      int32_t mb = 0;
      std::memcpy(&mb, pParam, sizeof(mb));
      masterVolMb_ = mb;
      masterVolLinear_ = dmusAttenuationMbToLinear(mb);
      (void)winedxca_midi_command(DXCA_MIDI_ACT_SET_VOLUME, dmusAttenuationMbToWinmmVol(mb),
                                  nullptr, 0u, nullptr);
      return S_OK;
    }
    if (IsEqualGUID(rguidType, kGuidPerfAutoDownload)) {
      return (dwSize >= sizeof(BOOL)) ? S_OK : E_INVALIDARG;
    }
    return kDmusErrTypeUnsupported;
  }
  HRESULT STDMETHODCALLTYPE GetGlobalParam(REFGUID rguidType, void* pParam, DWORD dwSize) override {
    if (!pParam) return E_POINTER;
    if (IsEqualGUID(rguidType, kGuidPerfMasterTempo)) {
      if (dwSize < sizeof(float)) return E_INVALIDARG;
      const float scale = masterTempoScale_.load(std::memory_order_acquire);
      std::memcpy(pParam, &scale, sizeof(float));
      return S_OK;
    }
    if (IsEqualGUID(rguidType, kGuidPerfMasterVolume)) {
      if (dwSize < sizeof(int32_t)) return E_INVALIDARG;
      std::memcpy(pParam, &masterVolMb_, sizeof(int32_t));
      return S_OK;
    }
    if (IsEqualGUID(rguidType, kGuidPerfAutoDownload)) {
      if (dwSize < sizeof(BOOL)) return E_INVALIDARG;
      const BOOL v = TRUE;
      std::memcpy(pParam, &v, sizeof(v));
      return S_OK;
    }
    return kDmusErrTypeUnsupported;
  }
  HRESULT STDMETHODCALLTYPE CloseDown() override {
    (void)Stop(nullptr, nullptr, 0, 0u);
    EnterCriticalSection(&cs_);
    if (activeState_) {
      activeState_->Release();
      activeState_ = nullptr;
    }
    if (initialized_) {
      (void)winedxca_midi_command(DXCA_MIDI_ACT_CLOSE, 0u, nullptr, 0u, nullptr);
      if (sessionOpen_) {
        winedxca_session_close();
        sessionOpen_ = false;
      }
      initialized_ = false;
    }
    LeaveCriticalSection(&cs_);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE CreateAudioPath(
      IUnknown*, BOOL fActivate, IDirectMusicAudioPath8Com** ppNewPath) override {
    return CreateStandardAudioPath(0u, 16u, fActivate, ppNewPath);
  }
  HRESULT STDMETHODCALLTYPE CreateStandardAudioPath(
      DWORD, DWORD, BOOL fActivate, IDirectMusicAudioPath8Com** ppNewPath) override {
    if (!ppNewPath) return E_POINTER;
    auto* ap = new (std::nothrow) DxcaAudioPath();
    if (!ap) return E_OUTOFMEMORY;
    ap->Activate(fActivate);
    *ppNewPath = ap;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE SetDefaultAudioPath(IDirectMusicAudioPath8Com* pPath) override {
    EnterCriticalSection(&cs_);
    if (defaultPath_) defaultPath_->Release();
    defaultPath_ = static_cast<DxcaAudioPath*>(pPath);
    if (defaultPath_) defaultPath_->AddRef();
    LeaveCriticalSection(&cs_);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetDefaultAudioPath(IDirectMusicAudioPath8Com** ppPath) override {
    if (!ppPath) return E_POINTER;
    EnterCriticalSection(&cs_);
    *ppPath = defaultPath_;
    if (defaultPath_) defaultPath_->AddRef();
    LeaveCriticalSection(&cs_);
    return *ppPath ? S_OK : E_FAIL;
  }

  HRESULT STDMETHODCALLTYPE GetSegmentState(IDirectMusicSegmentState8Com**, int32_t) override {
    return E_NOTIMPL;
  }
  HRESULT STDMETHODCALLTYPE SetPrepareTime(DWORD) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE GetPrepareTime(DWORD* p) override {
    if (p) *p = 0u;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE SetBumperLength(DWORD) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE GetBumperLength(DWORD* p) override {
    if (p) *p = 50u;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE SendPMsg(void*) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE AllocPMsg(ULONG, void**) override { return E_NOTIMPL; }
  HRESULT STDMETHODCALLTYPE FreePMsg(void*) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE GetGraph(IUnknown** pp) override {
    if (pp) *pp = nullptr;
    return E_NOINTERFACE;
  }
  HRESULT STDMETHODCALLTYPE SetGraph(IUnknown*) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE SetNotificationHandle(HANDLE, int64_t) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE GetNotificationPMsg(void**) override { return S_FALSE; }
  HRESULT STDMETHODCALLTYPE AddNotificationType(REFGUID) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE RemoveNotificationType(REFGUID) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE AddPort(IUnknown*) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE RemovePort(IUnknown*) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE AssignPChannelBlock(DWORD, IUnknown*, DWORD) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE AssignPChannel(DWORD, IUnknown*, DWORD, DWORD) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE PChannelInfo(
      DWORD dwPChannel, IUnknown** ppPort, DWORD* pdwGroup, DWORD* pdwMChannel) override {
    if (ppPort) *ppPort = nullptr;
    if (pdwGroup) *pdwGroup = dwPChannel / 16u;
    if (pdwMChannel) *pdwMChannel = dwPChannel % 16u;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE DownloadInstrument(
      IUnknown*, DWORD, IUnknown** ppDownInst, void*, DWORD, IUnknown** ppPort, DWORD*,
      DWORD*) override {
    if (ppDownInst) *ppDownInst = nullptr;
    if (ppPort) *ppPort = nullptr;
    return E_NOTIMPL;
  }
  HRESULT STDMETHODCALLTYPE Invalidate(int32_t, DWORD) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE GetParam(REFGUID, DWORD, DWORD, int32_t, int32_t*, void*) override {
    return kDmusErrNotFound;
  }
  HRESULT STDMETHODCALLTYPE SetParam(REFGUID, DWORD, DWORD, int32_t, void*) override {
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetLatencyTime(int64_t* p) override { return GetTime(p, nullptr); }
  HRESULT STDMETHODCALLTYPE GetQueueTime(int64_t* p) override { return GetTime(p, nullptr); }
  HRESULT STDMETHODCALLTYPE AdjustTime(int64_t) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE GetResolvedTime(int64_t rtTime, int64_t* prtResolved, DWORD) override {
    if (prtResolved) *prtResolved = rtTime;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE MIDIToMusic(BYTE, void*, BYTE, WORD, int32_t*) override {
    return E_NOTIMPL;
  }
  HRESULT STDMETHODCALLTYPE MusicToMIDI(int32_t, void*, BYTE, BYTE, BYTE*) override {
    return E_NOTIMPL;
  }
  HRESULT STDMETHODCALLTYPE TimeToRhythm(
      int32_t, void*, WORD*, BYTE*, BYTE*, short*) override {
    return E_NOTIMPL;
  }
  HRESULT STDMETHODCALLTYPE RhythmToTime(
      WORD, BYTE, BYTE, short, void*, int32_t*) override {
    return E_NOTIMPL;
  }
  HRESULT STDMETHODCALLTYPE ClonePMsg(void*, void**) override { return E_NOTIMPL; }
  HRESULT STDMETHODCALLTYPE GetParamEx(
      REFGUID, DWORD, DWORD, DWORD, void*, int32_t*, void*) override {
    return kDmusErrNotFound;
  }

 private:
  static DWORD WINAPI sequencerEntry(LPVOID param) {
    static_cast<DxcaPerformance*>(param)->sequencerLoop();
    return 0u;
  }

  void reapFinishedSecondaryLocked() {
    for (auto it = secondaryStates_.begin(); it != secondaryStates_.end();) {
      DxcaSegmentState* st = *it;
      if (!st || !st->isPlaying()) {
        if (st) st->Release();
        it = secondaryStates_.erase(it);
        continue;
      }
      if (st->voiceId() != 0u) {
        if (const DxcaSharedCursorSlot* slot = winedxca_get_cursor_slot(st->voiceId())) {
          (void)__atomic_load_n(&slot->completedRenderEpoch, __ATOMIC_ACQUIRE);
          if (__atomic_load_n(&slot->voiceState, __ATOMIC_RELAXED) == DXCA_VOICE_STOPPED) {
            st->setPlaying(false);
            st->Release();
            it = secondaryStates_.erase(it);
            continue;
          }
        }
      }
      ++it;
    }
  }

  void stopSequencerThread() {
    HANDLE th = nullptr;
    EnterCriticalSection(&cs_);
    th = seqThread_;
    seqThread_ = nullptr;
    if (th) {
      stopSeq_.store(true, std::memory_order_release);
    }
    LeaveCriticalSection(&cs_);
    if (th) {
      WaitForSingleObject(th, INFINITE);
      CloseHandle(th);
    }
  }

  void sequencerLoop() {
    (void)winedxca_set_thread_qos(DXCA_THREAD_QOS_USER_INTERACTIVE, 0, 2000u);
    DmusTimelinePlayer player;
    player.load(&activeSegData_, activeSegData_.repeats);

    LARGE_INTEGER freq{}, prev{};
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&prev);
    double accumUs = 0.0;

    while (!stopSeq_.load(std::memory_order_acquire) && !player.isFinished()) {
      LARGE_INTEGER now{};
      QueryPerformanceCounter(&now);
      if (freq.QuadPart > 0 && now.QuadPart > prev.QuadPart) {
        const double deltaWallUs =
            (static_cast<double>(now.QuadPart - prev.QuadPart) * 1000000.0) /
            static_cast<double>(freq.QuadPart);
        const float scale = masterTempoScale_.load(std::memory_order_acquire);
        accumUs += deltaWallUs * static_cast<double>(scale);
      }
      prev = now;
      const uint64_t elapsedUs = static_cast<uint64_t>(accumUs);
      player.advanceTo(elapsedUs, [](const DmusMidiEvent& ev) {
        if (!ev.sysEx.empty()) {
          (void)winedxca_midi_command(DXCA_MIDI_ACT_SYSEX, 0u, ev.sysEx.data(),
                                      static_cast<uint32_t>(ev.sysEx.size()), nullptr);
        } else if (ev.shortMsg != 0u) {
          (void)winedxca_midi_command(DXCA_MIDI_ACT_SHORT_MSG, ev.shortMsg, nullptr, 0u, nullptr);
        }
      });
      if (!player.isFinished()) {
        Sleep(2u);
      }
    }
    EnterCriticalSection(&cs_);
    if (activeState_) {
      activeState_->setPlaying(false);
    }
    LeaveCriticalSection(&cs_);
    (void)winedxca_set_thread_qos(DXCA_THREAD_QOS_DEFAULT, 0, 0u);
  }

  LONG refCount_ = 1;
  CRITICAL_SECTION cs_{};
  bool initialized_ = false;
  bool sessionOpen_ = false;
  bool waveVoiceActive_ = false;
  int32_t masterVolMb_ = 0;
  float masterVolLinear_ = 1.0f;
  std::atomic<float> masterTempoScale_{1.0f};
  DxcaAudioPath* defaultPath_ = nullptr;
  DxcaSegmentState* activeState_ = nullptr;
  std::vector<DxcaSegmentState*> secondaryStates_{};
  uint32_t nextSecondarySlot_ = 0u;
  DmusSegmentData activeSegData_{};
  std::atomic<bool> stopSeq_{false};
  HANDLE seqThread_ = nullptr;
};

struct IDirectMusicObjectCom : public IUnknown {
  virtual HRESULT STDMETHODCALLTYPE GetDescriptor(DmusObjectDesc* pDesc) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetDescriptor(DmusObjectDesc* pDesc) = 0;
  virtual HRESULT STDMETHODCALLTYPE ParseDescriptor(IStream* pStream, DmusObjectDesc* pDesc) = 0;
};

struct IDirectMusicSynth8Com : public IUnknown {
  virtual HRESULT STDMETHODCALLTYPE Open(void* pPortParams) = 0;
  virtual HRESULT STDMETHODCALLTYPE Close() = 0;
  virtual HRESULT STDMETHODCALLTYPE SetNumChannelGroups(DWORD dwGroups) = 0;
  virtual HRESULT STDMETHODCALLTYPE Download(HANDLE* phDownload, void* pvData, BOOL* pbFree) = 0;
  virtual HRESULT STDMETHODCALLTYPE Unload(HANDLE hDownload, void* lpFreeHandle, HANDLE hUserData) = 0;
  virtual HRESULT STDMETHODCALLTYPE PlayBuffer(int64_t rt, uint8_t* pbBuffer, DWORD cbBuffer) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetRunningStats(void* pStats) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetPortCaps(void* pCaps) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetMasterClock(IUnknown* pClock) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetLatencyClock(IUnknown** ppClock) = 0;
  virtual HRESULT STDMETHODCALLTYPE Activate(BOOL fEnable) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetSynthSink(IUnknown* pSynthSink) = 0;
  virtual HRESULT STDMETHODCALLTYPE Render(int16_t* pBuffer, DWORD dwLength, int64_t llPosition) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetChannelPriority(DWORD dwGroup, DWORD dwCh, DWORD dwPrio) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetChannelPriority(DWORD dwGroup, DWORD dwCh, DWORD* pdwPrio) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetFormat(void* pWfx, DWORD* pdwSize) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetAppend(DWORD* pdwAppend) = 0;
  virtual HRESULT STDMETHODCALLTYPE PlayVoice(
      int64_t rt, DWORD dwVoiceId, DWORD dwGroup, DWORD dwCh, DWORD dwDLId, LONG prPitch,
      LONG vrVolume, int64_t stStart, int64_t stLoopStart, int64_t stLoopEnd) = 0;
  virtual HRESULT STDMETHODCALLTYPE StopVoice(int64_t rt, DWORD dwVoiceId) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetVoiceState(DWORD* dwVoice, DWORD cbVoice, void* pState) = 0;
  virtual HRESULT STDMETHODCALLTYPE Refresh(DWORD dwDownloadID, DWORD dwFlags) = 0;
  virtual HRESULT STDMETHODCALLTYPE AssignChannelToBuses(
      DWORD dwGroup, DWORD dwCh, DWORD* pdwBuses, DWORD cBuses) = 0;
};

struct IDirectMusicBandCom : public IUnknown {
  virtual HRESULT STDMETHODCALLTYPE CreateSegment(IDirectMusicSegment8Com** ppSegment) = 0;
  virtual HRESULT STDMETHODCALLTYPE Download(IUnknown* pPerformance) = 0;
  virtual HRESULT STDMETHODCALLTYPE Unload(IUnknown* pPerformance) = 0;
};

struct IDirectMusicStyle8Com : public IUnknown {
  virtual HRESULT STDMETHODCALLTYPE GetBand(wchar_t* pwszName, IDirectMusicBandCom** ppBand) = 0;
  virtual HRESULT STDMETHODCALLTYPE EnumBand(DWORD dwIndex, wchar_t* pwszName) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetDefaultBand(IDirectMusicBandCom** ppBand) = 0;
  virtual HRESULT STDMETHODCALLTYPE EnumMotif(DWORD dwIndex, wchar_t* pwszName) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetMotif(
      wchar_t* pwszName, IDirectMusicSegment8Com** ppSegment) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetDefaultChordMap(IUnknown** ppChordMap) = 0;
  virtual HRESULT STDMETHODCALLTYPE EnumChordMap(DWORD dwIndex, wchar_t* pwszName) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetChordMap(wchar_t* pwszName, IUnknown** ppChordMap) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetTimeSignature(void* pTimeSig) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetEmbellishmentLength(
      DWORD dwType, DWORD dwLevel, DWORD* pdwMin, DWORD* pdwMax) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetTempo(double* pTempo) = 0;
  virtual HRESULT STDMETHODCALLTYPE EnumPattern(
      DWORD dwIndex, DWORD dwPatternType, wchar_t* pwszName) = 0;
};

struct IDirectMusicChordMapCom : public IUnknown {
  virtual HRESULT STDMETHODCALLTYPE GetScale(DWORD* pdwScale) = 0;
};

struct IDirectMusicScriptCom : public IUnknown {
  virtual HRESULT STDMETHODCALLTYPE Init(IUnknown* pPerformance, void* pErrorInfo) = 0;
  virtual HRESULT STDMETHODCALLTYPE CallRoutine(wchar_t* pwszRoutineName, void* pErrorInfo) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetVariableVariant(
      wchar_t* pwszVariableName, VARIANT varValue, BOOL fSetRef, void* pErrorInfo) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetVariableVariant(
      wchar_t* pwszVariableName, VARIANT* pvarValue, void* pErrorInfo) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetVariableNumber(
      wchar_t* pwszVariableName, LONG lValue, void* pErrorInfo) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetVariableNumber(
      wchar_t* pwszVariableName, LONG* plValue, void* pErrorInfo) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetVariableObject(
      wchar_t* pwszVariableName, IUnknown* punkValue, void* pErrorInfo) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetVariableObject(
      wchar_t* pwszVariableName, REFIID riid, void** ppv, void* pErrorInfo) = 0;
  virtual HRESULT STDMETHODCALLTYPE EnumRoutine(DWORD dwIndex, wchar_t* pwszName) = 0;
  virtual HRESULT STDMETHODCALLTYPE EnumVariable(DWORD dwIndex, wchar_t* pwszName) = 0;
};

class DxcaStubSynth final : public IDirectMusicSynth8Com, public IDirectMusicObjectCom {
 public:
  DxcaStubSynth() { gActiveObjects.fetch_add(1, std::memory_order_relaxed); }
  ~DxcaStubSynth() { gActiveObjects.fetch_sub(1, std::memory_order_relaxed); }

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, kIidIDirectMusicSynth) ||
        IsEqualGUID(riid, kIidIDirectMusicSynth8)) {
      *ppv = static_cast<IDirectMusicSynth8Com*>(this);
      AddRef();
      return S_OK;
    }
    if (IsEqualGUID(riid, kIidIDirectMusicObject)) {
      *ppv = static_cast<IDirectMusicObjectCom*>(this);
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

  // IDirectMusicSynth8Com
  HRESULT STDMETHODCALLTYPE Open(void*) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE Close() override { return S_OK; }
  HRESULT STDMETHODCALLTYPE SetNumChannelGroups(DWORD) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE Download(HANDLE* ph, void*, BOOL* pbFree) override {
    if (ph) *ph = reinterpret_cast<HANDLE>(static_cast<uintptr_t>(1u));
    if (pbFree) *pbFree = TRUE;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE Unload(HANDLE, void*, HANDLE) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE PlayBuffer(int64_t, uint8_t*, DWORD) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE GetRunningStats(void* pStats) override {
    if (!pStats) return E_POINTER;
    DWORD dwSize = 0u;
    std::memcpy(&dwSize, pStats, sizeof(DWORD));
    if (dwSize < sizeof(DWORD)) return E_INVALIDARG;
    const DWORD clearLen = std::min<DWORD>(dwSize, 32u);
    if (clearLen > sizeof(DWORD)) {
      std::memset(static_cast<uint8_t*>(pStats) + sizeof(DWORD), 0, clearLen - sizeof(DWORD));
    }
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetPortCaps(void* pCaps) override {
    if (!pCaps) return E_POINTER;
    DWORD dwSize = 0u;
    std::memcpy(&dwSize, pCaps, sizeof(DWORD));
    if (dwSize < sizeof(DWORD)) return E_INVALIDARG;
    const DWORD clearLen = std::min<DWORD>(dwSize, 320u);
    if (clearLen > sizeof(DWORD)) {
      std::memset(static_cast<uint8_t*>(pCaps) + sizeof(DWORD), 0, clearLen - sizeof(DWORD));
    }
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE SetMasterClock(IUnknown*) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE GetLatencyClock(IUnknown** ppClock) override {
    if (!ppClock) return E_POINTER;
    *ppClock = nullptr;
    return E_NOTIMPL;
  }
  HRESULT STDMETHODCALLTYPE Activate(BOOL) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE SetSynthSink(IUnknown*) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE Render(int16_t* pBuf, DWORD dwLen, int64_t) override {
    if (pBuf && dwLen > 0u) std::memset(pBuf, 0, static_cast<size_t>(dwLen) * 4u);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE SetChannelPriority(DWORD, DWORD, DWORD) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE GetChannelPriority(DWORD, DWORD, DWORD* pdwPrio) override {
    if (!pdwPrio) return E_POINTER;
    *pdwPrio = 0u;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetFormat(void* pWfx, DWORD* pdwSize) override {
    if (!pdwSize) return E_POINTER;
    if (!pWfx) {
      *pdwSize = 18u;
      return S_OK;
    }
    if (*pdwSize < 18u) return E_INVALIDARG;
    struct PcmFmt {
      uint16_t tag, ch;
      uint32_t rate, avgBytes;
      uint16_t align, bits, cbSize;
    } fmt{1u, 2u, 44100u, 176400u, 4u, 16u, 0u};
    std::memcpy(pWfx, &fmt, sizeof(fmt));
    *pdwSize = sizeof(fmt);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetAppend(DWORD* pdwAppend) override {
    if (!pdwAppend) return E_POINTER;
    *pdwAppend = 0u;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE PlayVoice(
      int64_t, DWORD, DWORD, DWORD, DWORD, LONG, LONG, int64_t, int64_t, int64_t) override {
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE StopVoice(int64_t, DWORD) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE GetVoiceState(DWORD*, DWORD cbVoice, void* pState) override {
    if (cbVoice > 0u && !pState) return E_POINTER;
    if (pState && cbVoice > 0u) {
      const size_t n = std::min<size_t>(cbVoice, 256u);
      std::memset(pState, 0, n * 16u);
    }
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE Refresh(DWORD, DWORD) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE AssignChannelToBuses(DWORD, DWORD, DWORD*, DWORD) override {
    return S_OK;
  }

  // IDirectMusicObjectCom
  HRESULT STDMETHODCALLTYPE GetDescriptor(DmusObjectDesc* pDesc) override {
    if (!pDesc) return E_POINTER;
    pDesc->guidClass = kClsidDirectMusicSynth;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE SetDescriptor(DmusObjectDesc*) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE ParseDescriptor(IStream*, DmusObjectDesc*) override { return S_OK; }

 private:
  LONG refCount_ = 1;
};

class DxcaStubBand final : public IDirectMusicBandCom, public IDirectMusicObjectCom {
 public:
  DxcaStubBand() { gActiveObjects.fetch_add(1, std::memory_order_relaxed); }
  ~DxcaStubBand() { gActiveObjects.fetch_sub(1, std::memory_order_relaxed); }

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, kIidIDirectMusicBand)) {
      *ppv = static_cast<IDirectMusicBandCom*>(this);
      AddRef();
      return S_OK;
    }
    if (IsEqualGUID(riid, kIidIDirectMusicObject)) {
      *ppv = static_cast<IDirectMusicObjectCom*>(this);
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

  HRESULT STDMETHODCALLTYPE CreateSegment(IDirectMusicSegment8Com** ppSeg) override {
    if (!ppSeg) return E_POINTER;
    *ppSeg = new (std::nothrow) DxcaSegment(DmusSegmentData{});
    return *ppSeg ? S_OK : E_OUTOFMEMORY;
  }
  HRESULT STDMETHODCALLTYPE Download(IUnknown*) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE Unload(IUnknown*) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE GetDescriptor(DmusObjectDesc* pDesc) override {
    if (!pDesc) return E_POINTER;
    pDesc->guidClass = kClsidDirectMusicBand;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE SetDescriptor(DmusObjectDesc*) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE ParseDescriptor(IStream*, DmusObjectDesc*) override { return S_OK; }

 private:
  LONG refCount_ = 1;
};

class DxcaStubChordMap final : public IDirectMusicChordMapCom, public IDirectMusicObjectCom {
 public:
  DxcaStubChordMap() { gActiveObjects.fetch_add(1, std::memory_order_relaxed); }
  ~DxcaStubChordMap() { gActiveObjects.fetch_sub(1, std::memory_order_relaxed); }

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, kIidIDirectMusicChordMap)) {
      *ppv = static_cast<IDirectMusicChordMapCom*>(this);
      AddRef();
      return S_OK;
    }
    if (IsEqualGUID(riid, kIidIDirectMusicObject)) {
      *ppv = static_cast<IDirectMusicObjectCom*>(this);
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
  HRESULT STDMETHODCALLTYPE GetScale(DWORD* pdwScale) override {
    if (!pdwScale) return E_POINTER;
    *pdwScale = 0x00AB5AB5u;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetDescriptor(DmusObjectDesc* pDesc) override {
    if (!pDesc) return E_POINTER;
    pDesc->guidClass = kClsidDirectMusicChordMap;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE SetDescriptor(DmusObjectDesc*) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE ParseDescriptor(IStream*, DmusObjectDesc*) override { return S_OK; }

 private:
  LONG refCount_ = 1;
};

class DxcaStubStyle final : public IDirectMusicStyle8Com, public IDirectMusicObjectCom {
 public:
  DxcaStubStyle() { gActiveObjects.fetch_add(1, std::memory_order_relaxed); }
  ~DxcaStubStyle() { gActiveObjects.fetch_sub(1, std::memory_order_relaxed); }

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, kIidIDirectMusicStyle) ||
        IsEqualGUID(riid, kIidIDirectMusicStyle8)) {
      *ppv = static_cast<IDirectMusicStyle8Com*>(this);
      AddRef();
      return S_OK;
    }
    if (IsEqualGUID(riid, kIidIDirectMusicObject)) {
      *ppv = static_cast<IDirectMusicObjectCom*>(this);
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
  HRESULT STDMETHODCALLTYPE GetBand(wchar_t*, IDirectMusicBandCom** ppBand) override {
    if (!ppBand) return E_POINTER;
    *ppBand = new (std::nothrow) DxcaStubBand();
    return *ppBand ? S_OK : E_OUTOFMEMORY;
  }
  HRESULT STDMETHODCALLTYPE EnumBand(DWORD, wchar_t*) override { return S_FALSE; }
  HRESULT STDMETHODCALLTYPE GetDefaultBand(IDirectMusicBandCom** ppBand) override {
    if (!ppBand) return E_POINTER;
    *ppBand = new (std::nothrow) DxcaStubBand();
    return *ppBand ? S_OK : E_OUTOFMEMORY;
  }
  HRESULT STDMETHODCALLTYPE EnumMotif(DWORD, wchar_t*) override { return S_FALSE; }
  HRESULT STDMETHODCALLTYPE GetMotif(wchar_t*, IDirectMusicSegment8Com** ppSeg) override {
    if (!ppSeg) return E_POINTER;
    *ppSeg = nullptr;
    return S_FALSE;
  }
  HRESULT STDMETHODCALLTYPE GetDefaultChordMap(IUnknown** ppCm) override {
    if (!ppCm) return E_POINTER;
    *ppCm = static_cast<IDirectMusicChordMapCom*>(new (std::nothrow) DxcaStubChordMap());
    return *ppCm ? S_OK : E_OUTOFMEMORY;
  }
  HRESULT STDMETHODCALLTYPE EnumChordMap(DWORD, wchar_t*) override { return S_FALSE; }
  HRESULT STDMETHODCALLTYPE GetChordMap(wchar_t*, IUnknown** ppCm) override {
    if (!ppCm) return E_POINTER;
    *ppCm = nullptr;
    return S_FALSE;
  }
  HRESULT STDMETHODCALLTYPE GetTimeSignature(void* pTimeSig) override {
    if (!pTimeSig) return E_POINTER;
    struct Ts {
      uint32_t mtTime;
      uint8_t bBeatsPerMeasure;
      uint8_t bBeat;
      uint16_t wGridsPerBeat;
    } ts{0u, 4u, 4u, 4u};
    std::memcpy(pTimeSig, &ts, sizeof(ts));
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetEmbellishmentLength(
      DWORD, DWORD, DWORD* pdwMin, DWORD* pdwMax) override {
    if (pdwMin) *pdwMin = 0u;
    if (pdwMax) *pdwMax = 0u;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetTempo(double* pTempo) override {
    if (!pTempo) return E_POINTER;
    *pTempo = 120.0;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE EnumPattern(DWORD, DWORD, wchar_t*) override { return S_FALSE; }
  HRESULT STDMETHODCALLTYPE GetDescriptor(DmusObjectDesc* pDesc) override {
    if (!pDesc) return E_POINTER;
    pDesc->guidClass = kClsidDirectMusicStyle;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE SetDescriptor(DmusObjectDesc*) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE ParseDescriptor(IStream*, DmusObjectDesc*) override { return S_OK; }

 private:
  LONG refCount_ = 1;
};

class DxcaStubScript final : public IDirectMusicScriptCom, public IDirectMusicObjectCom {
 public:
  DxcaStubScript() { gActiveObjects.fetch_add(1, std::memory_order_relaxed); }
  ~DxcaStubScript() { gActiveObjects.fetch_sub(1, std::memory_order_relaxed); }

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, kIidIDirectMusicScript)) {
      *ppv = static_cast<IDirectMusicScriptCom*>(this);
      AddRef();
      return S_OK;
    }
    if (IsEqualGUID(riid, kIidIDirectMusicObject)) {
      *ppv = static_cast<IDirectMusicObjectCom*>(this);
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
  HRESULT STDMETHODCALLTYPE Init(IUnknown*, void*) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE CallRoutine(wchar_t*, void*) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE SetVariableVariant(wchar_t*, VARIANT, BOOL, void*) override {
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetVariableVariant(wchar_t*, VARIANT* pvar, void*) override {
    if (!pvar) return E_POINTER;
    VariantInit(pvar);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE SetVariableNumber(wchar_t*, LONG, void*) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE GetVariableNumber(wchar_t*, LONG* plVal, void*) override {
    if (!plVal) return E_POINTER;
    *plVal = 0;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE SetVariableObject(wchar_t*, IUnknown*, void*) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE GetVariableObject(wchar_t*, REFIID, void** ppv, void*) override {
    if (!ppv) return E_POINTER;
    *ppv = nullptr;
    return E_NOINTERFACE;
  }
  HRESULT STDMETHODCALLTYPE EnumRoutine(DWORD, wchar_t*) override { return S_FALSE; }
  HRESULT STDMETHODCALLTYPE EnumVariable(DWORD, wchar_t*) override { return S_FALSE; }
  HRESULT STDMETHODCALLTYPE GetDescriptor(DmusObjectDesc* pDesc) override {
    if (!pDesc) return E_POINTER;
    pDesc->guidClass = kClsidDirectMusicScript;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE SetDescriptor(DmusObjectDesc*) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE ParseDescriptor(IStream*, DmusObjectDesc*) override { return S_OK; }

 private:
  LONG refCount_ = 1;
};

class DxcaDmusClassFactory final : public IClassFactory {
 public:
  explicit DxcaDmusClassFactory(REFCLSID clsid) : clsid_(clsid) {
    gActiveObjects.fetch_add(1, std::memory_order_relaxed);
  }
  ~DxcaDmusClassFactory() { gActiveObjects.fetch_sub(1, std::memory_order_relaxed); }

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
  HRESULT STDMETHODCALLTYPE CreateInstance(IUnknown* outer, REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    *ppv = nullptr;
    if (outer) return CLASS_E_NOAGGREGATION;
    IUnknown* obj = nullptr;
    if (IsEqualGUID(clsid_, kClsidDirectMusicPerformance)) {
      obj = new (std::nothrow) DxcaPerformance();
    } else if (IsEqualGUID(clsid_, kClsidDirectMusicLoader)) {
      obj = new (std::nothrow) DxcaLoader();
    } else if (IsEqualGUID(clsid_, kClsidDirectMusicSegment)) {
      obj = new (std::nothrow) DxcaSegment(DmusSegmentData{});
    } else if (IsEqualGUID(clsid_, kClsidDirectMusicCollection)) {
      obj = new (std::nothrow) DxcaCollection({});
    } else if (IsEqualGUID(clsid_, kClsidDirectMusic)) {
      obj = new (std::nothrow) DxcaDirectMusic8();
    } else if (IsEqualGUID(clsid_, kClsidDirectMusicSynth)) {
      obj = static_cast<IDirectMusicSynth8Com*>(new (std::nothrow) DxcaStubSynth());
    } else if (IsEqualGUID(clsid_, kClsidDirectMusicBand)) {
      obj = static_cast<IDirectMusicBandCom*>(new (std::nothrow) DxcaStubBand());
    } else if (IsEqualGUID(clsid_, kClsidDirectMusicStyle)) {
      obj = static_cast<IDirectMusicStyle8Com*>(new (std::nothrow) DxcaStubStyle());
    } else if (IsEqualGUID(clsid_, kClsidDirectMusicChordMap)) {
      obj = static_cast<IDirectMusicChordMapCom*>(new (std::nothrow) DxcaStubChordMap());
    } else if (IsEqualGUID(clsid_, kClsidDirectMusicScript)) {
      obj = static_cast<IDirectMusicScriptCom*>(new (std::nothrow) DxcaStubScript());
    } else {
      return CLASS_E_CLASSNOTAVAILABLE;
    }
    if (!obj) return E_OUTOFMEMORY;
    const HRESULT hr = obj->QueryInterface(riid, ppv);
    obj->Release();
    return hr;
  }
  HRESULT STDMETHODCALLTYPE LockServer(BOOL) override { return S_OK; }

 private:
  LONG refCount_ = 1;
  GUID clsid_{};
};

bool isKnownDmusClsid(REFCLSID r) noexcept {
  return IsEqualGUID(r, kClsidDirectMusic) || IsEqualGUID(r, kClsidDirectMusicPerformance) ||
         IsEqualGUID(r, kClsidDirectMusicLoader) || IsEqualGUID(r, kClsidDirectMusicSegment) ||
         IsEqualGUID(r, kClsidDirectMusicCollection) || IsEqualGUID(r, kClsidDirectMusicSynth) ||
         IsEqualGUID(r, kClsidDirectMusicBand) || IsEqualGUID(r, kClsidDirectMusicStyle) ||
         IsEqualGUID(r, kClsidDirectMusicChordMap) || IsEqualGUID(r, kClsidDirectMusicScript);
}

const GUID* primaryModuleClsids(size_t* outCount) noexcept {
#if defined(DXCA_DMUS_MOD_DMIME)
  static constexpr GUID kIds[] = {kClsidDirectMusicPerformance, kClsidDirectMusicSegment};
  *outCount = 2u;
  return kIds;
#elif defined(DXCA_DMUS_MOD_DMLOADER)
  static constexpr GUID kIds[] = {kClsidDirectMusicLoader};
  *outCount = 1u;
  return kIds;
#elif defined(DXCA_DMUS_MOD_DMSYNTH)
  static constexpr GUID kIds[] = {kClsidDirectMusicSynth};
  *outCount = 1u;
  return kIds;
#elif defined(DXCA_DMUS_MOD_DMBAND)
  static constexpr GUID kIds[] = {kClsidDirectMusicBand};
  *outCount = 1u;
  return kIds;
#elif defined(DXCA_DMUS_MOD_DMSTYLE)
  static constexpr GUID kIds[] = {kClsidDirectMusicStyle};
  *outCount = 1u;
  return kIds;
#elif defined(DXCA_DMUS_MOD_DMCOMPOS)
  static constexpr GUID kIds[] = {kClsidDirectMusicChordMap};
  *outCount = 1u;
  return kIds;
#elif defined(DXCA_DMUS_MOD_DMSCRIPT)
  static constexpr GUID kIds[] = {kClsidDirectMusicScript};
  *outCount = 1u;
  return kIds;
#else
  static constexpr GUID kIds[] = {kClsidDirectMusic, kClsidDirectMusicCollection};
  *outCount = 2u;
  return kIds;
#endif
}

}  // namespace

extern "C" {

BOOL WINAPI DllMain(HINSTANCE hinstDLL, DWORD reason, LPVOID) {
  if (reason == DLL_PROCESS_ATTACH) {
    gModuleHandle = hinstDLL;
    DisableThreadLibraryCalls(hinstDLL);
  }
  return TRUE;
}

HRESULT WINAPI DllGetClassObject(REFCLSID rclsid, REFIID riid, void** ppv) {
  if (!ppv) return E_POINTER;
  *ppv = nullptr;
  if (!isKnownDmusClsid(rclsid)) {
    return CLASS_E_CLASSNOTAVAILABLE;
  }
  auto* fac = new (std::nothrow) DxcaDmusClassFactory(rclsid);
  if (!fac) return E_OUTOFMEMORY;
  const HRESULT hr = fac->QueryInterface(riid, ppv);
  fac->Release();
  return hr;
}

HRESULT WINAPI DllCanUnloadNow(void) {
  return (gActiveObjects.load(std::memory_order_acquire) == 0) ? S_OK : S_FALSE;
}

HRESULT WINAPI DllRegisterServer(void) {
  wchar_t modPath[MAX_PATH] = L"C:\\windows\\system32\\dmusic.dll";
  if (gModuleHandle) {
    wchar_t queried[MAX_PATH]{};
    const DWORD len = GetModuleFileNameW(gModuleHandle, queried, MAX_PATH);
    if (len > 0u && len < MAX_PATH) {
      wcsncpy(modPath, queried, MAX_PATH - 1u);
      modPath[MAX_PATH - 1u] = L'\0';
    }
  }
  size_t count = 0u;
  const GUID* ids = primaryModuleClsids(&count);
  bool ok = true;
  for (size_t i = 0u; i < count; ++i) {
    wchar_t sub[128]{};
    wchar_t inproc[128]{};
    dxca::pe::makeClsidSubkeyW(ids[i], nullptr, sub, 128u);
    dxca::pe::makeClsidSubkeyW(ids[i], L"\\InprocServer32", inproc, 128u);
    ok &= dxca::pe::writeRegSzW(HKEY_CLASSES_ROOT, sub, nullptr, L"dxca DirectMusic");
    ok &= dxca::pe::writeRegSzW(HKEY_CLASSES_ROOT, inproc, nullptr, modPath);
    ok &= dxca::pe::writeRegSzW(HKEY_CLASSES_ROOT, inproc, L"ThreadingModel", L"Both");
  }
  return ok ? S_OK : E_FAIL;
}

HRESULT WINAPI DllUnregisterServer(void) {
  size_t count = 0u;
  const GUID* ids = primaryModuleClsids(&count);
  for (size_t i = 0u; i < count; ++i) {
    wchar_t sub[128]{};
    dxca::pe::makeClsidSubkeyW(ids[i], nullptr, sub, 128u);
    (void)RegDeleteTreeW(HKEY_CLASSES_ROOT, sub);
  }
  return S_OK;
}

}  // extern "C"
