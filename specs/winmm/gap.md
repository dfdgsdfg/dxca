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
| Wild `waveOut` & MIDI commercial game runs | `R-WINMM-1.1`–`2.3` | partial | `waveOut*` over `dxca` `mmdevapi.dll` (`wasapi_probe_x86`), isolated `DlsSynthMidi`, SF2 fallback & cold `DXCA_SOUNDFONT_PATH`/`DXCA_MIDI_SYNTH` bridge wiring (`dxca-dlssynth-midi-spec`, `midi_probe_x86`) verified; commercial game runs pending. |
