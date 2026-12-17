---
type: "Spec Gap"
title: "OpenAL Frontend Gaps"
description: "Active implementation and evidence gaps for openal32.dll."
tags: [specs, openal, gap]
---

# OpenAL Frontend Gaps

Active divergences against [requirements](requirements.md) and [spec](spec.md).

| Gap | Requirements | Status | Missing work / evidence |
|---|---|---|---|
| OpenAL 1.1 PE exports | `R-OAL-1.1`–`1.3` | partial | 70 `openal32.dll` `al*`/`alc*` `cdecl` exports + `?pLog` built & verified (`openal_probe_x86.exe`, CoP); `ALC_EXT_THREAD_LOCAL_CONTEXT` and full `alGetProcAddress` coverage pending. |
| Streaming queue & cursor poll | `R-OAL-2.1`–`2.3` | partial | FIFO queue, 16 MiB `SharedPcmPool`, sync fallback, and atomic `SharedCursorTable` polling verified (`openal_probe_x86.exe`, CoP: `290,238` polls); active-buffer mutation `AL_INVALID_OPERATION` guard pending. |
| `ALC_EXT_EFX` & extensions | `R-OAL-3.1`–`3.2` | partial | `ALC_ENUMERATION_EXT`, `ALC_ENUMERATE_ALL_EXT`, `AL_EXT_FLOAT32` implemented (`alIsExtensionPresent` reports core only); EFX effect/filter objects and remaining extensions pending. |
| CoP `snd_targets=32` lane | `R-OAL-4.1` | partial | CoP `day` `st32` (`snd_efx off`, `FEX_DISKCACHE=0`) passes with continuous 178.7 s stereo WAV audio (`0` clips, `0` underruns) & `89.59 FPS`; `snd_efx on` EFX path pending. |
| `alcCapture*` capture device | `R-OAL-5.1`–`5.2` | not started | OpenAL capture device lifecycle, format conversion, and `SharedCaptureRing` reader missing. |
