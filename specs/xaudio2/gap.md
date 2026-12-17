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
| Wild game XAudio2 titles | `R-XA2-3.2` | partial | `xaudio2_0..9.dll`, `xapofx1_0..1_5.dll`, `x3daudio1_0..1_7.dll`, XAPOFX DSP, Source/Submix/Master custom `IXAPO::Process`, ADPCM, and MF `CWMAudioDecoder` `xWMA` + fallback verified (`dxca-xaudio2-core-spec`, `xaudio2_probe_x86`); commercial wild-game traces pending. |
