// SPDX-License-Identifier: LGPL-2.1-or-later
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <objbase.h>

#include "dmusic_core.hpp"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

namespace {

constexpr GUID kClsidDirectMusic = {
    0x636b9f10u, 0x0c7du, 0x11d1u, {0x95u, 0xb2u, 0x00u, 0x20u, 0xafu, 0xdcu, 0x74u, 0x21u}};
constexpr GUID kClsidDirectMusicCollection = {
    0x480ff4b0u, 0x28b2u, 0x11d1u, {0xbeu, 0xf7u, 0x00u, 0xc0u, 0x4fu, 0xbfu, 0x8fu, 0xefu}};
constexpr GUID kClsidDirectMusicLoader = {
    0xd2ac2892u, 0xb39bu, 0x11d1u, {0x87u, 0x04u, 0x00u, 0x60u, 0x08u, 0x93u, 0xb1u, 0xbdu}};
constexpr GUID kClsidDirectMusicPerformance = {
    0xd2ac2881u, 0xb39bu, 0x11d1u, {0x87u, 0x04u, 0x00u, 0x60u, 0x08u, 0x93u, 0xb1u, 0xbdu}};
constexpr GUID kClsidDirectMusicSegment = {
    0xd2ac2882u, 0xb39bu, 0x11d1u, {0x87u, 0x04u, 0x00u, 0x60u, 0x08u, 0x93u, 0xb1u, 0xbdu}};
constexpr GUID kClsidDirectMusicBand = {
    0x79ba9e00u, 0xb6eeu, 0x11d1u, {0x86u, 0xbeu, 0x00u, 0xc0u, 0x4fu, 0xbfu, 0x8fu, 0xefu}};
constexpr GUID kClsidDirectMusicChordMap = {
    0xd2ac288fu, 0xb39bu, 0x11d1u, {0x87u, 0x04u, 0x00u, 0x60u, 0x08u, 0x93u, 0xb1u, 0xbdu}};
constexpr GUID kClsidDirectMusicScript = {
    0x810b5013u, 0xe88du, 0x11d2u, {0x8bu, 0xc1u, 0x00u, 0x60u, 0x08u, 0x93u, 0xb1u, 0xb6u}};
constexpr GUID kClsidDirectMusicStyle = {
    0xd2ac288au, 0xb39bu, 0x11d1u, {0x87u, 0x04u, 0x00u, 0x60u, 0x08u, 0x93u, 0xb1u, 0xbdu}};

constexpr GUID kIidIDirectMusic = {
    0x6536115au, 0x7b2du, 0x11d2u, {0xbau, 0x18u, 0x00u, 0x00u, 0xf8u, 0x75u, 0xacu, 0x12u}};
constexpr GUID kIidIDirectMusic2 = {
    0x6fc2cae1u, 0xbc78u, 0x11d2u, {0xafu, 0xa6u, 0x00u, 0xaau, 0x00u, 0x24u, 0xd8u, 0xb6u}};
constexpr GUID kIidIDirectMusic8 = {
    0x2d3629f7u, 0x813du, 0x4939u, {0x85u, 0x08u, 0xf0u, 0x5cu, 0x6bu, 0x75u, 0xfdu, 0x97u}};
constexpr GUID kIidIDirectMusicLoader = {
    0x2ffaaca2u, 0x5dcau, 0x11d2u, {0xafu, 0xa6u, 0x00u, 0xaau, 0x00u, 0x24u, 0xd8u, 0xb6u}};
constexpr GUID kIidIDirectMusicLoader8 = {
    0x19e7c08cu, 0x0a44u, 0x4e6au, {0xa1u, 0x16u, 0x59u, 0x5au, 0x7cu, 0xd5u, 0xdeu, 0x8cu}};
constexpr GUID kIidIDirectMusicSegment2 = {
    0xd38894d1u, 0xc052u, 0x11d2u, {0x87u, 0x2fu, 0x00u, 0x60u, 0x08u, 0x93u, 0xb1u, 0xbdu}};
constexpr GUID kIidIDirectMusicSegment8 = {
    0xc6784488u, 0x41a3u, 0x418fu, {0xaau, 0x15u, 0xb3u, 0x50u, 0x93u, 0xbau, 0x42u, 0xd4u}};
constexpr GUID kIidIDirectMusicSegmentState = {
    0xa3afdcc7u, 0xd3eeu, 0x11d1u, {0xbcu, 0x8du, 0x00u, 0xa0u, 0xc9u, 0x22u, 0xe6u, 0xebu}};
constexpr GUID kIidIDirectMusicSegmentState8 = {
    0xa50e4730u, 0x0ae4u, 0x48a7u, {0x98u, 0x39u, 0xbcu, 0x04u, 0xbfu, 0xe0u, 0x77u, 0x72u}};
constexpr GUID kIidIDirectMusicPerformance2 = {
    0x6fc2cae0u, 0xbc78u, 0x11d2u, {0xafu, 0xa6u, 0x00u, 0xaau, 0x00u, 0x24u, 0xd8u, 0xb6u}};
constexpr GUID kIidIDirectMusicPerformance8 = {
    0x679c4137u, 0xc62eu, 0x4147u, {0xb2u, 0xb4u, 0x9du, 0x56u, 0x9au, 0xcbu, 0x25u, 0x4cu}};
constexpr GUID kIidIDirectMusicAudioPath = {
    0xc87631f5u, 0x23beu, 0x4986u, {0x88u, 0x36u, 0x05u, 0x83u, 0x2fu, 0xccu, 0x48u, 0xf9u}};
constexpr GUID kIidIDirectMusicCollection = {
    0xd2ac287cu, 0xb39bu, 0x11d1u, {0x87u, 0x04u, 0x00u, 0x60u, 0x08u, 0x93u, 0xb1u, 0xbdu}};

constexpr GUID kGuidPerfMasterTempo = {
    0xd2ac28b0u, 0xb39bu, 0x11d1u, {0x87u, 0x04u, 0x00u, 0x60u, 0x08u, 0x93u, 0xb1u, 0xbdu}};
constexpr GUID kGuidPerfMasterVolume = {
    0xd2ac28b1u, 0xb39bu, 0x11d1u, {0x87u, 0x04u, 0x00u, 0x60u, 0x08u, 0x93u, 0xb1u, 0xbdu}};

constexpr DWORD kDmusObjFilename = 1u << 4;
constexpr DWORD kDmusObjMemory = 1u << 10;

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
  virtual HRESULT STDMETHODCALLTYPE SetSearchDirectory(REFGUID, const wchar_t*, BOOL) = 0;
  virtual HRESULT STDMETHODCALLTYPE ScanDirectory(REFGUID, const wchar_t*, const wchar_t*) = 0;
  virtual HRESULT STDMETHODCALLTYPE CacheObject(IUnknown*) = 0;
  virtual HRESULT STDMETHODCALLTYPE ReleaseObject(IUnknown*) = 0;
  virtual HRESULT STDMETHODCALLTYPE ClearCache(REFGUID) = 0;
  virtual HRESULT STDMETHODCALLTYPE EnableCache(REFGUID, BOOL) = 0;
  virtual HRESULT STDMETHODCALLTYPE EnumObject(REFGUID, DWORD, DmusObjectDesc*) = 0;
  virtual void STDMETHODCALLTYPE CollectGarbage() = 0;
  virtual HRESULT STDMETHODCALLTYPE ReleaseObjectByUnknown(IUnknown*) = 0;
  virtual HRESULT STDMETHODCALLTYPE LoadObjectFromFile(REFGUID, REFIID, const wchar_t*, void**) = 0;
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

bool check(bool cond, const char* msg) {
  if (!cond) {
    std::fprintf(stderr, "[dmusic-harness] FAIL: %s\n", msg);
    return false;
  }
  return true;
}

void appendU16Le(std::vector<uint8_t>& buf, uint16_t v) {
  buf.push_back(static_cast<uint8_t>(v & 0xFFu));
  buf.push_back(static_cast<uint8_t>((v >> 8u) & 0xFFu));
}

void appendU32Le(std::vector<uint8_t>& buf, uint32_t v) {
  buf.push_back(static_cast<uint8_t>(v & 0xFFu));
  buf.push_back(static_cast<uint8_t>((v >> 8u) & 0xFFu));
  buf.push_back(static_cast<uint8_t>((v >> 16u) & 0xFFu));
  buf.push_back(static_cast<uint8_t>((v >> 24u) & 0xFFu));
}

std::vector<uint8_t> buildWaveSegmentBytes(uint32_t frames) {
  std::vector<uint8_t> wav;
  wav.insert(wav.end(), {'R', 'I', 'F', 'F', 0, 0, 0, 0, 'W', 'A', 'V', 'E'});
  wav.insert(wav.end(), {'f', 'm', 't', ' '});
  appendU32Le(wav, 16u);
  appendU16Le(wav, 1u);       // PCM
  appendU16Le(wav, 2u);       // stereo
  appendU32Le(wav, 48000u);   // sample rate
  appendU32Le(wav, 192000u);  // byte rate
  appendU16Le(wav, 4u);       // block align
  appendU16Le(wav, 16u);      // bits per sample
  wav.insert(wav.end(), {'d', 'a', 't', 'a'});
  appendU32Le(wav, frames * 4u);

  constexpr double kPi2 = 6.28318530717958647692;
  for (uint32_t i = 0u; i < frames; ++i) {
    const double s = std::sin(kPi2 * 440.0 * static_cast<double>(i) / 48000.0);
    const int16_t sample = static_cast<int16_t>(s * 12000.0);
    appendU16Le(wav, static_cast<uint16_t>(sample));
    appendU16Le(wav, static_cast<uint16_t>(sample));
  }
  const uint32_t riffLen = static_cast<uint32_t>(wav.size() - 8u);
  std::memcpy(wav.data() + 4u, &riffLen, 4u);
  return wav;
}

std::vector<uint8_t> buildSmfSegmentBytes() {
  // Format 0 SMF: ppq=480, tempo=120 BPM, short C4-E4-G4 arpeggio (750 ms total).
  const std::vector<uint8_t> track = {
      0x00, 0xFF, 0x51, 0x03, 0x07, 0xA1, 0x20,  // tempo 500000 us
      0x00, 0xC0, 0x00,                          // Program Change 0
      0x00, 0x90, 0x3C, 0x64,                    // NoteOn C4
      0x81, 0x70, 0x80, 0x3C, 0x00,              // dt=240 (250ms) NoteOff C4
      0x00, 0x90, 0x40, 0x64,                    // NoteOn E4
      0x81, 0x70, 0x80, 0x40, 0x00,              // dt=240 (250ms) NoteOff E4
      0x00, 0x90, 0x43, 0x64,                    // NoteOn G4
      0x81, 0x70, 0x80, 0x43, 0x00,              // dt=240 (250ms) NoteOff G4
      0x00, 0xFF, 0x2F, 0x00,                    // End of track
  };
  std::vector<uint8_t> smf = {
      'M', 'T', 'h', 'd', 0, 0, 0, 6, 0, 0, 0, 1, 0x01, 0xE0, 'M', 'T', 'r', 'k', 0, 0, 0, 0,
  };
  const uint32_t trLen = static_cast<uint32_t>(track.size());
  smf[18] = static_cast<uint8_t>((trLen >> 24u) & 0xFFu);
  smf[19] = static_cast<uint8_t>((trLen >> 16u) & 0xFFu);
  smf[20] = static_cast<uint8_t>((trLen >> 8u) & 0xFFu);
  smf[21] = static_cast<uint8_t>(trLen & 0xFFu);
  smf.insert(smf.end(), track.begin(), track.end());
  return smf;
}

std::vector<uint8_t> buildRiffDmsgBytes() {
  std::vector<uint8_t> dmsg;
  dmsg.insert(dmsg.end(), {'R', 'I', 'F', 'F', 0, 0, 0, 0, 'D', 'M', 'S', 'G'});
  dmsg.insert(dmsg.end(), {'s', 'e', 'g', 'h'});
  appendU32Le(dmsg, 16u);
  appendU32Le(dmsg, 0u);     // repeats
  appendU32Le(dmsg, 1536u);  // lengthMusicTime (2 beats)
  appendU32Le(dmsg, 0u);
  appendU32Le(dmsg, 0u);
  dmsg.insert(dmsg.end(), {'s', 'e', 'q', 't'});
  appendU32Le(dmsg, 16u);
  appendU32Le(dmsg, 12u);
  appendU32Le(dmsg, 384u);
  appendU32Le(dmsg, 240u);
  dmsg.push_back(0x90u);
  dmsg.push_back(0x40u);
  dmsg.push_back(0x50u);
  dmsg.push_back(0x00u);
  const uint32_t riffLen = static_cast<uint32_t>(dmsg.size() - 8u);
  std::memcpy(dmsg.data() + 4u, &riffLen, 4u);
  return dmsg;
}

DmusObjectDesc makeMemDesc(const GUID& clsid, std::vector<uint8_t>& buf) {
  DmusObjectDesc d{};
  d.dwSize = sizeof(d);
  d.dwValidData = kDmusObjMemory;
  d.guidClass = clsid;
  d.llMemLength = static_cast<int64_t>(buf.size());
  d.pbMemData = buf.data();
  return d;
}

}  // namespace

int main() {
  const HRESULT coHr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
  if (!check(SUCCEEDED(coHr) || coHr == RPC_E_CHANGED_MODE, "CoInitializeEx failed")) {
    return 1;
  }

  HMODULE modLoader = LoadLibraryA("dmloader.dll");
  HMODULE modIme = LoadLibraryA("dmime.dll");
  HMODULE modDmusic = LoadLibraryA("dmusic.dll");
  HMODULE modSynth = LoadLibraryA("dmsynth.dll");
  if (!check(modLoader && modIme && modDmusic && modSynth,
             "LoadLibraryA DirectMusic DLLs failed")) {
    if (modSynth) FreeLibrary(modSynth);
    if (modDmusic) FreeLibrary(modDmusic);
    if (modIme) FreeLibrary(modIme);
    if (modLoader) FreeLibrary(modLoader);
    CoUninitialize();
    return 1;
  }

  using RegFn = HRESULT(WINAPI*)();
  auto regLoader = reinterpret_cast<RegFn>(GetProcAddress(modLoader, "DllRegisterServer"));
  auto regIme = reinterpret_cast<RegFn>(GetProcAddress(modIme, "DllRegisterServer"));
  if (!check(regLoader && SUCCEEDED(regLoader()) && regIme && SUCCEEDED(regIme()),
             "DllRegisterServer failed for dmloader/dmime")) {
    FreeLibrary(modSynth);
    FreeLibrary(modDmusic);
    FreeLibrary(modIme);
    FreeLibrary(modLoader);
    CoUninitialize();
    return 1;
  }

  IDirectMusicLoader8Com* loader = nullptr;
  IDirectMusicPerformance8Com* perf = nullptr;
  if (!check(
          SUCCEEDED(CoCreateInstance(kClsidDirectMusicLoader, nullptr, CLSCTX_INPROC_SERVER,
                                     kIidIDirectMusicLoader8, reinterpret_cast<void**>(&loader))) &&
              loader != nullptr,
          "CoCreateInstance(IDirectMusicLoader8) failed") ||
      !check(SUCCEEDED(CoCreateInstance(kClsidDirectMusicPerformance, nullptr, CLSCTX_INPROC_SERVER,
                                        kIidIDirectMusicPerformance8,
                                        reinterpret_cast<void**>(&perf))) &&
                 perf != nullptr,
             "CoCreateInstance(IDirectMusicPerformance8) failed")) {
    if (perf) perf->Release();
    if (loader) loader->Release();
    FreeLibrary(modSynth);
    FreeLibrary(modDmusic);
    FreeLibrary(modIme);
    FreeLibrary(modLoader);
    CoUninitialize();
    return 1;
  }

  if (!check(SUCCEEDED(perf->InitAudio(nullptr, nullptr, nullptr, 1u, 64u, 0u, nullptr)),
             "IDirectMusicPerformance8::InitAudio failed")) {
    perf->Release();
    loader->Release();
    FreeLibrary(modSynth);
    FreeLibrary(modDmusic);
    FreeLibrary(modIme);
    FreeLibrary(modLoader);
    CoUninitialize();
    return 1;
  }

  // Verify corrected IIDs (including legacy DX6/DX7 IIDs) and @36 DownloadInstrument stack balance.
  {
    using GetClassObjFn = HRESULT(WINAPI*)(REFCLSID, REFIID, void**);
    auto fnDmusGco =
        reinterpret_cast<GetClassObjFn>(GetProcAddress(modDmusic, "DllGetClassObject"));
    IClassFactory* dmCf = nullptr;
    IUnknown* dm8 = nullptr;
    IUnknown* dm1 = nullptr;
    IUnknown* dm2 = nullptr;
    IUnknown* perf2 = nullptr;
    IUnknown* legacyLoader = nullptr;
    IDirectMusicAudioPath8Com* defPath = nullptr;
    IUnknown* pathByIid = nullptr;
    IUnknown* downInst = nullptr;
    IUnknown* portOut = nullptr;
    DWORD grpOut = 0u;
    DWORD mchOut = 0u;
    const HRESULT hrDl =
        perf->DownloadInstrument(nullptr, 0u, &downInst, nullptr, 0u, &portOut, &grpOut, &mchOut);
    const bool abiOk =
        fnDmusGco != nullptr &&
        SUCCEEDED(
            fnDmusGco(kClsidDirectMusic, IID_IClassFactory, reinterpret_cast<void**>(&dmCf))) &&
        dmCf != nullptr &&
        SUCCEEDED(
            dmCf->CreateInstance(nullptr, kIidIDirectMusic8, reinterpret_cast<void**>(&dm8))) &&
        dm8 != nullptr &&
        SUCCEEDED(dm8->QueryInterface(kIidIDirectMusic, reinterpret_cast<void**>(&dm1))) &&
        dm1 != nullptr &&
        SUCCEEDED(dm8->QueryInterface(kIidIDirectMusic2, reinterpret_cast<void**>(&dm2))) &&
        dm2 != nullptr &&
        SUCCEEDED(
            perf->QueryInterface(kIidIDirectMusicPerformance2, reinterpret_cast<void**>(&perf2))) &&
        perf2 != nullptr &&
        SUCCEEDED(loader->QueryInterface(kIidIDirectMusicLoader,
                                         reinterpret_cast<void**>(&legacyLoader))) &&
        legacyLoader != nullptr && SUCCEEDED(perf->GetDefaultAudioPath(&defPath)) &&
        defPath != nullptr &&
        SUCCEEDED(defPath->QueryInterface(kIidIDirectMusicAudioPath,
                                          reinterpret_cast<void**>(&pathByIid))) &&
        pathByIid != nullptr && (hrDl == E_NOTIMPL || hrDl == E_POINTER || SUCCEEDED(hrDl)) &&
        downInst == nullptr && portOut == nullptr;
    if (pathByIid) pathByIid->Release();
    if (defPath) defPath->Release();
    if (legacyLoader) legacyLoader->Release();
    if (perf2) perf2->Release();
    if (dm2) dm2->Release();
    if (dm1) dm1->Release();
    if (dm8) dm8->Release();
    if (dmCf) dmCf->Release();
    if (!check(abiOk, "DirectMusic IID / DownloadInstrument@36 ABI check failed")) {
      perf->CloseDown();
      perf->Release();
      loader->Release();
      FreeLibrary(modSynth);
      FreeLibrary(modDmusic);
      FreeLibrary(modIme);
      FreeLibrary(modLoader);
      CoUninitialize();
      return 1;
    }
  }

  const int32_t volMb = -300;
  const float tempoScale = 1.25f;
  float gotTempo = 0.0f;
  int32_t gotVolMb = 0;
  if (!check(
          SUCCEEDED(perf->SetGlobalParam(kGuidPerfMasterVolume, &volMb, sizeof(volMb))) &&
              SUCCEEDED(
                  perf->SetGlobalParam(kGuidPerfMasterTempo, &tempoScale, sizeof(tempoScale))) &&
              SUCCEEDED(perf->GetGlobalParam(kGuidPerfMasterTempo, &gotTempo, sizeof(gotTempo))) &&
              SUCCEEDED(perf->GetGlobalParam(kGuidPerfMasterVolume, &gotVolMb, sizeof(gotVolMb))) &&
              std::fabs(gotTempo - 1.25f) < 0.01f && gotVolMb == -300,
          "SetGlobalParam/GetGlobalParam failed")) {
    perf->CloseDown();
    perf->Release();
    loader->Release();
    FreeLibrary(modSynth);
    FreeLibrary(modDmusic);
    FreeLibrary(modIme);
    FreeLibrary(modLoader);
    CoUninitialize();
    return 1;
  }

  // Test 1: RIFF WAVE segment (36,000 frames = 0.75 s 440 Hz stereo sine) -> AUHAL / WAV tap.
  constexpr uint32_t kWaveFrames = 36000u;
  auto wavBytes = buildWaveSegmentBytes(kWaveFrames);
  DmusObjectDesc wavDesc = makeMemDesc(kClsidDirectMusicSegment, wavBytes);
  IDirectMusicSegment8Com* waveSeg = nullptr;
  IDirectMusicSegmentState8Com* waveState = nullptr;
  if (!check(SUCCEEDED(loader->GetObject(&wavDesc, kIidIDirectMusicSegment8,
                                         reinterpret_cast<void**>(&waveSeg))) &&
                 waveSeg != nullptr &&
                 SUCCEEDED(perf->PlaySegmentEx(waveSeg, nullptr, nullptr, 0u, 0, &waveState,
                                               nullptr, nullptr)) &&
                 waveState != nullptr && perf->IsPlaying(waveSeg, waveState) == S_OK,
             "PlaySegmentEx(RIFF WAVE) failed")) {
    if (waveState) waveState->Release();
    if (waveSeg) waveSeg->Release();
    perf->CloseDown();
    perf->Release();
    loader->Release();
    FreeLibrary(modSynth);
    FreeLibrary(modDmusic);
    FreeLibrary(modIme);
    FreeLibrary(modLoader);
    CoUninitialize();
    return 1;
  }
  Sleep(650u);
  {
    IUnknown* seg2 = nullptr;
    IUnknown* st1 = nullptr;
    IUnknown* stByIid = nullptr;
    const bool stOk = SUCCEEDED(waveSeg->QueryInterface(kIidIDirectMusicSegment2,
                                                        reinterpret_cast<void**>(&seg2))) &&
                      seg2 != nullptr &&
                      SUCCEEDED(waveState->QueryInterface(kIidIDirectMusicSegmentState,
                                                          reinterpret_cast<void**>(&st1))) &&
                      st1 != nullptr &&
                      SUCCEEDED(waveState->QueryInterface(kIidIDirectMusicSegmentState8,
                                                          reinterpret_cast<void**>(&stByIid))) &&
                      stByIid != nullptr;
    if (stByIid) stByIid->Release();
    if (st1) st1->Release();
    if (seg2) seg2->Release();
    if (!check(stOk, "QueryInterface(Segment2/SegmentState/SegmentState8) failed")) {
      waveState->Release();
      waveSeg->Release();
      perf->CloseDown();
      perf->Release();
      loader->Release();
      FreeLibrary(modSynth);
      FreeLibrary(modDmusic);
      FreeLibrary(modIme);
      FreeLibrary(modLoader);
      CoUninitialize();
      return 1;
    }
  }
  (void)perf->StopEx(waveSeg, 0, 0u);
  if (!check(perf->IsPlaying(waveSeg, waveState) == S_FALSE, "StopEx(WAVE) left playing")) {
    waveState->Release();
    waveSeg->Release();
    perf->CloseDown();
    perf->Release();
    loader->Release();
    FreeLibrary(modSynth);
    FreeLibrary(modDmusic);
    FreeLibrary(modIme);
    FreeLibrary(modLoader);
    CoUninitialize();
    return 1;
  }
  waveState->Release();
  waveSeg->Release();

  // Test 2: SMF MIDI segment -> DLSSynth sequencer.
  auto smfBytes = buildSmfSegmentBytes();
  DmusObjectDesc smfDesc = makeMemDesc(kClsidDirectMusicSegment, smfBytes);
  IDirectMusicSegment8Com* midiSeg = nullptr;
  IDirectMusicSegmentState8Com* midiState = nullptr;
  if (!check(SUCCEEDED(loader->GetObject(&smfDesc, kIidIDirectMusicSegment8,
                                         reinterpret_cast<void**>(&midiSeg))) &&
                 midiSeg != nullptr && SUCCEEDED(midiSeg->Download(perf)) &&
                 SUCCEEDED(perf->PlaySegmentEx(midiSeg, nullptr, nullptr, 0u, 0, &midiState,
                                               nullptr, nullptr)) &&
                 midiState != nullptr && perf->IsPlaying(midiSeg, midiState) == S_OK,
             "PlaySegmentEx(SMF MIDI) failed")) {
    if (midiState) midiState->Release();
    if (midiSeg) midiSeg->Release();
    perf->CloseDown();
    perf->Release();
    loader->Release();
    FreeLibrary(modSynth);
    FreeLibrary(modDmusic);
    FreeLibrary(modIme);
    FreeLibrary(modLoader);
    CoUninitialize();
    return 1;
  }
  Sleep(350u);
  (void)perf->StopEx(midiSeg, 0, 0u);
  (void)midiSeg->Unload(perf);
  midiState->Release();
  midiSeg->Release();

  // Test 3: RIFF DMSG segment + RIFF DLS collection.
  auto dmsgBytes = buildRiffDmsgBytes();
  DmusObjectDesc dmsgDesc = makeMemDesc(kClsidDirectMusicSegment, dmsgBytes);
  IDirectMusicSegment8Com* dmsgSeg = nullptr;
  int32_t dmsgLen = 0;
  if (!check(SUCCEEDED(loader->GetObject(&dmsgDesc, kIidIDirectMusicSegment8,
                                         reinterpret_cast<void**>(&dmsgSeg))) &&
                 dmsgSeg != nullptr && SUCCEEDED(dmsgSeg->GetLength(&dmsgLen)) && dmsgLen == 1536,
             "RIFF DMSG segment load/GetLength failed")) {
    if (dmsgSeg) dmsgSeg->Release();
    perf->CloseDown();
    perf->Release();
    loader->Release();
    FreeLibrary(modSynth);
    FreeLibrary(modDmusic);
    FreeLibrary(modIme);
    FreeLibrary(modLoader);
    CoUninitialize();
    return 1;
  }
  dmsgSeg->Release();

  // Test 3b: File-based loading via DMUS_OBJ_FILENAME (0x10) and LoadObjectFromFile.
  {
    wchar_t tmpPath[MAX_PATH]{};
    const DWORD nChars = GetTempPathW(MAX_PATH, tmpPath);
    if (!check(nChars > 0u && nChars + 24u < MAX_PATH, "GetTempPathW failed")) {
      perf->CloseDown();
      perf->Release();
      loader->Release();
      FreeLibrary(modSynth);
      FreeLibrary(modDmusic);
      FreeLibrary(modIme);
      FreeLibrary(modLoader);
      CoUninitialize();
      return 1;
    }
    std::wcsncat(tmpPath, L"dxca_dmusic_test.sgt", MAX_PATH - nChars - 1u);
    HANDLE hTmp = CreateFileW(tmpPath, GENERIC_WRITE, 0u, nullptr, CREATE_ALWAYS,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
    DWORD written = 0u;
    const BOOL wrote = (hTmp != INVALID_HANDLE_VALUE) &&
                       WriteFile(hTmp, dmsgBytes.data(), static_cast<DWORD>(dmsgBytes.size()),
                                 &written, nullptr) &&
                       written == dmsgBytes.size();
    if (hTmp != INVALID_HANDLE_VALUE) CloseHandle(hTmp);
    DmusObjectDesc fileDesc{};
    fileDesc.dwSize = sizeof(fileDesc);
    fileDesc.dwValidData = kDmusObjFilename;
    fileDesc.guidClass = kClsidDirectMusicSegment;
    std::wcsncpy(fileDesc.wszFileName, tmpPath, MAX_PATH - 1u);
    IDirectMusicSegment8Com* fileSeg1 = nullptr;
    IDirectMusicSegment8Com* fileSeg2 = nullptr;
    int32_t fLen1 = 0;
    int32_t fLen2 = 0;
    const bool fileOk =
        wrote &&
        SUCCEEDED(loader->GetObject(&fileDesc, kIidIDirectMusicSegment8,
                                    reinterpret_cast<void**>(&fileSeg1))) &&
        fileSeg1 != nullptr && SUCCEEDED(fileSeg1->GetLength(&fLen1)) && fLen1 == 1536 &&
        SUCCEEDED(loader->LoadObjectFromFile(kClsidDirectMusicSegment, kIidIDirectMusicSegment8,
                                             tmpPath, reinterpret_cast<void**>(&fileSeg2))) &&
        fileSeg2 != nullptr && SUCCEEDED(fileSeg2->GetLength(&fLen2)) && fLen2 == 1536;
    if (fileSeg2) fileSeg2->Release();
    if (fileSeg1) fileSeg1->Release();
    DeleteFileW(tmpPath);
    if (!check(fileOk, "DMUS_OBJ_FILENAME (0x10) / LoadObjectFromFile failed")) {
      perf->CloseDown();
      perf->Release();
      loader->Release();
      FreeLibrary(modSynth);
      FreeLibrary(modDmusic);
      FreeLibrary(modIme);
      FreeLibrary(modLoader);
      CoUninitialize();
      return 1;
    }
  }

  std::vector<uint8_t> dlsBytes = {'R', 'I', 'F', 'F', 16, 0, 0, 0, 'D', 'L', 'S', ' ',
                                   'c', 'o', 'l', 'h', 4,  0, 0, 0, 2,   0,   0,   0};
  DmusObjectDesc dlsDesc = makeMemDesc(kClsidDirectMusicCollection, dlsBytes);
  IDirectMusicCollection8Com* coll = nullptr;
  if (!check(SUCCEEDED(loader->GetObject(&dlsDesc, kIidIDirectMusicCollection,
                                         reinterpret_cast<void**>(&coll))) &&
                 coll != nullptr,
             "RIFF DLS collection load failed")) {
    perf->CloseDown();
    perf->Release();
    loader->Release();
    FreeLibrary(modSynth);
    FreeLibrary(modDmusic);
    FreeLibrary(modIme);
    FreeLibrary(modLoader);
    CoUninitialize();
    return 1;
  }
  DWORD patchNum = 0u;
  (void)coll->EnumInstrument(0u, &patchNum, nullptr, 0u);

  // Exercise newly implemented DirectMusic APIs (GetInstrument, DownloadInstrument,
  // AllocPMsg/ClonePMsg/FreePMsg, MIDIToMusic/MusicToMIDI, TimeToRhythm/RhythmToTime,
  // CreateMusicBuffer, CreatePort, GetMasterClock, GetTrackGroup, Compose, GetSegmentState).
  {
    IUnknown* inst = nullptr;
    IUnknown* downInst = nullptr;
    IUnknown* portOut = nullptr;
    DWORD grpOut = 99u;
    DWORD mchOut = 99u;
    const bool instOk = SUCCEEDED(coll->GetInstrument(0u, &inst)) && inst != nullptr &&
                        SUCCEEDED(perf->DownloadInstrument(inst, 19u, &downInst, nullptr, 0u,
                                                           &portOut, &grpOut, &mchOut)) &&
                        downInst != nullptr && portOut != nullptr && grpOut == 1u && mchOut == 3u;
    if (portOut) portOut->Release();
    if (downInst) downInst->Release();
    if (inst) inst->Release();

    void* pmsg = nullptr;
    void* pmsgCopy = nullptr;
    bool pmsgOk = SUCCEEDED(perf->AllocPMsg(32u, &pmsg)) && pmsg != nullptr;
    if (pmsgOk) {
      static_cast<uint8_t*>(pmsg)[12] = 0x5Au;
      pmsgOk = SUCCEEDED(perf->ClonePMsg(pmsg, &pmsgCopy)) && pmsgCopy != nullptr &&
               static_cast<uint8_t*>(pmsgCopy)[12] == 0x5Au &&
               SUCCEEDED(perf->FreePMsg(pmsgCopy)) && SUCCEEDED(perf->FreePMsg(pmsg));
    }

    WORD musVal = 0u;
    BYTE midiVal = 0u;
    const bool musicConvOk =
        SUCCEEDED(perf->MIDIToMusic(60u, nullptr, 0u, 0u, &musVal)) && musVal == 60u &&
        SUCCEEDED(perf->MusicToMIDI(musVal, nullptr, 0u, 0u, &midiVal)) && midiVal == 60u;

    struct DmusTimeSigLocal {
      int32_t mtTime;
      uint8_t bBeatsPerMeasure;
      uint8_t bBeat;
      uint16_t wGridsPerBeat;
    } ts{0, 4u, 4u, 4u};
    int32_t mt = 0;
    WORD mOut = 0u;
    BYTE bOut = 0u;
    BYTE gOut = 0u;
    short offOut = 0;
    const bool rhythmOk = SUCCEEDED(perf->RhythmToTime(2u, 1u, 2u, 12, &ts, &mt)) && mt > 0 &&
                          SUCCEEDED(perf->TimeToRhythm(mt, &ts, &mOut, &bOut, &gOut, &offOut)) &&
                          mOut == 2u && bOut == 1u && gOut == 2u && offOut == 12;

    using GetClassObjFn = HRESULT(WINAPI*)(REFCLSID, REFIID, void**);
    auto fnDmusGco =
        reinterpret_cast<GetClassObjFn>(GetProcAddress(modDmusic, "DllGetClassObject"));
    IClassFactory* dmCf = nullptr;
    IDirectMusic8Com* dm8 = nullptr;
    IUnknown* mbuf = nullptr;
    IUnknown* mport = nullptr;
    IUnknown* mclk = nullptr;
    GUID clkGuid{};
    bool dm8Ok = fnDmusGco != nullptr &&
                 SUCCEEDED(fnDmusGco(kClsidDirectMusic, IID_IClassFactory,
                                     reinterpret_cast<void**>(&dmCf))) &&
                 dmCf != nullptr &&
                 SUCCEEDED(dmCf->CreateInstance(nullptr, kIidIDirectMusic8,
                                                reinterpret_cast<void**>(&dm8))) &&
                 dm8 != nullptr && SUCCEEDED(dm8->CreateMusicBuffer(nullptr, &mbuf, nullptr)) &&
                 mbuf != nullptr && SUCCEEDED(dm8->CreatePort(GUID{}, nullptr, &mport, nullptr)) &&
                 mport != nullptr && SUCCEEDED(dm8->GetMasterClock(&clkGuid, &mclk)) &&
                 mclk != nullptr;
    if (dm8Ok && mbuf) {
      // Exact dmusicc.h IDirectMusicBuffer vtable (16 slots: GetStartTime at slot 10, SetUsedBytes at 15).
      struct IDirectMusicBufferVerify : public IUnknown {
        virtual HRESULT STDMETHODCALLTYPE Flush() = 0;
        virtual HRESULT STDMETHODCALLTYPE TotalTime(int64_t*) = 0;
        virtual HRESULT STDMETHODCALLTYPE PackStructured(int64_t, DWORD, DWORD) = 0;
        virtual HRESULT STDMETHODCALLTYPE PackUnstructured(int64_t, DWORD, DWORD, uint8_t*) = 0;
        virtual HRESULT STDMETHODCALLTYPE ResetReadPtr() = 0;
        virtual HRESULT STDMETHODCALLTYPE GetNextEvent(int64_t*, DWORD*, DWORD*, uint8_t**) = 0;
        virtual HRESULT STDMETHODCALLTYPE GetRawBufferPtr(uint8_t**) = 0;
        virtual HRESULT STDMETHODCALLTYPE GetStartTime(int64_t*) = 0;
        virtual HRESULT STDMETHODCALLTYPE GetUsedBytes(DWORD*) = 0;
        virtual HRESULT STDMETHODCALLTYPE GetMaxBytes(DWORD*) = 0;
        virtual HRESULT STDMETHODCALLTYPE GetBufferFormat(GUID*) = 0;
        virtual HRESULT STDMETHODCALLTYPE SetStartTime(int64_t) = 0;
        virtual HRESULT STDMETHODCALLTYPE SetUsedBytes(DWORD) = 0;
      };
      auto* mb = static_cast<IDirectMusicBufferVerify*>(mbuf);
      uint8_t* rawPtr = nullptr;
      int64_t stTime = -1;
      DWORD usedB = 999u;
      DWORD maxB = 0u;
      GUID fmtG{};
      dm8Ok = SUCCEEDED(mb->GetRawBufferPtr(&rawPtr)) && rawPtr != nullptr &&
              SUCCEEDED(mb->SetStartTime(1234567LL)) && SUCCEEDED(mb->GetStartTime(&stTime)) &&
              stTime == 1234567LL && SUCCEEDED(mb->SetUsedBytes(16u)) &&
              SUCCEEDED(mb->GetUsedBytes(&usedB)) && usedB == 16u &&
              SUCCEEDED(mb->GetMaxBytes(&maxB)) && maxB >= 1024u &&
              SUCCEEDED(mb->GetBufferFormat(&fmtG));
    }
    if (mclk) mclk->Release();
    if (mport) mport->Release();
    if (mbuf) mbuf->Release();
    if (dm8) dm8->Release();
    if (dmCf) dmCf->Release();

    IDirectMusicSegment8Com* segTest = nullptr;
    DmusObjectDesc segD{};
    segD.dwSize = sizeof(segD);
    segD.dwValidData = kDmusObjMemory;
    segD.guidClass = kClsidDirectMusicSegment;
    segD.llMemLength = static_cast<int64_t>(dmsgBytes.size());
    segD.pbMemData = dmsgBytes.data();
    DWORD grpBits = 0u;
    IUnknown* composedSeg = nullptr;
    IDirectMusicSegmentState8Com* curSt = nullptr;
    const HRESULT hrCurSt = perf->GetSegmentState(&curSt, 0);
    if (curSt) curSt->Release();
    const bool segApiOk = SUCCEEDED(loader->GetObject(&segD, kIidIDirectMusicSegment8,
                                                      reinterpret_cast<void**>(&segTest))) &&
                          segTest != nullptr &&
                          SUCCEEDED(segTest->GetTrackGroup(segTest, &grpBits)) && grpBits == 1u &&
                          SUCCEEDED(segTest->Compose(0, nullptr, nullptr, &composedSeg)) &&
                          composedSeg != nullptr && hrCurSt != E_NOTIMPL;
    if (composedSeg) composedSeg->Release();
    if (segTest) segTest->Release();

    if (!check(instOk && pmsgOk && musicConvOk && rhythmOk && dm8Ok && segApiOk,
               "Extended DirectMusic COM APIs (PMsg/Rhythm/MIDI/Port/Clock/Compose) failed")) {
      coll->Release();
      perf->CloseDown();
      perf->Release();
      loader->Release();
      FreeLibrary(modSynth);
      FreeLibrary(modDmusic);
      FreeLibrary(modIme);
      FreeLibrary(modLoader);
      CoUninitialize();
      return 1;
    }
  }
  coll->Release();

  // Exercise satellite DirectMusic DLLs (dmband, dmcompos, dmscript, dmstyle) COM registration & instantiation.
  {
    using GetClassObjFn = HRESULT(WINAPI*)(REFCLSID, REFIID, void**);
    using CanUnloadFn = HRESULT(WINAPI*)();
    const struct {
      const char* dll;
      GUID clsid;
    } satDlls[] = {
        {"dmband.dll", kClsidDirectMusicBand},
        {"dmcompos.dll", kClsidDirectMusicChordMap},
        {"dmscript.dll", kClsidDirectMusicScript},
        {"dmstyle.dll", kClsidDirectMusicStyle},
    };
    for (const auto& s : satDlls) {
      HMODULE hm = LoadLibraryA(s.dll);
      auto regSat = hm ? reinterpret_cast<RegFn>(GetProcAddress(hm, "DllRegisterServer")) : nullptr;
      auto gcoSat =
          hm ? reinterpret_cast<GetClassObjFn>(GetProcAddress(hm, "DllGetClassObject")) : nullptr;
      auto canSat =
          hm ? reinterpret_cast<CanUnloadFn>(GetProcAddress(hm, "DllCanUnloadNow")) : nullptr;
      IClassFactory* cf = nullptr;
      IUnknown* obj = nullptr;
      const bool satOk =
          hm != nullptr && regSat != nullptr && SUCCEEDED(regSat()) && gcoSat != nullptr &&
          canSat != nullptr &&
          SUCCEEDED(gcoSat(s.clsid, IID_IClassFactory, reinterpret_cast<void**>(&cf))) &&
          cf != nullptr &&
          SUCCEEDED(cf->CreateInstance(nullptr, IID_IUnknown, reinterpret_cast<void**>(&obj))) &&
          obj != nullptr;
      if (obj) obj->Release();
      if (cf) cf->Release();
      const bool canUnloadOk = satOk && (canSat() == S_OK);
      if (hm) FreeLibrary(hm);
      if (!check(canUnloadOk, "DirectMusic satellite DLL COM lifecycle failed")) {
        perf->CloseDown();
        perf->Release();
        loader->Release();
        FreeLibrary(modSynth);
        FreeLibrary(modDmusic);
        FreeLibrary(modIme);
        FreeLibrary(modLoader);
        CoUninitialize();
        return 1;
      }
    }
  }

  (void)perf->CloseDown();
  perf->Release();
  loader->Release();
  FreeLibrary(modSynth);
  FreeLibrary(modDmusic);
  FreeLibrary(modIme);
  FreeLibrary(modLoader);
  CoUninitialize();

  std::printf("[dmusic-harness] PASS wave_frames=%u midi_events=ok dmsg_len=%d tempo=%.2f\n",
              static_cast<unsigned>(kWaveFrames), static_cast<int>(dmsgLen),
              static_cast<double>(gotTempo));
  return 0;
}
