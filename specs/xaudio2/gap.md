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
| Wild game XAudio2 titles | `R-XA2-3.2` | partial | `xaudio2_0..9`, `xapofx`, `x3daudio`, custom `IXAPO`, `xWMA`, and `harness-xaudio2-scene-x86` (`wall=3.900s` vs `10.797s`, 32 voices, 33 XAPO calls, `rt_underruns=0`, AUHAL `p99=183.50us`) pass; commercial wild titles pending. |
