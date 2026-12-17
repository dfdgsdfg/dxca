---
type: "Spec Log"
title: "Verification Log"
description: "Accepted architectural decisions for formal verification and RT safety."
tags: [specs, verification, log]
---

# Verification Log

Append accepted decisions only. Newest at the bottom. See [gap](gap.md) for active gaps.

## [2026-12-17] decision | Bind property-based and cost-guided temporal hunters to real AudioSession and MixerRt execution

- Context: Previously, `dxca-control-ring-prop-spec`, `hunt_temporal.py`, and Ephyra (`tests/ephyra/`) tested only abstract C++ protocol models (`src/dxca/protocol/`) and Python simulators rather than production byte-ring, epoch-reclamation, and EFX/FDN DSP implementations. To test the real runtime paths directly, we added `AudioSession::createSteppable()` (`src/dxca/runtime/audio_session.{hpp,cpp}`), two production property suites (`tests/native/runtime/runtime_ring_prop_spec.cpp` and `tests/native/dsp/mixer_efx_prop_spec.cpp`), and the native temporal evaluator `dxca-runtime-hunt` (`tests/native/runtime/runtime_hunt_driver.cpp`) wired into `scripts/run_suites/hunt_temporal.py` and `agents/skills/workload-hunt/assets/cop-openal.json`.
- Bugs caught & fixed: On its very first run (`seed=0x4458434145465831`, `case=0`, `step=14`), `dxca-mixer-efx-prop-spec` exposed two real bugs in `src/dxca/dsp/mixer_rt.cpp`: (1) `clampFloat(v, lo, hi)` returned `NaN` because `NaN < lo` and `NaN > hi` are both `false` — letting `NaN`/`Inf` EFX/filter parameters poison `BiquadFilter::configure`, `FdnReverbState::processBlock`, `dcEst`, and `softClip(NaN)` indefinitely (`!(v >= lo)` + `std::isfinite` guards in `clampFloat`/`flushDenormal`/`softClip` fixed it); (2) `SetEfxSlot` / `renderBlock` lacked bounds clamping/checking on `slot.effectId < kMaxEfxEffects` (potentially reading out of bounds on `effects_[eid]`).
- Evidence:
  - `dxca-runtime-ring-prop-spec`: 64 valid randomized byte-ring cases (`512 B` `SharedControlRing` x 120 steps) + 32 malformed-packet recovery cases passed with `0` dropped valid packets, `0` RT allocation violations, and full `ScenarioHits::requireAll` coverage (`wrap8b=95`, `wrapNop=245`, `backpressure=836`, `sleepAbort=38`, `sleepWake=85`, `epochReclaimed=205`, `efxRenders=972`, `malformedRecovered=32`).
  - `dxca-mixer-efx-prop-spec`: 96 randomized multi-format (`MONO8/16/24/32/F32 + NaN/Inf`, `STEREO16`, `QUAD16`, `51CHN16`, `71CHN16`) x 80 steps passed with `0` RT alloc violations, `0` non-finite samples, monotonic `completedRenderEpoch`, and `ScenarioHits::requireAll` coverage (`advEfx=161`, `biquad=550`, `queueDrain=6`, `loopWrap=7631`, `doppler=163`, `rateSwitch=502`, `tailDecay=6`).
  - `hunt_temporal.py` (`--cases 256 --workload-profile agents/skills/workload-hunt/assets/cop-openal.json`): `runtime-ring-wrap` found and deterministically replayed a minimized 15-step schedule hitting `excess=24` (`ring_wraps=2`, `wrap_pad_8b=1`, `ring_stalls=2`, `wakes_actual=0` vs `wakes_eager=16`, `dropped=0`); `runtime-epoch-efx` found and replayed a minimized 15-step schedule driving `peak_retired=13`, `reclaimed=13`, `leaked=0`, `dropped=0`.
- Decision: Standardize `AudioSession::createSteppable` + `dxca-runtime-hunt` as the real-runtime PBT and cost-guided temporal hunting seam alongside the existing TLA+ model checks.
- Consequences: `R-VERIF-1.1`..`1.3` and `R-TEST-1.1`..`1.2` now directly exercise real PE/Unix byte rings, slab retirement epochs, biquads, and FDN reverb DSP on every `meson test -C build` run; Phase 2 work extends `dxca-runtime-hunt` / `MANIFEST.toml` when `dsound.dll` lands.
