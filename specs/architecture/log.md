---
type: "Spec Log"
title: "Architecture Log"
description: "Accepted architectural decisions for dxca."
tags: [specs, architecture, log]
---

# Architecture Log

Append accepted architectural decisions only. Newest at the bottom. See [gap](gap.md) for active gaps.

## [2026-12-14] decision | Choose clean-room CoreAudio AUHAL plus lock-free native DSP over AVAudioEngine and OpenAL Soft

- Context: `dxca` needs a hard-real-time macOS backend supporting dozens of dynamic 3D voices, sample-accurate `dsound` circular play/write cursors, and LGPL-2.1-or-later clean-room licensing.
- Decision: Implement a clean-room LGPL-2.1-or-later native C++23 DSP mixer (`renderBlock()`) driven directly by a CoreAudio `AUHAL` (`kAudioUnitSubType_HALOutput`) IOProc instead of `AVAudioEngine`/`AUSpatialMixer` or embedding LGPL OpenAL Soft.
- Consequences: Eliminates ObjC/graph overhead in the RT callback, enables deterministic offline PCM unit testing without hardware, and avoids LGPL licensing constraints at the cost of implementing resampler, 3D, and EFX/EAX DSP in-tree.

## [2026-12-14] decision | Unify OpenAL32 and DirectSound behind one Unix audio IR

- Context: Windows DX9-era games split between `OpenAL32.dll` (e.g. X-Ray 1.6 / CoP) and `dsound.dll` (e.g. DS3D/EAX titles and middleware sinks), yet both require voice playback, pitch resampling, 3D spatialization, and environmental reverb.
- Decision: Lower both `openal32.dll` and `dsound.dll` PE frontends through `winedxca.dll` into a single `Voice` / `Buffer` / `Bus` / `Effect` IR inside `winedxca.so`.
- Consequences: Avoids maintaining two CoreAudio backends and lets both Phase 1 (OpenAL) and Phase 2 (DirectSound) reuse the same tested DSP mixer and EFX/EAX reverb engine.

## [2026-12-14] decision | Use three shared-memory planes for zero-syscall hot reads and WoW64/FEX offload

- Context: Under Rosetta 2 and ARM64 Wine (`WoW64`/`FEX`), frequent `wine_unix_call` round-trips for `GetCurrentPosition`, `alGetSourcei`, or small buffer locks degrade frame pacing and add emulation overhead.
- Decision: Split PE/Unix transport into `SharedControlRing` (POD commands + doorbell), `SharedPcmPool` (low-4GB WoW64-safe PCM slabs), and `SharedCursorTable` (lock-free RT-published atomics).
- Consequences: Hot status and cursor queries resolve via atomic loads on PE with zero syscalls, while requiring strict POD ABI versioning and epoch-waterline memory reclamation.

## [2026-12-14] decision | Specify WASAPI, XAudio2, WinMM MIDI, and capture upfront while focusing Phase 1 on OpenAL

- Context: Users running DX5–DX9 and modern Wine workloads also encounter WASAPI (`mmdevapi`), XAudio2 (`2_7`/`2_9`), `winmm` MIDI, and capture checks, and leaving those out of the architecture creates conflicting adapter designs later.
- Decision: Add normative specs for WASAPI, XAudio2, WinMM MIDI (`DLSSynth`), and audio capture (`SharedCaptureRing`) upfront on the unified `winedxca` bridge and `AUHAL` IR, while keeping Phase 1 implementation strictly focused on `openal32.dll` + core DSP/bridge.
- Consequences: Preserves architectural coherence across Phases 1–4 (analogous to `dxmt9`'s unimplemented `d3d7`/`d3d8` specs) without delaying Phase 1 delivery.
