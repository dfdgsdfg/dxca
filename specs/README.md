# Specifications

This directory contains durable specifications for **dxca** — a Wine-hosted Windows `OpenAL32.dll` and `dsound.dll` to macOS native CoreAudio (`AUHAL`) translation layer. Specs define *what* the system must guarantee and *how* ownership, boundaries, and invariants satisfy those contracts. Use [index](index.md) as the entry point.

---

## Terminology

- **Clean-room LGPL-2.1-or-later architecture**: dxca implements OpenAL 1.1 (`ALC_EXT_EFX`) and DirectSound 8 (DS3D + EAX 1.0–5.0) from public specifications and behavioral tests from scratch as clean-room LGPL-2.1-or-later without copying GPL or third-party code.
- **Wine runtime-compatible**: PE DLLs (`openal32.dll`, `dsound.dll`, `winedxca.dll`) and the host Mach-O unixlib (`winedxca.so`) load under Wine builtin and app-local rules across Rosetta `x86_64` Wine and native `arm64` Wine (`WoW64`/`FEX` + `ARM64EC`).
- **Wine behavioral oracle**: Wine's `dlls/dsound/tests/*` suite and OpenAL 1.1 conformance behaviors serve as external behavioral oracles for `HRESULT`s, COM refcounts, cursor wrap-around, and error states.
- **Hard-RT CoreAudio IOProc**: the `AUHAL` render callback executes with zero heap allocations, zero blocking locks, zero Objective-C calls, and zero syscalls.
- **Data-oriented deterministic DSP**: PCM decoding, resampling, 3D attenuation/Doppler, and EFX/EAX reverb are pure CPU block transforms (`renderBlock()`) verified offline without audio hardware.

## Concept Mapping (`dxmt9` -> `dxca`)

dxca adapts `dxmt9`'s Wine PE/Unix bridge discipline to real-time audio:

| `dxmt9` Concept | `dxca` Concept |
|---|---|
| `d3d9.dll` COM / state shadow | `openal32.dll` + `dsound.dll` PE frontends |
| `winemetal_dxmt9.dll` / `.so` | `winedxca.dll` / `winedxca.so` shared bridge & CoreAudio provider |
| `SharedCommandRing` | `SharedControlRing` (lock-free POD voice/source/buffer/reverb commands) |
| `SharedUploadRing` | `SharedPcmPool` (low-4GB WoW64-safe shared PCM buffer backing) |
| `SharedQueryTable` | `SharedCursorTable` (RT-published `playByteOffset`, `writeSafeByteOffset`, `buffersProcessed`, `completedRenderEpoch`) |
| GPU sequence waterline | Audio render-epoch waterline (`completedRenderEpoch`) |
| Metal 4 encoder | Lock-free native DSP mixer + CoreAudio `AUHAL` output |

## API Layering

`specs/openal/`, `specs/dsound/`, `specs/wasapi/`, `specs/xaudio2/`, `specs/winmm/`, `specs/asio/`, `specs/dmusic/`, `specs/xact/`, and `specs/sapi/` are peer PE frontend specs. All output/capture APIs lower into a single unified Unix audio IR (`Voice`, `Buffer`, `Bus`, `Effect`) owned by `specs/backend/` across the transport defined in `specs/bridge/`, while `midiOut`/DirectMusic MIDI isolates onto macOS `DLSSynth` and SAPI TTS renders speech PCM on a non-RT Unix worker feeding `MixerRt`.

## Checking TLA+ Specs

Planned TLA+ models under `specs/verification/` are verified with **TLC** (`tla-tools` / `tla2tools.jar`) checking safety, liveness, and negative-control counterexample configs.
