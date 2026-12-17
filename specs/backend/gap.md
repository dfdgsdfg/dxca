---
type: "Spec Gap"
title: "Backend Gaps"
description: "Active implementation and evidence gaps for CoreAudio AUHAL and the unified DSP backend."
tags: [specs, backend, gap]
---

# Backend Gaps

Active divergences against [requirements](requirements.md) and [spec](spec.md).

| Gap | Requirements | Status | Missing work / evidence |
|---|---|---|---|
| CoreAudio `AUHAL` & hot-switch | `R-BACK-1.1`–`1.3` | partial | `AuhalOutput` (`kAudioUnitSubType_DefaultOutput` Float32 stereo) verified in `openal_probe_x86.exe` & CoP; default-device hot-switch listener and hardware enumeration pending. |
| RT isolation & epoch GC | `R-BACK-2.1`–`2.2` | partial | `dxca_dsp_rt` passes `dxca-rt-symbols-audit` and `dxca-mixer-rt-spec`; `completedRenderEpoch` slab reaping verified (`8,665` slabs in CoP, `0` underruns); RCU filter snapshot pending. |
| Unified `renderBlock()` DSP | `R-BACK-3.1`–`3.5` | partial | PCM8/16/F32->F32 decode, linear resampler, OpenAL Inverse Distance Clamped + stereo pan, and limiter verified (`dxca-mixer-rt-spec`); sinc/cubic, EFX reverb, cones, Doppler, mcformat pending. |
| CoreAudio capture & silent mode | `R-BACK-4.1`–`4.2` | partial | Software fallback clock verified in `dxca-audio-session-spec`; CoreAudio input `AUHAL` stream and `SharedCaptureRing` silent/TCC fallback pending. |
