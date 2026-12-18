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

## Binaural HRIR Pipeline & `DXHR` v2 Contract (`R-BACK-3.7`, `R-BACK-3.9`–`3.11`)

```mermaid
flowchart LR
    SOFA["AES69 .sofa Dataset"] --> Prep["scripts/tools/sofa_to_dxhr.py (Offline DF-EQ + Min-Phase + ITD Split)"]
    Prep --> DXHR["DXHR v2 Binary (<= 4 MiB)"]
    DXHR --> ColdLoad["AudioSession Cold Loader"]
    ColdLoad --> EpochSwap["Atomic Pointer Swap + completedRenderEpoch Retirement"]
    EpochSwap --> RtConv["MixerRt NEON FIR (32/64-tap) + Fractional ITD + Chunk Crossfade"]
```

### `DXHR` v2 Binary Layout

All fields are little-endian. Loaders distinguish legacy `DXHR` v1 from `DXHR` v2 by checking offset `4`: values in `[8000..192000]` denote v1 (`sampleRate` at offset `4`), whereas magic version `0x00020000 | flags` (or explicit `version == 2` tag with `[8..12]` holding `sampleRate`) denotes `DXHR` v2:

| Offset | Field | Type | Description |
|---|---|---|---|
| `0` | `magic` | `char[4]` | `"DXHR"` |
| `4` | `version` | `uint16_t` | Format version (`2`) |
| `6` | `flags` | `uint16_t` | Bit `0`: diffuse-field EQ applied; Bit `1`: fractional ITD enabled |
| `8` | `sampleRate` | `uint32_t` | Sample rate in Hz (`8000..192000`) |
| `12` | `azBins` | `uint32_t` | Uniform azimuth slices across `[-180°, +180°)` (up to `72`) |
| `16` | `elBins` | `uint32_t` | Elevation breakpoints (up to `13`, covering `-90°..+90°`) |
| `20` | `taps` | `uint32_t` | Minimum-phase FIR tap count (`32` or `64`) |
| `24` | `elAnglesDeg` | `float[elBins]` | Strictly increasing elevation angles in degrees |
| `24 + 4*elBins` | `entries` | `Entry[azBins * elBins]` | Each entry: `float delayL`, `float delayR` (samples), `float left[taps]`, `float right[taps]` |

### Trade-offs: Offline `sofa_to_dxhr.py` Preprocessing vs. In-Process `libmysofa`

- **Pros:** Keeps `winedxca.so` zero-dependency (`audit_winedxca_install_names.py` stays clean across `arm64`/`x86_64`), guarantees bilinear spatial interpolation never smears raw linear phase into comb-filtering artifacts (because minimum-phase + ITD decomposition runs offline), and allows complex diffuse-field EQ / spherical grid resampling in Python/NumPy without putting any HDF5 parser near game processes.
- **Cons:** Custom `.sofa` files require a one-step offline conversion via `scripts/tools/sofa_to_dxhr.py` before pointing `DXCA_HRTF_SOFA_PATH` at the resulting `.dxhr`.
- **Why this won:** Audio processes load HRIR tables deterministically at <1 ms overhead and remain completely isolated from HDF5/zlib attack surfaces and ABI drift.

## Verification

| Requirement | Verification Target |
|---|---|
| `R-BACK-1.1`–`1.3` | CoreAudio `AUHAL` integration smoke test + device hot-switch simulation |
| `R-BACK-2.1`–`2.2` | RT allocation/lock symbol audit + TLA+ epoch-waterline model (`specs/verification/`) |
| `R-BACK-3.1`–`3.5` | Offline `renderBlock()` unit suite (sine SNR, pitch sweep, 3D pan, Doppler, EFX reverb tail, underrun fade) |
| `R-BACK-3.6`–`3.8` | Head-tracking quaternion rotation + `DHTR` v1 IPC tests, KEMAR/SOFA front/back HRIR phase/ILD verification, and pre-mix `tts_gain_db` / `midi_gain_db` scaling tests |
| `R-BACK-3.9`–`3.11` | `DXHR` v1/v2 loader compatibility & bounds checks, `sofa_to_dxhr.py` minimum-phase/ITD round-trip tests, dynamic HRIR crossfade glitch-free sweep, and `dxca-fuzz-bench` 128-voice NEON KEMAR latency gate |
| `R-BACK-4.1`–`4.3` | `SharedCaptureRing` ring-wrap unit tests, `DXCA_CAPTURE=silence` fallback, and `VoiceProcessingIO` init/fallback probe |
