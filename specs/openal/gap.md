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
| CoP `snd_targets=32` `snd_efx on` lane | `R-OAL-4.1` | partial | CoP `day` `st32` (`FEX_DISKCACHE=0`, `DXCA_EAX=1`) reports `efx[yes]`, `90.08 FPS`, `0` underruns/stalls (`openal_probe_x86.exe` verifies EFX, TLC, guard, capture, and zero-syscall polling); launcher `snd_efx on` EFX workload pending. |
