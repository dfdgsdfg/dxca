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
| Wild `waveOut` game runs | `R-WINMM-1.1`–`1.3` | partial | `waveOut*` over `dxca` `mmdevapi.dll` verified via `wasapi_probe_x86`; wild legacy game runs pending. |
| Custom SoundFont & wild MIDI games | `R-WINMM-2.1`–`2.3` | partial | Isolated `DlsSynthMidi`, `dxcac_midi_command`, and `midi_probe_x86` wired; custom `.sf2` bank render check and wild MIDI game runs pending. |
