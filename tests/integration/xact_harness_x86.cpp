// SPDX-License-Identifier: LGPL-2.1-or-later
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mmreg.h>
#include <objbase.h>

#include "xact_core.hpp"

#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

namespace {

using namespace dxca::xact;

constexpr GUID kClsidXact37 = {
    0xbcc782bcu, 0x6492u, 0x4c22u, {0x8cu, 0x35u, 0xf5u, 0xd7u, 0x2fu, 0xe7u, 0x3cu, 0x6eu}};
constexpr GUID kIidIXact3Engine = {
    0xb1ee676au, 0xd9cdu, 0x4d2au, {0x89u, 0xa8u, 0xfau, 0x53u, 0xebu, 0x9eu, 0x48u, 0x0bu}};

constexpr uint32_t kXactStatePlaying = 0x00000008u;

constexpr uint8_t kNotifyCueStop = 3u;
constexpr uint8_t kNotifyCueDestroyed = 4u;
constexpr uint8_t kNotifyWaveBankPrepared = 17u;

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

struct IXact3CueCom {
  virtual HRESULT STDMETHODCALLTYPE Play() = 0;
  virtual HRESULT STDMETHODCALLTYPE Stop(DWORD dwFlags) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetState(DWORD* pdwState) = 0;
  virtual HRESULT STDMETHODCALLTYPE Destroy() = 0;
  virtual HRESULT STDMETHODCALLTYPE SetMatrixCoefficients(uint32_t uSrcChannelCount,
                                                          uint32_t uDstChannelCount,
                                                          float* pMatrixCoefficients) = 0;
  virtual uint16_t STDMETHODCALLTYPE GetVariableIndex(const char* szFriendlyName) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetVariable(uint16_t nIndex, float nValue) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetVariable(uint16_t nIndex, float* nValue) = 0;
  virtual HRESULT STDMETHODCALLTYPE Pause(BOOL fPause) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetProperties(XactCueInstanceProperties** ppProperties) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetOutputVoices(const void* pSendList) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetOutputVoiceMatrix(const void* pDestinationVoice,
                                                         uint32_t uSourceChannels,
                                                         uint32_t uDestinationChannels,
                                                         const float* pLevelMatrix) = 0;
};

struct IXact3WaveBankCom {
  virtual HRESULT STDMETHODCALLTYPE Destroy() = 0;
  virtual HRESULT STDMETHODCALLTYPE GetNumWaves(uint16_t* pnNumWaves) = 0;
  virtual uint16_t STDMETHODCALLTYPE GetWaveIndex(const char* szFriendlyName) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetWaveProperties(uint16_t nWaveIndex, void* pWaveProps) = 0;
  virtual HRESULT STDMETHODCALLTYPE Prepare(uint16_t nWaveIndex, DWORD dwFlags, DWORD dwPlayOffset,
                                            uint8_t nLoopCount, IXact3WaveCom** ppWave) = 0;
  virtual HRESULT STDMETHODCALLTYPE Play(uint16_t nWaveIndex, DWORD dwFlags, DWORD dwPlayOffset,
                                         uint8_t nLoopCount, IXact3WaveCom** ppWave) = 0;
  virtual HRESULT STDMETHODCALLTYPE Stop(uint16_t nWaveIndex, DWORD dwFlags) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetState(DWORD* pdwState) = 0;
};

struct IXact3SoundBankCom {
  virtual uint16_t STDMETHODCALLTYPE GetCueIndex(const char* szFriendlyName) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetNumCues(uint16_t* pnNumCues) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetCueProperties(uint16_t nCueIndex,
                                                     XactCueProperties* pProperties) = 0;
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
  virtual HRESULT STDMETHODCALLTYPE GetFinalMixFormat(WAVEFORMATEXTENSIBLE* pFinalMixFormat) = 0;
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

struct IXact20EngineCom : public IUnknown {
  virtual HRESULT STDMETHODCALLTYPE GetRendererCount(uint16_t* pnRendererCount) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetRendererDetails(uint16_t nRendererIndex,
                                                       XactRendererDetails* pRendererDetails) = 0;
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

constexpr GUID kClsidXact20 = {
    0x0aa000aau, 0xf404u, 0x11d9u, {0xbdu, 0x7au, 0x00u, 0x10u, 0xdcu, 0x4fu, 0x8fu, 0x81u}};
constexpr GUID kIidIXact20Engine = {
    0x0aa000a0u, 0xf404u, 0x11d9u, {0xbdu, 0x7au, 0x00u, 0x10u, 0xdcu, 0x4fu, 0x8fu, 0x81u}};
constexpr GUID kClsidXact27 = {
    0xcd0d66ecu, 0x8057u, 0x43f5u, {0xacu, 0xbdu, 0x66u, 0xdfu, 0xb3u, 0x6fu, 0xd7u, 0x8cu}};
constexpr GUID kIidIXact27Engine = {
    0xc2f0af68u, 0x1f6du, 0x40edu, {0x96u, 0x4fu, 0x26u, 0x25u, 0x68u, 0x42u, 0xedu, 0xc4u}};
constexpr GUID kClsidXact30 = {
    0x3b80ee2au, 0xb0f5u, 0x4780u, {0x9eu, 0x30u, 0x90u, 0xcbu, 0x39u, 0x68u, 0x5bu, 0x03u}};
constexpr GUID kIidIXact30Engine = {
    0x9e33f661u, 0x2d07u, 0x43ecu, {0x97u, 0x04u, 0xbbu, 0xcbu, 0x71u, 0xa5u, 0x49u, 0x72u}};
constexpr GUID kClsidXact35 = {
    0x074b110fu, 0x7f58u, 0x4743u, {0xaeu, 0xa5u, 0x12u, 0xf1u, 0x5bu, 0x50u, 0x74u, 0xedu}};

std::atomic<uint32_t> gWaveBankPrepNotifies{0u};
std::atomic<uint32_t> gCueStopNotifies{0u};
std::atomic<uint32_t> gCueDestroyNotifies{0u};

void CALLBACK onXactNotification(const XactNotification* pNotif) {
  if (!pNotif) return;
  if (pNotif->type == kNotifyWaveBankPrepared) {
    gWaveBankPrepNotifies.fetch_add(1u, std::memory_order_relaxed);
  } else if (pNotif->type == kNotifyCueStop) {
    gCueStopNotifies.fetch_add(1u, std::memory_order_relaxed);
  } else if (pNotif->type == kNotifyCueDestroyed) {
    gCueDestroyNotifies.fetch_add(1u, std::memory_order_relaxed);
  }
}

bool check(bool cond, const char* msg) {
  if (!cond) {
    std::fprintf(stderr, "[xact-harness] FAIL: %s\n", msg);
    return false;
  }
  return true;
}

void writeU16(std::vector<uint8_t>& buf, size_t off, uint16_t v) {
  buf[off + 0u] = static_cast<uint8_t>(v & 0xFFu);
  buf[off + 1u] = static_cast<uint8_t>((v >> 8u) & 0xFFu);
}

void writeU32(std::vector<uint8_t>& buf, size_t off, uint32_t v) {
  buf[off + 0u] = static_cast<uint8_t>(v & 0xFFu);
  buf[off + 1u] = static_cast<uint8_t>((v >> 8u) & 0xFFu);
  buf[off + 2u] = static_cast<uint8_t>((v >> 16u) & 0xFFu);
  buf[off + 3u] = static_cast<uint8_t>((v >> 24u) & 0xFFu);
}

void writeF32(std::vector<uint8_t>& buf, size_t off, float v) {
  uint32_t raw = 0u;
  std::memcpy(&raw, &v, sizeof(raw));
  writeU32(buf, off, raw);
}

std::vector<uint8_t> buildTestWaveBank() {
  // Entry 0: 36,000 samples (0.75 s) of 440 Hz mono 16-bit PCM @ 48 kHz.
  constexpr uint32_t kPcmSamples = 36000u;
  std::vector<uint8_t> pcmBytes(kPcmSamples * 2u, 0u);
  constexpr double kPi2 = 6.28318530717958647692;
  for (uint32_t i = 0u; i < kPcmSamples; ++i) {
    const double s = std::sin(kPi2 * 440.0 * static_cast<double>(i) / 48000.0);
    const int16_t v = static_cast<int16_t>(s * 12000.0);
    writeU16(pcmBytes, i * 2u, static_cast<uint16_t>(v));
  }

  // Entry 1: 128 mono MS-ADPCM blocks (29 bytes/block => 46 samples/block = 5,888 samples).
  constexpr uint32_t kAdpcmBlocks = 128u;
  constexpr uint32_t kAdpcmBlockBytes = 29u;
  std::vector<uint8_t> adpcmBytes(kAdpcmBlocks * kAdpcmBlockBytes, 0u);
  for (uint32_t b = 0u; b < kAdpcmBlocks; ++b) {
    const size_t off = static_cast<size_t>(b) * kAdpcmBlockBytes;
    adpcmBytes[off + 0u] = 0u;
    writeU16(adpcmBytes, off + 1u, 128u);
    writeU16(adpcmBytes, off + 3u, static_cast<uint16_t>(static_cast<int16_t>(1800)));
    writeU16(adpcmBytes, off + 5u, static_cast<uint16_t>(static_cast<int16_t>(900)));
    for (uint32_t j = 7u; j < kAdpcmBlockBytes; ++j) {
      adpcmBytes[off + j] = static_cast<uint8_t>(((b + j) & 1u) ? 0x22u : 0xEEu);
    }
  }

  const uint32_t bankDataOff = 52u;
  const uint32_t bankDataLen = 88u;
  const uint32_t metaOff = bankDataOff + bankDataLen;
  const uint32_t metaLen = 48u;
  const uint32_t namesOff = metaOff + metaLen;
  const uint32_t namesLen = 128u;
  const uint32_t waveOff = namesOff + namesLen;
  const uint32_t waveLen = static_cast<uint32_t>(pcmBytes.size() + adpcmBytes.size());

  std::vector<uint8_t> out(waveOff + waveLen, 0u);
  std::memcpy(out.data(), "WBND", 4u);
  writeU32(out, 4u, 44u);
  writeU32(out, 8u, 44u);
  writeU32(out, 12u, bankDataOff);
  writeU32(out, 16u, bankDataLen);
  writeU32(out, 20u, metaOff);
  writeU32(out, 24u, metaLen);
  writeU32(out, 28u, namesOff);
  writeU32(out, 32u, namesLen);
  writeU32(out, 44u, waveOff);
  writeU32(out, 48u, waveLen);

  writeU32(out, bankDataOff + 0u, 0u);
  writeU32(out, bankDataOff + 4u, 2u);
  std::memcpy(out.data() + bankDataOff + 8u, "TestBank", 8u);
  writeU32(out, bankDataOff + 72u, 24u);
  writeU32(out, bankDataOff + 76u, 64u);

  // Entry 0: BeepPcm (PCM 1ch 48kHz)
  writeU32(out, metaOff + 0u, kPcmSamples << 4u);
  writeU32(out, metaOff + 4u, encodePackedWaveFormat(CodecTag::Pcm, 1u, 48000u, 2u, true));
  writeU32(out, metaOff + 8u, 0u);
  writeU32(out, metaOff + 12u, static_cast<uint32_t>(pcmBytes.size()));

  // Entry 1: HitAdpcm (MS-ADPCM 1ch 44.1kHz, blockAlign=29)
  writeU32(out, metaOff + 24u, (kAdpcmBlocks * 46u) << 4u);
  writeU32(out, metaOff + 28u, encodePackedWaveFormat(CodecTag::Adpcm, 1u, 44100u, 7u, true));
  writeU32(out, metaOff + 32u, static_cast<uint32_t>(pcmBytes.size()));
  writeU32(out, metaOff + 36u, static_cast<uint32_t>(adpcmBytes.size()));

  std::memcpy(out.data() + namesOff + 0u, "BeepPcm", 7u);
  std::memcpy(out.data() + namesOff + 64u, "HitAdpcm", 8u);
  std::memcpy(out.data() + waveOff, pcmBytes.data(), pcmBytes.size());
  std::memcpy(out.data() + waveOff + pcmBytes.size(), adpcmBytes.data(), adpcmBytes.size());
  return out;
}

std::vector<uint8_t> buildTestSoundBank() {
  const uint32_t simpleOff = 128u;
  const uint32_t complexOff = simpleOff + 12u;
  const uint32_t varOff = complexOff + 16u;
  const uint32_t namesOff = varOff + 12u;
  const uint32_t wbNamesOff = namesOff + 32u;
  std::vector<uint8_t> out(wbNamesOff + 64u, 0u);
  std::memcpy(out.data(), "SDBK", 4u);
  writeU16(out, 6u, 46u);
  writeU16(out, 18u, 1u);  // 1 simple cue
  writeU16(out, 20u, 1u);  // 1 complex cue
  writeU16(out, 22u, 2u);  // total cues
  out[24u] = 1u;           // 1 wavebank
  writeU32(out, 28u, simpleOff);
  writeU32(out, 32u, complexOff);
  writeU32(out, 36u, namesOff);
  writeU32(out, 40u, wbNamesOff);
  std::memcpy(out.data() + 44u, "MainSnd", 7u);

  // Cue 0 (UiClick): simple -> wave 0 (BeepPcm), bank 0, cat 1, -2.0 dB, maxInst 4
  writeU16(out, simpleOff + 0u, 0u);
  out[simpleOff + 2u] = 0u;
  writeU16(out, simpleOff + 4u, 1u);
  writeU16(out, simpleOff + 6u, static_cast<uint16_t>(static_cast<int16_t>(-200)));
  writeU16(out, simpleOff + 8u, 0u);
  out[simpleOff + 10u] = 4u;

  // Cue 1 (Impact): complex -> variation 0 picks wave 1 (HitAdpcm)
  writeU16(out, complexOff + 0u, 2u);
  writeU16(out, complexOff + 2u, 1u);
  writeU16(out, complexOff + 4u, 0u);
  writeU16(out, complexOff + 6u, 0u);
  out[complexOff + 8u] = 2u;
  writeU32(out, complexOff + 12u, varOff);

  writeU16(out, varOff + 0u, 1u);
  out[varOff + 2u] = 0u;
  out[varOff + 4u] = 0u;
  out[varOff + 5u] = 127u;
  writeU16(out, varOff + 6u, 0u);
  out[varOff + 8u] = 0u;
  out[varOff + 10u] = 128u;
  out[varOff + 11u] = 255u;

  std::memcpy(out.data() + namesOff, "UiClick\0Impact\0", 15u);
  std::memcpy(out.data() + wbNamesOff, "TestBank", 8u);
  return out;
}

std::vector<uint8_t> buildTestXgs() {
  const uint32_t catsOff = 48u;
  const uint32_t varsOff = catsOff + 24u;
  const uint32_t rpcsOff = varsOff + 16u;
  const uint32_t ptsOff = rpcsOff + 8u;
  const uint32_t namesOff = ptsOff + 24u;
  std::vector<uint8_t> out(namesOff + 32u, 0u);
  std::memcpy(out.data(), "XGSF", 4u);
  writeU16(out, 6u, 46u);
  writeU16(out, 8u, 2u);   // 2 cats
  writeU16(out, 10u, 1u);  // 1 var
  writeU16(out, 12u, 1u);  // 1 rpc
  writeU32(out, 16u, catsOff);
  writeU32(out, 20u, varsOff);
  writeU32(out, 24u, rpcsOff);
  writeU32(out, 28u, namesOff);

  out[catsOff + 0u] = 255u;
  out[catsOff + 12u] = 2u;
  out[catsOff + 13u] = static_cast<uint8_t>(StealPolicy::ReplaceQuietest);

  writeF32(out, varsOff + 4u, 25.0f);
  writeF32(out, varsOff + 8u, 0.0f);
  writeF32(out, varsOff + 12u, 100.0f);

  writeU16(out, rpcsOff + 0u, 0u);
  out[rpcsOff + 3u] = 2u;
  writeU32(out, rpcsOff + 4u, ptsOff);
  writeF32(out, ptsOff + 0u, 0.0f);
  writeF32(out, ptsOff + 4u, 0.0f);
  writeF32(out, ptsOff + 12u, 100.0f);
  writeF32(out, ptsOff + 16u, -24.0f);

  std::memcpy(out.data() + namesOff, "Global\0SFX\0Distance\0", 20u);
  return out;
}

}  // namespace

int main() {
  const HRESULT coHr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
  if (!check(SUCCEEDED(coHr) || coHr == RPC_E_CHANGED_MODE, "CoInitializeEx failed")) {
    return 1;
  }

  // Check legacy XACT versions (2_0, 2_7, 3_0, 3_5) CLSIDs, IIDs, and Engine vtables first
  // so the final AudioSession WAV tap reflects the main xactengine3_7 playback below.
  {
    using GetClassObjFn = HRESULT(WINAPI*)(REFCLSID, REFIID, void**);
    const struct {
      const char* dll;
      GUID clsid;
      GUID iid;
      bool legacy20;
    } cases[] = {
        {"xactengine2_0.dll", kClsidXact20, kIidIXact20Engine, true},
        {"xactengine2_7.dll", kClsidXact27, kIidIXact27Engine, false},
        {"xactengine3_0.dll", kClsidXact30, kIidIXact30Engine, false},
        {"xactengine3_5.dll", kClsidXact35, kIidIXact3Engine, false},
    };
    for (const auto& c : cases) {
      HMODULE hm = LoadLibraryA(c.dll);
      auto gco =
          hm ? reinterpret_cast<GetClassObjFn>(GetProcAddress(hm, "DllGetClassObject")) : nullptr;
      IClassFactory* cf = nullptr;
      if (!check(hm && gco &&
                     SUCCEEDED(gco(c.clsid, IID_IClassFactory, reinterpret_cast<void**>(&cf))) &&
                     cf != nullptr,
                 "legacy xactengine DllGetClassObject failed")) {
        if (cf) cf->Release();
        if (hm) FreeLibrary(hm);
        CoUninitialize();
        return 1;
      }
      uint16_t rc = 0u;
      XactRuntimeParams lrtp{};
      lrtp.lookAheadTime = 250u;
      bool ok = false;
      if (c.legacy20) {
        IXact20EngineCom* e20 = nullptr;
        ok = SUCCEEDED(cf->CreateInstance(nullptr, c.iid, reinterpret_cast<void**>(&e20))) &&
             e20 != nullptr && SUCCEEDED(e20->GetRendererCount(&rc)) && rc >= 1u &&
             SUCCEEDED(e20->Initialize(&lrtp)) && SUCCEEDED(e20->DoWork()) &&
             SUCCEEDED(e20->ShutDown());
        if (e20) e20->Release();
      } else {
        IXact3EngineCom* e3 = nullptr;
        ok = SUCCEEDED(cf->CreateInstance(nullptr, c.iid, reinterpret_cast<void**>(&e3))) &&
             e3 != nullptr && SUCCEEDED(e3->GetRendererCount(&rc)) && rc >= 1u &&
             SUCCEEDED(e3->Initialize(&lrtp)) && SUCCEEDED(e3->DoWork()) &&
             SUCCEEDED(e3->ShutDown());
        if (e3) e3->Release();
      }
      cf->Release();
      FreeLibrary(hm);
      if (!check(ok, "legacy xactengine vtable lifecycle failed")) {
        CoUninitialize();
        return 1;
      }
    }
  }

  HMODULE modXact = LoadLibraryA("xactengine3_7.dll");
  if (!check(modXact != nullptr, "LoadLibraryA(xactengine3_7.dll) failed")) {
    CoUninitialize();
    return 1;
  }

  using RegFn = HRESULT(WINAPI*)();
  auto regFn = reinterpret_cast<RegFn>(GetProcAddress(modXact, "DllRegisterServer"));
  if (!check(regFn != nullptr && SUCCEEDED(regFn()), "DllRegisterServer failed")) {
    FreeLibrary(modXact);
    CoUninitialize();
    return 1;
  }

  IXact3EngineCom* engine = nullptr;
  if (!check(SUCCEEDED(CoCreateInstance(kClsidXact37, nullptr, CLSCTX_INPROC_SERVER,
                                        kIidIXact3Engine, reinterpret_cast<void**>(&engine))) &&
                 engine != nullptr,
             "CoCreateInstance(IXACT3Engine) failed")) {
    FreeLibrary(modXact);
    CoUninitialize();
    return 1;
  }

  uint16_t rendCount = 0u;
  XactRendererDetails details{};
  WAVEFORMATEXTENSIBLE mixFmt{};
  if (!check(SUCCEEDED(engine->GetRendererCount(&rendCount)) && rendCount >= 1u &&
                 SUCCEEDED(engine->GetRendererDetails(0u, &details)) &&
                 SUCCEEDED(engine->GetFinalMixFormat(&mixFmt)) &&
                 mixFmt.Format.nSamplesPerSec == 48000u,
             "Renderer details / mix format check failed")) {
    engine->Release();
    FreeLibrary(modXact);
    CoUninitialize();
    return 1;
  }

  const auto xgsBytes = buildTestXgs();
  XactRuntimeParams rtp{};
  rtp.lookAheadTime = 250u;
  rtp.pGlobalSettingsBuffer = xgsBytes.data();
  rtp.globalSettingsBufferSize = static_cast<uint32_t>(xgsBytes.size());
  rtp.fnNotificationCallback = &onXactNotification;
  if (!check(SUCCEEDED(engine->Initialize(&rtp)), "IXACT3Engine::Initialize failed")) {
    engine->Release();
    FreeLibrary(modXact);
    CoUninitialize();
    return 1;
  }

  for (uint8_t nType : {kNotifyWaveBankPrepared, kNotifyCueStop, kNotifyCueDestroyed}) {
    XactNotificationDesc desc{};
    desc.type = nType;
    desc.flags = 0u;
    desc.cueIndex = 0xFFFFu;
    if (!check(SUCCEEDED(engine->RegisterNotification(&desc)), "RegisterNotification failed")) {
      engine->ShutDown();
      engine->Release();
      FreeLibrary(modXact);
      CoUninitialize();
      return 1;
    }
  }

  const auto wbBytes = buildTestWaveBank();
  const auto sbBytes = buildTestSoundBank();

  IXact3WaveBankCom* wb = nullptr;
  IXact3SoundBankCom* sb = nullptr;
  uint16_t numWaves = 0u;
  uint16_t numCues = 0u;
  if (!check(SUCCEEDED(engine->CreateInMemoryWaveBank(
                 wbBytes.data(), static_cast<DWORD>(wbBytes.size()), 0u, 0u, &wb)) &&
                 wb != nullptr && SUCCEEDED(wb->GetNumWaves(&numWaves)) && numWaves == 2u &&
                 wb->GetWaveIndex("BeepPcm") == 0u && wb->GetWaveIndex("HitAdpcm") == 1u,
             "CreateInMemoryWaveBank / wave lookup failed") ||
      !check(SUCCEEDED(engine->CreateSoundBank(sbBytes.data(), static_cast<DWORD>(sbBytes.size()),
                                               0u, 0u, &sb)) &&
                 sb != nullptr && SUCCEEDED(sb->GetNumCues(&numCues)) && numCues == 2u &&
                 sb->GetCueIndex("UiClick") == 0u && sb->GetCueIndex("Impact") == 1u,
             "CreateSoundBank / cue lookup failed")) {
    if (sb) sb->Destroy();
    if (wb) wb->Destroy();
    engine->ShutDown();
    engine->Release();
    FreeLibrary(modXact);
    CoUninitialize();
    return 1;
  }

  const uint16_t sfxCat = engine->GetCategory("SFX");
  const uint16_t distVar = engine->GetGlobalVariableIndex("Distance");
  float gotDist = 0.0f;
  if (!check(sfxCat == 1u && SUCCEEDED(engine->SetVolume(sfxCat, 0.85f)) && distVar == 0u &&
                 SUCCEEDED(engine->SetGlobalVariable(distVar, 50.0f)) &&
                 SUCCEEDED(engine->GetGlobalVariable(distVar, &gotDist)) &&
                 std::fabs(gotDist - 50.0f) < 0.1f,
             "XACT category/variable check failed")) {
    sb->Destroy();
    wb->Destroy();
    engine->ShutDown();
    engine->Release();
    FreeLibrary(modXact);
    CoUninitialize();
    return 1;
  }

  IXact3CueCom* cue0 = nullptr;
  IXact3CueCom* cue1 = nullptr;
  DWORD st0 = 0u;
  XactCueInstanceProperties* cueProps = nullptr;
  float outMatrix[2] = {1.0f, 1.0f};
  const bool cue0Ok = SUCCEEDED(sb->Play(0u, 0u, 0, &cue0)) && cue0 != nullptr &&
                      SUCCEEDED(cue0->GetState(&st0)) && (st0 & kXactStatePlaying) != 0u &&
                      SUCCEEDED(cue0->GetProperties(&cueProps)) && cueProps != nullptr &&
                      std::strcmp(cueProps->cueProperties.friendlyName, "UiClick") == 0 &&
                      SUCCEEDED(cue0->SetOutputVoices(nullptr)) &&
                      SUCCEEDED(cue0->SetOutputVoiceMatrix(nullptr, 1u, 2u, outMatrix));
  if (cueProps) {
    CoTaskMemFree(cueProps);
    cueProps = nullptr;
  }
  if (!check(cue0Ok, "Play cue0 (BeepPcm) / vtable checks failed")) {
    sb->Destroy();
    wb->Destroy();
    engine->ShutDown();
    engine->Release();
    FreeLibrary(modXact);
    CoUninitialize();
    return 1;
  }

  Sleep(250u);
  DWORD stPaused = 0u;
  DWORD stResumed = 0u;
  (void)cue0->Pause(TRUE);
  (void)cue0->GetState(&stPaused);
  Sleep(80u);
  (void)cue0->Pause(FALSE);
  (void)cue0->GetState(&stResumed);
  if (!check((stPaused & 0x40u) != 0u && (stResumed & 0x08u) != 0u,
             "XACT Pause/Resume did not transition 0x08 (Playing) <-> 0x40 (Paused)")) {
    (void)cue0->Stop(0u);
    (void)cue0->Destroy();
    sb->Destroy();
    wb->Destroy();
    engine->ShutDown();
    engine->Release();
    FreeLibrary(modXact);
    CoUninitialize();
    return 1;
  }
  Sleep(400u);
  (void)engine->DoWork();

  if (!check(SUCCEEDED(sb->Play(1u, 0u, 0, &cue1)) && cue1 != nullptr,
             "Play cue1 (Impact / ADPCM) failed")) {
    (void)cue0->Stop(0u);
    (void)cue0->Destroy();
    sb->Destroy();
    wb->Destroy();
    engine->ShutDown();
    engine->Release();
    FreeLibrary(modXact);
    CoUninitialize();
    return 1;
  }
  Sleep(200u);
  (void)cue1->Stop(0u);
  (void)cue0->Stop(0u);
  (void)engine->DoWork();

  const uint32_t stopNotifies = gCueStopNotifies.load(std::memory_order_acquire);
  const uint32_t prepNotifies = gWaveBankPrepNotifies.load(std::memory_order_acquire);
  if (!check(stopNotifies >= 1u && prepNotifies >= 1u,
             "Expected WaveBankPrepared and CueStop notifications")) {
    (void)cue1->Destroy();
    (void)cue0->Destroy();
    sb->Destroy();
    wb->Destroy();
    engine->ShutDown();
    engine->Release();
    FreeLibrary(modXact);
    CoUninitialize();
    return 1;
  }

  (void)cue1->Destroy();
  (void)cue0->Destroy();
  (void)engine->DoWork();

  // Verify PrepareInMemoryWave@52 and PrepareStreamingWave@68 negative guards, stack balance,
  // and full positive PCM playback/cleanup paths.
  {
    XactWaveBankEntryArg dummyEntry{};
    XactStreamingParamsArg dummyStream{};
    IXact3WaveCom* prepWave = nullptr;
    const HRESULT hrNegMem =
        engine->PrepareInMemoryWave(0u, dummyEntry, nullptr, nullptr, 0u, 0u, &prepWave);
    const HRESULT hrNegStr =
        engine->PrepareStreamingWave(0u, dummyEntry, dummyStream, 0u, nullptr, 0u, 0u, &prepWave);
    float checkDist = 0.0f;
    if (!check(hrNegMem == E_INVALIDARG && hrNegStr == E_INVALIDARG && prepWave == nullptr &&
                   SUCCEEDED(engine->GetGlobalVariable(distVar, &checkDist)) &&
                   std::fabs(checkDist - 50.0f) < 0.1f,
               "PrepareInMemoryWave@52 / PrepareStreamingWave@68 negative guard or stack failed")) {
      sb->Destroy();
      wb->Destroy();
      engine->ShutDown();
      engine->Release();
      FreeLibrary(modXact);
      CoUninitialize();
      return 1;
    }

    // Positive PrepareInMemoryWave with valid mono 48kHz PCM16 tone.
    constexpr uint32_t kDirSamples = 2400u;
    std::vector<int16_t> dirPcm(kDirSamples, 0);
    for (uint32_t i = 0u; i < kDirSamples; ++i) {
      dirPcm[i] = static_cast<int16_t>(
          12000.0 * std::sin(2.0 * 3.14159265358979323846 * 523.25 * i / 48000.0));
    }
    XactWaveBankEntryArg validEntry{};
    validEntry.words[0] = kDirSamples << 4u;
    validEntry.words[1] =
        dxca::xact::encodePackedWaveFormat(dxca::xact::CodecTag::Pcm, 1u, 48000u, 2u, true);
    validEntry.words[2] = 0u;
    validEntry.words[3] = static_cast<uint32_t>(dirPcm.size() * sizeof(int16_t));
    IXact3WaveCom* memWave = nullptr;
    DWORD memSt = 0u;
    const bool memOk =
        SUCCEEDED(engine->PrepareInMemoryWave(0u, validEntry, nullptr,
                                              reinterpret_cast<uint8_t*>(dirPcm.data()), 0u, 0u,
                                              &memWave)) &&
        memWave != nullptr && SUCCEEDED(memWave->Play()) && SUCCEEDED(memWave->GetState(&memSt)) &&
        SUCCEEDED(memWave->Stop(0u)) && SUCCEEDED(memWave->Destroy());

    // Positive PrepareStreamingWave backed by a temporary file handle.
    wchar_t tmpDir[MAX_PATH] = {};
    wchar_t tmpFile[MAX_PATH] = {};
    GetTempPathW(MAX_PATH, tmpDir);
    GetTempFileNameW(tmpDir, L"xct", 0u, tmpFile);
    HANDLE hFile = CreateFileW(tmpFile, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ, nullptr,
                               CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    DWORD wrote = 0u;
    const bool fileWrote = hFile != INVALID_HANDLE_VALUE &&
                           WriteFile(hFile, dirPcm.data(), validEntry.words[3], &wrote, nullptr) &&
                           wrote == validEntry.words[3];
    XactStreamingParamsArg validStream{};
    validStream.file = hFile;
    validStream.offset = 0u;
    IXact3WaveCom* strWave = nullptr;
    DWORD strSt = 0u;
    const bool strOk = fileWrote &&
                       SUCCEEDED(engine->PrepareStreamingWave(0u, validEntry, validStream, 0u,
                                                              nullptr, 0u, 0u, &strWave)) &&
                       strWave != nullptr && SUCCEEDED(strWave->Play()) &&
                       SUCCEEDED(strWave->GetState(&strSt)) && SUCCEEDED(strWave->Stop(0u)) &&
                       SUCCEEDED(strWave->Destroy());
    if (hFile != INVALID_HANDLE_VALUE) CloseHandle(hFile);
    DeleteFileW(tmpFile);

    if (!check(memOk && strOk,
               "PrepareInMemoryWave / PrepareStreamingWave positive playback failed")) {
      sb->Destroy();
      wb->Destroy();
      engine->ShutDown();
      engine->Release();
      FreeLibrary(modXact);
      CoUninitialize();
      return 1;
    }

    // Voice-pool burst check: 32 concurrent Play() calls exceed kXactMaxVoices (28).
    constexpr int kWaveBurst = 32;
    std::vector<IXact3WaveCom*> burstWaves(kWaveBurst, nullptr);
    auto cleanupBurst = [&](IXact3WaveCom* extra) {
      for (IXact3WaveCom* w : burstWaves) {
        if (w) {
          (void)w->Stop(0u);
          (void)w->Destroy();
        }
      }
      if (extra) {
        (void)extra->Stop(0u);
        (void)extra->Destroy();
      }
    };
    auto cleanupAll = [&](IXact3WaveCom* extra) {
      cleanupBurst(extra);
      (void)sb->Destroy();
      (void)wb->Destroy();
      (void)engine->ShutDown();
      engine->Release();
      FreeLibrary(modXact);
      CoUninitialize();
    };
    for (int i = 0; i < kWaveBurst; ++i) {
      const HRESULT prepHr = engine->PrepareInMemoryWave(0u, validEntry, nullptr,
                                                         reinterpret_cast<uint8_t*>(dirPcm.data()),
                                                         0u, 0u, &burstWaves[i]);
      const HRESULT playHr = (SUCCEEDED(prepHr) && burstWaves[i]) ? burstWaves[i]->Play() : E_FAIL;
      if (FAILED(prepHr) || FAILED(playHr)) {
        std::fprintf(stderr,
                     "[xact-harness] FAIL: burst wave Play failed at i=%d prepHr=0x%08lx "
                     "playHr=0x%08lx\n",
                     i, static_cast<unsigned long>(prepHr), static_cast<unsigned long>(playHr));
        cleanupAll(nullptr);
        return 1;
      }
    }
    Sleep(80u);
    (void)engine->DoWork();
    IXact3WaveCom* extraWave = nullptr;
    const HRESULT extraPrepHr = engine->PrepareInMemoryWave(
        0u, validEntry, nullptr, reinterpret_cast<uint8_t*>(dirPcm.data()), 0u, 0u, &extraWave);
    const HRESULT extraPlayHr = (SUCCEEDED(extraPrepHr) && extraWave) ? extraWave->Play() : E_FAIL;
    if (FAILED(extraPrepHr) || FAILED(extraPlayHr)) {
      std::fprintf(stderr,
                   "[xact-harness] FAIL: post-burst wave Play failed prepHr=0x%08lx "
                   "playHr=0x%08lx\n",
                   static_cast<unsigned long>(extraPrepHr),
                   static_cast<unsigned long>(extraPlayHr));
      cleanupAll(extraWave);
      return 1;
    }
    cleanupBurst(extraWave);
  }

  (void)sb->Destroy();
  (void)wb->Destroy();
  (void)engine->ShutDown();
  engine->Release();
  FreeLibrary(modXact);
  CoUninitialize();

  std::printf("[xact-harness] PASS waves=%u cues=%u stop_notifies=%u prep_notifies=%u\n",
              static_cast<unsigned>(numWaves), static_cast<unsigned>(numCues),
              static_cast<unsigned>(stopNotifies), static_cast<unsigned>(prepNotifies));
  return 0;
}
