---
type: "Spec Gap"
title: "WinMM Audio & MIDI Gaps"
description: "Active implementation and evidence gaps for winmm waveOut delegation and native DLSSynth MIDI (Phase 4)."
tags: [specs, winmm, gap]
---

# WinMM Audio & MIDI Gaps

Active divergences against [requirements](requirements.md) and [spec](spec.md).

| Gap | Requirements | Status | Missing work / evidence |
|---|---|---|---|
| `waveOut` over `dxca` WASAPI | `R-WINMM-1.1`–`1.3` | not started | Blocked on Phase 3 `mmdevapi.dll` WASAPI implementation and `waveOut` smoke run. |
| Native `DLSSynth` MIDI bridge | `R-WINMM-2.1`–`2.3` | not started | Wine MIDI driver hook, `kAudioUnitSubType_DLSSynth` graph, and SoundFont loader missing. |
