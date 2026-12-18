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

## [2026-12-17] decision | Qualify CoP xrSound.dll behavioral state machine via dual native and Wine PE property-based generators

- Context: Derived a clean-room behavioral generator directly from CoP's `xrSound.dll` (`31` `OpenAL32.dll` IAT imports + `DSPROPSETID_EAX20_ListenerProperties` props `2..15`) and ran it at both layers: natively on `AudioSession::createSteppable()` (`tests/native/runtime/cop_xrsound_prop_spec.cpp`) and end-to-end across PE `openal32.dll` -> `winedxca.dll` -> ARM64 `winedxca.so` under `hadron-0.4.1` (`tests/integration/cop_xrsound_pbt_x86.cpp`).
- Evidence:
  - `dxca-cop-xrsound-prop-spec` (24 randomized cases x 150 steps across 32 streaming targets x 3 `MONO16`/`STEREO16` buffers): passed with `0` RT allocation violations, `0` dropped packets, exact FIFO order preservation, `stop + AL_BUFFER=0` `AL_INITIAL` transitions, and zero leaked slabs (`starts=457`, `refills=207`, `underruns=41`, `rewinds=113`, `stopInitial=83`, `eaxSwitches=346`, `reclaimed=170`).
  - `cop_xrsound_pbt_x86.exe` under `hadron-0.4.1`: passed `OpenALDeviceList::Enumerate` (`devs=2`), `EAXTestSupport` immediate + deferred probes (`2..15`), `NaN` validation, 240 randomized ticks across 32 targets (`starts=137`, `refills=572`, `underruns=98`, `rewinds=127`, `stopInitial=121`, `eaxCommits=20`), zero-syscall polling burst, and clean `_destroy` (`bridge_unix_calls=1831`, `ring_packets_sent=5407`, `cursor_atomic_polls=1828`, `rt_underruns=0`, `epoch_reclaimed_slabs=1268`, `control_ring_stalls=0`, `control_ring_coalesced=4798`).
- Decision: Keep `dxca-cop-xrsound-prop-spec` in the default `meson test -C build` gate and `cop_xrsound_pbt_x86.exe` in the PE integration suite alongside `openal_probe_x86.exe` and `openal_efx_bench_x86.exe`.
- Consequences: Regression risk on any future `openal32.dll` / `MixerRt` / bridge refactor breaking CoP's OpenAL/EAX state transitions is caught deterministically before live game runs.

## [2026-12-18] decision | Extend TLA+, Ephyra 9-target PBT/hunter, frontend requireAll PBT, and runtime temporal hunter to all new frontends

- Context: Formal TLA+, Ephyra Rust/C++ protocol PBT, and temporal hunting previously covered only core ring/epoch/cursor protocols and OpenAL/CoP workloads, leaving `SharedCaptureRing`, `AudioHotSwitch`, WASAPI (`mmdevapi.dll`), `xaudio2_*`, `dxcaasio.dll`, `CoreMidiInput`, and `avrt.dll` without formal counterexample replay, production `requireAll` PBTs, or runtime hunters.
- Decision: Add 4 finite TLA+ specs (`WasapiEventRing`, `AsioDoubleBufferPump`, `MidiInFifo`, `XAudio2VoiceGraph` -> 23 TLC configs total), implement 6 pure-POD C++ mirrors (`src/dxca/protocol/frontend_protocol_state.{hpp,cpp}` in `dxca_protocol_rt_lib`), extend `tests/ephyra/` and `verify_tla_prop_binding.py` + `hunt_ephyra.py` from 3 to 9 targets, add `dxca-frontends-prop-spec` (`tests/native/frontends/frontends_prop_spec.cpp` across all 25 required scenarios), and add `runtime-asio-pump` and `runtime-wasapi-xaudio2` targets in `runtime_hunt_driver.cpp` + `hunt_temporal.py`.
- Consequences: All 23 TLC configs, 9/9 TLC<->C++ counterexample replays, 9 Ephyra Rust PBT binaries & `hunt_ephyra.py` targets, `dxca-frontends-prop-spec`, `dxca-rt-symbols-audit`, and `hunt_temporal.py` pass deterministically across native and `build-ephyra` trees.
