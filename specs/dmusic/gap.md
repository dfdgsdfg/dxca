---
type: "Spec Gap"
title: "DirectMusic Frontend Gaps"
description: "Active implementation and evidence gaps for DirectMusic PE DLLs and DLS offload."
tags: [specs, dmusic, gap]
---

# DirectMusic Frontend Gaps

Active divergences against [requirements](requirements.md) and [spec](spec.md).

| Gap | Requirements | Status | Missing work / evidence |
|---|---|---|---|
| Commercial DirectMusic game qualification | `R-DMUS-1.1`–`3.2` | partial | 8 COM DLLs, `dxca-dmusic-core-spec`, and Wine `harness-dmusic-x86` (`WAVE`+SMF+`DMSG`+`DLS`, `rt_underruns=0`, `1.040s` WAV `peak=0.2603`, AUHAL `p99=28.54us`) verified; wild DX8/DX9 game runs pending. |
