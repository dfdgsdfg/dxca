---
type: "Spec Requirements"
title: "DirectSound Frontend Requirements"
description: "dsound.dll COM ABI, circular Lock/Unlock, PlayCursor/WriteCursor semantics, DS3D, IDirectSoundNotify, and EAX 1.0-5.0 contracts."
tags: [specs, dsound, requirements]
---

# DirectSound Frontend Requirements

Defines contracts for `dsound.dll` (PE) serving DirectSound 8 games and audio middleware (Phase 2).

## 1. COM Surface & Windows Behavioral Parity

**R-DS-1.1** `dsound.dll` MUST export `DirectSoundCreate`, `DirectSoundCreate8`, `DirectSoundEnumerateA/W`, `GetDeviceID`, `DllGetClassObject`, `DllCanUnloadNow`, and Phase 2b capture entry points (`DirectSoundCaptureCreate`, `DirectSoundCaptureCreate8`, `DirectSoundCaptureEnumerateA/W`).

**R-DS-1.2** `IDirectSound8`, `IDirectSoundBuffer8`, `IDirectSound3DListener`, `IDirectSound3DBuffer`, `IDirectSoundNotify`, and `IKsPropertySet` MUST match Windows COM refcounting, `QueryInterface`, cooperative-level (`DSSCL_NORMAL`, `DSSCL_PRIORITY`, `DSSCL_EXCLUSIVE`, `DSSCL_WRITEPRIMARY`), and `HRESULT` behavior as verified against Wine's `dlls/dsound/tests/*` behavioral oracle.

## 2. Circular Buffers, `Lock`/`Unlock` & Cursors

**R-DS-2.1** Secondary buffers MUST be backed by `SharedPcmPool` slabs and support split circular wrap-around views (`ppvAudioPtr1`, `pdwAudioBytes1`, `ppvAudioPtr2`, `pdwAudioBytes2`) in `IDirectSoundBuffer::Lock` / `Unlock` including `DSBLOCK_FROMWRITECURSOR` and `DSBLOCK_ENTIREBUFFER`.

**R-DS-2.2** `IDirectSoundBuffer::GetCurrentPosition` MUST read `SharedCursorTable` atomics without `wine_unix_call` round-trips and maintain monotonic circular cursor guarantees: `playCursor` MUST advance monotonically modulo buffer size while playing, and `writeSafeOffset` MUST stay ahead of `playCursor` by at least the configured RT safety lead (`<= periodFrames`).

**R-DS-2.3** `IDirectSound::DuplicateSoundBuffer` MUST share the underlying immutable/ring PCM slab between duplicate buffers while maintaining independent per-instance playback state, volume, pan, frequency, and 3D parameters.

**R-DS-2.4** One-shot buffers MUST transition out of `DSBSTATUS_PLAYING` cleanly at end-of-buffer and reset `playCursor` to `0` on `Stop` + restart semantics expected by Windows DirectSound.

## 3. DirectSound3D, Notifications & EAX

**R-DS-3.1** `IDirectSound3DListener` and `IDirectSound3DBuffer` MUST support both `DS3D_IMMEDIATE` and `DS3D_DEFERRED` staging applied atomically upon `CommitDeferredSettings()`.

**R-DS-3.2** `IDirectSoundNotify::SetNotificationPositions` MUST signal Windows `HANDLE` events (including `DSBPN_OFFSETSTOP`) when playback crosses registered byte offsets or stops, without blocking the `AUHAL` IOProc.

**R-DS-3.3** `IKsPropertySet` MUST translate EAX 1.0–5.0 (`DSPROPSETID_EAX*`, `DSPROPSETID_EAXBUFFER*`) listener/source reverb properties onto the shared Unix EFX reverb bus when `DXCA_EAX=1`.

## 4. DirectSoundCapture (Phase 2b)

**R-DS-4.1** `dsound.dll` MUST implement `DirectSoundCaptureCreate`, `DirectSoundCaptureCreate8`, `DirectSoundCaptureEnumerateA/W`, `IDirectSoundCapture8`, and `IDirectSoundCaptureBuffer8` (`Start`, `Stop`, `Lock`, `Unlock`, `GetCurrentPosition`, `IDirectSoundNotify`) backed by `SharedCaptureRing` with silent fallback per `R-BACK-4.2`.

**R-DS-4.2** `IDirectSoundCapture8::GetCaps`/`CreateCaptureBuffer` (`DSCBUFFERDESC`, `DSCBCAPS_WAVEMAPPED`) and `IDirectSoundCaptureBuffer8` MUST support `DSCBSTART_LOOPING` and one-shot capture, `GetFormat`/`GetStatus` (`DSCBSTATUS_CAPTURING`/`DSCBSTATUS_LOOPING`), split circular `Lock`/`Unlock` views, monotonic `GetCurrentPosition(&capturePos, &readPos)` where `capturePos` leads `readPos` via `SharedCaptureRing` atomics, and `IDirectSoundNotify` offset events.

## 5. Formal Obligations (`F-DS-*`)

**F-DS-1.1** *(Traces to `R-DS-2.1`, `R-DS-2.2`, `R-DS-3.2`)* DirectSound two-segment circular `Lock`/`Unlock` slicing (`computeCircularLockSlices`), modulo notification crossing (`circularOffsetCrossed`), and play-vs-lock overlap exclusion MUST preserve segment conservation, disjointness, `[0, bufferBytes)` bounds, and monotonic play progression (`DxcaCore.CircularCursor`, `AudioCircularCursor.tla`, 9/9 tri-oracle replay), while DirectSound Voice/Buffer/SetFX/EAX 4.0–5.0 effect IDs MUST stay within their disjoint `id_space.h` slices (`DxcaCore.IdSpace`). *Exclusions:* DirectSound COM refcount wrappers and Win32 event wait latency.

**F-DS-2.1** *(Traces to `R-DS-3.3`)* DirectSound EAX 1.0–5.0 listener/source lowering (`lowerEaxReverbIr`, `lowerEax10ReverbIr`, `selectActiveEaxSourceMb`) and DirectSound SetFX DMO lowering (`lowerDsfxEchoIr`, `dsfxChorusPhaseDeg`, `lowerDsfxGargleIr`, `sanitizeModIr`, `sanitizeDistortionIr`, `sanitizeCompressorIr`) MUST satisfy monotonic millibel attenuation (`mbToGainMilli`), zero-gain muting at `lRoom <= -10000 mB` and EAX 1.0 generic environment (`env = 0`), active EAX version exclusivity, and identical EAX 2.0 reverb lowering parity with `openal32.dll` (`DxcaCore.EfxSchema`, `DxcaCore.EaxLowering`). *Exclusions:* room-specific FDN impulse coloration beyond bounded stability and RMS monotonicity oracles.
