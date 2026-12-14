---
type: "Spec"
title: "WASAPI Frontend Specification"
description: "Design of mmdevapi.dll shared-mode event-driven ring over SharedPcmPool, lock-free IAudioClock, and CoreAudio hot-switch recovery."
tags: [specs, wasapi, spec]
---

# WASAPI Frontend Specification

## Overview

`mmdevapi.dll` (Phase 3) exposes Windows WASAPI (`IMMDeviceEnumerator`, `IAudioClient`, `IAudioRenderClient`, `IAudioCaptureClient`, `IAudioClock`) over `winedxca.dll` and `winedxca.so`. It unifies modern middleware (`FMOD`, `Wwise`, `FAudio`, `SDL2`) and Wine's `winmm` `waveOut` path onto the same `AUHAL` mixer and hot-switch state machine used by `OpenAL32` and `DirectSound`. See [requirements](requirements.md), [log](log.md), and [gap](gap.md).

## Runtime Behavior

```mermaid
sequenceDiagram
    participant App as App / FAudio / winmm (PE)
    participant WA as mmdevapi.dll (PE)
    participant Pool as SharedPcmPool
    participant Cursor as SharedCursorTable
    participant RT as AUHAL IOProc

    App->>WA: GetCurrentPadding(&padding)
    WA->>Cursor: Atomic load {playByteOffset, writeSafeByteOffset} (0 syscalls)
    App->>WA: GetBuffer(frames, &ptr)
    WA->>Pool: Return contiguous/wrapped ring slice
    App->>Pool: Write float32/PCM frames
    App->>WA: ReleaseBuffer(frames, flags)
    WA->>WA: Advance PE producer cursor (release fence)
    RT->>Pool: Mix frames during renderBlock()
    RT->>Cursor: Publish playByteOffset & periodWakeEpoch
    Note over WA,RT: Non-RT helper signals EVENTCALLBACK HANDLE when buffer space opens
```

## Constraints & Boundary Notes

1. **Opt-In Wine Driver Boundary:** Because Wine's own `mmdevapi.dll` coordinates with `winecoreaudio.drv` and `winmm`, `dxca`'s `mmdevapi.dll` is deployed as an opt-in Phase 3 override once `winedxca.so` device enumeration and hot-switch recovery are qualified.
2. **Sample-Rate Resilience (`R-WASAPI-2.1`):** `winedxca.so` converts any client `WAVEFORMATEX` / `WAVEFORMATEXTENSIBLE` mix format internally via `renderBlock()`, eliminating crackling caused by fixed-rate assumptions on macOS CoreAudio devices.

## Verification

| Requirement | Verification Target |
|---|---|
| `R-WASAPI-1.1`–`1.2` | COM enumeration & `IAudioClient` capability unit tests |
| `R-WASAPI-2.1`–`2.3` | Event-driven ring stress, rate-conversion SNR test, zero-syscall `GetPosition` counter |
| `R-WASAPI-3.1`–`3.2` | Simulated CoreAudio hot-switch test + Wine `winmm`/`FAudio` integration check |
