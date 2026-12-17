---
type: "Spec Gap"
title: "DirectSound Frontend Gaps"
description: "Active implementation and evidence gaps for dsound.dll."
tags: [specs, dsound, gap]
---

# DirectSound Frontend Gaps

Active divergences against [requirements](requirements.md) and [spec](spec.md).

| Gap | Requirements | Status | Missing work / evidence |
|---|---|---|---|
| DirectSound wild-game qualification | `R-DS-1.2`, `R-DS-2.1`–`2.4`, `R-DS-3.1`–`3.3` | partial | 7/7 `tests/conformance/dsound`, `dsdmo.dll`, `SetFX` (9 DMOs + custom third-party COM DMOs), `AcquireResources`/`GetObjectInPath`, EAX 1.0–5.0, and 45s `app-dsound-sfiv-bench` `dxmt9` A/B pass; full-scene exit metrics remain. |
| CoreAudio live capture mic | `R-DS-4.1`–`4.2` | partial | `IDirectSoundCapture8` + `DSCFX` AEC/NS (`GetFXStatus`/`GetObjectInPath` + circular `Lock`) verified under silence fallback; live `DXCA_CAPTURE=auto` mic remains. |
