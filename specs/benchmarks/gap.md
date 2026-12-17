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
| CoP `FEX_DISKCACHE=1` startup parity | `R-BENCH-3.1` | partial | `dxca-bench`, zero-syscall polls, `openal_efx_bench_x86` (`3.1x–3.6x` CPU reduction), and CoP `snd_efx on` (`eax[2] efx[yes]`, `0` underruns/stalls) pass; CoP `Shader 'portal'` startup sensitivity under `FEX_DISKCACHE=1` when `OpenAL32.dll` changes remains to be isolated. |
