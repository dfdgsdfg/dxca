---
type: "Spec Requirements"
title: "OpenAL Frontend Requirements"
description: "openal32.dll OpenAL 1.1, ALC_EXT_EFX, game extensions, streaming queues, and Phase 1 Call of Pripyat compatibility contracts."
tags: [specs, openal, requirements]
---

# OpenAL Frontend Requirements

Defines contracts for `openal32.dll` (PE) replacing Creative `OpenAL32.dll` / `wrap_oal.dll` and Wine's builtin `openal32.dll`.

## 1. OpenAL 1.1 Core & Context Lifecycle

**R-OAL-1.1** `openal32.dll` MUST export the standard OpenAL 1.1 `al*` and `alc*` C ABI symbols (`cdecl` on 32-bit `i686`) and preserve OpenAL 1.1 error semantics (`alGetError`, `alcGetError` latching the first error until cleared).

**R-OAL-1.2** Context management MUST support `alcOpenDevice`, `alcCloseDevice`, `alcCreateContext`, `alcDestroyContext`, `alcMakeContextCurrent`, `alcProcessContext`, `alcSuspendContext`, and `ALC_EXT_THREAD_LOCAL_CONTEXT` (`alcSetThreadContext`, `alcGetThreadContext`).

**R-OAL-1.3** `alcGetProcAddress` and `alGetProcAddress` MUST return valid function pointers for all supported core and extension entry points, and `alIsExtensionPresent` / `alcIsExtensionPresent` MUST accurately reflect enabled capabilities.

## 2. Buffers, Streaming Source Queues & Lock-Free Queries

**R-OAL-2.1** `alBufferData` MUST upload PCM into `SharedPcmPool` without mutating or freeing active playing buffers (`AL_INVALID_OPERATION` when modifying a buffer attached to a source).

**R-OAL-2.2** Streaming queues (`alSourceQueueBuffers`, `alSourceUnqueueBuffers`) MUST preserve FIFO ordering of queued buffer IDs across `AL_PLAYING`, `AL_PAUSED`, `AL_STOPPED`, and underrun transitions.

**R-OAL-2.3** `alGetSourcei` / `alGetSourcef` queries for `AL_SOURCE_STATE`, `AL_BUFFERS_QUEUED`, `AL_BUFFERS_PROCESSED`, `AL_BYTE_OFFSET`, `AL_SAMPLE_OFFSET`, and `AL_SEC_OFFSET` MUST compute results from PE queue state plus atomic `SharedCursorTable` reads without issuing synchronous `wine_unix_call` queries.

## 3. EFX & Game Extensions

**R-OAL-3.1** `openal32.dll` MUST expose `ALC_EXT_EFX` entry points (`alGenEffects`, `alEffecti`, `alEffectf`, `alEffectfv`, `alGenFilters`, `alFilteri`, `alFilterf`, `alGenAuxiliaryEffectSlots`, `alAuxiliaryEffectSloti`, `alAuxiliaryEffectSlotf`, plus `AL_EFFECT_REVERB`, `AL_EFFECT_EAXREVERB`, `AL_FILTER_LOWPASS`, `AL_FILTER_BANDPASS`, `AL_FILTER_HIGHPASS`) when `DXCA_EAX=1`.

**R-OAL-3.2** `openal32.dll` MUST support core game extensions: `AL_EXT_FLOAT32`, `AL_EXT_MCFORMATS`, `AL_EXT_STATIC_BUFFER`, `ALC_ENUMERATE_ALL_EXT`, `AL_EXT_OFFSET`, and `AL_EXT_LINEAR_DISTANCE` / `AL_EXT_EXPONENT_DISTANCE`.

## 4. Phase 1 Workload Target (X-Ray 1.6 / Call of Pripyat)

**R-OAL-4.1** `openal32.dll` MUST run 32-bit `S.T.A.L.K.E.R.: Call of Pripyat` (`xrEngine.exe`) at full preset voice counts (`snd_targets 32`) with EFX enabled (`snd_efx on`) and zero audible dropouts, missing channels, or `dsound.dll` fallback chains.

## 5. Audio Capture Extension (Optional / Phase 2b)

**R-OAL-5.1** `openal32.dll` MUST implement `alcCaptureOpenDevice`, `alcCaptureCloseDevice`, `alcCaptureStart`, `alcCaptureStop`, `alcCaptureSamples`, and `ALC_CAPTURE_SAMPLES` backed by `SharedCaptureRing` (or deterministic silence when `DXCA_CAPTURE=silence`).

**R-OAL-5.2** Capture MUST support `ALC_CAPTURE_DEVICE_SPECIFIER` / `ALC_CAPTURE_DEFAULT_DEVICE_SPECIFIER` enumeration, requested sample-format conversion (`AL_FORMAT_MONO8`, `AL_FORMAT_MONO16`, `AL_FORMAT_STEREO8`, `AL_FORMAT_STEREO16`, `AL_FORMAT_MONO_FLOAT32`, `AL_FORMAT_STEREO_FLOAT32`), zero-syscall `ALC_CAPTURE_SAMPLES` polling from `SharedCaptureRing`, and non-blocking drop-oldest behavior on PE read overrun.

## 6. Formal Obligations (`F-OAL-*`)

**F-OAL-1.1** *(Traces to `R-OAL-2.1`, `R-OAL-2.2`)* OpenAL source queue capacity MUST match `MixerRt::kMaxVoiceQueue` via `DXCA_ID_MAX_VOICE_QUEUE` (`128`), `BufferMeta::attachedCount` MUST remain conserved across static bind, `alSourceQueueBuffers`, `alSourceUnqueueBuffers`, and source teardown, `alDeleteBuffers` MUST reject any buffer with `attachedCount > 0`, and all OpenAL Voice/Buffer/Effect/Filter IDs MUST stay within their disjoint `id_space.h` slices (`DxcaCore.OpenAlAndDspBounds`, `DxcaCore.IdSpace`). *Exclusions:* OpenAL 3D distance curve floating-point rounding and `ALC_SOFT_loopback` PCM rendering.

**F-OAL-2.1** *(Traces to `R-OAL-3.1`)* OpenAL EAX 2.0 listener lowering (`lowerEaxReverbIr`) and EFX effect packet encoding (`packFreqShifterDirs`, `efx_ir::pack*Payload`) MUST use the exact same Lean-extracted `DxcaCore.EaxLowering` / `DxcaCore.EfxSchema` contracts as DirectSound so identical EAX 2.0 properties yield identical `DxcaCmdEfxEffectPayload` and bit-exact `MixerRt` reverb PCM (`DxcaCore.EfxSchema`, `DxcaCore.EaxLowering`). *Exclusions:* subjective EFX acoustic preset aesthetics.
