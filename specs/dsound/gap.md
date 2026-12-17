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
| DirectSound wild-game qualification | `R-DS-1.2`, `R-DS-2.1`–`2.4`, `R-DS-3.1`–`3.3` | partial | 7/7 `tests/conformance/dsound` suites, `dsound_probe_x86`, and 45s `app-dsound-sfiv-bench` `dxmt9` A/B (`cpu=46.98s` vs Wine `47.08s`, `42.77s` WAV `-24.57 dBFS`, AUHAL `p99=12.42us`, `0` over-budget) pass; full-scene exit metrics and EAX 3–5 remain. |
| CoreAudio live capture mic | `R-DS-4.1`–`4.2` | partial | `IDirectSoundCapture8` (`capture_surface` + `DSCBSTART_LOOPING` + circular `Lock`) verified under silence fallback; live `DXCA_CAPTURE=auto` mic remains. |
