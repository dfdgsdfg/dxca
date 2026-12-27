// SPDX-License-Identifier: LGPL-2.1-or-later
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "al_types.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

namespace {

bool check(bool cond, const char* msg) {
  if (!cond) {
    std::fprintf(stderr, "[openal-ext-harness] FAIL: %s\n", msg);
    return false;
  }
  return true;
}

double qpcToUs(int64_t ticks, int64_t freq) {
  return (static_cast<double>(ticks) * 1.0e6) / static_cast<double>(freq);
}

double percentileSorted(const std::vector<double>& v, double q) {
  if (v.empty()) {
    return 0.0;
  }
  const size_t idx = std::min<size_t>(
      v.size() - 1u, static_cast<size_t>(std::ceil(static_cast<double>(v.size()) * q)) - 1u);
  return v[idx];
}

struct OalProcs {
  HMODULE mod = nullptr;

  ALCdevice*(__cdecl* alcOpenDevice)(const ALCchar*) = nullptr;
  ALCboolean(__cdecl* alcCloseDevice)(ALCdevice*) = nullptr;
  ALCcontext*(__cdecl* alcCreateContext)(ALCdevice*, const ALCint*) = nullptr;
  ALCboolean(__cdecl* alcMakeContextCurrent)(ALCcontext*) = nullptr;
  void(__cdecl* alcDestroyContext)(ALCcontext*) = nullptr;
  ALCenum(__cdecl* alcGetError)(ALCdevice*) = nullptr;
  ALCboolean(__cdecl* alcIsExtensionPresent)(ALCdevice*, const ALCchar*) = nullptr;
  void*(__cdecl* alcGetProcAddress)(ALCdevice*, const ALCchar*) = nullptr;
  const ALCchar*(__cdecl* alcGetString)(ALCdevice*, ALCenum) = nullptr;
  void(__cdecl* alcGetIntegerv)(ALCdevice*, ALCenum, ALCsizei, ALCint*) = nullptr;

  ALenum(__cdecl* alGetError)(void) = nullptr;
  ALboolean(__cdecl* alIsExtensionPresent)(const ALchar*) = nullptr;
  void*(__cdecl* alGetProcAddress)(const ALchar*) = nullptr;
  void(__cdecl* alGenBuffers)(ALsizei, ALuint*) = nullptr;
  void(__cdecl* alDeleteBuffers)(ALsizei, const ALuint*) = nullptr;
  void(__cdecl* alBufferData)(ALuint, ALenum, const ALvoid*, ALsizei, ALsizei) = nullptr;
  void(__cdecl* alBufferi)(ALuint, ALenum, ALint) = nullptr;
  void(__cdecl* alBufferiv)(ALuint, ALenum, const ALint*) = nullptr;
  void(__cdecl* alGenSources)(ALsizei, ALuint*) = nullptr;
  void(__cdecl* alDeleteSources)(ALsizei, const ALuint*) = nullptr;
  void(__cdecl* alSourcei)(ALuint, ALenum, ALint) = nullptr;
  void(__cdecl* alSource3i)(ALuint, ALenum, ALint, ALint, ALint) = nullptr;
  void(__cdecl* alSourcef)(ALuint, ALenum, ALfloat) = nullptr;
  void(__cdecl* alSource3f)(ALuint, ALenum, ALfloat, ALfloat, ALfloat) = nullptr;
  void(__cdecl* alSourcePlay)(ALuint) = nullptr;
  void(__cdecl* alSourcePlayv)(ALsizei, const ALuint*) = nullptr;
  void(__cdecl* alSourceStop)(ALuint) = nullptr;
  void(__cdecl* alSourceStopv)(ALsizei, const ALuint*) = nullptr;
  void(__cdecl* alGetSourcei)(ALuint, ALenum, ALint*) = nullptr;
  void(__cdecl* alListener3f)(ALenum, ALfloat, ALfloat, ALfloat) = nullptr;
  void(__cdecl* alListenerfv)(ALenum, const ALfloat*) = nullptr;

  // EFX
  void(__cdecl* alGenEffects)(ALsizei, ALuint*) = nullptr;
  void(__cdecl* alDeleteEffects)(ALsizei, const ALuint*) = nullptr;
  void(__cdecl* alEffecti)(ALuint, ALenum, ALint) = nullptr;
  void(__cdecl* alEffectf)(ALuint, ALenum, ALfloat) = nullptr;
  void(__cdecl* alGenAuxiliaryEffectSlots)(ALsizei, ALuint*) = nullptr;
  void(__cdecl* alDeleteAuxiliaryEffectSlots)(ALsizei, const ALuint*) = nullptr;
  void(__cdecl* alAuxiliaryEffectSloti)(ALuint, ALenum, ALint) = nullptr;
  void(__cdecl* alAuxiliaryEffectSlotf)(ALuint, ALenum, ALfloat) = nullptr;

  // SOFT extensions
  void(__cdecl* alGetSourcei64vSOFT)(ALuint, ALenum, ALint64SOFT*) = nullptr;
  void(__cdecl* alGetSourcedvSOFT)(ALuint, ALenum, ALdouble*) = nullptr;
  void(__cdecl* alcDevicePauseSOFT)(ALCdevice*) = nullptr;
  void(__cdecl* alcDeviceResumeSOFT)(ALCdevice*) = nullptr;
  const ALCchar*(__cdecl* alcGetStringiSOFT)(ALCdevice*, ALCenum, ALCsizei) = nullptr;
  ALCboolean(__cdecl* alcResetDeviceSOFT)(ALCdevice*, const ALCint*) = nullptr;
  ALCdevice*(__cdecl* alcLoopbackOpenDeviceSOFT)(const ALCchar*) = nullptr;
  ALCboolean(__cdecl* alcIsRenderFormatSupportedSOFT)(ALCdevice*, ALCsizei, ALCenum,
                                                      ALCenum) = nullptr;
  void(__cdecl* alcRenderSamplesSOFT)(ALCdevice*, ALCvoid*, ALCsizei) = nullptr;

  template <typename T>
  void loadSym(T& dst, const char* name) {
    dst = reinterpret_cast<T>(GetProcAddress(mod, name));
  }

  bool load() {
    mod = LoadLibraryA("openal32.dll");
    if (!mod) {
      return false;
    }
    loadSym(alcOpenDevice, "alcOpenDevice");
    loadSym(alcCloseDevice, "alcCloseDevice");
    loadSym(alcCreateContext, "alcCreateContext");
    loadSym(alcMakeContextCurrent, "alcMakeContextCurrent");
    loadSym(alcDestroyContext, "alcDestroyContext");
    loadSym(alcGetError, "alcGetError");
    loadSym(alcIsExtensionPresent, "alcIsExtensionPresent");
    loadSym(alcGetProcAddress, "alcGetProcAddress");
    loadSym(alcGetString, "alcGetString");
    loadSym(alcGetIntegerv, "alcGetIntegerv");
    loadSym(alGetError, "alGetError");
    loadSym(alIsExtensionPresent, "alIsExtensionPresent");
    loadSym(alGetProcAddress, "alGetProcAddress");
    loadSym(alGenBuffers, "alGenBuffers");
    loadSym(alDeleteBuffers, "alDeleteBuffers");
    loadSym(alBufferData, "alBufferData");
    loadSym(alBufferi, "alBufferi");
    loadSym(alBufferiv, "alBufferiv");
    loadSym(alGenSources, "alGenSources");
    loadSym(alDeleteSources, "alDeleteSources");
    loadSym(alSourcei, "alSourcei");
    loadSym(alSource3i, "alSource3i");
    loadSym(alSourcef, "alSourcef");
    loadSym(alSource3f, "alSource3f");
    loadSym(alSourcePlay, "alSourcePlay");
    loadSym(alSourcePlayv, "alSourcePlayv");
    loadSym(alSourceStop, "alSourceStop");
    loadSym(alSourceStopv, "alSourceStopv");
    loadSym(alGetSourcei, "alGetSourcei");
    loadSym(alListener3f, "alListener3f");
    loadSym(alListenerfv, "alListenerfv");
    return alcOpenDevice && alcCloseDevice && alcCreateContext && alcMakeContextCurrent &&
           alcDestroyContext && alcIsExtensionPresent && alGetError && alGenBuffers &&
           alDeleteBuffers && alBufferData && alGenSources && alDeleteSources && alSourcei &&
           alSourcef && alSource3f && alSourcePlay && alSourcePlayv && alSourceStopv &&
           alGetSourcei && alListener3f && alListenerfv;
  }

  void loadEfxAndSoft(ALCdevice* dev) {
    auto getAl = [&](auto& fn, const char* name) {
      using FnT = std::remove_reference_t<decltype(fn)>;
      void* p = alGetProcAddress ? alGetProcAddress(name) : nullptr;
      if (!p && mod) p = reinterpret_cast<void*>(GetProcAddress(mod, name));
      fn = reinterpret_cast<FnT>(p);
    };
    auto getAlc = [&](auto& fn, const char* name) {
      using FnT = std::remove_reference_t<decltype(fn)>;
      void* p = alcGetProcAddress ? alcGetProcAddress(dev, name) : nullptr;
      if (!p && mod) p = reinterpret_cast<void*>(GetProcAddress(mod, name));
      fn = reinterpret_cast<FnT>(p);
    };

    getAl(alGenEffects, "alGenEffects");
    getAl(alDeleteEffects, "alDeleteEffects");
    getAl(alEffecti, "alEffecti");
    getAl(alEffectf, "alEffectf");
    getAl(alGenAuxiliaryEffectSlots, "alGenAuxiliaryEffectSlots");
    getAl(alDeleteAuxiliaryEffectSlots, "alDeleteAuxiliaryEffectSlots");
    getAl(alAuxiliaryEffectSloti, "alAuxiliaryEffectSloti");
    getAl(alAuxiliaryEffectSlotf, "alAuxiliaryEffectSlotf");
    getAl(alGetSourcei64vSOFT, "alGetSourcei64vSOFT");
    getAl(alGetSourcedvSOFT, "alGetSourcedvSOFT");

    getAlc(alcDevicePauseSOFT, "alcDevicePauseSOFT");
    getAlc(alcDeviceResumeSOFT, "alcDeviceResumeSOFT");
    getAlc(alcGetStringiSOFT, "alcGetStringiSOFT");
    getAlc(alcResetDeviceSOFT, "alcResetDeviceSOFT");
    getAlc(alcLoopbackOpenDeviceSOFT, "alcLoopbackOpenDeviceSOFT");
    getAlc(alcIsRenderFormatSupportedSOFT, "alcIsRenderFormatSupportedSOFT");
    getAlc(alcRenderSamplesSOFT, "alcRenderSamplesSOFT");
  }
};

std::vector<uint8_t> buildMsAdpcmBlocks(uint32_t numBlocks) {
  // spb=500 -> blkAlign = 7 + (498 / 2) = 256 bytes.
  constexpr size_t kBlkAlign = 256u;
  std::vector<uint8_t> out(static_cast<size_t>(numBlocks) * kBlkAlign, 0u);
  for (uint32_t b = 0u; b < numBlocks; ++b) {
    uint8_t* blk = out.data() + static_cast<size_t>(b) * kBlkAlign;
    blk[0] = 0u;
    const int16_t delta = 320;
    const int16_t s1 = 1400;
    const int16_t s2 = -1400;
    std::memcpy(blk + 1u, &delta, 2u);
    std::memcpy(blk + 3u, &s1, 2u);
    std::memcpy(blk + 5u, &s2, 2u);
    for (size_t p = 7u; p < kBlkAlign; ++p) {
      blk[p] = ((p & 1u) == 0u) ? 0x3Du : 0xD3u;
    }
  }
  return out;
}

std::vector<uint8_t> buildIma4Blocks(uint32_t numBlocks) {
  // spb=65 -> blkAlign = 4 + (64 / 2) = 36 bytes.
  constexpr size_t kBlkAlign = 36u;
  std::vector<uint8_t> out(static_cast<size_t>(numBlocks) * kBlkAlign, 0u);
  for (uint32_t b = 0u; b < numBlocks; ++b) {
    uint8_t* blk = out.data() + static_cast<size_t>(b) * kBlkAlign;
    const int16_t pred = 0;
    std::memcpy(blk, &pred, 2u);
    blk[2] = 28u;
    blk[3] = 0u;
    for (size_t p = 4u; p < kBlkAlign; ++p) {
      blk[p] = ((p & 1u) == 0u) ? 0x2Au : 0xA2u;
    }
  }
  return out;
}

}  // namespace

int main() {
  SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);

  char envBuf[16] = {};
  const bool expectDxca =
      (GetEnvironmentVariableA("DXCA_METRICS", envBuf, sizeof(envBuf)) > 0 && envBuf[0] == '1');

  LARGE_INTEGER freqLi{};
  QueryPerformanceFrequency(&freqLi);
  const int64_t qpcFreq = freqLi.QuadPart;

  OalProcs al{};
  if (!al.load()) {
    if (expectDxca) {
      check(false, "LoadLibraryA(openal32.dll) failed under dxca");
      return 1;
    }
    std::printf("[skip-baseline] openal32.dll not present in baseline prefix\n");
    return 0;
  }

  const bool isDxca = (GetModuleHandleA("winedxca.dll") != nullptr);
  if (!check(!expectDxca || isDxca, "DXCA_METRICS=1 set but winedxca.dll not loaded")) {
    return 1;
  }

  ALCdevice* dev = al.alcOpenDevice(nullptr);
  if (!check(dev != nullptr, "alcOpenDevice failed")) {
    return 1;
  }
  ALCcontext* ctx = al.alcCreateContext(dev, nullptr);
  if (!check(ctx != nullptr && al.alcMakeContextCurrent(ctx) == ALC_TRUE, "context setup failed")) {
    return 1;
  }
  al.loadEfxAndSoft(dev);

  // 1. Check SOFT / EXT extensions.
  constexpr uint32_t kRate = 48000u;
  constexpr uint32_t kFrames = 48000u;
  std::vector<int16_t> pcm(kFrames, 0);
  for (uint32_t i = 0u; i < kFrames; ++i) {
    const double t = static_cast<double>(i) / static_cast<double>(kRate);
    pcm[i] = static_cast<int16_t>(std::lround((0.40 * std::sin(6.283185307179586 * 349.23 * t) +
                                               0.20 * std::sin(6.283185307179586 * 523.25 * t)) *
                                              16000.0));
  }

  ALuint bufs[3]{};
  al.alGenBuffers(3, bufs);
  al.alBufferData(bufs[0], AL_FORMAT_MONO16, pcm.data(),
                  static_cast<ALsizei>(pcm.size() * sizeof(int16_t)), kRate);

  if (al.alIsExtensionPresent("AL_SOFT_loop_points") == AL_TRUE && al.alBufferiv) {
    const ALint pts[2] = {4800, 43200};
    al.alBufferiv(bufs[0], AL_LOOP_POINTS_SOFT, pts);
    if (isDxca && !check(al.alGetError() == AL_NO_ERROR, "AL_LOOP_POINTS_SOFT failed")) {
      return 1;
    }
  } else if (isDxca) {
    check(false, "AL_SOFT_loop_points missing under dxca");
    return 1;
  }

  bool compressedReady = false;
  if (al.alIsExtensionPresent("AL_SOFT_MSADPCM") == AL_TRUE &&
      al.alIsExtensionPresent("AL_EXT_IMA4") == AL_TRUE && al.alBufferi) {
    const auto msBytes = buildMsAdpcmBlocks(60u);
    const auto imaBytes = buildIma4Blocks(400u);
    al.alBufferi(bufs[1], AL_UNPACK_BLOCK_ALIGNMENT_SOFT, 500);
    al.alBufferData(bufs[1], AL_FORMAT_MONO_MSADPCM_SOFT, msBytes.data(),
                    static_cast<ALsizei>(msBytes.size()), kRate);
    const ALenum eMs = al.alGetError();
    al.alBufferi(bufs[2], AL_UNPACK_BLOCK_ALIGNMENT_SOFT, 65);
    al.alBufferData(bufs[2], AL_FORMAT_MONO_IMA4, imaBytes.data(),
                    static_cast<ALsizei>(imaBytes.size()), kRate);
    const ALenum eIma = al.alGetError();
    if (isDxca && !check(eMs == AL_NO_ERROR && eIma == AL_NO_ERROR,
                         "AL_SOFT_MSADPCM / AL_EXT_IMA4 upload failed")) {
      return 1;
    }
    compressedReady = (eMs == AL_NO_ERROR && eIma == AL_NO_ERROR);
  } else if (isDxca) {
    check(false, "AL_SOFT_MSADPCM / AL_EXT_IMA4 missing under dxca");
    return 1;
  }

  // 2. Build 16 moving 3D sources + 2 aux slots sweeping through all 14 EFX effects.
  static constexpr ALenum kEfxTypes[14] = {
      AL_EFFECT_EAXREVERB,
      AL_EFFECT_REVERB,
      AL_EFFECT_CHORUS,
      AL_EFFECT_DISTORTION,
      AL_EFFECT_ECHO,
      AL_EFFECT_FLANGER,
      AL_EFFECT_FREQUENCY_SHIFTER,
      AL_EFFECT_VOCAL_MORPHER,
      AL_EFFECT_PITCH_SHIFTER,
      AL_EFFECT_RING_MODULATOR,
      AL_EFFECT_AUTOWAH,
      AL_EFFECT_COMPRESSOR,
      AL_EFFECT_EQUALIZER,
      AL_EFFECT_DEDICATED_DIALOGUE,
  };

  const bool hasEfx =
      (al.alcIsExtensionPresent(dev, "ALC_EXT_EFX") == ALC_TRUE && al.alGenEffects &&
       al.alGenAuxiliaryEffectSlots && al.alEffecti && al.alAuxiliaryEffectSloti);
  if (isDxca && !check(hasEfx, "ALC_EXT_EFX missing under dxca")) {
    return 1;
  }

  ALuint effects[14]{};
  ALuint slots[2]{};
  if (hasEfx) {
    al.alGenEffects(14, effects);
    al.alGenAuxiliaryEffectSlots(2, slots);
    for (int i = 0; i < 14; ++i) {
      al.alEffecti(effects[i], AL_EFFECT_TYPE, kEfxTypes[i]);
      const ALenum err = al.alGetError();
      if (isDxca && !check(err == AL_NO_ERROR, "EFX effect creation failed for one of 14 types")) {
        return 1;
      }
    }
    al.alAuxiliaryEffectSloti(slots[0], AL_EFFECTSLOT_EFFECT, static_cast<ALint>(effects[0]));
    al.alAuxiliaryEffectSloti(slots[1], AL_EFFECTSLOT_EFFECT, static_cast<ALint>(effects[4]));
  }

  constexpr int kSources = 16;
  ALuint sources[kSources]{};
  al.alGenSources(kSources, sources);
  for (int i = 0; i < kSources; ++i) {
    ALuint bid = bufs[0];
    if (compressedReady && i == 14) bid = bufs[1];
    if (compressedReady && i == 15) bid = bufs[2];
    al.alSourcei(sources[i], AL_BUFFER, static_cast<ALint>(bid));
    al.alSourcei(sources[i], AL_LOOPING, AL_TRUE);
    al.alSourcef(sources[i], AL_GAIN, 0.10f);
    if (hasEfx && al.alSource3i) {
      al.alSource3i(sources[i], AL_AUXILIARY_SEND_FILTER, static_cast<ALint>(slots[i & 1]), 0, 0);
    }
  }
  al.alSourcePlayv(kSources, sources);

  // Check ALC_SOFT_HRTF specifier & reset device under dxca.
  if (al.alcIsExtensionPresent(dev, "ALC_SOFT_HRTF") == ALC_TRUE && al.alcGetStringiSOFT &&
      al.alcResetDeviceSOFT) {
    ALCint numHrtf = 0;
    al.alcGetIntegerv(dev, ALC_NUM_HRTF_SPECIFIERS_SOFT, 1, &numHrtf);
    const ALCchar* hrtfName = al.alcGetStringiSOFT(dev, ALC_HRTF_SPECIFIER_SOFT, 0);
    const ALCint attrs[] = {ALC_HRTF_SOFT, ALC_TRUE, 0};
    const ALCboolean resetOk = al.alcResetDeviceSOFT(dev, attrs);
    if (isDxca && !check(numHrtf >= 1 && hrtfName && hrtfName[0] != '\0' && resetOk == ALC_TRUE,
                         "ALC_SOFT_HRTF query/reset failed")) {
      return 1;
    }
  } else if (isDxca) {
    check(false, "ALC_SOFT_HRTF missing under dxca");
    return 1;
  }

  // Run ~2.3 seconds of 60 Hz 3D scene sweep across all 14 EFX effects + pause/latency checks.
  std::vector<double> tickUs;
  tickUs.reserve(140u);
  ALint64SOFT latPair[2]{};
  ALdouble secPair[2]{};
  bool pauseTested = false;

  for (int tick = 0; tick < 140; ++tick) {
    LARGE_INTEGER t0{};
    QueryPerformanceCounter(&t0);

    const float phase = static_cast<float>(tick) * 0.045f;
    const ALfloat ori[6] = {
        std::sin(phase * 0.2f), 0.0f, -std::cos(phase * 0.2f), 0.0f, 1.0f, 0.0f};
    al.alListener3f(AL_POSITION, 0.2f * std::sin(phase), 0.0f, 0.2f * std::cos(phase));
    al.alListenerfv(AL_ORIENTATION, ori);

    for (int i = 0; i < kSources; ++i) {
      const float ang =
          (6.2831853f * static_cast<float>(i)) / static_cast<float>(kSources) + phase * 0.4f;
      const float r = 2.0f + 0.15f * static_cast<float>(i);
      al.alSource3f(sources[i], AL_POSITION, r * std::cos(ang), 0.0f, r * std::sin(ang));
    }

    if (hasEfx && (tick % 10) == 0) {
      const int effIdx = (tick / 10) % 14;
      al.alAuxiliaryEffectSloti(slots[0], AL_EFFECTSLOT_EFFECT,
                                static_cast<ALint>(effects[effIdx]));
    }

    if (al.alGetSourcei64vSOFT && al.alGetSourcedvSOFT && tick == 100) {
      al.alGetSourcei64vSOFT(sources[0], AL_SAMPLE_OFFSET_LATENCY_SOFT, latPair);
      al.alGetSourcedvSOFT(sources[0], AL_SEC_OFFSET_LATENCY_SOFT, secPair);
      if (isDxca && !check(latPair[0] >= 0 && latPair[1] >= 0 && secPair[0] >= 0.0,
                           "AL_SOFT_source_latency returned negative offset/latency")) {
        return 1;
      }
    }

    if (!pauseTested && tick == 70 && al.alcDevicePauseSOFT && al.alcDeviceResumeSOFT) {
      pauseTested = true;
      al.alcDevicePauseSOFT(dev);
      Sleep(15u);
      al.alcDeviceResumeSOFT(dev);
    }

    LARGE_INTEGER t1{};
    QueryPerformanceCounter(&t1);
    tickUs.push_back(qpcToUs(t1.QuadPart - t0.QuadPart, qpcFreq));
    Sleep(16u);
  }

  al.alSourceStopv(kSources, sources);
  if (hasEfx) {
    for (int i = 0; i < kSources; ++i) {
      if (al.alSource3i) al.alSource3i(sources[i], AL_AUXILIARY_SEND_FILTER, 0, 0, 0);
    }
    al.alDeleteAuxiliaryEffectSlots(2, slots);
    al.alDeleteEffects(14, effects);
  }
  al.alDeleteSources(kSources, sources);

  // Lazy source pool exhaustion check: 128 generated handles, 70 concurrent Play().
  {
    constexpr ALsizei kManySources = 128;
    constexpr ALsizei kConcurrentPlay = 70;
    std::vector<ALuint> manySources(kManySources, 0u);
    (void)al.alGetError();
    al.alGenSources(kManySources, manySources.data());
    const ALenum genErr = al.alGetError();
    bool allNonZero = true;
    for (ALuint sid : manySources) {
      if (sid == 0u) allNonZero = false;
    }
    if (genErr != AL_NO_ERROR || !allNonZero) {
      std::fprintf(stderr, "[openal-ext-harness] FAIL: alGenSources(128) failed err=0x%04x\n",
                   static_cast<unsigned>(genErr));
      al.alDeleteBuffers(3, bufs);
      al.alcMakeContextCurrent(nullptr);
      al.alcDestroyContext(ctx);
      al.alcCloseDevice(dev);
      return 1;
    }
    for (ALsizei i = 0; i < kManySources; ++i) {
      al.alSourcei(manySources[i], AL_BUFFER, static_cast<ALint>(bufs[0]));
      al.alSourcef(manySources[i], AL_GAIN, 0.05f);
      al.alSourcei(manySources[i], AL_LOOPING, AL_TRUE);
    }
    al.alSourcePlayv(kConcurrentPlay, manySources.data());
    const ALenum playErr = al.alGetError();
    if (!check(playErr == AL_NO_ERROR, "alSourcePlayv(70) failed")) {
      al.alSourceStopv(kManySources, manySources.data());
      al.alDeleteSources(kManySources, manySources.data());
      al.alDeleteBuffers(3, bufs);
      al.alcMakeContextCurrent(nullptr);
      al.alcDestroyContext(ctx);
      al.alcCloseDevice(dev);
      return 1;
    }
    Sleep(30u);
    ALint st = 0;
    al.alGetSourcei(manySources[kConcurrentPlay - 1], AL_SOURCE_STATE, &st);
    if (!check(st == AL_PLAYING, "lazy source kConcurrentPlay-1 state != AL_PLAYING")) {
      al.alSourceStopv(kManySources, manySources.data());
      al.alDeleteSources(kManySources, manySources.data());
      al.alDeleteBuffers(3, bufs);
      al.alcMakeContextCurrent(nullptr);
      al.alcDestroyContext(ctx);
      al.alcCloseDevice(dev);
      return 1;
    }
    al.alSourceStopv(kManySources, manySources.data());
    al.alDeleteSources(kManySources, manySources.data());
  }

  al.alDeleteBuffers(3, bufs);
  al.alcMakeContextCurrent(nullptr);
  al.alcDestroyContext(ctx);
  al.alcCloseDevice(dev);

  // 3. ALC_SOFT_loopback offline render verification.
  double loopbackRms = 0.0;
  if (al.alcIsExtensionPresent(nullptr, "ALC_SOFT_loopback") == ALC_TRUE &&
      al.alcLoopbackOpenDeviceSOFT && al.alcIsRenderFormatSupportedSOFT &&
      al.alcRenderSamplesSOFT) {
    ALCdevice* lbDev = al.alcLoopbackOpenDeviceSOFT("dxca-loopback");
    if (!check(lbDev != nullptr, "alcLoopbackOpenDeviceSOFT failed")) {
      return 1;
    }
    const ALCboolean fmtOk =
        al.alcIsRenderFormatSupportedSOFT(lbDev, 48000, ALC_STEREO_SOFT, ALC_SHORT_SOFT);
    if (!check(fmtOk == ALC_TRUE, "alcIsRenderFormatSupportedSOFT(48k STEREO SHORT) failed")) {
      al.alcCloseDevice(lbDev);
      return 1;
    }
    const ALCint lbAttrs[] = {
        ALC_FREQUENCY,  48000, ALC_FORMAT_CHANNELS_SOFT, ALC_STEREO_SOFT, ALC_FORMAT_TYPE_SOFT,
        ALC_SHORT_SOFT, 0,
    };
    ALCcontext* lbCtx = al.alcCreateContext(lbDev, lbAttrs);
    if (!check(lbCtx != nullptr && al.alcMakeContextCurrent(lbCtx) == ALC_TRUE,
               "loopback alcCreateContext failed")) {
      al.alcCloseDevice(lbDev);
      return 1;
    }
    ALuint lbBuf = 0u;
    ALuint lbSrc = 0u;
    al.alGenBuffers(1, &lbBuf);
    al.alBufferData(lbBuf, AL_FORMAT_MONO16, pcm.data(),
                    static_cast<ALsizei>(pcm.size() * sizeof(int16_t)), kRate);
    al.alGenSources(1, &lbSrc);
    al.alSourcei(lbSrc, AL_BUFFER, static_cast<ALint>(lbBuf));
    al.alSourcef(lbSrc, AL_GAIN, 0.8f);
    al.alSourcePlay(lbSrc);

    std::vector<int16_t> rendered(4800u * 2u, 0);
    al.alcRenderSamplesSOFT(lbDev, rendered.data(), 4800);
    double sumSq = 0.0;
    for (int16_t s : rendered) {
      const double v = static_cast<double>(s) / 32768.0;
      sumSq += v * v;
    }
    loopbackRms = std::sqrt(sumSq / static_cast<double>(rendered.size()));
    if (!check(loopbackRms > 0.02, "ALC_SOFT_loopback rendered silence / RMS <= 0.02")) {
      return 1;
    }

    al.alSourceStop(lbSrc);
    al.alDeleteSources(1, &lbSrc);
    al.alDeleteBuffers(1, &lbBuf);
    al.alcMakeContextCurrent(nullptr);
    al.alcDestroyContext(lbCtx);
    al.alcCloseDevice(lbDev);
  } else if (isDxca) {
    check(false, "ALC_SOFT_loopback missing under dxca");
    return 1;
  }

  std::sort(tickUs.begin(), tickUs.end());
  std::printf(
      "[openal-ext-harness] PASS dxca=%d efx=14 loopback_rms=%.4f sec_off=%.3f "
      "tick_p50=%.1fus tick_p99=%.1fus tick_max=%.1fus\n",
      isDxca ? 1 : 0, loopbackRms, secPair[0], percentileSorted(tickUs, 0.50),
      percentileSorted(tickUs, 0.99), tickUs.empty() ? 0.0 : tickUs.back());
  return 0;
}
