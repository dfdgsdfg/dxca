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
| `xaudio2_7`/`2_9` & `x3daudio1_7` ABI | `R-XA2-1.1`–`1.2` | not started | COM vtables, exports, and `X3DAudioCalculate` math unimplemented. |
| Voice graph, queue & callbacks | `R-XA2-2.1`–`2.3` | not started | `SubmitSourceBuffer`, lock-free `GetState`, and `IXAudio2VoiceCallback` dispatcher missing. |
| Submix, reverb & ADPCM/xWMA | `R-XA2-3.1`–`3.2` | not started | Submix matrix lowering, XAPO reverb mapping, and ADPCM/xWMA decode missing. |
