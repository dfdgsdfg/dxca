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
| CoP `FEX_DISKCACHE=1` startup parity | `R-BENCH-3.1` | partial | `dxca-bench`, `openal_efx_bench_x86`, SFIV 45s `dsound` A/B (`42.77s` WAV, AUHAL `p99=12.42us`), and CoP `snd_efx on` pass. CoP hit `Shader 'portal'` under `FEX_DISKCACHE=1` on both `OpenAL Soft` (`9.3s`) and `dxca` (`8.3s`) plus `2/2` `d:\app` runs, while `Z:` `FEX_DISKCACHE=0` passed it (AUHAL `p99=12.88us`); `FEX_DISKCACHE=1` full-scene parity remains open. |
| Wine workload harnesses & GUI SFIV full-scene | `R-BENCH-3.1` | partial | `dxca-fuzz-bench` (4 seeded property/fuzz latency lanes) and 7 Wine harnesses pass A/B (`rt_underruns=0`, AUHAL `p99=11.71–183.50us`); headless SFIV hit 140s `rc=124` (`dxmt9-wsi` `layer_acquisition=unavailable` before audio start), so GUI SFIV full-scene & wild titles remain. |
