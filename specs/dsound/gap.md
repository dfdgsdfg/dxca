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
| DirectSound wild-game qualification | `R-DS-1.2`, `R-DS-2.1`–`2.4`, `R-DS-3.1`–`3.3` | partial | 7/7 `tests/conformance/dsound`, `harness-dsound-fx-x86` (`wall=4.134s` vs `8.207s`, `eax5=1`, `notifies=128`, `rt_underruns=0`, AUHAL `p99=110.25us`), and 45s SFIV `dxmt9` A/B pass; headless SFIV blocked on `dxmt9-wsi` (`rc=124`), GUI full-scene pending. |
| CoreAudio live capture mic | `R-DS-4.1`–`4.2` | partial | `IDirectSoundCapture8` + `DSCFX` AEC/NS (`GetFXStatus`/`GetObjectInPath` + circular `Lock`) verified under silence fallback; live `DXCA_CAPTURE=auto` mic remains. |
