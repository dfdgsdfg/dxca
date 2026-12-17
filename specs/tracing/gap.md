---
type: "Spec Gap"
title: "Tracing & Observability Gaps"
description: "Active implementation and evidence gaps for dxca tracing."
tags: [specs, tracing, gap]
---

# Tracing & Observability Gaps

Active divergences against [requirements](requirements.md) and [spec](spec.md).

| Gap | Requirements | Status | Missing work / evidence |
|---|---|---|---|
| RT trace ring & JSON drain | `R-TRACE-1.1`–`1.2` | partial | `RtTraceRing` and Chrome JSON drain pass native tests; live `AUHAL` spans missing. |
| Perfetto SDK & clock brackets | `R-TRACE-2.1`–`3.1` | not started | Optional Perfetto SDK subproject and PE QPC / Mach clock brackets missing. |
