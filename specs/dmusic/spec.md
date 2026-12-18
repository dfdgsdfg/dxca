---
type: "Spec"
title: "DirectMusic Frontend Specification"
description: "Clean-room DirectMusic 8 COM architecture offloading MIDI/DLS segments to macOS DLSSynth and wave segments to MixerRt."
tags: [specs, dmusic, spec]
---

# DirectMusic Frontend Specification

## Overview

Late-1990s and early-2000s DirectX 7–9 PC titles (such as *Deus Ex*, *System Shock 2*, and *No One Lives Forever*) use **DirectMusic** (`dmusic.dll`, `dmime.dll`, `dmloader.dll`, `dmsynth.dll`) for interactive music scores, segment transitions, `.dls` instrument banks, and DirectSound audio paths. Instead of emulating software synthesis inside PE code, `dxca` routes MIDI/DLS streams to macOS native `DLSSynth` and audio paths/wave segments to `SharedPcmPool` + `MixerRt`. See [requirements](requirements.md), [log](log.md), and [gap](gap.md).

## Architecture

```mermaid
flowchart LR
    Game["Game (DirectMusic 8 COM)"] --> Loader["dmloader.dll (RIFF DMSG / SMF / DLS / WAV)"]
    Game --> Perf["dmime.dll (IDirectMusicPerformance8 / QPC Sequencer)"]
    Perf --> Synth["dmsynth.dll / dmusic.dll (MIDI + AudioPath -> IDirectSoundBuffer8)"]
    Synth -->|DXCA_OP_MIDI_COMMAND + DLS bank| DLS["winedxca.so DLSSynth (AudioToolbox)"]
    Synth -->|SharedPcmPool + SharedControlRing| Mix["winedxca.so MixerRt -> AUHAL"]
```

## Mapping to Backend Targets

| DirectMusic Concept | `dxca` Lowering Target |
|---|---|
| `IDirectMusicLoader8` | Clean-room PE RIFF (`DMSG`, `DLS `, `WAVE`) & SMF parser + cache |
| `IDirectMusicPerformance8` | Non-blocking PE QPC sequencer (`MUSIC_TIME` tempo map) |
| MIDI tracks + `IDirectMusicCollection8` | `winedxca` `DXCA_OP_MIDI_COMMAND` (`DLSSynth` + loaded `.dls` bank) |
| `IDirectMusicAudioPath8` (`DMUS_APATH_*`) | Backed by `dxca` `dsound.dll` / `SharedPcmPool` + `MixerRt` voice slots |
| `DMUS_NOTIFICATION_TYPE` (`SEGEND`, `MEASUREBEAT`) | PE non-RT event signaling driven by sequencer cursor |

## Trade-offs / Pros & Cons

#### Approach: Reuse macOS `DLSSynth` + `MixerRt` vs. Embedding a PE Software Synth

- **Pros:** Leverages native Apple `AudioUnit` `kAudioUnitSubType_DLSSynth` (which natively supports `.dls` banks) and shares `dsound`/`MixerRt` volume/pan/focus/monitoring paths with zero LGPL dependencies.
- **Cons:** Custom `DirectMusic` COM style/chord track composition beyond SMF/wave segments requires incremental clean-room parsing.
- **Why this won:** Almost all real games play authored `.sgt`/`.mid` + `.dls`/`.wav` assets cleanly mapped to MIDI events and wave voices without heavy algorithmic composition.

## Verification

| Requirement | Verification Target |
|---|---|
| `R-DMUS-1.1`–`1.2` | Multi-arch PE build (`i386`/`x86_64`/`arm64ec`/`aarch64`) + COM QI/vtable audit |
| `R-DMUS-2.1`–`2.2` | `dxca-dmusic-core-spec` (RIFF/SMF/DLS parser + `MUSIC_TIME` tempo math unit tests) |
| `R-DMUS-3.1`–`3.2` | Wine `harness-dmusic-x86` (`PlaySegmentEx`, DLS bank load, AudioPath gain/WAV tap) |
