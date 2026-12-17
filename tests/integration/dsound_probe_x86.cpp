#define WIN32_LEAN_AND_MEAN
#define INITGUID

#include <windows.h>
#include <mmsystem.h>
#include <mmreg.h>
#include <ksmedia.h>
#include <dsound.h>

#include "winedxca_pe.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

namespace {

constexpr GUID kEax20ListenerGuid = {
    0x0306A6A8u, 0xB224u, 0x11d2u, {0x99u, 0xE5u, 0x00u, 0x00u, 0xE8u, 0xD8u, 0xC7u, 0x22u}};
constexpr GUID kEax20BufferGuid = {
    0x0306A6A7u, 0xB224u, 0x11d2u, {0x99u, 0xE5u, 0x00u, 0x00u, 0xE8u, 0xD8u, 0xC7u, 0x22u}};

bool check(bool cond, const char* msg) {
  if (!cond) {
    std::fprintf(stderr, "[dsound-probe] FAIL: %s\n", msg);
    return false;
  }
  return true;
}

BOOL CALLBACK enumPlaybackCb(LPGUID, LPCSTR desc, LPCSTR, LPVOID ctx) {
  auto* count = static_cast<int*>(ctx);
  if (desc && desc[0]) {
    ++(*count);
  }
  return TRUE;
}

BOOL CALLBACK enumCaptureCb(LPGUID, LPCWSTR desc, LPCWSTR, LPVOID ctx) {
  auto* count = static_cast<int*>(ctx);
  if (desc && desc[0]) {
    ++(*count);
  }
  return TRUE;
}

void fillSineStereo16(int16_t* dst, uint32_t frames, double hz, uint32_t sampleRate, double amp) {
  for (uint32_t i = 0u; i < frames; ++i) {
    const double t = static_cast<double>(i) / static_cast<double>(sampleRate);
    const int16_t s =
        static_cast<int16_t>(std::sin(2.0 * 3.14159265358979323846 * hz * t) * 32767.0 * amp);
    dst[i * 2u] = s;
    dst[i * 2u + 1u] = s;
  }
}

}  // namespace

int main() {
  int playDevs = 0;
  int capDevs = 0;
  if (!check(SUCCEEDED(DirectSoundEnumerateA(enumPlaybackCb, &playDevs)) && playDevs >= 1,
             "DirectSoundEnumerateA failed")) {
    return 1;
  }
  if (!check(SUCCEEDED(DirectSoundCaptureEnumerateW(enumCaptureCb, &capDevs)) && capDevs >= 1,
             "DirectSoundCaptureEnumerateW failed")) {
    return 1;
  }
  GUID resolvedId{};
  if (!check(SUCCEEDED(GetDeviceID(&DSDEVID_DefaultPlayback, &resolvedId)), "GetDeviceID failed")) {
    return 1;
  }

  LPDIRECTSOUND8 ds = nullptr;
  if (!check(SUCCEEDED(DirectSoundCreate8(nullptr, &ds, nullptr)) && ds != nullptr,
             "DirectSoundCreate8 failed")) {
    return 1;
  }
  if (!check(SUCCEEDED(ds->SetCooperativeLevel(GetDesktopWindow(), DSSCL_PRIORITY)),
             "SetCooperativeLevel failed")) {
    ds->Release();
    return 1;
  }
  DSCAPS caps{};
  caps.dwSize = sizeof(DSCAPS);
  if (!check(SUCCEEDED(ds->GetCaps(&caps)) && caps.dwPrimaryBuffers == 1u, "GetCaps failed")) {
    ds->Release();
    return 1;
  }

  // Primary buffer + IDirectSound3DListener + IKsPropertySet (EAX 2.0 Listener).
  DSBUFFERDESC primDesc{};
  primDesc.dwSize = sizeof(DSBUFFERDESC);
  primDesc.dwFlags = DSBCAPS_PRIMARYBUFFER | DSBCAPS_CTRL3D;
  LPDIRECTSOUNDBUFFER primBuf = nullptr;
  if (!check(SUCCEEDED(ds->CreateSoundBuffer(&primDesc, &primBuf, nullptr)) && primBuf != nullptr,
             "CreateSoundBuffer(PRIMARY) failed")) {
    ds->Release();
    return 1;
  }

  LPDIRECTSOUND3DLISTENER listener = nullptr;
  if (!check(SUCCEEDED(primBuf->QueryInterface(IID_IDirectSound3DListener,
                                               reinterpret_cast<void**>(&listener))) &&
                 listener != nullptr,
             "QI IDirectSound3DListener failed")) {
    primBuf->Release();
    ds->Release();
    return 1;
  }
  DS3DLISTENER lParams{};
  lParams.dwSize = sizeof(DS3DLISTENER);
  lParams.vOrientFront = {0.0f, 0.0f, 1.0f};
  lParams.vOrientTop = {0.0f, 1.0f, 0.0f};
  lParams.flDistanceFactor = 1.0f;
  lParams.flRolloffFactor = 1.0f;
  lParams.flDopplerFactor = 1.0f;
  if (!check(SUCCEEDED(listener->SetAllParameters(&lParams, DS3D_DEFERRED)),
             "Listener SetAllParameters deferred failed")) {
    return 1;
  }

  LPKSPROPERTYSET ksListener = nullptr;
  if (!check(SUCCEEDED(primBuf->QueryInterface(IID_IKsPropertySet,
                                               reinterpret_cast<void**>(&ksListener))) &&
                 ksListener != nullptr,
             "QI IKsPropertySet on primary failed")) {
    return 1;
  }
  ULONG support = 0u;
  if (!check(SUCCEEDED(ksListener->QuerySupport(kEax20ListenerGuid, 2u, &support)) &&
                 (support & KSPROPERTY_SUPPORT_GET) != 0u &&
                 (support & KSPROPERTY_SUPPORT_SET) != 0u,
             "EAX 2.0 listener QuerySupport failed")) {
    return 1;
  }
  int32_t roomMb = -800;
  float decaySec = 1.6f;
  if (!check(SUCCEEDED(ksListener->Set(kEax20ListenerGuid, 2u | 0x80000000u, nullptr, 0u,
                                       &roomMb, sizeof(roomMb))) &&
                 SUCCEEDED(ksListener->Set(kEax20ListenerGuid, 5u, nullptr, 0u, &decaySec,
                                           sizeof(decaySec))),
             "EAX 2.0 listener Set failed")) {
    return 1;
  }
  int32_t gotRoom = 0;
  ULONG retBytes = 0u;
  if (!check(SUCCEEDED(ksListener->Get(kEax20ListenerGuid, 2u, nullptr, 0u, &gotRoom,
                                       sizeof(gotRoom), &retBytes)) &&
                 gotRoom == roomMb,
             "EAX 2.0 listener Get mismatch")) {
    return 1;
  }

  // Secondary PCM16 stereo buffer: circular wrap Lock/Unlock, zero-syscall GetCurrentPosition,
  // streaming patch Lock/Unlock, DuplicateSoundBuffer, and 3D commit.
  constexpr uint32_t kRate = 48000u;
  constexpr uint32_t kFrames = 24000u;  // 0.5s
  WAVEFORMATEX wfx{};
  wfx.wFormatTag = WAVE_FORMAT_PCM;
  wfx.nChannels = 2u;
  wfx.nSamplesPerSec = kRate;
  wfx.wBitsPerSample = 16u;
  wfx.nBlockAlign = 4u;
  wfx.nAvgBytesPerSec = kRate * 4u;

  const DWORD bufBytes = kFrames * wfx.nBlockAlign;
  DSBUFFERDESC secDesc{};
  secDesc.dwSize = sizeof(DSBUFFERDESC);
  secDesc.dwFlags = DSBCAPS_CTRLVOLUME | DSBCAPS_CTRLPAN | DSBCAPS_CTRLFREQUENCY |
                    DSBCAPS_CTRLPOSITIONNOTIFY | DSBCAPS_GLOBALFOCUS;
  secDesc.dwBufferBytes = bufBytes;
  secDesc.lpwfxFormat = &wfx;

  LPDIRECTSOUNDBUFFER secBuf = nullptr;
  if (!check(SUCCEEDED(ds->CreateSoundBuffer(&secDesc, &secBuf, nullptr)) && secBuf != nullptr,
             "CreateSoundBuffer(SECONDARY) failed")) {
    return 1;
  }

  // Circular wrap Lock starting near the tail.
  std::vector<int16_t> tone(kFrames * 2u, 0);
  fillSineStereo16(tone.data(), kFrames, 440.0, kRate, 0.25);

  LPVOID p1 = nullptr;
  LPVOID p2 = nullptr;
  DWORD n1 = 0u;
  DWORD n2 = 0u;
  if (!check(SUCCEEDED(secBuf->Lock(bufBytes - 2048u, 4096u, &p1, &n1, &p2, &n2, 0u)) &&
                 p1 != nullptr && n1 == 2048u && p2 != nullptr && n2 == 2048u,
             "Circular wrap-around Lock split failed")) {
    return 1;
  }
  const uint8_t* toneBytes = reinterpret_cast<const uint8_t*>(tone.data());
  std::memcpy(p1, toneBytes, n1);
  std::memcpy(p2, toneBytes + n1, n2);
  if (!check(SUCCEEDED(secBuf->Unlock(p1, n1, p2, n2)), "Circular wrap Unlock failed")) {
    return 1;
  }
  // Fill entire buffer via DSBLOCK_ENTIREBUFFER for continuous clean 440 Hz tone.
  if (!check(SUCCEEDED(secBuf->Lock(0u, 0u, &p1, &n1, &p2, &n2, DSBLOCK_ENTIREBUFFER)) &&
                 n1 == bufBytes && p2 == nullptr && n2 == 0u,
             "DSBLOCK_ENTIREBUFFER Lock failed")) {
    return 1;
  }
  std::memcpy(p1, tone.data(), n1);
  if (!check(SUCCEEDED(secBuf->Unlock(p1, n1, p2, n2)), "Entire buffer Unlock failed")) {
    return 1;
  }

  DSBUFFERDESC sec3dDesc{};
  sec3dDesc.dwSize = sizeof(DSBUFFERDESC);
  sec3dDesc.dwFlags = DSBCAPS_CTRLVOLUME | DSBCAPS_CTRLFREQUENCY | DSBCAPS_CTRL3D |
                      DSBCAPS_GLOBALFOCUS;
  sec3dDesc.dwBufferBytes = bufBytes;
  sec3dDesc.lpwfxFormat = &wfx;
  LPDIRECTSOUNDBUFFER sec3dBuf = nullptr;
  if (!check(SUCCEEDED(ds->CreateSoundBuffer(&sec3dDesc, &sec3dBuf, nullptr)) &&
                 sec3dBuf != nullptr,
             "CreateSoundBuffer(CTRL3D) failed")) {
    return 1;
  }

  LPDIRECTSOUND3DBUFFER buf3d = nullptr;
  if (!check(SUCCEEDED(sec3dBuf->QueryInterface(IID_IDirectSound3DBuffer,
                                                reinterpret_cast<void**>(&buf3d))) &&
                 buf3d != nullptr,
             "QI IDirectSound3DBuffer failed")) {
    return 1;
  }
  if (!check(SUCCEEDED(buf3d->SetPosition(1.5f, 0.0f, 2.0f, DS3D_DEFERRED)) &&
                 SUCCEEDED(listener->CommitDeferredSettings()),
             "CommitDeferredSettings failed")) {
    return 1;
  }

  LPKSPROPERTYSET ksBuf = nullptr;
  int32_t bufRoom = -400;
  if (!check(SUCCEEDED(secBuf->QueryInterface(IID_IKsPropertySet,
                                              reinterpret_cast<void**>(&ksBuf))) &&
                 SUCCEEDED(ksBuf->Set(kEax20BufferGuid, 4u, nullptr, 0u, &bufRoom, sizeof(bufRoom))),
             "EAX 2.0 buffer property Set failed")) {
    return 1;
  }

  if (!check(SUCCEEDED(secBuf->SetVolume(-300)) && SUCCEEDED(secBuf->SetPan(-200)) &&
                 SUCCEEDED(secBuf->SetFrequency(kRate)) &&
                 SUCCEEDED(secBuf->Play(0u, 0u, DSBPLAY_LOOPING)),
             "SetVolume/SetPan/SetFrequency/Play failed")) {
    return 1;
  }

  // Zero-syscall GetCurrentPosition check.
  Sleep(25);
  const uint64_t callsBefore = winedxca_get_pe_unix_call_count();
  DWORD play0 = 0u;
  DWORD write0 = 0u;
  secBuf->GetCurrentPosition(&play0, &write0);
  DWORD playLast = play0;
  DWORD writeLast = write0;
  for (int i = 0; i < 120; ++i) {
    secBuf->GetCurrentPosition(&playLast, &writeLast);
    Sleep(1);
  }
  const uint64_t callsAfter = winedxca_get_pe_unix_call_count();
  if (!check(callsAfter == callsBefore,
             "GetCurrentPosition triggered unexpected wine_unix_call")) {
    return 1;
  }
  if (!check(playLast != play0 && writeLast != playLast,
             "GetCurrentPosition cursors did not advance cleanly while playing")) {
    return 1;
  }

  // Partial streaming Lock/Unlock while playing (DXCA_CMD_BUFFER_PATCH path).
  if (!check(SUCCEEDED(secBuf->Lock(0u, 4096u, &p1, &n1, &p2, &n2, DSBLOCK_FROMWRITECURSOR)),
             "DSBLOCK_FROMWRITECURSOR Lock failed")) {
    return 1;
  }
  std::memcpy(p1, tone.data(), n1);
  if (p2 && n2 > 0u) {
    std::memcpy(p2, tone.data(), n2);
  }
  if (!check(SUCCEEDED(secBuf->Unlock(p1, n1, p2, n2)), "Streaming partial Unlock failed")) {
    return 1;
  }

  // DuplicateSoundBuffer sharing the same PCM slab independently.
  LPDIRECTSOUNDBUFFER dupBuf = nullptr;
  if (!check(SUCCEEDED(ds->DuplicateSoundBuffer(secBuf, &dupBuf)) && dupBuf != nullptr,
             "DuplicateSoundBuffer failed")) {
    return 1;
  }
  if (!check(SUCCEEDED(dupBuf->SetPan(5000)) && SUCCEEDED(dupBuf->Play(0u, 0u, 0u)),
             "Duplicate buffer independent Play failed")) {
    return 1;
  }
  Sleep(40);
  secBuf->Stop();
  dupBuf->Stop();

  // Short one-shot buffer with mid-buffer offset notify + DSBPN_OFFSETSTOP event.
  const DWORD shortFrames = 4800u;  // 100ms
  const DWORD shortBytes = shortFrames * wfx.nBlockAlign;
  DSBUFFERDESC notifyDesc{};
  notifyDesc.dwSize = sizeof(DSBUFFERDESC);
  notifyDesc.dwFlags = DSBCAPS_CTRLPOSITIONNOTIFY | DSBCAPS_GLOBALFOCUS;
  notifyDesc.dwBufferBytes = shortBytes;
  notifyDesc.lpwfxFormat = &wfx;

  LPDIRECTSOUNDBUFFER notifyBuf = nullptr;
  if (!check(SUCCEEDED(ds->CreateSoundBuffer(&notifyDesc, &notifyBuf, nullptr)) && notifyBuf != nullptr,
             "CreateSoundBuffer(notify) failed")) {
    return 1;
  }
  if (!check(SUCCEEDED(notifyBuf->Lock(0u, 0u, &p1, &n1, &p2, &n2, DSBLOCK_ENTIREBUFFER)),
             "Notify buffer Lock failed")) {
    return 1;
  }
  fillSineStereo16(static_cast<int16_t*>(p1), shortFrames, 660.0, kRate, 0.25);
  notifyBuf->Unlock(p1, n1, p2, n2);

  LPDIRECTSOUNDNOTIFY notifyItf = nullptr;
  if (!check(SUCCEEDED(notifyBuf->QueryInterface(IID_IDirectSoundNotify,
                                                 reinterpret_cast<void**>(&notifyItf))) &&
                 notifyItf != nullptr,
             "QI IDirectSoundNotify failed")) {
    return 1;
  }
  HANDLE evMid = CreateEventW(nullptr, FALSE, FALSE, nullptr);
  HANDLE evStop = CreateEventW(nullptr, FALSE, FALSE, nullptr);
  DSBPOSITIONNOTIFY posNotifies[2] = {
      {shortBytes / 2u, evMid},
      {static_cast<DWORD>(DSBPN_OFFSETSTOP), evStop},
  };
  if (!check(SUCCEEDED(notifyItf->SetNotificationPositions(2u, posNotifies)),
             "SetNotificationPositions failed")) {
    return 1;
  }
  if (!check(SUCCEEDED(notifyBuf->Play(0u, 0u, 0u)), "Notify buffer Play failed")) {
    return 1;
  }
  const DWORD wMid = WaitForSingleObject(evMid, 2000u);
  const DWORD wStop = WaitForSingleObject(evStop, 2000u);
  if (!check(wMid == WAIT_OBJECT_0 && wStop == WAIT_OBJECT_0,
             "IDirectSoundNotify events did not fire within timeout")) {
    return 1;
  }
  CloseHandle(evMid);
  CloseHandle(evStop);

  // DirectSoundCapture8 loopback/silence smoke.
  LPDIRECTSOUNDCAPTURE8 dsc = nullptr;
  if (!check(SUCCEEDED(DirectSoundCaptureCreate8(nullptr, &dsc, nullptr)) && dsc != nullptr,
             "DirectSoundCaptureCreate8 failed")) {
    return 1;
  }
  DSCBUFFERDESC capDesc{};
  capDesc.dwSize = sizeof(DSCBUFFERDESC);
  capDesc.dwBufferBytes = kRate * 4u / 4u;
  capDesc.lpwfxFormat = &wfx;
  LPDIRECTSOUNDCAPTUREBUFFER capBuf = nullptr;
  if (!check(SUCCEEDED(dsc->CreateCaptureBuffer(&capDesc, &capBuf, nullptr)) && capBuf != nullptr,
             "CreateCaptureBuffer failed")) {
    return 1;
  }
  if (!check(SUCCEEDED(capBuf->Start(DSCBSTART_LOOPING)), "Capture Start failed")) {
    return 1;
  }
  Sleep(50);
  DWORD capPos = 0u;
  DWORD readPos = 0u;
  DWORD capSt = 0u;
  if (!check(SUCCEEDED(capBuf->GetStatus(&capSt)) && (capSt & DSCBSTATUS_CAPTURING) != 0u &&
                 SUCCEEDED(capBuf->GetCurrentPosition(&capPos, &readPos)) && readPos > 0u,
             "Capture GetCurrentPosition did not advance")) {
    return 1;
  }
  if (!check(SUCCEEDED(capBuf->Lock(0u, 1024u, &p1, &n1, &p2, &n2, 0u)) && p1 != nullptr &&
                 n1 == 1024u && SUCCEEDED(capBuf->Unlock(p1, n1, p2, n2)) &&
                 SUCCEEDED(capBuf->Stop()),
             "Capture Lock/Unlock/Stop failed")) {
    return 1;
  }

  capBuf->Release();
  dsc->Release();
  notifyItf->Release();
  notifyBuf->Release();
  dupBuf->Release();
  ksBuf->Release();
  buf3d->Release();
  sec3dBuf->Release();
  secBuf->Release();
  ksListener->Release();
  listener->Release();
  primBuf->Release();
  ds->Release();

  std::printf(
      "[dsound-probe] PASS playDevs=%d capDevs=%d play0=%lu playLast=%lu writeLast=%lu "
      "capReadPos=%lu unixCallsDelta=%llu\n",
      playDevs, capDevs, static_cast<unsigned long>(play0), static_cast<unsigned long>(playLast),
      static_cast<unsigned long>(writeLast), static_cast<unsigned long>(readPos),
      static_cast<unsigned long long>(callsAfter - callsBefore));
  return 0;
}
