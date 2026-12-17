---
type: "Spec Log"
title: "Benchmarks Log"
description: "Accepted architectural decisions for dxca benchmarks and performance gates."
tags: [specs, benchmarks, log]
---

# Benchmarks Log

Append accepted decisions only. Newest at the bottom. See [gap](gap.md) for active gaps.

## [2026-12-17] decision | Adopt Call of Pripyat snd_targets=4 vs 32 tail-latency and xctrace baseline on dxmt9 v0.2.1

- Context: Under `hadron-0.4.1` (ARM64 Wine + FEX) running `app-d3d9-stkcop-bench` (`day`, `high`, `1280x720`, `-max-threads 2 -nojit`, `snd_efx off`, `OpenAL Soft 1.1` over Wine `wasapi`) paired with `dxmt9 v0.2.1`, raising `snd_targets` from `4` (`10967` frames / `117.05 s`) to `32` (`10389` frames / `117.30 s`) lowered average FPS by `5.5%` (`93.69` to `88.57`) while degrading frame-time tails sharply: `1% Low` dropped `26.5%` (`25.04` to `18.40 FPS`), `0.1% Low` dropped `22.9%` (`10.07` to `7.76 FPS`), `p99` rose `23.20 -> 32.01 ms`, `p99.9` rose `61.27 -> 102.37 ms`, `max` rose `122.44 -> 225.33 ms`, and `>50ms` / `>100ms` hitches nearly doubled (`16 -> 30` and `6 -> 11`). A 20 s `xctrace Time Profiler` attach on `wine` (`30,662` running samples at `snd_targets=32`) captured `X-RAY Primary thread` (`64.2%`), worker thread `0x1cb1eda` (`19.2%`, including `3,060` `NtYieldExecution -> cthread_yield -> swtch_pri` spin-yield samples), `dxmt9::CommandQueue::runDirectWireEncodeLoop` (`6.4%`), `X-RAY Secondary thread` (`5.0%`), file I/O thread `0x1cb1e13` (`3.4%`), and Wine WASAPI/OpenAL threads (`0x1cb1f1c` `106` samples hitting `NtWaitForSingleObject`/`read` `wineserver` waits; `0x1cb1f20` `23` samples hitting `NtSetEvent`/`wine_server_call` + `NtDelayExecution` alongside `com.apple.audio.IOThread.client`).
- Decision: Lock `dxmt9 v0.2.1` + `hadron-0.4.1` `day` (`snd_targets=4` vs `snd_targets=32`) summarized by `scripts/perf/summarize_cop_audio_baseline.py` as the reference baseline for Phase 1 `dxca` qualification, prioritizing `1% Low`, `0.1% Low`, `p99.9`, and `>50ms`/`>100ms` hitch-count elimination alongside average FPS.
- Consequences: Phase 1 `dxca` must beat the `snd_targets=32` `OpenAL Soft + wasapi` tail latency and remove the PE-side `wineserver` / `NtSetEvent` period round-trips before final CoP qualification against `dxmt9`.
