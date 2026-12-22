// SPDX-License-Identifier: LGPL-2.1-or-later
// @formal-binding: F-OAL-1.1, F-OAL-2.1 | lean: DxcaCore.OpenAlAndDspBounds, DxcaCore.IdSpace, DxcaCore.EfxSchema, DxcaCore.EaxLowering, DxcaCore.CircularCursor | tla: EaxDeferredCommit.tla, LockHierarchy.tla
#include "openal_internal.hpp"

namespace dxca::openal::detail {

CRITICAL_SECTION gOalCs{};
LONG gOalCsInitState = 0;
DWORD gTlsCtxSlot = TLS_OUT_OF_INDEXES;
uint64_t gNextContextGen = 1u;
static thread_local uint64_t gTlsCtxGen = 0u;

uint64_t getTlsCtxGen() noexcept { return gTlsCtxGen; }
void setTlsCtxGen(uint64_t gen) noexcept { gTlsCtxGen = gen; }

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

}  // namespace dxca::openal::detail

using namespace dxca::openal::detail;

extern "C" {

// Optional X-Ray log hook pointer imported by CoP's xrSound.dll.
void(__cdecl* dxca_oal_pLog)(char*) = nullptr;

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
