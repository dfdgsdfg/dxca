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
| Wild full-scene completion & live mic checks | `R-TEST-2.2`, `R-TEST-3.1`–`3.2` | partial | `tests/conformance/dsound` (`7/7`), `openal_probe_x86`, `openal_efx_bench_x86`, `dsound_probe_x86`, `wasapi_probe_x86`, `xaudio2_probe_x86`, `midi_probe_x86`, CoP `snd_efx on`, and 45s SFIV `dsound` + `dxmt9` A/B pass; SFIV full-scene exit metrics, wild WASAPI/XAudio2 titles, and live `DXCA_CAPTURE=auto` mic remain. |
