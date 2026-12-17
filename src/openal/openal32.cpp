#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "al_types.h"
#include "dxca/shared_planes.h"
#include "winedxca_pe.h"

#include <array>
#include <cstdio>
#include <cstring>

struct ALCdevice_struct {
  bool open = false;
  ALCenum lastError = ALC_NO_ERROR;
  char name[128] = "dxca CoreAudio";
};

struct ALCcontext_struct {
  bool active = false;
  ALCdevice* device = nullptr;
  ALenum lastError = AL_NO_ERROR;
};

namespace {

constexpr uint32_t kMaxPeBuffers = 4096u;
constexpr uint32_t kMaxPeSources = 256u;
constexpr uint32_t kMaxSourceFifo = 256u;
constexpr ALenum kAlExtMaxAuxiliarySends = 0x20003;

struct BufferMeta {
  bool allocated = false;
  uint32_t format = 0u;
  uint32_t sampleRate = 0u;
  uint32_t byteSize = 0u;
  uint32_t channels = 0u;
  uint32_t bits = 0u;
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
  uint32_t looping = 0u;
  uint32_t sourceRelative = 0u;

  std::array<ALuint, kMaxSourceFifo> fifo{};
  uint32_t fifoHead = 0u;
  uint32_t fifoCount = 0u;
  uint32_t nextQueueSeq = 0u;
  uint32_t unqueuedTotal = 0u;
  uint32_t lastLifecycleSeq = 0u;
  ALint expectedState = AL_INITIAL;
  bool optimisticStop = false;
  uint32_t optimisticStopSeq = 0u;
};

struct ListenerCache {
  float pos[3] = {0.0f, 0.0f, 0.0f};
  float vel[3] = {0.0f, 0.0f, 0.0f};
  float at[3] = {0.0f, 0.0f, -1.0f};
  float up[3] = {0.0f, 1.0f, 0.0f};
  float gain = 1.0f;
};

CRITICAL_SECTION gOalCs{};
bool gOalCsReady = false;
ALCdevice_struct gDevice{};
ALCcontext_struct gContext{};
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

const char kDeviceListMultiSz[] = "dxca CoreAudio\0";
const char kDefaultDeviceName[] = "dxca CoreAudio";
const char kAlcExtensions[] = "ALC_ENUMERATION_EXT ALC_ENUMERATE_ALL_EXT";

void ensureOalLockReady() {
  if (!gOalCsReady) {
    InitializeCriticalSection(&gOalCs);
    gOalCsReady = true;
  }
}

void setAlcError(ALCdevice* dev, ALCenum err) {
  if (dev == &gDevice) {
    gDevice.lastError = err;
  } else {
    gAlcGlobalError = err;
  }
}

void setAlError(ALenum err) {
  if (gCurrentContext) {
    gCurrentContext->lastError = err;
  } else {
    gAlGlobalError = err;
  }
}

bool mapAlFormat(ALenum alFmt, uint32_t* outDxcaFmt, uint32_t* outChannels, uint32_t* outBits) {
  switch (alFmt) {
    case AL_FORMAT_MONO8:
      *outDxcaFmt = DXCA_FMT_MONO8;
      *outChannels = 1u;
      *outBits = 8u;
      return true;
    case AL_FORMAT_MONO16:
      *outDxcaFmt = DXCA_FMT_MONO16;
      *outChannels = 1u;
      *outBits = 16u;
      return true;
    case AL_FORMAT_STEREO8:
      *outDxcaFmt = DXCA_FMT_STEREO8;
      *outChannels = 2u;
      *outBits = 8u;
      return true;
    case AL_FORMAT_STEREO16:
      *outDxcaFmt = DXCA_FMT_STEREO16;
      *outChannels = 2u;
      *outBits = 16u;
      return true;
    case AL_FORMAT_MONO_FLOAT32:
      *outDxcaFmt = DXCA_FMT_MONO_F32;
      *outChannels = 1u;
      *outBits = 32u;
      return true;
    case AL_FORMAT_STEREO_FLOAT32:
      *outDxcaFmt = DXCA_FMT_STEREO_F32;
      *outChannels = 2u;
      *outBits = 32u;
      return true;
    default:
      return false;
  }
}

uint32_t mapVoiceStateToAl(uint32_t state) {
  switch (state) {
    case DXCA_VOICE_PLAYING:
      return AL_PLAYING;
    case DXCA_VOICE_PAUSED:
      return AL_PAUSED;
    case DXCA_VOICE_STOPPED:
      return AL_STOPPED;
    case DXCA_VOICE_INITIAL:
    default:
      return AL_INITIAL;
  }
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
  p.gain = s.gain;
  p.pitch = s.pitch;
  p.minGain = s.minGain;
  p.maxGain = s.maxGain;
  p.refDist = s.refDist;
  p.maxDist = s.maxDist;
  p.rolloff = s.rolloff;
  std::memcpy(p.pos, s.pos, sizeof(p.pos));
  std::memcpy(p.vel, s.vel, sizeof(p.vel));
  p.looping = s.looping;
  p.sourceRelative = s.sourceRelative;
  p.paramMask = mask;
  winedxca_submit_packet(DXCA_CMD_VOICE_SET_PARAMS, sid, &p, sizeof(p), 0, nullptr);
}

void resetSourceQueueState(SourceMeta& src) {
  src.fifoHead = 0u;
  src.fifoCount = 0u;
  src.unqueuedTotal = src.nextQueueSeq;
  src.optimisticStop = false;
}

uint32_t computeProcessedCountLocked(ALuint sid, const SourceMeta& src) {
  const DxcaSharedCursorSlot* slot = winedxca_get_cursor_slot(sid);
  winedxca_inc_cursor_poll();

  uint32_t rtSeq = 0u;
  if (slot) {
    const uint32_t doneSeq = __atomic_load_n(&slot->notifyEpoch, __ATOMIC_ACQUIRE);
    if (doneSeq >= src.lastLifecycleSeq) {
      rtSeq = __atomic_load_n(&slot->buffersProcessed, __ATOMIC_RELAXED);
    }
  }
  if (src.optimisticStop && src.optimisticStopSeq > rtSeq) {
    rtSeq = src.optimisticStopSeq;
  }
  uint32_t processed = (rtSeq > src.unqueuedTotal) ? (rtSeq - src.unqueuedTotal) : 0u;
  if (processed > src.fifoCount) {
    processed = src.fifoCount;
  }
  return processed;
}

ALenum querySourceStateLocked(ALuint sid, const SourceMeta& src) {
  const DxcaSharedCursorSlot* slot = winedxca_get_cursor_slot(sid);
  winedxca_inc_cursor_poll();
  if (!slot) {
    return src.expectedState;
  }
  const uint32_t doneSeq = __atomic_load_n(&slot->notifyEpoch, __ATOMIC_ACQUIRE);
  if (doneSeq < src.lastLifecycleSeq) {
    return src.expectedState;
  }
  const uint32_t rtState = __atomic_load_n(&slot->voiceState, __ATOMIC_RELAXED);
  return static_cast<ALenum>(mapVoiceStateToAl(rtState));
}

}  // namespace

extern "C" {

// Optional X-Ray log hook pointer imported by CoP's xrSound.dll.
void(__cdecl* dxca_oal_pLog)(char*) = nullptr;

ALCdevice* __cdecl alcOpenDevice(const ALCchar* devicename) {
  ensureOalLockReady();
  EnterCriticalSection(&gOalCs);
  if (devicename && *devicename && std::strcmp(devicename, kDefaultDeviceName) != 0) {
    // Allow legacy saved names only if caller passed null/empty or dxca CoreAudio.
    if (std::strcmp(devicename, "OpenAL Soft") != 0 &&
        std::strcmp(devicename, "Generic Software") != 0 &&
        std::strcmp(devicename, "Generic Hardware") != 0) {
      setAlcError(nullptr, ALC_INVALID_VALUE);
      LeaveCriticalSection(&gOalCs);
      return nullptr;
    }
  }
  if (!winedxca_session_open()) {
    setAlcError(nullptr, ALC_INVALID_DEVICE);
    LeaveCriticalSection(&gOalCs);
    return nullptr;
  }
  gDevice.open = true;
  gDevice.lastError = ALC_NO_ERROR;
  std::snprintf(gDevice.name, sizeof(gDevice.name), "%s", kDefaultDeviceName);
  LeaveCriticalSection(&gOalCs);
  return &gDevice;
}

ALCboolean __cdecl alcCloseDevice(ALCdevice* device) {
  if (device != &gDevice || !gDevice.open) {
    setAlcError(device, ALC_INVALID_DEVICE);
    return ALC_FALSE;
  }
  ensureOalLockReady();
  EnterCriticalSection(&gOalCs);
  gDevice.open = false;
  gBuffers.fill(BufferMeta{});
  gSources.fill(SourceMeta{});
  winedxca_session_close();
  LeaveCriticalSection(&gOalCs);
  return ALC_TRUE;
}

ALCcontext* __cdecl alcCreateContext(ALCdevice* device, const ALCint* attrlist) {
  (void)attrlist;
  if (device != &gDevice || !gDevice.open) {
    setAlcError(device, ALC_INVALID_DEVICE);
    return nullptr;
  }
  gContext.active = true;
  gContext.device = device;
  gContext.lastError = AL_NO_ERROR;
  return &gContext;
}

ALCboolean __cdecl alcMakeContextCurrent(ALCcontext* context) {
  if (context != nullptr && (context != &gContext || !gContext.active)) {
    setAlcError(&gDevice, ALC_INVALID_CONTEXT);
    return ALC_FALSE;
  }
  gCurrentContext = context;
  return ALC_TRUE;
}

void __cdecl alcProcessContext(ALCcontext* context) {
  (void)context;
}

void __cdecl alcSuspendContext(ALCcontext* context) {
  (void)context;
}

void __cdecl alcDestroyContext(ALCcontext* context) {
  if (context != &gContext) {
    setAlcError(&gDevice, ALC_INVALID_CONTEXT);
    return;
  }
  if (gCurrentContext == context) {
    gCurrentContext = nullptr;
  }
  gContext.active = false;
  gContext.device = nullptr;
}

ALCcontext* __cdecl alcGetCurrentContext(void) {
  return gCurrentContext;
}

ALCdevice* __cdecl alcGetContextsDevice(ALCcontext* context) {
  return (context == &gContext && gContext.active) ? gContext.device : nullptr;
}

ALCenum __cdecl alcGetError(ALCdevice* device) {
  if (device == &gDevice) {
    const ALCenum err = gDevice.lastError;
    gDevice.lastError = ALC_NO_ERROR;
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
      std::strcmp(extname, "ALC_ENUMERATE_ALL_EXT") == 0) {
    return ALC_TRUE;
  }
  return ALC_FALSE;
}

void* __cdecl alcGetProcAddress(ALCdevice* device, const ALCchar* funcname) {
  (void)device;
  if (!funcname) {
    return nullptr;
  }
  return nullptr;
}

ALCenum __cdecl alcGetEnumValue(ALCdevice* device, const ALCchar* enumname) {
  (void)device;
  if (!enumname) {
    return 0;
  }
  if (std::strcmp(enumname, "ALC_MAX_AUXILIARY_SENDS") == 0) {
    return kAlExtMaxAuxiliarySends;
  }
  return 0;
}

const ALCchar* __cdecl alcGetString(ALCdevice* device, ALCenum param) {
  switch (param) {
    case ALC_DEFAULT_DEVICE_SPECIFIER:
    case ALC_DEFAULT_ALL_DEVICES_SPECIFIER:
      return kDefaultDeviceName;
    case ALC_DEVICE_SPECIFIER:
    case ALC_ALL_DEVICES_SPECIFIER:
      return device ? kDefaultDeviceName : kDeviceListMultiSz;
    case ALC_EXTENSIONS:
      return kAlcExtensions;
    default:
      setAlcError(device, ALC_INVALID_ENUM);
      return nullptr;
  }
}

void __cdecl alcGetIntegerv(ALCdevice* device, ALCenum param, ALCsizei size, ALCint* values) {
  if (!values || size <= 0) {
    setAlcError(device, ALC_INVALID_VALUE);
    return;
  }
  switch (param) {
    case ALC_MAJOR_VERSION:
      values[0] = 1;
      break;
    case ALC_MINOR_VERSION:
      values[0] = 1;
      break;
    case ALC_ATTRIBUTES_SIZE:
      values[0] = 1;
      break;
    case ALC_ALL_ATTRIBUTES:
      values[0] = 0;
      break;
    case ALC_CONNECTED:
      values[0] = 1;
      break;
    case kAlExtMaxAuxiliarySends:
      values[0] = 0;
      break;
    default:
      setAlcError(device, ALC_INVALID_ENUM);
      break;
  }
}

ALenum __cdecl alGetError(void) {
  if (gCurrentContext) {
    const ALenum err = gCurrentContext->lastError;
    gCurrentContext->lastError = AL_NO_ERROR;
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
      return "";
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
  (void)extname;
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
      {"alGetBufferi", reinterpret_cast<void*>(&alGetBufferi)},
      {"alGenSources", reinterpret_cast<void*>(&alGenSources)},
      {"alDeleteSources", reinterpret_cast<void*>(&alDeleteSources)},
      {"alIsSource", reinterpret_cast<void*>(&alIsSource)},
      {"alSourcef", reinterpret_cast<void*>(&alSourcef)},
      {"alSource3f", reinterpret_cast<void*>(&alSource3f)},
      {"alSourcefv", reinterpret_cast<void*>(&alSourcefv)},
      {"alSourcei", reinterpret_cast<void*>(&alSourcei)},
      {"alGetSourcei", reinterpret_cast<void*>(&alGetSourcei)},
      {"alGetSourcef", reinterpret_cast<void*>(&alGetSourcef)},
      {"alSourcePlay", reinterpret_cast<void*>(&alSourcePlay)},
      {"alSourceStop", reinterpret_cast<void*>(&alSourceStop)},
      {"alSourcePause", reinterpret_cast<void*>(&alSourcePause)},
      {"alSourceRewind", reinterpret_cast<void*>(&alSourceRewind)},
      {"alSourceQueueBuffers", reinterpret_cast<void*>(&alSourceQueueBuffers)},
      {"alSourceUnqueueBuffers", reinterpret_cast<void*>(&alSourceUnqueueBuffers)},
      {"alListenerf", reinterpret_cast<void*>(&alListenerf)},
      {"alListener3f", reinterpret_cast<void*>(&alListener3f)},
      {"alListenerfv", reinterpret_cast<void*>(&alListenerfv)},
      {"alGetError", reinterpret_cast<void*>(&alGetError)},
      {"alGetString", reinterpret_cast<void*>(&alGetString)},
      {"alIsExtensionPresent", reinterpret_cast<void*>(&alIsExtensionPresent)},
  };
  for (const auto& e : kTable) {
    if (std::strcmp(fname, e.name) == 0) {
      return e.fn;
    }
  }
  return nullptr;
}

ALenum __cdecl alGetEnumValue(const ALchar* ename) {
  (void)ename;
  return 0;
}

void __cdecl alEnable(ALenum capability) {
  (void)capability;
}
void __cdecl alDisable(ALenum capability) {
  (void)capability;
}
ALboolean __cdecl alIsEnabled(ALenum capability) {
  (void)capability;
  return AL_FALSE;
}
ALboolean __cdecl alGetBoolean(ALenum param) {
  (void)param;
  return AL_FALSE;
}
ALint __cdecl alGetInteger(ALenum param) {
  return param == AL_DISTANCE_MODEL ? gDistanceModel : 0;
}
ALfloat __cdecl alGetFloat(ALenum param) {
  if (param == AL_DOPPLER_FACTOR) return gDopplerFactor;
  if (param == AL_DOPPLER_VELOCITY) return gDopplerVelocity;
  if (param == AL_SPEED_OF_SOUND) return gSpeedOfSound;
  return 0.0f;
}
ALdouble __cdecl alGetDouble(ALenum param) {
  return static_cast<ALdouble>(alGetFloat(param));
}
void __cdecl alGetBooleanv(ALenum param, ALboolean* values) {
  if (values) *values = alGetBoolean(param);
}
void __cdecl alGetIntegerv(ALenum param, ALint* values) {
  if (values) *values = alGetInteger(param);
}
void __cdecl alGetFloatv(ALenum param, ALfloat* values) {
  if (values) *values = alGetFloat(param);
}
void __cdecl alGetDoublev(ALenum param, ALdouble* values) {
  if (values) *values = alGetDouble(param);
}

void __cdecl alDistanceModel(ALenum distanceModel) {
  gDistanceModel = distanceModel;
}
void __cdecl alDopplerFactor(ALfloat value) {
  if (value >= 0.0f) gDopplerFactor = value;
}
void __cdecl alDopplerVelocity(ALfloat value) {
  if (value > 0.0f) gDopplerVelocity = value;
}
void __cdecl alSpeedOfSound(ALfloat value) {
  if (value > 0.0f) gSpeedOfSound = value;
}

void __cdecl alListenerf(ALenum param, ALfloat value) {
  if (param != AL_GAIN || value < 0.0f) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  ensureOalLockReady();
  EnterCriticalSection(&gOalCs);
  if (gListener.gain == value) {
    winedxca_inc_coalesced();
  } else {
    gListener.gain = value;
    pushListenerState();
  }
  LeaveCriticalSection(&gOalCs);
}

void __cdecl alListener3f(ALenum param, ALfloat v1, ALfloat v2, ALfloat v3) {
  ensureOalLockReady();
  EnterCriticalSection(&gOalCs);
  float* target = nullptr;
  if (param == AL_POSITION) {
    target = gListener.pos;
  } else if (param == AL_VELOCITY) {
    target = gListener.vel;
  }
  if (!target) {
    setAlError(AL_INVALID_ENUM);
    LeaveCriticalSection(&gOalCs);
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
  LeaveCriticalSection(&gOalCs);
}

void __cdecl alListenerfv(ALenum param, const ALfloat* values) {
  if (!values) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  if (param == AL_POSITION || param == AL_VELOCITY) {
    alListener3f(param, values[0], values[1], values[2]);
    return;
  }
  if (param == AL_ORIENTATION) {
    ensureOalLockReady();
    EnterCriticalSection(&gOalCs);
    if (std::memcmp(gListener.at, values, 12u) == 0 &&
        std::memcmp(gListener.up, values + 3, 12u) == 0) {
      winedxca_inc_coalesced();
    } else {
      std::memcpy(gListener.at, values, 12u);
      std::memcpy(gListener.up, values + 3, 12u);
      pushListenerState();
    }
    LeaveCriticalSection(&gOalCs);
    return;
  }
  setAlError(AL_INVALID_ENUM);
}

void __cdecl alGetListenerf(ALenum param, ALfloat* value) {
  if (value && param == AL_GAIN) *value = gListener.gain;
}
void __cdecl alGetListener3f(ALenum param, ALfloat* v1, ALfloat* v2, ALfloat* v3) {
  if (!v1 || !v2 || !v3) return;
  const float* src = param == AL_POSITION ? gListener.pos : (param == AL_VELOCITY ? gListener.vel : nullptr);
  if (src) {
    *v1 = src[0];
    *v2 = src[1];
    *v3 = src[2];
  }
}
void __cdecl alGetListenerfv(ALenum param, ALfloat* values) {
  if (!values) return;
  if (param == AL_ORIENTATION) {
    std::memcpy(values, gListener.at, 12u);
    std::memcpy(values + 3, gListener.up, 12u);
  }
}

void __cdecl alGenBuffers(ALsizei n, ALuint* buffers) {
  if (n < 0 || (n > 0 && !buffers)) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  ensureOalLockReady();
  EnterCriticalSection(&gOalCs);
  ALsizei found = 0;
  for (uint32_t i = 1u; i < kMaxPeBuffers && found < n; ++i) {
    if (!gBuffers[i].allocated) {
      gBuffers[i] = BufferMeta{};
      gBuffers[i].allocated = true;
      buffers[found++] = i;
    }
  }
  if (found < n) {
    for (ALsizei j = 0; j < found; ++j) {
      gBuffers[buffers[j]].allocated = false;
    }
    setAlError(AL_OUT_OF_MEMORY);
  }
  LeaveCriticalSection(&gOalCs);
}

void __cdecl alDeleteBuffers(ALsizei n, const ALuint* buffers) {
  if (n < 0 || (n > 0 && !buffers)) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  ensureOalLockReady();
  EnterCriticalSection(&gOalCs);
  for (ALsizei i = 0; i < n; ++i) {
    const ALuint bid = buffers[i];
    if (bid == 0u) continue;
    if (bid >= kMaxPeBuffers || !gBuffers[bid].allocated) {
      setAlError(AL_INVALID_NAME);
      continue;
    }
    gBuffers[bid] = BufferMeta{};
    DxcaCmdBufferDeletePayload del{bid, 0u};
    winedxca_submit_packet(DXCA_CMD_BUFFER_DELETE, 0u, &del, sizeof(del), 1, nullptr);
  }
  LeaveCriticalSection(&gOalCs);
}

ALboolean __cdecl alIsBuffer(ALuint buffer) {
  return (buffer > 0u && buffer < kMaxPeBuffers && gBuffers[buffer].allocated) ? AL_TRUE : AL_FALSE;
}

void __cdecl alBufferData(ALuint buffer,
                          ALenum format,
                          const ALvoid* data,
                          ALsizei size,
                          ALsizei freq) {
  if (buffer == 0u || buffer >= kMaxPeBuffers || !gBuffers[buffer].allocated) {
    setAlError(AL_INVALID_NAME);
    return;
  }
  if (size < 0 || freq <= 0) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  uint32_t dxcaFmt = 0u;
  uint32_t ch = 0u;
  uint32_t bits = 0u;
  if (!mapAlFormat(format, &dxcaFmt, &ch, &bits)) {
    setAlError(AL_INVALID_ENUM);
    return;
  }
  if (size > 0 && !data) {
    setAlError(AL_INVALID_VALUE);
    return;
  }

  ensureOalLockReady();
  EnterCriticalSection(&gOalCs);
  gBuffers[buffer].format = dxcaFmt;
  gBuffers[buffer].sampleRate = static_cast<uint32_t>(freq);
  gBuffers[buffer].byteSize = static_cast<uint32_t>(size);
  gBuffers[buffer].channels = ch;
  gBuffers[buffer].bits = bits;

  if (size == 0) {
    DxcaCmdBufferDataPayload p{buffer, dxcaFmt, static_cast<uint32_t>(freq), 0u, 0u, 0u};
    winedxca_submit_packet(DXCA_CMD_BUFFER_DATA, 0u, &p, sizeof(p), 1, nullptr);
    LeaveCriticalSection(&gOalCs);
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
  LeaveCriticalSection(&gOalCs);
}

void __cdecl alGetBufferi(ALuint buffer, ALenum param, ALint* value) {
  if (!value) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  if (buffer == 0u || buffer >= kMaxPeBuffers || !gBuffers[buffer].allocated) {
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
    default:
      setAlError(AL_INVALID_ENUM);
      break;
  }
}

void __cdecl alGetBufferf(ALuint buffer, ALenum param, ALfloat* value) {
  (void)buffer;
  (void)param;
  (void)value;
  setAlError(AL_INVALID_ENUM);
}

void __cdecl alGenSources(ALsizei n, ALuint* sources) {
  if (n < 0 || (n > 0 && !sources)) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  ensureOalLockReady();
  EnterCriticalSection(&gOalCs);
  const auto* cfg = winedxca_get_config();
  const uint32_t maxVoices =
      (cfg && cfg->maxVoices >= 16u && cfg->maxVoices < kMaxPeSources) ? cfg->maxVoices
                                                                       : (kMaxPeSources - 1u);
  ALsizei found = 0;
  for (uint32_t i = 1u; i <= maxVoices && found < n; ++i) {
    if (!gSources[i].allocated) {
      gSources[i] = SourceMeta{};
      gSources[i].allocated = true;
      gSources[i].expectedState = AL_INITIAL;
      sources[found++] = i;
      uint32_t seq = 0u;
      winedxca_submit_packet(DXCA_CMD_VOICE_CREATE, i, nullptr, 0u, 1, &seq);
      gSources[i].lastLifecycleSeq = seq;
    }
  }
  if (found < n) {
    for (ALsizei j = 0; j < found; ++j) {
      gSources[sources[j]].allocated = false;
    }
    setAlError(AL_OUT_OF_MEMORY);
  }
  LeaveCriticalSection(&gOalCs);
}

void __cdecl alDeleteSources(ALsizei n, const ALuint* sources) {
  if (n < 0 || (n > 0 && !sources)) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  ensureOalLockReady();
  EnterCriticalSection(&gOalCs);
  for (ALsizei i = 0; i < n; ++i) {
    const ALuint sid = sources[i];
    if (sid == 0u || sid >= kMaxPeSources || !gSources[sid].allocated) {
      setAlError(AL_INVALID_NAME);
      continue;
    }
    gSources[sid] = SourceMeta{};
    winedxca_submit_packet(DXCA_CMD_VOICE_DELETE, sid, nullptr, 0u, 1, nullptr);
  }
  LeaveCriticalSection(&gOalCs);
}

ALboolean __cdecl alIsSource(ALuint source) {
  return (source > 0u && source < kMaxPeSources && gSources[source].allocated) ? AL_TRUE : AL_FALSE;
}

void __cdecl alSourcef(ALuint source, ALenum param, ALfloat value) {
  if (source == 0u || source >= kMaxPeSources || !gSources[source].allocated) {
    setAlError(AL_INVALID_NAME);
    return;
  }
  ensureOalLockReady();
  EnterCriticalSection(&gOalCs);
  SourceMeta& s = gSources[source];
  uint32_t mask = 0u;
  switch (param) {
    case AL_GAIN:
      if (value < 0.0f) {
        setAlError(AL_INVALID_VALUE);
        LeaveCriticalSection(&gOalCs);
        return;
      }
      if (s.gain != value) {
        s.gain = value;
        mask = DXCA_VPARAM_GAIN;
      }
      break;
    case AL_PITCH:
      if (value <= 0.0f) {
        setAlError(AL_INVALID_VALUE);
        LeaveCriticalSection(&gOalCs);
        return;
      }
      if (s.pitch != value) {
        s.pitch = value;
        mask = DXCA_VPARAM_PITCH;
      }
      break;
    case AL_MIN_GAIN:
      if (s.minGain != value) {
        s.minGain = value;
        mask = DXCA_VPARAM_MIN_GAIN;
      }
      break;
    case AL_MAX_GAIN:
      if (s.maxGain != value) {
        s.maxGain = value;
        mask = DXCA_VPARAM_MAX_GAIN;
      }
      break;
    case AL_REFERENCE_DISTANCE:
      if (s.refDist != value) {
        s.refDist = value;
        mask = DXCA_VPARAM_REF_DIST;
      }
      break;
    case AL_MAX_DISTANCE:
      if (s.maxDist != value) {
        s.maxDist = value;
        mask = DXCA_VPARAM_MAX_DIST;
      }
      break;
    case AL_ROLLOFF_FACTOR:
      if (s.rolloff != value) {
        s.rolloff = value;
        mask = DXCA_VPARAM_ROLLOFF;
      }
      break;
    default:
      setAlError(AL_INVALID_ENUM);
      LeaveCriticalSection(&gOalCs);
      return;
  }
  if (mask == 0u) {
    winedxca_inc_coalesced();
  } else {
    pushSourceParams(source, s, mask);
  }
  LeaveCriticalSection(&gOalCs);
}

void __cdecl alSource3f(ALuint source, ALenum param, ALfloat v1, ALfloat v2, ALfloat v3) {
  if (source == 0u || source >= kMaxPeSources || !gSources[source].allocated) {
    setAlError(AL_INVALID_NAME);
    return;
  }
  ensureOalLockReady();
  EnterCriticalSection(&gOalCs);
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
  } else if (param == AL_DIRECTION) {
    // Directional cones omitted in Phase 1; accept cleanly without error.
  } else {
    setAlError(AL_INVALID_ENUM);
  }
  LeaveCriticalSection(&gOalCs);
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
  if (source == 0u || source >= kMaxPeSources || !gSources[source].allocated) {
    setAlError(AL_INVALID_NAME);
    return;
  }
  ensureOalLockReady();
  EnterCriticalSection(&gOalCs);
  SourceMeta& s = gSources[source];
  switch (param) {
    case AL_BUFFER: {
      const ALuint bid = static_cast<ALuint>(value);
      if (bid != 0u && (bid >= kMaxPeBuffers || !gBuffers[bid].allocated)) {
        setAlError(AL_INVALID_NAME);
        LeaveCriticalSection(&gOalCs);
        return;
      }
      s.queueMode = false;
      s.staticBufferId = bid;
      resetSourceQueueState(s);
      DxcaCmdVoiceBufferPayload p{bid, 0u};
      uint32_t seq = 0u;
      winedxca_submit_packet(DXCA_CMD_VOICE_SET_BUFFER, source, &p, sizeof(p), 1, &seq);
      s.lastLifecycleSeq = seq;
      s.expectedState = AL_INITIAL;
      break;
    }
    case AL_LOOPING: {
      const uint32_t flag = value ? 1u : 0u;
      if (s.looping == flag) {
        winedxca_inc_coalesced();
      } else {
        s.looping = flag;
        pushSourceParams(source, s, DXCA_VPARAM_LOOPING);
      }
      break;
    }
    case AL_SOURCE_RELATIVE: {
      const uint32_t flag = value ? 1u : 0u;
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
    case AL_BYTE_OFFSET:
    case 0x20006 /* AL_AUXILIARY_SEND_FILTER */:
    case 0x20005 /* AL_DIRECT_FILTER */:
      break;
    default:
      setAlError(AL_INVALID_ENUM);
      break;
  }
  LeaveCriticalSection(&gOalCs);
}

void __cdecl alGetSourcei(ALuint source, ALenum param, ALint* value) {
  if (!value) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  if (source == 0u || source >= kMaxPeSources || !gSources[source].allocated) {
    setAlError(AL_INVALID_NAME);
    return;
  }
  ensureOalLockReady();
  EnterCriticalSection(&gOalCs);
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
      *value = s.queueMode ? (s.fifoCount > 0u ? static_cast<ALint>(s.fifo[s.fifoHead]) : 0)
                           : static_cast<ALint>(s.staticBufferId);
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
    case AL_BYTE_OFFSET:
    case AL_SAMPLE_OFFSET: {
      const DxcaSharedCursorSlot* slot = winedxca_get_cursor_slot(source);
      winedxca_inc_cursor_poll();
      uint64_t bytes = slot ? __atomic_load_n(&slot->playByteOffset, __ATOMIC_RELAXED) : 0u;
      if (param == AL_BYTE_OFFSET) {
        *value = static_cast<ALint>(bytes);
      } else {
        const ALuint bid = s.queueMode ? (s.fifoCount > 0u ? s.fifo[s.fifoHead] : 0u) : s.staticBufferId;
        uint32_t bps = 2u;
        if (bid > 0u && bid < kMaxPeBuffers && gBuffers[bid].allocated && gBuffers[bid].channels > 0u) {
          bps = gBuffers[bid].channels * (gBuffers[bid].bits / 8u);
        }
        *value = static_cast<ALint>(bps > 0u ? (bytes / bps) : 0u);
      }
      break;
    }
    default:
      setAlError(AL_INVALID_ENUM);
      break;
  }
  LeaveCriticalSection(&gOalCs);
}

void __cdecl alGetSourceiv(ALuint source, ALenum param, ALint* values) {
  alGetSourcei(source, param, values);
}

void __cdecl alGetSourcef(ALuint source, ALenum param, ALfloat* value) {
  if (!value) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  if (source == 0u || source >= kMaxPeSources || !gSources[source].allocated) {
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
    default:
      setAlError(AL_INVALID_ENUM);
      break;
  }
}

void __cdecl alGetSource3f(ALuint source, ALenum param, ALfloat* v1, ALfloat* v2, ALfloat* v3) {
  if (!v1 || !v2 || !v3 || source == 0u || source >= kMaxPeSources || !gSources[source].allocated) {
    return;
  }
  const SourceMeta& s = gSources[source];
  const float* ptr = param == AL_POSITION ? s.pos : (param == AL_VELOCITY ? s.vel : nullptr);
  if (ptr) {
    *v1 = ptr[0];
    *v2 = ptr[1];
    *v3 = ptr[2];
  }
}

void __cdecl alGetSourcefv(ALuint source, ALenum param, ALfloat* values) {
  if (!values) return;
  if (param == AL_POSITION || param == AL_VELOCITY) {
    alGetSource3f(source, param, values, values + 1, values + 2);
  } else {
    alGetSourcef(source, param, values);
  }
}

void __cdecl alSourcePlay(ALuint source) {
  if (source == 0u || source >= kMaxPeSources || !gSources[source].allocated) {
    setAlError(AL_INVALID_NAME);
    return;
  }
  ensureOalLockReady();
  EnterCriticalSection(&gOalCs);
  SourceMeta& s = gSources[source];
  s.optimisticStop = false;
  uint32_t seq = 0u;
  winedxca_submit_packet(DXCA_CMD_VOICE_PLAY, source, nullptr, 0u, 1, &seq);
  s.lastLifecycleSeq = seq;
  s.expectedState = AL_PLAYING;
  LeaveCriticalSection(&gOalCs);
}

void __cdecl alSourceStop(ALuint source) {
  if (source == 0u || source >= kMaxPeSources || !gSources[source].allocated) {
    setAlError(AL_INVALID_NAME);
    return;
  }
  ensureOalLockReady();
  EnterCriticalSection(&gOalCs);
  SourceMeta& s = gSources[source];
  uint32_t seq = 0u;
  winedxca_submit_packet(DXCA_CMD_VOICE_STOP, source, nullptr, 0u, 1, &seq);
  s.lastLifecycleSeq = seq;
  s.expectedState = AL_STOPPED;
  if (s.queueMode) {
    s.optimisticStop = true;
    s.optimisticStopSeq = s.nextQueueSeq;
  }
  LeaveCriticalSection(&gOalCs);
}

void __cdecl alSourcePause(ALuint source) {
  if (source == 0u || source >= kMaxPeSources || !gSources[source].allocated) {
    setAlError(AL_INVALID_NAME);
    return;
  }
  ensureOalLockReady();
  EnterCriticalSection(&gOalCs);
  SourceMeta& s = gSources[source];
  uint32_t seq = 0u;
  winedxca_submit_packet(DXCA_CMD_VOICE_PAUSE, source, nullptr, 0u, 1, &seq);
  s.lastLifecycleSeq = seq;
  s.expectedState = AL_PAUSED;
  LeaveCriticalSection(&gOalCs);
}

void __cdecl alSourceRewind(ALuint source) {
  if (source == 0u || source >= kMaxPeSources || !gSources[source].allocated) {
    setAlError(AL_INVALID_NAME);
    return;
  }
  ensureOalLockReady();
  EnterCriticalSection(&gOalCs);
  SourceMeta& s = gSources[source];
  s.optimisticStop = false;
  uint32_t seq = 0u;
  winedxca_submit_packet(DXCA_CMD_VOICE_REWIND, source, nullptr, 0u, 1, &seq);
  s.lastLifecycleSeq = seq;
  s.expectedState = AL_INITIAL;
  LeaveCriticalSection(&gOalCs);
}

void __cdecl alSourcePlayv(ALsizei n, const ALuint* sources) {
  for (ALsizei i = 0; i < n; ++i) alSourcePlay(sources[i]);
}
void __cdecl alSourceStopv(ALsizei n, const ALuint* sources) {
  for (ALsizei i = 0; i < n; ++i) alSourceStop(sources[i]);
}
void __cdecl alSourcePausev(ALsizei n, const ALuint* sources) {
  for (ALsizei i = 0; i < n; ++i) alSourcePause(sources[i]);
}
void __cdecl alSourceRewindv(ALsizei n, const ALuint* sources) {
  for (ALsizei i = 0; i < n; ++i) alSourceRewind(sources[i]);
}

void __cdecl alSourceQueueBuffers(ALuint source, ALsizei nb, const ALuint* buffers) {
  if (source == 0u || source >= kMaxPeSources || !gSources[source].allocated) {
    setAlError(AL_INVALID_NAME);
    return;
  }
  if (nb < 0 || (nb > 0 && !buffers)) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  if (nb == 0) {
    return;
  }

  ensureOalLockReady();
  EnterCriticalSection(&gOalCs);
  SourceMeta& s = gSources[source];
  if (s.fifoCount + static_cast<uint32_t>(nb) > kMaxSourceFifo) {
    setAlError(AL_OUT_OF_MEMORY);
    LeaveCriticalSection(&gOalCs);
    return;
  }
  for (ALsizei i = 0; i < nb; ++i) {
    const ALuint bid = buffers[i];
    if (bid == 0u || bid >= kMaxPeBuffers || !gBuffers[bid].allocated) {
      setAlError(AL_INVALID_NAME);
      LeaveCriticalSection(&gOalCs);
      return;
    }
  }

  s.queueMode = true;
  s.staticBufferId = 0u;
  s.optimisticStop = false;
  for (ALsizei i = 0; i < nb; ++i) {
    const uint32_t tail = (s.fifoHead + s.fifoCount) % kMaxSourceFifo;
    s.fifo[tail] = buffers[i];
    ++s.fifoCount;
    const uint32_t qSeq = ++s.nextQueueSeq;
    DxcaCmdVoiceBufferPayload q{buffers[i], qSeq};
    winedxca_submit_packet(DXCA_CMD_VOICE_QUEUE_BUFFER, source, &q, sizeof(q), 1, nullptr);
  }
  LeaveCriticalSection(&gOalCs);
}

void __cdecl alSourceUnqueueBuffers(ALuint source, ALsizei nb, ALuint* buffers) {
  if (source == 0u || source >= kMaxPeSources || !gSources[source].allocated) {
    setAlError(AL_INVALID_NAME);
    return;
  }
  if (nb < 0 || (nb > 0 && !buffers)) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  if (nb == 0) {
    return;
  }

  ensureOalLockReady();
  EnterCriticalSection(&gOalCs);
  SourceMeta& s = gSources[source];
  const uint32_t processed = computeProcessedCountLocked(source, s);
  if (static_cast<uint32_t>(nb) > processed) {
    setAlError(AL_INVALID_VALUE);
    LeaveCriticalSection(&gOalCs);
    return;
  }

  for (ALsizei i = 0; i < nb; ++i) {
    buffers[i] = s.fifo[s.fifoHead];
    s.fifoHead = (s.fifoHead + 1u) % kMaxSourceFifo;
    --s.fifoCount;
  }
  s.unqueuedTotal += static_cast<uint32_t>(nb);
  LeaveCriticalSection(&gOalCs);
}

}  // extern "C"

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID reserved) {
  (void)reserved;
  if (reason == DLL_PROCESS_ATTACH) {
    DisableThreadLibraryCalls(instance);
    ensureOalLockReady();
  } else if (reason == DLL_PROCESS_DETACH) {
    if (gOalCsReady) {
      DeleteCriticalSection(&gOalCs);
      gOalCsReady = false;
    }
  }
  return TRUE;
}
