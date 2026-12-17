---
type: "Spec Gap"
title: "XAudio2 Frontend Gaps"
description: "Active implementation and evidence gaps for xaudio2_7, xaudio2_9, and x3daudio1_7 (Phase 4)."
tags: [specs, xaudio2, gap]
---

# XAudio2 Frontend Gaps

Active divergences against [requirements](requirements.md) and [spec](spec.md).

| Gap | Requirements | Status | Missing work / evidence |
|---|---|---|---|
| Wild game XAudio2 & xWMA traces | `R-XA2-3.2` | partial | `xaudio2_7.dll`, `xaudio2_9.dll`, `x3daudio1_7.dll`, ADPCM decode, XAPO reverb/meter, FIFO callbacks, zero-syscall `GetState`, `dxca-xaudio2-core-spec`, and `xaudio2_probe_x86` implemented; real commercial game capture/xWMA coverage pending. |
