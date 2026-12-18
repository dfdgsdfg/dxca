---
type: "Spec"
title: "Backend Specification"
description: "CoreAudio AUHAL lifecycle, hot-switch state machine, lock-free snapshot/epoch design, and unified DSP renderBlock architecture."
tags: [specs, backend, spec]
---

# Backend Specification

## Overview

The Unix backend (`winedxca.so`) implements a unified audio IR (`Voice`, `Buffer`, `Bus`, `Effect`) rendered by a pure CPU DSP engine (`renderBlock()`) and output through CoreAudio `AUHAL`. See [requirements](requirements.md), [log](log.md), and [gap](gap.md).

## Building Blocks

```mermaid
flowchart LR
    IR["Unified Audio IR (Control Thread)"] --> Snap["Atomic RT Snapshot + Epoch Queue"]
    Snap --> Mix["renderBlock(): Decode + Resample + 3D/Doppler + Filter"]
    Mix --> Dry["Dry Master Bus"]
    Mix --> Aux["EFX/EAX Auxiliary Reverb Bus"]
    Dry --> Lim["Soft Limiter / DC Guard"]
    Aux --> Lim
    Lim --> HAL["CoreAudio AUHAL IOProc"]
```

## Runtime Behavior

### AUHAL Device Lifecycle & Hot-Switch Recovery

```mermaid
stateDiagram-v2
    [*] --> Uninitialized
    Uninitialized --> Running : AudioUnitInitialize + AudioOutputUnitStart
    Running --> Reconfiguring : DefaultOutputDevice / NominalRate changed
    Reconfiguring --> Running : Rebind AUHAL + update resampler ratio
    Running --> Draining : Device removed / no route (silent timer fallback)
    Draining --> Running : Route restored
    Running --> Stopped : Teardown / DLL_PROCESS_DETACH
    Draining --> Stopped : Teardown
    Stopped --> [*]
```

When macOS switches the default output device (e.g., built-in speakers to AirPods), the CoreAudio property listener posts a non-RT notification to the Unix control thread. The control thread stops the old `AUHAL` unit, binds the new `AudioDeviceID` and host sample rate, recalculates voice resampling ratios without discarding active PCM buffers or cursors, and restarts output. If all routes temporarily vanish, a low-rate fallback clock advances playback cursors silently so games polling `GetCurrentPosition` do not deadlock.

## Constraints & Solution Strategy

1. **Pure `renderBlock()` Entry Point (`R-BACK-3.1`–`3.5`):** `AUHAL`'s `AURenderCallback` simply translates `AudioBufferList*` pointers into a `MixOutputSpan` and invokes `DspMixer::renderBlock(...)`, updating `SharedCursorTable` atomics immediately afterward. Unit tests invoke the exact same `DspMixer::renderBlock(...)` deterministically.
2. **Epoch-Waterline Reclamation (`R-BACK-2.2`, `R-BACK-3.7`):** Whenever the control thread removes a `Buffer` slab, updates an external HRIR table, or retires a `Voice` snapshot, it tags the retirement item with `retiredEpoch = publishedStateEpoch`. The `AUHAL` IOProc increments `completedRenderEpoch` at the end of every callback. Reclamation frees items only once `retiredEpoch < completedRenderEpoch`.
3. **Non-RT Head Tracking & Opt-In `VoiceProcessingIO` (`R-BACK-3.6`, `R-BACK-4.3`):** An isolated Objective-C++ helper wraps built-in `CMHeadphoneMotionManager` (`on`/`auto`) and an optional `AF_UNIX SOCK_DGRAM` `DHTR` v1 receiver thread (`ipc`, with `scripts/tools/dxca_headtrack_bridge.py` for OpenTrack UDP / CLI injection), writing lock-free atomic quaternions read once per render block by `DspMixer::renderBlock()`. Capture units instantiate `kAudioUnitSubType_VoiceProcessingIO` when `capture_voice_processing=1` (falling back cleanly to `HALOutput`), and pre-mix buses apply independent `tts_gain_db` / `midi_gain_db` scaling (`R-BACK-3.8`).

## Verification

| Requirement | Verification Target |
|---|---|
| `R-BACK-1.1`–`1.3` | CoreAudio `AUHAL` integration smoke test + device hot-switch simulation |
| `R-BACK-2.1`–`2.2` | RT allocation/lock symbol audit + TLA+ epoch-waterline model (`specs/verification/`) |
| `R-BACK-3.1`–`3.5` | Offline `renderBlock()` unit suite (sine SNR, pitch sweep, 3D pan, Doppler, EFX reverb tail, underrun fade) |
| `R-BACK-3.6`–`3.8` | Head-tracking quaternion rotation + `DHTR` v1 IPC tests, KEMAR/SOFA front/back HRIR phase/ILD verification, and pre-mix `tts_gain_db` / `midi_gain_db` scaling tests |
| `R-BACK-4.1`–`4.3` | `SharedCaptureRing` ring-wrap unit tests, `DXCA_CAPTURE=silence` fallback, and `VoiceProcessingIO` init/fallback probe |
