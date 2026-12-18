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

**R-BACK-3.3** 3D spatialization MUST implement distance attenuation (`Inverse`, `InverseClamped`, `Linear`, `LinearClamped`, `Exponent`, `ExponentClamped`, `None`), directional sound cones, Doppler pitch shift, stereo equal-power panning, and optional binaural HRTF (`R-BACK-3.7`).

**R-BACK-3.4** Auxiliary send buses MUST implement clean-room stereo algorithmic reverb covering `ALC_EXT_EFX` (`AL_EFFECT_REVERB` / `AL_EFFECT_EAXREVERB`) and DirectSound `EAX 1.0–5.0` presets/parameters, plus per-voice dry/wet low-pass/band-pass/high-pass biquad filters when `DXCA_EAX=1`.

**R-BACK-3.5** Master output summing MUST pass through a soft limiter / DC-block guard and smoothly zero-fade voices on buffer underrun or stop transitions to prevent pops.

**R-BACK-3.6** Optional spatial head tracking (`head_tracking` / `DXCA_HEAD_TRACKING = 0 | 1 | auto | ipc`, default `0`) MUST acquire headphone motion orientation via built-in `CoreMotion` (`CMHeadphoneMotionManager`) on non-RT threads or receive external 24-byte `DHTR` v1 `AF_UNIX SOCK_DGRAM` quaternion datagrams (`head_tracking_socket` / `DXCA_HEAD_TRACKING_SOCKET`, default `/tmp/dxca-headtrack.sock`) and publish lock-free atomic orientation quaternions composed onto `MixerRt`'s 3D listener basis (recentering on route connect/change), with zero `CoreMotion`, socket I/O, or Objective-C calls inside the `AUHAL` IOProc.

**R-BACK-3.7** Binaural HRTF rendering (`DXCA_HRTF=1|auto`) MUST support selectable HRIR profiles via `hrtf_profile` / `DXCA_HRTF_PROFILE = fast | kemar | sofa` (default `fast`, preserving the low-cost ITD/head-shadow path) and optional `hrtf_sofa_path` / `DXCA_HRTF_SOFA_PATH`. `kemar` embeds a compact MIT/public-domain minimum-phase HRIR impulse table (azimuth and elevation interpolation for front/back and vertical localization); external tables load cold on the non-RT control thread and swap behind `completedRenderEpoch` with fixed-size RT convolution buffers and zero RT allocations.

**R-BACK-3.8** Independent pre-mix bus gain controls (`tts_gain_db` / `DXCA_TTS_GAIN_DB = -48.0..12.0`, default `0.0`, alongside `midi_gain_db`) MUST scale injected SAPI TTS voices relative to game PCM before master summing without introducing master-bus EQ or dynamic range post-processing.

## 4. CoreAudio Input / Capture Stream

**R-BACK-4.1** When audio capture is active (`DXCA_CAPTURE=auto`), `winedxca.so` MUST open an `AUHAL` input stream (`kAudioUnitScope_Input`) and write captured PCM frames into a lock-free Unix->PE `SharedCaptureRing` under the same hard-RT IOProc rules (`R-BACK-2.1`).

**R-BACK-4.2** When `DXCA_CAPTURE=silence` (default) or when macOS microphone TCC permission is denied or no capture hardware exists, capture devices MUST still initialize and enumerate cleanly while producing deterministic zero-filled silence frames without crashing or hanging callers.

**R-BACK-4.3** When `DXCA_CAPTURE=auto` and `capture_voice_processing` / `DXCA_CAPTURE_VOICE_PROCESSING = 1` (default `0`), `winedxca.so` MUST instantiate Apple's `kAudioUnitSubType_VoiceProcessingIO` for hardware acoustic echo cancellation (AEC), AGC, and noise suppression before pushing captured frames into `SharedCaptureRing`, automatically falling back to standard `HALOutput` input if unavailable or denied.
