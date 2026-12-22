#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "al_types.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

namespace {

bool check(bool cond, const char* msg) {
  if (!cond) {
    std::fprintf(stderr, "[openal-probe] FAIL: %s\n", msg);
    return false;
  }
  return true;
}

uint64_t queryPeUnixCallCount() {
  HMODULE mod = GetModuleHandleA("winedxca.dll");
  if (!mod) {
    return 0u;
  }
  using Fn = uint64_t(__cdecl*)(void);
  auto fn = reinterpret_cast<Fn>(GetProcAddress(mod, "winedxca_get_pe_unix_call_count"));
  return fn ? fn() : 0u;
}

}  // namespace

int main() {
  if (!check(alcIsExtensionPresent(nullptr, "ALC_ENUMERATION_EXT") == ALC_TRUE,
             "missing ALC_ENUMERATION_EXT")) {
    return 1;
  }
  if (!check(alcIsExtensionPresent(nullptr, "ALC_ENUMERATE_ALL_EXT") == ALC_TRUE,
             "missing ALC_ENUMERATE_ALL_EXT")) {
    return 1;
  }
  if (!check(alcIsExtensionPresent(nullptr, "ALC_EXT_CAPTURE") == ALC_TRUE,
             "missing ALC_EXT_CAPTURE")) {
    return 1;
  }
  if (!check(alcIsExtensionPresent(nullptr, "ALC_EXT_THREAD_LOCAL_CONTEXT") == ALC_TRUE,
             "missing ALC_EXT_THREAD_LOCAL_CONTEXT")) {
    return 1;
  }

  const char* defName = alcGetString(nullptr, ALC_DEFAULT_DEVICE_SPECIFIER);
  if (!check(defName && defName[0] != '\0', "empty default device specifier")) {
    return 1;
  }

  ALCdevice* dev = alcOpenDevice(defName);
  if (!check(dev != nullptr, "alcOpenDevice failed")) {
    return 1;
  }

  ALCint majorVer = 0;
  ALCint minorVer = 0;
  ALCint maxSends = -1;
  alcGetIntegerv(dev, ALC_MAJOR_VERSION, 1, &majorVer);
  alcGetIntegerv(dev, ALC_MINOR_VERSION, 1, &minorVer);
  alcGetIntegerv(dev, ALC_MAX_AUXILIARY_SENDS, 1, &maxSends);
  if (!check(majorVer == 1 && minorVer == 1, "unexpected ALC version")) {
    alcCloseDevice(dev);
    return 1;
  }
  if (!check(alcIsExtensionPresent(dev, "ALC_EXT_EFX") == ALC_TRUE && maxSends == 4,
             "expected ALC_EXT_EFX and 4 auxiliary sends")) {
    alcCloseDevice(dev);
    return 1;
  }

  ALCcontext* ctx = alcCreateContext(dev, nullptr);
  if (!check(ctx && alcMakeContextCurrent(ctx) == ALC_TRUE, "context creation failed")) {
    alcCloseDevice(dev);
    return 1;
  }

  // Test ALC_EXT_THREAD_LOCAL_CONTEXT & core extensions.
  if (!check(alcSetThreadContext(ctx) == ALC_TRUE && alcGetThreadContext() == ctx &&
                 alcGetCurrentContext() == ctx,
             "ALC_EXT_THREAD_LOCAL_CONTEXT failed")) {
    return 1;
  }
  if (!check(alcSetThreadContext(nullptr) == ALC_TRUE && alcGetThreadContext() == nullptr &&
                 alcGetCurrentContext() == ctx,
             "ALC_EXT_THREAD_LOCAL_CONTEXT clear failed")) {
    return 1;
  }
  if (!check(alIsExtensionPresent("AL_EXT_FLOAT32") == AL_TRUE &&
                 alIsExtensionPresent("ALC_EXT_EFX") == AL_TRUE &&
                 alIsExtensionPresent("AL_EXT_MCFORMATS") == ALC_TRUE &&
                 alIsExtensionPresent("AL_EXT_STATIC_BUFFER") == ALC_TRUE &&
                 alIsExtensionPresent("AL_EXT_LINEAR_DISTANCE") == ALC_TRUE,
             "missing required AL extensions")) {
    return 1;
  }

  // Verify first-error latching semantics.
  (void)alGetError();
  alSourcePlay(999999u);                               // AL_INVALID_NAME
  alBufferData(0u, AL_FORMAT_MONO16, nullptr, -1, 0);  // must NOT overwrite first error
  if (!check(alGetError() == AL_INVALID_NAME && alGetError() == AL_NO_ERROR,
             "alGetError first-error latch/clear failed")) {
    return 1;
  }

  constexpr uint32_t kRate = 48000u;
  constexpr uint32_t kChunkFrames = 4800u;  // 100 ms per chunk
  std::vector<int16_t> sine(kChunkFrames);
  for (uint32_t i = 0u; i < kChunkFrames; ++i) {
    const double phase = 2.0 * 3.14159265358979323846 * 440.0 * i / kRate;
    sine[i] = static_cast<int16_t>(std::sin(phase) * 16000.0);
  }

  // Verify EFX effect, filter, and auxiliary effect slot lifecycle + alGetProcAddress.
  auto pAlGenEffects =
      reinterpret_cast<void(__cdecl*)(ALsizei, ALuint*)>(alGetProcAddress("alGenEffects"));
  if (!check(pAlGenEffects != nullptr, "alGetProcAddress('alGenEffects') returned null")) {
    return 1;
  }

  ALuint eff = 0u;
  ALuint flt = 0u;
  ALuint slot = 0u;
  pAlGenEffects(1, &eff);
  alEffecti(eff, AL_EFFECT_TYPE, AL_EFFECT_EAXREVERB);
  alEffectf(eff, AL_EAXREVERB_DECAY_TIME, 1.8f);
  alEffectf(eff, AL_EAXREVERB_GAIN, 0.45f);
  alGenFilters(1, &flt);
  alFilteri(flt, AL_FILTER_TYPE, AL_FILTER_LOWPASS);
  alFilterf(flt, AL_LOWPASS_GAINHF, 0.7f);
  alGenAuxiliaryEffectSlots(1, &slot);
  alAuxiliaryEffectSloti(slot, AL_EFFECTSLOT_EFFECT, static_cast<ALint>(eff));
  if (!check(alGetError() == AL_NO_ERROR, "EFX setup failed")) {
    return 1;
  }

  ALuint bufs[4] = {};
  alGenBuffers(4, bufs);
  for (ALuint b : bufs) {
    alBufferData(b, AL_FORMAT_MONO16, sine.data(),
                 static_cast<ALsizei>(sine.size() * sizeof(int16_t)), kRate);
  }

  ALuint src = 0u;
  alGenSources(1, &src);
  alSource3i(src, AL_AUXILIARY_SEND_FILTER, static_cast<ALint>(slot), 0, static_cast<ALint>(flt));
  alSourceQueueBuffers(src, 4, bufs);

  // Active-buffer guard: mutating or deleting attached buffer must raise AL_INVALID_OPERATION.
  alBufferData(bufs[0], AL_FORMAT_MONO16, sine.data(),
               static_cast<ALsizei>(sine.size() * sizeof(int16_t)), kRate);
  if (!check(alGetError() == AL_INVALID_OPERATION,
             "expected AL_INVALID_OPERATION when overwriting attached buffer")) {
    return 1;
  }
  alDeleteBuffers(1, &bufs[0]);
  if (!check(alGetError() == AL_INVALID_OPERATION && alIsBuffer(bufs[0]) == AL_TRUE,
             "expected AL_INVALID_OPERATION when deleting attached buffer")) {
    return 1;
  }

  alSourcePlay(src);
  if (!check(alGetError() == AL_NO_ERROR, "OpenAL error during play")) {
    return 1;
  }

  // Zero-syscall steady-state cursor polling verification.
  const uint64_t callsBeforePoll = queryPeUnixCallCount();
  for (int poll = 0; poll < 200; ++poll) {
    ALint statePoll = 0;
    ALfloat secPoll = 0.0f;
    alGetSourcei(src, AL_SOURCE_STATE, &statePoll);
    alGetSourcef(src, AL_SEC_OFFSET, &secPoll);
  }
  const uint64_t callsAfterPoll = queryPeUnixCallCount();
  if (!check(callsBeforePoll > 0u && callsAfterPoll == callsBeforePoll,
             "alGetSourcei/alGetSourcef issued unexpected unix syscall during poll")) {
    return 1;
  }

  uint32_t unqueuedCount = 0u;
  ALint finalState = AL_INITIAL;
  for (uint32_t iter = 0u; iter < 500u; ++iter) {
    ALint processed = 0;
    alGetSourcei(src, AL_BUFFERS_PROCESSED, &processed);
    if (processed > 0) {
      ALuint popped[4] = {};
      const ALsizei toPop = processed > 4 ? 4 : processed;
      alSourceUnqueueBuffers(src, toPop, popped);
      unqueuedCount += static_cast<uint32_t>(toPop);
    }
    alGetSourcei(src, AL_SOURCE_STATE, &finalState);
    if (unqueuedCount == 4u && finalState == AL_STOPPED) {
      break;
    }
    Sleep(5);
  }

  if (!check(alGetError() == AL_NO_ERROR && unqueuedCount == 4u && finalState == AL_STOPPED,
             "streaming queue did not drain cleanly")) {
    return 1;
  }

  // Verify alcCapture* silence lifecycle and zero-syscall ALC_CAPTURE_SAMPLES polling.
  {
    const char* capDef = alcGetString(nullptr, ALC_CAPTURE_DEFAULT_DEVICE_SPECIFIER);
    ALCdevice* capDev = alcCaptureOpenDevice(capDef, 48000u, AL_FORMAT_MONO16, 4096);
    if (!check(capDev != nullptr, "alcCaptureOpenDevice failed")) {
      return 1;
    }
    alcCaptureStart(capDev);
    Sleep(60);

    ALCint availSamples = 0;
    const uint64_t unixBeforeCapPoll = queryPeUnixCallCount();
    for (int i = 0; i < 50; ++i) {
      alcGetIntegerv(capDev, ALC_CAPTURE_SAMPLES, 1, &availSamples);
      if (availSamples >= 480) {
        break;
      }
      Sleep(5);
    }
    const uint64_t unixAfterCapPoll = queryPeUnixCallCount();
    if (!check(unixAfterCapPoll == unixBeforeCapPoll,
               "ALC_CAPTURE_SAMPLES issued unexpected unix syscall")) {
      return 1;
    }
    if (!check(availSamples >= 480, "expected >= 480 captured samples")) {
      return 1;
    }
    std::vector<int16_t> capBuf(480, 123);
    alcCaptureSamples(capDev, capBuf.data(), 480);
    if (!check(alcGetError(capDev) == ALC_NO_ERROR, "alcCaptureSamples failed")) {
      return 1;
    }
    alcCaptureStop(capDev);
    alcCaptureCloseDevice(capDev);
  }

  // Verify EAX2.0 EAXSet/EAXGet immediate and deferred round-trip.
  if (alIsExtensionPresent("EAX2.0") == AL_TRUE) {
    using EaxSetFn = ALenum(__cdecl*)(const ALvoid*, ALuint, ALuint, ALvoid*, ALuint);
    using EaxGetFn = ALenum(__cdecl*)(const ALvoid*, ALuint, ALuint, ALvoid*, ALuint);
    auto eaxSetFn = reinterpret_cast<EaxSetFn>(alGetProcAddress("EAXSet"));
    auto eaxGetFn = reinterpret_cast<EaxGetFn>(alGetProcAddress("EAXGet"));
    if (!check(eaxSetFn != nullptr && eaxGetFn != nullptr,
               "alGetProcAddress(EAXSet/EAXGet) returned null while EAX2.0 present")) {
      return 1;
    }
    struct EaxGuid {
      uint32_t d1;
      uint16_t d2;
      uint16_t d3;
      uint8_t d4[8];
    };
    const EaxGuid kListenerGuid = {
        0x0306A6A8u, 0xB224u, 0x11d2u, {0x99u, 0xE5u, 0x00u, 0x00u, 0xE8u, 0xD8u, 0xC7u, 0x22u}};
    int32_t roomMb = 0;
    if (!check(eaxGetFn(&kListenerGuid, 2u, 0u, &roomMb, sizeof(roomMb)) == AL_NO_ERROR &&
                   roomMb == -1000,
               "EAXGet initial lRoom mismatch")) {
      return 1;
    }
    int32_t deferredRoom = -400;
    if (!check(eaxSetFn(&kListenerGuid, 0x80000002u, 0u, &deferredRoom, sizeof(deferredRoom)) ==
                   AL_NO_ERROR,
               "EAXSet deferred lRoom failed")) {
      return 1;
    }
    int32_t readBack = 0;
    if (!check(eaxGetFn(&kListenerGuid, 2u, 0u, &readBack, sizeof(readBack)) == AL_NO_ERROR &&
                   readBack == -1000,
               "EAXSet deferred mutated committed lRoom before commit")) {
      return 1;
    }
    if (!check(eaxSetFn(&kListenerGuid, 0u, 0u, nullptr, 0u) == AL_NO_ERROR,
               "EAXSet deferred commit failed")) {
      return 1;
    }
    if (!check(eaxGetFn(&kListenerGuid, 2u, 0u, &readBack, sizeof(readBack)) == AL_NO_ERROR &&
                   readBack == -400,
               "EAXGet committed lRoom mismatch")) {
      return 1;
    }
    float decaySec = 2.4f;
    float decayOut = 0.0f;
    if (!check(eaxSetFn(&kListenerGuid, 5u, 0u, &decaySec, sizeof(decaySec)) == AL_NO_ERROR &&
                   eaxGetFn(&kListenerGuid, 5u, 0u, &decayOut, sizeof(decayOut)) == AL_NO_ERROR &&
                   decayOut > 2.39f && decayOut < 2.41f,
               "EAXSet/EAXGet immediate flDecayTime round-trip failed")) {
      return 1;
    }
  }

  alSource3i(src, AL_AUXILIARY_SEND_FILTER, 0, 0, 0);
  alSourceStop(src);
  alDeleteSources(1, &src);
  alDeleteBuffers(4, bufs);
  alDeleteAuxiliaryEffectSlots(1, &slot);
  alDeleteFilters(1, &flt);
  alDeleteEffects(1, &eff);
  alcMakeContextCurrent(nullptr);
  alcDestroyContext(ctx);
  alcCloseDevice(dev);

  std::printf("[openal-probe] PASS (EFX + TLC + guard + capture + zero-syscall polling)\n");
  return 0;
}
