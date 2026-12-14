---
type: "Spec"
title: "Architecture Specification"
description: "arc42 + C4 system architecture for dxca's 4-binary Wine PE/Unix CoreAudio audio translation layer."
tags: [specs, architecture, spec]
---

# Architecture Specification

## Overview

**dxca** offloads Windows 3D audio (`OpenAL32.dll` and `dsound.dll`) from Wine's emulated PE environment directly to a native host macOS CoreAudio `AUHAL` mixer (`winedxca.so`) over lock-free shared memory. See [requirements](requirements.md), [log](log.md), and [gap](gap.md).

## Context & Boundaries

```mermaid
flowchart LR
    Game["Windows Game (x86 WoW64 / x86_64 / ARM64)"] --> OAL["openal32.dll (Phase 1)"]
    Game --> DS["dsound.dll (Phase 2)"]
    Game --> WA["mmdevapi.dll (Phase 3)"]
    Game --> XA["xaudio2_7/9 (Phase 4)"]
    OAL --> BR["winedxca.dll (PE Bridge)"]
    DS --> BR
    WA --> BR
    XA --> BR
    BR -- "wine_unix_call (cold/doorbell)" --> UX["winedxca.so (Unix x86_64 / arm64)"]
    OAL -. "ControlRing / PcmPool / CursorTable / CaptureRing" .-> UX
    DS -. "ControlRing / PcmPool / CursorTable / CaptureRing" .-> UX
    WA -. "ControlRing / PcmPool / CursorTable / CaptureRing" .-> UX
    XA -. "ControlRing / PcmPool / CursorTable" .-> UX
    UX --> CA["macOS CoreAudio (AUHAL / DLSSynth)"]
```

| Boundary | Owned By | Prohibited From |
|---|---|---|
| PE Frontends (`openal32.dll`, `dsound.dll`) | API state shadow, COM/error ABI, ring production, cursor polling | CoreAudio/ObjC calls, software audio mixing |
| PE Bridge (`winedxca.dll`) | `wine_unix_call` marshalling, ABI hash check, shared-memory mapping | Audio semantics, DSP math |
| Unix Control (`winedxca.so`) | Validation, IR allocation, pool management, epoch retirement, `AUHAL` lifecycle | Blocking RT callback, reading unvalidated PE pointers |
| CoreAudio IOProc (`winedxca.so`) | Deterministic `renderBlock()` mixing, cursor & epoch publication | Heap alloc/free, locks, ObjC, syscalls, PE waits |

## Constraints & Solution Strategy

1. **Minimize x86/FEX emulation cost (`R-ARCH-4.1`, `R-ARCH-4.2`):** Under Rosetta 2 and native ARM64 Wine + FEX, 32-bit DX9/OpenAL games run PE code under x86 translation. Moving all voice mixing, resampling, 3D math, and reverb into `winedxca.so` runs DSP natively on Apple Silicon (`arm64` NEON or host `x86_64`).
2. **Eliminate syscall jitter on cursor polls (`R-ARCH-2.2`):** Games poll `GetCurrentPosition` and `alGetSourcei` hundreds of times per second. Publishing cursor atomics in `SharedCursorTable` from the IOProc makes polling a single atomic load on PE.
3. **Preserve clean-room LGPL-2.1-or-later licensing (`R-ARCH-5.2`):** Writing a focused `AUHAL` + lock-free DSP mixer avoids external third-party audio engine dependencies while keeping sample-accurate control over `SharedCursorTable` semantics.

## Building Blocks

| Component | Path (Planned) | Responsibility |
|---|---|---|
| OpenAL PE Frontend | `src/openal/` | Phase 1: `al*`/`alc*` exports, `ALC_EXT_EFX`, buffer queue tracking, capture |
| DirectSound PE Frontend | `src/dsound/` | Phase 2: COM surfaces, circular `Lock`/`Unlock`, DS3D, EAX 1–5, capture |
| WASAPI PE Frontend | `src/wasapi/` | Phase 3: `mmdevapi.dll` shared-mode ring, rate convert, `IAudioClock`, capture |
| XAudio2 PE Frontend | `src/xaudio2/` | Phase 4: `xaudio2_7`/`2_9` & `x3daudio1_7` voice graph, callbacks, XAPO reverb |
| MIDI `DLSSynth` Adapter | `src/winmm_midi/` | Phase 4: Isolated `kAudioUnitSubType_DLSSynth` MIDI bridge (`waveOut` uses WASAPI) |
| Shared Bridge Pair | `src/winedxca/` | `dxcac_*` codegen client/server, `wine_unix_call` entry points, shared memory setup |
| Unified Audio IR & State | `src/dxca/ir/` | Host-side `Voice`, `Buffer`, `Bus`, `Effect`, lock-free snapshot swap, epoch retirement |
| Pure DSP Pipeline | `src/dxca/dsp/` | `renderBlock()`, PCM decode, cubic/sinc resampler, 3D/Doppler/HRTF, EFX reverb, limiter |
| CoreAudio `AUHAL` Output | `src/dxca/coreaudio/` | `AudioComponentInstance` lifecycle, device hot-switch listener, RT IOProc glue |

## Runtime Behavior

```mermaid
sequenceDiagram
    participant App as Game Thread (PE)
    participant Ring as SharedControlRing / PcmPool
    participant Cursor as SharedCursorTable
    participant Ctrl as Unix Control Thread
    participant RT as AUHAL RT IOProc

    App->>Ring: Write PCM into SharedPcmPool (zero-copy)
    App->>Ring: Push POD Play/Queue/3D packet + publish tail
    opt Ring was idle
        App->>Ctrl: wine_unix_call(doorbell)
    end
    Ctrl->>Ctrl: Validate packet bounds & update IR snapshot
    RT->>Cursor: Read active IR snapshot & PCM slabs (lock-free)
    RT->>RT: renderBlock() -> mix voices, 3D, EFX reverb
    RT->>Cursor: Publish playByteOffset, buffersProcessed, completedRenderEpoch
    App->>Cursor: Poll GetCurrentPosition / alGetSourcei (atomic load, 0 syscalls)
    Ctrl->>Ctrl: Reclaim slabs retired at epoch <= completedRenderEpoch
```

## Verification

| Requirement | Verification Target |
|---|---|
| `R-ARCH-1.1`–`1.4`, `R-ARCH-2.3` | Bridge ABI static assertions (`smoke_spec.cpp` -> `specs/bridge/`), PE boundary link/symbol audits |
| `R-ARCH-2.1`–`2.2` | Zero-syscall hot-poll counter assertions (`specs/benchmarks/`) and TLA+ ring/cursor models (`specs/verification/`) |
| `R-ARCH-3.1`–`3.3` | RT allocation guard + symbol audit + TLA+ epoch-reclamation model |
| `R-ARCH-4.1`–`4.2` | `i686` WoW64, `x86_64`, `arm64ec`, and `arm64` cross-build + Wine matrix checks |
| `R-ARCH-5.1`–`5.2` | Native deterministic `renderBlock()` PCM oracle tests + clean-room provenance checks |

## Trade-offs / Pros & Cons

#### Approach: Clean-Room CoreAudio `AUHAL` + Lock-Free Native Mixer

- **Pros:** LGPL-2.1-or-later-clean; zero ObjC/allocation risk on RT callback; sample-accurate DirectSound cursor & OpenAL buffer-queue publication into `SharedCursorTable`; single unified IR for both `OpenAL32` and `dsound`.
- **Cons:** Requires implementing and testing PCM resampling, 3D attenuation, and EFX/EAX reverb DSP in-house rather than inheriting an existing mixer.
- **Considered alternatives:** `AVAudioEngine` / `AUSpatialMixer` (rejected because high-level ObjC graph mutations stall on voice churn and obscure sample-accurate circular cursor tracking); linking LGPL OpenAL Soft inside `winedxca.so` (rejected to preserve clean-room LGPL-2.1-or-later licensing and direct RT cursor table integration).
- **Why this won:** Clean-room `AUHAL` + `renderBlock()` hits hard-RT safety, LGPL-2.1-or-later cleanliness, and sample-exact `dsound`/`OpenAL` cursor parity simultaneously.
