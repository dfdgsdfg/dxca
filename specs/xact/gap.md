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
| XWB / XSB / XGS parsers & RPC evaluator | `R-XACT-2.1`–`2.2` | missing | Clean-room `WBND`/`SDBK`/`XGSF` binary readers, category stealing, and `dxca-xact-core-spec` not yet implemented. |
| Versioned `xactengine2_*`/`3_*` COM DLLs & `DoWork()` pump | `R-XACT-1.1`–`3.2` | missing | Version-parameterized COM servers, `MixerRt` cue lowering, and `harness-xact-x86` not yet implemented. |
| Commercial XNA / XACT game qualification | `R-XACT-1.1`–`3.2` | missing | Wild game testing across XACT2/XACT3 titles pending after DLL implementation. |
