---
type: "Spec Requirements"
title: "Backend Requirements"
description: "CoreAudio AUHAL lifecycle, dynamic device hot-switch, hard-RT IOProc, epoch reclamation, and unified DSP pipeline contracts."
tags: [specs, backend, requirements]
---

# Backend Requirements

Defines contracts for `winedxca.so`'s CoreAudio `AUHAL` driver, unified audio IR, and DSP pipeline.

## 1. CoreAudio `AUHAL` & Dynamic Device Recovery

**R-BACK-1.1** Audio output MUST bind to macOS CoreAudio via `AudioComponentInstance` (`kAudioUnitSubType_HALOutput`) using float32 non-interleaved or interleaved canonical host PCM without Objective-C wrapper layers in the render path.

**R-BACK-1.2** `winedxca.so` MUST monitor `kAudioHardwarePropertyDefaultOutputDevice` and active device sample-rate/stream-format changes. On default-device switch (e.g., speakers <-> AirPods/USB DAC), the backend MUST transition output cleanly without crashing, leaking audio threads, or permanently silencing active voices.

**R-BACK-1.3** Device enumeration MUST return stable host device identifiers and names sufficient for both OpenAL `ALC_ENUMERATE_ALL_EXT` and `DirectSoundEnumerateA/W`.

## 2. Hard Real-Time IOProc & Epoch Reclamation

**R-BACK-2.1** The CoreAudio render callback MUST execute in bounded time with zero heap allocations/frees, zero blocking locks, zero Objective-C messaging, zero syscalls, and zero PE-thread waits.

**R-BACK-2.2** Control-thread updates to active voice lists, 3D listener state, and effect parameters MUST publish atomically (double-buffered/RCU-style snapshot or wait-free parameter ring) and retire old descriptors strictly behind `completedRenderEpoch`.

## 3. Unified DSP Pipeline

**R-BACK-3.1** The pure `renderBlock()` DSP engine MUST convert input PCM formats (`uint8`, `int16`, `int24`, `int32`, `float32`, mono/stereo/multichannel up to 7.1) into internal float32 mix buffers cleanly without clipping or NaN propagation.

**R-BACK-3.2** Voice playback MUST support continuous pitch/sample-rate conversion (`linear`, `cubic`, and `sinc` selectable via `DXCA_RESAMPLER`), maintaining fractional sample phase across block boundaries without clicks.

**R-BACK-3.3** 3D spatialization MUST implement distance attenuation (`Inverse`, `InverseClamped`, `Linear`, `LinearClamped`, `Exponent`, `ExponentClamped`, `None`), directional sound cones, Doppler pitch shift, stereo equal-power panning, and optional binaural HRTF (`TBD(Q-BACK-1)`).

**R-BACK-3.4** Auxiliary send buses MUST implement clean-room stereo algorithmic reverb covering `ALC_EXT_EFX` (`AL_EFFECT_REVERB` / `AL_EFFECT_EAXREVERB`) and DirectSound `EAX 1.0–5.0` presets/parameters, plus per-voice dry/wet low-pass/band-pass/high-pass biquad filters when `DXCA_EAX=1`.

**R-BACK-3.5** Master output summing MUST pass through a soft limiter / DC-block guard and smoothly zero-fade voices on buffer underrun or stop transitions to prevent pops.

## 4. CoreAudio Input / Capture Stream

**R-BACK-4.1** When audio capture is active (`DXCA_CAPTURE=auto`), `winedxca.so` MUST open an `AUHAL` input stream (`kAudioUnitScope_Input`) and write captured PCM frames into a lock-free Unix->PE `SharedCaptureRing` under the same hard-RT IOProc rules (`R-BACK-2.1`).

**R-BACK-4.2** When `DXCA_CAPTURE=silence` (default) or when macOS microphone TCC permission is denied or no capture hardware exists, capture devices MUST still initialize and enumerate cleanly while producing deterministic zero-filled silence frames without crashing or hanging callers.

## Open Questions

- **Q-BACK-1 (`DXCA_HRTF` table format):** Should optional binaural HRTF coefficients load from an out-of-tree SOFA dataset or embed a compact LGPL-2.1-or-later-licensed KEMAR impulse table? Blocks `R-BACK-3.3` HRTF path (`DXCA_HRTF=1`). *Resolve when:* Phase 1 OpenAL stereo spatialization passes and HRTF design enters implementation.
