---
type: "Spec Gap"
title: "Tests Gaps"
description: "Active implementation and evidence gaps for dxca testing."
tags: [specs, tests, gap]
---

# Tests Gaps

Active divergences against [requirements](requirements.md) and [spec](spec.md).

| Gap | Requirements | Status | Missing work / evidence |
|---|---|---|---|
| Wine `dsound` conformance oracle | `R-TEST-2.1`–`2.2` | partial | PE `openal_probe_x86`, `openal_efx_bench_x86`, and CoP `OpenAL32` qualification pass; Wine `dsound` `MANIFEST.toml` conformance harness awaits Phase 2 `dsound.dll`. |
| DS3D/EAX wild app & live mic qualification | `R-TEST-3.1`–`3.2` | partial | CoP `snd_targets=32` `snd_efx on` (`eax[2] efx[yes]`, `0` underruns/stalls) passes; live `DXCA_CAPTURE=auto` mic and Phase 2 `dsound.dll` wild apps remain. |
