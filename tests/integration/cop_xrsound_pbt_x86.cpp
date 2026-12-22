#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "al_types.h"

#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <vector>

namespace {

constexpr uint64_t kSeed = 0x434F505045504254ull;
constexpr uint32_t kNumTargets = 32u;
constexpr uint32_t kBufsPerTarget = 3u;

class SplitMix64 {
public:
  explicit SplitMix64(uint64_t seed) noexcept : state_(seed) {}
  uint64_t nextU64() noexcept {
    uint64_t z = (state_ += 0x9E3779B97F4A7C15ull);
    z = (z ^ (z >> 30u)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27u)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31u);
  }
  uint32_t range(uint32_t lo, uint32_t hiExcl) noexcept {
    return (hiExcl <= lo) ? lo : (lo + static_cast<uint32_t>(nextU64() % (hiExcl - lo)));
  }
  bool coin(uint32_t num, uint32_t den) noexcept { return den > 0u && (nextU64() % den) < num; }

private:
  uint64_t state_;
};

bool check(bool cond, const char* msg) {
  if (!cond) {
    std::fprintf(stderr, "[cop-xrsound-pe-pbt] FAIL: %s\n", msg);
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

void fillToneChunk(std::vector<int16_t>& pcm, bool stereo, uint32_t freqRate, double hz) {
  const uint32_t ch = stereo ? 2u : 1u;
  const uint32_t frames = (freqRate * 15u) / 1000u;  // 15 ms chunk (3 x 15ms = 45ms stream)
  pcm.resize(static_cast<size_t>(frames) * ch);
  for (uint32_t f = 0u; f < frames; ++f) {
    const double t = static_cast<double>(f) / static_cast<double>(freqRate);
    const int16_t s =
        static_cast<int16_t>(std::sin(2.0 * 3.14159265358979323846 * hz * t) * 7000.0);
    for (uint32_t c = 0u; c < ch; ++c) {
      pcm[static_cast<size_t>(f) * ch + c] = s;
    }
  }
}

struct EaxGuid {
  uint32_t d1;
  uint16_t d2;
  uint16_t d3;
  uint8_t d4[8];
};

constexpr EaxGuid kEax20ListenerGuid = {
    0x0306A6A8u, 0xB224u, 0x11d2u, {0x99u, 0xE5u, 0x00u, 0x00u, 0xE8u, 0xD8u, 0xC7u, 0x22u}};

struct TargetState {
  ALuint src = 0u;
  std::array<ALuint, kBufsPerTarget> bufs{};
  bool rendering = false;
  bool isStereo = false;
  uint32_t sampleRate = 48000u;
  std::array<ALuint, 16> expectedFifo{};
  uint32_t head = 0u;
  uint32_t count = 0u;
};

}  // namespace

int main() {
  using EaxSetFn = ALenum(__cdecl*)(const ALvoid*, ALuint, ALuint, ALvoid*, ALuint);
  using EaxGetFn = ALenum(__cdecl*)(const ALvoid*, ALuint, ALuint, ALvoid*, ALuint);

  // Verify X-Ray optional log pointer export exists in openal32.dll IAT/EAT.
  HMODULE hOal = GetModuleHandleA("openal32.dll");
  if (!check(hOal != nullptr && GetProcAddress(hOal, "?pLog@@3P6AXPAD@ZA") != nullptr,
             "missing X-Ray ?pLog@@3P6AXPAD@ZA data export")) {
    return 1;
  }

  // Phase A: OpenALDeviceList::Enumerate behavioral match
  if (!check(alcIsExtensionPresent(nullptr, "ALC_ENUMERATION_EXT") == ALC_TRUE,
             "ALC_ENUMERATION_EXT missing")) {
    return 1;
  }
  const ALCchar* devList = alcGetString(nullptr, ALC_DEVICE_SPECIFIER);
  if (!check(devList != nullptr && *devList != '\0', "empty ALC_DEVICE_SPECIFIER")) {
    return 1;
  }

  uint32_t enumeratedCount = 0u;
  for (const char* p = devList; *p != '\0'; p += std::strlen(p) + 1u) {
    ALCdevice* d = alcOpenDevice(p);
    if (!check(d != nullptr, "alcOpenDevice(enumerated name) failed")) {
      return 1;
    }
    ALCcontext* c = alcCreateContext(d, nullptr);
    if (!check(c != nullptr && alcMakeContextCurrent(c) == ALC_TRUE,
               "context create/make current failed during enumeration")) {
      return 1;
    }
    const char* reported = alcGetString(d, ALC_DEVICE_SPECIFIER);
    if (!check(reported != nullptr && std::strcmp(reported, p) == 0,
               "alcGetString(dev, ALC_DEVICE_SPECIFIER) lost enumerated device name")) {
      return 1;
    }
    ALCint major[4] = {};
    ALCint minor[4] = {};
    alcGetIntegerv(d, ALC_MAJOR_VERSION, 4, major);
    alcGetIntegerv(d, ALC_MINOR_VERSION, 4, minor);
    if (!check(major[0] >= 1 && alcGetError(d) == ALC_NO_ERROR,
               "alcGetIntegerv version check failed")) {
      return 1;
    }
    if (!check(alIsExtensionPresent("EAX2.0") == AL_TRUE &&
                   alIsExtensionPresent("ALC_EXT_EFX") == AL_TRUE,
               "EAX2.0 or ALC_EXT_EFX not advertised on enumerated device")) {
      return 1;
    }
    alcMakeContextCurrent(nullptr);
    alcDestroyContext(c);
    alcCloseDevice(d);
    ++enumeratedCount;
  }

  // Phase B: CSoundRender_CoreA initialization + EAXTestSupport(2..15) + NaN guard
  ALCdevice* dev = alcOpenDevice(nullptr);
  ALCcontext* ctx = dev ? alcCreateContext(dev, nullptr) : nullptr;
  if (!check(dev != nullptr && ctx != nullptr && alcMakeContextCurrent(ctx) == ALC_TRUE,
             "default device/context setup failed")) {
    return 1;
  }
  (void)alGetError();
  (void)alcGetError(dev);

  auto eaxSetFn = reinterpret_cast<EaxSetFn>(alGetProcAddress("EAXSet"));
  auto eaxGetFn = reinterpret_cast<EaxGetFn>(alGetProcAddress("EAXGet"));
  if (!check(eaxSetFn != nullptr && eaxGetFn != nullptr, "EAXSet/EAXGet missing")) {
    return 1;
  }

  for (ALuint prop = 2u; prop <= 15u; ++prop) {
    uint32_t val = 0u;
    if (!check(eaxGetFn(&kEax20ListenerGuid, prop, 0u, &val, sizeof(val)) == AL_NO_ERROR,
               "EAXTestSupport EAXGet failed")) {
      return 1;
    }
    if (!check(eaxSetFn(&kEax20ListenerGuid, prop, 0u, &val, sizeof(val)) == AL_NO_ERROR,
               "EAXTestSupport immediate EAXSet failed")) {
      return 1;
    }
    if (!check(
            eaxSetFn(&kEax20ListenerGuid, prop | 0x80000000u, 0u, &val, sizeof(val)) == AL_NO_ERROR,
            "EAXTestSupport deferred EAXSet failed")) {
      return 1;
    }
  }
  if (!check(eaxSetFn(&kEax20ListenerGuid, 0u, 0u, nullptr, 0u) == AL_NO_ERROR,
             "EAXSet deferred commit failed")) {
    return 1;
  }

  // Verify NaN rejection on alListenerf & alSourcef before running randomized loop.
  alListenerf(AL_GAIN, std::numeric_limits<float>::quiet_NaN());
  if (!check(alGetError() == AL_INVALID_VALUE, "NaN alListenerf(AL_GAIN) was not rejected")) {
    return 1;
  }

  // Phase C: 32-target CSoundRender_TargetA randomized CoP workload campaign
  std::array<TargetState, kNumTargets> targets{};
  for (uint32_t t = 0u; t < kNumTargets; ++t) {
    alGenBuffers(static_cast<ALsizei>(kBufsPerTarget), targets[t].bufs.data());
    alGenSources(1, &targets[t].src);
    if (!check(alGetError() == AL_NO_ERROR && targets[t].src != 0u,
               "TargetA alGenBuffers/alGenSources failed")) {
      return 1;
    }
    alSourcei(targets[t].src, AL_LOOPING, AL_FALSE);
    alSourcef(targets[t].src, AL_MIN_GAIN, 0.0f);
    alSourcef(targets[t].src, AL_MAX_GAIN, 1.0f);
    alSourcef(targets[t].src, AL_GAIN, 0.1f);
    alSourcef(targets[t].src, AL_PITCH, 1.0f);
    if (!check(alGetError() == AL_NO_ERROR, "TargetA initial source setup failed")) {
      return 1;
    }
  }

  alSourcef(targets[0].src, AL_GAIN, std::numeric_limits<float>::quiet_NaN());
  if (!check(alGetError() == AL_INVALID_VALUE, "NaN alSourcef(AL_GAIN) was not rejected")) {
    return 1;
  }

  SplitMix64 rng(kSeed);
  std::vector<int16_t> pcm;
  uint32_t starts = 0u;
  uint32_t refills = 0u;
  uint32_t rewinds = 0u;
  uint32_t stopsInitialOk = 0u;
  uint32_t underrunRestarts = 0u;
  uint32_t eaxCommits = 0u;

  for (uint32_t tick = 0u; tick < 240u; ++tick) {
    // Drive randomized actions on several targets each tick (just like CoP sound update).
    for (uint32_t step = 0u; step < 6u; ++step) {
      const uint32_t ti = rng.range(0u, kNumTargets);
      TargetState& tgt = targets[ti];
      const uint32_t op = rng.range(0u, 8u);

      if ((op <= 1u && !tgt.rendering) || (tick < 16u && !tgt.rendering)) {
        tgt.isStereo = rng.coin(1, 3);
        tgt.sampleRate = rng.coin(1, 4) ? 44100u : 48000u;
        const ALenum fmt = tgt.isStereo ? AL_FORMAT_STEREO16 : AL_FORMAT_MONO16;
        tgt.head = 0u;
        tgt.count = 0u;
        for (uint32_t b = 0u; b < kBufsPerTarget; ++b) {
          fillToneChunk(pcm, tgt.isStereo, tgt.sampleRate, 260.0 + static_cast<double>(ti) * 12.0);
          alBufferData(tgt.bufs[b], fmt, pcm.data(),
                       static_cast<ALsizei>(pcm.size() * sizeof(int16_t)),
                       static_cast<ALsizei>(tgt.sampleRate));
          tgt.expectedFifo[tgt.count++] = tgt.bufs[b];
        }
        alSourceQueueBuffers(tgt.src, static_cast<ALsizei>(kBufsPerTarget), tgt.bufs.data());
        alSourcePlay(tgt.src);
        tgt.rendering = true;
        ++starts;
      } else if (op >= 2u && op <= 4u && tgt.rendering) {
        ALint processed = 0;
        alGetSourcei(tgt.src, AL_BUFFERS_PROCESSED, &processed);
        if (processed > 0) {
          const ALenum fmt = tgt.isStereo ? AL_FORMAT_STEREO16 : AL_FORMAT_MONO16;
          for (ALint p = 0; p < processed; ++p) {
            ALuint popped = 0u;
            alSourceUnqueueBuffers(tgt.src, 1, &popped);
            if (!check(tgt.count > 0u && popped == tgt.expectedFifo[tgt.head],
                       "alSourceUnqueueBuffers returned out-of-order FIFO buffer")) {
              return 1;
            }
            tgt.head = (tgt.head + 1u) % 16u;
            --tgt.count;
            fillToneChunk(pcm, tgt.isStereo, tgt.sampleRate, 320.0 + static_cast<double>(tick));
            alBufferData(popped, fmt, pcm.data(),
                         static_cast<ALsizei>(pcm.size() * sizeof(int16_t)),
                         static_cast<ALsizei>(tgt.sampleRate));
            const uint32_t tail = (tgt.head + tgt.count) % 16u;
            tgt.expectedFifo[tail] = popped;
            ++tgt.count;
            alSourceQueueBuffers(tgt.src, 1, &popped);
            ++refills;
          }
        } else {
          ALint state = 0;
          alGetSourcei(tgt.src, AL_SOURCE_STATE, &state);
          if (state != AL_PLAYING) {
            alSourcePlay(tgt.src);
            ++underrunRestarts;
          }
        }
      } else if (op == 5u && tgt.rendering) {
        // CoP rewind: alSourceStop + alSourcei(AL_BUFFER, 0) + immediate alBufferData + queue + play
        alSourceStop(tgt.src);
        alSourcei(tgt.src, AL_BUFFER, 0);
        tgt.head = 0u;
        tgt.count = 0u;
        const ALenum fmt = tgt.isStereo ? AL_FORMAT_STEREO16 : AL_FORMAT_MONO16;
        for (uint32_t b = 0u; b < kBufsPerTarget; ++b) {
          fillToneChunk(pcm, tgt.isStereo, tgt.sampleRate, 480.0);
          alBufferData(tgt.bufs[b], fmt, pcm.data(),
                       static_cast<ALsizei>(pcm.size() * sizeof(int16_t)),
                       static_cast<ALsizei>(tgt.sampleRate));
          tgt.expectedFifo[tgt.count++] = tgt.bufs[b];
        }
        alSourceQueueBuffers(tgt.src, static_cast<ALsizei>(kBufsPerTarget), tgt.bufs.data());
        alSourcePlay(tgt.src);
        ++rewinds;
      } else if (op == 6u && tgt.rendering) {
        // CoP stop: alSourceStop + alSourcei(AL_BUFFER, 0) + alSourcei(AL_SOURCE_RELATIVE, 1)
        alSourceStop(tgt.src);
        alSourcei(tgt.src, AL_BUFFER, 0);
        alSourcei(tgt.src, AL_SOURCE_RELATIVE, 1);
        tgt.head = 0u;
        tgt.count = 0u;
        tgt.rendering = false;
        ALint stImmediate = 0;
        alGetSourcei(tgt.src, AL_SOURCE_STATE, &stImmediate);
        if (!check(stImmediate == AL_INITIAL,
                   "TargetA stop + AL_BUFFER=0 did not immediately reset PE state to AL_INITIAL")) {
          return 1;
        }
        ++stopsInitialOk;
      } else {
        // CoP fill_parameters (Z-flipped pos + 0.75 rolloff)
        alSourcef(tgt.src, AL_REFERENCE_DISTANCE, 1.5f);
        alSourcef(tgt.src, AL_MAX_DISTANCE, 80.0f);
        alSource3f(tgt.src, AL_POSITION, static_cast<ALfloat>(rng.range(0u, 11u)) - 5.0f, 0.5f,
                   -static_cast<ALfloat>(rng.range(1u, 10u)));
        alSourcei(tgt.src, AL_SOURCE_RELATIVE, rng.coin(1, 3) ? AL_TRUE : AL_FALSE);
        alSourcef(tgt.src, AL_ROLLOFF_FACTOR, 0.75f);
        alSourcef(tgt.src, AL_GAIN, 0.1f);
        alSourcef(tgt.src, AL_PITCH, 1.0f);
      }
      if (!check(alGetError() == AL_NO_ERROR, "unexpected AL error inside CoP PBT tick")) {
        return 1;
      }
    }

    if ((tick % 12u) == 0u) {
      int32_t room = -1200 + static_cast<int32_t>(rng.range(0u, 800u));
      float decay = 0.6f + 0.25f * static_cast<float>(rng.range(0u, 8u));
      float diff = 0.7f + 0.05f * static_cast<float>(rng.range(0u, 6u));
      eaxSetFn(&kEax20ListenerGuid, 0x80000002u, 0u, &room, sizeof(room));
      eaxSetFn(&kEax20ListenerGuid, 0x80000005u, 0u, &decay, sizeof(decay));
      eaxSetFn(&kEax20ListenerGuid, 0x8000000Du, 0u, &diff, sizeof(diff));
      eaxSetFn(&kEax20ListenerGuid, 0u, 0u, nullptr, 0u);
      ++eaxCommits;
    }

    const ALfloat ori[6] = {std::sin(static_cast<float>(tick) * 0.05f),
                            0.0f,
                            -std::cos(static_cast<float>(tick) * 0.05f),
                            0.0f,
                            1.0f,
                            0.0f};
    alListener3f(AL_POSITION, 0.0f, 0.0f, 0.0f);
    alListener3f(AL_VELOCITY, 0.0f, 0.0f, 0.0f);
    alListenerfv(AL_ORIENTATION, ori);
    alListenerf(AL_GAIN, 1.0f);
    if (!check(alGetError() == AL_NO_ERROR, "listener/EAX update raised AL error")) {
      return 1;
    }

    Sleep(12);
  }

  // Verify zero-syscall polling burst and verify stop+detach state settles to AL_INITIAL on Unix too.
  alSourceStop(targets[0].src);
  alSourcei(targets[0].src, AL_BUFFER, 0);
  Sleep(25);
  const uint64_t callsBeforePoll = queryPeUnixCallCount();
  for (int i = 0; i < 200; ++i) {
    ALint st = 0;
    ALint proc = 0;
    alGetSourcei(targets[0].src, AL_SOURCE_STATE, &st);
    alGetSourcei(targets[0].src, AL_BUFFERS_PROCESSED, &proc);
    if (!check(st == AL_INITIAL, "settled stop+detach source did not stay AL_INITIAL")) {
      return 1;
    }
  }
  const uint64_t callsAfterPoll = queryPeUnixCallCount();
  if (!check(callsAfterPoll == callsBeforePoll, "alGetSourcei polling issued unix syscall")) {
    return 1;
  }

  // Phase D: _destroy teardown
  for (const auto& tgt : targets) {
    alSourceStop(tgt.src);
    alSourcei(tgt.src, AL_BUFFER, 0);
    if (!check(alIsSource(tgt.src) == AL_TRUE, "alIsSource returned AL_FALSE on teardown")) {
      return 1;
    }
    alDeleteSources(1, &tgt.src);
    alDeleteBuffers(static_cast<ALsizei>(kBufsPerTarget), tgt.bufs.data());
  }
  if (!check(alGetError() == AL_NO_ERROR && alcGetError(dev) == ALC_NO_ERROR,
             "errors raised during TargetA teardown")) {
    return 1;
  }

  alcMakeContextCurrent(nullptr);
  alcDestroyContext(ctx);
  alcCloseDevice(dev);

  if (!check(starts > 0u && refills > 0u && rewinds > 0u && stopsInitialOk > 0u && eaxCommits > 0u,
             "CoP PBT campaign failed to cover all required scenarios")) {
    return 1;
  }

  std::printf(
      "[cop-xrsound-pe-pbt] PASS devs=%u starts=%u refills=%u underruns=%u rewinds=%u "
      "stopInitial=%u eaxCommits=%u\n",
      enumeratedCount, starts, refills, underrunRestarts, rewinds, stopsInitialOk, eaxCommits);
  return 0;
}
