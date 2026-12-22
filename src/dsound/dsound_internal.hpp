#pragma once

#define WIN32_LEAN_AND_MEAN

#include <windows.h>
#include <objbase.h>
#include <mmsystem.h>
#include <mmreg.h>
#include <ksmedia.h>
#include <mediaobj.h>
#include <dsound.h>

#include "dsound_math.hpp"
#include "dxca/generated/frontend_math.generated.hpp"
#include "dxca/generated/spatial_ca.generated.hpp"
#include "dxca/id_space.h"
#include "dxca/protocol/com_lifecycle.hpp"
#include "winedxca_pe.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <new>
#include <vector>

namespace dxca::dsound::detail {

inline constexpr uint32_t kMaxVoices = DXCA_ID_MAX_VOICES;
inline constexpr uint32_t kMaxBuffers = DXCA_ID_MAX_BUFFERS;
inline constexpr uint32_t kDsVoiceBase = DXCA_DSOUND_VOICE_BASE;
inline constexpr uint32_t kDsVoiceEnd = DXCA_DSOUND_VOICE_BASE + DXCA_DSOUND_VOICE_COUNT;
inline constexpr uint32_t kDsBufferBase = DXCA_DSOUND_BUFFER_BASE;
inline constexpr uint32_t kDsBufferEnd = DXCA_DSOUND_BUFFER_BASE + DXCA_DSOUND_BUFFER_COUNT;
inline constexpr uint32_t kEaxEffectId = DXCA_DSOUND_EAX_EFFECT_BASE;
inline constexpr uint32_t kEaxAuxSlotId = DXCA_DSOUND_EAX_AUX_SLOT_BASE;
inline constexpr uint32_t kFxEffectBaseId = DXCA_DSOUND_FX_EFFECT_BASE;
inline constexpr uint32_t kFxAuxSlotBase = DXCA_DSOUND_FX_AUX_SLOT_BASE;

struct DxcaBatchGuard {
  DxcaBatchGuard() { winedxca_submit_packet(DXCA_CMD_BATCH_BEGIN, 0u, nullptr, 0u, 1, nullptr); }
  ~DxcaBatchGuard() { winedxca_submit_packet(DXCA_CMD_BATCH_END, 0u, nullptr, 0u, 1, nullptr); }
};
inline constexpr uint32_t kMaxInlinePoolUpload = 4u * 1024u * 1024u;
inline constexpr uint32_t kEaxDeferredFlag = 0x80000000u;

inline constexpr GUID kEax10BufferGuid = {
    0x4a4e6fc0u, 0xc341u, 0x11d1u, {0xb7u, 0x3au, 0x44u, 0x45u, 0x53u, 0x54u, 0x00u, 0x00u}};
inline constexpr GUID kEax10ListenerGuid = {
    0x4a4e6fc1u, 0xc341u, 0x11d1u, {0xb7u, 0x3au, 0x44u, 0x45u, 0x53u, 0x54u, 0x00u, 0x00u}};
inline constexpr GUID kEax20ListenerGuid = {
    0x0306A6A8u, 0xB224u, 0x11d2u, {0x99u, 0xE5u, 0x00u, 0x00u, 0xE8u, 0xD8u, 0xC7u, 0x22u}};
inline constexpr GUID kEax20BufferGuid = {
    0x0306A6A7u, 0xB224u, 0x11d2u, {0x99u, 0xE5u, 0x00u, 0x00u, 0xE8u, 0xD8u, 0xC7u, 0x22u}};
inline constexpr GUID kEax30ListenerGuid = {
    0xa8fa6882u, 0xb476u, 0x11d3u, {0xbdu, 0xb9u, 0x00u, 0xc0u, 0xf0u, 0x2du, 0xdfu, 0x87u}};
inline constexpr GUID kEax30BufferGuid = {
    0xa8fa6881u, 0xb476u, 0x11d3u, {0xbdu, 0xb9u, 0x00u, 0xc0u, 0xf0u, 0x2du, 0xdfu, 0x87u}};
inline constexpr GUID kEax40ContextGuid = {
    0x1d4870adu, 0x0defu, 0x43c0u, {0xa4u, 0x0cu, 0x52u, 0x36u, 0x32u, 0x29u, 0x63u, 0x42u}};
inline constexpr GUID kEax40SlotGuids[4] = {
    {0xc4d79f1eu, 0xf1acu, 0x436bu, {0xa8u, 0x1du, 0xa7u, 0x38u, 0xe7u, 0x04u, 0x54u, 0x69u}},
    {0x08c00e96u, 0x74beu, 0x4491u, {0x93u, 0xaau, 0xe8u, 0xadu, 0x35u, 0xa4u, 0x91u, 0x17u}},
    {0x1d433b88u, 0xf0f6u, 0x4637u, {0x91u, 0x9fu, 0x60u, 0xe7u, 0xe0u, 0x6bu, 0x5eu, 0xddu}},
    {0xefff08eau, 0xc7d8u, 0x44abu, {0x93u, 0xadu, 0x6du, 0xbdu, 0x5fu, 0x91u, 0x00u, 0x64u}},
};
inline constexpr GUID kEax40SourceGuid = {
    0x1b86b823u, 0x22dfu, 0x4eaeu, {0x8bu, 0x3cu, 0x12u, 0x78u, 0xceu, 0x54u, 0x42u, 0x27u}};
inline constexpr GUID kEax50ContextGuid = {
    0x57e13437u, 0xb932u, 0x4ab2u, {0xb8u, 0xbdu, 0x52u, 0x66u, 0xc1u, 0xa8u, 0x87u, 0xeeu}};
inline constexpr GUID kEax50SlotGuids[4] = {
    {0x91f9590fu, 0xc388u, 0x407au, {0x84u, 0xb0u, 0x1bu, 0xaeu, 0x0eu, 0xf7u, 0x1au, 0xbcu}},
    {0x8f5f7acau, 0x9608u, 0x4965u, {0x81u, 0x37u, 0x82u, 0x13u, 0xc7u, 0xb9u, 0xd9u, 0xdeu}},
    {0x3c0f5252u, 0x9834u, 0x46f0u, {0xa1u, 0xd8u, 0x5bu, 0x95u, 0xc4u, 0xa0u, 0x0au, 0x30u}},
    {0xe2eb0eaau, 0xe806u, 0x45e7u, {0x9fu, 0x86u, 0x06u, 0xc1u, 0x57u, 0x1au, 0x6fu, 0xa3u}},
};
inline constexpr GUID kEax50SourceGuid = {
    0x5edf82f0u, 0x24a7u, 0x4f38u, {0x8eu, 0x64u, 0x2fu, 0x09u, 0xcau, 0x05u, 0xdeu, 0xe1u}};
inline constexpr GUID kEaxPrimaryFxSlotGuid = {
    0xf317866du, 0x924cu, 0x450cu, {0x86u, 0x1bu, 0xe6u, 0xdau, 0xa2u, 0x5eu, 0x7cu, 0x20u}};
inline constexpr GUID kDsPropSetVoiceManagerGuid = {
    0x62a69baeu, 0xdf9du, 0x11d1u, {0x99u, 0xa6u, 0x00u, 0xc0u, 0x4fu, 0xc9u, 0x9du, 0x46u}};

// EAX 4/5 effect GUIDs accepted by EAXFXSLOT_LOADEFFECT.
inline constexpr GUID kEaxEffectReverb = {
    0x0cf95c8fu, 0xa3ccu, 0x4849u, {0xb0u, 0xb6u, 0x83u, 0x2eu, 0xccu, 0x18u, 0x22u, 0xdfu}};
inline constexpr GUID kEaxEffectEcho = {
    0x0e9f1bc0u, 0xac82u, 0x11d2u, {0x88u, 0xddu, 0x00u, 0xa0u, 0x24u, 0xd1u, 0x3cu, 0xe1u}};
inline constexpr GUID kEaxEffectChorus = {
    0xde6d6fe0u, 0xac79u, 0x11d2u, {0x88u, 0xddu, 0x00u, 0xa0u, 0x24u, 0xd1u, 0x3cu, 0xe1u}};
inline constexpr GUID kEaxEffectFlanger = {
    0xa70007c0u, 0x07d2u, 0x11d3u, {0x9bu, 0x1eu, 0x00u, 0xa0u, 0x24u, 0xd1u, 0x3cu, 0xe1u}};
inline constexpr GUID kEaxEffectDistortion = {
    0x975a4ce0u, 0xac7eu, 0x11d2u, {0x88u, 0xddu, 0x00u, 0xa0u, 0x24u, 0xd1u, 0x3cu, 0xe1u}};
inline constexpr GUID kEaxEffectEqualizer = {
    0x65f94ce0u, 0x9793u, 0x11d3u, {0x93u, 0x9du, 0x00u, 0xc0u, 0xf0u, 0x2du, 0xd6u, 0xf0u}};
inline constexpr GUID kEaxEffectCompressor = {
    0xbfb7a01eu, 0x7825u, 0x4039u, {0x92u, 0x7fu, 0x03u, 0xaau, 0xbdu, 0xa0u, 0xc5u, 0x60u}};
inline constexpr GUID kEaxEffectAutoWah = {
    0xec3130c0u, 0xac7au, 0x11d2u, {0x88u, 0xddu, 0x00u, 0xa0u, 0x24u, 0xd1u, 0x3cu, 0xe1u}};
inline constexpr GUID kEaxEffectRingMod = {
    0x0b89fe60u, 0xafb5u, 0x11d2u, {0x88u, 0xddu, 0x00u, 0xa0u, 0x24u, 0xd1u, 0x3cu, 0xe1u}};
inline constexpr GUID kEaxEffectFreqShifter = {
    0xdc3e1880u, 0x9212u, 0x11d3u, {0x93u, 0x9du, 0x00u, 0xc0u, 0xf0u, 0x2du, 0xd6u, 0xf0u}};
inline constexpr GUID kEaxEffectVocalMorpher = {
    0xebb90b20u, 0x9212u, 0x11d3u, {0x93u, 0x9du, 0x00u, 0xc0u, 0xf0u, 0x2du, 0xd6u, 0xf0u}};
inline constexpr GUID kEaxEffectPitchShifter = {
    0xe7905100u, 0xafb2u, 0x11d2u, {0x88u, 0xddu, 0x00u, 0xa0u, 0x24u, 0xd1u, 0x3cu, 0xe1u}};

inline constexpr GUID kSubformatPcm = {
    0x00000001u, 0x0000u, 0x0010u, {0x80u, 0x00u, 0x00u, 0xaau, 0x00u, 0x38u, 0x9bu, 0x71u}};
inline constexpr GUID kSubformatIeeeFloat = {
    0x00000003u, 0x0000u, 0x0010u, {0x80u, 0x00u, 0x00u, 0xaau, 0x00u, 0x38u, 0x9bu, 0x71u}};

inline constexpr GUID kDefaultPlaybackGuid = {
    0xDEF00000u, 0x9C6Du, 0x47EDu, {0xAAu, 0xF1u, 0x4Du, 0xDAu, 0x8Fu, 0x2Bu, 0x5Cu, 0x03u}};
inline constexpr GUID kDefaultCaptureGuid = {
    0xDEF00001u, 0x9C6Du, 0x47EDu, {0xAAu, 0xF1u, 0x4Du, 0xDAu, 0x8Fu, 0x2Bu, 0x5Cu, 0x03u}};

struct Eax10ListenerProps {
  uint32_t environment = 0u;
  float fVolume = 0.0f;
  float fDecayTime_sec = 1.49f;
  float fDamping = 0.5f;
};

struct Eax20ListenerProps {
  int32_t lRoom = -10000;
  int32_t lRoomHF = 0;
  float flRoomRolloffFactor = 0.0f;
  float flDecayTime = 1.49f;
  float flDecayHFRatio = 0.83f;
  int32_t lReflections = -2602;
  float flReflectionsDelay = 0.007f;
  int32_t lReverb = 200;
  float flReverbDelay = 0.011f;
  uint32_t dwEnvironment = 0u;
  float flEnvironmentSize = 7.5f;
  float flEnvironmentDiffusion = 1.0f;
  float flAirAbsorptionHF = -5.0f;
  uint32_t dwFlags = 0x3Fu;
};
static_assert(sizeof(Eax20ListenerProps) == 56u);

struct Eax30ListenerProps {
  uint32_t ulEnvironment = 0u;
  float flEnvironmentSize = 7.5f;
  float flEnvironmentDiffusion = 1.0f;
  int32_t lRoom = -10000;
  int32_t lRoomHF = 0;
  int32_t lRoomLF = 0;
  float flDecayTime = 1.49f;
  float flDecayHFRatio = 0.83f;
  float flDecayLFRatio = 1.0f;
  int32_t lReflections = -2602;
  float flReflectionsDelay = 0.007f;
  float vReflectionsPan[3] = {};
  int32_t lReverb = 200;
  float flReverbDelay = 0.011f;
  float vReverbPan[3] = {};
  float flEchoTime = 0.25f;
  float flEchoDepth = 0.0f;
  float flModulationTime = 0.25f;
  float flModulationDepth = 0.0f;
  float flAirAbsorptionHF = -5.0f;
  float flHFReference = 5000.0f;
  float flLFReference = 250.0f;
  float flRoomRolloffFactor = 0.0f;
  uint32_t ulFlags = 0x3Fu;
};

struct Eax20BufferProps {
  int32_t lDirect = 0;
  int32_t lDirectHF = 0;
  int32_t lRoom = 0;
  int32_t lRoomHF = 0;
  float flRoomRolloffFactor = 0.0f;
  int32_t lObstruction = 0;
  float flObstructionLFRatio = 0.0f;
  int32_t lOcclusion = 0;
  float flOcclusionLFRatio = 0.25f;
  float flOcclusionRoomRatio = 1.5f;
  int32_t lOutsideVolumeHF = 0;
  float flAirAbsorptionFactor = 1.0f;
  uint32_t dwFlags = 0x0Fu;
};

struct Eax30BufferProps {
  int32_t lDirect = 0;
  int32_t lDirectHF = 0;
  int32_t lRoom = 0;
  int32_t lRoomHF = 0;
  int32_t lObstruction = 0;
  float flObstructionLFRatio = 0.0f;
  int32_t lOcclusion = 0;
  float flOcclusionLFRatio = 0.25f;
  float flOcclusionRoomRatio = 1.5f;
  float flOcclusionDirectRatio = 1.0f;
  int32_t lExclusion = 0;
  float flExclusionLFRatio = 1.0f;
  int32_t lOutsideVolumeHF = 0;
  float flDopplerFactor = 0.0f;
  float flRolloffFactor = 0.0f;
  float flRoomRolloffFactor = 0.0f;
  float flAirAbsorptionFactor = 1.0f;
  uint32_t ulFlags = 0x1Fu;
};

struct Eax45ContextProps {
  GUID guidPrimaryFXSlotID = {
      0xc4d79f1eu, 0xf1acu, 0x436bu, {0xa8u, 0x1du, 0xa7u, 0x38u, 0xe7u, 0x04u, 0x54u, 0x69u}};
  float flDistanceFactor = 1.0f;
  float flAirAbsorptionHF = -5.0f;
  float flHFReference = 5000.0f;
  float flMacroFXFactor = 0.0f;
  uint32_t speakerConfig = 0u;
  int32_t lastError = 0;
  uint32_t ulEAXVersion = 4u;
  uint32_t ulMaxActiveSends = 2u;
};

struct Eax40ContextWire {
  GUID guidPrimaryFXSlotID;
  float flDistanceFactor;
  float flAirAbsorptionHF;
  float flHFReference;
};
static_assert(sizeof(Eax40ContextWire) == 28u);

struct Eax50ContextWire {
  GUID guidPrimaryFXSlotID;
  float flDistanceFactor;
  float flAirAbsorptionHF;
  float flHFReference;
  float flMacroFXFactor;
};
static_assert(sizeof(Eax50ContextWire) == 32u);

struct EaxSessionWire {
  uint32_t ulEAXVersion;
  uint32_t ulMaxActiveSends;
};
static_assert(sizeof(EaxSessionWire) == 8u);

struct Eax45SlotProps {
  GUID guidLoadEffect = kEaxEffectReverb;
  int32_t lVolume = 0;
  int32_t lLock = 0;
  uint32_t ulFlags = 1u;
  int32_t lOcclusion = 0;
  float flOcclusionLFRatio = 0.25f;
  Eax30ListenerProps reverb{};
  std::array<uint32_t, 12u> fxRawWords{};
};

struct Eax45SourceProps {
  GUID activeSlots[4] = {
      {0xc4d79f1eu, 0xf1acu, 0x436bu, {0xa8u, 0x1du, 0xa7u, 0x38u, 0xe7u, 0x04u, 0x54u, 0x69u}},
      GUID_NULL,
      GUID_NULL,
      GUID_NULL};
  int32_t sendGain[4] = {0, -10000, -10000, -10000};
  int32_t sendHf[4] = {0, 0, 0, 0};
  int32_t sendOcclusion[4] = {0, 0, 0, 0};
  float sendOcclusionLfRatio[4] = {0.25f, 0.25f, 0.25f, 0.25f};
  float sendOcclusionRoomRatio[4] = {1.5f, 1.5f, 1.5f, 1.5f};
  float sendOcclusionDirectRatio[4] = {1.0f, 1.0f, 1.0f, 1.0f};
  int32_t sendExclusion[4] = {0, 0, 0, 0};
  float sendExclusionLfRatio[4] = {1.0f, 1.0f, 1.0f, 1.0f};
  Eax30BufferProps base{};
  float flMacroFXFactor = 0.0f;
  std::array<int32_t, 8u> speakerLevels{};
  bool hasCustomSpeakerLevels = false;
};

struct Eax50SourceAllWire {
  Eax30BufferProps base;
  float flMacroFXFactor;
};
static_assert(sizeof(Eax50SourceAllWire) == 76u);

struct Eax45SourceSendWire {
  GUID guidReceivingFXSlotID;
  int32_t lSend;
  int32_t lSendHF;
};
static_assert(sizeof(Eax45SourceSendWire) == 24u);

struct Eax45SourceAllSendWire {
  GUID guidReceivingFXSlotID;
  int32_t lSend;
  int32_t lSendHF;
  int32_t lOcclusion;
  float flOcclusionLFRatio;
  float flOcclusionRoomRatio;
  float flOcclusionDirectRatio;
  int32_t lExclusion;
  float flExclusionLFRatio;
};
static_assert(sizeof(Eax45SourceAllSendWire) == 48u);

struct Eax45SourceOcclusionSendWire {
  GUID guidReceivingFXSlotID;
  int32_t lOcclusion;
  float flOcclusionLFRatio;
  float flOcclusionRoomRatio;
  float flOcclusionDirectRatio;
};
static_assert(sizeof(Eax45SourceOcclusionSendWire) == 32u);

struct Eax45SourceExclusionSendWire {
  GUID guidReceivingFXSlotID;
  int32_t lExclusion;
  float flExclusionLFRatio;
};
static_assert(sizeof(Eax45SourceExclusionSendWire) == 24u);

struct Eax45SourceSpeakerLevelWire {
  int32_t lSpeakerID;
  int32_t lLevel;
};
static_assert(sizeof(Eax45SourceSpeakerLevelWire) == 8u);

struct Eax45Source2dWire {
  int32_t lDirect;
  int32_t lDirectHF;
  int32_t lRoom;
  int32_t lRoomHF;
  uint32_t ulFlags;
};
static_assert(sizeof(Eax45Source2dWire) == 20u);

inline constexpr GUID kClsidDirectSoundPrivate = {
    0x11ab3ec0u, 0x25ecu, 0x11d1u, {0xa4u, 0xd8u, 0x00u, 0xc0u, 0x4fu, 0xc2u, 0x8au, 0xcau}};

class DsGlobalState {
 public:
  void ensureInit() {
    if (__atomic_load_n(&csInitState_, __ATOMIC_ACQUIRE) == 2) {
      return;
    }
    if (InterlockedCompareExchange(&csInitState_, 1, 0) == 0) {
      InitializeCriticalSection(&cs_);
      __atomic_store_n(&csInitState_, 2, __ATOMIC_RELEASE);
    } else {
      while (__atomic_load_n(&csInitState_, __ATOMIC_ACQUIRE) != 2) {
        Sleep(0);
      }
    }
  }

  bool acquireSession() {
    ensureInit();
    dxca::protocol::ScopedHierarchicalCs lock(&cs_, dxca::protocol::LockLevel::Xapo);
    const bool openOk = (sessionRefs_ == 0u) ? (winedxca_session_open() != 0) : true;
    const auto st = dxca::dsound::stepDsSessionAcquire(sessionRefs_, openOk);
    if (!st.ok) {
      return false;
    }
    if (st.resetPools) {
      voicesUsed_.fill(false);
      buffersUsed_.fill(false);
      fxSlotsUsed_.fill(false);
      voicesUsed_[0] = true;
      buffersUsed_[0] = true;
    }
    sessionRefs_ = static_cast<uint32_t>(st.nextRefs);
    return true;
  }

  void releaseSession() {
    if (__atomic_load_n(&csInitState_, __ATOMIC_ACQUIRE) != 2) {
      return;
    }
    dxca::protocol::ScopedHierarchicalCs lock(&cs_, dxca::protocol::LockLevel::Xapo);
    const auto st = dxca::dsound::stepDsSessionRelease(sessionRefs_);
    sessionRefs_ = static_cast<uint32_t>(st.nextRefs);
    if (st.callClose) {
      winedxca_session_close();
    }
  }

  uint32_t allocVoice() {
    ensureInit();
    dxca::protocol::ScopedHierarchicalCs lock(&cs_, dxca::protocol::LockLevel::Xapo);
    uint32_t found = 0u;
    for (uint32_t i = kDsVoiceBase; i < kDsVoiceEnd; ++i) {
      if (dxca::dsound::validateDsPoolTransition(true, voicesUsed_[i])) {
        voicesUsed_[i] = true;
        found = i;
        break;
      }
    }
    return found;
  }

  void freeVoice(uint32_t id) {
    if (__atomic_load_n(&csInitState_, __ATOMIC_ACQUIRE) != 2 ||
        !dxca::dsound::validateDsSlotId(id, kDsVoiceBase, kDsVoiceEnd - kDsVoiceBase)) {
      return;
    }
    dxca::protocol::ScopedHierarchicalCs lock(&cs_, dxca::protocol::LockLevel::Xapo);
    if (dxca::dsound::validateDsPoolTransition(false, voicesUsed_[id])) {
      voicesUsed_[id] = false;
    }
  }

  uint32_t allocBuffer() {
    ensureInit();
    dxca::protocol::ScopedHierarchicalCs lock(&cs_, dxca::protocol::LockLevel::Xapo);
    uint32_t found = 0u;
    for (uint32_t i = kDsBufferBase; i < kDsBufferEnd; ++i) {
      if (dxca::dsound::validateDsPoolTransition(true, buffersUsed_[i])) {
        buffersUsed_[i] = true;
        found = i;
        break;
      }
    }
    return found;
  }

  void freeBuffer(uint32_t id) {
    if (__atomic_load_n(&csInitState_, __ATOMIC_ACQUIRE) != 2 ||
        !dxca::dsound::validateDsSlotId(id, kDsBufferBase, kDsBufferEnd - kDsBufferBase)) {
      return;
    }
    dxca::protocol::ScopedHierarchicalCs lock(&cs_, dxca::protocol::LockLevel::Xapo);
    if (dxca::dsound::validateDsPoolTransition(false, buffersUsed_[id])) {
      buffersUsed_[id] = false;
    }
  }

  uint32_t allocFxSlot() {
    ensureInit();
    dxca::protocol::ScopedHierarchicalCs lock(&cs_, dxca::protocol::LockLevel::Xapo);
    uint32_t out = 0u;
    for (uint32_t i = 0u; i < fxSlotsUsed_.size(); ++i) {
      if (dxca::dsound::validateDsPoolTransition(true, fxSlotsUsed_[i])) {
        fxSlotsUsed_[i] = true;
        out = i + 1u;
        break;
      }
    }
    return out;
  }

  void freeFxSlot(uint32_t slot) {
    if (__atomic_load_n(&csInitState_, __ATOMIC_ACQUIRE) != 2 ||
        !dxca::dsound::validateDsSlotId(slot, 1u, static_cast<uint32_t>(fxSlotsUsed_.size()))) {
      return;
    }
    dxca::protocol::ScopedHierarchicalCs lock(&cs_, dxca::protocol::LockLevel::Xapo);
    if (dxca::dsound::validateDsPoolTransition(false, fxSlotsUsed_[slot - 1u])) {
      fxSlotsUsed_[slot - 1u] = false;
    }
  }

  LONG addObjCount() noexcept { return InterlockedIncrement(&activeObjects_); }
  LONG decObjCount() noexcept { return InterlockedDecrement(&activeObjects_); }
  LONG objCount() const noexcept { return activeObjects_; }

  CRITICAL_SECTION cs_{};
  LONG csInitState_ = 0;
  uint32_t sessionRefs_ = 0u;
  LONG activeObjects_ = 0;
  std::array<bool, kMaxVoices> voicesUsed_{};
  std::array<bool, kMaxBuffers> buffersUsed_{};
  std::array<bool, 4> fxSlotsUsed_{};
};

extern DsGlobalState gState;

struct ActiveLock {
  void* p1 = nullptr;
  DWORD len1 = 0u;
  void* p2 = nullptr;
  DWORD len2 = 0u;
  uint32_t off1 = 0u;
  uint32_t off2 = 0u;
};

struct DsBufferSlab {
  dxca::protocol::TryAddRefCounter refCount{1};
  uint32_t bufferId = 0u;
  WAVEFORMATEXTENSIBLE fmt{};
  uint32_t dxcaFormat = 0u;
  uint32_t byteSize = 0u;
  uint32_t bytesPerFrame = 0u;
  bool uploadedOnce = false;
  std::vector<uint8_t> pcmBytes{};
  std::vector<ActiveLock> activeLocks{};
  CRITICAL_SECTION cs{};

  DsBufferSlab() { InitializeCriticalSection(&cs); }
  ~DsBufferSlab() { DeleteCriticalSection(&cs); }

  void addRef() noexcept { (void)refCount.addRef(); }
  void release() {
    if (refCount.release() == 0) {
      if (bufferId != 0u) {
        DxcaCmdBufferDeletePayload del{bufferId, 0u};
        winedxca_submit_packet(DXCA_CMD_BUFFER_DELETE, 0u, &del, sizeof(del), 1, nullptr);
        gState.freeBuffer(bufferId);
      }
      delete this;
    }
  }
};

class DxcaDirectSound;
class DxcaDirectSoundBuffer;

class DxcaFxNode {
 public:
  virtual ~DxcaFxNode() = default;
  virtual HRESULT QueryFxInterface(REFIID riid, void** ppv) = 0;
  virtual ULONG AddRefFx() = 0;
  virtual ULONG ReleaseFx() = 0;
  virtual REFCLSID clsid() const noexcept = 0;
  virtual uint32_t auxSlot() const noexcept = 0;
  virtual void setAuxSlot(uint32_t slot) noexcept = 0;
  virtual void pushToUnix() = 0;
  virtual void processInPlace(uint8_t*, uint32_t, uint64_t) {}
  virtual void detachOwner() noexcept = 0;
};

class DxcaDirectSoundBuffer final : public IDirectSoundBuffer8 {
 public:
  class ListenerTearoff final : public IDirectSound3DListener {
   public:
    explicit ListenerTearoff(DxcaDirectSoundBuffer* owner) : owner_(owner) {}
    HRESULT WINAPI QueryInterface(REFIID riid, void** ppv) override;
    ULONG WINAPI AddRef() override;
    ULONG WINAPI Release() override;
    HRESULT WINAPI GetAllParameters(LPDS3DLISTENER lpListener) override;
    HRESULT WINAPI GetDistanceFactor(LPD3DVALUE lpflDistanceFactor) override;
    HRESULT WINAPI GetDopplerFactor(LPD3DVALUE lpflDopplerFactor) override;
    HRESULT WINAPI GetOrientation(LPD3DVECTOR lpvOrientFront, LPD3DVECTOR lpvOrientTop) override;
    HRESULT WINAPI GetPosition(LPD3DVECTOR lpvPosition) override;
    HRESULT WINAPI GetRolloffFactor(LPD3DVALUE lpflRolloffFactor) override;
    HRESULT WINAPI GetVelocity(LPD3DVECTOR lpvVelocity) override;
    HRESULT WINAPI SetAllParameters(LPCDS3DLISTENER lpcListener, DWORD dwApply) override;
    HRESULT WINAPI SetDistanceFactor(D3DVALUE flDistanceFactor, DWORD dwApply) override;
    HRESULT WINAPI SetDopplerFactor(D3DVALUE flDopplerFactor, DWORD dwApply) override;
    HRESULT WINAPI SetOrientation(D3DVALUE xFront,
                                  D3DVALUE yFront,
                                  D3DVALUE zFront,
                                  D3DVALUE xTop,
                                  D3DVALUE yTop,
                                  D3DVALUE zTop,
                                  DWORD dwApply) override;
    HRESULT WINAPI SetPosition(D3DVALUE x, D3DVALUE y, D3DVALUE z, DWORD dwApply) override;
    HRESULT WINAPI SetRolloffFactor(D3DVALUE flRolloffFactor, DWORD dwApply) override;
    HRESULT WINAPI SetVelocity(D3DVALUE x, D3DVALUE y, D3DVALUE z, DWORD dwApply) override;
    HRESULT WINAPI CommitDeferredSettings() override;

   private:
    DxcaDirectSoundBuffer* owner_;
  };

  class Buffer3DTearoff final : public IDirectSound3DBuffer {
   public:
    explicit Buffer3DTearoff(DxcaDirectSoundBuffer* owner) : owner_(owner) {}
    HRESULT WINAPI QueryInterface(REFIID riid, void** ppv) override;
    ULONG WINAPI AddRef() override;
    ULONG WINAPI Release() override;
    HRESULT WINAPI GetAllParameters(LPDS3DBUFFER lpDs3dBuffer) override;
    HRESULT WINAPI GetConeAngles(LPDWORD lpdwInsideConeAngle,
                                 LPDWORD lpdwOutsideConeAngle) override;
    HRESULT WINAPI GetConeOrientation(LPD3DVECTOR lpvOrientation) override;
    HRESULT WINAPI GetConeOutsideVolume(LPLONG lplConeOutsideVolume) override;
    HRESULT WINAPI GetMaxDistance(LPD3DVALUE lpflMaxDistance) override;
    HRESULT WINAPI GetMinDistance(LPD3DVALUE lpflMinDistance) override;
    HRESULT WINAPI GetMode(LPDWORD lpwdMode) override;
    HRESULT WINAPI GetPosition(LPD3DVECTOR lpvPosition) override;
    HRESULT WINAPI GetVelocity(LPD3DVECTOR lpvVelocity) override;
    HRESULT WINAPI SetAllParameters(LPCDS3DBUFFER lpcDs3dBuffer, DWORD dwApply) override;
    HRESULT WINAPI SetConeAngles(DWORD dwInsideConeAngle,
                                 DWORD dwOutsideConeAngle,
                                 DWORD dwApply) override;
    HRESULT WINAPI SetConeOrientation(D3DVALUE x,
                                      D3DVALUE y,
                                      D3DVALUE z,
                                      DWORD dwApply) override;
    HRESULT WINAPI SetConeOutsideVolume(LONG lConeOutsideVolume, DWORD dwApply) override;
    HRESULT WINAPI SetMaxDistance(D3DVALUE flMaxDistance, DWORD dwApply) override;
    HRESULT WINAPI SetMinDistance(D3DVALUE flMinDistance, DWORD dwApply) override;
    HRESULT WINAPI SetMode(DWORD dwMode, DWORD dwApply) override;
    HRESULT WINAPI SetPosition(D3DVALUE x, D3DVALUE y, D3DVALUE z, DWORD dwApply) override;
    HRESULT WINAPI SetVelocity(D3DVALUE x, D3DVALUE y, D3DVALUE z, DWORD dwApply) override;

   private:
    DxcaDirectSoundBuffer* owner_;
  };

  class NotifyTearoff final : public IDirectSoundNotify {
   public:
    explicit NotifyTearoff(DxcaDirectSoundBuffer* owner) : owner_(owner) {}
    HRESULT WINAPI QueryInterface(REFIID riid, void** ppv) override;
    ULONG WINAPI AddRef() override;
    ULONG WINAPI Release() override;
    HRESULT WINAPI SetNotificationPositions(DWORD cPositionNotifies,
                                            LPCDSBPOSITIONNOTIFY lpcPositionNotifies) override;

   private:
    DxcaDirectSoundBuffer* owner_;
  };

  class KsPropertyTearoff final : public IKsPropertySet {
   public:
    explicit KsPropertyTearoff(DxcaDirectSoundBuffer* owner) : owner_(owner) {}
    HRESULT WINAPI QueryInterface(REFIID riid, void** ppv) override;
    ULONG WINAPI AddRef() override;
    ULONG WINAPI Release() override;
    HRESULT WINAPI Get(REFGUID guidPropSet,
                       ULONG dwPropID,
                       LPVOID pInstanceData,
                       ULONG cbInstanceData,
                       LPVOID pPropData,
                       ULONG cbPropData,
                       ULONG* pcbReturned) override;
    HRESULT WINAPI Set(REFGUID guidPropSet,
                       ULONG dwPropID,
                       LPVOID pInstanceData,
                       ULONG cbInstanceData,
                       LPVOID pPropData,
                       ULONG cbPropData) override;
    HRESULT WINAPI QuerySupport(REFGUID guidPropSet, ULONG dwPropID, ULONG* pTypeSupport) override;

   private:
    DxcaDirectSoundBuffer* owner_;
  };

  DxcaDirectSoundBuffer(DxcaDirectSound* device,
                        bool isPrimary,
                        DWORD flags,
                        DsBufferSlab* slab,
                        uint32_t voiceId);
  ~DxcaDirectSoundBuffer();

  // IUnknown + IDirectSoundBuffer8
  HRESULT WINAPI QueryInterface(REFIID riid, void** ppv) override;
  ULONG WINAPI AddRef() override;
  ULONG WINAPI Release() override;
  ULONG addRefInterface(uint32_t& ifaceRef) noexcept;
  ULONG releaseInterface(uint32_t& ifaceRef);
  bool tryAddRefInternal() noexcept;
  bool tryAddRefPrimaryExternal() noexcept;
  void releaseInternal();
  void readCursorAndStateLocked(DWORD& outPlay, DWORD& outWrite, bool& outPlaying) noexcept;
  HRESULT WINAPI GetCaps(LPDSBCAPS lpDSBufferCaps) override;
  HRESULT WINAPI GetCurrentPosition(LPDWORD lpdwCurrentPlayCursor,
                                    LPDWORD lpdwCurrentWriteCursor) override;
  HRESULT WINAPI GetFormat(LPWAVEFORMATEX lpwfxFormat,
                           DWORD dwSizeAllocated,
                           LPDWORD lpdwSizeWritten) override;
  HRESULT WINAPI GetVolume(LPLONG lplVolume) override;
  HRESULT WINAPI GetPan(LPLONG lplpan) override;
  HRESULT WINAPI GetFrequency(LPDWORD lpdwFrequency) override;
  HRESULT WINAPI GetStatus(LPDWORD lpdwStatus) override;
  HRESULT WINAPI Initialize(LPDIRECTSOUND lpDirectSound, LPCDSBUFFERDESC lpcDSBufferDesc) override;
  HRESULT WINAPI Lock(DWORD dwOffset,
                      DWORD dwBytes,
                      LPVOID* ppvAudioPtr1,
                      LPDWORD pdwAudioBytes1,
                      LPVOID* ppvAudioPtr2,
                      LPDWORD pdwAudioBytes2,
                      DWORD dwFlags) override;
  HRESULT WINAPI Play(DWORD dwReserved1, DWORD dwReserved2, DWORD dwFlags) override;
  HRESULT WINAPI SetCurrentPosition(DWORD dwNewPosition) override;
  HRESULT WINAPI SetFormat(LPCWAVEFORMATEX lpcfxFormat) override;
  HRESULT WINAPI SetVolume(LONG lVolume) override;
  HRESULT WINAPI SetPan(LONG lPan) override;
  HRESULT WINAPI SetFrequency(DWORD dwFrequency) override;
  HRESULT WINAPI Stop() override;
  HRESULT WINAPI Unlock(LPVOID pvAudioPtr1,
                        DWORD dwAudioBytes1,
                        LPVOID pvAudioPtr2,
                        DWORD dwAudioBytes2) override;
  HRESULT WINAPI Restore() override;
  HRESULT WINAPI SetFX(DWORD dwEffectsCount,
                       LPDSEFFECTDESC pDSFXDesc,
                       LPDWORD pdwResultCodes) override;
  HRESULT WINAPI AcquireResources(DWORD dwFlags,
                                  DWORD dwEffectsCount,
                                  LPDWORD pdwResultCodes) override;
  HRESULT WINAPI GetObjectInPath(REFGUID rguidObject,
                                 DWORD dwIndex,
                                 REFGUID rguidInterface,
                                 LPVOID* ppObject) override;

  void pollNotifyTick();
  void flushDeferred3D();
  bool pushVoiceParams();
  bool uploadFullSlabLocked();
  bool patchSlabSliceLocked(uint32_t dstOff, uint32_t bytes);
  void bindSlabToVoice();
  void copyPlayStateFrom(const DxcaDirectSoundBuffer& src);
  void clearFxChain();

  DxcaDirectSound* device_;
  bool isPrimary_;
  DWORD flags_;
  DsBufferSlab* slab_;
  uint32_t voiceId_;

  CRITICAL_SECTION refCs_{};
  uint32_t refTotal_ = 1u;
  uint32_t refBuf_ = 1u;
  uint32_t refListener_ = 0u;
  uint32_t ref3d_ = 0u;
  uint32_t refNotify_ = 0u;
  uint32_t refKs_ = 0u;
  CRITICAL_SECTION cs_{};

  LONG volumeMb_ = 0;
  LONG panMb_ = 0;
  DWORD frequency_ = 48000u;
  bool playing_ = false;
  bool looping_ = false;
  uint64_t primaryStartMs_ = 0u;
  uint64_t primaryAccumMs_ = 0u;
  uint32_t trackedPlayByte_ = 0u;
  uint32_t lastLifecycleSeq_ = 0u;
  uint32_t lastNotifyPos_ = 0u;
  bool notifyWasPlaying_ = false;

  WAVEFORMATEXTENSIBLE primaryFmt_{};
  std::vector<DSBPOSITIONNOTIFY> notifies_{};
  std::vector<DxcaFxNode*> fxChain_{};

  DS3DBUFFER ds3dCommitted_{};
  DS3DBUFFER ds3dDeferred_{};
  bool ds3dDirty_ = false;

  Eax20BufferProps eaxBufCommitted_{};
  Eax20BufferProps eaxBufDeferred_{};
  bool eaxBufDirty_ = false;
  Eax30BufferProps eax30BufCommitted_{};
  Eax30BufferProps eax30BufDeferred_{};
  bool eax30BufDirty_ = false;
  Eax45SourceProps eax45Source_{};
  Eax45SourceProps eax45SourceDeferred_{};
  bool eax45SourceDirty_ = false;
  uint8_t activeEaxVersion_ = 0u;
  float eax10ReverbMix_ = 0.0f;
  uint32_t voiceManagerMode_ = 0u;
  uint32_t voiceManagerPriority_ = 0u;

  ListenerTearoff listenerTearoff_{this};
  Buffer3DTearoff buffer3dTearoff_{this};
  NotifyTearoff notifyTearoff_{this};
  KsPropertyTearoff ksTearoff_{this};
};

class DxcaDirectSound final : public IDirectSound8 {
 public:
  explicit DxcaDirectSound(bool isDs8 = true);
  ~DxcaDirectSound();

  HRESULT WINAPI QueryInterface(REFIID riid, void** ppv) override;
  ULONG WINAPI AddRef() override;
  ULONG WINAPI Release() override;
  HRESULT WINAPI CreateSoundBuffer(LPCDSBUFFERDESC lpcDSBufferDesc,
                                   LPLPDIRECTSOUNDBUFFER lplpDirectSoundBuffer,
                                   IUnknown* pUnkOuter) override;
  HRESULT WINAPI GetCaps(LPDSCAPS lpDSCaps) override;
  HRESULT WINAPI DuplicateSoundBuffer(LPDIRECTSOUNDBUFFER lpDsbOriginal,
                                      LPLPDIRECTSOUNDBUFFER lplpDsbDuplicate) override;
  HRESULT WINAPI SetCooperativeLevel(HWND hwnd, DWORD dwLevel) override;
  HRESULT WINAPI Compact() override;
  HRESULT WINAPI GetSpeakerConfig(LPDWORD lpdwSpeakerConfig) override;
  HRESULT WINAPI SetSpeakerConfig(DWORD dwSpeakerConfig) override;
  HRESULT WINAPI Initialize(LPCGUID lpcGuid) override;
  HRESULT WINAPI VerifyCertification(LPDWORD pdwCertified) override;

  void registerBuffer(DxcaDirectSoundBuffer* buf);
  void unregisterBuffer(DxcaDirectSoundBuffer* buf);
  void ensureNotifyThread();
  void commitAllDeferred3D();
  void refresh3DBuffers();
  void pushListenerToUnix();
  void commitEaxListenerToUnix();
  void commitEax10ToUnix();
  void commitEax30ToUnix();
  void commitEax45SlotToUnix(uint32_t slotIdx);

  dxca::protocol::TryAddRefCounter refCount_{1};
  bool isDs8_ = true;
  bool initialized_ = false;
  bool sessionAcquired_ = false;
  bool coopSet_ = false;
  DWORD coopLevel_ = DSSCL_NORMAL;
  HWND coopHwnd_ = nullptr;
  DWORD speakerConfig_ = DSSPEAKER_STEREO;

  CRITICAL_SECTION cs_{};
  std::vector<DxcaDirectSoundBuffer*> buffers_{};
  DxcaDirectSoundBuffer* primaryBuffer_ = nullptr;

  HANDLE notifyStopEvent_ = nullptr;
  HANDLE notifyThread_ = nullptr;

  DS3DLISTENER listenerCommitted_{};
  DS3DLISTENER listenerDeferred_{};
  bool listenerDirty_ = false;

  Eax10ListenerProps eax10Committed_{};
  Eax10ListenerProps eax10Deferred_{};
  bool eax10Dirty_ = false;
  Eax20ListenerProps eaxCommitted_{};
  Eax20ListenerProps eaxDeferred_{};
  bool eax20Dirty_ = false;
  Eax30ListenerProps eax30Committed_{};
  Eax30ListenerProps eax30Deferred_{};
  bool eax30Dirty_ = false;
  Eax45ContextProps eax45Context_{};
  Eax45ContextProps eax45ContextDeferred_{};
  bool eax45ContextDirty_ = false;
  Eax45SlotProps eax45Slots_[4]{};
  Eax45SlotProps eax45SlotsDeferred_[4]{};
  bool eax45SlotDirty_[4]{};
};

inline bool isEnumeratedGuid(const GUID& g, const GUID& base) noexcept {
  for (uint32_t i = 0u; dxca::dsound::validateDsEnumeratedGuidSlot(i, 16u); ++i) {
    GUID candidate = base;
    candidate.Data4[7] = static_cast<BYTE>(candidate.Data4[7] + i);
    if (IsEqualGUID(g, candidate)) {
      return true;
    }
  }
  return false;
}

inline bool isValidDs3dVec3(const D3DVECTOR& v) noexcept {
  return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

inline bool isNonZeroDs3dVec3(const D3DVECTOR& v) noexcept {
  if (!isValidDs3dVec3(v)) return false;
  const float lenSq = v.x * v.x + v.y * v.y + v.z * v.z;
  return std::isfinite(lenSq) && lenSq > 1e-12f;
}

inline bool areValidOrientationVecs(const D3DVECTOR& f, const D3DVECTOR& t) noexcept {
  if (!isNonZeroDs3dVec3(f) || !isNonZeroDs3dVec3(t)) return false;
  const float cx = f.y * t.z - f.z * t.y;
  const float cy = f.z * t.x - f.x * t.z;
  const float cz = f.x * t.y - f.y * t.x;
  const float crossSq = cx * cx + cy * cy + cz * cz;
  if (!std::isfinite(crossSq)) return false;
  const uint64_t crossSqMicro = (crossSq > 1e-12f)
                                    ? std::max<uint64_t>(
                                          1u, static_cast<uint64_t>(std::min<double>(
                                                  static_cast<double>(crossSq) * 1.0e6, 1.0e15)))
                                    : 0u;
  return dxca::dsound::validateDs3dOrientationNonCollinear(crossSqMicro);
}

// Cross-TU helpers from dsound.cpp
bool stagePoolSlice(const void* srcBytes, uint32_t byteLength, uint32_t* outPoolOffset);
bool isValidWaveFormat(const WAVEFORMATEX* wfx,
                       WAVEFORMATEXTENSIBLE* outExt,
                       uint32_t* outDxcaFmt);

// Cross-TU helpers from dsound_buffer.cpp
DWORD WINAPI notifyWatcherProc(LPVOID param);

// Cross-TU helpers from dsound_3d.cpp
float flipZFloat(float z) noexcept;

// Cross-TU helpers from dsound_eax.cpp
void applyEax20EnvironmentPreset(Eax20ListenerProps& dst, uint32_t env) noexcept;
uint32_t resolvePrimaryFxSlotIdx(REFGUID primaryGuid) noexcept;
uint32_t matchEax45SlotGuid(REFGUID g, uint32_t primarySlotIdx = 0u) noexcept;
uint32_t mapEaxEffectGuid(REFGUID g) noexcept;
void initEax45EffectDefaults(Eax45SlotProps& sl) noexcept;

// Cross-TU factories from dsound_capture.cpp
HRESULT createDirectSoundCaptureInstance(bool isDs8, REFIID riid, void** ppv);
HRESULT createDirectSoundCaptureInit(bool isDs8, LPCGUID lpcGuid, void** ppOut);
HRESULT createDirectSoundFullDuplexInstance(bool initialized, REFIID riid, void** ppv);
HRESULT createDirectSoundPrivateInstance(REFIID riid, void** ppv);

}  // namespace dxca::dsound::detail
