---
type: "Spec Log"
title: "Backend Log"
description: "Accepted architectural decisions for CoreAudio AUHAL and the unified DSP engine."
tags: [specs, backend, log]
---

# Backend Log

Append accepted decisions only. Newest at the bottom. See [gap](gap.md) for active gaps.

## [2026-12-14] decision | Isolate all DSP inside deterministic renderBlock() decoupled from AUHAL callbacks

- Context: Testing CoreAudio callbacks directly in headless CI is timing-sensitive and hardware-dependent, while bugs in resamplers, 3D Doppler, or EFX reverb cause audible glitches.
- Decision: Structure all mixing, resampling, spatialization, and reverb as a pure C++23 `DspMixer::renderBlock()` transform with zero CoreAudio headers; keep `AUHAL` as a thin OS I/O adapter.
- Consequences: Enables deterministic RMS/SNR/phase unit tests in `meson test` without audio hardware and cleanly separates RT callback safety from DSP correctness.

## [2026-12-18] decision | Resolve Q-BACK-1 with selectable fast / embedded KEMAR HRIR / epoch-gated SOFA profiles

- Context: The current `DXCA_HRTF=auto` head-shadow filter cues left/right ITD/ILD cheaply but lacks front/back and elevation localization (`Q-BACK-1`).
- Decision: Keep `fast` as default for zero CPU regression, embed a compact MIT/public-domain minimum-phase KEMAR HRIR table (`hrtf_profile = kemar`), and allow custom `.sofa` tables loaded cold on the control thread and swapped atomically behind `completedRenderEpoch`.
- Consequences: Resolves `Q-BACK-1` cleanly without touching RT allocation constraints or hard-wiring large acoustic datasets when `fast` is used.

## [2026-12-18] decision | Isolate CoreMotion head tracking on a non-RT adapter publishing atomic quaternions

- Context: `CMHeadphoneMotionManager` uses Objective-C delegates and cannot run in PE code or inside `AUHAL` render callbacks, while pre-mixed desktop audio cannot rotate individual 3D game voices.
- Decision: Run `CMHeadphoneMotionManager` in an isolated non-RT ObjC++ helper inside `winedxca.so` (`head_tracking`) that publishes a lock-free rotation quaternion composed onto `MixerRt`'s 3D listener basis.
- Consequences: Enables true AirPods head tracking for OpenAL/DS3D/X3DAudio titles while keeping `dxca_auhal_ioproc_rt` 100% free of Objective-C symbols.

## [2026-12-18] decision | Keep SOFA/HDF5 parsing out-of-process via DXHR v2 offline conversion and bake minimum-phase/ITD-split tables for NEON RT convolution

- Context: Direct `.sofa` (AES69) ingestion requires HDF5/zlib (`libmysofa`), linear-phase HRIR interpolation introduces comb-filtering under head rotation, and scalar 32/64-tap FIR convolution needs vectorization plus crossfading at 128 voices.
- Decision: Standardize `DXHR` v2 (`32`/`64` minimum-phase taps, `-90°..+90°` elevation axis, fractional ITD) produced offline by `scripts/tools/sofa_to_dxhr.py`, replace the analytical default `kemar` table with a pre-baked measured dataset, crossfade runtime transitions, and vectorize FIR with ARM64 NEON.
- Consequences: Preserves `winedxca.so`'s minimal install_name dependencies and strict RT budget while delivering measured/personalized binaural accuracy.

## [2026-12-19] decision | Use distinct `"DXH2"` magic for DXHR v2 to eliminate v1 sample-rate overlap

- Context: Formal verification of `DXHR` v1/v2 discrimination (`DxcaCore.GraphAndHrir`) revealed that packing `uint16_t version = 2` and `uint16_t flags` at offset `4` under the shared `"DXHR"` magic yields little-endian 32-bit values `65538` (`flags=1`) and `131074` (`flags=2`), which collide with legacy v1 `sampleRate` `[8000..192000]`.
- Decision: Assign distinct `"DXH2"` (`0x32485844`) magic to `DXHR` v2 while preserving `"DXHR"` (`0x52485844`) for legacy v1.
- Consequences: Provably disjoint v1/v2 detection (`dxhrV1_v2_magic_disjoint`) for all flag combinations and sample rates before `sofa_to_dxhr.py` implementation.
