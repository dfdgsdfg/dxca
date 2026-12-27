// SPDX-License-Identifier: LGPL-2.1-or-later
// Layer 0: OpenAL shared state, lock/TLS helpers, global model, and PCM format mapping.
#include "openal_state.hpp"

namespace dxca::openal::detail {

CRITICAL_SECTION gOalCs{};
LONG gOalCsInitState = 0;
DWORD gTlsCtxSlot = TLS_OUT_OF_INDEXES;
uint64_t gNextContextGen = 1u;
static thread_local uint64_t gTlsCtxGen = 0u;

uint64_t getTlsCtxGen() noexcept {
  return gTlsCtxGen;
}
void setTlsCtxGen(uint64_t gen) noexcept {
  gTlsCtxGen = gen;
}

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
std::array<ALuint, DXCA_OPENAL_VOICE_COUNT> gUnixVoiceOwner{};
uint64_t gOalPlaySerial = 0u;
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
    dev->lastError = static_cast<ALCenum>(dxca::openal::latchError(
        static_cast<uint32_t>(dev->lastError), static_cast<uint32_t>(err)));
  } else {
    gAlcGlobalError = static_cast<ALCenum>(dxca::openal::latchError(
        static_cast<uint32_t>(gAlcGlobalError), static_cast<uint32_t>(err)));
  }
}

void setAlError(ALenum err) {
  if (err == AL_NO_ERROR) {
    return;
  }
  OalScopedLock lock;
  ALCcontext* ctx = activeContext();
  if (ctx) {
    ctx->lastError = static_cast<ALenum>(dxca::openal::latchError(
        static_cast<uint32_t>(ctx->lastError), static_cast<uint32_t>(err)));
  } else {
    gAlGlobalError = static_cast<ALenum>(dxca::openal::latchError(
        static_cast<uint32_t>(gAlGlobalError), static_cast<uint32_t>(err)));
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
  if (isCurrentContextLoopback()) {
    return;
  }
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
  if (isCurrentContextLoopback()) {
    return;
  }
  DxcaCmdListenerPayload p{};
  std::memcpy(p.pos, gListener.pos, sizeof(p.pos));
  std::memcpy(p.vel, gListener.vel, sizeof(p.vel));
  std::memcpy(p.at, gListener.at, sizeof(p.at));
  std::memcpy(p.up, gListener.up, sizeof(p.up));
  p.gain = gListener.gain;
  winedxca_submit_packet(DXCA_CMD_SET_LISTENER, 0u, &p, sizeof(p), 0, nullptr);
}

bool mapAlFormat(ALenum alFmt, uint32_t* outDxcaFmt, uint32_t* outChannels, uint32_t* outBits,
                 uint32_t* outBytesPerFrame) {
  struct Entry {
    ALenum al;
    uint32_t dxca;
  };
  static const Entry kTable[] = {
      {AL_FORMAT_MONO8, DXCA_FMT_MONO8},           {AL_FORMAT_MONO16, DXCA_FMT_MONO16},
      {AL_FORMAT_STEREO8, DXCA_FMT_STEREO8},       {AL_FORMAT_STEREO16, DXCA_FMT_STEREO16},
      {AL_FORMAT_MONO_FLOAT32, DXCA_FMT_MONO_F32}, {AL_FORMAT_STEREO_FLOAT32, DXCA_FMT_STEREO_F32},
      {AL_FORMAT_QUAD8, DXCA_FMT_QUAD8},           {AL_FORMAT_QUAD16, DXCA_FMT_QUAD16},
      {AL_FORMAT_QUAD32, DXCA_FMT_QUAD_F32},       {AL_FORMAT_REAR8, DXCA_FMT_REAR8},
      {AL_FORMAT_REAR16, DXCA_FMT_REAR16},         {AL_FORMAT_REAR32, DXCA_FMT_REAR_F32},
      {AL_FORMAT_51CHN8, DXCA_FMT_51CHN8},         {AL_FORMAT_51CHN16, DXCA_FMT_51CHN16},
      {AL_FORMAT_51CHN32, DXCA_FMT_51CHN_F32},     {AL_FORMAT_61CHN8, DXCA_FMT_61CHN8},
      {AL_FORMAT_61CHN16, DXCA_FMT_61CHN16},       {AL_FORMAT_61CHN32, DXCA_FMT_61CHN_F32},
      {AL_FORMAT_71CHN8, DXCA_FMT_71CHN8},         {AL_FORMAT_71CHN16, DXCA_FMT_71CHN16},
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

}  // namespace dxca::openal::detail
