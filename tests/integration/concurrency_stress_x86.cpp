// SPDX-License-Identifier: LGPL-2.1-or-later
// Multithread contention + multi-API overlapping session lifecycle stress under Wine.
#define WIN32_LEAN_AND_MEAN
#define INITGUID

#include <windows.h>
#include <audioclient.h>
#include <dsound.h>
#include <mmdeviceapi.h>
#include <mmreg.h>
#include <objbase.h>
#include <xaudio2.h>

#include "al_types.h"

#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

namespace {

bool check(bool cond, const char* msg) {
  if (!cond) {
    std::fprintf(stderr, "[concurrency-stress] FAIL: %s\n", msg);
    return false;
  }
  return true;
}

void fillSineStereo16(int16_t* dst, uint32_t frames, double hz, uint32_t rate, double amp) {
  constexpr double kTwoPi = 6.28318530717958647692;
  for (uint32_t i = 0u; i < frames; ++i) {
    const double t = static_cast<double>(i) / static_cast<double>(rate);
    const int16_t s = static_cast<int16_t>(std::lround(std::sin(kTwoPi * hz * t) * 32767.0 * amp));
    dst[i * 2u] = s;
    dst[i * 2u + 1u] = s;
  }
}

// --- Phase 1: DirectSound 8 4-thread contention ---
struct DsRaceCtx {
  LPDIRECTSOUND8 ds = nullptr;
  LPDIRECTSOUNDBUFFER sec = nullptr;
  DWORD bufBytes = 0u;
  const std::vector<int16_t>* tone = nullptr;
  std::atomic<bool> stop{false};
  std::atomic<uint32_t> errors{0u};
  std::atomic<uint32_t> ops{0u};
};

DWORD WINAPI dsLockWorker(LPVOID param) {
  auto* c = static_cast<DsRaceCtx*>(param);
  uint32_t off = 0u;
  const auto* srcBytes = reinterpret_cast<const uint8_t*>(c->tone->data());
  while (!c->stop.load(std::memory_order_acquire)) {
    LPVOID p1 = nullptr, p2 = nullptr;
    DWORD n1 = 0u, n2 = 0u;
    const HRESULT hr = c->sec->Lock(off, 4096u, &p1, &n1, &p2, &n2, 0u);
    if (SUCCEEDED(hr)) {
      if (p1 && n1 > 0u) std::memcpy(p1, srcBytes, n1);
      if (p2 && n2 > 0u) std::memcpy(p2, srcBytes, n2);
      if (FAILED(c->sec->Unlock(p1, n1, p2, n2))) {
        c->errors.fetch_add(1u, std::memory_order_relaxed);
      }
      c->ops.fetch_add(1u, std::memory_order_relaxed);
    }
    off = (off + 2048u) % c->bufBytes;
    Sleep(1);
  }
  return 0u;
}

DWORD WINAPI dsControlWorker(LPVOID param) {
  auto* c = static_cast<DsRaceCtx*>(param);
  uint32_t iter = 0u;
  while (!c->stop.load(std::memory_order_acquire)) {
    (void)c->sec->SetVolume(-200 - static_cast<LONG>((iter % 5u) * 100u));
    (void)c->sec->SetPan(static_cast<LONG>((iter % 3u) * 500) - 500);
    (void)c->sec->SetFrequency(48000u + (iter % 4u) * 250u);
    if ((iter % 16u) == 0u) {
      (void)c->sec->Play(0u, 0u, DSBPLAY_LOOPING);
    }
    c->ops.fetch_add(1u, std::memory_order_relaxed);
    ++iter;
    Sleep(1);
  }
  return 0u;
}

DWORD WINAPI dsCursorWorker(LPVOID param) {
  auto* c = static_cast<DsRaceCtx*>(param);
  while (!c->stop.load(std::memory_order_acquire)) {
    DWORD play = 0u, write = 0u, st = 0u;
    if (SUCCEEDED(c->sec->GetCurrentPosition(&play, &write))) {
      if (play >= c->bufBytes || write >= c->bufBytes) {
        c->errors.fetch_add(1u, std::memory_order_relaxed);
      }
    }
    (void)c->sec->GetStatus(&st);
    c->ops.fetch_add(1u, std::memory_order_relaxed);
    Sleep(0);
  }
  return 0u;
}

DWORD WINAPI dsDupWorker(LPVOID param) {
  auto* c = static_cast<DsRaceCtx*>(param);
  while (!c->stop.load(std::memory_order_acquire)) {
    LPDIRECTSOUNDBUFFER dup = nullptr;
    if (SUCCEEDED(c->ds->DuplicateSoundBuffer(c->sec, &dup)) && dup) {
      (void)dup->SetVolume(-600);
      (void)dup->Play(0u, 0u, 0u);
      Sleep(2);
      (void)dup->Stop();
      dup->Release();
      c->ops.fetch_add(1u, std::memory_order_relaxed);
    }
  }
  return 0u;
}

bool phaseDsoundStress() {
  LPDIRECTSOUND8 ds = nullptr;
  if (!check(SUCCEEDED(DirectSoundCreate8(nullptr, &ds, nullptr)) && ds, "DS8 create")) {
    return false;
  }
  ds->SetCooperativeLevel(GetDesktopWindow(), DSSCL_PRIORITY);

  constexpr uint32_t kRate = 48000u;
  constexpr uint32_t kFrames = 24000u;
  WAVEFORMATEX wfx{};
  wfx.wFormatTag = WAVE_FORMAT_PCM;
  wfx.nChannels = 2u;
  wfx.nSamplesPerSec = kRate;
  wfx.wBitsPerSample = 16u;
  wfx.nBlockAlign = 4u;
  wfx.nAvgBytesPerSec = kRate * 4u;
  const DWORD bufBytes = kFrames * 4u;

  std::vector<int16_t> tone(kFrames * 2u, 0);
  fillSineStereo16(tone.data(), kFrames, 440.0, kRate, 0.25);

  DSBUFFERDESC desc{};
  desc.dwSize = sizeof(DSBUFFERDESC);
  desc.dwFlags = DSBCAPS_CTRLVOLUME | DSBCAPS_CTRLPAN | DSBCAPS_CTRLFREQUENCY | DSBCAPS_GLOBALFOCUS;
  desc.dwBufferBytes = bufBytes;
  desc.lpwfxFormat = &wfx;
  LPDIRECTSOUNDBUFFER sec = nullptr;
  if (!check(SUCCEEDED(ds->CreateSoundBuffer(&desc, &sec, nullptr)) && sec, "DS8 sec buffer")) {
    ds->Release();
    return false;
  }
  LPVOID p1 = nullptr;
  DWORD n1 = 0u;
  if (SUCCEEDED(sec->Lock(0u, 0u, &p1, &n1, nullptr, nullptr, DSBLOCK_ENTIREBUFFER))) {
    std::memcpy(p1, tone.data(), n1);
    sec->Unlock(p1, n1, nullptr, 0u);
  }
  sec->Play(0u, 0u, DSBPLAY_LOOPING);

  DsRaceCtx ctx{};
  ctx.ds = ds;
  ctx.sec = sec;
  ctx.bufBytes = bufBytes;
  ctx.tone = &tone;

  HANDLE th[4] = {
      CreateThread(nullptr, 0u, dsLockWorker, &ctx, 0u, nullptr),
      CreateThread(nullptr, 0u, dsControlWorker, &ctx, 0u, nullptr),
      CreateThread(nullptr, 0u, dsCursorWorker, &ctx, 0u, nullptr),
      CreateThread(nullptr, 0u, dsDupWorker, &ctx, 0u, nullptr),
  };
  Sleep(250);
  ctx.stop.store(true, std::memory_order_release);
  WaitForMultipleObjects(4u, th, TRUE, INFINITE);
  for (HANDLE h : th)
    CloseHandle(h);

  sec->Stop();
  sec->Release();
  ds->Release();

  return check(ctx.errors.load() == 0u && ctx.ops.load() > 20u,
               "DirectSound 4-thread contention clean");
}

// --- Phase 2: OpenAL 4-thread contention ---
struct OalApi {
  ALCdevice*(__cdecl* alcOpenDevice)(const ALCchar*) = nullptr;
  ALCboolean(__cdecl* alcCloseDevice)(ALCdevice*) = nullptr;
  ALCcontext*(__cdecl* alcCreateContext)(ALCdevice*, const ALCint*) = nullptr;
  ALCboolean(__cdecl* alcMakeContextCurrent)(ALCcontext*) = nullptr;
  void(__cdecl* alcDestroyContext)(ALCcontext*) = nullptr;
  void(__cdecl* alGenSources)(ALsizei, ALuint*) = nullptr;
  void(__cdecl* alDeleteSources)(ALsizei, const ALuint*) = nullptr;
  void(__cdecl* alGenBuffers)(ALsizei, ALuint*) = nullptr;
  void(__cdecl* alDeleteBuffers)(ALsizei, const ALuint*) = nullptr;
  void(__cdecl* alBufferData)(ALuint, ALenum, const ALvoid*, ALsizei, ALsizei) = nullptr;
  void(__cdecl* alSourceQueueBuffers)(ALuint, ALsizei, const ALuint*) = nullptr;
  void(__cdecl* alSourceUnqueueBuffers)(ALuint, ALsizei, ALuint*) = nullptr;
  void(__cdecl* alSourcePlay)(ALuint) = nullptr;
  void(__cdecl* alSourceStop)(ALuint) = nullptr;
  void(__cdecl* alGetSourcei)(ALuint, ALenum, ALint*) = nullptr;
};

struct OalRaceCtx {
  OalApi api{};
  const std::vector<int16_t>* tone = nullptr;
  std::atomic<bool> stop{false};
  std::atomic<uint32_t> ops{0u};
};

DWORD WINAPI oalChurnWorker(LPVOID param) {
  auto* c = static_cast<OalRaceCtx*>(param);
  while (!c->stop.load(std::memory_order_acquire)) {
    ALuint src = 0u, buf = 0u;
    c->api.alGenSources(1, &src);
    c->api.alGenBuffers(1, &buf);
    if (src != 0u && buf != 0u) {
      c->api.alBufferData(buf, AL_FORMAT_STEREO16, c->tone->data(),
                          static_cast<ALsizei>(c->tone->size() * sizeof(int16_t)), 48000);
      c->api.alSourceQueueBuffers(src, 1, &buf);
      c->api.alSourcePlay(src);
      ALint st = 0;
      c->api.alGetSourcei(src, AL_SOURCE_STATE, &st);
      Sleep(2);
      c->api.alSourceStop(src);
      ALuint unq = 0u;
      c->api.alSourceUnqueueBuffers(src, 1, &unq);
      c->api.alDeleteSources(1, &src);
      c->api.alDeleteBuffers(1, &buf);
      c->ops.fetch_add(1u, std::memory_order_relaxed);
    }
  }
  return 0u;
}

bool phaseOpenAlStress() {
  HMODULE mod = LoadLibraryA("openal32.dll");
  if (!check(mod != nullptr, "LoadLibraryA(openal32.dll)")) return false;
  OalRaceCtx ctx{};
  ctx.api.alcOpenDevice =
      reinterpret_cast<decltype(ctx.api.alcOpenDevice)>(GetProcAddress(mod, "alcOpenDevice"));
  ctx.api.alcCloseDevice =
      reinterpret_cast<decltype(ctx.api.alcCloseDevice)>(GetProcAddress(mod, "alcCloseDevice"));
  ctx.api.alcCreateContext =
      reinterpret_cast<decltype(ctx.api.alcCreateContext)>(GetProcAddress(mod, "alcCreateContext"));
  ctx.api.alcMakeContextCurrent = reinterpret_cast<decltype(ctx.api.alcMakeContextCurrent)>(
      GetProcAddress(mod, "alcMakeContextCurrent"));
  ctx.api.alcDestroyContext = reinterpret_cast<decltype(ctx.api.alcDestroyContext)>(
      GetProcAddress(mod, "alcDestroyContext"));
  ctx.api.alGenSources =
      reinterpret_cast<decltype(ctx.api.alGenSources)>(GetProcAddress(mod, "alGenSources"));
  ctx.api.alDeleteSources =
      reinterpret_cast<decltype(ctx.api.alDeleteSources)>(GetProcAddress(mod, "alDeleteSources"));
  ctx.api.alGenBuffers =
      reinterpret_cast<decltype(ctx.api.alGenBuffers)>(GetProcAddress(mod, "alGenBuffers"));
  ctx.api.alDeleteBuffers =
      reinterpret_cast<decltype(ctx.api.alDeleteBuffers)>(GetProcAddress(mod, "alDeleteBuffers"));
  ctx.api.alBufferData =
      reinterpret_cast<decltype(ctx.api.alBufferData)>(GetProcAddress(mod, "alBufferData"));
  ctx.api.alSourceQueueBuffers = reinterpret_cast<decltype(ctx.api.alSourceQueueBuffers)>(
      GetProcAddress(mod, "alSourceQueueBuffers"));
  ctx.api.alSourceUnqueueBuffers = reinterpret_cast<decltype(ctx.api.alSourceUnqueueBuffers)>(
      GetProcAddress(mod, "alSourceUnqueueBuffers"));
  ctx.api.alSourcePlay =
      reinterpret_cast<decltype(ctx.api.alSourcePlay)>(GetProcAddress(mod, "alSourcePlay"));
  ctx.api.alSourceStop =
      reinterpret_cast<decltype(ctx.api.alSourceStop)>(GetProcAddress(mod, "alSourceStop"));
  ctx.api.alGetSourcei =
      reinterpret_cast<decltype(ctx.api.alGetSourcei)>(GetProcAddress(mod, "alGetSourcei"));

  ALCdevice* dev = ctx.api.alcOpenDevice(nullptr);
  ALCcontext* alCtx = dev ? ctx.api.alcCreateContext(dev, nullptr) : nullptr;
  if (!check(dev && alCtx && ctx.api.alcMakeContextCurrent(alCtx) == ALC_TRUE, "OAL init")) {
    FreeLibrary(mod);
    return false;
  }

  std::vector<int16_t> tone(4800u * 2u, 0);
  fillSineStereo16(tone.data(), 4800u, 523.25, 48000u, 0.25);
  ctx.tone = &tone;

  HANDLE th[4]{};
  for (int i = 0; i < 4; ++i)
    th[i] = CreateThread(nullptr, 0u, oalChurnWorker, &ctx, 0u, nullptr);
  Sleep(250);
  ctx.stop.store(true, std::memory_order_release);
  WaitForMultipleObjects(4u, th, TRUE, INFINITE);
  for (HANDLE h : th)
    CloseHandle(h);

  ctx.api.alcMakeContextCurrent(nullptr);
  ctx.api.alcDestroyContext(alCtx);
  ctx.api.alcCloseDevice(dev);
  FreeLibrary(mod);
  return check(ctx.ops.load() > 16u, "OpenAL 4-thread churn clean");
}

// --- Phase 3: XAudio2 3-thread contention ---
struct Xa2RaceCtx {
  IXAudio2* xa = nullptr;
  IXAudio2SourceVoice* sv = nullptr;
  const std::vector<int16_t>* tone = nullptr;
  std::atomic<bool> stop{false};
  std::atomic<uint32_t> errors{0u};
  std::atomic<uint32_t> ops{0u};
};

DWORD WINAPI xa2SubmitWorker(LPVOID param) {
  auto* c = static_cast<Xa2RaceCtx*>(param);
  XAUDIO2_BUFFER buf{};
  buf.AudioBytes = static_cast<UINT32>(c->tone->size() * sizeof(int16_t));
  buf.pAudioData = reinterpret_cast<const BYTE*>(c->tone->data());
  uint32_t iter = 0u;
  while (!c->stop.load(std::memory_order_acquire)) {
    XAUDIO2_VOICE_STATE st{};
    c->sv->GetState(&st, 0u);
    if (st.BuffersQueued < 8u) {
      (void)c->sv->SubmitSourceBuffer(&buf, nullptr);
    }
    if ((iter % 12u) == 0u) {
      (void)c->sv->Stop(0u, 0u);
      (void)c->sv->FlushSourceBuffers();
      (void)c->sv->Start(0u, 0u);
    }
    c->ops.fetch_add(1u, std::memory_order_relaxed);
    ++iter;
    Sleep(2);
  }
  return 0u;
}

DWORD WINAPI xa2OpSetWorker(LPVOID param) {
  auto* c = static_cast<Xa2RaceCtx*>(param);
  uint32_t op = 1u;
  while (!c->stop.load(std::memory_order_acquire)) {
    (void)c->sv->SetVolume(0.3f + 0.1f * static_cast<float>(op % 4u), op);
    (void)c->sv->SetFrequencyRatio(0.95f + 0.05f * static_cast<float>(op % 3u), op);
    (void)c->xa->CommitChanges((op % 3u == 0u) ? XAUDIO2_COMMIT_ALL : op);
    c->ops.fetch_add(1u, std::memory_order_relaxed);
    ++op;
    Sleep(2);
  }
  return 0u;
}

DWORD WINAPI xa2StateWorker(LPVOID param) {
  auto* c = static_cast<Xa2RaceCtx*>(param);
  while (!c->stop.load(std::memory_order_acquire)) {
    XAUDIO2_VOICE_STATE st{};
    c->sv->GetState(&st, 0u);
    if (st.BuffersQueued > 64u) {
      c->errors.fetch_add(1u, std::memory_order_relaxed);
    }
    c->ops.fetch_add(1u, std::memory_order_relaxed);
    Sleep(0);
  }
  return 0u;
}

bool phaseXAudio2Stress() {
  HMODULE mod = LoadLibraryA("xaudio2_9.dll");
  using FnCreate = HRESULT(WINAPI*)(IXAudio2**, UINT32, XAUDIO2_PROCESSOR);
  auto pCreate = mod ? reinterpret_cast<FnCreate>(GetProcAddress(mod, "XAudio2Create")) : nullptr;
  IXAudio2* xa = nullptr;
  if (!check(mod && pCreate && SUCCEEDED(pCreate(&xa, 0u, XAUDIO2_DEFAULT_PROCESSOR)) && xa,
             "XA2 create")) {
    if (mod) FreeLibrary(mod);
    return false;
  }
  IXAudio2MasteringVoice* mv = nullptr;
  if (!check(SUCCEEDED(xa->CreateMasteringVoice(&mv, 2u, 48000u, 0u, nullptr, nullptr,
                                                AudioCategory_GameEffects)) &&
                 mv,
             "XA2 mastering voice")) {
    xa->Release();
    FreeLibrary(mod);
    return false;
  }
  WAVEFORMATEX wfx{};
  wfx.wFormatTag = WAVE_FORMAT_PCM;
  wfx.nChannels = 2u;
  wfx.nSamplesPerSec = 48000u;
  wfx.wBitsPerSample = 16u;
  wfx.nBlockAlign = 4u;
  wfx.nAvgBytesPerSec = 192000u;
  IXAudio2SourceVoice* sv = nullptr;
  if (!check(SUCCEEDED(xa->CreateSourceVoice(&sv, &wfx, 0u, 2.0f, nullptr, nullptr, nullptr)) && sv,
             "XA2 source voice")) {
    mv->DestroyVoice();
    xa->Release();
    FreeLibrary(mod);
    return false;
  }

  std::vector<int16_t> tone(4800u * 2u, 0);
  fillSineStereo16(tone.data(), 4800u, 659.25, 48000u, 0.25);
  sv->Start(0u, 0u);

  Xa2RaceCtx ctx{};
  ctx.xa = xa;
  ctx.sv = sv;
  ctx.tone = &tone;

  HANDLE th[3] = {
      CreateThread(nullptr, 0u, xa2SubmitWorker, &ctx, 0u, nullptr),
      CreateThread(nullptr, 0u, xa2OpSetWorker, &ctx, 0u, nullptr),
      CreateThread(nullptr, 0u, xa2StateWorker, &ctx, 0u, nullptr),
  };
  Sleep(250);
  ctx.stop.store(true, std::memory_order_release);
  WaitForMultipleObjects(3u, th, TRUE, INFINITE);
  for (HANDLE h : th)
    CloseHandle(h);

  sv->Stop(0u, 0u);
  sv->FlushSourceBuffers();
  sv->DestroyVoice();
  mv->DestroyVoice();
  xa->Release();
  FreeLibrary(mod);
  return check(ctx.errors.load() == 0u && ctx.ops.load() > 20u,
               "XAudio2 3-thread contention clean");
}

// --- Phase 4: Multi-API overlapping session churn + clean audible 440 Hz tone ---
bool phaseMultiApiSessionChurn() {
  HMODULE oalMod = LoadLibraryA("openal32.dll");
  auto pAlcOpen = oalMod ? reinterpret_cast<ALCdevice*(__cdecl*)(const ALCchar*)>(
                               GetProcAddress(oalMod, "alcOpenDevice"))
                         : nullptr;
  auto pAlcClose = oalMod ? reinterpret_cast<ALCboolean(__cdecl*)(ALCdevice*)>(
                                GetProcAddress(oalMod, "alcCloseDevice"))
                          : nullptr;
  auto pAlcCreate = oalMod ? reinterpret_cast<ALCcontext*(__cdecl*)(ALCdevice*, const ALCint*)>(
                                 GetProcAddress(oalMod, "alcCreateContext"))
                           : nullptr;
  auto pAlcMakeCur = oalMod ? reinterpret_cast<ALCboolean(__cdecl*)(ALCcontext*)>(
                                  GetProcAddress(oalMod, "alcMakeContextCurrent"))
                            : nullptr;
  auto pAlcDestroy = oalMod ? reinterpret_cast<void(__cdecl*)(ALCcontext*)>(
                                  GetProcAddress(oalMod, "alcDestroyContext"))
                            : nullptr;

  for (int cycle = 0; cycle < 3; ++cycle) {
    LPDIRECTSOUND8 ds = nullptr;
    if (!check(SUCCEEDED(DirectSoundCreate8(nullptr, &ds, nullptr)) && ds, "churn DS8 open")) {
      if (oalMod) FreeLibrary(oalMod);
      return false;
    }
    ds->SetCooperativeLevel(GetDesktopWindow(), DSSCL_PRIORITY);

    ALCdevice* dev = pAlcOpen ? pAlcOpen(nullptr) : nullptr;
    ALCcontext* alCtx = (dev && pAlcCreate) ? pAlcCreate(dev, nullptr) : nullptr;
    if (alCtx) pAlcMakeCur(alCtx);

    IMMDeviceEnumerator* en = nullptr;
    IMMDevice* ep = nullptr;
    IAudioClient* ac = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_MMDeviceEnumerator, nullptr, CLSCTX_ALL,
                                   IID_IMMDeviceEnumerator, reinterpret_cast<void**>(&en))) &&
        en) {
      if (SUCCEEDED(en->GetDefaultAudioEndpoint(eRender, eConsole, &ep)) && ep) {
        if (SUCCEEDED(ep->Activate(IID_IAudioClient, CLSCTX_ALL, nullptr,
                                   reinterpret_cast<void**>(&ac))) &&
            ac) {
          WAVEFORMATEX* mixFmt = nullptr;
          if (SUCCEEDED(ac->GetMixFormat(&mixFmt)) && mixFmt) {
            if (SUCCEEDED(
                    ac->Initialize(AUDCLNT_SHAREMODE_SHARED, 0u, 200000, 0, mixFmt, nullptr))) {
              ac->Start();
              Sleep(20);
              ac->Stop();
            }
            CoTaskMemFree(mixFmt);
          }
          ac->Release();
        }
        ep->Release();
      }
      en->Release();
    }

    if (alCtx) {
      pAlcMakeCur(nullptr);
      pAlcDestroy(alCtx);
    }
    if (dev) pAlcClose(dev);

    // On the final cycle, render a clean 440 Hz tone through DirectSound before teardown
    // so the final AudioSession WAV tap verifies audible, non-clipped PCM after churn.
    if (cycle == 2) {
      constexpr uint32_t kRate = 48000u;
      constexpr uint32_t kFrames = 12000u;
      WAVEFORMATEX wfx{};
      wfx.wFormatTag = WAVE_FORMAT_PCM;
      wfx.nChannels = 2u;
      wfx.nSamplesPerSec = kRate;
      wfx.wBitsPerSample = 16u;
      wfx.nBlockAlign = 4u;
      wfx.nAvgBytesPerSec = kRate * 4u;
      DSBUFFERDESC desc{};
      desc.dwSize = sizeof(DSBUFFERDESC);
      desc.dwFlags = DSBCAPS_CTRLVOLUME | DSBCAPS_GLOBALFOCUS;
      desc.dwBufferBytes = kFrames * 4u;
      desc.lpwfxFormat = &wfx;
      LPDIRECTSOUNDBUFFER toneBuf = nullptr;
      if (SUCCEEDED(ds->CreateSoundBuffer(&desc, &toneBuf, nullptr)) && toneBuf) {
        std::vector<int16_t> sine(kFrames * 2u, 0);
        fillSineStereo16(sine.data(), kFrames, 440.0, kRate, 0.25);
        LPVOID p1 = nullptr;
        DWORD n1 = 0u;
        if (SUCCEEDED(toneBuf->Lock(0u, 0u, &p1, &n1, nullptr, nullptr, DSBLOCK_ENTIREBUFFER))) {
          std::memcpy(p1, sine.data(), n1);
          toneBuf->Unlock(p1, n1, nullptr, 0u);
        }
        toneBuf->Play(0u, 0u, DSBPLAY_LOOPING);
        Sleep(120);
        toneBuf->Stop();
        toneBuf->Release();
      }
    }
    ds->Release();
  }
  if (oalMod) FreeLibrary(oalMod);
  return true;
}

}  // namespace

int main() {
  SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
  HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
  if (FAILED(hr) && hr != RPC_E_CHANGED_MODE) {
    std::fprintf(stderr, "[concurrency-stress] CoInitializeEx failed\n");
    return 1;
  }

  const bool ok1 = phaseDsoundStress();
  const bool ok2 = phaseOpenAlStress();
  const bool ok3 = phaseXAudio2Stress();
  const bool ok4 = phaseMultiApiSessionChurn();

  CoUninitialize();
  if (!ok1 || !ok2 || !ok3 || !ok4) {
    std::fprintf(stderr, "[concurrency-stress] FAIL ds=%d oal=%d xa2=%d churn=%d\n", ok1 ? 1 : 0,
                 ok2 ? 1 : 0, ok3 ? 1 : 0, ok4 ? 1 : 0);
    return 1;
  }
  std::printf("[concurrency-stress] PASS ds=1 oal=1 xa2=1 churn=1\n");
  return 0;
}
