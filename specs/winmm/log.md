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

## [2026-12-18] decision | Expose macOS CoreMIDI output destinations alongside DLSSynth in modMessage

- Context: macOS `DLSSynth` covers General MIDI / GS / SoundFont playback well, whereas Roland MT-32/CM-32L games and hardware synthesizers require routing raw short MIDI messages and `F0 41 ... F7` SysEx messages out to external synths such as Munt (`mt32emu-qt`), FluidSynth, or USB MIDI interfaces.
- Decision: Keep `dxca macOS DLSSynth` as port `0` (`DXCA_MIDI_SYNTH=1`) and enumerate `MIDIGetNumberOfDestinations()` as `MOD_MIDIPORT` devices (`1..N`) in `mmdevapi.dll::modMessage`, backed by `CoreMidiOutput` (`DXCA_MIDI_ACT_OUT_*`) in `winedxca.so`.
- Consequences: Preserves plug-and-play GM/SF2 playback by default while letting MT-32 titles and DAWs target external/virtual macOS MIDI ports with intact SysEx delivery and zero `AUHAL` RT involvement.

## [2026-12-18] decision | Expose auto-created CoreMIDI virtual ports with self-feedback exclusion

- Context: Users connecting Windows MIDI games/DAWs to macOS DAWs or browser WebMIDI previously had to enable macOS's IAC Driver manually in Audio MIDI Setup.
- Decision: Auto-create `"dxca Virtual Out"` (`MIDISourceCreate` / `MIDIReceived`) and `"dxca Virtual In"` (`MIDIDestinationCreate`) when `coremidi_virtual_ports = 1` (default), appended after hardware/external destinations/sources and filtered from opposite-direction enumeration.
- Consequences: Enables zero-config DAW and WebMIDI routing without shifting port `0` hardware/MT-32 indices or creating self-feedback loops.
