// @formal-binding: F-DS-1.1, F-DS-2.1 | lean: DxcaCore.CircularCursor, DxcaCore.FrontendProtocols, DxcaCore.IdSpace, DxcaCore.EfxSchema, DxcaCore.EaxLowering, DxcaCore.SpatialAndCoreAudio | tla: AudioCircularCursor.tla, EaxDeferredCommit.tla, DsNotifyProtocol.tla, ComLifecycleAndCallback.tla, LockHierarchy.tla
#define WIN32_LEAN_AND_MEAN
#define INITGUID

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

namespace {

constexpr uint32_t kMaxVoices = DXCA_ID_MAX_VOICES;
constexpr uint32_t kMaxBuffers = DXCA_ID_MAX_BUFFERS;
constexpr uint32_t kDsVoiceBase = DXCA_DSOUND_VOICE_BASE;
constexpr uint32_t kDsVoiceEnd = DXCA_DSOUND_VOICE_BASE + DXCA_DSOUND_VOICE_COUNT;
constexpr uint32_t kDsBufferBase = DXCA_DSOUND_BUFFER_BASE;
constexpr uint32_t kDsBufferEnd = DXCA_DSOUND_BUFFER_BASE + DXCA_DSOUND_BUFFER_COUNT;
constexpr uint32_t kEaxEffectId = DXCA_DSOUND_EAX_EFFECT_BASE;
constexpr uint32_t kEaxAuxSlotId = DXCA_DSOUND_EAX_AUX_SLOT_BASE;
constexpr uint32_t kFxEffectBaseId = DXCA_DSOUND_FX_EFFECT_BASE;
constexpr uint32_t kFxAuxSlotBase = DXCA_DSOUND_FX_AUX_SLOT_BASE;

struct DxcaBatchGuard {
  DxcaBatchGuard() { winedxca_submit_packet(DXCA_CMD_BATCH_BEGIN, 0u, nullptr, 0u, 1, nullptr); }
  ~DxcaBatchGuard() { winedxca_submit_packet(DXCA_CMD_BATCH_END, 0u, nullptr, 0u, 1, nullptr); }
};
constexpr uint32_t kMaxInlinePoolUpload = 4u * 1024u * 1024u;
constexpr uint32_t kEaxDeferredFlag = 0x80000000u;

constexpr GUID kEax10BufferGuid = {
    0x4a4e6fc0u, 0xc341u, 0x11d1u, {0xb7u, 0x3au, 0x44u, 0x45u, 0x53u, 0x54u, 0x00u, 0x00u}};
constexpr GUID kEax10ListenerGuid = {
    0x4a4e6fc1u, 0xc341u, 0x11d1u, {0xb7u, 0x3au, 0x44u, 0x45u, 0x53u, 0x54u, 0x00u, 0x00u}};
constexpr GUID kEax20ListenerGuid = {
    0x0306A6A8u, 0xB224u, 0x11d2u, {0x99u, 0xE5u, 0x00u, 0x00u, 0xE8u, 0xD8u, 0xC7u, 0x22u}};
constexpr GUID kEax20BufferGuid = {
    0x0306A6A7u, 0xB224u, 0x11d2u, {0x99u, 0xE5u, 0x00u, 0x00u, 0xE8u, 0xD8u, 0xC7u, 0x22u}};
constexpr GUID kEax30ListenerGuid = {
    0xa8fa6882u, 0xb476u, 0x11d3u, {0xbdu, 0xb9u, 0x00u, 0xc0u, 0xf0u, 0x2du, 0xdfu, 0x87u}};
constexpr GUID kEax30BufferGuid = {
    0xa8fa6881u, 0xb476u, 0x11d3u, {0xbdu, 0xb9u, 0x00u, 0xc0u, 0xf0u, 0x2du, 0xdfu, 0x87u}};
constexpr GUID kEax40ContextGuid = {
    0x1d4870adu, 0x0defu, 0x43c0u, {0xa4u, 0x0cu, 0x52u, 0x36u, 0x32u, 0x29u, 0x63u, 0x42u}};
constexpr GUID kEax40SlotGuids[4] = {
    {0xc4d79f1eu, 0xf1acu, 0x436bu, {0xa8u, 0x1du, 0xa7u, 0x38u, 0xe7u, 0x04u, 0x54u, 0x69u}},
    {0x08c00e96u, 0x74beu, 0x4491u, {0x93u, 0xaau, 0xe8u, 0xadu, 0x35u, 0xa4u, 0x91u, 0x17u}},
    {0x1d433b88u, 0xf0f6u, 0x4637u, {0x91u, 0x9fu, 0x60u, 0xe7u, 0xe0u, 0x6bu, 0x5eu, 0xddu}},
    {0xefff08eau, 0xc7d8u, 0x44abu, {0x93u, 0xadu, 0x6du, 0xbdu, 0x5fu, 0x91u, 0x00u, 0x64u}},
};
constexpr GUID kEax40SourceGuid = {
    0x1b86b823u, 0x22dfu, 0x4eaeu, {0x8bu, 0x3cu, 0x12u, 0x78u, 0xceu, 0x54u, 0x42u, 0x27u}};
constexpr GUID kEax50ContextGuid = {
    0x57e13437u, 0xb932u, 0x4ab2u, {0xb8u, 0xbdu, 0x52u, 0x66u, 0xc1u, 0xa8u, 0x87u, 0xeeu}};
constexpr GUID kEax50SlotGuids[4] = {
    {0x91f9590fu, 0xc388u, 0x407au, {0x84u, 0xb0u, 0x1bu, 0xaeu, 0x0eu, 0xf7u, 0x1au, 0xbcu}},
    {0x8f5f7acau, 0x9608u, 0x4965u, {0x81u, 0x37u, 0x82u, 0x13u, 0xc7u, 0xb9u, 0xd9u, 0xdeu}},
    {0x3c0f5252u, 0x9834u, 0x46f0u, {0xa1u, 0xd8u, 0x5bu, 0x95u, 0xc4u, 0xa0u, 0x0au, 0x30u}},
    {0xe2eb0eaau, 0xe806u, 0x45e7u, {0x9fu, 0x86u, 0x06u, 0xc1u, 0x57u, 0x1au, 0x6fu, 0xa3u}},
};
constexpr GUID kEax50SourceGuid = {
    0x5edf82f0u, 0x24a7u, 0x4f38u, {0x8eu, 0x64u, 0x2fu, 0x09u, 0xcau, 0x05u, 0xdeu, 0xe1u}};
constexpr GUID kEaxPrimaryFxSlotGuid = {
    0xf317866du, 0x924cu, 0x450cu, {0x86u, 0x1bu, 0xe6u, 0xdau, 0xa2u, 0x5eu, 0x7cu, 0x20u}};
constexpr GUID kDsPropSetVoiceManagerGuid = {
    0x62a69baeu, 0xdf9du, 0x11d1u, {0x99u, 0xa6u, 0x00u, 0xc0u, 0x4fu, 0xc9u, 0x9du, 0x46u}};

// EAX 4/5 effect GUIDs accepted by EAXFXSLOT_LOADEFFECT.
constexpr GUID kEaxEffectReverb = {
    0x0cf95c8fu, 0xa3ccu, 0x4849u, {0xb0u, 0xb6u, 0x83u, 0x2eu, 0xccu, 0x18u, 0x22u, 0xdfu}};
constexpr GUID kEaxEffectEcho = {
    0x0e9f1bc0u, 0xac82u, 0x11d2u, {0x88u, 0xddu, 0x00u, 0xa0u, 0x24u, 0xd1u, 0x3cu, 0xe1u}};
constexpr GUID kEaxEffectChorus = {
    0xde6d6fe0u, 0xac79u, 0x11d2u, {0x88u, 0xddu, 0x00u, 0xa0u, 0x24u, 0xd1u, 0x3cu, 0xe1u}};
constexpr GUID kEaxEffectFlanger = {
    0xa70007c0u, 0x07d2u, 0x11d3u, {0x9bu, 0x1eu, 0x00u, 0xa0u, 0x24u, 0xd1u, 0x3cu, 0xe1u}};
constexpr GUID kEaxEffectDistortion = {
    0x975a4ce0u, 0xac7eu, 0x11d2u, {0x88u, 0xddu, 0x00u, 0xa0u, 0x24u, 0xd1u, 0x3cu, 0xe1u}};
constexpr GUID kEaxEffectEqualizer = {
    0x65f94ce0u, 0x9793u, 0x11d3u, {0x93u, 0x9du, 0x00u, 0xc0u, 0xf0u, 0x2du, 0xd6u, 0xf0u}};
constexpr GUID kEaxEffectCompressor = {
    0xbfb7a01eu, 0x7825u, 0x4039u, {0x92u, 0x7fu, 0x03u, 0xaau, 0xbdu, 0xa0u, 0xc5u, 0x60u}};
constexpr GUID kEaxEffectAutoWah = {
    0xec3130c0u, 0xac7au, 0x11d2u, {0x88u, 0xddu, 0x00u, 0xa0u, 0x24u, 0xd1u, 0x3cu, 0xe1u}};
constexpr GUID kEaxEffectRingMod = {
    0x0b89fe60u, 0xafb5u, 0x11d2u, {0x88u, 0xddu, 0x00u, 0xa0u, 0x24u, 0xd1u, 0x3cu, 0xe1u}};
constexpr GUID kEaxEffectFreqShifter = {
    0xdc3e1880u, 0x9212u, 0x11d3u, {0x93u, 0x9du, 0x00u, 0xc0u, 0xf0u, 0x2du, 0xd6u, 0xf0u}};
constexpr GUID kEaxEffectVocalMorpher = {
    0xebb90b20u, 0x9212u, 0x11d3u, {0x93u, 0x9du, 0x00u, 0xc0u, 0xf0u, 0x2du, 0xd6u, 0xf0u}};
constexpr GUID kEaxEffectPitchShifter = {
    0xe7905100u, 0xafb2u, 0x11d2u, {0x88u, 0xddu, 0x00u, 0xa0u, 0x24u, 0xd1u, 0x3cu, 0xe1u}};

constexpr GUID kSubformatPcm = {
    0x00000001u, 0x0000u, 0x0010u, {0x80u, 0x00u, 0x00u, 0xaau, 0x00u, 0x38u, 0x9bu, 0x71u}};
constexpr GUID kSubformatIeeeFloat = {
    0x00000003u, 0x0000u, 0x0010u, {0x80u, 0x00u, 0x00u, 0xaau, 0x00u, 0x38u, 0x9bu, 0x71u}};

constexpr GUID kDefaultPlaybackGuid = {
    0xDEF00000u, 0x9C6Du, 0x47EDu, {0xAAu, 0xF1u, 0x4Du, 0xDAu, 0x8Fu, 0x2Bu, 0x5Cu, 0x03u}};
constexpr GUID kDefaultCaptureGuid = {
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

void applyEax20EnvironmentPreset(Eax20ListenerProps& dst, uint32_t env) noexcept {
  const auto p = dxca::efx_ir::lookupEaxEnvPreset(env);
  dst.dwEnvironment = env;
  dst.lRoom = static_cast<int32_t>(p.roomMb);
  dst.lRoomHF = static_cast<int32_t>(p.roomHfMb);
  dst.flDecayTime = static_cast<float>(p.decayTimeMs) * 0.001f;
  dst.flDecayHFRatio = static_cast<float>(p.decayHfRatioMilli) * 0.001f;
  dst.lReflections = static_cast<int32_t>(p.reflMb);
  dst.flReflectionsDelay = static_cast<float>(p.reflDelayUs) * 1.0e-6f;
  dst.lReverb = static_cast<int32_t>(p.reverbMb);
  dst.flReverbDelay = static_cast<float>(p.reverbDelayUs) * 1.0e-6f;
  dst.flEnvironmentSize = static_cast<float>(p.envSizeMilli) * 0.001f;
  dst.flEnvironmentDiffusion = static_cast<float>(p.diffusionMilli) * 0.001f;
  dst.flAirAbsorptionHF = static_cast<float>(p.airAbsMb);
}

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

uint32_t resolvePrimaryFxSlotIdx(REFGUID primaryGuid) noexcept {
  for (uint32_t i = 0u; i < 4u; ++i) {
    if (IsEqualGUID(primaryGuid, kEax40SlotGuids[i]) || IsEqualGUID(primaryGuid, kEax50SlotGuids[i])) {
      return dxca::dsound::resolveEax45PrimarySlot(i);
    }
  }
  return dxca::dsound::resolveEax45PrimarySlot(4u);
}

uint32_t matchEax45SlotGuid(REFGUID g, uint32_t primarySlotIdx = 0u) noexcept {
  for (uint32_t i = 0u; i < 4u; ++i) {
    if (IsEqualGUID(g, kEax40SlotGuids[i]) || IsEqualGUID(g, kEax50SlotGuids[i])) {
      return i;
    }
  }
  if (IsEqualGUID(g, kEaxPrimaryFxSlotGuid)) {
    return dxca::dsound::resolveEax45PrimarySlot(primarySlotIdx);
  }
  return UINT32_MAX;
}

uint32_t mapEaxEffectGuid(REFGUID g) noexcept {
  if (IsEqualGUID(g, GUID_NULL)) return DXCA_EFX_EFFECT_NULL;
  if (IsEqualGUID(g, kEaxEffectReverb)) return DXCA_EFX_EFFECT_EAXREVERB;
  if (IsEqualGUID(g, kEaxEffectEcho)) return DXCA_EFX_EFFECT_ECHO;
  if (IsEqualGUID(g, kEaxEffectChorus)) return DXCA_EFX_EFFECT_CHORUS;
  if (IsEqualGUID(g, kEaxEffectFlanger)) return DXCA_EFX_EFFECT_FLANGER;
  if (IsEqualGUID(g, kEaxEffectDistortion)) return DXCA_EFX_EFFECT_DISTORTION;
  if (IsEqualGUID(g, kEaxEffectEqualizer)) return DXCA_EFX_EFFECT_EQUALIZER;
  if (IsEqualGUID(g, kEaxEffectCompressor)) return DXCA_EFX_EFFECT_COMPRESSOR;
  if (IsEqualGUID(g, kEaxEffectAutoWah)) return DXCA_EFX_EFFECT_AUTOWAH;
  if (IsEqualGUID(g, kEaxEffectRingMod)) return DXCA_EFX_EFFECT_RING_MODULATOR;
  if (IsEqualGUID(g, kEaxEffectFreqShifter)) return DXCA_EFX_EFFECT_FREQUENCY_SHIFTER;
  if (IsEqualGUID(g, kEaxEffectVocalMorpher)) return DXCA_EFX_EFFECT_VOCAL_MORPHER;
  if (IsEqualGUID(g, kEaxEffectPitchShifter)) return DXCA_EFX_EFFECT_PITCH_SHIFTER;
  return DXCA_EFX_EFFECT_EAXREVERB;
}

void initEax45EffectDefaults(Eax45SlotProps& sl) noexcept {
  sl.fxRawWords.fill(0u);
  auto putF32 = [&sl](size_t idx, float v) noexcept {
    std::memcpy(&sl.fxRawWords[idx], &v, sizeof(float));
  };
  auto putI32 = [&sl](size_t idx, int32_t v) noexcept {
    std::memcpy(&sl.fxRawWords[idx], &v, sizeof(int32_t));
  };
  auto putU32 = [&sl](size_t idx, uint32_t v) noexcept { sl.fxRawWords[idx] = v; };
  switch (mapEaxEffectGuid(sl.guidLoadEffect)) {
    case DXCA_EFX_EFFECT_ECHO:
      putF32(0u, 0.1f); putF32(1u, 0.1f); putF32(2u, 0.5f); putF32(3u, 0.5f); putF32(4u, -1.0f);
      break;
    case DXCA_EFX_EFFECT_CHORUS:
      putU32(0u, 1u); putI32(1u, 90); putF32(2u, 1.1f); putF32(3u, 0.1f); putF32(4u, 0.25f); putF32(5u, 0.016f);
      break;
    case DXCA_EFX_EFFECT_FLANGER:
      putU32(0u, 1u); putI32(1u, 0); putF32(2u, 0.27f); putF32(3u, 1.0f); putF32(4u, -0.5f); putF32(5u, 0.002f);
      break;
    case DXCA_EFX_EFFECT_DISTORTION:
      putF32(0u, 0.2f); putI32(1u, -2600); putF32(2u, 8000.0f); putF32(3u, 3600.0f); putF32(4u, 3600.0f);
      break;
    case DXCA_EFX_EFFECT_EQUALIZER:
      putI32(0u, 0); putF32(1u, 200.0f); putI32(2u, 0); putF32(3u, 500.0f); putF32(4u, 1.0f);
      putI32(5u, 0); putF32(6u, 3000.0f); putF32(7u, 1.0f); putI32(8u, 0); putF32(9u, 6000.0f);
      break;
    case DXCA_EFX_EFFECT_COMPRESSOR:
      putU32(0u, 1u);
      break;
    case DXCA_EFX_EFFECT_AUTOWAH:
      putF32(0u, 0.06f); putF32(1u, 0.06f); putI32(2u, 6000); putI32(3u, 2100);
      break;
    case DXCA_EFX_EFFECT_RING_MODULATOR:
      putF32(0u, 440.0f); putF32(1u, 800.0f); putU32(2u, 0u);
      break;
    case DXCA_EFX_EFFECT_FREQUENCY_SHIFTER:
      putF32(0u, 0.0f); putU32(1u, 0u); putU32(2u, 0u);
      break;
    case DXCA_EFX_EFFECT_VOCAL_MORPHER:
      putU32(0u, 0u); putI32(1u, 0); putU32(2u, 10u); putI32(3u, 0); putU32(4u, 0u); putF32(5u, 1.41f);
      break;
    case DXCA_EFX_EFFECT_PITCH_SHIFTER:
      putI32(0u, 12); putI32(1u, 0);
      break;
    default:
      break;
  }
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

bool isValidWaveFormat(const WAVEFORMATEX* wfx,
                       WAVEFORMATEXTENSIBLE* outExt,
                       uint32_t* outDxcaFmt) {
  if (!wfx || !outExt || !outDxcaFmt) {
    return false;
  }
  if (!dxca::generated::frontend_math::validateWaveFormatEx(
          wfx->wFormatTag, wfx->nChannels, wfx->nSamplesPerSec, wfx->wBitsPerSample,
          wfx->nBlockAlign, wfx->nAvgBytesPerSec, wfx->cbSize, 100u, 200000u, 8u)) {
    return false;
  }

  std::memset(outExt, 0, sizeof(*outExt));
  bool isFloat = (wfx->wFormatTag == WAVE_FORMAT_IEEE_FLOAT);
  if (wfx->wFormatTag == WAVE_FORMAT_EXTENSIBLE) {
    std::memcpy(outExt, wfx, sizeof(WAVEFORMATEXTENSIBLE));
    if (IsEqualGUID(outExt->SubFormat, kSubformatIeeeFloat)) {
      isFloat = true;
    } else if (!IsEqualGUID(outExt->SubFormat, kSubformatPcm)) {
      return false;
    }
  } else {
    std::memcpy(&outExt->Format, wfx, sizeof(WAVEFORMATEX));
    outExt->Format.cbSize = 0u;
  }

  const uint32_t fmt = dxca::dsound::waveFormatToDxcaFormat(wfx->wFormatTag, wfx->nChannels,
                                                            wfx->wBitsPerSample, isFloat);
  if (fmt == 0u) {
    return false;
  }
  *outDxcaFmt = fmt;
  return true;
}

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

DsGlobalState gState;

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

DWORD WINAPI notifyWatcherProc(LPVOID param) {
  auto* ds = static_cast<DxcaDirectSound*>(param);
  while (WaitForSingleObject(ds->notifyStopEvent_, 2u) == WAIT_TIMEOUT) {
    std::vector<DxcaDirectSoundBuffer*> snapshot;
    {
      dxca::protocol::ScopedHierarchicalCs devLock(&ds->cs_, dxca::protocol::LockLevel::Lifecycle);
      snapshot.reserve(ds->buffers_.size());
      for (auto* b : ds->buffers_) {
        if (b && b->tryAddRefInternal()) {
          snapshot.push_back(b);
        }
      }
    }

    for (auto* b : snapshot) {
      b->pollNotifyTick();
      b->releaseInternal();
    }
  }
  return 0u;
}

DxcaDirectSound::DxcaDirectSound(bool isDs8) : isDs8_(isDs8) {
  InitializeCriticalSection(&cs_);
  gState.addObjCount();
  listenerCommitted_.dwSize = sizeof(DS3DLISTENER);
  listenerCommitted_.vOrientFront = {0.0f, 0.0f, 1.0f};
  listenerCommitted_.vOrientTop = {0.0f, 1.0f, 0.0f};
  listenerCommitted_.flDistanceFactor = DS3D_DEFAULTDISTANCEFACTOR;
  listenerCommitted_.flRolloffFactor = DS3D_DEFAULTROLLOFFFACTOR;
  listenerCommitted_.flDopplerFactor = DS3D_DEFAULTDOPPLERFACTOR;
  listenerDeferred_ = listenerCommitted_;
}

DxcaDirectSound::~DxcaDirectSound() {
  HANDLE th = nullptr;
  HANDLE ev = nullptr;
  {
    dxca::protocol::ScopedHierarchicalCs devLock(&cs_, dxca::protocol::LockLevel::Lifecycle);
    th = notifyThread_;
    ev = notifyStopEvent_;
    notifyThread_ = nullptr;
    notifyStopEvent_ = nullptr;
  }

  dxca::protocol::joinWorkerThread(th, ev);
  if (sessionAcquired_) {
    gState.releaseSession();
    sessionAcquired_ = false;
  }
  DeleteCriticalSection(&cs_);
  gState.decObjCount();
}

HRESULT WINAPI DxcaDirectSound::QueryInterface(REFIID riid, void** ppv) {
  if (!ppv) {
    return E_POINTER;
  }
  const uint32_t riidKind =
      (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IDirectSound))
          ? 0u
          : (IsEqualGUID(riid, IID_IDirectSound8) ? 1u : 2u);
  if (dxca::dsound::resolveDsDeviceQi(isDs8_, riidKind)) {
    *ppv = static_cast<IDirectSound8*>(this);
    AddRef();
    return S_OK;
  }
  *ppv = nullptr;
  return E_NOINTERFACE;
}

ULONG WINAPI DxcaDirectSound::AddRef() {
  return static_cast<ULONG>(refCount_.addRef());
}

ULONG WINAPI DxcaDirectSound::Release() {
  const int32_t next = refCount_.release();
  if (next == 0) {
    delete this;
  }
  return static_cast<ULONG>(next);
}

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

HRESULT WINAPI DxcaDirectSound::Initialize(LPCGUID lpcGuid) {
  const bool guidAllowed =
      (lpcGuid == nullptr || IsEqualGUID(*lpcGuid, GUID_NULL) ||
       IsEqualGUID(*lpcGuid, DSDEVID_DefaultPlayback) ||
       IsEqualGUID(*lpcGuid, DSDEVID_DefaultVoicePlayback) ||
       isEnumeratedGuid(*lpcGuid, kDefaultPlaybackGuid));
  const uint32_t iv = dxca::dsound::validateDsInit(initialized_, guidAllowed);
  if (iv == 1u) return DSERR_ALREADYINITIALIZED;
  if (iv == 2u) return DSERR_NODRIVER;
  if (!gState.acquireSession()) {
    return DSERR_NODRIVER;
  }
  sessionAcquired_ = true;
  initialized_ = true;
  pushListenerToUnix();
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSound::SetCooperativeLevel(HWND hwnd, DWORD dwLevel) {
  if (!initialized_) {
    return DSERR_UNINITIALIZED;
  }
  const uint32_t verdict = dxca::dsound::validateDsCoopLevel(hwnd != nullptr, dwLevel);
  if (verdict == 0u) {
    return DSERR_INVALIDPARAM;
  }
  if (verdict == 2u) {
    return DSERR_UNSUPPORTED;
  }
  coopHwnd_ = hwnd;
  coopLevel_ = dwLevel;
  coopSet_ = true;
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSound::GetCaps(LPDSCAPS lpDSCaps) {
  if (!initialized_) {
    return DSERR_UNINITIALIZED;
  }
  if (!lpDSCaps) {
    return DSERR_INVALIDPARAM;
  }
  const uint32_t clearBytes = dxca::dsound::boundedDsStructWriteBytes(
      lpDSCaps->dwSize, static_cast<uint32_t>(sizeof(DSCAPS)));
  if (clearBytes == 0u) {
    return DSERR_INVALIDPARAM;
  }
  std::memset(lpDSCaps, 0, clearBytes);
  lpDSCaps->dwSize = clearBytes;
  lpDSCaps->dwFlags = DSCAPS_PRIMARYMONO | DSCAPS_PRIMARYSTEREO | DSCAPS_PRIMARY8BIT |
                      DSCAPS_PRIMARY16BIT | DSCAPS_CONTINUOUSRATE | DSCAPS_SECONDARYMONO |
                      DSCAPS_SECONDARYSTEREO | DSCAPS_SECONDARY8BIT | DSCAPS_SECONDARY16BIT |
                      DSCAPS_CERTIFIED;
  lpDSCaps->dwMinSecondarySampleRate = DSBFREQUENCY_MIN;
  lpDSCaps->dwMaxSecondarySampleRate = DSBFREQUENCY_MAX;
  lpDSCaps->dwPrimaryBuffers = 1u;
  lpDSCaps->dwMaxHwMixingAllBuffers = DXCA_DSOUND_VOICE_COUNT;
  lpDSCaps->dwMaxHwMixingStaticBuffers = DXCA_DSOUND_VOICE_COUNT;
  lpDSCaps->dwMaxHwMixingStreamingBuffers = DXCA_DSOUND_VOICE_COUNT;
  lpDSCaps->dwFreeHwMixingAllBuffers = DXCA_DSOUND_VOICE_COUNT;
  lpDSCaps->dwFreeHwMixingStaticBuffers = DXCA_DSOUND_VOICE_COUNT;
  lpDSCaps->dwFreeHwMixingStreamingBuffers = DXCA_DSOUND_VOICE_COUNT;
  lpDSCaps->dwMaxHw3DAllBuffers = DXCA_DSOUND_VOICE_COUNT;
  lpDSCaps->dwMaxHw3DStaticBuffers = DXCA_DSOUND_VOICE_COUNT;
  lpDSCaps->dwMaxHw3DStreamingBuffers = DXCA_DSOUND_VOICE_COUNT;
  lpDSCaps->dwFreeHw3DAllBuffers = DXCA_DSOUND_VOICE_COUNT;
  lpDSCaps->dwFreeHw3DStaticBuffers = DXCA_DSOUND_VOICE_COUNT;
  lpDSCaps->dwFreeHw3DStreamingBuffers = DXCA_DSOUND_VOICE_COUNT;
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSound::Compact() {
  const uint32_t pv = dxca::dsound::validateDsPriorityOp(initialized_, coopSet_, coopLevel_);
  if (pv == 1u) return DSERR_UNINITIALIZED;
  if (pv == 2u) return DSERR_PRIOLEVELNEEDED;
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSound::GetSpeakerConfig(LPDWORD lpdwSpeakerConfig) {
  if (!initialized_) {
    return DSERR_UNINITIALIZED;
  }
  if (!lpdwSpeakerConfig) {
    return DSERR_INVALIDPARAM;
  }
  *lpdwSpeakerConfig = speakerConfig_;
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSound::SetSpeakerConfig(DWORD dwSpeakerConfig) {
  if (!initialized_) {
    return DSERR_UNINITIALIZED;
  }
  if (!dxca::dsound::validateDsSpeakerConfig(dwSpeakerConfig)) {
    return DSERR_INVALIDPARAM;
  }
  speakerConfig_ = dwSpeakerConfig;
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSound::VerifyCertification(LPDWORD pdwCertified) {
  if (!initialized_) {
    return DSERR_UNINITIALIZED;
  }
  if (!pdwCertified) {
    return DSERR_INVALIDPARAM;
  }
  *pdwCertified = DS_CERTIFIED;
  return DS_OK;
}

void DxcaDirectSound::registerBuffer(DxcaDirectSoundBuffer* buf) {
  dxca::protocol::ScopedHierarchicalCs devLock(&cs_, dxca::protocol::LockLevel::Lifecycle);
  buffers_.push_back(buf);
  if (buf->isPrimary_) {
    primaryBuffer_ = buf;
  }
}

void DxcaDirectSound::unregisterBuffer(DxcaDirectSoundBuffer* buf) {
  dxca::protocol::ScopedHierarchicalCs devLock(&cs_, dxca::protocol::LockLevel::Lifecycle);
  buffers_.erase(std::remove(buffers_.begin(), buffers_.end(), buf), buffers_.end());
  if (primaryBuffer_ == buf) {
    primaryBuffer_ = nullptr;
  }
}

void DxcaDirectSound::ensureNotifyThread() {
  dxca::protocol::ScopedHierarchicalCs devLock(&cs_, dxca::protocol::LockLevel::Lifecycle);
  if (!notifyThread_) {
    notifyStopEvent_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (notifyStopEvent_) {
      notifyThread_ = CreateThread(nullptr, 0u, notifyWatcherProc, this, 0u, nullptr);
    }
  }
}

inline float flipZFloat(float z) noexcept {
  if (!std::isfinite(z) || z == 0.0f) {
    return 0.0f;
  }
  uint32_t bits = 0u;
  std::memcpy(&bits, &z, sizeof(bits));
  const uint32_t flipped = dxca::generated::spatial_ca::flipZFloat32Bits(bits);
  float out = 0.0f;
  std::memcpy(&out, &flipped, sizeof(out));
  return out;
}

void DxcaDirectSound::pushListenerToUnix() {
  DS3DLISTENER lisSnap{};
  LONG primaryVolMb = 0;
  {
    dxca::protocol::ScopedHierarchicalCs devLock(&cs_, dxca::protocol::LockLevel::Lifecycle);
    lisSnap = listenerCommitted_;
    if (primaryBuffer_) {
      dxca::protocol::ScopedHierarchicalCs priLock(&primaryBuffer_->cs_,
                                                   dxca::protocol::LockLevel::Voice);
      primaryVolMb = primaryBuffer_->volumeMb_;
    }
  }

  DxcaCmdListenerPayload lp{};
  lp.pos[0] = lisSnap.vPosition.x;
  lp.pos[1] = lisSnap.vPosition.y;
  lp.pos[2] = flipZFloat(lisSnap.vPosition.z);
  lp.vel[0] = lisSnap.vVelocity.x;
  lp.vel[1] = lisSnap.vVelocity.y;
  lp.vel[2] = flipZFloat(lisSnap.vVelocity.z);
  lp.at[0] = lisSnap.vOrientFront.x;
  lp.at[1] = lisSnap.vOrientFront.y;
  lp.at[2] = flipZFloat(lisSnap.vOrientFront.z);
  lp.up[0] = lisSnap.vOrientTop.x;
  lp.up[1] = lisSnap.vOrientTop.y;
  lp.up[2] = flipZFloat(lisSnap.vOrientTop.z);
  lp.gain = dxca::dsound::dsoundVolumeMbToGain(primaryVolMb);
  winedxca_submit_packet(DXCA_CMD_SET_LISTENER, 0u, &lp, sizeof(lp), 0, nullptr);

  const DxcaRuntimeConfig* cfg = winedxca_get_config();
  DxcaCmdGlobalModelPayload gm{};
  gm.distanceModel = DXCA_DIST_INVERSE_CLAMPED;
  gm.dopplerFactor = lisSnap.flDopplerFactor;
  gm.dopplerVelocity = 1.0f;
  const uint64_t dfMicro =
      (std::isfinite(lisSnap.flDistanceFactor) && lisSnap.flDistanceFactor > 0.0f)
          ? static_cast<uint64_t>(std::max<int64_t>(
                1, dxca::efx_ir::quantizeFiniteI64(lisSnap.flDistanceFactor, 1.0e6, 1000000)))
          : 0u;
  gm.speedOfSound = static_cast<float>(dxca::dsound::computeDsSpeedOfSoundMm(dfMicro)) * 0.001f;
  gm.resamplerMode = cfg ? cfg->resamplerMode : DXCA_RESAMPLER_LINEAR;
  gm.eaxEnabled = cfg ? cfg->eaxEnabled : 1u;
  winedxca_submit_packet(DXCA_CMD_SET_GLOBAL_MODEL, 0u, &gm, sizeof(gm), 0, nullptr);
}

void DxcaDirectSound::commitEaxListenerToUnix() {
  const DxcaRuntimeConfig* cfg = winedxca_get_config();
  if (cfg && cfg->eaxEnabled == 0u) {
    return;
  }
  // Canonical Lean-extracted EAX 2.0 reverb lowering (identical to openal32.dll).
  const auto ir = dxca::efx_ir::lowerEaxReverbIr(
      eaxCommitted_.lRoom, eaxCommitted_.lRoomHF, 0,
      eaxCommitted_.lReflections, eaxCommitted_.lReverb,
      static_cast<int32_t>(dxca::efx_ir::quantizeFiniteI64(eaxCommitted_.flAirAbsorptionHF, 1.0, -5)),
      dxca::efx_ir::quantizeFiniteI64(eaxCommitted_.flEnvironmentSize, 1000.0, 7500),
      dxca::efx_ir::quantizeFiniteI64(eaxCommitted_.flEnvironmentDiffusion, 1000.0, 1000),
      dxca::efx_ir::quantizeFiniteI64(eaxCommitted_.flDecayTime, 1000.0, 1490),
      dxca::efx_ir::quantizeFiniteI64(eaxCommitted_.flDecayHFRatio, 1000.0, 830),
      dxca::efx_ir::quantizeFiniteI64(eaxCommitted_.flReflectionsDelay, 1.0e6, 7000),
      dxca::efx_ir::quantizeFiniteI64(eaxCommitted_.flReverbDelay, 1.0e6, 11000),
      dxca::efx_ir::quantizeFiniteI64(eaxCommitted_.flRoomRolloffFactor, 1000.0, 0),
      eaxCommitted_.dwFlags, true, 1000);
  DxcaBatchGuard batch;
  const DxcaCmdEfxEffectPayload eff =
      dxca::efx_ir::packReverbPayload(kEaxEffectId, DXCA_EFX_EFFECT_EAXREVERB, ir);
  winedxca_submit_packet(DXCA_CMD_EFX_EFFECT_SET, 0u, &eff, sizeof(eff), 1, nullptr);

  DxcaCmdEfxSlotPayload slot{kEaxAuxSlotId, kEaxEffectId, 1.0f, 1u};
  winedxca_submit_packet(DXCA_CMD_EFX_SLOT_SET, 0u, &slot, sizeof(slot), 1, nullptr);
}

void DxcaDirectSound::commitEax10ToUnix() {
  const DxcaRuntimeConfig* cfg = winedxca_get_config();
  if (cfg && cfg->eaxEnabled == 0u) {
    return;
  }
  DxcaBatchGuard batch;
  const DxcaCmdEfxEffectPayload eff = dxca::dsound::lowerEax10ToEfx(
      kEaxEffectId, eax10Committed_.environment, eax10Committed_.fVolume,
      eax10Committed_.fDecayTime_sec, eax10Committed_.fDamping);
  winedxca_submit_packet(DXCA_CMD_EFX_EFFECT_SET, 0u, &eff, sizeof(eff), 1, nullptr);
  DxcaCmdEfxSlotPayload slot{kEaxAuxSlotId, kEaxEffectId, 1.0f, 1u};
  winedxca_submit_packet(DXCA_CMD_EFX_SLOT_SET, 0u, &slot, sizeof(slot), 1, nullptr);
}

void DxcaDirectSound::commitEax30ToUnix() {
  const DxcaRuntimeConfig* cfg = winedxca_get_config();
  if (cfg && cfg->eaxEnabled == 0u) {
    return;
  }
  DxcaBatchGuard batch;
  const auto ir = dxca::efx_ir::lowerEax30ReverbIr(
      eax30Committed_.lRoom, eax30Committed_.lRoomHF, eax30Committed_.lRoomLF,
      eax30Committed_.lReflections, eax30Committed_.lReverb,
      static_cast<int32_t>(dxca::efx_ir::quantizeFiniteI64(eax30Committed_.flAirAbsorptionHF, 1.0, -5)),
      dxca::efx_ir::quantizeFiniteI64(eax30Committed_.flEnvironmentSize, 1000.0, 7500),
      dxca::efx_ir::quantizeFiniteI64(eax30Committed_.flEnvironmentDiffusion, 1000.0, 1000),
      dxca::efx_ir::quantizeFiniteI64(eax30Committed_.flDecayTime, 1000.0, 1490),
      dxca::efx_ir::quantizeFiniteI64(eax30Committed_.flDecayHFRatio, 1000.0, 830),
      dxca::efx_ir::quantizeFiniteI64(eax30Committed_.flDecayLFRatio, 1000.0, 1000),
      dxca::efx_ir::quantizeFiniteI64(eax30Committed_.flReflectionsDelay, 1.0e6, 7000),
      dxca::efx_ir::quantizeFiniteI64(eax30Committed_.flReverbDelay, 1.0e6, 11000),
      dxca::efx_ir::quantizeFiniteI64(eax30Committed_.flEchoDepth, 1000.0, 0),
      dxca::efx_ir::quantizeFiniteI64(eax30Committed_.flModulationDepth, 1000.0, 0),
      dxca::efx_ir::quantizeFiniteI64(eax30Committed_.flRoomRolloffFactor, 1000.0, 0),
      eax30Committed_.ulFlags);
  const DxcaCmdEfxEffectPayload eff =
      dxca::efx_ir::packReverbPayload(kEaxEffectId, DXCA_EFX_EFFECT_EAXREVERB, ir);
  winedxca_submit_packet(DXCA_CMD_EFX_EFFECT_SET, 0u, &eff, sizeof(eff), 1, nullptr);
  DxcaCmdEfxSlotPayload slot{kEaxAuxSlotId, kEaxEffectId, 1.0f, 1u};
  winedxca_submit_packet(DXCA_CMD_EFX_SLOT_SET, 0u, &slot, sizeof(slot), 1, nullptr);
}

void DxcaDirectSound::commitEax45SlotToUnix(uint32_t slotIdx) {
  if (slotIdx >= 4u) {
    return;
  }
  const DxcaRuntimeConfig* cfg = winedxca_get_config();
  if (cfg && cfg->eaxEnabled == 0u) {
    return;
  }
  const auto& st = eax45Slots_[slotIdx];
  const uint32_t effId = kEaxEffectId + slotIdx;
  const uint32_t auxSlot = kEaxAuxSlotId + slotIdx;
  const uint32_t effType = mapEaxEffectGuid(st.guidLoadEffect);
  DxcaCmdEfxEffectPayload eff{};
  if (effType == DXCA_EFX_EFFECT_EAXREVERB || effType == DXCA_EFX_EFFECT_REVERB) {
    const auto ir = dxca::efx_ir::lowerEax30ReverbIr(
        st.reverb.lRoom, st.reverb.lRoomHF, st.reverb.lRoomLF,
        st.reverb.lReflections, st.reverb.lReverb,
        static_cast<int32_t>(dxca::efx_ir::quantizeFiniteI64(st.reverb.flAirAbsorptionHF, 1.0, -5)),
        dxca::efx_ir::quantizeFiniteI64(st.reverb.flEnvironmentSize, 1000.0, 7500),
        dxca::efx_ir::quantizeFiniteI64(st.reverb.flEnvironmentDiffusion, 1000.0, 1000),
        dxca::efx_ir::quantizeFiniteI64(st.reverb.flDecayTime, 1000.0, 1490),
        dxca::efx_ir::quantizeFiniteI64(st.reverb.flDecayHFRatio, 1000.0, 830),
        dxca::efx_ir::quantizeFiniteI64(st.reverb.flDecayLFRatio, 1000.0, 1000),
        dxca::efx_ir::quantizeFiniteI64(st.reverb.flReflectionsDelay, 1.0e6, 7000),
        dxca::efx_ir::quantizeFiniteI64(st.reverb.flReverbDelay, 1.0e6, 11000),
        dxca::efx_ir::quantizeFiniteI64(st.reverb.flEchoDepth, 1000.0, 0),
        dxca::efx_ir::quantizeFiniteI64(st.reverb.flModulationDepth, 1000.0, 0),
        dxca::efx_ir::quantizeFiniteI64(st.reverb.flRoomRolloffFactor, 1000.0, 0),
        st.reverb.ulFlags);
    eff = dxca::efx_ir::packReverbPayload(effId, effType, ir);
  } else {
    eff.effectId = effId;
    eff.effectType = effType;
    const auto readFxF32 = [&st](size_t idx, float def) noexcept -> float {
      float v = 0.0f;
      std::memcpy(&v, &st.fxRawWords[idx], sizeof(float));
      return std::isfinite(v) ? v : def;
    };
    const auto readFxI32 = [&st](size_t idx) noexcept -> int32_t {
      int32_t v = 0;
      std::memcpy(&v, &st.fxRawWords[idx], sizeof(int32_t));
      return v;
    };
    const auto readFxU32 = [&st](size_t idx) noexcept -> uint32_t {
      return st.fxRawWords[idx];
    };
    switch (effType) {
      case DXCA_EFX_EFFECT_ECHO: {
        // EAX Echo: [0]=flDelay, [1]=flLRDelay, [2]=flDamping, [3]=flFeedback, [4]=flSpread
        const auto ir = dxca::efx_ir::sanitizeEchoIr(
            dxca::efx_ir::quantizeFiniteI64(readFxF32(0u, 0.1f), 1.0e6, 100000),
            dxca::efx_ir::quantizeFiniteI64(readFxF32(1u, 0.1f), 1.0e6, 100000),
            dxca::efx_ir::quantizeFiniteI64(readFxF32(2u, 0.5f), 1000.0, 500),
            dxca::efx_ir::quantizeFiniteI64(readFxF32(3u, 0.5f), 1000.0, 500),
            dxca::efx_ir::quantizeFiniteI64(readFxF32(4u, -1.0f), 1000.0, -1000),
            1000);
        eff = dxca::efx_ir::packEchoPayload(effId, ir);
        break;
      }
      case DXCA_EFX_EFFECT_CHORUS:
      case DXCA_EFX_EFFECT_FLANGER: {
        // EAX Chorus/Flanger: [0]=ulWaveform(u32), [1]=lPhase(i32), [2]=flRate, [3]=flDepth, [4]=flFeedback, [5]=flDelay
        const bool isFlanger = (effType == DXCA_EFX_EFFECT_FLANGER);
        const auto ir = dxca::efx_ir::sanitizeModIr(
            isFlanger,
            (readFxU32(0u) != 0u) ? 1u : 0u,
            readFxI32(1u),
            dxca::efx_ir::quantizeFiniteI64(readFxF32(2u, isFlanger ? 0.27f : 1.1f), 1000.0, isFlanger ? 270 : 1100),
            dxca::efx_ir::quantizeFiniteI64(readFxF32(3u, isFlanger ? 1.0f : 0.1f), 1000.0, isFlanger ? 1000 : 100),
            dxca::efx_ir::quantizeFiniteI64(readFxF32(4u, 0.0f), 1000.0, 0),
            dxca::efx_ir::quantizeFiniteI64(readFxF32(5u, isFlanger ? 0.002f : 0.016f), 1.0e6, isFlanger ? 2000 : 16000),
            1000);
        eff = dxca::efx_ir::packModPayload(effId, isFlanger, ir);
        break;
      }
      case DXCA_EFX_EFFECT_DISTORTION: {
        // EAX Distortion: [0]=flEdge, [1]=lGain(i32 mB), [2]=flLowPassCutOff, [3]=flEQCenter, [4]=flEQBandWidth
        const uint32_t gainMilli = dxca::efx_ir::mbToGainMilli(readFxI32(1u), 1000u);
        const auto ir = dxca::efx_ir::sanitizeDistortionIr(
            dxca::efx_ir::quantizeFiniteI64(readFxF32(0u, 0.2f), 1000.0, 200),
            static_cast<int64_t>(gainMilli),
            dxca::efx_ir::quantizeFiniteI64(readFxF32(2u, 8000.0f), 1.0, 8000),
            dxca::efx_ir::quantizeFiniteI64(readFxF32(3u, 3600.0f), 1.0, 3600),
            dxca::efx_ir::quantizeFiniteI64(readFxF32(4u, 3600.0f), 1.0, 3600));
        eff = dxca::efx_ir::packDistortionPayload(effId, ir);
        break;
      }
      case DXCA_EFX_EFFECT_EQUALIZER: {
        // EAX Equalizer: [0]=lLowGain(mB), [1]=flLowCutOff, [2]=lMid1Gain(mB), [3]=flMid1Center,
        //   [4]=flMid1Width, [5]=lMid2Gain(mB), [6]=flMid2Center, [7]=flMid2Width, [8]=lHighGain(mB), [9]=flHighCutOff
        const auto ir = dxca::efx_ir::lowerEaxEqualizerIr(
            readFxI32(0u),
            dxca::efx_ir::quantizeFiniteI64(readFxF32(1u, 200.0f), 1.0, 200),
            readFxI32(2u),
            dxca::efx_ir::quantizeFiniteI64(readFxF32(3u, 500.0f), 1.0, 500),
            dxca::efx_ir::quantizeFiniteI64(readFxF32(4u, 1.0f), 1000.0, 1000),
            readFxI32(5u),
            dxca::efx_ir::quantizeFiniteI64(readFxF32(6u, 3000.0f), 1.0, 3000),
            dxca::efx_ir::quantizeFiniteI64(readFxF32(7u, 1.0f), 1000.0, 1000),
            readFxI32(8u),
            dxca::efx_ir::quantizeFiniteI64(readFxF32(9u, 6000.0f), 1.0, 6000));
        eff = dxca::efx_ir::packEqualizerPayload(effId, ir);
        break;
      }
      case DXCA_EFX_EFFECT_COMPRESSOR: {
        const auto ir = dxca::efx_ir::sanitizeCompressorIr(
            (readFxU32(0u) != 0u) ? 1u : 0u, 10000, 200000, -1200, 300, 1000);
        eff = dxca::efx_ir::packCompressorPayload(effId, ir);
        break;
      }
      case DXCA_EFX_EFFECT_AUTOWAH: {
        // EAX AutoWah: [0]=flAttackTime, [1]=flReleaseTime, [2]=lResonance(mB in [200, 6000]), [3]=lPeakLevel(mB)
        const auto ir = dxca::efx_ir::lowerEaxAutoWahIr(
            dxca::efx_ir::quantizeFiniteI64(readFxF32(0u, 0.06f), 1.0e6, 60000),
            dxca::efx_ir::quantizeFiniteI64(readFxF32(1u, 0.06f), 1.0e6, 60000),
            readFxI32(2u), readFxI32(3u));
        eff = dxca::efx_ir::packAutoWahPayload(effId, ir);
        break;
      }
      case DXCA_EFX_EFFECT_RING_MODULATOR: {
        // EAX RingMod: [0]=flFrequency, [1]=flHighPassCutOff, [2]=ulWaveform(u32)
        const auto ir = dxca::efx_ir::lowerEaxRingModIr(
            dxca::efx_ir::quantizeFiniteI64(readFxF32(0u, 440.0f), 1000.0, 440000),
            dxca::efx_ir::quantizeFiniteI64(readFxF32(1u, 800.0f), 1.0, 800),
            readFxU32(2u));
        eff = dxca::efx_ir::packRingModPayload(effId, ir);
        break;
      }
      case DXCA_EFX_EFFECT_FREQUENCY_SHIFTER: {
        const auto ir = dxca::efx_ir::lowerEaxFreqShifterIr(
            dxca::efx_ir::quantizeFiniteI64(readFxF32(0u, 0.0f), 1000.0, 0),
            readFxU32(1u), readFxU32(2u));
        eff = dxca::efx_ir::packFreqShifterPayload(effId, ir);
        break;
      }
      case DXCA_EFX_EFFECT_VOCAL_MORPHER: {
        const auto ir = dxca::efx_ir::sanitizeVocalMorphIr(
            readFxU32(0u), readFxU32(2u), readFxU32(4u),
            dxca::efx_ir::quantizeFiniteI64(readFxF32(5u, 1.41f), 1000.0, 1410));
        eff = dxca::efx_ir::packVocalMorphPayload(effId, ir);
        break;
      }
      case DXCA_EFX_EFFECT_PITCH_SHIFTER: {
        const auto ir = dxca::efx_ir::sanitizePitchShiftIr(readFxI32(0u), readFxI32(1u));
        eff = dxca::efx_ir::packPitchShiftPayload(effId, ir);
        break;
      }
      default:
        eff.gain = 0.5f;
        break;
    }
  }
  DxcaBatchGuard batch;
  winedxca_submit_packet(DXCA_CMD_EFX_EFFECT_SET, 0u, &eff, sizeof(eff), 1, nullptr);

  DxcaCmdEfxSlotPayload slot{};
  slot.slotId = auxSlot;
  slot.effectId = (effType == DXCA_EFX_EFFECT_NULL) ? 0u : effId;
  slot.gain =
      static_cast<float>(dxca::efx_ir::computeEax45SlotGainMilli(st.lVolume, st.lOcclusion)) * 0.001f;
  slot.auxSendAuto = (st.ulFlags & 1u) ? 1u : 0u;
  winedxca_submit_packet(DXCA_CMD_EFX_SLOT_SET, 0u, &slot, sizeof(slot), 1, nullptr);
}

void DxcaDirectSound::commitAllDeferred3D() {
  DxcaBatchGuard batch;
  bool pubEax10 = false;
  bool pubEax20 = false;
  bool pubEax30 = false;
  bool pubEax45Slot[4] = {false, false, false, false};

  std::vector<DxcaDirectSoundBuffer*> snapshot;
  {
    dxca::protocol::ScopedHierarchicalCs devLock(&cs_, dxca::protocol::LockLevel::Lifecycle);
    if (const auto tr = dxca::efx_ir::stepEaxDeferred(listenerDirty_, "Commit"); tr.publishesLive) {
      listenerCommitted_ = listenerDeferred_;
      listenerDirty_ = tr.nextDirty;
    }
    if (const auto tr = dxca::efx_ir::stepEaxDeferred(eax10Dirty_, "Commit"); tr.publishesLive) {
      eax10Committed_ = eax10Deferred_;
      eax10Dirty_ = tr.nextDirty;
      pubEax10 = true;
    }
    if (const auto tr = dxca::efx_ir::stepEaxDeferred(eax20Dirty_, "Commit"); tr.publishesLive) {
      eaxCommitted_ = eaxDeferred_;
      eax20Dirty_ = tr.nextDirty;
      pubEax20 = true;
    }
    if (const auto tr = dxca::efx_ir::stepEaxDeferred(eax30Dirty_, "Commit"); tr.publishesLive) {
      eax30Committed_ = eax30Deferred_;
      eax30Dirty_ = tr.nextDirty;
      pubEax30 = true;
    }
    if (const auto tr = dxca::efx_ir::stepEaxDeferred(eax45ContextDirty_, "Commit");
        tr.publishesLive) {
      eax45Context_ = eax45ContextDeferred_;
      eax45ContextDirty_ = tr.nextDirty;
    }
    for (uint32_t s = 0u; s < 4u; ++s) {
      if (const auto tr = dxca::efx_ir::stepEaxDeferred(eax45SlotDirty_[s], "Commit");
          tr.publishesLive) {
        eax45Slots_[s] = eax45SlotsDeferred_[s];
        eax45SlotDirty_[s] = tr.nextDirty;
        pubEax45Slot[s] = true;
      }
    }
    snapshot.reserve(buffers_.size());
    for (auto* b : buffers_) {
      if (b && b->tryAddRefInternal()) {
        snapshot.push_back(b);
      }
    }
  }

  pushListenerToUnix();
  if (pubEax10) commitEax10ToUnix();
  if (pubEax20) commitEaxListenerToUnix();
  if (pubEax30) commitEax30ToUnix();
  for (uint32_t s = 0u; s < 4u; ++s) {
    if (pubEax45Slot[s]) commitEax45SlotToUnix(s);
  }

  for (auto* b : snapshot) {
    b->flushDeferred3D();
    b->releaseInternal();
  }
}

void DxcaDirectSound::refresh3DBuffers() {
  std::vector<DxcaDirectSoundBuffer*> snapshot;
  {
    dxca::protocol::ScopedHierarchicalCs devLock(&cs_, dxca::protocol::LockLevel::Lifecycle);
    snapshot.reserve(buffers_.size());
    for (auto* b : buffers_) {
      if (b && !b->isPrimary_ && (b->flags_ & DSBCAPS_CTRL3D) != 0u && b->tryAddRefInternal()) {
        snapshot.push_back(b);
      }
    }
  }

  // Strict lock hierarchy: pushVoiceParams() acquires device_->cs_ (Lifecycle) then b->cs_ (Voice).
  for (auto* b : snapshot) {
    b->pushVoiceParams();
    b->releaseInternal();
  }
}

HRESULT WINAPI DxcaDirectSound::CreateSoundBuffer(LPCDSBUFFERDESC lpcDSBufferDesc,
                                                  LPLPDIRECTSOUNDBUFFER lplpDirectSoundBuffer,
                                                  IUnknown* pUnkOuter) {
  if (pUnkOuter != nullptr) {
    return DSERR_NOAGGREGATION;
  }
  if (!initialized_) {
    return DSERR_UNINITIALIZED;
  }
  if (!lpcDSBufferDesc || !lplpDirectSoundBuffer) {
    return DSERR_INVALIDPARAM;
  }
  *lplpDirectSoundBuffer = nullptr;
  if (!dxca::dsound::validateDsVersionedStructSize(
          lpcDSBufferDesc->dwSize, static_cast<uint32_t>(sizeof(DSBUFFERDESC1)),
          static_cast<uint32_t>(sizeof(DSBUFFERDESC)))) {
    return DSERR_INVALIDPARAM;
  }

  const bool isPrimary = (lpcDSBufferDesc->dwFlags & DSBCAPS_PRIMARYBUFFER) != 0u;
  if (isPrimary) {
    if (lpcDSBufferDesc->dwBufferBytes != 0u || lpcDSBufferDesc->lpwfxFormat != nullptr ||
        dxca::dsound::validateDsBufferDescFlags(isDs8_, true, lpcDSBufferDesc->dwFlags, 0u, 0u,
                                                0u) != 0u) {
      return DSERR_INVALIDPARAM;
    }
    // Windows DirectSound maintains a single primary buffer per IDirectSound device.
    {
      dxca::protocol::ScopedHierarchicalCs devLock(&cs_, dxca::protocol::LockLevel::Lifecycle);
      if (primaryBuffer_ && primaryBuffer_->tryAddRefPrimaryExternal()) {
        DxcaDirectSoundBuffer* existing = primaryBuffer_;
        {
          dxca::protocol::ScopedHierarchicalCs bufLock(&existing->cs_,
                                                       dxca::protocol::LockLevel::Voice);
          existing->flags_ |= lpcDSBufferDesc->dwFlags;
        }
        *lplpDirectSoundBuffer = static_cast<IDirectSoundBuffer*>(
            reinterpret_cast<IDirectSoundBuffer*>(existing));
        return DS_OK;
      }
    }

    auto* buf = new (std::nothrow)
        DxcaDirectSoundBuffer(this, true, lpcDSBufferDesc->dwFlags, nullptr, 0u);
    if (!buf) {
      return DSERR_OUTOFMEMORY;
    }
    {
      dxca::protocol::ScopedHierarchicalCs devLock(&cs_, dxca::protocol::LockLevel::Lifecycle);
      if (primaryBuffer_ && primaryBuffer_->tryAddRefPrimaryExternal()) {
        DxcaDirectSoundBuffer* existing = primaryBuffer_;
        {
          dxca::protocol::ScopedHierarchicalCs bufLock(&existing->cs_,
                                                       dxca::protocol::LockLevel::Voice);
          existing->flags_ |= lpcDSBufferDesc->dwFlags;
        }
        devLock.unlock();
        delete buf;
        *lplpDirectSoundBuffer = static_cast<IDirectSoundBuffer*>(
            reinterpret_cast<IDirectSoundBuffer*>(existing));
        return DS_OK;
      }
      buffers_.push_back(buf);
      primaryBuffer_ = buf;
    }
    *lplpDirectSoundBuffer = static_cast<IDirectSoundBuffer*>(
        reinterpret_cast<IDirectSoundBuffer*>(buf));
    return DS_OK;
  }

  // DirectSound 8 rejects CTRL3D | CTRLPAN together; DirectSound 7
  // (DirectSoundCreate / CLSID_DirectSound, e.g. 3DMark2001SE sndmfc.dll) allows it.
  if (!dxca::dsound::validateDsSecondaryFlags(isDs8_, lpcDSBufferDesc->dwFlags)) {
    return DSERR_INVALIDPARAM;
  }

  if (!lpcDSBufferDesc->lpwfxFormat) {
    return DSERR_INVALIDPARAM;
  }
  WAVEFORMATEXTENSIBLE ext{};
  uint32_t dxcaFmt = 0u;
  if (!isValidWaveFormat(lpcDSBufferDesc->lpwfxFormat, &ext, &dxcaFmt)) {
    return DSERR_BADFORMAT;
  }
  const uint32_t descVerdict = dxca::dsound::validateDsBufferDescFlags(
      isDs8_, false, lpcDSBufferDesc->dwFlags, lpcDSBufferDesc->dwBufferBytes,
      ext.Format.nBlockAlign, ext.Format.nAvgBytesPerSec);
  if (descVerdict == 2u) {
    return DSERR_BUFFERTOOSMALL;
  }
  if (descVerdict != 0u) {
    return DSERR_INVALIDPARAM;
  }

  const uint32_t bufId = gState.allocBuffer();
  const uint32_t voiceId = gState.allocVoice();
  if (bufId == 0u || voiceId == 0u) {
    if (bufId != 0u) {
      gState.freeBuffer(bufId);
    }
    if (voiceId != 0u) {
      gState.freeVoice(voiceId);
    }
    return DSERR_OUTOFMEMORY;
  }

  auto* slab = new (std::nothrow) DsBufferSlab();
  if (!slab) {
    gState.freeBuffer(bufId);
    gState.freeVoice(voiceId);
    return DSERR_OUTOFMEMORY;
  }
  slab->bufferId = bufId;
  slab->fmt = ext;
  slab->dxcaFormat = dxcaFmt;
  slab->byteSize = lpcDSBufferDesc->dwBufferBytes;
  slab->bytesPerFrame = ext.Format.nBlockAlign;
  slab->pcmBytes.assign(slab->byteSize, ext.Format.wBitsPerSample == 8u ? 128u : 0u);

  auto* buf = new (std::nothrow)
      DxcaDirectSoundBuffer(this, false, lpcDSBufferDesc->dwFlags, slab, voiceId);
  if (!buf) {
    slab->release();
    gState.freeVoice(voiceId);
    return DSERR_OUTOFMEMORY;
  }

  {
    dxca::protocol::ScopedHierarchicalCs slabLock(&slab->cs, dxca::protocol::LockLevel::Xapo);
    buf->uploadFullSlabLocked();
  }

  winedxca_submit_packet(DXCA_CMD_VOICE_CREATE, voiceId, nullptr, 0u, 1, &buf->lastLifecycleSeq_);
  buf->bindSlabToVoice();
  buf->pushVoiceParams();
  registerBuffer(buf);

  *lplpDirectSoundBuffer = static_cast<IDirectSoundBuffer*>(
      reinterpret_cast<IDirectSoundBuffer*>(buf));
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSound::DuplicateSoundBuffer(LPDIRECTSOUNDBUFFER lpDsbOriginal,
                                                     LPLPDIRECTSOUNDBUFFER lplpDsbDuplicate) {
  if (!initialized_) {
    return DSERR_UNINITIALIZED;
  }
  if (!lpDsbOriginal || !lplpDsbDuplicate) {
    return DSERR_INVALIDPARAM;
  }
  *lplpDsbDuplicate = nullptr;

  // Verify lpDsbOriginal belongs to this DirectSound device before dereferencing.
  DxcaDirectSoundBuffer* orig = nullptr;
  {
    dxca::protocol::ScopedHierarchicalCs devLock(&cs_, dxca::protocol::LockLevel::Lifecycle);
    for (DxcaDirectSoundBuffer* b : buffers_) {
      if (reinterpret_cast<IDirectSoundBuffer*>(b) == lpDsbOriginal) {
        if (b->tryAddRefInternal()) {
          orig = b;
        }
        break;
      }
    }
  }
  const uint32_t dupV = dxca::dsound::validateDsDuplicateBuffer(
      initialized_, orig != nullptr, orig ? orig->isPrimary_ : false,
      orig && orig->slab_ != nullptr, orig ? orig->flags_ : 0u);
  if (dupV != 0u) {
    if (orig) orig->releaseInternal();
    if (dupV == 1u) return DSERR_UNINITIALIZED;
    if (dupV == 3u) return DSERR_INVALIDCALL;
    return DSERR_INVALIDPARAM;
  }
  const uint32_t newVoiceId = gState.allocVoice();
  if (newVoiceId == 0u) {
    orig->releaseInternal();
    return DSERR_OUTOFMEMORY;
  }

  orig->slab_->addRef();
  auto* dup = new (std::nothrow)
      DxcaDirectSoundBuffer(this, false, orig->flags_, orig->slab_, newVoiceId);
  if (!dup) {
    orig->slab_->release();
    gState.freeVoice(newVoiceId);
    orig->releaseInternal();
    return DSERR_OUTOFMEMORY;
  }
  {
    dxca::protocol::ScopedHierarchicalCs origLock(&orig->cs_, dxca::protocol::LockLevel::Voice);
    dup->copyPlayStateFrom(*orig);
  }
  orig->releaseInternal();
  winedxca_submit_packet(DXCA_CMD_VOICE_CREATE, newVoiceId, nullptr, 0u, 1,
                         &dup->lastLifecycleSeq_);
  dup->bindSlabToVoice();
  dup->pushVoiceParams();
  registerBuffer(dup);

  *lplpDsbDuplicate = static_cast<IDirectSoundBuffer*>(
      reinterpret_cast<IDirectSoundBuffer*>(dup));
  return DS_OK;
}

DxcaDirectSoundBuffer::DxcaDirectSoundBuffer(DxcaDirectSound* device,
                                             bool isPrimary,
                                             DWORD flags,
                                             DsBufferSlab* slab,
                                             uint32_t voiceId)
    : device_(device), isPrimary_(isPrimary), flags_(flags), slab_(slab), voiceId_(voiceId) {
  InitializeCriticalSection(&refCs_);
  InitializeCriticalSection(&cs_);
  gState.addObjCount();
  if (device_) {
    device_->AddRef();
  }
  if (slab_) {
    frequency_ = slab_->fmt.Format.nSamplesPerSec;
  }
  primaryFmt_.Format.wFormatTag = WAVE_FORMAT_PCM;
  primaryFmt_.Format.nChannels = 2u;
  primaryFmt_.Format.nSamplesPerSec = 44100u;
  primaryFmt_.Format.wBitsPerSample = 16u;
  primaryFmt_.Format.nBlockAlign = 4u;
  primaryFmt_.Format.nAvgBytesPerSec = 44100u * 4u;

  ds3dCommitted_.dwSize = sizeof(DS3DBUFFER);
  ds3dCommitted_.dwInsideConeAngle = DS3D_DEFAULTCONEANGLE;
  ds3dCommitted_.dwOutsideConeAngle = DS3D_DEFAULTCONEANGLE;
  ds3dCommitted_.vConeOrientation = {0.0f, 0.0f, 1.0f};
  ds3dCommitted_.lConeOutsideVolume = DS3D_DEFAULTCONEOUTSIDEVOLUME;
  ds3dCommitted_.flMinDistance = DS3D_DEFAULTMINDISTANCE;
  ds3dCommitted_.flMaxDistance = DS3D_DEFAULTMAXDISTANCE;
  ds3dCommitted_.dwMode = (flags_ & DSBCAPS_CTRL3D) ? DS3DMODE_NORMAL : DS3DMODE_DISABLE;
  ds3dDeferred_ = ds3dCommitted_;
}

DxcaDirectSoundBuffer::~DxcaDirectSoundBuffer() {
  clearFxChain();
  if (device_) {
    device_->unregisterBuffer(this);
  }
  if (voiceId_ != 0u) {
    winedxca_submit_packet(DXCA_CMD_VOICE_DELETE, voiceId_, nullptr, 0u, 1, nullptr);
    gState.freeVoice(voiceId_);
  }
  if (slab_) {
    slab_->release();
    slab_ = nullptr;
  }
  DeleteCriticalSection(&cs_);
  DeleteCriticalSection(&refCs_);
  if (device_) {
    device_->Release();
    device_ = nullptr;
  }
  gState.decObjCount();
}

HRESULT WINAPI DxcaDirectSoundBuffer::QueryInterface(REFIID riid, void** ppv) {
  if (!ppv) {
    return E_POINTER;
  }
  const bool isDs8 = device_ ? device_->isDs8_ : true;
  if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IDirectSoundBuffer)) {
    *ppv = static_cast<IDirectSoundBuffer8*>(this);
    addRefInterface(refBuf_);
    return S_OK;
  }
  if (IsEqualGUID(riid, IID_IDirectSoundBuffer8) &&
      dxca::dsound::resolveDsBufferQi(isDs8, isPrimary_, flags_, 1u)) {
    *ppv = static_cast<IDirectSoundBuffer8*>(this);
    addRefInterface(refBuf_);
    return S_OK;
  }
  if (IsEqualGUID(riid, IID_IDirectSound3DListener) &&
      dxca::dsound::resolveDsBufferQi(isDs8, isPrimary_, flags_, 2u)) {
    *ppv = &listenerTearoff_;
    addRefInterface(refListener_);
    return S_OK;
  }
  if (IsEqualGUID(riid, IID_IDirectSound3DBuffer) &&
      dxca::dsound::resolveDsBufferQi(isDs8, isPrimary_, flags_, 3u)) {
    *ppv = &buffer3dTearoff_;
    addRefInterface(ref3d_);
    return S_OK;
  }
  if (IsEqualGUID(riid, IID_IDirectSoundNotify) &&
      dxca::dsound::resolveDsBufferQi(isDs8, isPrimary_, flags_, 4u)) {
    *ppv = &notifyTearoff_;
    addRefInterface(refNotify_);
    return S_OK;
  }
  if (IsEqualGUID(riid, IID_IKsPropertySet) &&
      dxca::dsound::resolveDsBufferQi(isDs8, isPrimary_, flags_, 5u)) {
    *ppv = &ksTearoff_;
    addRefInterface(refKs_);
    return S_OK;
  }
  *ppv = nullptr;
  return E_NOINTERFACE;
}

ULONG DxcaDirectSoundBuffer::addRefInterface(uint32_t& ifaceRef) noexcept {
  dxca::protocol::ScopedHierarchicalCs refLock(&refCs_, dxca::protocol::LockLevel::Xapo);
  ++ifaceRef;
  ++refTotal_;
  return static_cast<ULONG>(ifaceRef);
}

ULONG DxcaDirectSoundBuffer::releaseInterface(uint32_t& ifaceRef) {
  ULONG res = 0u;
  bool destroy = false;
  {
    dxca::protocol::ScopedHierarchicalCs refLock(&refCs_, dxca::protocol::LockLevel::Xapo);
    const auto step = dxca::dsound::stepDsoundIfaceRelease(ifaceRef, refTotal_);
    ifaceRef = static_cast<uint32_t>(step.nextIfaceRef);
    refTotal_ = static_cast<uint32_t>(step.nextTotalRef);
    res = static_cast<ULONG>(step.nextIfaceRef);
    destroy = step.shouldDestroy;
  }
  if (destroy) {
    if (device_) {
      device_->unregisterBuffer(this);
    }
    delete this;
  }
  return res;
}

ULONG WINAPI DxcaDirectSoundBuffer::AddRef() {
  return addRefInterface(refBuf_);
}

ULONG WINAPI DxcaDirectSoundBuffer::Release() {
  return releaseInterface(refBuf_);
}

bool DxcaDirectSoundBuffer::tryAddRefInternal() noexcept {
  dxca::protocol::ScopedHierarchicalCs refLock(&refCs_, dxca::protocol::LockLevel::Xapo);
  const auto st = dxca::dsound::stepDsoundTryAddRef(refBuf_, refTotal_, false);
  refBuf_ = static_cast<uint32_t>(st.nextIfaceRef);
  refTotal_ = static_cast<uint32_t>(st.nextTotalRef);
  return st.ok;
}

bool DxcaDirectSoundBuffer::tryAddRefPrimaryExternal() noexcept {
  dxca::protocol::ScopedHierarchicalCs refLock(&refCs_, dxca::protocol::LockLevel::Xapo);
  const auto st = dxca::dsound::stepDsoundTryAddRef(refBuf_, refTotal_, true);
  refBuf_ = static_cast<uint32_t>(st.nextIfaceRef);
  refTotal_ = static_cast<uint32_t>(st.nextTotalRef);
  return st.ok;
}

void DxcaDirectSoundBuffer::releaseInternal() {
  bool destroy = false;
  {
    dxca::protocol::ScopedHierarchicalCs refLock(&refCs_, dxca::protocol::LockLevel::Xapo);
    const auto st = dxca::dsound::stepDsoundInternalRelease(refTotal_);
    refTotal_ = static_cast<uint32_t>(st.nextTotalRef);
    destroy = st.shouldDestroy;
  }
  if (destroy) {
    if (device_) {
      device_->unregisterBuffer(this);
    }
    delete this;
  }
}

bool DxcaDirectSoundBuffer::uploadFullSlabLocked() {
  if (!slab_) {
    return false;
  }
  if (slab_->byteSize <= kMaxInlinePoolUpload) {
    uint32_t poolOff = 0u;
    if (stagePoolSlice(slab_->pcmBytes.data(), slab_->byteSize, &poolOff)) {
      DxcaCmdBufferDataPayload p{};
      p.bufferId = slab_->bufferId;
      p.format = slab_->dxcaFormat;
      p.sampleRate = slab_->fmt.Format.nSamplesPerSec;
      p.poolOffset = poolOff;
      p.byteLength = slab_->byteSize;
      if (winedxca_submit_packet(DXCA_CMD_BUFFER_DATA, 0u, &p, sizeof(p), 1, nullptr)) {
        slab_->uploadedOnce = true;
        return true;
      }
    }
  }
  if (winedxca_upload_buffer_sync(slab_->bufferId, slab_->dxcaFormat,
                                  slab_->fmt.Format.nSamplesPerSec, slab_->pcmBytes.data(),
                                  slab_->byteSize)) {
    slab_->uploadedOnce = true;
    return true;
  }
  return false;
}

bool DxcaDirectSoundBuffer::patchSlabSliceLocked(uint32_t dstOff, uint32_t bytes) {
  if (!slab_) {
    return false;
  }
  const uint32_t mode = dxca::dsound::planSlabUpload(slab_->uploadedOnce, dstOff, bytes,
                                                     slab_->byteSize, kMaxInlinePoolUpload);
  if (mode == 0u) {
    return false;
  }
  if (mode == 2u) {
    return uploadFullSlabLocked();
  }
  uint32_t poolOff = 0u;
  if (!stagePoolSlice(slab_->pcmBytes.data() + dstOff, bytes, &poolOff)) {
    return uploadFullSlabLocked();
  }
  DxcaCmdBufferPatchPayload patch{};
  patch.bufferId = slab_->bufferId;
  patch.format = slab_->dxcaFormat;
  patch.sampleRate = slab_->fmt.Format.nSamplesPerSec;
  patch.poolOffset = poolOff;
  patch.dstByteOffset = dstOff;
  patch.byteLength = bytes;
  return winedxca_submit_packet(DXCA_CMD_BUFFER_PATCH, 0u, &patch, sizeof(patch), 1, nullptr) != 0;
}

void DxcaDirectSoundBuffer::bindSlabToVoice() {
  if (!slab_ || voiceId_ == 0u) {
    return;
  }
  DxcaCmdVoiceBufferPayload vb{slab_->bufferId, 0u};
  winedxca_submit_packet(DXCA_CMD_VOICE_SET_BUFFER, voiceId_, &vb, sizeof(vb), 1,
                         &lastLifecycleSeq_);
}

void DxcaDirectSoundBuffer::copyPlayStateFrom(const DxcaDirectSoundBuffer& src) {
  volumeMb_ = src.volumeMb_;
  panMb_ = src.panMb_;
  frequency_ = src.frequency_;
  ds3dCommitted_ = src.ds3dCommitted_;
  ds3dDeferred_ = src.ds3dCommitted_;
  ds3dDirty_ = false;
  eaxBufCommitted_ = src.eaxBufCommitted_;
  eaxBufDeferred_ = src.eaxBufCommitted_;
  eaxBufDirty_ = false;
  eax30BufCommitted_ = src.eax30BufCommitted_;
  eax30BufDeferred_ = src.eax30BufCommitted_;
  eax30BufDirty_ = false;
  eax45Source_ = src.eax45Source_;
  eax45SourceDeferred_ = src.eax45Source_;
  eax45SourceDirty_ = false;
  activeEaxVersion_ = src.activeEaxVersion_;
  eax10ReverbMix_ = src.eax10ReverbMix_;
  voiceManagerMode_ = src.voiceManagerMode_;
  voiceManagerPriority_ = src.voiceManagerPriority_;
}

bool DxcaDirectSoundBuffer::pushVoiceParams() {
  if (isPrimary_ || voiceId_ == 0u || !slab_) {
    return false;
  }
  // Lock hierarchy (LockHierarchy.tla): acquire device_->cs_ (Lifecycle) before buf->cs_ (Voice).
  LONG primaryPanMb = 0;
  D3DVECTOR listenerPos{0.0f, 0.0f, 0.0f};
  float listenerRolloff = 1.0f;
  float listenerDoppler = 1.0f;
  uint32_t eax45MaxSends = 4u;
  uint32_t primaryFxSlotIdx = 0u;
  if (device_) {
    dxca::protocol::ScopedHierarchicalCs devLock(&device_->cs_,
                                                 dxca::protocol::LockLevel::Lifecycle);
    if (device_->primaryBuffer_) {
      dxca::protocol::ScopedHierarchicalCs priLock(&device_->primaryBuffer_->cs_,
                                                   dxca::protocol::LockLevel::Voice);
      primaryPanMb = device_->primaryBuffer_->panMb_;
    }
    listenerPos = device_->listenerCommitted_.vPosition;
    listenerRolloff = device_->listenerCommitted_.flRolloffFactor;
    listenerDoppler = device_->listenerCommitted_.flDopplerFactor;
    eax45MaxSends = dxca::dsound::clampEax45MaxSends(device_->eax45Context_.ulMaxActiveSends);
    primaryFxSlotIdx = resolvePrimaryFxSlotIdx(device_->eax45Context_.guidPrimaryFXSlotID);
  }
  dxca::protocol::ScopedHierarchicalCs voiceLock(&cs_, dxca::protocol::LockLevel::Voice);
  DxcaCmdVoiceParamsPayload vp{};
  const auto eaxSrcMb = dxca::efx_ir::selectActiveEaxSourceMb(
      activeEaxVersion_,
      eaxBufCommitted_.lDirect, eaxBufCommitted_.lOcclusion, eaxBufCommitted_.lObstruction,
      eax30BufCommitted_.lDirect, eax30BufCommitted_.lOcclusion, eax30BufCommitted_.lObstruction,
      eax45Source_.base.lDirect, eax45Source_.base.lOcclusion, eax45Source_.base.lObstruction);
  int32_t srcDirectHf = 0;
  int32_t srcRoom = 0;
  int32_t srcRoomHf = 0;
  int32_t srcExclusion = 0;
  int64_t srcObsLfRatio = 0;
  int64_t srcOccLfRatio = 250;
  int64_t srcExclLfRatio = 1000;
  int64_t srcOccDirRatio = 1000;
  int64_t srcOccRoomRatio = 1500;
  int32_t srcOutsideVolHf = 0;
  int64_t srcAirAbs = 1000;
  int64_t srcRoomRolloff = 0;
  int64_t srcRolloff = 0;
  int64_t srcDoppler = 0;
  if (activeEaxVersion_ == 4u) {
    srcDirectHf = eax45Source_.base.lDirectHF;
    srcRoom = eax45Source_.base.lRoom;
    srcRoomHf = eax45Source_.base.lRoomHF;
    srcExclusion = eax45Source_.base.lExclusion;
    srcObsLfRatio = dxca::efx_ir::quantizeFiniteI64(eax45Source_.base.flObstructionLFRatio, 1000.0, 0);
    srcOccLfRatio = dxca::efx_ir::quantizeFiniteI64(eax45Source_.base.flOcclusionLFRatio, 1000.0, 250);
    srcExclLfRatio = dxca::efx_ir::quantizeFiniteI64(eax45Source_.base.flExclusionLFRatio, 1000.0, 1000);
    srcOccDirRatio = dxca::efx_ir::quantizeFiniteI64(eax45Source_.base.flOcclusionDirectRatio, 1000.0, 1000);
    srcOccRoomRatio = dxca::efx_ir::quantizeFiniteI64(eax45Source_.base.flOcclusionRoomRatio, 1000.0, 1500);
    srcOutsideVolHf = eax45Source_.base.lOutsideVolumeHF;
    srcAirAbs = dxca::efx_ir::quantizeFiniteI64(eax45Source_.base.flAirAbsorptionFactor, 1000.0, 1000);
    srcRoomRolloff = dxca::efx_ir::quantizeFiniteI64(eax45Source_.base.flRoomRolloffFactor, 1000.0, 0);
    srcRolloff = dxca::efx_ir::quantizeFiniteI64(eax45Source_.base.flRolloffFactor, 1000.0, 0);
    srcDoppler = dxca::efx_ir::quantizeFiniteI64(eax45Source_.base.flDopplerFactor, 1000.0, 0);
  } else if (activeEaxVersion_ == 3u) {
    srcDirectHf = eax30BufCommitted_.lDirectHF;
    srcRoom = eax30BufCommitted_.lRoom;
    srcRoomHf = eax30BufCommitted_.lRoomHF;
    srcExclusion = eax30BufCommitted_.lExclusion;
    srcObsLfRatio = dxca::efx_ir::quantizeFiniteI64(eax30BufCommitted_.flObstructionLFRatio, 1000.0, 0);
    srcOccLfRatio = dxca::efx_ir::quantizeFiniteI64(eax30BufCommitted_.flOcclusionLFRatio, 1000.0, 250);
    srcExclLfRatio = dxca::efx_ir::quantizeFiniteI64(eax30BufCommitted_.flExclusionLFRatio, 1000.0, 1000);
    srcOccDirRatio = dxca::efx_ir::quantizeFiniteI64(eax30BufCommitted_.flOcclusionDirectRatio, 1000.0, 1000);
    srcOccRoomRatio = dxca::efx_ir::quantizeFiniteI64(eax30BufCommitted_.flOcclusionRoomRatio, 1000.0, 1500);
    srcOutsideVolHf = eax30BufCommitted_.lOutsideVolumeHF;
    srcAirAbs = dxca::efx_ir::quantizeFiniteI64(eax30BufCommitted_.flAirAbsorptionFactor, 1000.0, 1000);
    srcRoomRolloff = dxca::efx_ir::quantizeFiniteI64(eax30BufCommitted_.flRoomRolloffFactor, 1000.0, 0);
    srcRolloff = dxca::efx_ir::quantizeFiniteI64(eax30BufCommitted_.flRolloffFactor, 1000.0, 0);
    srcDoppler = dxca::efx_ir::quantizeFiniteI64(eax30BufCommitted_.flDopplerFactor, 1000.0, 0);
  } else if (activeEaxVersion_ == 2u) {
    srcDirectHf = eaxBufCommitted_.lDirectHF;
    srcRoom = eaxBufCommitted_.lRoom;
    srcRoomHf = eaxBufCommitted_.lRoomHF;
    srcObsLfRatio = dxca::efx_ir::quantizeFiniteI64(eaxBufCommitted_.flObstructionLFRatio, 1000.0, 0);
    srcOccLfRatio = dxca::efx_ir::quantizeFiniteI64(eaxBufCommitted_.flOcclusionLFRatio, 1000.0, 250);
    srcOccRoomRatio = dxca::efx_ir::quantizeFiniteI64(eaxBufCommitted_.flOcclusionRoomRatio, 1000.0, 1500);
    srcOutsideVolHf = eaxBufCommitted_.lOutsideVolumeHF;
    srcAirAbs = dxca::efx_ir::quantizeFiniteI64(eaxBufCommitted_.flAirAbsorptionFactor, 1000.0, 1000);
    srcRoomRolloff = dxca::efx_ir::quantizeFiniteI64(eaxBufCommitted_.flRoomRolloffFactor, 1000.0, 0);
  }
  const auto eaxLowered = dxca::efx_ir::lowerEaxSourceParams(
      static_cast<int32_t>(eaxSrcMb.directMb), srcDirectHf, srcRoom, srcRoomHf,
      static_cast<int32_t>(eaxSrcMb.obstructionMb), static_cast<int32_t>(eaxSrcMb.occlusionMb),
      srcExclusion, srcOccDirRatio, srcOccRoomRatio, srcOutsideVolHf, srcAirAbs, srcRoomRolloff);
  const auto eaxFlt = dxca::efx_ir::computeEaxSourceFilterParams(
      srcDirectHf, srcRoomHf, static_cast<int32_t>(eaxSrcMb.obstructionMb), srcObsLfRatio,
      static_cast<int32_t>(eaxSrcMb.occlusionMb), srcOccLfRatio, srcExclusion, srcExclLfRatio);
  const auto eax3dFactors = dxca::efx_ir::computeEaxSource3dFactors(
      dxca::efx_ir::quantizeFiniteI64(listenerRolloff, 1000.0, 1000), srcRolloff,
      dxca::efx_ir::quantizeFiniteI64(listenerDoppler, 1000.0, 1000), srcDoppler, activeEaxVersion_);
  const uint32_t eax10MixMilli = dxca::efx_ir::lowerEax10BufferMixMilli(
      dxca::efx_ir::quantizeFiniteI64(eax10ReverbMix_, 1000.0, 0));
  const float eaxScale = static_cast<float>(eaxLowered.directGainMicro) * 1.0e-6f;
  const auto panMix = dxca::dsound::combineDsPanGainMilli(panMb_, primaryPanMb);
  vp.gain = dxca::dsound::dsoundVolumeMbToGain(volumeMb_) * eaxScale *
            (static_cast<float>(panMix.gainMilli) * 0.001f);
  const uint32_t baseRate = slab_->fmt.Format.nSamplesPerSec;
  vp.pitch = static_cast<float>(dxca::dsound::computeDsPitchRatioMicro(frequency_, baseRate)) *
             1.0e-6f;
  vp.looping = looping_ ? 1u : 0u;
  vp.pan = static_cast<float>(panMix.panMilli) * 0.001f;
  const bool use3D = (flags_ & DSBCAPS_CTRL3D) && (ds3dCommitted_.dwMode != DS3DMODE_DISABLE);
  if (!use3D && activeEaxVersion_ == 4u && eax45Source_.hasCustomSpeakerLevels) {
    const auto spMix = dxca::efx_ir::computeEax50SpeakerGainPanMilli(
        eax45Source_.speakerLevels[0], eax45Source_.speakerLevels[1],
        eax45Source_.speakerLevels[2], eax45Source_.speakerLevels[3],
        eax45Source_.speakerLevels[4], eax45Source_.speakerLevels[5],
        eax45Source_.speakerLevels[6], eax45Source_.speakerLevels[7]);
    vp.gain *= static_cast<float>(spMix.gainMilli) * 0.001f;
    vp.pan = std::clamp(vp.pan + static_cast<float>(spMix.panMilli) * 0.001f, -1.0f, 1.0f);
  }
  vp.minGain = 0.0f;
  vp.maxGain = std::clamp(std::max(1.0f, vp.gain), 1.0f, 32.0f);

  uint32_t mask = DXCA_VPARAM_GAIN | DXCA_VPARAM_PITCH | DXCA_VPARAM_LOOPING | DXCA_VPARAM_PAN |
                  DXCA_VPARAM_MIN_GAIN | DXCA_VPARAM_MAX_GAIN;

  if (use3D) {
    vp.refDist = std::max(0.01f, ds3dCommitted_.flMinDistance);
    vp.maxDist = std::max(vp.refDist, ds3dCommitted_.flMaxDistance);
    vp.rolloff = static_cast<float>(eax3dFactors.effectiveRolloffMilli) * 0.001f;
    vp.pos[0] = ds3dCommitted_.vPosition.x;
    vp.pos[1] = ds3dCommitted_.vPosition.y;
    vp.pos[2] = flipZFloat(ds3dCommitted_.vPosition.z);
    const float doppRatio =
        (activeEaxVersion_ >= 3u && listenerDoppler > 1.0e-4f)
            ? ((static_cast<float>(eax3dFactors.effectiveDopplerMilli) * 0.001f) / listenerDoppler)
            : 1.0f;
    vp.vel[0] = ds3dCommitted_.vVelocity.x * doppRatio;
    vp.vel[1] = ds3dCommitted_.vVelocity.y * doppRatio;
    vp.vel[2] = flipZFloat(ds3dCommitted_.vVelocity.z) * doppRatio;
    vp.sourceRelative = (ds3dCommitted_.dwMode == DS3DMODE_HEADRELATIVE) ? 1u : 0u;
    if ((flags_ & DSBCAPS_MUTE3DATMAXDISTANCE) != 0u) {
      const float dx = ds3dCommitted_.vPosition.x - (vp.sourceRelative ? 0.0f : listenerPos.x);
      const float dy = ds3dCommitted_.vPosition.y - (vp.sourceRelative ? 0.0f : listenerPos.y);
      const float dz = ds3dCommitted_.vPosition.z - (vp.sourceRelative ? 0.0f : listenerPos.z);
      const double distSq = static_cast<double>(dx) * dx + static_cast<double>(dy) * dy +
                            static_cast<double>(dz) * dz;
      const double maxDistSq = static_cast<double>(vp.maxDist) * vp.maxDist;
      if (std::isfinite(distSq) && std::isfinite(maxDistSq)) {
        const uint64_t dMicro = static_cast<uint64_t>(
            std::clamp(std::llround(distSq * 1.0e6), 0ll, 9000000000000000000ll));
        const uint64_t mMicro = static_cast<uint64_t>(
            std::clamp(std::llround(maxDistSq * 1.0e6), 0ll, 9000000000000000000ll));
        if (dxca::dsound::shouldMuteDs3dAtMaxDist(true, dMicro, mMicro)) {
          vp.gain = 0.0f;
        }
      }
    }
  } else {
    vp.refDist = 1.0f;
    vp.maxDist = 1.0e6f;
    vp.rolloff = 0.0f;
    vp.sourceRelative = 1u;
  }
  mask |= DXCA_VPARAM_REF_DIST | DXCA_VPARAM_MAX_DIST | DXCA_VPARAM_ROLLOFF |
          DXCA_VPARAM_POSITION | DXCA_VPARAM_VELOCITY | DXCA_VPARAM_SOURCE_REL;
  vp.paramMask = mask;
  DxcaBatchGuard batch;
  winedxca_submit_packet(DXCA_CMD_VOICE_SET_PARAMS, voiceId_, &vp, sizeof(vp), 0, nullptr);

  // Per-voice non-aliasing inline Direct & Aux LPF filters (proved disjoint in DxcaCore.IdSpace).
  auto populateEaxSendsAndFilters = [&](DxcaCmdVoiceEfxPayload& vefx) {
    vefx.directFilterId = 0u;
    vefx.directInlineGain = 1.0f;
    vefx.directInlineGainHf = 1.0f;
    vefx.inlineFilterFlags = 0u;
    for (uint32_t i = 0u; i < 4u; ++i) {
      vefx.auxInlineGain[i] = 1.0f;
      vefx.auxInlineGainHf[i] = 1.0f;
    }
    if (activeEaxVersion_ >= 2u && eaxFlt.directLpGainHfMilli < 1000u) {
      vefx.inlineFilterFlags |= 1u;
      vefx.directInlineGain = 1.0f;
      vefx.directInlineGainHf = static_cast<float>(eaxFlt.directLpGainHfMilli) * 0.001f;
    }
    uint32_t sendIdx = 0u;
    for (DxcaFxNode* node : fxChain_) {
      if (node && node->auxSlot() >= 1u && node->auxSlot() <= 4u && sendIdx < 4u) {
        vefx.auxSlotId[sendIdx++] = kFxAuxSlotBase + (node->auxSlot() - 1u);
      }
    }
    const uint32_t fxSendCount = sendIdx;
    if (activeEaxVersion_ == 4u) {
      const uint32_t maxSlotIdx = std::min<uint32_t>(4u, fxSendCount + eax45MaxSends);
      for (uint32_t s = 0u; s < 4u && sendIdx < maxSlotIdx; ++s) {
        const uint32_t matched = matchEax45SlotGuid(eax45Source_.activeSlots[s], primaryFxSlotIdx);
        if (matched < 4u) {
          const uint32_t sendGainM = dxca::efx_ir::computeEax45SendGainMilli(
              eax45Source_.sendGain[matched], eax45Source_.sendOcclusion[matched],
              eax45Source_.sendExclusion[matched]);
          const uint32_t sendHfM = dxca::efx_ir::mbToGainMilli(eax45Source_.sendHf[matched], 1000u);
          const uint32_t combHfM = static_cast<uint32_t>(
              (static_cast<uint64_t>(eaxFlt.roomLpGainHfMilli) * sendHfM) / 1000u);
          const auto sp =
              dxca::dsound::planVoiceAuxSendSlot(sendIdx, maxSlotIdx, sendGainM, combHfM);
          if (sp.emit) {
            vefx.auxSlotId[sendIdx] = kEaxAuxSlotId + matched;
            vefx.auxFilterId[sendIdx] = 0u;
            if (sp.inlineFlagBit != 0u) {
              vefx.inlineFilterFlags |= static_cast<uint32_t>(sp.inlineFlagBit);
              vefx.auxInlineGain[sendIdx] = static_cast<float>(sendGainM) * 0.001f;
              vefx.auxInlineGainHf[sendIdx] = static_cast<float>(combHfM) * 0.001f;
            }
            sendIdx = static_cast<uint32_t>(sp.nextSendIdx);
          }
        }
      }
    }
    if (sendIdx == fxSendCount) {
      const uint32_t sendGainM =
          (activeEaxVersion_ >= 2u) ? static_cast<uint32_t>(eaxLowered.roomSendGainMilli)
                                    : eax10MixMilli;
      const auto sp =
          dxca::dsound::planVoiceAuxSendSlot(sendIdx, 4u, sendGainM, eaxFlt.roomLpGainHfMilli);
      if (sp.emit) {
        vefx.auxSlotId[sendIdx] = kEaxAuxSlotId;
        vefx.auxFilterId[sendIdx] = 0u;
        if (sp.inlineFlagBit != 0u) {
          vefx.inlineFilterFlags |= static_cast<uint32_t>(sp.inlineFlagBit);
          vefx.auxInlineGain[sendIdx] = static_cast<float>(sendGainM) * 0.001f;
          vefx.auxInlineGainHf[sendIdx] = static_cast<float>(eaxFlt.roomLpGainHfMilli) * 0.001f;
        }
        sendIdx = static_cast<uint32_t>(sp.nextSendIdx);
      }
    }
  };

  if (use3D) {
    DxcaCmdVoiceEfxPayload vefx{};
    vefx.direction[0] = ds3dCommitted_.vConeOrientation.x;
    vefx.direction[1] = ds3dCommitted_.vConeOrientation.y;
    vefx.direction[2] = flipZFloat(ds3dCommitted_.vConeOrientation.z);
    constexpr float kDegToRad = 3.14159265358979f / 180.0f;
    vefx.coneInnerCos =
        std::cos(static_cast<float>(ds3dCommitted_.dwInsideConeAngle) * 0.5f * kDegToRad);
    vefx.coneOuterCos =
        std::cos(static_cast<float>(ds3dCommitted_.dwOutsideConeAngle) * 0.5f * kDegToRad);
    vefx.coneOuterGain = dxca::dsound::dsoundVolumeMbToGain(ds3dCommitted_.lConeOutsideVolume);
    vefx.coneOuterGainHf = static_cast<float>(eaxLowered.coneOuterGainHfMilli) * 0.001f;
    populateEaxSendsAndFilters(vefx);
    vefx.airAbsorptionFactor = static_cast<float>(eaxLowered.airAbsMilli) * 0.001f;
    vefx.roomRolloffFactor = static_cast<float>(eaxLowered.roomRolloffMilli) * 0.001f;
    vefx.updateMask = DXCA_VEFX_DIRECT_FILTER | DXCA_VEFX_DIRECTION | DXCA_VEFX_CONE |
                      DXCA_VEFX_AUX_SEND | DXCA_VEFX_AIR_ROOM | DXCA_VEFX_INLINE_FILTERS;
    winedxca_submit_packet(DXCA_CMD_VOICE_SET_EFX, voiceId_, &vefx, sizeof(vefx), 0, nullptr);
  } else {
    DxcaCmdVoiceEfxPayload vefx{};
    populateEaxSendsAndFilters(vefx);
    vefx.updateMask = DXCA_VEFX_DIRECT_FILTER | DXCA_VEFX_AUX_SEND | DXCA_VEFX_INLINE_FILTERS;
    winedxca_submit_packet(DXCA_CMD_VOICE_SET_EFX, voiceId_, &vefx, sizeof(vefx), 0, nullptr);
  }
  return true;
}

void DxcaDirectSoundBuffer::flushDeferred3D() {
  bool needPush = false;
  {
    dxca::protocol::ScopedHierarchicalCs voiceLock(&cs_, dxca::protocol::LockLevel::Voice);
    needPush = !isPrimary_ && (flags_ & DSBCAPS_CTRL3D);
    if (const auto tr = dxca::efx_ir::stepEaxDeferred(ds3dDirty_, "Commit"); tr.publishesLive) {
      ds3dCommitted_ = ds3dDeferred_;
      ds3dDirty_ = tr.nextDirty;
      needPush = true;
    }
    if (const auto tr = dxca::efx_ir::stepEaxDeferred(eaxBufDirty_, "Commit"); tr.publishesLive) {
      eaxBufCommitted_ = eaxBufDeferred_;
      eaxBufDirty_ = tr.nextDirty;
      if (activeEaxVersion_ < 2u) {
        activeEaxVersion_ = 2u;
      }
      needPush = true;
    }
    if (const auto tr = dxca::efx_ir::stepEaxDeferred(eax30BufDirty_, "Commit"); tr.publishesLive) {
      eax30BufCommitted_ = eax30BufDeferred_;
      eax30BufDirty_ = tr.nextDirty;
      if (activeEaxVersion_ < 3u) {
        activeEaxVersion_ = 3u;
      }
      needPush = true;
    }
    if (const auto tr = dxca::efx_ir::stepEaxDeferred(eax45SourceDirty_, "Commit");
        tr.publishesLive) {
      eax45Source_ = eax45SourceDeferred_;
      eax45SourceDirty_ = tr.nextDirty;
      activeEaxVersion_ = 4u;
      needPush = true;
    }
  }
  if (needPush) {
    pushVoiceParams();
  }
}

namespace {

uint64_t monotonicTimeMs() noexcept {
  LARGE_INTEGER freq{};
  LARGE_INTEGER now{};
  if (QueryPerformanceFrequency(&freq) && freq.QuadPart > 0 && QueryPerformanceCounter(&now) &&
      now.QuadPart >= 0) {
    const uint64_t f = static_cast<uint64_t>(freq.QuadPart);
    const uint64_t c = static_cast<uint64_t>(now.QuadPart);
    return (c / f) * 1000ull + ((c % f) * 1000ull) / f;
  }
  return static_cast<uint64_t>(GetTickCount());
}

}  // namespace

HRESULT WINAPI DxcaDirectSoundBuffer::GetCaps(LPDSBCAPS lpDSBufferCaps) {
  if (!lpDSBufferCaps ||
      !dxca::dsound::validateDsStructSize(lpDSBufferCaps->dwSize,
                                          static_cast<uint32_t>(sizeof(DSBCAPS)))) {
    return DSERR_INVALIDPARAM;
  }
  lpDSBufferCaps->dwFlags = flags_;
  if (isPrimary_) {
    const uint32_t ba = primaryFmt_.Format.nBlockAlign > 0u ? primaryFmt_.Format.nBlockAlign : 4u;
    lpDSBufferCaps->dwBufferBytes = (dxca::dsound::kPrimaryVirtualRingBytes / ba) * ba;
  } else {
    lpDSBufferCaps->dwBufferBytes = slab_ ? slab_->byteSize : 0u;
  }
  lpDSBufferCaps->dwUnlockTransferRate = 0u;
  lpDSBufferCaps->dwPlayCpuOverhead = 0u;
  return DS_OK;
}

void DxcaDirectSoundBuffer::readCursorAndStateLocked(DWORD& outPlay,
                                                     DWORD& outWrite,
                                                     bool& outPlaying) noexcept {
  outPlay = trackedPlayByte_;
  outWrite = trackedPlayByte_;
  outPlaying = playing_;
  if (!slab_ || slab_->byteSize == 0u) {
    return;
  }
  const DxcaSharedCursorSlot* slot = winedxca_get_cursor_slot(voiceId_);
  if (slot != nullptr) {
    const uint32_t epochSeq = __atomic_load_n(&slot->notifyEpoch, __ATOMIC_ACQUIRE);
    if (dxca::dsound::shouldAcceptCursorSlotState(epochSeq, lastLifecycleSeq_)) {
      outPlay = static_cast<DWORD>(
          __atomic_load_n(&slot->playByteOffset, __ATOMIC_RELAXED) % slab_->byteSize);
      outWrite = static_cast<DWORD>(
          __atomic_load_n(&slot->writeSafeByteOffset, __ATOMIC_RELAXED) % slab_->byteSize);
      const uint32_t st = __atomic_load_n(&slot->voiceState, __ATOMIC_RELAXED);
      outPlaying = (st == DXCA_VOICE_PLAYING);
      trackedPlayByte_ = outPlay;
      playing_ = outPlaying;
    } else {
      outWrite = dxca::dsound::computeFallbackWriteLead(outPlay, slab_->byteSize,
                                                        slab_->bytesPerFrame, outPlaying);
    }
  } else {
    outWrite = dxca::dsound::computeFallbackWriteLead(outPlay, slab_->byteSize,
                                                      slab_->bytesPerFrame, outPlaying);
  }
}

HRESULT WINAPI DxcaDirectSoundBuffer::GetCurrentPosition(LPDWORD lpdwCurrentPlayCursor,
                                                         LPDWORD lpdwCurrentWriteCursor) {
  if (isPrimary_) {
    DWORD pCur = 0u;
    DWORD wCur = 0u;
    {
      dxca::protocol::ScopedHierarchicalCs bufLock(&cs_, dxca::protocol::LockLevel::Voice);
      const uint64_t elapsedMs = dxca::dsound::stepPrimaryClockAccum(
          primaryAccumMs_, primaryStartMs_, monotonicTimeMs(), playing_);
      const uint32_t avgBps = primaryFmt_.Format.nAvgBytesPerSec > 0u
                                  ? primaryFmt_.Format.nAvgBytesPerSec
                                  : (44100u * 4u);
      const uint32_t ba = primaryFmt_.Format.nBlockAlign > 0u ? primaryFmt_.Format.nBlockAlign : 4u;
      const uint32_t lead = playing_ ? (ba * 256u) : 0u;
      const auto cur = dxca::dsound::computePrimaryCursor(
          elapsedMs, avgBps, ba, dxca::dsound::kPrimaryVirtualRingBytes, lead);
      pCur = static_cast<DWORD>(cur.playCursor);
      wCur = static_cast<DWORD>(cur.writeCursor);
    }
    if (lpdwCurrentPlayCursor) {
      *lpdwCurrentPlayCursor = pCur;
    }
    if (lpdwCurrentWriteCursor) {
      *lpdwCurrentWriteCursor = wCur;
    }
    return DS_OK;
  }
  if (!slab_) {
    if (lpdwCurrentPlayCursor) {
      *lpdwCurrentPlayCursor = 0u;
    }
    if (lpdwCurrentWriteCursor) {
      *lpdwCurrentWriteCursor = 0u;
    }
    return DS_OK;
  }

  winedxca_inc_cursor_poll();
  DWORD playPos = 0u;
  DWORD writePos = 0u;
  bool curPlaying = false;
  {
    dxca::protocol::ScopedHierarchicalCs bufLock(&cs_, dxca::protocol::LockLevel::Voice);
    readCursorAndStateLocked(playPos, writePos, curPlaying);
  }

  if (lpdwCurrentPlayCursor) {
    *lpdwCurrentPlayCursor = playPos;
  }
  if (lpdwCurrentWriteCursor) {
    *lpdwCurrentWriteCursor = writePos;
  }
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSoundBuffer::GetFormat(LPWAVEFORMATEX lpwfxFormat,
                                                DWORD dwSizeAllocated,
                                                LPDWORD lpdwSizeWritten) {
  WAVEFORMATEXTENSIBLE fmtSnap{};
  {
    dxca::protocol::ScopedHierarchicalCs bufLock(&cs_, dxca::protocol::LockLevel::Voice);
    fmtSnap = isPrimary_ ? primaryFmt_ : slab_->fmt;
  }
  const bool isExt = (fmtSnap.Format.wFormatTag == WAVE_FORMAT_EXTENSIBLE);
  const auto plan = dxca::dsound::planDsGetFormat(isExt, lpwfxFormat != nullptr, dwSizeAllocated,
                                                  lpdwSizeWritten != nullptr);
  if (!plan.ok) {
    if (lpdwSizeWritten) {
      *lpdwSizeWritten = 0u;
    }
    return DSERR_INVALIDPARAM;
  }
  if (lpwfxFormat && plan.copyBytes > 0u) {
    std::memcpy(lpwfxFormat, &fmtSnap, static_cast<size_t>(plan.copyBytes));
  }
  if (lpdwSizeWritten) {
    *lpdwSizeWritten = static_cast<DWORD>(plan.writtenBytes);
  }
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSoundBuffer::SetFormat(LPCWAVEFORMATEX lpcfxFormat) {
  if (!isPrimary_) {
    return DSERR_INVALIDCALL;
  }
  const uint32_t pv = dxca::dsound::validateDsPriorityOp(
      device_ != nullptr && device_->initialized_,
      device_ != nullptr && device_->coopSet_,
      device_ ? device_->coopLevel_ : 0u);
  if (pv != 0u) {
    return DSERR_PRIOLEVELNEEDED;
  }
  if (!lpcfxFormat) {
    return DSERR_INVALIDPARAM;
  }
  WAVEFORMATEXTENSIBLE ext{};
  uint32_t fmt = 0u;
  if (!isValidWaveFormat(lpcfxFormat, &ext, &fmt)) {
    return DSERR_BADFORMAT;
  }
  {
    dxca::protocol::ScopedHierarchicalCs bufLock(&cs_, dxca::protocol::LockLevel::Voice);
    if (playing_) {
      // Rebase virtual clock so changing nAvgBytesPerSec does not retroactively jump cursor.
      primaryAccumMs_ = 0u;
      primaryStartMs_ = monotonicTimeMs();
    } else {
      primaryAccumMs_ = 0u;
    }
    primaryFmt_ = ext;
  }
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSoundBuffer::GetVolume(LPLONG lplVolume) {
  if ((flags_ & DSBCAPS_CTRLVOLUME) == 0u) {
    return DSERR_CONTROLUNAVAIL;
  }
  if (!lplVolume) {
    return DSERR_INVALIDPARAM;
  }
  dxca::protocol::ScopedHierarchicalCs bufLock(&cs_, dxca::protocol::LockLevel::Voice);
  *lplVolume = volumeMb_;
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSoundBuffer::SetVolume(LONG lVolume) {
  const uint32_t vv = dxca::dsound::validateDsVolume((flags_ & DSBCAPS_CTRLVOLUME) != 0u, lVolume);
  if (vv == 1u) return DSERR_CONTROLUNAVAIL;
  if (vv == 2u) return DSERR_INVALIDPARAM;
  {
    dxca::protocol::ScopedHierarchicalCs bufLock(&cs_, dxca::protocol::LockLevel::Voice);
    volumeMb_ = lVolume;
  }
  if (isPrimary_) {
    if (device_) device_->pushListenerToUnix();
  } else {
    pushVoiceParams();
  }
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSoundBuffer::GetPan(LPLONG lplpan) {
  if ((flags_ & DSBCAPS_CTRLPAN) == 0u) {
    return DSERR_CONTROLUNAVAIL;
  }
  if (!lplpan) {
    return DSERR_INVALIDPARAM;
  }
  dxca::protocol::ScopedHierarchicalCs bufLock(&cs_, dxca::protocol::LockLevel::Voice);
  *lplpan = panMb_;
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSoundBuffer::SetPan(LONG lPan) {
  const uint32_t pv = dxca::dsound::validateDsPan((flags_ & DSBCAPS_CTRLPAN) != 0u, lPan);
  if (pv == 1u) return DSERR_CONTROLUNAVAIL;
  if (pv == 2u) return DSERR_INVALIDPARAM;
  {
    dxca::protocol::ScopedHierarchicalCs bufLock(&cs_, dxca::protocol::LockLevel::Voice);
    panMb_ = lPan;
  }
  if (isPrimary_) {
    if (device_) {
      std::vector<DxcaDirectSoundBuffer*> snap;
      {
        dxca::protocol::ScopedHierarchicalCs devLock(&device_->cs_,
                                                     dxca::protocol::LockLevel::Lifecycle);
        snap.reserve(device_->buffers_.size());
        for (DxcaDirectSoundBuffer* b : device_->buffers_) {
          if (b && !b->isPrimary_ && b->tryAddRefInternal()) {
            snap.push_back(b);
          }
        }
      }
      for (DxcaDirectSoundBuffer* b : snap) {
        b->pushVoiceParams();
        b->releaseInternal();
      }
    }
  } else {
    pushVoiceParams();
  }
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSoundBuffer::GetFrequency(LPDWORD lpdwFrequency) {
  if (isPrimary_ || !slab_ || !(flags_ & DSBCAPS_CTRLFREQUENCY)) {
    return DSERR_CONTROLUNAVAIL;
  }
  if (!lpdwFrequency) {
    return DSERR_INVALIDPARAM;
  }
  dxca::protocol::ScopedHierarchicalCs bufLock(&cs_, dxca::protocol::LockLevel::Voice);
  *lpdwFrequency = frequency_;
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSoundBuffer::SetFrequency(DWORD dwFrequency) {
  const auto fr = dxca::dsound::resolveDsFrequency(
      isPrimary_, slab_ != nullptr, (flags_ & DSBCAPS_CTRLFREQUENCY) != 0u, dwFrequency,
      slab_ ? slab_->fmt.Format.nSamplesPerSec : 0u);
  if (fr.status == 1u) return DSERR_CONTROLUNAVAIL;
  if (fr.status == 2u) return DSERR_INVALIDPARAM;
  {
    dxca::protocol::ScopedHierarchicalCs bufLock(&cs_, dxca::protocol::LockLevel::Voice);
    frequency_ = static_cast<DWORD>(fr.nextFreq);
  }
  pushVoiceParams();
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSoundBuffer::GetStatus(LPDWORD lpdwStatus) {
  if (!lpdwStatus) {
    return DSERR_INVALIDPARAM;
  }
  dxca::protocol::ScopedHierarchicalCs bufLock(&cs_, dxca::protocol::LockLevel::Voice);
  if (isPrimary_) {
    *lpdwStatus = dxca::dsound::composeDsStatusFlags(true, playing_, looping_);
    return DS_OK;
  }
  const DxcaSharedCursorSlot* slot = winedxca_get_cursor_slot(voiceId_);
  bool curPlaying = playing_;
  if (slot != nullptr) {
    const uint32_t epochSeq = __atomic_load_n(&slot->notifyEpoch, __ATOMIC_ACQUIRE);
    if (dxca::dsound::shouldAcceptCursorSlotState(epochSeq, lastLifecycleSeq_)) {
      curPlaying = (__atomic_load_n(&slot->voiceState, __ATOMIC_RELAXED) == DXCA_VOICE_PLAYING);
      playing_ = curPlaying;
    }
  }
  *lpdwStatus = dxca::dsound::composeDsStatusFlags(false, curPlaying, looping_);
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSoundBuffer::Initialize(LPDIRECTSOUND, LPCDSBUFFERDESC) {
  return DSERR_ALREADYINITIALIZED;
}

HRESULT WINAPI DxcaDirectSoundBuffer::Lock(DWORD dwOffset,
                                           DWORD dwBytes,
                                           LPVOID* ppvAudioPtr1,
                                           LPDWORD pdwAudioBytes1,
                                           LPVOID* ppvAudioPtr2,
                                           LPDWORD pdwAudioBytes2,
                                           DWORD dwFlags) {
  const uint32_t lv = dxca::dsound::validateDsLockArgs(
      isPrimary_, slab_ != nullptr, dwFlags, ppvAudioPtr1 != nullptr, pdwAudioBytes1 != nullptr,
      ppvAudioPtr2 != nullptr, pdwAudioBytes2 != nullptr);
  if (lv == 1u) return DSERR_INVALIDCALL;
  if (lv == 2u) return DSERR_INVALIDPARAM;
  const bool entire = (dwFlags & DSBLOCK_ENTIREBUFFER) != 0u;
  const bool fromWrite = (dwFlags & DSBLOCK_FROMWRITECURSOR) != 0u;
  DWORD startOff = dwOffset;
  if (fromWrite) {
    GetCurrentPosition(nullptr, &startOff);
  }

  uint32_t off1 = 0u;
  uint32_t len1 = 0u;
  uint32_t off2 = 0u;
  uint32_t len2 = 0u;
  if (!dxca::dsound::computeCircularLockSlices(slab_->byteSize, startOff, dwBytes, entire, &off1,
                                               &len1, &off2, &len2)) {
    return DSERR_INVALIDPARAM;
  }
  if (len2 > 0u && (!ppvAudioPtr2 || !pdwAudioBytes2)) {
    return DSERR_INVALIDPARAM;
  }

  {
    dxca::protocol::ScopedHierarchicalCs slabLock(&slab_->cs, dxca::protocol::LockLevel::Xapo);
    const uint32_t totalLen = len1 + len2;
    for (const auto& existing : slab_->activeLocks) {
      if (dxca::dsound::locksOverlapCircular(slab_->byteSize, off1, totalLen, existing.off1,
                                             existing.len1 + existing.len2)) {
        return DSERR_INVALIDPARAM;
      }
    }
    uint8_t* base = slab_->pcmBytes.data();
    ActiveLock al{};
    al.off1 = off1;
    al.len1 = len1;
    al.off2 = off2;
    al.len2 = len2;
    al.p1 = base + off1;
    al.p2 = len2 > 0u ? (base + off2) : nullptr;
    slab_->activeLocks.push_back(al);
    *ppvAudioPtr1 = al.p1;
    *pdwAudioBytes1 = al.len1;
    if (ppvAudioPtr2) {
      *ppvAudioPtr2 = al.p2;
    }
    if (pdwAudioBytes2) {
      *pdwAudioBytes2 = al.len2;
    }
  }
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSoundBuffer::Unlock(LPVOID pvAudioPtr1,
                                             DWORD dwAudioBytes1,
                                             LPVOID pvAudioPtr2,
                                             DWORD dwAudioBytes2) {
  if (isPrimary_ || !slab_) {
    return DSERR_INVALIDCALL;
  }
  std::vector<DxcaFxNode*> fxSnapshot;
  {
    dxca::protocol::ScopedHierarchicalCs voiceLock(&cs_, dxca::protocol::LockLevel::Voice);
    for (DxcaFxNode* node : fxChain_) {
      if (node) {
        node->AddRefFx();
        fxSnapshot.push_back(node);
      }
    }
  }

  dxca::protocol::ScopedHierarchicalCs slabLock(&slab_->cs, dxca::protocol::LockLevel::Xapo);
  ActiveLock matched{};
  bool found = false;
  for (auto it = slab_->activeLocks.begin(); it != slab_->activeLocks.end(); ++it) {
    if (dxca::dsound::validateDsUnlockMatch(it->p1 == pvAudioPtr1, dwAudioBytes1, it->len1,
                                            pvAudioPtr2 == nullptr, dwAudioBytes2,
                                            it->p2 == pvAudioPtr2, it->len2)) {
      matched = *it;
      slab_->activeLocks.erase(it);
      found = true;
      break;
    }
  }
  if (!found) {
    slabLock.unlock();
    for (DxcaFxNode* n : fxSnapshot) {
      n->ReleaseFx();
    }
    return DSERR_INVALIDPARAM;
  }

  for (DxcaFxNode* n : fxSnapshot) {
    if (pvAudioPtr1 && dwAudioBytes1 > 0u) {
      n->processInPlace(static_cast<uint8_t*>(pvAudioPtr1), dwAudioBytes1, matched.off1);
    }
    if (pvAudioPtr2 && dwAudioBytes2 > 0u) {
      n->processInPlace(static_cast<uint8_t*>(pvAudioPtr2), dwAudioBytes2, matched.off2);
    }
    n->ReleaseFx();
  }

  if (dwAudioBytes1 > 0u || dwAudioBytes2 > 0u) {
    if (!slab_->uploadedOnce && dwAudioBytes1 > 0u && dwAudioBytes2 > 0u) {
      uploadFullSlabLocked();
    } else if (dwAudioBytes1 > 0u && dwAudioBytes2 > 0u) {
      DxcaBatchGuard batch;
      patchSlabSliceLocked(matched.off1, dwAudioBytes1);
      patchSlabSliceLocked(matched.off2, dwAudioBytes2);
    } else {
      if (dwAudioBytes1 > 0u) {
        patchSlabSliceLocked(matched.off1, dwAudioBytes1);
      }
      if (dwAudioBytes2 > 0u) {
        patchSlabSliceLocked(matched.off2, dwAudioBytes2);
      }
    }
  }
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSoundBuffer::Play(DWORD dwReserved1, DWORD dwReserved2, DWORD dwFlags) {
  if (!dxca::dsound::validateDsPlayFlags(isPrimary_, flags_, dwReserved1, dwReserved2, dwFlags)) {
    return DSERR_INVALIDPARAM;
  }
  bool alreadyPlaying = false;
  {
    dxca::protocol::ScopedHierarchicalCs bufLock(&cs_, dxca::protocol::LockLevel::Voice);
    if (isPrimary_) {
      const auto clk = dxca::dsound::resolvePrimaryClockOnPlay(
          primaryAccumMs_, primaryStartMs_, monotonicTimeMs(), playing_);
      primaryAccumMs_ = clk.nextAccumMs;
      primaryStartMs_ = clk.nextStartMs;
      playing_ = true;
      return DS_OK;
    }
    DWORD curPlay = 0u;
    DWORD curWrite = 0u;
    readCursorAndStateLocked(curPlay, curWrite, alreadyPlaying);
    if ((flags_ & DSBCAPS_LOCDEFER) != 0u) {
      voiceManagerPriority_ = dwReserved2;
    }
    const bool wantLoop = (dwFlags & DSBPLAY_LOOPING) != 0u;
    const std::string_view prevNotifyState =
        alreadyPlaying ? (looping_ ? "PlayingLoop" : "PlayingOneShot") : "Stopped";
    const auto tr = dxca::dsound::stepDsNotifyProtocol(
        prevNotifyState, wantLoop ? "PlayLoop" : "PlayOneShot");
    looping_ = (tr.nextState == "PlayingLoop");
    playing_ = (tr.nextState != "Stopped");
    notifyWasPlaying_ = playing_;
  }

  // Strict lock hierarchy: call pushVoiceParams() without holding cs_.
  pushVoiceParams();

  if (!alreadyPlaying) {
    dxca::protocol::ScopedHierarchicalCs bufLock(&cs_, dxca::protocol::LockLevel::Voice);
    if (playing_) {
      winedxca_submit_packet(DXCA_CMD_VOICE_PLAY, voiceId_, nullptr, 0u, 1, &lastLifecycleSeq_);
    }
  }
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSoundBuffer::Stop() {
  std::vector<HANDLE> toSignal;
  {
    dxca::protocol::ScopedHierarchicalCs bufLock(&cs_, dxca::protocol::LockLevel::Voice);
    if (isPrimary_) {
      primaryAccumMs_ = dxca::dsound::stepPrimaryClockAccum(
          primaryAccumMs_, primaryStartMs_, monotonicTimeMs(), playing_);
      playing_ = false;
      return DS_OK;
    }
    DWORD tmpPlay = 0u;
    DWORD tmpWrite = 0u;
    bool curPlaying = false;
    readCursorAndStateLocked(tmpPlay, tmpWrite, curPlaying);
    const uint32_t prevPos = lastNotifyPos_;
    const bool hadPlaying = notifyWasPlaying_ || curPlaying;
    const std::string_view prevNotifyState =
        hadPlaying ? (looping_ ? "PlayingLoop" : "PlayingOneShot") : "Stopped";
    const auto tr = dxca::dsound::stepDsNotifyProtocol(prevNotifyState, "StopCall");
    trackedPlayByte_ = static_cast<uint32_t>(tmpPlay);
    lastNotifyPos_ = static_cast<uint32_t>(tmpPlay);
    playing_ = false;
    notifyWasPlaying_ = false;
    winedxca_submit_packet(DXCA_CMD_VOICE_PAUSE, voiceId_, nullptr, 0u, 1, &lastLifecycleSeq_);

    if (hadPlaying && slab_) {
      for (const auto& n : notifies_) {
        if (!n.hEventNotify) continue;
        if (n.dwOffset == static_cast<DWORD>(DSBPN_OFFSETSTOP)) {
          if (tr.firesOffsetStop) {
            toSignal.push_back(n.hEventNotify);
          }
        } else if (tmpPlay != prevPos &&
                   dxca::dsound::notifyOffsetCrossedSafe(prevPos, tmpPlay, n.dwOffset,
                                                         slab_->byteSize, !tr.suppressZeroCross,
                                                         false)) {
          toSignal.push_back(n.hEventNotify);
        }
      }
    }
  }

  for (HANDLE ev : toSignal) {
    SetEvent(ev);
  }
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSoundBuffer::SetCurrentPosition(DWORD dwNewPosition) {
  const auto sp = dxca::dsound::validateDsSeekPos(
      isPrimary_, slab_ != nullptr, dwNewPosition, slab_ ? slab_->byteSize : 0u,
      slab_ ? slab_->bytesPerFrame : 0u);
  if (sp.status == 1u) return DSERR_INVALIDCALL;
  if (sp.status == 2u) return DSERR_INVALIDPARAM;
  dxca::protocol::ScopedHierarchicalCs bufLock(&cs_, dxca::protocol::LockLevel::Voice);
  trackedPlayByte_ = dwNewPosition;
  lastNotifyPos_ = dwNewPosition;
  DxcaCmdVoiceSeekPayload seek{};
  seek.frameOffset = static_cast<uint32_t>(sp.frameOffset);
  winedxca_submit_packet(DXCA_CMD_VOICE_SEEK, voiceId_, &seek, sizeof(seek), 1, &lastLifecycleSeq_);
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSoundBuffer::Restore() {
  return DS_OK;
}

class DxcaFxGargle final : public IDirectSoundFXGargle, public DxcaFxNode {
 public:
  DxcaFxGargle(DxcaDirectSoundBuffer* owner, uint32_t auxSlot)
      : owner_(owner), auxSlot_(auxSlot) {}

  HRESULT WINAPI QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IDirectSoundFXGargle)) {
      *ppv = static_cast<IDirectSoundFXGargle*>(this);
      AddRef();
      return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
  }
  ULONG WINAPI AddRef() override { return static_cast<ULONG>(refCount_.addRef()); }
  ULONG WINAPI Release() override {
    const int32_t next = refCount_.release();
    if (next == 0) delete this;
    return static_cast<ULONG>(next);
  }
  HRESULT WINAPI SetAllParameters(const DSFXGargle* p) override {
    if (!p || !dxca::dsound::validateDsfxGargle(p->dwRateHz, p->dwWaveShape)) {
      return DSERR_INVALIDPARAM;
    }
    params_ = *p;
    pushToUnix();
    return DS_OK;
  }
  HRESULT WINAPI GetAllParameters(DSFXGargle* p) override {
    if (!p) return DSERR_INVALIDPARAM;
    *p = params_;
    return DS_OK;
  }

  HRESULT QueryFxInterface(REFIID riid, void** ppv) override { return QueryInterface(riid, ppv); }
  ULONG AddRefFx() override { return AddRef(); }
  ULONG ReleaseFx() override { return Release(); }
  REFCLSID clsid() const noexcept override { return GUID_DSFX_STANDARD_GARGLE; }
  uint32_t auxSlot() const noexcept override { return auxSlot_; }
  void setAuxSlot(uint32_t slot) noexcept override { auxSlot_ = slot; }
  void detachOwner() noexcept override { owner_ = nullptr; }
  void pushToUnix() override {
    if (!owner_ || auxSlot_ == 0u || auxSlot_ > 4u) return;
    const uint32_t effId = kFxEffectBaseId + (auxSlot_ - 1u);
    const DxcaCmdEfxEffectPayload eff =
        dxca::dsound::lowerDsfxGargle(effId, params_.dwRateHz, params_.dwWaveShape);
    winedxca_submit_packet(DXCA_CMD_EFX_EFFECT_SET, 0u, &eff, sizeof(eff), 0, nullptr);
    DxcaCmdEfxSlotPayload slot{kFxAuxSlotBase + (auxSlot_ - 1u), effId, 1.0f, 1u};
    winedxca_submit_packet(DXCA_CMD_EFX_SLOT_SET, 0u, &slot, sizeof(slot), 0, nullptr);
  }

 private:
  dxca::protocol::TryAddRefCounter refCount_{1};
  DxcaDirectSoundBuffer* owner_ = nullptr;
  uint32_t auxSlot_ = 0u;
  DSFXGargle params_{20u, DSFXGARGLE_WAVE_TRIANGLE};
};

class DxcaFxChorus final : public IDirectSoundFXChorus, public DxcaFxNode {
 public:
  DxcaFxChorus(DxcaDirectSoundBuffer* owner, uint32_t auxSlot)
      : owner_(owner), auxSlot_(auxSlot) {}

  HRESULT WINAPI QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IDirectSoundFXChorus)) {
      *ppv = static_cast<IDirectSoundFXChorus*>(this);
      AddRef();
      return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
  }
  ULONG WINAPI AddRef() override { return static_cast<ULONG>(refCount_.addRef()); }
  ULONG WINAPI Release() override {
    const int32_t next = refCount_.release();
    if (next == 0) delete this;
    return static_cast<ULONG>(next);
  }
  HRESULT WINAPI SetAllParameters(const DSFXChorus* p) override {
    if (!p || !dxca::dsound::validateDsfxChorus(p->fWetDryMix, p->fDepth, p->fFeedback,
                                                p->fFrequency, p->lWaveform, p->fDelay,
                                                p->lPhase)) {
      return DSERR_INVALIDPARAM;
    }
    params_ = *p;
    pushToUnix();
    return DS_OK;
  }
  HRESULT WINAPI GetAllParameters(DSFXChorus* p) override {
    if (!p) return DSERR_INVALIDPARAM;
    *p = params_;
    return DS_OK;
  }

  HRESULT QueryFxInterface(REFIID riid, void** ppv) override { return QueryInterface(riid, ppv); }
  ULONG AddRefFx() override { return AddRef(); }
  ULONG ReleaseFx() override { return Release(); }
  REFCLSID clsid() const noexcept override { return GUID_DSFX_STANDARD_CHORUS; }
  uint32_t auxSlot() const noexcept override { return auxSlot_; }
  void setAuxSlot(uint32_t slot) noexcept override { auxSlot_ = slot; }
  void detachOwner() noexcept override { owner_ = nullptr; }
  void pushToUnix() override {
    if (!owner_ || auxSlot_ == 0u || auxSlot_ > 4u) return;
    const uint32_t effId = kFxEffectBaseId + (auxSlot_ - 1u);
    const DxcaCmdEfxEffectPayload eff = dxca::dsound::lowerDsfxChorus(
        effId, params_.fWetDryMix, params_.fDepth, params_.fFeedback, params_.fFrequency,
        params_.lWaveform, params_.fDelay, params_.lPhase);
    winedxca_submit_packet(DXCA_CMD_EFX_EFFECT_SET, 0u, &eff, sizeof(eff), 0, nullptr);
    DxcaCmdEfxSlotPayload slot{kFxAuxSlotBase + (auxSlot_ - 1u), effId, 1.0f, 1u};
    winedxca_submit_packet(DXCA_CMD_EFX_SLOT_SET, 0u, &slot, sizeof(slot), 0, nullptr);
  }

 private:
  dxca::protocol::TryAddRefCounter refCount_{1};
  DxcaDirectSoundBuffer* owner_ = nullptr;
  uint32_t auxSlot_ = 0u;
  DSFXChorus params_{50.0f, 10.0f, 25.0f, 1.1f, DSFXCHORUS_WAVE_SIN, 16.0f, DSFXCHORUS_PHASE_90};
};

class DxcaFxFlanger final : public IDirectSoundFXFlanger, public DxcaFxNode {
 public:
  DxcaFxFlanger(DxcaDirectSoundBuffer* owner, uint32_t auxSlot)
      : owner_(owner), auxSlot_(auxSlot) {}

  HRESULT WINAPI QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IDirectSoundFXFlanger)) {
      *ppv = static_cast<IDirectSoundFXFlanger*>(this);
      AddRef();
      return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
  }
  ULONG WINAPI AddRef() override { return static_cast<ULONG>(refCount_.addRef()); }
  ULONG WINAPI Release() override {
    const int32_t next = refCount_.release();
    if (next == 0) delete this;
    return static_cast<ULONG>(next);
  }
  HRESULT WINAPI SetAllParameters(const DSFXFlanger* p) override {
    if (!p || !dxca::dsound::validateDsfxFlanger(p->fWetDryMix, p->fDepth, p->fFeedback,
                                                 p->fFrequency, p->lWaveform, p->fDelay,
                                                 p->lPhase)) {
      return DSERR_INVALIDPARAM;
    }
    params_ = *p;
    pushToUnix();
    return DS_OK;
  }
  HRESULT WINAPI GetAllParameters(DSFXFlanger* p) override {
    if (!p) return DSERR_INVALIDPARAM;
    *p = params_;
    return DS_OK;
  }

  HRESULT QueryFxInterface(REFIID riid, void** ppv) override { return QueryInterface(riid, ppv); }
  ULONG AddRefFx() override { return AddRef(); }
  ULONG ReleaseFx() override { return Release(); }
  REFCLSID clsid() const noexcept override { return GUID_DSFX_STANDARD_FLANGER; }
  uint32_t auxSlot() const noexcept override { return auxSlot_; }
  void setAuxSlot(uint32_t slot) noexcept override { auxSlot_ = slot; }
  void detachOwner() noexcept override { owner_ = nullptr; }
  void pushToUnix() override {
    if (!owner_ || auxSlot_ == 0u || auxSlot_ > 4u) return;
    const uint32_t effId = kFxEffectBaseId + (auxSlot_ - 1u);
    const DxcaCmdEfxEffectPayload eff = dxca::dsound::lowerDsfxFlanger(
        effId, params_.fWetDryMix, params_.fDepth, params_.fFeedback, params_.fFrequency,
        params_.lWaveform, params_.fDelay, params_.lPhase);
    winedxca_submit_packet(DXCA_CMD_EFX_EFFECT_SET, 0u, &eff, sizeof(eff), 0, nullptr);
    DxcaCmdEfxSlotPayload slot{kFxAuxSlotBase + (auxSlot_ - 1u), effId, 1.0f, 1u};
    winedxca_submit_packet(DXCA_CMD_EFX_SLOT_SET, 0u, &slot, sizeof(slot), 0, nullptr);
  }

 private:
  dxca::protocol::TryAddRefCounter refCount_{1};
  DxcaDirectSoundBuffer* owner_ = nullptr;
  uint32_t auxSlot_ = 0u;
  DSFXFlanger params_{50.0f, 100.0f, -50.0f, 0.25f, DSFXFLANGER_WAVE_SIN, 2.0f, DSFXFLANGER_PHASE_ZERO};
};

class DxcaFxEcho final : public IDirectSoundFXEcho, public DxcaFxNode {
 public:
  DxcaFxEcho(DxcaDirectSoundBuffer* owner, uint32_t auxSlot)
      : owner_(owner), auxSlot_(auxSlot) {}

  HRESULT WINAPI QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IDirectSoundFXEcho)) {
      *ppv = static_cast<IDirectSoundFXEcho*>(this);
      AddRef();
      return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
  }
  ULONG WINAPI AddRef() override { return static_cast<ULONG>(refCount_.addRef()); }
  ULONG WINAPI Release() override {
    const int32_t next = refCount_.release();
    if (next == 0) delete this;
    return static_cast<ULONG>(next);
  }
  HRESULT WINAPI SetAllParameters(const DSFXEcho* p) override {
    if (!p || !dxca::dsound::validateDsfxEcho(p->fWetDryMix, p->fFeedback, p->fLeftDelay,
                                              p->fRightDelay, p->lPanDelay)) {
      return DSERR_INVALIDPARAM;
    }
    params_ = *p;
    pushToUnix();
    return DS_OK;
  }
  HRESULT WINAPI GetAllParameters(DSFXEcho* p) override {
    if (!p) return DSERR_INVALIDPARAM;
    *p = params_;
    return DS_OK;
  }

  HRESULT QueryFxInterface(REFIID riid, void** ppv) override { return QueryInterface(riid, ppv); }
  ULONG AddRefFx() override { return AddRef(); }
  ULONG ReleaseFx() override { return Release(); }
  REFCLSID clsid() const noexcept override { return GUID_DSFX_STANDARD_ECHO; }
  uint32_t auxSlot() const noexcept override { return auxSlot_; }
  void setAuxSlot(uint32_t slot) noexcept override { auxSlot_ = slot; }
  void detachOwner() noexcept override { owner_ = nullptr; }
  void pushToUnix() override {
    if (!owner_ || auxSlot_ == 0u || auxSlot_ > 4u) return;
    const uint32_t effId = kFxEffectBaseId + (auxSlot_ - 1u);
    const DxcaCmdEfxEffectPayload eff = dxca::dsound::lowerDsfxEcho(
        effId, params_.fWetDryMix, params_.fFeedback, params_.fLeftDelay, params_.fRightDelay,
        params_.lPanDelay);
    winedxca_submit_packet(DXCA_CMD_EFX_EFFECT_SET, 0u, &eff, sizeof(eff), 0, nullptr);
    DxcaCmdEfxSlotPayload slot{kFxAuxSlotBase + (auxSlot_ - 1u), effId, 1.0f, 1u};
    winedxca_submit_packet(DXCA_CMD_EFX_SLOT_SET, 0u, &slot, sizeof(slot), 0, nullptr);
  }

 private:
  dxca::protocol::TryAddRefCounter refCount_{1};
  DxcaDirectSoundBuffer* owner_ = nullptr;
  uint32_t auxSlot_ = 0u;
  DSFXEcho params_{50.0f, 50.0f, 500.0f, 500.0f, 0};
};

class DxcaFxDistortion final : public IDirectSoundFXDistortion, public DxcaFxNode {
 public:
  DxcaFxDistortion(DxcaDirectSoundBuffer* owner, uint32_t auxSlot)
      : owner_(owner), auxSlot_(auxSlot) {}

  HRESULT WINAPI QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IDirectSoundFXDistortion)) {
      *ppv = static_cast<IDirectSoundFXDistortion*>(this);
      AddRef();
      return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
  }
  ULONG WINAPI AddRef() override { return static_cast<ULONG>(refCount_.addRef()); }
  ULONG WINAPI Release() override {
    const int32_t next = refCount_.release();
    if (next == 0) delete this;
    return static_cast<ULONG>(next);
  }
  HRESULT WINAPI SetAllParameters(const DSFXDistortion* p) override {
    if (!p || !dxca::dsound::validateDsfxDistortion(p->fGain, p->fEdge, p->fPostEQCenterFrequency,
                                                    p->fPostEQBandwidth, p->fPreLowpassCutoff)) {
      return DSERR_INVALIDPARAM;
    }
    params_ = *p;
    pushToUnix();
    return DS_OK;
  }
  HRESULT WINAPI GetAllParameters(DSFXDistortion* p) override {
    if (!p) return DSERR_INVALIDPARAM;
    *p = params_;
    return DS_OK;
  }

  HRESULT QueryFxInterface(REFIID riid, void** ppv) override { return QueryInterface(riid, ppv); }
  ULONG AddRefFx() override { return AddRef(); }
  ULONG ReleaseFx() override { return Release(); }
  REFCLSID clsid() const noexcept override { return GUID_DSFX_STANDARD_DISTORTION; }
  uint32_t auxSlot() const noexcept override { return auxSlot_; }
  void setAuxSlot(uint32_t slot) noexcept override { auxSlot_ = slot; }
  void detachOwner() noexcept override { owner_ = nullptr; }
  void pushToUnix() override {
    if (!owner_ || auxSlot_ == 0u || auxSlot_ > 4u) return;
    const uint32_t effId = kFxEffectBaseId + (auxSlot_ - 1u);
    const DxcaCmdEfxEffectPayload eff = dxca::dsound::lowerDsfxDistortion(
        effId, params_.fGain, params_.fEdge, params_.fPostEQCenterFrequency,
        params_.fPostEQBandwidth, params_.fPreLowpassCutoff);
    winedxca_submit_packet(DXCA_CMD_EFX_EFFECT_SET, 0u, &eff, sizeof(eff), 0, nullptr);
    DxcaCmdEfxSlotPayload slot{kFxAuxSlotBase + (auxSlot_ - 1u), effId, 1.0f, 1u};
    winedxca_submit_packet(DXCA_CMD_EFX_SLOT_SET, 0u, &slot, sizeof(slot), 0, nullptr);
  }

 private:
  dxca::protocol::TryAddRefCounter refCount_{1};
  DxcaDirectSoundBuffer* owner_ = nullptr;
  uint32_t auxSlot_ = 0u;
  DSFXDistortion params_{-18.0f, 15.0f, 2400.0f, 2400.0f, 8000.0f};
};

class DxcaFxCompressor final : public IDirectSoundFXCompressor, public DxcaFxNode {
 public:
  DxcaFxCompressor(DxcaDirectSoundBuffer* owner, uint32_t auxSlot)
      : owner_(owner), auxSlot_(auxSlot) {}

  HRESULT WINAPI QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IDirectSoundFXCompressor)) {
      *ppv = static_cast<IDirectSoundFXCompressor*>(this);
      AddRef();
      return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
  }
  ULONG WINAPI AddRef() override { return static_cast<ULONG>(refCount_.addRef()); }
  ULONG WINAPI Release() override {
    const int32_t next = refCount_.release();
    if (next == 0) delete this;
    return static_cast<ULONG>(next);
  }
  HRESULT WINAPI SetAllParameters(const DSFXCompressor* p) override {
    if (!p || !dxca::dsound::validateDsfxCompressor(p->fGain, p->fAttack, p->fRelease,
                                                    p->fThreshold, p->fRatio, p->fPredelay)) {
      return DSERR_INVALIDPARAM;
    }
    params_ = *p;
    pushToUnix();
    return DS_OK;
  }
  HRESULT WINAPI GetAllParameters(DSFXCompressor* p) override {
    if (!p) return DSERR_INVALIDPARAM;
    *p = params_;
    return DS_OK;
  }

  HRESULT QueryFxInterface(REFIID riid, void** ppv) override { return QueryInterface(riid, ppv); }
  ULONG AddRefFx() override { return AddRef(); }
  ULONG ReleaseFx() override { return Release(); }
  REFCLSID clsid() const noexcept override { return GUID_DSFX_STANDARD_COMPRESSOR; }
  uint32_t auxSlot() const noexcept override { return auxSlot_; }
  void setAuxSlot(uint32_t slot) noexcept override { auxSlot_ = slot; }
  void detachOwner() noexcept override { owner_ = nullptr; }
  void pushToUnix() override {
    if (!owner_ || auxSlot_ == 0u || auxSlot_ > 4u) return;
    const uint32_t effId = kFxEffectBaseId + (auxSlot_ - 1u);
    const DxcaCmdEfxEffectPayload eff = dxca::dsound::lowerDsfxCompressor(
        effId, params_.fGain, params_.fAttack, params_.fRelease, params_.fThreshold, params_.fRatio);
    winedxca_submit_packet(DXCA_CMD_EFX_EFFECT_SET, 0u, &eff, sizeof(eff), 0, nullptr);
    DxcaCmdEfxSlotPayload slot{kFxAuxSlotBase + (auxSlot_ - 1u), effId, 1.0f, 1u};
    winedxca_submit_packet(DXCA_CMD_EFX_SLOT_SET, 0u, &slot, sizeof(slot), 0, nullptr);
  }

 private:
  dxca::protocol::TryAddRefCounter refCount_{1};
  DxcaDirectSoundBuffer* owner_ = nullptr;
  uint32_t auxSlot_ = 0u;
  DSFXCompressor params_{0.0f, 10.0f, 200.0f, -20.0f, 3.0f, 4.0f};
};

class DxcaFxParamEq final : public IDirectSoundFXParamEq, public DxcaFxNode {
 public:
  DxcaFxParamEq(DxcaDirectSoundBuffer* owner, uint32_t auxSlot)
      : owner_(owner), auxSlot_(auxSlot) {}

  HRESULT WINAPI QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IDirectSoundFXParamEq)) {
      *ppv = static_cast<IDirectSoundFXParamEq*>(this);
      AddRef();
      return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
  }
  ULONG WINAPI AddRef() override { return static_cast<ULONG>(refCount_.addRef()); }
  ULONG WINAPI Release() override {
    const int32_t next = refCount_.release();
    if (next == 0) delete this;
    return static_cast<ULONG>(next);
  }
  HRESULT WINAPI SetAllParameters(const DSFXParamEq* p) override {
    if (!p || !dxca::dsound::validateDsfxParamEq(p->fCenter, p->fBandwidth, p->fGain)) {
      return DSERR_INVALIDPARAM;
    }
    params_ = *p;
    pushToUnix();
    return DS_OK;
  }
  HRESULT WINAPI GetAllParameters(DSFXParamEq* p) override {
    if (!p) return DSERR_INVALIDPARAM;
    *p = params_;
    return DS_OK;
  }

  HRESULT QueryFxInterface(REFIID riid, void** ppv) override { return QueryInterface(riid, ppv); }
  ULONG AddRefFx() override { return AddRef(); }
  ULONG ReleaseFx() override { return Release(); }
  REFCLSID clsid() const noexcept override { return GUID_DSFX_STANDARD_PARAMEQ; }
  uint32_t auxSlot() const noexcept override { return auxSlot_; }
  void setAuxSlot(uint32_t slot) noexcept override { auxSlot_ = slot; }
  void detachOwner() noexcept override { owner_ = nullptr; }
  void pushToUnix() override {
    if (!owner_ || auxSlot_ == 0u || auxSlot_ > 4u) return;
    const uint32_t effId = kFxEffectBaseId + (auxSlot_ - 1u);
    const DxcaCmdEfxEffectPayload eff =
        dxca::dsound::lowerDsfxParamEq(effId, params_.fCenter, params_.fBandwidth, params_.fGain);
    winedxca_submit_packet(DXCA_CMD_EFX_EFFECT_SET, 0u, &eff, sizeof(eff), 0, nullptr);
    DxcaCmdEfxSlotPayload slot{kFxAuxSlotBase + (auxSlot_ - 1u), effId, 1.0f, 1u};
    winedxca_submit_packet(DXCA_CMD_EFX_SLOT_SET, 0u, &slot, sizeof(slot), 0, nullptr);
  }

 private:
  dxca::protocol::TryAddRefCounter refCount_{1};
  DxcaDirectSoundBuffer* owner_ = nullptr;
  uint32_t auxSlot_ = 0u;
  DSFXParamEq params_{8000.0f, 12.0f, 0.0f};
};

class DxcaFxWavesReverb final : public IDirectSoundFXWavesReverb, public DxcaFxNode {
 public:
  DxcaFxWavesReverb(DxcaDirectSoundBuffer* owner, uint32_t auxSlot)
      : owner_(owner), auxSlot_(auxSlot) {}

  HRESULT WINAPI QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IDirectSoundFXWavesReverb)) {
      *ppv = static_cast<IDirectSoundFXWavesReverb*>(this);
      AddRef();
      return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
  }
  ULONG WINAPI AddRef() override { return static_cast<ULONG>(refCount_.addRef()); }
  ULONG WINAPI Release() override {
    const int32_t next = refCount_.release();
    if (next == 0) delete this;
    return static_cast<ULONG>(next);
  }
  HRESULT WINAPI SetAllParameters(const DSFXWavesReverb* p) override {
    if (!p || !dxca::dsound::validateDsfxWavesReverb(p->fInGain, p->fReverbMix, p->fReverbTime,
                                                     p->fHighFreqRTRatio)) {
      return DSERR_INVALIDPARAM;
    }
    params_ = *p;
    pushToUnix();
    return DS_OK;
  }
  HRESULT WINAPI GetAllParameters(DSFXWavesReverb* p) override {
    if (!p) return DSERR_INVALIDPARAM;
    *p = params_;
    return DS_OK;
  }

  HRESULT QueryFxInterface(REFIID riid, void** ppv) override { return QueryInterface(riid, ppv); }
  ULONG AddRefFx() override { return AddRef(); }
  ULONG ReleaseFx() override { return Release(); }
  REFCLSID clsid() const noexcept override { return GUID_DSFX_WAVES_REVERB; }
  uint32_t auxSlot() const noexcept override { return auxSlot_; }
  void setAuxSlot(uint32_t slot) noexcept override { auxSlot_ = slot; }
  void detachOwner() noexcept override { owner_ = nullptr; }
  void pushToUnix() override {
    if (!owner_ || auxSlot_ == 0u || auxSlot_ > 4u) return;
    const uint32_t effId = kFxEffectBaseId + (auxSlot_ - 1u);
    const DxcaCmdEfxEffectPayload eff = dxca::dsound::lowerDsfxWavesReverb(
        effId, params_.fInGain, params_.fReverbMix, params_.fReverbTime,
        params_.fHighFreqRTRatio);
    winedxca_submit_packet(DXCA_CMD_EFX_EFFECT_SET, 0u, &eff, sizeof(eff), 0, nullptr);
    DxcaCmdEfxSlotPayload slot{kFxAuxSlotBase + (auxSlot_ - 1u), effId, 1.0f, 1u};
    winedxca_submit_packet(DXCA_CMD_EFX_SLOT_SET, 0u, &slot, sizeof(slot), 0, nullptr);
  }

 private:
  dxca::protocol::TryAddRefCounter refCount_{1};
  DxcaDirectSoundBuffer* owner_ = nullptr;
  uint32_t auxSlot_ = 0u;
  DSFXWavesReverb params_{0.0f, 0.0f, 1000.0f, 0.001f};
};

class DxcaFxI3dl2Reverb final : public IDirectSoundFXI3DL2Reverb, public DxcaFxNode {
 public:
  DxcaFxI3dl2Reverb(DxcaDirectSoundBuffer* owner, uint32_t auxSlot)
      : owner_(owner), auxSlot_(auxSlot) {}

  HRESULT WINAPI QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IDirectSoundFXI3DL2Reverb)) {
      *ppv = static_cast<IDirectSoundFXI3DL2Reverb*>(this);
      AddRef();
      return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
  }
  ULONG WINAPI AddRef() override { return static_cast<ULONG>(refCount_.addRef()); }
  ULONG WINAPI Release() override {
    const int32_t next = refCount_.release();
    if (next == 0) delete this;
    return static_cast<ULONG>(next);
  }
  HRESULT WINAPI SetAllParameters(LPCDSFXI3DL2Reverb p) override {
    if (!p || !dxca::dsound::validateDsfxI3dl2Reverb(
                  p->lRoom, p->lRoomHF, p->flRoomRolloffFactor, p->flDecayTime, p->flDecayHFRatio,
                  p->lReflections, p->flReflectionsDelay, p->lReverb, p->flReverbDelay,
                  p->flDiffusion, p->flDensity, p->flHFReference)) {
      return DSERR_INVALIDPARAM;
    }
    params_ = *p;
    pushToUnix();
    return DS_OK;
  }
  HRESULT WINAPI GetAllParameters(LPDSFXI3DL2Reverb p) override {
    if (!p) return DSERR_INVALIDPARAM;
    *p = params_;
    return DS_OK;
  }
  HRESULT WINAPI SetPreset(DWORD dwPreset) override {
    if (!dxca::dsound::validateI3dl2PresetAndQuality(dwPreset, quality_)) {
      return DSERR_INVALIDPARAM;
    }
    preset_ = dwPreset;
    const auto p = dxca::dsound::lookupI3dl2EnvPreset(dwPreset);
    params_.lRoom = static_cast<LONG>(p.roomMb);
    params_.lRoomHF = static_cast<LONG>(p.roomHfMb);
    params_.flRoomRolloffFactor = 0.0f;
    params_.flDecayTime = static_cast<float>(p.decayTimeMs) * 0.001f;
    params_.flDecayHFRatio = static_cast<float>(p.decayHfRatioMilli) * 0.001f;
    params_.lReflections = static_cast<LONG>(p.reflMb);
    params_.flReflectionsDelay = static_cast<float>(p.reflDelayUs) * 1.0e-6f;
    params_.lReverb = static_cast<LONG>(p.reverbMb);
    params_.flReverbDelay = static_cast<float>(p.reverbDelayUs) * 1.0e-6f;
    params_.flDiffusion = static_cast<float>(p.diffusionMilli) * 0.1f;
    params_.flDensity = static_cast<float>(p.densityMilli) * 0.1f;
    params_.flHFReference = 5000.0f;
    pushToUnix();
    return DS_OK;
  }
  HRESULT WINAPI GetPreset(DWORD* pdwPreset) override {
    if (!pdwPreset) return DSERR_INVALIDPARAM;
    *pdwPreset = preset_;
    return DS_OK;
  }
  HRESULT WINAPI SetQuality(LONG lQuality) override {
    if (!dxca::dsound::validateI3dl2PresetAndQuality(preset_, lQuality)) {
      return DSERR_INVALIDPARAM;
    }
    quality_ = lQuality;
    return DS_OK;
  }
  HRESULT WINAPI GetQuality(LONG* plQuality) override {
    if (!plQuality) return DSERR_INVALIDPARAM;
    *plQuality = quality_;
    return DS_OK;
  }

  HRESULT QueryFxInterface(REFIID riid, void** ppv) override { return QueryInterface(riid, ppv); }
  ULONG AddRefFx() override { return AddRef(); }
  ULONG ReleaseFx() override { return Release(); }
  REFCLSID clsid() const noexcept override { return GUID_DSFX_STANDARD_I3DL2REVERB; }
  uint32_t auxSlot() const noexcept override { return auxSlot_; }
  void setAuxSlot(uint32_t slot) noexcept override { auxSlot_ = slot; }
  void detachOwner() noexcept override { owner_ = nullptr; }
  void pushToUnix() override {
    if (!owner_ || auxSlot_ == 0u || auxSlot_ > 4u) return;
    const uint32_t effId = kFxEffectBaseId + (auxSlot_ - 1u);
    const DxcaCmdEfxEffectPayload eff = dxca::dsound::lowerDsfxI3dl2Reverb(
        effId, params_.lRoom, params_.lRoomHF, params_.flRoomRolloffFactor, params_.flDecayTime,
        params_.flDecayHFRatio, params_.lReflections, params_.flReflectionsDelay, params_.lReverb,
        params_.flReverbDelay, params_.flDiffusion, params_.flDensity);
    winedxca_submit_packet(DXCA_CMD_EFX_EFFECT_SET, 0u, &eff, sizeof(eff), 0, nullptr);
    DxcaCmdEfxSlotPayload slot{kFxAuxSlotBase + (auxSlot_ - 1u), effId, 1.0f, 1u};
    winedxca_submit_packet(DXCA_CMD_EFX_SLOT_SET, 0u, &slot, sizeof(slot), 0, nullptr);
  }

 private:
  dxca::protocol::TryAddRefCounter refCount_{1};
  DxcaDirectSoundBuffer* owner_ = nullptr;
  uint32_t auxSlot_ = 0u;
  DWORD preset_ = 0u;
  LONG quality_ = 2;
  DSFXI3DL2Reverb params_{-1000, -100, 0.0f, 1.49f, 0.83f, -2602, 0.007f, 200, 0.011f, 100.0f, 100.0f, 5000.0f};
};

class DxcaMemMediaBuffer final : public IMediaBuffer {
 public:
  DxcaMemMediaBuffer(BYTE* ptr, DWORD len, DWORD cap) : ptr_(ptr), len_(len), cap_(cap) {}
  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IMediaBuffer)) {
      *ppv = static_cast<IMediaBuffer*>(this);
      AddRef();
      return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
  }
  ULONG STDMETHODCALLTYPE AddRef() override { return static_cast<ULONG>(ref_.addRef()); }
  ULONG STDMETHODCALLTYPE Release() override {
    const int32_t next = ref_.release();
    if (next == 0) delete this;
    return static_cast<ULONG>(next);
  }
  HRESULT STDMETHODCALLTYPE SetLength(DWORD cbLen) override {
    if (cbLen > cap_) return E_INVALIDARG;
    len_ = cbLen;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetMaxLength(DWORD* pcbMax) override {
    if (!pcbMax) return E_POINTER;
    *pcbMax = cap_;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetBufferAndLength(BYTE** ppBuf, DWORD* pcbLen) override {
    if (ppBuf) *ppBuf = ptr_;
    if (pcbLen) *pcbLen = len_;
    return S_OK;
  }

 private:
  dxca::protocol::TryAddRefCounter ref_{1};
  BYTE* ptr_;
  DWORD len_;
  DWORD cap_;
};

class DxcaFxCustomDmo final : public DxcaFxNode {
 public:
  static DxcaFxCustomDmo* create(REFCLSID clsid,
                                 DxcaDirectSoundBuffer* owner,
                                 uint32_t auxSlot,
                                 const WAVEFORMATEX* wfx) {
    IMediaObjectInPlace* inPlace = nullptr;
    IMediaObject* dmo = nullptr;
    if (FAILED(CoCreateInstance(clsid, nullptr, CLSCTX_INPROC_SERVER, IID_IMediaObjectInPlace,
                                reinterpret_cast<void**>(&inPlace)))) {
      inPlace = nullptr;
      if (FAILED(CoCreateInstance(clsid, nullptr, CLSCTX_INPROC_SERVER, IID_IMediaObject,
                                  reinterpret_cast<void**>(&dmo)))) {
        return nullptr;
      }
    }
    if (!dmo && inPlace) {
      inPlace->QueryInterface(IID_IMediaObject, reinterpret_cast<void**>(&dmo));
    }
    if (dmo && wfx) {
      static constexpr GUID kMtAudio = {
          0x73647561u, 0x0000u, 0x0010u, {0x80u, 0x00u, 0x00u, 0xAAu, 0x00u, 0x38u, 0x9Bu, 0x71u}};
      static constexpr GUID kStPcm = {
          0x00000001u, 0x0000u, 0x0010u, {0x80u, 0x00u, 0x00u, 0xAAu, 0x00u, 0x38u, 0x9Bu, 0x71u}};
      static constexpr GUID kStFloat = {
          0x00000003u, 0x0000u, 0x0010u, {0x80u, 0x00u, 0x00u, 0xAAu, 0x00u, 0x38u, 0x9Bu, 0x71u}};
      static constexpr GUID kFmtWfx = {
          0x05589F81u, 0xC356u, 0x11CEu, {0xBFu, 0x01u, 0x00u, 0xAAu, 0x00u, 0x55u, 0x59u, 0x5Au}};
      WAVEFORMATEX copyWfx = *wfx;
      copyWfx.cbSize = 0u;
      DMO_MEDIA_TYPE mt{};
      mt.majortype = kMtAudio;
      mt.subtype = (copyWfx.wFormatTag == WAVE_FORMAT_IEEE_FLOAT) ? kStFloat : kStPcm;
      mt.bFixedSizeSamples = TRUE;
      mt.lSampleSize = std::max<ULONG>(copyWfx.nBlockAlign, 1u);
      mt.formattype = kFmtWfx;
      mt.cbFormat = sizeof(WAVEFORMATEX);
      mt.pbFormat = reinterpret_cast<BYTE*>(&copyWfx);
      const HRESULT hrIn = dmo->SetInputType(0u, &mt, 0u);
      const HRESULT hrOut = dmo->SetOutputType(0u, &mt, 0u);
      if (FAILED(hrIn) || FAILED(hrOut)) {
        dmo->Release();
        if (inPlace) inPlace->Release();
        return nullptr;
      }
      dmo->AllocateStreamingResources();
    }
    const DWORD avgBps = (wfx && wfx->nAvgBytesPerSec > 0u) ? wfx->nAvgBytesPerSec : 176400u;
    return new (std::nothrow) DxcaFxCustomDmo(clsid, owner, auxSlot, inPlace, dmo, avgBps);
  }

  ~DxcaFxCustomDmo() override {
    if (dmo_) dmo_->Release();
    if (inPlace_) inPlace_->Release();
  }

  HRESULT QueryFxInterface(REFIID riid, void** ppv) override {
    if (dmo_) {
      return dmo_->QueryInterface(riid, ppv);
    }
    if (inPlace_) {
      return inPlace_->QueryInterface(riid, ppv);
    }
    return E_NOINTERFACE;
  }
  ULONG AddRefFx() override { return static_cast<ULONG>(refCount_.addRef()); }
  ULONG ReleaseFx() override {
    const int32_t next = refCount_.release();
    if (next == 0) {
      delete this;
      return 0u;
    }
    return static_cast<ULONG>(next);
  }
  REFCLSID clsid() const noexcept override { return clsid_; }
  uint32_t auxSlot() const noexcept override { return auxSlot_; }
  void setAuxSlot(uint32_t slot) noexcept override { auxSlot_ = slot; }
  void detachOwner() noexcept override { owner_ = nullptr; }
  void pushToUnix() override {}

  void processInPlace(uint8_t* data, uint32_t bytes, uint64_t startByteOffset) override {
    if (!data || bytes == 0u) return;
    const REFERENCE_TIME refTs = static_cast<REFERENCE_TIME>(
        (startByteOffset * 10000000ull) / std::max<uint32_t>(1u, avgBytesPerSec_));
    if (inPlace_) {
      inPlace_->Process(bytes, data, refTs, DMO_INPLACE_NORMAL);
      return;
    }
    if (dmo_) {
      std::vector<uint8_t> outVec(bytes, 0u);
      auto* inBuf = new (std::nothrow) DxcaMemMediaBuffer(data, bytes, bytes);
      auto* outBuf = new (std::nothrow) DxcaMemMediaBuffer(outVec.data(), 0u, bytes);
      if (inBuf && outBuf) {
        if (SUCCEEDED(dmo_->ProcessInput(0u, inBuf, 0u, refTs, 0))) {
          DMO_OUTPUT_DATA_BUFFER odb{outBuf, 0u, 0, 0};
          DWORD status = 0u;
          if (SUCCEEDED(dmo_->ProcessOutput(0u, 1u, &odb, &status))) {
            BYTE* outPtr = nullptr;
            DWORD outLen = 0u;
            if (SUCCEEDED(outBuf->GetBufferAndLength(&outPtr, &outLen)) && outPtr && outLen > 0u) {
              std::memcpy(data, outPtr, std::min<DWORD>(bytes, outLen));
            }
          }
        }
      }
      if (inBuf) inBuf->Release();
      if (outBuf) outBuf->Release();
    }
  }

 private:
  DxcaFxCustomDmo(REFCLSID clsid,
                  DxcaDirectSoundBuffer* owner,
                  uint32_t auxSlot,
                  IMediaObjectInPlace* inPlace,
                  IMediaObject* dmo,
                  DWORD avgBps)
      : clsid_(clsid),
        owner_(owner),
        auxSlot_(auxSlot),
        inPlace_(inPlace),
        dmo_(dmo),
        avgBytesPerSec_(avgBps) {}

  dxca::protocol::TryAddRefCounter refCount_{1};
  GUID clsid_{};
  DxcaDirectSoundBuffer* owner_ = nullptr;
  uint32_t auxSlot_ = 0u;
  IMediaObjectInPlace* inPlace_ = nullptr;
  IMediaObject* dmo_ = nullptr;
  DWORD avgBytesPerSec_ = 176400u;
};

DxcaFxNode* createDsfxNode(
    REFCLSID clsid, DxcaDirectSoundBuffer* owner, uint32_t auxSlot, const WAVEFORMATEX* wfx) {
  if (IsEqualGUID(clsid, GUID_DSFX_STANDARD_GARGLE))
    return new (std::nothrow) DxcaFxGargle(owner, auxSlot);
  if (IsEqualGUID(clsid, GUID_DSFX_STANDARD_CHORUS))
    return new (std::nothrow) DxcaFxChorus(owner, auxSlot);
  if (IsEqualGUID(clsid, GUID_DSFX_STANDARD_FLANGER))
    return new (std::nothrow) DxcaFxFlanger(owner, auxSlot);
  if (IsEqualGUID(clsid, GUID_DSFX_STANDARD_ECHO))
    return new (std::nothrow) DxcaFxEcho(owner, auxSlot);
  if (IsEqualGUID(clsid, GUID_DSFX_STANDARD_DISTORTION))
    return new (std::nothrow) DxcaFxDistortion(owner, auxSlot);
  if (IsEqualGUID(clsid, GUID_DSFX_STANDARD_COMPRESSOR))
    return new (std::nothrow) DxcaFxCompressor(owner, auxSlot);
  if (IsEqualGUID(clsid, GUID_DSFX_STANDARD_PARAMEQ))
    return new (std::nothrow) DxcaFxParamEq(owner, auxSlot);
  if (IsEqualGUID(clsid, GUID_DSFX_WAVES_REVERB))
    return new (std::nothrow) DxcaFxWavesReverb(owner, auxSlot);
  if (IsEqualGUID(clsid, GUID_DSFX_STANDARD_I3DL2REVERB))
    return new (std::nothrow) DxcaFxI3dl2Reverb(owner, auxSlot);
  return DxcaFxCustomDmo::create(clsid, owner, auxSlot, wfx);
}

void DxcaDirectSoundBuffer::clearFxChain() {
  for (DxcaFxNode* node : fxChain_) {
    if (node) {
      const uint32_t slot = node->auxSlot();
      if (slot >= 1u && slot <= 4u) {
        DxcaCmdEfxSlotPayload clearSlot{kFxAuxSlotBase + (slot - 1u), 0u, 0.0f, 0u};
        winedxca_submit_packet(DXCA_CMD_EFX_SLOT_SET, 0u, &clearSlot, sizeof(clearSlot), 0, nullptr);
        gState.freeFxSlot(slot);
        node->setAuxSlot(0u);
      }
      node->detachOwner();
      node->ReleaseFx();
    }
  }
  fxChain_.clear();
}

HRESULT WINAPI DxcaDirectSoundBuffer::SetFX(DWORD dwEffectsCount,
                                            LPDSEFFECTDESC pDSFXDesc,
                                            LPDWORD pdwResultCodes) {
  dxca::protocol::ScopedHierarchicalCs bufLock(&cs_, dxca::protocol::LockLevel::Voice);
  DWORD curPlay = 0u;
  DWORD curWrite = 0u;
  bool curPlaying = false;
  if (!isPrimary_) {
    readCursorAndStateLocked(curPlay, curWrite, curPlaying);
  }
  bool hasLocks = false;
  if (slab_) {
    dxca::protocol::ScopedHierarchicalCs slabLock(&slab_->cs, dxca::protocol::LockLevel::Xapo);
    hasLocks = !slab_->activeLocks.empty();
  }
  const uint32_t pre = dxca::dsound::validateSetFxPreconditions(
      isPrimary_, (flags_ & DSBCAPS_CTRLFX) != 0u, curPlaying, hasLocks, dwEffectsCount,
      pDSFXDesc != nullptr, pdwResultCodes != nullptr);
  if (pre != 0u) {
    if (pre == 1u) return DSERR_CONTROLUNAVAIL;
    if (pre == 2u) return DSERR_INVALIDCALL;
    return DSERR_INVALIDPARAM;
  }
  if (dwEffectsCount == 0u) {
    clearFxChain();
    bufLock.unlock();
    pushVoiceParams();
    return DS_OK;
  }

  bool anyBadParam = false;
  bool anyUnknown = false;
  std::vector<DxcaFxNode*> created;
  created.reserve(dwEffectsCount);
  for (DWORD i = 0u; i < dwEffectsCount; ++i) {
    const uint32_t clsPre = dxca::dsound::classifyDsEffectDesc(
        pDSFXDesc[i].dwSize, static_cast<uint32_t>(sizeof(DSEFFECTDESC)), pDSFXDesc[i].dwFlags,
        static_cast<uint32_t>(pDSFXDesc[i].dwReserved1),
        static_cast<uint32_t>(pDSFXDesc[i].dwReserved2), true);
    if (clsPre != 0u) {
      if (pdwResultCodes) pdwResultCodes[i] = DSFXR_FAILED;
      anyBadParam = true;
      continue;
    }
    DxcaFxNode* node = createDsfxNode(
        pDSFXDesc[i].guidDSFXClass, this, 0u, slab_ ? &slab_->fmt.Format : nullptr);
    const uint32_t clsFinal = dxca::dsound::classifyDsEffectDesc(
        pDSFXDesc[i].dwSize, static_cast<uint32_t>(sizeof(DSEFFECTDESC)), pDSFXDesc[i].dwFlags,
        static_cast<uint32_t>(pDSFXDesc[i].dwReserved1),
        static_cast<uint32_t>(pDSFXDesc[i].dwReserved2), node != nullptr);
    if (clsFinal != 0u || !node) {
      if (node) {
        node->detachOwner();
        node->ReleaseFx();
      }
      if (pdwResultCodes) pdwResultCodes[i] = (clsFinal == 2u) ? DSFXR_UNKNOWN : DSFXR_FAILED;
      anyUnknown = true;
      continue;
    }
    created.push_back(node);
    if (pdwResultCodes) {
      pdwResultCodes[i] = DSFXR_LOCSOFTWARE;
    }
  }
  if (anyBadParam || anyUnknown) {
    for (DxcaFxNode* n : created) {
      n->detachOwner();
      n->ReleaseFx();
    }
    return anyBadParam ? DSERR_INVALIDPARAM : DSERR_OBJECTNOTFOUND;
  }
  clearFxChain();
  for (DxcaFxNode* n : created) {
    n->setAuxSlot(gState.allocFxSlot());
    n->pushToUnix();
  }
  fxChain_ = std::move(created);
  bufLock.unlock();
  pushVoiceParams();
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSoundBuffer::AcquireResources(DWORD dwFlags,
                                                       DWORD dwEffectsCount,
                                                       LPDWORD pdwResultCodes) {
  dxca::protocol::ScopedHierarchicalCs bufLock(&cs_, dxca::protocol::LockLevel::Voice);
  const uint32_t verdict = dxca::dsound::validateAcquireResources(
      isPrimary_, (flags_ & DSBCAPS_CTRLFX) != 0u, (flags_ & DSBCAPS_LOCDEFER) != 0u, dwFlags,
      dwEffectsCount, static_cast<uint32_t>(fxChain_.size()), pdwResultCodes != nullptr);
  if (verdict != 0u) {
    if (verdict == 1u) return DSERR_CONTROLUNAVAIL;
    if (verdict == 2u) return DSERR_INVALIDCALL;
    return DSERR_INVALIDPARAM;
  }
  for (DWORD i = 0u; i < dwEffectsCount; ++i) {
    pdwResultCodes[i] = fxChain_[i] ? DSFXR_LOCSOFTWARE : DSFXR_UNALLOCATED;
  }
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSoundBuffer::GetObjectInPath(REFGUID rguidObject,
                                                      DWORD dwIndex,
                                                      REFGUID rguidInterface,
                                                      LPVOID* ppObject) {
  if (!ppObject) {
    return DSERR_INVALIDPARAM;
  }
  *ppObject = nullptr;
  if (isPrimary_ || (flags_ & DSBCAPS_CTRLFX) == 0u) {
    return DSERR_CONTROLUNAVAIL;
  }
  dxca::protocol::ScopedHierarchicalCs bufLock(&cs_, dxca::protocol::LockLevel::Voice);
  DWORD matchIdx = 0u;
  const bool anyObj = IsEqualGUID(rguidObject, GUID_All_Objects);
  for (DxcaFxNode* node : fxChain_) {
    if (!node) continue;
    if (anyObj || IsEqualGUID(node->clsid(), rguidObject)) {
      if (matchIdx == dwIndex) {
        return node->QueryFxInterface(rguidInterface, ppObject);
      }
      ++matchIdx;
    }
  }
  return DSERR_OBJECTNOTFOUND;
}

void DxcaDirectSoundBuffer::pollNotifyTick() {
  std::vector<HANDLE> toSignal;
  {
    dxca::protocol::ScopedHierarchicalCs bufLock(&cs_, dxca::protocol::LockLevel::Voice);
    if (notifies_.empty() || !slab_ || isPrimary_) {
      return;
    }
    const uint32_t prevPos = lastNotifyPos_;
    const bool wasPlaying = notifyWasPlaying_;

    DWORD curPos = prevPos;
    DWORD curWrite = prevPos;
    bool curPlaying = false;
    readCursorAndStateLocked(curPos, curWrite, curPlaying);

    const std::string_view prevState =
        wasPlaying ? (looping_ ? "PlayingLoop" : "PlayingOneShot") : "Stopped";
    const std::string_view evtName =
        (wasPlaying && !curPlaying) ? (looping_ ? "StopCall" : "OneShotEob") : "Advance";
    const auto tr = dxca::dsound::stepDsNotifyProtocol(prevState, evtName);

    if (wasPlaying || curPlaying) {
      for (const auto& n : notifies_) {
        if (!n.hEventNotify) {
          continue;
        }
        if (n.dwOffset == static_cast<DWORD>(DSBPN_OFFSETSTOP)) {
          if (tr.firesOffsetStop) {
            toSignal.push_back(n.hEventNotify);
          }
        } else if (curPos != prevPos &&
                   dxca::dsound::notifyOffsetCrossedSafe(prevPos, curPos, n.dwOffset,
                                                         slab_->byteSize, !tr.suppressZeroCross,
                                                         curPlaying)) {
          toSignal.push_back(n.hEventNotify);
        }
      }
    }

    lastNotifyPos_ = curPos;
    notifyWasPlaying_ = curPlaying;
  }

  for (HANDLE ev : toSignal) {
    SetEvent(ev);
  }
}

// --- COM tearoffs forwarding to DxcaDirectSoundBuffer / DxcaDirectSound ---

HRESULT WINAPI DxcaDirectSoundBuffer::ListenerTearoff::QueryInterface(REFIID riid, void** ppv) {
  return owner_->QueryInterface(riid, ppv);
}
ULONG WINAPI DxcaDirectSoundBuffer::ListenerTearoff::AddRef() {
  return owner_->addRefInterface(owner_->refListener_);
}
ULONG WINAPI DxcaDirectSoundBuffer::ListenerTearoff::Release() {
  return owner_->releaseInterface(owner_->refListener_);
}

HRESULT WINAPI DxcaDirectSoundBuffer::ListenerTearoff::GetAllParameters(LPDS3DLISTENER lp) {
  if (!lp ||
      !dxca::dsound::validateDsStructSize(lp->dwSize,
                                          static_cast<uint32_t>(sizeof(DS3DLISTENER)))) {
    return DSERR_INVALIDPARAM;
  }
  auto* ds = owner_->device_;
  dxca::protocol::ScopedHierarchicalCs devLock(&ds->cs_, dxca::protocol::LockLevel::Lifecycle);
  *lp = ds->listenerCommitted_;
  return DS_OK;
}
HRESULT WINAPI DxcaDirectSoundBuffer::ListenerTearoff::GetDistanceFactor(LPD3DVALUE v) {
  if (!v) return DSERR_INVALIDPARAM;
  auto* ds = owner_->device_;
  dxca::protocol::ScopedHierarchicalCs devLock(&ds->cs_, dxca::protocol::LockLevel::Lifecycle);
  *v = ds->listenerCommitted_.flDistanceFactor;
  return DS_OK;
}
HRESULT WINAPI DxcaDirectSoundBuffer::ListenerTearoff::GetDopplerFactor(LPD3DVALUE v) {
  if (!v) return DSERR_INVALIDPARAM;
  auto* ds = owner_->device_;
  dxca::protocol::ScopedHierarchicalCs devLock(&ds->cs_, dxca::protocol::LockLevel::Lifecycle);
  *v = ds->listenerCommitted_.flDopplerFactor;
  return DS_OK;
}
HRESULT WINAPI DxcaDirectSoundBuffer::ListenerTearoff::GetOrientation(LPD3DVECTOR f,
                                                                      LPD3DVECTOR t) {
  auto* ds = owner_->device_;
  dxca::protocol::ScopedHierarchicalCs devLock(&ds->cs_, dxca::protocol::LockLevel::Lifecycle);
  if (f) *f = ds->listenerCommitted_.vOrientFront;
  if (t) *t = ds->listenerCommitted_.vOrientTop;
  return DS_OK;
}
HRESULT WINAPI DxcaDirectSoundBuffer::ListenerTearoff::GetPosition(LPD3DVECTOR p) {
  if (!p) return DSERR_INVALIDPARAM;
  auto* ds = owner_->device_;
  dxca::protocol::ScopedHierarchicalCs devLock(&ds->cs_, dxca::protocol::LockLevel::Lifecycle);
  *p = ds->listenerCommitted_.vPosition;
  return DS_OK;
}
HRESULT WINAPI DxcaDirectSoundBuffer::ListenerTearoff::GetRolloffFactor(LPD3DVALUE v) {
  if (!v) return DSERR_INVALIDPARAM;
  auto* ds = owner_->device_;
  dxca::protocol::ScopedHierarchicalCs devLock(&ds->cs_, dxca::protocol::LockLevel::Lifecycle);
  *v = ds->listenerCommitted_.flRolloffFactor;
  return DS_OK;
}
HRESULT WINAPI DxcaDirectSoundBuffer::ListenerTearoff::GetVelocity(LPD3DVECTOR v) {
  if (!v) return DSERR_INVALIDPARAM;
  auto* ds = owner_->device_;
  dxca::protocol::ScopedHierarchicalCs devLock(&ds->cs_, dxca::protocol::LockLevel::Lifecycle);
  *v = ds->listenerCommitted_.vVelocity;
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSoundBuffer::ListenerTearoff::SetAllParameters(LPCDS3DLISTENER lp,
                                                                        DWORD dwApply) {
  if (!lp || !dxca::dsound::validateDs3dApply(dwApply) ||
      !dxca::dsound::validateDsStructSize(lp->dwSize,
                                          static_cast<uint32_t>(sizeof(DS3DLISTENER))) ||
      !isValidDs3dVec3(lp->vPosition) || !isValidDs3dVec3(lp->vVelocity) ||
      !areValidOrientationVecs(lp->vOrientFront, lp->vOrientTop) ||
      !std::isfinite(lp->flDistanceFactor) || !std::isfinite(lp->flDopplerFactor) ||
      !std::isfinite(lp->flRolloffFactor)) {
    return DSERR_INVALIDPARAM;
  }
  const int64_t dfMicro =
      (lp->flDistanceFactor > 0.0f)
          ? std::max<int64_t>(1, dxca::efx_ir::quantizeFiniteI64(lp->flDistanceFactor, 1.0e6, 1))
          : 0;
  if (!dxca::dsound::validateDs3dListenerScalars(
          dfMicro, dxca::efx_ir::quantizeFiniteI64(lp->flDopplerFactor, 1000.0, -1),
          dxca::efx_ir::quantizeFiniteI64(lp->flRolloffFactor, 1000.0, -1))) {
    return DSERR_INVALIDPARAM;
  }
  auto* ds = owner_->device_;
  bool needPush = false;
  bool refresh3d = false;
  {
    dxca::protocol::ScopedHierarchicalCs devLock(&ds->cs_, dxca::protocol::LockLevel::Lifecycle);
    ds->listenerDeferred_ = *lp;
    const auto tr = dxca::efx_ir::stepEaxDeferred(
        ds->listenerDirty_, (dwApply == DS3D_DEFERRED) ? "SetDeferred" : "SetImmediate");
    ds->listenerDirty_ = tr.nextDirty;
    if (tr.publishesLive) {
      refresh3d = (ds->listenerCommitted_.flRolloffFactor != lp->flRolloffFactor) ||
                  (ds->listenerCommitted_.vPosition.x != lp->vPosition.x) ||
                  (ds->listenerCommitted_.vPosition.y != lp->vPosition.y) ||
                  (ds->listenerCommitted_.vPosition.z != lp->vPosition.z);
      ds->listenerCommitted_ = *lp;
      needPush = true;
    }
  }
  if (needPush) {
    ds->pushListenerToUnix();
    if (refresh3d) {
      ds->refresh3DBuffers();
    }
  }
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSoundBuffer::ListenerTearoff::SetDistanceFactor(D3DVALUE v,
                                                                         DWORD dwApply) {
  if (!dxca::dsound::validateDs3dApply(dwApply) || !std::isfinite(v)) {
    return DSERR_INVALIDPARAM;
  }
  const int64_t dfMicro =
      (v > 0.0f) ? std::max<int64_t>(1, dxca::efx_ir::quantizeFiniteI64(v, 1.0e6, 1)) : 0;
  if (!dxca::dsound::validateDs3dListenerScalars(dfMicro, 0, 0)) {
    return DSERR_INVALIDPARAM;
  }
  auto* ds = owner_->device_;
  bool needPush = false;
  {
    dxca::protocol::ScopedHierarchicalCs devLock(&ds->cs_, dxca::protocol::LockLevel::Lifecycle);
    ds->listenerDeferred_.flDistanceFactor = v;
    if (dwApply == DS3D_DEFERRED) {
      ds->listenerDirty_ = dxca::efx_ir::stepEaxDeferred(ds->listenerDirty_, "SetDeferred").nextDirty;
    } else {
      ds->listenerCommitted_.flDistanceFactor = v;
      needPush = true;
    }
  }
  if (needPush) ds->pushListenerToUnix();
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSoundBuffer::ListenerTearoff::SetDopplerFactor(D3DVALUE v, DWORD dwApply) {
  if (!dxca::dsound::validateDs3dApply(dwApply) || !std::isfinite(v) ||
      !dxca::dsound::validateDs3dListenerScalars(
          1, dxca::efx_ir::quantizeFiniteI64(v, 1000.0, -1), 0)) {
    return DSERR_INVALIDPARAM;
  }
  auto* ds = owner_->device_;
  bool needPush = false;
  {
    dxca::protocol::ScopedHierarchicalCs devLock(&ds->cs_, dxca::protocol::LockLevel::Lifecycle);
    ds->listenerDeferred_.flDopplerFactor = v;
    if (dwApply == DS3D_DEFERRED) {
      ds->listenerDirty_ = dxca::efx_ir::stepEaxDeferred(ds->listenerDirty_, "SetDeferred").nextDirty;
    } else {
      ds->listenerCommitted_.flDopplerFactor = v;
      needPush = true;
    }
  }
  if (needPush) ds->pushListenerToUnix();
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSoundBuffer::ListenerTearoff::SetOrientation(
    D3DVALUE xf, D3DVALUE yf, D3DVALUE zf, D3DVALUE xt, D3DVALUE yt, D3DVALUE zt, DWORD dwApply) {
  if (!dxca::dsound::validateDs3dApply(dwApply) ||
      !areValidOrientationVecs({xf, yf, zf}, {xt, yt, zt})) {
    return DSERR_INVALIDPARAM;
  }
  auto* ds = owner_->device_;
  bool needPush = false;
  {
    dxca::protocol::ScopedHierarchicalCs devLock(&ds->cs_, dxca::protocol::LockLevel::Lifecycle);
    ds->listenerDeferred_.vOrientFront = {xf, yf, zf};
    ds->listenerDeferred_.vOrientTop = {xt, yt, zt};
    if (dwApply == DS3D_DEFERRED) {
      ds->listenerDirty_ = dxca::efx_ir::stepEaxDeferred(ds->listenerDirty_, "SetDeferred").nextDirty;
    } else {
      ds->listenerCommitted_.vOrientFront = {xf, yf, zf};
      ds->listenerCommitted_.vOrientTop = {xt, yt, zt};
      needPush = true;
    }
  }
  if (needPush) ds->pushListenerToUnix();
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSoundBuffer::ListenerTearoff::SetPosition(D3DVALUE x,
                                                                   D3DVALUE y,
                                                                   D3DVALUE z,
                                                                   DWORD dwApply) {
  if (!dxca::dsound::validateDs3dApply(dwApply) || !std::isfinite(x) || !std::isfinite(y) ||
      !std::isfinite(z)) {
    return DSERR_INVALIDPARAM;
  }
  auto* ds = owner_->device_;
  bool needPush = false;
  {
    dxca::protocol::ScopedHierarchicalCs devLock(&ds->cs_, dxca::protocol::LockLevel::Lifecycle);
    ds->listenerDeferred_.vPosition = {x, y, z};
    if (dwApply == DS3D_DEFERRED) {
      ds->listenerDirty_ = dxca::efx_ir::stepEaxDeferred(ds->listenerDirty_, "SetDeferred").nextDirty;
    } else {
      ds->listenerCommitted_.vPosition = {x, y, z};
      needPush = true;
    }
  }
  if (needPush) {
    ds->pushListenerToUnix();
    ds->refresh3DBuffers();
  }
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSoundBuffer::ListenerTearoff::SetRolloffFactor(D3DVALUE v, DWORD dwApply) {
  if (!dxca::dsound::validateDs3dApply(dwApply) || !std::isfinite(v) ||
      !dxca::dsound::validateDs3dListenerScalars(
          1, 0, dxca::efx_ir::quantizeFiniteI64(v, 1000.0, -1))) {
    return DSERR_INVALIDPARAM;
  }
  auto* ds = owner_->device_;
  bool needPush = false;
  {
    dxca::protocol::ScopedHierarchicalCs devLock(&ds->cs_, dxca::protocol::LockLevel::Lifecycle);
    ds->listenerDeferred_.flRolloffFactor = v;
    if (dwApply == DS3D_DEFERRED) {
      ds->listenerDirty_ = dxca::efx_ir::stepEaxDeferred(ds->listenerDirty_, "SetDeferred").nextDirty;
    } else {
      ds->listenerCommitted_.flRolloffFactor = v;
      needPush = true;
    }
  }
  if (needPush) {
    ds->pushListenerToUnix();
    ds->refresh3DBuffers();
  }
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSoundBuffer::ListenerTearoff::SetVelocity(D3DVALUE x,
                                                                   D3DVALUE y,
                                                                   D3DVALUE z,
                                                                   DWORD dwApply) {
  if (!dxca::dsound::validateDs3dApply(dwApply) || !std::isfinite(x) || !std::isfinite(y) ||
      !std::isfinite(z)) {
    return DSERR_INVALIDPARAM;
  }
  auto* ds = owner_->device_;
  bool needPush = false;
  {
    dxca::protocol::ScopedHierarchicalCs devLock(&ds->cs_, dxca::protocol::LockLevel::Lifecycle);
    ds->listenerDeferred_.vVelocity = {x, y, z};
    if (dwApply == DS3D_DEFERRED) {
      ds->listenerDirty_ = dxca::efx_ir::stepEaxDeferred(ds->listenerDirty_, "SetDeferred").nextDirty;
    } else {
      ds->listenerCommitted_.vVelocity = {x, y, z};
      needPush = true;
    }
  }
  if (needPush) ds->pushListenerToUnix();
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSoundBuffer::ListenerTearoff::CommitDeferredSettings() {
  owner_->device_->commitAllDeferred3D();
  return DS_OK;
}

// --- IDirectSound3DBuffer ---

HRESULT WINAPI DxcaDirectSoundBuffer::Buffer3DTearoff::QueryInterface(REFIID riid, void** ppv) {
  return owner_->QueryInterface(riid, ppv);
}
ULONG WINAPI DxcaDirectSoundBuffer::Buffer3DTearoff::AddRef() {
  return owner_->addRefInterface(owner_->ref3d_);
}
ULONG WINAPI DxcaDirectSoundBuffer::Buffer3DTearoff::Release() {
  return owner_->releaseInterface(owner_->ref3d_);
}

HRESULT WINAPI DxcaDirectSoundBuffer::Buffer3DTearoff::GetAllParameters(LPDS3DBUFFER lp) {
  if (!lp ||
      !dxca::dsound::validateDsStructSize(lp->dwSize, static_cast<uint32_t>(sizeof(DS3DBUFFER)))) {
    return DSERR_INVALIDPARAM;
  }
  dxca::protocol::ScopedHierarchicalCs bufLock(&owner_->cs_, dxca::protocol::LockLevel::Voice);
  *lp = owner_->ds3dCommitted_;
  return DS_OK;
}
HRESULT WINAPI DxcaDirectSoundBuffer::Buffer3DTearoff::GetConeAngles(LPDWORD i, LPDWORD o) {
  dxca::protocol::ScopedHierarchicalCs bufLock(&owner_->cs_, dxca::protocol::LockLevel::Voice);
  if (i) *i = owner_->ds3dCommitted_.dwInsideConeAngle;
  if (o) *o = owner_->ds3dCommitted_.dwOutsideConeAngle;
  return DS_OK;
}
HRESULT WINAPI DxcaDirectSoundBuffer::Buffer3DTearoff::GetConeOrientation(LPD3DVECTOR v) {
  if (!v) return DSERR_INVALIDPARAM;
  dxca::protocol::ScopedHierarchicalCs bufLock(&owner_->cs_, dxca::protocol::LockLevel::Voice);
  *v = owner_->ds3dCommitted_.vConeOrientation;
  return DS_OK;
}
HRESULT WINAPI DxcaDirectSoundBuffer::Buffer3DTearoff::GetConeOutsideVolume(LPLONG v) {
  if (!v) return DSERR_INVALIDPARAM;
  dxca::protocol::ScopedHierarchicalCs bufLock(&owner_->cs_, dxca::protocol::LockLevel::Voice);
  *v = owner_->ds3dCommitted_.lConeOutsideVolume;
  return DS_OK;
}
HRESULT WINAPI DxcaDirectSoundBuffer::Buffer3DTearoff::GetMaxDistance(LPD3DVALUE v) {
  if (!v) return DSERR_INVALIDPARAM;
  dxca::protocol::ScopedHierarchicalCs bufLock(&owner_->cs_, dxca::protocol::LockLevel::Voice);
  *v = owner_->ds3dCommitted_.flMaxDistance;
  return DS_OK;
}
HRESULT WINAPI DxcaDirectSoundBuffer::Buffer3DTearoff::GetMinDistance(LPD3DVALUE v) {
  if (!v) return DSERR_INVALIDPARAM;
  dxca::protocol::ScopedHierarchicalCs bufLock(&owner_->cs_, dxca::protocol::LockLevel::Voice);
  *v = owner_->ds3dCommitted_.flMinDistance;
  return DS_OK;
}
HRESULT WINAPI DxcaDirectSoundBuffer::Buffer3DTearoff::GetMode(LPDWORD v) {
  if (!v) return DSERR_INVALIDPARAM;
  dxca::protocol::ScopedHierarchicalCs bufLock(&owner_->cs_, dxca::protocol::LockLevel::Voice);
  *v = owner_->ds3dCommitted_.dwMode;
  return DS_OK;
}
HRESULT WINAPI DxcaDirectSoundBuffer::Buffer3DTearoff::GetPosition(LPD3DVECTOR v) {
  if (!v) return DSERR_INVALIDPARAM;
  dxca::protocol::ScopedHierarchicalCs bufLock(&owner_->cs_, dxca::protocol::LockLevel::Voice);
  *v = owner_->ds3dCommitted_.vPosition;
  return DS_OK;
}
HRESULT WINAPI DxcaDirectSoundBuffer::Buffer3DTearoff::GetVelocity(LPD3DVECTOR v) {
  if (!v) return DSERR_INVALIDPARAM;
  dxca::protocol::ScopedHierarchicalCs bufLock(&owner_->cs_, dxca::protocol::LockLevel::Voice);
  *v = owner_->ds3dCommitted_.vVelocity;
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSoundBuffer::Buffer3DTearoff::SetAllParameters(LPCDS3DBUFFER lp,
                                                                        DWORD dwApply) {
  if (!lp || !dxca::dsound::validateDs3dApply(dwApply) ||
      !dxca::dsound::validateDsStructSize(lp->dwSize, static_cast<uint32_t>(sizeof(DS3DBUFFER))) ||
      !isValidDs3dVec3(lp->vPosition) || !isValidDs3dVec3(lp->vVelocity) ||
      !isNonZeroDs3dVec3(lp->vConeOrientation) || !std::isfinite(lp->flMinDistance) ||
      !std::isfinite(lp->flMaxDistance)) {
    return DSERR_INVALIDPARAM;
  }
  const int64_t mnMicro =
      (lp->flMinDistance > 0.0f)
          ? std::max<int64_t>(1, dxca::efx_ir::quantizeFiniteI64(lp->flMinDistance, 1.0e6, 1))
          : 0;
  const int64_t mxMicro =
      (lp->flMaxDistance > 0.0f)
          ? std::max<int64_t>(1, dxca::efx_ir::quantizeFiniteI64(lp->flMaxDistance, 1.0e6, 1))
          : 0;
  if (lp->flMinDistance > lp->flMaxDistance ||
      !dxca::dsound::validateDs3dBufferScalars(lp->dwInsideConeAngle, lp->dwOutsideConeAngle,
                                               lp->dwMode, mnMicro, mxMicro,
                                               lp->lConeOutsideVolume)) {
    return DSERR_INVALIDPARAM;
  }
  bool needPush = false;
  {
    dxca::protocol::ScopedHierarchicalCs bufLock(&owner_->cs_, dxca::protocol::LockLevel::Voice);
    owner_->ds3dDeferred_ = *lp;
    const auto tr = dxca::efx_ir::stepEaxDeferred(
        owner_->ds3dDirty_, (dwApply == DS3D_DEFERRED) ? "SetDeferred" : "SetImmediate");
    owner_->ds3dDirty_ = tr.nextDirty;
    if (tr.publishesLive) {
      owner_->ds3dCommitted_ = *lp;
      needPush = true;
    }
  }
  if (needPush) owner_->pushVoiceParams();
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSoundBuffer::Buffer3DTearoff::SetConeAngles(DWORD inDeg,
                                                                     DWORD outDeg,
                                                                     DWORD dwApply) {
  if (!dxca::dsound::validateDs3dApply(dwApply) ||
      !dxca::dsound::validateDs3dBufferScalars(inDeg, outDeg, 0u, 1, 1, 0)) {
    return DSERR_INVALIDPARAM;
  }
  bool needPush = false;
  {
    dxca::protocol::ScopedHierarchicalCs bufLock(&owner_->cs_, dxca::protocol::LockLevel::Voice);
    owner_->ds3dDeferred_.dwInsideConeAngle = inDeg;
    owner_->ds3dDeferred_.dwOutsideConeAngle = outDeg;
    if (dwApply == DS3D_DEFERRED) {
      owner_->ds3dDirty_ =
          dxca::efx_ir::stepEaxDeferred(owner_->ds3dDirty_, "SetDeferred").nextDirty;
    } else {
      owner_->ds3dCommitted_.dwInsideConeAngle = inDeg;
      owner_->ds3dCommitted_.dwOutsideConeAngle = outDeg;
      needPush = true;
    }
  }
  if (needPush) owner_->pushVoiceParams();
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSoundBuffer::Buffer3DTearoff::SetConeOrientation(D3DVALUE x,
                                                                          D3DVALUE y,
                                                                          D3DVALUE z,
                                                                          DWORD dwApply) {
  if (!dxca::dsound::validateDs3dApply(dwApply) || !isNonZeroDs3dVec3({x, y, z})) {
    return DSERR_INVALIDPARAM;
  }
  bool needPush = false;
  {
    dxca::protocol::ScopedHierarchicalCs bufLock(&owner_->cs_, dxca::protocol::LockLevel::Voice);
    owner_->ds3dDeferred_.vConeOrientation = {x, y, z};
    if (dwApply == DS3D_DEFERRED) {
      owner_->ds3dDirty_ =
          dxca::efx_ir::stepEaxDeferred(owner_->ds3dDirty_, "SetDeferred").nextDirty;
    } else {
      owner_->ds3dCommitted_.vConeOrientation = {x, y, z};
      needPush = true;
    }
  }
  if (needPush) owner_->pushVoiceParams();
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSoundBuffer::Buffer3DTearoff::SetConeOutsideVolume(LONG v, DWORD dwApply) {
  if (!dxca::dsound::validateDs3dApply(dwApply) ||
      !dxca::dsound::validateDs3dBufferScalars(0u, 0u, 0u, 1, 1, v)) {
    return DSERR_INVALIDPARAM;
  }
  bool needPush = false;
  {
    dxca::protocol::ScopedHierarchicalCs bufLock(&owner_->cs_, dxca::protocol::LockLevel::Voice);
    owner_->ds3dDeferred_.lConeOutsideVolume = v;
    if (dwApply == DS3D_DEFERRED) {
      owner_->ds3dDirty_ =
          dxca::efx_ir::stepEaxDeferred(owner_->ds3dDirty_, "SetDeferred").nextDirty;
    } else {
      owner_->ds3dCommitted_.lConeOutsideVolume = v;
      needPush = true;
    }
  }
  if (needPush) owner_->pushVoiceParams();
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSoundBuffer::Buffer3DTearoff::SetMaxDistance(D3DVALUE v, DWORD dwApply) {
  if (!dxca::dsound::validateDs3dApply(dwApply) || !std::isfinite(v)) {
    return DSERR_INVALIDPARAM;
  }
  const int64_t mxMicro =
      (v > 0.0f) ? std::max<int64_t>(1, dxca::efx_ir::quantizeFiniteI64(v, 1.0e6, 1)) : 0;
  bool needPush = false;
  {
    dxca::protocol::ScopedHierarchicalCs bufLock(&owner_->cs_, dxca::protocol::LockLevel::Voice);
    const float refMin = (dwApply == DS3D_DEFERRED) ? owner_->ds3dDeferred_.flMinDistance
                                                    : owner_->ds3dCommitted_.flMinDistance;
    const int64_t mnMicro =
        (refMin > 0.0f) ? std::max<int64_t>(1, dxca::efx_ir::quantizeFiniteI64(refMin, 1.0e6, 1))
                        : 0;
    if (v < refMin || !dxca::dsound::validateDs3dBufferScalars(0u, 0u, 0u, mnMicro, mxMicro, 0)) {
      return DSERR_INVALIDPARAM;
    }
    owner_->ds3dDeferred_.flMaxDistance = v;
    if (dwApply == DS3D_DEFERRED) {
      owner_->ds3dDirty_ =
          dxca::efx_ir::stepEaxDeferred(owner_->ds3dDirty_, "SetDeferred").nextDirty;
    } else {
      owner_->ds3dCommitted_.flMaxDistance = v;
      needPush = true;
    }
  }
  if (needPush) owner_->pushVoiceParams();
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSoundBuffer::Buffer3DTearoff::SetMinDistance(D3DVALUE v, DWORD dwApply) {
  if (!dxca::dsound::validateDs3dApply(dwApply) || !std::isfinite(v)) {
    return DSERR_INVALIDPARAM;
  }
  const int64_t mnMicro =
      (v > 0.0f) ? std::max<int64_t>(1, dxca::efx_ir::quantizeFiniteI64(v, 1.0e6, 1)) : 0;
  bool needPush = false;
  {
    dxca::protocol::ScopedHierarchicalCs bufLock(&owner_->cs_, dxca::protocol::LockLevel::Voice);
    const float refMax = (dwApply == DS3D_DEFERRED) ? owner_->ds3dDeferred_.flMaxDistance
                                                    : owner_->ds3dCommitted_.flMaxDistance;
    const int64_t mxMicro =
        (refMax > 0.0f) ? std::max<int64_t>(1, dxca::efx_ir::quantizeFiniteI64(refMax, 1.0e6, 1))
                        : 0;
    if (v > refMax || !dxca::dsound::validateDs3dBufferScalars(0u, 0u, 0u, mnMicro, mxMicro, 0)) {
      return DSERR_INVALIDPARAM;
    }
    owner_->ds3dDeferred_.flMinDistance = v;
    if (dwApply == DS3D_DEFERRED) {
      owner_->ds3dDirty_ =
          dxca::efx_ir::stepEaxDeferred(owner_->ds3dDirty_, "SetDeferred").nextDirty;
    } else {
      owner_->ds3dCommitted_.flMinDistance = v;
      needPush = true;
    }
  }
  if (needPush) owner_->pushVoiceParams();
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSoundBuffer::Buffer3DTearoff::SetMode(DWORD m, DWORD dwApply) {
  if (!dxca::dsound::validateDs3dApply(dwApply) ||
      !dxca::dsound::validateDs3dBufferScalars(0u, 0u, m, 1, 1, 0)) {
    return DSERR_INVALIDPARAM;
  }
  bool needPush = false;
  {
    dxca::protocol::ScopedHierarchicalCs bufLock(&owner_->cs_, dxca::protocol::LockLevel::Voice);
    owner_->ds3dDeferred_.dwMode = m;
    if (dwApply == DS3D_DEFERRED) {
      owner_->ds3dDirty_ =
          dxca::efx_ir::stepEaxDeferred(owner_->ds3dDirty_, "SetDeferred").nextDirty;
    } else {
      owner_->ds3dCommitted_.dwMode = m;
      needPush = true;
    }
  }
  if (needPush) owner_->pushVoiceParams();
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSoundBuffer::Buffer3DTearoff::SetPosition(D3DVALUE x,
                                                                   D3DVALUE y,
                                                                   D3DVALUE z,
                                                                   DWORD dwApply) {
  if (!dxca::dsound::validateDs3dApply(dwApply) || !std::isfinite(x) || !std::isfinite(y) ||
      !std::isfinite(z)) {
    return DSERR_INVALIDPARAM;
  }
  bool needPush = false;
  {
    dxca::protocol::ScopedHierarchicalCs bufLock(&owner_->cs_, dxca::protocol::LockLevel::Voice);
    owner_->ds3dDeferred_.vPosition = {x, y, z};
    if (dwApply == DS3D_DEFERRED) {
      owner_->ds3dDirty_ =
          dxca::efx_ir::stepEaxDeferred(owner_->ds3dDirty_, "SetDeferred").nextDirty;
    } else {
      owner_->ds3dCommitted_.vPosition = {x, y, z};
      needPush = true;
    }
  }
  if (needPush) owner_->pushVoiceParams();
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSoundBuffer::Buffer3DTearoff::SetVelocity(D3DVALUE x,
                                                                   D3DVALUE y,
                                                                   D3DVALUE z,
                                                                   DWORD dwApply) {
  if (!dxca::dsound::validateDs3dApply(dwApply) || !std::isfinite(x) || !std::isfinite(y) ||
      !std::isfinite(z)) {
    return DSERR_INVALIDPARAM;
  }
  bool needPush = false;
  {
    dxca::protocol::ScopedHierarchicalCs bufLock(&owner_->cs_, dxca::protocol::LockLevel::Voice);
    owner_->ds3dDeferred_.vVelocity = {x, y, z};
    if (dwApply == DS3D_DEFERRED) {
      owner_->ds3dDirty_ =
          dxca::efx_ir::stepEaxDeferred(owner_->ds3dDirty_, "SetDeferred").nextDirty;
    } else {
      owner_->ds3dCommitted_.vVelocity = {x, y, z};
      needPush = true;
    }
  }
  if (needPush) owner_->pushVoiceParams();
  return DS_OK;
}

// --- IDirectSoundNotify ---

HRESULT WINAPI DxcaDirectSoundBuffer::NotifyTearoff::QueryInterface(REFIID riid, void** ppv) {
  return owner_->QueryInterface(riid, ppv);
}
ULONG WINAPI DxcaDirectSoundBuffer::NotifyTearoff::AddRef() {
  return owner_->addRefInterface(owner_->refNotify_);
}
ULONG WINAPI DxcaDirectSoundBuffer::NotifyTearoff::Release() {
  return owner_->releaseInterface(owner_->refNotify_);
}

HRESULT WINAPI DxcaDirectSoundBuffer::NotifyTearoff::SetNotificationPositions(
    DWORD cPositionNotifies, LPCDSBPOSITIONNOTIFY lpcPositionNotifies) {
  if (!owner_->slab_) {
    return DSERR_INVALIDCALL;
  }
  if ((cPositionNotifies > 0u && !lpcPositionNotifies) ||
      (cPositionNotifies == 0u && lpcPositionNotifies != nullptr)) {
    return DSERR_INVALIDPARAM;
  }
  for (DWORD i = 0u; i < cPositionNotifies; ++i) {
    const DWORD prevOff = (i > 0u) ? lpcPositionNotifies[i - 1u].dwOffset : 0u;
    if (!dxca::dsound::validateDsNotifyOffsetStep(i, lpcPositionNotifies[i].hEventNotify != nullptr,
                                                  lpcPositionNotifies[i].dwOffset, prevOff,
                                                  owner_->slab_->byteSize)) {
      return DSERR_INVALIDPARAM;
    }
  }
  {
    dxca::protocol::ScopedHierarchicalCs bufLock(&owner_->cs_, dxca::protocol::LockLevel::Voice);
    DWORD curPlay = 0u;
    DWORD curWrite = 0u;
    bool curPlaying = false;
    owner_->readCursorAndStateLocked(curPlay, curWrite, curPlaying);
    const std::string_view curState =
        curPlaying ? (owner_->looping_ ? "PlayingLoop" : "PlayingOneShot") : "Stopped";
    if (!dxca::dsound::stepDsNotifyProtocol(curState, "SetNotifies").allowsSetNotifies) {
      return DSERR_INVALIDCALL;
    }
    if (cPositionNotifies > 0u) {
      owner_->notifies_.assign(lpcPositionNotifies, lpcPositionNotifies + cPositionNotifies);
    } else {
      owner_->notifies_.clear();
    }
    owner_->lastNotifyPos_ = owner_->trackedPlayByte_;
    owner_->notifyWasPlaying_ = false;
  }
  if (cPositionNotifies > 0u && owner_->device_) {
    owner_->device_->ensureNotifyThread();
  }
  return DS_OK;
}

// --- IKsPropertySet (EAX 2.0 Listener & Buffer) ---

HRESULT WINAPI DxcaDirectSoundBuffer::KsPropertyTearoff::QueryInterface(REFIID riid, void** ppv) {
  return owner_->QueryInterface(riid, ppv);
}
ULONG WINAPI DxcaDirectSoundBuffer::KsPropertyTearoff::AddRef() {
  return owner_->addRefInterface(owner_->refKs_);
}
ULONG WINAPI DxcaDirectSoundBuffer::KsPropertyTearoff::Release() {
  return owner_->releaseInterface(owner_->refKs_);
}

HRESULT WINAPI DxcaDirectSoundBuffer::KsPropertyTearoff::QuerySupport(REFGUID guidPropSet,
                                                                      ULONG dwPropID,
                                                                      ULONG* pTypeSupport) {
  if (!pTypeSupport) {
    return DSERR_INVALIDPARAM;
  }
  const uint32_t prop = dwPropID & ~kEaxDeferredFlag;
  uint32_t propSetKind = 99u;
  if (IsEqualGUID(guidPropSet, kDsPropSetVoiceManagerGuid)) propSetKind = 0u;
  else if (IsEqualGUID(guidPropSet, kEax10ListenerGuid)) propSetKind = 1u;
  else if (IsEqualGUID(guidPropSet, kEax10BufferGuid)) propSetKind = 2u;
  else if (IsEqualGUID(guidPropSet, kEax20ListenerGuid)) propSetKind = 3u;
  else if (IsEqualGUID(guidPropSet, kEax20BufferGuid)) propSetKind = 4u;
  else if (IsEqualGUID(guidPropSet, kEax30ListenerGuid)) propSetKind = 5u;
  else if (IsEqualGUID(guidPropSet, kEax30BufferGuid)) propSetKind = 6u;
  else if (IsEqualGUID(guidPropSet, kEax40ContextGuid) || IsEqualGUID(guidPropSet, kEax50ContextGuid)) propSetKind = 7u;
  else if (matchEax45SlotGuid(guidPropSet) < 4u) propSetKind = 8u;
  else if (IsEqualGUID(guidPropSet, kEax40SourceGuid) || IsEqualGUID(guidPropSet, kEax50SourceGuid)) propSetKind = 9u;
  const uint32_t sup = dxca::dsound::queryEaxPropSupport(propSetKind, prop);
  *pTypeSupport = sup;
  return (sup != 0u) ? DS_OK : DSERR_UNSUPPORTED;
}

namespace {

HRESULT readEax30ListenerProp(const Eax30ListenerProps& p,
                              uint32_t prop,
                              LPVOID pPropData,
                              ULONG cbPropData,
                              ULONG* pcbReturned) {
  auto retVal = [&](const void* src, ULONG sz) -> HRESULT {
    if (cbPropData < sz) return DSERR_INVALIDPARAM;
    std::memcpy(pPropData, src, sz);
    if (pcbReturned) *pcbReturned = sz;
    return DS_OK;
  };
  switch (prop) {
    case 1u: return retVal(&p, sizeof(p));
    case 2u: return retVal(&p.ulEnvironment, sizeof(uint32_t));
    case 3u: return retVal(&p.flEnvironmentSize, sizeof(float));
    case 4u: return retVal(&p.flEnvironmentDiffusion, sizeof(float));
    case 5u: return retVal(&p.lRoom, sizeof(int32_t));
    case 6u: return retVal(&p.lRoomHF, sizeof(int32_t));
    case 7u: return retVal(&p.lRoomLF, sizeof(int32_t));
    case 8u: return retVal(&p.flDecayTime, sizeof(float));
    case 9u: return retVal(&p.flDecayHFRatio, sizeof(float));
    case 10u: return retVal(&p.flDecayLFRatio, sizeof(float));
    case 11u: return retVal(&p.lReflections, sizeof(int32_t));
    case 12u: return retVal(&p.flReflectionsDelay, sizeof(float));
    case 13u: return retVal(p.vReflectionsPan, sizeof(p.vReflectionsPan));
    case 14u: return retVal(&p.lReverb, sizeof(int32_t));
    case 15u: return retVal(&p.flReverbDelay, sizeof(float));
    case 16u: return retVal(p.vReverbPan, sizeof(p.vReverbPan));
    case 17u: return retVal(&p.flEchoTime, sizeof(float));
    case 18u: return retVal(&p.flEchoDepth, sizeof(float));
    case 19u: return retVal(&p.flModulationTime, sizeof(float));
    case 20u: return retVal(&p.flModulationDepth, sizeof(float));
    case 21u: return retVal(&p.flAirAbsorptionHF, sizeof(float));
    case 22u: return retVal(&p.flHFReference, sizeof(float));
    case 23u: return retVal(&p.flLFReference, sizeof(float));
    case 24u: return retVal(&p.flRoomRolloffFactor, sizeof(float));
    case 25u: return retVal(&p.ulFlags, sizeof(uint32_t));
    default: return DSERR_UNSUPPORTED;
  }
}

HRESULT writeEax30ListenerProp(Eax30ListenerProps& dst,
                               uint32_t prop,
                               const void* pPropData,
                               ULONG cbPropData) {
  if (dxca::dsound::eaxPropMinPayloadBytes(5u, prop) == 0u) return DSERR_UNSUPPORTED;
  if (!dxca::dsound::validateEaxPropPayloadSize(5u, prop, cbPropData)) return DSERR_INVALIDPARAM;
  switch (prop) {
    case 1u:
      if (cbPropData < sizeof(dst)) return DSERR_INVALIDPARAM;
      std::memcpy(&dst, pPropData, sizeof(dst));
      return DS_OK;
    case 2u: {
      if (cbPropData < 4u) return DSERR_INVALIDPARAM;
      std::memcpy(&dst.ulEnvironment, pPropData, 4u);
      const auto p = dxca::efx_ir::lookupEaxEnvPreset(dst.ulEnvironment);
      dst.flEnvironmentSize = static_cast<float>(p.envSizeMilli) * 0.001f;
      dst.flEnvironmentDiffusion = static_cast<float>(p.diffusionMilli) * 0.001f;
      dst.lRoom = static_cast<int32_t>(p.roomMb);
      dst.lRoomHF = static_cast<int32_t>(p.roomHfMb);
      dst.flDecayTime = static_cast<float>(p.decayTimeMs) * 0.001f;
      dst.flDecayHFRatio = static_cast<float>(p.decayHfRatioMilli) * 0.001f;
      dst.lReflections = static_cast<int32_t>(p.reflMb);
      dst.flReflectionsDelay = static_cast<float>(p.reflDelayUs) * 1.0e-6f;
      dst.lReverb = static_cast<int32_t>(p.reverbMb);
      dst.flReverbDelay = static_cast<float>(p.reverbDelayUs) * 1.0e-6f;
      dst.flAirAbsorptionHF = static_cast<float>(p.airAbsMb);
      return DS_OK;
    }
    case 3u: {
      if (cbPropData < 4u) return DSERR_INVALIDPARAM;
      float newSize = dst.flEnvironmentSize;
      std::memcpy(&newSize, pPropData, 4u);
      const auto scaled = dxca::efx_ir::scaleEaxReverbByEnvSize(
          dxca::efx_ir::quantizeFiniteI64(dst.flEnvironmentSize, 1000.0, 7500),
          dxca::efx_ir::quantizeFiniteI64(newSize, 1000.0, 7500),
          dxca::efx_ir::quantizeFiniteI64(dst.flDecayTime, 1000.0, 1490),
          dxca::efx_ir::quantizeFiniteI64(dst.flReflectionsDelay, 1.0e6, 7000),
          dxca::efx_ir::quantizeFiniteI64(dst.flReverbDelay, 1.0e6, 11000),
          dst.lReflections, dst.lReverb, dst.ulFlags);
      dst.flEnvironmentSize = newSize;
      dst.flDecayTime = static_cast<float>(scaled.decayTimeMs) * 0.001f;
      dst.flReflectionsDelay = static_cast<float>(scaled.reflDelayUs) * 1.0e-6f;
      dst.flReverbDelay = static_cast<float>(scaled.reverbDelayUs) * 1.0e-6f;
      dst.lReflections = static_cast<int32_t>(scaled.reflMb);
      dst.lReverb = static_cast<int32_t>(scaled.reverbMb);
      return DS_OK;
    }
    case 4u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&dst.flEnvironmentDiffusion, pPropData, 4u); return DS_OK;
    case 5u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&dst.lRoom, pPropData, 4u); return DS_OK;
    case 6u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&dst.lRoomHF, pPropData, 4u); return DS_OK;
    case 7u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&dst.lRoomLF, pPropData, 4u); return DS_OK;
    case 8u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&dst.flDecayTime, pPropData, 4u); return DS_OK;
    case 9u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&dst.flDecayHFRatio, pPropData, 4u); return DS_OK;
    case 10u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&dst.flDecayLFRatio, pPropData, 4u); return DS_OK;
    case 11u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&dst.lReflections, pPropData, 4u); return DS_OK;
    case 12u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&dst.flReflectionsDelay, pPropData, 4u); return DS_OK;
    case 13u: if (cbPropData < 12u) return DSERR_INVALIDPARAM; std::memcpy(dst.vReflectionsPan, pPropData, 12u); return DS_OK;
    case 14u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&dst.lReverb, pPropData, 4u); return DS_OK;
    case 15u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&dst.flReverbDelay, pPropData, 4u); return DS_OK;
    case 16u: if (cbPropData < 12u) return DSERR_INVALIDPARAM; std::memcpy(dst.vReverbPan, pPropData, 12u); return DS_OK;
    case 17u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&dst.flEchoTime, pPropData, 4u); return DS_OK;
    case 18u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&dst.flEchoDepth, pPropData, 4u); return DS_OK;
    case 19u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&dst.flModulationTime, pPropData, 4u); return DS_OK;
    case 20u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&dst.flModulationDepth, pPropData, 4u); return DS_OK;
    case 21u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&dst.flAirAbsorptionHF, pPropData, 4u); return DS_OK;
    case 22u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&dst.flHFReference, pPropData, 4u); return DS_OK;
    case 23u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&dst.flLFReference, pPropData, 4u); return DS_OK;
    case 24u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&dst.flRoomRolloffFactor, pPropData, 4u); return DS_OK;
    case 25u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&dst.ulFlags, pPropData, 4u); return DS_OK;
    default: return DSERR_UNSUPPORTED;
  }
}

}  // namespace

HRESULT WINAPI DxcaDirectSoundBuffer::KsPropertyTearoff::Get(REFGUID guidPropSet,
                                                             ULONG dwPropID,
                                                             LPVOID,
                                                             ULONG,
                                                             LPVOID pPropData,
                                                             ULONG cbPropData,
                                                             ULONG* pcbReturned) {
  if (!pPropData) {
    return DSERR_INVALIDPARAM;
  }
  const uint32_t prop = dwPropID & ~kEaxDeferredFlag;
  auto retVal = [&](const void* src, ULONG sz) -> HRESULT {
    if (cbPropData < sz) return DSERR_INVALIDPARAM;
    std::memcpy(pPropData, src, sz);
    if (pcbReturned) *pcbReturned = sz;
    return DS_OK;
  };

  const bool isDevProp =
      IsEqualGUID(guidPropSet, kEax10ListenerGuid) ||
      IsEqualGUID(guidPropSet, kEax20ListenerGuid) ||
      IsEqualGUID(guidPropSet, kEax30ListenerGuid) ||
      IsEqualGUID(guidPropSet, kEax40ContextGuid) ||
      IsEqualGUID(guidPropSet, kEax50ContextGuid) ||
      (matchEax45SlotGuid(guidPropSet) < 4u);
  dxca::protocol::ScopedHierarchicalCs ksLock(
      isDevProp ? (owner_->device_ ? &owner_->device_->cs_ : nullptr) : &owner_->cs_,
      isDevProp ? dxca::protocol::LockLevel::Lifecycle : dxca::protocol::LockLevel::Voice);

  if (IsEqualGUID(guidPropSet, kEax10ListenerGuid) && owner_->device_) {
    const auto& p = owner_->device_->eax10Committed_;
    switch (prop) {
      case 0u: return retVal(&p, sizeof(p));
      case 1u: return retVal(&p.environment, sizeof(uint32_t));
      case 2u: return retVal(&p.fVolume, sizeof(float));
      case 3u: return retVal(&p.fDecayTime_sec, sizeof(float));
      case 4u: return retVal(&p.fDamping, sizeof(float));
      default: return DSERR_UNSUPPORTED;
    }
  }
  if (IsEqualGUID(guidPropSet, kEax10BufferGuid)) {
    switch (prop) {
      case 0u:
      case 1u: return retVal(&owner_->eax10ReverbMix_, sizeof(float));
      default: return DSERR_UNSUPPORTED;
    }
  }
  if (IsEqualGUID(guidPropSet, kDsPropSetVoiceManagerGuid)) {
    switch (prop) {
      case 0u: return retVal(&owner_->voiceManagerMode_, sizeof(uint32_t));
      case 1u: return retVal(&owner_->voiceManagerPriority_, sizeof(uint32_t));
      case 2u: {
        const uint32_t state = 0u;  // DSVOICE_STATE_PLAYING_IN_SOFTWARE
        return retVal(&state, sizeof(uint32_t));
      }
      default: return DSERR_UNSUPPORTED;
    }
  }
  if (IsEqualGUID(guidPropSet, kEax20ListenerGuid) && owner_->device_) {
    const auto& p = owner_->device_->eaxCommitted_;
    switch (prop) {
      case 1u: return retVal(&p, sizeof(p));
      case 2u: return retVal(&p.lRoom, sizeof(int32_t));
      case 3u: return retVal(&p.lRoomHF, sizeof(int32_t));
      case 4u: return retVal(&p.flRoomRolloffFactor, sizeof(float));
      case 5u: return retVal(&p.flDecayTime, sizeof(float));
      case 6u: return retVal(&p.flDecayHFRatio, sizeof(float));
      case 7u: return retVal(&p.lReflections, sizeof(int32_t));
      case 8u: return retVal(&p.flReflectionsDelay, sizeof(float));
      case 9u: return retVal(&p.lReverb, sizeof(int32_t));
      case 10u: return retVal(&p.flReverbDelay, sizeof(float));
      case 11u: return retVal(&p.dwEnvironment, sizeof(uint32_t));
      case 12u: return retVal(&p.flEnvironmentSize, sizeof(float));
      case 13u: return retVal(&p.flEnvironmentDiffusion, sizeof(float));
      case 14u: return retVal(&p.flAirAbsorptionHF, sizeof(float));
      case 15u: return retVal(&p.dwFlags, sizeof(uint32_t));
      default: return DSERR_UNSUPPORTED;
    }
  }
  if (IsEqualGUID(guidPropSet, kEax20BufferGuid)) {
    const auto& p = owner_->eaxBufCommitted_;
    switch (prop) {
      case 1u: return retVal(&p, sizeof(p));
      case 2u: return retVal(&p.lDirect, sizeof(int32_t));
      case 3u: return retVal(&p.lDirectHF, sizeof(int32_t));
      case 4u: return retVal(&p.lRoom, sizeof(int32_t));
      case 5u: return retVal(&p.lRoomHF, sizeof(int32_t));
      case 6u: return retVal(&p.flRoomRolloffFactor, sizeof(float));
      case 7u: return retVal(&p.lObstruction, sizeof(int32_t));
      case 8u: return retVal(&p.flObstructionLFRatio, sizeof(float));
      case 9u: return retVal(&p.lOcclusion, sizeof(int32_t));
      case 10u: return retVal(&p.flOcclusionLFRatio, sizeof(float));
      case 11u: return retVal(&p.flOcclusionRoomRatio, sizeof(float));
      case 12u: return retVal(&p.lOutsideVolumeHF, sizeof(int32_t));
      case 13u: return retVal(&p.flAirAbsorptionFactor, sizeof(float));
      case 14u: return retVal(&p.dwFlags, sizeof(uint32_t));
      default: return DSERR_UNSUPPORTED;
    }
  }
  if (IsEqualGUID(guidPropSet, kEax30ListenerGuid) && owner_->device_) {
    return readEax30ListenerProp(owner_->device_->eax30Committed_, prop, pPropData, cbPropData,
                                 pcbReturned);
  }
  if (IsEqualGUID(guidPropSet, kEax30BufferGuid)) {
    const auto& p = owner_->eax30BufCommitted_;
    switch (prop) {
      case 1u: return retVal(&p, sizeof(p));
      case 2u: return retVal(&p.lObstruction, sizeof(int32_t) + sizeof(float));
      case 3u: return retVal(&p.lOcclusion, sizeof(int32_t) + 3u * sizeof(float));
      case 4u: return retVal(&p.lExclusion, sizeof(int32_t) + sizeof(float));
      case 5u: return retVal(&p.lDirect, sizeof(int32_t));
      case 6u: return retVal(&p.lDirectHF, sizeof(int32_t));
      case 7u: return retVal(&p.lRoom, sizeof(int32_t));
      case 8u: return retVal(&p.lRoomHF, sizeof(int32_t));
      case 9u: return retVal(&p.lObstruction, sizeof(int32_t));
      case 10u: return retVal(&p.flObstructionLFRatio, sizeof(float));
      case 11u: return retVal(&p.lOcclusion, sizeof(int32_t));
      case 12u: return retVal(&p.flOcclusionLFRatio, sizeof(float));
      case 13u: return retVal(&p.flOcclusionRoomRatio, sizeof(float));
      case 14u: return retVal(&p.flOcclusionDirectRatio, sizeof(float));
      case 15u: return retVal(&p.lExclusion, sizeof(int32_t));
      case 16u: return retVal(&p.flExclusionLFRatio, sizeof(float));
      case 17u: return retVal(&p.lOutsideVolumeHF, sizeof(int32_t));
      case 18u: return retVal(&p.flDopplerFactor, sizeof(float));
      case 19u: return retVal(&p.flRolloffFactor, sizeof(float));
      case 20u: return retVal(&p.flRoomRolloffFactor, sizeof(float));
      case 21u: return retVal(&p.flAirAbsorptionFactor, sizeof(float));
      case 22u: return retVal(&p.ulFlags, sizeof(uint32_t));
      default: return DSERR_UNSUPPORTED;
    }
  }
  if ((IsEqualGUID(guidPropSet, kEax40ContextGuid) ||
       IsEqualGUID(guidPropSet, kEax50ContextGuid)) &&
      owner_->device_) {
    const bool is50 = IsEqualGUID(guidPropSet, kEax50ContextGuid);
    const auto& ctx = owner_->device_->eax45Context_;
    switch (prop) {
      case 1u:
        if (is50) {
          Eax50ContextWire w{ctx.guidPrimaryFXSlotID, ctx.flDistanceFactor, ctx.flAirAbsorptionHF,
                             ctx.flHFReference, ctx.flMacroFXFactor};
          return retVal(&w, sizeof(w));
        } else {
          Eax40ContextWire w{ctx.guidPrimaryFXSlotID, ctx.flDistanceFactor, ctx.flAirAbsorptionHF,
                             ctx.flHFReference};
          return retVal(&w, sizeof(w));
        }
      case 2u: return retVal(&ctx.guidPrimaryFXSlotID, sizeof(GUID));
      case 3u: return retVal(&ctx.flDistanceFactor, sizeof(float));
      case 4u: return retVal(&ctx.flAirAbsorptionHF, sizeof(float));
      case 5u: return retVal(&ctx.flHFReference, sizeof(float));
      case 6u: return retVal(&ctx.lastError, sizeof(int32_t));
      case 7u: return retVal(&ctx.speakerConfig, sizeof(uint32_t));
      case 8u: {
        EaxSessionWire sess{ctx.ulEAXVersion, ctx.ulMaxActiveSends};
        return retVal(&sess, sizeof(sess));
      }
      case 9u: return retVal(&ctx.flMacroFXFactor, sizeof(float));
      default: return DSERR_UNSUPPORTED;
    }
  }
  const uint32_t slotIdx = matchEax45SlotGuid(guidPropSet);
  if (slotIdx < 4u && owner_->device_) {
    const auto& sl = owner_->device_->eax45Slots_[slotIdx];
    if (prop >= 0x10000u) {
      const uint32_t sub = prop & 0xFFFFu;
      switch (sub) {
        case 1u: {
          const ULONG maxSz = static_cast<ULONG>(sizeof(GUID) + 20u);
          const ULONG cpy = dxca::dsound::boundedOutCopyBytes(cbPropData, maxSz);
          if (cpy < static_cast<ULONG>(sizeof(GUID) + 12u)) return DSERR_INVALIDPARAM;
          return retVal(&sl, cpy);
        }
        case 2u: return retVal(&sl.guidLoadEffect, sizeof(GUID));
        case 3u: return retVal(&sl.lVolume, sizeof(int32_t));
        case 4u: return retVal(&sl.lLock, sizeof(int32_t));
        case 5u: return retVal(&sl.ulFlags, sizeof(uint32_t));
        case 6u: return retVal(&sl.lOcclusion, sizeof(int32_t));
        case 7u: return retVal(&sl.flOcclusionLFRatio, sizeof(float));
        default: return DSERR_UNSUPPORTED;
      }
    }
    const uint32_t effType = mapEaxEffectGuid(sl.guidLoadEffect);
    if (effType == DXCA_EFX_EFFECT_EAXREVERB || effType == DXCA_EFX_EFFECT_REVERB ||
        effType == DXCA_EFX_EFFECT_NULL) {
      return readEax30ListenerProp(sl.reverb, prop, pPropData, cbPropData, pcbReturned);
    }
    if (prop == 1u) {
      const ULONG cpy = dxca::dsound::boundedOutCopyBytes(
          cbPropData, static_cast<uint32_t>(sizeof(sl.fxRawWords)));
      if (cpy < sizeof(uint32_t)) return DSERR_INVALIDPARAM;
      return retVal(sl.fxRawWords.data(), cpy);
    }
    if (dxca::dsound::validateEax45FxPropIndex(prop)) {
      return retVal(&sl.fxRawWords[prop - 2u], sizeof(uint32_t));
    }
    return DSERR_UNSUPPORTED;
  }
  if (IsEqualGUID(guidPropSet, kEax40SourceGuid) || IsEqualGUID(guidPropSet, kEax50SourceGuid)) {
    const bool is50 = IsEqualGUID(guidPropSet, kEax50SourceGuid);
    const auto& src = owner_->eax45Source_;
    const GUID* slotGuids = is50 ? kEax50SlotGuids : kEax40SlotGuids;
    switch (prop) {
      case 1u:
        if (is50 && cbPropData >= sizeof(Eax50SourceAllWire)) {
          Eax50SourceAllWire w{src.base, src.flMacroFXFactor};
          return retVal(&w, sizeof(w));
        }
        return retVal(&src.base, dxca::dsound::boundedOutCopyBytes(
                                     cbPropData, static_cast<uint32_t>(sizeof(src.base))));
      case 2u: return retVal(&src.base.lObstruction, sizeof(int32_t) + sizeof(float));
      case 3u: return retVal(&src.base.lOcclusion, sizeof(int32_t) + 3u * sizeof(float));
      case 4u: return retVal(&src.base.lExclusion, sizeof(int32_t) + sizeof(float));
      case 5u: return retVal(&src.base.lDirect, sizeof(int32_t));
      case 6u: return retVal(&src.base.lDirectHF, sizeof(int32_t));
      case 7u: return retVal(&src.base.lRoom, sizeof(int32_t));
      case 8u: return retVal(&src.base.lRoomHF, sizeof(int32_t));
      case 9u: return retVal(&src.base.lObstruction, sizeof(int32_t));
      case 10u: return retVal(&src.base.flObstructionLFRatio, sizeof(float));
      case 11u: return retVal(&src.base.lOcclusion, sizeof(int32_t));
      case 12u: return retVal(&src.base.flOcclusionLFRatio, sizeof(float));
      case 13u: return retVal(&src.base.flOcclusionRoomRatio, sizeof(float));
      case 14u: return retVal(&src.base.flOcclusionDirectRatio, sizeof(float));
      case 15u: return retVal(&src.base.lExclusion, sizeof(int32_t));
      case 16u: return retVal(&src.base.flExclusionLFRatio, sizeof(float));
      case 17u: return retVal(&src.base.lOutsideVolumeHF, sizeof(int32_t));
      case 18u: return retVal(&src.base.flDopplerFactor, sizeof(float));
      case 19u: return retVal(&src.base.flRolloffFactor, sizeof(float));
      case 20u: return retVal(&src.base.flRoomRolloffFactor, sizeof(float));
      case 21u: return retVal(&src.base.flAirAbsorptionFactor, sizeof(float));
      case 22u: return retVal(&src.base.ulFlags, sizeof(uint32_t));
      case 23u: {
        const uint32_t n = dxca::dsound::eax4SendArrayCount(
            cbPropData, static_cast<uint32_t>(sizeof(Eax45SourceSendWire)), 4u);
        if (n == 0u) return DSERR_INVALIDPARAM;
        auto* out = static_cast<uint8_t*>(pPropData);
        for (uint32_t i = 0u; i < n; ++i) {
          Eax45SourceSendWire wire{};
          wire.guidReceivingFXSlotID = slotGuids[i];
          wire.lSend = src.sendGain[i];
          wire.lSendHF = src.sendHf[i];
          std::memcpy(out + i * sizeof(wire), &wire, sizeof(wire));
        }
        if (pcbReturned) *pcbReturned = n * static_cast<ULONG>(sizeof(Eax45SourceSendWire));
        return DS_OK;
      }
      case 24u: {
        const uint32_t n = dxca::dsound::eax4SendArrayCount(
            cbPropData, static_cast<uint32_t>(sizeof(Eax45SourceAllSendWire)), 4u);
        if (n == 0u) return DSERR_INVALIDPARAM;
        auto* out = static_cast<uint8_t*>(pPropData);
        for (uint32_t i = 0u; i < n; ++i) {
          Eax45SourceAllSendWire wire{};
          wire.guidReceivingFXSlotID = slotGuids[i];
          wire.lSend = src.sendGain[i];
          wire.lSendHF = src.sendHf[i];
          wire.lOcclusion = src.sendOcclusion[i];
          wire.flOcclusionLFRatio = src.sendOcclusionLfRatio[i];
          wire.flOcclusionRoomRatio = src.sendOcclusionRoomRatio[i];
          wire.flOcclusionDirectRatio = src.sendOcclusionDirectRatio[i];
          wire.lExclusion = src.sendExclusion[i];
          wire.flExclusionLFRatio = src.sendExclusionLfRatio[i];
          std::memcpy(out + i * sizeof(wire), &wire, sizeof(wire));
        }
        if (pcbReturned) {
          *pcbReturned = n * static_cast<ULONG>(sizeof(Eax45SourceAllSendWire));
        }
        return DS_OK;
      }
      case 25u: {
        const uint32_t n = dxca::dsound::eax4SendArrayCount(
            cbPropData, static_cast<uint32_t>(sizeof(Eax45SourceOcclusionSendWire)), 4u);
        if (n == 0u) return DSERR_INVALIDPARAM;
        auto* out = static_cast<uint8_t*>(pPropData);
        for (uint32_t i = 0u; i < n; ++i) {
          Eax45SourceOcclusionSendWire wire{};
          wire.guidReceivingFXSlotID = slotGuids[i];
          wire.lOcclusion = src.sendOcclusion[i];
          wire.flOcclusionLFRatio = src.sendOcclusionLfRatio[i];
          wire.flOcclusionRoomRatio = src.sendOcclusionRoomRatio[i];
          wire.flOcclusionDirectRatio = src.sendOcclusionDirectRatio[i];
          std::memcpy(out + i * sizeof(wire), &wire, sizeof(wire));
        }
        if (pcbReturned) {
          *pcbReturned = n * static_cast<ULONG>(sizeof(Eax45SourceOcclusionSendWire));
        }
        return DS_OK;
      }
      case 26u: {
        const uint32_t n = dxca::dsound::eax4SendArrayCount(
            cbPropData, static_cast<uint32_t>(sizeof(Eax45SourceExclusionSendWire)), 4u);
        if (n == 0u) return DSERR_INVALIDPARAM;
        auto* out = static_cast<uint8_t*>(pPropData);
        for (uint32_t i = 0u; i < n; ++i) {
          Eax45SourceExclusionSendWire wire{};
          wire.guidReceivingFXSlotID = slotGuids[i];
          wire.lExclusion = src.sendExclusion[i];
          wire.flExclusionLFRatio = src.sendExclusionLfRatio[i];
          std::memcpy(out + i * sizeof(wire), &wire, sizeof(wire));
        }
        if (pcbReturned) {
          *pcbReturned = n * static_cast<ULONG>(sizeof(Eax45SourceExclusionSendWire));
        }
        return DS_OK;
      }
      case 27u: {
        const uint32_t n = dxca::dsound::eax4SendArrayCount(
            cbPropData, static_cast<uint32_t>(sizeof(GUID)), 4u);
        if (n == 0u) return DSERR_INVALIDPARAM;
        const ULONG bytes = n * static_cast<ULONG>(sizeof(GUID));
        std::memcpy(pPropData, src.activeSlots, bytes);
        if (pcbReturned) *pcbReturned = bytes;
        return DS_OK;
      }
      case 28u: return retVal(&src.flMacroFXFactor, sizeof(float));
      case 29u: {
        if (cbPropData < sizeof(Eax45SourceSpeakerLevelWire)) return DSERR_INVALIDPARAM;
        Eax45SourceSpeakerLevelWire wire{};
        std::memcpy(&wire, pPropData, sizeof(wire));
        const uint32_t idx = dxca::dsound::clampEax45SpeakerIdx(wire.lSpeakerID);
        wire.lLevel = src.speakerLevels[idx];
        return retVal(&wire, sizeof(wire));
      }
      case 30u: {
        Eax45Source2dWire w{src.base.lDirect, src.base.lDirectHF, src.base.lRoom, src.base.lRoomHF,
                            src.base.ulFlags};
        return retVal(&w, sizeof(w));
      }
      default: return DSERR_UNSUPPORTED;
    }
  }
  return DSERR_UNSUPPORTED;
}

HRESULT WINAPI DxcaDirectSoundBuffer::KsPropertyTearoff::Set(REFGUID guidPropSet,
                                                             ULONG dwPropID,
                                                             LPVOID,
                                                             ULONG,
                                                             LPVOID pPropData,
                                                             ULONG cbPropData) {
  const bool deferred = (dwPropID & kEaxDeferredFlag) != 0u;
  const uint32_t prop = dwPropID & ~kEaxDeferredFlag;
  if (IsEqualGUID(guidPropSet, kDsPropSetVoiceManagerGuid)) {
    if (dxca::dsound::eaxPropMinPayloadBytes(0u, prop) == 0u) return DSERR_UNSUPPORTED;
    if (!pPropData || !dxca::dsound::validateEaxPropPayloadSize(0u, prop, cbPropData)) {
      return DSERR_INVALIDPARAM;
    }
    dxca::protocol::ScopedHierarchicalCs vmLock(&owner_->cs_, dxca::protocol::LockLevel::Voice);
    switch (prop) {
      case 0u: std::memcpy(&owner_->voiceManagerMode_, pPropData, 4u); return DS_OK;
      case 1u: std::memcpy(&owner_->voiceManagerPriority_, pPropData, 4u); return DS_OK;
      default: return DSERR_UNSUPPORTED;
    }
  }
  const bool isDevProp =
      IsEqualGUID(guidPropSet, kEax10ListenerGuid) ||
      IsEqualGUID(guidPropSet, kEax20ListenerGuid) ||
      IsEqualGUID(guidPropSet, kEax30ListenerGuid) ||
      IsEqualGUID(guidPropSet, kEax40ContextGuid) ||
      IsEqualGUID(guidPropSet, kEax50ContextGuid) ||
      (matchEax45SlotGuid(guidPropSet) < 4u);
  uint32_t cachedPriFxSlotIdx = 0u;
  if (!isDevProp && owner_->device_ &&
      (IsEqualGUID(guidPropSet, kEax40SourceGuid) || IsEqualGUID(guidPropSet, kEax50SourceGuid))) {
    dxca::protocol::ScopedHierarchicalCs priLock(&owner_->device_->cs_,
                                                 dxca::protocol::LockLevel::Lifecycle);
    cachedPriFxSlotIdx = resolvePrimaryFxSlotIdx(owner_->device_->eax45Context_.guidPrimaryFXSlotID);
  }
  dxca::protocol::ScopedHierarchicalCs ksLock(
      isDevProp ? (owner_->device_ ? &owner_->device_->cs_ : nullptr) : &owner_->cs_,
      isDevProp ? dxca::protocol::LockLevel::Lifecycle : dxca::protocol::LockLevel::Voice);

  if (IsEqualGUID(guidPropSet, kEax10ListenerGuid) && owner_->device_) {
    if (!pPropData) return DSERR_INVALIDPARAM;
    if (dxca::dsound::eaxPropMinPayloadBytes(1u, prop) == 0u) return DSERR_UNSUPPORTED;
    if (!dxca::dsound::validateEaxPropPayloadSize(1u, prop, cbPropData)) return DSERR_INVALIDPARAM;
    auto* ds = owner_->device_;
    auto& dst = ds->eax10Deferred_;
    switch (prop) {
      case 0u:
        if (cbPropData < sizeof(dst)) return DSERR_INVALIDPARAM;
        std::memcpy(&dst, pPropData, sizeof(dst));
        break;
      case 1u:
        if (cbPropData < 4u) return DSERR_INVALIDPARAM;
        std::memcpy(&dst.environment, pPropData, 4u);
        dst.fDecayTime_sec = dxca::dsound::eax10PresetDecaySeconds(dst.environment);
        break;
      case 2u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&dst.fVolume, pPropData, 4u); break;
      case 3u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&dst.fDecayTime_sec, pPropData, 4u); break;
      case 4u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&dst.fDamping, pPropData, 4u); break;
      default: return DSERR_UNSUPPORTED;
    }
    const auto tr =
        dxca::efx_ir::stepEaxDeferred(ds->eax10Dirty_, deferred ? "SetDeferred" : "SetImmediate");
    ds->eax10Dirty_ = tr.nextDirty;
    if (tr.publishesLive) {
      ds->eax10Committed_ = dst;
      ksLock.unlock();
      ds->commitEax10ToUnix();
    }
    return DS_OK;
  }
  if (IsEqualGUID(guidPropSet, kEax10BufferGuid)) {
    if (dxca::dsound::eaxPropMinPayloadBytes(2u, prop) == 0u) return DSERR_UNSUPPORTED;
    if (!pPropData || !dxca::dsound::validateEaxPropPayloadSize(2u, prop, cbPropData)) {
      return DSERR_INVALIDPARAM;
    }
    std::memcpy(&owner_->eax10ReverbMix_, pPropData, 4u);
    ksLock.unlock();
    owner_->pushVoiceParams();
    return DS_OK;
  }
  if (IsEqualGUID(guidPropSet, kEax20ListenerGuid) && owner_->device_) {
    auto* ds = owner_->device_;
    if (prop == 0u) {
      if (!deferred) {
        const auto tr = dxca::efx_ir::stepEaxDeferred(ds->eax20Dirty_, "Commit");
        ds->eax20Dirty_ = tr.nextDirty;
        if (tr.publishesLive) {
          ds->eaxCommitted_ = ds->eaxDeferred_;
          ksLock.unlock();
          ds->commitEaxListenerToUnix();
        }
      }
      return DS_OK;
    }
    if (!pPropData) return DSERR_INVALIDPARAM;
    if (dxca::dsound::eaxPropMinPayloadBytes(3u, prop) == 0u) return DSERR_UNSUPPORTED;
    if (!dxca::dsound::validateEaxPropPayloadSize(3u, prop, cbPropData)) return DSERR_INVALIDPARAM;
    auto& dst = ds->eaxDeferred_;
    switch (prop) {
      case 1u:
        if (cbPropData < sizeof(dst)) return DSERR_INVALIDPARAM;
        std::memcpy(&dst, pPropData, sizeof(dst));
        break;
      case 2u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&dst.lRoom, pPropData, 4u); break;
      case 3u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&dst.lRoomHF, pPropData, 4u); break;
      case 4u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&dst.flRoomRolloffFactor, pPropData, 4u); break;
      case 5u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&dst.flDecayTime, pPropData, 4u); break;
      case 6u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&dst.flDecayHFRatio, pPropData, 4u); break;
      case 7u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&dst.lReflections, pPropData, 4u); break;
      case 8u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&dst.flReflectionsDelay, pPropData, 4u); break;
      case 9u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&dst.lReverb, pPropData, 4u); break;
      case 10u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&dst.flReverbDelay, pPropData, 4u); break;
      case 11u: {
        if (cbPropData < 4u) return DSERR_INVALIDPARAM;
        uint32_t env = 0u;
        std::memcpy(&env, pPropData, 4u);
        applyEax20EnvironmentPreset(dst, env);
        break;
      }
      case 12u: {
        if (cbPropData < 4u) return DSERR_INVALIDPARAM;
        float newSize = dst.flEnvironmentSize;
        std::memcpy(&newSize, pPropData, 4u);
        const auto scaled = dxca::efx_ir::scaleEaxReverbByEnvSize(
            dxca::efx_ir::quantizeFiniteI64(dst.flEnvironmentSize, 1000.0, 7500),
            dxca::efx_ir::quantizeFiniteI64(newSize, 1000.0, 7500),
            dxca::efx_ir::quantizeFiniteI64(dst.flDecayTime, 1000.0, 1490),
            dxca::efx_ir::quantizeFiniteI64(dst.flReflectionsDelay, 1.0e6, 7000),
            dxca::efx_ir::quantizeFiniteI64(dst.flReverbDelay, 1.0e6, 11000),
            dst.lReflections, dst.lReverb, dst.dwFlags);
        dst.flEnvironmentSize = newSize;
        dst.flDecayTime = static_cast<float>(scaled.decayTimeMs) * 0.001f;
        dst.flReflectionsDelay = static_cast<float>(scaled.reflDelayUs) * 1.0e-6f;
        dst.flReverbDelay = static_cast<float>(scaled.reverbDelayUs) * 1.0e-6f;
        dst.lReflections = static_cast<int32_t>(scaled.reflMb);
        dst.lReverb = static_cast<int32_t>(scaled.reverbMb);
        break;
      }
      case 13u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&dst.flEnvironmentDiffusion, pPropData, 4u); break;
      case 14u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&dst.flAirAbsorptionHF, pPropData, 4u); break;
      case 15u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&dst.dwFlags, pPropData, 4u); break;
      default: return DSERR_UNSUPPORTED;
    }
    const auto tr =
        dxca::efx_ir::stepEaxDeferred(ds->eax20Dirty_, deferred ? "SetDeferred" : "SetImmediate");
    ds->eax20Dirty_ = tr.nextDirty;
    if (tr.publishesLive) {
      ds->eaxCommitted_ = dst;
      ksLock.unlock();
      ds->commitEaxListenerToUnix();
    }
    return DS_OK;
  }
  if (IsEqualGUID(guidPropSet, kEax20BufferGuid)) {
    if (prop == 0u) {
      if (!deferred) {
        const auto tr = dxca::efx_ir::stepEaxDeferred(owner_->eaxBufDirty_, "Commit");
        owner_->eaxBufDirty_ = tr.nextDirty;
        if (tr.publishesLive) {
          owner_->eaxBufCommitted_ = owner_->eaxBufDeferred_;
          owner_->activeEaxVersion_ = 2u;
          ksLock.unlock();
          owner_->pushVoiceParams();
        }
      }
      return DS_OK;
    }
    if (!pPropData) return DSERR_INVALIDPARAM;
    if (dxca::dsound::eaxPropMinPayloadBytes(4u, prop) == 0u) return DSERR_UNSUPPORTED;
    if (!dxca::dsound::validateEaxPropPayloadSize(4u, prop, cbPropData)) return DSERR_INVALIDPARAM;
    auto& dst = owner_->eaxBufDeferred_;
    switch (prop) {
      case 1u:
        if (cbPropData < sizeof(dst)) return DSERR_INVALIDPARAM;
        std::memcpy(&dst, pPropData, sizeof(dst));
        break;
      case 2u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&dst.lDirect, pPropData, 4u); break;
      case 3u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&dst.lDirectHF, pPropData, 4u); break;
      case 4u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&dst.lRoom, pPropData, 4u); break;
      case 5u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&dst.lRoomHF, pPropData, 4u); break;
      case 6u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&dst.flRoomRolloffFactor, pPropData, 4u); break;
      case 7u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&dst.lObstruction, pPropData, 4u); break;
      case 8u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&dst.flObstructionLFRatio, pPropData, 4u); break;
      case 9u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&dst.lOcclusion, pPropData, 4u); break;
      case 10u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&dst.flOcclusionLFRatio, pPropData, 4u); break;
      case 11u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&dst.flOcclusionRoomRatio, pPropData, 4u); break;
      case 12u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&dst.lOutsideVolumeHF, pPropData, 4u); break;
      case 13u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&dst.flAirAbsorptionFactor, pPropData, 4u); break;
      case 14u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&dst.dwFlags, pPropData, 4u); break;
      default: return DSERR_UNSUPPORTED;
    }
    const auto tr = dxca::efx_ir::stepEaxDeferred(owner_->eaxBufDirty_,
                                                  deferred ? "SetDeferred" : "SetImmediate");
    owner_->eaxBufDirty_ = tr.nextDirty;
    if (tr.publishesLive) {
      owner_->eaxBufCommitted_ = dst;
      owner_->activeEaxVersion_ = 2u;
      ksLock.unlock();
      owner_->pushVoiceParams();
    }
    return DS_OK;
  }
  if (IsEqualGUID(guidPropSet, kEax30ListenerGuid) && owner_->device_) {
    auto* ds = owner_->device_;
    if (prop == 0u) {
      if (!deferred) {
        const auto tr = dxca::efx_ir::stepEaxDeferred(ds->eax30Dirty_, "Commit");
        ds->eax30Dirty_ = tr.nextDirty;
        if (tr.publishesLive) {
          ds->eax30Committed_ = ds->eax30Deferred_;
          ksLock.unlock();
          ds->commitEax30ToUnix();
        }
      }
      return DS_OK;
    }
    if (!pPropData) return DSERR_INVALIDPARAM;
    const HRESULT hr = writeEax30ListenerProp(ds->eax30Deferred_, prop, pPropData, cbPropData);
    if (FAILED(hr)) return hr;
    const auto tr =
        dxca::efx_ir::stepEaxDeferred(ds->eax30Dirty_, deferred ? "SetDeferred" : "SetImmediate");
    ds->eax30Dirty_ = tr.nextDirty;
    if (tr.publishesLive) {
      ds->eax30Committed_ = ds->eax30Deferred_;
      ksLock.unlock();
      ds->commitEax30ToUnix();
    }
    return DS_OK;
  }
  if (IsEqualGUID(guidPropSet, kEax30BufferGuid)) {
    if (prop == 0u) {
      if (!deferred) {
        const auto tr = dxca::efx_ir::stepEaxDeferred(owner_->eax30BufDirty_, "Commit");
        owner_->eax30BufDirty_ = tr.nextDirty;
        if (tr.publishesLive) {
          owner_->eax30BufCommitted_ = owner_->eax30BufDeferred_;
          owner_->activeEaxVersion_ = 3u;
          ksLock.unlock();
          owner_->pushVoiceParams();
        }
      }
      return DS_OK;
    }
    if (!pPropData) return DSERR_INVALIDPARAM;
    if (dxca::dsound::eaxPropMinPayloadBytes(6u, prop) == 0u) return DSERR_UNSUPPORTED;
    if (!dxca::dsound::validateEaxPropPayloadSize(6u, prop, cbPropData)) return DSERR_INVALIDPARAM;
    auto& dst = owner_->eax30BufDeferred_;
    switch (prop) {
      case 1u:
        if (cbPropData < sizeof(dst)) return DSERR_INVALIDPARAM;
        std::memcpy(&dst, pPropData, sizeof(dst));
        break;
      case 2u: if (cbPropData < 8u) return DSERR_INVALIDPARAM; std::memcpy(&dst.lObstruction, pPropData, 8u); break;
      case 3u: if (cbPropData < 16u) return DSERR_INVALIDPARAM; std::memcpy(&dst.lOcclusion, pPropData, 16u); break;
      case 4u: if (cbPropData < 8u) return DSERR_INVALIDPARAM; std::memcpy(&dst.lExclusion, pPropData, 8u); break;
      case 5u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&dst.lDirect, pPropData, 4u); break;
      case 6u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&dst.lDirectHF, pPropData, 4u); break;
      case 7u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&dst.lRoom, pPropData, 4u); break;
      case 8u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&dst.lRoomHF, pPropData, 4u); break;
      case 9u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&dst.lObstruction, pPropData, 4u); break;
      case 10u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&dst.flObstructionLFRatio, pPropData, 4u); break;
      case 11u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&dst.lOcclusion, pPropData, 4u); break;
      case 12u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&dst.flOcclusionLFRatio, pPropData, 4u); break;
      case 13u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&dst.flOcclusionRoomRatio, pPropData, 4u); break;
      case 14u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&dst.flOcclusionDirectRatio, pPropData, 4u); break;
      case 15u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&dst.lExclusion, pPropData, 4u); break;
      case 16u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&dst.flExclusionLFRatio, pPropData, 4u); break;
      case 17u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&dst.lOutsideVolumeHF, pPropData, 4u); break;
      case 18u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&dst.flDopplerFactor, pPropData, 4u); break;
      case 19u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&dst.flRolloffFactor, pPropData, 4u); break;
      case 20u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&dst.flRoomRolloffFactor, pPropData, 4u); break;
      case 21u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&dst.flAirAbsorptionFactor, pPropData, 4u); break;
      case 22u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&dst.ulFlags, pPropData, 4u); break;
      default: return DSERR_UNSUPPORTED;
    }
    const auto tr = dxca::efx_ir::stepEaxDeferred(owner_->eax30BufDirty_,
                                                  deferred ? "SetDeferred" : "SetImmediate");
    owner_->eax30BufDirty_ = tr.nextDirty;
    if (tr.publishesLive) {
      owner_->eax30BufCommitted_ = dst;
      owner_->activeEaxVersion_ = 3u;
      ksLock.unlock();
      owner_->pushVoiceParams();
    }
    return DS_OK;
  }
  if ((IsEqualGUID(guidPropSet, kEax40ContextGuid) ||
       IsEqualGUID(guidPropSet, kEax50ContextGuid)) &&
      owner_->device_) {
    auto* ds = owner_->device_;
    if (prop == 0u) {
      if (!deferred) {
        bool pubSlots[4] = {false, false, false, false};
        if (const auto tr = dxca::efx_ir::stepEaxDeferred(ds->eax45ContextDirty_, "Commit");
            tr.publishesLive) {
          ds->eax45Context_ = ds->eax45ContextDeferred_;
          ds->eax45ContextDirty_ = tr.nextDirty;
        }
        for (uint32_t s = 0u; s < 4u; ++s) {
          if (const auto tr = dxca::efx_ir::stepEaxDeferred(ds->eax45SlotDirty_[s], "Commit");
              tr.publishesLive) {
            ds->eax45Slots_[s] = ds->eax45SlotsDeferred_[s];
            ds->eax45SlotDirty_[s] = tr.nextDirty;
            pubSlots[s] = true;
          }
        }
        ksLock.unlock();
        for (uint32_t s = 0u; s < 4u; ++s) {
          if (pubSlots[s]) ds->commitEax45SlotToUnix(s);
        }
      }
      return DS_OK;
    }
    if (!pPropData) return DSERR_INVALIDPARAM;
    if (dxca::dsound::eaxPropMinPayloadBytes(7u, prop) == 0u) return DSERR_UNSUPPORTED;
    if (!dxca::dsound::validateEaxPropPayloadSize(7u, prop, cbPropData)) return DSERR_INVALIDPARAM;
    auto& ctx = ds->eax45ContextDeferred_;
    switch (prop) {
      case 1u: {
        if (cbPropData < sizeof(Eax40ContextWire)) return DSERR_INVALIDPARAM;
        Eax40ContextWire w40{};
        std::memcpy(&w40, pPropData, sizeof(w40));
        ctx.guidPrimaryFXSlotID = w40.guidPrimaryFXSlotID;
        ctx.flDistanceFactor = w40.flDistanceFactor;
        ctx.flAirAbsorptionHF = w40.flAirAbsorptionHF;
        ctx.flHFReference = w40.flHFReference;
        if (cbPropData >= sizeof(Eax50ContextWire)) {
          std::memcpy(&ctx.flMacroFXFactor,
                      static_cast<const uint8_t*>(pPropData) + sizeof(Eax40ContextWire),
                      sizeof(float));
        }
        break;
      }
      case 2u: if (cbPropData < sizeof(GUID)) return DSERR_INVALIDPARAM; std::memcpy(&ctx.guidPrimaryFXSlotID, pPropData, sizeof(GUID)); break;
      case 3u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&ctx.flDistanceFactor, pPropData, 4u); break;
      case 4u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&ctx.flAirAbsorptionHF, pPropData, 4u); break;
      case 5u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&ctx.flHFReference, pPropData, 4u); break;
      case 7u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&ctx.speakerConfig, pPropData, 4u); break;
      case 8u: {
        if (cbPropData < sizeof(EaxSessionWire)) return DSERR_INVALIDPARAM;
        EaxSessionWire sess{};
        std::memcpy(&sess, pPropData, sizeof(sess));
        const auto cfgSess = dxca::efx_ir::sanitizeEax45Session(
            static_cast<int64_t>(sess.ulEAXVersion),
            static_cast<int64_t>(sess.ulMaxActiveSends),
            dxca::efx_ir::quantizeFiniteI64(ctx.flMacroFXFactor, 1000.0, 0));
        if (!cfgSess.valid) return DSERR_INVALIDPARAM;
        ctx.ulEAXVersion = static_cast<uint32_t>(cfgSess.version);
        ctx.ulMaxActiveSends = static_cast<uint32_t>(cfgSess.maxActiveSends);
        ctx.flMacroFXFactor = static_cast<float>(cfgSess.macroFxMilli) * 0.001f;
        break;
      }
      case 9u: {
        if (cbPropData < 4u) return DSERR_INVALIDPARAM;
        float rawMacro = 0.0f;
        std::memcpy(&rawMacro, pPropData, 4u);
        const auto cfgSess = dxca::efx_ir::sanitizeEax45Session(
            static_cast<int64_t>(ctx.ulEAXVersion),
            static_cast<int64_t>(ctx.ulMaxActiveSends),
            dxca::efx_ir::quantizeFiniteI64(rawMacro, 1000.0, 0));
        ctx.flMacroFXFactor = static_cast<float>(cfgSess.macroFxMilli) * 0.001f;
        break;
      }
      default: return DSERR_UNSUPPORTED;
    }
    const auto tr = dxca::efx_ir::stepEaxDeferred(ds->eax45ContextDirty_,
                                                  deferred ? "SetDeferred" : "SetImmediate");
    ds->eax45ContextDirty_ = tr.nextDirty;
    if (tr.publishesLive) {
      ds->eax45Context_ = ctx;
    }
    return DS_OK;
  }
  const uint32_t slotIdx = matchEax45SlotGuid(guidPropSet);
  if (slotIdx < 4u && owner_->device_) {
    auto* ds = owner_->device_;
    auto& sl = ds->eax45SlotsDeferred_[slotIdx];
    if (prop == 0u || prop == 0x10000u) {
      if (!deferred) {
        const auto tr = dxca::efx_ir::stepEaxDeferred(ds->eax45SlotDirty_[slotIdx], "Commit");
        ds->eax45SlotDirty_[slotIdx] = tr.nextDirty;
        if (tr.publishesLive) {
          ds->eax45Slots_[slotIdx] = sl;
          ksLock.unlock();
          ds->commitEax45SlotToUnix(slotIdx);
        }
      }
      return DS_OK;
    }
    if (!pPropData) return DSERR_INVALIDPARAM;
    if (prop >= 0x10000u) {
      if (dxca::dsound::eaxPropMinPayloadBytes(8u, prop) == 0u) return DSERR_UNSUPPORTED;
      if (!dxca::dsound::validateEaxPropPayloadSize(8u, prop, cbPropData)) {
        return DSERR_INVALIDPARAM;
      }
      const uint32_t sub = prop & 0xFFFFu;
      switch (sub) {
        case 1u: {
          if (cbPropData < sizeof(GUID) + 12u) return DSERR_INVALIDPARAM;
          GUID newEffect{};
          std::memcpy(&newEffect, pPropData, sizeof(GUID));
          const bool sameEffect = IsEqualGUID(newEffect, sl.guidLoadEffect);
          if (!dxca::efx_ir::eax45SlotWriteAllowed(sl.lLock != 0, sameEffect)) {
            return DSERR_ACCESSDENIED;
          }
          sl.guidLoadEffect = newEffect;
          if (!sameEffect) {
            initEax45EffectDefaults(sl);
          }
          std::memcpy(&sl.lVolume, static_cast<const uint8_t*>(pPropData) + sizeof(GUID), 12u);
          if (cbPropData >= sizeof(GUID) + 20u) {
            std::memcpy(&sl.lOcclusion,
                        static_cast<const uint8_t*>(pPropData) + sizeof(GUID) + 12u, 8u);
          }
          break;
        }
        case 2u:
          if (cbPropData < sizeof(GUID)) return DSERR_INVALIDPARAM;
          if (!dxca::efx_ir::eax45SlotWriteAllowed(sl.lLock != 0, false)) {
            return DSERR_ACCESSDENIED;
          }
          std::memcpy(&sl.guidLoadEffect, pPropData, sizeof(GUID));
          initEax45EffectDefaults(sl);
          break;
        case 3u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&sl.lVolume, pPropData, 4u); break;
        case 4u:
          if (cbPropData < 4u) return DSERR_INVALIDPARAM;
          if (!dxca::efx_ir::eax45SlotWriteAllowed(sl.lLock != 0, true)) {
            return DSERR_ACCESSDENIED;
          }
          std::memcpy(&sl.lLock, pPropData, 4u);
          break;
        case 5u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&sl.ulFlags, pPropData, 4u); break;
        case 6u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&sl.lOcclusion, pPropData, 4u); break;
        case 7u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&sl.flOcclusionLFRatio, pPropData, 4u); break;
        default: return DSERR_UNSUPPORTED;
      }
    } else {
      const uint32_t effType = mapEaxEffectGuid(sl.guidLoadEffect);
      if (effType == DXCA_EFX_EFFECT_EAXREVERB || effType == DXCA_EFX_EFFECT_REVERB ||
          effType == DXCA_EFX_EFFECT_NULL) {
        const HRESULT hr = writeEax30ListenerProp(sl.reverb, prop, pPropData, cbPropData);
        if (FAILED(hr)) return hr;
      } else if (prop == 1u) {
        const ULONG cpy = dxca::dsound::boundedOutCopyBytes(
            cbPropData, static_cast<uint32_t>(sizeof(sl.fxRawWords)));
        if (cpy < sizeof(uint32_t)) return DSERR_INVALIDPARAM;
        std::memcpy(sl.fxRawWords.data(), pPropData, cpy);
      } else if (dxca::dsound::validateEax45FxPropIndex(prop)) {
        if (cbPropData < 4u) return DSERR_INVALIDPARAM;
        std::memcpy(&sl.fxRawWords[prop - 2u], pPropData, 4u);
      } else {
        return DSERR_UNSUPPORTED;
      }
    }
    const auto tr = dxca::efx_ir::stepEaxDeferred(ds->eax45SlotDirty_[slotIdx],
                                                  deferred ? "SetDeferred" : "SetImmediate");
    ds->eax45SlotDirty_[slotIdx] = tr.nextDirty;
    if (tr.publishesLive) {
      ds->eax45Slots_[slotIdx] = sl;
      ksLock.unlock();
      ds->commitEax45SlotToUnix(slotIdx);
    }
    return DS_OK;
  }
  if (IsEqualGUID(guidPropSet, kEax40SourceGuid) || IsEqualGUID(guidPropSet, kEax50SourceGuid)) {
    if (prop == 0u) {
      if (!deferred) {
        const auto tr = dxca::efx_ir::stepEaxDeferred(owner_->eax45SourceDirty_, "Commit");
        owner_->eax45SourceDirty_ = tr.nextDirty;
        if (tr.publishesLive) {
          owner_->eax45Source_ = owner_->eax45SourceDeferred_;
          owner_->activeEaxVersion_ = 4u;
          ksLock.unlock();
          owner_->pushVoiceParams();
        }
      }
      return DS_OK;
    }
    if (!pPropData) return DSERR_INVALIDPARAM;
    if (dxca::dsound::eaxPropMinPayloadBytes(9u, prop) == 0u) return DSERR_UNSUPPORTED;
    if (!dxca::dsound::validateEaxPropPayloadSize(9u, prop, cbPropData)) return DSERR_INVALIDPARAM;
    auto& src = owner_->eax45SourceDeferred_;
    switch (prop) {
      case 1u: {
        const uint32_t cpy = dxca::dsound::boundedOutCopyBytes(
            cbPropData, static_cast<uint32_t>(sizeof(src.base)));
        if (cpy < sizeof(int32_t)) return DSERR_INVALIDPARAM;
        std::memcpy(&src.base, pPropData, cpy);
        if (cbPropData >= sizeof(Eax50SourceAllWire)) {
          std::memcpy(&src.flMacroFXFactor,
                      static_cast<const uint8_t*>(pPropData) + sizeof(src.base), sizeof(float));
        }
        break;
      }
      case 2u: if (cbPropData < 8u) return DSERR_INVALIDPARAM; std::memcpy(&src.base.lObstruction, pPropData, 8u); break;
      case 3u: if (cbPropData < 16u) return DSERR_INVALIDPARAM; std::memcpy(&src.base.lOcclusion, pPropData, 16u); break;
      case 4u: if (cbPropData < 8u) return DSERR_INVALIDPARAM; std::memcpy(&src.base.lExclusion, pPropData, 8u); break;
      case 5u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&src.base.lDirect, pPropData, 4u); break;
      case 6u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&src.base.lDirectHF, pPropData, 4u); break;
      case 7u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&src.base.lRoom, pPropData, 4u); break;
      case 8u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&src.base.lRoomHF, pPropData, 4u); break;
      case 9u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&src.base.lObstruction, pPropData, 4u); break;
      case 10u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&src.base.flObstructionLFRatio, pPropData, 4u); break;
      case 11u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&src.base.lOcclusion, pPropData, 4u); break;
      case 12u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&src.base.flOcclusionLFRatio, pPropData, 4u); break;
      case 13u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&src.base.flOcclusionRoomRatio, pPropData, 4u); break;
      case 14u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&src.base.flOcclusionDirectRatio, pPropData, 4u); break;
      case 15u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&src.base.lExclusion, pPropData, 4u); break;
      case 16u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&src.base.flExclusionLFRatio, pPropData, 4u); break;
      case 17u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&src.base.lOutsideVolumeHF, pPropData, 4u); break;
      case 18u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&src.base.flDopplerFactor, pPropData, 4u); break;
      case 19u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&src.base.flRolloffFactor, pPropData, 4u); break;
      case 20u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&src.base.flRoomRolloffFactor, pPropData, 4u); break;
      case 21u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&src.base.flAirAbsorptionFactor, pPropData, 4u); break;
      case 22u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&src.base.ulFlags, pPropData, 4u); break;
      case 23u: {
        const uint32_t nSends = dxca::dsound::eax4SendArrayCount(
            cbPropData, static_cast<uint32_t>(sizeof(Eax45SourceSendWire)), 4u);
        if (nSends == 0u) return DSERR_INVALIDPARAM;
        const uint32_t priIdx = cachedPriFxSlotIdx;
        for (uint32_t i = 0u; i < nSends; ++i) {
          Eax45SourceSendWire es{};
          std::memcpy(&es, static_cast<const uint8_t*>(pPropData) + i * sizeof(es), sizeof(es));
          const uint32_t slotIdxMatched = matchEax45SlotGuid(es.guidReceivingFXSlotID, priIdx);
          if (slotIdxMatched < 4u) {
            src.sendGain[slotIdxMatched] = es.lSend;
            src.sendHf[slotIdxMatched] = es.lSendHF;
          }
        }
        break;
      }
      case 24u: {
        const uint32_t nSends = dxca::dsound::eax4SendArrayCount(
            cbPropData, static_cast<uint32_t>(sizeof(Eax45SourceAllSendWire)), 4u);
        if (nSends == 0u) return DSERR_INVALIDPARAM;
        const uint32_t priIdx = cachedPriFxSlotIdx;
        for (uint32_t i = 0u; i < nSends; ++i) {
          Eax45SourceAllSendWire es{};
          std::memcpy(&es, static_cast<const uint8_t*>(pPropData) + i * sizeof(es), sizeof(es));
          const uint32_t slotIdxMatched = matchEax45SlotGuid(es.guidReceivingFXSlotID, priIdx);
          if (slotIdxMatched < 4u) {
            src.sendGain[slotIdxMatched] = es.lSend;
            src.sendHf[slotIdxMatched] = es.lSendHF;
            src.sendOcclusion[slotIdxMatched] = es.lOcclusion;
            src.sendOcclusionLfRatio[slotIdxMatched] = es.flOcclusionLFRatio;
            src.sendOcclusionRoomRatio[slotIdxMatched] = es.flOcclusionRoomRatio;
            src.sendOcclusionDirectRatio[slotIdxMatched] = es.flOcclusionDirectRatio;
            src.sendExclusion[slotIdxMatched] = es.lExclusion;
            src.sendExclusionLfRatio[slotIdxMatched] = es.flExclusionLFRatio;
          }
        }
        break;
      }
      case 25u: {
        const uint32_t nSends = dxca::dsound::eax4SendArrayCount(
            cbPropData, static_cast<uint32_t>(sizeof(Eax45SourceOcclusionSendWire)), 4u);
        if (nSends == 0u) return DSERR_INVALIDPARAM;
        const uint32_t priIdx = cachedPriFxSlotIdx;
        for (uint32_t i = 0u; i < nSends; ++i) {
          Eax45SourceOcclusionSendWire es{};
          std::memcpy(&es, static_cast<const uint8_t*>(pPropData) + i * sizeof(es), sizeof(es));
          const uint32_t slotIdxMatched = matchEax45SlotGuid(es.guidReceivingFXSlotID, priIdx);
          if (slotIdxMatched < 4u) {
            src.sendOcclusion[slotIdxMatched] = es.lOcclusion;
            src.sendOcclusionLfRatio[slotIdxMatched] = es.flOcclusionLFRatio;
            src.sendOcclusionRoomRatio[slotIdxMatched] = es.flOcclusionRoomRatio;
            src.sendOcclusionDirectRatio[slotIdxMatched] = es.flOcclusionDirectRatio;
          }
        }
        break;
      }
      case 26u: {
        const uint32_t nSends = dxca::dsound::eax4SendArrayCount(
            cbPropData, static_cast<uint32_t>(sizeof(Eax45SourceExclusionSendWire)), 4u);
        if (nSends == 0u) return DSERR_INVALIDPARAM;
        const uint32_t priIdx = cachedPriFxSlotIdx;
        for (uint32_t i = 0u; i < nSends; ++i) {
          Eax45SourceExclusionSendWire es{};
          std::memcpy(&es, static_cast<const uint8_t*>(pPropData) + i * sizeof(es), sizeof(es));
          const uint32_t slotIdxMatched = matchEax45SlotGuid(es.guidReceivingFXSlotID, priIdx);
          if (slotIdxMatched < 4u) {
            src.sendExclusion[slotIdxMatched] = es.lExclusion;
            src.sendExclusionLfRatio[slotIdxMatched] = es.flExclusionLFRatio;
          }
        }
        break;
      }
      case 27u: {
        const uint32_t nGuids = dxca::dsound::eax4SendArrayCount(
            cbPropData, static_cast<uint32_t>(sizeof(GUID)), 4u);
        if (nGuids == 0u) return DSERR_INVALIDPARAM;
        for (uint32_t i = 0u; i < nGuids; ++i) {
          std::memcpy(&src.activeSlots[i],
                      static_cast<const uint8_t*>(pPropData) + i * sizeof(GUID), sizeof(GUID));
        }
        for (uint32_t i = nGuids; i < 4u; ++i) {
          src.activeSlots[i] = GUID_NULL;
        }
        break;
      }
      case 28u: if (cbPropData < 4u) return DSERR_INVALIDPARAM; std::memcpy(&src.flMacroFXFactor, pPropData, 4u); break;
      case 29u: {
        if (cbPropData < sizeof(Eax45SourceSpeakerLevelWire)) return DSERR_INVALIDPARAM;
        Eax45SourceSpeakerLevelWire wire{};
        std::memcpy(&wire, pPropData, sizeof(wire));
        if (dxca::dsound::validateEax45SpeakerId(wire.lSpeakerID)) {
          src.speakerLevels[static_cast<uint32_t>(wire.lSpeakerID)] = wire.lLevel;
          src.hasCustomSpeakerLevels = true;
        }
        break;
      }
      case 30u: {
        if (cbPropData < sizeof(Eax45Source2dWire)) return DSERR_INVALIDPARAM;
        Eax45Source2dWire w{};
        std::memcpy(&w, pPropData, sizeof(w));
        src.base.lDirect = w.lDirect;
        src.base.lDirectHF = w.lDirectHF;
        src.base.lRoom = w.lRoom;
        src.base.lRoomHF = w.lRoomHF;
        src.base.ulFlags = w.ulFlags;
        break;
      }
      default: return DSERR_UNSUPPORTED;
    }
    const auto tr = dxca::efx_ir::stepEaxDeferred(owner_->eax45SourceDirty_,
                                                  deferred ? "SetDeferred" : "SetImmediate");
    owner_->eax45SourceDirty_ = tr.nextDirty;
    if (tr.publishesLive) {
      owner_->eax45Source_ = src;
      owner_->activeEaxVersion_ = 4u;
      ksLock.unlock();
      owner_->pushVoiceParams();
    }
    return DS_OK;
  }
  return DSERR_UNSUPPORTED;
}

// --- DirectSoundCapture8 ---

#ifndef __IDirectSoundCaptureFXAec_INTERFACE_DEFINED__
#define __IDirectSoundCaptureFXAec_INTERFACE_DEFINED__
struct DSCFXAec {
  BOOL fEnable = TRUE;
  BOOL fNoiseFill = TRUE;
  DWORD dwMode = 0u;
};
constexpr GUID kIidCaptureFxAec = {
    0xad74143du, 0x903du, 0x4ab7u, {0x80u, 0x66u, 0x28u, 0xd3u, 0x63u, 0x03u, 0x6du, 0x65u}};
struct IDirectSoundCaptureFXAec : public IUnknown {
  virtual HRESULT WINAPI SetAllParameters(const DSCFXAec* pDscFxAec) = 0;
  virtual HRESULT WINAPI GetAllParameters(DSCFXAec* pDscFxAec) = 0;
  virtual HRESULT WINAPI GetStatus(DWORD* pdwStatus) = 0;
  virtual HRESULT WINAPI Reset() = 0;
};
#endif

#ifndef __IDirectSoundCaptureFXNoiseSuppress_INTERFACE_DEFINED__
#define __IDirectSoundCaptureFXNoiseSuppress_INTERFACE_DEFINED__
struct DSCFXNoiseSuppress {
  BOOL fEnable = TRUE;
};
constexpr GUID kIidCaptureFxNs = {
    0xed311e41u, 0xfbaeu, 0x4175u, {0x96u, 0x25u, 0xcdu, 0x08u, 0x54u, 0xf6u, 0x93u, 0xcau}};
struct IDirectSoundCaptureFXNoiseSuppress : public IUnknown {
  virtual HRESULT WINAPI SetAllParameters(const DSCFXNoiseSuppress* pDscFxNoiseSuppress) = 0;
  virtual HRESULT WINAPI GetAllParameters(DSCFXNoiseSuppress* pDscFxNoiseSuppress) = 0;
  virtual HRESULT WINAPI Reset() = 0;
};
#endif

class DxcaCaptureFxNode {
 public:
  virtual ~DxcaCaptureFxNode() = default;
  virtual HRESULT queryFx(REFIID riid, void** ppv) = 0;
  virtual ULONG addRefFx() = 0;
  virtual ULONG releaseFx() = 0;
  virtual REFCLSID fxClass() const noexcept = 0;
  virtual REFCLSID fxInstance() const noexcept = 0;
};

class DxcaCaptureFxAec final : public IDirectSoundCaptureFXAec, public DxcaCaptureFxNode {
 public:
  DxcaCaptureFxAec(GUID cls, GUID inst) : cls_(cls), inst_(inst) {}
  HRESULT WINAPI QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, kIidCaptureFxAec)) {
      *ppv = static_cast<IDirectSoundCaptureFXAec*>(this);
      AddRef();
      return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
  }
  ULONG WINAPI AddRef() override { return static_cast<ULONG>(refCount_.addRef()); }
  ULONG WINAPI Release() override {
    const int32_t next = refCount_.release();
    if (next == 0) delete this;
    return static_cast<ULONG>(next);
  }
  HRESULT WINAPI SetAllParameters(const DSCFXAec* p) override {
    if (!p || !dxca::dsound::validateDsCaptureFxAecMode(p->dwMode)) return DSERR_INVALIDPARAM;
    params_ = *p;
    return DS_OK;
  }
  HRESULT WINAPI GetAllParameters(DSCFXAec* p) override {
    if (!p) return DSERR_INVALIDPARAM;
    *p = params_;
    return DS_OK;
  }
  HRESULT WINAPI GetStatus(DWORD* pdwStatus) override {
    if (!pdwStatus) return DSERR_INVALIDPARAM;
    *pdwStatus = dxca::dsound::resolveDsCaptureFxAecStatus(params_.fEnable != FALSE);
    return DS_OK;
  }
  HRESULT WINAPI Reset() override {
    params_ = DSCFXAec{};
    return DS_OK;
  }
  HRESULT queryFx(REFIID riid, void** ppv) override { return QueryInterface(riid, ppv); }
  ULONG addRefFx() override { return AddRef(); }
  ULONG releaseFx() override { return Release(); }
  REFCLSID fxClass() const noexcept override { return cls_; }
  REFCLSID fxInstance() const noexcept override { return inst_; }

 private:
  dxca::protocol::TryAddRefCounter refCount_{1};
  GUID cls_{};
  GUID inst_{};
  DSCFXAec params_{};
};

class DxcaCaptureFxNs final : public IDirectSoundCaptureFXNoiseSuppress, public DxcaCaptureFxNode {
 public:
  DxcaCaptureFxNs(GUID cls, GUID inst) : cls_(cls), inst_(inst) {}
  HRESULT WINAPI QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, kIidCaptureFxNs)) {
      *ppv = static_cast<IDirectSoundCaptureFXNoiseSuppress*>(this);
      AddRef();
      return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
  }
  ULONG WINAPI AddRef() override { return static_cast<ULONG>(refCount_.addRef()); }
  ULONG WINAPI Release() override {
    const int32_t next = refCount_.release();
    if (next == 0) delete this;
    return static_cast<ULONG>(next);
  }
  HRESULT WINAPI SetAllParameters(const DSCFXNoiseSuppress* p) override {
    if (!p) return DSERR_INVALIDPARAM;
    params_ = *p;
    return DS_OK;
  }
  HRESULT WINAPI GetAllParameters(DSCFXNoiseSuppress* p) override {
    if (!p) return DSERR_INVALIDPARAM;
    *p = params_;
    return DS_OK;
  }
  HRESULT WINAPI Reset() override {
    params_ = DSCFXNoiseSuppress{};
    return DS_OK;
  }
  HRESULT queryFx(REFIID riid, void** ppv) override { return QueryInterface(riid, ppv); }
  ULONG addRefFx() override { return AddRef(); }
  ULONG releaseFx() override { return Release(); }
  REFCLSID fxClass() const noexcept override { return cls_; }
  REFCLSID fxInstance() const noexcept override { return inst_; }

 private:
  dxca::protocol::TryAddRefCounter refCount_{1};
  GUID cls_{};
  GUID inst_{};
  DSCFXNoiseSuppress params_{};
};

class DxcaCaptureBuffer final : public IDirectSoundCaptureBuffer8 {
 public:
  class CaptureNotifyTearoff final : public IDirectSoundNotify {
   public:
    explicit CaptureNotifyTearoff(DxcaCaptureBuffer* owner) : owner_(owner) {}
    HRESULT WINAPI QueryInterface(REFIID riid, void** ppv) override {
      return owner_->QueryInterface(riid, ppv);
    }
    ULONG WINAPI AddRef() override { return owner_->addRefInterface(owner_->refNotify_); }
    ULONG WINAPI Release() override { return owner_->releaseInterface(owner_->refNotify_); }
    HRESULT WINAPI SetNotificationPositions(DWORD c, LPCDSBPOSITIONNOTIFY p) override {
      return owner_->setNotifies(c, p);
    }

   private:
    DxcaCaptureBuffer* owner_;
  };

  DxcaCaptureBuffer(IDirectSoundCapture* parent,
                    const WAVEFORMATEXTENSIBLE& fmt,
                    uint32_t dxcaFmt,
                    DWORD bufBytes,
                    DWORD flags)
      : parent_(parent), fmt_(fmt), dxcaFmt_(dxcaFmt), bufBytes_(bufBytes), flags_(flags) {
    InitializeCriticalSection(&refCs_);
    InitializeCriticalSection(&cs_);
    gState.addObjCount();
    if (parent_) parent_->AddRef();
    pcmBytes_.assign(bufBytes_, fmt_.Format.wBitsPerSample == 8u ? 128u : 0u);
  }

  ~DxcaCaptureBuffer() {
    Stop();
    stopNotifyThread();
    for (DxcaCaptureFxNode* n : fxChain_) {
      if (n) n->releaseFx();
    }
    fxChain_.clear();
    DeleteCriticalSection(&cs_);
    DeleteCriticalSection(&refCs_);
    if (parent_) parent_->Release();
    gState.decObjCount();
  }

  static DWORD WINAPI captureNotifyProc(LPVOID param) {
    auto* self = static_cast<DxcaCaptureBuffer*>(param);
    while (WaitForSingleObject(self->notifyStopEvent_, 10u) == WAIT_TIMEOUT) {
      std::vector<HANDLE> toSignal;
      {
        dxca::protocol::ScopedHierarchicalCs capLock(&self->cs_, dxca::protocol::LockLevel::Voice);
        self->pumpRingLocked(toSignal);
      }
      for (HANDLE ev : toSignal) {
        SetEvent(ev);
      }
    }
    return 0u;
  }

  void ensureNotifyThread() {
    if (!notifyThread_) {
      notifyStopEvent_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
      if (notifyStopEvent_) {
        notifyThread_ = CreateThread(nullptr, 0u, captureNotifyProc, this, 0u, nullptr);
      }
    }
  }

  void stopNotifyThread() {
    dxca::protocol::joinWorkerThread(notifyThread_, notifyStopEvent_);
  }

  void setIsDs8(bool v) noexcept { isDs8_ = v; }

  void attachFxList(DWORD dwFxCount, const DSCEFFECTDESC* descs) {
    if (dwFxCount == 0u || !descs) return;
    for (DWORD i = 0u; i < dwFxCount; ++i) {
      if (descs[i].dwSize < sizeof(DSCEFFECTDESC)) continue;
      if (IsEqualGUID(descs[i].guidDSCFXClass, GUID_DSCFX_CLASS_AEC) ||
          IsEqualGUID(descs[i].guidDSCFXInstance, GUID_DSCFX_MS_AEC) ||
          IsEqualGUID(descs[i].guidDSCFXInstance, GUID_DSCFX_SYSTEM_AEC)) {
        auto* n = new (std::nothrow)
            DxcaCaptureFxAec(descs[i].guidDSCFXClass, descs[i].guidDSCFXInstance);
        if (n) fxChain_.push_back(n);
      } else if (IsEqualGUID(descs[i].guidDSCFXClass, GUID_DSCFX_CLASS_NS) ||
                 IsEqualGUID(descs[i].guidDSCFXInstance, GUID_DSCFX_MS_NS) ||
                 IsEqualGUID(descs[i].guidDSCFXInstance, GUID_DSCFX_SYSTEM_NS)) {
        auto* n = new (std::nothrow)
            DxcaCaptureFxNs(descs[i].guidDSCFXClass, descs[i].guidDSCFXInstance);
        if (n) fxChain_.push_back(n);
      }
    }
  }

  HRESULT WINAPI QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    const uint32_t rk =
        (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IDirectSoundCaptureBuffer))
            ? 0u
            : (IsEqualGUID(riid, IID_IDirectSoundCaptureBuffer8)
                   ? 1u
                   : (IsEqualGUID(riid, IID_IDirectSoundNotify) ? 2u : 3u));
    if (!dxca::dsound::resolveDsCaptureBufferQi(isDs8_, rk)) {
      *ppv = nullptr;
      return E_NOINTERFACE;
    }
    if (rk == 2u) {
      *ppv = &notifyTearoff_;
      addRefInterface(refNotify_);
    } else {
      *ppv = static_cast<IDirectSoundCaptureBuffer8*>(this);
      addRefInterface(refBuf_);
    }
    return S_OK;
  }

  ULONG addRefInterface(uint32_t& ifaceRef) noexcept {
    dxca::protocol::ScopedHierarchicalCs refLock(&refCs_, dxca::protocol::LockLevel::Xapo);
    ++ifaceRef;
    ++refTotal_;
    return static_cast<ULONG>(ifaceRef);
  }

  ULONG releaseInterface(uint32_t& ifaceRef) {
    ULONG res = 0u;
    bool destroy = false;
    {
      dxca::protocol::ScopedHierarchicalCs refLock(&refCs_, dxca::protocol::LockLevel::Xapo);
      const auto step = dxca::dsound::stepDsoundIfaceRelease(ifaceRef, refTotal_);
      ifaceRef = static_cast<uint32_t>(step.nextIfaceRef);
      refTotal_ = static_cast<uint32_t>(step.nextTotalRef);
      res = static_cast<ULONG>(step.nextIfaceRef);
      destroy = step.shouldDestroy;
    }
    if (destroy) delete this;
    return res;
  }

  ULONG WINAPI AddRef() override { return addRefInterface(refBuf_); }
  ULONG WINAPI Release() override { return releaseInterface(refBuf_); }

  HRESULT WINAPI GetCaps(LPDSCBCAPS lpCaps) override {
    if (!lpCaps ||
        !dxca::dsound::validateDsStructSize(lpCaps->dwSize,
                                            static_cast<uint32_t>(sizeof(DSCBCAPS)))) {
      return DSERR_INVALIDPARAM;
    }
    lpCaps->dwFlags = flags_;
    lpCaps->dwBufferBytes = bufBytes_;
    lpCaps->dwReserved = 0u;
    return DS_OK;
  }

  void pumpRingLocked(std::vector<HANDLE>& toSignal) {
    if (!capturing_) return;
    DxcaSharedCaptureRingHeader* hdr = winedxca_get_capture_ring_hdr();
    const uint8_t* ringData = winedxca_get_capture_ring_data();
    if (!hdr || !ringData || hdr->capacityBytes == 0u) return;

    const uint32_t bpf = fmt_.Format.nBlockAlign;
    const uint64_t w = __atomic_load_n(&hdr->writeByteOffset, __ATOMIC_ACQUIRE);
    const uint64_t rawR = __atomic_load_n(&hdr->readByteOffset, __ATOMIC_RELAXED);
    const auto plan = dxca::dsound::stepCaptureRingConsume(w, rawR, hdr->capacityBytes, bpf);
    if (!plan.valid) return;
    uint64_t r = plan.alignedReadOff;
    const uint32_t toRead = static_cast<uint32_t>(plan.toReadBytes);

    const uint32_t prevPos = readCursor_;
    const uint32_t cap = hdr->capacityBytes;
    uint32_t remaining = toRead;
    bool hitEobStop = false;
    while (remaining > 0u) {
      const uint32_t srcOff = static_cast<uint32_t>(r % cap);
      const uint32_t chunk = std::min<uint32_t>(
          {remaining, cap - srcOff, static_cast<uint32_t>(bufBytes_ - writeCursor_)});
      std::memcpy(pcmBytes_.data() + writeCursor_, ringData + srcOff, chunk);
      r += chunk;
      remaining -= chunk;
      writeCursor_ = (writeCursor_ + chunk) % bufBytes_;
      if (!looping_ && writeCursor_ == 0u) {
        const auto tr = dxca::dsound::stepDsNotifyProtocol("PlayingOneShot", "EndOfBuffer");
        capturing_ = (tr.nextState != "Stopped");
        hitEobStop = tr.firesOffsetStop;
        DxcaCmdCaptureControlPayload stopCmd{DXCA_CAPTURE_ACT_STOP, 0u, 0u, 0u};
        winedxca_submit_packet(DXCA_CMD_CAPTURE_CONTROL, 0u, &stopCmd, sizeof(stopCmd), 1, nullptr);
        break;
      }
    }
    readCursor_ = writeCursor_;
    __atomic_store_n(&hdr->readByteOffset, r, __ATOMIC_RELEASE);

    for (const auto& n : notifies_) {
      if (!n.hEventNotify) continue;
      if (n.dwOffset == static_cast<DWORD>(DSBPN_OFFSETSTOP) && hitEobStop) {
        toSignal.push_back(n.hEventNotify);
      } else if (n.dwOffset != static_cast<DWORD>(DSBPN_OFFSETSTOP) &&
                 dxca::dsound::notifyOffsetCrossedSafe(prevPos, readCursor_, n.dwOffset, bufBytes_,
                                                       looping_, capturing_)) {
        toSignal.push_back(n.hEventNotify);
      }
    }
  }

  HRESULT WINAPI GetCurrentPosition(LPDWORD lpdwCapturePos, LPDWORD lpdwReadPos) override {
    std::vector<HANDLE> toSignal;
    DWORD capPos = 0u;
    DWORD readPos = 0u;
    {
      dxca::protocol::ScopedHierarchicalCs capLock(&cs_, dxca::protocol::LockLevel::Voice);
      pumpRingLocked(toSignal);
      const auto cur = dxca::dsound::computeCaptureCursors(readCursor_, fmt_.Format.nBlockAlign,
                                                           bufBytes_, capturing_);
      capPos = static_cast<DWORD>(cur.capturePos);
      readPos = static_cast<DWORD>(cur.readPos);
    }
    for (HANDLE ev : toSignal) {
      SetEvent(ev);
    }
    if (lpdwCapturePos) *lpdwCapturePos = capPos;
    if (lpdwReadPos) *lpdwReadPos = readPos;
    return DS_OK;
  }

  HRESULT WINAPI GetFormat(LPWAVEFORMATEX lpwfx, DWORD cb, LPDWORD pcb) override {
    const bool isExt = (fmt_.Format.wFormatTag == WAVE_FORMAT_EXTENSIBLE);
    const auto plan =
        dxca::dsound::planDsGetFormat(isExt, lpwfx != nullptr, cb, pcb != nullptr);
    if (!plan.ok) {
      if (pcb) *pcb = 0u;
      return DSERR_INVALIDPARAM;
    }
    if (lpwfx && plan.copyBytes > 0u) {
      std::memcpy(lpwfx, &fmt_, static_cast<size_t>(plan.copyBytes));
    }
    if (pcb) *pcb = static_cast<DWORD>(plan.writtenBytes);
    return DS_OK;
  }

  HRESULT WINAPI GetStatus(LPDWORD lpdwStatus) override {
    if (!lpdwStatus) return DSERR_INVALIDPARAM;
    dxca::protocol::ScopedHierarchicalCs capLock(&cs_, dxca::protocol::LockLevel::Voice);
    *lpdwStatus = dxca::dsound::composeDsCaptureStatusFlags(capturing_, looping_);
    return DS_OK;
  }

  HRESULT WINAPI Initialize(LPDIRECTSOUNDCAPTURE, LPCDSCBUFFERDESC) override {
    return DSERR_ALREADYINITIALIZED;
  }

  HRESULT WINAPI Lock(DWORD dwReadCursor,
                      DWORD dwReadBytes,
                      LPVOID* pp1,
                      LPDWORD pb1,
                      LPVOID* pp2,
                      LPDWORD pb2,
                      DWORD dwFlags) override {
    if (!dxca::dsound::validateDsCaptureLockArgs(dwFlags, pp1 != nullptr, pb1 != nullptr,
                                                 pp2 != nullptr, pb2 != nullptr)) {
      return DSERR_INVALIDPARAM;
    }
    dxca::protocol::ScopedHierarchicalCs capLock(&cs_, dxca::protocol::LockLevel::Voice);
    uint32_t o1 = 0u;
    uint32_t l1 = 0u;
    uint32_t o2 = 0u;
    uint32_t l2 = 0u;
    const bool entire = (dwFlags & 0x00000001u) != 0u;  // DSCBLOCK_ENTIREBUFFER
    if (!dxca::dsound::computeCircularLockSlices(bufBytes_, dwReadCursor, dwReadBytes, entire, &o1,
                                                 &l1, &o2, &l2)) {
      return DSERR_INVALIDPARAM;
    }
    if (l2 > 0u && (!pp2 || !pb2)) {
      return DSERR_INVALIDPARAM;
    }
    const uint32_t totalLen = l1 + l2;
    for (const auto& existing : activeLocks_) {
      if (dxca::dsound::locksOverlapCircular(bufBytes_, o1, totalLen, existing.off1,
                                             existing.len1 + existing.len2)) {
        return DSERR_INVALIDPARAM;
      }
    }
    ActiveLock al{};
    al.off1 = o1;
    al.len1 = l1;
    al.off2 = o2;
    al.len2 = l2;
    al.p1 = pcmBytes_.data() + o1;
    al.p2 = l2 > 0u ? (pcmBytes_.data() + o2) : nullptr;
    activeLocks_.push_back(al);
    *pp1 = al.p1;
    *pb1 = al.len1;
    if (pp2) *pp2 = al.p2;
    if (pb2) *pb2 = al.len2;
    return DS_OK;
  }

  HRESULT WINAPI Start(DWORD dwFlags) override {
    if (!dxca::dsound::validateDsCaptureStart(dwFlags)) {
      return DSERR_INVALIDPARAM;
    }
    dxca::protocol::ScopedHierarchicalCs capLock(&cs_, dxca::protocol::LockLevel::Voice);
    const bool wantLoop = (dwFlags & DSCBSTART_LOOPING) != 0u;
    const std::string_view curSt =
        capturing_ ? (looping_ ? "PlayingLoop" : "PlayingOneShot") : "Stopped";
    const auto tr =
        dxca::dsound::stepDsNotifyProtocol(curSt, wantLoop ? "PlayLoop" : "PlayOneShot");
    if (capturing_) {
      looping_ = (tr.nextState == "PlayingLoop");
      return DS_OK;
    }
    // Flush any stale unread capture ring bytes from a previous capture session.
    if (DxcaSharedCaptureRingHeader* hdr = winedxca_get_capture_ring_hdr()) {
      const uint64_t w = __atomic_load_n(&hdr->writeByteOffset, __ATOMIC_ACQUIRE);
      __atomic_store_n(&hdr->readByteOffset, w, __ATOMIC_RELEASE);
    }
    looping_ = (tr.nextState == "PlayingLoop");
    capturing_ = (tr.nextState != "Stopped");
    DxcaCmdCaptureControlPayload cfgCmd{DXCA_CAPTURE_ACT_CONFIGURE, fmt_.Format.nSamplesPerSec,
                                        fmt_.Format.nChannels, dxcaFmt_};
    winedxca_submit_packet(DXCA_CMD_CAPTURE_CONTROL, 0u, &cfgCmd, sizeof(cfgCmd), 1, nullptr);
    DxcaCmdCaptureControlPayload startCmd{DXCA_CAPTURE_ACT_START, fmt_.Format.nSamplesPerSec,
                                          fmt_.Format.nChannels, dxcaFmt_};
    winedxca_submit_packet(DXCA_CMD_CAPTURE_CONTROL, 0u, &startCmd, sizeof(startCmd), 1, nullptr);
    if (!notifies_.empty()) {
      ensureNotifyThread();
    }
    return DS_OK;
  }

  HRESULT WINAPI Stop() override {
    std::vector<HANDLE> toSignal;
    {
      dxca::protocol::ScopedHierarchicalCs capLock(&cs_, dxca::protocol::LockLevel::Voice);
      const std::string_view curSt =
          capturing_ ? (looping_ ? "PlayingLoop" : "PlayingOneShot") : "Stopped";
      const auto tr = dxca::dsound::stepDsNotifyProtocol(curSt, "StopCall");
      if (capturing_) {
        capturing_ = (tr.nextState != "Stopped");
        DxcaCmdCaptureControlPayload stopCmd{DXCA_CAPTURE_ACT_STOP, 0u, 0u, 0u};
        winedxca_submit_packet(DXCA_CMD_CAPTURE_CONTROL, 0u, &stopCmd, sizeof(stopCmd), 1, nullptr);
        if (tr.firesOffsetStop) {
          for (const auto& n : notifies_) {
            if (n.dwOffset == static_cast<DWORD>(DSBPN_OFFSETSTOP) && n.hEventNotify) {
              toSignal.push_back(n.hEventNotify);
            }
          }
        }
      }
    }
    for (HANDLE ev : toSignal) {
      SetEvent(ev);
    }
    return DS_OK;
  }

  HRESULT WINAPI Unlock(LPVOID pv1, DWORD cb1, LPVOID pv2, DWORD cb2) override {
    dxca::protocol::ScopedHierarchicalCs capLock(&cs_, dxca::protocol::LockLevel::Voice);
    bool found = false;
    for (auto it = activeLocks_.begin(); it != activeLocks_.end(); ++it) {
      if (dxca::dsound::validateDsUnlockMatch(it->p1 == pv1, cb1, it->len1, pv2 == nullptr, cb2,
                                              it->p2 == pv2, it->len2)) {
        activeLocks_.erase(it);
        found = true;
        break;
      }
    }
    return found ? DS_OK : DSERR_INVALIDPARAM;
  }
  HRESULT WINAPI GetObjectInPath(REFGUID rguidObject,
                                 DWORD dwIndex,
                                 REFGUID rguidInterface,
                                 LPVOID* ppObj) override {
    if (!ppObj) return DSERR_INVALIDPARAM;
    *ppObj = nullptr;
    DWORD matchIdx = 0u;
    const bool anyObj = IsEqualGUID(rguidObject, GUID_All_Objects);
    for (DxcaCaptureFxNode* n : fxChain_) {
      if (!n) continue;
      if (anyObj || IsEqualGUID(n->fxClass(), rguidObject) ||
          IsEqualGUID(n->fxInstance(), rguidObject)) {
        if (matchIdx == dwIndex) {
          return n->queryFx(rguidInterface, ppObj);
        }
        ++matchIdx;
      }
    }
    return DSERR_OBJECTNOTFOUND;
  }
  HRESULT WINAPI GetFXStatus(DWORD dwEffectsCount, LPDWORD pdwFXStatus) override {
    if (!dxca::dsound::validateDsCaptureFxStatus(
            dwEffectsCount, static_cast<uint32_t>(fxChain_.size()), pdwFXStatus != nullptr)) {
      return DSERR_INVALIDPARAM;
    }
    for (DWORD i = 0u; i < dwEffectsCount; ++i) {
      pdwFXStatus[i] = fxChain_[i] ? DSCFXR_LOCSOFTWARE : 0u;
    }
    return DS_OK;
  }

  HRESULT setNotifies(DWORD c, LPCDSBPOSITIONNOTIFY p) {
    if ((c > 0u && !p) || (c == 0u && p != nullptr)) return DSERR_INVALIDPARAM;
    for (DWORD i = 0u; i < c; ++i) {
      const DWORD prevOff = (i > 0u) ? p[i - 1u].dwOffset : 0u;
      if (!dxca::dsound::validateDsNotifyOffsetStep(i, p[i].hEventNotify != nullptr, p[i].dwOffset,
                                                    prevOff, bufBytes_)) {
        return DSERR_INVALIDPARAM;
      }
    }
    dxca::protocol::ScopedHierarchicalCs capLock(&cs_, dxca::protocol::LockLevel::Voice);
    const std::string_view curSt =
        capturing_ ? (looping_ ? "PlayingLoop" : "PlayingOneShot") : "Stopped";
    if (!dxca::dsound::stepDsNotifyProtocol(curSt, "SetNotifies").allowsSetNotifies) {
      return DSERR_INVALIDCALL;
    }
    if (c > 0u) {
      notifies_.assign(p, p + c);
      ensureNotifyThread();
    } else {
      notifies_.clear();
    }
    return DS_OK;
  }

 private:
  IDirectSoundCapture* parent_;
  bool isDs8_ = true;
  WAVEFORMATEXTENSIBLE fmt_;
  uint32_t dxcaFmt_;
  DWORD bufBytes_;
  DWORD flags_;
  CRITICAL_SECTION refCs_{};
  uint32_t refTotal_ = 1u;
  uint32_t refBuf_ = 1u;
  uint32_t refNotify_ = 0u;
  CRITICAL_SECTION cs_{};
  HANDLE notifyStopEvent_ = nullptr;
  HANDLE notifyThread_ = nullptr;
  std::vector<uint8_t> pcmBytes_{};
  std::vector<ActiveLock> activeLocks_{};
  std::vector<DSBPOSITIONNOTIFY> notifies_{};
  std::vector<DxcaCaptureFxNode*> fxChain_{};
  DWORD writeCursor_ = 0u;
  DWORD readCursor_ = 0u;
  bool capturing_ = false;
  bool looping_ = false;
  CaptureNotifyTearoff notifyTearoff_{this};
};

class DxcaDirectSoundCapture final : public IDirectSoundCapture8 {
 public:
  explicit DxcaDirectSoundCapture(bool isDs8 = true) : isDs8_(isDs8) { gState.addObjCount(); }
  ~DxcaDirectSoundCapture() {
    if (sessionAcquired_) gState.releaseSession();
    gState.decObjCount();
  }

  HRESULT WINAPI QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IDirectSoundCapture)) {
      *ppv = static_cast<IDirectSoundCapture*>(this);
      AddRef();
      return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
  }
  ULONG WINAPI AddRef() override { return static_cast<ULONG>(refCount_.addRef()); }
  ULONG WINAPI Release() override {
    const int32_t next = refCount_.release();
    if (next == 0) delete this;
    return static_cast<ULONG>(next);
  }

  HRESULT WINAPI Initialize(LPCGUID lpcGuid) override {
    const bool guidAllowed =
        (lpcGuid == nullptr || IsEqualGUID(*lpcGuid, GUID_NULL) ||
         IsEqualGUID(*lpcGuid, DSDEVID_DefaultCapture) ||
         IsEqualGUID(*lpcGuid, DSDEVID_DefaultVoiceCapture) ||
         isEnumeratedGuid(*lpcGuid, kDefaultCaptureGuid));
    const uint32_t iv = dxca::dsound::validateDsInit(initialized_, guidAllowed);
    if (iv == 1u) return DSERR_ALREADYINITIALIZED;
    if (iv == 2u) return DSERR_NODRIVER;
    if (!gState.acquireSession()) return DSERR_NODRIVER;
    sessionAcquired_ = true;
    initialized_ = true;
    return DS_OK;
  }

  HRESULT WINAPI GetCaps(LPDSCCAPS lpCaps) override {
    if (!initialized_) return DSERR_UNINITIALIZED;
    if (!lpCaps ||
        !dxca::dsound::validateDsStructSize(lpCaps->dwSize,
                                            static_cast<uint32_t>(sizeof(DSCCAPS)))) {
      return DSERR_INVALIDPARAM;
    }
    lpCaps->dwFlags = 0u;
    lpCaps->dwFormats = WAVE_FORMAT_4S16 | WAVE_FORMAT_4M16 | WAVE_FORMAT_2S16 | WAVE_FORMAT_2M16;
    lpCaps->dwChannels = 2u;
    return DS_OK;
  }

  HRESULT WINAPI CreateCaptureBuffer(LPCDSCBUFFERDESC desc,
                                     LPDIRECTSOUNDCAPTUREBUFFER* ppBuf,
                                     LPUNKNOWN pUnkOuter) override {
    if (pUnkOuter) return DSERR_NOAGGREGATION;
    if (!initialized_) return DSERR_UNINITIALIZED;
    if (!desc || !ppBuf ||
        !dxca::dsound::validateDsVersionedStructSize(
            desc->dwSize, static_cast<uint32_t>(sizeof(DSCBUFFERDESC1)),
            static_cast<uint32_t>(sizeof(DSCBUFFERDESC))) ||
        !desc->lpwfxFormat) {
      return DSERR_INVALIDPARAM;
    }
    WAVEFORMATEXTENSIBLE ext{};
    uint32_t fmt = 0u;
    if (!isValidWaveFormat(desc->lpwfxFormat, &ext, &fmt)) {
      return DSERR_BADFORMAT;
    }
    const DWORD fxCount = (desc->dwSize >= sizeof(DSCBUFFERDESC)) ? desc->dwFXCount : 0u;
    const DSCEFFECTDESC* fxDescs =
        (desc->dwSize >= sizeof(DSCBUFFERDESC)) ? desc->lpDSCFXDesc : nullptr;
    if (dxca::dsound::validateDsCaptureCreate(desc->dwFlags, desc->dwBufferBytes,
                                              ext.Format.nBlockAlign, fxCount,
                                              fxDescs != nullptr) != 0u) {
      return DSERR_INVALIDPARAM;
    }
    for (DWORD i = 0u; i < fxCount; ++i) {
      if (!dxca::dsound::validateDsStructSize(fxDescs[i].dwSize,
                                              static_cast<uint32_t>(sizeof(DSCEFFECTDESC)))) {
        return DSERR_INVALIDPARAM;
      }
    }
    auto* buf = new (std::nothrow)
        DxcaCaptureBuffer(this, ext, fmt, desc->dwBufferBytes, desc->dwFlags);
    if (!buf) return DSERR_OUTOFMEMORY;
    buf->setIsDs8(isDs8_);
    if (fxCount > 0u && fxDescs) {
      buf->attachFxList(fxCount, fxDescs);
    }
    *ppBuf = static_cast<IDirectSoundCaptureBuffer*>(buf);
    return DS_OK;
  }

 private:
  dxca::protocol::TryAddRefCounter refCount_{1};
  bool isDs8_ = true;
  bool initialized_ = false;
  bool sessionAcquired_ = false;
};

class DxcaDirectSoundFullDuplex final : public IDirectSoundFullDuplex {
 public:
  explicit DxcaDirectSoundFullDuplex(bool initialized) : initialized_(initialized) {
    gState.addObjCount();
  }
  ~DxcaDirectSoundFullDuplex() { gState.decObjCount(); }

  HRESULT WINAPI QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IDirectSoundFullDuplex)) {
      *ppv = static_cast<IDirectSoundFullDuplex*>(this);
      AddRef();
      return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
  }
  ULONG WINAPI AddRef() override { return static_cast<ULONG>(refCount_.addRef()); }
  ULONG WINAPI Release() override {
    const int32_t next = refCount_.release();
    if (next == 0) delete this;
    return static_cast<ULONG>(next);
  }
  HRESULT WINAPI Initialize(LPCGUID pcGuidCapture,
                            LPCGUID pcGuidRender,
                            LPCDSCBUFFERDESC pcDSCBufferDesc,
                            LPCDSBUFFERDESC pcDSBufferDesc,
                            HWND hWnd,
                            DWORD dwLevel,
                            LPLPDIRECTSOUNDCAPTUREBUFFER8 ppDSCBuffer8,
                            LPLPDIRECTSOUNDBUFFER8 ppDSBuffer8) override {
    if (initialized_) return DSERR_ALREADYINITIALIZED;
    const HRESULT hr = DirectSoundFullDuplexCreate(
        pcGuidCapture, pcGuidRender, pcDSCBufferDesc, pcDSBufferDesc, hWnd, dwLevel, nullptr,
        ppDSCBuffer8, ppDSBuffer8, nullptr);
    if (SUCCEEDED(hr)) {
      initialized_ = true;
    }
    return hr;
  }

 private:
  dxca::protocol::TryAddRefCounter refCount_{1};
  bool initialized_;
};

constexpr GUID kClsidDirectSoundPrivate = {
    0x11ab3ec0u, 0x25ecu, 0x11d1u, {0xa4u, 0xd8u, 0x00u, 0xc0u, 0x4fu, 0xc2u, 0x8au, 0xcau}};
constexpr GUID kPropSetDirectSoundDevice = {
    0x84624f82u, 0x25ecu, 0x11d1u, {0xa4u, 0xd8u, 0x00u, 0xc0u, 0x4fu, 0xc2u, 0x8au, 0xcau}};

class DxcaDirectSoundPrivate final : public IKsPropertySet {
 public:
  DxcaDirectSoundPrivate() { gState.addObjCount(); }
  ~DxcaDirectSoundPrivate() { gState.decObjCount(); }

  HRESULT WINAPI QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IKsPropertySet)) {
      *ppv = static_cast<IKsPropertySet*>(this);
      AddRef();
      return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
  }
  ULONG WINAPI AddRef() override { return static_cast<ULONG>(refCount_.addRef()); }
  ULONG WINAPI Release() override {
    const int32_t next = refCount_.release();
    if (next == 0) delete this;
    return static_cast<ULONG>(next);
  }
  HRESULT WINAPI Get(REFGUID guidPropSet,
                     ULONG dwPropID,
                     LPVOID,
                     ULONG,
                     LPVOID pPropData,
                     ULONG cbPropData,
                     PULONG pcbReturned) override {
    if (!IsEqualGUID(guidPropSet, kPropSetDirectSoundDevice)) {
      return DSERR_UNSUPPORTED;
    }
    if (!pPropData || cbPropData == 0u) return DSERR_INVALIDPARAM;
    // Canonical dsconf.h property IDs verified in Lean (`DxcaCore.FrontendProtocols.dsPrivatePropKind`):
    // 1=WAVEDEVICEMAPPING_A, 2=DESCRIPTION_1, 3=ENUMERATE_1, 4=WAVEDEVICEMAPPING_W,
    // 5=DESCRIPTION_A, 6=DESCRIPTION_W, 7=ENUMERATE_A, 8=ENUMERATE_W.
    struct DsPropWaveMapA {
      LPCSTR DeviceName;
      ULONG DataFlow;
      GUID DeviceId;
    };
    struct DsPropWaveMapW {
      LPCWSTR DeviceName;
      ULONG DataFlow;
      GUID DeviceId;
    };
    struct DsPropDesc1 {
      GUID DeviceId;
      CHAR DescriptionA[256];
      WCHAR DescriptionW[256];
      CHAR ModuleA[260];
      WCHAR ModuleW[260];
      ULONG Type;
      ULONG DataFlow;
      ULONG WaveDeviceId;
      ULONG Devnode;
    };
    struct DsPropDescA {
      ULONG Type;
      ULONG DataFlow;
      GUID DeviceId;
      LPSTR Description;
      LPSTR Module;
      LPSTR Interface;
      ULONG WaveDeviceId;
    };
    struct DsPropDescW {
      ULONG Type;
      ULONG DataFlow;
      GUID DeviceId;
      LPWSTR Description;
      LPWSTR Module;
      LPWSTR Interface;
      ULONG WaveDeviceId;
    };
    using EnumCb1 = BOOL(CALLBACK*)(DsPropDesc1*, LPVOID);
    using EnumCbA = BOOL(CALLBACK*)(DsPropDescA*, LPVOID);
    using EnumCbW = BOOL(CALLBACK*)(DsPropDescW*, LPVOID);
    struct DsPropEnum1 {
      EnumCb1 Callback;
      LPVOID Context;
    };
    struct DsPropEnumA {
      EnumCbA Callback;
      LPVOID Context;
    };
    struct DsPropEnumW {
      EnumCbW Callback;
      LPVOID Context;
    };

    const uint32_t kind = dxca::generated::frontend_math::dsPrivatePropKind(dwPropID);
    switch (kind) {
      case 1u: {  // WAVEDEVICEMAPPING_A
        if (!dxca::dsound::validateDsPrivatePropSize(
                kind, cbPropData, static_cast<uint32_t>(sizeof(DsPropWaveMapA)))) {
          return DSERR_INVALIDPARAM;
        }
        auto* d = static_cast<DsPropWaveMapA*>(pPropData);
        d->DeviceId = (d->DataFlow == 1u) ? kDefaultCaptureGuid : kDefaultPlaybackGuid;
        if (pcbReturned) *pcbReturned = sizeof(DsPropWaveMapA);
        return DS_OK;
      }
      case 4u: {  // WAVEDEVICEMAPPING_W
        if (!dxca::dsound::validateDsPrivatePropSize(
                kind, cbPropData, static_cast<uint32_t>(sizeof(DsPropWaveMapW)))) {
          return DSERR_INVALIDPARAM;
        }
        auto* d = static_cast<DsPropWaveMapW*>(pPropData);
        d->DeviceId = (d->DataFlow == 1u) ? kDefaultCaptureGuid : kDefaultPlaybackGuid;
        if (pcbReturned) *pcbReturned = sizeof(DsPropWaveMapW);
        return DS_OK;
      }
      case 2u: {  // DESCRIPTION_1
        if (!dxca::dsound::validateDsPrivatePropSize(
                kind, cbPropData, static_cast<uint32_t>(sizeof(DsPropDesc1)))) {
          return DSERR_INVALIDPARAM;
        }
        auto* d = static_cast<DsPropDesc1*>(pPropData);
        const bool cap = (d->DataFlow == 1u) || IsEqualGUID(d->DeviceId, kDefaultCaptureGuid);
        d->DeviceId = cap ? kDefaultCaptureGuid : kDefaultPlaybackGuid;
        std::snprintf(d->DescriptionA, sizeof(d->DescriptionA), "%s",
                      cap ? "dxca CoreAudio Capture" : "dxca CoreAudio AUHAL");
        for (size_t i = 0; i < 255u && d->DescriptionA[i]; ++i) {
          d->DescriptionW[i] = static_cast<WCHAR>(static_cast<unsigned char>(d->DescriptionA[i]));
          d->DescriptionW[i + 1u] = L'\0';
        }
        std::snprintf(d->ModuleA, sizeof(d->ModuleA), "%s", cap ? "capture0" : "auhal0");
        for (size_t i = 0; i < 259u && d->ModuleA[i]; ++i) {
          d->ModuleW[i] = static_cast<WCHAR>(static_cast<unsigned char>(d->ModuleA[i]));
          d->ModuleW[i + 1u] = L'\0';
        }
        d->Type = 2u;  // DIRECTSOUNDDEVICE_TYPE_WDM
        d->DataFlow = cap ? 1u : 0u;
        d->WaveDeviceId = 0u;
        d->Devnode = 0u;
        if (pcbReturned) *pcbReturned = sizeof(DsPropDesc1);
        return DS_OK;
      }
      case 5u: {  // DESCRIPTION_A
        if (!dxca::dsound::validateDsPrivatePropSize(
                kind, cbPropData, static_cast<uint32_t>(sizeof(DsPropDescA)))) {
          return DSERR_INVALIDPARAM;
        }
        auto* d = static_cast<DsPropDescA*>(pPropData);
        const bool cap = (d->DataFlow == 1u) || IsEqualGUID(d->DeviceId, kDefaultCaptureGuid);
        static char kRenderDescA[] = "dxca CoreAudio AUHAL";
        static char kCapDescA[] = "dxca CoreAudio Capture";
        static char kRenderModA[] = "auhal0";
        static char kCapModA[] = "capture0";
        static char kIfaceA[] = "dxca://coreaudio";
        d->Type = 2u;
        d->DataFlow = cap ? 1u : 0u;
        d->DeviceId = cap ? kDefaultCaptureGuid : kDefaultPlaybackGuid;
        d->Description = cap ? kCapDescA : kRenderDescA;
        d->Module = cap ? kCapModA : kRenderModA;
        d->Interface = kIfaceA;
        d->WaveDeviceId = 0u;
        if (pcbReturned) *pcbReturned = sizeof(DsPropDescA);
        return DS_OK;
      }
      case 6u: {  // DESCRIPTION_W
        if (!dxca::dsound::validateDsPrivatePropSize(
                kind, cbPropData, static_cast<uint32_t>(sizeof(DsPropDescW)))) {
          return DSERR_INVALIDPARAM;
        }
        auto* d = static_cast<DsPropDescW*>(pPropData);
        const bool cap = (d->DataFlow == 1u) || IsEqualGUID(d->DeviceId, kDefaultCaptureGuid);
        static WCHAR kRenderDescW[] = L"dxca CoreAudio AUHAL";
        static WCHAR kCapDescW[] = L"dxca CoreAudio Capture";
        static WCHAR kRenderModW[] = L"auhal0";
        static WCHAR kCapModW[] = L"capture0";
        static WCHAR kIfaceW[] = L"dxca://coreaudio";
        d->Type = 2u;
        d->DataFlow = cap ? 1u : 0u;
        d->DeviceId = cap ? kDefaultCaptureGuid : kDefaultPlaybackGuid;
        d->Description = cap ? kCapDescW : kRenderDescW;
        d->Module = cap ? kCapModW : kRenderModW;
        d->Interface = kIfaceW;
        d->WaveDeviceId = 0u;
        if (pcbReturned) *pcbReturned = sizeof(DsPropDescW);
        return DS_OK;
      }
      case 3u: {  // ENUMERATE_1
        if (!dxca::dsound::validateDsPrivatePropSize(
                kind, cbPropData, static_cast<uint32_t>(sizeof(DsPropEnum1)))) {
          return DSERR_INVALIDPARAM;
        }
        auto* e = static_cast<DsPropEnum1*>(pPropData);
        if (e->Callback) {
          DsPropDesc1 desc{};
          desc.DataFlow = 0u;
          ULONG ret = 0u;
          Get(guidPropSet, 2u, nullptr, 0u, &desc, sizeof(desc), &ret);
          if (e->Callback(&desc, e->Context)) {
            DsPropDesc1 capDesc{};
            capDesc.DataFlow = 1u;
            Get(guidPropSet, 2u, nullptr, 0u, &capDesc, sizeof(capDesc), &ret);
            e->Callback(&capDesc, e->Context);
          }
        }
        if (pcbReturned) *pcbReturned = sizeof(DsPropEnum1);
        return DS_OK;
      }
      case 7u: {  // ENUMERATE_A
        if (!dxca::dsound::validateDsPrivatePropSize(
                kind, cbPropData, static_cast<uint32_t>(sizeof(DsPropEnumA)))) {
          return DSERR_INVALIDPARAM;
        }
        auto* e = static_cast<DsPropEnumA*>(pPropData);
        if (e->Callback) {
          DsPropDescA desc{};
          desc.DataFlow = 0u;
          ULONG ret = 0u;
          Get(guidPropSet, 5u, nullptr, 0u, &desc, sizeof(desc), &ret);
          if (e->Callback(&desc, e->Context)) {
            DsPropDescA capDesc{};
            capDesc.DataFlow = 1u;
            Get(guidPropSet, 5u, nullptr, 0u, &capDesc, sizeof(capDesc), &ret);
            e->Callback(&capDesc, e->Context);
          }
        }
        if (pcbReturned) *pcbReturned = sizeof(DsPropEnumA);
        return DS_OK;
      }
      case 8u: {  // ENUMERATE_W
        if (!dxca::dsound::validateDsPrivatePropSize(
                kind, cbPropData, static_cast<uint32_t>(sizeof(DsPropEnumW)))) {
          return DSERR_INVALIDPARAM;
        }
        auto* e = static_cast<DsPropEnumW*>(pPropData);
        if (e->Callback) {
          DsPropDescW desc{};
          desc.DataFlow = 0u;
          ULONG ret = 0u;
          Get(guidPropSet, 6u, nullptr, 0u, &desc, sizeof(desc), &ret);
          if (e->Callback(&desc, e->Context)) {
            DsPropDescW capDesc{};
            capDesc.DataFlow = 1u;
            Get(guidPropSet, 6u, nullptr, 0u, &capDesc, sizeof(capDesc), &ret);
            e->Callback(&capDesc, e->Context);
          }
        }
        if (pcbReturned) *pcbReturned = sizeof(DsPropEnumW);
        return DS_OK;
      }
      default:
        return DSERR_UNSUPPORTED;
    }
  }
  HRESULT WINAPI Set(REFGUID guidPropSet, ULONG, LPVOID, ULONG, LPVOID, ULONG) override {
    return IsEqualGUID(guidPropSet, kPropSetDirectSoundDevice) ? DSERR_ACCESSDENIED
                                                               : DSERR_UNSUPPORTED;
  }
  HRESULT WINAPI QuerySupport(REFGUID guidPropSet, ULONG dwPropID, PULONG pTypeSupport) override {
    if (!pTypeSupport) return DSERR_INVALIDPARAM;
    if (IsEqualGUID(guidPropSet, kPropSetDirectSoundDevice) &&
        dxca::generated::frontend_math::dsPrivatePropKind(dwPropID) != 0u) {
      *pTypeSupport = KSPROPERTY_SUPPORT_GET;
      return DS_OK;
    }
    *pTypeSupport = 0u;
    return DSERR_UNSUPPORTED;
  }

 private:
  dxca::protocol::TryAddRefCounter refCount_{1};
};

class DxcaClassFactory final : public IClassFactory {
 public:
  enum class Kind { Render7, Render8, Capture7, Capture8, FullDuplex, Private };
  explicit DxcaClassFactory(Kind kind) : kind_(kind) { gState.addObjCount(); }
  ~DxcaClassFactory() { gState.decObjCount(); }

  HRESULT WINAPI QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IClassFactory)) {
      *ppv = static_cast<IClassFactory*>(this);
      AddRef();
      return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
  }
  ULONG WINAPI AddRef() override { return static_cast<ULONG>(refCount_.addRef()); }
  ULONG WINAPI Release() override {
    const int32_t next = refCount_.release();
    if (next == 0) delete this;
    return static_cast<ULONG>(next);
  }
  HRESULT WINAPI CreateInstance(IUnknown* pUnkOuter, REFIID riid, void** ppv) override {
    if (pUnkOuter) return CLASS_E_NOAGGREGATION;
    if (!ppv) return E_POINTER;
    *ppv = nullptr;
    if (kind_ == Kind::Private) {
      auto* obj = new (std::nothrow) DxcaDirectSoundPrivate();
      if (!obj) return E_OUTOFMEMORY;
      const HRESULT hr = obj->QueryInterface(riid, ppv);
      obj->Release();
      return hr;
    }
    if (kind_ == Kind::FullDuplex) {
      auto* obj = new (std::nothrow) DxcaDirectSoundFullDuplex(false);
      if (!obj) return E_OUTOFMEMORY;
      const HRESULT hr = obj->QueryInterface(riid, ppv);
      obj->Release();
      return hr;
    }
    if (kind_ == Kind::Capture7 || kind_ == Kind::Capture8) {
      auto* obj = new (std::nothrow) DxcaDirectSoundCapture(kind_ == Kind::Capture8);
      if (!obj) return E_OUTOFMEMORY;
      const HRESULT hr = obj->QueryInterface(riid, ppv);
      obj->Release();
      return hr;
    }
    auto* obj = new (std::nothrow) DxcaDirectSound(kind_ == Kind::Render8);
    if (!obj) return E_OUTOFMEMORY;
    const HRESULT hr = obj->QueryInterface(riid, ppv);
    obj->Release();
    return hr;
  }
  HRESULT WINAPI LockServer(BOOL fLock) override {
    if (fLock) {
      gState.addObjCount();
    } else {
      gState.decObjCount();
    }
    return S_OK;
  }

 private:
  dxca::protocol::TryAddRefCounter refCount_{1};
  Kind kind_;
};

}  // namespace

extern "C" {

HRESULT WINAPI DirectSoundCreate(LPCGUID lpcGuid, LPDIRECTSOUND* ppDS, LPUNKNOWN pUnkOuter) {
  if (pUnkOuter) return DSERR_NOAGGREGATION;
  if (!ppDS) return DSERR_INVALIDPARAM;
  *ppDS = nullptr;
  auto* obj = new (std::nothrow) DxcaDirectSound(false);
  if (!obj) return DSERR_OUTOFMEMORY;
  const HRESULT hr = obj->Initialize(lpcGuid);
  if (FAILED(hr)) {
    obj->Release();
    return hr;
  }
  *ppDS = static_cast<IDirectSound*>(reinterpret_cast<IDirectSound*>(obj));
  return DS_OK;
}

HRESULT WINAPI DirectSoundCreate8(LPCGUID lpcGuid, LPDIRECTSOUND8* ppDS8, LPUNKNOWN pUnkOuter) {
  if (pUnkOuter) return DSERR_NOAGGREGATION;
  if (!ppDS8) return DSERR_INVALIDPARAM;
  *ppDS8 = nullptr;
  auto* obj = new (std::nothrow) DxcaDirectSound(true);
  if (!obj) return DSERR_OUTOFMEMORY;
  const HRESULT hr = obj->Initialize(lpcGuid);
  if (FAILED(hr)) {
    obj->Release();
    return hr;
  }
  *ppDS8 = obj;
  return DS_OK;
}

HRESULT WINAPI DirectSoundEnumerateA(LPDSENUMCALLBACKA cb, LPVOID ctx) {
  if (!cb) return DSERR_INVALIDPARAM;
  if (!cb(nullptr, "Primary Sound Driver", "", ctx)) return DS_OK;
  bool foundAny = false;
  char name[128] = {};
  for (uint32_t i = 0u; i < 16u; ++i) {
    if (winedxca_enumerate_device(0u, i, name, sizeof(name)) <= 0) break;
    foundAny = true;
    GUID g = kDefaultPlaybackGuid;
    g.Data4[7] = static_cast<BYTE>(g.Data4[7] + i);
    char mod[32] = {};
    std::snprintf(mod, sizeof(mod), "auhal%u", i);
    if (!cb(&g, name, mod, ctx)) return DS_OK;
  }
  if (!foundAny) {
    GUID g = kDefaultPlaybackGuid;
    cb(&g, "dxca CoreAudio AUHAL", "auhal0", ctx);
  }
  return DS_OK;
}

HRESULT WINAPI DirectSoundEnumerateW(LPDSENUMCALLBACKW cb, LPVOID ctx) {
  if (!cb) return DSERR_INVALIDPARAM;
  if (!cb(nullptr, L"Primary Sound Driver", L"", ctx)) return DS_OK;
  bool foundAny = false;
  char name[128] = {};
  for (uint32_t i = 0u; i < 16u; ++i) {
    if (winedxca_enumerate_device(0u, i, name, sizeof(name)) <= 0) break;
    foundAny = true;
    GUID g = kDefaultPlaybackGuid;
    g.Data4[7] = static_cast<BYTE>(g.Data4[7] + i);
    WCHAR wname[128] = {};
    MultiByteToWideChar(CP_UTF8, 0u, name, -1, wname, 128);
    WCHAR wmod[32] = {};
    std::swprintf(wmod, 32, L"auhal%u", i);
    if (!cb(&g, wname, wmod, ctx)) return DS_OK;
  }
  if (!foundAny) {
    GUID g = kDefaultPlaybackGuid;
    cb(&g, L"dxca CoreAudio AUHAL", L"auhal0", ctx);
  }
  return DS_OK;
}

HRESULT WINAPI DirectSoundCaptureCreate(LPCGUID lpcGuid,
                                        LPDIRECTSOUNDCAPTURE* ppDSC,
                                        LPUNKNOWN pUnkOuter) {
  if (pUnkOuter) return DSERR_NOAGGREGATION;
  if (!ppDSC) return DSERR_INVALIDPARAM;
  *ppDSC = nullptr;
  auto* obj = new (std::nothrow) DxcaDirectSoundCapture(false);
  if (!obj) return DSERR_OUTOFMEMORY;
  const HRESULT hr = obj->Initialize(lpcGuid);
  if (FAILED(hr)) {
    obj->Release();
    return hr;
  }
  *ppDSC = obj;
  return DS_OK;
}

HRESULT WINAPI DirectSoundCaptureCreate8(LPCGUID lpcGuid,
                                         LPDIRECTSOUNDCAPTURE8* ppDSC8,
                                         LPUNKNOWN pUnkOuter) {
  if (pUnkOuter) return DSERR_NOAGGREGATION;
  if (!ppDSC8) return DSERR_INVALIDPARAM;
  *ppDSC8 = nullptr;
  auto* obj = new (std::nothrow) DxcaDirectSoundCapture(true);
  if (!obj) return DSERR_OUTOFMEMORY;
  const HRESULT hr = obj->Initialize(lpcGuid);
  if (FAILED(hr)) {
    obj->Release();
    return hr;
  }
  *ppDSC8 = obj;
  return DS_OK;
}

HRESULT WINAPI DirectSoundCaptureEnumerateA(LPDSENUMCALLBACKA cb, LPVOID ctx) {
  if (!cb) return DSERR_INVALIDPARAM;
  if (!cb(nullptr, "Primary Sound Capture Driver", "", ctx)) return DS_OK;
  bool foundAny = false;
  char name[128] = {};
  for (uint32_t i = 0u; i < 16u; ++i) {
    if (winedxca_enumerate_device(1u, i, name, sizeof(name)) <= 0) break;
    foundAny = true;
    GUID g = kDefaultCaptureGuid;
    g.Data4[7] = static_cast<BYTE>(g.Data4[7] + i);
    char mod[32] = {};
    std::snprintf(mod, sizeof(mod), "capture%u", i);
    if (!cb(&g, name, mod, ctx)) return DS_OK;
  }
  if (!foundAny) {
    GUID g = kDefaultCaptureGuid;
    cb(&g, "dxca CoreAudio Capture", "capture0", ctx);
  }
  return DS_OK;
}

HRESULT WINAPI DirectSoundCaptureEnumerateW(LPDSENUMCALLBACKW cb, LPVOID ctx) {
  if (!cb) return DSERR_INVALIDPARAM;
  if (!cb(nullptr, L"Primary Sound Capture Driver", L"", ctx)) return DS_OK;
  bool foundAny = false;
  char name[128] = {};
  for (uint32_t i = 0u; i < 16u; ++i) {
    if (winedxca_enumerate_device(1u, i, name, sizeof(name)) <= 0) break;
    foundAny = true;
    GUID g = kDefaultCaptureGuid;
    g.Data4[7] = static_cast<BYTE>(g.Data4[7] + i);
    WCHAR wname[128] = {};
    MultiByteToWideChar(CP_UTF8, 0u, name, -1, wname, 128);
    WCHAR wmod[32] = {};
    std::swprintf(wmod, 32, L"capture%u", i);
    if (!cb(&g, wname, wmod, ctx)) return DS_OK;
  }
  if (!foundAny) {
    GUID g = kDefaultCaptureGuid;
    cb(&g, L"dxca CoreAudio Capture", L"capture0", ctx);
  }
  return DS_OK;
}

HRESULT WINAPI GetDeviceID(LPCGUID pGuidSrc, LPGUID pGuidDest) {
  if (!pGuidSrc || !pGuidDest) return DSERR_INVALIDPARAM;
  uint32_t srcKind = 0u;
  if (IsEqualGUID(*pGuidSrc, DSDEVID_DefaultPlayback)) srcKind = 1u;
  else if (IsEqualGUID(*pGuidSrc, DSDEVID_DefaultVoicePlayback)) srcKind = 2u;
  else if (IsEqualGUID(*pGuidSrc, DSDEVID_DefaultCapture)) srcKind = 3u;
  else if (IsEqualGUID(*pGuidSrc, DSDEVID_DefaultVoiceCapture)) srcKind = 4u;
  else if (isEnumeratedGuid(*pGuidSrc, kDefaultPlaybackGuid) ||
           isEnumeratedGuid(*pGuidSrc, kDefaultCaptureGuid)) srcKind = 5u;
  const uint32_t res = dxca::dsound::resolveDsGetDeviceId(srcKind);
  if (res == 1u) {
    *pGuidDest = kDefaultPlaybackGuid;
    return DS_OK;
  }
  if (res == 2u) {
    *pGuidDest = kDefaultCaptureGuid;
    return DS_OK;
  }
  if (res == 3u) {
    *pGuidDest = *pGuidSrc;
    return DS_OK;
  }
  return DSERR_NODRIVER;
}

HRESULT WINAPI DirectSoundFullDuplexCreate(LPCGUID pcGuidCapture,
                                           LPCGUID pcGuidRender,
                                           LPCDSCBUFFERDESC pcDSCBufferDesc,
                                           LPCDSBUFFERDESC pcDSBufferDesc,
                                           HWND hWnd,
                                           DWORD dwLevel,
                                           LPDIRECTSOUNDFULLDUPLEX* ppDSFD,
                                           LPDIRECTSOUNDCAPTUREBUFFER8* ppDSCBuffer8,
                                           LPDIRECTSOUNDBUFFER8* ppDSBuffer8,
                                           LPUNKNOWN pUnkOuter) {
  if (pUnkOuter) return DSERR_NOAGGREGATION;
  if (!pcDSCBufferDesc || !pcDSBufferDesc || !ppDSCBuffer8 || !ppDSBuffer8) {
    return DSERR_INVALIDPARAM;
  }
  *ppDSCBuffer8 = nullptr;
  *ppDSBuffer8 = nullptr;
  if (ppDSFD) *ppDSFD = nullptr;

  LPDIRECTSOUNDCAPTURE8 cap = nullptr;
  HRESULT hr = DirectSoundCaptureCreate8(pcGuidCapture, &cap, nullptr);
  if (FAILED(hr)) return hr;
  LPDIRECTSOUNDCAPTUREBUFFER capBuf = nullptr;
  hr = cap->CreateCaptureBuffer(pcDSCBufferDesc, &capBuf, nullptr);
  cap->Release();
  if (FAILED(hr)) return hr;

  LPDIRECTSOUND8 ds = nullptr;
  hr = DirectSoundCreate8(pcGuidRender, &ds, nullptr);
  if (FAILED(hr)) {
    capBuf->Release();
    return hr;
  }
  hr = ds->SetCooperativeLevel(hWnd, dwLevel);
  if (FAILED(hr)) {
    capBuf->Release();
    ds->Release();
    return hr;
  }
  LPDIRECTSOUNDBUFFER dsBuf = nullptr;
  hr = ds->CreateSoundBuffer(pcDSBufferDesc, &dsBuf, nullptr);
  ds->Release();
  if (FAILED(hr)) {
    capBuf->Release();
    return hr;
  }
  const HRESULT hrCapQi =
      capBuf->QueryInterface(IID_IDirectSoundCaptureBuffer8, reinterpret_cast<void**>(ppDSCBuffer8));
  capBuf->Release();
  const HRESULT hrDsQi =
      dsBuf->QueryInterface(IID_IDirectSoundBuffer8, reinterpret_cast<void**>(ppDSBuffer8));
  dsBuf->Release();
  if (FAILED(hrCapQi) || FAILED(hrDsQi) || !*ppDSCBuffer8 || !*ppDSBuffer8) {
    if (*ppDSCBuffer8) {
      (*ppDSCBuffer8)->Release();
      *ppDSCBuffer8 = nullptr;
    }
    if (*ppDSBuffer8) {
      (*ppDSBuffer8)->Release();
      *ppDSBuffer8 = nullptr;
    }
    return FAILED(hrCapQi) ? hrCapQi : (FAILED(hrDsQi) ? hrDsQi : DSERR_INVALIDPARAM);
  }
  if (ppDSFD) {
    auto* fd = new (std::nothrow) DxcaDirectSoundFullDuplex(true);
    if (!fd) {
      (*ppDSCBuffer8)->Release();
      (*ppDSBuffer8)->Release();
      *ppDSCBuffer8 = nullptr;
      *ppDSBuffer8 = nullptr;
      return DSERR_OUTOFMEMORY;
    }
    *ppDSFD = fd;
  }
  return DS_OK;
}

HRESULT WINAPI DllGetClassObject(REFCLSID rclsid, REFIID riid, LPVOID* ppv) {
  if (!ppv) return E_POINTER;
  *ppv = nullptr;
  DxcaClassFactory::Kind kind{};
  if (IsEqualGUID(rclsid, CLSID_DirectSound)) {
    kind = DxcaClassFactory::Kind::Render7;
  } else if (IsEqualGUID(rclsid, CLSID_DirectSound8)) {
    kind = DxcaClassFactory::Kind::Render8;
  } else if (IsEqualGUID(rclsid, CLSID_DirectSoundCapture)) {
    kind = DxcaClassFactory::Kind::Capture7;
  } else if (IsEqualGUID(rclsid, CLSID_DirectSoundCapture8)) {
    kind = DxcaClassFactory::Kind::Capture8;
  } else if (IsEqualGUID(rclsid, CLSID_DirectSoundFullDuplex)) {
    kind = DxcaClassFactory::Kind::FullDuplex;
  } else if (IsEqualGUID(rclsid, kClsidDirectSoundPrivate)) {
    kind = DxcaClassFactory::Kind::Private;
  } else {
    return CLASS_E_CLASSNOTAVAILABLE;
  }
  auto* cf = new (std::nothrow) DxcaClassFactory(kind);
  if (!cf) return E_OUTOFMEMORY;
  const HRESULT hr = cf->QueryInterface(riid, ppv);
  cf->Release();
  return hr;
}

HRESULT WINAPI DllCanUnloadNow(void) {
  return gState.objCount() == 0 ? S_OK : S_FALSE;
}

}  // extern "C"
