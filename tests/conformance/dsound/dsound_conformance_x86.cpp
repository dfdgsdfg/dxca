#define WIN32_LEAN_AND_MEAN
#define INITGUID

#include <windows.h>
#include <mmsystem.h>
#include <mmreg.h>
#include <ksmedia.h>
#include <dsound.h>

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

namespace {

constexpr GUID kEax20BufferGuid = {
    0x0306A6A7u, 0xB224u, 0x11d2u, {0x99u, 0xE5u, 0x00u, 0x00u, 0xE8u, 0xD8u, 0xC7u, 0x22u}};
constexpr GUID kEax30ListenerGuid = {
    0xa8fa6882u, 0xb476u, 0x11d3u, {0xbdu, 0xb9u, 0x00u, 0xc0u, 0xf0u, 0x2du, 0xdfu, 0x87u}};
constexpr GUID kEax40ContextGuid = {
    0x1d4870adu, 0x0defu, 0x43c0u, {0xa4u, 0x0cu, 0x52u, 0x36u, 0x32u, 0x29u, 0x63u, 0x42u}};
constexpr GUID kEax40SlotGuids[4] = {
    {0xc4d79f1eu, 0xf1acu, 0x436bu, {0xa8u, 0x1du, 0xa7u, 0x38u, 0xe7u, 0x04u, 0x54u, 0x69u}},
    {0x08c00e96u, 0x74beu, 0x4491u, {0x93u, 0xaau, 0xe8u, 0xadu, 0x35u, 0xa4u, 0x91u, 0x17u}},
    {0x1d433b88u, 0xf0f6u, 0x4637u, {0x91u, 0x9fu, 0x60u, 0xe7u, 0xe0u, 0x6bu, 0x5eu, 0xddu}},
    {0xefff08eau, 0xc7d8u, 0x44abu, {0x93u, 0xadu, 0x6du, 0xbdu, 0x5fu, 0x91u, 0x00u, 0x64u}},
};
constexpr GUID kEax40SourceGuid = {
    0x1b86b823u, 0x22dfu, 0x4eaeu, {0x8bu, 0x3cu, 0x12u, 0x78u, 0xceu, 0x54u, 0x42u, 0x27u}};
constexpr GUID kEax50ContextGuid = {
    0x57e13437u, 0xb932u, 0x4ab2u, {0xb8u, 0xbdu, 0x52u, 0x66u, 0xc1u, 0xa8u, 0x87u, 0xeeu}};
constexpr GUID kEax50Slot1Guid = {
    0x8f5f7acau, 0x9608u, 0x4965u, {0x81u, 0x37u, 0x82u, 0x13u, 0xc7u, 0xb9u, 0xd9u, 0xdeu}};
constexpr GUID kEax50SourceGuid = {
    0x5edf82f0u, 0x24a7u, 0x4f38u, {0x8eu, 0x64u, 0x2fu, 0x09u, 0xcau, 0x05u, 0xdeu, 0xe1u}};
constexpr GUID kEaxEffectReverb = {
    0x0cf95c8fu, 0xa3ccu, 0x4849u, {0xb0u, 0xb6u, 0x83u, 0x2eu, 0xccu, 0x18u, 0x22u, 0xdfu}};
constexpr GUID kEaxEffectEcho = {
    0x0e9f1bc0u, 0xac82u, 0x11d2u, {0x88u, 0xddu, 0x00u, 0xa0u, 0x24u, 0xd1u, 0x3cu, 0xe1u}};
constexpr GUID kDsPropSetVoiceManagerGuid = {
    0x62a69baeu, 0xdf9du, 0x11d1u, {0x99u, 0xa6u, 0x00u, 0xc0u, 0x4fu, 0xc9u, 0x9du, 0x46u}};
constexpr GUID kBogusPropSetGuid = {
    0x11223344u, 0x5566u, 0x7788u, {0x99u, 0xAAu, 0xBBu, 0xCCu, 0xDDu, 0xEEu, 0xFFu, 0x00u}};

struct SuiteCtx {
  const char* name = "";
  int checks = 0;
  int failures = 0;

  void expect(bool cond, const char* msg) {
    ++checks;
    if (!cond) {
      ++failures;
      std::fprintf(stderr, "[dsound-conf] %s FAIL: %s\n", name, msg);
    }
  }
};

WAVEFORMATEX makePcmStereo48k() {
  WAVEFORMATEX wfx{};
  wfx.wFormatTag = WAVE_FORMAT_PCM;
  wfx.nChannels = 2u;
  wfx.nSamplesPerSec = 48000u;
  wfx.wBitsPerSample = 16u;
  wfx.nBlockAlign = 4u;
  wfx.nAvgBytesPerSec = 48000u * 4u;
  return wfx;
}

bool suiteDsoundCore() {
  SuiteCtx ctx{"dsound_core"};

  // DllGetClassObject on dsound.dll via GetProcAddress (matches COM CoGetClassObject lookup).
  using FnDllGetClassObject = HRESULT(WINAPI*)(REFCLSID, REFIID, LPVOID*);
  HMODULE hDs = GetModuleHandleA("dsound.dll");
  auto pDllGetClassObject =
      hDs ? reinterpret_cast<FnDllGetClassObject>(GetProcAddress(hDs, "DllGetClassObject"))
          : nullptr;
  IClassFactory* cf = nullptr;
  ctx.expect(pDllGetClassObject != nullptr &&
                 SUCCEEDED(pDllGetClassObject(CLSID_DirectSound, IID_IClassFactory,
                                              reinterpret_cast<void**>(&cf))) &&
                 cf != nullptr,
             "DllGetClassObject(CLSID_DirectSound)");
  IDirectSound* rawDs = nullptr;
  if (cf) {
    ctx.expect(SUCCEEDED(cf->CreateInstance(nullptr, IID_IDirectSound,
                                            reinterpret_cast<void**>(&rawDs))) &&
                   rawDs != nullptr,
               "IClassFactory::CreateInstance(IID_IDirectSound)");
    cf->Release();
  }
  if (rawDs) {
    DSCAPS caps{};
    caps.dwSize = sizeof(DSCAPS);
    ctx.expect(rawDs->GetCaps(&caps) == DSERR_UNINITIALIZED, "GetCaps before Initialize");
    ctx.expect(rawDs->Compact() == DSERR_UNINITIALIZED, "Compact before Initialize");
    ctx.expect(
        rawDs->SetCooperativeLevel(GetDesktopWindow(), DSSCL_PRIORITY) == DSERR_UNINITIALIZED,
        "SetCooperativeLevel before Initialize");
    ctx.expect(SUCCEEDED(rawDs->Initialize(nullptr)), "Initialize(nullptr)");
    ctx.expect(rawDs->Initialize(nullptr) == DSERR_ALREADYINITIALIZED, "Double Initialize");
    ctx.expect(rawDs->Compact() == DSERR_PRIOLEVELNEEDED, "Compact without SetCooperativeLevel");
    ctx.expect(SUCCEEDED(rawDs->SetCooperativeLevel(GetDesktopWindow(), DSSCL_NORMAL)),
               "SetCooperativeLevel(NORMAL)");
    ctx.expect(rawDs->Compact() == DSERR_PRIOLEVELNEEDED, "Compact under DSSCL_NORMAL");
    ctx.expect(rawDs->SetCooperativeLevel(nullptr, DSSCL_WRITEPRIMARY) == DSERR_INVALIDPARAM,
               "SetCooperativeLevel(NULL, WRITEPRIMARY) == INVALIDPARAM");
    ctx.expect(
        rawDs->SetCooperativeLevel(GetDesktopWindow(), DSSCL_WRITEPRIMARY) == DSERR_UNSUPPORTED,
        "SetCooperativeLevel(WRITEPRIMARY) == UNSUPPORTED");
    ctx.expect(SUCCEEDED(rawDs->SetCooperativeLevel(GetDesktopWindow(), DSSCL_PRIORITY)),
               "SetCooperativeLevel(PRIORITY)");
    ctx.expect(rawDs->Compact() == DS_OK, "Compact under DSSCL_PRIORITY");

    DWORD spk = 0u;
    ctx.expect(rawDs->GetSpeakerConfig(nullptr) == DSERR_INVALIDPARAM, "GetSpeakerConfig(NULL)");
    ctx.expect(SUCCEEDED(rawDs->GetSpeakerConfig(&spk)), "GetSpeakerConfig");
    ctx.expect(SUCCEEDED(rawDs->SetSpeakerConfig(
                   DSSPEAKER_COMBINED(DSSPEAKER_STEREO, DSSPEAKER_GEOMETRY_WIDE))),
               "SetSpeakerConfig");

    DSBUFFERDESC primDesc{};
    primDesc.dwSize = sizeof(DSBUFFERDESC);
    primDesc.dwFlags = DSBCAPS_PRIMARYBUFFER;
    LPDIRECTSOUNDBUFFER prim = nullptr;
    ctx.expect(SUCCEEDED(rawDs->CreateSoundBuffer(&primDesc, &prim, nullptr)) && prim != nullptr,
               "CreateSoundBuffer(PRIMARY)");
    if (prim) {
      WAVEFORMATEX fmt = makePcmStereo48k();
      ctx.expect(prim->SetFormat(&fmt) == DS_OK, "Primary SetFormat under PRIORITY");
      WAVEFORMATEX got{};
      DWORD written = 0u;
      ctx.expect(
          SUCCEEDED(prim->GetFormat(&got, sizeof(got), &written)) && got.nSamplesPerSec == 48000u,
          "Primary GetFormat round-trip");
      prim->Release();
    }
    rawDs->Release();
  }

  GUID devGuid{};
  ctx.expect(GetDeviceID(nullptr, nullptr) == DSERR_INVALIDPARAM, "GetDeviceID(NULL out)");
  ctx.expect(SUCCEEDED(GetDeviceID(&DSDEVID_DefaultPlayback, &devGuid)), "GetDeviceID(playback)");

  IDirectSound* ds1 = nullptr;
  ctx.expect(
      DirectSoundCreate(nullptr, &ds1, reinterpret_cast<IUnknown*>(0x1)) == DSERR_NOAGGREGATION,
      "DirectSoundCreate(pUnkOuter != NULL)");
  ctx.expect(SUCCEEDED(DirectSoundCreate(nullptr, &ds1, nullptr)) && ds1 != nullptr,
             "DirectSoundCreate(nullptr)");
  if (ds1) {
    LPDIRECTSOUND8 ds8FromDs7 = nullptr;
    ctx.expect(ds1->QueryInterface(IID_IDirectSound8, reinterpret_cast<void**>(&ds8FromDs7)) ==
                       E_NOINTERFACE &&
                   ds8FromDs7 == nullptr,
               "DirectSound7 rejects QI(IID_IDirectSound8)");
    ctx.expect(SUCCEEDED(ds1->SetCooperativeLevel(GetDesktopWindow(), DSSCL_EXCLUSIVE)),
               "DirectSound7 SetCooperativeLevel(EXCLUSIVE)");
    // DirectSound 7 allows DSBCAPS_CTRL3D | DSBCAPS_CTRLPAN together (3DMark2001SE sndmfc.dll).
    WAVEFORMATEX wfx = makePcmStereo48k();
    DSBUFFERDESC ds7Sec{};
    ds7Sec.dwSize = sizeof(DSBUFFERDESC);
    ds7Sec.dwFlags = DSBCAPS_CTRL3D | DSBCAPS_CTRLFREQUENCY | DSBCAPS_CTRLPAN | DSBCAPS_CTRLVOLUME |
                     DSBCAPS_GETCURRENTPOSITION2 | DSBCAPS_MUTE3DATMAXDISTANCE;
    ds7Sec.dwBufferBytes = 4096u;
    ds7Sec.lpwfxFormat = &wfx;
    LPDIRECTSOUNDBUFFER ds7Buf = nullptr;
    ctx.expect(SUCCEEDED(ds1->CreateSoundBuffer(&ds7Sec, &ds7Buf, nullptr)) && ds7Buf != nullptr,
               "DirectSound7 allows CTRL3D | CTRLPAN");
    if (ds7Buf) {
      LPDIRECTSOUND3DBUFFER ds7Buf3d = nullptr;
      ctx.expect(SUCCEEDED(ds7Buf->QueryInterface(IID_IDirectSound3DBuffer,
                                                  reinterpret_cast<void**>(&ds7Buf3d))) &&
                     ds7Buf3d != nullptr,
                 "DirectSound7 CTRL3D|CTRLPAN supports IID_IDirectSound3DBuffer");
      if (ds7Buf3d) ds7Buf3d->Release();
      ds7Buf->Release();
    }
    ds1->Release();
  }

  std::printf("[dsound-conf] %s: %s (%d checks)\n", ctx.name, ctx.failures == 0 ? "PASS" : "FAIL",
              ctx.checks);
  return ctx.failures == 0;
}

bool suiteDsound8Surface() {
  SuiteCtx ctx{"dsound8_surface"};

  LPDIRECTSOUND8 badDev = nullptr;
  ctx.expect(DirectSoundCreate8(&DSDEVID_DefaultVoiceCapture, &badDev, nullptr) == DSERR_NODRIVER &&
                 badDev == nullptr,
             "DirectSoundCreate8 rejects DefaultVoiceCapture");
  LPDIRECTSOUND8 ds8 = nullptr;
  ctx.expect(SUCCEEDED(DirectSoundCreate8(nullptr, &ds8, nullptr)) && ds8 != nullptr,
             "DirectSoundCreate8");
  if (ds8) {
    // Oblivion BSAudioManager calls GetCaps with uninitialized dwSize > sizeof(DSCAPS);
    // GetCaps must reject non-exact dwSize without zeroing past sizeof(DSCAPS).
    struct GuardedCaps {
      DSCAPS caps;
      uint32_t canary[8];
    } guarded{};
    for (uint32_t& c : guarded.canary)
      c = 0xCAFEBABEu;
    guarded.caps.dwSize = sizeof(DSCAPS) + 32u;
    ctx.expect(ds8->GetCaps(&guarded.caps) == DSERR_INVALIDPARAM,
               "GetCaps rejects oversized dwSize");
    bool canaryIntact = true;
    for (uint32_t c : guarded.canary) {
      if (c != 0xCAFEBABEu) canaryIntact = false;
    }
    ctx.expect(canaryIntact, "GetCaps oversized dwSize does not overwrite adjacent stack");

    DWORD cert = 0u;
    ctx.expect(ds8->VerifyCertification(nullptr) == DSERR_INVALIDPARAM,
               "VerifyCertification(NULL)");
    ctx.expect(SUCCEEDED(ds8->VerifyCertification(&cert)) && cert == DS_CERTIFIED,
               "VerifyCertification");
    ctx.expect(SUCCEEDED(ds8->SetCooperativeLevel(GetDesktopWindow(), DSSCL_PRIORITY)),
               "SetCooperativeLevel");

    // Primary buffer must reject IID_IDirectSoundBuffer8 and invalid flags.
    DSBUFFERDESC badPrim{};
    badPrim.dwSize = sizeof(DSBUFFERDESC);
    badPrim.dwFlags = DSBCAPS_PRIMARYBUFFER | DSBCAPS_CTRLFREQUENCY;
    LPDIRECTSOUNDBUFFER dummy = nullptr;
    ctx.expect(ds8->CreateSoundBuffer(&badPrim, &dummy, nullptr) == DSERR_INVALIDPARAM,
               "Primary rejects DSBCAPS_CTRLFREQUENCY");

    DSBUFFERDESC primDesc{};
    primDesc.dwSize = sizeof(DSBUFFERDESC);
    primDesc.dwFlags = DSBCAPS_PRIMARYBUFFER;
    LPDIRECTSOUNDBUFFER prim = nullptr;
    ctx.expect(SUCCEEDED(ds8->CreateSoundBuffer(&primDesc, &prim, nullptr)) && prim != nullptr,
               "Primary CreateSoundBuffer");
    if (prim) {
      LPDIRECTSOUNDBUFFER8 prim8 = nullptr;
      ctx.expect(prim->QueryInterface(IID_IDirectSoundBuffer8, reinterpret_cast<void**>(&prim8)) ==
                     E_NOINTERFACE,
                 "Primary rejects IID_IDirectSoundBuffer8");
      prim->Release();
    }

    WAVEFORMATEX wfx = makePcmStereo48k();
    // Secondary buffer must reject CTRL3D | CTRLPAN together.
    DSBUFFERDESC badSec{};
    badSec.dwSize = sizeof(DSBUFFERDESC);
    badSec.dwFlags = DSBCAPS_CTRL3D | DSBCAPS_CTRLPAN;
    badSec.dwBufferBytes = 4096u;
    badSec.lpwfxFormat = &wfx;
    ctx.expect(ds8->CreateSoundBuffer(&badSec, &dummy, nullptr) == DSERR_INVALIDPARAM,
               "Secondary rejects CTRL3D | CTRLPAN");

    // Secondary with zero CTRL flags enforces DSERR_CONTROLUNAVAIL and rejects Play reserved args.
    DSBUFFERDESC minSec{};
    minSec.dwSize = sizeof(DSBUFFERDESC);
    minSec.dwFlags = DSBCAPS_GLOBALFOCUS;
    minSec.dwBufferBytes = 8192u;
    minSec.lpwfxFormat = &wfx;
    LPDIRECTSOUNDBUFFER plain = nullptr;
    ctx.expect(SUCCEEDED(ds8->CreateSoundBuffer(&minSec, &plain, nullptr)) && plain != nullptr,
               "Create plain secondary buffer");
    if (plain) {
      LPDIRECTSOUNDBUFFER8 plain8 = nullptr;
      ctx.expect(SUCCEEDED(plain->QueryInterface(IID_IDirectSoundBuffer8,
                                                 reinterpret_cast<void**>(&plain8))) &&
                     plain8 != nullptr,
                 "Secondary supports IID_IDirectSoundBuffer8");
      if (plain8) plain8->Release();

      LONG vol = 0;
      LONG pan = 0;
      DWORD freq = 0u;
      ctx.expect(plain->SetVolume(-100) == DSERR_CONTROLUNAVAIL, "SetVolume without CTRLVOLUME");
      ctx.expect(plain->GetVolume(&vol) == DSERR_CONTROLUNAVAIL, "GetVolume without CTRLVOLUME");
      ctx.expect(plain->SetPan(100) == DSERR_CONTROLUNAVAIL, "SetPan without CTRLPAN");
      ctx.expect(plain->GetPan(&pan) == DSERR_CONTROLUNAVAIL, "GetPan without CTRLPAN");
      ctx.expect(plain->SetFrequency(22050u) == DSERR_CONTROLUNAVAIL,
                 "SetFrequency without CTRLFREQUENCY");
      ctx.expect(plain->GetFrequency(&freq) == DSERR_CONTROLUNAVAIL,
                 "GetFrequency without CTRLFREQUENCY");
      ctx.expect(plain->Play(1u, 0u, 0u) == DSERR_INVALIDPARAM, "Play non-zero dwReserved1");
      ctx.expect(plain->Play(0u, 1u, 0u) == DSERR_INVALIDPARAM, "Play non-zero dwReserved2");

      // Circular wrap Lock + bad Lock length + DuplicateSoundBuffer.
      LPVOID p1 = nullptr;
      LPVOID p2 = nullptr;
      DWORD n1 = 0u;
      DWORD n2 = 0u;
      ctx.expect(plain->Lock(0u, 16384u, &p1, &n1, &p2, &n2, 0u) == DSERR_INVALIDPARAM,
                 "Lock > dwBufferBytes rejected");
      ctx.expect(SUCCEEDED(plain->Lock(6144u, 4096u, &p1, &n1, &p2, &n2, 0u)) && n1 == 2048u &&
                     n2 == 2048u && SUCCEEDED(plain->Unlock(p1, n1, p2, n2)),
                 "Circular split Lock/Unlock");

      LPDIRECTSOUNDBUFFER dup = nullptr;
      ctx.expect(SUCCEEDED(ds8->DuplicateSoundBuffer(plain, &dup)) && dup != nullptr,
                 "DuplicateSoundBuffer");
      if (dup) dup->Release();
      plain->Release();
    }
    ds8->Release();
  }

  std::printf("[dsound-conf] %s: %s (%d checks)\n", ctx.name, ctx.failures == 0 ? "PASS" : "FAIL",
              ctx.checks);
  return ctx.failures == 0;
}

bool suiteDs3dLegacy() {
  SuiteCtx ctx{"ds3d_legacy"};

  LPDIRECTSOUND ds = nullptr;
  ctx.expect(SUCCEEDED(DirectSoundCreate(nullptr, &ds, nullptr)) && ds != nullptr,
             "DirectSoundCreate");
  if (ds) {
    ds->SetCooperativeLevel(GetDesktopWindow(), DSSCL_PRIORITY);
    DSBUFFERDESC primDesc{};
    primDesc.dwSize = sizeof(DSBUFFERDESC);
    primDesc.dwFlags = DSBCAPS_PRIMARYBUFFER | DSBCAPS_CTRL3D;
    LPDIRECTSOUNDBUFFER prim = nullptr;
    LPDIRECTSOUND3DLISTENER listener = nullptr;
    ctx.expect(SUCCEEDED(ds->CreateSoundBuffer(&primDesc, &prim, nullptr)) && prim != nullptr,
               "Create primary 3D");
    if (prim) {
      ctx.expect(SUCCEEDED(prim->QueryInterface(IID_IDirectSound3DListener,
                                                reinterpret_cast<void**>(&listener))) &&
                     listener != nullptr,
                 "QI Listener");
      if (listener) {
        DS3DLISTENER badL{};
        badL.dwSize = 4u;
        ctx.expect(listener->GetAllParameters(&badL) == DSERR_INVALIDPARAM,
                   "Listener GetAllParameters bad dwSize");
        ctx.expect(listener->SetDistanceFactor(0.0f, DS3D_IMMEDIATE) == DSERR_INVALIDPARAM,
                   "Listener SetDistanceFactor(0)");
        ctx.expect(listener->SetDopplerFactor(-1.0f, DS3D_IMMEDIATE) == DSERR_INVALIDPARAM,
                   "Listener SetDopplerFactor(-1)");
        ctx.expect(SUCCEEDED(listener->SetPosition(2.0f, 3.0f, -4.0f, DS3D_IMMEDIATE)),
                   "Listener SetPosition immediate");
        D3DVECTOR gotPos{};
        ctx.expect(SUCCEEDED(listener->GetPosition(&gotPos)) && std::fabs(gotPos.x - 2.0f) < 1e-4f,
                   "Listener GetPosition round-trip");
        listener->Release();
      }
      prim->Release();
    }

    WAVEFORMATEX wfx = makePcmStereo48k();
    DSBUFFERDESC b3dDesc{};
    b3dDesc.dwSize = sizeof(DSBUFFERDESC);
    b3dDesc.dwFlags = DSBCAPS_CTRL3D | DSBCAPS_CTRLVOLUME;
    b3dDesc.dwBufferBytes = 4096u;
    b3dDesc.lpwfxFormat = &wfx;
    LPDIRECTSOUNDBUFFER sec = nullptr;
    LPDIRECTSOUND3DBUFFER buf3d = nullptr;
    if (SUCCEEDED(ds->CreateSoundBuffer(&b3dDesc, &sec, nullptr)) && sec) {
      ctx.expect(SUCCEEDED(sec->QueryInterface(IID_IDirectSound3DBuffer,
                                               reinterpret_cast<void**>(&buf3d))) &&
                     buf3d != nullptr,
                 "QI 3DBuffer");
      if (buf3d) {
        ctx.expect(buf3d->SetConeAngles(400u, 90u, DS3D_IMMEDIATE) == DSERR_INVALIDPARAM,
                   "3DBuffer SetConeAngles > 360");
        ctx.expect(buf3d->SetMinDistance(0.0f, DS3D_IMMEDIATE) == DSERR_INVALIDPARAM,
                   "3DBuffer SetMinDistance(0)");
        ctx.expect(SUCCEEDED(buf3d->SetConeAngles(30u, 90u, DS3D_IMMEDIATE)) &&
                       SUCCEEDED(buf3d->SetMinDistance(2.5f, DS3D_IMMEDIATE)) &&
                       SUCCEEDED(buf3d->SetMaxDistance(50.0f, DS3D_IMMEDIATE)),
                   "3DBuffer immediate setters");
        D3DVALUE minD = 0.0f;
        ctx.expect(SUCCEEDED(buf3d->GetMinDistance(&minD)) && std::fabs(minD - 2.5f) < 1e-4f,
                   "3DBuffer GetMinDistance round-trip");
        buf3d->Release();
      }
      sec->Release();
    }

    // DS7 secondary buffer must reject IID_IDirectSoundBuffer8 (MSDN / Wine parity).
    LPDIRECTSOUNDBUFFER ds7Buf = nullptr;
    LPDIRECTSOUNDBUFFER8 ds7Buf8 = nullptr;
    if (SUCCEEDED(ds->CreateSoundBuffer(&b3dDesc, &ds7Buf, nullptr)) && ds7Buf) {
      ctx.expect(ds7Buf->QueryInterface(IID_IDirectSoundBuffer8,
                                        reinterpret_cast<void**>(&ds7Buf8)) == E_NOINTERFACE &&
                     ds7Buf8 == nullptr,
                 "DS7 secondary buffer rejects QI IDirectSoundBuffer8");
      if (ds7Buf8) ds7Buf8->Release();
      ds7Buf->Release();
    }

    // Primary buffer GetCaps reports non-zero virtual ring & playing GetCurrentPosition advances.
    LPDIRECTSOUNDBUFFER primCur = nullptr;
    if (SUCCEEDED(ds->CreateSoundBuffer(&primDesc, &primCur, nullptr)) && primCur) {
      DSBCAPS pcaps{};
      pcaps.dwSize = sizeof(DSBCAPS);
      ctx.expect(SUCCEEDED(primCur->GetCaps(&pcaps)) && pcaps.dwBufferBytes > 0u,
                 "Primary GetCaps reports non-zero dwBufferBytes");
      ctx.expect(SUCCEEDED(primCur->Play(0u, 0u, DSBPLAY_LOOPING)), "Primary Play(LOOPING)");
      DWORD p0 = 0u, w0 = 0u, p1 = 0u, w1 = 0u;
      primCur->GetCurrentPosition(&p0, &w0);
      Sleep(25u);
      primCur->GetCurrentPosition(&p1, &w1);
      ctx.expect(p1 != p0 || w1 != w0, "Primary GetCurrentPosition advances while playing");
      ctx.expect(SUCCEEDED(primCur->Stop()), "Primary Stop");
      primCur->Release();
    }
    ds->Release();
  }

  std::printf("[dsound-conf] %s: %s (%d checks)\n", ctx.name, ctx.failures == 0 ? "PASS" : "FAIL",
              ctx.checks);
  return ctx.failures == 0;
}

bool suiteDs3d8Deferred() {
  SuiteCtx ctx{"ds3d8_deferred"};

  LPDIRECTSOUND8 ds8 = nullptr;
  if (SUCCEEDED(DirectSoundCreate8(nullptr, &ds8, nullptr)) && ds8) {
    ds8->SetCooperativeLevel(GetDesktopWindow(), DSSCL_PRIORITY);
    DSBUFFERDESC primDesc{};
    primDesc.dwSize = sizeof(DSBUFFERDESC);
    primDesc.dwFlags = DSBCAPS_PRIMARYBUFFER | DSBCAPS_CTRL3D;
    LPDIRECTSOUNDBUFFER prim = nullptr;
    LPDIRECTSOUND3DLISTENER listener = nullptr;
    ds8->CreateSoundBuffer(&primDesc, &prim, nullptr);
    if (prim) {
      prim->QueryInterface(IID_IDirectSound3DListener, reinterpret_cast<void**>(&listener));
    }

    WAVEFORMATEX wfx = makePcmStereo48k();
    DSBUFFERDESC secDesc{};
    secDesc.dwSize = sizeof(DSBUFFERDESC);
    secDesc.dwFlags = DSBCAPS_CTRL3D | DSBCAPS_CTRLVOLUME;
    secDesc.dwBufferBytes = 4096u;
    secDesc.lpwfxFormat = &wfx;
    LPDIRECTSOUNDBUFFER sec = nullptr;
    LPDIRECTSOUND3DBUFFER buf3d = nullptr;
    ds8->CreateSoundBuffer(&secDesc, &sec, nullptr);
    if (sec) {
      sec->QueryInterface(IID_IDirectSound3DBuffer, reinterpret_cast<void**>(&buf3d));
    }

    if (listener && buf3d) {
      ctx.expect(SUCCEEDED(listener->SetPosition(9.0f, 1.0f, 2.0f, DS3D_DEFERRED)),
                 "Listener SetPosition(DEFERRED)");
      D3DVECTOR curL{};
      listener->GetPosition(&curL);
      ctx.expect(std::fabs(curL.x) < 1e-4f, "Deferred listener isolated before Commit");

      ctx.expect(SUCCEEDED(buf3d->SetPosition(5.0f, 0.0f, 0.0f, DS3D_DEFERRED)) &&
                     SUCCEEDED(buf3d->SetMode(DS3DMODE_HEADRELATIVE, DS3D_DEFERRED)),
                 "3DBuffer SetPosition/SetMode(DEFERRED)");
      DWORD curMode = DS3DMODE_NORMAL;
      buf3d->GetMode(&curMode);
      ctx.expect(curMode == DS3DMODE_NORMAL, "Deferred 3DBuffer isolated before Commit");

      ctx.expect(SUCCEEDED(listener->CommitDeferredSettings()), "CommitDeferredSettings");
      listener->GetPosition(&curL);
      buf3d->GetMode(&curMode);
      ctx.expect(std::fabs(curL.x - 9.0f) < 1e-4f && curMode == DS3DMODE_HEADRELATIVE,
                 "Committed listener + buffer applied after CommitDeferredSettings");
    } else {
      ctx.expect(false, "listener or buf3d missing");
    }

    if (buf3d) buf3d->Release();
    if (sec) sec->Release();

    // Oblivion ~BSWin32AudioBuffer regression (DirectSound8): per-interface COM refcounts must
    // allow `while (pDSB8->Release() != 0); while (pDS3DB->Release() != 0);` without premature
    // deletion or 0 -> -1 underflow spin.
    LPDIRECTSOUNDBUFFER oblRaw = nullptr;
    LPDIRECTSOUNDBUFFER8 oblBuf8 = nullptr;
    LPDIRECTSOUND3DBUFFER obl3d = nullptr;
    if (SUCCEEDED(ds8->CreateSoundBuffer(&secDesc, &oblRaw, nullptr)) && oblRaw) {
      ctx.expect(SUCCEEDED(oblRaw->QueryInterface(IID_IDirectSoundBuffer8,
                                                  reinterpret_cast<void**>(&oblBuf8))) &&
                     oblBuf8 != nullptr,
                 "Oblivion QI IDirectSoundBuffer8");
      if (oblBuf8) {
        ctx.expect(SUCCEEDED(oblBuf8->QueryInterface(IID_IDirectSound3DBuffer,
                                                     reinterpret_cast<void**>(&obl3d))) &&
                       obl3d != nullptr,
                   "Oblivion QI IDirectSound3DBuffer");
      }
      if (oblBuf8 && obl3d) {
        uint32_t bufIters = 0u;
        ULONG rc = 1u;
        while (rc != 0u && bufIters < 8u) {
          rc = oblBuf8->Release();
          ++bufIters;
        }
        ctx.expect(
            rc == 0u && bufIters == 2u,
            "Per-interface buffer Release loop terminates cleanly without deleting 3D iface");
        D3DVALUE stillAliveDist = 0.0f;
        ctx.expect(SUCCEEDED(obl3d->GetMinDistance(&stillAliveDist)),
                   "IDirectSound3DBuffer remains valid after IDirectSoundBuffer8 refcount hits 0");
        uint32_t d3dIters = 0u;
        rc = 1u;
        while (rc != 0u && d3dIters < 8u) {
          rc = obl3d->Release();
          ++d3dIters;
        }
        ctx.expect(rc == 0u && d3dIters == 1u,
                   "Per-interface 3DBuffer Release loop terminates in 1 step without underflow");
      } else {
        if (obl3d) obl3d->Release();
        if (oblBuf8) oblBuf8->Release();
        oblRaw->Release();
      }
    }

    if (listener) listener->Release();
    if (prim) prim->Release();
    ds8->Release();
  }

  std::printf("[dsound-conf] %s: %s (%d checks)\n", ctx.name, ctx.failures == 0 ? "PASS" : "FAIL",
              ctx.checks);
  return ctx.failures == 0;
}

BOOL CALLBACK enumCapCbA(LPGUID, LPCSTR d, LPCSTR, LPVOID p) {
  if (d && d[0]) ++(*static_cast<int*>(p));
  return TRUE;
}

bool suiteCaptureSurface() {
  SuiteCtx ctx{"capture_surface"};

  int enumA = 0;
  ctx.expect(SUCCEEDED(DirectSoundCaptureEnumerateA(enumCapCbA, &enumA)) && enumA >= 1,
             "DirectSoundCaptureEnumerateA");

  LPDIRECTSOUNDCAPTURE8 dsc = nullptr;
  ctx.expect(SUCCEEDED(DirectSoundCaptureCreate8(nullptr, &dsc, nullptr)) && dsc != nullptr,
             "DirectSoundCaptureCreate8");
  if (dsc) {
    DSCCAPS caps{};
    ctx.expect(dsc->GetCaps(&caps) == DSERR_INVALIDPARAM, "Capture GetCaps bad dwSize");
    caps.dwSize = sizeof(DSCCAPS);
    ctx.expect(SUCCEEDED(dsc->GetCaps(&caps)) && caps.dwChannels >= 1u, "Capture GetCaps");

    WAVEFORMATEX wfx = makePcmStereo48k();
    DSCBUFFERDESC desc{};
    desc.dwSize = sizeof(DSCBUFFERDESC);
    desc.dwBufferBytes = 48000u * 4u / 4u;
    desc.lpwfxFormat = &wfx;

    DSCBUFFERDESC badDesc = desc;
    badDesc.dwBufferBytes = 0u;
    LPDIRECTSOUNDCAPTUREBUFFER badBuf = nullptr;
    ctx.expect(dsc->CreateCaptureBuffer(&badDesc, &badBuf, nullptr) == DSERR_INVALIDPARAM,
               "CreateCaptureBuffer rejects 0 bytes");

    LPDIRECTSOUNDCAPTUREBUFFER capBuf = nullptr;
    ctx.expect(SUCCEEDED(dsc->CreateCaptureBuffer(&desc, &capBuf, nullptr)) && capBuf != nullptr,
               "CreateCaptureBuffer");
    if (capBuf) {
      DWORD st = 0u;
      ctx.expect(SUCCEEDED(capBuf->GetStatus(&st)) && st == 0u, "Initial capture status == 0");
      ctx.expect(SUCCEEDED(capBuf->Start(DSCBSTART_LOOPING)), "Capture Start(LOOPING)");
      ctx.expect(
          SUCCEEDED(capBuf->GetStatus(&st)) && st == (DSCBSTATUS_CAPTURING | DSCBSTATUS_LOOPING),
          "Active capture status");
      Sleep(40);
      DWORD capPos = 0u;
      DWORD readPos = 0u;
      ctx.expect(SUCCEEDED(capBuf->GetCurrentPosition(&capPos, &readPos)) && readPos > 0u,
                 "Capture GetCurrentPosition advanced");

      LPVOID p1 = nullptr;
      LPVOID p2 = nullptr;
      DWORD n1 = 0u;
      DWORD n2 = 0u;
      ctx.expect(
          SUCCEEDED(capBuf->Lock(desc.dwBufferBytes - 512u, 1024u, &p1, &n1, &p2, &n2, 0u)) &&
              n1 == 512u && n2 == 512u && SUCCEEDED(capBuf->Unlock(p1, n1, p2, n2)),
          "Capture wrap Lock/Unlock");
      ctx.expect(SUCCEEDED(capBuf->Stop()), "Capture Stop");
      capBuf->Release();
    }
    dsc->Release();
  }

  std::printf("[dsound-conf] %s: %s (%d checks)\n", ctx.name, ctx.failures == 0 ? "PASS" : "FAIL",
              ctx.checks);
  return ctx.failures == 0;
}

bool suiteDuplexSurface() {
  SuiteCtx ctx{"duplex_surface"};

  WAVEFORMATEX wfx = makePcmStereo48k();
  DSCBUFFERDESC capDesc{};
  capDesc.dwSize = sizeof(DSCBUFFERDESC);
  capDesc.dwBufferBytes = 16384u;
  capDesc.lpwfxFormat = &wfx;

  DSBUFFERDESC playDesc{};
  playDesc.dwSize = sizeof(DSBUFFERDESC);
  playDesc.dwFlags = DSBCAPS_CTRLVOLUME | DSBCAPS_GLOBALFOCUS;
  playDesc.dwBufferBytes = 16384u;
  playDesc.lpwfxFormat = &wfx;

  LPDIRECTSOUNDFULLDUPLEX fd = nullptr;
  LPDIRECTSOUNDCAPTUREBUFFER8 cap8 = nullptr;
  LPDIRECTSOUNDBUFFER8 play8 = nullptr;
  ctx.expect(SUCCEEDED(DirectSoundFullDuplexCreate(nullptr, nullptr, &capDesc, &playDesc,
                                                   GetDesktopWindow(), DSSCL_PRIORITY, &fd, &cap8,
                                                   &play8, nullptr)) &&
                 fd != nullptr && cap8 != nullptr && play8 != nullptr,
             "DirectSoundFullDuplexCreate");
  if (fd) {
    ctx.expect(fd->Initialize(nullptr, nullptr, &capDesc, &playDesc, GetDesktopWindow(),
                              DSSCL_PRIORITY, &cap8, &play8) == DSERR_ALREADYINITIALIZED,
               "FullDuplex double Initialize");
    fd->Release();
  }
  if (cap8) cap8->Release();
  if (play8) play8->Release();

  std::printf("[dsound-conf] %s: %s (%d checks)\n", ctx.name, ctx.failures == 0 ? "PASS" : "FAIL",
              ctx.checks);
  return ctx.failures == 0;
}

bool suitePropsetNotify() {
  SuiteCtx ctx{"propset_notify"};

  LPDIRECTSOUND8 ds8 = nullptr;
  if (SUCCEEDED(DirectSoundCreate8(nullptr, &ds8, nullptr)) && ds8) {
    ds8->SetCooperativeLevel(GetDesktopWindow(), DSSCL_PRIORITY);
    WAVEFORMATEX wfx = makePcmStereo48k();
    DSBUFFERDESC secDesc{};
    secDesc.dwSize = sizeof(DSBUFFERDESC);
    secDesc.dwFlags = DSBCAPS_CTRLPOSITIONNOTIFY | DSBCAPS_GLOBALFOCUS;
    secDesc.dwBufferBytes = 19200u;  // 100ms stereo 48k
    secDesc.lpwfxFormat = &wfx;
    LPDIRECTSOUNDBUFFER sec = nullptr;
    ctx.expect(SUCCEEDED(ds8->CreateSoundBuffer(&secDesc, &sec, nullptr)) && sec != nullptr,
               "Create notify/propset buffer");
    if (sec) {
      LPKSPROPERTYSET ks = nullptr;
      ctx.expect(
          SUCCEEDED(sec->QueryInterface(IID_IKsPropertySet, reinterpret_cast<void**>(&ks))) &&
              ks != nullptr,
          "QI IKsPropertySet");
      if (ks) {
        ULONG sup = 0u;
        ctx.expect(ks->QuerySupport(kBogusPropSetGuid, 0u, &sup) == DSERR_UNSUPPORTED,
                   "Unsupported GUID rejected");
        ctx.expect(SUCCEEDED(ks->QuerySupport(kEax20BufferGuid, 4u, &sup)) &&
                       sup == (KSPROPERTY_SUPPORT_GET | KSPROPERTY_SUPPORT_SET),
                   "EAX2.0 buffer QuerySupport");
        int32_t roomVal = -650;
        ctx.expect(SUCCEEDED(ks->Set(kEax20BufferGuid, 4u | 0x80000000u, nullptr, 0u, &roomVal,
                                     sizeof(roomVal))),
                   "EAX2.0 deferred buffer Set");
        int32_t curRoom = 0;
        ULONG ret = 0u;
        ks->Get(kEax20BufferGuid, 4u, nullptr, 0u, &curRoom, sizeof(curRoom), &ret);
        ctx.expect(curRoom == 0, "Deferred EAX property isolated until commit");
        ctx.expect(SUCCEEDED(ks->Set(kEax20BufferGuid, 0u, nullptr, 0u, nullptr, 0u)),
                   "Deferred EAX buffer commit");
        ks->Get(kEax20BufferGuid, 4u, nullptr, 0u, &curRoom, sizeof(curRoom), &ret);
        ctx.expect(curRoom == roomVal, "Committed EAX buffer value observed");

        // Miles Sound System (msseax.flt / msseax.m3d) EAX 3.0 & EAX 4.0 GUID + Source props.
        ctx.expect(SUCCEEDED(ks->QuerySupport(kEax30ListenerGuid, 1u, &sup)) &&
                       sup == (KSPROPERTY_SUPPORT_GET | KSPROPERTY_SUPPORT_SET),
                   "EAX3.0 real listener GUID QuerySupport");
        ctx.expect(SUCCEEDED(ks->QuerySupport(kEax40ContextGuid, 1u, &sup)) &&
                       sup == (KSPROPERTY_SUPPORT_GET | KSPROPERTY_SUPPORT_SET),
                   "EAX4.0 real context GUID QuerySupport");
        ctx.expect(SUCCEEDED(ks->QuerySupport(kEax40SourceGuid, 0x17u, &sup)) &&
                       SUCCEEDED(ks->QuerySupport(kEax40SourceGuid, 0x19u, &sup)) &&
                       SUCCEEDED(ks->QuerySupport(kEax40SourceGuid, 0x1Bu, &sup)),
                   "EAX4.0 source props 0x17/0x19/0x1B QuerySupport");

        GUID loadedEff = GUID_NULL;
        ret = 0u;
        ctx.expect(SUCCEEDED(ks->Get(kEax40SlotGuids[0], 0x10002u, nullptr, 0u, &loadedEff,
                                     sizeof(loadedEff), &ret)) &&
                       ret == sizeof(GUID) && IsEqualGUID(loadedEff, kEaxEffectReverb),
                   "EAX4.0 EAXFXSLOT_LOADEFFECT (0x10002) default == real EAX_REVERB_EFFECT");

        // EAX 5.0 real GUIDs (FXSlot1, Source, EAXSESSION, EAX_ECHO_EFFECT) + VoiceManager.
        ctx.expect(SUCCEEDED(ks->QuerySupport(kEax50Slot1Guid, 0x10002u, &sup)) &&
                       SUCCEEDED(ks->QuerySupport(kEax50SourceGuid, 0x1Bu, &sup)),
                   "EAX5.0 real FXSlot1 + Source GUID QuerySupport");
        struct EaxSessionWire {
          uint32_t ver;
          uint32_t maxSends;
        } sess{5u, 4u};
        ctx.expect(SUCCEEDED(ks->Set(kEax50ContextGuid, 8u, nullptr, 0u, &sess, sizeof(sess))),
                   "EAX5.0 EAXCONTEXT_EAXSESSION (8) Set");
        GUID echoEff = kEaxEffectEcho;
        ctx.expect(
            SUCCEEDED(ks->Set(kEax50Slot1Guid, 0x10002u, nullptr, 0u, &echoEff, sizeof(echoEff))),
            "EAX5.0 FXSlot1 LOADEFFECT real EAX_ECHO_EFFECT");
        ctx.expect(SUCCEEDED(ks->QuerySupport(kDsPropSetVoiceManagerGuid, 0u, &sup)),
                   "DSPROPSETID_VoiceManager QuerySupport");

        GUID activeOut[2]{};
        ret = 0u;
        ctx.expect(SUCCEEDED(ks->Get(kEax40SourceGuid, 0x1Bu, nullptr, 0u, activeOut,
                                     sizeof(activeOut), &ret)) &&
                       ret == 0x20u && IsEqualGUID(activeOut[0], kEax40SlotGuids[0]),
                   "EAX4.0 EAXSOURCE_ACTIVEFXSLOTID (0x1B) Get 0x20B");

        GUID activeSet[2] = {kEax40SlotGuids[0], kEax40SlotGuids[1]};
        ctx.expect(
            SUCCEEDED(ks->Set(kEax40SourceGuid, 0x1Bu, nullptr, 0u, activeSet, sizeof(activeSet))),
            "EAX4.0 EAXSOURCE_ACTIVEFXSLOTID (0x1B) Set 0x20B");
        ret = 0u;
        ctx.expect(SUCCEEDED(ks->Get(kEax40SourceGuid, 0x1Bu, nullptr, 0u, activeOut,
                                     sizeof(activeOut), &ret)) &&
                       ret == 0x20u && IsEqualGUID(activeOut[1], kEax40SlotGuids[1]),
                   "EAX4.0 EAXSOURCE_ACTIVEFXSLOTID round-trip");

        struct Eax4SendWire {
          GUID slot;
          int32_t lSend;
          int32_t lSendHF;
        };
        static_assert(sizeof(Eax4SendWire) == 24u);
        Eax4SendWire sendIn[4]{};
        for (int i = 0; i < 4; ++i) {
          sendIn[i].slot = kEax40SlotGuids[i];
          sendIn[i].lSend = -500 * (i + 1);
          sendIn[i].lSendHF = -100 * (i + 1);
        }
        ctx.expect(SUCCEEDED(ks->Set(kEax40SourceGuid, 0x17u, nullptr, 0u, sendIn, sizeof(sendIn))),
                   "EAX4.0 EAXSOURCE_SENDPARAMETERS (0x17) Set 0x60B");
        Eax4SendWire sendOut[4]{};
        ret = 0u;
        ctx.expect(SUCCEEDED(ks->Get(kEax40SourceGuid, 0x17u, nullptr, 0u, sendOut, sizeof(sendOut),
                                     &ret)) &&
                       ret == 0x60u && IsEqualGUID(sendOut[1].slot, kEax40SlotGuids[1]) &&
                       sendOut[1].lSend == -1000 && sendOut[1].lSendHF == -200,
                   "EAX4.0 EAXSOURCE_SENDPARAMETERS (0x17) Get 0x60B round-trip");

        struct Eax4OccSendWire {
          GUID slot;
          int32_t lOcclusion;
          float flLf;
          float flRoom;
          float flDirect;
        };
        static_assert(sizeof(Eax4OccSendWire) == 32u);
        Eax4OccSendWire occIn[4]{};
        for (int i = 0; i < 4; ++i) {
          occIn[i].slot = kEax40SlotGuids[i];
          occIn[i].lOcclusion = -300 * (i + 1);
          occIn[i].flLf = 0.35f;
          occIn[i].flRoom = 1.25f;
          occIn[i].flDirect = 0.85f;
        }
        ctx.expect(SUCCEEDED(ks->Set(kEax40SourceGuid, 0x19u, nullptr, 0u, occIn, sizeof(occIn))),
                   "EAX4.0 EAXSOURCE_OCCLUSIONSENDPARAMETERS (0x19) Set 0x80B");
        Eax4OccSendWire occOut[4]{};
        ret = 0u;
        ctx.expect(SUCCEEDED(ks->Get(kEax40SourceGuid, 0x19u, nullptr, 0u, occOut, sizeof(occOut),
                                     &ret)) &&
                       ret == 0x80u && IsEqualGUID(occOut[2].slot, kEax40SlotGuids[2]) &&
                       occOut[2].lOcclusion == -900 && std::fabs(occOut[2].flRoom - 1.25f) < 1e-4f,
                   "EAX4.0 EAXSOURCE_OCCLUSIONSENDPARAMETERS (0x19) Get 0x80B round-trip");

        ks->Release();
      }

      LPDIRECTSOUNDNOTIFY notify = nullptr;
      ctx.expect(SUCCEEDED(sec->QueryInterface(IID_IDirectSoundNotify,
                                               reinterpret_cast<void**>(&notify))) &&
                     notify != nullptr,
                 "QI IDirectSoundNotify");
      if (notify) {
        HANDLE evMid = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        HANDLE evStop = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        DSBPOSITIONNOTIFY badPos{secDesc.dwBufferBytes, evMid};
        ctx.expect(notify->SetNotificationPositions(1u, &badPos) == DSERR_INVALIDPARAM,
                   "Out-of-range notify offset rejected");

        DSBPOSITIONNOTIFY pos[2] = {
            {secDesc.dwBufferBytes / 2u, evMid},
            {static_cast<DWORD>(DSBPN_OFFSETSTOP), evStop},
        };
        ctx.expect(SUCCEEDED(notify->SetNotificationPositions(2u, pos)),
                   "SetNotificationPositions");
        ctx.expect(SUCCEEDED(sec->Play(0u, 0u, 0u)), "Play one-shot with notifies");
        ctx.expect(notify->SetNotificationPositions(2u, pos) == DSERR_INVALIDCALL,
                   "SetNotificationPositions rejected while playing");
        ctx.expect(WaitForSingleObject(evMid, 2000u) == WAIT_OBJECT_0, "Mid offset notify fired");
        ctx.expect(WaitForSingleObject(evStop, 2000u) == WAIT_OBJECT_0, "OFFSETSTOP notify fired");
        CloseHandle(evMid);
        CloseHandle(evStop);
        notify->Release();
      }
      sec->Release();
    }
    ds8->Release();
  }

  std::printf("[dsound-conf] %s: %s (%d checks)\n", ctx.name, ctx.failures == 0 ? "PASS" : "FAIL",
              ctx.checks);
  return ctx.failures == 0;
}

bool suiteLazyVoiceLeasing() {
  SuiteCtx ctx{"lazy_voice_leasing"};

  IDirectSound* ds = nullptr;
  ctx.expect(SUCCEEDED(DirectSoundCreate(nullptr, &ds, nullptr)) && ds != nullptr,
             "DirectSoundCreate");
  if (ds) {
    ctx.expect(SUCCEEDED(ds->SetCooperativeLevel(GetDesktopWindow(), DSSCL_PRIORITY)),
               "SetCooperativeLevel(PRIORITY)");

    WAVEFORMATEX wfx{};
    wfx.wFormatTag = WAVE_FORMAT_PCM;
    wfx.nChannels = 1u;
    wfx.nSamplesPerSec = 22050u;
    wfx.wBitsPerSample = 16u;
    wfx.nBlockAlign = 2u;
    wfx.nAvgBytesPerSec = 22050u * 2u;

    DSBUFFERDESC desc{};
    desc.dwSize = sizeof(DSBUFFERDESC);
    // Exact THPS2 Demo static SFX bank flags: STATIC | CTRLFREQUENCY | CTRLVOLUME (0xA2).
    desc.dwFlags = DSBCAPS_STATIC | DSBCAPS_CTRLFREQUENCY | DSBCAPS_CTRLVOLUME;
    desc.dwBufferBytes = wfx.nAvgBytesPerSec;  // 1 second
    desc.lpwfxFormat = &wfx;

    constexpr size_t kCreateCount = 128u;
    constexpr size_t kDupCount = 16u;
    constexpr size_t kTotalCount = kCreateCount + kDupCount;
    constexpr size_t kConcurrentPlay = 70u;

    std::vector<LPDIRECTSOUNDBUFFER> bufs;
    bufs.reserve(kTotalCount);

    bool allCreated = true;
    for (size_t i = 0u; i < kCreateCount; ++i) {
      LPDIRECTSOUNDBUFFER b = nullptr;
      if (FAILED(ds->CreateSoundBuffer(&desc, &b, nullptr)) || !b) {
        allCreated = false;
        break;
      }
      void* p1 = nullptr;
      DWORD len1 = 0u;
      if (SUCCEEDED(b->Lock(0u, desc.dwBufferBytes, &p1, &len1, nullptr, nullptr, 0u)) && p1) {
        int16_t* pcm = reinterpret_cast<int16_t*>(p1);
        const DWORD samples = len1 / 2u;
        for (DWORD s = 0u; s < samples; ++s) {
          pcm[s] = static_cast<int16_t>(std::sin(6.283185307 * 440.0 * s / 22050.0) * 12000.0);
        }
        b->Unlock(p1, len1, nullptr, 0u);
      }
      bufs.push_back(b);
    }
    ctx.expect(allCreated && bufs.size() == kCreateCount,
               "Create 128 DSBCAPS_STATIC (0xA2) buffers > 64 voice cap");

    bool allDuped = true;
    for (size_t i = 0u; i < kDupCount && i < bufs.size(); ++i) {
      LPDIRECTSOUNDBUFFER dup = nullptr;
      if (FAILED(ds->DuplicateSoundBuffer(bufs[i], &dup)) || !dup) {
        allDuped = false;
        break;
      }
      bufs.push_back(dup);
    }
    ctx.expect(allDuped && bufs.size() == kTotalCount,
               "DuplicateSoundBuffer brings live count to 144 > 64 voice cap");

    // Start 70 looping buffers concurrently (> 64-slot kDsoundVoiceCount) to exercise eviction.
    bool allPlayed = true;
    for (size_t i = 0u; i < kConcurrentPlay && i < bufs.size(); ++i) {
      if (FAILED(bufs[i]->Play(0u, 0u, DSBPLAY_LOOPING))) {
        allPlayed = false;
        break;
      }
    }
    ctx.expect(allPlayed, "Play 70 concurrent buffers via lazy leasing + eviction");

    // Verify Stop releases voice lease and preserves/allows cursor resume on Play.
    if (!bufs.empty()) {
      LPDIRECTSOUNDBUFFER b = bufs[kConcurrentPlay - 1u];
      DWORD status = 0u;
      ctx.expect(SUCCEEDED(b->Stop()), "Stop leased buffer");
      ctx.expect(SUCCEEDED(b->GetStatus(&status)) && (status & DSBSTATUS_PLAYING) == 0u,
                 "GetStatus cleared after Stop");
      const DWORD resumeOff = (desc.dwBufferBytes / 4u) & ~1u;
      ctx.expect(SUCCEEDED(b->SetCurrentPosition(resumeOff)), "SetCurrentPosition while unleased");
      ctx.expect(SUCCEEDED(b->Play(0u, 0u, DSBPLAY_LOOPING)), "Re-Play re-acquires voice lease");
      DWORD playPos = 0u;
      ctx.expect(SUCCEEDED(b->GetCurrentPosition(&playPos, nullptr)) && playPos >= resumeOff,
                 "Resume cursor honored after re-lease");
      ctx.expect(SUCCEEDED(b->Stop()), "Stop after re-lease");
    }

    for (LPDIRECTSOUNDBUFFER b : bufs) {
      b->Release();
    }
    ds->Release();
  }

  std::printf("[dsound-conf] %s: %s (%d checks)\n", ctx.name, ctx.failures == 0 ? "PASS" : "FAIL",
              ctx.checks);
  return ctx.failures == 0;
}

struct SuiteEntry {
  const char* id;
  bool (*fn)();
};

constexpr SuiteEntry kSuites[] = {
    {"dsound_core", suiteDsoundCore},         {"dsound8_surface", suiteDsound8Surface},
    {"ds3d_legacy", suiteDs3dLegacy},         {"ds3d8_deferred", suiteDs3d8Deferred},
    {"capture_surface", suiteCaptureSurface}, {"duplex_surface", suiteDuplexSurface},
    {"propset_notify", suitePropsetNotify},   {"lazy_voice_leasing", suiteLazyVoiceLeasing},
};

}  // namespace

int main(int argc, char** argv) {
  const char* only = nullptr;
  for (int i = 1; i + 1 < argc; ++i) {
    if (std::strcmp(argv[i], "--suite") == 0) {
      only = argv[i + 1];
    }
  }

  int total = 0;
  int passed = 0;
  for (const auto& s : kSuites) {
    if (only && std::strcmp(only, s.id) != 0) {
      continue;
    }
    ++total;
    if (s.fn()) {
      ++passed;
    }
  }
  std::printf("[dsound-conf] SUMMARY passed=%d/%d\n", passed, total);
  return (total > 0 && passed == total) ? 0 : 1;
}
