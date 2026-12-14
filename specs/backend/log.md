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
