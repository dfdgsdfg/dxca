---
type: "Spec"
title: "OpenAL Frontend Specification"
description: "Ownership, streaming queue state machine, EFX lowering, and Call of Pripyat compatibility design for openal32.dll."
tags: [specs, openal, spec]
---

# OpenAL Frontend Specification

## Overview

`openal32.dll` is the Phase 1 PE frontend of **dxca**. It validates OpenAL 1.1 and `ALC_EXT_EFX` calls on PE, maintains context/queue metadata locally, uploads PCM into `SharedPcmPool`, and sends compact POD voice commands down `SharedControlRing` to `winedxca.so`. See [requirements](requirements.md), [log](log.md), and [gap](gap.md).

## Context & Boundaries

| Owner | State Owned |
|---|---|
| PE `openal32.dll` | Device/Context table, TLS current context, error latches, `ALuint` handle maps, per-source FIFO buffer-ID queue |
| Unix `winedxca.so` | `Buffer` PCM slabs, `Voice` playback & 3D state, `AuxiliaryEffectSlot` & `Filter` DSP state, `SharedCursorTable` |

## Runtime Behavior

### Streaming Queue & Zero-Syscall Unqueue Flow

```mermaid
sequenceDiagram
    participant App as Game (e.g. xrSound)
    participant OAL as openal32.dll (PE)
    participant Pool as SharedPcmPool
    participant Ring as SharedControlRing
    participant Cursor as SharedCursorTable
    participant RT as AUHAL IOProc

    App->>OAL: alBufferData(bufId, format, data, size, freq)
    OAL->>Pool: Copy PCM into assigned slab
    App->>OAL: alSourceQueueBuffers(srcId, 1, &bufId)
    OAL->>OAL: Append bufId to PE FIFO queue
    OAL->>Ring: Emit QueueBuffer(voiceId, slabId, bytes, seq)
    RT->>RT: Render queued PCM sequentially
    RT->>Cursor: Increment buffersProcessed & update playByteOffset
    App->>OAL: alGetSourcei(srcId, AL_BUFFERS_PROCESSED)
    OAL->>Cursor: Atomic load buffersProcessed (0 syscalls)
    OAL-->>App: count = N
    App->>OAL: alSourceUnqueueBuffers(srcId, N, outIds)
    OAL->>OAL: Pop N buffer IDs from PE FIFO queue
```

### Replacing Creative `OpenAL32.dll` / `wrap_oal.dll`

In X-Ray 1.6 (*S.T.A.L.K.E.R.: Call of Pripyat*), the engine probes `ALC_ENUMERATION_EXT` / `ALC_ENUMERATE_ALL_EXT`, opens the preferred device, requests `ALC_EXT_EFX` (`ALC_MAX_AUXILIARY_SENDS`), and runs streaming OGG voices across 32 simultaneous `snd_targets`. Providing `dxca`'s `openal32.dll` directly eliminates the legacy `wrap_oal.dll -> dsound.dll -> mmdevapi -> winecoreaudio.drv` double-emulation path.

### Phase 1 CoP Verified Symbol Matrix (Tier-1 Audit)

Observed via `audioprobe` (`probe_pe_audio.py scan-audio`) on `xrSound.dll` (PE32 `i386`, SHA-256 `b310487636a7a4b5d8b013131e13fd5d56adde709e5a0ad604e4bbf4b54ebf43`):

| Category | Observed Symbols / Strings |
|---|---|
| `OpenAL32.dll` `al*` IAT imports (21) | `alBufferData`, `alDeleteBuffers`, `alDeleteSources`, `alGenBuffers`, `alGenSources`, `alGetError`, `alGetProcAddress`, `alGetSourcei`, `alGetString`, `alIsExtensionPresent`, `alIsSource`, `alListener3f`, `alListenerf`, `alListenerfv`, `alSource3f`, `alSourcePlay`, `alSourceQueueBuffers`, `alSourceStop`, `alSourceUnqueueBuffers`, `alSourcef`, `alSourcei` |
| `OpenAL32.dll` `alc*` IAT imports (9) | `alcCloseDevice`, `alcCreateContext`, `alcDestroyContext`, `alcGetError`, `alcGetIntegerv`, `alcGetString`, `alcIsExtensionPresent`, `alcMakeContextCurrent`, `alcOpenDevice` |
| X-Ray compatibility IAT import (1) | `?pLog@@3P6AXPAD@ZA` (optional X-Ray log callback pointer exported by X-Ray's bundled `OpenAL32.dll`; MUST be exported on 32-bit `openal32.dll` so `xrSound.dll` resolves its import table at load time) |
| Extension & EAX probes | `ALC_ENUMERATION_EXT`, `ALC_EXT_EFX`, `EAX` / `EAX2`–`EAX5`, `EAXGet`, `EAXSet`, `EAX_RAM`, `Generic Software`, `Generic Hardware` |
| `xrEngine.exe` `WINMM.dll` imports | `mmioAscend`, `mmioClose`, `mmioDescend`, `mmioOpenA`, `mmioRead`, `mmioSeek`, `timeGetTime` (confirms all game audio routes through `xrSound.dll` -> `OpenAL32.dll`) |

### Capture Flow (`ALC_EXT_CAPTURE`)

When `alcCaptureOpenDevice` opens a capture device, `winedxca.so` attaches a `SharedCaptureRing` slot (backed either by `AUHAL` input frames under `DXCA_CAPTURE=auto` or deterministic zero frames under `DXCA_CAPTURE=silence`). `alcGetIntegerv(..., ALC_CAPTURE_SAMPLES, ...)` reads `SharedCaptureRing` atomic offsets with zero syscalls, and `alcCaptureSamples` copies and converts requested frames into the caller buffer.

## Verification

| Requirement | Verification Target |
|---|---|
| `R-OAL-1.1`–`1.3` | Native API error-latch & extension-table unit tests |
| `R-OAL-2.1`–`2.3` | Streaming queue & atomic cursor wrap unit tests + zero-syscall poll counter check |
| `R-OAL-3.1`–`3.2` | Offline EFX reverb/filter `renderBlock()` tests + format extension tests |
| `R-OAL-4.1` | Wild `app-d3d9-stkcop-bench` run with `snd_targets=32` and `snd_efx on` |
| `R-OAL-5.1`–`5.2` | `alcCapture*` format conversion, zero-syscall `ALC_CAPTURE_SAMPLES`, and silent-mode tests |
