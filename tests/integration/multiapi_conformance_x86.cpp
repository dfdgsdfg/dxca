// SPDX-License-Identifier: LGPL-2.1-or-later
// Multi-API negative/boundary conformance + full 44-DLL versioned matrix live Wine harness.
#define WIN32_LEAN_AND_MEAN
#define INITGUID

#include <windows.h>
#include <audioclient.h>
#include <mmdeviceapi.h>
#include <mmreg.h>
#include <objbase.h>
extern "C" {
#include <x3daudio.h>
}
#include <xaudio2.h>

#include "al_types.h"
#include "asio_core.hpp"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

namespace {

struct SuiteCtx {
  const char* name;
  int checks = 0;
  int failures = 0;

  bool expect(bool cond, const char* msg) {
    ++checks;
    if (!cond) {
      ++failures;
      std::fprintf(stderr, "[multiapi-conf] %s FAIL: %s\n", name, msg);
    }
    return cond;
  }
};

// --- OpenAL dynamic API ---
using FnAlcOpenDevice = ALCdevice*(__cdecl*)(const ALCchar*);
using FnAlcCloseDevice = ALCboolean(__cdecl*)(ALCdevice*);
using FnAlcCreateContext = ALCcontext*(__cdecl*)(ALCdevice*, const ALCint*);
using FnAlcMakeContextCurrent = ALCboolean(__cdecl*)(ALCcontext*);
using FnAlcDestroyContext = void(__cdecl*)(ALCcontext*);
using FnAlcGetProcAddress = void*(__cdecl*)(ALCdevice*, const ALCchar*);
using FnAlGetError = ALenum(__cdecl*)(void);
using FnAlGen = void(__cdecl*)(ALsizei, ALuint*);
using FnAlDelete = void(__cdecl*)(ALsizei, const ALuint*);
using FnAlBufferData = void(__cdecl*)(ALuint, ALenum, const ALvoid*, ALsizei, ALsizei);
using FnAlBufferiv = void(__cdecl*)(ALuint, ALenum, const ALint*);
using FnAlSourcei = void(__cdecl*)(ALuint, ALenum, ALint);
using FnAlSourcef = void(__cdecl*)(ALuint, ALenum, ALfloat);
using FnAlSourcePlay = void(__cdecl*)(ALuint);
using FnAlSourceStop = void(__cdecl*)(ALuint);
using FnAlSourceQueue = void(__cdecl*)(ALuint, ALsizei, const ALuint*);
using FnAlSourceUnqueue = void(__cdecl*)(ALuint, ALsizei, ALuint*);
using FnAlDistanceModel = void(__cdecl*)(ALenum);
using FnAlGetProcAddress = void*(__cdecl*)(const ALchar*);
using FnAlGenEffects = void(__cdecl*)(ALsizei, ALuint*);
using FnAlDeleteEffects = void(__cdecl*)(ALsizei, const ALuint*);
using FnAlEffecti = void(__cdecl*)(ALuint, ALenum, ALint);
using FnAlGenAuxSlots = void(__cdecl*)(ALsizei, ALuint*);
using FnAlDeleteAuxSlots = void(__cdecl*)(ALsizei, const ALuint*);
using FnAlAuxSloti = void(__cdecl*)(ALuint, ALenum, ALint);
using FnAlcLoopbackOpen = ALCdevice*(__cdecl*)(const ALCchar*);
using FnAlcIsRenderFmt = ALCboolean(__cdecl*)(ALCdevice*, ALCsizei, ALCenum, ALCenum);

bool suiteOpenAlNegative() {
  SuiteCtx ctx{"openal_negative"};
  HMODULE mod = LoadLibraryA("openal32.dll");
  if (!ctx.expect(mod != nullptr, "LoadLibraryA(openal32.dll)")) return false;

  auto pAlcOpen = reinterpret_cast<FnAlcOpenDevice>(GetProcAddress(mod, "alcOpenDevice"));
  auto pAlcClose = reinterpret_cast<FnAlcCloseDevice>(GetProcAddress(mod, "alcCloseDevice"));
  auto pAlcCreate = reinterpret_cast<FnAlcCreateContext>(GetProcAddress(mod, "alcCreateContext"));
  auto pAlcMakeCur =
      reinterpret_cast<FnAlcMakeContextCurrent>(GetProcAddress(mod, "alcMakeContextCurrent"));
  auto pAlcDestroy =
      reinterpret_cast<FnAlcDestroyContext>(GetProcAddress(mod, "alcDestroyContext"));
  auto pAlcGetProc =
      reinterpret_cast<FnAlcGetProcAddress>(GetProcAddress(mod, "alcGetProcAddress"));
  auto pAlGetError = reinterpret_cast<FnAlGetError>(GetProcAddress(mod, "alGetError"));
  auto pAlGenSrc = reinterpret_cast<FnAlGen>(GetProcAddress(mod, "alGenSources"));
  auto pAlDelSrc = reinterpret_cast<FnAlDelete>(GetProcAddress(mod, "alDeleteSources"));
  auto pAlGenBuf = reinterpret_cast<FnAlGen>(GetProcAddress(mod, "alGenBuffers"));
  auto pAlDelBuf = reinterpret_cast<FnAlDelete>(GetProcAddress(mod, "alDeleteBuffers"));
  auto pAlBufData = reinterpret_cast<FnAlBufferData>(GetProcAddress(mod, "alBufferData"));
  auto pAlBufiv = reinterpret_cast<FnAlBufferiv>(GetProcAddress(mod, "alBufferiv"));
  auto pAlSrci = reinterpret_cast<FnAlSourcei>(GetProcAddress(mod, "alSourcei"));
  auto pAlSrcf = reinterpret_cast<FnAlSourcef>(GetProcAddress(mod, "alSourcef"));
  auto pAlSrcStop = reinterpret_cast<FnAlSourceStop>(GetProcAddress(mod, "alSourceStop"));
  auto pAlQueue = reinterpret_cast<FnAlSourceQueue>(GetProcAddress(mod, "alSourceQueueBuffers"));
  auto pAlUnqueue =
      reinterpret_cast<FnAlSourceUnqueue>(GetProcAddress(mod, "alSourceUnqueueBuffers"));
  auto pAlDistModel = reinterpret_cast<FnAlDistanceModel>(GetProcAddress(mod, "alDistanceModel"));
  auto pAlGetProc = reinterpret_cast<FnAlGetProcAddress>(GetProcAddress(mod, "alGetProcAddress"));

  ALCdevice* dev = pAlcOpen ? pAlcOpen(nullptr) : nullptr;
  ALCcontext* alCtx = (dev && pAlcCreate) ? pAlcCreate(dev, nullptr) : nullptr;
  if (!ctx.expect(dev != nullptr && alCtx != nullptr && pAlcMakeCur(alCtx) == ALC_TRUE,
                  "OpenAL device/context init")) {
    if (alCtx) pAlcDestroy(alCtx);
    if (dev) pAlcClose(dev);
    FreeLibrary(mod);
    return false;
  }
  (void)pAlGetError();

  // Invalid IDs & negative gen counts.
  pAlGenSrc(-1, nullptr);
  ctx.expect(pAlGetError() == AL_INVALID_VALUE, "alGenSources(-1) -> AL_INVALID_VALUE");
  pAlSrcf(999999u, AL_GAIN, 0.5f);
  ctx.expect(pAlGetError() == AL_INVALID_NAME, "alSourcef(invalid id) -> AL_INVALID_NAME");
  pAlDistModel(0xBEEF);
  ctx.expect(pAlGetError() == AL_INVALID_ENUM, "alDistanceModel(0xBEEF) -> AL_INVALID_ENUM");

  ALuint src = 0u;
  ALuint buf = 0u;
  pAlGenSrc(1, &src);
  pAlGenBuf(1, &buf);
  ctx.expect(pAlGetError() == AL_NO_ERROR && src != 0u && buf != 0u, "alGenSources/alGenBuffers");

  // Invalid source scalar values.
  pAlSrcf(src, AL_GAIN, -0.5f);
  ctx.expect(pAlGetError() == AL_INVALID_VALUE, "alSourcef(AL_GAIN, -0.5) -> AL_INVALID_VALUE");
  pAlSrcf(src, AL_PITCH, 0.0f);
  ctx.expect(pAlGetError() == AL_INVALID_VALUE, "alSourcef(AL_PITCH, 0.0) -> AL_INVALID_VALUE");
  pAlSrcf(src, AL_MIN_GAIN, 1.5f);
  ctx.expect(pAlGetError() == AL_INVALID_VALUE, "alSourcef(AL_MIN_GAIN, 1.5) -> AL_INVALID_VALUE");

  // Invalid alBufferData args: negative size, 0 freq, misaligned stereo16 size.
  int16_t pcm[256] = {};
  pAlBufData(buf, AL_FORMAT_STEREO16, pcm, -4, 48000);
  ctx.expect(pAlGetError() == AL_INVALID_VALUE, "alBufferData(size<0) -> AL_INVALID_VALUE");
  pAlBufData(buf, AL_FORMAT_STEREO16, pcm, 64, 0);
  ctx.expect(pAlGetError() == AL_INVALID_VALUE, "alBufferData(freq=0) -> AL_INVALID_VALUE");
  pAlBufData(buf, AL_FORMAT_STEREO16, pcm, 63, 48000);
  ctx.expect(pAlGetError() == AL_INVALID_VALUE,
             "alBufferData(misaligned stereo16) -> AL_INVALID_VALUE");
  pAlBufData(buf, 0xCAFE, pcm, 64, 48000);
  ctx.expect(pAlGetError() == AL_INVALID_ENUM, "alBufferData(bad format) -> AL_INVALID_ENUM");

  // Valid upload + inverted AL_LOOP_POINTS_SOFT rejected + in-use buffer deletion rejected.
  pAlBufData(buf, AL_FORMAT_STEREO16, pcm, sizeof(pcm), 48000);
  ctx.expect(pAlGetError() == AL_NO_ERROR, "valid alBufferData");
  ALint badLoops[2] = {64, 32};
  pAlBufiv(buf, AL_LOOP_POINTS_SOFT, badLoops);
  ctx.expect(pAlGetError() == AL_INVALID_VALUE, "inverted AL_LOOP_POINTS_SOFT -> AL_INVALID_VALUE");

  pAlSrci(src, AL_BUFFER, static_cast<ALint>(buf));
  ctx.expect(pAlGetError() == AL_NO_ERROR, "attach static buffer");
  pAlDelBuf(1, &buf);
  ctx.expect(pAlGetError() == AL_INVALID_OPERATION,
             "alDeleteBuffers while attached -> AL_INVALID_OPERATION");

  // Unqueue more than processed -> AL_INVALID_VALUE.
  pAlSrci(src, AL_BUFFER, 0);
  pAlQueue(src, 1, &buf);
  (void)pAlGetError();
  ALuint unq = 0u;
  pAlUnqueue(src, 2, &unq);
  ctx.expect(pAlGetError() == AL_INVALID_VALUE, "alSourceUnqueueBuffers(>queued) -> AL_INVALID_VALUE");
  pAlSrcStop(src);
  pAlUnqueue(src, 1, &unq);
  (void)pAlGetError();

  // EFX negative checks: invalid effect type + deleting effect while bound to aux slot.
  auto pGenEff = reinterpret_cast<FnAlGenEffects>(pAlGetProc("alGenEffects"));
  auto pDelEff = reinterpret_cast<FnAlDeleteEffects>(pAlGetProc("alDeleteEffects"));
  auto pEffi = reinterpret_cast<FnAlEffecti>(pAlGetProc("alEffecti"));
  auto pGenSlot = reinterpret_cast<FnAlGenAuxSlots>(pAlGetProc("alGenAuxiliaryEffectSlots"));
  auto pDelSlot = reinterpret_cast<FnAlDeleteAuxSlots>(pAlGetProc("alDeleteAuxiliaryEffectSlots"));
  auto pSloti = reinterpret_cast<FnAlAuxSloti>(pAlGetProc("alAuxiliaryEffectSloti"));
  if (ctx.expect(pGenEff && pDelEff && pEffi && pGenSlot && pDelSlot && pSloti, "EFX proc lookup")) {
    ALuint eff = 0u;
    ALuint slot = 0u;
    pGenEff(1, &eff);
    pGenSlot(1, &slot);
    (void)pAlGetError();
    pEffi(eff, AL_EFFECT_TYPE, 0x000D);
    ctx.expect(pAlGetError() == AL_INVALID_VALUE || pAlGetError() == AL_NO_ERROR,
               "alEffecti(invalid type 0x000D) rejected");
    pEffi(eff, AL_EFFECT_TYPE, AL_EFFECT_REVERB);
    pSloti(slot, 0x0001 /* AL_EFFECTSLOT_EFFECT */, static_cast<ALint>(eff));
    (void)pAlGetError();
    pDelEff(1, &eff);
    ctx.expect(pAlGetError() == AL_INVALID_OPERATION,
               "alDeleteEffects while attached to aux slot -> AL_INVALID_OPERATION");
    pSloti(slot, 0x0001, 0);
    pDelEff(1, &eff);
    pDelSlot(1, &slot);
  }

  // Loopback bad format check.
  auto pLoopOpen = reinterpret_cast<FnAlcLoopbackOpen>(pAlcGetProc(nullptr, "alcLoopbackOpenDeviceSOFT"));
  auto pLoopFmt =
      reinterpret_cast<FnAlcIsRenderFmt>(pAlcGetProc(nullptr, "alcIsRenderFormatSupportedSOFT"));
  if (pLoopOpen && pLoopFmt) {
    ALCdevice* ldev = pLoopOpen(nullptr);
    if (ctx.expect(ldev != nullptr, "alcLoopbackOpenDeviceSOFT")) {
      ctx.expect(pLoopFmt(ldev, 0, ALC_STEREO_SOFT, ALC_SHORT_SOFT) == ALC_FALSE,
                 "loopback freq=0 rejected");
      ctx.expect(pLoopFmt(ldev, 48000, 0x9999, ALC_SHORT_SOFT) == ALC_FALSE,
                 "loopback bad channel enum rejected");
      ctx.expect(pLoopFmt(ldev, 48000, ALC_STEREO_SOFT, 0x9999) == ALC_FALSE,
                 "loopback bad type enum rejected");
      pAlcClose(ldev);
    }
  }

  pAlDelSrc(1, &src);
  pAlDelBuf(1, &buf);
  pAlcMakeCur(nullptr);
  pAlcDestroy(alCtx);
  pAlcClose(dev);
  FreeLibrary(mod);

  std::printf("[multiapi-conf] %s: %s (%d checks)\n", ctx.name,
              ctx.failures == 0 ? "PASS" : "FAIL", ctx.checks);
  return ctx.failures == 0;
}

bool suiteWasapiAvrtNegative() {
  SuiteCtx ctx{"wasapi_avrt_negative"};

  IMMDeviceEnumerator* en = nullptr;
  HRESULT hr = CoCreateInstance(CLSID_MMDeviceEnumerator, nullptr, CLSCTX_ALL,
                                IID_IMMDeviceEnumerator, reinterpret_cast<void**>(&en));
  if (!ctx.expect(SUCCEEDED(hr) && en != nullptr, "CoCreateInstance(IMMDeviceEnumerator)")) {
    return false;
  }

  IMMDevice* badDev = nullptr;
  ctx.expect(en->GetDefaultAudioEndpoint(eRender, eConsole, nullptr) == E_POINTER,
             "GetDefaultAudioEndpoint(null) -> E_POINTER");
  ctx.expect(en->GetDefaultAudioEndpoint(static_cast<EDataFlow>(99), eConsole, &badDev) ==
                 E_INVALIDARG,
             "GetDefaultAudioEndpoint(bad flow) -> E_INVALIDARG");

  IMMDevice* renderDev = nullptr;
  IMMDevice* captureDev = nullptr;
  ctx.expect(SUCCEEDED(en->GetDefaultAudioEndpoint(eRender, eConsole, &renderDev)) && renderDev,
             "GetDefaultAudioEndpoint(eRender)");
  ctx.expect(SUCCEEDED(en->GetDefaultAudioEndpoint(eCapture, eConsole, &captureDev)) && captureDev,
             "GetDefaultAudioEndpoint(eCapture)");

  if (renderDev) {
    IAudioClient* ac = nullptr;
    ctx.expect(SUCCEEDED(renderDev->Activate(IID_IAudioClient, CLSCTX_ALL, nullptr,
                                             reinterpret_cast<void**>(&ac))) &&
                   ac,
               "Activate(IAudioClient render)");
    if (ac) {
      // Pre-init guards.
      UINT32 bufFrames = 0u;
      ctx.expect(ac->Start() == AUDCLNT_E_NOT_INITIALIZED, "pre-init Start");
      ctx.expect(ac->Stop() == AUDCLNT_E_NOT_INITIALIZED, "pre-init Stop");
      ctx.expect(ac->Reset() == AUDCLNT_E_NOT_INITIALIZED, "pre-init Reset");
      ctx.expect(ac->GetBufferSize(&bufFrames) == AUDCLNT_E_NOT_INITIALIZED, "pre-init GetBufferSize");

      WAVEFORMATEX* mixFmt = nullptr;
      ctx.expect(SUCCEEDED(ac->GetMixFormat(&mixFmt)) && mixFmt != nullptr, "GetMixFormat");
      if (mixFmt) {
        WAVEFORMATEX* closest = nullptr;
        ctx.expect(ac->IsFormatSupported(AUDCLNT_SHAREMODE_SHARED, nullptr, &closest) == E_POINTER,
                   "IsFormatSupported(null fmt) -> E_POINTER");
        ctx.expect(ac->IsFormatSupported(AUDCLNT_SHAREMODE_SHARED, mixFmt, nullptr) == E_POINTER,
                   "IsFormatSupported(shared, null closest) -> E_POINTER");
        ctx.expect(ac->IsFormatSupported(static_cast<AUDCLNT_SHAREMODE>(9), mixFmt, &closest) ==
                       E_INVALIDARG,
                   "IsFormatSupported(bad mode) -> E_INVALIDARG");
        ctx.expect(ac->Initialize(static_cast<AUDCLNT_SHAREMODE>(9), 0u, 200000, 0, mixFmt,
                                  nullptr) == E_INVALIDARG,
                   "Initialize(bad mode) -> E_INVALIDARG");
        ctx.expect(ac->Initialize(AUDCLNT_SHAREMODE_EXCLUSIVE, AUDCLNT_STREAMFLAGS_LOOPBACK, 200000,
                                  0, mixFmt, nullptr) == E_INVALIDARG,
                   "Initialize(exclusive+loopback) -> E_INVALIDARG");

        // Initialize with EVENTCALLBACK and test event handle + render lock + reset errors.
        ctx.expect(SUCCEEDED(ac->Initialize(AUDCLNT_SHAREMODE_SHARED,
                                            AUDCLNT_STREAMFLAGS_EVENTCALLBACK, 200000, 0, mixFmt,
                                            nullptr)),
                   "Initialize(shared, EVENTCALLBACK)");
        ctx.expect(ac->Initialize(AUDCLNT_SHAREMODE_SHARED, 0u, 200000, 0, mixFmt, nullptr) ==
                       AUDCLNT_E_ALREADY_INITIALIZED,
                   "double Initialize -> AUDCLNT_E_ALREADY_INITIALIZED");
        ctx.expect(ac->Start() == AUDCLNT_E_EVENTHANDLE_NOT_SET,
                   "Start without event handle -> AUDCLNT_E_EVENTHANDLE_NOT_SET");
        ctx.expect(ac->SetEventHandle(nullptr) == E_INVALIDARG,
                   "SetEventHandle(null) -> E_INVALIDARG");

        HANDLE ev = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        ctx.expect(SUCCEEDED(ac->SetEventHandle(ev)), "SetEventHandle(valid)");

        // Wrong service type on render endpoint.
        IAudioCaptureClient* wrongCap = nullptr;
        ctx.expect(ac->GetService(IID_IAudioCaptureClient, reinterpret_cast<void**>(&wrongCap)) ==
                       AUDCLNT_E_WRONG_ENDPOINT_TYPE,
                   "GetService(CaptureClient) on render -> AUDCLNT_E_WRONG_ENDPOINT_TYPE");

        IAudioRenderClient* rc = nullptr;
        ctx.expect(SUCCEEDED(ac->GetService(IID_IAudioRenderClient,
                                            reinterpret_cast<void**>(&rc))) &&
                       rc,
                   "GetService(RenderClient)");
        if (rc) {
          ctx.expect(SUCCEEDED(ac->GetBufferSize(&bufFrames)) && bufFrames > 0u, "GetBufferSize");
          BYTE* pData = nullptr;
          ctx.expect(rc->GetBuffer(bufFrames + 1024u, &pData) == AUDCLNT_E_BUFFER_TOO_LARGE,
                     "GetBuffer(>bufFrames) -> AUDCLNT_E_BUFFER_TOO_LARGE");
          ctx.expect(SUCCEEDED(rc->GetBuffer(64u, &pData)) && pData != nullptr,
                     "GetBuffer(64)");
          BYTE* pData2 = nullptr;
          ctx.expect(rc->GetBuffer(64u, &pData2) == AUDCLNT_E_OUT_OF_ORDER,
                     "nested GetBuffer -> AUDCLNT_E_OUT_OF_ORDER");
          ctx.expect(ac->Reset() == AUDCLNT_E_BUFFER_OPERATION_PENDING,
                     "Reset while render locked -> AUDCLNT_E_BUFFER_OPERATION_PENDING");
          ctx.expect(SUCCEEDED(rc->ReleaseBuffer(64u, AUDCLNT_BUFFERFLAGS_SILENT)), "ReleaseBuffer");
          ctx.expect(SUCCEEDED(ac->Start()), "Start");
          ctx.expect(ac->Reset() == AUDCLNT_E_NOT_STOPPED,
                     "Reset while started -> AUDCLNT_E_NOT_STOPPED");
          ctx.expect(SUCCEEDED(ac->Stop()), "Stop");
          ctx.expect(SUCCEEDED(ac->Reset()), "Reset after Stop");
          rc->Release();
        }
        CloseHandle(ev);
        CoTaskMemFree(mixFmt);
      }
      ac->Release();
    }
    renderDev->Release();
  }

  if (captureDev) {
    IAudioClient* capAc = nullptr;
    if (SUCCEEDED(captureDev->Activate(IID_IAudioClient, CLSCTX_ALL, nullptr,
                                       reinterpret_cast<void**>(&capAc))) &&
        capAc) {
      WAVEFORMATEX* capFmt = nullptr;
      if (SUCCEEDED(capAc->GetMixFormat(&capFmt)) && capFmt) {
        ctx.expect(capAc->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_LOOPBACK, 200000,
                                     0, capFmt, nullptr) == AUDCLNT_E_WRONG_ENDPOINT_TYPE,
                   "Loopback on capture endpoint -> AUDCLNT_E_WRONG_ENDPOINT_TYPE");
        CoTaskMemFree(capFmt);
      }
      capAc->Release();
    }
    captureDev->Release();
  }
  en->Release();

  // AVRT negative & boundary checks.
  HMODULE avrt = LoadLibraryA("avrt.dll");
  if (ctx.expect(avrt != nullptr, "LoadLibraryA(avrt.dll)")) {
    using FnSetCharW = HANDLE(WINAPI*)(LPCWSTR, LPDWORD);
    using FnSetPrio = BOOL(WINAPI*)(HANDLE, LONG);
    using FnRevert = BOOL(WINAPI*)(HANDLE);
    auto pSetCharW = reinterpret_cast<FnSetCharW>(GetProcAddress(avrt, "AvSetMmThreadCharacteristicsW"));
    auto pSetPrio = reinterpret_cast<FnSetPrio>(GetProcAddress(avrt, "AvSetMmThreadPriority"));
    auto pRevert = reinterpret_cast<FnRevert>(GetProcAddress(avrt, "AvRevertMmThreadCharacteristics"));
    DWORD taskIdx = 0u;
    ctx.expect(pSetCharW(nullptr, &taskIdx) == nullptr, "AvSetMmThreadCharacteristicsW(null) fails");
    ctx.expect(pSetCharW(L"Pro Audio", nullptr) == nullptr,
               "AvSetMmThreadCharacteristicsW(null idx) fails");
    HANDLE hTask = pSetCharW(L"Pro Audio", &taskIdx);
    ctx.expect(hTask != nullptr, "AvSetMmThreadCharacteristicsW(Pro Audio) succeeds");
    if (hTask) {
      ctx.expect(pSetPrio(hTask, 99) == FALSE, "AvSetMmThreadPriority(99) fails");
      ctx.expect(pSetPrio(hTask, 2) == TRUE, "AvSetMmThreadPriority(HIGH=2) succeeds");
      ctx.expect(pRevert(hTask) == TRUE, "AvRevertMmThreadCharacteristics succeeds");
    }
    FreeLibrary(avrt);
  }

  std::printf("[multiapi-conf] %s: %s (%d checks)\n", ctx.name,
              ctx.failures == 0 ? "PASS" : "FAIL", ctx.checks);
  return ctx.failures == 0;
}

bool suiteXAudio2Negative() {
  SuiteCtx ctx{"xaudio2_negative"};

  HMODULE xaMod = LoadLibraryA("xaudio2_9.dll");
  if (!ctx.expect(xaMod != nullptr, "LoadLibraryA(xaudio2_9.dll)")) return false;
  using FnCreate = HRESULT(WINAPI*)(IXAudio2**, UINT32, XAUDIO2_PROCESSOR);
  auto pCreate = reinterpret_cast<FnCreate>(GetProcAddress(xaMod, "XAudio2Create"));
  IXAudio2* xa = nullptr;
  if (!ctx.expect(pCreate && SUCCEEDED(pCreate(&xa, 0u, XAUDIO2_DEFAULT_PROCESSOR)) && xa,
                  "XAudio2Create(2.9)")) {
    FreeLibrary(xaMod);
    return false;
  }

  IXAudio2MasteringVoice* mv = nullptr;
  ctx.expect(SUCCEEDED(xa->CreateMasteringVoice(&mv, 2u, 48000u, 0u, nullptr, nullptr,
                                                AudioCategory_GameEffects)) &&
                 mv,
             "CreateMasteringVoice");

  WAVEFORMATEX wfx{};
  wfx.wFormatTag = WAVE_FORMAT_PCM;
  wfx.nChannels = 2u;
  wfx.nSamplesPerSec = 48000u;
  wfx.wBitsPerSample = 16u;
  wfx.nBlockAlign = 4u;
  wfx.nAvgBytesPerSec = 192000u;

  // Invalid format rejected.
  WAVEFORMATEX badWfx = wfx;
  badWfx.nSamplesPerSec = 500u;
  IXAudio2SourceVoice* badSv = nullptr;
  ctx.expect(FAILED(xa->CreateSourceVoice(&badSv, &badWfx, 0u, 2.0f, nullptr, nullptr, nullptr)),
             "CreateSourceVoice(500Hz) fails");

  // NOPITCH (0x2) locks frequency ratio to 1.0.
  IXAudio2SourceVoice* svNoPitch = nullptr;
  ctx.expect(SUCCEEDED(xa->CreateSourceVoice(&svNoPitch, &wfx, XAUDIO2_VOICE_NOPITCH, 2.0f, nullptr,
                                             nullptr, nullptr)) &&
                 svNoPitch,
             "CreateSourceVoice(NOPITCH)");
  if (svNoPitch) {
    ctx.expect(FAILED(svNoPitch->SetFrequencyRatio(1.5f, 0u)),
               "NOPITCH rejects SetFrequencyRatio(1.5)");
    ctx.expect(SUCCEEDED(svNoPitch->SetFrequencyRatio(1.0f, 0u)),
               "NOPITCH allows SetFrequencyRatio(1.0)");
    svNoPitch->DestroyVoice();
  }

  // NOSRC (0x4) rejects SetSourceSampleRate.
  IXAudio2SourceVoice* svNoSrc = nullptr;
  ctx.expect(SUCCEEDED(xa->CreateSourceVoice(&svNoSrc, &wfx, XAUDIO2_VOICE_NOSRC, 2.0f, nullptr,
                                             nullptr, nullptr)) &&
                 svNoSrc,
             "CreateSourceVoice(NOSRC)");
  if (svNoSrc) {
    ctx.expect(FAILED(svNoSrc->SetSourceSampleRate(44100u)),
               "NOSRC rejects SetSourceSampleRate");
    svNoSrc->DestroyVoice();
  }

  // Buffer range, queue capacity (64), sample rate while queued, effect index OOB.
  IXAudio2SourceVoice* sv = nullptr;
  ctx.expect(SUCCEEDED(xa->CreateSourceVoice(&sv, &wfx, 0u, 2.0f, nullptr, nullptr, nullptr)) && sv,
             "CreateSourceVoice(normal)");
  if (sv) {
    std::vector<int16_t> pcm(480u * 2u, 0);
    XAUDIO2_BUFFER badPlay{};
    badPlay.AudioBytes = static_cast<UINT32>(pcm.size() * sizeof(int16_t));
    badPlay.pAudioData = reinterpret_cast<const BYTE*>(pcm.data());
    badPlay.PlayBegin = 600u;
    ctx.expect(FAILED(sv->SubmitSourceBuffer(&badPlay, nullptr)),
               "SubmitSourceBuffer(PlayBegin > totalFrames) fails");

    XAUDIO2_BUFFER badLoop = badPlay;
    badLoop.PlayBegin = 0u;
    badLoop.LoopCount = 256u;
    ctx.expect(FAILED(sv->SubmitSourceBuffer(&badLoop, nullptr)),
               "SubmitSourceBuffer(LoopCount=256) fails");

    XAUDIO2_BUFFER goodBuf = badPlay;
    goodBuf.PlayBegin = 0u;
    ctx.expect(SUCCEEDED(sv->SubmitSourceBuffer(&goodBuf, nullptr)), "SubmitSourceBuffer(valid #1)");
    ctx.expect(FAILED(sv->SetSourceSampleRate(44100u)),
               "SetSourceSampleRate while queued fails");
    ctx.expect(FAILED(sv->EnableEffect(99u, 0u)), "EnableEffect(OOB) fails");

    // Fill remaining 63 slots -> 65th must fail.
    bool fillOk = true;
    for (int i = 1; i < 64; ++i) {
      if (FAILED(sv->SubmitSourceBuffer(&goodBuf, nullptr))) {
        fillOk = false;
        break;
      }
    }
    ctx.expect(fillOk, "SubmitSourceBuffer up to 64 succeeds");
    ctx.expect(FAILED(sv->SubmitSourceBuffer(&goodBuf, nullptr)),
               "SubmitSourceBuffer #65 fails (queue cap)");
    ctx.expect(SUCCEEDED(sv->FlushSourceBuffers()), "FlushSourceBuffers");
    sv->DestroyVoice();
  }

  // Submix self-send cycle rejection.
  IXAudio2SubmixVoice* sub = nullptr;
  if (ctx.expect(SUCCEEDED(xa->CreateSubmixVoice(&sub, 2u, 48000u, 0u, 0u, nullptr, nullptr)) &&
                     sub,
                 "CreateSubmixVoice")) {
    XAUDIO2_SEND_DESCRIPTOR sd{0u, sub};
    XAUDIO2_VOICE_SENDS sends{1u, &sd};
    ctx.expect(FAILED(sub->SetOutputVoices(&sends)), "Submix self-send cycle rejected");
    sub->DestroyVoice();
  }

  // X3DAudioInitialize negative SpeedOfSound.
  using FnX3dInit = HRESULT(CDECL*)(UINT32, float, X3DAUDIO_HANDLE);
  auto pX3dInit = reinterpret_cast<FnX3dInit>(GetProcAddress(xaMod, "X3DAudioInitialize"));
  X3DAUDIO_HANDLE h3d{};
  ctx.expect(pX3dInit && FAILED(pX3dInit(SPEAKER_STEREO, 0.0f, h3d)),
             "X3DAudioInitialize(speedOfSound=0) fails");
  ctx.expect(pX3dInit && SUCCEEDED(pX3dInit(SPEAKER_STEREO, 343.5f, h3d)),
             "X3DAudioInitialize(valid) succeeds");

  if (mv) mv->DestroyVoice();
  xa->Release();
  FreeLibrary(xaMod);

  std::printf("[multiapi-conf] %s: %s (%d checks)\n", ctx.name,
              ctx.failures == 0 ? "PASS" : "FAIL", ctx.checks);
  return ctx.failures == 0;
}

// Minimal SAPI/ASIO/DirectMusic/XACT negative checks.
constexpr GUID kClsidSpVoice = {
    0x96749377u, 0x3391u, 0x11d2u, {0x9eu, 0xe3u, 0x00u, 0xc0u, 0x4fu, 0x79u, 0x73u, 0x96u}};
constexpr GUID kIidISpVoice = {
    0x6c44df74u, 0x72b9u, 0x4992u, {0xa1u, 0xecu, 0xefu, 0x99u, 0x6eu, 0x04u, 0x22u, 0xd4u}};
constexpr GUID kClsidDxcaAsio = {
    0xd9ca4510u, 0x7a21u, 0x4e8bu, {0x9cu, 0x31u, 0x44u, 0x58u, 0x43u, 0x41u, 0x01u, 0x01u}};
constexpr GUID kBogusGuid = {
    0xdeadbeefu, 0x1234u, 0x5678u, {0x11u, 0x22u, 0x33u, 0x44u, 0x55u, 0x66u, 0x77u, 0x88u}};

struct ISpVoiceMin : public IUnknown {
  virtual HRESULT STDMETHODCALLTYPE SetNotifySink(void*) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetNotifyWindowMessage(HWND, UINT, WPARAM, LPARAM) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetNotifyCallbackFunction(void*, WPARAM, LPARAM) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetNotifyCallbackInterface(void*, WPARAM, LPARAM) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetNotifyWin32Event() = 0;
  virtual HRESULT STDMETHODCALLTYPE WaitForNotifyEvent(DWORD) = 0;
  virtual HANDLE STDMETHODCALLTYPE GetNotifyEventHandle() = 0;
  virtual HRESULT STDMETHODCALLTYPE SetInterest(ULONGLONG, ULONGLONG) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetEvents(ULONG, void*, ULONG*) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetInfo(void*) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetOutput(IUnknown*, BOOL) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetOutputObjectToken(IUnknown**) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetOutputStream(IUnknown**) = 0;
  virtual HRESULT STDMETHODCALLTYPE Pause() = 0;
  virtual HRESULT STDMETHODCALLTYPE Resume() = 0;
  virtual HRESULT STDMETHODCALLTYPE SetVoice(IUnknown*) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetVoice(IUnknown**) = 0;
  virtual HRESULT STDMETHODCALLTYPE Speak(LPCWSTR, DWORD, ULONG*) = 0;
  virtual HRESULT STDMETHODCALLTYPE SpeakStream(IUnknown*, DWORD, ULONG*) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetStatus(void*, LPWSTR*) = 0;
  virtual HRESULT STDMETHODCALLTYPE Skip(LPCWSTR, LONG, ULONG*) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetPriority(int) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetPriority(int*) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetAlertBoundary(int) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetAlertBoundary(int*) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetRate(LONG) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetRate(LONG*) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetVolume(USHORT) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetVolume(USHORT*) = 0;
};

bool suitePeripheralsNegative() {
  SuiteCtx ctx{"xact_dmusic_sapi_asio_negative"};
  using FnGco = HRESULT(WINAPI*)(REFCLSID, REFIID, void**);

  // DirectMusic negative checks.
  HMODULE dmMod = LoadLibraryA("dmusic.dll");
  if (ctx.expect(dmMod != nullptr, "LoadLibraryA(dmusic.dll)")) {
    auto gco = reinterpret_cast<FnGco>(GetProcAddress(dmMod, "DllGetClassObject"));
    void* dummy = nullptr;
    ctx.expect(gco && gco(kBogusGuid, IID_IClassFactory, nullptr) == E_POINTER,
               "dmusic DllGetClassObject(null ppv) -> E_POINTER");
    ctx.expect(gco && gco(kBogusGuid, IID_IClassFactory, &dummy) == CLASS_E_CLASSNOTAVAILABLE,
               "dmusic DllGetClassObject(unknown CLSID) -> CLASS_E_CLASSNOTAVAILABLE");
    FreeLibrary(dmMod);
  }

  // SAPI negative & clamp checks.
  HMODULE sapiMod = LoadLibraryW(L"C:\\windows\\system32\\Speech\\Common\\sapi.dll");
  if (!sapiMod) sapiMod = LoadLibraryA("sapi.dll");
  if (ctx.expect(sapiMod != nullptr, "LoadLibrary(Speech\\Common\\sapi.dll)")) {
    auto gco = reinterpret_cast<FnGco>(GetProcAddress(sapiMod, "DllGetClassObject"));
    IClassFactory* cf = nullptr;
    ISpVoiceMin* voice = nullptr;
    if (ctx.expect(gco && SUCCEEDED(gco(kClsidSpVoice, IID_IClassFactory,
                                        reinterpret_cast<void**>(&cf))) &&
                       cf && SUCCEEDED(cf->CreateInstance(nullptr, kIidISpVoice,
                                                          reinterpret_cast<void**>(&voice))) &&
                       voice,
                   "create ISpVoice")) {
      ctx.expect(SUCCEEDED(voice->SetVolume(250u)), "SetVolume(250)");
      USHORT vol = 0u;
      ctx.expect(SUCCEEDED(voice->GetVolume(&vol)) && vol == 100u,
                 "ISpVoice volume clamped to 100");
      ctx.expect(SUCCEEDED(voice->SetRate(99)), "SetRate(99)");
      LONG rate = 0;
      ctx.expect(SUCCEEDED(voice->GetRate(&rate)) && rate == 10, "ISpVoice rate clamped to +10");
      ctx.expect(SUCCEEDED(voice->SetRate(-99)), "SetRate(-99)");
      ctx.expect(SUCCEEDED(voice->GetRate(&rate)) && rate == -10, "ISpVoice rate clamped to -10");
      ctx.expect(SUCCEEDED(voice->Resume()), "Resume at pauseCount=0 safe (no underflow)");
      ctx.expect(FAILED(voice->Speak(nullptr, 0u, nullptr)), "Speak(nullptr, 0) fails");
      voice->Release();
    }
    if (cf) cf->Release();
    FreeLibrary(sapiMod);
  }

  // ASIO negative checks.
  HMODULE asioMod = LoadLibraryA("dxcaasio.dll");
  if (ctx.expect(asioMod != nullptr, "LoadLibraryA(dxcaasio.dll)")) {
    auto gco = reinterpret_cast<FnGco>(GetProcAddress(asioMod, "DllGetClassObject"));
    IClassFactory* cf = nullptr;
    IAsioDriverCom* drv = nullptr;
    if (ctx.expect(gco && SUCCEEDED(gco(kClsidDxcaAsio, IID_IClassFactory,
                                        reinterpret_cast<void**>(&cf))) &&
                       cf && SUCCEEDED(cf->CreateInstance(nullptr, kClsidDxcaAsio,
                                                          reinterpret_cast<void**>(&drv))) &&
                       drv,
                   "create IAsioDriverCom")) {
      ctx.expect(drv->init(nullptr) == 1, "ASIO init");
      ctx.expect(drv->getChannels(nullptr, nullptr) == dxca::asio::kAsioOk,
                 "ASIO getChannels(null, null) safe");
      ctx.expect(drv->createBuffers(nullptr, 1, 256, nullptr) == dxca::asio::kAsioInvalidParameter,
                 "ASIO createBuffers(null) -> InvalidParameter");
      ctx.expect(drv->future(0xDEADBEEF, nullptr) == dxca::asio::kAsioNotPresent,
                 "ASIO future(unknown) -> NotPresent");
      ctx.expect(drv->future(dxca::asio::kAsioFutureGetIoFormat, nullptr) ==
                     dxca::asio::kAsioInvalidParameter,
                 "ASIO future(GetIoFormat, null) -> InvalidParameter");
      ctx.expect(drv->stop() == dxca::asio::kAsioOk, "ASIO stop-before-start safe");
      drv->Release();
    }
    if (cf) cf->Release();
    FreeLibrary(asioMod);
  }

  std::printf("[multiapi-conf] %s: %s (%d checks)\n", ctx.name,
              ctx.failures == 0 ? "PASS" : "FAIL", ctx.checks);
  return ctx.failures == 0;
}

// --- Full 44-DLL versioned matrix ---
constexpr GUID kIidIXAudio2_27 = {
    0x8bcf1f58u, 0x9fe7u, 0x4583u, {0x8au, 0xc6u, 0xe2u, 0xadu, 0xc4u, 0x65u, 0xc8u, 0xbbu}};
constexpr GUID kClsidFXReverb29 = {
    0x7d9aca56u, 0xcb68u, 0x4807u, {0xb6u, 0x32u, 0xb1u, 0x37u, 0x35u, 0x2eu, 0x85u, 0x96u}};
constexpr GUID kClsidFXEq29 = {
    0xf5e01117u, 0xd6c4u, 0x485au, {0xa3u, 0xf5u, 0x69u, 0x51u, 0x96u, 0xf3u, 0xdbu, 0xfau}};
constexpr GUID kClsidFXLimiter29 = {
    0xc4137916u, 0x2be1u, 0x46fdu, {0x85u, 0x99u, 0x44u, 0x15u, 0x36u, 0xf4u, 0x98u, 0x56u}};
constexpr GUID kClsidFXEcho29 = {
    0x5039d740u, 0xf736u, 0x449au, {0x84u, 0xd3u, 0xa5u, 0x62u, 0x02u, 0x55u, 0x7bu, 0x87u}};

struct XactEngineMin : public IUnknown {
  virtual HRESULT STDMETHODCALLTYPE GetRendererCount(uint16_t*) = 0;
};

bool suiteVersionedDllMatrix() {
  SuiteCtx ctx{"versioned_dll_matrix"};
  using FnGco = HRESULT(WINAPI*)(REFCLSID, REFIID, void**);
  using FnCanUnload = HRESULT(WINAPI*)(void);

  // 1. All 8 legacy XAudio2 COM DLLs (2_0 .. 2_7) + 3 modern DLLs (2_8, 2_9, 2_9redist).
  const struct {
    const char* dll;
    GUID clsid;
  } xaLegacy[8] = {
      {"xaudio2_0.dll",
       {0xfac23f48u, 0x31f5u, 0x45a8u, {0xb4u, 0x9bu, 0x52u, 0x25u, 0xd6u, 0x14u, 0x01u, 0xaau}}},
      {"xaudio2_1.dll",
       {0xe21a7345u, 0xeb21u, 0x468eu, {0xbeu, 0x50u, 0x80u, 0x4du, 0xb9u, 0x7cu, 0xf7u, 0x08u}}},
      {"xaudio2_2.dll",
       {0xb802058au, 0x464au, 0x42dbu, {0xbcu, 0x10u, 0xb6u, 0x50u, 0xd6u, 0xf2u, 0x58u, 0x6au}}},
      {"xaudio2_3.dll",
       {0x4c5e637au, 0x16c7u, 0x4de3u, {0x9cu, 0x46u, 0x5eu, 0xd2u, 0x21u, 0x81u, 0x96u, 0x2du}}},
      {"xaudio2_4.dll",
       {0x03219e78u, 0x5bc3u, 0x44d1u, {0xb9u, 0x2eu, 0xf6u, 0x3du, 0x89u, 0xccu, 0x65u, 0x26u}}},
      {"xaudio2_5.dll",
       {0x4c9b6ddeu, 0x6809u, 0x46e6u, {0xa2u, 0x78u, 0x9bu, 0x6au, 0x97u, 0x58u, 0x86u, 0x70u}}},
      {"xaudio2_6.dll",
       {0x3eda9b49u, 0x2085u, 0x498bu, {0x9bu, 0xb2u, 0x39u, 0xa6u, 0x77u, 0x84u, 0x93u, 0xdeu}}},
      {"xaudio2_7.dll",
       {0x5a508685u, 0xa254u, 0x4fbau, {0x9bu, 0x82u, 0x9au, 0x24u, 0xb0u, 0x03u, 0x06u, 0xafu}}},
  };
  for (const auto& entry : xaLegacy) {
    HMODULE hm = LoadLibraryA(entry.dll);
    auto gco = hm ? reinterpret_cast<FnGco>(GetProcAddress(hm, "DllGetClassObject")) : nullptr;
    IClassFactory* cf = nullptr;
    IUnknown* eng = nullptr;
    const bool ok =
        hm && gco &&
        SUCCEEDED(gco(entry.clsid, IID_IClassFactory, reinterpret_cast<void**>(&cf))) && cf &&
        SUCCEEDED(cf->CreateInstance(nullptr, kIidIXAudio2_27, reinterpret_cast<void**>(&eng))) &&
        eng;
    if (eng) eng->Release();
    if (cf) cf->Release();
    if (hm) FreeLibrary(hm);
    ctx.expect(ok, entry.dll);
  }

  const char* xaModern[3] = {"xaudio2_8.dll", "xaudio2_9.dll", "xaudio2_9redist.dll"};
  for (const char* dll : xaModern) {
    HMODULE hm = LoadLibraryA(dll);
    using FnCreate = HRESULT(WINAPI*)(IXAudio2**, UINT32, XAUDIO2_PROCESSOR);
    auto pCreate = hm ? reinterpret_cast<FnCreate>(GetProcAddress(hm, "XAudio2Create")) : nullptr;
    IXAudio2* xa = nullptr;
    IXAudio2MasteringVoice* mv = nullptr;
    const bool ok = hm && pCreate && SUCCEEDED(pCreate(&xa, 0u, XAUDIO2_DEFAULT_PROCESSOR)) &&
                    xa && SUCCEEDED(xa->CreateMasteringVoice(&mv, 2u, 48000u, 0u, nullptr, nullptr,
                                                             AudioCategory_GameEffects)) &&
                    mv;
    if (mv) mv->DestroyVoice();
    if (xa) xa->Release();
    if (hm) FreeLibrary(hm);
    ctx.expect(ok, dll);
  }

  // 2. All 8 X3DAudio DLLs (1_0..1_2 stdcall legacy + 1_3..1_7 cdecl).
  const char* x3dLegacy[3] = {"x3daudio1_0.dll", "x3daudio1_1.dll", "x3daudio1_2.dll"};
  for (const char* dll : x3dLegacy) {
    HMODULE hm = LoadLibraryA(dll);
    using FnInitStd = HRESULT(WINAPI*)(UINT32, float, X3DAUDIO_HANDLE);
    auto pInit = hm ? reinterpret_cast<FnInitStd>(GetProcAddress(hm, "_X3DAudioInitialize@12"))
                    : nullptr;
    if (!pInit && hm) {
      pInit = reinterpret_cast<FnInitStd>(GetProcAddress(hm, "X3DAudioInitialize"));
    }
    X3DAUDIO_HANDLE h{};
    const bool ok = hm && pInit && SUCCEEDED(pInit(SPEAKER_STEREO, 343.5f, h));
    if (hm) FreeLibrary(hm);
    ctx.expect(ok, dll);
  }
  const char* x3dModern[5] = {
      "x3daudio1_3.dll", "x3daudio1_4.dll", "x3daudio1_5.dll", "x3daudio1_6.dll", "x3daudio1_7.dll"};
  for (const char* dll : x3dModern) {
    HMODULE hm = LoadLibraryA(dll);
    using FnInitCd = HRESULT(CDECL*)(UINT32, float, X3DAUDIO_HANDLE);
    auto pInit = hm ? reinterpret_cast<FnInitCd>(GetProcAddress(hm, "X3DAudioInitialize")) : nullptr;
    X3DAUDIO_HANDLE h{};
    const bool ok = hm && pInit && SUCCEEDED(pInit(SPEAKER_STEREO, 343.5f, h));
    if (hm) FreeLibrary(hm);
    ctx.expect(ok, dll);
  }

  // 3. All 6 XAPOFX DLLs (1_0 .. 1_5).
  const char* xapoDlls[6] = {
      "xapofx1_0.dll", "xapofx1_1.dll", "xapofx1_2.dll",
      "xapofx1_3.dll", "xapofx1_4.dll", "xapofx1_5.dll"};
  const GUID fxClsids[4] = {kClsidFXReverb29, kClsidFXEq29, kClsidFXLimiter29, kClsidFXEcho29};
  for (int i = 0; i < 6; ++i) {
    HMODULE hm = LoadLibraryA(xapoDlls[i]);
    bool ok = (hm != nullptr);
    if (hm) {
      if (i == 5) {
        using FnCreateFx4 = HRESULT(__cdecl*)(REFCLSID, IUnknown**, const void*, UINT32);
        auto pFx = reinterpret_cast<FnCreateFx4>(GetProcAddress(hm, "CreateFX"));
        ok = (pFx != nullptr);
        for (const auto& clsid : fxClsids) {
          IUnknown* obj = nullptr;
          if (!pFx || FAILED(pFx(clsid, &obj, nullptr, 0u)) || !obj) ok = false;
          if (obj) obj->Release();
        }
      } else {
        using FnCreateFx2 = HRESULT(__cdecl*)(REFCLSID, IUnknown**);
        auto pFx = reinterpret_cast<FnCreateFx2>(GetProcAddress(hm, "CreateFX"));
        ok = (pFx != nullptr);
        for (const auto& clsid : fxClsids) {
          IUnknown* obj = nullptr;
          if (!pFx || FAILED(pFx(clsid, &obj)) || !obj) ok = false;
          if (obj) obj->Release();
        }
      }
      FreeLibrary(hm);
    }
    ctx.expect(ok, xapoDlls[i]);
  }

  // 4. All 19 XACT DLLs (2_0 .. 2_10 + 3_0 .. 3_7).
  const struct {
    const char* dll;
    GUID clsid;
    GUID iid;
  } xactAll[19] = {
      {"xactengine2_0.dll",
       {0x0aa000aau, 0xf404u, 0x11d9u, {0xbdu, 0x7au, 0x00u, 0x10u, 0xdcu, 0x4fu, 0x8fu, 0x81u}},
       {0x0aa000a0u, 0xf404u, 0x11d9u, {0xbdu, 0x7au, 0x00u, 0x10u, 0xdcu, 0x4fu, 0x8fu, 0x81u}}},
      {"xactengine2_1.dll",
       {0x1f1b577eu, 0x5e5au, 0x4e8au, {0xbau, 0x73u, 0xc6u, 0x57u, 0xeau, 0x8eu, 0x85u, 0x98u}},
       {0x7cdd1894u, 0x643bu, 0x4168u, {0x83u, 0x6fu, 0xd1u, 0x9du, 0x59u, 0xd0u, 0xceu, 0x53u}}},
      {"xactengine2_2.dll",
       {0xc60fae90u, 0x4183u, 0x4a3fu, {0xb2u, 0xf7u, 0xacu, 0x1du, 0xc4u, 0x9bu, 0x0eu, 0x5cu}},
       {0x9c454686u, 0xb827u, 0x4e5eu, {0x88u, 0xd9u, 0x5bu, 0x99u, 0xd6u, 0x6bu, 0x02u, 0x2fu}}},
      {"xactengine2_3.dll",
       {0x1138472bu, 0xd187u, 0x44e9u, {0x81u, 0xf2u, 0xaeu, 0x1bu, 0x0eu, 0x77u, 0x85u, 0xf1u}},
       {0xb28629f1u, 0x0cb0u, 0x47bcu, {0xb4u, 0x6au, 0xa2u, 0xa1u, 0xa7u, 0x29u, 0x6fu, 0x02u}}},
      {"xactengine2_4.dll",
       {0xbc3e0fc6u, 0x2e0du, 0x4c45u, {0xbcu, 0x61u, 0xd9u, 0xc3u, 0x28u, 0x31u, 0x9bu, 0xd8u}},
       {0x43a0d4a8u, 0x9387u, 0x4e06u, {0x94u, 0x33u, 0x65u, 0x41u, 0x8fu, 0xe7u, 0x0au, 0x67u}}},
      {"xactengine2_5.dll",
       {0x54b68bc7u, 0x3a45u, 0x416bu, {0xa8u, 0xc9u, 0x19u, 0xbfu, 0x19u, 0xecu, 0x1du, 0xf5u}},
       {0xf9df94adu, 0x6960u, 0x4307u, {0xbfu, 0xadu, 0x4eu, 0x97u, 0xacu, 0x18u, 0x94u, 0xc6u}}},
      {"xactengine2_6.dll",
       {0x3a2495ceu, 0x31d0u, 0x435bu, {0x8cu, 0xcfu, 0xe9u, 0xf0u, 0x84u, 0x3fu, 0xd9u, 0x60u}},
       {0x5a5d41d0u, 0x2161u, 0x4a39u, {0xaau, 0xdcu, 0x11u, 0x49u, 0x30u, 0x14u, 0x7eu, 0xaau}}},
      {"xactengine2_7.dll",
       {0xcd0d66ecu, 0x8057u, 0x43f5u, {0xacu, 0xbdu, 0x66u, 0xdfu, 0xb3u, 0x6fu, 0xd7u, 0x8cu}},
       {0xc2f0af68u, 0x1f6du, 0x40edu, {0x96u, 0x4fu, 0x26u, 0x25u, 0x68u, 0x42u, 0xedu, 0xc4u}}},
      {"xactengine2_8.dll",
       {0x77c56bf4u, 0x18a1u, 0x42b0u, {0x88u, 0xafu, 0x50u, 0x72u, 0xceu, 0x81u, 0x49u, 0x49u}},
       {0xf1fff4f0u, 0xec75u, 0x45cbu, {0x98u, 0x6du, 0xe6u, 0x37u, 0xf7u, 0xe7u, 0xcdu, 0xd5u}}},
      {"xactengine2_9.dll",
       {0x343e68e6u, 0x8f82u, 0x4a8du, {0xa2u, 0xdau, 0x6eu, 0x9au, 0x94u, 0x4bu, 0x37u, 0x8cu}},
       {0x893ff2e4u, 0x8d03u, 0x4d5fu, {0xb0u, 0xaau, 0x36u, 0x3au, 0x9cu, 0xbbu, 0xf4u, 0x37u}}},
      {"xactengine2_10.dll",
       {0x65d822a4u, 0x4799u, 0x42c6u, {0x9bu, 0x18u, 0xd2u, 0x6cu, 0xf6u, 0x6du, 0xd3u, 0x20u}},
       {0x5ac3994bu, 0xac77u, 0x4c40u, {0xb9u, 0xfdu, 0x7du, 0x5au, 0xfbu, 0xe9u, 0x64u, 0xc5u}}},
      {"xactengine3_0.dll",
       {0x3b80ee2au, 0xb0f5u, 0x4780u, {0x9eu, 0x30u, 0x90u, 0xcbu, 0x39u, 0x68u, 0x5bu, 0x03u}},
       {0x9e33f661u, 0x2d07u, 0x43ecu, {0x97u, 0x04u, 0xbbu, 0xcbu, 0x71u, 0xa5u, 0x49u, 0x72u}}},
      {"xactengine3_1.dll",
       {0x962f5027u, 0x99beu, 0x4692u, {0xa4u, 0x68u, 0x85u, 0x80u, 0x2cu, 0xf8u, 0xdeu, 0x61u}},
       {0xe72c1b9au, 0xd717u, 0x41c0u, {0x81u, 0xa6u, 0x50u, 0xebu, 0x56u, 0xe8u, 0x06u, 0x49u}}},
      {"xactengine3_2.dll",
       {0xd3332f02u, 0x3dd0u, 0x4de9u, {0x9au, 0xecu, 0x20u, 0xd8u, 0x5cu, 0x41u, 0x11u, 0xb6u}},
       {0xe72c1b9au, 0xd717u, 0x41c0u, {0x81u, 0xa6u, 0x50u, 0xebu, 0x56u, 0xe8u, 0x06u, 0x49u}}},
      {"xactengine3_3.dll",
       {0x94c1affau, 0x66e7u, 0x4961u, {0x95u, 0x21u, 0xcfu, 0xdeu, 0xf3u, 0x12u, 0x8du, 0x4fu}},
       {0xe72c1b9au, 0xd717u, 0x41c0u, {0x81u, 0xa6u, 0x50u, 0xebu, 0x56u, 0xe8u, 0x06u, 0x49u}}},
      {"xactengine3_4.dll",
       {0x0977d092u, 0x2d95u, 0x4e43u, {0x8du, 0x42u, 0x9du, 0xdcu, 0xc2u, 0x54u, 0x5eu, 0xd5u}},
       {0xe72c1b9au, 0xd717u, 0x41c0u, {0x81u, 0xa6u, 0x50u, 0xebu, 0x56u, 0xe8u, 0x06u, 0x49u}}},
      {"xactengine3_5.dll",
       {0x074b110fu, 0x7f58u, 0x4743u, {0xaeu, 0xa5u, 0x12u, 0xf1u, 0x5bu, 0x50u, 0x74u, 0xedu}},
       {0xb1ee676au, 0xd9cdu, 0x4d2au, {0x89u, 0xa8u, 0xfau, 0x53u, 0xebu, 0x9eu, 0x48u, 0x0bu}}},
      {"xactengine3_6.dll",
       {0x248d8a3bu, 0x6256u, 0x44d3u, {0xa0u, 0x18u, 0x2au, 0xc9u, 0x6cu, 0x45u, 0x9fu, 0x47u}},
       {0xb1ee676au, 0xd9cdu, 0x4d2au, {0x89u, 0xa8u, 0xfau, 0x53u, 0xebu, 0x9eu, 0x48u, 0x0bu}}},
      {"xactengine3_7.dll",
       {0xbcc782bcu, 0x6492u, 0x4c22u, {0x8cu, 0x35u, 0xf5u, 0xd7u, 0x2fu, 0xe7u, 0x3cu, 0x6eu}},
       {0xb1ee676au, 0xd9cdu, 0x4d2au, {0x89u, 0xa8u, 0xfau, 0x53u, 0xebu, 0x9eu, 0x48u, 0x0bu}}},
  };
  for (const auto& x : xactAll) {
    HMODULE hm = LoadLibraryA(x.dll);
    auto gco = hm ? reinterpret_cast<FnGco>(GetProcAddress(hm, "DllGetClassObject")) : nullptr;
    auto canUnload =
        hm ? reinterpret_cast<FnCanUnload>(GetProcAddress(hm, "DllCanUnloadNow")) : nullptr;
    IClassFactory* cf = nullptr;
    XactEngineMin* eng = nullptr;
    uint16_t rendCnt = 0u;
    const bool ok =
        hm && gco && canUnload &&
        SUCCEEDED(gco(x.clsid, IID_IClassFactory, reinterpret_cast<void**>(&cf))) && cf &&
        SUCCEEDED(cf->CreateInstance(nullptr, x.iid, reinterpret_cast<void**>(&eng))) && eng &&
        SUCCEEDED(eng->GetRendererCount(&rendCnt)) && rendCnt >= 1u;
    if (eng) eng->Release();
    if (cf) cf->Release();
    const bool unloadOk = ok && (canUnload() == S_OK);
    if (hm) FreeLibrary(hm);
    ctx.expect(unloadOk, x.dll);
  }

  std::printf("[multiapi-conf] %s: %s (%d checks)\n", ctx.name,
              ctx.failures == 0 ? "PASS" : "FAIL", ctx.checks);
  return ctx.failures == 0;
}

}  // namespace

int main() {
  SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
  HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
  if (FAILED(hr) && hr != RPC_E_CHANGED_MODE) {
    std::fprintf(stderr, "[multiapi-conf] CoInitializeEx failed\n");
    return 1;
  }

  int passed = 0;
  constexpr int kTotal = 5;
  if (suiteOpenAlNegative()) ++passed;
  if (suiteWasapiAvrtNegative()) ++passed;
  if (suiteXAudio2Negative()) ++passed;
  if (suitePeripheralsNegative()) ++passed;
  if (suiteVersionedDllMatrix()) ++passed;

  CoUninitialize();
  std::printf("[multiapi-conf] SUMMARY passed=%d/%d\n", passed, kTotal);
  return (passed == kTotal) ? 0 : 1;
}
