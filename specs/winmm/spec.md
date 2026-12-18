---
type: "Spec"
title: "WinMM Audio & MIDI Specification"
description: "Architecture for delegating winmm waveOut to WASAPI and offloading midiOut to macOS AudioToolbox kAudioUnitSubType_DLSSynth."
tags: [specs, winmm, spec]
---

# WinMM Audio & MIDI Specification

## Overview

Older DX5–DX7 titles rely on `winmm.dll` (`waveOut*` and `midiOut*`). Rather than replacing `winmm.dll` (which owns multimedia timers, joysticks, and MCI), `dxca` lets `waveOut` flow through `specs/wasapi/` and isolates optional `midiOut` synthesis onto macOS's built-in `kAudioUnitSubType_DLSSynth` `AudioUnit` in Phase 4. See [requirements](requirements.md), [log](log.md), and [gap](gap.md).

## Context & Boundaries

```mermaid
flowchart LR
    Game["Legacy Game (winmm)"] --> Wave["waveOut* (Wine winmm.dll)"]
    Game --> Midi["midiOut* (Wine winmm / MIDI drv)"]
    Wave --> WASAPI["dxca mmdevapi.dll (Phase 3)"]
    WASAPI --> Mix["winedxca.so AUHAL Mixer"]
    Midi --> MBridge["winedxca MIDI Cmd Ring (Phase 4)"]
    MBridge --> DLS["AudioToolbox DLSSynth (Port 0)"]
    MBridge --> CMOut["CoreMIDI Output Destinations (Ports 1..N)"]
    DLS --> Out["CoreAudio Output Unit"]
    CMOut --> Ext["External Synths (Munt MT-32 / USB MIDI)"]
```

## API Routing Matrix

| `winmm` Surface | Owner | Execution Path |
|---|---|---|
| `waveOut*` (`waveOutOpen`, `waveOutWrite`, `waveOutGetPosition`, ...) | Wine `winmm.dll` -> `dxca` Phase 3 | Delegated to `dxca` `mmdevapi.dll` (`SharedPcmPool` + `AUHAL`) |
| `midiOut*` (`midiOutOpen`, `midiOutShortMsg`, `midiOutLongMsg`, ...) | `dxca` Phase 4 `mmdevapi::modMessage` | Port 0: isolated `DLSSynth`; Ports `1..N`: `CoreMIDI` destinations (`DXCA_MIDI_ACT_OUT_*`) |
| `midiIn*` (`midiInOpen`, `midiInStart`, `midiInAddBuffer`, ...) | `dxca` `mmdevapi::midMessage` | `DXCA_OP_MIDI_COMMAND` (`DXCA_MIDI_ACT_IN_*`) -> `CoreMIDI.framework` + bounded 1024-event FIFO |
| `timeGetTime`, `timeBeginPeriod`, `joy*`, MCI | Wine `winmm.dll` (untouched) | Never intercepted or replaced by `dxca` |

## Trade-offs / Pros & Cons

#### Approach: `waveOut` via WASAPI + Isolated `DLSSynth` MIDI vs. Full `winmm.dll` Replacement

- **Pros:** Zero risk of breaking `timeGetTime` frame pacing or joystick/MCI compatibility; zero-config General MIDI playback on macOS using built-in `DLSSynth`; keeps MIDI synth completely outside the `OpenAL`/`dsound` RT mixer IOProc.
- **Cons:** Requires hooking Wine's MIDI driver (`winecoreaudio.drv` MIDI path or `winmm` MIDI drv) rather than a single standalone app-local DLL drop.
- **Why this won:** Replacing `winmm.dll` wholesale creates severe compatibility regressions in game timers (`timeBeginPeriod`) while adding zero audio benefit over routing `waveOut` through `mmdevapi`.

## Verification

| Requirement | Verification Target |
|---|---|
| `R-WINMM-1.1`–`1.3` | Boundary verification that `dxca` builds no `winmm.dll`; `waveOut` `WOM_DONE`/`MMTIME` plays via Phase 3 WASAPI |
| `R-WINMM-2.1`–`2.3` | Offline `DLSSynth` MIDI-to-PCM smoke test + `DXCA_SOUNDFONT_PATH` load test + `harness-midi-winmm-x86` |
| `R-WINMM-3.1`–`3.2` | `dxca-coremidi-in-spec` (`CoreMidiInput` short/SysEx/fallback tests) + Wine `harness-midi-in-x86` |
| `R-WINMM-4.1`–`4.3` | `dxca-coremidi-out-spec` and `dxca-coremidi-in-spec` (`encodeShortMsgBytes`, SysEx, reset, `CoreMIDI` destinations, `"dxca Virtual Out"`/`"dxca Virtual In"` loopback) |
