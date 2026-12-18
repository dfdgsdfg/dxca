---
type: "Spec Log"
title: "DirectMusic Frontend Log"
description: "Accepted architectural decisions for clean-room DirectMusic 8 support."
tags: [specs, dmusic, log]
---

# DirectMusic Frontend Log

Append accepted decisions only. Newest at the bottom. See [gap](gap.md) for active gaps.

## [2026-12-18] decision | Route DirectMusic MIDI/DLS to isolated DLSSynth and wave segments to MixerRt

- Context: Classic DX7–DX9 titles use DirectMusic (`dmusic.dll`, `dmime.dll`, `dmloader.dll`, `dmsynth.dll`) for segmented `.sgt`/`.mid`/`.dls` scores alongside DirectSound paths, and running a software DLS synthesizer inside x86 PE emulation wastes CPU and risks audio dropouts.
- Decision: Implement clean-room LGPL-2.1-or-later PE DirectMusic COM servers with an in-PE RIFF/SMF/DLS parser and QPC sequencer that lowers MIDI/DLS output onto `winedxca.so`'s isolated `DLSSynth` (`AudioToolbox`) and routes `IDirectMusicAudioPath8`/wave tracks onto `SharedPcmPool` + `MixerRt`.
- Consequences: Keeps all `DLSSynth` synthesis and DSP mixing in native macOS host code, reuses `dxca`'s MIDI gain, SoundFont/DLS, and focus-mute pipelines, and keeps DirectMusic staging opt-in via `--include-dmusic`.
