---
type: "Spec Gap"
title: "OpenAL Frontend Gaps"
description: "Active implementation and evidence gaps for openal32.dll."
tags: [specs, openal, gap]
---

# OpenAL Frontend Gaps

Active divergences against [requirements](requirements.md) and [spec](spec.md).

| Gap | Requirements | Status | Missing work / evidence |
|---|---|---|---|

No active gaps: Phase 1 OpenAL 1.1, full `ALC_EXT_EFX` (13 effects), `AL_SOFT_{direct_channels,source_spatialize,source_resampler,loop_points,source_latency,block_alignment,MSADPCM}`, `AL_EXT_IMA4`, `ALC_SOFT_{HRTF,pause_device,loopback}`, `EAX2.0`, `alcCapture*`, `openal_probe_x86`, `openal_efx_bench_x86`, `harness-openal-ext-x86` (`wall=3.215s` vs `8.514s`, `efx=14`, `sec_off=0.963`, `rt_underruns=0`, AUHAL `p99=116.04us`), and CoP `snd_efx on` are verified.
