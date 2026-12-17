---
type: "Spec Log"
title: "OpenAL Frontend Log"
description: "Accepted architectural decisions for the openal32.dll frontend."
tags: [specs, openal, log]
---

# OpenAL Frontend Log

Append accepted decisions only. Newest at the bottom. See [gap](gap.md) for active gaps.

## [2026-12-14] decision | Prioritize openal32.dll as Phase 1 frontend ahead of dsound.dll

- Context: *S.T.A.L.K.E.R.: Call of Pripyat* (`app-d3d9-stkcop-bench`) and several other D3D9 engines call `OpenAL32.dll` directly with ~50 core C functions, whereas `dsound.dll` requires full COM ABI, circular `Lock`/`Unlock`, and EAX property sets.
- Decision: Implement `openal32.dll` as the Phase 1 frontend on top of the shared `winedxca` bridge and CoreAudio `AUHAL` mixer, followed by `dsound.dll` in Phase 2.
- Consequences: Validates the shared bridge, `AUHAL` IOProc, 3D spatializer, and EFX reverb bus early against a real 32-voice game workload (`snd_targets=32`) before adding DirectSound COM complexity.

## [2026-12-17] decision | Complete CoP xrSound.dll 31-symbol & EAX2.0 compatibility audit and fix 3 edge divergences

- Context: Static binary analysis (`audioprobe` + bounded `llvm-objdump` across `OpenALDeviceList::Enumerate`, `CSoundRender_CoreA`, `CSoundRender_TargetA`) mapped every `OpenAL32.dll` IAT call site (`31` symbols including `?pLog@@3P6AXPAD@ZA`) and `DSPROPSETID_EAX20_ListenerProperties` (`2..15` immediate/deferred + commit) sequence in *S.T.A.L.K.E.R.: Call of Pripyat* (`xrSound.dll`). Auditing `dxca` against each call site found 3 edge divergences: (1) `alcOpenDevice(devicename)` always copied `gDefaultOutputName` into `gDevice.name` instead of preserving the requested `devicename` when queried back via `alcGetString(dev, ALC_DEVICE_SPECIFIER)`; (2) `alSourcef`/`alSource3f`/`alListenerf`/`alListener3f` did not reject non-finite (`NaN`/`Inf`) float arguments before range checks; (3) `MixerRt::processCommand(RtOp::VoiceSetStaticBuffer)` did not reset `voice.state` to `DXCA_VOICE_INITIAL`, causing `alSourceStop` followed by `alSourcei(src, AL_BUFFER, 0)` to leave the Unix state at `DXCA_VOICE_STOPPED` instead of `DXCA_VOICE_INITIAL`.
- Decision: Fix all three divergences in `src/openal/openal32.cpp` and `src/dxca/dsp/mixer_rt.cpp` and permanently lock all 31 IAT behaviors + `EAX2.0` (`EAXSet`/`EAXGet`) in both native (`dxca-cop-xrsound-prop-spec`) and Wine PE (`cop_xrsound_pbt_x86.exe`) property-based test suites.
- Consequences: `openal32.dll` matches every verified `xrSound.dll` OpenAL/EFX/EAX call-site contract, verified end-to-end under both native macOS and `hadron-0.4.1` Wine PE execution with `0` errors and `0` underruns/stalls.
