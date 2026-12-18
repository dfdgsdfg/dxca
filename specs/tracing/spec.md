---
type: "Spec"
title: "Tracing & Observability Specification"
description: "Architecture of RtTraceRing, non-RT Chrome/Perfetto JSON drain, PE QPC / Mach clock brackets, and opt-in Perfetto boundary."
tags: [specs, tracing, spec]
---

# Tracing & Observability Specification

## Overview

`dxca` separates hard-RT event capture (`src/dxca/tracing/rt_trace_ring.cpp`) from non-RT serialization (`src/dxca/tracing/trace_drain.cpp`) and live status publication (`include/dxca/live_status.h`, `src/tools/dxca_mon.cpp`) so `AUHAL` IOProc timings and active mixer state can be inspected without violating RT constraints or hooking graphics APIs. See [requirements](requirements.md), [log](log.md), and [gap](gap.md).

## Runtime Behavior

```mermaid
flowchart LR
    RT["AUHAL IOProc / Control Ring"] -- "RtTraceRing::tryPush (wait-free, 32B POD)" --> Ring["Bounded 256-slot SPSC Ring"]
    RT -- "relaxed/release atomic counters" --> Ctl["AudioSession Non-RT Control Loop"]
    Ring -- "non-RT drain thread" --> Drain["drainToChromeTraceJson / Perfetto SDK"]
    Ctl -- "seqlock mmap (100ms)" --> Shm["/tmp/dxca-status-<pid>-<inst>.bin"]
    Shm -- "read-only mmap + kill(pid,0)" --> Mon["dxca-mon (CLI / TUI / --json)"]
    Drain --> File["traces/*.json / *.pftrace"]
```

## Verification

| Requirement | Verification Target |
|---|---|
| `R-TRACE-1.1`–`1.2` | `dxca-trace-sink-spec` (`ScopedRtScope` zero-alloc check + `dxca_trace_rt` symbol audit) |
| `R-TRACE-2.1`–`2.2` | Meson PE Perfetto guard + clock correlation checks (planned) |
| `R-TRACE-3.1` | `.gitignore` check on `traces/` |
| `R-TRACE-4.1`–`4.2` | `dxca-live-status-spec` & `dxca-audio-session-spec` (seqlock POD size, `dxca-mon --once`/`--json`, stale PID filter, shutdown unlink) |
