// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <objbase.h>
#include <oleauto.h>

#include "dmusic_core.hpp"
#include "dxca/audio_c.h"
#include "generated/frontend_math.generated.hpp"
#include "dxca/id_space.h"
#include "protocol/com_lifecycle.hpp"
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

namespace dxca::dmusic::com {

using namespace dxca::dmusic;

inline constexpr uint32_t kDmusVoiceBase = DXCA_DMUS_VOICE_BASE;
inline constexpr uint32_t kDmusBufferBase = DXCA_DMUS_BUFFER_BASE;

inline constexpr GUID kClsidDirectMusic = {
    0x636b9f10u, 0x0c7du, 0x11d1u, {0x95u, 0xb2u, 0x00u, 0x20u, 0xafu, 0xdcu, 0x74u, 0x21u}};
inline constexpr GUID kClsidDirectMusicCollection = {
    0x480ff4b0u, 0x28b2u, 0x11d1u, {0xbeu, 0xf7u, 0x00u, 0xc0u, 0x4fu, 0xbfu, 0x8fu, 0xefu}};
inline constexpr GUID kClsidDirectMusicSynth = {
    0x58c2b4d0u, 0x46e7u, 0x11d1u, {0x89u, 0xacu, 0x00u, 0xa0u, 0xc9u, 0x05u, 0x41u, 0x29u}};
inline constexpr GUID kClsidDirectMusicLoader = {
    0xd2ac2892u, 0xb39bu, 0x11d1u, {0x87u, 0x04u, 0x00u, 0x60u, 0x08u, 0x93u, 0xb1u, 0xbdu}};
inline constexpr GUID kClsidDirectMusicPerformance = {
    0xd2ac2881u, 0xb39bu, 0x11d1u, {0x87u, 0x04u, 0x00u, 0x60u, 0x08u, 0x93u, 0xb1u, 0xbdu}};
inline constexpr GUID kClsidDirectMusicSegment = {
    0xd2ac2882u, 0xb39bu, 0x11d1u, {0x87u, 0x04u, 0x00u, 0x60u, 0x08u, 0x93u, 0xb1u, 0xbdu}};
inline constexpr GUID kClsidDirectMusicBand = {
    0x79ba9e00u, 0xb6eeu, 0x11d1u, {0x86u, 0xbeu, 0x00u, 0xc0u, 0x4fu, 0xbfu, 0x8fu, 0xefu}};
inline constexpr GUID kClsidDirectMusicStyle = {
    0xd2ac288au, 0xb39bu, 0x11d1u, {0x87u, 0x04u, 0x00u, 0x60u, 0x08u, 0x93u, 0xb1u, 0xbdu}};
inline constexpr GUID kClsidDirectMusicChordMap = {
    0xd2ac288fu, 0xb39bu, 0x11d1u, {0x87u, 0x04u, 0x00u, 0x60u, 0x08u, 0x93u, 0xb1u, 0xbdu}};
inline constexpr GUID kClsidDirectMusicScript = {
    0x810b5013u, 0xe88du, 0x11d2u, {0x8bu, 0xc1u, 0x00u, 0x60u, 0x08u, 0x93u, 0xb1u, 0xb6u}};

inline constexpr GUID kIidIDirectMusic = {
    0x6536115au, 0x7b2du, 0x11d2u, {0xbau, 0x18u, 0x00u, 0x00u, 0xf8u, 0x75u, 0xacu, 0x12u}};
inline constexpr GUID kIidIDirectMusic2 = {
    0x6fc2cae1u, 0xbc78u, 0x11d2u, {0xafu, 0xa6u, 0x00u, 0xaau, 0x00u, 0x24u, 0xd8u, 0xb6u}};
inline constexpr GUID kIidIDirectMusicLoader = {
    0x2ffaaca2u, 0x5dcau, 0x11d2u, {0xafu, 0xa6u, 0x00u, 0xaau, 0x00u, 0x24u, 0xd8u, 0xb6u}};
inline constexpr GUID kIidIDirectMusicLoader8 = {
    0x19e7c08cu, 0x0a44u, 0x4e6au, {0xa1u, 0x16u, 0x59u, 0x5au, 0x7cu, 0xd5u, 0xdeu, 0x8cu}};
inline constexpr GUID kIidIDirectMusicSegment = {
    0xf96029a2u, 0x4282u, 0x11d2u, {0x87u, 0x17u, 0x00u, 0x60u, 0x08u, 0x93u, 0xb1u, 0xbdu}};
inline constexpr GUID kIidIDirectMusicSegment2 = {
    0xd38894d1u, 0xc052u, 0x11d2u, {0x87u, 0x2fu, 0x00u, 0x60u, 0x08u, 0x93u, 0xb1u, 0xbdu}};
inline constexpr GUID kIidIDirectMusicSegment8 = {
    0xc6784488u, 0x41a3u, 0x418fu, {0xaau, 0x15u, 0xb3u, 0x50u, 0x93u, 0xbau, 0x42u, 0xd4u}};
inline constexpr GUID kIidIDirectMusicSegmentState = {
    0xa3afdcc7u, 0xd3eeu, 0x11d1u, {0xbcu, 0x8du, 0x00u, 0xa0u, 0xc9u, 0x22u, 0xe6u, 0xebu}};
inline constexpr GUID kIidIDirectMusicSegmentState8 = {
    0xa50e4730u, 0x0ae4u, 0x48a7u, {0x98u, 0x39u, 0xbcu, 0x04u, 0xbfu, 0xe0u, 0x77u, 0x72u}};
inline constexpr GUID kIidIDirectMusicPerformance = {
    0x07d43d03u, 0x6523u, 0x11d2u, {0x87u, 0x1du, 0x00u, 0x60u, 0x08u, 0x93u, 0xb1u, 0xbdu}};
inline constexpr GUID kIidIDirectMusicPerformance2 = {
    0x6fc2cae0u, 0xbc78u, 0x11d2u, {0xafu, 0xa6u, 0x00u, 0xaau, 0x00u, 0x24u, 0xd8u, 0xb6u}};
inline constexpr GUID kIidIDirectMusicPerformance8 = {
    0x679c4137u, 0xc62eu, 0x4147u, {0xb2u, 0xb4u, 0x9du, 0x56u, 0x9au, 0xcbu, 0x25u, 0x4cu}};
inline constexpr GUID kIidIDirectMusicAudioPath = {
    0xc87631f5u, 0x23beu, 0x4986u, {0x88u, 0x36u, 0x05u, 0x83u, 0x2fu, 0xccu, 0x48u, 0xf9u}};
inline constexpr GUID kIidIDirectMusicCollection = {
    0xd2ac287cu, 0xb39bu, 0x11d1u, {0x87u, 0x04u, 0x00u, 0x60u, 0x08u, 0x93u, 0xb1u, 0xbdu}};
inline constexpr GUID kIidIDirectMusic8 = {
    0x2d3629f7u, 0x813du, 0x4939u, {0x85u, 0x08u, 0xf0u, 0x5cu, 0x6bu, 0x75u, 0xfdu, 0x97u}};
inline constexpr GUID kIidIDirectMusicSynth = {
    0x09823661u, 0x5c85u, 0x11d2u, {0xafu, 0xa6u, 0x00u, 0xaau, 0x00u, 0x24u, 0xd8u, 0xb6u}};
inline constexpr GUID kIidIDirectMusicSynth8 = {
    0x53cab625u, 0x2711u, 0x4c9fu, {0x9du, 0xe7u, 0x1bu, 0x7fu, 0x92u, 0x5fu, 0x6fu, 0xc8u}};
inline constexpr GUID kIidIDirectMusicObject = {
    0xd2ac28b5u, 0xb39bu, 0x11d1u, {0x87u, 0x04u, 0x00u, 0x60u, 0x08u, 0x93u, 0xb1u, 0xbdu}};
inline constexpr GUID kIidIDirectMusicBand = {
    0xd2ac28c0u, 0xb39bu, 0x11d1u, {0x87u, 0x04u, 0x00u, 0x60u, 0x08u, 0x93u, 0xb1u, 0xbdu}};
inline constexpr GUID kIidIDirectMusicStyle = {
    0xd2ac28bdu, 0xb39bu, 0x11d1u, {0x87u, 0x04u, 0x00u, 0x60u, 0x08u, 0x93u, 0xb1u, 0xbdu}};
inline constexpr GUID kIidIDirectMusicStyle8 = {
    0xfd24ad8au, 0xa260u, 0x453du, {0xbfu, 0x50u, 0x6fu, 0x93u, 0x84u, 0xf7u, 0x09u, 0x85u}};
inline constexpr GUID kIidIDirectMusicChordMap = {
    0xd2ac28beu, 0xb39bu, 0x11d1u, {0x87u, 0x04u, 0x00u, 0x60u, 0x08u, 0x93u, 0xb1u, 0xbdu}};
inline constexpr GUID kIidIDirectMusicScript = {
    0x2252373au, 0x5814u, 0x489bu, {0x82u, 0x09u, 0x31u, 0xfeu, 0xdeu, 0xbau, 0xf1u, 0x37u}};
inline constexpr GUID kIidIReferenceClock = {
    0x56a86897u, 0x0ad4u, 0x11ceu, {0xb0u, 0x3au, 0x00u, 0x20u, 0xafu, 0x0bu, 0xa7u, 0x70u}};
inline constexpr GUID kIidIDirectMusicInstrument = {
    0xd2ac287du, 0xb39bu, 0x11d1u, {0x87u, 0x04u, 0x00u, 0x60u, 0x08u, 0x93u, 0xb1u, 0xbdu}};
inline constexpr GUID kIidIDirectMusicDownloadedInstrument = {
    0xd2ac287eu, 0xb39bu, 0x11d1u, {0x87u, 0x04u, 0x00u, 0x60u, 0x08u, 0x93u, 0xb1u, 0xbdu}};
inline constexpr GUID kIidIDirectMusicBuffer = {
    0xd2ac2878u, 0xb39bu, 0x11d1u, {0x87u, 0x04u, 0x00u, 0x60u, 0x08u, 0x93u, 0xb1u, 0xbdu}};
inline constexpr GUID kIidIDirectMusicPort = {
    0x08f2d8c9u, 0x37c2u, 0x11d2u, {0xb9u, 0xf9u, 0x00u, 0x00u, 0xf8u, 0x75u, 0xacu, 0x12u}};
inline constexpr GUID kGuidSysClock = {
    0x58d58419u, 0x71b4u, 0x11d1u, {0xa7u, 0x4cu, 0x00u, 0x00u, 0xf8u, 0x75u, 0xacu, 0x12u}};
inline constexpr GUID kGuidPerfMasterTempo = {
    0xd2ac28b0u, 0xb39bu, 0x11d1u, {0x87u, 0x04u, 0x00u, 0x60u, 0x08u, 0x93u, 0xb1u, 0xbdu}};
inline constexpr GUID kGuidPerfMasterVolume = {
    0xd2ac28b1u, 0xb39bu, 0x11d1u, {0x87u, 0x04u, 0x00u, 0x60u, 0x08u, 0x93u, 0xb1u, 0xbdu}};
inline constexpr GUID kGuidPerfAutoDownload = {
    0xfb09565bu, 0x3631u, 0x11d2u, {0xbcu, 0xb8u, 0x00u, 0xa0u, 0xc9u, 0x22u, 0xe6u, 0xebu}};
inline constexpr HRESULT kDmusErrNotFound = static_cast<HRESULT>(0x88781161u);
inline constexpr HRESULT kDmusErrTypeUnsupported = static_cast<HRESULT>(0x88781164u);
inline constexpr GUID kGuidDefaultGmCollection = {
    0xf17e8673u, 0xc3b4u, 0x11d1u, {0x87u, 0x0bu, 0x00u, 0x60u, 0x08u, 0x93u, 0xb1u, 0xbdu}};
inline constexpr GUID kIidDsBuffer = {
    0x279afa85u, 0x4981u, 0x11ceu, {0xa5u, 0x21u, 0x00u, 0x20u, 0xafu, 0x0bu, 0xe5u, 0x60u}};
inline constexpr GUID kIidDsBuffer8 = {
    0x6825a449u, 0x7524u, 0x4d82u, {0x92u, 0x0fu, 0x50u, 0xe3u, 0x6au, 0xb3u, 0xabu, 0x1eu}};
inline constexpr GUID kIidDs3DBuffer = {
    0x279afa86u, 0x4981u, 0x11ceu, {0xa5u, 0x21u, 0x00u, 0x20u, 0xafu, 0x0bu, 0xe5u, 0x60u}};
inline constexpr GUID kIidDs3DListener = {
    0x279afa84u, 0x4981u, 0x11ceu, {0xa5u, 0x21u, 0x00u, 0x20u, 0xafu, 0x0bu, 0xe5u, 0x60u}};

inline constexpr DWORD kDmusObjObject = 1u << 0;
inline constexpr DWORD kDmusObjFilename = 1u << 4;
inline constexpr DWORD kDmusObjFullpath = 1u << 5;
inline constexpr DWORD kDmusObjMemory = 1u << 10;
inline constexpr DWORD kDmusObjStream = 1u << 11;
inline constexpr DWORD kDmusSegfSecondary = 0x00000080u;

HRESULT createDsoundObjectForPath(REFIID riid, void** ppv);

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

extern std::atomic<LONG> gActiveObjects;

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
  virtual HRESULT STDMETHODCALLTYPE GetObjectInPath(DWORD, DWORD, DWORD, REFGUID, DWORD, REFIID,
                                                    void**) = 0;
};

struct IDirectMusicAudioPath8Com : public IUnknown {
  virtual HRESULT STDMETHODCALLTYPE GetObjectInPath(DWORD, DWORD, DWORD, REFGUID, DWORD, REFIID,
                                                    void**) = 0;
  virtual HRESULT STDMETHODCALLTYPE Activate(BOOL fActivate) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetVolume(LONG lVolume, DWORD dwDuration) = 0;
  virtual HRESULT STDMETHODCALLTYPE ConvertPChannel(DWORD, DWORD*) = 0;
};

struct IDirectMusicLoader8Com : public IUnknown {
  virtual HRESULT STDMETHODCALLTYPE GetObject(DmusObjectDesc* pDesc, REFIID riid, void** ppv) = 0;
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
  virtual HRESULT STDMETHODCALLTYPE LoadObjectFromFile(REFGUID rguidClassID, REFIID iidInterfaceID,
                                                       const wchar_t* pwzFilePath,
                                                       void** ppObject) = 0;
};

struct IDirectMusicPerformance8Com : public IUnknown {
  virtual HRESULT STDMETHODCALLTYPE Init(void** ppDirectMusic, void*, HWND hWnd) = 0;
  virtual HRESULT STDMETHODCALLTYPE PlaySegment(IDirectMusicSegment8Com* pSegment, DWORD dwFlags,
                                                int64_t i64StartTime,
                                                IDirectMusicSegmentState8Com** ppSegmentState) = 0;
  virtual HRESULT STDMETHODCALLTYPE Stop(IDirectMusicSegment8Com* pSegment,
                                         IDirectMusicSegmentState8Com* pSegState, int32_t mtTime,
                                         DWORD dwFlags) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetSegmentState(IDirectMusicSegmentState8Com**, int32_t) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetPrepareTime(DWORD) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetPrepareTime(DWORD*) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetBumperLength(DWORD) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetBumperLength(DWORD*) = 0;
  virtual HRESULT STDMETHODCALLTYPE SendPMsg(void*) = 0;
  virtual HRESULT STDMETHODCALLTYPE MusicToReferenceTime(int32_t mtTime, int64_t* prtTime) = 0;
  virtual HRESULT STDMETHODCALLTYPE ReferenceToMusicTime(int64_t rtTime, int32_t* pmtTime) = 0;
  virtual HRESULT STDMETHODCALLTYPE IsPlaying(IDirectMusicSegment8Com* pSegment,
                                              IDirectMusicSegmentState8Com* pSegState) = 0;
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
  virtual HRESULT STDMETHODCALLTYPE DownloadInstrument(IUnknown* pInst, DWORD dwPChannel,
                                                       IUnknown** ppDownInst, void* pNoteRanges,
                                                       DWORD dwNumNoteRanges, IUnknown** ppPort,
                                                       DWORD* pdwGroup, DWORD* pdwMChannel) = 0;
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
  virtual HRESULT STDMETHODCALLTYPE MIDIToMusic(BYTE, void*, BYTE, BYTE, WORD*) = 0;
  virtual HRESULT STDMETHODCALLTYPE MusicToMIDI(WORD, void*, BYTE, BYTE, BYTE*) = 0;
  virtual HRESULT STDMETHODCALLTYPE TimeToRhythm(int32_t, void*, WORD*, BYTE*, BYTE*, short*) = 0;
  virtual HRESULT STDMETHODCALLTYPE RhythmToTime(WORD, BYTE, BYTE, short, void*, int32_t*) = 0;
  // IDirectMusicPerformance8 additions:
  virtual HRESULT STDMETHODCALLTYPE InitAudio(void** ppDirectMusic, void** ppDirectSound, HWND hWnd,
                                              DWORD dwDefaultPathType, DWORD dwPChannelCount,
                                              DWORD dwFlags, void* pParams) = 0;
  virtual HRESULT STDMETHODCALLTYPE PlaySegmentEx(IUnknown* pSource, const wchar_t*, IUnknown*,
                                                  DWORD dwFlags, int64_t i64StartTime,
                                                  IDirectMusicSegmentState8Com** ppSegmentState,
                                                  IUnknown* pFrom, IUnknown* pAudioPath) = 0;
  virtual HRESULT STDMETHODCALLTYPE StopEx(IUnknown* pObjectToStop, int64_t i64StopTime,
                                           DWORD dwFlags) = 0;
  virtual HRESULT STDMETHODCALLTYPE ClonePMsg(void*, void**) = 0;
  virtual HRESULT STDMETHODCALLTYPE CreateAudioPath(IUnknown*, BOOL,
                                                    IDirectMusicAudioPath8Com**) = 0;
  virtual HRESULT STDMETHODCALLTYPE
  CreateStandardAudioPath(DWORD dwType, DWORD dwPChannelCount, BOOL fActivate,
                          IDirectMusicAudioPath8Com** ppNewPath) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetDefaultAudioPath(IDirectMusicAudioPath8Com* pPath) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetDefaultAudioPath(IDirectMusicAudioPath8Com** ppPath) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetParamEx(REFGUID, DWORD, DWORD, DWORD, void*, int32_t*,
                                               void*) = 0;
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
  virtual HRESULT STDMETHODCALLTYPE Unload(HANDLE hDownload, void* lpFreeHandle,
                                           HANDLE hUserData) = 0;
  virtual HRESULT STDMETHODCALLTYPE PlayBuffer(int64_t rt, uint8_t* pbBuffer, DWORD cbBuffer) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetRunningStats(void* pStats) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetPortCaps(void* pCaps) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetMasterClock(IUnknown* pClock) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetLatencyClock(IUnknown** ppClock) = 0;
  virtual HRESULT STDMETHODCALLTYPE Activate(BOOL fEnable) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetSynthSink(IUnknown* pSynthSink) = 0;
  virtual HRESULT STDMETHODCALLTYPE Render(int16_t* pBuffer, DWORD dwLength,
                                           int64_t llPosition) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetChannelPriority(DWORD dwGroup, DWORD dwCh, DWORD dwPrio) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetChannelPriority(DWORD dwGroup, DWORD dwCh,
                                                       DWORD* pdwPrio) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetFormat(void* pWfx, DWORD* pdwSize) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetAppend(DWORD* pdwAppend) = 0;
  virtual HRESULT STDMETHODCALLTYPE PlayVoice(int64_t rt, DWORD dwVoiceId, DWORD dwGroup,
                                              DWORD dwCh, DWORD dwDLId, LONG prPitch, LONG vrVolume,
                                              int64_t stStart, int64_t stLoopStart,
                                              int64_t stLoopEnd) = 0;
  virtual HRESULT STDMETHODCALLTYPE StopVoice(int64_t rt, DWORD dwVoiceId) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetVoiceState(DWORD* dwVoice, DWORD cbVoice, void* pState) = 0;
  virtual HRESULT STDMETHODCALLTYPE Refresh(DWORD dwDownloadID, DWORD dwFlags) = 0;
  virtual HRESULT STDMETHODCALLTYPE AssignChannelToBuses(DWORD dwGroup, DWORD dwCh, DWORD* pdwBuses,
                                                         DWORD cBuses) = 0;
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
  virtual HRESULT STDMETHODCALLTYPE GetMotif(wchar_t* pwszName,
                                             IDirectMusicSegment8Com** ppSegment) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetDefaultChordMap(IUnknown** ppChordMap) = 0;
  virtual HRESULT STDMETHODCALLTYPE EnumChordMap(DWORD dwIndex, wchar_t* pwszName) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetChordMap(wchar_t* pwszName, IUnknown** ppChordMap) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetTimeSignature(void* pTimeSig) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetEmbellishmentLength(DWORD dwType, DWORD dwLevel,
                                                           DWORD* pdwMin, DWORD* pdwMax) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetTempo(double* pTempo) = 0;
  virtual HRESULT STDMETHODCALLTYPE EnumPattern(DWORD dwIndex, DWORD dwPatternType,
                                                wchar_t* pwszName) = 0;
};

struct IDirectMusicChordMapCom : public IUnknown {
  virtual HRESULT STDMETHODCALLTYPE GetScale(DWORD* pdwScale) = 0;
};

struct IDirectMusicScriptCom : public IUnknown {
  virtual HRESULT STDMETHODCALLTYPE Init(IUnknown* pPerformance, void* pErrorInfo) = 0;
  virtual HRESULT STDMETHODCALLTYPE CallRoutine(wchar_t* pwszRoutineName, void* pErrorInfo) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetVariableVariant(wchar_t* pwszVariableName, VARIANT varValue,
                                                       BOOL fSetRef, void* pErrorInfo) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetVariableVariant(wchar_t* pwszVariableName,
                                                       VARIANT* pvarValue, void* pErrorInfo) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetVariableNumber(wchar_t* pwszVariableName, LONG lValue,
                                                      void* pErrorInfo) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetVariableNumber(wchar_t* pwszVariableName, LONG* plValue,
                                                      void* pErrorInfo) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetVariableObject(wchar_t* pwszVariableName,
                                                      IUnknown* punkValue, void* pErrorInfo) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetVariableObject(wchar_t* pwszVariableName, REFIID riid,
                                                      void** ppv, void* pErrorInfo) = 0;
  virtual HRESULT STDMETHODCALLTYPE EnumRoutine(DWORD dwIndex, wchar_t* pwszName) = 0;
  virtual HRESULT STDMETHODCALLTYPE EnumVariable(DWORD dwIndex, wchar_t* pwszName) = 0;
};

}  // namespace dxca::dmusic::com
