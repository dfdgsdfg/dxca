---
type: "Spec Gap"
title: "Configuration Gaps"
description: "Active implementation and evidence gaps for dxca runtime configuration."
tags: [specs, configuration, gap]
---

# Configuration Gaps

Active divergences against [requirements](requirements.md) and [spec](spec.md).

| Gap | Requirements | Status | Missing work / evidence |
|---|---|---|---|
| `dxca.conf` & `DXCA_*` parser | `R-CFG-1.1`–`2.2` | not started | INI/profile parser, clamping validator, and `DxcaRuntimeConfig` POD header missing. |
| Non-RT diagnostics & WAV tap | `R-CFG-3.1` | not started | Non-RT logger sink and `DXCA_TAP_WAV_PATH` ring writer missing. |
