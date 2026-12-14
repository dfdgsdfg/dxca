---
type: "Spec"
title: "Tests Specification"
description: "Test pyramid, headless offline PCM oracle design, Wine conformance manifest rules, and wild audio verification."
tags: [specs, tests, spec]
---

# Tests Specification

## Overview

`dxca` prioritizes fast, deterministic native Meson tests (`meson test -C build`) over hardware-dependent or timing-flaky audio runs. See [requirements](requirements.md), [log](log.md), and [gap](gap.md).

## Test Pyramid

| Layer | Runner | Requires Wine / Audio HW? | Focus |
|---|---|---|---|
| Native Smoke & ABI | `dxca-smoke` (`tests/native/`) | No / No | `DxcaWireHeader` ABI invariants, fixed-width POD checks |
| Offline PCM Oracle | `tests/native/` (planned) | No / No | `renderBlock()` SNR, harmonic distortion, Doppler pitch shift, EFX tail decay |
| Concurrency Stress | `tests/native/` (planned) | No / No | `SharedControlRing` & `SharedCursorTable` lock-free producer/consumer stress |
| PE Conformance | Wine `MANIFEST.toml` (planned) | Yes / Optional | OpenAL 1.1/EFX suite + Wine `dlls/dsound/tests/*` behavioral oracle |
| Wild Integration | `DXCA_TAP_WAV_PATH` + game launchers | Yes / Optional | CoP `snd_targets=32`, DS3D/EAX games on Rosetta & ARM64 Wine |

## Headless Offline PCM Oracle Design

Because CI runners and background test environments lack reliable physical audio playback verification, `DXCA_TAP_WAV_PATH` (non-RT ring drain) and native `renderBlock()` tests capture deterministic float32 blocks into memory/WAV buffers and verify spectral peak frequency, THD+N/SNR against reference sinewaves, zero NaN/Inf samples, and zero discontinuity impulses across block boundaries.

## Verification

| Requirement | Verification Target |
|---|---|
| `R-TEST-1.1`–`1.2` | `meson test -C build` (`dxca-smoke` active; DSP/ring suites planned) |
| `R-TEST-2.1`–`2.2` | PE OpenAL conformance binary + Wine `dsound` conformance manifest |
| `R-TEST-3.1`–`3.2` | CoP & DS3D/EAX wild qualification runs with non-silent WAV tap checks |
