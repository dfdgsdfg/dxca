---
type: "Spec Gap"
title: "Benchmarks Gaps"
description: "Active implementation and evidence gaps for dxca benchmarks and regression gates."
tags: [specs, benchmarks, gap]
---

# Benchmarks Gaps

Active divergences against [requirements](requirements.md) and [spec](spec.md).

| Gap | Requirements | Status | Missing work / evidence |
|---|---|---|---|
| `dxca-bench` DSP microbench | `R-BENCH-1.1` | not started | `dxca-bench` target measuring 32/64/128-voice CPU budget missing. |
| `DXCA_METRICS` counter schema | `R-BENCH-2.1`–`2.2` | not started | Atomic bridge/RT counters and zero-syscall poll assertion missing. |
| CoP `snd_targets=32` ABBA run | `R-BENCH-3.1` | partial | Baseline `snd_targets=4` vs `32` + `xctrace` captured (`dxmt9 v0.2.1` + `hadron-0.4.1`); `dxca` Phase 1 comparison run pending. |
