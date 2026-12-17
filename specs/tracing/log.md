---
type: "Spec Log"
title: "Tracing & Observability Log"
description: "Accepted architectural decisions for dxca tracing."
tags: [specs, tracing, log]
---

# Tracing & Observability Log

Append accepted decisions only. Newest at the bottom. See [gap](gap.md) for active gaps.

## [2026-12-14] decision | Split RT trace ring from non-RT JSON/Perfetto drain at TU boundary

- Context: Emitting trace events from the `AUHAL` IOProc cannot use heap allocation, mutexes, or `snprintf`, while Perfetto/JSON formatting requires string buffers and file I/O.
- Decision: Isolate `RtTraceRing` (`tryPush`/`tryPop`) into `rt_trace_ring.cpp` (`dxca_trace_rt`, `-fno-exceptions -fno-rtti`, audited via `audit_rt_symbols.py`) and keep formatting/Perfetto SDK hooks in non-RT `trace_drain.cpp`.
- Consequences: Guarantees compile-time and link-time RT safety on the trace producer while allowing Perfetto-compatible trace export during live debugging.
