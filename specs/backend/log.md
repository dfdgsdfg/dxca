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
