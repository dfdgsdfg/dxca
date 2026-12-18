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
| Wild `waveOut`, MIDI Out/In & MT-32 external synths | `R-WINMM-1.1`–`4.3` | partial | `harness-midi-winmm-x86`, `harness-midi-in-x86`, `dxca-coremidi-in-spec`, and `dxca-coremidi-out-spec` (including `"dxca Virtual Out"`/`"dxca Virtual In"`) pass; physical MIDI/MT-32/Munt hardware & wild titles pending. |
