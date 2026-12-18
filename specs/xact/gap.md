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
| Commercial XNA / XACT game qualification | `R-XACT-1.1`–`3.2` | partial | 19 clean-room COM DLLs (`xactengine2_0`–`3_7`), XWB/XSB/XGS parsers, ADPCM, category stealing, `MixerRt` lowering, and `dxca-xact-core-spec` verified; wild XNA/XACT titles pending. |
