#pragma once

#include <windows.h>
#include <array>
#include <cstdint>
#include <cstring>

#include "dsound_math.hpp"
#include "generated/frontend_math.generated.hpp"

namespace dxca::dsound::detail {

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

inline uint32_t resolvePrimaryFxSlotIdx(REFGUID primaryGuid) noexcept {
  for (uint32_t i = 0u; i < 4u; ++i) {
    if (IsEqualGUID(primaryGuid, kEax40SlotGuids[i]) ||
        IsEqualGUID(primaryGuid, kEax50SlotGuids[i])) {
      return dxca::dsound::resolveEax45PrimarySlot(i);
    }
  }
  return dxca::dsound::resolveEax45PrimarySlot(4u);
}

inline uint32_t matchEax45SlotGuid(REFGUID g, uint32_t primarySlotIdx = 0u) noexcept {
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

inline uint32_t mapEaxEffectGuid(REFGUID g) noexcept {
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

}  // namespace dxca::dsound::detail
