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
| Physical Bluetooth/USB hardware checks | `R-BACK-1.2`, `R-BACK-3.3` | partial | `HALOutput`, hardware enumeration, CoreAudio listeners, multi-step hot-switch stress (`dxca-audio-session-spec`), optional RT head-shadow HRTF (`dxca-mixer-rt-spec`), and full stereo/3D/EFX DSP (`dxca-bench`) verified; physical Bluetooth/USB route switch test pending hardware-in-loop. |
| Physical mic TCC capture check | `R-BACK-4.1`–`4.2` | partial | `SharedCaptureRing` drop-oldest overrun handling, silence fallback, and `DXCA_CAPTURE_AUTO` safe initialization verified (`dxca-audio-session-spec`, `openal_probe_x86.exe`); live hardware mic capture with granted TCC permission pending interactive test. |
