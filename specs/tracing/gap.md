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
| Optional Perfetto `.pftrace` subproject | `R-TRACE-2.1` | partial | `RtTraceRing`, JSON/Perfetto drain (`dxca-trace-sink-spec`), PE `QueryPerformanceCounter`/Mach clock brackets (`R-TRACE-2.2`), Windows PE `-Ddxca_perfetto=true` build guard, and gitignored artifact retention (`R-TRACE-3.1`) verified; optional host Perfetto C++ SDK subproject (`.pftrace` binary output) pending. |
