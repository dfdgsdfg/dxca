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
| Physical hot-switch & optional HRTF | `R-BACK-1.2`, `R-BACK-3.3` | partial | `HALOutput`, hardware enumeration, CoreAudio property listeners, simulated hot-switch (`dxca-audio-session-spec`), and full stereo/3D/EFX DSP (`dxca-mixer-rt-spec`, `dxca-bench`) verified; physical Bluetooth/USB route switch and `Q-BACK-1` HRTF pending. |
| CoreAudio live input capture | `R-BACK-4.1`–`4.2` | partial | `SharedCaptureRing` drop-oldest overrun handling and silence fallback verified (`dxca-audio-session-spec`, `openal_probe_x86.exe`); live hardware mic under `DXCA_CAPTURE=auto` & TCC denial test pending. |
