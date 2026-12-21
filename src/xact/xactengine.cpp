// SPDX-License-Identifier: LGPL-2.1-or-later
// @formal-binding: F-XACT-1.1 | lean: DxcaCore.WireValidate, DxcaCore.AssetCodecs, DxcaCore.UpperStateMachines, DxcaCore.IdSpace
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mmreg.h>
#include <objbase.h>

#include "dxca/audio_c.h"
#include "dxca/id_space.h"
#include "dxca/shared_planes.h"
#include "pe_com_reg.hpp"
#include "winedxca_pe.h"
#include "xact/xact_core.hpp"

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

namespace {

using namespace dxca::xact;

constexpr uint32_t kXactVoiceBase = DXCA_XACT_VOICE_BASE;
constexpr uint32_t kXactMaxVoices = DXCA_XACT_VOICE_COUNT;
constexpr uint32_t kXactBufferBase = DXCA_XACT_BUFFER_BASE;
constexpr uint32_t kXactBufferPoolCount = DXCA_XACT_BUFFER_COUNT;

struct XactVersionIds {
  GUID engineClsid;
  GUID auditionClsid;
  GUID debugClsid;
  GUID engineIid;
};

constexpr GUID kIidIXact3Engine30 = {
    0x9e33f661u, 0x2d07u, 0x43ecu, {0x97u, 0x04u, 0xbbu, 0xcbu, 0x71u, 0xa5u, 0x49u, 0x72u}};
constexpr GUID kIidIXact3Engine31 = {
    0xe72c1b9au, 0xd717u, 0x41c0u, {0x81u, 0xa6u, 0x50u, 0xebu, 0x56u, 0xe8u, 0x06u, 0x49u}};
constexpr GUID kIidIXact3Engine35 = {
    0xb1ee676au, 0xd9cdu, 0x4d2au, {0x89u, 0xa8u, 0xfau, 0x53u, 0xebu, 0x9eu, 0x48u, 0x0bu}};

constexpr GUID kClsidXact3Audition = {
    0x9ecdd80du, 0x0e81u, 0x40d8u, {0x89u, 0x03u, 0x2bu, 0xf7u, 0xb1u, 0x31u, 0xacu, 0x43u}};
constexpr GUID kClsidXact3Debug = {
    0x02860630u, 0xbf3bu, 0x42a8u, {0xb1u, 0x4eu, 0x91u, 0xedu, 0xa2u, 0xf5u, 0x1eu, 0xa5u}};

constexpr GUID kClsidXact3[8] = {
    {0x3b80ee2au, 0xb0f5u, 0x4780u, {0x9eu, 0x30u, 0x90u, 0xcbu, 0x39u, 0x68u, 0x5bu, 0x03u}},  // 3_0
    {0x962f5027u, 0x99beu, 0x4692u, {0xa4u, 0x68u, 0x85u, 0x80u, 0x2cu, 0xf8u, 0xdeu, 0x61u}},  // 3_1
    {0xd3332f02u, 0x3dd0u, 0x4de9u, {0x9au, 0xecu, 0x20u, 0xd8u, 0x5cu, 0x41u, 0x11u, 0xb6u}},  // 3_2
    {0x94c1affau, 0x66e7u, 0x4961u, {0x95u, 0x21u, 0xcfu, 0xdeu, 0xf3u, 0x12u, 0x8du, 0x4fu}},  // 3_3
    {0x0977d092u, 0x2d95u, 0x4e43u, {0x8du, 0x42u, 0x9du, 0xdcu, 0xc2u, 0x54u, 0x5eu, 0xd5u}},  // 3_4
    {0x074b110fu, 0x7f58u, 0x4743u, {0xaeu, 0xa5u, 0x12u, 0xf1u, 0x5bu, 0x50u, 0x74u, 0xedu}},  // 3_5
    {0x248d8a3bu, 0x6256u, 0x44d3u, {0xa0u, 0x18u, 0x2au, 0xc9u, 0x6cu, 0x45u, 0x9fu, 0x47u}},  // 3_6
    {0xbcc782bcu, 0x6492u, 0x4c22u, {0x8cu, 0x35u, 0xf5u, 0xd7u, 0x2fu, 0xe7u, 0x3cu, 0x6eu}},  // 3_7
};

constexpr XactVersionIds kXact2Ids[11] = {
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

constexpr XactVersionIds currentVersionIds() noexcept {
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

bool isKnownXactClsid(REFCLSID rclsid) noexcept {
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

bool isKnownXactEngineIid(REFIID riid) noexcept {
  if (IsEqualGUID(riid, kIidIXact3Engine35) || IsEqualGUID(riid, kIidIXact3Engine31) ||
      IsEqualGUID(riid, kIidIXact3Engine30)) {
    return true;
  }
  for (const auto& v : kXact2Ids) {
    if (IsEqualGUID(riid, v.engineIid)) return true;
  }
  return false;
}

HINSTANCE gModuleHandle = nullptr;
std::atomic<LONG> gActiveObjects{0};

constexpr uint32_t kXactStatePrepared = 0x00000004u;
constexpr uint32_t kXactStatePlaying = 0x00000008u;
constexpr uint32_t kXactStateStopped = 0x00000020u;
constexpr uint32_t kXactStatePaused = 0x00000040u;

constexpr uint8_t kNotifyCueStop = 3u;
constexpr uint8_t kNotifyCueDestroyed = 4u;
constexpr uint8_t kNotifySoundBankDestroyed = 6u;
constexpr uint8_t kNotifyWaveBankDestroyed = 7u;
#if DXCA_XACT_IS_V3 || DXCA_XACT_MINOR >= 5
constexpr uint8_t kNotifyWaveBankPrepared = 17u;
#else
constexpr uint8_t kNotifyWaveBankPrepared = 14u;
#endif
constexpr HRESULT kXactErrAlreadyInitialized = static_cast<HRESULT>(0x8AC70001u);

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

struct XactCueInstanceProperties {
  uint32_t allocAttributes;
  XactCueProperties cueProperties;
  uint32_t activeVariationIndex;
  uint8_t activeVariationWeightMin;
  uint8_t activeVariationWeightMax;
  uint32_t activeVariationLinger;
};
#pragma pack(pop)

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
  virtual HRESULT STDMETHODCALLTYPE SetMatrixCoefficients(
      uint32_t uSrcChannelCount, uint32_t uDstChannelCount, float* pMatrixCoefficients) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetProperties(void* pProperties) = 0;
};

struct XactWaveBankEntryArg {
  uint32_t words[6];
};

struct XactStreamingParamsArg {
  uint32_t words[4];
};

struct IXact3CueCom {
  virtual HRESULT STDMETHODCALLTYPE Play() = 0;
  virtual HRESULT STDMETHODCALLTYPE Stop(DWORD dwFlags) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetState(DWORD* pdwState) = 0;
  virtual HRESULT STDMETHODCALLTYPE Destroy() = 0;
#if !DXCA_XACT_IS_V3
  virtual HRESULT STDMETHODCALLTYPE GetChannelMap(void* pChannelMap,
                                                  DWORD bufferSize,
                                                  DWORD* pRequiredSize) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetChannelMap(const void* pChannelMap) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetChannelVolume(void* pVolume) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetChannelVolume(const void* pVolume) = 0;
#endif
  virtual HRESULT STDMETHODCALLTYPE SetMatrixCoefficients(
      uint32_t uSrcChannelCount, uint32_t uDstChannelCount, float* pMatrixCoefficients) = 0;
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
  virtual HRESULT STDMETHODCALLTYPE Prepare(
      uint16_t nWaveIndex, DWORD dwFlags, DWORD dwPlayOffset, uint8_t nLoopCount,
      IXact3WaveCom** ppWave) = 0;
  virtual HRESULT STDMETHODCALLTYPE Play(
      uint16_t nWaveIndex, DWORD dwFlags, DWORD dwPlayOffset, uint8_t nLoopCount,
      IXact3WaveCom** ppWave) = 0;
  virtual HRESULT STDMETHODCALLTYPE Stop(
      uint16_t nWaveIndex, DWORD dwFlags) = 0;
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
  virtual HRESULT STDMETHODCALLTYPE Prepare(uint16_t nCueIndex,
                                            DWORD dwFlags,
                                            LONG timeOffset,
                                            IXact3CueCom** ppCue) = 0;
  virtual HRESULT STDMETHODCALLTYPE Play(uint16_t nCueIndex,
                                         DWORD dwFlags,
                                         LONG timeOffset,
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
  virtual HRESULT STDMETHODCALLTYPE CreateSoundBank(
      const void* pvBuffer, DWORD dwSize, DWORD dwFlags, DWORD dwAllocAttributes,
      IXact3SoundBankCom** ppSoundBank) = 0;
  virtual HRESULT STDMETHODCALLTYPE CreateInMemoryWaveBank(
      const void* pvBuffer, DWORD dwSize, DWORD dwFlags, DWORD dwAllocAttributes,
      IXact3WaveBankCom** ppWaveBank) = 0;
  virtual HRESULT STDMETHODCALLTYPE CreateStreamingWaveBank(
      const void* pvParms, IXact3WaveBankCom** ppWaveBank) = 0;
#if !DXCA_XACT_LEGACY20
  virtual HRESULT STDMETHODCALLTYPE PrepareWave(
      DWORD dwFlags, const char* szWavePath, WORD wStreamingPacketAlignment, DWORD dwAlignment,
      DWORD dwPlayOffset, uint8_t nLoopCount, IXact3WaveCom** ppWave) = 0;
  virtual HRESULT STDMETHODCALLTYPE PrepareInMemoryWave(
      DWORD dwFlags, XactWaveBankEntryArg entry, DWORD* pdwSeekTable, uint8_t* pbWaveData,
      DWORD dwPlayOffset, uint8_t nLoopCount, IXact3WaveCom** ppWave) = 0;
  virtual HRESULT STDMETHODCALLTYPE PrepareStreamingWave(
      DWORD dwFlags, XactWaveBankEntryArg entry, XactStreamingParamsArg streamingParams,
      DWORD dwAlignment, DWORD* pdwSeekTable, DWORD dwPlayOffset, uint8_t nLoopCount,
      IXact3WaveCom** ppWave) = 0;
#endif
  virtual HRESULT STDMETHODCALLTYPE RegisterNotification(
      const XactNotificationDesc* pNotificationDesc) = 0;
  virtual HRESULT STDMETHODCALLTYPE UnRegisterNotification(
      const XactNotificationDesc* pNotificationDesc) = 0;
  virtual uint16_t STDMETHODCALLTYPE GetCategory(const char* szFriendlyName) = 0;
  virtual HRESULT STDMETHODCALLTYPE Stop(uint16_t nCategory, DWORD dwFlags) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetVolume(uint16_t nCategory, float nVolume) = 0;
  virtual HRESULT STDMETHODCALLTYPE Pause(uint16_t nCategory, BOOL fPause) = 0;
  virtual uint16_t STDMETHODCALLTYPE GetGlobalVariableIndex(const char* szFriendlyName) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetGlobalVariable(uint16_t nIndex, float nValue) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetGlobalVariable(uint16_t nIndex, float* nValue) = 0;
};

class DxcaXactWave final : public IXact3WaveCom {
 public:
  DxcaXactWave(DxcaXactEngine* engine,
               DxcaXactWaveBank* waveBank,
               uint16_t waveIndex,
               std::string waveName,
               WaveFormatInfo fmtInfo,
               uint32_t loopStart,
               uint32_t loopLength,
               std::vector<int16_t> pcm16,
               uint8_t loopCount)
      : engine_(engine),
        waveBank_(waveBank),
        waveIndex_(waveIndex),
        waveName_(std::move(waveName)),
        fmtInfo_(fmtInfo),
        loopStart_(loopStart),
        loopLength_(loopLength),
        pcm16_(std::move(pcm16)),
        channels_(std::max<uint16_t>(1u, fmtInfo.channels)),
        sampleRate_(fmtInfo.sampleRate != 0u ? fmtInfo.sampleRate : 48000u),
        loopCount_(loopCount) {}

  DxcaXactWaveBank* waveBank() const noexcept { return waveBank_; }
  uint16_t waveIndex() const noexcept { return waveIndex_; }

  HRESULT STDMETHODCALLTYPE Destroy() override;
  HRESULT STDMETHODCALLTYPE Play() override;
  HRESULT STDMETHODCALLTYPE Stop(DWORD dwFlags) override;
  HRESULT STDMETHODCALLTYPE Pause(BOOL fPause) override;
  HRESULT STDMETHODCALLTYPE GetState(DWORD* pdwState) override {
    if (!pdwState) return E_POINTER;
    *pdwState = state_;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE SetPitch(int16_t pitch) override;
  HRESULT STDMETHODCALLTYPE SetVolume(float volume) override;
  HRESULT STDMETHODCALLTYPE SetMatrixCoefficients(
      uint32_t srcCh, uint32_t dstCh, float* mat) override;
  HRESULT STDMETHODCALLTYPE GetProperties(void* pProperties) override;

  void pollState();
  void setAutoReclaim(bool v) noexcept { autoReclaim_ = v; }
  bool isAutoReclaim() const noexcept { return autoReclaim_; }
  bool isStopped() const noexcept { return state_ == kXactStateStopped; }
  void detachWaveBank() noexcept { waveBank_ = nullptr; }

 private:
  DxcaXactEngine* engine_ = nullptr;
  DxcaXactWaveBank* waveBank_ = nullptr;
  uint16_t waveIndex_ = 0u;
  std::string waveName_{};
  WaveFormatInfo fmtInfo_{};
  uint32_t loopStart_ = 0u;
  uint32_t loopLength_ = 0u;
  std::vector<int16_t> pcm16_{};
  uint16_t channels_ = 1u;
  uint32_t sampleRate_ = 48000u;
  uint8_t loopCount_ = 0u;
  uint32_t voiceId_ = 0u;
  float volume_ = 1.0f;
  float matrixGain_ = 1.0f;
  float pan_ = 0.0f;
  float pitchCents_ = 0.0f;
  DWORD state_ = kXactStatePrepared;
  bool autoReclaim_ = false;
};

class DxcaXactWaveBank final : public IXact3WaveBankCom {
 public:
  DxcaXactWaveBank(DxcaXactEngine* engine, std::vector<uint8_t> raw, ParsedWaveBank parsed)
      : engine_(engine), raw_(std::move(raw)), parsed_(std::move(parsed)) {}

  const ParsedWaveBank& parsed() const noexcept { return parsed_; }
  const std::vector<uint8_t>& rawBytes() const noexcept { return raw_; }

  HRESULT STDMETHODCALLTYPE Destroy() override;
#if !DXCA_XACT_LEGACY20
  HRESULT STDMETHODCALLTYPE GetNumWaves(uint16_t* pnNumWaves) override {
    if (!pnNumWaves) return E_POINTER;
    *pnNumWaves = static_cast<uint16_t>(parsed_.entries.size());
    return S_OK;
  }
  uint16_t STDMETHODCALLTYPE GetWaveIndex(const char* szFriendlyName) override {
    if (!szFriendlyName) return 0xFFFFu;
    for (size_t i = 0u; i < parsed_.entries.size(); ++i) {
      if (_stricmp(parsed_.entries[i].name.c_str(), szFriendlyName) == 0) {
        return static_cast<uint16_t>(i);
      }
    }
    return 0xFFFFu;
  }
  HRESULT STDMETHODCALLTYPE GetWaveProperties(uint16_t nWaveIndex, void* pWaveProperties) override;
  HRESULT STDMETHODCALLTYPE Prepare(
      uint16_t nWaveIndex, DWORD, DWORD, uint8_t nLoopCount, IXact3WaveCom** ppWave) override;
  HRESULT STDMETHODCALLTYPE Play(
      uint16_t nWaveIndex, DWORD, DWORD, uint8_t nLoopCount, IXact3WaveCom** ppWave) override;
  HRESULT STDMETHODCALLTYPE Stop(uint16_t nWaveIndex, DWORD dwFlags) override;
#else
  HRESULT STDMETHODCALLTYPE Prepare(
      uint16_t nWaveIndex, DWORD, DWORD, uint8_t nLoopCount, IXact3WaveCom** ppWave);
  HRESULT STDMETHODCALLTYPE Play(
      uint16_t nWaveIndex, DWORD, DWORD, uint8_t nLoopCount, IXact3WaveCom** ppWave);
#endif
  HRESULT STDMETHODCALLTYPE GetState(DWORD* pdwState) override {
    if (!pdwState) return E_POINTER;
    *pdwState = kXactStatePrepared;
    return S_OK;
  }

 private:
  DxcaXactEngine* engine_ = nullptr;
  std::vector<uint8_t> raw_{};
  ParsedWaveBank parsed_{};
};

class DxcaXactSoundBank;

class DxcaXactCue final : public IXact3CueCom {
 public:
  DxcaXactCue(DxcaXactEngine* engine,
              DxcaXactSoundBank* soundBank,
              uint16_t cueIndex,
              ParsedCue meta)
      : engine_(engine), soundBank_(soundBank), cueIndex_(cueIndex), meta_(std::move(meta)) {}

  uint16_t cueIndex() const noexcept { return cueIndex_; }
  uint16_t category() const noexcept { return meta_.category; }
  DxcaXactSoundBank* soundBank() const noexcept { return soundBank_; }

  HRESULT STDMETHODCALLTYPE Play() override;
  HRESULT STDMETHODCALLTYPE Stop(DWORD dwFlags) override;
  HRESULT STDMETHODCALLTYPE GetState(DWORD* pdwState) override {
    if (!pdwState) return E_POINTER;
    *pdwState = state_;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE Destroy() override;
#if !DXCA_XACT_IS_V3
  HRESULT STDMETHODCALLTYPE GetChannelMap(void*, DWORD, DWORD* pRequiredSize) override {
    if (pRequiredSize) *pRequiredSize = 0u;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE SetChannelMap(const void*) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE GetChannelVolume(void*) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE SetChannelVolume(const void*) override { return S_OK; }
#endif
  HRESULT STDMETHODCALLTYPE SetMatrixCoefficients(
      uint32_t srcCh, uint32_t dstCh, float* mat) override;
  uint16_t STDMETHODCALLTYPE GetVariableIndex(const char* szFriendlyName) override;
  HRESULT STDMETHODCALLTYPE SetVariable(uint16_t nIndex, float nValue) override;
  HRESULT STDMETHODCALLTYPE GetVariable(uint16_t nIndex, float* nValue) override;
  HRESULT STDMETHODCALLTYPE Pause(BOOL fPause) override;
#if !DXCA_XACT_LEGACY20
  HRESULT STDMETHODCALLTYPE GetProperties(XactCueInstanceProperties** ppProperties) override {
    if (!ppProperties) return E_POINTER;
    auto* props = static_cast<XactCueInstanceProperties*>(
        CoTaskMemAlloc(sizeof(XactCueInstanceProperties)));
    if (!props) {
      *ppProperties = nullptr;
      return E_OUTOFMEMORY;
    }
    std::memset(props, 0, sizeof(*props));
    std::snprintf(props->cueProperties.friendlyName, sizeof(props->cueProperties.friendlyName),
                  "%s", meta_.name.c_str());
    props->cueProperties.numVariations = static_cast<uint16_t>(meta_.variations.size());
    props->cueProperties.maxInstances = meta_.maxInstances;
    props->cueProperties.currentInstances = (state_ == kXactStatePlaying) ? 1u : 0u;
    *ppProperties = props;
    return S_OK;
  }
#endif
#if DXCA_XACT_V3_HAS_OUTPUT_VOICES
  HRESULT STDMETHODCALLTYPE SetOutputVoices(const void*) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE SetOutputVoiceMatrix(
      const void*, uint32_t, uint32_t, const float*) override {
    return S_OK;
  }
#endif

  void pollState();
  void refreshVoiceParams();
  void setAutoReclaim(bool v) noexcept { autoReclaim_ = v; }
  bool isAutoReclaim() const noexcept { return autoReclaim_; }
  bool isStopped() const noexcept { return state_ == kXactStateStopped; }
  void detachSoundBank() noexcept { soundBank_ = nullptr; }

 private:
  DxcaXactEngine* engine_ = nullptr;
  DxcaXactSoundBank* soundBank_ = nullptr;
  uint16_t cueIndex_ = 0u;
  ParsedCue meta_{};
  uint32_t voiceId_ = 0u;
  float matrixGain_ = 1.0f;
  float pan_ = 0.0f;
  std::array<float, kMaxVariables> localVars_{};
  std::array<bool, kMaxVariables> localVarSet_{};
  DWORD state_ = kXactStatePrepared;
  bool autoReclaim_ = false;
};

class DxcaXactSoundBank final : public IXact3SoundBankCom {
 public:
  DxcaXactSoundBank(DxcaXactEngine* engine, ParsedSoundBank parsed)
      : engine_(engine), parsed_(std::move(parsed)) {}

  const ParsedSoundBank& parsed() const noexcept { return parsed_; }

  uint16_t STDMETHODCALLTYPE GetCueIndex(const char* szFriendlyName) override {
    if (!szFriendlyName) return 0xFFFFu;
    for (size_t i = 0u; i < parsed_.cues.size(); ++i) {
      if (_stricmp(parsed_.cues[i].name.c_str(), szFriendlyName) == 0) {
        return static_cast<uint16_t>(i);
      }
    }
    return 0xFFFFu;
  }
#if !DXCA_XACT_LEGACY20
  HRESULT STDMETHODCALLTYPE GetNumCues(uint16_t* pnNumCues) override {
    if (!pnNumCues) return E_POINTER;
    *pnNumCues = static_cast<uint16_t>(parsed_.cues.size());
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetCueProperties(uint16_t nCueIndex,
                                             XactCueProperties* pProperties) override {
    if (!pProperties) return E_POINTER;
    if (nCueIndex >= parsed_.cues.size()) return E_INVALIDARG;
    const ParsedCue& c = parsed_.cues[nCueIndex];
    std::memset(pProperties, 0, sizeof(*pProperties));
    std::snprintf(pProperties->friendlyName, sizeof(pProperties->friendlyName), "%s",
                  c.name.c_str());
    pProperties->numVariations = static_cast<uint16_t>(c.variations.size());
    pProperties->maxInstances = c.maxInstances;
    return S_OK;
  }
#endif
  HRESULT STDMETHODCALLTYPE Prepare(
      uint16_t nCueIndex, DWORD, LONG, IXact3CueCom** ppCue) override;
  HRESULT STDMETHODCALLTYPE Play(
      uint16_t nCueIndex, DWORD, LONG, IXact3CueCom** ppCue) override;
  HRESULT STDMETHODCALLTYPE Stop(uint16_t nCueIndex, DWORD dwFlags) override;
  HRESULT STDMETHODCALLTYPE Destroy() override;
  HRESULT STDMETHODCALLTYPE GetState(DWORD* pdwState) override {
    if (!pdwState) return E_POINTER;
    *pdwState = kXactStatePrepared;
    return S_OK;
  }

 private:
  DxcaXactEngine* engine_ = nullptr;
  ParsedSoundBank parsed_{};
};

class DxcaXactEngine final : public IXact3EngineCom {
 public:
  DxcaXactEngine() {
    InitializeCriticalSection(&cs_);
    gActiveObjects.fetch_add(1, std::memory_order_relaxed);
  }
  ~DxcaXactEngine() {
    ShutDown();
    DeleteCriticalSection(&cs_);
    gActiveObjects.fetch_sub(1, std::memory_order_relaxed);
  }

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || isKnownXactEngineIid(riid) || isKnownXactClsid(riid)) {
      *ppv = static_cast<IXact3EngineCom*>(this);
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

  HRESULT STDMETHODCALLTYPE GetRendererCount(uint16_t* pnRendererCount) override {
    if (!pnRendererCount) return E_POINTER;
    *pnRendererCount = 1u;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetRendererDetails(uint16_t nRendererIndex,
                                               XactRendererDetails* pDetails) override {
    if (!pDetails) return E_POINTER;
    if (nRendererIndex != 0u) return E_INVALIDARG;
    std::memset(pDetails, 0, sizeof(*pDetails));
    wcsncpy(pDetails->rendererID, L"dxca-auhal-0", 254u);
    wcsncpy(pDetails->displayName, L"dxca macOS CoreAudio", 254u);
    pDetails->defaultDevice = TRUE;
    return S_OK;
  }
#if !DXCA_XACT_LEGACY20
  HRESULT STDMETHODCALLTYPE GetFinalMixFormat(WAVEFORMATEXTENSIBLE* pFmt) override {
    if (!pFmt) return E_POINTER;
    static constexpr GUID kSubIeeeFloat = {
        0x00000003u, 0x0000u, 0x0010u, {0x80u, 0x00u, 0x00u, 0xaau, 0x00u, 0x38u, 0x9bu, 0x71u}};
    std::memset(pFmt, 0, sizeof(*pFmt));
    pFmt->Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE;
    pFmt->Format.nChannels = 2u;
    pFmt->Format.nSamplesPerSec = 48000u;
    pFmt->Format.wBitsPerSample = 32u;
    pFmt->Format.nBlockAlign = 8u;
    pFmt->Format.nAvgBytesPerSec = 48000u * 8u;
    pFmt->Format.cbSize = 22u;
    pFmt->Samples.wValidBitsPerSample = 32u;
    pFmt->dwChannelMask = 0x3u;  // SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT
    pFmt->SubFormat = kSubIeeeFloat;
    return S_OK;
  }
#endif

  HRESULT STDMETHODCALLTYPE Initialize(const XactRuntimeParams* pParams) override {
    EnterCriticalSection(&cs_);
    if (initialized_) {
      LeaveCriticalSection(&cs_);
      return kXactErrAlreadyInitialized;
    }
    if (!winedxca_session_open()) {
      LeaveCriticalSection(&cs_);
      return E_FAIL;
    }
    sessionOpen_ = true;
    notifyCb_ = pParams ? pParams->fnNotificationCallback : nullptr;
    categoryVolumes_.fill(1.0f);
    globalVars_.fill(0.0f);
    if (pParams && pParams->pGlobalSettingsBuffer && pParams->globalSettingsBufferSize > 0u) {
      const auto bytes = std::span<const uint8_t>(
          static_cast<const uint8_t*>(pParams->pGlobalSettingsBuffer),
          pParams->globalSettingsBufferSize);
      if (parseGlobalSettings(bytes, xgs_)) {
        for (size_t i = 0u; i < xgs_.categories.size() && i < kMaxCategories; ++i) {
          categoryVolumes_[i] = xactDbToLinear(xgs_.categories[i].volumeDb);
        }
        for (size_t i = 0u; i < xgs_.variables.size() && i < kMaxVariables; ++i) {
          globalVars_[i] = xgs_.variables[i].initValue;
        }
      }
    }
    initialized_ = true;
    LeaveCriticalSection(&cs_);
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE ShutDown() override {
    EnterCriticalSection(&cs_);
    for (uint32_t i = 0u; i < kXactMaxVoices; ++i) {
      if (voiceUsed_[i]) {
        const uint32_t vid = kXactVoiceBase + i;
        winedxca_submit_packet(DXCA_CMD_VOICE_STOP, vid, nullptr, 0u, 0, nullptr);
        winedxca_submit_packet(DXCA_CMD_VOICE_DELETE, vid, nullptr, 0u, 1, nullptr);
        voiceUsed_[i] = false;
      }
    }
    if (sessionOpen_) {
      winedxca_session_close();
      sessionOpen_ = false;
    }
    for (auto* w : waves_) delete w;
    waves_.clear();
    for (auto* c : cues_) delete c;
    cues_.clear();
    for (auto* sb : soundBanks_) delete sb;
    soundBanks_.clear();
    for (auto* wb : waveBanks_) delete wb;
    waveBanks_.clear();
    notifHooks_.clear();
    initialized_ = false;
    LeaveCriticalSection(&cs_);
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE DoWork() override {
    std::vector<DxcaXactCue*> cueSnap;
    std::vector<DxcaXactWave*> waveSnap;
    EnterCriticalSection(&cs_);
    cueSnap = cues_;
    waveSnap = waves_;
    LeaveCriticalSection(&cs_);

    for (auto* c : cueSnap) {
      bool alive = false;
      EnterCriticalSection(&cs_);
      alive = (std::find(cues_.begin(), cues_.end(), c) != cues_.end());
      LeaveCriticalSection(&cs_);
      if (alive) {
        c->pollState();
      }
    }
    for (auto* w : waveSnap) {
      bool alive = false;
      EnterCriticalSection(&cs_);
      alive = (std::find(waves_.begin(), waves_.end(), w) != waves_.end());
      LeaveCriticalSection(&cs_);
      if (alive) {
        w->pollState();
      }
    }

    // Reclaim fire-and-forget cues/waves (Play(..., nullptr)) once stopped.
    std::vector<DxcaXactCue*> reclaimCues;
    std::vector<DxcaXactWave*> reclaimWaves;
    EnterCriticalSection(&cs_);
    for (auto* c : cues_) {
      if (c && c->isAutoReclaim() && c->isStopped()) {
        reclaimCues.push_back(c);
      }
    }
    for (auto* w : waves_) {
      if (w && w->isAutoReclaim() && w->isStopped()) {
        reclaimWaves.push_back(w);
      }
    }
    LeaveCriticalSection(&cs_);
    for (auto* c : reclaimCues) {
      bool alive = false;
      EnterCriticalSection(&cs_);
      alive = (std::find(cues_.begin(), cues_.end(), c) != cues_.end());
      LeaveCriticalSection(&cs_);
      if (alive) {
        c->Destroy();
      }
    }
    for (auto* w : reclaimWaves) {
      bool alive = false;
      EnterCriticalSection(&cs_);
      alive = (std::find(waves_.begin(), waves_.end(), w) != waves_.end());
      LeaveCriticalSection(&cs_);
      if (alive) {
        w->Destroy();
      }
    }
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE CreateSoundBank(const void* pvBuffer,
                                            DWORD dwSize,
                                            DWORD,
                                            DWORD,
                                            IXact3SoundBankCom** ppSoundBank) override {
    if (!pvBuffer || !ppSoundBank || dwSize == 0u) return E_INVALIDARG;
    ParsedSoundBank parsed{};
    if (!parseSoundBank({static_cast<const uint8_t*>(pvBuffer), dwSize}, parsed)) {
      return E_FAIL;
    }
    auto* sb = new (std::nothrow) DxcaXactSoundBank(this, std::move(parsed));
    if (!sb) return E_OUTOFMEMORY;
    EnterCriticalSection(&cs_);
    soundBanks_.push_back(sb);
    LeaveCriticalSection(&cs_);
    *ppSoundBank = sb;
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE CreateInMemoryWaveBank(const void* pvBuffer,
                                                   DWORD dwSize,
                                                   DWORD,
                                                   DWORD,
                                                   IXact3WaveBankCom** ppWaveBank) override {
    if (!pvBuffer || !ppWaveBank || dwSize == 0u) return E_INVALIDARG;
    std::vector<uint8_t> raw(static_cast<const uint8_t*>(pvBuffer),
                             static_cast<const uint8_t*>(pvBuffer) + dwSize);
    ParsedWaveBank parsed{};
    if (!parseWaveBank(raw, parsed)) {
      return E_FAIL;
    }
    auto* wb = new (std::nothrow) DxcaXactWaveBank(this, std::move(raw), std::move(parsed));
    if (!wb) return E_OUTOFMEMORY;
    EnterCriticalSection(&cs_);
    waveBanks_.push_back(wb);
    LeaveCriticalSection(&cs_);
    emitNotification(kNotifyWaveBankPrepared, 0u, nullptr, wb, nullptr, nullptr);
    *ppWaveBank = wb;
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE CreateStreamingWaveBank(const void* pParams,
                                                    IXact3WaveBankCom** ppWaveBank) override {
    if (!ppWaveBank) return E_POINTER;
    std::vector<uint8_t> raw;
    ParsedWaveBank parsed{};
    if (pParams) {
      struct XactStreamParamsWire {
        HANDLE file;
        DWORD offset;
      };
      XactStreamParamsWire sp{};
      std::memcpy(&sp, pParams, sizeof(sp));
      if (sp.file && sp.file != INVALID_HANDLE_VALUE) {
        LARGE_INTEGER fileSz{};
        if (GetFileSizeEx(sp.file, &fileSz) && fileSz.QuadPart > static_cast<LONGLONG>(sp.offset)) {
          const uint64_t avail = static_cast<uint64_t>(fileSz.QuadPart) - sp.offset;
          const size_t readLen = static_cast<size_t>(std::min<uint64_t>(avail, 64ull * 1024u * 1024u));
          raw.resize(readLen);
          LARGE_INTEGER origPos{};
          LARGE_INTEGER zero{};
          const bool hasOrig = SetFilePointerEx(sp.file, zero, &origPos, FILE_CURRENT) != FALSE;
          HANDLE ovEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
          size_t gotTotal = 0u;
          while (gotTotal < readLen) {
            DWORD got = 0u;
            const DWORD chunk = static_cast<DWORD>(std::min<size_t>(readLen - gotTotal, 1u << 20));
            const uint64_t absOff = static_cast<uint64_t>(sp.offset) + gotTotal;
            OVERLAPPED ov{};
            ov.Offset = static_cast<DWORD>(absOff & 0xFFFFFFFFull);
            ov.OffsetHigh = static_cast<DWORD>(absOff >> 32u);
            ov.hEvent = ovEvent;
            if (ovEvent) ResetEvent(ovEvent);
            BOOL ok = ReadFile(sp.file, raw.data() + gotTotal, chunk, &got, &ov);
            if (!ok) {
              const DWORD err = GetLastError();
              if (err == ERROR_IO_PENDING) {
                ok = GetOverlappedResult(sp.file, &ov, &got, TRUE);
              } else {
                // Fallback for non-overlapped handles that reject OVERLAPPED.
                LARGE_INTEGER target{};
                target.QuadPart = static_cast<LONGLONG>(absOff);
                if (SetFilePointerEx(sp.file, target, nullptr, FILE_BEGIN)) {
                  ok = ReadFile(sp.file, raw.data() + gotTotal, chunk, &got, nullptr);
                }
              }
            }
            if (!ok || got == 0u) {
              break;
            }
            gotTotal += got;
          }
          if (ovEvent) CloseHandle(ovEvent);
          raw.resize(gotTotal);
          if (hasOrig) {
            SetFilePointerEx(sp.file, origPos, nullptr, FILE_BEGIN);
          }
          if (!raw.empty()) {
            (void)parseWaveBank(raw, parsed);
          }
        }
      }
    }
    auto* wb = new (std::nothrow) DxcaXactWaveBank(this, std::move(raw), std::move(parsed));
    if (!wb) return E_OUTOFMEMORY;
    EnterCriticalSection(&cs_);
    waveBanks_.push_back(wb);
    LeaveCriticalSection(&cs_);
    emitNotification(kNotifyWaveBankPrepared, 0u, nullptr, wb, nullptr, nullptr);
    *ppWaveBank = wb;
    return S_OK;
  }

#if !DXCA_XACT_LEGACY20
  HRESULT STDMETHODCALLTYPE PrepareWave(
      DWORD, const char*, WORD, DWORD, DWORD, uint8_t, IXact3WaveCom** ppWave) override {
    if (!ppWave) return E_POINTER;
    WaveFormatInfo defFmt{};
    defFmt.channels = 2u;
    defFmt.sampleRate = 48000u;
    auto* w = new (std::nothrow) DxcaXactWave(this, nullptr, 0u, {}, defFmt, 0u, 0u, {}, 0u);
    if (!w) return E_OUTOFMEMORY;
    EnterCriticalSection(&cs_);
    waves_.push_back(w);
    LeaveCriticalSection(&cs_);
    *ppWave = w;
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE PrepareInMemoryWave(
      DWORD, XactWaveBankEntryArg, DWORD*, uint8_t*, DWORD, uint8_t, IXact3WaveCom**) override {
    return E_NOTIMPL;
  }

  HRESULT STDMETHODCALLTYPE PrepareStreamingWave(DWORD,
                                                 XactWaveBankEntryArg,
                                                 XactStreamingParamsArg,
                                                 DWORD,
                                                 DWORD*,
                                                 DWORD,
                                                 uint8_t,
                                                 IXact3WaveCom**) override {
    return E_NOTIMPL;
  }
#endif

  HRESULT STDMETHODCALLTYPE RegisterNotification(const XactNotificationDesc* desc) override {
    if (!desc) return E_INVALIDARG;
    EnterCriticalSection(&cs_);
    notifHooks_.push_back(*desc);
    LeaveCriticalSection(&cs_);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE UnRegisterNotification(const XactNotificationDesc* desc) override {
    if (!desc) return E_INVALIDARG;
    EnterCriticalSection(&cs_);
    notifHooks_.erase(std::remove_if(notifHooks_.begin(), notifHooks_.end(),
                                     [desc](const XactNotificationDesc& d) {
                                       return d.type == desc->type &&
                                              d.pCue == desc->pCue &&
                                              d.pSoundBank == desc->pSoundBank &&
                                              d.pWaveBank == desc->pWaveBank &&
                                              d.pWave == desc->pWave &&
                                              d.cueIndex == desc->cueIndex &&
                                              d.pvContext == desc->pvContext;
                                     }),
                      notifHooks_.end());
    LeaveCriticalSection(&cs_);
    return S_OK;
  }

  uint16_t STDMETHODCALLTYPE GetCategory(const char* szFriendlyName) override {
    if (!szFriendlyName) return 0xFFFFu;
    for (size_t i = 0u; i < xgs_.categories.size(); ++i) {
      if (_stricmp(xgs_.categories[i].name.c_str(), szFriendlyName) == 0) {
        return static_cast<uint16_t>(i);
      }
    }
    return (_stricmp(szFriendlyName, "Default") == 0) ? 1u : 0xFFFFu;
  }
  HRESULT STDMETHODCALLTYPE Stop(uint16_t nCategory, DWORD dwFlags) override {
    std::vector<DxcaXactCue*> toStop;
    EnterCriticalSection(&cs_);
    for (auto* c : cues_) {
      if (c && (nCategory == 0u || c->category() == nCategory)) {
        toStop.push_back(c);
      }
    }
    LeaveCriticalSection(&cs_);
    for (auto* c : toStop) {
      bool alive = false;
      EnterCriticalSection(&cs_);
      alive = (std::find(cues_.begin(), cues_.end(), c) != cues_.end());
      LeaveCriticalSection(&cs_);
      if (alive) {
        c->Stop(dwFlags);
      }
    }
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE SetVolume(uint16_t nCategory, float nVolume) override {
    std::vector<DxcaXactCue*> toRefresh;
    EnterCriticalSection(&cs_);
    if (nCategory < kMaxCategories) {
      categoryVolumes_[nCategory] = std::clamp(nVolume, 0.0f, 4.0f);
    }
    for (auto* c : cues_) {
      if (c && (nCategory == 0u || c->category() == nCategory)) {
        toRefresh.push_back(c);
      }
    }
    LeaveCriticalSection(&cs_);
    for (auto* c : toRefresh) {
      bool alive = false;
      EnterCriticalSection(&cs_);
      alive = (std::find(cues_.begin(), cues_.end(), c) != cues_.end());
      LeaveCriticalSection(&cs_);
      if (alive) {
        c->refreshVoiceParams();
      }
    }
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE Pause(uint16_t nCategory, BOOL fPause) override {
    std::vector<DxcaXactCue*> toPause;
    EnterCriticalSection(&cs_);
    for (auto* c : cues_) {
      if (c && (nCategory == 0u || c->category() == nCategory)) {
        toPause.push_back(c);
      }
    }
    LeaveCriticalSection(&cs_);
    for (auto* c : toPause) {
      bool alive = false;
      EnterCriticalSection(&cs_);
      alive = (std::find(cues_.begin(), cues_.end(), c) != cues_.end());
      LeaveCriticalSection(&cs_);
      if (alive) {
        c->Pause(fPause);
      }
    }
    return S_OK;
  }
  uint16_t STDMETHODCALLTYPE GetGlobalVariableIndex(const char* szFriendlyName) override {
    if (!szFriendlyName) return 0xFFFFu;
    for (size_t i = 0u; i < xgs_.variables.size(); ++i) {
      if (_stricmp(xgs_.variables[i].name.c_str(), szFriendlyName) == 0) {
        return static_cast<uint16_t>(i);
      }
    }
    return 0xFFFFu;
  }
  HRESULT STDMETHODCALLTYPE SetGlobalVariable(uint16_t nIndex, float nValue) override {
    if (nIndex >= kMaxVariables || !std::isfinite(nValue)) return E_INVALIDARG;
    std::vector<DxcaXactCue*> toRefresh;
    EnterCriticalSection(&cs_);
    float clampedVal = nValue;
    if (nIndex < xgs_.variables.size()) {
      const auto& vMeta = xgs_.variables[nIndex];
      if (vMeta.maxValue >= vMeta.minValue) {
        clampedVal = std::clamp(nValue, vMeta.minValue, vMeta.maxValue);
      }
    }
    globalVars_[nIndex] = clampedVal;
    if (!xgs_.rpcCurves.empty()) {
      toRefresh = cues_;
    }
    LeaveCriticalSection(&cs_);
    for (auto* c : toRefresh) {
      bool alive = false;
      EnterCriticalSection(&cs_);
      alive = (std::find(cues_.begin(), cues_.end(), c) != cues_.end());
      LeaveCriticalSection(&cs_);
      if (alive) {
        c->refreshVoiceParams();
      }
    }
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetGlobalVariable(uint16_t nIndex, float* nValue) override {
    if (!nValue) return E_POINTER;
    if (nIndex >= kMaxVariables) return E_INVALIDARG;
    EnterCriticalSection(&cs_);
    *nValue = globalVars_[nIndex];
    LeaveCriticalSection(&cs_);
    return S_OK;
  }

  // Helpers invoked by child COM objects.
  uint32_t allocateVoice() {
    EnterCriticalSection(&cs_);
    for (uint32_t i = 0u; i < kXactMaxVoices; ++i) {
      if (!voiceUsed_[i]) {
        voiceUsed_[i] = true;
        const uint32_t vid = kXactVoiceBase + i;
        winedxca_submit_packet(DXCA_CMD_VOICE_CREATE, vid, nullptr, 0u, 1, nullptr);
        LeaveCriticalSection(&cs_);
        return vid;
      }
    }
    LeaveCriticalSection(&cs_);
    return 0u;
  }

  void releaseVoice(uint32_t voiceId) {
    if (voiceId < kXactVoiceBase || voiceId >= kXactVoiceBase + kXactMaxVoices) {
      return;
    }
    winedxca_submit_packet(DXCA_CMD_VOICE_STOP, voiceId, nullptr, 0u, 0, nullptr);
    winedxca_submit_packet(DXCA_CMD_VOICE_DELETE, voiceId, nullptr, 0u, 1, nullptr);
    EnterCriticalSection(&cs_);
    voiceUsed_[voiceId - kXactVoiceBase] = false;
    LeaveCriticalSection(&cs_);
  }

  bool submitPcmToVoice(uint32_t voiceId,
                        const int16_t* pcm16,
                        size_t sampleCount,
                        uint16_t channels,
                        uint32_t sampleRate,
                        float gain,
                        float pitchRatio,
                        bool looping) {
    if (voiceId == 0u || !pcm16 || sampleCount == 0u || !sessionOpen_) {
      return false;
    }
    std::vector<int16_t> stereoDownmix;
    const int16_t* uploadSamples = pcm16;
    size_t uploadSampleCount = sampleCount;
    if (channels > 2u) {
      const size_t frames = sampleCount / channels;
      stereoDownmix.resize(frames * 2u, 0);
      const auto w = dxca::generated::spatial_ca::lookupDownmixWeights(channels);
      const float wFront = static_cast<float>(static_cast<double>(w.frontNano) * 1.0e-9);
      const float wCenter = static_cast<float>(static_cast<double>(w.centerNano) * 1.0e-9);
      const float wLfe = static_cast<float>(static_cast<double>(w.lfeNano) * 1.0e-9);
      const float wRear = static_cast<float>(static_cast<double>(w.rearNano) * 1.0e-9);
      const float wSide = static_cast<float>(static_cast<double>(w.sideNano) * 1.0e-9);
      const float wBackC = static_cast<float>(static_cast<double>(w.backCenterNano) * 1.0e-9);
      for (size_t f = 0u; f < frames; ++f) {
        const int16_t* fr = pcm16 + f * channels;
        const auto sAt = [&](uint32_t c) noexcept -> float {
          return static_cast<float>(fr[c]) / 32768.0f;
        };
        float l = 0.0f;
        float r = 0.0f;
        if (channels == 4u) {
          l = sAt(0u) * wFront + sAt(2u) * wRear;
          r = sAt(1u) * wFront + sAt(3u) * wRear;
        } else if (channels == 6u) {
          const float c = sAt(2u) * wCenter + sAt(3u) * wLfe;
          l = sAt(0u) * wFront + c + sAt(4u) * wRear;
          r = sAt(1u) * wFront + c + sAt(5u) * wRear;
        } else if (channels == 7u) {
          const float c = sAt(2u) * wCenter + sAt(3u) * wLfe + sAt(6u) * wBackC;
          l = sAt(0u) * wFront + c + sAt(4u) * wSide;
          r = sAt(1u) * wFront + c + sAt(5u) * wSide;
        } else if (channels >= 8u) {
          const float c = sAt(2u) * wCenter + sAt(3u) * wLfe;
          l = sAt(0u) * wFront + c + sAt(4u) * wRear + sAt(6u) * wSide;
          r = sAt(1u) * wFront + c + sAt(5u) * wRear + sAt(7u) * wSide;
        } else if (channels == 5u) {
          // 5.0 (FL, FR, FC, BL, BR): peak-normalized 1/(1 + 2*0.7071) = 0.41421356
          const float c = sAt(2u) * 0.29289322f;
          l = sAt(0u) * 0.41421356f + c + sAt(3u) * 0.29289322f;
          r = sAt(1u) * 0.41421356f + c + sAt(4u) * 0.29289322f;
        } else {
          // 3.0 (FL, FR, FC): peak-normalized 1/(1 + 0.7071) = 0.58578644
          const float c = sAt(2u) * 0.41421356f;
          l = sAt(0u) * 0.58578644f + c;
          r = sAt(1u) * 0.58578644f + c;
        }
        stereoDownmix[f * 2u] =
            static_cast<int16_t>(std::clamp(std::lround(std::clamp(l, -1.0f, 1.0f) * 32767.0f),
                                            -32768l, 32767l));
        stereoDownmix[f * 2u + 1u] =
            static_cast<int16_t>(std::clamp(std::lround(std::clamp(r, -1.0f, 1.0f) * 32767.0f),
                                            -32768l, 32767l));
      }
      uploadSamples = stereoDownmix.data();
      uploadSampleCount = stereoDownmix.size();
    }
    const uint32_t bufId =
        kXactBufferBase + (nextBufferSeq_.fetch_add(1u, std::memory_order_relaxed) % kXactBufferPoolCount);
    const uint32_t fmt = (channels >= 2u) ? DXCA_FMT_STEREO16 : DXCA_FMT_MONO16;
    const uint32_t byteSize = static_cast<uint32_t>(uploadSampleCount * sizeof(int16_t));
    uint32_t poolOff = 0u;
    if (winedxca_alloc_pcm_slice(byteSize, 16u, &poolOff)) {
      if (uint8_t* base = winedxca_pcm_pool_base()) {
        std::memcpy(base + poolOff, uploadSamples, byteSize);
        DxcaCmdBufferDataPayload bd{};
        bd.bufferId = bufId;
        bd.format = fmt;
        bd.sampleRate = sampleRate;
        bd.poolOffset = poolOff;
        bd.byteLength = byteSize;
        winedxca_submit_packet(DXCA_CMD_BUFFER_DATA, 0u, &bd, sizeof(bd), 0, nullptr);
      } else {
        winedxca_upload_buffer_sync(bufId, fmt, sampleRate, uploadSamples, byteSize);
      }
    } else {
      winedxca_upload_buffer_sync(bufId, fmt, sampleRate, uploadSamples, byteSize);
    }

    DxcaCmdVoiceBufferPayload vb{bufId, 0u};
    winedxca_submit_packet(DXCA_CMD_VOICE_SET_BUFFER, voiceId, &vb, sizeof(vb), 0, nullptr);

    DxcaCmdVoiceParamsPayload vp{};
    vp.gain = dxca::xact::clampXactLinearGain(gain);
    vp.pitch = std::clamp(pitchRatio, 0.25f, 4.0f);
    vp.minGain = 0.0f;
    vp.maxGain = 4.0f;
    vp.looping = looping ? 1u : 0u;
    vp.sourceRelative = 1u;
    vp.paramMask = DXCA_VPARAM_GAIN | DXCA_VPARAM_PITCH | DXCA_VPARAM_LOOPING |
                   DXCA_VPARAM_SOURCE_REL;
    winedxca_submit_packet(DXCA_CMD_VOICE_SET_PARAMS, voiceId, &vp, sizeof(vp), 0, nullptr);
    winedxca_submit_packet(DXCA_CMD_VOICE_PLAY, voiceId, nullptr, 0u, 1, nullptr);
    return true;
  }

  float categoryVolume(uint16_t cat) noexcept {
    EnterCriticalSection(&cs_);
    const float globalMaster = categoryVolumes_[0];
    const float catVol = (cat > 0u && cat < kMaxCategories) ? categoryVolumes_[cat] : 1.0f;
    LeaveCriticalSection(&cs_);
    return globalMaster * catVol;
  }

  void computeRpcDeltas(float& outVolDb,
                        float& outPitchCents,
                        const std::array<float, kMaxVariables>* localVars = nullptr,
                        const std::array<bool, kMaxVariables>* localSet = nullptr) {
    outVolDb = 0.0f;
    outPitchCents = 0.0f;
    EnterCriticalSection(&cs_);
    for (const auto& curve : xgs_.rpcCurves) {
      if (curve.variableIndex < kMaxVariables) {
        const float varVal = (localVars && localSet && (*localSet)[curve.variableIndex])
                                 ? (*localVars)[curve.variableIndex]
                                 : globalVars_[curve.variableIndex];
        const float val = evaluateRpcCurve(curve, varVal);
        if (curve.property == 0u) {
          outVolDb += val;
        } else if (curve.property == 1u) {
          outPitchCents += val;
        }
      }
    }
    LeaveCriticalSection(&cs_);
  }

  bool decodeWaveFromBanks(const std::string& preferredBankName,
                           uint8_t wbIdx,
                           uint16_t waveIdx,
                           std::vector<int16_t>& outPcm,
                           uint16_t* outChannels,
                           uint32_t* outRate,
                           bool* outHasLoop = nullptr) {
    EnterCriticalSection(&cs_);
    DxcaXactWaveBank* wb = nullptr;
    if (!preferredBankName.empty()) {
      for (auto* cand : waveBanks_) {
        if (cand && _stricmp(cand->parsed().name.c_str(), preferredBankName.c_str()) == 0) {
          wb = cand;
          break;
        }
      }
    }
    if (!wb && wbIdx < waveBanks_.size()) {
      wb = waveBanks_[wbIdx];
    }
    if (!wb) {
      LeaveCriticalSection(&cs_);
      return false;
    }
    const ParsedWaveBank& parsed = wb->parsed();
    if (waveIdx >= parsed.entries.size()) {
      LeaveCriticalSection(&cs_);
      return false;
    }
    *outChannels = parsed.entries[waveIdx].format.channels;
    *outRate = parsed.entries[waveIdx].format.sampleRate;
    if (outHasLoop) {
      *outHasLoop = (parsed.entries[waveIdx].loopLength > 0u);
    }
    const bool ok = decodeWaveEntryPcm16(wb->rawBytes(), parsed, waveIdx, outPcm);
    LeaveCriticalSection(&cs_);
    return ok;
  }

  void stopWavesForBank(DxcaXactWaveBank* wb, uint16_t waveIndex, DWORD flags) {
    std::vector<DxcaXactWave*> matching;
    EnterCriticalSection(&cs_);
    for (auto* w : waves_) {
      if (w && w->waveBank() == wb && (waveIndex == 0xFFFFu || w->waveIndex() == waveIndex)) {
        matching.push_back(w);
      }
    }
    LeaveCriticalSection(&cs_);
    for (auto* w : matching) {
      bool alive = false;
      EnterCriticalSection(&cs_);
      alive = (std::find(waves_.begin(), waves_.end(), w) != waves_.end());
      LeaveCriticalSection(&cs_);
      if (alive) {
        w->Stop(flags);
      }
    }
  }

  void trackWave(DxcaXactWave* w) {
    EnterCriticalSection(&cs_);
    waves_.push_back(w);
    LeaveCriticalSection(&cs_);
  }
  void untrackAndDeleteWave(DxcaXactWave* w) {
    EnterCriticalSection(&cs_);
    waves_.erase(std::remove(waves_.begin(), waves_.end(), w), waves_.end());
    LeaveCriticalSection(&cs_);
    delete w;
  }
  void untrackAndDeleteWaveBank(DxcaXactWaveBank* wb) {
    stopWavesForBank(wb, 0xFFFFu, 0u);
    EnterCriticalSection(&cs_);
    for (auto* w : waves_) {
      if (w && w->waveBank() == wb) {
        w->detachWaveBank();
      }
    }
    waveBanks_.erase(std::remove(waveBanks_.begin(), waveBanks_.end(), wb), waveBanks_.end());
    LeaveCriticalSection(&cs_);
    emitNotification(kNotifyWaveBankDestroyed, 0u, nullptr, wb, nullptr, nullptr);
    delete wb;
  }
  void trackCue(DxcaXactCue* c) {
    EnterCriticalSection(&cs_);
    cues_.push_back(c);
    LeaveCriticalSection(&cs_);
  }
  void untrackAndDeleteCue(DxcaXactCue* c) {
    EnterCriticalSection(&cs_);
    cues_.erase(std::remove(cues_.begin(), cues_.end(), c), cues_.end());
    LeaveCriticalSection(&cs_);
    emitNotification(kNotifyCueDestroyed, c->cueIndex(), c->soundBank(), nullptr, c, nullptr);
    delete c;
  }
  void untrackAndDeleteSoundBank(DxcaXactSoundBank* sb) {
    stopCuesForSoundBank(sb, 0xFFFFu, 0u);
    EnterCriticalSection(&cs_);
    for (auto* c : cues_) {
      if (c && c->soundBank() == sb) {
        c->detachSoundBank();
      }
    }
    soundBanks_.erase(std::remove(soundBanks_.begin(), soundBanks_.end(), sb), soundBanks_.end());
    LeaveCriticalSection(&cs_);
    emitNotification(kNotifySoundBankDestroyed, 0u, sb, nullptr, nullptr, nullptr);
    delete sb;
  }
  void stopCuesForSoundBank(DxcaXactSoundBank* sb, uint16_t cueIndex, DWORD flags) {
    std::vector<DxcaXactCue*> matching;
    EnterCriticalSection(&cs_);
    for (auto* c : cues_) {
      if (c && c->soundBank() == sb && (cueIndex == 0xFFFFu || c->cueIndex() == cueIndex)) {
        matching.push_back(c);
      }
    }
    LeaveCriticalSection(&cs_);
    for (auto* c : matching) {
      bool alive = false;
      EnterCriticalSection(&cs_);
      alive = (std::find(cues_.begin(), cues_.end(), c) != cues_.end());
      LeaveCriticalSection(&cs_);
      if (alive) {
        c->Stop(flags);
      }
    }
  }

  void emitNotification(uint8_t type,
                        uint16_t cueIndex,
                        void* pSoundBank,
                        void* pWaveBank,
                        void* pCue,
                        void* pWave) {
    if (!notifyCb_) return;
    std::vector<void*> matchedContexts;
    EnterCriticalSection(&cs_);
    for (auto it = notifHooks_.begin(); it != notifHooks_.end();) {
      const auto& h = *it;
      if (h.type == type &&
          (!h.pCue || h.pCue == pCue) &&
          (!h.pSoundBank || h.pSoundBank == pSoundBank) &&
          (!h.pWaveBank || h.pWaveBank == pWaveBank) &&
          (!h.pWave || h.pWave == pWave) &&
          (h.cueIndex == 0xFFFFu || h.cueIndex == cueIndex)) {
        matchedContexts.push_back(h.pvContext);
        if ((h.flags & 0x01u) == 0u) {
          it = notifHooks_.erase(it);
          continue;
        }
      }
      ++it;
    }
    LeaveCriticalSection(&cs_);
    if (matchedContexts.empty()) return;

    XactNotification notif{};
    notif.type = type;
    notif.timeStamp = static_cast<int32_t>(GetTickCount());
    if (pCue != nullptr || type == kNotifyCueStop || type == kNotifyCueDestroyed) {
      #pragma pack(push, 1)
      struct CueNotifPayload {
        uint16_t cueIndex;
        void* pSoundBank;
        void* pCue;
      };
      #pragma pack(pop)
      CueNotifPayload cp{cueIndex, pSoundBank, pCue};
      std::memcpy(notif.payload, &cp, std::min(sizeof(cp), sizeof(notif.payload)));
    } else if (pWaveBank != nullptr) {
      std::memcpy(notif.payload, &pWaveBank, sizeof(pWaveBank));
    } else if (pSoundBank != nullptr) {
      std::memcpy(notif.payload, &pSoundBank, sizeof(pSoundBank));
    } else if (pWave != nullptr) {
      std::memcpy(notif.payload, &pWave, sizeof(pWave));
    }

    for (void* ctx : matchedContexts) {
      notif.pvContext = ctx;
      notifyCb_(&notif);
    }
  }

 private:
  LONG refCount_ = 1;
  CRITICAL_SECTION cs_{};
  bool initialized_ = false;
  bool sessionOpen_ = false;
  XactNotificationCallback notifyCb_ = nullptr;
  ParsedGlobalSettings xgs_{};
  std::array<float, kMaxCategories> categoryVolumes_{};
  std::array<float, kMaxVariables> globalVars_{};
  std::array<bool, kXactMaxVoices> voiceUsed_{};
  std::atomic<uint32_t> nextBufferSeq_{0u};
  std::vector<DxcaXactWaveBank*> waveBanks_{};
  std::vector<DxcaXactSoundBank*> soundBanks_{};
  std::vector<DxcaXactCue*> cues_{};
  std::vector<DxcaXactWave*> waves_{};
  std::vector<XactNotificationDesc> notifHooks_{};
};

HRESULT STDMETHODCALLTYPE DxcaXactWave::Destroy() {
  if (voiceId_ != 0u) {
    engine_->releaseVoice(voiceId_);
    voiceId_ = 0u;
  }
  engine_->untrackAndDeleteWave(this);
  return S_OK;
}

HRESULT STDMETHODCALLTYPE DxcaXactWave::Play() {
  if (pcm16_.empty()) {
    state_ = kXactStateStopped;
    return S_OK;
  }
  if (voiceId_ == 0u) {
    voiceId_ = engine_->allocateVoice();
  }
  if (voiceId_ == 0u) {
    return E_FAIL;
  }
  if (!engine_->submitPcmToVoice(voiceId_, pcm16_.data(), pcm16_.size(), channels_, sampleRate_,
                                 std::clamp(volume_ * matrixGain_, 0.0f, 4.0f),
                                 xactPitchCentsToRatio(pitchCents_), loopCount_ == 255u)) {
    return E_FAIL;
  }
  if (pan_ != 0.0f) {
    DxcaCmdVoiceParamsPayload vp{};
    vp.pan = pan_;
    vp.paramMask = DXCA_VPARAM_PAN;
    winedxca_submit_packet(DXCA_CMD_VOICE_SET_PARAMS, voiceId_, &vp, sizeof(vp), 0, nullptr);
  }
  state_ = kXactStatePlaying;
  return S_OK;
}

HRESULT STDMETHODCALLTYPE DxcaXactWave::Stop(DWORD) {
  if (voiceId_ != 0u) {
    winedxca_submit_packet(DXCA_CMD_VOICE_STOP, voiceId_, nullptr, 0u, 1, nullptr);
  }
  state_ = kXactStateStopped;
  return S_OK;
}

HRESULT STDMETHODCALLTYPE DxcaXactWave::Pause(BOOL fPause) {
  if (fPause) {
    if (state_ != kXactStatePlaying) return S_OK;
    if (voiceId_ != 0u) {
      winedxca_submit_packet(DXCA_CMD_VOICE_PAUSE, voiceId_, nullptr, 0u, 1, nullptr);
    }
    state_ = kXactStatePaused;
  } else {
    if (state_ != kXactStatePaused) return S_OK;
    if (voiceId_ != 0u) {
      winedxca_submit_packet(DXCA_CMD_VOICE_PLAY, voiceId_, nullptr, 0u, 1, nullptr);
    }
    state_ = kXactStatePlaying;
  }
  return S_OK;
}

HRESULT STDMETHODCALLTYPE DxcaXactWave::SetPitch(int16_t pitch) {
  pitchCents_ = static_cast<float>(pitch);
  if (voiceId_ != 0u) {
    DxcaCmdVoiceParamsPayload vp{};
    vp.pitch = xactPitchCentsToRatio(pitchCents_);
    vp.paramMask = DXCA_VPARAM_PITCH;
    winedxca_submit_packet(DXCA_CMD_VOICE_SET_PARAMS, voiceId_, &vp, sizeof(vp), 0, nullptr);
  }
  return S_OK;
}

HRESULT STDMETHODCALLTYPE DxcaXactWave::SetVolume(float volume) {
  volume_ = dxca::xact::clampXactLinearGain(volume);
  if (voiceId_ != 0u) {
    DxcaCmdVoiceParamsPayload vp{};
    vp.gain = dxca::xact::clampXactLinearGain(volume_ * matrixGain_);
    vp.pan = pan_;
    vp.paramMask = DXCA_VPARAM_GAIN | DXCA_VPARAM_PAN;
    winedxca_submit_packet(DXCA_CMD_VOICE_SET_PARAMS, voiceId_, &vp, sizeof(vp), 0, nullptr);
  }
  return S_OK;
}

static void xactMatrixToGainPan(uint32_t srcCh, uint32_t dstCh, const float* mat,
                                float& outGain, float& outPan) noexcept {
  outGain = 1.0f;
  outPan = 0.0f;
  if (!mat || srcCh == 0u || dstCh == 0u) return;
  auto safeMag = [](float v) noexcept -> float { return std::isfinite(v) ? std::fabs(v) : 0.0f; };
  float sumL = 0.0f;
  float sumR = 0.0f;
  for (uint32_t s = 0u; s < srcCh; ++s) {
    const float* row = mat + static_cast<size_t>(s) * dstCh;
    sumL += safeMag(row[0]);
    sumR += safeMag(dstCh >= 2u ? row[1] : row[0]);
  }
  const uint64_t lM = static_cast<uint64_t>(
      std::llround(std::clamp(static_cast<double>(sumL) * 1000.0, 0.0, 1.0e8)));
  const uint64_t rM = static_cast<uint64_t>(
      std::llround(std::clamp(static_cast<double>(sumR) * 1000.0, 0.0, 1.0e8)));
  const auto gp = dxca::generated::spatial_ca::computeMatrixGainPanMilli(lM, rM, 4000u);
  outGain = static_cast<float>(gp.gainMilli) * 0.001f;
  outPan = static_cast<float>(gp.panMilli) * 0.001f;
}

HRESULT STDMETHODCALLTYPE DxcaXactWave::SetMatrixCoefficients(
    uint32_t srcCh, uint32_t dstCh, float* mat) {
  if (!mat || srcCh == 0u || dstCh == 0u) return E_INVALIDARG;
  xactMatrixToGainPan(srcCh, dstCh, mat, matrixGain_, pan_);
  if (voiceId_ != 0u) {
    DxcaCmdVoiceParamsPayload vp{};
    vp.gain = dxca::xact::clampXactLinearGain(volume_ * matrixGain_);
    vp.pan = pan_;
    vp.paramMask = DXCA_VPARAM_GAIN | DXCA_VPARAM_PAN;
    winedxca_submit_packet(DXCA_CMD_VOICE_SET_PARAMS, voiceId_, &vp, sizeof(vp), 0, nullptr);
  }
  return S_OK;
}

#pragma pack(push, 1)
struct XactWavePropertiesWire {
  char friendlyName[64];
  uint32_t formatMiniHeader;
  uint32_t durationInSamples;
  uint32_t loopStartSample;
  uint32_t loopTotalSamples;
  BOOL streaming;
};
struct XactWaveInstancePropertiesWire {
  XactWavePropertiesWire properties;
  BOOL backgroundMusic;
};
#pragma pack(pop)
static_assert(sizeof(XactWavePropertiesWire) == 84u);
static_assert(sizeof(XactWaveInstancePropertiesWire) == 88u);

HRESULT STDMETHODCALLTYPE DxcaXactWave::GetProperties(void* pProperties) {
  if (!pProperties) return E_POINTER;
  XactWaveInstancePropertiesWire wire{};
  std::snprintf(wire.properties.friendlyName, sizeof(wire.properties.friendlyName), "%s",
                waveName_.c_str());
  wire.properties.formatMiniHeader = encodePackedWaveFormat(
      fmtInfo_.codec, fmtInfo_.channels, fmtInfo_.sampleRate, fmtInfo_.blockAlign,
      fmtInfo_.bitsPerSample >= 16u);
  wire.properties.durationInSamples =
      fmtInfo_.durationSamples != 0u
          ? fmtInfo_.durationSamples
          : static_cast<uint32_t>(pcm16_.size() / std::max<uint16_t>(1u, channels_));
  wire.properties.loopStartSample = loopStart_;
  wire.properties.loopTotalSamples = loopLength_;
  wire.backgroundMusic = FALSE;
  std::memcpy(pProperties, &wire, sizeof(wire));
  return S_OK;
}

void DxcaXactWave::pollState() {
  if (state_ != kXactStatePlaying || voiceId_ == 0u) return;
  if (const DxcaSharedCursorSlot* slot = winedxca_get_cursor_slot(voiceId_)) {
    (void)__atomic_load_n(&slot->completedRenderEpoch, __ATOMIC_ACQUIRE);
    if (__atomic_load_n(&slot->voiceState, __ATOMIC_RELAXED) == DXCA_VOICE_STOPPED) {
      engine_->releaseVoice(voiceId_);
      voiceId_ = 0u;
      state_ = kXactStateStopped;
    }
  }
}

HRESULT STDMETHODCALLTYPE DxcaXactWaveBank::Destroy() {
  engine_->untrackAndDeleteWaveBank(this);
  return S_OK;
}

#if !DXCA_XACT_LEGACY20
HRESULT STDMETHODCALLTYPE DxcaXactWaveBank::GetWaveProperties(uint16_t nWaveIndex,
                                                              void* pWaveProperties) {
  if (!pWaveProperties) return E_POINTER;
  if (nWaveIndex >= parsed_.entries.size()) return E_INVALIDARG;
  const WaveEntry& e = parsed_.entries[nWaveIndex];
  XactWavePropertiesWire wire{};
  std::snprintf(wire.friendlyName, sizeof(wire.friendlyName), "%s", e.name.c_str());
  wire.formatMiniHeader = encodePackedWaveFormat(
      e.format.codec, e.format.channels, e.format.sampleRate, e.format.blockAlign,
      e.format.bitsPerSample >= 16u);
  wire.durationInSamples = e.format.durationSamples;
  wire.loopStartSample = e.loopStart;
  wire.loopTotalSamples = e.loopLength;
  std::memcpy(pWaveProperties, &wire, sizeof(wire));
  return S_OK;
}

HRESULT STDMETHODCALLTYPE DxcaXactWaveBank::Stop(uint16_t nWaveIndex, DWORD dwFlags) {
  engine_->stopWavesForBank(this, nWaveIndex, dwFlags);
  return S_OK;
}
#endif

HRESULT STDMETHODCALLTYPE DxcaXactWaveBank::Prepare(
    uint16_t nWaveIndex, DWORD, DWORD, uint8_t nLoopCount, IXact3WaveCom** ppWave) {
  if (!ppWave) return E_POINTER;
  if (nWaveIndex >= parsed_.entries.size()) return E_INVALIDARG;
  std::vector<int16_t> pcm;
  (void)decodeWaveEntryPcm16(raw_, parsed_, nWaveIndex, pcm);
  const WaveEntry& entry = parsed_.entries[nWaveIndex];
  auto* w = new (std::nothrow) DxcaXactWave(
      engine_, this, nWaveIndex, entry.name, entry.format, entry.loopStart, entry.loopLength,
      std::move(pcm), nLoopCount);
  if (!w) return E_OUTOFMEMORY;
  engine_->trackWave(w);
  *ppWave = w;
  return S_OK;
}

HRESULT STDMETHODCALLTYPE DxcaXactWaveBank::Play(
    uint16_t nWaveIndex, DWORD flags, DWORD playOff, uint8_t loopCount, IXact3WaveCom** ppWave) {
  IXact3WaveCom* w = nullptr;
  const HRESULT hr = Prepare(nWaveIndex, flags, playOff, loopCount, &w);
  if (FAILED(hr)) return hr;
  if (!ppWave) {
    static_cast<DxcaXactWave*>(w)->setAutoReclaim(true);
  }
  (void)w->Play();
  if (ppWave) *ppWave = w;
  return S_OK;
}

HRESULT STDMETHODCALLTYPE DxcaXactCue::Play() {
  if (meta_.variations.empty()) {
    state_ = kXactStateStopped;
    return S_OK;
  }
  const SoundVariation& v = meta_.variations.front();
  std::string preferredWb;
  if (soundBank_ && v.waveBankIndex < soundBank_->parsed().waveBankNames.size()) {
    preferredWb = soundBank_->parsed().waveBankNames[v.waveBankIndex];
  }
  std::vector<int16_t> pcm;
  uint16_t ch = 1u;
  uint32_t rate = 48000u;
  bool hasLoop = false;
  if (!engine_->decodeWaveFromBanks(preferredWb, v.waveBankIndex, v.waveIndex, pcm, &ch, &rate,
                                    &hasLoop) ||
      pcm.empty()) {
    state_ = kXactStateStopped;
    return S_OK;
  }
  if (voiceId_ == 0u) {
    voiceId_ = engine_->allocateVoice();
  }
  if (voiceId_ == 0u) {
    return E_FAIL;
  }
  float rpcVolDb = 0.0f;
  float rpcPitchCents = 0.0f;
  engine_->computeRpcDeltas(rpcVolDb, rpcPitchCents, &localVars_, &localVarSet_);
  const float gain = xactDbToLinear(meta_.volumeDb + rpcVolDb) *
                     engine_->categoryVolume(meta_.category) * matrixGain_;
  const float pitchRatio = xactPitchCentsToRatio(meta_.pitchCents + rpcPitchCents);
  if (!engine_->submitPcmToVoice(voiceId_, pcm.data(), pcm.size(), ch, rate, gain, pitchRatio,
                                 hasLoop)) {
    return E_FAIL;
  }
  if (pan_ != 0.0f) {
    DxcaCmdVoiceParamsPayload vp{};
    vp.pan = pan_;
    vp.paramMask = DXCA_VPARAM_PAN;
    winedxca_submit_packet(DXCA_CMD_VOICE_SET_PARAMS, voiceId_, &vp, sizeof(vp), 0, nullptr);
  }
  state_ = kXactStatePlaying;
  return S_OK;
}

void DxcaXactCue::refreshVoiceParams() {
  if (voiceId_ == 0u || (state_ != kXactStatePlaying && state_ != kXactStatePaused)) {
    return;
  }
  float rpcVolDb = 0.0f;
  float rpcPitchCents = 0.0f;
  engine_->computeRpcDeltas(rpcVolDb, rpcPitchCents, &localVars_, &localVarSet_);
  DxcaCmdVoiceParamsPayload vp{};
  vp.gain = dxca::xact::clampXactLinearGain(
      xactDbToLinear(meta_.volumeDb + rpcVolDb) * engine_->categoryVolume(meta_.category) * matrixGain_);
  vp.pitch = std::clamp(xactPitchCentsToRatio(meta_.pitchCents + rpcPitchCents), 0.25f, 4.0f);
  vp.pan = pan_;
  vp.paramMask = DXCA_VPARAM_GAIN | DXCA_VPARAM_PITCH | DXCA_VPARAM_PAN;
  winedxca_submit_packet(DXCA_CMD_VOICE_SET_PARAMS, voiceId_, &vp, sizeof(vp), 0, nullptr);
}

HRESULT STDMETHODCALLTYPE DxcaXactCue::SetMatrixCoefficients(
    uint32_t srcCh, uint32_t dstCh, float* mat) {
  if (!mat || srcCh == 0u || dstCh == 0u) return E_INVALIDARG;
  xactMatrixToGainPan(srcCh, dstCh, mat, matrixGain_, pan_);
  refreshVoiceParams();
  return S_OK;
}

HRESULT STDMETHODCALLTYPE DxcaXactCue::Stop(DWORD) {
  if (voiceId_ != 0u) {
    winedxca_submit_packet(DXCA_CMD_VOICE_STOP, voiceId_, nullptr, 0u, 1, nullptr);
  }
  if (state_ != kXactStateStopped) {
    state_ = kXactStateStopped;
    engine_->emitNotification(kNotifyCueStop, cueIndex_, soundBank_, nullptr, this, nullptr);
  }
  return S_OK;
}

HRESULT STDMETHODCALLTYPE DxcaXactCue::Destroy() {
  if (voiceId_ != 0u) {
    engine_->releaseVoice(voiceId_);
    voiceId_ = 0u;
  }
  engine_->untrackAndDeleteCue(this);
  return S_OK;
}

uint16_t STDMETHODCALLTYPE DxcaXactCue::GetVariableIndex(const char* szFriendlyName) {
  return engine_ ? engine_->GetGlobalVariableIndex(szFriendlyName) : 0xFFFFu;
}

HRESULT STDMETHODCALLTYPE DxcaXactCue::SetVariable(uint16_t nIndex, float nValue) {
  if (nIndex >= kMaxVariables) return E_INVALIDARG;
  localVars_[nIndex] = nValue;
  localVarSet_[nIndex] = true;
  refreshVoiceParams();
  return S_OK;
}

HRESULT STDMETHODCALLTYPE DxcaXactCue::GetVariable(uint16_t nIndex, float* nValue) {
  if (!nValue) return E_POINTER;
  if (nIndex >= kMaxVariables) return E_INVALIDARG;
  *nValue = localVars_[nIndex];
  return S_OK;
}

HRESULT STDMETHODCALLTYPE DxcaXactCue::Pause(BOOL fPause) {
  if (fPause) {
    if (state_ != kXactStatePlaying) return S_OK;
    if (voiceId_ != 0u) {
      winedxca_submit_packet(DXCA_CMD_VOICE_PAUSE, voiceId_, nullptr, 0u, 1, nullptr);
    }
    state_ = kXactStatePaused;
  } else {
    if (state_ != kXactStatePaused) return S_OK;
    if (voiceId_ != 0u) {
      winedxca_submit_packet(DXCA_CMD_VOICE_PLAY, voiceId_, nullptr, 0u, 1, nullptr);
    }
    state_ = kXactStatePlaying;
  }
  return S_OK;
}

void DxcaXactCue::pollState() {
  if (state_ != kXactStatePlaying || voiceId_ == 0u) return;
  if (const DxcaSharedCursorSlot* slot = winedxca_get_cursor_slot(voiceId_)) {
    (void)__atomic_load_n(&slot->completedRenderEpoch, __ATOMIC_ACQUIRE);
    if (__atomic_load_n(&slot->voiceState, __ATOMIC_RELAXED) == DXCA_VOICE_STOPPED) {
      engine_->releaseVoice(voiceId_);
      voiceId_ = 0u;
      state_ = kXactStateStopped;
      engine_->emitNotification(kNotifyCueStop, cueIndex_, soundBank_, nullptr, this, nullptr);
    }
  }
}

HRESULT STDMETHODCALLTYPE DxcaXactSoundBank::Prepare(
    uint16_t nCueIndex, DWORD, LONG, IXact3CueCom** ppCue) {
  if (!ppCue) return E_POINTER;
  if (nCueIndex >= parsed_.cues.size()) return E_INVALIDARG;
  auto* cue = new (std::nothrow) DxcaXactCue(engine_, this, nCueIndex, parsed_.cues[nCueIndex]);
  if (!cue) return E_OUTOFMEMORY;
  engine_->trackCue(cue);
  *ppCue = cue;
  return S_OK;
}

HRESULT STDMETHODCALLTYPE DxcaXactSoundBank::Play(
    uint16_t nCueIndex, DWORD flags, LONG timeOff, IXact3CueCom** ppCue) {
  IXact3CueCom* cue = nullptr;
  const HRESULT hr = Prepare(nCueIndex, flags, timeOff, &cue);
  if (FAILED(hr)) return hr;
  if (!ppCue) {
    static_cast<DxcaXactCue*>(cue)->setAutoReclaim(true);
  }
  (void)cue->Play();
  if (ppCue) *ppCue = cue;
  return S_OK;
}

HRESULT STDMETHODCALLTYPE DxcaXactSoundBank::Stop(uint16_t nCueIndex, DWORD dwFlags) {
  engine_->stopCuesForSoundBank(this, nCueIndex, dwFlags);
  return S_OK;
}

HRESULT STDMETHODCALLTYPE DxcaXactSoundBank::Destroy() {
  engine_->untrackAndDeleteSoundBank(this);
  return S_OK;
}

class DxcaXactClassFactory final : public IClassFactory {
 public:
  DxcaXactClassFactory() { gActiveObjects.fetch_add(1, std::memory_order_relaxed); }
  ~DxcaXactClassFactory() { gActiveObjects.fetch_sub(1, std::memory_order_relaxed); }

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
    auto* eng = new (std::nothrow) DxcaXactEngine();
    if (!eng) return E_OUTOFMEMORY;
    const HRESULT hr = eng->QueryInterface(riid, ppv);
    eng->Release();
    return hr;
  }
  HRESULT STDMETHODCALLTYPE LockServer(BOOL) override { return S_OK; }

 private:
  LONG refCount_ = 1;
};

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
  if (!isKnownXactClsid(rclsid)) {
    return CLASS_E_CLASSNOTAVAILABLE;
  }
  auto* fac = new (std::nothrow) DxcaXactClassFactory();
  if (!fac) return E_OUTOFMEMORY;
  const HRESULT hr = fac->QueryInterface(riid, ppv);
  fac->Release();
  return hr;
}

HRESULT WINAPI DllCanUnloadNow(void) {
  return (gActiveObjects.load(std::memory_order_acquire) == 0) ? S_OK : S_FALSE;
}

HRESULT WINAPI DllRegisterServer(void) {
  wchar_t modPath[MAX_PATH] = L"C:\\windows\\system32\\xactengine3_7.dll";
  if (gModuleHandle) {
    wchar_t queried[MAX_PATH]{};
    const DWORD len = GetModuleFileNameW(gModuleHandle, queried, MAX_PATH);
    if (len > 0u && len < MAX_PATH) {
      wcsncpy(modPath, queried, MAX_PATH - 1u);
      modPath[MAX_PATH - 1u] = L'\0';
    }
  }
  constexpr XactVersionIds ids = currentVersionIds();
  const GUID clsids[] = {ids.engineClsid, ids.auditionClsid, ids.debugClsid};
  bool ok = true;
  for (const GUID& g : clsids) {
    wchar_t clsidSubkey[128]{};
    wchar_t inprocSubkey[128]{};
    dxca::pe::makeClsidSubkeyW(g, nullptr, clsidSubkey, 128u);
    dxca::pe::makeClsidSubkeyW(g, L"\\InprocServer32", inprocSubkey, 128u);
    ok &= dxca::pe::writeRegSzW(HKEY_CLASSES_ROOT, clsidSubkey, nullptr, L"dxca XACT Engine");
    ok &= dxca::pe::writeRegSzW(HKEY_CLASSES_ROOT, inprocSubkey, nullptr, modPath);
    ok &= dxca::pe::writeRegSzW(HKEY_CLASSES_ROOT, inprocSubkey, L"ThreadingModel", L"Both");
  }
  return ok ? S_OK : E_FAIL;
}

HRESULT WINAPI DllUnregisterServer(void) {
  constexpr XactVersionIds ids = currentVersionIds();
  const GUID clsids[] = {ids.engineClsid, ids.auditionClsid, ids.debugClsid};
  for (const GUID& g : clsids) {
    wchar_t clsidSubkey[128]{};
    dxca::pe::makeClsidSubkeyW(g, nullptr, clsidSubkey, 128u);
    (void)RegDeleteTreeW(HKEY_CLASSES_ROOT, clsidSubkey);
  }
  return S_OK;
}

}  // extern "C"
