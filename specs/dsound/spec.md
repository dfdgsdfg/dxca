---
type: "Spec"
title: "DirectSound Frontend Specification"
description: "COM ownership, circular buffer Lock/Unlock over SharedPcmPool, lock-free cursor tracking, and DS3D/EAX lowering."
tags: [specs, dsound, spec]
---

# DirectSound Frontend Specification

## Overview

`dsound.dll` implements DirectSound 8 (`IDirectSound8`, `IDirectSoundBuffer8`, DS3D, `IDirectSoundNotify`, and EAX 1.0–5.0 `IKsPropertySet`) on PE and lowers voices/buffers into the unified Unix audio IR via `winedxca.dll`. See [requirements](requirements.md), [log](log.md), and [gap](gap.md).

## Runtime Behavior

### Circular Buffer `Lock` / `Unlock` & Cursor Advance

```mermaid
sequenceDiagram
    participant App as Game / Middleware (PE)
    participant DS as dsound.dll (PE)
    participant Pool as SharedPcmPool
    participant Cursor as SharedCursorTable
    participant RT as AUHAL IOProc

    App->>DS: GetCurrentPosition(&playCur, &writeCur)
    DS->>Cursor: Atomic load {playByteOffset, writeSafeByteOffset} (0 syscalls)
    DS-->>App: S_OK (playCur, writeCur)
    App->>DS: Lock(writeCur, bytes, &p1, &n1, &p2, &n2, 0)
    DS->>Pool: Map circular slice (wrap-around into p1/p2)
    App->>Pool: Write PCM bytes directly into p1 (+ p2 if wrapped)
    App->>DS: Unlock(p1, n1, p2, n2)
    DS->>DS: Atomic release fence (ensure PCM visible to Unix RT)
    RT->>Pool: Read PCM at playByteOffset during renderBlock()
    RT->>Cursor: Advance playByteOffset, writeSafeByteOffset, notifyEpoch
```

### Notification Event Signaling (`IDirectSoundNotify`)

Because the `AUHAL` IOProc MUST NOT invoke Win32 or Wine kernel primitives (`SetEvent`), it only updates `playByteOffset` and bumps a notification generation/epoch atomic in `SharedCursorTable` (or signals a non-blocking pipe/mach wake to the Unix control thread). A dedicated PE/Unix helper event waiter signals the registered Win32 `HANDLE` events off the RT thread whenever a registered offset crossing occurs.

## Mapping to Unified DSP IR

| DirectSound Concept | Unified Unix IR Target |
|---|---|
| Primary buffer (`DSBCAPS_PRIMARYBUFFER`) | Master bus gain/format policy (mixer renders in float32 internally) |
| Secondary buffer (`IDirectSoundBuffer8`) | `Buffer` slab in `SharedPcmPool` + `Voice` instance |
| `DuplicateSoundBuffer` | Shared `Buffer` slab handle (`refCount++`) + distinct `Voice` ID |
| `SetVolume` (mB `-10000..0`) / `SetPan` (`-10000..10000`) | Linear amplitude conversion (`10^(mB/2000)`) + balance/pan |
| `SetFrequency` | Voice sample-rate override (`resamplerRatio = freq / hostRate`) |
| `DS3D_DEFERRED` + `CommitDeferredSettings` | Double-buffered PE 3D batch committed as one `SharedControlRing` delta |
| `IKsPropertySet` (`EAX 1..5`) | Mapped onto `AuxiliaryEffectSlot` EFX/EAX reverb parameters |
| Capture buffer (`IDirectSoundCaptureBuffer8`) | `SharedCaptureRing` circular consumer + `AUHAL` input / silence fallback |

## Trade-offs / Pros & Cons

#### Approach: `SharedCursorTable` Atomics vs. `mmdevapi` Timer Polling

- **Pros:** `GetCurrentPosition` executes in nanoseconds on PE with zero `wine_unix_call` or wineserver RPC latency, eliminating cursor jitter in middleware (Miles, FMOD, Bink) that polls `PlayCursor` every audio frame.
- **Cons:** Requires `IDirectSoundNotify` offset crossings to be dispatched via a non-RT notification helper rather than inside `GetCurrentPosition` alone.
- **Why this won:** High-frequency `GetCurrentPosition` polling is a primary source of Wine audio micro-stutter under Rosetta 2 and FEX.

## Verification

| Requirement | Verification Target |
|---|---|
| `R-DS-1.1`–`1.2` | Wine `dlls/dsound/tests/*` PE conformance harness (`MANIFEST.toml`, behavioral oracle) |
| `R-DS-2.1`–`2.4` | Circular wrap-around & `DuplicateSoundBuffer` unit tests + TLA+ cursor monotonicity model |
| `R-DS-3.1`–`3.3` | Deferred 3D batch tests, notify offset-crossing tests, offline EAX reverb `renderBlock()` tests |
| `R-DS-4.1`–`4.2` | `IDirectSoundCaptureBuffer8` circular `Lock`/cursor, `DSCBSTART_LOOPING`, and silent fallback tests |
