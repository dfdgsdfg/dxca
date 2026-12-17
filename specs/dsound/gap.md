---
type: "Spec Gap"
title: "DirectSound Frontend Gaps"
description: "Active implementation and evidence gaps for dsound.dll."
tags: [specs, dsound, gap]
---

# DirectSound Frontend Gaps

Active divergences against [requirements](requirements.md) and [spec](spec.md).

| Gap | Requirements | Status | Missing work / evidence |
|---|---|---|---|
| DirectSound 8 COM surface | `R-DS-1.1`–`1.2` | partial | `dsound.dll` COM (`IDirectSound8`, `IDirectSoundBuffer8`, cooperative levels, `GetDeviceID`, `DllGetClassObject`) implemented and verified via `dsound_probe_x86`; Wine `dlls/dsound/tests/*` oracle harness remains. |
| Circular `Lock` & `SharedCursorTable` | `R-DS-2.1`–`2.4` | partial | `dsound_math.hpp` (`dxca-dsound-core-spec`), `DXCA_CMD_BUFFER_PATCH`, zero-syscall `GetCurrentPosition`, `writeSafeByteOffset`, and `DuplicateSoundBuffer` verified; full Wine edge-matrix conformance remains. |
| DS3D, `Notify` & EAX | `R-DS-3.1`–`3.3` | partial | Deferred `IDirectSound3DListener`/`Buffer`, `IDirectSoundNotify` offset+stop watcher, and EAX 2.0 `IKsPropertySet` verified via `dsound_probe_x86`; EAX 3–5 properties and wild DS3D title A/B remain. |
| `DirectSoundCapture` 8 | `R-DS-4.1`–`4.2` | partial | `IDirectSoundCapture8` / `CaptureBuffer8` over `SharedCaptureRing` verified via `dsound_probe_x86` (`DSCBSTART_LOOPING` + circular `Lock`); live `DXCA_CAPTURE=auto` mic qualification remains. |
