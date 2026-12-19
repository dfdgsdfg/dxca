---
type: "Spec Requirements"
title: "Tracing & Observability Requirements"
description: "Hard-RT bounded trace ring, non-RT Chrome/Perfetto export, clock correlation, and private Unix Perfetto boundary contracts."
tags: [specs, tracing, requirements]
---

# Tracing & Observability Requirements

Defines zero-allocation audio timeline tracing for `dxca`.

## 1. Hard-RT Bounded Event Ring

**R-TRACE-1.1** Audio-thread tracing (`dxca::tracing::RtTraceRing::tryPush`) MUST be fixed-capacity, wait-free, and hard-RT safe (`R-ARCH-3.1`), dropping newest overflow events atomically via `droppedCount()` rather than blocking or allocating.

**R-TRACE-1.2** Trace serialization (`drainToChromeTraceJson` or Perfetto SDK emission) MUST run strictly on non-RT threads or offline test drains.

## 2. Private Unix Perfetto Boundary & Clocks

**R-TRACE-2.1** Optional Perfetto SDK linkage (`-Ddxca_perfetto=true`) MUST remain private to the Unix host provider (`winedxca.so` / native tests) and MUST fail configuration if requested on Windows PE cross-builds.

**R-TRACE-2.2** Host `AUHAL` timestamps (`mach_continuous_time` / nanoseconds) and PE timestamps (`QueryPerformanceCounter`) MUST correlate through explicit clock-snapshot brackets when cross-boundary timelines are joined.

## 3. Artifact Retention

**R-TRACE-3.1** Captured trace files and temporary WAV taps MUST stay under gitignored `traces/` or `experiments/output/` and never be committed to source trees.

## 4. Live Status Snapshot & External Monitor

**R-TRACE-4.1** When `DXCA_STATUS_ENABLE != 0` (default `1`), `AudioSession` MUST publish a fixed-size 256-byte versioned seqlock POD snapshot (`DxcaLiveStatusSnapshot`, `include/dxca/live_status.h`) from its non-RT control thread into `<DXCA_STATUS_DIR>/dxca-status-<pid>-<inst>.bin` (default `/tmp`, at most once every 100 ms plus lifecycle transitions) and unlink the file on shutdown, adding zero allocations, locks, or syscalls to the `AUHAL` IOProc.

**R-TRACE-4.2** A standalone native macOS monitor (`dxca-mon`) MUST inspect active `dxca-status-*.bin` files outside Wine, filter stale PIDs via `kill(pid, 0)`, and render a compact live TUI (`--once`, `--json`, `--dir`, `--interval-ms`) without hooking graphics swapchains (`d3d9`/Metal/DXVK).

## 5. Formal Obligations (`F-TRACE-*`)

**F-TRACE-1.1** *(Traces to `R-TRACE-1.1`, `R-TRACE-1.2`)* `RtTraceRing` monotone SPSC ring (`kCapacity = 4096`) MUST keep slot indices within `[0, cap)`, preserve `read <= write` and `write - read <= cap`, and account every full-ring drop without blocking (`DxcaCore.RtRings`, differentially checked against live `dxca::tracing::RtTraceRing`). *Exclusions:* Chrome/Perfetto JSON file I/O latency and host `mach_continuous_time` clock drift.
