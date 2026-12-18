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

## [2026-12-18] decision | Publish live audio status via mmap seqlock file and external dxca-mon CLI

- Context: Users want a live view of active audio APIs/voices, output device/Bluetooth status, HRTF/Night Mode/focus mute, and `AUHAL` underruns without interfering with `dxmt9`/DXVK/Metal HUDs or touching graphics present hooks.
- Decision: Have `AudioSession`'s non-RT control loop publish a 256-byte `DxcaLiveStatusSnapshot` via lock-free seqlock into `<DXCA_STATUS_DIR>/dxca-status-<pid>-<inst>.bin`, consumed out-of-process by a standalone dependency-free macOS C++ CLI/TUI `dxca-mon`.
- Consequences: Keeps `dxca` strictly scoped to audio, preserves zero RT overhead, works identically for headless/games/DAWs, and stays trivial to read from any future HUD or menu-bar frontend.
