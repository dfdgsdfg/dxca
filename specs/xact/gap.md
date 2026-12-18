---
type: "Spec Gap"
title: "XACT Engine Frontend Gaps"
description: "Active implementation and evidence gaps for xactengine2_0..3_7.dll."
tags: [specs, xact, gap]
---

# XACT Engine Frontend Gaps

Active divergences against [requirements](requirements.md) and [spec](spec.md).

| Gap | Requirements | Status | Missing work / evidence |
|---|---|---|---|
| Commercial XNA / XACT game qualification | `R-XACT-1.1`–`3.2` | partial | 19 COM DLLs (`xactengine2_0`–`3_7`), `dxca-xact-core-spec`, and Wine `harness-xact-x86` (`WBND`/`SDBK`/`XGSF`, ADPCM, notifications, `rt_underruns=0`, `0.960s` WAV `peak=0.3018`, AUHAL `p99=13.71us`) verified; wild XNA/XACT titles pending. |
