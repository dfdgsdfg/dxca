#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "al_types.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace {

using FnGenEffects = void(__cdecl*)(ALsizei, ALuint*);
using FnDeleteEffects = void(__cdecl*)(ALsizei, const ALuint*);
using FnEffecti = void(__cdecl*)(ALuint, ALenum, ALint);
using FnEffectf = void(__cdecl*)(ALuint, ALenum, ALfloat);
using FnGenFilters = void(__cdecl*)(ALsizei, ALuint*);
using FnDeleteFilters = void(__cdecl*)(ALsizei, const ALuint*);
using FnFilteri = void(__cdecl*)(ALuint, ALenum, ALint);
using FnFilterf = void(__cdecl*)(ALuint, ALenum, ALfloat);
using FnGenAuxSlots = void(__cdecl*)(ALsizei, ALuint*);
using FnDeleteAuxSlots = void(__cdecl*)(ALsizei, const ALuint*);
using FnAuxSloti = void(__cdecl*)(ALuint, ALenum, ALint);

struct EfxProcs {
  FnGenEffects genEffects = nullptr;
  FnDeleteEffects deleteEffects = nullptr;
  FnEffecti effecti = nullptr;
  FnEffectf effectf = nullptr;
  FnGenFilters genFilters = nullptr;
  FnDeleteFilters deleteFilters = nullptr;
  FnFilteri filteri = nullptr;
  FnFilterf filterf = nullptr;
  FnGenAuxSlots genAuxSlots = nullptr;
  FnDeleteAuxSlots deleteAuxSlots = nullptr;
  FnAuxSloti auxSloti = nullptr;

  bool load() {
    genEffects = reinterpret_cast<FnGenEffects>(alGetProcAddress("alGenEffects"));
    deleteEffects = reinterpret_cast<FnDeleteEffects>(alGetProcAddress("alDeleteEffects"));
    effecti = reinterpret_cast<FnEffecti>(alGetProcAddress("alEffecti"));
    effectf = reinterpret_cast<FnEffectf>(alGetProcAddress("alEffectf"));
    genFilters = reinterpret_cast<FnGenFilters>(alGetProcAddress("alGenFilters"));
    deleteFilters = reinterpret_cast<FnDeleteFilters>(alGetProcAddress("alDeleteFilters"));
    filteri = reinterpret_cast<FnFilteri>(alGetProcAddress("alFilteri"));
    filterf = reinterpret_cast<FnFilterf>(alGetProcAddress("alFilterf"));
    genAuxSlots =
        reinterpret_cast<FnGenAuxSlots>(alGetProcAddress("alGenAuxiliaryEffectSlots"));
    deleteAuxSlots =
        reinterpret_cast<FnDeleteAuxSlots>(alGetProcAddress("alDeleteAuxiliaryEffectSlots"));
    auxSloti = reinterpret_cast<FnAuxSloti>(alGetProcAddress("alAuxiliaryEffectSloti"));
    return genEffects && deleteEffects && effecti && effectf && genFilters && deleteFilters &&
           filteri && filterf && genAuxSlots && deleteAuxSlots && auxSloti;
  }
};

double qpcToUs(int64_t ticks, int64_t freq) {
  return (static_cast<double>(ticks) * 1.0e6) / static_cast<double>(freq);
}

int parseIntArg(int argc, char** argv, const char* key, int defVal) {
  for (int i = 1; i + 1 < argc; ++i) {
    if (std::strcmp(argv[i], key) == 0) {
      return std::atoi(argv[i + 1]);
    }
  }
  return defVal;
}

}  // namespace

int main(int argc, char** argv) {
  const int voices = std::clamp(parseIntArg(argc, argv, "--voices", 32), 1, 240);
  const int seconds = std::clamp(parseIntArg(argc, argv, "--seconds", 8), 1, 60);
  const bool useEfx = parseIntArg(argc, argv, "--efx", 1) != 0;

  ALCdevice* dev = alcOpenDevice(nullptr);
  if (!dev) {
    std::fprintf(stderr, "[efx-bench] alcOpenDevice failed\n");
    return 1;
  }
  ALCcontext* ctx = alcCreateContext(dev, nullptr);
  if (!ctx || alcMakeContextCurrent(ctx) != ALC_TRUE) {
    std::fprintf(stderr, "[efx-bench] context setup failed\n");
    return 1;
  }

  const char* vendor = alGetString(AL_VENDOR);
  const char* renderer = alGetString(AL_RENDERER);
  const bool hasEfx = alcIsExtensionPresent(dev, "ALC_EXT_EFX") == ALC_TRUE;

  EfxProcs efx{};
  bool efxLoaded = false;
  ALuint effect = 0u;
  ALuint slot = 0u;
  ALuint filter = 0u;
  if (useEfx) {
    if (!hasEfx || !efx.load()) {
      std::fprintf(stderr, "[efx-bench] EFX requested but unavailable (hasEfx=%d)\n",
                   hasEfx ? 1 : 0);
      return 1;
    }
    efx.genEffects(1, &effect);
    efx.effecti(effect, AL_EFFECT_TYPE, AL_EFFECT_EAXREVERB);
    efx.effectf(effect, AL_EAXREVERB_DENSITY, 1.0f);
    efx.effectf(effect, AL_EAXREVERB_DIFFUSION, 0.92f);
    efx.effectf(effect, AL_EAXREVERB_GAIN, 0.50f);
    efx.effectf(effect, AL_EAXREVERB_GAINHF, 0.78f);
    efx.effectf(effect, AL_EAXREVERB_DECAY_TIME, 1.80f);
    efx.effectf(effect, AL_EAXREVERB_DECAY_HFRATIO, 0.72f);
    efx.effectf(effect, AL_EAXREVERB_REFLECTIONS_GAIN, 0.12f);
    efx.effectf(effect, AL_EAXREVERB_REFLECTIONS_DELAY, 0.011f);
    efx.effectf(effect, AL_EAXREVERB_LATE_REVERB_GAIN, 1.15f);
    efx.effectf(effect, AL_EAXREVERB_LATE_REVERB_DELAY, 0.016f);

    efx.genAuxSlots(1, &slot);
    efx.auxSloti(slot, AL_EFFECTSLOT_EFFECT, static_cast<ALint>(effect));

    efx.genFilters(1, &filter);
    efx.filteri(filter, AL_FILTER_TYPE, AL_FILTER_LOWPASS);
    efx.filterf(filter, AL_LOWPASS_GAIN, 1.0f);
    efx.filterf(filter, AL_LOWPASS_GAINHF, 0.72f);
    efxLoaded = (alGetError() == AL_NO_ERROR && effect != 0u && slot != 0u && filter != 0u);
    if (!efxLoaded) {
      std::fprintf(stderr, "[efx-bench] EFX object setup failed\n");
      return 1;
    }
  }

  constexpr uint32_t kSampleRate = 48000u;
  constexpr uint32_t kNumSamples = 48000u;
  std::vector<int16_t> pcm(kNumSamples, 0);
  for (uint32_t i = 0u; i < kNumSamples; ++i) {
    const double t = static_cast<double>(i) / static_cast<double>(kSampleRate);
    const double env = (t < 0.35) ? std::exp(-t * 5.0) : 0.18;
    const double s =
        0.55 * std::sin(2.0 * 3.14159265358979 * 330.0 * t) +
        0.25 * std::sin(2.0 * 3.14159265358979 * 660.0 * t);
    pcm[i] = static_cast<int16_t>(env * s * 14000.0);
  }

  ALuint buffer = 0u;
  alGenBuffers(1, &buffer);
  alBufferData(buffer, AL_FORMAT_MONO16, pcm.data(),
               static_cast<ALsizei>(pcm.size() * sizeof(int16_t)),
               static_cast<ALsizei>(kSampleRate));

  std::vector<ALuint> sources(static_cast<size_t>(voices), 0u);
  alGenSources(voices, sources.data());
  if (alGetError() != AL_NO_ERROR) {
    std::fprintf(stderr, "[efx-bench] alGenSources(%d) failed\n", voices);
    return 1;
  }

  for (int i = 0; i < voices; ++i) {
    const float ang = (6.2831853f * static_cast<float>(i)) / static_cast<float>(voices);
    const float radius = 2.0f + 0.15f * static_cast<float>(i);
    alSourcei(sources[i], AL_BUFFER, static_cast<ALint>(buffer));
    alSourcei(sources[i], AL_LOOPING, AL_TRUE);
    alSourcef(sources[i], AL_GAIN, 0.25f / std::sqrt(static_cast<float>(voices)));
    alSourcef(sources[i], AL_REFERENCE_DISTANCE, 1.5f);
    alSourcef(sources[i], AL_MAX_DISTANCE, 50.0f);
    alSource3f(sources[i], AL_POSITION, radius * std::cos(ang), 0.2f * std::sin(ang * 2.0f),
               radius * std::sin(ang));
    if (efxLoaded) {
      alSourcei(sources[i], AL_DIRECT_FILTER, static_cast<ALint>(filter));
      alSource3i(sources[i], AL_AUXILIARY_SEND_FILTER, static_cast<ALint>(slot), 0,
                 static_cast<ALint>(filter));
    }
  }

  alSourcePlayv(voices, sources.data());
  if (alGetError() != AL_NO_ERROR) {
    std::fprintf(stderr, "[efx-bench] alSourcePlayv failed\n");
    return 1;
  }

  LARGE_INTEGER freqLi{};
  QueryPerformanceFrequency(&freqLi);
  const int64_t qpcFreq = freqLi.QuadPart;

  const int totalTicks = seconds * 60;
  std::vector<double> tickUs;
  tickUs.reserve(static_cast<size_t>(totalTicks));

  int playingCount = 0;
  for (int tick = 0; tick < totalTicks; ++tick) {
    LARGE_INTEGER t0{};
    QueryPerformanceCounter(&t0);

    const float phase = static_cast<float>(tick) * 0.04f;
    const ALfloat ori[6] = {std::sin(phase * 0.3f), 0.0f, -std::cos(phase * 0.3f), 0.0f, 1.0f,
                            0.0f};
    alListener3f(AL_POSITION, 0.5f * std::sin(phase * 0.2f), 0.0f,
                 0.5f * std::cos(phase * 0.2f));
    alListenerfv(AL_ORIENTATION, ori);

    playingCount = 0;
    for (int i = 0; i < voices; ++i) {
      const float ang =
          ((6.2831853f * static_cast<float>(i)) / static_cast<float>(voices)) + phase * 0.25f;
      const float radius = 2.5f + 0.12f * static_cast<float>(i);
      const float px = radius * std::cos(ang);
      const float pz = radius * std::sin(ang);
      alSource3f(sources[i], AL_POSITION, px, 0.2f * std::sin(ang + phase), pz);
      alSource3f(sources[i], AL_VELOCITY, -0.25f * pz, 0.0f, 0.25f * px);
      alSourcef(sources[i], AL_PITCH, 0.96f + 0.08f * std::sin(phase + static_cast<float>(i)));
      ALint state = 0;
      ALint sampleOffset = 0;
      alGetSourcei(sources[i], AL_SOURCE_STATE, &state);
      alGetSourcei(sources[i], AL_SAMPLE_OFFSET, &sampleOffset);
      if (state == AL_PLAYING) {
        ++playingCount;
      }
    }

    LARGE_INTEGER t1{};
    QueryPerformanceCounter(&t1);
    tickUs.push_back(qpcToUs(t1.QuadPart - t0.QuadPart, qpcFreq));

    const double elapsedMs = tickUs.back() * 1.0e-3;
    if (elapsedMs < 16.0) {
      Sleep(static_cast<DWORD>(16.0 - elapsedMs));
    }
  }

  alSourceStopv(voices, sources.data());
  if (efxLoaded) {
    Sleep(150);
    for (int i = 0; i < voices; ++i) {
      alSourcei(sources[i], AL_DIRECT_FILTER, 0);
      alSource3i(sources[i], AL_AUXILIARY_SEND_FILTER, 0, 0, 0);
    }
    efx.deleteAuxSlots(1, &slot);
    efx.deleteFilters(1, &filter);
    efx.deleteEffects(1, &effect);
  }
  alDeleteSources(voices, sources.data());
  alDeleteBuffers(1, &buffer);
  alcMakeContextCurrent(nullptr);
  alcDestroyContext(ctx);
  alcCloseDevice(dev);

  std::sort(tickUs.begin(), tickUs.end());
  double sumUs = 0.0;
  for (double v : tickUs) {
    sumUs += v;
  }
  const double meanUs = sumUs / static_cast<double>(tickUs.size());
  const auto pct = [&](double q) {
    const size_t idx =
        std::min(tickUs.size() - 1u, static_cast<size_t>(q * static_cast<double>(tickUs.size())));
    return tickUs[idx];
  };

  std::printf(
      "[efx-bench] vendor=\"%s\" renderer=\"%s\" voices=%d efx=%d ticks=%d "
      "api_mean_us=%.1f p50_us=%.1f p95_us=%.1f p99_us=%.1f max_us=%.1f playing=%d\n",
      vendor ? vendor : "(null)", renderer ? renderer : "(null)", voices, efxLoaded ? 1 : 0,
      totalTicks, meanUs, pct(0.50), pct(0.95), pct(0.99), tickUs.back(), playingCount);
  return 0;
}
