// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once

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

namespace dxca::openal::detail {

inline constexpr ALfloat kPi = 3.14159265358979323846f;
inline constexpr uint32_t kMaxContexts = 16u;
inline constexpr uint32_t kMaxPeBuffers = DXCA_ID_MAX_BUFFERS;
inline constexpr uint32_t kMaxPeSources = DXCA_ID_MAX_VOICES;
inline constexpr uint32_t kOpenAlVoiceBase = DXCA_OPENAL_VOICE_BASE;
inline constexpr uint32_t kOpenAlBufferBase = DXCA_OPENAL_BUFFER_BASE;
inline constexpr uint32_t kOpenAlBufferEnd = DXCA_OPENAL_BUFFER_BASE + DXCA_OPENAL_BUFFER_COUNT;
inline constexpr uint32_t kMaxSourceFifo = DXCA_ID_MAX_VOICE_QUEUE;
inline constexpr uint32_t kMaxEfxEffects = DXCA_ID_MAX_EFX_EFFECTS;
inline constexpr uint32_t kMaxEfxFilters = DXCA_ID_MAX_EFX_FILTERS;
inline constexpr uint32_t kOpenAlEffectBase = DXCA_OPENAL_EFFECT_BASE;
inline constexpr uint32_t kOpenAlEffectEnd = DXCA_OPENAL_EFFECT_BASE + DXCA_OPENAL_EFFECT_COUNT;
inline constexpr uint32_t kOpenAlFilterBase = DXCA_OPENAL_FILTER_BASE;
inline constexpr uint32_t kOpenAlFilterEnd = DXCA_OPENAL_FILTER_BASE + DXCA_OPENAL_FILTER_COUNT;
inline constexpr uint32_t kMaxAuxSlots = DXCA_ID_MAX_AUX_SLOTS;
inline constexpr uint32_t kMaxAuxSends = 4u;
inline constexpr ALuint kOpenAlAuxSlotBase = DXCA_OPENAL_AUX_SLOT_BASE;
inline constexpr ALuint kOpenAlAuxSlotEnd = DXCA_OPENAL_AUX_SLOT_BASE + DXCA_OPENAL_AUX_SLOT_COUNT;
inline constexpr ALuint kEaxEffectBase = DXCA_OPENAL_EAX_EFFECT_BASE;
inline constexpr ALuint kEaxAuxSlotBase = DXCA_OPENAL_EAX_AUX_SLOT_BASE;
inline constexpr ALuint kEax20EffectId = DXCA_OPENAL_EAX20_EFFECT_ID;
inline constexpr ALuint kEax20SlotId = DXCA_OPENAL_EAX_AUX_SLOT_BASE;
inline constexpr ALuint kEax20DeferredBit = 0x80000000u;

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

inline constexpr GUID kOalGuidNull = {0u, 0u, 0u, {0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u}};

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

extern CRITICAL_SECTION gOalCs;
extern LONG gOalCsInitState;
extern DWORD gTlsCtxSlot;
extern uint64_t gNextContextGen;
uint64_t getTlsCtxGen() noexcept;
void setTlsCtxGen(uint64_t gen) noexcept;

extern ALCdevice_struct gDevice;
extern ALCdevice_struct gCaptureDevice;
extern ALCdevice_struct gLoopbackDevice;
extern std::array<ALCcontext_struct, kMaxContexts> gContexts;
extern ALCcontext* gCurrentContext;
extern ALCenum gAlcGlobalError;
extern ALenum gAlGlobalError;

extern ALenum gDistanceModel;
extern ALfloat gDopplerFactor;
extern ALfloat gDopplerVelocity;
extern ALfloat gSpeedOfSound;
extern ListenerCache gListener;
extern std::array<BufferMeta, kMaxPeBuffers> gBuffers;
extern std::array<SourceMeta, kMaxPeSources> gSources;
extern std::array<EffectMeta, kMaxEfxEffects> gEffects;
extern std::array<FilterMeta, kMaxEfxFilters> gFilters;
extern std::array<AuxSlotMeta, kMaxAuxSlots + 1u> gAuxSlots;
extern Eax20ListenerProps gEaxCommitted;
extern Eax20ListenerProps gEaxDeferred;
extern bool gEax20Dirty;
extern Eax30ListenerProps gEax30Committed;
extern Eax30ListenerProps gEax30Deferred;
extern bool gEax30Dirty;
extern Eax45ContextProps gEax45ContextCommitted;
extern Eax45ContextProps gEax45ContextDeferred;
extern bool gEax45ContextDirty;
extern std::array<Eax45SlotProps, 4u> gEax45SlotsCommitted;
extern std::array<Eax45SlotProps, 4u> gEax45SlotsDeferred;
extern std::array<bool, 4u> gEax45SlotDirty;
extern bool gEaxActive;

extern bool gOutputListCached;
extern char gOutputMultiSz[2048];
extern char gDefaultOutputName[128];

extern bool gCaptureListCached;
extern char gCaptureMultiSz[2048];
extern char gDefaultCaptureName[128];

// Cross-TU helpers from openal32.cpp
void ensureOalLockReady();
bool isOutputDeviceOpen(const ALCdevice* dev);
ALCcontext* activeContext();
bool isCurrentContextLoopback();
uint32_t loopbackChannelCount(ALCenum channels);
uint64_t computeOutputLatencyNs();
bool isValidContextLocked(const ALCcontext* ctx);
void setAlcError(ALCdevice* dev, ALCenum err);
void setAlError(ALenum err);
bool isEaxEnabled();
uint32_t mapDistanceModel(ALenum alModel, bool* outValid);
void pushGlobalModelLocked();
void pushListenerState();

struct OalScopedLock {
  dxca::protocol::ScopedHierarchicalCs guard;
  OalScopedLock() noexcept
      : guard((ensureOalLockReady(), &gOalCs), dxca::protocol::LockLevel::Lifecycle) {}
  void unlock() noexcept { guard.unlock(); }
};

// Cross-TU helpers from openal_alc.cpp
bool matchEnumeratedDeviceName(const char* listMultiSz, const char* requested);
void refreshDeviceListLocked(bool isCapture);
bool mapCaptureAlFormat(ALenum alFmt, uint32_t* outDxcaFmt, uint32_t* outChannels, uint32_t* outBpf);
uint32_t computeCaptureAvailableSamples(const DxcaSharedCaptureRingHeader* hdr, uint32_t bpf);

// Cross-TU helpers from openal_buffer.cpp
bool mapAlFormat(ALenum alFmt,
                 uint32_t* outDxcaFmt,
                 uint32_t* outChannels,
                 uint32_t* outBits,
                 uint32_t* outBytesPerFrame);
void attachBufferRefLocked(ALuint bid);
void detachBufferRefLocked(ALuint bid);
void uploadBufferDataLocked(ALuint buffer,
                            uint32_t dxcaFmt,
                            uint32_t ch,
                            uint32_t bits,
                            uint32_t bpf,
                            const ALvoid* data,
                            ALsizei size,
                            ALsizei freq);

// Cross-TU helpers from openal_source.cpp
void pushSourceParams(ALuint sid, const SourceMeta& s, uint32_t mask);
float angleDegToCos(float deg);
void pushSourceEfxLocked(ALuint sid, const SourceMeta& s, uint32_t updateMask);
void detachSourceAllBuffersLocked(SourceMeta& src);
uint32_t computeProcessedCountLocked(ALuint sid, const SourceMeta& src);
ALenum querySourceStateLocked(ALuint sid, const SourceMeta& src);
uint64_t querySourcePlayBytesLocked(ALuint sid, const SourceMeta& src);
ALuint currentSourceBufferIdLocked(const SourceMeta& src);

// Cross-TU helpers from openal_efx.cpp
void pushEffectPacketLocked(ALuint eid, const EffectMeta& e);
void pushFilterPacketLocked(ALuint fid, const FilterMeta& f);
void pushSlotPacketLocked(ALuint slotId, const AuxSlotMeta& slot);

// Cross-TU helpers from openal_eax.cpp
void initOalEax45EffectDefaults(Eax45SlotProps& sl) noexcept;
void commitEax20ListenerLocked();
void applyEaxSourceLocked(ALuint sid, SourceMeta& s);
void commitEax30ListenerLocked();
void commitEax45SlotLocked(uint32_t slotIdx);

}  // namespace dxca::openal::detail
