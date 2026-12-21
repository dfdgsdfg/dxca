// SPDX-License-Identifier: LGPL-2.1-or-later
// @formal-binding: F-OAL-1.1, F-OAL-2.1 | lean: DxcaCore.OpenAlAndDspBounds, DxcaCore.IdSpace, DxcaCore.EfxSchema, DxcaCore.EaxLowering, DxcaCore.CircularCursor | tla: EaxDeferredCommit.tla, LockHierarchy.tla
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "al_types.h"
#include "dxca/generated/frontend_math.generated.hpp"
#include "dxca/generated/pcm_format.generated.hpp"
#include "dxca/id_space.h"
#include "dxca/protocol/com_lifecycle.hpp"
#include "dxca/protocol/efx_ir.hpp"
#include "dxca/shared_planes.h"
#include "openal/openal_math.hpp"
#include "winedxca_pe.h"
#include "xaudio2/xaudio2_math.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <vector>

struct ALCdevice_struct {
  bool open = false;
  bool isCapture = false;
  bool isLoopback = false;
  bool paused = false;
  ALCenum lastError = ALC_NO_ERROR;
  uint32_t captureSampleRate = 48000u;
  uint32_t captureDxcaFmt = DXCA_FMT_MONO16;
  uint32_t captureChannels = 1u;
  uint32_t captureBytesPerFrame = 2u;
  bool captureRunning = false;
  uint32_t loopbackFreq = 44100u;
  ALCenum loopbackChannels = ALC_STEREO_SOFT;
  ALCenum loopbackType = ALC_SHORT_SOFT;
  std::array<bool, DXCA_ID_MAX_VOICES> pausedOnSuspend{};
  char name[128] = "dxca CoreAudio";
};

struct ALCcontext_struct {
  bool active = false;
  ALCdevice* device = nullptr;
  ALenum lastError = AL_NO_ERROR;
  uint64_t generation = 0u;
};

namespace {

constexpr ALfloat kPi = 3.14159265358979323846f;
constexpr uint32_t kMaxContexts = 16u;
constexpr uint32_t kMaxPeBuffers = DXCA_ID_MAX_BUFFERS;
constexpr uint32_t kMaxPeSources = DXCA_ID_MAX_VOICES;
constexpr uint32_t kOpenAlVoiceBase = DXCA_OPENAL_VOICE_BASE;
constexpr uint32_t kOpenAlBufferBase = DXCA_OPENAL_BUFFER_BASE;
constexpr uint32_t kOpenAlBufferEnd = DXCA_OPENAL_BUFFER_BASE + DXCA_OPENAL_BUFFER_COUNT;
constexpr uint32_t kMaxSourceFifo = DXCA_ID_MAX_VOICE_QUEUE;
constexpr uint32_t kMaxEfxEffects = DXCA_ID_MAX_EFX_EFFECTS;
constexpr uint32_t kMaxEfxFilters = DXCA_ID_MAX_EFX_FILTERS;
constexpr uint32_t kOpenAlEffectBase = DXCA_OPENAL_EFFECT_BASE;
constexpr uint32_t kOpenAlEffectEnd = DXCA_OPENAL_EFFECT_BASE + DXCA_OPENAL_EFFECT_COUNT;
constexpr uint32_t kOpenAlFilterBase = DXCA_OPENAL_FILTER_BASE;
constexpr uint32_t kOpenAlFilterEnd = DXCA_OPENAL_FILTER_BASE + DXCA_OPENAL_FILTER_COUNT;
constexpr uint32_t kMaxAuxSlots = DXCA_ID_MAX_AUX_SLOTS;
constexpr uint32_t kMaxAuxSends = 4u;
constexpr ALuint kOpenAlAuxSlotBase = DXCA_OPENAL_AUX_SLOT_BASE;
constexpr ALuint kOpenAlAuxSlotEnd = DXCA_OPENAL_AUX_SLOT_BASE + DXCA_OPENAL_AUX_SLOT_COUNT;
constexpr ALuint kEaxEffectBase = DXCA_OPENAL_EAX_EFFECT_BASE;
constexpr ALuint kEaxAuxSlotBase = DXCA_OPENAL_EAX_AUX_SLOT_BASE;
constexpr ALuint kEax20EffectId = DXCA_OPENAL_EAX20_EFFECT_ID;
constexpr ALuint kEax20SlotId = DXCA_OPENAL_EAX_AUX_SLOT_BASE;
constexpr ALuint kEax20DeferredBit = 0x80000000u;

bool isCurrentContextLoopback();

struct OalBatchGuard {
  bool emit_ = false;
  OalBatchGuard() {
    emit_ = dxca::openal::shouldEmitBatch(isCurrentContextLoopback());
    if (emit_) {
      winedxca_submit_packet(DXCA_CMD_BATCH_BEGIN, 0u, nullptr, 0u, 0, nullptr);
    }
  }
  ~OalBatchGuard() {
    if (emit_) {
      winedxca_submit_packet(DXCA_CMD_BATCH_END, 0u, nullptr, 0u, 1, nullptr);
    }
  }
};

constexpr GUID kOalGuidNull = {0u, 0u, 0u, {0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u}};

inline bool oalGuidEq(const GUID& a, const GUID& b) noexcept {
  return std::memcmp(&a, &b, sizeof(GUID)) == 0;
}

struct Eax20ListenerProps {
  int32_t lRoom = -1000;
  int32_t lRoomHF = -100;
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

struct Eax30ListenerProps {
  uint32_t ulEnvironment = 0u;
  float flEnvironmentSize = 7.5f;
  float flEnvironmentDiffusion = 1.0f;
  int32_t lRoom = -1000;
  int32_t lRoomHF = -100;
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

struct Eax45ContextProps {
  GUID guidPrimaryFXSlotID = kEax40SlotGuids[0];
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
struct Eax50ContextWire {
  GUID guidPrimaryFXSlotID;
  float flDistanceFactor;
  float flAirAbsorptionHF;
  float flHFReference;
  float flMacroFXFactor;
};
struct EaxSessionWire {
  uint32_t ulEAXVersion;
  uint32_t ulMaxActiveSends;
};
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
  GUID activeSlots[4] = {kEax40SlotGuids[0], kOalGuidNull, kOalGuidNull, kOalGuidNull};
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
struct Eax45SourceSendWire {
  GUID guidReceivingFXSlotID;
  int32_t lSend;
  int32_t lSendHF;
};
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
struct Eax45SourceOcclusionSendWire {
  GUID guidReceivingFXSlotID;
  int32_t lOcclusion;
  float flOcclusionLFRatio;
  float flOcclusionRoomRatio;
  float flOcclusionDirectRatio;
};
struct Eax45SourceExclusionSendWire {
  GUID guidReceivingFXSlotID;
  int32_t lExclusion;
  float flExclusionLFRatio;
};
struct Eax45SourceSpeakerLevelWire {
  int32_t lSpeakerID;
  int32_t lLevel;
};
struct Eax45Source2dWire {
  int32_t lDirect;
  int32_t lDirectHF;
  int32_t lRoom;
  int32_t lRoomHF;
  uint32_t ulFlags;
};

static_assert(sizeof(Eax20ListenerProps) == 56u);
static_assert(sizeof(Eax20BufferProps) == 52u);
static_assert(sizeof(Eax30ListenerProps) == 112u);
static_assert(sizeof(Eax30BufferProps) == 72u);
static_assert(sizeof(Eax40ContextWire) == 28u);
static_assert(sizeof(Eax50ContextWire) == 32u);
static_assert(sizeof(EaxSessionWire) == 8u);
static_assert(sizeof(Eax50SourceAllWire) == 76u);
static_assert(sizeof(Eax45SourceSendWire) == 24u);
static_assert(sizeof(Eax45SourceAllSendWire) == 48u);
static_assert(sizeof(Eax45SourceOcclusionSendWire) == 32u);
static_assert(sizeof(Eax45SourceExclusionSendWire) == 24u);
static_assert(sizeof(Eax45SourceSpeakerLevelWire) == 8u);
static_assert(sizeof(Eax45Source2dWire) == 20u);
static_assert(offsetof(Eax45SlotProps, lVolume) == sizeof(GUID));
static_assert(offsetof(Eax45SlotProps, lOcclusion) == sizeof(GUID) + 12u);
static_assert(offsetof(Eax30BufferProps, flObstructionLFRatio) ==
              offsetof(Eax30BufferProps, lObstruction) + 4u);
static_assert(offsetof(Eax30BufferProps, flOcclusionDirectRatio) ==
              offsetof(Eax30BufferProps, lOcclusion) + 12u);
static_assert(offsetof(Eax30BufferProps, flExclusionLFRatio) ==
              offsetof(Eax30BufferProps, lExclusion) + 4u);

uint32_t resolveOalPrimaryFxSlotIdx(const GUID& primaryGuid) noexcept {
  for (uint32_t i = 0u; i < 4u; ++i) {
    if (oalGuidEq(primaryGuid, kEax40SlotGuids[i]) || oalGuidEq(primaryGuid, kEax50SlotGuids[i])) {
      return dxca::generated::frontend_math::resolveEax45PrimarySlot(i);
    }
  }
  return dxca::generated::frontend_math::resolveEax45PrimarySlot(4u);
}

uint32_t matchOalEax45SlotGuid(const GUID& g, uint32_t primarySlotIdx = 0u) noexcept {
  for (uint32_t i = 0u; i < 4u; ++i) {
    if (oalGuidEq(g, kEax40SlotGuids[i]) || oalGuidEq(g, kEax50SlotGuids[i])) {
      return i;
    }
  }
  if (oalGuidEq(g, kEaxPrimaryFxSlotGuid)) {
    return dxca::generated::frontend_math::resolveEax45PrimarySlot(primarySlotIdx);
  }
  return UINT32_MAX;
}

uint32_t mapOalEaxEffectGuid(const GUID& g) noexcept {
  uint32_t code = 13u;
  if (oalGuidEq(g, kOalGuidNull)) code = 0u;
  else if (oalGuidEq(g, kEaxEffectReverb)) code = 1u;
  else if (oalGuidEq(g, kEaxEffectChorus)) code = 2u;
  else if (oalGuidEq(g, kEaxEffectDistortion)) code = 3u;
  else if (oalGuidEq(g, kEaxEffectEcho)) code = 4u;
  else if (oalGuidEq(g, kEaxEffectFlanger)) code = 5u;
  else if (oalGuidEq(g, kEaxEffectFreqShifter)) code = 6u;
  else if (oalGuidEq(g, kEaxEffectVocalMorpher)) code = 7u;
  else if (oalGuidEq(g, kEaxEffectPitchShifter)) code = 8u;
  else if (oalGuidEq(g, kEaxEffectRingMod)) code = 9u;
  else if (oalGuidEq(g, kEaxEffectAutoWah)) code = 10u;
  else if (oalGuidEq(g, kEaxEffectCompressor)) code = 11u;
  else if (oalGuidEq(g, kEaxEffectEqualizer)) code = 12u;
  return dxca::openal::resolveEffectGuidKind(code);
}

void initOalEax45EffectDefaults(Eax45SlotProps& sl) noexcept {
  sl.fxRawWords.fill(0u);
  auto putF32 = [&sl](size_t idx, float v) noexcept {
    std::memcpy(&sl.fxRawWords[idx], &v, sizeof(float));
  };
  auto putI32 = [&sl](size_t idx, int32_t v) noexcept {
    std::memcpy(&sl.fxRawWords[idx], &v, sizeof(int32_t));
  };
  auto putU32 = [&sl](size_t idx, uint32_t v) noexcept { sl.fxRawWords[idx] = v; };
  switch (mapOalEaxEffectGuid(sl.guidLoadEffect)) {
    case DXCA_EFX_EFFECT_EAXREVERB:
    case DXCA_EFX_EFFECT_REVERB:
      sl.reverb = Eax30ListenerProps{};
      break;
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

struct BufferMeta {
  bool allocated = false;
  uint32_t format = 0u;
  uint32_t sampleRate = 0u;
  uint32_t byteSize = 0u;
  uint32_t channels = 0u;
  uint32_t bits = 0u;
  uint32_t frameCount = 0u;
  uint32_t bytesPerFrame = 0u;
  uint32_t attachedCount = 0u;
  ALint loopStart = 0;
  ALint loopEnd = 0;
  ALint unpackBlockAlign = 0;
  ALint packBlockAlign = 0;
  std::vector<float> loopbackPcm{};
};

struct SourceMeta {
  bool allocated = false;
  bool queueMode = false;
  ALuint staticBufferId = 0u;
  float gain = 1.0f;
  float pitch = 1.0f;
  float minGain = 0.0f;
  float maxGain = 1.0f;
  float refDist = 1.0f;
  float maxDist = 1.0e6f;
  float rolloff = 1.0f;
  float pos[3] = {0.0f, 0.0f, 0.0f};
  float vel[3] = {0.0f, 0.0f, 0.0f};
  float direction[3] = {0.0f, 0.0f, 0.0f};
  float coneInnerAngle = 360.0f;
  float coneOuterAngle = 360.0f;
  float coneOuterGain = 0.0f;
  float coneOuterGainHf = 1.0f;
  float airAbsorptionFactor = 0.0f;
  float roomRolloffFactor = 0.0f;
  uint32_t looping = 0u;
  uint32_t sourceRelative = 0u;
  ALint directChannelsSoft = AL_FALSE;
  ALint spatializeSoft = AL_AUTO_SOFT;
  ALint resamplerSoft = 0;
  ALint directFilterGainHfAuto = AL_TRUE;
  ALint auxSendFilterGainAuto = AL_TRUE;
  ALint auxSendFilterGainHfAuto = AL_TRUE;

  uint32_t directFilterId = 0u;
  std::array<uint32_t, kMaxAuxSends> auxSlotId{};
  std::array<uint32_t, kMaxAuxSends> auxFilterId{};
  uint32_t inlineFilterFlags = 0u;
  float directInlineGain = 1.0f;
  float directInlineGainHf = 1.0f;
  std::array<float, kMaxAuxSends> auxInlineGain = {1.0f, 1.0f, 1.0f, 1.0f};
  std::array<float, kMaxAuxSends> auxInlineGainHf = {1.0f, 1.0f, 1.0f, 1.0f};

  std::array<ALuint, kMaxSourceFifo> fifo{};
  uint32_t fifoHead = 0u;
  uint32_t fifoCount = 0u;
  uint32_t nextQueueSeq = 0u;
  uint32_t unqueuedTotal = 0u;
  uint32_t lastLifecycleSeq = 0u;
  ALint expectedState = AL_INITIAL;
  bool optimisticStop = false;
  uint32_t optimisticStopSeq = 0u;
  bool unixQueueCleared = false;
  double loopbackFramePos = 0.0;
  uint32_t loopbackQueueIdx = 0u;
  bool loopbackSeekPending = false;
  Eax20BufferProps eaxCommitted{};
  Eax20BufferProps eaxDeferred{};
  bool eax20Dirty = false;
  Eax30BufferProps eax30Committed{};
  Eax30BufferProps eax30Deferred{};
  bool eax30Dirty = false;
  Eax45SourceProps eax45Committed{};
  Eax45SourceProps eax45Deferred{};
  bool eax45Dirty = false;
  uint32_t activeEaxVersion = 0u;
  bool eaxRoomMuted = false;
  bool hadEaxPan = false;
};

struct EffectMeta {
  bool allocated = false;
  ALenum type = AL_EFFECT_NULL;
  float density = 1.0f;
  float diffusion = 1.0f;
  float gain = 0.32f;
  float gainHf = 0.89f;
  float gainLf = 1.0f;
  float decayTime = 1.49f;
  float decayHfRatio = 0.83f;
  float decayLfRatio = 1.0f;
  float reflectionsGain = 0.05f;
  float reflectionsDelay = 0.007f;
  float reflectionsPan[3] = {0.0f, 0.0f, 0.0f};
  float lateReverbGain = 1.26f;
  float lateReverbDelay = 0.011f;
  float lateReverbPan[3] = {0.0f, 0.0f, 0.0f};
  float echoTime = 0.25f;
  float echoDepth = 0.0f;
  float modTime = 0.25f;
  float modDepth = 0.0f;
  float airAbsorptionGainHf = 0.994f;
  float hfReference = 5000.0f;
  float lfReference = 250.0f;
  float roomRolloffFactor = 0.0f;
  ALint decayHfLimit = AL_TRUE;

  // Non-reverb EFX effect parameters.
  ALint chorusWaveform = 1;
  ALint chorusPhase = 90;
  float chorusRate = 1.1f;
  float chorusDepth = 0.1f;
  float chorusFeedback = 0.25f;
  float chorusDelay = 0.016f;

  float distEdge = 0.2f;
  float distGain = 0.05f;
  float distLowpassCutoff = 8000.0f;
  float distEqCenter = 3600.0f;
  float distEqBandwidth = 3600.0f;

  float echoDamping = 0.5f;
  float echoDelay = 0.1f;
  float echoLrDelay = 0.1f;
  float echoFeedback = 0.5f;
  float echoSpread = -1.0f;

  ALint flangerWaveform = 1;
  ALint flangerPhase = 0;
  float flangerRate = 0.27f;
  float flangerDepth = 1.0f;
  float flangerFeedback = -0.5f;
  float flangerDelay = 0.002f;

  float ringModFreq = 440.0f;
  float ringModHighpassCutoff = 800.0f;
  ALint ringModWaveform = 0;

  float autowahAttack = 0.06f;
  float autowahRelease = 0.06f;
  float autowahResonance = 1000.0f;
  float autowahPeakGain = 11.22f;

  ALint compressorOnOff = 1;

  float eqLowGain = 1.0f;
  float eqLowCutoff = 200.0f;
  float eqMid1Gain = 1.0f;
  float eqMid1Center = 500.0f;
  float eqMid1Width = 1.0f;
  float eqMid2Gain = 1.0f;
  float eqMid2Center = 3000.0f;
  float eqMid2Width = 1.0f;
  float eqHighGain = 1.0f;
  float eqHighCutoff = 6000.0f;

  float freqShifterFreq = 0.0f;
  ALint freqShifterLeftDir = 0;
  ALint freqShifterRightDir = 0;

  ALint vocalMorpherPhonemeA = 0;
  ALint vocalMorpherPhonemeACoarse = 0;
  ALint vocalMorpherPhonemeB = 10;
  ALint vocalMorpherPhonemeBCoarse = 0;
  ALint vocalMorpherWaveform = 0;
  float vocalMorpherRate = 1.41f;

  ALint pitchShifterCoarseTune = 12;
  ALint pitchShifterFineTune = 0;

  float dedicatedGain = 1.0f;
};

struct FilterMeta {
  bool allocated = false;
  ALenum type = AL_FILTER_NULL;
  float gain = 1.0f;
  float gainHf = 1.0f;
  float gainLf = 1.0f;
};

struct AuxSlotMeta {
  bool allocated = false;
  ALuint effectId = 0u;
  float gain = 1.0f;
  ALint auxSendAuto = AL_TRUE;
};

struct ListenerCache {
  float pos[3] = {0.0f, 0.0f, 0.0f};
  float vel[3] = {0.0f, 0.0f, 0.0f};
  float at[3] = {0.0f, 0.0f, -1.0f};
  float up[3] = {0.0f, 1.0f, 0.0f};
  float gain = 1.0f;
  float metersPerUnit = 1.0f;
};

CRITICAL_SECTION gOalCs{};
LONG gOalCsInitState = 0;
DWORD gTlsCtxSlot = TLS_OUT_OF_INDEXES;
uint64_t gNextContextGen = 1u;
thread_local uint64_t gTlsCtxGen = 0u;

ALCdevice_struct gDevice{};
ALCdevice_struct gCaptureDevice{};
ALCdevice_struct gLoopbackDevice{};
std::array<ALCcontext_struct, kMaxContexts> gContexts{};
ALCcontext* gCurrentContext = nullptr;
ALCenum gAlcGlobalError = ALC_NO_ERROR;
ALenum gAlGlobalError = AL_NO_ERROR;

ALenum gDistanceModel = AL_INVERSE_DISTANCE_CLAMPED;
ALfloat gDopplerFactor = 1.0f;
ALfloat gDopplerVelocity = 1.0f;
ALfloat gSpeedOfSound = 343.3f;
ListenerCache gListener{};
std::array<BufferMeta, kMaxPeBuffers> gBuffers{};
std::array<SourceMeta, kMaxPeSources> gSources{};
std::array<EffectMeta, kMaxEfxEffects> gEffects{};
std::array<FilterMeta, kMaxEfxFilters> gFilters{};
std::array<AuxSlotMeta, kMaxAuxSlots + 1u> gAuxSlots{};
Eax20ListenerProps gEaxCommitted{};
Eax20ListenerProps gEaxDeferred{};
bool gEax20Dirty = false;
Eax30ListenerProps gEax30Committed{};
Eax30ListenerProps gEax30Deferred{};
bool gEax30Dirty = false;
Eax45ContextProps gEax45ContextCommitted{};
Eax45ContextProps gEax45ContextDeferred{};
bool gEax45ContextDirty = false;
std::array<Eax45SlotProps, 4u> gEax45SlotsCommitted{};
std::array<Eax45SlotProps, 4u> gEax45SlotsDeferred{};
std::array<bool, 4u> gEax45SlotDirty{};
bool gEaxActive = false;

bool gOutputListCached = false;
char gOutputMultiSz[2048] = "dxca CoreAudio\0";
char gDefaultOutputName[128] = "dxca CoreAudio";

bool gCaptureListCached = false;
char gCaptureMultiSz[2048] = "dxca Silence Capture\0";
char gDefaultCaptureName[128] = "dxca Silence Capture";

const char kAlExtensionsWithEax[] =
    "AL_EXT_FLOAT32 AL_EXT_MCFORMATS AL_EXT_STATIC_BUFFER AL_EXT_OFFSET "
    "AL_EXT_LINEAR_DISTANCE AL_EXT_EXPONENT_DISTANCE AL_EXT_IMA4 "
    "AL_SOFT_direct_channels AL_SOFT_source_spatialize AL_SOFT_source_resampler "
    "AL_SOFT_loop_points AL_SOFT_source_latency AL_SOFT_source_length "
    "AL_SOFT_block_alignment AL_SOFT_MSADPCM EAX EAX2.0 EAX3.0 EAX4.0 EAX5.0";
const char kAlExtensionsNoEax[] =
    "AL_EXT_FLOAT32 AL_EXT_MCFORMATS AL_EXT_STATIC_BUFFER AL_EXT_OFFSET "
    "AL_EXT_LINEAR_DISTANCE AL_EXT_EXPONENT_DISTANCE AL_EXT_IMA4 "
    "AL_SOFT_direct_channels AL_SOFT_source_spatialize AL_SOFT_source_resampler "
    "AL_SOFT_loop_points AL_SOFT_source_latency AL_SOFT_source_length "
    "AL_SOFT_block_alignment AL_SOFT_MSADPCM";
const char kAlcExtensionsWithEfx[] =
    "ALC_ENUMERATION_EXT ALC_ENUMERATE_ALL_EXT ALC_EXT_CAPTURE ALC_EXT_DISCONNECT "
    "ALC_EXT_THREAD_LOCAL_CONTEXT ALC_SOFT_HRTF ALC_SOFT_pause_device ALC_SOFT_loopback ALC_EXT_EFX";
const char kAlcExtensionsNoEfx[] =
    "ALC_ENUMERATION_EXT ALC_ENUMERATE_ALL_EXT ALC_EXT_CAPTURE ALC_EXT_DISCONNECT "
    "ALC_EXT_THREAD_LOCAL_CONTEXT ALC_SOFT_HRTF ALC_SOFT_pause_device ALC_SOFT_loopback";

bool isOutputDeviceOpen(const ALCdevice* dev) {
  return (dev == &gDevice || dev == &gLoopbackDevice) && dev->open;
}

ALCcontext* activeContext();

bool isCurrentContextLoopback() {
  ALCcontext* ctx = activeContext();
  return ctx && ctx->active && ctx->device == &gLoopbackDevice;
}

uint32_t loopbackChannelCount(ALCenum channels) {
  return dxca::openal::loopbackChannelCount(static_cast<uint32_t>(channels));
}

uint64_t computeOutputLatencyNs() {
  const DxcaRuntimeConfig* cfg = winedxca_get_config();
  const uint64_t sr = (cfg && cfg->sampleRate > 0u) ? cfg->sampleRate : 48000u;
  const uint64_t per = (cfg && cfg->periodFrames > 0u) ? cfg->periodFrames : 512u;
  return (per * 1000000000ull) / sr;
}

void ensureOalLockReady() {
  if (__atomic_load_n(&gOalCsInitState, __ATOMIC_ACQUIRE) == 2) {
    return;
  }
  if (InterlockedCompareExchange(&gOalCsInitState, 1, 0) == 0) {
    InitializeCriticalSection(&gOalCs);
    if (gTlsCtxSlot == TLS_OUT_OF_INDEXES) {
      gTlsCtxSlot = TlsAlloc();
    }
    __atomic_store_n(&gOalCsInitState, 2, __ATOMIC_RELEASE);
  } else {
    while (__atomic_load_n(&gOalCsInitState, __ATOMIC_ACQUIRE) != 2) {
      Sleep(0);
    }
  }
}

struct OalScopedLock {
  dxca::protocol::ScopedHierarchicalCs guard;
  OalScopedLock() noexcept
      : guard((ensureOalLockReady(), &gOalCs), dxca::protocol::LockLevel::Lifecycle) {}
  void unlock() noexcept { guard.unlock(); }
};

bool isValidContextLocked(const ALCcontext* ctx) {
  if (!ctx) {
    return false;
  }
  for (const auto& c : gContexts) {
    if (&c == ctx && c.active) {
      return true;
    }
  }
  return false;
}

ALCcontext* activeContext() {
  if (gTlsCtxSlot != TLS_OUT_OF_INDEXES) {
    auto* tlsCtx = static_cast<ALCcontext*>(TlsGetValue(gTlsCtxSlot));
    if (tlsCtx && isValidContextLocked(tlsCtx) && tlsCtx->generation == gTlsCtxGen) {
      return tlsCtx;
    }
  }
  return (gCurrentContext && isValidContextLocked(gCurrentContext)) ? gCurrentContext : nullptr;
}

// OpenAL 1.1 requires latching the first non-zero error until cleared by alGetError/alcGetError.
// Acquires OalScopedLock (same-rank reentrant) so early-exit error paths never race.
void setAlcError(ALCdevice* dev, ALCenum err) {
  if (err == ALC_NO_ERROR) {
    return;
  }
  OalScopedLock lock;
  if (dev == &gDevice || dev == &gCaptureDevice || dev == &gLoopbackDevice) {
    dev->lastError = static_cast<ALCenum>(
        dxca::openal::latchError(static_cast<uint32_t>(dev->lastError), static_cast<uint32_t>(err)));
  } else {
    gAlcGlobalError = static_cast<ALCenum>(
        dxca::openal::latchError(static_cast<uint32_t>(gAlcGlobalError), static_cast<uint32_t>(err)));
  }
}

void setAlError(ALenum err) {
  if (err == AL_NO_ERROR) {
    return;
  }
  OalScopedLock lock;
  ALCcontext* ctx = activeContext();
  if (ctx) {
    ctx->lastError = static_cast<ALenum>(
        dxca::openal::latchError(static_cast<uint32_t>(ctx->lastError), static_cast<uint32_t>(err)));
  } else {
    gAlGlobalError = static_cast<ALenum>(
        dxca::openal::latchError(static_cast<uint32_t>(gAlGlobalError), static_cast<uint32_t>(err)));
  }
}

bool isEaxEnabled() {
  const auto* cfg = winedxca_get_config();
  return !cfg || cfg->eaxEnabled != 0u;
}

bool matchEnumeratedDeviceName(const char* listMultiSz, const char* requested) {
  if (!listMultiSz || !requested) {
    return false;
  }
  const char* p = listMultiSz;
  while (*p != '\0') {
    if (std::strcmp(p, requested) == 0) {
      return true;
    }
    p += std::strlen(p) + 1u;
  }
  return false;
}

void refreshDeviceListLocked(bool isCapture) {
  bool& cached = isCapture ? gCaptureListCached : gOutputListCached;
  if (cached) {
    return;
  }
  char* multi = isCapture ? gCaptureMultiSz : gOutputMultiSz;
  const size_t cap = isCapture ? sizeof(gCaptureMultiSz) : sizeof(gOutputMultiSz);
  char* defOut = isCapture ? gDefaultCaptureName : gDefaultOutputName;
  const size_t defCap = isCapture ? sizeof(gDefaultCaptureName) : sizeof(gDefaultOutputName);

  std::memset(multi, 0, cap);
  size_t pos = 0u;
  uint32_t count = 0u;
  for (uint32_t idx = 0u; idx < 16u; ++idx) {
    char nameBuf[128] = {};
    if (!winedxca_enumerate_device(isCapture ? 1u : 0u, idx, nameBuf, sizeof(nameBuf)) ||
        nameBuf[0] == '\0') {
      break;
    }
    if (pos > 0u && matchEnumeratedDeviceName(multi, nameBuf)) {
      continue;
    }
    const size_t len = std::strlen(nameBuf);
    if (pos + len + 2u >= cap) {
      break;
    }
    std::memcpy(multi + pos, nameBuf, len + 1u);
    pos += len + 1u;
    if (count == 0u) {
      std::snprintf(defOut, defCap, "%s", nameBuf);
    }
    ++count;
  }
  if (count == 0u) {
    const char* fallback = isCapture ? "dxca Silence Capture" : "dxca CoreAudio";
    const size_t len = std::strlen(fallback);
    std::memcpy(multi, fallback, len + 1u);
    multi[len + 1u] = '\0';
    std::snprintf(defOut, defCap, "%s", fallback);
  } else {
    multi[pos] = '\0';
  }
  cached = true;
}

bool mapAlFormat(ALenum alFmt,
                 uint32_t* outDxcaFmt,
                 uint32_t* outChannels,
                 uint32_t* outBits,
                 uint32_t* outBytesPerFrame) {
  struct Entry {
    ALenum al;
    uint32_t dxca;
  };
  static const Entry kTable[] = {
      {AL_FORMAT_MONO8, DXCA_FMT_MONO8},
      {AL_FORMAT_MONO16, DXCA_FMT_MONO16},
      {AL_FORMAT_STEREO8, DXCA_FMT_STEREO8},
      {AL_FORMAT_STEREO16, DXCA_FMT_STEREO16},
      {AL_FORMAT_MONO_FLOAT32, DXCA_FMT_MONO_F32},
      {AL_FORMAT_STEREO_FLOAT32, DXCA_FMT_STEREO_F32},
      {AL_FORMAT_QUAD8, DXCA_FMT_QUAD8},
      {AL_FORMAT_QUAD16, DXCA_FMT_QUAD16},
      {AL_FORMAT_QUAD32, DXCA_FMT_QUAD_F32},
      {AL_FORMAT_REAR8, DXCA_FMT_REAR8},
      {AL_FORMAT_REAR16, DXCA_FMT_REAR16},
      {AL_FORMAT_REAR32, DXCA_FMT_REAR_F32},
      {AL_FORMAT_51CHN8, DXCA_FMT_51CHN8},
      {AL_FORMAT_51CHN16, DXCA_FMT_51CHN16},
      {AL_FORMAT_51CHN32, DXCA_FMT_51CHN_F32},
      {AL_FORMAT_61CHN8, DXCA_FMT_61CHN8},
      {AL_FORMAT_61CHN16, DXCA_FMT_61CHN16},
      {AL_FORMAT_61CHN32, DXCA_FMT_61CHN_F32},
      {AL_FORMAT_71CHN8, DXCA_FMT_71CHN8},
      {AL_FORMAT_71CHN16, DXCA_FMT_71CHN16},
      {AL_FORMAT_71CHN32, DXCA_FMT_71CHN_F32},
  };
  for (const auto& e : kTable) {
    if (e.al == alFmt) {
      const auto spec = dxca::generated::lookupPcmFormat(e.dxca);
      if (!spec.valid) {
        return false;
      }
      if (outDxcaFmt) *outDxcaFmt = e.dxca;
      if (outChannels) *outChannels = spec.inChannels;
      if (outBits) *outBits = spec.sampleBits;
      if (outBytesPerFrame) *outBytesPerFrame = spec.inChannels * (spec.sampleBits / 8u);
      return true;
    }
  }
  return false;
}

bool mapCaptureAlFormat(ALenum alFmt,
                        uint32_t* outDxcaFmt,
                        uint32_t* outChannels,
                        uint32_t* outBpf) {
  if (dxca::openal::mapCaptureFormat(static_cast<uint32_t>(alFmt)) == 0u) {
    return false;
  }
  return mapAlFormat(alFmt, outDxcaFmt, outChannels, nullptr, outBpf);
}

uint32_t mapDistanceModel(ALenum alModel, bool* outValid) {
  const auto dm = dxca::openal::mapDistanceModel(static_cast<uint32_t>(alModel));
  *outValid = dm.valid;
  return static_cast<uint32_t>(dm.dxcaModel);
}

void pushGlobalModelLocked() {
  bool valid = false;
  const uint32_t dm = mapDistanceModel(gDistanceModel, &valid);
  const auto* cfg = winedxca_get_config();
  DxcaCmdGlobalModelPayload p{};
  p.distanceModel = dm;
  p.dopplerFactor = gDopplerFactor;
  p.dopplerVelocity = gDopplerVelocity;
  p.speedOfSound = gSpeedOfSound;
  p.resamplerMode = cfg ? cfg->resamplerMode : DXCA_RESAMPLER_LINEAR;
  p.eaxEnabled = isEaxEnabled() ? 1u : 0u;
  winedxca_submit_packet(DXCA_CMD_SET_GLOBAL_MODEL, 0u, &p, sizeof(p), 0, nullptr);
}

void pushListenerState() {
  DxcaCmdListenerPayload p{};
  std::memcpy(p.pos, gListener.pos, sizeof(p.pos));
  std::memcpy(p.vel, gListener.vel, sizeof(p.vel));
  std::memcpy(p.at, gListener.at, sizeof(p.at));
  std::memcpy(p.up, gListener.up, sizeof(p.up));
  p.gain = gListener.gain;
  winedxca_submit_packet(DXCA_CMD_SET_LISTENER, 0u, &p, sizeof(p), 0, nullptr);
}

void pushSourceParams(ALuint sid, const SourceMeta& s, uint32_t mask) {
  DxcaCmdVoiceParamsPayload p{};
  float eaxScale = 1.0f;
  float effRolloff = s.rolloff;
  float doppRatio = 1.0f;
  float panOffset = 0.0f;
  if (gEaxActive) {
    const uint32_t ver = (s.activeEaxVersion != 0u) ? s.activeEaxVersion : 2u;
    const auto eaxSrcMb = dxca::efx_ir::selectActiveEaxSourceMb(
        ver,
        s.eaxCommitted.lDirect, s.eaxCommitted.lOcclusion, s.eaxCommitted.lObstruction,
        s.eax30Committed.lDirect, s.eax30Committed.lOcclusion, s.eax30Committed.lObstruction,
        s.eax45Committed.base.lDirect, s.eax45Committed.base.lOcclusion,
        s.eax45Committed.base.lObstruction);
    int32_t dHf = s.eaxCommitted.lDirectHF;
    int32_t rMb = s.eaxCommitted.lRoom;
    int32_t rHf = s.eaxCommitted.lRoomHF;
    int32_t excl = 0;
    int64_t occDirR = 1000;
    int64_t occRoomR = dxca::efx_ir::quantizeFiniteI64(s.eaxCommitted.flOcclusionRoomRatio, 1000.0, 1500);
    int32_t outVolHf = s.eaxCommitted.lOutsideVolumeHF;
    int64_t airAbs = dxca::efx_ir::quantizeFiniteI64(s.eaxCommitted.flAirAbsorptionFactor, 1000.0, 1000);
    int64_t roomRoll = dxca::efx_ir::quantizeFiniteI64(s.eaxCommitted.flRoomRolloffFactor, 1000.0, 0);
    int64_t srcRoll = 0;
    int64_t srcDopp = 0;
    if (ver == 4u) {
      dHf = s.eax45Committed.base.lDirectHF;
      rMb = s.eax45Committed.base.lRoom;
      rHf = s.eax45Committed.base.lRoomHF;
      excl = s.eax45Committed.base.lExclusion;
      occDirR = dxca::efx_ir::quantizeFiniteI64(s.eax45Committed.base.flOcclusionDirectRatio, 1000.0, 1000);
      occRoomR = dxca::efx_ir::quantizeFiniteI64(s.eax45Committed.base.flOcclusionRoomRatio, 1000.0, 1500);
      outVolHf = s.eax45Committed.base.lOutsideVolumeHF;
      airAbs = dxca::efx_ir::quantizeFiniteI64(s.eax45Committed.base.flAirAbsorptionFactor, 1000.0, 1000);
      roomRoll = dxca::efx_ir::quantizeFiniteI64(s.eax45Committed.base.flRoomRolloffFactor, 1000.0, 0);
      srcRoll = dxca::efx_ir::quantizeFiniteI64(s.eax45Committed.base.flRolloffFactor, 1000.0, 0);
      srcDopp = dxca::efx_ir::quantizeFiniteI64(s.eax45Committed.base.flDopplerFactor, 1000.0, 0);
    } else if (ver == 3u) {
      dHf = s.eax30Committed.lDirectHF;
      rMb = s.eax30Committed.lRoom;
      rHf = s.eax30Committed.lRoomHF;
      excl = s.eax30Committed.lExclusion;
      occDirR = dxca::efx_ir::quantizeFiniteI64(s.eax30Committed.flOcclusionDirectRatio, 1000.0, 1000);
      occRoomR = dxca::efx_ir::quantizeFiniteI64(s.eax30Committed.flOcclusionRoomRatio, 1000.0, 1500);
      outVolHf = s.eax30Committed.lOutsideVolumeHF;
      airAbs = dxca::efx_ir::quantizeFiniteI64(s.eax30Committed.flAirAbsorptionFactor, 1000.0, 1000);
      roomRoll = dxca::efx_ir::quantizeFiniteI64(s.eax30Committed.flRoomRolloffFactor, 1000.0, 0);
      srcRoll = dxca::efx_ir::quantizeFiniteI64(s.eax30Committed.flRolloffFactor, 1000.0, 0);
      srcDopp = dxca::efx_ir::quantizeFiniteI64(s.eax30Committed.flDopplerFactor, 1000.0, 0);
    }
    const auto eaxLowered = dxca::efx_ir::lowerEaxSourceParams(
        static_cast<int32_t>(eaxSrcMb.directMb), dHf, rMb, rHf,
        static_cast<int32_t>(eaxSrcMb.obstructionMb), static_cast<int32_t>(eaxSrcMb.occlusionMb),
        excl, occDirR, occRoomR, outVolHf, airAbs, roomRoll);
    eaxScale = static_cast<float>(eaxLowered.directGainMicro) * 1.0e-6f;
    if (ver >= 3u) {
      const auto f3d = dxca::efx_ir::computeEaxSource3dFactors(
          dxca::efx_ir::quantizeFiniteI64(s.rolloff, 1000.0, 1000), srcRoll,
          dxca::efx_ir::quantizeFiniteI64(gDopplerFactor, 1000.0, 1000), srcDopp, ver);
      effRolloff = static_cast<float>(f3d.effectiveRolloffMilli) * 0.001f;
      if (gDopplerFactor > 1.0e-4f) {
        doppRatio = (static_cast<float>(f3d.effectiveDopplerMilli) * 0.001f) / gDopplerFactor;
      }
    }
    if (ver == 4u && s.sourceRelative != 0u && s.eax45Committed.hasCustomSpeakerLevels) {
      const auto spMix = dxca::efx_ir::computeEax50SpeakerGainPanMilli(
          s.eax45Committed.speakerLevels[0], s.eax45Committed.speakerLevels[1],
          s.eax45Committed.speakerLevels[2], s.eax45Committed.speakerLevels[3],
          s.eax45Committed.speakerLevels[4], s.eax45Committed.speakerLevels[5],
          s.eax45Committed.speakerLevels[6], s.eax45Committed.speakerLevels[7]);
      eaxScale *= static_cast<float>(spMix.gainMilli) * 0.001f;
      panOffset = static_cast<float>(spMix.panMilli) * 0.001f;
    }
  }
  p.gain = s.gain * eaxScale;
  p.pitch = s.pitch;
  p.minGain = s.minGain;
  p.maxGain = s.maxGain;
  p.refDist = s.refDist;
  p.maxDist = s.maxDist;
  p.rolloff = effRolloff;
  p.pan = panOffset;
  std::memcpy(p.pos, s.pos, sizeof(p.pos));
  p.vel[0] = s.vel[0] * doppRatio;
  p.vel[1] = s.vel[1] * doppRatio;
  p.vel[2] = s.vel[2] * doppRatio;
  p.looping = s.looping;
  p.sourceRelative = s.sourceRelative;
  p.paramMask = mask | ((panOffset != 0.0f || s.hadEaxPan) ? DXCA_VPARAM_PAN : 0u);
  winedxca_submit_packet(DXCA_CMD_VOICE_SET_PARAMS, sid, &p, sizeof(p), 0, nullptr);
}

float angleDegToCos(float deg) {
  const float clamped = std::clamp(deg, 0.0f, 360.0f);
  const float halfRad = (clamped * 0.5f) * (kPi / 180.0f);
  return std::cos(halfRad);
}

void pushSourceEfxLocked(ALuint sid, const SourceMeta& s, uint32_t updateMask) {
  DxcaCmdVoiceEfxPayload p{};
  p.directFilterId = s.directFilterId;
  for (uint32_t i = 0u; i < kMaxAuxSends; ++i) {
    p.auxSlotId[i] = s.auxSlotId[i];
    p.auxFilterId[i] = s.auxFilterId[i];
  }
  std::memcpy(p.direction, s.direction, sizeof(p.direction));
  p.coneInnerCos = angleDegToCos(s.coneInnerAngle);
  p.coneOuterCos = angleDegToCos(s.coneOuterAngle);
  p.coneOuterGain = s.coneOuterGain;
  p.coneOuterGainHf = s.coneOuterGainHf;
  p.airAbsorptionFactor = s.airAbsorptionFactor;
  p.roomRolloffFactor = s.roomRolloffFactor;
  p.updateMask = updateMask;
  p.inlineFilterFlags = s.inlineFilterFlags;
  p.directInlineGain = s.directInlineGain;
  p.directInlineGainHf = s.directInlineGainHf;
  for (uint32_t i = 0u; i < kMaxAuxSends; ++i) {
    p.auxInlineGain[i] = s.auxInlineGain[i];
    p.auxInlineGainHf[i] = s.auxInlineGainHf[i];
  }
  winedxca_submit_packet(DXCA_CMD_VOICE_SET_EFX, sid, &p, sizeof(p), 0, nullptr);
}

void pushEffectPacketLocked(ALuint eid, const EffectMeta& e) {
  DxcaCmdEfxEffectPayload p{};
  p.effectId = eid;
  switch (e.type) {
    case AL_EFFECT_REVERB:
    case AL_EFFECT_EAXREVERB: {
      const auto ir = dxca::efx_ir::sanitizeReverbIr(
          dxca::efx_ir::quantizeFiniteI64(e.density, 1000.0, 1000),
          dxca::efx_ir::quantizeFiniteI64(e.diffusion, 1000.0, 1000),
          dxca::efx_ir::quantizeFiniteI64(e.gain, 1000.0, 320),
          dxca::efx_ir::quantizeFiniteI64(e.gainHf, 1000.0, 890),
          dxca::efx_ir::quantizeFiniteI64(e.gainLf, 1000.0, 1000),
          dxca::efx_ir::quantizeFiniteI64(e.decayTime, 1000.0, 1490),
          dxca::efx_ir::quantizeFiniteI64(e.decayHfRatio, 1000.0, 830),
          dxca::efx_ir::quantizeFiniteI64(e.reflectionsGain, 1000.0, 50),
          dxca::efx_ir::quantizeFiniteI64(e.reflectionsDelay, 1.0e6, 7000),
          dxca::efx_ir::quantizeFiniteI64(e.lateReverbGain, 1000.0, 1260),
          dxca::efx_ir::quantizeFiniteI64(e.lateReverbDelay, 1.0e6, 11000),
          dxca::efx_ir::quantizeFiniteI64(e.airAbsorptionGainHf, 1000.0, 994),
          dxca::efx_ir::quantizeFiniteI64(e.roomRolloffFactor, 1000.0, 0),
          e.decayHfLimit ? 1u : 0u);
      p = dxca::efx_ir::packReverbPayload(
          eid, (e.type == AL_EFFECT_EAXREVERB) ? DXCA_EFX_EFFECT_EAXREVERB : DXCA_EFX_EFFECT_REVERB,
          ir);
      break;
    }
    case AL_EFFECT_ECHO: {
      const auto ir = dxca::efx_ir::sanitizeEchoIr(
          dxca::efx_ir::quantizeFiniteI64(e.echoDelay, 1.0e6, 100000),
          dxca::efx_ir::quantizeFiniteI64(e.echoLrDelay, 1.0e6, 100000),
          dxca::efx_ir::quantizeFiniteI64(e.echoDamping, 1000.0, 500),
          dxca::efx_ir::quantizeFiniteI64(e.echoFeedback, 1000.0, 500),
          dxca::efx_ir::quantizeFiniteI64(e.echoSpread, 1000.0, -1000),
          1000);
      p = dxca::efx_ir::packEchoPayload(eid, ir);
      break;
    }
    case AL_EFFECT_CHORUS: {
      const auto ir = dxca::efx_ir::sanitizeModIr(
          false, e.chorusWaveform ? 1u : 0u, e.chorusPhase,
          dxca::efx_ir::quantizeFiniteI64(e.chorusRate, 1000.0, 1100),
          dxca::efx_ir::quantizeFiniteI64(e.chorusDepth, 1000.0, 100),
          dxca::efx_ir::quantizeFiniteI64(e.chorusFeedback, 1000.0, 250),
          dxca::efx_ir::quantizeFiniteI64(e.chorusDelay, 1.0e6, 16000),
          1000);
      p = dxca::efx_ir::packModPayload(eid, false, ir);
      break;
    }
    case AL_EFFECT_FLANGER: {
      const auto ir = dxca::efx_ir::sanitizeModIr(
          true, e.flangerWaveform ? 1u : 0u, e.flangerPhase,
          dxca::efx_ir::quantizeFiniteI64(e.flangerRate, 1000.0, 270),
          dxca::efx_ir::quantizeFiniteI64(e.flangerDepth, 1000.0, 1000),
          dxca::efx_ir::quantizeFiniteI64(e.flangerFeedback, 1000.0, -500),
          dxca::efx_ir::quantizeFiniteI64(e.flangerDelay, 1.0e6, 2000),
          1000);
      p = dxca::efx_ir::packModPayload(eid, true, ir);
      break;
    }
    case AL_EFFECT_DISTORTION: {
      const auto ir = dxca::efx_ir::sanitizeDistortionIr(
          dxca::efx_ir::quantizeFiniteI64(e.distEdge, 1000.0, 200),
          dxca::efx_ir::quantizeFiniteI64(e.distGain, 1000.0, 50),
          dxca::efx_ir::quantizeFiniteI64(e.distLowpassCutoff, 1.0, 8000),
          dxca::efx_ir::quantizeFiniteI64(e.distEqCenter, 1.0, 3600),
          dxca::efx_ir::quantizeFiniteI64(e.distEqBandwidth, 1.0, 3600));
      p = dxca::efx_ir::packDistortionPayload(eid, ir);
      break;
    }
    case AL_EFFECT_EQUALIZER: {
      const auto ir = dxca::efx_ir::sanitizeEqualizerIr(
          dxca::efx_ir::quantizeFiniteI64(e.eqLowGain, 1000.0, 1000),
          dxca::efx_ir::quantizeFiniteI64(e.eqLowCutoff, 1.0, 200),
          dxca::efx_ir::quantizeFiniteI64(e.eqMid1Gain, 1000.0, 1000),
          dxca::efx_ir::quantizeFiniteI64(e.eqMid1Center, 1.0, 500),
          dxca::efx_ir::quantizeFiniteI64(e.eqMid1Width, 1000.0, 1000),
          dxca::efx_ir::quantizeFiniteI64(e.eqMid2Gain, 1000.0, 1000),
          dxca::efx_ir::quantizeFiniteI64(e.eqMid2Center, 1.0, 3000),
          dxca::efx_ir::quantizeFiniteI64(e.eqMid2Width, 1000.0, 1000),
          dxca::efx_ir::quantizeFiniteI64(e.eqHighGain, 1000.0, 1000),
          dxca::efx_ir::quantizeFiniteI64(e.eqHighCutoff, 1.0, 6000));
      p = dxca::efx_ir::packEqualizerPayload(eid, ir);
      break;
    }
    case AL_EFFECT_COMPRESSOR: {
      const auto ir = dxca::efx_ir::sanitizeCompressorIr(
          e.compressorOnOff ? 1u : 0u, 10000, 200000, -1200, 300, 1000);
      p = dxca::efx_ir::packCompressorPayload(eid, ir);
      break;
    }
    case AL_EFFECT_AUTOWAH: {
      const auto ir = dxca::efx_ir::sanitizeAutoWahIr(
          dxca::efx_ir::quantizeFiniteI64(e.autowahAttack, 1.0e6, 60000),
          dxca::efx_ir::quantizeFiniteI64(e.autowahRelease, 1.0e6, 60000),
          dxca::efx_ir::quantizeFiniteI64(e.autowahResonance, 100.0, 100000),
          dxca::efx_ir::quantizeFiniteI64(e.autowahPeakGain, 1.0e6, 11220000));
      p = dxca::efx_ir::packAutoWahPayload(eid, ir);
      break;
    }
    case AL_EFFECT_RING_MODULATOR: {
      const auto ir = dxca::efx_ir::sanitizeRingModIr(
          dxca::efx_ir::quantizeFiniteI64(e.ringModFreq, 1000.0, 440000),
          dxca::efx_ir::quantizeFiniteI64(e.ringModHighpassCutoff, 1.0, 800),
          static_cast<uint32_t>(std::max<ALint>(0, e.ringModWaveform)), 0u);
      p = dxca::efx_ir::packRingModPayload(eid, ir);
      break;
    }
    case AL_EFFECT_FREQUENCY_SHIFTER: {
      const auto ir = dxca::efx_ir::sanitizeFreqShifterIr(
          dxca::efx_ir::quantizeFiniteI64(e.freqShifterFreq, 1000.0, 0),
          static_cast<uint32_t>(std::max<ALint>(0, e.freqShifterLeftDir)),
          static_cast<uint32_t>(std::max<ALint>(0, e.freqShifterRightDir)));
      p = dxca::efx_ir::packFreqShifterPayload(eid, ir);
      break;
    }
    case AL_EFFECT_VOCAL_MORPHER: {
      const auto ir = dxca::efx_ir::sanitizeVocalMorphIr(
          static_cast<uint32_t>(std::max<ALint>(0, e.vocalMorpherPhonemeA)),
          static_cast<uint32_t>(std::max<ALint>(0, e.vocalMorpherPhonemeB)),
          static_cast<uint32_t>(std::max<ALint>(0, e.vocalMorpherWaveform)),
          dxca::efx_ir::quantizeFiniteI64(e.vocalMorpherRate, 1000.0, 1410));
      p = dxca::efx_ir::packVocalMorphPayload(eid, ir);
      break;
    }
    case AL_EFFECT_PITCH_SHIFTER: {
      const auto ir = dxca::efx_ir::sanitizePitchShiftIr(e.pitchShifterCoarseTune,
                                                         e.pitchShifterFineTune);
      p = dxca::efx_ir::packPitchShiftPayload(eid, ir);
      break;
    }
    case AL_EFFECT_DEDICATED_LOW_FREQUENCY_EFFECT:
      p.effectType = DXCA_EFX_EFFECT_DEDICATED_LFE;
      p.gain = dxca::openal::sanitizeDedicatedGain(e.dedicatedGain);
      break;
    case AL_EFFECT_DEDICATED_DIALOGUE:
      p.effectType = DXCA_EFX_EFFECT_DEDICATED_DIALOGUE;
      p.gain = dxca::openal::sanitizeDedicatedGain(e.dedicatedGain);
      break;
    default:
      p.effectType = DXCA_EFX_EFFECT_NULL;
      break;
  }
  winedxca_submit_packet(DXCA_CMD_EFX_EFFECT_SET, 0u, &p, sizeof(p), 1, nullptr);
}

void pushFilterPacketLocked(ALuint fid, const FilterMeta& f) {
  DxcaCmdEfxFilterPayload p{};
  p.filterId = fid;
  switch (f.type) {
    case AL_FILTER_LOWPASS:
      p.filterType = DXCA_EFX_FILTER_LOWPASS;
      break;
    case AL_FILTER_HIGHPASS:
      p.filterType = DXCA_EFX_FILTER_HIGHPASS;
      break;
    case AL_FILTER_BANDPASS:
      p.filterType = DXCA_EFX_FILTER_BANDPASS;
      break;
    default:
      p.filterType = DXCA_EFX_FILTER_NULL;
      break;
  }
  p.gain = f.gain;
  p.gainHf = f.gainHf;
  p.gainLf = f.gainLf;
  winedxca_submit_packet(DXCA_CMD_EFX_FILTER_SET, 0u, &p, sizeof(p), 1, nullptr);
}

void pushSlotPacketLocked(ALuint slotId, const AuxSlotMeta& slot) {
  DxcaCmdEfxSlotPayload p{};
  p.slotId = slotId;
  p.effectId = slot.effectId;
  p.gain = slot.gain;
  p.auxSendAuto = slot.auxSendAuto ? 1u : 0u;
  winedxca_submit_packet(DXCA_CMD_EFX_SLOT_SET, 0u, &p, sizeof(p), 1, nullptr);
}

void commitEax20ListenerLocked() {
  EffectMeta& eff = gEffects[kEax20EffectId];
  eff.allocated = true;
  eff.type = AL_EFFECT_EAXREVERB;
  // Canonical Lean-extracted EAX 2.0 reverb lowering (identical to dsound.dll).
  const auto ir = dxca::efx_ir::lowerEaxReverbIr(
      gEaxCommitted.lRoom, gEaxCommitted.lRoomHF, 0,
      gEaxCommitted.lReflections, gEaxCommitted.lReverb,
      static_cast<int32_t>(dxca::efx_ir::quantizeFiniteI64(gEaxCommitted.flAirAbsorptionHF, 1.0, -5)),
      dxca::efx_ir::quantizeFiniteI64(gEaxCommitted.flEnvironmentSize, 1000.0, 7500),
      dxca::efx_ir::quantizeFiniteI64(gEaxCommitted.flEnvironmentDiffusion, 1000.0, 1000),
      dxca::efx_ir::quantizeFiniteI64(gEaxCommitted.flDecayTime, 1000.0, 1490),
      dxca::efx_ir::quantizeFiniteI64(gEaxCommitted.flDecayHFRatio, 1000.0, 830),
      dxca::efx_ir::quantizeFiniteI64(gEaxCommitted.flReflectionsDelay, 1.0e6, 7000),
      dxca::efx_ir::quantizeFiniteI64(gEaxCommitted.flReverbDelay, 1.0e6, 11000),
      dxca::efx_ir::quantizeFiniteI64(gEaxCommitted.flRoomRolloffFactor, 1000.0, 0),
      gEaxCommitted.dwFlags, true, 1000);
  const DxcaCmdEfxEffectPayload packed =
      dxca::efx_ir::packReverbPayload(kEax20EffectId, DXCA_EFX_EFFECT_EAXREVERB, ir);
  eff.density = packed.density;
  eff.diffusion = packed.diffusion;
  eff.gain = packed.gain;
  eff.gainHf = packed.gainHf;
  eff.gainLf = packed.gainLf;
  eff.decayTime = packed.decayTime;
  eff.decayHfRatio = packed.decayHfRatio;
  eff.reflectionsGain = packed.reflectionsGain;
  eff.reflectionsDelay = packed.reflectionsDelay;
  eff.lateReverbGain = packed.lateReverbGain;
  eff.lateReverbDelay = packed.lateReverbDelay;
  eff.airAbsorptionGainHf = packed.airAbsorptionGainHf;
  eff.roomRolloffFactor = packed.roomRolloffFactor;
  eff.decayHfLimit = (packed.decayHfLimit != 0u) ? AL_TRUE : AL_FALSE;
  OalBatchGuard batch;
  pushEffectPacketLocked(kEax20EffectId, eff);

  AuxSlotMeta& slot = gAuxSlots[kEax20SlotId];
  slot.allocated = true;
  slot.effectId = kEax20EffectId;
  slot.gain = 1.0f;
  slot.auxSendAuto = AL_TRUE;
  pushSlotPacketLocked(kEax20SlotId, slot);

  gEaxActive = true;
  for (uint32_t i = kOpenAlVoiceBase; i < kOpenAlVoiceBase + DXCA_OPENAL_VOICE_COUNT; ++i) {
    if (gSources[i].allocated &&
        dxca::openal::shouldForceReattachEaxSlot(gSources[i].auxSlotId[0],
                                                 gSources[i].eaxRoomMuted)) {
      gSources[i].auxSlotId[0] = kEax20SlotId;
      pushSourceEfxLocked(i, gSources[i], DXCA_VEFX_AUX_SEND);
    }
  }
}

void applyEaxSourceLocked(ALuint sid, SourceMeta& s) {
  OalBatchGuard batch;
  const uint32_t ver = (s.activeEaxVersion != 0u) ? s.activeEaxVersion : 2u;
  const auto eaxSrcMb = dxca::efx_ir::selectActiveEaxSourceMb(
      ver,
      s.eaxCommitted.lDirect, s.eaxCommitted.lOcclusion, s.eaxCommitted.lObstruction,
      s.eax30Committed.lDirect, s.eax30Committed.lOcclusion, s.eax30Committed.lObstruction,
      s.eax45Committed.base.lDirect, s.eax45Committed.base.lOcclusion,
      s.eax45Committed.base.lObstruction);
  int32_t dHf = s.eaxCommitted.lDirectHF;
  int32_t rMb = s.eaxCommitted.lRoom;
  int32_t rHf = s.eaxCommitted.lRoomHF;
  int32_t excl = 0;
  int64_t obsLf = dxca::efx_ir::quantizeFiniteI64(s.eaxCommitted.flObstructionLFRatio, 1000.0, 0);
  int64_t occLf = dxca::efx_ir::quantizeFiniteI64(s.eaxCommitted.flOcclusionLFRatio, 1000.0, 250);
  int64_t exclLf = 1000;
  int64_t occDirR = 1000;
  int64_t occRoomR = dxca::efx_ir::quantizeFiniteI64(s.eaxCommitted.flOcclusionRoomRatio, 1000.0, 1500);
  int32_t outVolHf = s.eaxCommitted.lOutsideVolumeHF;
  int64_t airAbs = dxca::efx_ir::quantizeFiniteI64(s.eaxCommitted.flAirAbsorptionFactor, 1000.0, 1000);
  int64_t roomRoll = dxca::efx_ir::quantizeFiniteI64(s.eaxCommitted.flRoomRolloffFactor, 1000.0, 0);
  if (ver == 4u) {
    dHf = s.eax45Committed.base.lDirectHF;
    rMb = s.eax45Committed.base.lRoom;
    rHf = s.eax45Committed.base.lRoomHF;
    excl = s.eax45Committed.base.lExclusion;
    obsLf = dxca::efx_ir::quantizeFiniteI64(s.eax45Committed.base.flObstructionLFRatio, 1000.0, 0);
    occLf = dxca::efx_ir::quantizeFiniteI64(s.eax45Committed.base.flOcclusionLFRatio, 1000.0, 250);
    exclLf = dxca::efx_ir::quantizeFiniteI64(s.eax45Committed.base.flExclusionLFRatio, 1000.0, 1000);
    occDirR = dxca::efx_ir::quantizeFiniteI64(s.eax45Committed.base.flOcclusionDirectRatio, 1000.0, 1000);
    occRoomR = dxca::efx_ir::quantizeFiniteI64(s.eax45Committed.base.flOcclusionRoomRatio, 1000.0, 1500);
    outVolHf = s.eax45Committed.base.lOutsideVolumeHF;
    airAbs = dxca::efx_ir::quantizeFiniteI64(s.eax45Committed.base.flAirAbsorptionFactor, 1000.0, 1000);
    roomRoll = dxca::efx_ir::quantizeFiniteI64(s.eax45Committed.base.flRoomRolloffFactor, 1000.0, 0);
  } else if (ver == 3u) {
    dHf = s.eax30Committed.lDirectHF;
    rMb = s.eax30Committed.lRoom;
    rHf = s.eax30Committed.lRoomHF;
    excl = s.eax30Committed.lExclusion;
    obsLf = dxca::efx_ir::quantizeFiniteI64(s.eax30Committed.flObstructionLFRatio, 1000.0, 0);
    occLf = dxca::efx_ir::quantizeFiniteI64(s.eax30Committed.flOcclusionLFRatio, 1000.0, 250);
    exclLf = dxca::efx_ir::quantizeFiniteI64(s.eax30Committed.flExclusionLFRatio, 1000.0, 1000);
    occDirR = dxca::efx_ir::quantizeFiniteI64(s.eax30Committed.flOcclusionDirectRatio, 1000.0, 1000);
    occRoomR = dxca::efx_ir::quantizeFiniteI64(s.eax30Committed.flOcclusionRoomRatio, 1000.0, 1500);
    outVolHf = s.eax30Committed.lOutsideVolumeHF;
    airAbs = dxca::efx_ir::quantizeFiniteI64(s.eax30Committed.flAirAbsorptionFactor, 1000.0, 1000);
    roomRoll = dxca::efx_ir::quantizeFiniteI64(s.eax30Committed.flRoomRolloffFactor, 1000.0, 0);
  }
  const auto eaxLowered = dxca::efx_ir::lowerEaxSourceParams(
      static_cast<int32_t>(eaxSrcMb.directMb), dHf, rMb, rHf,
      static_cast<int32_t>(eaxSrcMb.obstructionMb), static_cast<int32_t>(eaxSrcMb.occlusionMb),
      excl, occDirR, occRoomR, outVolHf, airAbs, roomRoll);
  const auto eaxFlt = dxca::efx_ir::computeEaxSourceFilterParams(
      dHf, rHf, static_cast<int32_t>(eaxSrcMb.obstructionMb), obsLf,
      static_cast<int32_t>(eaxSrcMb.occlusionMb), occLf, excl, exclLf);

  s.roomRolloffFactor = static_cast<float>(eaxLowered.roomRolloffMilli) * 0.001f;
  s.airAbsorptionFactor = static_cast<float>(eaxLowered.airAbsMilli) * 0.001f;
  s.coneOuterGainHf = static_cast<float>(eaxLowered.coneOuterGainHfMilli) * 0.001f;

  // Per-voice non-aliasing inline Direct & Aux LPF filters (never overwrites other voices).
  s.inlineFilterFlags = 0u;
  s.directInlineGain = 1.0f;
  s.directInlineGainHf = 1.0f;
  for (uint32_t i = 0u; i < kMaxAuxSends; ++i) {
    s.auxInlineGain[i] = 1.0f;
    s.auxInlineGainHf[i] = 1.0f;
  }
  if (eaxFlt.directLpGainHfMilli < 1000u) {
    s.inlineFilterFlags |= 1u;
    s.directInlineGain = 1.0f;
    s.directInlineGainHf = static_cast<float>(eaxFlt.directLpGainHfMilli) * 0.001f;
  }

  s.eaxRoomMuted = (eaxLowered.roomSendGainMilli == 0u);
  if (ver == 4u) {
    const uint32_t maxSends =
        dxca::generated::frontend_math::clampEax45MaxSends(gEax45ContextCommitted.ulMaxActiveSends);
    const uint32_t priIdx = resolveOalPrimaryFxSlotIdx(gEax45ContextCommitted.guidPrimaryFXSlotID);
    for (uint32_t i = 0u; i < 4u; ++i) {
      s.auxSlotId[i] = 0u;
      s.auxFilterId[i] = 0u;
    }
    uint32_t seenSlotMask = 0u;
    uint32_t sendIdx = 0u;
    for (uint32_t i = 0u; i < maxSends; ++i) {
      const uint32_t slotIdx = matchOalEax45SlotGuid(s.eax45Committed.activeSlots[i], priIdx);
      if (slotIdx >= 4u || (seenSlotMask & (1u << slotIdx)) != 0u) {
        continue;
      }
      seenSlotMask |= (1u << slotIdx);
      const uint32_t sendGainMilli = dxca::efx_ir::computeEax45SendGainMilli(
          s.eax45Committed.sendGain[slotIdx], s.eax45Committed.sendOcclusion[slotIdx],
          s.eax45Committed.sendExclusion[slotIdx]);
      const uint32_t combinedGainMilli = dxca::openal::computeEaxSendProductMilli(
          sendGainMilli, static_cast<uint32_t>(eaxLowered.roomSendGainMilli));
      const uint32_t sendHfMilli = static_cast<uint32_t>(dxca::efx_ir::mbToGainMilli(
          std::clamp<int64_t>(s.eax45Committed.sendHf[slotIdx], -10000, 0), 1000u));
      const uint32_t combinedHfMilli = dxca::openal::computeEaxSendProductMilli(
          sendHfMilli, static_cast<uint32_t>(eaxFlt.roomLpGainHfMilli));
      const auto plan = dxca::efx_ir::planVoiceAuxSendSlot(sendIdx, maxSends, combinedGainMilli,
                                                           combinedHfMilli);
      if (!plan.emit) {
        continue;
      }
      s.auxSlotId[sendIdx] = kEaxAuxSlotBase + slotIdx;
      if (plan.inlineFlagBit != 0u) {
        s.inlineFilterFlags |= static_cast<uint32_t>(plan.inlineFlagBit);
        s.auxInlineGain[sendIdx] = static_cast<float>(combinedGainMilli) * 0.001f;
        s.auxInlineGainHf[sendIdx] = static_cast<float>(combinedHfMilli) * 0.001f;
      }
      sendIdx = static_cast<uint32_t>(plan.nextSendIdx);
    }
  } else if (gEaxActive) {
    if (s.auxSlotId[0] == 0u && eaxLowered.roomSendGainMilli > 0u) {
      s.auxSlotId[0] = kEax20SlotId;
    }
    if (s.auxSlotId[0] == kEax20SlotId) {
      if (eaxLowered.roomSendGainMilli == 0u) {
        s.auxSlotId[0] = 0u;
        s.auxFilterId[0] = 0u;
      } else if (eaxLowered.roomSendGainMilli < 1000u || eaxFlt.roomLpGainHfMilli < 1000u) {
        s.inlineFilterFlags |= (1u << 1u);
        s.auxInlineGain[0] = static_cast<float>(eaxLowered.roomSendGainMilli) * 0.001f;
        s.auxInlineGainHf[0] = static_cast<float>(eaxFlt.roomLpGainHfMilli) * 0.001f;
      }
    }
  }
  const bool curEaxPan = (ver == 4u && s.sourceRelative != 0u &&
                          s.eax45Committed.hasCustomSpeakerLevels);
  const bool emitPan = curEaxPan || s.hadEaxPan;
  pushSourceParams(sid, s,
                   DXCA_VPARAM_GAIN | DXCA_VPARAM_MAX_GAIN | DXCA_VPARAM_ROLLOFF |
                       DXCA_VPARAM_VELOCITY | (emitPan ? DXCA_VPARAM_PAN : 0u));
  s.hadEaxPan = curEaxPan;
  pushSourceEfxLocked(sid, s,
                      DXCA_VEFX_DIRECT_FILTER | DXCA_VEFX_CONE | DXCA_VEFX_AIR_ROOM |
                          DXCA_VEFX_AUX_SEND | DXCA_VEFX_INLINE_FILTERS);
}

void commitEax30ListenerLocked() {
  OalBatchGuard batch;
  const auto ir = dxca::efx_ir::lowerEax30ReverbIr(
      gEax30Committed.lRoom, gEax30Committed.lRoomHF, gEax30Committed.lRoomLF,
      gEax30Committed.lReflections, gEax30Committed.lReverb,
      static_cast<int32_t>(dxca::efx_ir::quantizeFiniteI64(gEax30Committed.flAirAbsorptionHF, 1.0, -5)),
      dxca::efx_ir::quantizeFiniteI64(gEax30Committed.flEnvironmentSize, 1000.0, 7500),
      dxca::efx_ir::quantizeFiniteI64(gEax30Committed.flEnvironmentDiffusion, 1000.0, 1000),
      dxca::efx_ir::quantizeFiniteI64(gEax30Committed.flDecayTime, 1000.0, 1490),
      dxca::efx_ir::quantizeFiniteI64(gEax30Committed.flDecayHFRatio, 1000.0, 830),
      dxca::efx_ir::quantizeFiniteI64(gEax30Committed.flDecayLFRatio, 1000.0, 1000),
      dxca::efx_ir::quantizeFiniteI64(gEax30Committed.flReflectionsDelay, 1.0e6, 7000),
      dxca::efx_ir::quantizeFiniteI64(gEax30Committed.flReverbDelay, 1.0e6, 11000),
      dxca::efx_ir::quantizeFiniteI64(gEax30Committed.flEchoDepth, 1000.0, 0),
      dxca::efx_ir::quantizeFiniteI64(gEax30Committed.flModulationDepth, 1000.0, 0),
      dxca::efx_ir::quantizeFiniteI64(gEax30Committed.flRoomRolloffFactor, 1000.0, 0),
      gEax30Committed.ulFlags);
  const DxcaCmdEfxEffectPayload packed =
      dxca::efx_ir::packReverbPayload(kEaxEffectBase, DXCA_EFX_EFFECT_EAXREVERB, ir);
  EffectMeta& eff = gEffects[kEaxEffectBase];
  eff.allocated = true;
  eff.type = AL_EFFECT_EAXREVERB;
  eff.density = packed.density;
  eff.diffusion = packed.diffusion;
  eff.gain = packed.gain;
  eff.gainHf = packed.gainHf;
  eff.gainLf = packed.gainLf;
  eff.decayTime = packed.decayTime;
  eff.decayHfRatio = packed.decayHfRatio;
  eff.reflectionsGain = packed.reflectionsGain;
  eff.reflectionsDelay = packed.reflectionsDelay;
  eff.lateReverbGain = packed.lateReverbGain;
  eff.lateReverbDelay = packed.lateReverbDelay;
  eff.airAbsorptionGainHf = packed.airAbsorptionGainHf;
  eff.roomRolloffFactor = packed.roomRolloffFactor;
  eff.decayHfLimit = (packed.decayHfLimit != 0u) ? AL_TRUE : AL_FALSE;
  pushEffectPacketLocked(kEaxEffectBase, eff);

  AuxSlotMeta& slot = gAuxSlots[kEax20SlotId];
  slot.allocated = true;
  slot.effectId = kEaxEffectBase;
  slot.gain = 1.0f;
  slot.auxSendAuto = AL_TRUE;
  pushSlotPacketLocked(kEax20SlotId, slot);

  gEaxActive = true;
  for (uint32_t i = kOpenAlVoiceBase; i < kOpenAlVoiceBase + DXCA_OPENAL_VOICE_COUNT; ++i) {
    if (gSources[i].allocated &&
        dxca::openal::shouldForceReattachEaxSlot(gSources[i].auxSlotId[0],
                                                 gSources[i].eaxRoomMuted)) {
      gSources[i].auxSlotId[0] = kEax20SlotId;
      pushSourceEfxLocked(i, gSources[i], DXCA_VEFX_AUX_SEND);
    }
  }
}

void commitEax45SlotLocked(uint32_t slotIdx) {
  if (slotIdx >= 4u) return;
  OalBatchGuard batch;
  const auto& st = gEax45SlotsCommitted[slotIdx];
  const ALuint effId = kEaxEffectBase + slotIdx;
  const ALuint auxSlot = kEaxAuxSlotBase + slotIdx;
  const uint32_t effType = mapOalEaxEffectGuid(st.guidLoadEffect);
  DxcaCmdEfxEffectPayload eff{};
  eff.effectId = effId;
  eff.effectType = effType;
  auto readFxF32 = [&st](size_t idx, float defVal) noexcept -> float {
    float v = defVal;
    if (idx < st.fxRawWords.size()) std::memcpy(&v, &st.fxRawWords[idx], sizeof(float));
    return std::isfinite(v) ? v : defVal;
  };
  auto readFxI32 = [&st](size_t idx) noexcept -> int32_t {
    int32_t v = 0;
    if (idx < st.fxRawWords.size()) std::memcpy(&v, &st.fxRawWords[idx], sizeof(int32_t));
    return v;
  };
  auto readFxU32 = [&st](size_t idx) noexcept -> uint32_t {
    return (idx < st.fxRawWords.size()) ? st.fxRawWords[idx] : 0u;
  };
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
  } else if (effType != DXCA_EFX_EFFECT_NULL) {
    switch (effType) {
      case DXCA_EFX_EFFECT_ECHO: {
        const auto ir = dxca::efx_ir::sanitizeEchoIr(
            dxca::efx_ir::quantizeFiniteI64(readFxF32(0u, 0.1f), 1.0e6, 100000),
            dxca::efx_ir::quantizeFiniteI64(readFxF32(1u, 0.1f), 1.0e6, 100000),
            dxca::efx_ir::quantizeFiniteI64(readFxF32(2u, 0.5f), 1000.0, 500),
            dxca::efx_ir::quantizeFiniteI64(readFxF32(3u, 0.5f), 1000.0, 500),
            dxca::efx_ir::quantizeFiniteI64(readFxF32(4u, -1.0f), 1000.0, -1000), 1000);
        eff = dxca::efx_ir::packEchoPayload(effId, ir);
        break;
      }
      case DXCA_EFX_EFFECT_CHORUS: {
        const auto ir = dxca::efx_ir::sanitizeModIr(
            false, readFxU32(0u) ? 1u : 0u, readFxI32(1u),
            dxca::efx_ir::quantizeFiniteI64(readFxF32(2u, 1.1f), 1000.0, 1100),
            dxca::efx_ir::quantizeFiniteI64(readFxF32(3u, 0.1f), 1000.0, 100),
            dxca::efx_ir::quantizeFiniteI64(readFxF32(4u, 0.25f), 1000.0, 250),
            dxca::efx_ir::quantizeFiniteI64(readFxF32(5u, 0.016f), 1.0e6, 16000), 1000);
        eff = dxca::efx_ir::packModPayload(effId, false, ir);
        break;
      }
      case DXCA_EFX_EFFECT_FLANGER: {
        const auto ir = dxca::efx_ir::sanitizeModIr(
            true, readFxU32(0u) ? 1u : 0u, readFxI32(1u),
            dxca::efx_ir::quantizeFiniteI64(readFxF32(2u, 0.27f), 1000.0, 270),
            dxca::efx_ir::quantizeFiniteI64(readFxF32(3u, 1.0f), 1000.0, 1000),
            dxca::efx_ir::quantizeFiniteI64(readFxF32(4u, -0.5f), 1000.0, -500),
            dxca::efx_ir::quantizeFiniteI64(readFxF32(5u, 0.002f), 1.0e6, 2000), 1000);
        eff = dxca::efx_ir::packModPayload(effId, true, ir);
        break;
      }
      case DXCA_EFX_EFFECT_DISTORTION: {
        const int32_t gainMb = readFxI32(1u);
        const int64_t gainMilli =
            static_cast<int64_t>(dxca::efx_ir::mbToGainMilli(std::clamp(gainMb, -6000, 0), 1000u));
        const auto ir = dxca::efx_ir::sanitizeDistortionIr(
            dxca::efx_ir::quantizeFiniteI64(readFxF32(0u, 0.2f), 1000.0, 200),
            gainMilli,
            dxca::efx_ir::quantizeFiniteI64(readFxF32(2u, 8000.0f), 1.0, 8000),
            dxca::efx_ir::quantizeFiniteI64(readFxF32(3u, 3600.0f), 1.0, 3600),
            dxca::efx_ir::quantizeFiniteI64(readFxF32(4u, 3600.0f), 1.0, 3600));
        eff = dxca::efx_ir::packDistortionPayload(effId, ir);
        break;
      }
      case DXCA_EFX_EFFECT_EQUALIZER: {
        const auto ir = dxca::efx_ir::lowerEaxEqualizerIr(
            readFxI32(0u), dxca::efx_ir::quantizeFiniteI64(readFxF32(1u, 200.0f), 1.0, 200),
            readFxI32(2u), dxca::efx_ir::quantizeFiniteI64(readFxF32(3u, 500.0f), 1.0, 500),
            dxca::efx_ir::quantizeFiniteI64(readFxF32(4u, 1.0f), 1000.0, 1000),
            readFxI32(5u), dxca::efx_ir::quantizeFiniteI64(readFxF32(6u, 3000.0f), 1.0, 3000),
            dxca::efx_ir::quantizeFiniteI64(readFxF32(7u, 1.0f), 1000.0, 1000),
            readFxI32(8u), dxca::efx_ir::quantizeFiniteI64(readFxF32(9u, 6000.0f), 1.0, 6000));
        eff = dxca::efx_ir::packEqualizerPayload(effId, ir);
        break;
      }
      case DXCA_EFX_EFFECT_COMPRESSOR: {
        const auto ir = dxca::efx_ir::sanitizeCompressorIr(
            readFxU32(0u) ? 1u : 0u, 10000, 200000, -1200, 300, 1000);
        eff = dxca::efx_ir::packCompressorPayload(effId, ir);
        break;
      }
      case DXCA_EFX_EFFECT_AUTOWAH: {
        const auto ir = dxca::efx_ir::lowerEaxAutoWahIr(
            dxca::efx_ir::quantizeFiniteI64(readFxF32(0u, 0.06f), 1.0e6, 60000),
            dxca::efx_ir::quantizeFiniteI64(readFxF32(1u, 0.06f), 1.0e6, 60000),
            readFxI32(2u), readFxI32(3u));
        eff = dxca::efx_ir::packAutoWahPayload(effId, ir);
        break;
      }
      case DXCA_EFX_EFFECT_RING_MODULATOR: {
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
        eff.effectType = DXCA_EFX_EFFECT_NULL;
        break;
    }
  }
  winedxca_submit_packet(DXCA_CMD_EFX_EFFECT_SET, 0u, &eff, sizeof(eff), 1, nullptr);

  AuxSlotMeta& slot = gAuxSlots[auxSlot];
  slot.allocated = true;
  slot.effectId = (effType == DXCA_EFX_EFFECT_NULL) ? 0u : effId;
  slot.gain =
      static_cast<float>(dxca::efx_ir::computeEax45SlotGainMilli(st.lVolume, st.lOcclusion)) *
      0.001f;
  slot.auxSendAuto = (st.ulFlags & 1u) ? AL_TRUE : AL_FALSE;
  pushSlotPacketLocked(auxSlot, slot);
  gEaxActive = true;
}

template <typename T>
bool readVal(const ALvoid* value, ALuint size, T* out) {
  if (!value || size < sizeof(T)) {
    return false;
  }
  std::memcpy(out, value, sizeof(T));
  return true;
}

template <typename T>
bool writeVal(ALvoid* value, ALuint size, const T& in) {
  if (!value || size < sizeof(T)) {
    return false;
  }
  std::memcpy(value, &in, sizeof(T));
  return true;
}

ALenum writeOalEax30ListenerProp(Eax30ListenerProps& dst, ALuint baseProp, const ALvoid* value,
                                 ALuint size) {
  bool ok = true;
  switch (baseProp) {
    case 1u: ok = readVal(value, size, &dst); break;
    case 2u:
      ok = readVal(value, size, &dst.ulEnvironment);
      if (ok) {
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
      }
      break;
    case 3u: {
      float newSize = dst.flEnvironmentSize;
      ok = readVal(value, size, &newSize);
      if (ok) {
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
      }
      break;
    }
    case 4u: ok = readVal(value, size, &dst.flEnvironmentDiffusion); break;
    case 5u: ok = readVal(value, size, &dst.lRoom); break;
    case 6u: ok = readVal(value, size, &dst.lRoomHF); break;
    case 7u: ok = readVal(value, size, &dst.lRoomLF); break;
    case 8u: ok = readVal(value, size, &dst.flDecayTime); break;
    case 9u: ok = readVal(value, size, &dst.flDecayHFRatio); break;
    case 10u: ok = readVal(value, size, &dst.flDecayLFRatio); break;
    case 11u: ok = readVal(value, size, &dst.lReflections); break;
    case 12u: ok = readVal(value, size, &dst.flReflectionsDelay); break;
    case 13u: ok = (value != nullptr && size >= 12u); if (ok) std::memcpy(dst.vReflectionsPan, value, 12u); break;
    case 14u: ok = readVal(value, size, &dst.lReverb); break;
    case 15u: ok = readVal(value, size, &dst.flReverbDelay); break;
    case 16u: ok = (value != nullptr && size >= 12u); if (ok) std::memcpy(dst.vReverbPan, value, 12u); break;
    case 17u: ok = readVal(value, size, &dst.flEchoTime); break;
    case 18u: ok = readVal(value, size, &dst.flEchoDepth); break;
    case 19u: ok = readVal(value, size, &dst.flModulationTime); break;
    case 20u: ok = readVal(value, size, &dst.flModulationDepth); break;
    case 21u: ok = readVal(value, size, &dst.flAirAbsorptionHF); break;
    case 22u: ok = readVal(value, size, &dst.flHFReference); break;
    case 23u: ok = readVal(value, size, &dst.flLFReference); break;
    case 24u: ok = readVal(value, size, &dst.flRoomRolloffFactor); break;
    case 25u: ok = readVal(value, size, &dst.ulFlags); break;
    default: return AL_INVALID_ENUM;
  }
  return ok ? AL_NO_ERROR : AL_INVALID_VALUE;
}

ALenum readOalEax30ListenerProp(const Eax30ListenerProps& p, ALuint baseProp, ALvoid* value,
                                ALuint size) {
  bool ok = true;
  switch (baseProp) {
    case 0u: return AL_NO_ERROR;
    case 1u: ok = writeVal(value, size, p); break;
    case 2u: ok = writeVal(value, size, p.ulEnvironment); break;
    case 3u: ok = writeVal(value, size, p.flEnvironmentSize); break;
    case 4u: ok = writeVal(value, size, p.flEnvironmentDiffusion); break;
    case 5u: ok = writeVal(value, size, p.lRoom); break;
    case 6u: ok = writeVal(value, size, p.lRoomHF); break;
    case 7u: ok = writeVal(value, size, p.lRoomLF); break;
    case 8u: ok = writeVal(value, size, p.flDecayTime); break;
    case 9u: ok = writeVal(value, size, p.flDecayHFRatio); break;
    case 10u: ok = writeVal(value, size, p.flDecayLFRatio); break;
    case 11u: ok = writeVal(value, size, p.lReflections); break;
    case 12u: ok = writeVal(value, size, p.flReflectionsDelay); break;
    case 13u: ok = (value != nullptr && size >= 12u); if (ok) std::memcpy(value, p.vReflectionsPan, 12u); break;
    case 14u: ok = writeVal(value, size, p.lReverb); break;
    case 15u: ok = writeVal(value, size, p.flReverbDelay); break;
    case 16u: ok = (value != nullptr && size >= 12u); if (ok) std::memcpy(value, p.vReverbPan, 12u); break;
    case 17u: ok = writeVal(value, size, p.flEchoTime); break;
    case 18u: ok = writeVal(value, size, p.flEchoDepth); break;
    case 19u: ok = writeVal(value, size, p.flModulationTime); break;
    case 20u: ok = writeVal(value, size, p.flModulationDepth); break;
    case 21u: ok = writeVal(value, size, p.flAirAbsorptionHF); break;
    case 22u: ok = writeVal(value, size, p.flHFReference); break;
    case 23u: ok = writeVal(value, size, p.flLFReference); break;
    case 24u: ok = writeVal(value, size, p.flRoomRolloffFactor); break;
    case 25u: ok = writeVal(value, size, p.ulFlags); break;
    default: return AL_INVALID_ENUM;
  }
  return ok ? AL_NO_ERROR : AL_INVALID_VALUE;
}

ALenum handleEaxListenerPropSet(ALuint baseProp, bool deferred, const ALvoid* value, ALuint size) {
  if (baseProp == 0u) {
    if (!deferred) {
      const auto tr = dxca::efx_ir::stepEaxDeferred(gEax20Dirty, "Commit");
      gEax20Dirty = tr.nextDirty;
      if (tr.publishesLive) {
        gEaxCommitted = gEaxDeferred;
        commitEax20ListenerLocked();
      }
    }
    return AL_NO_ERROR;
  }
  Eax20ListenerProps& dst = gEaxDeferred;
  bool ok = true;
  switch (baseProp) {
    case 1u:
      ok = readVal(value, size, &dst);
      break;
    case 2u:
      ok = readVal(value, size, &dst.lRoom);
      break;
    case 3u:
      ok = readVal(value, size, &dst.lRoomHF);
      break;
    case 4u:
      ok = readVal(value, size, &dst.flRoomRolloffFactor);
      break;
    case 5u:
      ok = readVal(value, size, &dst.flDecayTime);
      break;
    case 6u:
      ok = readVal(value, size, &dst.flDecayHFRatio);
      break;
    case 7u:
      ok = readVal(value, size, &dst.lReflections);
      break;
    case 8u:
      ok = readVal(value, size, &dst.flReflectionsDelay);
      break;
    case 9u:
      ok = readVal(value, size, &dst.lReverb);
      break;
    case 10u:
      ok = readVal(value, size, &dst.flReverbDelay);
      break;
    case 11u:
      ok = readVal(value, size, &dst.dwEnvironment);
      if (ok) {
        const auto p = dxca::efx_ir::lookupEaxEnvPreset(dst.dwEnvironment);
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
      break;
    case 12u: {
      float newSize = dst.flEnvironmentSize;
      ok = readVal(value, size, &newSize);
      if (ok) {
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
      }
      break;
    }
    case 13u:
      ok = readVal(value, size, &dst.flEnvironmentDiffusion);
      break;
    case 14u:
      ok = readVal(value, size, &dst.flAirAbsorptionHF);
      break;
    case 15u:
      ok = readVal(value, size, &dst.dwFlags);
      break;
    default:
      return AL_INVALID_ENUM;
  }
  if (!ok) {
    return AL_INVALID_VALUE;
  }
  const auto tr =
      dxca::efx_ir::stepEaxDeferred(gEax20Dirty, deferred ? "SetDeferred" : "SetImmediate");
  gEax20Dirty = tr.nextDirty;
  if (tr.publishesLive) {
    gEaxCommitted = dst;
    commitEax20ListenerLocked();
  }
  return AL_NO_ERROR;
}

ALenum handleEaxListenerPropGet(ALuint baseProp, ALvoid* value, ALuint size) {
  bool ok = true;
  switch (baseProp) {
    case 0u:
      return AL_NO_ERROR;
    case 1u:
      ok = writeVal(value, size, gEaxCommitted);
      break;
    case 2u:
      ok = writeVal(value, size, gEaxCommitted.lRoom);
      break;
    case 3u:
      ok = writeVal(value, size, gEaxCommitted.lRoomHF);
      break;
    case 4u:
      ok = writeVal(value, size, gEaxCommitted.flRoomRolloffFactor);
      break;
    case 5u:
      ok = writeVal(value, size, gEaxCommitted.flDecayTime);
      break;
    case 6u:
      ok = writeVal(value, size, gEaxCommitted.flDecayHFRatio);
      break;
    case 7u:
      ok = writeVal(value, size, gEaxCommitted.lReflections);
      break;
    case 8u:
      ok = writeVal(value, size, gEaxCommitted.flReflectionsDelay);
      break;
    case 9u:
      ok = writeVal(value, size, gEaxCommitted.lReverb);
      break;
    case 10u:
      ok = writeVal(value, size, gEaxCommitted.flReverbDelay);
      break;
    case 11u:
      ok = writeVal(value, size, gEaxCommitted.dwEnvironment);
      break;
    case 12u:
      ok = writeVal(value, size, gEaxCommitted.flEnvironmentSize);
      break;
    case 13u:
      ok = writeVal(value, size, gEaxCommitted.flEnvironmentDiffusion);
      break;
    case 14u:
      ok = writeVal(value, size, gEaxCommitted.flAirAbsorptionHF);
      break;
    case 15u:
      ok = writeVal(value, size, gEaxCommitted.dwFlags);
      break;
    default:
      return AL_INVALID_ENUM;
  }
  return ok ? AL_NO_ERROR : AL_INVALID_VALUE;
}

ALenum handleEaxBufferPropSet(SourceMeta& s, ALuint sid, ALuint baseProp, bool deferred,
                              const ALvoid* value, ALuint size) {
  if (baseProp == 0u) {
    if (!deferred) {
      const auto tr = dxca::efx_ir::stepEaxDeferred(s.eax20Dirty, "Commit");
      s.eax20Dirty = tr.nextDirty;
      if (tr.publishesLive) {
        s.eaxCommitted = s.eaxDeferred;
        s.activeEaxVersion = 2u;
        applyEaxSourceLocked(sid, s);
      }
    }
    return AL_NO_ERROR;
  }
  Eax20BufferProps& dst = s.eaxDeferred;
  bool ok = true;
  switch (baseProp) {
    case 1u:
      ok = readVal(value, size, &dst);
      break;
    case 2u:
      ok = readVal(value, size, &dst.lDirect);
      break;
    case 3u:
      ok = readVal(value, size, &dst.lDirectHF);
      break;
    case 4u:
      ok = readVal(value, size, &dst.lRoom);
      break;
    case 5u:
      ok = readVal(value, size, &dst.lRoomHF);
      break;
    case 6u:
      ok = readVal(value, size, &dst.flRoomRolloffFactor);
      break;
    case 7u:
      ok = readVal(value, size, &dst.lObstruction);
      break;
    case 8u:
      ok = readVal(value, size, &dst.flObstructionLFRatio);
      break;
    case 9u:
      ok = readVal(value, size, &dst.lOcclusion);
      break;
    case 10u:
      ok = readVal(value, size, &dst.flOcclusionLFRatio);
      break;
    case 11u:
      ok = readVal(value, size, &dst.flOcclusionRoomRatio);
      break;
    case 12u:
      ok = readVal(value, size, &dst.lOutsideVolumeHF);
      break;
    case 13u:
      ok = readVal(value, size, &dst.flAirAbsorptionFactor);
      break;
    case 14u:
      ok = readVal(value, size, &dst.dwFlags);
      break;
    default:
      return AL_INVALID_ENUM;
  }
  if (!ok) {
    return AL_INVALID_VALUE;
  }
  const auto tr =
      dxca::efx_ir::stepEaxDeferred(s.eax20Dirty, deferred ? "SetDeferred" : "SetImmediate");
  s.eax20Dirty = tr.nextDirty;
  if (tr.publishesLive) {
    s.eaxCommitted = dst;
    s.activeEaxVersion = 2u;
    applyEaxSourceLocked(sid, s);
  }
  return AL_NO_ERROR;
}

ALenum handleEaxBufferPropGet(const SourceMeta& s, ALuint baseProp, ALvoid* value, ALuint size) {
  const Eax20BufferProps& src = s.eaxCommitted;
  bool ok = true;
  switch (baseProp) {
    case 0u:
      return AL_NO_ERROR;
    case 1u:
      ok = writeVal(value, size, src);
      break;
    case 2u:
      ok = writeVal(value, size, src.lDirect);
      break;
    case 3u:
      ok = writeVal(value, size, src.lDirectHF);
      break;
    case 4u:
      ok = writeVal(value, size, src.lRoom);
      break;
    case 5u:
      ok = writeVal(value, size, src.lRoomHF);
      break;
    case 6u:
      ok = writeVal(value, size, src.flRoomRolloffFactor);
      break;
    case 7u:
      ok = writeVal(value, size, src.lObstruction);
      break;
    case 8u:
      ok = writeVal(value, size, src.flObstructionLFRatio);
      break;
    case 9u:
      ok = writeVal(value, size, src.lOcclusion);
      break;
    case 10u:
      ok = writeVal(value, size, src.flOcclusionLFRatio);
      break;
    case 11u:
      ok = writeVal(value, size, src.flOcclusionRoomRatio);
      break;
    case 12u:
      ok = writeVal(value, size, src.lOutsideVolumeHF);
      break;
    case 13u:
      ok = writeVal(value, size, src.flAirAbsorptionFactor);
      break;
    case 14u:
      ok = writeVal(value, size, src.dwFlags);
      break;
    default:
      return AL_INVALID_ENUM;
  }
  return ok ? AL_NO_ERROR : AL_INVALID_VALUE;
}

ALenum handleEax30ListenerPropSet(ALuint baseProp, bool deferred, const ALvoid* value, ALuint size) {
  if (baseProp == 0u) {
    if (!deferred) {
      const auto tr = dxca::efx_ir::stepEaxDeferred(gEax30Dirty, "Commit");
      gEax30Dirty = tr.nextDirty;
      if (tr.publishesLive) {
        gEax30Committed = gEax30Deferred;
        commitEax30ListenerLocked();
      }
    }
    return AL_NO_ERROR;
  }
  const ALenum err = writeOalEax30ListenerProp(gEax30Deferred, baseProp, value, size);
  if (err != AL_NO_ERROR) return err;
  const auto tr =
      dxca::efx_ir::stepEaxDeferred(gEax30Dirty, deferred ? "SetDeferred" : "SetImmediate");
  gEax30Dirty = tr.nextDirty;
  if (tr.publishesLive) {
    gEax30Committed = gEax30Deferred;
    commitEax30ListenerLocked();
  }
  return AL_NO_ERROR;
}

ALenum handleEax30BufferPropSet(SourceMeta& s, ALuint sid, ALuint baseProp, bool deferred,
                                const ALvoid* value, ALuint size) {
  if (baseProp == 0u) {
    if (!deferred) {
      const auto tr = dxca::efx_ir::stepEaxDeferred(s.eax30Dirty, "Commit");
      s.eax30Dirty = tr.nextDirty;
      if (tr.publishesLive) {
        s.eax30Committed = s.eax30Deferred;
        s.activeEaxVersion = 3u;
        applyEaxSourceLocked(sid, s);
      }
    }
    return AL_NO_ERROR;
  }
  auto& dst = s.eax30Deferred;
  bool ok = true;
  switch (baseProp) {
    case 1u: ok = readVal(value, size, &dst); break;
    case 2u: ok = (value != nullptr && size >= 8u); if (ok) std::memcpy(&dst.lObstruction, value, 8u); break;
    case 3u: ok = (value != nullptr && size >= 16u); if (ok) std::memcpy(&dst.lOcclusion, value, 16u); break;
    case 4u: ok = (value != nullptr && size >= 8u); if (ok) std::memcpy(&dst.lExclusion, value, 8u); break;
    case 5u: ok = readVal(value, size, &dst.lDirect); break;
    case 6u: ok = readVal(value, size, &dst.lDirectHF); break;
    case 7u: ok = readVal(value, size, &dst.lRoom); break;
    case 8u: ok = readVal(value, size, &dst.lRoomHF); break;
    case 9u: ok = readVal(value, size, &dst.lObstruction); break;
    case 10u: ok = readVal(value, size, &dst.flObstructionLFRatio); break;
    case 11u: ok = readVal(value, size, &dst.lOcclusion); break;
    case 12u: ok = readVal(value, size, &dst.flOcclusionLFRatio); break;
    case 13u: ok = readVal(value, size, &dst.flOcclusionRoomRatio); break;
    case 14u: ok = readVal(value, size, &dst.flOcclusionDirectRatio); break;
    case 15u: ok = readVal(value, size, &dst.lExclusion); break;
    case 16u: ok = readVal(value, size, &dst.flExclusionLFRatio); break;
    case 17u: ok = readVal(value, size, &dst.lOutsideVolumeHF); break;
    case 18u: ok = readVal(value, size, &dst.flDopplerFactor); break;
    case 19u: ok = readVal(value, size, &dst.flRolloffFactor); break;
    case 20u: ok = readVal(value, size, &dst.flRoomRolloffFactor); break;
    case 21u: ok = readVal(value, size, &dst.flAirAbsorptionFactor); break;
    case 22u: ok = readVal(value, size, &dst.ulFlags); break;
    default: return AL_INVALID_ENUM;
  }
  if (!ok) return AL_INVALID_VALUE;
  const auto tr =
      dxca::efx_ir::stepEaxDeferred(s.eax30Dirty, deferred ? "SetDeferred" : "SetImmediate");
  s.eax30Dirty = tr.nextDirty;
  if (tr.publishesLive) {
    s.eax30Committed = dst;
    s.activeEaxVersion = 3u;
    applyEaxSourceLocked(sid, s);
  }
  return AL_NO_ERROR;
}

ALenum handleEax30BufferPropGet(const SourceMeta& s, ALuint baseProp, ALvoid* value, ALuint size) {
  const auto& src = s.eax30Committed;
  bool ok = true;
  switch (baseProp) {
    case 0u: return AL_NO_ERROR;
    case 1u: ok = writeVal(value, size, src); break;
    case 2u: ok = (value != nullptr && size >= 8u); if (ok) std::memcpy(value, &src.lObstruction, 8u); break;
    case 3u: ok = (value != nullptr && size >= 16u); if (ok) std::memcpy(value, &src.lOcclusion, 16u); break;
    case 4u: ok = (value != nullptr && size >= 8u); if (ok) std::memcpy(value, &src.lExclusion, 8u); break;
    case 5u: ok = writeVal(value, size, src.lDirect); break;
    case 6u: ok = writeVal(value, size, src.lDirectHF); break;
    case 7u: ok = writeVal(value, size, src.lRoom); break;
    case 8u: ok = writeVal(value, size, src.lRoomHF); break;
    case 9u: ok = writeVal(value, size, src.lObstruction); break;
    case 10u: ok = writeVal(value, size, src.flObstructionLFRatio); break;
    case 11u: ok = writeVal(value, size, src.lOcclusion); break;
    case 12u: ok = writeVal(value, size, src.flOcclusionLFRatio); break;
    case 13u: ok = writeVal(value, size, src.flOcclusionRoomRatio); break;
    case 14u: ok = writeVal(value, size, src.flOcclusionDirectRatio); break;
    case 15u: ok = writeVal(value, size, src.lExclusion); break;
    case 16u: ok = writeVal(value, size, src.flExclusionLFRatio); break;
    case 17u: ok = writeVal(value, size, src.lOutsideVolumeHF); break;
    case 18u: ok = writeVal(value, size, src.flDopplerFactor); break;
    case 19u: ok = writeVal(value, size, src.flRolloffFactor); break;
    case 20u: ok = writeVal(value, size, src.flRoomRolloffFactor); break;
    case 21u: ok = writeVal(value, size, src.flAirAbsorptionFactor); break;
    case 22u: ok = writeVal(value, size, src.ulFlags); break;
    default: return AL_INVALID_ENUM;
  }
  return ok ? AL_NO_ERROR : AL_INVALID_VALUE;
}

ALenum handleEax45ContextSet(ALuint baseProp, bool deferred, const ALvoid* value, ALuint size) {
  if (baseProp == 0u) {
    if (!deferred) {
      OalBatchGuard batch;
      if (const auto tr = dxca::efx_ir::stepEaxDeferred(gEax45ContextDirty, "Commit");
          tr.publishesLive) {
        gEax45ContextCommitted = gEax45ContextDeferred;
        gEax45ContextDirty = tr.nextDirty;
      }
      for (uint32_t i = 0u; i < 4u; ++i) {
        if (const auto tr = dxca::efx_ir::stepEaxDeferred(gEax45SlotDirty[i], "Commit");
            tr.publishesLive) {
          gEax45SlotsCommitted[i] = gEax45SlotsDeferred[i];
          gEax45SlotDirty[i] = tr.nextDirty;
          commitEax45SlotLocked(i);
        }
      }
    }
    return AL_NO_ERROR;
  }
  auto& ctx = gEax45ContextDeferred;
  bool ok = true;
  switch (baseProp) {
    case 1u: {
      Eax40ContextWire w40{};
      ok = readVal(value, size, &w40);
      if (ok) {
        ctx.guidPrimaryFXSlotID = w40.guidPrimaryFXSlotID;
        ctx.flDistanceFactor = w40.flDistanceFactor;
        ctx.flAirAbsorptionHF = w40.flAirAbsorptionHF;
        ctx.flHFReference = w40.flHFReference;
        if (size >= sizeof(Eax50ContextWire)) {
          float rawMacro = 0.0f;
          std::memcpy(&rawMacro,
                      static_cast<const uint8_t*>(value) + sizeof(Eax40ContextWire), sizeof(float));
          const auto cfg = dxca::efx_ir::sanitizeEax45Session(
              static_cast<int64_t>(ctx.ulEAXVersion),
              static_cast<int64_t>(ctx.ulMaxActiveSends),
              dxca::efx_ir::quantizeFiniteI64(rawMacro, 1000.0, 0));
          ctx.flMacroFXFactor = static_cast<float>(cfg.macroFxMilli) * 0.001f;
        }
      }
      break;
    }
    case 2u: ok = readVal(value, size, &ctx.guidPrimaryFXSlotID); break;
    case 3u: ok = readVal(value, size, &ctx.flDistanceFactor); break;
    case 4u: ok = readVal(value, size, &ctx.flAirAbsorptionHF); break;
    case 5u: ok = readVal(value, size, &ctx.flHFReference); break;
    case 7u: ok = readVal(value, size, &ctx.speakerConfig); break;
    case 8u: {
      EaxSessionWire sess{};
      ok = readVal(value, size, &sess);
      if (ok) {
        const auto cfg = dxca::efx_ir::sanitizeEax45Session(
            static_cast<int64_t>(sess.ulEAXVersion),
            static_cast<int64_t>(sess.ulMaxActiveSends),
            dxca::efx_ir::quantizeFiniteI64(ctx.flMacroFXFactor, 1000.0, 0));
        if (!cfg.valid) return AL_INVALID_VALUE;
        ctx.ulEAXVersion = static_cast<uint32_t>(cfg.version);
        ctx.ulMaxActiveSends = static_cast<uint32_t>(cfg.maxActiveSends);
        ctx.flMacroFXFactor = static_cast<float>(cfg.macroFxMilli) * 0.001f;
      }
      break;
    }
    case 9u: {
      float rawMacro = 0.0f;
      ok = readVal(value, size, &rawMacro);
      if (ok) {
        const auto cfg = dxca::efx_ir::sanitizeEax45Session(
            static_cast<int64_t>(ctx.ulEAXVersion),
            static_cast<int64_t>(ctx.ulMaxActiveSends),
            dxca::efx_ir::quantizeFiniteI64(rawMacro, 1000.0, 0));
        ctx.flMacroFXFactor = static_cast<float>(cfg.macroFxMilli) * 0.001f;
      }
      break;
    }
    default: return AL_INVALID_ENUM;
  }
  if (!ok) return AL_INVALID_VALUE;
  const auto tr = dxca::efx_ir::stepEaxDeferred(gEax45ContextDirty,
                                                deferred ? "SetDeferred" : "SetImmediate");
  gEax45ContextDirty = tr.nextDirty;
  if (tr.publishesLive) {
    gEax45ContextCommitted = ctx;
    for (uint32_t i = kOpenAlVoiceBase; i < kOpenAlVoiceBase + DXCA_OPENAL_VOICE_COUNT; ++i) {
      if (gSources[i].allocated && gSources[i].activeEaxVersion == 4u) {
        applyEaxSourceLocked(i, gSources[i]);
      }
    }
  }
  return AL_NO_ERROR;
}

ALenum handleEax45ContextGet(bool is50, ALuint baseProp, ALvoid* value, ALuint size) {
  const auto& ctx = gEax45ContextCommitted;
  bool ok = true;
  switch (baseProp) {
    case 0u: return AL_NO_ERROR;
    case 1u:
      if (is50 && size >= sizeof(Eax50ContextWire)) {
        Eax50ContextWire w{ctx.guidPrimaryFXSlotID, ctx.flDistanceFactor, ctx.flAirAbsorptionHF,
                           ctx.flHFReference, ctx.flMacroFXFactor};
        ok = writeVal(value, size, w);
      } else {
        Eax40ContextWire w{ctx.guidPrimaryFXSlotID, ctx.flDistanceFactor, ctx.flAirAbsorptionHF,
                           ctx.flHFReference};
        ok = writeVal(value, size, w);
      }
      break;
    case 2u: ok = writeVal(value, size, ctx.guidPrimaryFXSlotID); break;
    case 3u: ok = writeVal(value, size, ctx.flDistanceFactor); break;
    case 4u: ok = writeVal(value, size, ctx.flAirAbsorptionHF); break;
    case 5u: ok = writeVal(value, size, ctx.flHFReference); break;
    case 6u: ok = writeVal(value, size, ctx.lastError); break;
    case 7u: ok = writeVal(value, size, ctx.speakerConfig); break;
    case 8u: {
      EaxSessionWire sess{ctx.ulEAXVersion, ctx.ulMaxActiveSends};
      ok = writeVal(value, size, sess);
      break;
    }
    case 9u: ok = writeVal(value, size, ctx.flMacroFXFactor); break;
    default: return AL_INVALID_ENUM;
  }
  return ok ? AL_NO_ERROR : AL_INVALID_VALUE;
}

ALenum handleEax45SlotSet(uint32_t slotIdx, ALuint baseProp, bool deferred, const ALvoid* value,
                          ALuint size) {
  auto& sl = gEax45SlotsDeferred[slotIdx];
  if (baseProp == 0u || baseProp == 0x10000u) {
    if (!deferred) {
      const auto tr = dxca::efx_ir::stepEaxDeferred(gEax45SlotDirty[slotIdx], "Commit");
      gEax45SlotDirty[slotIdx] = tr.nextDirty;
      if (tr.publishesLive) {
        gEax45SlotsCommitted[slotIdx] = sl;
        commitEax45SlotLocked(slotIdx);
      }
    }
    return AL_NO_ERROR;
  }
  if (!value) return AL_INVALID_VALUE;
  if (baseProp >= 0x10000u) {
    const uint32_t sub = baseProp & 0xFFFFu;
    switch (sub) {
      case 1u: {
        if (size < sizeof(GUID) + 12u) return AL_INVALID_VALUE;
        GUID newEff{};
        std::memcpy(&newEff, value, sizeof(GUID));
        const bool sameEff = oalGuidEq(newEff, sl.guidLoadEffect);
        const uint32_t v = dxca::openal::validateEax45SlotSubOp(1u, sl.lLock != 0, sameEff, 0);
        if (v == 1u) return AL_INVALID_OPERATION;
        if (v == 2u) return AL_INVALID_VALUE;
        int32_t newLock = 0;
        std::memcpy(&newLock, static_cast<const uint8_t*>(value) + sizeof(GUID) + 4u,
                    sizeof(int32_t));
        if (dxca::openal::validateEax45SlotSubOp(4u, sl.lLock != 0, sameEff, newLock) != 0u) {
          return AL_INVALID_VALUE;
        }
        sl.guidLoadEffect = newEff;
        if (!sameEff) initOalEax45EffectDefaults(sl);
        std::memcpy(&sl.lVolume, static_cast<const uint8_t*>(value) + sizeof(GUID), 12u);
        if (size >= sizeof(GUID) + 20u) {
          std::memcpy(&sl.lOcclusion, static_cast<const uint8_t*>(value) + sizeof(GUID) + 12u, 8u);
        }
        break;
      }
      case 2u: {
        if (size < sizeof(GUID)) return AL_INVALID_VALUE;
        GUID newEff{};
        std::memcpy(&newEff, value, sizeof(GUID));
        const bool sameEff = oalGuidEq(newEff, sl.guidLoadEffect);
        if (dxca::openal::validateEax45SlotSubOp(2u, sl.lLock != 0, sameEff, 0) != 0u) {
          return AL_INVALID_OPERATION;
        }
        sl.guidLoadEffect = newEff;
        if (!sameEff) initOalEax45EffectDefaults(sl);
        break;
      }
      case 3u: if (!readVal(value, size, &sl.lVolume)) return AL_INVALID_VALUE; break;
      case 4u: {
        int32_t newLock = 0;
        if (!readVal(value, size, &newLock)) return AL_INVALID_VALUE;
        if (dxca::openal::validateEax45SlotSubOp(4u, sl.lLock != 0, true, newLock) != 0u) {
          return AL_INVALID_VALUE;
        }
        sl.lLock = newLock;
        break;
      }
      case 5u: if (!readVal(value, size, &sl.ulFlags)) return AL_INVALID_VALUE; break;
      case 6u: if (!readVal(value, size, &sl.lOcclusion)) return AL_INVALID_VALUE; break;
      case 7u: if (!readVal(value, size, &sl.flOcclusionLFRatio)) return AL_INVALID_VALUE; break;
      default: return AL_INVALID_ENUM;
    }
  } else {
    const uint32_t effType = mapOalEaxEffectGuid(sl.guidLoadEffect);
    if (effType == DXCA_EFX_EFFECT_NULL) {
      return AL_INVALID_OPERATION;
    } else if (effType == DXCA_EFX_EFFECT_EAXREVERB || effType == DXCA_EFX_EFFECT_REVERB) {
      const ALenum err = writeOalEax30ListenerProp(sl.reverb, baseProp, value, size);
      if (err != AL_NO_ERROR) return err;
    } else if (baseProp == 1u) {
      const uint32_t cpy = dxca::generated::frontend_math::boundedOutCopyBytes(
          size, static_cast<uint32_t>(sizeof(sl.fxRawWords)));
      if (cpy < sizeof(uint32_t) || (cpy % sizeof(uint32_t)) != 0u) return AL_INVALID_VALUE;
      std::memcpy(sl.fxRawWords.data(), value, cpy);
    } else if (dxca::generated::frontend_math::validateEax45FxPropIndex(baseProp)) {
      if (size < 4u) return AL_INVALID_VALUE;
      std::memcpy(&sl.fxRawWords[baseProp - 2u], value, 4u);
    } else {
      return AL_INVALID_ENUM;
    }
  }
  const auto tr = dxca::efx_ir::stepEaxDeferred(gEax45SlotDirty[slotIdx],
                                                deferred ? "SetDeferred" : "SetImmediate");
  gEax45SlotDirty[slotIdx] = tr.nextDirty;
  if (tr.publishesLive) {
    gEax45SlotsCommitted[slotIdx] = sl;
    commitEax45SlotLocked(slotIdx);
  }
  return AL_NO_ERROR;
}

ALenum handleEax45SlotGet(uint32_t slotIdx, ALuint baseProp, ALvoid* value, ALuint size) {
  const auto& sl = gEax45SlotsCommitted[slotIdx];
  if (baseProp == 0u || baseProp == 0x10000u) return AL_NO_ERROR;
  if (!value) return AL_INVALID_VALUE;
  if (baseProp >= 0x10000u) {
    const uint32_t sub = baseProp & 0xFFFFu;
    switch (sub) {
      case 1u: {
        const uint32_t cpy = dxca::generated::frontend_math::boundedOutCopyBytes(
            size, static_cast<uint32_t>(sizeof(GUID) + 20u));
        if (cpy < sizeof(GUID) + 12u) return AL_INVALID_VALUE;
        std::memcpy(value, &sl, cpy);
        return AL_NO_ERROR;
      }
      case 2u: return writeVal(value, size, sl.guidLoadEffect) ? AL_NO_ERROR : AL_INVALID_VALUE;
      case 3u: return writeVal(value, size, sl.lVolume) ? AL_NO_ERROR : AL_INVALID_VALUE;
      case 4u: return writeVal(value, size, sl.lLock) ? AL_NO_ERROR : AL_INVALID_VALUE;
      case 5u: return writeVal(value, size, sl.ulFlags) ? AL_NO_ERROR : AL_INVALID_VALUE;
      case 6u: return writeVal(value, size, sl.lOcclusion) ? AL_NO_ERROR : AL_INVALID_VALUE;
      case 7u: return writeVal(value, size, sl.flOcclusionLFRatio) ? AL_NO_ERROR : AL_INVALID_VALUE;
      default: return AL_INVALID_ENUM;
    }
  }
  const uint32_t effType = mapOalEaxEffectGuid(sl.guidLoadEffect);
  if (effType == DXCA_EFX_EFFECT_EAXREVERB || effType == DXCA_EFX_EFFECT_REVERB ||
      effType == DXCA_EFX_EFFECT_NULL) {
    return readOalEax30ListenerProp(sl.reverb, baseProp, value, size);
  }
  if (baseProp == 1u) {
    const uint32_t cpy = dxca::generated::frontend_math::boundedOutCopyBytes(
        size, static_cast<uint32_t>(sizeof(sl.fxRawWords)));
    if (cpy < sizeof(uint32_t)) return AL_INVALID_VALUE;
    std::memcpy(value, sl.fxRawWords.data(), cpy);
    return AL_NO_ERROR;
  }
  if (dxca::generated::frontend_math::validateEax45FxPropIndex(baseProp)) {
    return writeVal(value, size, sl.fxRawWords[baseProp - 2u]) ? AL_NO_ERROR : AL_INVALID_VALUE;
  }
  return AL_INVALID_ENUM;
}

ALenum handleEax45SourceSet(SourceMeta& s, ALuint sid, ALuint baseProp, bool deferred,
                            const ALvoid* value, ALuint size) {
  if (baseProp == 0u) {
    if (!deferred) {
      const auto tr = dxca::efx_ir::stepEaxDeferred(s.eax45Dirty, "Commit");
      s.eax45Dirty = tr.nextDirty;
      if (tr.publishesLive) {
        s.eax45Committed = s.eax45Deferred;
        s.activeEaxVersion = 4u;
        applyEaxSourceLocked(sid, s);
      }
    }
    return AL_NO_ERROR;
  }
  if (!value) return AL_INVALID_VALUE;
  auto& src = s.eax45Deferred;
  const uint32_t priIdx = resolveOalPrimaryFxSlotIdx(gEax45ContextCommitted.guidPrimaryFXSlotID);
  bool ok = true;
  switch (baseProp) {
    case 1u: {
      const uint32_t cpy = dxca::generated::frontend_math::boundedOutCopyBytes(
          size, static_cast<uint32_t>(sizeof(src.base)));
      if (cpy < sizeof(int32_t)) return AL_INVALID_VALUE;
      std::memcpy(&src.base, value, cpy);
      if (size >= sizeof(Eax50SourceAllWire)) {
        std::memcpy(&src.flMacroFXFactor,
                    static_cast<const uint8_t*>(value) + sizeof(src.base), sizeof(float));
      }
      break;
    }
    case 2u: ok = (size >= 8u); if (ok) std::memcpy(&src.base.lObstruction, value, 8u); break;
    case 3u: ok = (size >= 16u); if (ok) std::memcpy(&src.base.lOcclusion, value, 16u); break;
    case 4u: ok = (size >= 8u); if (ok) std::memcpy(&src.base.lExclusion, value, 8u); break;
    case 5u: ok = readVal(value, size, &src.base.lDirect); break;
    case 6u: ok = readVal(value, size, &src.base.lDirectHF); break;
    case 7u: ok = readVal(value, size, &src.base.lRoom); break;
    case 8u: ok = readVal(value, size, &src.base.lRoomHF); break;
    case 9u: ok = readVal(value, size, &src.base.lObstruction); break;
    case 10u: ok = readVal(value, size, &src.base.flObstructionLFRatio); break;
    case 11u: ok = readVal(value, size, &src.base.lOcclusion); break;
    case 12u: ok = readVal(value, size, &src.base.flOcclusionLFRatio); break;
    case 13u: ok = readVal(value, size, &src.base.flOcclusionRoomRatio); break;
    case 14u: ok = readVal(value, size, &src.base.flOcclusionDirectRatio); break;
    case 15u: ok = readVal(value, size, &src.base.lExclusion); break;
    case 16u: ok = readVal(value, size, &src.base.flExclusionLFRatio); break;
    case 17u: ok = readVal(value, size, &src.base.lOutsideVolumeHF); break;
    case 18u: ok = readVal(value, size, &src.base.flDopplerFactor); break;
    case 19u: ok = readVal(value, size, &src.base.flRolloffFactor); break;
    case 20u: ok = readVal(value, size, &src.base.flRoomRolloffFactor); break;
    case 21u: ok = readVal(value, size, &src.base.flAirAbsorptionFactor); break;
    case 22u: ok = readVal(value, size, &src.base.ulFlags); break;
    case 23u: {
      const uint32_t n = dxca::generated::frontend_math::eax4SendArrayCount(
          size, static_cast<uint32_t>(sizeof(Eax45SourceSendWire)), 4u);
      if (n == 0u) return AL_INVALID_VALUE;
      for (uint32_t i = 0u; i < n; ++i) {
        Eax45SourceSendWire es{};
        std::memcpy(&es, static_cast<const uint8_t*>(value) + i * sizeof(es), sizeof(es));
        const uint32_t idx = matchOalEax45SlotGuid(es.guidReceivingFXSlotID, priIdx);
        if (idx < 4u) {
          src.sendGain[idx] = es.lSend;
          src.sendHf[idx] = es.lSendHF;
        }
      }
      break;
    }
    case 24u: {
      const uint32_t n = dxca::generated::frontend_math::eax4SendArrayCount(
          size, static_cast<uint32_t>(sizeof(Eax45SourceAllSendWire)), 4u);
      if (n == 0u) return AL_INVALID_VALUE;
      for (uint32_t i = 0u; i < n; ++i) {
        Eax45SourceAllSendWire es{};
        std::memcpy(&es, static_cast<const uint8_t*>(value) + i * sizeof(es), sizeof(es));
        const uint32_t idx = matchOalEax45SlotGuid(es.guidReceivingFXSlotID, priIdx);
        if (idx < 4u) {
          src.sendGain[idx] = es.lSend;
          src.sendHf[idx] = es.lSendHF;
          src.sendOcclusion[idx] = es.lOcclusion;
          src.sendOcclusionLfRatio[idx] = es.flOcclusionLFRatio;
          src.sendOcclusionRoomRatio[idx] = es.flOcclusionRoomRatio;
          src.sendOcclusionDirectRatio[idx] = es.flOcclusionDirectRatio;
          src.sendExclusion[idx] = es.lExclusion;
          src.sendExclusionLfRatio[idx] = es.flExclusionLFRatio;
        }
      }
      break;
    }
    case 25u: {
      const uint32_t n = dxca::generated::frontend_math::eax4SendArrayCount(
          size, static_cast<uint32_t>(sizeof(Eax45SourceOcclusionSendWire)), 4u);
      if (n == 0u) return AL_INVALID_VALUE;
      for (uint32_t i = 0u; i < n; ++i) {
        Eax45SourceOcclusionSendWire es{};
        std::memcpy(&es, static_cast<const uint8_t*>(value) + i * sizeof(es), sizeof(es));
        const uint32_t idx = matchOalEax45SlotGuid(es.guidReceivingFXSlotID, priIdx);
        if (idx < 4u) {
          src.sendOcclusion[idx] = es.lOcclusion;
          src.sendOcclusionLfRatio[idx] = es.flOcclusionLFRatio;
          src.sendOcclusionRoomRatio[idx] = es.flOcclusionRoomRatio;
          src.sendOcclusionDirectRatio[idx] = es.flOcclusionDirectRatio;
        }
      }
      break;
    }
    case 26u: {
      const uint32_t n = dxca::generated::frontend_math::eax4SendArrayCount(
          size, static_cast<uint32_t>(sizeof(Eax45SourceExclusionSendWire)), 4u);
      if (n == 0u) return AL_INVALID_VALUE;
      for (uint32_t i = 0u; i < n; ++i) {
        Eax45SourceExclusionSendWire es{};
        std::memcpy(&es, static_cast<const uint8_t*>(value) + i * sizeof(es), sizeof(es));
        const uint32_t idx = matchOalEax45SlotGuid(es.guidReceivingFXSlotID, priIdx);
        if (idx < 4u) {
          src.sendExclusion[idx] = es.lExclusion;
          src.sendExclusionLfRatio[idx] = es.flExclusionLFRatio;
        }
      }
      break;
    }
    case 27u: {
      const uint32_t n = dxca::generated::frontend_math::eax4SendArrayCount(
          size, static_cast<uint32_t>(sizeof(GUID)), 4u);
      if (n == 0u) return AL_INVALID_VALUE;
      for (uint32_t i = 0u; i < n; ++i) {
        std::memcpy(&src.activeSlots[i], static_cast<const uint8_t*>(value) + i * sizeof(GUID),
                    sizeof(GUID));
      }
      for (uint32_t i = n; i < 4u; ++i) src.activeSlots[i] = kOalGuidNull;
      break;
    }
    case 28u: ok = readVal(value, size, &src.flMacroFXFactor); break;
    case 29u: {
      Eax45SourceSpeakerLevelWire w{};
      ok = readVal(value, size, &w);
      if (ok) {
        if (!dxca::generated::frontend_math::validateEax45SpeakerId(w.lSpeakerID)) {
          ok = false;
        } else {
          src.speakerLevels[static_cast<uint32_t>(w.lSpeakerID)] = w.lLevel;
          src.hasCustomSpeakerLevels = true;
        }
      }
      break;
    }
    case 30u: {
      Eax45Source2dWire w{};
      ok = readVal(value, size, &w);
      if (ok) {
        src.base.lDirect = w.lDirect;
        src.base.lDirectHF = w.lDirectHF;
        src.base.lRoom = w.lRoom;
        src.base.lRoomHF = w.lRoomHF;
        src.base.ulFlags = w.ulFlags;
      }
      break;
    }
    default: return AL_INVALID_ENUM;
  }
  if (!ok) return AL_INVALID_VALUE;
  const auto tr =
      dxca::efx_ir::stepEaxDeferred(s.eax45Dirty, deferred ? "SetDeferred" : "SetImmediate");
  s.eax45Dirty = tr.nextDirty;
  if (tr.publishesLive) {
    s.eax45Committed = src;
    s.activeEaxVersion = 4u;
    applyEaxSourceLocked(sid, s);
  }
  return AL_NO_ERROR;
}

ALenum handleEax45SourceGet(const SourceMeta& s, bool is50, ALuint baseProp, ALvoid* value,
                            ALuint size) {
  const auto& src = s.eax45Committed;
  const GUID* slotGuids = is50 ? kEax50SlotGuids : kEax40SlotGuids;
  bool ok = true;
  switch (baseProp) {
    case 0u: return AL_NO_ERROR;
    case 1u:
      if (is50 && size >= sizeof(Eax50SourceAllWire)) {
        Eax50SourceAllWire w{src.base, src.flMacroFXFactor};
        ok = writeVal(value, size, w);
      } else {
        const uint32_t cpy = dxca::generated::frontend_math::boundedOutCopyBytes(
            size, static_cast<uint32_t>(sizeof(src.base)));
        ok = (value != nullptr && cpy >= sizeof(int32_t));
        if (ok) std::memcpy(value, &src.base, cpy);
      }
      break;
    case 2u: ok = (value != nullptr && size >= 8u); if (ok) std::memcpy(value, &src.base.lObstruction, 8u); break;
    case 3u: ok = (value != nullptr && size >= 16u); if (ok) std::memcpy(value, &src.base.lOcclusion, 16u); break;
    case 4u: ok = (value != nullptr && size >= 8u); if (ok) std::memcpy(value, &src.base.lExclusion, 8u); break;
    case 5u: ok = writeVal(value, size, src.base.lDirect); break;
    case 6u: ok = writeVal(value, size, src.base.lDirectHF); break;
    case 7u: ok = writeVal(value, size, src.base.lRoom); break;
    case 8u: ok = writeVal(value, size, src.base.lRoomHF); break;
    case 9u: ok = writeVal(value, size, src.base.lObstruction); break;
    case 10u: ok = writeVal(value, size, src.base.flObstructionLFRatio); break;
    case 11u: ok = writeVal(value, size, src.base.lOcclusion); break;
    case 12u: ok = writeVal(value, size, src.base.flOcclusionLFRatio); break;
    case 13u: ok = writeVal(value, size, src.base.flOcclusionRoomRatio); break;
    case 14u: ok = writeVal(value, size, src.base.flOcclusionDirectRatio); break;
    case 15u: ok = writeVal(value, size, src.base.lExclusion); break;
    case 16u: ok = writeVal(value, size, src.base.flExclusionLFRatio); break;
    case 17u: ok = writeVal(value, size, src.base.lOutsideVolumeHF); break;
    case 18u: ok = writeVal(value, size, src.base.flDopplerFactor); break;
    case 19u: ok = writeVal(value, size, src.base.flRolloffFactor); break;
    case 20u: ok = writeVal(value, size, src.base.flRoomRolloffFactor); break;
    case 21u: ok = writeVal(value, size, src.base.flAirAbsorptionFactor); break;
    case 22u: ok = writeVal(value, size, src.base.ulFlags); break;
    case 23u: {
      const uint32_t n = dxca::generated::frontend_math::eax4SendArrayCount(
          size, static_cast<uint32_t>(sizeof(Eax45SourceSendWire)), 4u);
      if (!value || n == 0u) return AL_INVALID_VALUE;
      const uint32_t priIdx = resolveOalPrimaryFxSlotIdx(gEax45ContextCommitted.guidPrimaryFXSlotID);
      auto* out = static_cast<uint8_t*>(value);
      for (uint32_t i = 0u; i < n; ++i) {
        Eax45SourceSendWire req{};
        std::memcpy(&req, out + i * sizeof(req), sizeof(req));
        const uint32_t m = matchOalEax45SlotGuid(req.guidReceivingFXSlotID, priIdx);
        const uint32_t idx = (m < 4u) ? m : i;
        const GUID outGuid = (m < 4u) ? req.guidReceivingFXSlotID : slotGuids[idx];
        Eax45SourceSendWire w{outGuid, src.sendGain[idx], src.sendHf[idx]};
        std::memcpy(out + i * sizeof(w), &w, sizeof(w));
      }
      return AL_NO_ERROR;
    }
    case 24u: {
      const uint32_t n = dxca::generated::frontend_math::eax4SendArrayCount(
          size, static_cast<uint32_t>(sizeof(Eax45SourceAllSendWire)), 4u);
      if (!value || n == 0u) return AL_INVALID_VALUE;
      const uint32_t priIdx = resolveOalPrimaryFxSlotIdx(gEax45ContextCommitted.guidPrimaryFXSlotID);
      auto* out = static_cast<uint8_t*>(value);
      for (uint32_t i = 0u; i < n; ++i) {
        Eax45SourceAllSendWire req{};
        std::memcpy(&req, out + i * sizeof(req), sizeof(req));
        const uint32_t m = matchOalEax45SlotGuid(req.guidReceivingFXSlotID, priIdx);
        const uint32_t idx = (m < 4u) ? m : i;
        const GUID outGuid = (m < 4u) ? req.guidReceivingFXSlotID : slotGuids[idx];
        Eax45SourceAllSendWire w{outGuid,
                                 src.sendGain[idx],
                                 src.sendHf[idx],
                                 src.sendOcclusion[idx],
                                 src.sendOcclusionLfRatio[idx],
                                 src.sendOcclusionRoomRatio[idx],
                                 src.sendOcclusionDirectRatio[idx],
                                 src.sendExclusion[idx],
                                 src.sendExclusionLfRatio[idx]};
        std::memcpy(out + i * sizeof(w), &w, sizeof(w));
      }
      return AL_NO_ERROR;
    }
    case 25u: {
      const uint32_t n = dxca::generated::frontend_math::eax4SendArrayCount(
          size, static_cast<uint32_t>(sizeof(Eax45SourceOcclusionSendWire)), 4u);
      if (!value || n == 0u) return AL_INVALID_VALUE;
      const uint32_t priIdx = resolveOalPrimaryFxSlotIdx(gEax45ContextCommitted.guidPrimaryFXSlotID);
      auto* out = static_cast<uint8_t*>(value);
      for (uint32_t i = 0u; i < n; ++i) {
        Eax45SourceOcclusionSendWire req{};
        std::memcpy(&req, out + i * sizeof(req), sizeof(req));
        const uint32_t m = matchOalEax45SlotGuid(req.guidReceivingFXSlotID, priIdx);
        const uint32_t idx = (m < 4u) ? m : i;
        const GUID outGuid = (m < 4u) ? req.guidReceivingFXSlotID : slotGuids[idx];
        Eax45SourceOcclusionSendWire w{outGuid, src.sendOcclusion[idx],
                                       src.sendOcclusionLfRatio[idx],
                                       src.sendOcclusionRoomRatio[idx],
                                       src.sendOcclusionDirectRatio[idx]};
        std::memcpy(out + i * sizeof(w), &w, sizeof(w));
      }
      return AL_NO_ERROR;
    }
    case 26u: {
      const uint32_t n = dxca::generated::frontend_math::eax4SendArrayCount(
          size, static_cast<uint32_t>(sizeof(Eax45SourceExclusionSendWire)), 4u);
      if (!value || n == 0u) return AL_INVALID_VALUE;
      const uint32_t priIdx = resolveOalPrimaryFxSlotIdx(gEax45ContextCommitted.guidPrimaryFXSlotID);
      auto* out = static_cast<uint8_t*>(value);
      for (uint32_t i = 0u; i < n; ++i) {
        Eax45SourceExclusionSendWire req{};
        std::memcpy(&req, out + i * sizeof(req), sizeof(req));
        const uint32_t m = matchOalEax45SlotGuid(req.guidReceivingFXSlotID, priIdx);
        const uint32_t idx = (m < 4u) ? m : i;
        const GUID outGuid = (m < 4u) ? req.guidReceivingFXSlotID : slotGuids[idx];
        Eax45SourceExclusionSendWire w{outGuid, src.sendExclusion[idx],
                                       src.sendExclusionLfRatio[idx]};
        std::memcpy(out + i * sizeof(w), &w, sizeof(w));
      }
      return AL_NO_ERROR;
    }
    case 27u: {
      const uint32_t n = dxca::generated::frontend_math::eax4SendArrayCount(
          size, static_cast<uint32_t>(sizeof(GUID)), 4u);
      if (!value || n == 0u) return AL_INVALID_VALUE;
      std::memcpy(value, src.activeSlots, n * sizeof(GUID));
      return AL_NO_ERROR;
    }
    case 28u: ok = writeVal(value, size, src.flMacroFXFactor); break;
    case 29u: {
      Eax45SourceSpeakerLevelWire w{};
      ok = readVal(value, size, &w);
      if (ok) {
        if (!dxca::generated::frontend_math::validateEax45SpeakerId(w.lSpeakerID)) {
          ok = false;
        } else {
          w.lLevel = src.speakerLevels[static_cast<uint32_t>(w.lSpeakerID)];
          ok = writeVal(value, size, w);
        }
      }
      break;
    }
    case 30u: {
      Eax45Source2dWire w{src.base.lDirect, src.base.lDirectHF, src.base.lRoom, src.base.lRoomHF,
                          src.base.ulFlags};
      ok = writeVal(value, size, w);
      break;
    }
    default: return AL_INVALID_ENUM;
  }
  return ok ? AL_NO_ERROR : AL_INVALID_VALUE;
}

void attachBufferRefLocked(ALuint bid) {
  if (dxca::openal::validateObjectId(bid, kOpenAlBufferBase, DXCA_OPENAL_BUFFER_COUNT) &&
      gBuffers[bid].allocated) {
    gBuffers[bid].attachedCount = dxca::openal::stepAttachRef(gBuffers[bid].attachedCount, true);
  }
}

void detachBufferRefLocked(ALuint bid) {
  if (dxca::openal::validateObjectId(bid, kOpenAlBufferBase, DXCA_OPENAL_BUFFER_COUNT) &&
      gBuffers[bid].allocated) {
    gBuffers[bid].attachedCount = dxca::openal::stepAttachRef(gBuffers[bid].attachedCount, false);
  }
}

void detachSourceAllBuffersLocked(SourceMeta& src) {
  if (src.staticBufferId != 0u) {
    detachBufferRefLocked(src.staticBufferId);
    src.staticBufferId = 0u;
  }
  for (uint32_t i = 0u; i < src.fifoCount; ++i) {
    const uint32_t idx = (src.fifoHead + i) % kMaxSourceFifo;
    detachBufferRefLocked(src.fifo[idx]);
  }
  const auto qs = dxca::openal::stepQueueShadow(
      5u, src.fifoCount, src.nextQueueSeq, src.unqueuedTotal, src.optimisticStop,
      src.optimisticStopSeq, src.unixQueueCleared, 0u);
  src.fifoHead = 0u;
  src.fifoCount = static_cast<uint32_t>(qs.fifoCount);
  src.nextQueueSeq = static_cast<uint32_t>(qs.nextSeq);
  src.unqueuedTotal = static_cast<uint32_t>(qs.unqueuedTotal);
  src.optimisticStop = qs.optimisticStop;
  src.optimisticStopSeq = static_cast<uint32_t>(qs.optimisticStopSeq);
  src.unixQueueCleared = qs.unixQueueCleared;
  src.loopbackQueueIdx = 0u;
  src.loopbackFramePos = 0.0;
  src.loopbackSeekPending = false;
}

uint32_t computeProcessedCountLocked(ALuint sid, const SourceMeta& src) {
  const bool lb = isCurrentContextLoopback();
  uint32_t doneSeq = 0u;
  uint32_t rtProcessed = 0u;
  if (!lb) {
    const DxcaSharedCursorSlot* slot = winedxca_get_cursor_slot(sid);
    winedxca_inc_cursor_poll();
    if (slot) {
      doneSeq = __atomic_load_n(&slot->notifyEpoch, __ATOMIC_ACQUIRE);
      rtProcessed = __atomic_load_n(&slot->buffersProcessed, __ATOMIC_RELAXED);
    }
  }
  return dxca::openal::computeProcessedCount(
      lb, src.loopbackQueueIdx, src.fifoCount, doneSeq, src.lastLifecycleSeq, rtProcessed,
      src.optimisticStop, src.optimisticStopSeq, src.unqueuedTotal);
}

ALenum querySourceStateLocked(ALuint sid, const SourceMeta& src) {
  const bool lb = isCurrentContextLoopback();
  if (lb) {
    return static_cast<ALenum>(
        dxca::openal::resolveSourceState(true, static_cast<uint32_t>(src.expectedState), 0u, 0u, 0u));
  }
  const DxcaSharedCursorSlot* slot = winedxca_get_cursor_slot(sid);
  winedxca_inc_cursor_poll();
  if (!slot) {
    return src.expectedState;
  }
  const uint32_t doneSeq = __atomic_load_n(&slot->notifyEpoch, __ATOMIC_ACQUIRE);
  const uint32_t rtState = __atomic_load_n(&slot->voiceState, __ATOMIC_RELAXED);
  return static_cast<ALenum>(dxca::openal::resolveSourceState(
      false, static_cast<uint32_t>(src.expectedState), doneSeq, src.lastLifecycleSeq, rtState));
}

uint64_t querySourcePlayBytesLocked(ALuint sid, const SourceMeta& src) {
  if (isCurrentContextLoopback()) {
    if (src.expectedState != AL_PLAYING && src.expectedState != AL_PAUSED) {
      return 0u;
    }
    const ALuint bid = src.queueMode
                           ? (src.loopbackQueueIdx < src.fifoCount
                                  ? src.fifo[(src.fifoHead + src.loopbackQueueIdx) % src.fifo.size()]
                                  : 0u)
                           : src.staticBufferId;
    uint32_t bpf = 2u;
    uint32_t maxFrames = 0u;
    if (dxca::openal::validateObjectId(bid, kOpenAlBufferBase, DXCA_OPENAL_BUFFER_COUNT) &&
        gBuffers[bid].allocated && gBuffers[bid].bytesPerFrame > 0u) {
      bpf = gBuffers[bid].bytesPerFrame;
      maxFrames = gBuffers[bid].frameCount;
    }
    const double safePos = (std::isfinite(src.loopbackFramePos) && src.loopbackFramePos > 0.0)
                               ? std::min(src.loopbackFramePos, static_cast<double>(maxFrames))
                               : 0.0;
    return static_cast<uint64_t>(safePos) * bpf;
  }
  const ALenum state = querySourceStateLocked(sid, src);
  if (state != AL_PLAYING && state != AL_PAUSED) {
    return 0u;
  }
  const DxcaSharedCursorSlot* slot = winedxca_get_cursor_slot(sid);
  if (!slot) {
    return 0u;
  }
  const uint32_t doneSeq = __atomic_load_n(&slot->notifyEpoch, __ATOMIC_ACQUIRE);
  if (doneSeq < src.lastLifecycleSeq) {
    return 0u;
  }
  return __atomic_load_n(&slot->playByteOffset, __ATOMIC_RELAXED);
}

ALuint currentSourceBufferIdLocked(const SourceMeta& src) {
  return src.queueMode ? (src.fifoCount > 0u ? src.fifo[src.fifoHead] : 0u) : src.staticBufferId;
}

void uploadBufferDataLocked(ALuint buffer,
                            uint32_t dxcaFmt,
                            uint32_t ch,
                            uint32_t bits,
                            uint32_t bpf,
                            const ALvoid* data,
                            ALsizei size,
                            ALsizei freq) {
  gBuffers[buffer].format = dxcaFmt;
  gBuffers[buffer].sampleRate = static_cast<uint32_t>(freq);
  gBuffers[buffer].byteSize = static_cast<uint32_t>(size);
  gBuffers[buffer].channels = ch;
  gBuffers[buffer].bits = bits;
  gBuffers[buffer].bytesPerFrame = bpf;
  gBuffers[buffer].frameCount = (bpf > 0u) ? (static_cast<uint32_t>(size) / bpf) : 0u;
  gBuffers[buffer].loopStart = 0;
  gBuffers[buffer].loopEnd = 0;

  if (gLoopbackDevice.open) {
    const uint32_t frames = gBuffers[buffer].frameCount;
    const uint32_t dstCh = std::min<uint32_t>(std::max<uint32_t>(ch, 1u), 2u);
    gBuffers[buffer].loopbackPcm.assign(static_cast<size_t>(frames) * dstCh, 0.0f);
    if (data && size > 0 && frames > 0u) {
      const auto* raw = static_cast<const uint8_t*>(data);
      for (uint32_t f = 0u; f < frames; ++f) {
        const uint8_t* framePtr = raw + static_cast<size_t>(f) * bpf;
        for (uint32_t c = 0u; c < dstCh; ++c) {
          const uint32_t sc = std::min(c, std::max<uint32_t>(1u, ch) - 1u);
          float v = 0.0f;
          if (dxca::generated::lookupPcmFormat(dxcaFmt).isFloat) {
            std::memcpy(&v, framePtr + static_cast<size_t>(sc) * sizeof(float), sizeof(float));
          } else if (bits == 8u) {
            v = (static_cast<float>(framePtr[sc]) - 128.0f) / 128.0f;
          } else if (bits == 16u) {
            int16_t s16 = 0;
            std::memcpy(&s16, framePtr + static_cast<size_t>(sc) * sizeof(int16_t), sizeof(int16_t));
            v = static_cast<float>(s16) / 32768.0f;
          }
          gBuffers[buffer].loopbackPcm[static_cast<size_t>(f) * dstCh + c] = v;
        }
      }
    }
  } else {
    gBuffers[buffer].loopbackPcm.clear();
  }

  if (isCurrentContextLoopback()) {
    return;
  }

  if (size == 0) {
    DxcaCmdBufferDataPayload p{buffer, dxcaFmt, static_cast<uint32_t>(freq), 0u, 0u, 0u};
    winedxca_submit_packet(DXCA_CMD_BUFFER_DATA, 0u, &p, sizeof(p), 1, nullptr);
    return;
  }

  uint32_t poolOffset = 0u;
  uint8_t* poolBase = winedxca_pcm_pool_base();
  if (poolBase &&
      winedxca_alloc_pcm_slice(static_cast<uint32_t>(size), 16u, &poolOffset) != 0) {
    std::memcpy(poolBase + poolOffset, data, static_cast<size_t>(size));
    DxcaCmdBufferDataPayload p{buffer,
                               dxcaFmt,
                               static_cast<uint32_t>(freq),
                               poolOffset,
                               static_cast<uint32_t>(size),
                               0u};
    winedxca_submit_packet(DXCA_CMD_BUFFER_DATA, 0u, &p, sizeof(p), 1, nullptr);
  } else {
    winedxca_upload_buffer_sync(buffer, dxcaFmt, static_cast<uint32_t>(freq), data,
                                static_cast<uint32_t>(size));
  }
}

uint32_t computeCaptureAvailableSamples(const DxcaSharedCaptureRingHeader* hdr, uint32_t bpf) {
  if (!hdr || hdr->capacityBytes == 0u || bpf == 0u) {
    return 0u;
  }
  const uint64_t w = __atomic_load_n(&hdr->writeByteOffset, __ATOMIC_ACQUIRE);
  const uint64_t r = __atomic_load_n(&hdr->readByteOffset, __ATOMIC_RELAXED);
  return dxca::openal::computeCaptureAvailableSamples(w, r, hdr->capacityBytes, bpf);
}

}  // namespace

extern "C" {

// Optional X-Ray log hook pointer imported by CoP's xrSound.dll.
void(__cdecl* dxca_oal_pLog)(char*) = nullptr;

ALCdevice* __cdecl alcOpenDevice(const ALCchar* devicename) {
  OalScopedLock oalLock;
  refreshDeviceListLocked(false);
  if (devicename && *devicename) {
    if (!matchEnumeratedDeviceName(gOutputMultiSz, devicename) &&
        std::strcmp(devicename, "dxca CoreAudio") != 0 &&
        std::strcmp(devicename, "OpenAL Soft") != 0 &&
        std::strcmp(devicename, "Generic Software") != 0 &&
        std::strcmp(devicename, "Generic Hardware") != 0) {
      setAlcError(nullptr, ALC_INVALID_VALUE);
      return nullptr;
    }
  }
  const bool openOk = gDevice.open ? true : (winedxca_session_open() != 0);
  const auto st = dxca::openal::stepDeviceOpen(gDevice.open, openOk);
  if (!st.ok) {
    setAlcError(nullptr, ALC_INVALID_DEVICE);
    return nullptr;
  }
  gDevice.open = st.nextOpen;
  gDevice.isCapture = false;
  gDevice.lastError = ALC_NO_ERROR;
  const char* openedName = (devicename && *devicename) ? devicename : gDefaultOutputName;
  std::snprintf(gDevice.name, sizeof(gDevice.name), "%s", openedName);
  pushGlobalModelLocked();
  return &gDevice;
}

ALCboolean __cdecl alcCloseDevice(ALCdevice* device) {
  OalScopedLock oalLock;
  if (!isOutputDeviceOpen(device)) {
    setAlcError(device, ALC_INVALID_DEVICE);
    return ALC_FALSE;
  }
  const bool wasLoopback = (device == &gLoopbackDevice);
  for (auto& c : gContexts) {
    if (c.active && c.device == device) {
      if (gCurrentContext == &c) {
        gCurrentContext = nullptr;
      }
      c.active = false;
      c.device = nullptr;
    }
  }
  if (gTlsCtxSlot != TLS_OUT_OF_INDEXES) {
    auto* tlsCtx = static_cast<ALCcontext*>(TlsGetValue(gTlsCtxSlot));
    if (tlsCtx && !tlsCtx->active) {
      TlsSetValue(gTlsCtxSlot, nullptr);
    }
  }
  device->open = false;
  device->paused = false;
  if (!wasLoopback) {
    gBuffers.fill(BufferMeta{});
    gSources.fill(SourceMeta{});
    gEffects.fill(EffectMeta{});
    gFilters.fill(FilterMeta{});
    gAuxSlots.fill(AuxSlotMeta{});
    gEaxCommitted = Eax20ListenerProps{};
    gEaxDeferred = Eax20ListenerProps{};
    gEax20Dirty = false;
    gEax30Committed = Eax30ListenerProps{};
    gEax30Deferred = Eax30ListenerProps{};
    gEax30Dirty = false;
    gEax45ContextCommitted = Eax45ContextProps{};
    gEax45ContextDeferred = Eax45ContextProps{};
    gEax45ContextDirty = false;
    gEax45SlotsCommitted.fill(Eax45SlotProps{});
    gEax45SlotsDeferred.fill(Eax45SlotProps{});
    gEax45SlotDirty.fill(false);
    gEaxActive = false;
    winedxca_session_close();
  } else {
    for (auto& b : gBuffers) {
      b.loopbackPcm.clear();
    }
  }
  return ALC_TRUE;
}

ALCcontext* __cdecl alcCreateContext(ALCdevice* device, const ALCint* attrlist) {
  OalScopedLock oalLock;
  if (!isOutputDeviceOpen(device)) {
    setAlcError(device, ALC_INVALID_DEVICE);
    return nullptr;
  }
  if (device == &gLoopbackDevice) {
    if (!attrlist) {
      setAlcError(device, ALC_INVALID_VALUE);
      return nullptr;
    }
    bool hasFreq = false;
    bool hasCh = false;
    bool hasType = false;
    ALCsizei freq = 0;
    ALCenum ch = 0;
    ALCenum ty = 0;
    for (size_t i = 0; attrlist[i] != 0 && i < 64u; i += 2u) {
      const ALCint key = attrlist[i];
      const ALCint val = attrlist[i + 1u];
      if (key == ALC_FREQUENCY) { freq = val; hasFreq = true; }
      else if (key == ALC_FORMAT_CHANNELS_SOFT) { ch = val; hasCh = true; }
      else if (key == ALC_FORMAT_TYPE_SOFT) { ty = val; hasType = true; }
    }
    if (!dxca::openal::validateLoopbackContextAttrs(hasFreq, hasCh, hasType, freq,
                                                    static_cast<uint32_t>(ch),
                                                    static_cast<uint32_t>(ty))) {
      setAlcError(device, ALC_INVALID_VALUE);
      return nullptr;
    }
    gLoopbackDevice.loopbackFreq = static_cast<uint32_t>(freq);
    gLoopbackDevice.loopbackChannels = ch;
    gLoopbackDevice.loopbackType = ty;
  }
  for (auto& c : gContexts) {
    if (!c.active) {
      c.active = true;
      c.device = device;
      c.lastError = AL_NO_ERROR;
      c.generation = gNextContextGen++;
      return &c;
    }
  }
  setAlcError(device, ALC_OUT_OF_MEMORY);
  return nullptr;
}

ALCboolean __cdecl alcMakeContextCurrent(ALCcontext* context) {
  OalScopedLock oalLock;
  if (context != nullptr && !isValidContextLocked(context)) {
    setAlcError(&gDevice, ALC_INVALID_CONTEXT);
    return ALC_FALSE;
  }
  gCurrentContext = context;
  return ALC_TRUE;
}

ALCboolean __cdecl alcSetThreadContext(ALCcontext* context) {
  OalScopedLock oalLock;
  if (context != nullptr && !isValidContextLocked(context)) {
    setAlcError(&gDevice, ALC_INVALID_CONTEXT);
    return ALC_FALSE;
  }
  if (gTlsCtxSlot == TLS_OUT_OF_INDEXES) {
    return ALC_FALSE;
  }
  TlsSetValue(gTlsCtxSlot, context);
  gTlsCtxGen = context ? context->generation : 0u;
  return ALC_TRUE;
}

ALCcontext* __cdecl alcGetThreadContext(void) {
  OalScopedLock oalLock;
  if (gTlsCtxSlot == TLS_OUT_OF_INDEXES) {
    return nullptr;
  }
  auto* ctx = static_cast<ALCcontext*>(TlsGetValue(gTlsCtxSlot));
  if (!ctx || !isValidContextLocked(ctx) || ctx->generation != gTlsCtxGen) {
    return nullptr;
  }
  return ctx;
}

void __cdecl alcProcessContext(ALCcontext* context) {
  OalScopedLock oalLock;
  if (!isValidContextLocked(context)) {
    setAlcError(&gDevice, ALC_INVALID_CONTEXT);
  }
}

void __cdecl alcSuspendContext(ALCcontext* context) {
  OalScopedLock oalLock;
  if (!isValidContextLocked(context)) {
    setAlcError(&gDevice, ALC_INVALID_CONTEXT);
  }
}

void __cdecl alcDestroyContext(ALCcontext* context) {
  OalScopedLock oalLock;
  if (!isValidContextLocked(context)) {
    setAlcError(&gDevice, ALC_INVALID_CONTEXT);
    return;
  }
  if (gCurrentContext == context) {
    gCurrentContext = nullptr;
  }
  if (gTlsCtxSlot != TLS_OUT_OF_INDEXES && TlsGetValue(gTlsCtxSlot) == context) {
    TlsSetValue(gTlsCtxSlot, nullptr);
    gTlsCtxGen = 0u;
  }
  context->active = false;
  context->device = nullptr;
  context->generation = 0u;
}

ALCcontext* __cdecl alcGetCurrentContext(void) {
  OalScopedLock oalLock;
  return activeContext();
}

ALCdevice* __cdecl alcGetContextsDevice(ALCcontext* context) {
  OalScopedLock oalLock;
  if (!isValidContextLocked(context)) {
    setAlcError(nullptr, ALC_INVALID_CONTEXT);
    return nullptr;
  }
  return context->device;
}

ALCenum __cdecl alcGetError(ALCdevice* device) {
  OalScopedLock oalLock;
  if (device == &gDevice || device == &gCaptureDevice || device == &gLoopbackDevice) {
    const ALCenum err = device->lastError;
    device->lastError = ALC_NO_ERROR;
    return err;
  }
  const ALCenum err = gAlcGlobalError;
  gAlcGlobalError = ALC_NO_ERROR;
  return err;
}

ALCboolean __cdecl alcIsExtensionPresent(ALCdevice* device, const ALCchar* extname) {
  (void)device;
  if (!extname) {
    return ALC_FALSE;
  }
  if (std::strcmp(extname, "ALC_ENUMERATION_EXT") == 0 ||
      std::strcmp(extname, "ALC_ENUMERATE_ALL_EXT") == 0 ||
      std::strcmp(extname, "ALC_EXT_CAPTURE") == 0 ||
      std::strcmp(extname, "ALC_EXT_DISCONNECT") == 0 ||
      std::strcmp(extname, "ALC_EXT_THREAD_LOCAL_CONTEXT") == 0 ||
      std::strcmp(extname, "ALC_SOFT_HRTF") == 0 ||
      std::strcmp(extname, "ALC_SOFT_pause_device") == 0 ||
      std::strcmp(extname, "ALC_SOFT_loopback") == 0) {
    return ALC_TRUE;
  }
  if (std::strcmp(extname, "ALC_EXT_EFX") == 0) {
    return isEaxEnabled() ? ALC_TRUE : ALC_FALSE;
  }
  return ALC_FALSE;
}

void* __cdecl alcGetProcAddress(ALCdevice* device, const ALCchar* funcname) {
  (void)device;
  if (!funcname) {
    return nullptr;
  }
  struct AlcProc {
    const char* name;
    void* fn;
  };
  static const AlcProc kTable[] = {
      {"alcOpenDevice", reinterpret_cast<void*>(&alcOpenDevice)},
      {"alcCloseDevice", reinterpret_cast<void*>(&alcCloseDevice)},
      {"alcCreateContext", reinterpret_cast<void*>(&alcCreateContext)},
      {"alcMakeContextCurrent", reinterpret_cast<void*>(&alcMakeContextCurrent)},
      {"alcProcessContext", reinterpret_cast<void*>(&alcProcessContext)},
      {"alcSuspendContext", reinterpret_cast<void*>(&alcSuspendContext)},
      {"alcDestroyContext", reinterpret_cast<void*>(&alcDestroyContext)},
      {"alcGetCurrentContext", reinterpret_cast<void*>(&alcGetCurrentContext)},
      {"alcGetContextsDevice", reinterpret_cast<void*>(&alcGetContextsDevice)},
      {"alcGetError", reinterpret_cast<void*>(&alcGetError)},
      {"alcIsExtensionPresent", reinterpret_cast<void*>(&alcIsExtensionPresent)},
      {"alcGetProcAddress", reinterpret_cast<void*>(&alcGetProcAddress)},
      {"alcGetEnumValue", reinterpret_cast<void*>(&alcGetEnumValue)},
      {"alcGetString", reinterpret_cast<void*>(&alcGetString)},
      {"alcGetIntegerv", reinterpret_cast<void*>(&alcGetIntegerv)},
      {"alcSetThreadContext", reinterpret_cast<void*>(&alcSetThreadContext)},
      {"alcGetThreadContext", reinterpret_cast<void*>(&alcGetThreadContext)},
      {"alcCaptureOpenDevice", reinterpret_cast<void*>(&alcCaptureOpenDevice)},
      {"alcCaptureCloseDevice", reinterpret_cast<void*>(&alcCaptureCloseDevice)},
      {"alcCaptureStart", reinterpret_cast<void*>(&alcCaptureStart)},
      {"alcCaptureStop", reinterpret_cast<void*>(&alcCaptureStop)},
      {"alcCaptureSamples", reinterpret_cast<void*>(&alcCaptureSamples)},
      {"alcGetStringiSOFT", reinterpret_cast<void*>(&alcGetStringiSOFT)},
      {"alcResetDeviceSOFT", reinterpret_cast<void*>(&alcResetDeviceSOFT)},
      {"alcDevicePauseSOFT", reinterpret_cast<void*>(&alcDevicePauseSOFT)},
      {"alcDeviceResumeSOFT", reinterpret_cast<void*>(&alcDeviceResumeSOFT)},
      {"alcLoopbackOpenDeviceSOFT", reinterpret_cast<void*>(&alcLoopbackOpenDeviceSOFT)},
      {"alcIsRenderFormatSupportedSOFT", reinterpret_cast<void*>(&alcIsRenderFormatSupportedSOFT)},
      {"alcRenderSamplesSOFT", reinterpret_cast<void*>(&alcRenderSamplesSOFT)},
  };
  for (const auto& e : kTable) {
    if (std::strcmp(funcname, e.name) == 0) {
      return e.fn;
    }
  }
  return alGetProcAddress(funcname);
}

ALCenum __cdecl alcGetEnumValue(ALCdevice* device, const ALCchar* enumname) {
  (void)device;
  if (!enumname) {
    return 0;
  }
  struct EnumEntry {
    const char* name;
    ALCenum val;
  };
  static const EnumEntry kEnums[] = {
      {"ALC_FALSE", ALC_FALSE},
      {"ALC_TRUE", ALC_TRUE},
      {"ALC_FREQUENCY", ALC_FREQUENCY},
      {"ALC_REFRESH", ALC_REFRESH},
      {"ALC_SYNC", ALC_SYNC},
      {"ALC_MONO_SOURCES", ALC_MONO_SOURCES},
      {"ALC_STEREO_SOURCES", ALC_STEREO_SOURCES},
      {"ALC_NO_ERROR", ALC_NO_ERROR},
      {"ALC_INVALID_DEVICE", ALC_INVALID_DEVICE},
      {"ALC_INVALID_CONTEXT", ALC_INVALID_CONTEXT},
      {"ALC_INVALID_ENUM", ALC_INVALID_ENUM},
      {"ALC_INVALID_VALUE", ALC_INVALID_VALUE},
      {"ALC_OUT_OF_MEMORY", ALC_OUT_OF_MEMORY},
      {"ALC_MAJOR_VERSION", ALC_MAJOR_VERSION},
      {"ALC_MINOR_VERSION", ALC_MINOR_VERSION},
      {"ALC_ATTRIBUTES_SIZE", ALC_ATTRIBUTES_SIZE},
      {"ALC_ALL_ATTRIBUTES", ALC_ALL_ATTRIBUTES},
      {"ALC_DEFAULT_DEVICE_SPECIFIER", ALC_DEFAULT_DEVICE_SPECIFIER},
      {"ALC_DEVICE_SPECIFIER", ALC_DEVICE_SPECIFIER},
      {"ALC_EXTENSIONS", ALC_EXTENSIONS},
      {"ALC_DEFAULT_ALL_DEVICES_SPECIFIER", ALC_DEFAULT_ALL_DEVICES_SPECIFIER},
      {"ALC_ALL_DEVICES_SPECIFIER", ALC_ALL_DEVICES_SPECIFIER},
      {"ALC_CONNECTED", ALC_CONNECTED},
      {"ALC_EFX_MAJOR_VERSION", ALC_EFX_MAJOR_VERSION},
      {"ALC_EFX_MINOR_VERSION", ALC_EFX_MINOR_VERSION},
      {"ALC_MAX_AUXILIARY_SENDS", ALC_MAX_AUXILIARY_SENDS},
      {"ALC_CAPTURE_DEVICE_SPECIFIER", ALC_CAPTURE_DEVICE_SPECIFIER},
      {"ALC_CAPTURE_DEFAULT_DEVICE_SPECIFIER", ALC_CAPTURE_DEFAULT_DEVICE_SPECIFIER},
      {"ALC_CAPTURE_SAMPLES", ALC_CAPTURE_SAMPLES},
      {"ALC_FORMAT_CHANNELS_SOFT", ALC_FORMAT_CHANNELS_SOFT},
      {"ALC_FORMAT_TYPE_SOFT", ALC_FORMAT_TYPE_SOFT},
      {"ALC_BYTE_SOFT", ALC_BYTE_SOFT},
      {"ALC_UNSIGNED_BYTE_SOFT", ALC_UNSIGNED_BYTE_SOFT},
      {"ALC_SHORT_SOFT", ALC_SHORT_SOFT},
      {"ALC_UNSIGNED_SHORT_SOFT", ALC_UNSIGNED_SHORT_SOFT},
      {"ALC_INT_SOFT", ALC_INT_SOFT},
      {"ALC_UNSIGNED_INT_SOFT", ALC_UNSIGNED_INT_SOFT},
      {"ALC_FLOAT_SOFT", ALC_FLOAT_SOFT},
      {"ALC_MONO_SOFT", ALC_MONO_SOFT},
      {"ALC_STEREO_SOFT", ALC_STEREO_SOFT},
      {"ALC_QUAD_SOFT", ALC_QUAD_SOFT},
      {"ALC_5POINT1_SOFT", ALC_5POINT1_SOFT},
      {"ALC_6POINT1_SOFT", ALC_6POINT1_SOFT},
      {"ALC_7POINT1_SOFT", ALC_7POINT1_SOFT},
      {"ALC_HRTF_SOFT", ALC_HRTF_SOFT},
      {"ALC_DONT_CARE_SOFT", ALC_DONT_CARE_SOFT},
      {"ALC_HRTF_STATUS_SOFT", ALC_HRTF_STATUS_SOFT},
      {"ALC_HRTF_DISABLED_SOFT", ALC_HRTF_DISABLED_SOFT},
      {"ALC_HRTF_ENABLED_SOFT", ALC_HRTF_ENABLED_SOFT},
      {"ALC_HRTF_DENIED_SOFT", ALC_HRTF_DENIED_SOFT},
      {"ALC_HRTF_REQUIRED_SOFT", ALC_HRTF_REQUIRED_SOFT},
      {"ALC_HRTF_HEADPHONES_DETECTED_SOFT", ALC_HRTF_HEADPHONES_DETECTED_SOFT},
      {"ALC_HRTF_UNSUPPORTED_FORMAT_SOFT", ALC_HRTF_UNSUPPORTED_FORMAT_SOFT},
      {"ALC_NUM_HRTF_SPECIFIERS_SOFT", ALC_NUM_HRTF_SPECIFIERS_SOFT},
      {"ALC_HRTF_SPECIFIER_SOFT", ALC_HRTF_SPECIFIER_SOFT},
      {"ALC_HRTF_ID_SOFT", ALC_HRTF_ID_SOFT},
  };
  for (const auto& e : kEnums) {
    if (std::strcmp(enumname, e.name) == 0) {
      return e.val;
    }
  }
  return 0;
}

const ALCchar* __cdecl alcGetString(ALCdevice* device, ALCenum param) {
  OalScopedLock oalLock;
  refreshDeviceListLocked(false);
  refreshDeviceListLocked(true);
  const ALCchar* result = nullptr;
  switch (param) {
    case ALC_DEFAULT_DEVICE_SPECIFIER:
    case ALC_DEFAULT_ALL_DEVICES_SPECIFIER:
      result = gDefaultOutputName;
      break;
    case ALC_DEVICE_SPECIFIER:
    case ALC_ALL_DEVICES_SPECIFIER:
      result = (device == &gDevice) ? gDevice.name
                                    : ((device == &gLoopbackDevice) ? gLoopbackDevice.name
                                                                    : gOutputMultiSz);
      break;
    case ALC_CAPTURE_DEFAULT_DEVICE_SPECIFIER:
      result = gDefaultCaptureName;
      break;
    case ALC_CAPTURE_DEVICE_SPECIFIER:
      result = (device == &gCaptureDevice) ? gCaptureDevice.name : gCaptureMultiSz;
      break;
    case ALC_EXTENSIONS:
      result = isEaxEnabled() ? kAlcExtensionsWithEfx : kAlcExtensionsNoEfx;
      break;
    case ALC_NO_ERROR:
      result = "No Error";
      break;
    case ALC_INVALID_DEVICE:
      result = "Invalid Device";
      break;
    case ALC_INVALID_CONTEXT:
      result = "Invalid Context";
      break;
    case ALC_INVALID_ENUM:
      result = "Invalid Enum";
      break;
    case ALC_INVALID_VALUE:
      result = "Invalid Value";
      break;
    case ALC_OUT_OF_MEMORY:
      result = "Out of Memory";
      break;
    default:
      setAlcError(device, ALC_INVALID_ENUM);
      break;
  }
  return result;
}

void __cdecl alcGetIntegerv(ALCdevice* device, ALCenum param, ALCsizei size, ALCint* values) {
  OalScopedLock oalLock;
  if (!values || size <= 0) {
    setAlcError(device, ALC_INVALID_VALUE);
    return;
  }
  const DxcaRuntimeConfig* cfg = winedxca_get_config();
  const ALCint defaultSr = (cfg && cfg->sampleRate > 0u) ? static_cast<ALCint>(cfg->sampleRate) : 48000;
  const ALCint freq = (device == &gLoopbackDevice)
                          ? static_cast<ALCint>(gLoopbackDevice.loopbackFreq)
                          : defaultSr;
  const ALCint maxSends = isEaxEnabled() ? static_cast<ALCint>(kMaxAuxSends) : 0;
  const ALCint monoSources = static_cast<ALCint>(DXCA_OPENAL_VOICE_COUNT);
  const ALCint stereoSources = static_cast<ALCint>(DXCA_OPENAL_VOICE_COUNT);
  const ALCint attrs[13] = {
      ALC_FREQUENCY, freq,
      ALC_REFRESH, 60,
      ALC_SYNC, ALC_FALSE,
      ALC_MONO_SOURCES, monoSources,
      ALC_STEREO_SOURCES, stereoSources,
      ALC_MAX_AUXILIARY_SENDS, maxSends,
      0,
  };
  switch (param) {
    case ALC_MAJOR_VERSION:
      values[0] = 1;
      break;
    case ALC_MINOR_VERSION:
      values[0] = 1;
      break;
    case ALC_FREQUENCY:
      values[0] = freq;
      break;
    case ALC_REFRESH:
      values[0] = 60;
      break;
    case ALC_SYNC:
      values[0] = ALC_FALSE;
      break;
    case ALC_MONO_SOURCES:
      values[0] = monoSources;
      break;
    case ALC_STEREO_SOURCES:
      values[0] = stereoSources;
      break;
    case ALC_ATTRIBUTES_SIZE:
      values[0] = 13;
      break;
    case ALC_ALL_ATTRIBUTES:
      if (size < 13) {
        setAlcError(device, ALC_INVALID_VALUE);
        return;
      }
      std::memcpy(values, attrs, sizeof(attrs));
      break;
    case ALC_CONNECTED:
      values[0] = 1;
      break;
    case ALC_FORMAT_CHANNELS_SOFT:
      values[0] = (device == &gLoopbackDevice) ? gLoopbackDevice.loopbackChannels : ALC_STEREO_SOFT;
      break;
    case ALC_FORMAT_TYPE_SOFT:
      values[0] = (device == &gLoopbackDevice) ? gLoopbackDevice.loopbackType : ALC_FLOAT_SOFT;
      break;
    case ALC_EFX_MAJOR_VERSION:
      values[0] = isEaxEnabled() ? 1 : 0;
      break;
    case ALC_EFX_MINOR_VERSION:
      values[0] = 0;
      break;
    case ALC_MAX_AUXILIARY_SENDS:
      values[0] = maxSends;
      break;
    case ALC_HRTF_SOFT:
    case ALC_HRTF_STATUS_SOFT: {
      const bool on = cfg && cfg->hrtfMode != 0u;
      if (param == ALC_HRTF_SOFT) {
        values[0] = on ? ALC_TRUE : ALC_FALSE;
      } else {
        values[0] = on ? ALC_HRTF_ENABLED_SOFT : ALC_HRTF_DISABLED_SOFT;
      }
      break;
    }
    case ALC_NUM_HRTF_SPECIFIERS_SOFT:
      values[0] = 1;
      break;
    case ALC_HRTF_ID_SOFT:
      values[0] = 0;
      break;
    case ALC_CAPTURE_SAMPLES: {
      if (device != &gCaptureDevice || !gCaptureDevice.open) {
        setAlcError(device, ALC_INVALID_DEVICE);
        return;
      }
      const DxcaSharedCaptureRingHeader* hdr = winedxca_get_capture_ring_hdr();
      values[0] = static_cast<ALCint>(
          computeCaptureAvailableSamples(hdr, gCaptureDevice.captureBytesPerFrame));
      break;
    }
    default:
      setAlcError(device, ALC_INVALID_ENUM);
      break;
  }
}

ALCdevice* __cdecl alcCaptureOpenDevice(const ALCchar* devicename,
                                        ALCuint frequency,
                                        ALCenum format,
                                        ALCsizei buffersize) {
  uint32_t dxcaFmt = 0u;
  uint32_t ch = 0u;
  uint32_t bpf = 0u;
  const bool fmtValid = mapCaptureAlFormat(format, &dxcaFmt, &ch, &bpf);
  if (!dxca::openal::validateCaptureOpen(static_cast<int32_t>(frequency), buffersize, true, true)) {
    setAlcError(nullptr, ALC_INVALID_VALUE);
    return nullptr;
  }
  if (!fmtValid) {
    setAlcError(nullptr, ALC_INVALID_ENUM);
    return nullptr;
  }

  OalScopedLock oalLock;
  refreshDeviceListLocked(true);
  const bool nameValid =
      (!devicename || !*devicename ||
       matchEnumeratedDeviceName(gCaptureMultiSz, devicename) ||
       std::strcmp(devicename, "dxca Silence Capture") == 0 ||
       std::strcmp(devicename, "OpenAL Soft") == 0);
  if (!dxca::openal::validateCaptureOpen(static_cast<int32_t>(frequency), buffersize, fmtValid,
                                         nameValid)) {
    setAlcError(nullptr, ALC_INVALID_VALUE);
    return nullptr;
  }
  const bool openOk = gCaptureDevice.open ? true : (winedxca_session_open() != 0);
  const auto st = dxca::openal::stepDeviceOpen(gCaptureDevice.open, openOk);
  if (!st.ok) {
    setAlcError(nullptr, ALC_INVALID_DEVICE);
    return nullptr;
  }

  gCaptureDevice.open = st.nextOpen;
  gCaptureDevice.isCapture = true;
  gCaptureDevice.lastError = ALC_NO_ERROR;
  gCaptureDevice.captureSampleRate = frequency;
  gCaptureDevice.captureDxcaFmt = dxcaFmt;
  gCaptureDevice.captureChannels = ch;
  gCaptureDevice.captureBytesPerFrame = bpf;
  gCaptureDevice.captureRunning = false;
  std::snprintf(gCaptureDevice.name, sizeof(gCaptureDevice.name), "%s",
                (devicename && *devicename) ? devicename : gDefaultCaptureName);

  DxcaCmdCaptureControlPayload cap{DXCA_CAPTURE_ACT_CONFIGURE, frequency, ch, dxcaFmt};
  winedxca_submit_packet(DXCA_CMD_CAPTURE_CONTROL, 0u, &cap, sizeof(cap), 1, nullptr);
  return &gCaptureDevice;
}

ALCboolean __cdecl alcCaptureCloseDevice(ALCdevice* device) {
  OalScopedLock oalLock;
  if (device != &gCaptureDevice || !gCaptureDevice.open) {
    setAlcError(device, ALC_INVALID_DEVICE);
    return ALC_FALSE;
  }
  if (gCaptureDevice.captureRunning) {
    DxcaCmdCaptureControlPayload stopCmd{DXCA_CAPTURE_ACT_STOP, 0u, 0u, 0u};
    winedxca_submit_packet(DXCA_CMD_CAPTURE_CONTROL, 0u, &stopCmd, sizeof(stopCmd), 1, nullptr);
  }
  gCaptureDevice.open = false;
  gCaptureDevice.captureRunning = false;
  winedxca_session_close();
  return ALC_TRUE;
}

void __cdecl alcCaptureStart(ALCdevice* device) {
  OalScopedLock oalLock;
  if (device != &gCaptureDevice || !gCaptureDevice.open) {
    setAlcError(device, ALC_INVALID_DEVICE);
    return;
  }
  const auto tr = dxca::openal::stepCaptureRunState(gCaptureDevice.captureRunning, true);
  gCaptureDevice.captureRunning = tr.nextRunning;
  if (!tr.shouldEmit) {
    return;
  }
  DxcaCmdCaptureControlPayload cmd{DXCA_CAPTURE_ACT_START, gCaptureDevice.captureSampleRate,
                                   gCaptureDevice.captureChannels, gCaptureDevice.captureDxcaFmt};
  winedxca_submit_packet(DXCA_CMD_CAPTURE_CONTROL, 0u, &cmd, sizeof(cmd), 1, nullptr);
}

void __cdecl alcCaptureStop(ALCdevice* device) {
  OalScopedLock oalLock;
  if (device != &gCaptureDevice || !gCaptureDevice.open) {
    setAlcError(device, ALC_INVALID_DEVICE);
    return;
  }
  const auto tr = dxca::openal::stepCaptureRunState(gCaptureDevice.captureRunning, false);
  gCaptureDevice.captureRunning = tr.nextRunning;
  if (!tr.shouldEmit) {
    return;
  }
  DxcaCmdCaptureControlPayload cmd{DXCA_CAPTURE_ACT_STOP, 0u, 0u, 0u};
  winedxca_submit_packet(DXCA_CMD_CAPTURE_CONTROL, 0u, &cmd, sizeof(cmd), 1, nullptr);
}

void __cdecl alcCaptureSamples(ALCdevice* device, ALCvoid* buffer, ALCsizei samples) {
  if (device != &gCaptureDevice) {
    setAlcError(device, ALC_INVALID_DEVICE);
    return;
  }
  if (samples < 0 || (samples > 0 && !buffer)) {
    setAlcError(device, ALC_INVALID_VALUE);
    return;
  }
  OalScopedLock oalLock;
  if (!gCaptureDevice.open) {
    setAlcError(device, ALC_INVALID_DEVICE);
    return;
  }
  if (samples == 0) {
    return;
  }
  DxcaSharedCaptureRingHeader* hdr = winedxca_get_capture_ring_hdr();
  const uint8_t* ringData = winedxca_get_capture_ring_data();
  const uint32_t bpf = gCaptureDevice.captureBytesPerFrame;
  if (!hdr || !ringData || hdr->capacityBytes == 0u || bpf == 0u) {
    setAlcError(device, ALC_INVALID_VALUE);
    return;
  }

  const uint64_t w = __atomic_load_n(&hdr->writeByteOffset, __ATOMIC_ACQUIRE);
  const uint64_t r = __atomic_load_n(&hdr->readByteOffset, __ATOMIC_RELAXED);
  const auto plan = dxca::openal::stepCaptureSamples(w, r, hdr->capacityBytes, bpf,
                                                     static_cast<uint32_t>(samples));
  if (!plan.ok) {
    setAlcError(device, ALC_INVALID_VALUE);
    return;
  }

  auto* dst = static_cast<uint8_t*>(buffer);
  std::memcpy(dst, ringData + plan.pos, static_cast<size_t>(plan.firstLen));
  if (plan.secondLen > 0u) {
    std::memcpy(dst + plan.firstLen, ringData, static_cast<size_t>(plan.secondLen));
  }
  __atomic_store_n(&hdr->readByteOffset, plan.nextReadOff, __ATOMIC_RELEASE);
}

ALenum __cdecl alGetError(void) {
  OalScopedLock oalLock;
  ALCcontext* ctx = activeContext();
  if (ctx) {
    const ALenum err = ctx->lastError;
    ctx->lastError = AL_NO_ERROR;
    return err;
  }
  const ALenum err = gAlGlobalError;
  gAlGlobalError = AL_NO_ERROR;
  return err;
}

const ALchar* __cdecl alGetString(ALenum param) {
  switch (param) {
    case AL_VENDOR:
      return "dxca";
    case AL_VERSION:
      return "1.1 dxca";
    case AL_RENDERER:
      return "CoreAudio AUHAL";
    case AL_EXTENSIONS:
      return isEaxEnabled() ? kAlExtensionsWithEax : kAlExtensionsNoEax;
    case AL_NO_ERROR:
      return "No Error";
    case AL_INVALID_NAME:
      return "Invalid Name";
    case AL_INVALID_ENUM:
      return "Invalid Enum";
    case AL_INVALID_VALUE:
      return "Invalid Value";
    case AL_INVALID_OPERATION:
      return "Invalid Operation";
    case AL_OUT_OF_MEMORY:
      return "Out of Memory";
    default:
      setAlError(AL_INVALID_ENUM);
      return nullptr;
  }
}

ALboolean __cdecl alIsExtensionPresent(const ALchar* extname) {
  if (!extname) {
    return AL_FALSE;
  }
  static const char* const kSupported[] = {
      "AL_EXT_FLOAT32",
      "AL_EXT_MCFORMATS",
      "AL_EXT_STATIC_BUFFER",
      "AL_EXT_OFFSET",
      "AL_EXT_LINEAR_DISTANCE",
      "AL_EXT_EXPONENT_DISTANCE",
      "AL_SOFT_direct_channels",
      "AL_SOFT_source_spatialize",
      "AL_SOFT_source_resampler",
      "AL_SOFT_loop_points",
      "AL_SOFT_source_latency",
      "AL_SOFT_source_length",
      "AL_SOFT_block_alignment",
      "AL_SOFT_MSADPCM",
      "AL_EXT_IMA4",
  };
  for (const char* name : kSupported) {
    if (std::strcmp(extname, name) == 0) {
      return AL_TRUE;
    }
  }
  // X-Ray 1.6 (xrSound.dll) and legacy EAX callers query "ALC_EXT_EFX" and "EAX" / "EAX2.0"–"EAX5.0".
  if (std::strcmp(extname, "ALC_EXT_EFX") == 0 || std::strcmp(extname, "EAX") == 0 ||
      std::strcmp(extname, "EAX2.0") == 0 || std::strcmp(extname, "EAX3.0") == 0 ||
      std::strcmp(extname, "EAX4.0") == 0 || std::strcmp(extname, "EAX5.0") == 0) {
    return isEaxEnabled() ? AL_TRUE : AL_FALSE;
  }
  return AL_FALSE;
}

void* __cdecl alGetProcAddress(const ALchar* fname) {
  if (!fname) {
    return nullptr;
  }
  struct ProcEntry {
    const char* name;
    void* fn;
  };
  static const ProcEntry kTable[] = {
      {"alGenBuffers", reinterpret_cast<void*>(&alGenBuffers)},
      {"alDeleteBuffers", reinterpret_cast<void*>(&alDeleteBuffers)},
      {"alIsBuffer", reinterpret_cast<void*>(&alIsBuffer)},
      {"alBufferData", reinterpret_cast<void*>(&alBufferData)},
      {"alBufferDataStatic", reinterpret_cast<void*>(&alBufferDataStatic)},
      {"alBufferf", reinterpret_cast<void*>(&alBufferf)},
      {"alBuffer3f", reinterpret_cast<void*>(&alBuffer3f)},
      {"alBufferfv", reinterpret_cast<void*>(&alBufferfv)},
      {"alBufferi", reinterpret_cast<void*>(&alBufferi)},
      {"alBuffer3i", reinterpret_cast<void*>(&alBuffer3i)},
      {"alBufferiv", reinterpret_cast<void*>(&alBufferiv)},
      {"alGetBufferi", reinterpret_cast<void*>(&alGetBufferi)},
      {"alGetBufferf", reinterpret_cast<void*>(&alGetBufferf)},
      {"alGetBuffer3f", reinterpret_cast<void*>(&alGetBuffer3f)},
      {"alGetBufferfv", reinterpret_cast<void*>(&alGetBufferfv)},
      {"alGetBuffer3i", reinterpret_cast<void*>(&alGetBuffer3i)},
      {"alGetBufferiv", reinterpret_cast<void*>(&alGetBufferiv)},
      {"alGenSources", reinterpret_cast<void*>(&alGenSources)},
      {"alDeleteSources", reinterpret_cast<void*>(&alDeleteSources)},
      {"alIsSource", reinterpret_cast<void*>(&alIsSource)},
      {"alSourcef", reinterpret_cast<void*>(&alSourcef)},
      {"alSource3f", reinterpret_cast<void*>(&alSource3f)},
      {"alSourcefv", reinterpret_cast<void*>(&alSourcefv)},
      {"alSourcei", reinterpret_cast<void*>(&alSourcei)},
      {"alSource3i", reinterpret_cast<void*>(&alSource3i)},
      {"alSourceiv", reinterpret_cast<void*>(&alSourceiv)},
      {"alGetSourcei", reinterpret_cast<void*>(&alGetSourcei)},
      {"alGetSource3i", reinterpret_cast<void*>(&alGetSource3i)},
      {"alGetSourceiv", reinterpret_cast<void*>(&alGetSourceiv)},
      {"alGetSourcef", reinterpret_cast<void*>(&alGetSourcef)},
      {"alGetSource3f", reinterpret_cast<void*>(&alGetSource3f)},
      {"alGetSourcefv", reinterpret_cast<void*>(&alGetSourcefv)},
      {"alGetSourcei64SOFT", reinterpret_cast<void*>(&alGetSourcei64SOFT)},
      {"alGetSource3i64SOFT", reinterpret_cast<void*>(&alGetSource3i64SOFT)},
      {"alGetSourcei64vSOFT", reinterpret_cast<void*>(&alGetSourcei64vSOFT)},
      {"alGetSourcedSOFT", reinterpret_cast<void*>(&alGetSourcedSOFT)},
      {"alGetSource3dSOFT", reinterpret_cast<void*>(&alGetSource3dSOFT)},
      {"alGetSourcedvSOFT", reinterpret_cast<void*>(&alGetSourcedvSOFT)},
      {"alSourcePlay", reinterpret_cast<void*>(&alSourcePlay)},
      {"alSourceStop", reinterpret_cast<void*>(&alSourceStop)},
      {"alSourcePause", reinterpret_cast<void*>(&alSourcePause)},
      {"alSourceRewind", reinterpret_cast<void*>(&alSourceRewind)},
      {"alSourcePlayv", reinterpret_cast<void*>(&alSourcePlayv)},
      {"alSourceStopv", reinterpret_cast<void*>(&alSourceStopv)},
      {"alSourcePausev", reinterpret_cast<void*>(&alSourcePausev)},
      {"alSourceRewindv", reinterpret_cast<void*>(&alSourceRewindv)},
      {"alSourceQueueBuffers", reinterpret_cast<void*>(&alSourceQueueBuffers)},
      {"alSourceUnqueueBuffers", reinterpret_cast<void*>(&alSourceUnqueueBuffers)},
      {"alListenerf", reinterpret_cast<void*>(&alListenerf)},
      {"alListener3f", reinterpret_cast<void*>(&alListener3f)},
      {"alListenerfv", reinterpret_cast<void*>(&alListenerfv)},
      {"alListeneri", reinterpret_cast<void*>(&alListeneri)},
      {"alListener3i", reinterpret_cast<void*>(&alListener3i)},
      {"alListeneriv", reinterpret_cast<void*>(&alListeneriv)},
      {"alGetListenerf", reinterpret_cast<void*>(&alGetListenerf)},
      {"alGetListener3f", reinterpret_cast<void*>(&alGetListener3f)},
      {"alGetListenerfv", reinterpret_cast<void*>(&alGetListenerfv)},
      {"alGetListeneri", reinterpret_cast<void*>(&alGetListeneri)},
      {"alGetListener3i", reinterpret_cast<void*>(&alGetListener3i)},
      {"alGetListeneriv", reinterpret_cast<void*>(&alGetListeneriv)},
      {"alDistanceModel", reinterpret_cast<void*>(&alDistanceModel)},
      {"alDopplerFactor", reinterpret_cast<void*>(&alDopplerFactor)},
      {"alDopplerVelocity", reinterpret_cast<void*>(&alDopplerVelocity)},
      {"alSpeedOfSound", reinterpret_cast<void*>(&alSpeedOfSound)},
      {"alEnable", reinterpret_cast<void*>(&alEnable)},
      {"alDisable", reinterpret_cast<void*>(&alDisable)},
      {"alIsEnabled", reinterpret_cast<void*>(&alIsEnabled)},
      {"alGetBoolean", reinterpret_cast<void*>(&alGetBoolean)},
      {"alGetInteger", reinterpret_cast<void*>(&alGetInteger)},
      {"alGetFloat", reinterpret_cast<void*>(&alGetFloat)},
      {"alGetDouble", reinterpret_cast<void*>(&alGetDouble)},
      {"alGetBooleanv", reinterpret_cast<void*>(&alGetBooleanv)},
      {"alGetIntegerv", reinterpret_cast<void*>(&alGetIntegerv)},
      {"alGetFloatv", reinterpret_cast<void*>(&alGetFloatv)},
      {"alGetDoublev", reinterpret_cast<void*>(&alGetDoublev)},
      {"alGetError", reinterpret_cast<void*>(&alGetError)},
      {"alGetString", reinterpret_cast<void*>(&alGetString)},
      {"alIsExtensionPresent", reinterpret_cast<void*>(&alIsExtensionPresent)},
      {"alGetProcAddress", reinterpret_cast<void*>(&alGetProcAddress)},
      {"alGetEnumValue", reinterpret_cast<void*>(&alGetEnumValue)},
      {"alGenEffects", reinterpret_cast<void*>(&alGenEffects)},
      {"alDeleteEffects", reinterpret_cast<void*>(&alDeleteEffects)},
      {"alIsEffect", reinterpret_cast<void*>(&alIsEffect)},
      {"alEffecti", reinterpret_cast<void*>(&alEffecti)},
      {"alEffectiv", reinterpret_cast<void*>(&alEffectiv)},
      {"alEffectf", reinterpret_cast<void*>(&alEffectf)},
      {"alEffectfv", reinterpret_cast<void*>(&alEffectfv)},
      {"alGetEffecti", reinterpret_cast<void*>(&alGetEffecti)},
      {"alGetEffectiv", reinterpret_cast<void*>(&alGetEffectiv)},
      {"alGetEffectf", reinterpret_cast<void*>(&alGetEffectf)},
      {"alGetEffectfv", reinterpret_cast<void*>(&alGetEffectfv)},
      {"alGenFilters", reinterpret_cast<void*>(&alGenFilters)},
      {"alDeleteFilters", reinterpret_cast<void*>(&alDeleteFilters)},
      {"alIsFilter", reinterpret_cast<void*>(&alIsFilter)},
      {"alFilteri", reinterpret_cast<void*>(&alFilteri)},
      {"alFilteriv", reinterpret_cast<void*>(&alFilteriv)},
      {"alFilterf", reinterpret_cast<void*>(&alFilterf)},
      {"alFilterfv", reinterpret_cast<void*>(&alFilterfv)},
      {"alGetFilteri", reinterpret_cast<void*>(&alGetFilteri)},
      {"alGetFilteriv", reinterpret_cast<void*>(&alGetFilteriv)},
      {"alGetFilterf", reinterpret_cast<void*>(&alGetFilterf)},
      {"alGetFilterfv", reinterpret_cast<void*>(&alGetFilterfv)},
      {"alGenAuxiliaryEffectSlots", reinterpret_cast<void*>(&alGenAuxiliaryEffectSlots)},
      {"alDeleteAuxiliaryEffectSlots", reinterpret_cast<void*>(&alDeleteAuxiliaryEffectSlots)},
      {"alIsAuxiliaryEffectSlot", reinterpret_cast<void*>(&alIsAuxiliaryEffectSlot)},
      {"alAuxiliaryEffectSloti", reinterpret_cast<void*>(&alAuxiliaryEffectSloti)},
      {"alAuxiliaryEffectSlotiv", reinterpret_cast<void*>(&alAuxiliaryEffectSlotiv)},
      {"alAuxiliaryEffectSlotf", reinterpret_cast<void*>(&alAuxiliaryEffectSlotf)},
      {"alAuxiliaryEffectSlotfv", reinterpret_cast<void*>(&alAuxiliaryEffectSlotfv)},
      {"alGetAuxiliaryEffectSloti", reinterpret_cast<void*>(&alGetAuxiliaryEffectSloti)},
      {"alGetAuxiliaryEffectSlotiv", reinterpret_cast<void*>(&alGetAuxiliaryEffectSlotiv)},
      {"alGetAuxiliaryEffectSlotf", reinterpret_cast<void*>(&alGetAuxiliaryEffectSlotf)},
      {"alGetAuxiliaryEffectSlotfv", reinterpret_cast<void*>(&alGetAuxiliaryEffectSlotfv)},
      {"alGetStringiSOFT", reinterpret_cast<void*>(&alGetStringiSOFT)},
  };
  if (isEaxEnabled()) {
    if (std::strcmp(fname, "EAXSet") == 0) {
      return reinterpret_cast<void*>(&EAXSet);
    }
    if (std::strcmp(fname, "EAXGet") == 0) {
      return reinterpret_cast<void*>(&EAXGet);
    }
  }
  for (const auto& e : kTable) {
    if (std::strcmp(fname, e.name) == 0) {
      return e.fn;
    }
  }
  return nullptr;
}

ALenum __cdecl alGetEnumValue(const ALchar* ename) {
  if (!ename) {
    return 0;
  }
  struct EnumEntry {
    const char* name;
    ALenum val;
  };
  static const EnumEntry kEnums[] = {
      {"AL_NONE", AL_NONE},
      {"AL_FALSE", AL_FALSE},
      {"AL_TRUE", AL_TRUE},
      {"AL_NO_ERROR", AL_NO_ERROR},
      {"AL_INVALID_NAME", AL_INVALID_NAME},
      {"AL_INVALID_ENUM", AL_INVALID_ENUM},
      {"AL_INVALID_VALUE", AL_INVALID_VALUE},
      {"AL_INVALID_OPERATION", AL_INVALID_OPERATION},
      {"AL_OUT_OF_MEMORY", AL_OUT_OF_MEMORY},
      {"AL_VENDOR", AL_VENDOR},
      {"AL_VERSION", AL_VERSION},
      {"AL_RENDERER", AL_RENDERER},
      {"AL_EXTENSIONS", AL_EXTENSIONS},
      {"AL_SOURCE_RELATIVE", AL_SOURCE_RELATIVE},
      {"AL_CONE_INNER_ANGLE", AL_CONE_INNER_ANGLE},
      {"AL_CONE_OUTER_ANGLE", AL_CONE_OUTER_ANGLE},
      {"AL_PITCH", AL_PITCH},
      {"AL_POSITION", AL_POSITION},
      {"AL_DIRECTION", AL_DIRECTION},
      {"AL_VELOCITY", AL_VELOCITY},
      {"AL_LOOPING", AL_LOOPING},
      {"AL_BUFFER", AL_BUFFER},
      {"AL_GAIN", AL_GAIN},
      {"AL_MIN_GAIN", AL_MIN_GAIN},
      {"AL_MAX_GAIN", AL_MAX_GAIN},
      {"AL_ORIENTATION", AL_ORIENTATION},
      {"AL_SOURCE_STATE", AL_SOURCE_STATE},
      {"AL_INITIAL", AL_INITIAL},
      {"AL_PLAYING", AL_PLAYING},
      {"AL_PAUSED", AL_PAUSED},
      {"AL_STOPPED", AL_STOPPED},
      {"AL_BUFFERS_QUEUED", AL_BUFFERS_QUEUED},
      {"AL_BUFFERS_PROCESSED", AL_BUFFERS_PROCESSED},
      {"AL_REFERENCE_DISTANCE", AL_REFERENCE_DISTANCE},
      {"AL_ROLLOFF_FACTOR", AL_ROLLOFF_FACTOR},
      {"AL_CONE_OUTER_GAIN", AL_CONE_OUTER_GAIN},
      {"AL_MAX_DISTANCE", AL_MAX_DISTANCE},
      {"AL_SEC_OFFSET", AL_SEC_OFFSET},
      {"AL_SAMPLE_OFFSET", AL_SAMPLE_OFFSET},
      {"AL_BYTE_OFFSET", AL_BYTE_OFFSET},
      {"AL_SOURCE_TYPE", AL_SOURCE_TYPE},
      {"AL_STATIC", AL_STATIC},
      {"AL_STREAMING", AL_STREAMING},
      {"AL_UNDETERMINED", AL_UNDETERMINED},
      {"AL_FORMAT_MONO8", AL_FORMAT_MONO8},
      {"AL_FORMAT_MONO16", AL_FORMAT_MONO16},
      {"AL_FORMAT_STEREO8", AL_FORMAT_STEREO8},
      {"AL_FORMAT_STEREO16", AL_FORMAT_STEREO16},
      {"AL_FREQUENCY", AL_FREQUENCY},
      {"AL_BITS", AL_BITS},
      {"AL_CHANNELS", AL_CHANNELS},
      {"AL_SIZE", AL_SIZE},
      {"AL_DOPPLER_FACTOR", AL_DOPPLER_FACTOR},
      {"AL_DOPPLER_VELOCITY", AL_DOPPLER_VELOCITY},
      {"AL_SPEED_OF_SOUND", AL_SPEED_OF_SOUND},
      {"AL_DISTANCE_MODEL", AL_DISTANCE_MODEL},
      {"AL_INVERSE_DISTANCE", AL_INVERSE_DISTANCE},
      {"AL_INVERSE_DISTANCE_CLAMPED", AL_INVERSE_DISTANCE_CLAMPED},
      {"AL_FORMAT_MONO_FLOAT32", AL_FORMAT_MONO_FLOAT32},
      {"AL_FORMAT_STEREO_FLOAT32", AL_FORMAT_STEREO_FLOAT32},
      {"AL_FORMAT_QUAD8", AL_FORMAT_QUAD8},
      {"AL_FORMAT_QUAD16", AL_FORMAT_QUAD16},
      {"AL_FORMAT_QUAD32", AL_FORMAT_QUAD32},
      {"AL_FORMAT_REAR8", AL_FORMAT_REAR8},
      {"AL_FORMAT_REAR16", AL_FORMAT_REAR16},
      {"AL_FORMAT_REAR32", AL_FORMAT_REAR32},
      {"AL_FORMAT_51CHN8", AL_FORMAT_51CHN8},
      {"AL_FORMAT_51CHN16", AL_FORMAT_51CHN16},
      {"AL_FORMAT_51CHN32", AL_FORMAT_51CHN32},
      {"AL_FORMAT_61CHN8", AL_FORMAT_61CHN8},
      {"AL_FORMAT_61CHN16", AL_FORMAT_61CHN16},
      {"AL_FORMAT_61CHN32", AL_FORMAT_61CHN32},
      {"AL_FORMAT_71CHN8", AL_FORMAT_71CHN8},
      {"AL_FORMAT_71CHN16", AL_FORMAT_71CHN16},
      {"AL_FORMAT_71CHN32", AL_FORMAT_71CHN32},
      {"AL_LINEAR_DISTANCE", AL_LINEAR_DISTANCE},
      {"AL_LINEAR_DISTANCE_CLAMPED", AL_LINEAR_DISTANCE_CLAMPED},
      {"AL_EXPONENT_DISTANCE", AL_EXPONENT_DISTANCE},
      {"AL_EXPONENT_DISTANCE_CLAMPED", AL_EXPONENT_DISTANCE_CLAMPED},
      {"AL_DIRECT_FILTER", AL_DIRECT_FILTER},
      {"AL_AUXILIARY_SEND_FILTER", AL_AUXILIARY_SEND_FILTER},
      {"AL_AIR_ABSORPTION_FACTOR", AL_AIR_ABSORPTION_FACTOR},
      {"AL_ROOM_ROLLOFF_FACTOR", AL_ROOM_ROLLOFF_FACTOR},
      {"AL_CONE_OUTER_GAINHF", AL_CONE_OUTER_GAINHF},
      {"AL_DIRECT_FILTER_GAINHF_AUTO", AL_DIRECT_FILTER_GAINHF_AUTO},
      {"AL_AUXILIARY_SEND_FILTER_GAIN_AUTO", AL_AUXILIARY_SEND_FILTER_GAIN_AUTO},
      {"AL_AUXILIARY_SEND_FILTER_GAINHF_AUTO", AL_AUXILIARY_SEND_FILTER_GAINHF_AUTO},
      {"AL_METERS_PER_UNIT", AL_METERS_PER_UNIT},
      {"AL_EFFECT_NULL", AL_EFFECT_NULL},
      {"AL_EFFECT_REVERB", AL_EFFECT_REVERB},
      {"AL_EFFECT_EAXREVERB", AL_EFFECT_EAXREVERB},
      {"AL_EFFECT_CHORUS", AL_EFFECT_CHORUS},
      {"AL_EFFECT_DISTORTION", AL_EFFECT_DISTORTION},
      {"AL_EFFECT_ECHO", AL_EFFECT_ECHO},
      {"AL_EFFECT_FLANGER", AL_EFFECT_FLANGER},
      {"AL_EFFECT_RING_MODULATOR", AL_EFFECT_RING_MODULATOR},
      {"AL_EFFECT_AUTOWAH", AL_EFFECT_AUTOWAH},
      {"AL_EFFECT_COMPRESSOR", AL_EFFECT_COMPRESSOR},
      {"AL_EFFECT_EQUALIZER", AL_EFFECT_EQUALIZER},
      {"AL_EFFECT_FREQUENCY_SHIFTER", AL_EFFECT_FREQUENCY_SHIFTER},
      {"AL_EFFECT_VOCAL_MORPHER", AL_EFFECT_VOCAL_MORPHER},
      {"AL_EFFECT_PITCH_SHIFTER", AL_EFFECT_PITCH_SHIFTER},
      {"AL_EFFECT_DEDICATED_LOW_FREQUENCY_EFFECT", AL_EFFECT_DEDICATED_LOW_FREQUENCY_EFFECT},
      {"AL_EFFECT_DEDICATED_DIALOGUE", AL_EFFECT_DEDICATED_DIALOGUE},
      {"AL_EFFECT_TYPE", AL_EFFECT_TYPE},
      {"AL_DIRECT_CHANNELS_SOFT", AL_DIRECT_CHANNELS_SOFT},
      {"AL_SOURCE_SPATIALIZE_SOFT", AL_SOURCE_SPATIALIZE_SOFT},
      {"AL_AUTO_SOFT", AL_AUTO_SOFT},
      {"AL_NUM_RESAMPLERS_SOFT", AL_NUM_RESAMPLERS_SOFT},
      {"AL_DEFAULT_RESAMPLER_SOFT", AL_DEFAULT_RESAMPLER_SOFT},
      {"AL_SOURCE_RESAMPLER_SOFT", AL_SOURCE_RESAMPLER_SOFT},
      {"AL_RESAMPLER_NAME_SOFT", AL_RESAMPLER_NAME_SOFT},
      {"AL_LOOP_POINTS_SOFT", AL_LOOP_POINTS_SOFT},
      {"AL_UNPACK_BLOCK_ALIGNMENT_SOFT", AL_UNPACK_BLOCK_ALIGNMENT_SOFT},
      {"AL_PACK_BLOCK_ALIGNMENT_SOFT", AL_PACK_BLOCK_ALIGNMENT_SOFT},
      {"AL_SAMPLE_OFFSET_LATENCY_SOFT", AL_SAMPLE_OFFSET_LATENCY_SOFT},
      {"AL_SEC_OFFSET_LATENCY_SOFT", AL_SEC_OFFSET_LATENCY_SOFT},
      {"AL_BYTE_LENGTH_SOFT", AL_BYTE_LENGTH_SOFT},
      {"AL_SAMPLE_LENGTH_SOFT", AL_SAMPLE_LENGTH_SOFT},
      {"AL_SEC_LENGTH_SOFT", AL_SEC_LENGTH_SOFT},
      {"AL_SOURCE_DISTANCE_MODEL", AL_SOURCE_DISTANCE_MODEL},
      {"AL_FORMAT_MONO_IMA4", AL_FORMAT_MONO_IMA4},
      {"AL_FORMAT_STEREO_IMA4", AL_FORMAT_STEREO_IMA4},
      {"AL_FORMAT_MONO_MSADPCM_SOFT", AL_FORMAT_MONO_MSADPCM_SOFT},
      {"AL_FORMAT_STEREO_MSADPCM_SOFT", AL_FORMAT_STEREO_MSADPCM_SOFT},
      {"AL_FILTER_NULL", AL_FILTER_NULL},
      {"AL_FILTER_LOWPASS", AL_FILTER_LOWPASS},
      {"AL_FILTER_HIGHPASS", AL_FILTER_HIGHPASS},
      {"AL_FILTER_BANDPASS", AL_FILTER_BANDPASS},
      {"AL_FILTER_TYPE", AL_FILTER_TYPE},
      {"AL_LOWPASS_GAIN", AL_LOWPASS_GAIN},
      {"AL_LOWPASS_GAINHF", AL_LOWPASS_GAINHF},
      {"AL_HIGHPASS_GAIN", AL_HIGHPASS_GAIN},
      {"AL_HIGHPASS_GAINLF", AL_HIGHPASS_GAINLF},
      {"AL_BANDPASS_GAIN", AL_BANDPASS_GAIN},
      {"AL_BANDPASS_GAINLF", AL_BANDPASS_GAINLF},
      {"AL_BANDPASS_GAINHF", AL_BANDPASS_GAINHF},
      {"AL_REVERB_DENSITY", AL_REVERB_DENSITY},
      {"AL_REVERB_DIFFUSION", AL_REVERB_DIFFUSION},
      {"AL_REVERB_GAIN", AL_REVERB_GAIN},
      {"AL_REVERB_GAINHF", AL_REVERB_GAINHF},
      {"AL_REVERB_DECAY_TIME", AL_REVERB_DECAY_TIME},
      {"AL_REVERB_DECAY_HFRATIO", AL_REVERB_DECAY_HFRATIO},
      {"AL_REVERB_REFLECTIONS_GAIN", AL_REVERB_REFLECTIONS_GAIN},
      {"AL_REVERB_REFLECTIONS_DELAY", AL_REVERB_REFLECTIONS_DELAY},
      {"AL_REVERB_LATE_REVERB_GAIN", AL_REVERB_LATE_REVERB_GAIN},
      {"AL_REVERB_LATE_REVERB_DELAY", AL_REVERB_LATE_REVERB_DELAY},
      {"AL_REVERB_AIR_ABSORPTION_GAINHF", AL_REVERB_AIR_ABSORPTION_GAINHF},
      {"AL_REVERB_ROOM_ROLLOFF_FACTOR", AL_REVERB_ROOM_ROLLOFF_FACTOR},
      {"AL_REVERB_DECAY_HFLIMIT", AL_REVERB_DECAY_HFLIMIT},
      {"AL_EAXREVERB_DENSITY", AL_EAXREVERB_DENSITY},
      {"AL_EAXREVERB_DIFFUSION", AL_EAXREVERB_DIFFUSION},
      {"AL_EAXREVERB_GAIN", AL_EAXREVERB_GAIN},
      {"AL_EAXREVERB_GAINHF", AL_EAXREVERB_GAINHF},
      {"AL_EAXREVERB_GAINLF", AL_EAXREVERB_GAINLF},
      {"AL_EAXREVERB_DECAY_TIME", AL_EAXREVERB_DECAY_TIME},
      {"AL_EAXREVERB_DECAY_HFRATIO", AL_EAXREVERB_DECAY_HFRATIO},
      {"AL_EAXREVERB_DECAY_LFRATIO", AL_EAXREVERB_DECAY_LFRATIO},
      {"AL_EAXREVERB_REFLECTIONS_GAIN", AL_EAXREVERB_REFLECTIONS_GAIN},
      {"AL_EAXREVERB_REFLECTIONS_DELAY", AL_EAXREVERB_REFLECTIONS_DELAY},
      {"AL_EAXREVERB_REFLECTIONS_PAN", AL_EAXREVERB_REFLECTIONS_PAN},
      {"AL_EAXREVERB_LATE_REVERB_GAIN", AL_EAXREVERB_LATE_REVERB_GAIN},
      {"AL_EAXREVERB_LATE_REVERB_DELAY", AL_EAXREVERB_LATE_REVERB_DELAY},
      {"AL_EAXREVERB_LATE_REVERB_PAN", AL_EAXREVERB_LATE_REVERB_PAN},
      {"AL_EAXREVERB_ECHO_TIME", AL_EAXREVERB_ECHO_TIME},
      {"AL_EAXREVERB_ECHO_DEPTH", AL_EAXREVERB_ECHO_DEPTH},
      {"AL_EAXREVERB_MODULATION_TIME", AL_EAXREVERB_MODULATION_TIME},
      {"AL_EAXREVERB_MODULATION_DEPTH", AL_EAXREVERB_MODULATION_DEPTH},
      {"AL_EAXREVERB_AIR_ABSORPTION_GAINHF", AL_EAXREVERB_AIR_ABSORPTION_GAINHF},
      {"AL_EAXREVERB_HFREFERENCE", AL_EAXREVERB_HFREFERENCE},
      {"AL_EAXREVERB_LFREFERENCE", AL_EAXREVERB_LFREFERENCE},
      {"AL_EAXREVERB_ROOM_ROLLOFF_FACTOR", AL_EAXREVERB_ROOM_ROLLOFF_FACTOR},
      {"AL_EAXREVERB_DECAY_HFLIMIT", AL_EAXREVERB_DECAY_HFLIMIT},
      {"AL_CHORUS_WAVEFORM", AL_CHORUS_WAVEFORM},
      {"AL_CHORUS_PHASE", AL_CHORUS_PHASE},
      {"AL_CHORUS_RATE", AL_CHORUS_RATE},
      {"AL_CHORUS_DEPTH", AL_CHORUS_DEPTH},
      {"AL_CHORUS_FEEDBACK", AL_CHORUS_FEEDBACK},
      {"AL_CHORUS_DELAY", AL_CHORUS_DELAY},
      {"AL_DISTORTION_EDGE", AL_DISTORTION_EDGE},
      {"AL_DISTORTION_GAIN", AL_DISTORTION_GAIN},
      {"AL_DISTORTION_LOWPASS_CUTOFF", AL_DISTORTION_LOWPASS_CUTOFF},
      {"AL_DISTORTION_EQCENTER", AL_DISTORTION_EQCENTER},
      {"AL_DISTORTION_EQBANDWIDTH", AL_DISTORTION_EQBANDWIDTH},
      {"AL_ECHO_DELAY", AL_ECHO_DELAY},
      {"AL_ECHO_LRDELAY", AL_ECHO_LRDELAY},
      {"AL_ECHO_DAMPING", AL_ECHO_DAMPING},
      {"AL_ECHO_FEEDBACK", AL_ECHO_FEEDBACK},
      {"AL_ECHO_SPREAD", AL_ECHO_SPREAD},
      {"AL_FLANGER_WAVEFORM", AL_FLANGER_WAVEFORM},
      {"AL_FLANGER_PHASE", AL_FLANGER_PHASE},
      {"AL_FLANGER_RATE", AL_FLANGER_RATE},
      {"AL_FLANGER_DEPTH", AL_FLANGER_DEPTH},
      {"AL_FLANGER_FEEDBACK", AL_FLANGER_FEEDBACK},
      {"AL_FLANGER_DELAY", AL_FLANGER_DELAY},
      {"AL_RING_MODULATOR_FREQUENCY", AL_RING_MODULATOR_FREQUENCY},
      {"AL_RING_MODULATOR_HIGHPASS_CUTOFF", AL_RING_MODULATOR_HIGHPASS_CUTOFF},
      {"AL_RING_MODULATOR_WAVEFORM", AL_RING_MODULATOR_WAVEFORM},
      {"AL_AUTOWAH_ATTACK_TIME", AL_AUTOWAH_ATTACK_TIME},
      {"AL_AUTOWAH_RELEASE_TIME", AL_AUTOWAH_RELEASE_TIME},
      {"AL_AUTOWAH_RESONANCE", AL_AUTOWAH_RESONANCE},
      {"AL_AUTOWAH_PEAK_GAIN", AL_AUTOWAH_PEAK_GAIN},
      {"AL_COMPRESSOR_ONOFF", AL_COMPRESSOR_ONOFF},
      {"AL_EQUALIZER_LOW_GAIN", AL_EQUALIZER_LOW_GAIN},
      {"AL_EQUALIZER_LOW_CUTOFF", AL_EQUALIZER_LOW_CUTOFF},
      {"AL_EQUALIZER_MID1_GAIN", AL_EQUALIZER_MID1_GAIN},
      {"AL_EQUALIZER_MID1_CENTER", AL_EQUALIZER_MID1_CENTER},
      {"AL_EQUALIZER_MID1_WIDTH", AL_EQUALIZER_MID1_WIDTH},
      {"AL_EQUALIZER_MID2_GAIN", AL_EQUALIZER_MID2_GAIN},
      {"AL_EQUALIZER_MID2_CENTER", AL_EQUALIZER_MID2_CENTER},
      {"AL_EQUALIZER_MID2_WIDTH", AL_EQUALIZER_MID2_WIDTH},
      {"AL_EQUALIZER_HIGH_GAIN", AL_EQUALIZER_HIGH_GAIN},
      {"AL_EQUALIZER_HIGH_CUTOFF", AL_EQUALIZER_HIGH_CUTOFF},
      {"AL_FREQUENCY_SHIFTER_FREQUENCY", AL_FREQUENCY_SHIFTER_FREQUENCY},
      {"AL_FREQUENCY_SHIFTER_LEFT_DIRECTION", AL_FREQUENCY_SHIFTER_LEFT_DIRECTION},
      {"AL_FREQUENCY_SHIFTER_RIGHT_DIRECTION", AL_FREQUENCY_SHIFTER_RIGHT_DIRECTION},
      {"AL_VOCAL_MORPHER_PHONEMEA", AL_VOCAL_MORPHER_PHONEMEA},
      {"AL_VOCAL_MORPHER_PHONEMEA_COARSE_TUNING", AL_VOCAL_MORPHER_PHONEMEA_COARSE_TUNING},
      {"AL_VOCAL_MORPHER_PHONEMEB", AL_VOCAL_MORPHER_PHONEMEB},
      {"AL_VOCAL_MORPHER_PHONEMEB_COARSE_TUNING", AL_VOCAL_MORPHER_PHONEMEB_COARSE_TUNING},
      {"AL_VOCAL_MORPHER_WAVEFORM", AL_VOCAL_MORPHER_WAVEFORM},
      {"AL_VOCAL_MORPHER_RATE", AL_VOCAL_MORPHER_RATE},
      {"AL_PITCH_SHIFTER_COARSE_TUNE", AL_PITCH_SHIFTER_COARSE_TUNE},
      {"AL_PITCH_SHIFTER_FINE_TUNE", AL_PITCH_SHIFTER_FINE_TUNE},
      {"AL_DEDICATED_GAIN", AL_DEDICATED_GAIN},
      {"AL_EFFECTSLOT_NULL", AL_EFFECTSLOT_NULL},
      {"AL_EFFECTSLOT_EFFECT", AL_EFFECTSLOT_EFFECT},
      {"AL_EFFECTSLOT_GAIN", AL_EFFECTSLOT_GAIN},
      {"AL_EFFECTSLOT_AUXILIARY_SEND_AUTO", AL_EFFECTSLOT_AUXILIARY_SEND_AUTO},
  };
  for (const auto& e : kEnums) {
    if (std::strcmp(ename, e.name) == 0) {
      return e.val;
    }
  }
  return 0;
}

static bool gSourceDistanceModelEnabled = false;

void __cdecl alEnable(ALenum capability) {
  OalScopedLock lock;
  if (capability == AL_SOURCE_DISTANCE_MODEL) {
    gSourceDistanceModelEnabled = true;
    return;
  }
  setAlError(AL_INVALID_ENUM);
}
void __cdecl alDisable(ALenum capability) {
  OalScopedLock lock;
  if (capability == AL_SOURCE_DISTANCE_MODEL) {
    gSourceDistanceModelEnabled = false;
    return;
  }
  setAlError(AL_INVALID_ENUM);
}
ALboolean __cdecl alIsEnabled(ALenum capability) {
  OalScopedLock lock;
  if (capability == AL_SOURCE_DISTANCE_MODEL) {
    return gSourceDistanceModelEnabled ? AL_TRUE : AL_FALSE;
  }
  setAlError(AL_INVALID_ENUM);
  return AL_FALSE;
}
ALboolean __cdecl alGetBoolean(ALenum param) {
  OalScopedLock lock;
  switch (param) {
    case AL_DOPPLER_FACTOR: return gDopplerFactor != 0.0f ? AL_TRUE : AL_FALSE;
    case AL_DOPPLER_VELOCITY: return gDopplerVelocity != 0.0f ? AL_TRUE : AL_FALSE;
    case AL_SPEED_OF_SOUND: return gSpeedOfSound != 0.0f ? AL_TRUE : AL_FALSE;
    case AL_DISTANCE_MODEL: return gDistanceModel != AL_NONE ? AL_TRUE : AL_FALSE;
    default:
      setAlError(AL_INVALID_ENUM);
      return AL_FALSE;
  }
}
ALint __cdecl alGetInteger(ALenum param) {
  OalScopedLock lock;
  switch (param) {
    case AL_DISTANCE_MODEL: return gDistanceModel;
    case AL_DOPPLER_FACTOR: return static_cast<ALint>(gDopplerFactor);
    case AL_DOPPLER_VELOCITY: return static_cast<ALint>(gDopplerVelocity);
    case AL_SPEED_OF_SOUND: return static_cast<ALint>(gSpeedOfSound);
    case AL_NUM_RESAMPLERS_SOFT: return 3;
    case AL_DEFAULT_RESAMPLER_SOFT: {
      const DxcaRuntimeConfig* cfg = winedxca_get_config();
      return cfg ? static_cast<ALint>(std::min<uint32_t>(cfg->resamplerMode, 2u)) : 0;
    }
    default:
      setAlError(AL_INVALID_ENUM);
      return 0;
  }
}

const ALchar* __cdecl alGetStringiSOFT(ALenum pname, ALsizei index) {
  if (pname != AL_RESAMPLER_NAME_SOFT) {
    setAlError(AL_INVALID_ENUM);
    return nullptr;
  }
  static const char* const kResamplerNames[3] = {"Linear", "Cubic", "Sinc (4-point)"};
  if (index < 0 || index >= 3) {
    setAlError(AL_INVALID_VALUE);
    return nullptr;
  }
  return kResamplerNames[index];
}

const ALCchar* __cdecl alcGetStringiSOFT(ALCdevice* device, ALCenum paramName, ALCsizei index) {
  OalScopedLock oalLock;
  if (!isOutputDeviceOpen(device)) {
    setAlcError(device, ALC_INVALID_DEVICE);
    return nullptr;
  }
  if (paramName != ALC_HRTF_SPECIFIER_SOFT) {
    setAlcError(device, ALC_INVALID_ENUM);
    return nullptr;
  }
  if (index != 0) {
    setAlcError(device, ALC_INVALID_VALUE);
    return nullptr;
  }
  return "dxca Built-in Head-Shadow HRTF";
}

ALCboolean __cdecl alcResetDeviceSOFT(ALCdevice* device, const ALCint* attrList) {
  (void)attrList;
  OalScopedLock oalLock;
  if (!isOutputDeviceOpen(device)) {
    setAlcError(device, ALC_INVALID_DEVICE);
    return ALC_FALSE;
  }
  return ALC_TRUE;
}

void __cdecl alcDevicePauseSOFT(ALCdevice* device) {
  OalScopedLock oalLock;
  if (!isOutputDeviceOpen(device)) {
    setAlcError(device, ALC_INVALID_DEVICE);
    return;
  }
  const auto tr = dxca::openal::stepDevicePause(device->paused, true);
  device->paused = tr.nextPaused;
  if (!tr.shouldTransition) {
    return;
  }
  device->pausedOnSuspend.fill(false);
  for (ALuint i = kOpenAlVoiceBase; i < kOpenAlVoiceBase + DXCA_OPENAL_VOICE_COUNT; ++i) {
    if (gSources[i].allocated && querySourceStateLocked(i, gSources[i]) == AL_PLAYING) {
      device->pausedOnSuspend[i] = true;
      gSources[i].expectedState = AL_PAUSED;
      if (device == &gDevice) {
        uint32_t seq = 0u;
        winedxca_submit_packet(DXCA_CMD_VOICE_PAUSE, i, nullptr, 0u, 1, &seq);
        gSources[i].lastLifecycleSeq = seq;
      }
    }
  }
}

void __cdecl alcDeviceResumeSOFT(ALCdevice* device) {
  OalScopedLock oalLock;
  if (!isOutputDeviceOpen(device)) {
    setAlcError(device, ALC_INVALID_DEVICE);
    return;
  }
  const auto tr = dxca::openal::stepDevicePause(device->paused, false);
  device->paused = tr.nextPaused;
  if (!tr.shouldTransition) {
    return;
  }
  for (ALuint i = kOpenAlVoiceBase; i < kOpenAlVoiceBase + DXCA_OPENAL_VOICE_COUNT; ++i) {
    if (device->pausedOnSuspend[i] && gSources[i].allocated && gSources[i].expectedState == AL_PAUSED) {
      gSources[i].expectedState = AL_PLAYING;
      if (device == &gDevice) {
        uint32_t seq = 0u;
        winedxca_submit_packet(DXCA_CMD_VOICE_PLAY, i, nullptr, 0u, 1, &seq);
        gSources[i].lastLifecycleSeq = seq;
      }
    }
    device->pausedOnSuspend[i] = false;
  }
}

ALCboolean __cdecl alcIsRenderFormatSupportedSOFT(
    ALCdevice* device, ALCsizei freq, ALCenum channels, ALCenum type) {
  OalScopedLock oalLock;
  if (device != &gLoopbackDevice || !gLoopbackDevice.open) {
    setAlcError(device, ALC_INVALID_DEVICE);
    return ALC_FALSE;
  }
  return dxca::openal::validateLoopbackFormat(freq, static_cast<uint32_t>(channels),
                                              static_cast<uint32_t>(type))
             ? ALC_TRUE
             : ALC_FALSE;
}

ALCdevice* __cdecl alcLoopbackOpenDeviceSOFT(const ALCchar* deviceName) {
  OalScopedLock oalLock;
  const auto st = dxca::openal::stepDeviceOpen(gLoopbackDevice.open, true);
  if (st.callSessionOpen) {
    gLoopbackDevice = ALCdevice_struct{};
    gLoopbackDevice.open = st.nextOpen;
    gLoopbackDevice.isLoopback = true;
  }
  gLoopbackDevice.lastError = ALC_NO_ERROR;
  std::snprintf(gLoopbackDevice.name, sizeof(gLoopbackDevice.name), "%s",
                (deviceName && *deviceName) ? deviceName : "dxca Loopback");
  return &gLoopbackDevice;
}

void __cdecl alcRenderSamplesSOFT(ALCdevice* device, ALCvoid* buffer, ALCsizei samples) {
  OalScopedLock oalLock;
  if (!device || device != &gLoopbackDevice || !gLoopbackDevice.open) {
    setAlcError(device, ALC_INVALID_DEVICE);
    return;
  }
  if (!buffer || samples < 0) {
    setAlcError(device, ALC_INVALID_VALUE);
    return;
  }
  if (samples == 0) {
    return;
  }
  const uint32_t dstCh = loopbackChannelCount(gLoopbackDevice.loopbackChannels);
  if (!dxca::openal::validateLoopbackRenderArgs(static_cast<uint32_t>(samples), dstCh)) {
    setAlcError(device, ALC_INVALID_VALUE);
    return;
  }
  const double dstSr = static_cast<double>(std::max<uint32_t>(1u, gLoopbackDevice.loopbackFreq));
  std::vector<float> mix(static_cast<size_t>(samples) * dstCh, 0.0f);

  if (!gLoopbackDevice.paused) {
    for (ALuint sid = kOpenAlVoiceBase; sid < kOpenAlVoiceBase + DXCA_OPENAL_VOICE_COUNT; ++sid) {
      SourceMeta& s = gSources[sid];
      if (!s.allocated || s.expectedState != AL_PLAYING) {
        continue;
      }
      const ALuint bid = s.queueMode
                             ? (s.loopbackQueueIdx < s.fifoCount
                                    ? s.fifo[(s.fifoHead + s.loopbackQueueIdx) % kMaxSourceFifo]
                                    : 0u)
                             : s.staticBufferId;
      if (!dxca::openal::validateObjectId(bid, kOpenAlBufferBase, DXCA_OPENAL_BUFFER_COUNT) ||
          !gBuffers[bid].allocated) {
        continue;
      }
      const BufferMeta& buf = gBuffers[bid];
      if (buf.frameCount == 0u || buf.loopbackPcm.empty()) {
        s.expectedState = AL_STOPPED;
        continue;
      }
      // OpenAL 1.1: clamp source gain to [minGain, maxGain] BEFORE listener gain.
      const float gain = std::clamp(s.gain, s.minGain, s.maxGain) * gListener.gain;
      const float pan = std::clamp(s.pos[0], -1.0f, 1.0f);
      const float panL = dstCh >= 2u ? std::sqrt(std::max(0.0f, 0.5f * (1.0f - pan))) : 1.0f;
      const float panR = dstCh >= 2u ? std::sqrt(std::max(0.0f, 0.5f * (1.0f + pan))) : 1.0f;

      for (ALCsizei f = 0; f < samples; ++f) {
        ALuint curBid = 0u;
        const BufferMeta* curBufPtr = nullptr;
        uint32_t curLoopStart = 0u;
        uint32_t curLoopEnd = 0u;
        uint32_t curLoopSpan = 0u;
        double curStep = 1.0;
        bool sourceStopped = false;
        uint32_t queueHops = 0u;
        while (true) {
          curBid = s.queueMode
                       ? (s.loopbackQueueIdx < s.fifoCount
                              ? s.fifo[(s.fifoHead + s.loopbackQueueIdx) % kMaxSourceFifo]
                              : 0u)
                       : s.staticBufferId;
          if (!dxca::openal::validateObjectId(curBid, kOpenAlBufferBase,
                                              DXCA_OPENAL_BUFFER_COUNT) ||
              !gBuffers[curBid].allocated) {
            s.expectedState = AL_STOPPED;
            s.loopbackFramePos = 0.0;
            sourceStopped = true;
            break;
          }
          curBufPtr = &gBuffers[curBid];
          if (curBufPtr->frameCount == 0u || curBufPtr->loopbackPcm.empty()) {
            s.expectedState = AL_STOPPED;
            s.loopbackFramePos = 0.0;
            sourceStopped = true;
            break;
          }
          const auto lspan = dxca::openal::resolveLoopbackLoopSpan(
              s.queueMode, static_cast<uint32_t>(std::max<ALint>(0, curBufPtr->loopStart)),
              static_cast<uint32_t>(std::max<ALint>(0, curBufPtr->loopEnd)),
              curBufPtr->frameCount);
          curLoopStart = static_cast<uint32_t>(lspan.startPos);
          curLoopEnd = static_cast<uint32_t>(lspan.endPos);
          curLoopSpan = static_cast<uint32_t>(lspan.span);
          const double rawStep =
              static_cast<double>(s.pitch) * (static_cast<double>(curBufPtr->sampleRate) / dstSr);
          curStep = std::clamp(std::isfinite(rawStep) ? rawStep : 1.0, 0.01, 100000.0);
          if (s.loopbackFramePos >= static_cast<double>(curBufPtr->frameCount)) {
            if (s.queueMode && s.fifoCount > 0u) {
              s.loopbackFramePos -= static_cast<double>(curBufPtr->frameCount);
              const auto adv = dxca::openal::stepLoopback(s.fifoCount, s.loopbackQueueIdx, 0u,
                                                          false, 2u, 0u);
              s.loopbackQueueIdx = static_cast<uint32_t>(adv.queueIdx);
              if (s.loopbackQueueIdx >= s.fifoCount) {
                if (s.looping != 0u) {
                  s.loopbackQueueIdx = 0u;
                } else {
                  s.expectedState = AL_STOPPED;
                  s.loopbackFramePos = 0.0;
                  sourceStopped = true;
                  break;
                }
              }
              if (++queueHops > s.fifoCount + 1u) {
                s.loopbackFramePos = 0.0;
                break;
              }
              continue;
            } else if (s.looping != 0u && curLoopSpan > 0u) {
              const uint64_t posM = static_cast<uint64_t>(
                  std::clamp(s.loopbackFramePos * 1000.0, 0.0, 1.0e15));
              const auto adv = dxca::openal::stepLoopbackAdvance(
                  posM, 0u, static_cast<uint64_t>(curLoopStart) * 1000ull,
                  static_cast<uint64_t>(curLoopEnd) * 1000ull, true);
              s.loopbackFramePos = static_cast<double>(adv.nextPosMilli) * 0.001;
              break;
            } else {
              s.expectedState = AL_STOPPED;
              s.loopbackFramePos = 0.0;
              sourceStopped = true;
              break;
            }
          }
          break;
        }
        if (sourceStopped || !curBufPtr) {
          break;
        }
        const BufferMeta& curBuf = *curBufPtr;
        const uint32_t curSrcCh = std::min<uint32_t>(std::max<uint32_t>(1u, curBuf.channels), 2u);
        const uint32_t clampedFp =
            (s.loopbackFramePos <= 0.0)
                ? 0u
                : static_cast<uint32_t>(
                      std::min<double>(s.loopbackFramePos, static_cast<double>(curBuf.frameCount)));
        const auto rp = dxca::openal::stepLoopbackReadIndices(clampedFp, curBuf.frameCount);
        const uint32_t idx0 = static_cast<uint32_t>(rp.idx0);
        const uint32_t idx1 = static_cast<uint32_t>(rp.idx1);
        const float frac =
            std::clamp(static_cast<float>(s.loopbackFramePos - static_cast<double>(idx0)), 0.0f, 1.0f);
        const float* p0 = curBuf.loopbackPcm.data() + static_cast<size_t>(idx0) * curSrcCh;
        const float* p1 = curBuf.loopbackPcm.data() + static_cast<size_t>(idx1) * curSrcCh;
        const float sampL = p0[0] + (p1[0] - p0[0]) * frac;
        const float sampR = (curSrcCh > 1u) ? (p0[1] + (p1[1] - p0[1]) * frac) : sampL;
        if (dstCh == 1u) {
          mix[static_cast<size_t>(f)] += 0.5f * (sampL + sampR) * gain;
        } else {
          mix[static_cast<size_t>(f) * dstCh + 0u] += sampL * gain * panL;
          mix[static_cast<size_t>(f) * dstCh + 1u] += sampR * gain * panR;
        }
        if (!s.queueMode && curLoopSpan > 0u) {
          const uint64_t posM = static_cast<uint64_t>(
              std::clamp(s.loopbackFramePos * 1000.0, 0.0, 1.0e15));
          const uint64_t stepM = static_cast<uint64_t>(std::llround(curStep * 1000.0));
          const auto adv = dxca::openal::stepLoopbackAdvance(
              posM, stepM, static_cast<uint64_t>(curLoopStart) * 1000ull,
              static_cast<uint64_t>(curLoopEnd) * 1000ull, s.looping != 0u);
          s.loopbackFramePos = static_cast<double>(adv.nextPosMilli) * 0.001;
          if (adv.reachedEnd) {
            s.expectedState = AL_STOPPED;
            s.loopbackFramePos = 0.0;
            break;
          }
        } else {
          s.loopbackFramePos += curStep;
        }
      }
    }
  }

  const size_t total = mix.size();
  switch (gLoopbackDevice.loopbackType) {
    case ALC_FLOAT_SOFT:
      std::memcpy(buffer, mix.data(), total * sizeof(float));
      break;
    case ALC_SHORT_SOFT: {
      auto* out = static_cast<int16_t*>(buffer);
      for (size_t i = 0; i < total; ++i) {
        const long v = std::lround(std::clamp(mix[i], -1.0f, 1.0f) * 32767.0f);
        out[i] = static_cast<int16_t>(std::clamp(v, -32768l, 32767l));
      }
      break;
    }
    case ALC_UNSIGNED_SHORT_SOFT: {
      auto* out = static_cast<uint16_t*>(buffer);
      for (size_t i = 0; i < total; ++i) {
        const long v = std::lround(std::clamp(mix[i], -1.0f, 1.0f) * 32767.0f) + 32768l;
        out[i] = static_cast<uint16_t>(std::clamp(v, 0l, 65535l));
      }
      break;
    }
    case ALC_BYTE_SOFT: {
      auto* out = static_cast<int8_t*>(buffer);
      for (size_t i = 0; i < total; ++i) {
        const long v = std::lround(std::clamp(mix[i], -1.0f, 1.0f) * 127.0f);
        out[i] = static_cast<int8_t>(std::clamp(v, -128l, 127l));
      }
      break;
    }
    case ALC_UNSIGNED_BYTE_SOFT: {
      auto* out = static_cast<uint8_t*>(buffer);
      for (size_t i = 0; i < total; ++i) {
        const long v = std::lround(std::clamp(mix[i], -1.0f, 1.0f) * 127.0f) + 128l;
        out[i] = static_cast<uint8_t>(std::clamp(v, 0l, 255l));
      }
      break;
    }
    case ALC_INT_SOFT: {
      auto* out = static_cast<int32_t*>(buffer);
      for (size_t i = 0; i < total; ++i) {
        const double v = static_cast<double>(std::clamp(mix[i], -1.0f, 1.0f)) * 2147483647.0;
        out[i] = static_cast<int32_t>(std::llround(v));
      }
      break;
    }
    case ALC_UNSIGNED_INT_SOFT: {
      auto* out = static_cast<uint32_t*>(buffer);
      for (size_t i = 0; i < total; ++i) {
        const double v =
            static_cast<double>(std::clamp(mix[i], -1.0f, 1.0f)) * 2147483647.0 + 2147483648.0;
        out[i] = static_cast<uint32_t>(std::clamp(std::llround(v), 0ll, 4294967295ll));
      }
      break;
    }
    default:
      setAlcError(device, ALC_INVALID_VALUE);
      break;
  }
}
ALfloat __cdecl alGetFloat(ALenum param) {
  OalScopedLock lock;
  if (param == AL_DOPPLER_FACTOR) return gDopplerFactor;
  if (param == AL_DOPPLER_VELOCITY) return gDopplerVelocity;
  if (param == AL_SPEED_OF_SOUND) return gSpeedOfSound;
  setAlError(AL_INVALID_ENUM);
  return 0.0f;
}
ALdouble __cdecl alGetDouble(ALenum param) {
  return static_cast<ALdouble>(alGetFloat(param));
}
void __cdecl alGetBooleanv(ALenum param, ALboolean* values) {
  if (!values) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  OalScopedLock lock;
  switch (param) {
    case AL_DOPPLER_FACTOR: *values = gDopplerFactor != 0.0f ? AL_TRUE : AL_FALSE; break;
    case AL_DOPPLER_VELOCITY: *values = gDopplerVelocity != 0.0f ? AL_TRUE : AL_FALSE; break;
    case AL_SPEED_OF_SOUND: *values = gSpeedOfSound != 0.0f ? AL_TRUE : AL_FALSE; break;
    case AL_DISTANCE_MODEL: *values = gDistanceModel != AL_NONE ? AL_TRUE : AL_FALSE; break;
    default: setAlError(AL_INVALID_ENUM); break;
  }
}
void __cdecl alGetIntegerv(ALenum param, ALint* values) {
  if (!values) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  OalScopedLock lock;
  switch (param) {
    case AL_DISTANCE_MODEL: *values = gDistanceModel; break;
    case AL_DOPPLER_FACTOR: *values = static_cast<ALint>(gDopplerFactor); break;
    case AL_DOPPLER_VELOCITY: *values = static_cast<ALint>(gDopplerVelocity); break;
    case AL_SPEED_OF_SOUND: *values = static_cast<ALint>(gSpeedOfSound); break;
    case AL_NUM_RESAMPLERS_SOFT: *values = 3; break;
    case AL_DEFAULT_RESAMPLER_SOFT: {
      const DxcaRuntimeConfig* cfg = winedxca_get_config();
      *values = cfg ? static_cast<ALint>(std::min<uint32_t>(cfg->resamplerMode, 2u)) : 0;
      break;
    }
    default: setAlError(AL_INVALID_ENUM); break;
  }
}
void __cdecl alGetFloatv(ALenum param, ALfloat* values) {
  if (!values) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  OalScopedLock lock;
  if (param == AL_DOPPLER_FACTOR) *values = gDopplerFactor;
  else if (param == AL_DOPPLER_VELOCITY) *values = gDopplerVelocity;
  else if (param == AL_SPEED_OF_SOUND) *values = gSpeedOfSound;
  else setAlError(AL_INVALID_ENUM);
}
void __cdecl alGetDoublev(ALenum param, ALdouble* values) {
  if (!values) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  OalScopedLock lock;
  if (param == AL_DOPPLER_FACTOR) *values = static_cast<ALdouble>(gDopplerFactor);
  else if (param == AL_DOPPLER_VELOCITY) *values = static_cast<ALdouble>(gDopplerVelocity);
  else if (param == AL_SPEED_OF_SOUND) *values = static_cast<ALdouble>(gSpeedOfSound);
  else setAlError(AL_INVALID_ENUM);
}

void __cdecl alDistanceModel(ALenum distanceModel) {
  bool valid = false;
  (void)mapDistanceModel(distanceModel, &valid);
  if (!valid) {
    setAlError(AL_INVALID_ENUM);
    return;
  }
  OalScopedLock oalLock;
  if (gDistanceModel != distanceModel) {
    gDistanceModel = distanceModel;
    pushGlobalModelLocked();
  }
}

void __cdecl alDopplerFactor(ALfloat value) {
  if (!dxca::openal::validateListenerFloat(0u, value)) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  OalScopedLock oalLock;
  if (gDopplerFactor != value) {
    gDopplerFactor = value;
    pushGlobalModelLocked();
  }
}

void __cdecl alDopplerVelocity(ALfloat value) {
  if (!dxca::openal::validateListenerFloat(1u, value)) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  OalScopedLock oalLock;
  if (gDopplerVelocity != value) {
    gDopplerVelocity = value;
    pushGlobalModelLocked();
  }
}

void __cdecl alSpeedOfSound(ALfloat value) {
  if (!dxca::openal::validateListenerFloat(1u, value)) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  OalScopedLock oalLock;
  if (gSpeedOfSound != value) {
    gSpeedOfSound = value;
    pushGlobalModelLocked();
  }
}

void __cdecl alListenerf(ALenum param, ALfloat value) {
  OalScopedLock oalLock;
  if (param == AL_GAIN) {
    if (!dxca::openal::validateListenerFloat(0u, value)) {
      setAlError(AL_INVALID_VALUE);
    } else if (gListener.gain == value) {
      winedxca_inc_coalesced();
    } else {
      gListener.gain = value;
      pushListenerState();
    }
  } else if (param == AL_METERS_PER_UNIT) {
    if (!dxca::openal::validateListenerFloat(1u, value)) {
      setAlError(AL_INVALID_VALUE);
    } else {
      gListener.metersPerUnit = value;
    }
  } else {
    setAlError(AL_INVALID_ENUM);
  }
}

void __cdecl alListener3f(ALenum param, ALfloat v1, ALfloat v2, ALfloat v3) {
  OalScopedLock oalLock;
  float* target = nullptr;
  if (param == AL_POSITION) {
    target = gListener.pos;
  } else if (param == AL_VELOCITY) {
    target = gListener.vel;
  }
  if (!target) {
    setAlError(AL_INVALID_ENUM);
    return;
  }
  if (!std::isfinite(v1) || !std::isfinite(v2) || !std::isfinite(v3)) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  if (target[0] == v1 && target[1] == v2 && target[2] == v3) {
    winedxca_inc_coalesced();
  } else {
    target[0] = v1;
    target[1] = v2;
    target[2] = v3;
    pushListenerState();
  }
}

void __cdecl alListenerfv(ALenum param, const ALfloat* values) {
  if (!values) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  if (param == AL_GAIN || param == AL_METERS_PER_UNIT) {
    alListenerf(param, values[0]);
    return;
  }
  if (param == AL_POSITION || param == AL_VELOCITY) {
    alListener3f(param, values[0], values[1], values[2]);
    return;
  }
  if (param == AL_ORIENTATION) {
    for (int k = 0; k < 6; ++k) {
      if (!std::isfinite(values[k])) {
        setAlError(AL_INVALID_VALUE);
        return;
      }
    }
    const double cx = static_cast<double>(values[1]) * values[5] -
                      static_cast<double>(values[2]) * values[4];
    const double cy = static_cast<double>(values[2]) * values[3] -
                      static_cast<double>(values[0]) * values[5];
    const double cz = static_cast<double>(values[0]) * values[4] -
                      static_cast<double>(values[1]) * values[3];
    const double crossNormSq = cx * cx + cy * cy + cz * cz;
    const uint64_t crossScaled =
        (std::isfinite(crossNormSq) && crossNormSq >= 0.0)
            ? static_cast<uint64_t>(std::min(crossNormSq * 1.0e12, 1.0e15))
            : 0u;
    if (!dxca::generated::frontend_math::validateDs3dOrientationNonCollinear(crossScaled)) {
      setAlError(AL_INVALID_VALUE);
      return;
    }
    OalScopedLock oalLock;
    if (std::memcmp(gListener.at, values, 12u) == 0 &&
        std::memcmp(gListener.up, values + 3, 12u) == 0) {
      winedxca_inc_coalesced();
    } else {
      std::memcpy(gListener.at, values, 12u);
      std::memcpy(gListener.up, values + 3, 12u);
      pushListenerState();
    }
    return;
  }
  setAlError(AL_INVALID_ENUM);
}

void __cdecl alListeneri(ALenum param, ALint value) {
  (void)param;
  (void)value;
  setAlError(AL_INVALID_ENUM);
}
void __cdecl alListener3i(ALenum param, ALint v1, ALint v2, ALint v3) {
  if (param == AL_POSITION || param == AL_VELOCITY) {
    alListener3f(param, static_cast<ALfloat>(v1), static_cast<ALfloat>(v2),
                 static_cast<ALfloat>(v3));
    return;
  }
  setAlError(AL_INVALID_ENUM);
}
void __cdecl alListeneriv(ALenum param, const ALint* values) {
  if (!values) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  if (param == AL_POSITION || param == AL_VELOCITY) {
    alListener3i(param, values[0], values[1], values[2]);
    return;
  }
  if (param == AL_ORIENTATION) {
    ALfloat f[6];
    for (int k = 0; k < 6; ++k) f[k] = static_cast<ALfloat>(values[k]);
    alListenerfv(AL_ORIENTATION, f);
    return;
  }
  setAlError(AL_INVALID_ENUM);
}

void __cdecl alGetListenerf(ALenum param, ALfloat* value) {
  if (!value) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  OalScopedLock oalLock;
  if (param == AL_GAIN) {
    *value = gListener.gain;
  } else if (param == AL_METERS_PER_UNIT) {
    *value = gListener.metersPerUnit;
  } else {
    setAlError(AL_INVALID_ENUM);
    return;
  }
}
void __cdecl alGetListener3f(ALenum param, ALfloat* v1, ALfloat* v2, ALfloat* v3) {
  if (!v1 || !v2 || !v3) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  OalScopedLock oalLock;
  const float* src =
      param == AL_POSITION ? gListener.pos : (param == AL_VELOCITY ? gListener.vel : nullptr);
  if (src) {
    *v1 = src[0];
    *v2 = src[1];
    *v3 = src[2];
  } else {
    setAlError(AL_INVALID_ENUM);
  }
}
void __cdecl alGetListenerfv(ALenum param, ALfloat* values) {
  if (!values) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  if (param == AL_ORIENTATION) {
    OalScopedLock oalLock;
    std::memcpy(values, gListener.at, 12u);
    std::memcpy(values + 3, gListener.up, 12u);
  } else if (param == AL_GAIN || param == AL_METERS_PER_UNIT) {
    alGetListenerf(param, values);
  } else if (param == AL_POSITION || param == AL_VELOCITY) {
    alGetListener3f(param, values, values + 1, values + 2);
  } else {
    setAlError(AL_INVALID_ENUM);
  }
}
void __cdecl alGetListeneri(ALenum param, ALint* value) {
  (void)param;
  if (!value) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  setAlError(AL_INVALID_ENUM);
}
void __cdecl alGetListener3i(ALenum param, ALint* v1, ALint* v2, ALint* v3) {
  if (!v1 || !v2 || !v3) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  OalScopedLock oalLock;
  const float* src =
      param == AL_POSITION ? gListener.pos : (param == AL_VELOCITY ? gListener.vel : nullptr);
  if (!src) {
    setAlError(AL_INVALID_ENUM);
    return;
  }
  *v1 = static_cast<ALint>(std::clamp(src[0], -2147483520.0f, 2147483520.0f));
  *v2 = static_cast<ALint>(std::clamp(src[1], -2147483520.0f, 2147483520.0f));
  *v3 = static_cast<ALint>(std::clamp(src[2], -2147483520.0f, 2147483520.0f));
}
void __cdecl alGetListeneriv(ALenum param, ALint* values) {
  if (!values) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  if (param == AL_POSITION || param == AL_VELOCITY) {
    alGetListener3i(param, values, values + 1, values + 2);
    return;
  }
  if (param == AL_ORIENTATION) {
    OalScopedLock oalLock;
    for (int k = 0; k < 3; ++k) {
      values[k] = static_cast<ALint>(std::clamp(gListener.at[k], -2147483520.0f, 2147483520.0f));
      values[k + 3] =
          static_cast<ALint>(std::clamp(gListener.up[k], -2147483520.0f, 2147483520.0f));
    }
    return;
  }
  setAlError(AL_INVALID_ENUM);
}

void __cdecl alGenBuffers(ALsizei n, ALuint* buffers) {
  OalScopedLock oalLock;
  ALsizei avail = 0;
  for (uint32_t i = kOpenAlBufferBase; i < kOpenAlBufferEnd && avail < n; ++i) {
    if (!gBuffers[i].allocated) ++avail;
  }
  const uint32_t gv = dxca::openal::validateGenCount(n, avail, buffers != nullptr);
  if (gv == 1u) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  if (gv == 2u) {
    setAlError(AL_OUT_OF_MEMORY);
    return;
  }
  ALsizei found = 0;
  for (uint32_t i = kOpenAlBufferBase; i < kOpenAlBufferEnd && found < n; ++i) {
    if (!gBuffers[i].allocated) {
      gBuffers[i] = BufferMeta{};
      gBuffers[i].allocated = true;
      buffers[found++] = i;
    }
  }
}

void __cdecl alDeleteBuffers(ALsizei n, const ALuint* buffers) {
  const uint32_t bv = dxca::openal::validateBatchCount(n, buffers != nullptr);
  if (bv == 2u) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  if (bv == 1u) {
    return;
  }
  OalScopedLock oalLock;
  for (ALsizei i = 0; i < n; ++i) {
    const ALuint bid = buffers[i];
    const bool inRange = dxca::openal::validateObjectId(bid, kOpenAlBufferBase, DXCA_OPENAL_BUFFER_COUNT);
    const uint32_t dv = dxca::openal::validateDeleteBuffer(
        bid, kOpenAlBufferBase, DXCA_OPENAL_BUFFER_COUNT,
        inRange ? gBuffers[bid].attachedCount : 0u,
        inRange ? gBuffers[bid].allocated : false);
    if (dv == 2u) {
      setAlError(AL_INVALID_NAME);
      return;
    }
    if (dv == 3u) {
      setAlError(AL_INVALID_OPERATION);
      return;
    }
    if (bid != 0u) {
      for (ALsizei j = 0; j < i; ++j) {
        if (buffers[j] == bid) {
          setAlError(AL_INVALID_NAME);
          return;
        }
      }
    }
  }
  for (ALsizei i = 0; i < n; ++i) {
    const ALuint bid = buffers[i];
    if (bid == 0u || !gBuffers[bid].allocated) {
      continue;
    }
    gBuffers[bid] = BufferMeta{};
    if (!isCurrentContextLoopback()) {
      DxcaCmdBufferDeletePayload del{bid, 0u};
      winedxca_submit_packet(DXCA_CMD_BUFFER_DELETE, 0u, &del, sizeof(del), 1, nullptr);
    }
  }
}

ALboolean __cdecl alIsBuffer(ALuint buffer) {
  OalScopedLock oalLock;
  return (dxca::openal::validateObjectId(buffer, kOpenAlBufferBase, DXCA_OPENAL_BUFFER_COUNT) &&
          gBuffers[buffer].allocated)
             ? AL_TRUE
             : AL_FALSE;
}

void __cdecl alBufferData(ALuint buffer,
                          ALenum format,
                          const ALvoid* data,
                          ALsizei size,
                          ALsizei freq) {
  ALint unpackAlign = 0;
  {
    OalScopedLock oalLock;
    const bool inRange =
        dxca::openal::validateObjectId(buffer, kOpenAlBufferBase, DXCA_OPENAL_BUFFER_COUNT);
    const uint32_t dv = dxca::openal::validateDeleteBuffer(
        buffer, kOpenAlBufferBase, DXCA_OPENAL_BUFFER_COUNT,
        inRange ? gBuffers[buffer].attachedCount : 0u,
        inRange ? gBuffers[buffer].allocated : false);
    if (dv == 1u || dv == 2u) {
      setAlError(AL_INVALID_NAME);
      return;
    }
    if (dv == 3u) {
      setAlError(AL_INVALID_OPERATION);
      return;
    }
    unpackAlign = gBuffers[buffer].unpackBlockAlign;
  }
  if (dxca::openal::validateBufferDataArgs(size, freq, data != nullptr, true, 0u) == 1u) {
    setAlError(AL_INVALID_VALUE);
    return;
  }

  uint32_t dxcaFmt = 0u;
  uint32_t ch = 0u;
  uint32_t bits = 0u;
  uint32_t bpf = 0u;
  std::vector<int16_t> adpcmPcm;
  const ALvoid* uploadPtr = data;
  ALsizei uploadSize = size;

  if (format == AL_FORMAT_MONO_IMA4 || format == AL_FORMAT_STEREO_IMA4) {
    ch = (format == AL_FORMAT_STEREO_IMA4) ? 2u : 1u;
    const auto af = dxca::openal::validateAdpcmBlockAlign(
        false, ch, static_cast<uint32_t>(std::max<ALint>(0, unpackAlign)));
    if (!af.valid) {
      setAlError(AL_INVALID_VALUE);
      return;
    }
    dxca::xaudio2::ImaAdpcmConfig cfg{static_cast<uint16_t>(ch),
                                      static_cast<uint16_t>(af.blockAlign),
                                      static_cast<uint16_t>(af.samplesPerBlock)};
    if (size > 0 && !dxca::xaudio2::decodeImaAdpcmToS16(
                         std::span<const uint8_t>(static_cast<const uint8_t*>(data), static_cast<size_t>(size)),
                         cfg, adpcmPcm)) {
      setAlError(AL_INVALID_VALUE);
      return;
    }
    if (!dxca::openal::validateAdpcmDecodedBytes(adpcmPcm.size())) {
      setAlError(AL_OUT_OF_MEMORY);
      return;
    }
    dxcaFmt = (ch == 2u) ? DXCA_FMT_STEREO16 : DXCA_FMT_MONO16;
    bits = 16u;
    bpf = ch * 2u;
    uploadPtr = adpcmPcm.data();
    uploadSize = static_cast<ALsizei>(adpcmPcm.size() * sizeof(int16_t));
  } else if (format == AL_FORMAT_MONO_MSADPCM_SOFT || format == AL_FORMAT_STEREO_MSADPCM_SOFT) {
    ch = (format == AL_FORMAT_STEREO_MSADPCM_SOFT) ? 2u : 1u;
    const auto af = dxca::openal::validateAdpcmBlockAlign(
        true, ch, static_cast<uint32_t>(std::max<ALint>(0, unpackAlign)));
    if (!af.valid) {
      setAlError(AL_INVALID_VALUE);
      return;
    }
    dxca::xaudio2::MsAdpcmConfig cfg{static_cast<uint16_t>(ch),
                                     static_cast<uint16_t>(af.blockAlign),
                                     static_cast<uint16_t>(af.samplesPerBlock), {}};
    if (size > 0 && !dxca::xaudio2::decodeMsAdpcmToS16(
                         std::span<const uint8_t>(static_cast<const uint8_t*>(data), static_cast<size_t>(size)),
                         cfg, adpcmPcm)) {
      setAlError(AL_INVALID_VALUE);
      return;
    }
    if (!dxca::openal::validateAdpcmDecodedBytes(adpcmPcm.size())) {
      setAlError(AL_OUT_OF_MEMORY);
      return;
    }
    dxcaFmt = (ch == 2u) ? DXCA_FMT_STEREO16 : DXCA_FMT_MONO16;
    bits = 16u;
    bpf = ch * 2u;
    uploadPtr = adpcmPcm.data();
    uploadSize = static_cast<ALsizei>(adpcmPcm.size() * sizeof(int16_t));
  } else {
    const bool fmtOk = mapAlFormat(format, &dxcaFmt, &ch, &bits, &bpf);
    const uint32_t av =
        dxca::openal::validateBufferDataArgs(size, freq, data != nullptr, fmtOk, bpf);
    if (av == 2u) {
      setAlError(AL_INVALID_ENUM);
      return;
    }
    if (av == 1u) {
      setAlError(AL_INVALID_VALUE);
      return;
    }
  }

  OalScopedLock oalLock;
  if (!gBuffers[buffer].allocated) {
    setAlError(AL_INVALID_NAME);
    return;
  }
  if (gBuffers[buffer].attachedCount > 0u) {
    setAlError(AL_INVALID_OPERATION);
    return;
  }
  uploadBufferDataLocked(buffer, dxcaFmt, ch, bits, bpf, uploadPtr, uploadSize, freq);
}

void __cdecl alBufferDataStatic(ALuint buffer,
                                ALenum format,
                                ALvoid* data,
                                ALsizei len,
                                ALsizei freq) {
  alBufferData(buffer, format, data, len, freq);
}

void __cdecl alGetBufferi(ALuint buffer, ALenum param, ALint* value) {
  if (!value) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  OalScopedLock oalLock;
  if (!dxca::openal::validateObjectId(buffer, kOpenAlBufferBase, DXCA_OPENAL_BUFFER_COUNT) ||
      !gBuffers[buffer].allocated) {
    setAlError(AL_INVALID_NAME);
    return;
  }
  const BufferMeta& meta = gBuffers[buffer];
  switch (param) {
    case AL_FREQUENCY:
      *value = static_cast<ALint>(meta.sampleRate);
      break;
    case AL_BITS:
      *value = static_cast<ALint>(meta.bits);
      break;
    case AL_CHANNELS:
      *value = static_cast<ALint>(meta.channels);
      break;
    case AL_SIZE:
      *value = static_cast<ALint>(meta.byteSize);
      break;
    case AL_UNPACK_BLOCK_ALIGNMENT_SOFT:
      *value = meta.unpackBlockAlign;
      break;
    case AL_PACK_BLOCK_ALIGNMENT_SOFT:
      *value = meta.packBlockAlign;
      break;
    default:
      setAlError(AL_INVALID_ENUM);
      return;
  }
}

void __cdecl alBufferf(ALuint buffer, ALenum param, ALfloat value) {
  (void)value;
  OalScopedLock oalLock;
  if (!dxca::openal::validateObjectId(buffer, kOpenAlBufferBase, DXCA_OPENAL_BUFFER_COUNT) ||
      !gBuffers[buffer].allocated) {
    setAlError(AL_INVALID_NAME);
    return;
  }
  (void)param;
  setAlError(AL_INVALID_ENUM);
}
void __cdecl alBuffer3f(ALuint buffer, ALenum param, ALfloat v1, ALfloat v2, ALfloat v3) {
  (void)v1;
  (void)v2;
  (void)v3;
  alBufferf(buffer, param, 0.0f);
}
void __cdecl alBufferfv(ALuint buffer, ALenum param, const ALfloat* values) {
  if (!values) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  alBufferf(buffer, param, values[0]);
}

void __cdecl alBufferi(ALuint buffer, ALenum param, ALint value) {
  OalScopedLock oalLock;
  if (!dxca::openal::validateObjectId(buffer, kOpenAlBufferBase, DXCA_OPENAL_BUFFER_COUNT) ||
      !gBuffers[buffer].allocated) {
    setAlError(AL_INVALID_NAME);
    return;
  }
  BufferMeta& meta = gBuffers[buffer];
  if (param == AL_UNPACK_BLOCK_ALIGNMENT_SOFT) {
    if (value < 0) setAlError(AL_INVALID_VALUE);
    else meta.unpackBlockAlign = value;
  } else if (param == AL_PACK_BLOCK_ALIGNMENT_SOFT) {
    if (value < 0) setAlError(AL_INVALID_VALUE);
    else meta.packBlockAlign = value;
  } else {
    setAlError(AL_INVALID_ENUM);
  }
}

void __cdecl alBuffer3i(ALuint buffer, ALenum param, ALint v1, ALint v2, ALint v3) {
  (void)v1;
  (void)v2;
  (void)v3;
  OalScopedLock oalLock;
  if (!dxca::openal::validateObjectId(buffer, kOpenAlBufferBase, DXCA_OPENAL_BUFFER_COUNT) ||
      !gBuffers[buffer].allocated) {
    setAlError(AL_INVALID_NAME);
    return;
  }
  (void)param;
  setAlError(AL_INVALID_ENUM);
}

void __cdecl alBufferiv(ALuint buffer, ALenum param, const ALint* values) {
  if (!values) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  OalScopedLock oalLock;
  if (!dxca::openal::validateObjectId(buffer, kOpenAlBufferBase, DXCA_OPENAL_BUFFER_COUNT) ||
      !gBuffers[buffer].allocated) {
    setAlError(AL_INVALID_NAME);
    return;
  }
  BufferMeta& meta = gBuffers[buffer];
  if (param == AL_LOOP_POINTS_SOFT) {
    const uint32_t lv = dxca::openal::validateLoopPoints(meta.attachedCount, values[0], values[1],
                                                         meta.frameCount);
    if (lv == 1u) {
      setAlError(AL_INVALID_OPERATION);
    } else if (lv == 2u) {
      setAlError(AL_INVALID_VALUE);
    } else {
      meta.loopStart = values[0];
      meta.loopEnd = values[1];
    }
  } else {
    oalLock.unlock();
    alBufferi(buffer, param, values[0]);
    return;
  }
}

void __cdecl alGetBufferf(ALuint buffer, ALenum param, ALfloat* value) {
  (void)param;
  if (!value) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  OalScopedLock oalLock;
  if (!dxca::openal::validateObjectId(buffer, kOpenAlBufferBase, DXCA_OPENAL_BUFFER_COUNT) ||
      !gBuffers[buffer].allocated) {
    setAlError(AL_INVALID_NAME);
    return;
  }
  setAlError(AL_INVALID_ENUM);
}
void __cdecl alGetBuffer3f(ALuint buffer, ALenum param, ALfloat* v1, ALfloat* v2, ALfloat* v3) {
  (void)param;
  if (!v1 || !v2 || !v3) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  OalScopedLock oalLock;
  if (!dxca::openal::validateObjectId(buffer, kOpenAlBufferBase, DXCA_OPENAL_BUFFER_COUNT) ||
      !gBuffers[buffer].allocated) {
    setAlError(AL_INVALID_NAME);
    return;
  }
  setAlError(AL_INVALID_ENUM);
}
void __cdecl alGetBufferfv(ALuint buffer, ALenum param, ALfloat* values) {
  if (!values) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  alGetBufferf(buffer, param, values);
}
void __cdecl alGetBuffer3i(ALuint buffer, ALenum param, ALint* v1, ALint* v2, ALint* v3) {
  (void)param;
  if (!v1 || !v2 || !v3) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  OalScopedLock oalLock;
  if (!dxca::openal::validateObjectId(buffer, kOpenAlBufferBase, DXCA_OPENAL_BUFFER_COUNT) ||
      !gBuffers[buffer].allocated) {
    setAlError(AL_INVALID_NAME);
    return;
  }
  setAlError(AL_INVALID_ENUM);
}
void __cdecl alGetBufferiv(ALuint buffer, ALenum param, ALint* values) {
  if (!values) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  if (param == AL_LOOP_POINTS_SOFT) {
    OalScopedLock oalLock;
    if (!dxca::openal::validateObjectId(buffer, kOpenAlBufferBase, DXCA_OPENAL_BUFFER_COUNT) ||
        !gBuffers[buffer].allocated) {
      setAlError(AL_INVALID_NAME);
      return;
    }
    const BufferMeta& meta = gBuffers[buffer];
    values[0] = meta.loopStart;
    values[1] = (meta.loopEnd > 0) ? meta.loopEnd : static_cast<ALint>(meta.frameCount);
    return;
  }
  alGetBufferi(buffer, param, values);
}

void __cdecl alGenSources(ALsizei n, ALuint* sources) {
  OalScopedLock oalLock;
  const auto* cfg = winedxca_get_config();
  const uint32_t maxVoices = dxca::openal::validateMaxVoices(
      cfg ? cfg->maxVoices : DXCA_OPENAL_VOICE_COUNT, DXCA_OPENAL_VOICE_COUNT);
  const uint32_t voiceEnd = kOpenAlVoiceBase + maxVoices;
  ALsizei avail = 0;
  for (uint32_t i = kOpenAlVoiceBase; i < voiceEnd && avail < n; ++i) {
    if (!gSources[i].allocated) {
      ++avail;
    }
  }
  const uint32_t gv = dxca::openal::validateGenCount(n, avail, sources != nullptr);
  if (gv == 1u) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  if (gv == 2u) {
    setAlError(AL_OUT_OF_MEMORY);
    return;
  }
  const bool lb = isCurrentContextLoopback();
  ALsizei found = 0;
  for (uint32_t i = kOpenAlVoiceBase; i < voiceEnd && found < n; ++i) {
    if (!gSources[i].allocated) {
      gSources[i] = SourceMeta{};
      gSources[i].allocated = true;
      gSources[i].expectedState = AL_INITIAL;
      sources[found++] = i;
      if (!lb) {
        uint32_t seq = 0u;
        winedxca_submit_packet(DXCA_CMD_VOICE_CREATE, i, nullptr, 0u, 1, &seq);
        gSources[i].lastLifecycleSeq = seq;
        if (gEaxActive) {
          gSources[i].auxSlotId[0] = kEax20SlotId;
          pushSourceEfxLocked(i, gSources[i], DXCA_VEFX_AUX_SEND);
        }
      }
    }
  }
}

void __cdecl alDeleteSources(ALsizei n, const ALuint* sources) {
  const uint32_t bv = dxca::openal::validateBatchCount(n, sources != nullptr);
  if (bv == 2u) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  if (bv == 1u) {
    return;
  }
  OalScopedLock oalLock;
  for (ALsizei i = 0; i < n; ++i) {
    const ALuint sid = sources[i];
    const bool inRange = dxca::openal::validateObjectId(sid, kOpenAlVoiceBase, DXCA_OPENAL_VOICE_COUNT);
    if (dxca::openal::validateDeleteResource(
            sid, kOpenAlVoiceBase, DXCA_OPENAL_VOICE_COUNT,
            inRange ? gSources[sid].allocated : false, false) != 0u) {
      setAlError(AL_INVALID_NAME);
      return;
    }
    for (ALsizei j = 0; j < i; ++j) {
      if (sources[j] == sid) {
        setAlError(AL_INVALID_NAME);
        return;
      }
    }
  }
  const bool lb = isCurrentContextLoopback();
  for (ALsizei i = 0; i < n; ++i) {
    const ALuint sid = sources[i];
    if (!gSources[sid].allocated) {
      continue;
    }
    detachSourceAllBuffersLocked(gSources[sid]);
    gSources[sid] = SourceMeta{};
    if (!lb) {
      winedxca_submit_packet(DXCA_CMD_VOICE_DELETE, sid, nullptr, 0u, 1, nullptr);
    }
  }
}

ALboolean __cdecl alIsSource(ALuint source) {
  OalScopedLock oalLock;
  return (dxca::openal::validateObjectId(source, kOpenAlVoiceBase, DXCA_OPENAL_VOICE_COUNT) &&
          gSources[source].allocated)
             ? AL_TRUE
             : AL_FALSE;
}

void __cdecl alSourcef(ALuint source, ALenum param, ALfloat value) {
  OalScopedLock oalLock;
  if (!dxca::openal::validateObjectId(source, kOpenAlVoiceBase, DXCA_OPENAL_VOICE_COUNT) ||
      !gSources[source].allocated) {
    setAlError(AL_INVALID_NAME);
    return;
  }
  SourceMeta& s = gSources[source];
  uint32_t mask = 0u;
  switch (param) {
    case AL_GAIN:
      if (!dxca::openal::validateSourceFloat(0u, value)) {
        setAlError(AL_INVALID_VALUE);
        return;
      }
      if (s.gain != value) {
        s.gain = value;
        mask = DXCA_VPARAM_GAIN;
      }
      break;
    case AL_PITCH:
      if (!dxca::openal::validateSourceFloat(1u, value)) {
        setAlError(AL_INVALID_VALUE);
        return;
      }
      if (s.pitch != value) {
        s.pitch = value;
        mask = DXCA_VPARAM_PITCH;
      }
      break;
    case AL_MIN_GAIN:
      if (!dxca::openal::validateSourceFloat(2u, value)) {
        setAlError(AL_INVALID_VALUE);
        return;
      }
      if (s.minGain != value) {
        s.minGain = value;
        mask = DXCA_VPARAM_MIN_GAIN;
      }
      break;
    case AL_MAX_GAIN:
      if (!dxca::openal::validateSourceFloat(2u, value)) {
        setAlError(AL_INVALID_VALUE);
        return;
      }
      if (s.maxGain != value) {
        s.maxGain = value;
        mask = DXCA_VPARAM_MAX_GAIN;
      }
      break;
    case AL_REFERENCE_DISTANCE:
      if (!dxca::openal::validateSourceFloat(0u, value)) {
        setAlError(AL_INVALID_VALUE);
        return;
      }
      if (s.refDist != value) {
        s.refDist = value;
        mask = DXCA_VPARAM_REF_DIST;
      }
      break;
    case AL_MAX_DISTANCE:
      if (!dxca::openal::validateSourceFloat(0u, value)) {
        setAlError(AL_INVALID_VALUE);
        return;
      }
      if (s.maxDist != value) {
        s.maxDist = value;
        mask = DXCA_VPARAM_MAX_DIST;
      }
      break;
    case AL_ROLLOFF_FACTOR:
      if (!dxca::openal::validateSourceFloat(0u, value)) {
        setAlError(AL_INVALID_VALUE);
        return;
      }
      if (s.rolloff != value) {
        s.rolloff = value;
        mask = DXCA_VPARAM_ROLLOFF;
      }
      break;
    case AL_CONE_INNER_ANGLE:
      if (!dxca::openal::validateSourceFloat(3u, value)) {
        setAlError(AL_INVALID_VALUE);
      } else if (s.coneInnerAngle != value) {
        s.coneInnerAngle = value;
        pushSourceEfxLocked(source, s, DXCA_VEFX_CONE);
      }
      return;
    case AL_CONE_OUTER_ANGLE:
      if (!dxca::openal::validateSourceFloat(3u, value)) {
        setAlError(AL_INVALID_VALUE);
      } else if (s.coneOuterAngle != value) {
        s.coneOuterAngle = value;
        pushSourceEfxLocked(source, s, DXCA_VEFX_CONE);
      }
      return;
    case AL_CONE_OUTER_GAIN:
      if (!dxca::openal::validateSourceFloat(2u, value)) {
        setAlError(AL_INVALID_VALUE);
      } else if (s.coneOuterGain != value) {
        s.coneOuterGain = value;
        pushSourceEfxLocked(source, s, DXCA_VEFX_CONE);
      }
      return;
    case AL_CONE_OUTER_GAINHF:
      if (!dxca::openal::validateSourceFloat(2u, value)) {
        setAlError(AL_INVALID_VALUE);
      } else if (s.coneOuterGainHf != value) {
        s.coneOuterGainHf = value;
        pushSourceEfxLocked(source, s, DXCA_VEFX_CONE);
      }
      return;
    case AL_AIR_ABSORPTION_FACTOR:
      if (!dxca::openal::validateSourceFloat(4u, value)) {
        setAlError(AL_INVALID_VALUE);
      } else if (s.airAbsorptionFactor != value) {
        s.airAbsorptionFactor = value;
        pushSourceEfxLocked(source, s, DXCA_VEFX_AIR_ROOM);
      }
      return;
    case AL_ROOM_ROLLOFF_FACTOR:
      if (!dxca::openal::validateSourceFloat(4u, value)) {
        setAlError(AL_INVALID_VALUE);
      } else if (s.roomRolloffFactor != value) {
        s.roomRolloffFactor = value;
        pushSourceEfxLocked(source, s, DXCA_VEFX_AIR_ROOM);
      }
      return;
    case AL_SEC_OFFSET:
    case AL_SAMPLE_OFFSET:
    case AL_BYTE_OFFSET: {
      if (!dxca::openal::validateSourceFloat(0u, value) || value > 1.0e15f) {
        setAlError(AL_INVALID_VALUE);
        return;
      }
      const ALuint bid = currentSourceBufferIdLocked(s);
      const bool hasBuf =
          dxca::openal::validateObjectId(bid, kOpenAlBufferBase, DXCA_OPENAL_BUFFER_COUNT) &&
          gBuffers[bid].allocated;
      uint64_t totalFrames = 0u;
      uint64_t targetFrame = 0u;
      if (hasBuf) {
        const BufferMeta& b = gBuffers[bid];
        if (s.queueMode) {
          for (uint32_t i = 0u; i < s.fifoCount; ++i) {
            const ALuint qid = s.fifo[(s.fifoHead + i) % kMaxSourceFifo];
            if (dxca::openal::validateObjectId(qid, kOpenAlBufferBase, DXCA_OPENAL_BUFFER_COUNT) &&
                gBuffers[qid].allocated) {
              totalFrames += gBuffers[qid].frameCount;
            }
          }
        } else {
          totalFrames = b.frameCount;
        }
        const double rawVal = static_cast<double>(value);
        if (param == AL_SEC_OFFSET) {
          const double scaled = rawVal * static_cast<double>(b.sampleRate);
          if (!std::isfinite(scaled) || scaled > 1.0e15) {
            setAlError(AL_INVALID_VALUE);
            return;
          }
          targetFrame = static_cast<uint64_t>(scaled);
        } else if (param == AL_BYTE_OFFSET && b.bytesPerFrame > 0u) {
          targetFrame = static_cast<uint64_t>(rawVal) / b.bytesPerFrame;
        } else {
          targetFrame = static_cast<uint64_t>(rawVal);
        }
      }
      const uint32_t sv = dxca::openal::validateSeekTarget(hasBuf, targetFrame, totalFrames);
      if (sv == 1u) {
        return;
      }
      if (sv == 2u) {
        setAlError(AL_INVALID_VALUE);
        return;
      }
      uint32_t newQueueIdx = s.loopbackQueueIdx;
      uint64_t remFrame = targetFrame;
      if (s.queueMode) {
        newQueueIdx = 0u;
        while (newQueueIdx < s.fifoCount) {
          const ALuint qid = s.fifo[(s.fifoHead + newQueueIdx) % kMaxSourceFifo];
          const uint64_t fc =
              (dxca::openal::validateObjectId(qid, kOpenAlBufferBase, DXCA_OPENAL_BUFFER_COUNT) &&
               gBuffers[qid].allocated)
                  ? gBuffers[qid].frameCount
                  : 0u;
          if (remFrame < fc || newQueueIdx + 1u >= s.fifoCount) break;
          remFrame -= fc;
          ++newQueueIdx;
        }
      }
      const auto lbSeek = dxca::openal::stepLoopback(
          s.fifoCount, newQueueIdx, static_cast<uint64_t>(std::max(0.0, s.loopbackFramePos)),
          s.loopbackSeekPending, 1u, remFrame);
      s.loopbackQueueIdx = static_cast<uint32_t>(lbSeek.queueIdx);
      s.loopbackFramePos = static_cast<double>(lbSeek.framePos);
      s.loopbackSeekPending = lbSeek.seekPending;
      if (!isCurrentContextLoopback()) {
        DxcaCmdVoiceSeekPayload seek{targetFrame, 0u, 0u};
        uint32_t seq = 0u;
        winedxca_submit_packet(DXCA_CMD_VOICE_SEEK, source, &seek, sizeof(seek), 1, &seq);
        s.lastLifecycleSeq = seq;
      }
      return;
    }
    default:
      setAlError(AL_INVALID_ENUM);
      return;
  }
  if (mask == 0u) {
    winedxca_inc_coalesced();
  } else {
    pushSourceParams(source, s, mask);
  }
}

void __cdecl alSource3f(ALuint source, ALenum param, ALfloat v1, ALfloat v2, ALfloat v3) {
  OalScopedLock oalLock;
  if (!dxca::openal::validateObjectId(source, kOpenAlVoiceBase, DXCA_OPENAL_VOICE_COUNT) ||
      !gSources[source].allocated) {
    setAlError(AL_INVALID_NAME);
    return;
  }
  if (param != AL_POSITION && param != AL_VELOCITY && param != AL_DIRECTION) {
    setAlError(AL_INVALID_ENUM);
    return;
  }
  if (!std::isfinite(v1) || !std::isfinite(v2) || !std::isfinite(v3)) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  SourceMeta& s = gSources[source];
  if (param == AL_POSITION) {
    if (s.pos[0] == v1 && s.pos[1] == v2 && s.pos[2] == v3) {
      winedxca_inc_coalesced();
    } else {
      s.pos[0] = v1;
      s.pos[1] = v2;
      s.pos[2] = v3;
      pushSourceParams(source, s, DXCA_VPARAM_POSITION);
    }
  } else if (param == AL_VELOCITY) {
    if (s.vel[0] == v1 && s.vel[1] == v2 && s.vel[2] == v3) {
      winedxca_inc_coalesced();
    } else {
      s.vel[0] = v1;
      s.vel[1] = v2;
      s.vel[2] = v3;
      pushSourceParams(source, s, DXCA_VPARAM_VELOCITY);
    }
  } else {
    if (s.direction[0] == v1 && s.direction[1] == v2 && s.direction[2] == v3) {
      winedxca_inc_coalesced();
    } else {
      s.direction[0] = v1;
      s.direction[1] = v2;
      s.direction[2] = v3;
      pushSourceEfxLocked(source, s, DXCA_VEFX_DIRECTION);
    }
  }
}

void __cdecl alSourcefv(ALuint source, ALenum param, const ALfloat* values) {
  if (!values) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  if (param == AL_POSITION || param == AL_VELOCITY || param == AL_DIRECTION) {
    alSource3f(source, param, values[0], values[1], values[2]);
    return;
  }
  alSourcef(source, param, values[0]);
}

void __cdecl alSourcei(ALuint source, ALenum param, ALint value) {
  OalScopedLock oalLock;
  if (!dxca::openal::validateObjectId(source, kOpenAlVoiceBase, DXCA_OPENAL_VOICE_COUNT) ||
      !gSources[source].allocated) {
    setAlError(AL_INVALID_NAME);
    return;
  }
  SourceMeta& s = gSources[source];
  switch (param) {
    case AL_BUFFER: {
      const ALuint bid = static_cast<ALuint>(value);
      const bool bidInRange =
          dxca::openal::validateObjectId(bid, kOpenAlBufferBase, DXCA_OPENAL_BUFFER_COUNT);
      const ALenum curState = querySourceStateLocked(source, s);
      const uint32_t bv = dxca::openal::validateSourceBufferBindStream(
          static_cast<uint32_t>(curState), bid, kOpenAlBufferBase, DXCA_OPENAL_BUFFER_COUNT,
          bidInRange ? gBuffers[bid].allocated : false, s.queueMode, s.fifoCount);
      if (bv == 1u) {
        setAlError(AL_INVALID_NAME);
        return;
      }
      if (bv == 2u) {
        setAlError(AL_INVALID_OPERATION);
        return;
      }
      detachSourceAllBuffersLocked(s);
      s.queueMode = false;
      s.staticBufferId = bid;
      if (bid != 0u) {
        attachBufferRefLocked(bid);
      }
      if (!isCurrentContextLoopback()) {
        DxcaCmdVoiceBufferPayload p{bid, 0u};
        uint32_t seq = 0u;
        winedxca_submit_packet(DXCA_CMD_VOICE_SET_BUFFER, source, &p, sizeof(p), 1, &seq);
        s.lastLifecycleSeq = seq;
      }
      s.expectedState = static_cast<ALenum>(
          dxca::openal::stepSourceState(static_cast<uint32_t>(curState), 4u, bid != 0u));
      break;
    }
    case AL_LOOPING: {
      if (!dxca::openal::validateBoolInt(value)) {
        setAlError(AL_INVALID_VALUE);
        return;
      }
      const uint32_t flag = static_cast<uint32_t>(value);
      if (s.looping == flag) {
        winedxca_inc_coalesced();
      } else {
        s.looping = flag;
        pushSourceParams(source, s, DXCA_VPARAM_LOOPING);
      }
      break;
    }
    case AL_SOURCE_RELATIVE: {
      if (!dxca::openal::validateBoolInt(value)) {
        setAlError(AL_INVALID_VALUE);
        return;
      }
      const uint32_t flag = static_cast<uint32_t>(value);
      if (s.sourceRelative == flag) {
        winedxca_inc_coalesced();
      } else {
        s.sourceRelative = flag;
        pushSourceParams(source, s, DXCA_VPARAM_SOURCE_REL);
      }
      break;
    }
    case AL_SEC_OFFSET:
    case AL_SAMPLE_OFFSET:
    case AL_BYTE_OFFSET: {
      if (value < 0) {
        setAlError(AL_INVALID_VALUE);
        return;
      }
      const ALuint bid = currentSourceBufferIdLocked(s);
      const bool hasBuf =
          dxca::openal::validateObjectId(bid, kOpenAlBufferBase, DXCA_OPENAL_BUFFER_COUNT) &&
          gBuffers[bid].allocated;
      uint64_t totalFrames = 0u;
      uint64_t targetFrame = 0u;
      if (hasBuf) {
        const BufferMeta& b = gBuffers[bid];
        if (s.queueMode) {
          for (uint32_t i = 0u; i < s.fifoCount; ++i) {
            const ALuint qid = s.fifo[(s.fifoHead + i) % kMaxSourceFifo];
            if (dxca::openal::validateObjectId(qid, kOpenAlBufferBase, DXCA_OPENAL_BUFFER_COUNT) &&
                gBuffers[qid].allocated) {
              totalFrames += gBuffers[qid].frameCount;
            }
          }
        } else {
          totalFrames = b.frameCount;
        }
        const uint64_t uval = static_cast<uint64_t>(value);
        if (param == AL_SEC_OFFSET) {
          targetFrame = uval * static_cast<uint64_t>(b.sampleRate);
        } else if (param == AL_BYTE_OFFSET && b.bytesPerFrame > 0u) {
          targetFrame = uval / b.bytesPerFrame;
        } else {
          targetFrame = uval;
        }
      }
      const uint32_t sv = dxca::openal::validateSeekTarget(hasBuf, targetFrame, totalFrames);
      if (sv == 1u) {
        return;
      }
      if (sv == 2u) {
        setAlError(AL_INVALID_VALUE);
        return;
      }
      uint32_t newQueueIdx = s.loopbackQueueIdx;
      uint64_t remFrame = targetFrame;
      if (s.queueMode) {
        newQueueIdx = 0u;
        while (newQueueIdx < s.fifoCount) {
          const ALuint qid = s.fifo[(s.fifoHead + newQueueIdx) % kMaxSourceFifo];
          const uint64_t fc =
              (dxca::openal::validateObjectId(qid, kOpenAlBufferBase, DXCA_OPENAL_BUFFER_COUNT) &&
               gBuffers[qid].allocated)
                  ? gBuffers[qid].frameCount
                  : 0u;
          if (remFrame < fc || newQueueIdx + 1u >= s.fifoCount) break;
          remFrame -= fc;
          ++newQueueIdx;
        }
      }
      const auto lbSeek = dxca::openal::stepLoopback(
          s.fifoCount, newQueueIdx, static_cast<uint64_t>(std::max(0.0, s.loopbackFramePos)),
          s.loopbackSeekPending, 1u, remFrame);
      s.loopbackQueueIdx = static_cast<uint32_t>(lbSeek.queueIdx);
      s.loopbackFramePos = static_cast<double>(lbSeek.framePos);
      s.loopbackSeekPending = lbSeek.seekPending;
      if (!isCurrentContextLoopback()) {
        DxcaCmdVoiceSeekPayload seek{targetFrame, 0u, 0u};
        uint32_t seq = 0u;
        winedxca_submit_packet(DXCA_CMD_VOICE_SEEK, source, &seek, sizeof(seek), 1, &seq);
        s.lastLifecycleSeq = seq;
      }
      return;
    }
    case AL_CONE_INNER_ANGLE:
    case AL_CONE_OUTER_ANGLE:
    case AL_REFERENCE_DISTANCE:
    case AL_MAX_DISTANCE:
    case AL_ROLLOFF_FACTOR:
      oalLock.unlock();
      alSourcef(source, param, static_cast<ALfloat>(value));
      return;
    case AL_DIRECT_FILTER: {
      const ALuint fid = static_cast<ALuint>(value);
      if (fid != 0u &&
          (!dxca::openal::validateObjectId(fid, kOpenAlFilterBase, DXCA_OPENAL_FILTER_COUNT) ||
           !gFilters[fid].allocated)) {
        setAlError(AL_INVALID_VALUE);
        return;
      }
      if (s.directFilterId != fid) {
        s.directFilterId = fid;
        pushSourceEfxLocked(source, s, DXCA_VEFX_DIRECT_FILTER);
      }
      break;
    }
    case AL_DIRECT_FILTER_GAINHF_AUTO:
      if (!dxca::openal::validateBoolInt(value)) { setAlError(AL_INVALID_VALUE); return; }
      s.directFilterGainHfAuto = value;
      break;
    case AL_AUXILIARY_SEND_FILTER_GAIN_AUTO:
      if (!dxca::openal::validateBoolInt(value)) { setAlError(AL_INVALID_VALUE); return; }
      s.auxSendFilterGainAuto = value;
      break;
    case AL_AUXILIARY_SEND_FILTER_GAINHF_AUTO:
      if (!dxca::openal::validateBoolInt(value)) { setAlError(AL_INVALID_VALUE); return; }
      s.auxSendFilterGainHfAuto = value;
      break;
    case AL_DIRECT_CHANNELS_SOFT:
      if (!dxca::openal::validateBoolInt(value)) { setAlError(AL_INVALID_VALUE); return; }
      s.directChannelsSoft = value;
      break;
    case AL_SOURCE_SPATIALIZE_SOFT:
      if (!dxca::openal::validateSourceScalarMilli(6u, value)) {
        setAlError(AL_INVALID_VALUE);
        return;
      }
      s.spatializeSoft = value;
      break;
    case AL_SOURCE_RESAMPLER_SOFT:
      if (!dxca::openal::validateSourceScalarMilli(5u, value)) {
        setAlError(AL_INVALID_VALUE);
        return;
      }
      s.resamplerSoft = value;
      break;
    default:
      setAlError(AL_INVALID_ENUM);
      break;
  }
}

void __cdecl alSource3i(ALuint source, ALenum param, ALint v1, ALint v2, ALint v3) {
  if (param == AL_POSITION || param == AL_VELOCITY || param == AL_DIRECTION) {
    alSource3f(source, param, static_cast<ALfloat>(v1), static_cast<ALfloat>(v2),
               static_cast<ALfloat>(v3));
    return;
  }
  OalScopedLock oalLock;
  if (!dxca::openal::validateObjectId(source, kOpenAlVoiceBase, DXCA_OPENAL_VOICE_COUNT) ||
      !gSources[source].allocated) {
    setAlError(AL_INVALID_NAME);
    return;
  }
  if (param != AL_AUXILIARY_SEND_FILTER) {
    setAlError(AL_INVALID_ENUM);
    return;
  }
  const ALuint slotId = static_cast<ALuint>(v1);
  const ALint sendIdx = v2;
  const ALuint filterId = static_cast<ALuint>(v3);
  if (sendIdx < 0 || sendIdx >= static_cast<ALint>(kMaxAuxSends)) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  if (slotId != 0u &&
      (!dxca::openal::validateObjectId(slotId, kOpenAlAuxSlotBase, DXCA_OPENAL_AUX_SLOT_COUNT) ||
       !gAuxSlots[slotId].allocated)) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  if (filterId != 0u &&
      (!dxca::openal::validateObjectId(filterId, kOpenAlFilterBase, DXCA_OPENAL_FILTER_COUNT) ||
       !gFilters[filterId].allocated)) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  SourceMeta& s = gSources[source];
  s.auxSlotId[static_cast<uint32_t>(sendIdx)] = slotId;
  s.auxFilterId[static_cast<uint32_t>(sendIdx)] = filterId;
  pushSourceEfxLocked(source, s, DXCA_VEFX_AUX_SEND);
}

void __cdecl alSourceiv(ALuint source, ALenum param, const ALint* values) {
  if (!values) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  if (param == AL_AUXILIARY_SEND_FILTER || param == AL_POSITION || param == AL_VELOCITY ||
      param == AL_DIRECTION) {
    alSource3i(source, param, values[0], values[1], values[2]);
    return;
  }
  alSourcei(source, param, values[0]);
}

void __cdecl alGetSourcei(ALuint source, ALenum param, ALint* value) {
  if (!value) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  OalScopedLock oalLock;
  if (!dxca::openal::validateObjectId(source, kOpenAlVoiceBase, DXCA_OPENAL_VOICE_COUNT) ||
      !gSources[source].allocated) {
    setAlError(AL_INVALID_NAME);
    return;
  }
  const SourceMeta& s = gSources[source];
  switch (param) {
    case AL_SOURCE_STATE:
      *value = querySourceStateLocked(source, s);
      break;
    case AL_BUFFERS_QUEUED:
      *value = static_cast<ALint>(s.fifoCount);
      break;
    case AL_BUFFERS_PROCESSED:
      *value = static_cast<ALint>(computeProcessedCountLocked(source, s));
      break;
    case AL_BUFFER:
      *value = static_cast<ALint>(currentSourceBufferIdLocked(s));
      break;
    case AL_LOOPING:
      *value = static_cast<ALint>(s.looping);
      break;
    case AL_SOURCE_RELATIVE:
      *value = static_cast<ALint>(s.sourceRelative);
      break;
    case AL_SOURCE_TYPE:
      *value = s.queueMode ? AL_STREAMING : (s.staticBufferId != 0u ? AL_STATIC : AL_UNDETERMINED);
      break;
    case AL_DIRECT_FILTER:
      *value = static_cast<ALint>(s.directFilterId);
      break;
    case AL_DIRECT_FILTER_GAINHF_AUTO:
      *value = s.directFilterGainHfAuto;
      break;
    case AL_AUXILIARY_SEND_FILTER_GAIN_AUTO:
      *value = s.auxSendFilterGainAuto;
      break;
    case AL_AUXILIARY_SEND_FILTER_GAINHF_AUTO:
      *value = s.auxSendFilterGainHfAuto;
      break;
    case AL_CONE_INNER_ANGLE:
      *value = static_cast<ALint>(s.coneInnerAngle);
      break;
    case AL_CONE_OUTER_ANGLE:
      *value = static_cast<ALint>(s.coneOuterAngle);
      break;
    case AL_REFERENCE_DISTANCE:
      *value = static_cast<ALint>(s.refDist);
      break;
    case AL_MAX_DISTANCE:
      *value = static_cast<ALint>(s.maxDist);
      break;
    case AL_ROLLOFF_FACTOR:
      *value = static_cast<ALint>(s.rolloff);
      break;
    case AL_DIRECT_CHANNELS_SOFT:
      *value = s.directChannelsSoft;
      break;
    case AL_SOURCE_SPATIALIZE_SOFT:
      *value = s.spatializeSoft;
      break;
    case AL_SOURCE_RESAMPLER_SOFT:
      *value = s.resamplerSoft;
      break;
    case AL_BYTE_OFFSET:
    case AL_SAMPLE_OFFSET:
    case AL_SEC_OFFSET: {
      const uint64_t bytes = querySourcePlayBytesLocked(source, s);
      if (param == AL_BYTE_OFFSET) {
        *value = static_cast<ALint>(bytes);
      } else {
        const ALuint bid = currentSourceBufferIdLocked(s);
        uint32_t bpf = 2u;
        uint32_t sr = 48000u;
        if (dxca::openal::validateObjectId(bid, kOpenAlBufferBase, DXCA_OPENAL_BUFFER_COUNT) &&
            gBuffers[bid].allocated) {
          if (gBuffers[bid].bytesPerFrame > 0u) {
            bpf = gBuffers[bid].bytesPerFrame;
          }
          if (gBuffers[bid].sampleRate > 0u) {
            sr = gBuffers[bid].sampleRate;
          }
        }
        const uint64_t frames = bpf > 0u ? (bytes / bpf) : 0u;
        *value = (param == AL_SAMPLE_OFFSET) ? static_cast<ALint>(frames)
                                             : static_cast<ALint>(frames / sr);
      }
      break;
    }
    case AL_BYTE_LENGTH_SOFT:
    case AL_SAMPLE_LENGTH_SOFT:
    case AL_SEC_LENGTH_SOFT: {
      uint64_t totalBytes = 0u;
      uint64_t totalFrames = 0u;
      double totalSec = 0.0;
      if (s.queueMode) {
        for (uint32_t i = 0u; i < s.fifoCount; ++i) {
          const ALuint bid = s.fifo[(s.fifoHead + i) % s.fifo.size()];
          if (dxca::openal::validateObjectId(bid, kOpenAlBufferBase, DXCA_OPENAL_BUFFER_COUNT) &&
              gBuffers[bid].allocated) {
            totalBytes += gBuffers[bid].byteSize;
            totalFrames += gBuffers[bid].frameCount;
            if (gBuffers[bid].sampleRate > 0u) {
              totalSec +=
                  static_cast<double>(gBuffers[bid].frameCount) / gBuffers[bid].sampleRate;
            }
          }
        }
      } else if (dxca::openal::validateObjectId(s.staticBufferId, kOpenAlBufferBase,
                                                DXCA_OPENAL_BUFFER_COUNT) &&
                 gBuffers[s.staticBufferId].allocated) {
        const BufferMeta& b = gBuffers[s.staticBufferId];
        totalBytes = b.byteSize;
        totalFrames = b.frameCount;
        if (b.sampleRate > 0u) totalSec = static_cast<double>(b.frameCount) / b.sampleRate;
      }
      if (param == AL_BYTE_LENGTH_SOFT) {
        *value = static_cast<ALint>(totalBytes);
      } else if (param == AL_SAMPLE_LENGTH_SOFT) {
        *value = static_cast<ALint>(totalFrames);
      } else {
        *value = static_cast<ALint>(totalSec);
      }
      break;
    }
    default:
      setAlError(AL_INVALID_ENUM);
      break;
  }
}

void __cdecl alGetSource3i(ALuint source, ALenum param, ALint* v1, ALint* v2, ALint* v3) {
  if (!v1 || !v2 || !v3) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  OalScopedLock oalLock;
  if (!dxca::openal::validateObjectId(source, kOpenAlVoiceBase, DXCA_OPENAL_VOICE_COUNT) ||
      !gSources[source].allocated) {
    setAlError(AL_INVALID_NAME);
    return;
  }
  const SourceMeta& s = gSources[source];
  if (param == AL_POSITION) {
    *v1 = static_cast<ALint>(s.pos[0]);
    *v2 = static_cast<ALint>(s.pos[1]);
    *v3 = static_cast<ALint>(s.pos[2]);
  } else if (param == AL_VELOCITY) {
    *v1 = static_cast<ALint>(s.vel[0]);
    *v2 = static_cast<ALint>(s.vel[1]);
    *v3 = static_cast<ALint>(s.vel[2]);
  } else if (param == AL_DIRECTION) {
    *v1 = static_cast<ALint>(s.direction[0]);
    *v2 = static_cast<ALint>(s.direction[1]);
    *v3 = static_cast<ALint>(s.direction[2]);
  } else {
    setAlError(AL_INVALID_ENUM);
  }
}

void __cdecl alGetSourceiv(ALuint source, ALenum param, ALint* values) {
  if (!values) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  if (param == AL_POSITION || param == AL_VELOCITY || param == AL_DIRECTION) {
    alGetSource3i(source, param, &values[0], &values[1], &values[2]);
    return;
  }
  alGetSourcei(source, param, values);
}

void __cdecl alGetSourcef(ALuint source, ALenum param, ALfloat* value) {
  if (!value) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  OalScopedLock oalLock;
  if (!dxca::openal::validateObjectId(source, kOpenAlVoiceBase, DXCA_OPENAL_VOICE_COUNT) ||
      !gSources[source].allocated) {
    setAlError(AL_INVALID_NAME);
    return;
  }
  const SourceMeta& s = gSources[source];
  switch (param) {
    case AL_GAIN:
      *value = s.gain;
      break;
    case AL_PITCH:
      *value = s.pitch;
      break;
    case AL_MIN_GAIN:
      *value = s.minGain;
      break;
    case AL_MAX_GAIN:
      *value = s.maxGain;
      break;
    case AL_REFERENCE_DISTANCE:
      *value = s.refDist;
      break;
    case AL_MAX_DISTANCE:
      *value = s.maxDist;
      break;
    case AL_ROLLOFF_FACTOR:
      *value = s.rolloff;
      break;
    case AL_CONE_INNER_ANGLE:
      *value = s.coneInnerAngle;
      break;
    case AL_CONE_OUTER_ANGLE:
      *value = s.coneOuterAngle;
      break;
    case AL_CONE_OUTER_GAIN:
      *value = s.coneOuterGain;
      break;
    case AL_CONE_OUTER_GAINHF:
      *value = s.coneOuterGainHf;
      break;
    case AL_AIR_ABSORPTION_FACTOR:
      *value = s.airAbsorptionFactor;
      break;
    case AL_ROOM_ROLLOFF_FACTOR:
      *value = s.roomRolloffFactor;
      break;
    case AL_SEC_OFFSET:
    case AL_SAMPLE_OFFSET:
    case AL_BYTE_OFFSET: {
      const uint64_t bytes = querySourcePlayBytesLocked(source, s);
      if (param == AL_BYTE_OFFSET) {
        *value = static_cast<ALfloat>(bytes);
      } else {
        const ALuint bid = currentSourceBufferIdLocked(s);
        uint32_t bpf = 2u;
        uint32_t sr = 48000u;
        if (dxca::openal::validateObjectId(bid, kOpenAlBufferBase, DXCA_OPENAL_BUFFER_COUNT) &&
            gBuffers[bid].allocated) {
          if (gBuffers[bid].bytesPerFrame > 0u) bpf = gBuffers[bid].bytesPerFrame;
          if (gBuffers[bid].sampleRate > 0u) sr = gBuffers[bid].sampleRate;
        }
        const double frames = bpf > 0u ? static_cast<double>(bytes) / bpf : 0.0;
        *value = (param == AL_SAMPLE_OFFSET) ? static_cast<ALfloat>(frames)
                                             : static_cast<ALfloat>(frames / sr);
      }
      break;
    }
    case AL_BYTE_LENGTH_SOFT:
    case AL_SAMPLE_LENGTH_SOFT:
    case AL_SEC_LENGTH_SOFT: {
      uint64_t totalBytes = 0u;
      uint64_t totalFrames = 0u;
      double totalSec = 0.0;
      if (s.queueMode) {
        for (uint32_t i = 0u; i < s.fifoCount; ++i) {
          const ALuint bid = s.fifo[(s.fifoHead + i) % s.fifo.size()];
          if (dxca::openal::validateObjectId(bid, kOpenAlBufferBase, DXCA_OPENAL_BUFFER_COUNT) &&
              gBuffers[bid].allocated) {
            totalBytes += gBuffers[bid].byteSize;
            totalFrames += gBuffers[bid].frameCount;
            if (gBuffers[bid].sampleRate > 0u) {
              totalSec +=
                  static_cast<double>(gBuffers[bid].frameCount) / gBuffers[bid].sampleRate;
            }
          }
        }
      } else if (dxca::openal::validateObjectId(s.staticBufferId, kOpenAlBufferBase,
                                                DXCA_OPENAL_BUFFER_COUNT) &&
                 gBuffers[s.staticBufferId].allocated) {
        const BufferMeta& b = gBuffers[s.staticBufferId];
        totalBytes = b.byteSize;
        totalFrames = b.frameCount;
        if (b.sampleRate > 0u) totalSec = static_cast<double>(b.frameCount) / b.sampleRate;
      }
      if (param == AL_BYTE_LENGTH_SOFT) {
        *value = static_cast<ALfloat>(totalBytes);
      } else if (param == AL_SAMPLE_LENGTH_SOFT) {
        *value = static_cast<ALfloat>(totalFrames);
      } else {
        *value = static_cast<ALfloat>(totalSec);
      }
      break;
    }
    default:
      setAlError(AL_INVALID_ENUM);
      break;
  }
}

void __cdecl alGetSource3f(ALuint source, ALenum param, ALfloat* v1, ALfloat* v2, ALfloat* v3) {
  if (!v1 || !v2 || !v3) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  OalScopedLock oalLock;
  if (!dxca::openal::validateObjectId(source, kOpenAlVoiceBase, DXCA_OPENAL_VOICE_COUNT) ||
      !gSources[source].allocated) {
    setAlError(AL_INVALID_NAME);
    return;
  }
  const SourceMeta& s = gSources[source];
  const float* ptr =
      param == AL_POSITION
          ? s.pos
          : (param == AL_VELOCITY ? s.vel : (param == AL_DIRECTION ? s.direction : nullptr));
  if (ptr) {
    *v1 = ptr[0];
    *v2 = ptr[1];
    *v3 = ptr[2];
  } else {
    setAlError(AL_INVALID_ENUM);
  }
}

void __cdecl alGetSourcefv(ALuint source, ALenum param, ALfloat* values) {
  if (!values) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  if (param == AL_POSITION || param == AL_VELOCITY || param == AL_DIRECTION) {
    alGetSource3f(source, param, values, values + 1, values + 2);
  } else {
    alGetSourcef(source, param, values);
  }
}

void __cdecl alGetSourcei64SOFT(ALuint source, ALenum param, ALint64SOFT* value) {
  if (!value) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  OalScopedLock oalLock;
  const ALenum prevErr = activeContext() ? activeContext()->lastError : gAlGlobalError;
  ALint tmp = 0;
  alGetSourcei(source, param, &tmp);
  const ALenum curErr = activeContext() ? activeContext()->lastError : gAlGlobalError;
  if (curErr == prevErr) {
    *value = static_cast<ALint64SOFT>(tmp);
  }
}

void __cdecl alGetSource3i64SOFT(
    ALuint source, ALenum param, ALint64SOFT* v1, ALint64SOFT* v2, ALint64SOFT* v3) {
  if (!v1 || !v2 || !v3) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  OalScopedLock oalLock;
  const ALenum prevErr = activeContext() ? activeContext()->lastError : gAlGlobalError;
  ALint t1 = 0, t2 = 0, t3 = 0;
  alGetSource3i(source, param, &t1, &t2, &t3);
  const ALenum curErr = activeContext() ? activeContext()->lastError : gAlGlobalError;
  if (curErr == prevErr) {
    *v1 = t1;
    *v2 = t2;
    *v3 = t3;
  }
}

void __cdecl alGetSourcei64vSOFT(ALuint source, ALenum param, ALint64SOFT* values) {
  if (!values) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  if (param == AL_SAMPLE_OFFSET_LATENCY_SOFT) {
    OalScopedLock oalLock;
    if (!dxca::openal::validateObjectId(source, kOpenAlVoiceBase, DXCA_OPENAL_VOICE_COUNT) ||
        !gSources[source].allocated) {
      setAlError(AL_INVALID_NAME);
      return;
    }
    const SourceMeta& s = gSources[source];
    const bool lb = isCurrentContextLoopback();
    double frames = 0.0;
    if (lb) {
      frames = (s.expectedState == AL_PLAYING || s.expectedState == AL_PAUSED)
                   ? std::max(0.0, s.loopbackFramePos)
                   : 0.0;
    } else {
      const uint64_t bytes = querySourcePlayBytesLocked(source, s);
      const ALuint bid = currentSourceBufferIdLocked(s);
      const uint32_t bpf =
          (dxca::openal::validateObjectId(bid, kOpenAlBufferBase, DXCA_OPENAL_BUFFER_COUNT) &&
           gBuffers[bid].allocated && gBuffers[bid].bytesPerFrame > 0u)
              ? gBuffers[bid].bytesPerFrame
              : 2u;
      frames = static_cast<double>(bytes) / static_cast<double>(bpf);
    }
    const double safeFrames = (std::isfinite(frames) && frames > 0.0) ? frames : 0.0;
    const double wholeD = std::floor(safeFrames);
    const double fracD = std::clamp(safeFrames - wholeD, 0.0, 0.999999999);
    const uint64_t wholeU = static_cast<uint64_t>(std::min(wholeD, 2147483647.0));
    const uint64_t fracU = static_cast<uint64_t>(fracD * 4294967296.0);
    values[0] = static_cast<ALint64SOFT>(dxca::openal::packSoftLatencyQ32(wholeU, fracU));
    values[1] = lb ? 0ll : static_cast<ALint64SOFT>(computeOutputLatencyNs());
    return;
  }
  if (param == AL_POSITION || param == AL_VELOCITY || param == AL_DIRECTION) {
    alGetSource3i64SOFT(source, param, values, values + 1, values + 2);
  } else {
    alGetSourcei64SOFT(source, param, values);
  }
}

void __cdecl alGetSourcedSOFT(ALuint source, ALenum param, ALdouble* value) {
  if (!value) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  OalScopedLock oalLock;
  const ALenum prevErr = activeContext() ? activeContext()->lastError : gAlGlobalError;
  ALfloat f = 0.0f;
  alGetSourcef(source, param, &f);
  const ALenum curErr = activeContext() ? activeContext()->lastError : gAlGlobalError;
  if (curErr == prevErr) {
    *value = static_cast<ALdouble>(f);
  }
}

void __cdecl alGetSource3dSOFT(
    ALuint source, ALenum param, ALdouble* v1, ALdouble* v2, ALdouble* v3) {
  if (!v1 || !v2 || !v3) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  OalScopedLock oalLock;
  const ALenum prevErr = activeContext() ? activeContext()->lastError : gAlGlobalError;
  ALfloat f1 = 0.0f, f2 = 0.0f, f3 = 0.0f;
  alGetSource3f(source, param, &f1, &f2, &f3);
  const ALenum curErr = activeContext() ? activeContext()->lastError : gAlGlobalError;
  if (curErr == prevErr) {
    *v1 = f1;
    *v2 = f2;
    *v3 = f3;
  }
}

void __cdecl alGetSourcedvSOFT(ALuint source, ALenum param, ALdouble* values) {
  if (!values) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  if (param == AL_SEC_OFFSET_LATENCY_SOFT) {
    OalScopedLock oalLock;
    if (!dxca::openal::validateObjectId(source, kOpenAlVoiceBase, DXCA_OPENAL_VOICE_COUNT) ||
        !gSources[source].allocated) {
      setAlError(AL_INVALID_NAME);
      return;
    }
    const SourceMeta& s = gSources[source];
    const bool lb = isCurrentContextLoopback();
    const ALuint bid = currentSourceBufferIdLocked(s);
    const bool validBuf =
        dxca::openal::validateObjectId(bid, kOpenAlBufferBase, DXCA_OPENAL_BUFFER_COUNT) &&
        gBuffers[bid].allocated;
    const uint32_t bpf = (validBuf && gBuffers[bid].bytesPerFrame > 0u) ? gBuffers[bid].bytesPerFrame : 2u;
    const uint32_t sr = (validBuf && gBuffers[bid].sampleRate > 0u) ? gBuffers[bid].sampleRate : 48000u;
    const double frames = lb
                              ? ((s.expectedState == AL_PLAYING || s.expectedState == AL_PAUSED)
                                     ? std::max(0.0, s.loopbackFramePos)
                                     : 0.0)
                              : static_cast<double>(querySourcePlayBytesLocked(source, s)) / bpf;
    values[0] = frames / static_cast<double>(sr);
    values[1] = lb ? 0.0 : static_cast<double>(computeOutputLatencyNs()) / 1.0e9;
    return;
  }
  if (param == AL_POSITION || param == AL_VELOCITY || param == AL_DIRECTION) {
    alGetSource3dSOFT(source, param, values, values + 1, values + 2);
  } else {
    alGetSourcedSOFT(source, param, values);
  }
}

void __cdecl alSourcePlay(ALuint source) {
  OalScopedLock oalLock;
  if (!dxca::openal::validateObjectId(source, kOpenAlVoiceBase, DXCA_OPENAL_VOICE_COUNT) ||
      !gSources[source].allocated) {
    setAlError(AL_INVALID_NAME);
    return;
  }
  SourceMeta& s = gSources[source];
  const ALenum curState = querySourceStateLocked(source, s);
  const bool hasAudio = s.queueMode ? (s.fifoCount > 0u) : (s.staticBufferId != 0u);
  if (curState == AL_INITIAL || curState == AL_STOPPED) {
    const auto lbPlay = dxca::openal::stepLoopback(
        s.fifoCount, (curState == AL_STOPPED ? 0u : s.loopbackQueueIdx),
        static_cast<uint64_t>(std::max(0.0, s.loopbackFramePos)), s.loopbackSeekPending, 0u, 0u);
    s.loopbackQueueIdx = static_cast<uint32_t>(lbPlay.queueIdx);
    s.loopbackFramePos = static_cast<double>(lbPlay.framePos);
    s.loopbackSeekPending = lbPlay.seekPending;
  }
  if (!isCurrentContextLoopback()) {
    if (s.queueMode && s.unixQueueCleared && s.fifoCount > 0u) {
      s.unqueuedTotal = s.nextQueueSeq;
      for (uint32_t i = 0u; i < s.fifoCount; ++i) {
        const uint32_t idx = (s.fifoHead + i) % kMaxSourceFifo;
        ++s.nextQueueSeq;
        DxcaCmdVoiceBufferPayload q{s.fifo[idx], s.nextQueueSeq};
        winedxca_submit_packet(DXCA_CMD_VOICE_QUEUE_BUFFER, source, &q, sizeof(q), 1, nullptr);
      }
    }
    uint32_t seq = 0u;
    winedxca_submit_packet(DXCA_CMD_VOICE_PLAY, source, nullptr, 0u, 1, &seq);
    s.lastLifecycleSeq = seq;
  }
  const auto qs = dxca::openal::stepQueueShadow(
      2u, s.fifoCount, s.nextQueueSeq, s.unqueuedTotal, s.optimisticStop, s.optimisticStopSeq,
      s.unixQueueCleared, 0u);
  s.optimisticStop = qs.optimisticStop;
  s.optimisticStopSeq = static_cast<uint32_t>(qs.optimisticStopSeq);
  s.unixQueueCleared = qs.unixQueueCleared;
  s.expectedState = static_cast<ALenum>(
      dxca::openal::stepSourceState(static_cast<uint32_t>(curState), 0u, hasAudio));
}

void __cdecl alSourceStop(ALuint source) {
  OalScopedLock oalLock;
  if (!dxca::openal::validateObjectId(source, kOpenAlVoiceBase, DXCA_OPENAL_VOICE_COUNT) ||
      !gSources[source].allocated) {
    setAlError(AL_INVALID_NAME);
    return;
  }
  SourceMeta& s = gSources[source];
  if (!isCurrentContextLoopback()) {
    uint32_t seq = 0u;
    winedxca_submit_packet(DXCA_CMD_VOICE_STOP, source, nullptr, 0u, 1, &seq);
    s.lastLifecycleSeq = seq;
  }
  const auto lbStop = dxca::openal::stepLoopback(
      s.fifoCount, s.loopbackQueueIdx, static_cast<uint64_t>(std::max(0.0, s.loopbackFramePos)),
      s.loopbackSeekPending, 3u, 0u);
  s.loopbackQueueIdx = static_cast<uint32_t>(lbStop.queueIdx);
  s.loopbackFramePos = static_cast<double>(lbStop.framePos);
  s.loopbackSeekPending = lbStop.seekPending;
  s.expectedState = static_cast<ALenum>(
      dxca::openal::stepSourceState(static_cast<uint32_t>(s.expectedState), 1u, false));
  if (s.queueMode) {
    const auto qs = dxca::openal::stepQueueShadow(
        1u, s.fifoCount, s.nextQueueSeq, s.unqueuedTotal, s.optimisticStop, s.optimisticStopSeq,
        s.unixQueueCleared, 0u);
    s.optimisticStop = qs.optimisticStop;
    s.optimisticStopSeq = static_cast<uint32_t>(qs.optimisticStopSeq);
    s.unixQueueCleared = qs.unixQueueCleared;
  }
}

void __cdecl alSourcePause(ALuint source) {
  OalScopedLock oalLock;
  if (!dxca::openal::validateObjectId(source, kOpenAlVoiceBase, DXCA_OPENAL_VOICE_COUNT) ||
      !gSources[source].allocated) {
    setAlError(AL_INVALID_NAME);
    return;
  }
  SourceMeta& s = gSources[source];
  const ALenum curState = querySourceStateLocked(source, s);
  if (!isCurrentContextLoopback()) {
    uint32_t seq = 0u;
    winedxca_submit_packet(DXCA_CMD_VOICE_PAUSE, source, nullptr, 0u, 1, &seq);
    s.lastLifecycleSeq = seq;
  }
  s.expectedState = static_cast<ALenum>(
      dxca::openal::stepSourceState(static_cast<uint32_t>(curState), 2u, false));
}

void __cdecl alSourceRewind(ALuint source) {
  OalScopedLock oalLock;
  if (!dxca::openal::validateObjectId(source, kOpenAlVoiceBase, DXCA_OPENAL_VOICE_COUNT) ||
      !gSources[source].allocated) {
    setAlError(AL_INVALID_NAME);
    return;
  }
  SourceMeta& s = gSources[source];
  const auto lbRew = dxca::openal::stepLoopback(
      s.fifoCount, s.loopbackQueueIdx, static_cast<uint64_t>(std::max(0.0, s.loopbackFramePos)),
      s.loopbackSeekPending, 5u, 0u);
  s.loopbackQueueIdx = static_cast<uint32_t>(lbRew.queueIdx);
  s.loopbackFramePos = static_cast<double>(lbRew.framePos);
  s.loopbackSeekPending = lbRew.seekPending;
  if (!isCurrentContextLoopback()) {
    if (s.queueMode) {
      winedxca_submit_packet(DXCA_CMD_VOICE_STOP, source, nullptr, 0u, 1, nullptr);
      s.unixQueueCleared = true;
      s.unqueuedTotal = s.nextQueueSeq;
    }
    uint32_t seq = 0u;
    winedxca_submit_packet(DXCA_CMD_VOICE_REWIND, source, nullptr, 0u, 1, &seq);
    s.lastLifecycleSeq = seq;
  }
  const auto qs = dxca::openal::stepQueueShadow(
      3u, s.fifoCount, s.nextQueueSeq, s.unqueuedTotal, s.optimisticStop, s.optimisticStopSeq,
      s.unixQueueCleared, 0u);
  s.optimisticStop = qs.optimisticStop;
  s.optimisticStopSeq = static_cast<uint32_t>(qs.optimisticStopSeq);
  if (!s.queueMode) {
    s.unixQueueCleared = qs.unixQueueCleared;
  }
  s.expectedState = static_cast<ALenum>(
      dxca::openal::stepSourceState(static_cast<uint32_t>(s.expectedState), 3u, false));
}

void __cdecl alSourcePlayv(ALsizei n, const ALuint* sources) {
  const uint32_t bv = dxca::openal::validateBatchCount(n, sources != nullptr);
  if (bv == 2u) { setAlError(AL_INVALID_VALUE); return; }
  if (bv == 1u) return;
  OalScopedLock oalLock;
  for (ALsizei i = 0; i < n; ++i) {
    if (!dxca::openal::validateObjectId(sources[i], kOpenAlVoiceBase, DXCA_OPENAL_VOICE_COUNT) ||
        !gSources[sources[i]].allocated) {
      setAlError(AL_INVALID_NAME);
      return;
    }
  }
  OalBatchGuard batch;
  for (ALsizei i = 0; i < n; ++i) alSourcePlay(sources[i]);
}
void __cdecl alSourceStopv(ALsizei n, const ALuint* sources) {
  const uint32_t bv = dxca::openal::validateBatchCount(n, sources != nullptr);
  if (bv == 2u) { setAlError(AL_INVALID_VALUE); return; }
  if (bv == 1u) return;
  OalScopedLock oalLock;
  for (ALsizei i = 0; i < n; ++i) {
    if (!dxca::openal::validateObjectId(sources[i], kOpenAlVoiceBase, DXCA_OPENAL_VOICE_COUNT) ||
        !gSources[sources[i]].allocated) {
      setAlError(AL_INVALID_NAME);
      return;
    }
  }
  OalBatchGuard batch;
  for (ALsizei i = 0; i < n; ++i) alSourceStop(sources[i]);
}
void __cdecl alSourcePausev(ALsizei n, const ALuint* sources) {
  const uint32_t bv = dxca::openal::validateBatchCount(n, sources != nullptr);
  if (bv == 2u) { setAlError(AL_INVALID_VALUE); return; }
  if (bv == 1u) return;
  OalScopedLock oalLock;
  for (ALsizei i = 0; i < n; ++i) {
    if (!dxca::openal::validateObjectId(sources[i], kOpenAlVoiceBase, DXCA_OPENAL_VOICE_COUNT) ||
        !gSources[sources[i]].allocated) {
      setAlError(AL_INVALID_NAME);
      return;
    }
  }
  OalBatchGuard batch;
  for (ALsizei i = 0; i < n; ++i) alSourcePause(sources[i]);
}
void __cdecl alSourceRewindv(ALsizei n, const ALuint* sources) {
  const uint32_t bv = dxca::openal::validateBatchCount(n, sources != nullptr);
  if (bv == 2u) { setAlError(AL_INVALID_VALUE); return; }
  if (bv == 1u) return;
  OalScopedLock oalLock;
  for (ALsizei i = 0; i < n; ++i) {
    if (!dxca::openal::validateObjectId(sources[i], kOpenAlVoiceBase, DXCA_OPENAL_VOICE_COUNT) ||
        !gSources[sources[i]].allocated) {
      setAlError(AL_INVALID_NAME);
      return;
    }
  }
  OalBatchGuard batch;
  for (ALsizei i = 0; i < n; ++i) alSourceRewind(sources[i]);
}

void __cdecl alSourceQueueBuffers(ALuint source, ALsizei nb, const ALuint* buffers) {
  const uint32_t bv = dxca::openal::validateBatchCount(nb, buffers != nullptr);
  if (bv == 2u) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  OalScopedLock oalLock;
  if (!dxca::openal::validateObjectId(source, kOpenAlVoiceBase, DXCA_OPENAL_VOICE_COUNT) ||
      !gSources[source].allocated) {
    setAlError(AL_INVALID_NAME);
    return;
  }
  if (bv == 1u) {
    return;
  }
  SourceMeta& s = gSources[source];
  const uint32_t qv = dxca::openal::validateQueueBuffers(
      s.queueMode, s.staticBufferId, s.fifoCount, static_cast<uint32_t>(nb), kMaxSourceFifo);
  if (qv == 1u) {
    setAlError(AL_INVALID_OPERATION);
    return;
  }
  if (qv == 2u) {
    setAlError(AL_OUT_OF_MEMORY);
    return;
  }
  for (ALsizei i = 0; i < nb; ++i) {
    const ALuint bid = buffers[i];
    if (!dxca::openal::validateObjectId(bid, kOpenAlBufferBase, DXCA_OPENAL_BUFFER_COUNT) ||
        !gBuffers[bid].allocated) {
      setAlError(AL_INVALID_NAME);
      return;
    }
  }

  s.queueMode = true;
  s.staticBufferId = 0u;
  if (s.fifoCount == 0u) {
    s.unixQueueCleared = false;
    s.optimisticStop = false;
    s.optimisticStopSeq = 0u;
  }
  const bool lb = isCurrentContextLoopback();
  const auto qs = dxca::openal::stepQueueShadow(
      0u, s.fifoCount, s.nextQueueSeq, s.unqueuedTotal, s.optimisticStop, s.optimisticStopSeq,
      s.unixQueueCleared, static_cast<uint32_t>(nb));
  for (ALsizei i = 0; i < nb; ++i) {
    const uint32_t tail = (s.fifoHead + s.fifoCount) % kMaxSourceFifo;
    s.fifo[tail] = buffers[i];
    ++s.fifoCount;
    attachBufferRefLocked(buffers[i]);
    if (!s.unixQueueCleared && !lb) {
      const uint32_t qSeq = ++s.nextQueueSeq;
      DxcaCmdVoiceBufferPayload q{buffers[i], qSeq};
      winedxca_submit_packet(DXCA_CMD_VOICE_QUEUE_BUFFER, source, &q, sizeof(q), 1, nullptr);
    }
  }
  s.optimisticStop = qs.optimisticStop;
  s.optimisticStopSeq = static_cast<uint32_t>(qs.optimisticStopSeq);
  s.unixQueueCleared = qs.unixQueueCleared;
}

void __cdecl alSourceUnqueueBuffers(ALuint source, ALsizei nb, ALuint* buffers) {
  const uint32_t bv = dxca::openal::validateBatchCount(nb, buffers != nullptr);
  if (bv == 2u) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  OalScopedLock oalLock;
  if (!dxca::openal::validateObjectId(source, kOpenAlVoiceBase, DXCA_OPENAL_VOICE_COUNT) ||
      !gSources[source].allocated) {
    setAlError(AL_INVALID_NAME);
    return;
  }
  if (bv == 1u) {
    return;
  }
  SourceMeta& s = gSources[source];
  const uint32_t processed = computeProcessedCountLocked(source, s);
  if (static_cast<uint32_t>(nb) > processed) {
    setAlError(AL_INVALID_VALUE);
    return;
  }

  const uint32_t prevFifoCount = s.fifoCount;
  for (ALsizei i = 0; i < nb; ++i) {
    const ALuint bid = s.fifo[s.fifoHead];
    buffers[i] = bid;
    detachBufferRefLocked(bid);
    s.fifoHead = (s.fifoHead + 1u) % kMaxSourceFifo;
  }
  const auto lbUnq = dxca::openal::stepLoopback(
      prevFifoCount, s.loopbackQueueIdx, static_cast<uint64_t>(std::max(0.0, s.loopbackFramePos)),
      s.loopbackSeekPending, 4u, static_cast<uint64_t>(nb));
  s.loopbackQueueIdx = static_cast<uint32_t>(lbUnq.queueIdx);
  s.loopbackSeekPending = lbUnq.seekPending;
  const auto qs = dxca::openal::stepQueueShadow(
      4u, prevFifoCount, s.nextQueueSeq, s.unqueuedTotal, s.optimisticStop, s.optimisticStopSeq,
      s.unixQueueCleared, static_cast<uint32_t>(nb));
  s.fifoCount = static_cast<uint32_t>(qs.fifoCount);
  s.unqueuedTotal = static_cast<uint32_t>(qs.unqueuedTotal);
  s.optimisticStop = qs.optimisticStop;
  s.optimisticStopSeq = static_cast<uint32_t>(qs.optimisticStopSeq);
  s.unixQueueCleared = qs.unixQueueCleared;
}

// ============================================================================
// ALC_EXT_EFX: Effects, Filters, and Auxiliary Effect Slots
// ============================================================================

void __cdecl alGenEffects(ALsizei n, ALuint* effects) {
  OalScopedLock oalLock;
  ALsizei avail = 0;
  for (uint32_t i = kOpenAlEffectBase; i < kOpenAlEffectEnd && avail < n; ++i) {
    if (!gEffects[i].allocated) ++avail;
  }
  const uint32_t gv = dxca::openal::validateGenCount(n, avail, effects != nullptr);
  if (gv == 1u) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  if (gv == 2u) {
    setAlError(AL_OUT_OF_MEMORY);
    return;
  }
  ALsizei found = 0;
  for (uint32_t i = kOpenAlEffectBase; i < kOpenAlEffectEnd && found < n; ++i) {
    if (!gEffects[i].allocated) {
      gEffects[i] = EffectMeta{};
      gEffects[i].allocated = true;
      effects[found++] = i;
    }
  }
}

void __cdecl alDeleteEffects(ALsizei n, const ALuint* effects) {
  const uint32_t bv = dxca::openal::validateBatchCount(n, effects != nullptr);
  if (bv == 2u) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  if (bv == 1u) {
    return;
  }
  OalScopedLock oalLock;
  for (ALsizei i = 0; i < n; ++i) {
    const ALuint eid = effects[i];
    if (eid == 0u) {
      continue;
    }
    const bool inRange = dxca::openal::validateObjectId(eid, kOpenAlEffectBase, DXCA_OPENAL_EFFECT_COUNT);
    bool inUse = false;
    for (uint32_t s = kOpenAlAuxSlotBase; s < kOpenAlAuxSlotEnd && !inUse; ++s) {
      if (gAuxSlots[s].allocated && gAuxSlots[s].effectId == eid) inUse = true;
    }
    const uint32_t dv = dxca::openal::validateDeleteResource(
        eid, kOpenAlEffectBase, DXCA_OPENAL_EFFECT_COUNT,
        inRange ? gEffects[eid].allocated : false, inUse);
    if (dv == 1u) {
      setAlError(AL_INVALID_NAME);
      return;
    }
    if (dv == 2u) {
      setAlError(AL_INVALID_OPERATION);
      return;
    }
    for (ALsizei j = 0; j < i; ++j) {
      if (effects[j] == eid) {
        setAlError(AL_INVALID_NAME);
        return;
      }
    }
  }
  for (ALsizei i = 0; i < n; ++i) {
    const ALuint eid = effects[i];
    if (eid == 0u || !gEffects[eid].allocated) {
      continue;
    }
    gEffects[eid] = EffectMeta{};
    pushEffectPacketLocked(eid, gEffects[eid]);
  }
}

ALboolean __cdecl alIsEffect(ALuint effect) {
  OalScopedLock oalLock;
  return (dxca::openal::validateObjectId(effect, kOpenAlEffectBase, DXCA_OPENAL_EFFECT_COUNT) &&
          gEffects[effect].allocated)
             ? AL_TRUE
             : AL_FALSE;
}

void __cdecl alEffecti(ALuint effect, ALenum param, ALint iValue) {
  OalScopedLock oalLock;
  if (!dxca::openal::validateObjectId(effect, kOpenAlEffectBase, DXCA_OPENAL_EFFECT_COUNT) ||
      !gEffects[effect].allocated) {
    setAlError(AL_INVALID_NAME);
    return;
  }
  EffectMeta& e = gEffects[effect];
  if (param == AL_EFFECT_TYPE) {
    if (!dxca::openal::validateEffectType(static_cast<uint32_t>(iValue))) {
      setAlError(AL_INVALID_VALUE);
      return;
    }
    e = EffectMeta{};
    e.allocated = true;
    e.type = iValue;
    pushEffectPacketLocked(effect, e);
    return;
  }
  const auto ev = dxca::openal::validateEffectIntParam(
      static_cast<uint32_t>(e.type), static_cast<uint32_t>(param), iValue);
  if (ev.code == 1u) {
    setAlError(AL_INVALID_ENUM);
    return;
  }
  if (ev.code == 2u) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  const ALint v = static_cast<ALint>(ev.clampedVal);
  if ((e.type == AL_EFFECT_REVERB && param == AL_REVERB_DECAY_HFLIMIT) ||
      (e.type == AL_EFFECT_EAXREVERB && param == AL_EAXREVERB_DECAY_HFLIMIT)) {
    e.decayHfLimit = v ? AL_TRUE : AL_FALSE;
  } else if (e.type == AL_EFFECT_CHORUS && param == AL_CHORUS_WAVEFORM) {
    e.chorusWaveform = v;
  } else if (e.type == AL_EFFECT_CHORUS && param == AL_CHORUS_PHASE) {
    e.chorusPhase = v;
  } else if (e.type == AL_EFFECT_FLANGER && param == AL_FLANGER_WAVEFORM) {
    e.flangerWaveform = v;
  } else if (e.type == AL_EFFECT_FLANGER && param == AL_FLANGER_PHASE) {
    e.flangerPhase = v;
  } else if (e.type == AL_EFFECT_RING_MODULATOR && param == AL_RING_MODULATOR_WAVEFORM) {
    e.ringModWaveform = v;
  } else if (e.type == AL_EFFECT_COMPRESSOR && param == AL_COMPRESSOR_ONOFF) {
    e.compressorOnOff = v;
  } else if (e.type == AL_EFFECT_FREQUENCY_SHIFTER && param == AL_FREQUENCY_SHIFTER_LEFT_DIRECTION) {
    e.freqShifterLeftDir = v;
  } else if (e.type == AL_EFFECT_FREQUENCY_SHIFTER && param == AL_FREQUENCY_SHIFTER_RIGHT_DIRECTION) {
    e.freqShifterRightDir = v;
  } else if (e.type == AL_EFFECT_VOCAL_MORPHER && param == AL_VOCAL_MORPHER_PHONEMEA) {
    e.vocalMorpherPhonemeA = v;
  } else if (e.type == AL_EFFECT_VOCAL_MORPHER && param == AL_VOCAL_MORPHER_PHONEMEA_COARSE_TUNING) {
    e.vocalMorpherPhonemeACoarse = v;
  } else if (e.type == AL_EFFECT_VOCAL_MORPHER && param == AL_VOCAL_MORPHER_PHONEMEB) {
    e.vocalMorpherPhonemeB = v;
  } else if (e.type == AL_EFFECT_VOCAL_MORPHER && param == AL_VOCAL_MORPHER_PHONEMEB_COARSE_TUNING) {
    e.vocalMorpherPhonemeBCoarse = v;
  } else if (e.type == AL_EFFECT_VOCAL_MORPHER && param == AL_VOCAL_MORPHER_WAVEFORM) {
    e.vocalMorpherWaveform = v;
  } else if (e.type == AL_EFFECT_PITCH_SHIFTER && param == AL_PITCH_SHIFTER_COARSE_TUNE) {
    e.pitchShifterCoarseTune = v;
  } else if (e.type == AL_EFFECT_PITCH_SHIFTER && param == AL_PITCH_SHIFTER_FINE_TUNE) {
    e.pitchShifterFineTune = v;
  }
  pushEffectPacketLocked(effect, e);
}

void __cdecl alEffectiv(ALuint effect, ALenum param, const ALint* piValues) {
  if (!piValues) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  alEffecti(effect, param, piValues[0]);
}

void __cdecl alEffectf(ALuint effect, ALenum param, ALfloat flValue) {
  OalScopedLock oalLock;
  if (!dxca::openal::validateObjectId(effect, kOpenAlEffectBase, DXCA_OPENAL_EFFECT_COUNT) ||
      !gEffects[effect].allocated) {
    setAlError(AL_INVALID_NAME);
    return;
  }
  EffectMeta& e = gEffects[effect];
  const uint32_t fv = dxca::openal::validateEffectFloatParam(
      static_cast<uint32_t>(e.type), static_cast<uint32_t>(param), flValue);
  if (fv == 1u) {
    setAlError(AL_INVALID_ENUM);
    return;
  }
  if (fv == 2u) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  if (e.type == AL_EFFECT_REVERB) {
    switch (param) {
      case AL_REVERB_DENSITY: e.density = flValue; break;
      case AL_REVERB_DIFFUSION: e.diffusion = flValue; break;
      case AL_REVERB_GAIN: e.gain = flValue; break;
      case AL_REVERB_GAINHF: e.gainHf = flValue; break;
      case AL_REVERB_DECAY_TIME: e.decayTime = flValue; break;
      case AL_REVERB_DECAY_HFRATIO: e.decayHfRatio = flValue; break;
      case AL_REVERB_REFLECTIONS_GAIN: e.reflectionsGain = flValue; break;
      case AL_REVERB_REFLECTIONS_DELAY: e.reflectionsDelay = flValue; break;
      case AL_REVERB_LATE_REVERB_GAIN: e.lateReverbGain = flValue; break;
      case AL_REVERB_LATE_REVERB_DELAY: e.lateReverbDelay = flValue; break;
      case AL_REVERB_AIR_ABSORPTION_GAINHF: e.airAbsorptionGainHf = flValue; break;
      case AL_REVERB_ROOM_ROLLOFF_FACTOR: e.roomRolloffFactor = flValue; break;
      default:
        setAlError(AL_INVALID_ENUM);
        return;
    }
  } else if (e.type == AL_EFFECT_EAXREVERB) {
    switch (param) {
      case AL_EAXREVERB_DENSITY: e.density = flValue; break;
      case AL_EAXREVERB_DIFFUSION: e.diffusion = flValue; break;
      case AL_EAXREVERB_GAIN: e.gain = flValue; break;
      case AL_EAXREVERB_GAINHF: e.gainHf = flValue; break;
      case AL_EAXREVERB_GAINLF: e.gainLf = flValue; break;
      case AL_EAXREVERB_DECAY_TIME: e.decayTime = flValue; break;
      case AL_EAXREVERB_DECAY_HFRATIO: e.decayHfRatio = flValue; break;
      case AL_EAXREVERB_DECAY_LFRATIO: e.decayLfRatio = flValue; break;
      case AL_EAXREVERB_REFLECTIONS_GAIN: e.reflectionsGain = flValue; break;
      case AL_EAXREVERB_REFLECTIONS_DELAY: e.reflectionsDelay = flValue; break;
      case AL_EAXREVERB_LATE_REVERB_GAIN: e.lateReverbGain = flValue; break;
      case AL_EAXREVERB_LATE_REVERB_DELAY: e.lateReverbDelay = flValue; break;
      case AL_EAXREVERB_ECHO_TIME: e.echoTime = flValue; break;
      case AL_EAXREVERB_ECHO_DEPTH: e.echoDepth = flValue; break;
      case AL_EAXREVERB_MODULATION_TIME: e.modTime = flValue; break;
      case AL_EAXREVERB_MODULATION_DEPTH: e.modDepth = flValue; break;
      case AL_EAXREVERB_AIR_ABSORPTION_GAINHF: e.airAbsorptionGainHf = flValue; break;
      case AL_EAXREVERB_HFREFERENCE: e.hfReference = flValue; break;
      case AL_EAXREVERB_LFREFERENCE: e.lfReference = flValue; break;
      case AL_EAXREVERB_ROOM_ROLLOFF_FACTOR: e.roomRolloffFactor = flValue; break;
      default:
        setAlError(AL_INVALID_ENUM);
        return;
    }
  } else if (e.type == AL_EFFECT_ECHO) {
    switch (param) {
      case AL_ECHO_DELAY: e.echoDelay = flValue; break;
      case AL_ECHO_LRDELAY: e.echoLrDelay = flValue; break;
      case AL_ECHO_DAMPING: e.echoDamping = flValue; break;
      case AL_ECHO_FEEDBACK: e.echoFeedback = flValue; break;
      case AL_ECHO_SPREAD: e.echoSpread = flValue; break;
      default:
        setAlError(AL_INVALID_ENUM);
        return;
    }
  } else if (e.type == AL_EFFECT_CHORUS) {
    switch (param) {
      case AL_CHORUS_RATE: e.chorusRate = flValue; break;
      case AL_CHORUS_DEPTH: e.chorusDepth = flValue; break;
      case AL_CHORUS_FEEDBACK: e.chorusFeedback = flValue; break;
      case AL_CHORUS_DELAY: e.chorusDelay = flValue; break;
      default:
        setAlError(AL_INVALID_ENUM);
        return;
    }
  } else if (e.type == AL_EFFECT_FLANGER) {
    switch (param) {
      case AL_FLANGER_RATE: e.flangerRate = flValue; break;
      case AL_FLANGER_DEPTH: e.flangerDepth = flValue; break;
      case AL_FLANGER_FEEDBACK: e.flangerFeedback = flValue; break;
      case AL_FLANGER_DELAY: e.flangerDelay = flValue; break;
      default:
        setAlError(AL_INVALID_ENUM);
        return;
    }
  } else if (e.type == AL_EFFECT_DISTORTION) {
    switch (param) {
      case AL_DISTORTION_EDGE: e.distEdge = flValue; break;
      case AL_DISTORTION_GAIN: e.distGain = flValue; break;
      case AL_DISTORTION_LOWPASS_CUTOFF: e.distLowpassCutoff = flValue; break;
      case AL_DISTORTION_EQCENTER: e.distEqCenter = flValue; break;
      case AL_DISTORTION_EQBANDWIDTH: e.distEqBandwidth = flValue; break;
      default:
        setAlError(AL_INVALID_ENUM);
        return;
    }
  } else if (e.type == AL_EFFECT_EQUALIZER) {
    switch (param) {
      case AL_EQUALIZER_LOW_GAIN: e.eqLowGain = flValue; break;
      case AL_EQUALIZER_LOW_CUTOFF: e.eqLowCutoff = flValue; break;
      case AL_EQUALIZER_MID1_GAIN: e.eqMid1Gain = flValue; break;
      case AL_EQUALIZER_MID1_CENTER: e.eqMid1Center = flValue; break;
      case AL_EQUALIZER_MID1_WIDTH: e.eqMid1Width = flValue; break;
      case AL_EQUALIZER_MID2_GAIN: e.eqMid2Gain = flValue; break;
      case AL_EQUALIZER_MID2_CENTER: e.eqMid2Center = flValue; break;
      case AL_EQUALIZER_MID2_WIDTH: e.eqMid2Width = flValue; break;
      case AL_EQUALIZER_HIGH_GAIN: e.eqHighGain = flValue; break;
      case AL_EQUALIZER_HIGH_CUTOFF: e.eqHighCutoff = flValue; break;
      default:
        setAlError(AL_INVALID_ENUM);
        return;
    }
  } else if (e.type == AL_EFFECT_AUTOWAH) {
    switch (param) {
      case AL_AUTOWAH_ATTACK_TIME: e.autowahAttack = flValue; break;
      case AL_AUTOWAH_RELEASE_TIME: e.autowahRelease = flValue; break;
      case AL_AUTOWAH_RESONANCE: e.autowahResonance = flValue; break;
      case AL_AUTOWAH_PEAK_GAIN: e.autowahPeakGain = flValue; break;
      default:
        setAlError(AL_INVALID_ENUM);
        return;
    }
  } else if (e.type == AL_EFFECT_RING_MODULATOR) {
    switch (param) {
      case AL_RING_MODULATOR_FREQUENCY: e.ringModFreq = flValue; break;
      case AL_RING_MODULATOR_HIGHPASS_CUTOFF: e.ringModHighpassCutoff = flValue; break;
      default:
        setAlError(AL_INVALID_ENUM);
        return;
    }
  } else if (e.type == AL_EFFECT_FREQUENCY_SHIFTER && param == AL_FREQUENCY_SHIFTER_FREQUENCY) {
    e.freqShifterFreq = flValue;
  } else if (e.type == AL_EFFECT_VOCAL_MORPHER && param == AL_VOCAL_MORPHER_RATE) {
    e.vocalMorpherRate = flValue;
  } else if ((e.type == AL_EFFECT_DEDICATED_LOW_FREQUENCY_EFFECT ||
              e.type == AL_EFFECT_DEDICATED_DIALOGUE) &&
             param == AL_DEDICATED_GAIN) {
    e.dedicatedGain = flValue;
  } else {
    setAlError(AL_INVALID_ENUM);
    return;
  }
  pushEffectPacketLocked(effect, e);
}

void __cdecl alEffectfv(ALuint effect, ALenum param, const ALfloat* pflValues) {
  if (!pflValues) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  {
    OalScopedLock oalLock;
    if (!dxca::openal::validateObjectId(effect, kOpenAlEffectBase, DXCA_OPENAL_EFFECT_COUNT) ||
        !gEffects[effect].allocated) {
      setAlError(AL_INVALID_NAME);
      return;
    }
    EffectMeta& e = gEffects[effect];
    if (e.type == AL_EFFECT_EAXREVERB &&
        (param == AL_EAXREVERB_REFLECTIONS_PAN || param == AL_EAXREVERB_LATE_REVERB_PAN)) {
      if (!std::isfinite(pflValues[0]) || !std::isfinite(pflValues[1]) ||
          !std::isfinite(pflValues[2])) {
        setAlError(AL_INVALID_VALUE);
        return;
      }
      float* dst =
          (param == AL_EAXREVERB_REFLECTIONS_PAN) ? e.reflectionsPan : e.lateReverbPan;
      std::memcpy(dst, pflValues, sizeof(float) * 3u);
      pushEffectPacketLocked(effect, e);
      return;
    }
  }
  alEffectf(effect, param, pflValues[0]);
}

void __cdecl alGetEffecti(ALuint effect, ALenum param, ALint* piValue) {
  if (!piValue) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  EffectMeta e{};
  {
    OalScopedLock oalLock;
    if (!dxca::openal::validateObjectId(effect, kOpenAlEffectBase, DXCA_OPENAL_EFFECT_COUNT) ||
        !gEffects[effect].allocated) {
      setAlError(AL_INVALID_NAME);
      return;
    }
    e = gEffects[effect];
  }
  if (param == AL_EFFECT_TYPE) {
    *piValue = e.type;
  } else if ((e.type == AL_EFFECT_REVERB && param == AL_REVERB_DECAY_HFLIMIT) ||
             (e.type == AL_EFFECT_EAXREVERB && param == AL_EAXREVERB_DECAY_HFLIMIT)) {
    *piValue = e.decayHfLimit;
  } else if (e.type == AL_EFFECT_CHORUS && param == AL_CHORUS_WAVEFORM) {
    *piValue = e.chorusWaveform;
  } else if (e.type == AL_EFFECT_CHORUS && param == AL_CHORUS_PHASE) {
    *piValue = e.chorusPhase;
  } else if (e.type == AL_EFFECT_FLANGER && param == AL_FLANGER_WAVEFORM) {
    *piValue = e.flangerWaveform;
  } else if (e.type == AL_EFFECT_FLANGER && param == AL_FLANGER_PHASE) {
    *piValue = e.flangerPhase;
  } else if (e.type == AL_EFFECT_RING_MODULATOR && param == AL_RING_MODULATOR_WAVEFORM) {
    *piValue = e.ringModWaveform;
  } else if (e.type == AL_EFFECT_COMPRESSOR && param == AL_COMPRESSOR_ONOFF) {
    *piValue = e.compressorOnOff;
  } else if (e.type == AL_EFFECT_FREQUENCY_SHIFTER && param == AL_FREQUENCY_SHIFTER_LEFT_DIRECTION) {
    *piValue = e.freqShifterLeftDir;
  } else if (e.type == AL_EFFECT_FREQUENCY_SHIFTER && param == AL_FREQUENCY_SHIFTER_RIGHT_DIRECTION) {
    *piValue = e.freqShifterRightDir;
  } else if (e.type == AL_EFFECT_VOCAL_MORPHER && param == AL_VOCAL_MORPHER_PHONEMEA) {
    *piValue = e.vocalMorpherPhonemeA;
  } else if (e.type == AL_EFFECT_VOCAL_MORPHER && param == AL_VOCAL_MORPHER_PHONEMEA_COARSE_TUNING) {
    *piValue = e.vocalMorpherPhonemeACoarse;
  } else if (e.type == AL_EFFECT_VOCAL_MORPHER && param == AL_VOCAL_MORPHER_PHONEMEB) {
    *piValue = e.vocalMorpherPhonemeB;
  } else if (e.type == AL_EFFECT_VOCAL_MORPHER && param == AL_VOCAL_MORPHER_PHONEMEB_COARSE_TUNING) {
    *piValue = e.vocalMorpherPhonemeBCoarse;
  } else if (e.type == AL_EFFECT_VOCAL_MORPHER && param == AL_VOCAL_MORPHER_WAVEFORM) {
    *piValue = e.vocalMorpherWaveform;
  } else if (e.type == AL_EFFECT_PITCH_SHIFTER && param == AL_PITCH_SHIFTER_COARSE_TUNE) {
    *piValue = e.pitchShifterCoarseTune;
  } else if (e.type == AL_EFFECT_PITCH_SHIFTER && param == AL_PITCH_SHIFTER_FINE_TUNE) {
    *piValue = e.pitchShifterFineTune;
  } else {
    setAlError(AL_INVALID_ENUM);
  }
}

void __cdecl alGetEffectiv(ALuint effect, ALenum param, ALint* piValues) {
  alGetEffecti(effect, param, piValues);
}

void __cdecl alGetEffectf(ALuint effect, ALenum param, ALfloat* pflValue) {
  if (!pflValue) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  EffectMeta e{};
  {
    OalScopedLock oalLock;
    if (!dxca::openal::validateObjectId(effect, kOpenAlEffectBase, DXCA_OPENAL_EFFECT_COUNT) ||
        !gEffects[effect].allocated) {
      setAlError(AL_INVALID_NAME);
      return;
    }
    e = gEffects[effect];
  }
  if (e.type == AL_EFFECT_REVERB) {
    switch (param) {
      case AL_REVERB_DENSITY: *pflValue = e.density; return;
      case AL_REVERB_DIFFUSION: *pflValue = e.diffusion; return;
      case AL_REVERB_GAIN: *pflValue = e.gain; return;
      case AL_REVERB_GAINHF: *pflValue = e.gainHf; return;
      case AL_REVERB_DECAY_TIME: *pflValue = e.decayTime; return;
      case AL_REVERB_DECAY_HFRATIO: *pflValue = e.decayHfRatio; return;
      case AL_REVERB_REFLECTIONS_GAIN: *pflValue = e.reflectionsGain; return;
      case AL_REVERB_REFLECTIONS_DELAY: *pflValue = e.reflectionsDelay; return;
      case AL_REVERB_LATE_REVERB_GAIN: *pflValue = e.lateReverbGain; return;
      case AL_REVERB_LATE_REVERB_DELAY: *pflValue = e.lateReverbDelay; return;
      case AL_REVERB_AIR_ABSORPTION_GAINHF: *pflValue = e.airAbsorptionGainHf; return;
      case AL_REVERB_ROOM_ROLLOFF_FACTOR: *pflValue = e.roomRolloffFactor; return;
      default: break;
    }
  } else if (e.type == AL_EFFECT_EAXREVERB) {
    switch (param) {
      case AL_EAXREVERB_DENSITY: *pflValue = e.density; return;
      case AL_EAXREVERB_DIFFUSION: *pflValue = e.diffusion; return;
      case AL_EAXREVERB_GAIN: *pflValue = e.gain; return;
      case AL_EAXREVERB_GAINHF: *pflValue = e.gainHf; return;
      case AL_EAXREVERB_GAINLF: *pflValue = e.gainLf; return;
      case AL_EAXREVERB_DECAY_TIME: *pflValue = e.decayTime; return;
      case AL_EAXREVERB_DECAY_HFRATIO: *pflValue = e.decayHfRatio; return;
      case AL_EAXREVERB_DECAY_LFRATIO: *pflValue = e.decayLfRatio; return;
      case AL_EAXREVERB_REFLECTIONS_GAIN: *pflValue = e.reflectionsGain; return;
      case AL_EAXREVERB_REFLECTIONS_DELAY: *pflValue = e.reflectionsDelay; return;
      case AL_EAXREVERB_LATE_REVERB_GAIN: *pflValue = e.lateReverbGain; return;
      case AL_EAXREVERB_LATE_REVERB_DELAY: *pflValue = e.lateReverbDelay; return;
      case AL_EAXREVERB_ECHO_TIME: *pflValue = e.echoTime; return;
      case AL_EAXREVERB_ECHO_DEPTH: *pflValue = e.echoDepth; return;
      case AL_EAXREVERB_MODULATION_TIME: *pflValue = e.modTime; return;
      case AL_EAXREVERB_MODULATION_DEPTH: *pflValue = e.modDepth; return;
      case AL_EAXREVERB_AIR_ABSORPTION_GAINHF: *pflValue = e.airAbsorptionGainHf; return;
      case AL_EAXREVERB_HFREFERENCE: *pflValue = e.hfReference; return;
      case AL_EAXREVERB_LFREFERENCE: *pflValue = e.lfReference; return;
      case AL_EAXREVERB_ROOM_ROLLOFF_FACTOR: *pflValue = e.roomRolloffFactor; return;
      default: break;
    }
  } else if (e.type == AL_EFFECT_ECHO) {
    switch (param) {
      case AL_ECHO_DELAY: *pflValue = e.echoDelay; return;
      case AL_ECHO_LRDELAY: *pflValue = e.echoLrDelay; return;
      case AL_ECHO_DAMPING: *pflValue = e.echoDamping; return;
      case AL_ECHO_FEEDBACK: *pflValue = e.echoFeedback; return;
      case AL_ECHO_SPREAD: *pflValue = e.echoSpread; return;
      default: break;
    }
  } else if (e.type == AL_EFFECT_CHORUS) {
    switch (param) {
      case AL_CHORUS_RATE: *pflValue = e.chorusRate; return;
      case AL_CHORUS_DEPTH: *pflValue = e.chorusDepth; return;
      case AL_CHORUS_FEEDBACK: *pflValue = e.chorusFeedback; return;
      case AL_CHORUS_DELAY: *pflValue = e.chorusDelay; return;
      default: break;
    }
  } else if (e.type == AL_EFFECT_FLANGER) {
    switch (param) {
      case AL_FLANGER_RATE: *pflValue = e.flangerRate; return;
      case AL_FLANGER_DEPTH: *pflValue = e.flangerDepth; return;
      case AL_FLANGER_FEEDBACK: *pflValue = e.flangerFeedback; return;
      case AL_FLANGER_DELAY: *pflValue = e.flangerDelay; return;
      default: break;
    }
  } else if (e.type == AL_EFFECT_DISTORTION) {
    switch (param) {
      case AL_DISTORTION_EDGE: *pflValue = e.distEdge; return;
      case AL_DISTORTION_GAIN: *pflValue = e.distGain; return;
      case AL_DISTORTION_LOWPASS_CUTOFF: *pflValue = e.distLowpassCutoff; return;
      case AL_DISTORTION_EQCENTER: *pflValue = e.distEqCenter; return;
      case AL_DISTORTION_EQBANDWIDTH: *pflValue = e.distEqBandwidth; return;
      default: break;
    }
  } else if (e.type == AL_EFFECT_EQUALIZER) {
    switch (param) {
      case AL_EQUALIZER_LOW_GAIN: *pflValue = e.eqLowGain; return;
      case AL_EQUALIZER_LOW_CUTOFF: *pflValue = e.eqLowCutoff; return;
      case AL_EQUALIZER_MID1_GAIN: *pflValue = e.eqMid1Gain; return;
      case AL_EQUALIZER_MID1_CENTER: *pflValue = e.eqMid1Center; return;
      case AL_EQUALIZER_MID1_WIDTH: *pflValue = e.eqMid1Width; return;
      case AL_EQUALIZER_MID2_GAIN: *pflValue = e.eqMid2Gain; return;
      case AL_EQUALIZER_MID2_CENTER: *pflValue = e.eqMid2Center; return;
      case AL_EQUALIZER_MID2_WIDTH: *pflValue = e.eqMid2Width; return;
      case AL_EQUALIZER_HIGH_GAIN: *pflValue = e.eqHighGain; return;
      case AL_EQUALIZER_HIGH_CUTOFF: *pflValue = e.eqHighCutoff; return;
      default: break;
    }
  } else if (e.type == AL_EFFECT_AUTOWAH) {
    switch (param) {
      case AL_AUTOWAH_ATTACK_TIME: *pflValue = e.autowahAttack; return;
      case AL_AUTOWAH_RELEASE_TIME: *pflValue = e.autowahRelease; return;
      case AL_AUTOWAH_RESONANCE: *pflValue = e.autowahResonance; return;
      case AL_AUTOWAH_PEAK_GAIN: *pflValue = e.autowahPeakGain; return;
      default: break;
    }
  } else if (e.type == AL_EFFECT_RING_MODULATOR) {
    switch (param) {
      case AL_RING_MODULATOR_FREQUENCY: *pflValue = e.ringModFreq; return;
      case AL_RING_MODULATOR_HIGHPASS_CUTOFF: *pflValue = e.ringModHighpassCutoff; return;
      default: break;
    }
  } else if (e.type == AL_EFFECT_FREQUENCY_SHIFTER && param == AL_FREQUENCY_SHIFTER_FREQUENCY) {
    *pflValue = e.freqShifterFreq;
    return;
  } else if (e.type == AL_EFFECT_VOCAL_MORPHER && param == AL_VOCAL_MORPHER_RATE) {
    *pflValue = e.vocalMorpherRate;
    return;
  } else if ((e.type == AL_EFFECT_DEDICATED_LOW_FREQUENCY_EFFECT ||
              e.type == AL_EFFECT_DEDICATED_DIALOGUE) &&
             param == AL_DEDICATED_GAIN) {
    *pflValue = e.dedicatedGain;
    return;
  }
  setAlError(AL_INVALID_ENUM);
}

void __cdecl alGetEffectfv(ALuint effect, ALenum param, ALfloat* pflValues) {
  if (!pflValues) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  EffectMeta e{};
  {
    OalScopedLock oalLock;
    if (!dxca::openal::validateObjectId(effect, kOpenAlEffectBase, DXCA_OPENAL_EFFECT_COUNT) ||
        !gEffects[effect].allocated) {
      setAlError(AL_INVALID_NAME);
      return;
    }
    e = gEffects[effect];
  }
  if (e.type == AL_EFFECT_EAXREVERB && param == AL_EAXREVERB_REFLECTIONS_PAN) {
    std::memcpy(pflValues, e.reflectionsPan, sizeof(e.reflectionsPan));
    return;
  }
  if (e.type == AL_EFFECT_EAXREVERB && param == AL_EAXREVERB_LATE_REVERB_PAN) {
    std::memcpy(pflValues, e.lateReverbPan, sizeof(e.lateReverbPan));
    return;
  }
  alGetEffectf(effect, param, pflValues);
}

void __cdecl alGenFilters(ALsizei n, ALuint* filters) {
  OalScopedLock oalLock;
  ALsizei avail = 0;
  for (uint32_t i = kOpenAlFilterBase; i < kOpenAlFilterEnd && avail < n; ++i) {
    if (!gFilters[i].allocated) ++avail;
  }
  const uint32_t gv = dxca::openal::validateGenCount(n, avail, filters != nullptr);
  if (gv == 1u) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  if (gv == 2u) {
    setAlError(AL_OUT_OF_MEMORY);
    return;
  }
  ALsizei found = 0;
  for (uint32_t i = kOpenAlFilterBase; i < kOpenAlFilterEnd && found < n; ++i) {
    if (!gFilters[i].allocated) {
      gFilters[i] = FilterMeta{};
      gFilters[i].allocated = true;
      filters[found++] = i;
    }
  }
}

void __cdecl alDeleteFilters(ALsizei n, const ALuint* filters) {
  const uint32_t bv = dxca::openal::validateBatchCount(n, filters != nullptr);
  if (bv == 2u) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  if (bv == 1u) {
    return;
  }
  OalScopedLock oalLock;
  for (ALsizei i = 0; i < n; ++i) {
    const ALuint fid = filters[i];
    if (fid == 0u) continue;
    const bool inRange = dxca::openal::validateObjectId(fid, kOpenAlFilterBase, DXCA_OPENAL_FILTER_COUNT);
    bool inUse = false;
    for (uint32_t s = kOpenAlVoiceBase; s < kOpenAlVoiceBase + DXCA_OPENAL_VOICE_COUNT && !inUse; ++s) {
      if (!gSources[s].allocated) continue;
      if (gSources[s].directFilterId == fid) inUse = true;
      for (uint32_t k = 0u; k < kMaxAuxSends && !inUse; ++k) {
        if (gSources[s].auxFilterId[k] == fid) inUse = true;
      }
    }
    const uint32_t dv = dxca::openal::validateDeleteResource(
        fid, kOpenAlFilterBase, DXCA_OPENAL_FILTER_COUNT,
        inRange ? gFilters[fid].allocated : false, inUse);
    if (dv == 1u) {
      setAlError(AL_INVALID_NAME);
      return;
    }
    if (dv == 2u) {
      setAlError(AL_INVALID_OPERATION);
      return;
    }
    for (ALsizei j = 0; j < i; ++j) {
      if (filters[j] == fid) {
        setAlError(AL_INVALID_NAME);
        return;
      }
    }
  }
  for (ALsizei i = 0; i < n; ++i) {
    const ALuint fid = filters[i];
    if (fid == 0u || !gFilters[fid].allocated) continue;
    gFilters[fid] = FilterMeta{};
    pushFilterPacketLocked(fid, gFilters[fid]);
  }
}

ALboolean __cdecl alIsFilter(ALuint filter) {
  OalScopedLock oalLock;
  return (dxca::openal::validateObjectId(filter, kOpenAlFilterBase, DXCA_OPENAL_FILTER_COUNT) &&
          gFilters[filter].allocated)
             ? AL_TRUE
             : AL_FALSE;
}

void __cdecl alFilteri(ALuint filter, ALenum param, ALint iValue) {
  OalScopedLock oalLock;
  if (!dxca::openal::validateObjectId(filter, kOpenAlFilterBase, DXCA_OPENAL_FILTER_COUNT) ||
      !gFilters[filter].allocated) {
    setAlError(AL_INVALID_NAME);
    return;
  }
  if (param != AL_FILTER_TYPE) {
    setAlError(AL_INVALID_ENUM);
    return;
  }
  if (!dxca::openal::validateFilterType(static_cast<uint32_t>(iValue))) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  gFilters[filter] = FilterMeta{};
  gFilters[filter].allocated = true;
  gFilters[filter].type = iValue;
  pushFilterPacketLocked(filter, gFilters[filter]);
}

void __cdecl alFilteriv(ALuint filter, ALenum param, const ALint* piValues) {
  if (!piValues) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  alFilteri(filter, param, piValues[0]);
}

void __cdecl alFilterf(ALuint filter, ALenum param, ALfloat flValue) {
  OalScopedLock oalLock;
  if (!dxca::openal::validateObjectId(filter, kOpenAlFilterBase, DXCA_OPENAL_FILTER_COUNT) ||
      !gFilters[filter].allocated) {
    setAlError(AL_INVALID_NAME);
    return;
  }
  FilterMeta& f = gFilters[filter];
  const uint32_t fv = dxca::openal::validateFilterParam(
      static_cast<uint32_t>(f.type), static_cast<uint32_t>(param), flValue);
  if (fv == 1u) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  if (fv == 2u) {
    setAlError(AL_INVALID_ENUM);
    return;
  }
  if (param == AL_LOWPASS_GAIN) {
    f.gain = flValue;
  } else if ((f.type == AL_FILTER_LOWPASS && param == AL_LOWPASS_GAINHF) ||
             (f.type == AL_FILTER_BANDPASS && param == AL_BANDPASS_GAINHF)) {
    f.gainHf = flValue;
  } else if ((f.type == AL_FILTER_HIGHPASS && param == AL_HIGHPASS_GAINLF) ||
             (f.type == AL_FILTER_BANDPASS && param == AL_BANDPASS_GAINLF)) {
    f.gainLf = flValue;
  }
  pushFilterPacketLocked(filter, f);
}

void __cdecl alFilterfv(ALuint filter, ALenum param, const ALfloat* pflValues) {
  if (!pflValues) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  alFilterf(filter, param, pflValues[0]);
}

void __cdecl alGetFilteri(ALuint filter, ALenum param, ALint* piValue) {
  if (!piValue) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  FilterMeta f{};
  {
    OalScopedLock oalLock;
    if (!dxca::openal::validateObjectId(filter, kOpenAlFilterBase, DXCA_OPENAL_FILTER_COUNT) ||
        !gFilters[filter].allocated) {
      setAlError(AL_INVALID_NAME);
      return;
    }
    f = gFilters[filter];
  }
  if (param == AL_FILTER_TYPE) {
    *piValue = f.type;
  } else {
    setAlError(AL_INVALID_ENUM);
  }
}

void __cdecl alGetFilteriv(ALuint filter, ALenum param, ALint* piValues) {
  alGetFilteri(filter, param, piValues);
}

void __cdecl alGetFilterf(ALuint filter, ALenum param, ALfloat* pflValue) {
  if (!pflValue) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  FilterMeta f{};
  {
    OalScopedLock oalLock;
    if (!dxca::openal::validateObjectId(filter, kOpenAlFilterBase, DXCA_OPENAL_FILTER_COUNT) ||
        !gFilters[filter].allocated) {
      setAlError(AL_INVALID_NAME);
      return;
    }
    f = gFilters[filter];
  }
  if (f.type == AL_FILTER_NULL) {
    setAlError(AL_INVALID_ENUM);
    return;
  }
  if (param == AL_LOWPASS_GAIN) {
    *pflValue = f.gain;
  } else if ((f.type == AL_FILTER_LOWPASS && param == AL_LOWPASS_GAINHF) ||
             (f.type == AL_FILTER_BANDPASS && param == AL_BANDPASS_GAINHF)) {
    *pflValue = f.gainHf;
  } else if ((f.type == AL_FILTER_HIGHPASS && param == AL_HIGHPASS_GAINLF) ||
             (f.type == AL_FILTER_BANDPASS && param == AL_BANDPASS_GAINLF)) {
    *pflValue = f.gainLf;
  } else {
    setAlError(AL_INVALID_ENUM);
  }
}

void __cdecl alGetFilterfv(ALuint filter, ALenum param, ALfloat* pflValues) {
  alGetFilterf(filter, param, pflValues);
}

void __cdecl alGenAuxiliaryEffectSlots(ALsizei n, ALuint* effectslots) {
  OalScopedLock oalLock;
  ALsizei avail = 0;
  for (uint32_t i = kOpenAlAuxSlotBase; i < kOpenAlAuxSlotEnd && avail < n; ++i) {
    if (!gAuxSlots[i].allocated) ++avail;
  }
  const uint32_t gv = dxca::openal::validateGenCount(n, avail, effectslots != nullptr);
  if (gv == 1u) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  if (gv == 2u) {
    setAlError(AL_OUT_OF_MEMORY);
    return;
  }
  ALsizei found = 0;
  // Allocate exclusively from Lean-partitioned OpenAL user EFX slots [1..4], disjoint from EAX [5..8].
  for (uint32_t i = kOpenAlAuxSlotBase; i < kOpenAlAuxSlotEnd && found < n; ++i) {
    if (!gAuxSlots[i].allocated) {
      gAuxSlots[i] = AuxSlotMeta{};
      gAuxSlots[i].allocated = true;
      effectslots[found++] = i;
    }
  }
}

void __cdecl alDeleteAuxiliaryEffectSlots(ALsizei n, const ALuint* effectslots) {
  const uint32_t bv = dxca::openal::validateBatchCount(n, effectslots != nullptr);
  if (bv == 2u) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  if (bv == 1u) {
    return;
  }
  OalScopedLock oalLock;
  for (ALsizei i = 0; i < n; ++i) {
    const ALuint sid = effectslots[i];
    if (sid == 0u) continue;
    const bool inRange =
        dxca::openal::validateObjectId(sid, kOpenAlAuxSlotBase, DXCA_OPENAL_AUX_SLOT_COUNT);
    bool inUse = false;
    for (uint32_t s = kOpenAlVoiceBase; s < kOpenAlVoiceBase + DXCA_OPENAL_VOICE_COUNT && !inUse; ++s) {
      if (!gSources[s].allocated) continue;
      for (uint32_t k = 0u; k < kMaxAuxSends; ++k) {
        if (gSources[s].auxSlotId[k] == sid) inUse = true;
      }
    }
    const uint32_t dv = dxca::openal::validateDeleteResource(
        sid, kOpenAlAuxSlotBase, DXCA_OPENAL_AUX_SLOT_COUNT,
        inRange ? gAuxSlots[sid].allocated : false, inUse);
    if (dv == 1u) {
      setAlError(AL_INVALID_NAME);
      return;
    }
    if (dv == 2u) {
      setAlError(AL_INVALID_OPERATION);
      return;
    }
    for (ALsizei j = 0; j < i; ++j) {
      if (effectslots[j] == sid) {
        setAlError(AL_INVALID_NAME);
        return;
      }
    }
  }
  for (ALsizei i = 0; i < n; ++i) {
    const ALuint sid = effectslots[i];
    if (sid == 0u || !gAuxSlots[sid].allocated) continue;
    gAuxSlots[sid] = AuxSlotMeta{};
    pushSlotPacketLocked(sid, gAuxSlots[sid]);
  }
}

ALboolean __cdecl alIsAuxiliaryEffectSlot(ALuint effectslot) {
  OalScopedLock oalLock;
  return (dxca::openal::validateObjectId(effectslot, kOpenAlAuxSlotBase,
                                         DXCA_OPENAL_AUX_SLOT_COUNT) &&
          gAuxSlots[effectslot].allocated)
             ? AL_TRUE
             : AL_FALSE;
}

void __cdecl alAuxiliaryEffectSloti(ALuint effectslot, ALenum param, ALint iValue) {
  OalScopedLock oalLock;
  if (!dxca::openal::validateObjectId(effectslot, kOpenAlAuxSlotBase, DXCA_OPENAL_AUX_SLOT_COUNT) ||
      !gAuxSlots[effectslot].allocated) {
    setAlError(AL_INVALID_NAME);
    return;
  }
  AuxSlotMeta& slot = gAuxSlots[effectslot];
  if (param == AL_EFFECTSLOT_EFFECT) {
    const ALuint eid = static_cast<ALuint>(iValue);
    if (eid != 0u &&
        (!dxca::openal::validateObjectId(eid, kOpenAlEffectBase, DXCA_OPENAL_EFFECT_COUNT) ||
         !gEffects[eid].allocated)) {
      setAlError(AL_INVALID_VALUE);
      return;
    }
    slot.effectId = eid;
    pushSlotPacketLocked(effectslot, slot);
  } else if (param == AL_EFFECTSLOT_AUXILIARY_SEND_AUTO) {
    if (!dxca::openal::validateBoolInt(iValue)) {
      setAlError(AL_INVALID_VALUE);
      return;
    }
    slot.auxSendAuto = iValue;
    pushSlotPacketLocked(effectslot, slot);
  } else {
    setAlError(AL_INVALID_ENUM);
  }
}

void __cdecl alAuxiliaryEffectSlotiv(ALuint effectslot, ALenum param, const ALint* piValues) {
  if (!piValues) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  alAuxiliaryEffectSloti(effectslot, param, piValues[0]);
}

void __cdecl alAuxiliaryEffectSlotf(ALuint effectslot, ALenum param, ALfloat flValue) {
  OalScopedLock oalLock;
  if (!dxca::openal::validateObjectId(effectslot, kOpenAlAuxSlotBase, DXCA_OPENAL_AUX_SLOT_COUNT) ||
      !gAuxSlots[effectslot].allocated) {
    setAlError(AL_INVALID_NAME);
    return;
  }
  if (param != AL_EFFECTSLOT_GAIN) {
    setAlError(AL_INVALID_ENUM);
    return;
  }
  if (!dxca::openal::validateAuxSlotGain(flValue)) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  gAuxSlots[effectslot].gain = flValue;
  pushSlotPacketLocked(effectslot, gAuxSlots[effectslot]);
}

void __cdecl alAuxiliaryEffectSlotfv(ALuint effectslot, ALenum param, const ALfloat* pflValues) {
  if (!pflValues) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  alAuxiliaryEffectSlotf(effectslot, param, pflValues[0]);
}

void __cdecl alGetAuxiliaryEffectSloti(ALuint effectslot, ALenum param, ALint* piValue) {
  if (!piValue) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  AuxSlotMeta sl{};
  {
    OalScopedLock oalLock;
    if (!dxca::openal::validateObjectId(effectslot, kOpenAlAuxSlotBase,
                                        DXCA_OPENAL_AUX_SLOT_COUNT) ||
        !gAuxSlots[effectslot].allocated) {
      setAlError(AL_INVALID_NAME);
      return;
    }
    sl = gAuxSlots[effectslot];
  }
  if (param == AL_EFFECTSLOT_EFFECT) {
    *piValue = static_cast<ALint>(sl.effectId);
  } else if (param == AL_EFFECTSLOT_AUXILIARY_SEND_AUTO) {
    *piValue = sl.auxSendAuto;
  } else {
    setAlError(AL_INVALID_ENUM);
  }
}

void __cdecl alGetAuxiliaryEffectSlotiv(ALuint effectslot, ALenum param, ALint* piValues) {
  alGetAuxiliaryEffectSloti(effectslot, param, piValues);
}

void __cdecl alGetAuxiliaryEffectSlotf(ALuint effectslot, ALenum param, ALfloat* pflValue) {
  if (!pflValue) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  float g = 1.0f;
  {
    OalScopedLock oalLock;
    if (!dxca::openal::validateObjectId(effectslot, kOpenAlAuxSlotBase,
                                        DXCA_OPENAL_AUX_SLOT_COUNT) ||
        !gAuxSlots[effectslot].allocated) {
      setAlError(AL_INVALID_NAME);
      return;
    }
    g = gAuxSlots[effectslot].gain;
  }
  if (param == AL_EFFECTSLOT_GAIN) {
    *pflValue = g;
  } else {
    setAlError(AL_INVALID_ENUM);
  }
}

void __cdecl alGetAuxiliaryEffectSlotfv(ALuint effectslot, ALenum param, ALfloat* pflValues) {
  alGetAuxiliaryEffectSlotf(effectslot, param, pflValues);
}

ALenum __cdecl EAXSet(const ALvoid* propertySetID, ALuint property, ALuint source, ALvoid* value,
                      ALuint size) {
  if (!isEaxEnabled()) {
    setAlError(AL_INVALID_OPERATION);
    return AL_INVALID_OPERATION;
  }
  if (!propertySetID) {
    setAlError(AL_INVALID_VALUE);
    return AL_INVALID_VALUE;
  }
  ALenum err = AL_INVALID_VALUE;
  {
    OalScopedLock oalLock;
    const bool deferred = (property & kEax20DeferredBit) != 0u;
    const ALuint baseProp = property & ~kEax20DeferredBit;
    GUID propGuid{};
    std::memcpy(&propGuid, propertySetID, sizeof(GUID));
    const bool validSrc =
        dxca::openal::validateObjectId(source, kOpenAlVoiceBase, DXCA_OPENAL_VOICE_COUNT) &&
        gSources[source].allocated;
    if (oalGuidEq(propGuid, kEax20ListenerGuid)) {
      err = handleEaxListenerPropSet(baseProp, deferred, value, size);
    } else if (oalGuidEq(propGuid, kEax20BufferGuid)) {
      err = validSrc ? handleEaxBufferPropSet(gSources[source], source, baseProp, deferred, value, size)
                     : AL_INVALID_NAME;
    } else if (oalGuidEq(propGuid, kEax30ListenerGuid)) {
      err = handleEax30ListenerPropSet(baseProp, deferred, value, size);
    } else if (oalGuidEq(propGuid, kEax30BufferGuid)) {
      err = validSrc ? handleEax30BufferPropSet(gSources[source], source, baseProp, deferred, value, size)
                     : AL_INVALID_NAME;
    } else if (oalGuidEq(propGuid, kEax40ContextGuid) || oalGuidEq(propGuid, kEax50ContextGuid)) {
      err = handleEax45ContextSet(baseProp, deferred, value, size);
    } else if (oalGuidEq(propGuid, kEax40SourceGuid) || oalGuidEq(propGuid, kEax50SourceGuid)) {
      err = validSrc ? handleEax45SourceSet(gSources[source], source, baseProp, deferred, value, size)
                     : AL_INVALID_NAME;
    } else {
      const uint32_t priIdx = resolveOalPrimaryFxSlotIdx(gEax45ContextCommitted.guidPrimaryFXSlotID);
      const uint32_t slotIdx = matchOalEax45SlotGuid(propGuid, priIdx);
      if (slotIdx < 4u) {
        err = handleEax45SlotSet(slotIdx, baseProp, deferred, value, size);
      }
    }
  }
  if (err != AL_NO_ERROR) {
    setAlError(err);
  }
  return err;
}

ALenum __cdecl EAXGet(const ALvoid* propertySetID, ALuint property, ALuint source, ALvoid* value,
                      ALuint size) {
  if (!isEaxEnabled()) {
    setAlError(AL_INVALID_OPERATION);
    return AL_INVALID_OPERATION;
  }
  if (!propertySetID) {
    setAlError(AL_INVALID_VALUE);
    return AL_INVALID_VALUE;
  }
  ALenum err = AL_INVALID_VALUE;
  {
    OalScopedLock oalLock;
    const ALuint baseProp = property & ~kEax20DeferredBit;
    GUID propGuid{};
    std::memcpy(&propGuid, propertySetID, sizeof(GUID));
    const bool validSrc =
        dxca::openal::validateObjectId(source, kOpenAlVoiceBase, DXCA_OPENAL_VOICE_COUNT) &&
        gSources[source].allocated;
    if (oalGuidEq(propGuid, kEax20ListenerGuid)) {
      err = handleEaxListenerPropGet(baseProp, value, size);
    } else if (oalGuidEq(propGuid, kEax20BufferGuid)) {
      err = validSrc ? handleEaxBufferPropGet(gSources[source], baseProp, value, size)
                     : AL_INVALID_NAME;
    } else if (oalGuidEq(propGuid, kEax30ListenerGuid)) {
      err = readOalEax30ListenerProp(gEax30Committed, baseProp, value, size);
    } else if (oalGuidEq(propGuid, kEax30BufferGuid)) {
      err = validSrc ? handleEax30BufferPropGet(gSources[source], baseProp, value, size)
                     : AL_INVALID_NAME;
    } else if (oalGuidEq(propGuid, kEax40ContextGuid) || oalGuidEq(propGuid, kEax50ContextGuid)) {
      err = handleEax45ContextGet(oalGuidEq(propGuid, kEax50ContextGuid), baseProp, value, size);
    } else if (oalGuidEq(propGuid, kEax40SourceGuid) || oalGuidEq(propGuid, kEax50SourceGuid)) {
      err = validSrc ? handleEax45SourceGet(gSources[source], oalGuidEq(propGuid, kEax50SourceGuid),
                                            baseProp, value, size)
                     : AL_INVALID_NAME;
    } else {
      const uint32_t priIdx = resolveOalPrimaryFxSlotIdx(gEax45ContextCommitted.guidPrimaryFXSlotID);
      const uint32_t slotIdx = matchOalEax45SlotGuid(propGuid, priIdx);
      if (slotIdx < 4u) {
        err = handleEax45SlotGet(slotIdx, baseProp, value, size);
      }
    }
  }
  if (err != AL_NO_ERROR) {
    setAlError(err);
  }
  return err;
}

}  // extern "C"

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID reserved) {
  if (reason == DLL_PROCESS_ATTACH) {
    DisableThreadLibraryCalls(instance);
    ensureOalLockReady();
  } else if (reason == DLL_PROCESS_DETACH) {
    // Only tear down synchronization primitives on dynamic FreeLibrary unload (reserved == nullptr);
    // during process termination other threads may be terminated while holding gOalCs.
    if (reserved != nullptr) {
      return TRUE;
    }
    if (gTlsCtxSlot != TLS_OUT_OF_INDEXES) {
      TlsFree(gTlsCtxSlot);
      gTlsCtxSlot = TLS_OUT_OF_INDEXES;
    }
    if (__atomic_load_n(&gOalCsInitState, __ATOMIC_ACQUIRE) == 2) {
      DeleteCriticalSection(&gOalCs);
      __atomic_store_n(&gOalCsInitState, 0, __ATOMIC_RELEASE);
    }
  }
  return TRUE;
}
