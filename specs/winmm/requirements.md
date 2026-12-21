---
type: "Spec Requirements"
title: "WinMM Audio & MIDI Requirements"
description: "Boundary contracts for winmm waveOut delegation via WASAPI and native macOS DLSSynth midiOut offload (Phase 4)."
tags: [specs, winmm, requirements]
---

# WinMM Audio & MIDI Requirements

Defines how `dxca` handles legacy `winmm` audio (`waveOut`) and MIDI (`midiOut`) without replacing non-audio `winmm.dll` subsystems.

## 1. Non-Audio `winmm.dll` Boundary & `waveOut` Delegation

**R-WINMM-1.1** `dxca` MUST NOT replace the full `winmm.dll` PE binary or reimplement non-audio WinMM subsystems (`timeGetTime`, `timeSetEvent`, `joyGetPosEx`, MCI video/CD-audio).

**R-WINMM-1.2** Legacy `waveOut*` audio playback (`waveOutOpen`, `waveOutPrepareHeader`, `waveOutUnprepareHeader`, `waveOutWrite`, `waveOutPause`, `waveOutRestart`, `waveOutReset`, `waveOutGetPosition`, `waveOutSetVolume`, `waveOutClose`) MUST benefit automatically through Wine's `winmm` -> `mmdevapi` (`specs/wasapi/`) path once Phase 3 WASAPI is active.

**R-WINMM-1.3** The `winmm` -> WASAPI delegation MUST preserve `WOM_DONE` callback/event notification ordering and monotonic `MMTIME` sample/byte positions across `waveOutPause`/`waveOutRestart`/`waveOutReset`.

## 2. Native macOS `DLSSynth` MIDI Offload (`midiOut*`)

**R-WINMM-2.1** When `DXCA_MIDI_SYNTH=1` (Phase 4), `dxca` MUST provide a Wine MIDI driver / unixlib bridge covering `midiOutGetNumDevs`, `midiOutGetDevCapsA/W`, `midiOutOpen`, `midiOutShortMsg`, `midiOutPrepareHeader`, `midiOutUnprepareHeader`, `midiOutLongMsg`, `midiOutReset`, `midiOutSetVolume`, and `midiOutClose`, translating messages (`NOTE_ON`, `NOTE_OFF`, `PROGRAM_CHANGE`, `CONTROL_CHANGE`, `PITCH_BEND`, `MIM_LONGDATA` SysEx subset) into macOS `AudioToolbox` `kAudioUnitSubType_DLSSynth` (`MusicDeviceMIDIEvent` / `MusicDeviceSysEx`).

**R-WINMM-2.2** MIDI synthesis MUST support Apple's built-in macOS General MIDI DLS bank out of the box and MAY load an explicit SoundFont/DLS file when `DXCA_SOUNDFONT_PATH` is set.

**R-WINMM-2.3** `kAudioUnitSubType_DLSSynth` rendering MUST execute in an isolated CoreAudio / Unix audio graph so MIDI synthesis never allocates inside or blocks the primary `OpenAL32`/`dsound` `AUHAL` mixer IOProc.

## 3. Native macOS `CoreMIDI` Input (`midMessage` / `midiIn*`)

**R-WINMM-3.1** `mmdevapi.dll` MUST export `midMessage` handling `MIDM_GETNUMDEVS`, `MIDM_GETDEVCAPS`, `MIDM_OPEN`, `MIDM_CLOSE`, `MIDM_PREPARE`, `MIDM_UNPREPARE`, `MIDM_ADDBUFFER`, `MIDM_START`, `MIDM_STOP`, and `MIDM_RESET` over `DXCA_OP_MIDI_COMMAND` (`DXCA_MIDI_ACT_IN_*`).

**R-WINMM-3.2** `CoreMidiInput` (`winedxca.so`) MUST connect to macOS `CoreMIDI.framework` sources (exposing virtual fallback `"dxca CoreMIDI In"` when zero hardware sources are attached), accumulate SysEx into bounded `MIDIHDR` buffers, and dispatch `MIM_OPEN`/`MIM_CLOSE`/`MIM_DATA`/`MIM_LONGDATA` via an off-RT PE polling thread.

## 4. Native macOS `CoreMIDI` Output (`modMessage` External Ports)

**R-WINMM-4.1** `mmdevapi.dll::modMessage` MUST enumerate `dxca macOS DLSSynth` (`MOD_SYNTH`) at device index `0` when `DXCA_MIDI_SYNTH != 0`, followed by all live macOS `CoreMIDI` output destinations (`MIDIGetNumberOfDestinations()`) as `MOD_MIDIPORT` devices via `DXCA_MIDI_ACT_OUT_*`.

**R-WINMM-4.2** `CoreMidiOutput` (`winedxca.so`) MUST convert `MODM_DATA` into exact 1–3 byte MIDI 1.0 packets, forward arbitrary `MODM_LONGDATA` SysEx payloads intact (including Roland MT-32/GS `F0 41 ... F7` messages up to 64 KiB) via `MIDISend`, and transmit 16-channel All Sound Off / Reset All Controllers / All Notes Off on `MODM_RESET`, strictly off the hard-RT `AUHAL` IOProc.

**R-WINMM-4.3** When `coremidi_virtual_ports` / `DXCA_COREMIDI_VIRTUAL_PORTS = 1` (default), `winedxca.so` MUST expose virtual CoreMIDI endpoints `"dxca Virtual Out"` (`MIDISourceCreate` broadcasting via `MIDIReceived` at the end of `midiOut` destinations) and `"dxca Virtual In"` (`MIDIDestinationCreate` at the end of `midiIn` sources), excluding each self-owned virtual port from the opposite direction's enumeration to prevent feedback loops.

## 5. Formal Obligations (`F-WINMM-*`)

**F-WINMM-1.1** *(Traces to `R-WINMM-3.1`, `R-WINMM-4.1`)* `MidiInFifo` MUST keep queued events bounded by capacity under drop-oldest eviction, `CoreMidiOutput::encodeShortMsgBytes` (`encodeMidiShortMsgLen`, target Tier 1 Lean reflection) MUST map all 256 MIDI 1.0 status bytes to exact lengths in `{0, 1, 2, 3}`, and `CoreMidiInput` multi-packet SysEx framing (`stepMidiInSysEx`) MUST preserve state on interleaved real-time bytes (`>= 0xF8`) and bound accumulated SysEx length to `256` bytes (`DxcaCore.FrontendProtocols`, `DxcaCore.RtPeripherals`, `MidiInFifo.tla`, 9/9 tri-oracle replay). *Exclusions:* CoreMIDI daemon delivery jitter and DLS/SF2 synthesizer timbre.

**F-WINMM-2.1** *(Traces to `R-WINMM-2.1`, `R-WINMM-2.2`)* WinMM `midiOutSetVolume` stereo volume-word lowering (`winmmVolWordToMilli ∈ [0, 1000]`, exact `0` at `0x00000000` and `1000` at `0xFFFFFFFF`) and `DLSSynth` `kMusicDeviceParam_Volume` centi-dB clamping (`clampDlsSynthGainCenti ∈ [-4800, 1200]`, `clampDlsSynthVolumeCenti ∈ [-12000, 1200]`) MUST satisfy the Lean-extracted `DxcaCore.PeripheralSemantics` bounds. *Exclusions:* Apple DLS/SF2 synthesis patch envelopes.
