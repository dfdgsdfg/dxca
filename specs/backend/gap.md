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
| CoreAudio `AUHAL` & hot-switch | `R-BACK-1.1`–`1.3` | not started | `AUHAL` unit initialization, device enumeration, and hot-switch listener missing. |
| RT isolation & epoch GC | `R-BACK-2.1`–`2.2` | not started | Lock-free snapshot swap, `completedRenderEpoch` retirement, and RT audits missing. |
| Unified `renderBlock()` DSP | `R-BACK-3.1`–`3.5` | not started | Format converter, cubic/sinc resampler, 3D/Doppler, EFX/EAX reverb, and limiter missing. |
| CoreAudio capture & silent mode | `R-BACK-4.1`–`4.2` | not started | `AUHAL` input stream, `SharedCaptureRing`, and silent capture fallback missing. |
