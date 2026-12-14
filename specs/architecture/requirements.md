---
type: "Spec Requirements"
title: "Architecture Requirements"
description: "Project-wide 4-binary ownership split, unified DSP IR, 3-plane shared transport, hard-RT IOProc, and WoW64/ARM64 contracts."
tags: [specs, architecture, requirements]
---

# Architecture Requirements

This document defines project-wide contracts for **dxca**. Subsystem specs add narrower contracts without contradicting these invariants.

---

## 1. Four-Binary PE / Unix Ownership Split

**R-ARCH-1.1** `dxca` MUST split its runtime across four modules with strict ownership boundaries:

- `openal32.dll` (PE) MUST own OpenAL 1.1 / `ALC_EXT_EFX` entry points, parameter validation, PE context/thread-local state, buffer-queue handle shadowing, and `alGetError` / `alcGetError` semantics.
- `dsound.dll` (PE) MUST own DirectSound 8 COM vtables (`IDirectSound8`, `IDirectSoundBuffer8`, `IDirectSound3DListener`, `IDirectSound3DBuffer`, `IDirectSoundNotify`, `IKsPropertySet`, capture interfaces), COM refcounts, cooperative-level validation, `HRESULT` policy, and circular `Lock`/`Unlock` offset tracking.
- `winedxca.dll` (PE) MUST own `wine_unix_call` dispatch, `DXCA_WINEDXCA_CALL_ABI_HASH` handshake, conditional doorbell wakes, and shared-memory mapping into the Windows address space.
- `winedxca.so` (Unix Mach-O) MUST own the unified audio IR (`Voice`, `Buffer`, `Bus`, `Effect`), CoreAudio `AUHAL` device management, lock-free native DSP mixing/resampling/spatialization/reverb, and epoch-waterline memory reclamation.

**R-ARCH-1.2** PE modules (`openal32.dll`, `dsound.dll`, `winedxca.dll`) MUST NOT link against or call CoreAudio, AudioToolbox, Foundation, Objective-C, or macOS host frameworks directly.

**R-ARCH-1.3** Both `openal32.dll` and `dsound.dll` MUST lower into the single unified Unix audio IR rather than maintaining two separate CoreAudio output pipelines or mixers.

**R-ARCH-1.4** Optional Phase 3–4 frontend modules (`mmdevapi.dll` WASAPI, `xaudio2_7.dll` / `xaudio2_9.dll` / `x3daudio1_7.dll`, and the Wine MIDI `DLSSynth` bridge) MUST reuse the same `winedxca.dll` / `winedxca.so` bridge and unified Unix IR without creating competing CoreAudio backends, while Phase 1 (`openal32.dll`) remains the primary initial implementation target.

## 2. Three-Plane Shared-Memory Transport

**R-ARCH-2.1** Hot-path communication across the PE/Unix boundary MUST use three decoupled shared-memory planes:

- `SharedControlRing` (PE producer -> Unix consumer) for lock-free fixed-layout POD state deltas, play/stop/pause transitions, 3D parameter updates, and buffer-queue commits.
- `SharedPcmPool` (PE write / Unix RT read) for zero-copy static/streaming PCM buffers (`alBufferData`) and circular DirectSound buffers (`Lock`/`Unlock`).
- `SharedCursorTable` (Unix RT producer -> PE atomic reader) publishing per-voice `completedRenderEpoch`, `playByteOffset`, `writeSafeByteOffset`, `buffersProcessed`, and `voiceState`.

**R-ARCH-2.2** Hot polling APIs (`IDirectSoundBuffer::GetCurrentPosition`, `IDirectSoundBuffer::GetStatus`, `alGetSourcei` for `AL_SOURCE_STATE` / `AL_BUFFERS_PROCESSED` / `AL_BYTE_OFFSET` / `AL_SAMPLE_OFFSET`) MUST read `SharedCursorTable` atomics directly on PE without issuing per-call `wine_unix_call` round-trips.

**R-ARCH-2.3** Every cross-boundary POD descriptor, control packet, and cursor slot MUST be little-endian, versioned, bounds-checked, 8-byte aligned, and pointer-free (no PE pointers, COM pointers, Objective-C pointers, Unix pointers, or C++ containers).

**R-ARCH-2.4** Audio capture (`alcCapture*`, `IDirectSoundCapture*`, `IAudioCaptureClient`) MUST flow over a lock-free Unix-RT-producer -> PE-consumer `SharedCaptureRing` mapped in low-4GB WoW64-safe memory, dropping oldest unread frames on PE overrun without ever blocking the `AUHAL` input callback.

## 3. Hard Real-Time CoreAudio IOProc Isolation

**R-ARCH-3.1** The CoreAudio `AUHAL` render callback (IOProc) MUST be hard real-time safe: it MUST NOT allocate or free heap memory, acquire blocking mutexes/locks, call Objective-C runtime selectors, perform file/stdio I/O, execute syscalls, or spin-wait on PE threads.

**R-ARCH-3.2** Unix control threads MUST NOT free, unmap, or recycle any PCM slab, voice descriptor, or effect slot whose retirement epoch is greater than `completedRenderEpoch` published by the `AUHAL` IOProc.

**R-ARCH-3.3** If `SharedControlRing` lags or a PE producer fails to supply PCM in time, the IOProc MUST smoothly silence or attenuate affected voices without stalling the CoreAudio output stream.

## 4. WoW64 & Native ARM64 Wine Readiness

**R-ARCH-4.1** All PE/Unix wire records and shared-memory descriptors MUST share identical layout and semantics across 32-bit `i686` PE (`WoW64` under Rosetta `x86_64` Wine or native `arm64` Wine + `FEX`), 64-bit `x86_64` PE, `arm64ec` PE, and `aarch64` PE.

**R-ARCH-4.2** `SharedPcmPool`, `SharedControlRing`, and `SharedCursorTable` mappings exposed to 32-bit WoW64 processes MUST reside within low-4GB virtual address space reachable by 32-bit PE code.

## 5. Data-Oriented DSP & Clean-Room LGPL-2.1-or-later Licensing

**R-ARCH-5.1** All audio signal processing (format conversion, resampling, 3D attenuation/Doppler, stereo/HRTF panning, EFX/EAX reverb, limiting) MUST be structured as deterministic CPU block transforms (`renderBlock()`) callable offline in unit tests without CoreAudio hardware.

**R-ARCH-5.2** All code in `dxca` MUST be clean-room LGPL-2.1-or-later-licensed; GPL or unattributed third-party source code MUST NOT be copied into `dxca`.
