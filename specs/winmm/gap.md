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
| Wild `waveOut`, MIDI Out/In commercial titles & physical controller | `R-WINMM-1.1`–`3.2` | partial | `harness-midi-winmm-x86` (`wave_p99=2635.5us`, `midi_p99=370.9us`, `rt_underruns=0`) & `harness-midi-in-x86` (`CoreMIDI` `"dxca CoreMIDI In"`, `short=16`, `sysex=2`) pass; physical MIDI hardware & wild titles pending. |
