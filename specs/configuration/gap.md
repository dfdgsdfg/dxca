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
| Wild per-app `dxca.conf` tuning | `R-CFG-1.1`–`3.1` | partial | `config_parser.hpp`, `DXCA_*` precedence, clamping, log sink, and `dxca-config-parser-spec` implemented; per-game wild profiles under commercial benchmarks pending. |
