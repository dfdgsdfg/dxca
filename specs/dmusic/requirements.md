---
type: "Spec Requirements"
title: "DirectMusic Frontend Requirements"
description: "Clean-room LGPL-2.1-or-later DirectMusic 8 COM servers (dmusic, dmime, dmloader, dmsynth), RIFF/SMF/DLS parsing, and DLSSynth/MixerRt offload contracts."
tags: [specs, dmusic, requirements]
---

# DirectMusic Frontend Requirements

Defines contracts for clean-room LGPL-2.1-or-later **DirectMusic** COM frontends (`dmusic.dll`, `dmime.dll`, `dmloader.dll`, `dmsynth.dll`, and companion factories `dmband.dll`, `dmstyle.dll`, `dmcompos.dll`, `dmscript.dll`) targeting DX7–DX9 games under Wine without proprietary SDK or LGPL Wine DirectMusic code.

## 1. COM Registration & ABI Surface

**R-DMUS-1.1** `dxca` MUST provide opt-in (`--include-dmusic`) clean-room LGPL-2.1-or-later COM servers (`dmusic.dll`, `dmime.dll`, `dmloader.dll`, `dmsynth.dll`, plus minimal class-factory companions `dmband.dll`, `dmstyle.dll`, `dmcompos.dll`, `dmscript.dll`) exposing `DllGetClassObject`, `DllCanUnloadNow`, `DllRegisterServer`, and `DllUnregisterServer` across `i386`, `x86_64`, `arm64ec`, and `aarch64`.

**R-DMUS-1.2** Core DirectMusic 8 interfaces (`IDirectMusic8`, `IDirectMusicPerformance8`, `IDirectMusicLoader8`, `IDirectMusicSegment8`, `IDirectMusicSegmentState8`, `IDirectMusicAudioPath8`, `IDirectMusicCollection8`, `IDirectMusicPort8`, `IDirectMusicSynth8`) MUST match Windows vtable layouts and `HRESULT` semantics.

## 2. Content Loading & Real-Time Sequencing

**R-DMUS-2.1** `IDirectMusicLoader8` MUST parse clean-room RIFF segment containers (`DMSG`, `.sgt`), Standard MIDI Files (`.mid` format 0/1), RIFF Wave chunks (`.wav`), and Downloadable Sounds collections (`DLS `, `.dls`), respecting object search directories and GUID/name cache lookup.

**R-DMUS-2.2** `IDirectMusicPerformance8` MUST support `InitAudio`, `PlaySegmentEx`, `StopEx`, `SetGlobalParam` (`GUID_PerfMasterVolume`, `GUID_PerfMasterTempo`), `MUSIC_TIME` ↔ `REFERENCE_TIME` tempo conversion, and a QPC-paced PE sequencer worker thread that emits timed MIDI events without blocking the Unix `AUHAL` IOProc.

## 3. DLSSynth MIDI & MixerRt Wave Offload

**R-DMUS-3.1** MIDI note/controller/program/tempo tracks and loaded `.dls` instrument collections MUST route to isolated macOS `DLSSynth` (`DXCA_OP_MIDI_COMMAND` + custom bank load) rather than running software wavetable synthesis inside 32-bit x86 emulation.

**R-DMUS-3.2** Wave tracks and `IDirectMusicAudioPath8` (`GetObjectInPath` resolving `IID_IDirectSoundBuffer` / `IDirectSoundBuffer8` volume, pan, and 3D buffers) MUST lower onto `SharedPcmPool` and `MixerRt` voices (`specs/backend/`), keeping DirectMusic playback synchronized with `dxca` focus mute and `dxca-mon` telemetry.

## 4. Formal Obligations (`F-DMUS-*`)

**F-DMUS-1.1** *(Traces to `R-DMUS-2.1`, `R-DMUS-2.2`)* DirectMusic SMF header (`MThd`), 28-bit VLQ accumulator, RIFF chunk traversal (`stepRiffChunk` strict progress), and `DmusTimelinePlayer` repeat-loop stepping (including `loopDur == 0` guard) MUST stay in bounds and terminate cleanly (`DxcaCore.AssetCodecs`, `DxcaCore.UpperStateMachines`). *Exclusions:* musical tempo rubato timing and `DLSSynth` SoundFont synthesis.

**F-DMUS-2.1** *(Traces to `R-DMUS-2.2`, `R-DMUS-3.1`)* DirectMusic master tempo scale clamping (`clampDmusTempoMilli ∈ [250, 4000]`), master attenuation mB -> WinMM stereo volume word (`dmusAttenMbToWinmmVol`, muted at `<= -9600 mB`, `0xFFFFFFFF` at `0 mB`), and overflow-safe `MUSIC_TIME` (768 PPQ) -> microseconds conversion (`dmusMusicTimeToMicros`, monotonic and exact `500000 us` per quarter note at 120 BPM) MUST satisfy `DxcaCore.PeripheralSemantics`. *Exclusions:* Win32 QPC timer drift.
