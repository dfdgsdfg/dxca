---
type: "Spec"
title: "Benchmarks Specification"
description: "Counter schema, ABBA benchmark protocol, and regression thresholds for dxca."
tags: [specs, benchmarks, spec]
---

# Benchmarks Specification

## Overview

`dxca` optimizes two distinct metrics: **real-time audio callback headroom** (preventing crackles/underruns) and **PE emulation offload** (removing Rosetta 2 / FEX CPU and lock contention from game threads). See [requirements](requirements.md), [log](log.md), and [gap](gap.md).

## Counter Schema (`DXCA_METRICS=1`)

| Counter | Owner | Target / Gate |
|---|---|---|
| `render_block_ns_p99` | Unix DSP / `dxca-bench` | `< 533,000 ns` (`10%` of `5.33 ms` period) at 128 voices |
| `rt_underruns` | `AUHAL` IOProc | `0` across sustained playback |
| `cursor_atomic_polls` | PE `SharedCursorTable` reader | Scales linearly with app polling |
| `bridge_unix_calls` | `winedxca.dll` | `0` growth during steady-state cursor polling |
| `doorbell_wakes` | `winedxca.dll` | Triggered only on idle->active ring transitions |
| `control_ring_stalls` | `winedxca.dll` | `0` during steady-state playback under `DXCA_ASYNC_SUBMIT=1` |
| `control_ring_coalesced` | `winedxca.dll` | Informational count of coalesced idempotent parameter updates |

## ABBA Wild Qualification Protocol

All wild benchmarks (`app-d3d9-stkcop-bench`) MUST hold renderer, preset, resolution, `-max-threads`, and `snd_targets=32` fixed, run in ABBA order (`baseline -> dxca -> dxca -> baseline`) with graphics backend held constant, and record staged binary hashes alongside `xctrace` Time Profiler audio CPU attribution.

## Verification

| Requirement | Verification Target |
|---|---|
| `R-BENCH-1.1` | `dxca-bench` (`32`/`64`/`128` voice matrix) and `dxca-fuzz-bench` + `dxca-fuzz-bench-gate` (seeded property/fuzz timing across DSP/EFX, session ring, codecs, CoreMIDI/WASAPI) |
| `R-BENCH-2.1`–`2.2` | Zero-syscall cursor poll counter assertion test |
| `R-BENCH-3.1` | CoP `snd_targets=32` ABBA benchmark report vs Creative & PE OpenAL Soft |
