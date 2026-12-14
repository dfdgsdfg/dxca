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
| Offline PCM & ring stress suites | `R-TEST-1.1`–`1.2` | not started | Only `dxca-smoke` exists; DSP oracle and shared-ring stress tests missing. |
| PE OpenAL & Wine `dsound` oracle | `R-TEST-2.1`–`2.2` | not started | PE conformance runner and Wine `dsound` `MANIFEST.toml` missing. |
| Wild app qualification | `R-TEST-3.1`–`3.2` | not started | CoP `snd_targets=32` and DS3D/EAX wild audio capture verification missing. |
