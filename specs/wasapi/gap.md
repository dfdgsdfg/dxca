---
type: "Spec Gap"
title: "WASAPI Frontend Gaps"
description: "Active implementation and evidence gaps for mmdevapi.dll (Phase 3)."
tags: [specs, wasapi, gap]
---

# WASAPI Frontend Gaps

Active divergences against [requirements](requirements.md) and [spec](spec.md).

| Gap | Requirements | Status | Missing work / evidence |
|---|---|---|---|
| `mmdevapi.dll` COM & enumeration | `R-WASAPI-1.1`–`1.2` | not started | `IMMDeviceEnumerator`, `IAudioClient1–3`, and `ISimpleAudioVolume` unimplemented. |
| Ring buffer, rate convert & clock | `R-WASAPI-2.1`–`2.3` | not started | `GetBuffer`/`ReleaseBuffer` over `SharedPcmPool` and atomic `IAudioClock` missing. |
| Hot-switch & middleware sink | `R-WASAPI-3.1`–`3.2` | not started | Virtual endpoint hot-switch and Wine `winmm`/`FAudio` qualification missing. |
