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
| DS3D/EAX wild app & live mic qualification | `R-TEST-2.2`, `R-TEST-3.1`–`3.2` | partial | `tests/conformance/dsound` (`7/7` Wine-oracle suites), `openal_probe_x86`, `openal_efx_bench_x86`, `dsound_probe_x86`, and CoP `snd_targets=32` `snd_efx on` pass; live `DXCA_CAPTURE=auto` mic and wild `dsound` titles (SFIV) remain. |
