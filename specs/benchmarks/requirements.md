---
type: "Spec Requirements"
title: "Benchmarks Requirements"
description: "DSP callback CPU budget, zero-syscall polling budget, and Call of Pripyat A/B performance qualification contracts."
tags: [specs, benchmarks, requirements]
---

# Benchmarks Requirements

Defines performance measurement and regression gates for `dxca`.

## 1. Native DSP Callback Budget

**R-BENCH-1.1** `dxca-bench` MUST measure wall-clock execution time of `DspMixer::renderBlock()` across 32, 64, and 128 simultaneous spatialized + EFX-reverb voices at `48 kHz / 256 frames` (`5.33 ms` callback budget), asserting mean CPU consumption stays below `10%` of the real-time period (`< 0.53 ms`) on Apple Silicon native `arm64` with zero underruns.

## 2. Bridge Op-Count Budget

**R-BENCH-2.1** When `DXCA_METRICS=1`, `dxca` MUST export counters for `bridge_unix_calls`, `ring_packets_sent`, `doorbell_wakes`, `cursor_atomic_polls`, `rt_underruns`, and `epoch_reclaimed_slabs`.

**R-BENCH-2.2** Steady-state polling (`GetCurrentPosition`, `alGetSourcei`) MUST maintain `0` `wine_unix_call` invocations per poll (`cursor_atomic_polls` > 0 with `bridge_unix_calls` constant).

## 3. Wild Workload A/B Qualification

**R-BENCH-3.1** Phase 1 end-to-end qualification MUST compare *S.T.A.L.K.E.R.: Call of Pripyat* (`app-d3d9-stkcop-bench`, `snd_targets=32`, `snd_efx on`, `-max-threads 2`) using `dxca` `openal32.dll` against legacy Creative `OpenAL32.dll` and PE OpenAL Soft in ABBA order, recording Min/Avg FPS, `xctrace` audio-thread CPU%, and zero audio dropouts.
