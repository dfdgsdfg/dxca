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
| OpenAL 1.1 PE exports | `R-OAL-1.1`–`1.3` | not started | `openal32.dll` `al*`/`alc*` entry points, TLS context, and error latching missing. |
| Streaming queue & cursor poll | `R-OAL-2.1`–`2.3` | not started | FIFO queue, `SharedPcmPool` upload, and atomic `SharedCursorTable` reads missing. |
| `ALC_EXT_EFX` & extensions | `R-OAL-3.1`–`3.2` | not started | EFX effect/filter objects and float32/mcformat extension support missing. |
| CoP `snd_targets=32` lane | `R-OAL-4.1` | not started | 31 `xrSound.dll` IAT imports (incl. `?pLog@@3P6AXPAD@ZA`) audited; runtime CoP lane unbuilt. |
| `alcCapture*` capture device | `R-OAL-5.1`–`5.2` | not started | OpenAL capture device lifecycle, format conversion, and `SharedCaptureRing` reader missing. |
