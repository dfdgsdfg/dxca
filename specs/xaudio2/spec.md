---
type: "Spec"
title: "XAudio2 Frontend Specification"
description: "XAudio2 2.7/2.9 voice and submix mapping onto the unified dxca Unix IR, non-RT callback dispatch, and FAudio coexistence."
tags: [specs, xaudio2, spec]
---

# XAudio2 Frontend Specification

## Overview

Phase 4 adds `xaudio2_7.dll`, `xaudio2_9.dll`, and `x3daudio1_7.dll` so 32-bit WoW64/FEX games using XAudio2 (e.g., *Street Fighter IV* and late-DX9 multiplatform titles) can offload mixing, resampling, and reverb directly to native `winedxca.so` instead of running FAudio inside 32-bit x86 emulation. See [requirements](requirements.md), [log](log.md), and [gap](gap.md).

## Mapping to Unified DSP IR

| XAudio2 Concept | Unified Unix IR Target |
|---|---|
| `IXAudio2MasteringVoice` | Master `Bus` (`AUHAL` output sink) |
| `IXAudio2SubmixVoice` | Intermediate `Bus` + send matrix + optional effect chain |
| `IXAudio2SourceVoice` | `Voice` instance + `SharedCursorTable` slot |
| `SubmitSourceBuffer` | `SharedPcmPool` slab chain + FIFO queue in `SharedControlRing` |
| `XAudio2CreateReverb` | Shared EFX/EAX `Effect` bus |
| `SetFilterParameters` | Per-voice lowpass/bandpass/highpass biquad filter |

## Runtime Behavior

`SubmitSourceBuffer` writes audio payloads into `SharedPcmPool` and emits a POD `QueueBuffer` packet carrying the caller's `pContext` token (stored strictly in PE-side queue shadow, never dereferenced on Unix). When `SharedCursorTable` advances `buffersProcessed`, a PE worker/callback thread fires `IXAudio2VoiceCallback::OnBufferEnd(pContext)` in strict FIFO order.

## Trade-offs / Pros & Cons

#### Approach: Scoped `xaudio2_7` / `xaudio2_9` Offload vs. Always Deferring to FAudio

- **Pros:** Offloads 32-bit WoW64/FEX XAudio2 mixing and reverb into native ARM64 `winedxca.so` and unifies DX9 audio debugging (`OpenAL32` + `dsound` + `xaudio2`) under one engine.
- **Cons:** XAudio2 has multiple historical COM ABI revisions (`2_0`–`2_9`) and optional compressed codecs (ADPCM/xWMA).
- **Why this won:** Scoping Phase 4 to `xaudio2_7` and `xaudio2_9` covers the vast majority of DX9/modern titles while keeping Wine's FAudio intact as the default fallback until qualified.

## Verification

| Requirement | Verification Target |
|---|---|
| `R-XA2-1.1`–`1.2` | COM vtable / ABI layout checks for `2_7` and `2_9` across `i686`/`x86_64`/`arm64ec` |
| `R-XA2-2.1`–`2.3` | Loop/stream queue FIFO, zero-syscall `GetState`, and `OnBufferEnd` ordering unit tests |
| `R-XA2-3.1`–`3.2` | Offline `renderBlock()` submix matrix, reverb, and ADPCM decode tests |
