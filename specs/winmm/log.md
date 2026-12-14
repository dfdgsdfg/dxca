---
type: "Spec Log"
title: "WinMM Audio & MIDI Log"
description: "Accepted architectural decisions for WinMM waveOut and MIDI support."
tags: [specs, winmm, log]
---

# WinMM Audio & MIDI Log

Append accepted decisions only. Newest at the bottom. See [gap](gap.md) for active gaps.

## [2026-12-14] decision | Avoid replacing full winmm.dll and offload MIDI via macOS DLSSynth

- Context: `winmm.dll` mixes audio (`waveOut`/`midiOut`) with critical non-audio game timing (`timeGetTime`, `timeBeginPeriod`), joystick, and MCI APIs; replacing the entire DLL risks widespread timer regressions.
- Decision: Never ship a custom `winmm.dll`; route `waveOut` automatically through Phase 3 `mmdevapi.dll` (WASAPI) and support `midiOut` via an isolated macOS `kAudioUnitSubType_DLSSynth` driver hook in Phase 4.
- Consequences: Keeps Wine's timer and MCI logic untouched while delivering zero-setup General MIDI playback and WASAPI audio improvements to legacy titles.
