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
| CoP `FEX_DISKCACHE=1` & `snd_efx on` ABBA | `R-BENCH-3.1` | partial | `dxca-bench` (`128` EFX voices `286,506 ns` = `5.37%` < `10%` gate) & zero-syscall poll checks pass; `FEX_DISKCACHE=1` `Shader 'portal'` root cause and `snd_efx on` ABBA report pending. |
