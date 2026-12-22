// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mmreg.h>
#include <objbase.h>

#include "dxca/audio_c.h"
#include "dxca/id_space.h"
#include "dxca/shared_planes.h"
#include "pe_com_reg.hpp"
#include "winedxca_pe.h"
#include "xact_core.hpp"

#define DXCA_ABI_CHECK_XACT
#include "generated/abi_constants_check.generated.hpp"

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <memory>
#include <new>
#include <string>
#include <vector>

#ifndef DXCA_XACT_MAJOR
#define DXCA_XACT_MAJOR 3
#endif
#ifndef DXCA_XACT_MINOR
#define DXCA_XACT_MINOR 7
#endif

#define DXCA_XACT_LEGACY20 (DXCA_XACT_MAJOR == 2 && DXCA_XACT_MINOR <= 4)
#define DXCA_XACT_IS_V3 (DXCA_XACT_MAJOR >= 3)
#define DXCA_XACT_V3_HAS_OUTPUT_VOICES (DXCA_XACT_MAJOR == 3 && DXCA_XACT_MINOR >= 5)

namespace dxca::xact::com {

using namespace dxca::xact;

inline constexpr uint32_t kXactVoiceBase = DXCA_XACT_VOICE_BASE;
inline constexpr uint32_t kXactMaxVoices = DXCA_XACT_VOICE_COUNT;
inline constexpr uint32_t kXactBufferBase = DXCA_XACT_BUFFER_BASE;
inline constexpr uint32_t kXactBufferPoolCount = DXCA_XACT_BUFFER_COUNT;

struct XactVersionIds {
  GUID engineClsid;
  GUID auditionClsid;
  GUID debugClsid;
  GUID engineIid;
};

inline constexpr GUID kIidIXact3Engine30 = {
    0x9e33f661u, 0x2d07u, 0x43ecu, {0x97u, 0x04u, 0xbbu, 0xcbu, 0x71u, 0xa5u, 0x49u, 0x72u}};
inline constexpr GUID kIidIXact3Engine31 = {
    0xe72c1b9au, 0xd717u, 0x41c0u, {0x81u, 0xa6u, 0x50u, 0xebu, 0x56u, 0xe8u, 0x06u, 0x49u}};
inline constexpr GUID kIidIXact3Engine35 = {
    0xb1ee676au, 0xd9cdu, 0x4d2au, {0x89u, 0xa8u, 0xfau, 0x53u, 0xebu, 0x9eu, 0x48u, 0x0bu}};

inline constexpr GUID kClsidXact3Audition = {
    0x9ecdd80du, 0x0e81u, 0x40d8u, {0x89u, 0x03u, 0x2bu, 0xf7u, 0xb1u, 0x31u, 0xacu, 0x43u}};
inline constexpr GUID kClsidXact3Debug = {
    0x02860630u, 0xbf3bu, 0x42a8u, {0xb1u, 0x4eu, 0x91u, 0xedu, 0xa2u, 0xf5u, 0x1eu, 0xa5u}};

inline constexpr GUID kClsidXact3[8] = {
    {0x3b80ee2au,
     0xb0f5u,
     0x4780u,
     {0x9eu, 0x30u, 0x90u, 0xcbu, 0x39u, 0x68u, 0x5bu, 0x03u}},  // 3_0
    {0x962f5027u,
     0x99beu,
     0x4692u,
     {0xa4u, 0x68u, 0x85u, 0x80u, 0x2cu, 0xf8u, 0xdeu, 0x61u}},  // 3_1
    {0xd3332f02u,
     0x3dd0u,
     0x4de9u,
     {0x9au, 0xecu, 0x20u, 0xd8u, 0x5cu, 0x41u, 0x11u, 0xb6u}},  // 3_2
    {0x94c1affau,
     0x66e7u,
     0x4961u,
     {0x95u, 0x21u, 0xcfu, 0xdeu, 0xf3u, 0x12u, 0x8du, 0x4fu}},  // 3_3
    {0x0977d092u,
     0x2d95u,
     0x4e43u,
     {0x8du, 0x42u, 0x9du, 0xdcu, 0xc2u, 0x54u, 0x5eu, 0xd5u}},  // 3_4
    {0x074b110fu,
     0x7f58u,
     0x4743u,
     {0xaeu, 0xa5u, 0x12u, 0xf1u, 0x5bu, 0x50u, 0x74u, 0xedu}},  // 3_5
    {0x248d8a3bu,
     0x6256u,
     0x44d3u,
     {0xa0u, 0x18u, 0x2au, 0xc9u, 0x6cu, 0x45u, 0x9fu, 0x47u}},  // 3_6
    {0xbcc782bcu,
     0x6492u,
     0x4c22u,
     {0x8cu, 0x35u, 0xf5u, 0xd7u, 0x2fu, 0xe7u, 0x3cu, 0x6eu}},  // 3_7
};

inline constexpr XactVersionIds kXact2Ids[11] = {
    // 2_0
    {{0x0aa000aau, 0xf404u, 0x11d9u, {0xbdu, 0x7au, 0x00u, 0x10u, 0xdcu, 0x4fu, 0x8fu, 0x81u}},
     {0x0aa000abu, 0xf404u, 0x11d9u, {0xbdu, 0x7au, 0x00u, 0x10u, 0xdcu, 0x4fu, 0x8fu, 0x81u}},
     {0x0aa000acu, 0xf404u, 0x11d9u, {0xbdu, 0x7au, 0x00u, 0x10u, 0xdcu, 0x4fu, 0x8fu, 0x81u}},
     {0x0aa000a0u, 0xf404u, 0x11d9u, {0xbdu, 0x7au, 0x00u, 0x10u, 0xdcu, 0x4fu, 0x8fu, 0x81u}}},
    // 2_1
    {{0x1f1b577eu, 0x5e5au, 0x4e8au, {0xbau, 0x73u, 0xc6u, 0x57u, 0xeau, 0x8eu, 0x85u, 0x98u}},
     {0xfcecc8beu, 0xb09au, 0x48cbu, {0x92u, 0x08u, 0x95u, 0xa7u, 0xedu, 0x45u, 0x82u, 0xa6u}},
     {0x2b4a46bbu, 0xae7au, 0x4072u, {0xaeu, 0x18u, 0x11u, 0x28u, 0x15u, 0x4fu, 0xbau, 0x97u}},
     {0x7cdd1894u, 0x643bu, 0x4168u, {0x83u, 0x6fu, 0xd1u, 0x9du, 0x59u, 0xd0u, 0xceu, 0x53u}}},
    // 2_2
    {{0xc60fae90u, 0x4183u, 0x4a3fu, {0xb2u, 0xf7u, 0xacu, 0x1du, 0xc4u, 0x9bu, 0x0eu, 0x5cu}},
     {0x4cb2112cu, 0x62e9u, 0x43fcu, {0x8du, 0x9du, 0x6cu, 0xa0u, 0x8cu, 0xedu, 0x45u, 0xf1u}},
     {0x3ec76fdcu, 0xb626u, 0x43fbu, {0xbeu, 0x22u, 0x9bu, 0x43u, 0x10u, 0xd0u, 0x6bu, 0x96u}},
     {0x9c454686u, 0xb827u, 0x4e5eu, {0x88u, 0xd9u, 0x5bu, 0x99u, 0xd6u, 0x6bu, 0x02u, 0x2fu}}},
    // 2_3
    {{0x1138472bu, 0xd187u, 0x44e9u, {0x81u, 0xf2u, 0xaeu, 0x1bu, 0x0eu, 0x77u, 0x85u, 0xf1u}},
     {0x07fb2b69u, 0x0ee4u, 0x4eeeu, {0xbbu, 0xe8u, 0xc7u, 0x62u, 0x89u, 0x79u, 0x87u, 0x17u}},
     {0x9ebf716au, 0x4c83u, 0x4db0u, {0x9au, 0x5au, 0xc7u, 0x27u, 0xdeu, 0x92u, 0xb2u, 0x73u}},
     {0xb28629f1u, 0x0cb0u, 0x47bcu, {0xb4u, 0x6au, 0xa2u, 0xa1u, 0xa7u, 0x29u, 0x6fu, 0x02u}}},
    // 2_4
    {{0xbc3e0fc6u, 0x2e0du, 0x4c45u, {0xbcu, 0x61u, 0xd9u, 0xc3u, 0x28u, 0x31u, 0x9bu, 0xd8u}},
     {0x30bad9f7u, 0x0018u, 0x49e9u, {0xbfu, 0x94u, 0x4au, 0xe8u, 0x9cu, 0xc5u, 0x4du, 0x64u}},
     {0x74ee14d5u, 0xca1du, 0x44acu, {0x8bu, 0xd3u, 0xfau, 0x94u, 0xf7u, 0x34u, 0x6eu, 0x24u}},
     {0x43a0d4a8u, 0x9387u, 0x4e06u, {0x94u, 0x33u, 0x65u, 0x41u, 0x8fu, 0xe7u, 0x0au, 0x67u}}},
    // 2_5
    {{0x54b68bc7u, 0x3a45u, 0x416bu, {0xa8u, 0xc9u, 0x19u, 0xbfu, 0x19u, 0xecu, 0x1du, 0xf5u}},
     {0xaeaf4809u, 0x6e94u, 0x4663u, {0x8fu, 0xf8u, 0x1bu, 0x4cu, 0x7cu, 0x0eu, 0x6du, 0xfdu}},
     {0x290d0a8cu, 0xa131u, 0x4cf4u, {0x8bu, 0xbdu, 0x37u, 0xd0u, 0x2bu, 0x59u, 0xccu, 0x4au}},
     {0xf9df94adu, 0x6960u, 0x4307u, {0xbfu, 0xadu, 0x4eu, 0x97u, 0xacu, 0x18u, 0x94u, 0xc6u}}},
    // 2_6
    {{0x3a2495ceu, 0x31d0u, 0x435bu, {0x8cu, 0xcfu, 0xe9u, 0xf0u, 0x84u, 0x3fu, 0xd9u, 0x60u}},
     {0xa17e147bu, 0xc168u, 0x45d4u, {0x95u, 0xf6u, 0xb2u, 0x15u, 0x15u, 0xecu, 0x1eu, 0x66u}},
     {0xfe7e064fu, 0xf9eau, 0x49eeu, {0xbau, 0x64u, 0x84u, 0x5eu, 0x42u, 0x35u, 0x59u, 0xc5u}},
     {0x5a5d41d0u, 0x2161u, 0x4a39u, {0xaau, 0xdcu, 0x11u, 0x49u, 0x30u, 0x14u, 0x7eu, 0xaau}}},
    // 2_7
    {{0xcd0d66ecu, 0x8057u, 0x43f5u, {0xacu, 0xbdu, 0x66u, 0xdfu, 0xb3u, 0x6fu, 0xd7u, 0x8cu}},
     {0x9b94bf7au, 0xce0fu, 0x4c68u, {0x8bu, 0x5eu, 0xd0u, 0x62u, 0xcbu, 0x37u, 0x30u, 0xc3u}},
     {0x1bd54a4bu, 0xa1dcu, 0x4e4cu, {0x92u, 0xa2u, 0x73u, 0xedu, 0x33u, 0x55u, 0x21u, 0x48u}},
     {0xc2f0af68u, 0x1f6du, 0x40edu, {0x96u, 0x4fu, 0x26u, 0x25u, 0x68u, 0x42u, 0xedu, 0xc4u}}},
    // 2_8
    {{0x77c56bf4u, 0x18a1u, 0x42b0u, {0x88u, 0xafu, 0x50u, 0x72u, 0xceu, 0x81u, 0x49u, 0x49u}},
     {0x46f7c2b1u, 0x774bu, 0x419eu, {0x9au, 0xbeu, 0xa4u, 0x8fu, 0xb0u, 0x42u, 0xa3u, 0xb0u}},
     {0x307473efu, 0xc3d4u, 0x4d97u, {0x9bu, 0x9cu, 0xceu, 0x23u, 0x92u, 0x85u, 0x21u, 0xdbu}},
     {0xf1fff4f0u, 0xec75u, 0x45cbu, {0x98u, 0x6du, 0xe6u, 0x37u, 0xf7u, 0xe7u, 0xcdu, 0xd5u}}},
    // 2_9
    {{0x343e68e6u, 0x8f82u, 0x4a8du, {0xa2u, 0xdau, 0x6eu, 0x9au, 0x94u, 0x4bu, 0x37u, 0x8cu}},
     {0xcedde475u, 0x50b5u, 0x47efu, {0x91u, 0xa7u, 0x3bu, 0x49u, 0xa0u, 0xe8u, 0xe5u, 0x88u}},
     {0x3cbb606bu, 0x06f1u, 0x473eu, {0x9du, 0xd5u, 0x0eu, 0x4au, 0x3bu, 0x47u, 0x14u, 0x13u}},
     {0x893ff2e4u, 0x8d03u, 0x4d5fu, {0xb0u, 0xaau, 0x36u, 0x3au, 0x9cu, 0xbbu, 0xf4u, 0x37u}}},
    // 2_10
    {{0x65d822a4u, 0x4799u, 0x42c6u, {0x9bu, 0x18u, 0xd2u, 0x6cu, 0xf6u, 0x6du, 0xd3u, 0x20u}},
     {0x03dd980du, 0xeca1u, 0x4de0u, {0x98u, 0x22u, 0xebu, 0x22u, 0x44u, 0xa0u, 0xe2u, 0x75u}},
     {0x871dc2b3u, 0xc947u, 0x4aedu, {0xbfu, 0xadu, 0xa1u, 0x79u, 0x18u, 0xfbu, 0xcfu, 0x05u}},
     {0x5ac3994bu, 0xac77u, 0x4c40u, {0xb9u, 0xfdu, 0x7du, 0x5au, 0xfbu, 0xe9u, 0x64u, 0xc5u}}},
};

inline constexpr XactVersionIds currentVersionIds() noexcept {
#if DXCA_XACT_MAJOR == 3
  constexpr uint8_t m = (DXCA_XACT_MINOR <= 7) ? DXCA_XACT_MINOR : 7;
  constexpr GUID iid =
      (m == 0u) ? kIidIXact3Engine30 : ((m <= 4u) ? kIidIXact3Engine31 : kIidIXact3Engine35);
  return {kClsidXact3[m], kClsidXact3Audition, kClsidXact3Debug, iid};
#else
  constexpr uint8_t m = (DXCA_XACT_MINOR <= 10) ? DXCA_XACT_MINOR : 10;
  return kXact2Ids[m];
#endif
}

inline bool isKnownXactClsid(REFCLSID rclsid) noexcept {
  constexpr XactVersionIds cur = currentVersionIds();
  if (IsEqualGUID(rclsid, cur.engineClsid) || IsEqualGUID(rclsid, cur.auditionClsid) ||
      IsEqualGUID(rclsid, cur.debugClsid) || IsEqualGUID(rclsid, kClsidXact3Audition) ||
      IsEqualGUID(rclsid, kClsidXact3Debug)) {
    return true;
  }
  for (const GUID& g : kClsidXact3) {
    if (IsEqualGUID(rclsid, g)) return true;
  }
  for (const auto& v : kXact2Ids) {
    if (IsEqualGUID(rclsid, v.engineClsid) || IsEqualGUID(rclsid, v.auditionClsid) ||
        IsEqualGUID(rclsid, v.debugClsid)) {
      return true;
    }
  }
  return false;
}

inline bool isKnownXactEngineIid(REFIID riid) noexcept {
  if (IsEqualGUID(riid, kIidIXact3Engine35) || IsEqualGUID(riid, kIidIXact3Engine31) ||
      IsEqualGUID(riid, kIidIXact3Engine30)) {
    return true;
  }
  for (const auto& v : kXact2Ids) {
    if (IsEqualGUID(riid, v.engineIid)) return true;
  }
  return false;
}

inline constexpr uint32_t kXactStatePrepared = 0x00000004u;
inline constexpr uint32_t kXactStatePlaying = 0x00000008u;
inline constexpr uint32_t kXactStateStopped = 0x00000020u;
inline constexpr uint32_t kXactStatePaused = 0x00000040u;

inline constexpr uint8_t kNotifyCueStop = 3u;
inline constexpr uint8_t kNotifyCueDestroyed = 4u;
inline constexpr uint8_t kNotifySoundBankDestroyed = 6u;
inline constexpr uint8_t kNotifyWaveBankDestroyed = 7u;
#if DXCA_XACT_IS_V3 || DXCA_XACT_MINOR >= 5
inline constexpr uint8_t kNotifyWaveBankPrepared = 17u;
#else
inline constexpr uint8_t kNotifyWaveBankPrepared = 14u;
#endif
inline constexpr HRESULT kXactErrAlreadyInitialized = static_cast<HRESULT>(0x8AC70001u);

#pragma pack(push, 1)
struct XactNotificationDesc {
  uint8_t type;
  uint8_t flags;
  void* pSoundBank;
  void* pWaveBank;
  void* pCue;
  void* pWave;
  uint16_t cueIndex;
  uint16_t waveIndex;
  void* pvContext;
};

struct XactNotification {
  uint8_t type;
  int32_t timeStamp;
  void* pvContext;
  uint8_t payload[32];
};

using XactNotificationCallback = void(CALLBACK*)(const XactNotification*);
#pragma pack(pop)

struct XactFileIoCallbacks {
  void* readFileCallback;
  void* getOverlappedResultCallback;
};

struct XactRuntimeParams {
  uint32_t lookAheadTime;
  const void* pGlobalSettingsBuffer;
  uint32_t globalSettingsBufferSize;
  uint32_t globalSettingsFlags;
  uint32_t globalSettingsAllocAttributes;
  XactFileIoCallbacks fileIOCallbacks;
  XactNotificationCallback fnNotificationCallback;
  const wchar_t* pRendererID;
};

struct XactRendererDetails {
  wchar_t rendererID[255];
  wchar_t displayName[255];
  BOOL defaultDevice;
};
static_assert(sizeof(XactRendererDetails) == 1024u);

struct XactCueProperties {
  char friendlyName[255];
  BOOL interactive;
  uint16_t iaVariableIndex;
  uint16_t numVariations;
  uint8_t maxInstances;
  uint8_t currentInstances;
};

struct XactTrackProperties {
  int32_t duration;
  uint16_t numVariations;
  uint8_t numChannels;
  uint16_t waveVariation;
  uint8_t loopCount;
};

struct XactVariationProperties {
  uint16_t index;
  uint8_t weight;
  float iaVariableMin;
  float iaVariableMax;
  BOOL linger;
};

struct XactSoundProperties {
  uint16_t category;
  uint8_t priority;
  int16_t pitch;
  float volume;
  uint16_t numTracks;
  XactTrackProperties arrTrackProperties[1];
};

struct XactSoundVariationProperties {
  XactVariationProperties variationProperties;
  XactSoundProperties soundProperties;
};

struct XactCueInstanceProperties {
  uint32_t allocAttributes;
  XactCueProperties cueProperties;
  XactSoundVariationProperties activeVariationProperties;
};

class DxcaXactEngine;
class DxcaXactWaveBank;
class DxcaXactSoundBank;
class DxcaXactCue;
class DxcaXactWave;

struct IXact3WaveCom {
  virtual HRESULT STDMETHODCALLTYPE Destroy() = 0;
  virtual HRESULT STDMETHODCALLTYPE Play() = 0;
  virtual HRESULT STDMETHODCALLTYPE Stop(DWORD dwFlags) = 0;
  virtual HRESULT STDMETHODCALLTYPE Pause(BOOL fPause) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetState(DWORD* pdwState) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetPitch(int16_t pitch) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetVolume(float volume) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetMatrixCoefficients(uint32_t uSrcChannelCount,
                                                          uint32_t uDstChannelCount,
                                                          float* pMatrixCoefficients) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetProperties(void* pProperties) = 0;
};

struct XactWaveBankEntryArg {
  uint32_t words[6];
};

struct XactStreamingParamsArg {
  HANDLE file;
  DWORD offset;
  DWORD flags;
  WORD packetSize;
};
static_assert(sizeof(XactStreamingParamsArg) == (sizeof(void*) == 8u ? 24u : 16u));

struct IXact3CueCom {
  virtual HRESULT STDMETHODCALLTYPE Play() = 0;
  virtual HRESULT STDMETHODCALLTYPE Stop(DWORD dwFlags) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetState(DWORD* pdwState) = 0;
  virtual HRESULT STDMETHODCALLTYPE Destroy() = 0;
#if !DXCA_XACT_IS_V3
  virtual HRESULT STDMETHODCALLTYPE GetChannelMap(void* pChannelMap, DWORD bufferSize,
                                                  DWORD* pRequiredSize) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetChannelMap(const void* pChannelMap) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetChannelVolume(void* pVolume) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetChannelVolume(const void* pVolume) = 0;
#endif
  virtual HRESULT STDMETHODCALLTYPE SetMatrixCoefficients(uint32_t uSrcChannelCount,
                                                          uint32_t uDstChannelCount,
                                                          float* pMatrixCoefficients) = 0;
  virtual uint16_t STDMETHODCALLTYPE GetVariableIndex(const char* szFriendlyName) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetVariable(uint16_t nIndex, float nValue) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetVariable(uint16_t nIndex, float* nValue) = 0;
  virtual HRESULT STDMETHODCALLTYPE Pause(BOOL fPause) = 0;
#if !DXCA_XACT_LEGACY20
  virtual HRESULT STDMETHODCALLTYPE GetProperties(XactCueInstanceProperties** ppProperties) = 0;
#endif
#if DXCA_XACT_V3_HAS_OUTPUT_VOICES
  virtual HRESULT STDMETHODCALLTYPE SetOutputVoices(const void* pSendList) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetOutputVoiceMatrix(const void* pDestinationVoice,
                                                         uint32_t uSourceChannels,
                                                         uint32_t uDestinationChannels,
                                                         const float* pLevelMatrix) = 0;
#endif
};

struct IXact3WaveBankCom {
  virtual HRESULT STDMETHODCALLTYPE Destroy() = 0;
#if !DXCA_XACT_LEGACY20
  virtual HRESULT STDMETHODCALLTYPE GetNumWaves(uint16_t* pnNumWaves) = 0;
  virtual uint16_t STDMETHODCALLTYPE GetWaveIndex(const char* szFriendlyName) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetWaveProperties(uint16_t nWaveIndex, void* pWaveProps) = 0;
  virtual HRESULT STDMETHODCALLTYPE Prepare(uint16_t nWaveIndex, DWORD dwFlags, DWORD dwPlayOffset,
                                            uint8_t nLoopCount, IXact3WaveCom** ppWave) = 0;
  virtual HRESULT STDMETHODCALLTYPE Play(uint16_t nWaveIndex, DWORD dwFlags, DWORD dwPlayOffset,
                                         uint8_t nLoopCount, IXact3WaveCom** ppWave) = 0;
  virtual HRESULT STDMETHODCALLTYPE Stop(uint16_t nWaveIndex, DWORD dwFlags) = 0;
#endif
  virtual HRESULT STDMETHODCALLTYPE GetState(DWORD* pdwState) = 0;
};

struct IXact3SoundBankCom {
  virtual uint16_t STDMETHODCALLTYPE GetCueIndex(const char* szFriendlyName) = 0;
#if !DXCA_XACT_LEGACY20
  virtual HRESULT STDMETHODCALLTYPE GetNumCues(uint16_t* pnNumCues) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetCueProperties(uint16_t nCueIndex,
                                                     XactCueProperties* pProperties) = 0;
#endif
  virtual HRESULT STDMETHODCALLTYPE Prepare(uint16_t nCueIndex, DWORD dwFlags, LONG timeOffset,
                                            IXact3CueCom** ppCue) = 0;
  virtual HRESULT STDMETHODCALLTYPE Play(uint16_t nCueIndex, DWORD dwFlags, LONG timeOffset,
                                         IXact3CueCom** ppCue) = 0;
  virtual HRESULT STDMETHODCALLTYPE Stop(uint16_t nCueIndex, DWORD dwFlags) = 0;
  virtual HRESULT STDMETHODCALLTYPE Destroy() = 0;
  virtual HRESULT STDMETHODCALLTYPE GetState(DWORD* pdwState) = 0;
};

struct IXact3EngineCom : public IUnknown {
  virtual HRESULT STDMETHODCALLTYPE GetRendererCount(uint16_t* pnRendererCount) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetRendererDetails(uint16_t nRendererIndex,
                                                       XactRendererDetails* pRendererDetails) = 0;
#if !DXCA_XACT_LEGACY20
  virtual HRESULT STDMETHODCALLTYPE GetFinalMixFormat(WAVEFORMATEXTENSIBLE* pFinalMixFormat) = 0;
#endif
  virtual HRESULT STDMETHODCALLTYPE Initialize(const XactRuntimeParams* pParams) = 0;
  virtual HRESULT STDMETHODCALLTYPE ShutDown() = 0;
  virtual HRESULT STDMETHODCALLTYPE DoWork() = 0;
  virtual HRESULT STDMETHODCALLTYPE CreateSoundBank(const void* pvBuffer, DWORD dwSize,
                                                    DWORD dwFlags, DWORD dwAllocAttributes,
                                                    IXact3SoundBankCom** ppSoundBank) = 0;
  virtual HRESULT STDMETHODCALLTYPE CreateInMemoryWaveBank(const void* pvBuffer, DWORD dwSize,
                                                           DWORD dwFlags, DWORD dwAllocAttributes,
                                                           IXact3WaveBankCom** ppWaveBank) = 0;
  virtual HRESULT STDMETHODCALLTYPE CreateStreamingWaveBank(const void* pvParms,
                                                            IXact3WaveBankCom** ppWaveBank) = 0;
#if !DXCA_XACT_LEGACY20
  virtual HRESULT STDMETHODCALLTYPE PrepareWave(DWORD dwFlags, const char* szWavePath,
                                                WORD wStreamingPacketAlignment, DWORD dwAlignment,
                                                DWORD dwPlayOffset, uint8_t nLoopCount,
                                                IXact3WaveCom** ppWave) = 0;
  virtual HRESULT STDMETHODCALLTYPE PrepareInMemoryWave(DWORD dwFlags, XactWaveBankEntryArg entry,
                                                        DWORD* pdwSeekTable, uint8_t* pbWaveData,
                                                        DWORD dwPlayOffset, uint8_t nLoopCount,
                                                        IXact3WaveCom** ppWave) = 0;
  virtual HRESULT STDMETHODCALLTYPE PrepareStreamingWave(DWORD dwFlags, XactWaveBankEntryArg entry,
                                                         XactStreamingParamsArg streamingParams,
                                                         DWORD dwAlignment, DWORD* pdwSeekTable,
                                                         DWORD dwPlayOffset, uint8_t nLoopCount,
                                                         IXact3WaveCom** ppWave) = 0;
#endif
  virtual HRESULT STDMETHODCALLTYPE
  RegisterNotification(const XactNotificationDesc* pNotificationDesc) = 0;
  virtual HRESULT STDMETHODCALLTYPE
  UnRegisterNotification(const XactNotificationDesc* pNotificationDesc) = 0;
  virtual uint16_t STDMETHODCALLTYPE GetCategory(const char* szFriendlyName) = 0;
  virtual HRESULT STDMETHODCALLTYPE Stop(uint16_t nCategory, DWORD dwFlags) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetVolume(uint16_t nCategory, float nVolume) = 0;
  virtual HRESULT STDMETHODCALLTYPE Pause(uint16_t nCategory, BOOL fPause) = 0;
  virtual uint16_t STDMETHODCALLTYPE GetGlobalVariableIndex(const char* szFriendlyName) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetGlobalVariable(uint16_t nIndex, float nValue) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetGlobalVariable(uint16_t nIndex, float* nValue) = 0;
};

}  // namespace dxca::xact::com
