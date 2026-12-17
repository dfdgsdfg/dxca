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
| `DXCA_METRICS` counter schema | `R-BENCH-2.1`–`2.2` | partial | Atomic counters (`bridge_unix_calls`, `ring_packets_sent`, `doorbell_wakes`, `cursor_atomic_polls`, `rt_underruns`, `epoch_reclaimed_slabs`, `control_ring_stalls`, `control_ring_coalesced`) verified in `openal_probe_x86.exe` & CoP; dedicated steady-state poll regression assertion pending. |
| CoP `snd_targets=32` ABBA run | `R-BENCH-3.1` | partial | Matched `dxca st4 -> st32` (`FEX_DISKCACHE=0`: `92.25 -> 89.59 FPS`) beats `OpenAL Soft st32` (`FEX_DISKCACHE=1`: `88.57 FPS`, `p99 32.01 -> 28.63 ms`, `max 225.33 -> 159.33 ms`) + 178.7 s WAV verified; `FEX_DISKCACHE=1` ABBA & `snd_efx on` pending. |
