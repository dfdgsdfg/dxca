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
| Hardware hot-switch validation | `R-WASAPI-3.1` | partial | Live macOS default-device hot-switch across active `IAudioClient` streams unverified under hardware output transitions. |
| Wild middleware qualification | `R-WASAPI-3.2` | partial | `mmdevapi.dll` + loopback + `IAudioEndpointVolume{,Ex}` + `IAudioMeterInformation` + `IAudioClockAdjustment` + `ISpatialAudioClient` + `winmm waveOut*` verified (`dxca-wasapi-core-spec`, `wasapi_probe_x86`); wild `FMOD`/`Wwise`/`FAudio` runs pending. |
