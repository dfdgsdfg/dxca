---
type: "Spec Requirements"
title: "Tests Requirements"
description: "Deterministic offline PCM oracle tests, ring/cursor concurrency stress, Wine dsound conformance oracle, and wild app qualification contracts."
tags: [specs, tests, requirements]
---

# Tests Requirements

Defines the multi-layer test strategy for `dxca`.

## 1. Deterministic Native Unit & Offline PCM Oracle

**R-TEST-1.1** All pure DSP transforms (`DspMixer::renderBlock()`, format conversion, resamplers, 3D distance/Doppler, stereo pan, EFX/EAX reverb, limiter) MUST be unit-tested in `tests/native/` without CoreAudio hardware, asserting RMS, peak bounds, SNR, frequency/phase continuity, and underrun fade slopes.

**R-TEST-1.2** Cross-boundary structs and shared-memory mechanics (`SharedControlRing`, `SharedPcmPool`, `SharedCursorTable`, circular wrap-around views) MUST be covered by compile-time layout `static_assert`s, seeded PBT suites enforcing `ScenarioHits::requireAll` coverage gates, and cost-guided temporal schedule replay (`hunt_temporal.py`).

## 2. PE Behavioral Conformance Oracles

**R-TEST-2.1** `openal32.dll` MUST pass an automated PE OpenAL 1.1 + `ALC_EXT_EFX` conformance test suite covering error latching, streaming buffer queue FIFO, offset queries, and EFX slot/filter state.

**R-TEST-2.2** `dsound.dll` MUST be qualified against Wine's `dlls/dsound/tests/*` suite executed as a PE behavioral oracle (`MANIFEST.toml`), verifying COM refcounts, `HRESULT`s, circular `Lock`/`Unlock`, `DuplicateSoundBuffer`, DS3D, and `IDirectSoundNotify`.

## 3. Wild Application Qualification

**R-TEST-3.1** Phase 1 wild qualification MUST verify 32-bit *S.T.A.L.K.E.R.: Call of Pripyat* (`snd_targets=32`, `snd_efx on`) for clean startup, zero crashes/dropouts, and complete audio channel activity (`DXCA_TAP_WAV_PATH` non-silent verification).

**R-TEST-3.2** Phase 2 wild qualification MUST verify representative DirectSound 8 / DS3D / EAX titles and middleware-backed titles (Miles, FMOD) under both Rosetta `x86_64` Wine and native `arm64` Wine (`WoW64`/`FEX`).
