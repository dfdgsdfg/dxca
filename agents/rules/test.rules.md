---
description: Select unit, property, fuzz, temporal, and performance evidence for dxca changes
paths:
  - "tests/**"
  - "specs/tests/**"
  - "specs/verification/**"
  - "specs/benchmarks/**"
globs: "{tests/**,specs/tests/**,specs/verification/**,specs/benchmarks/**}"
alwaysApply: false
---

# Test Selection and Failure Investigation

Choose the earliest deterministic verification layer that can observe a change, rather than jumping straight to wild game runs. `dxca` treats its **4-Tier Closed-Loop Tri-Oracle Verification Pyramid (`Lean 4 <-> C++ <-> TLA+ <-> Ephyra/Temporal Hunt`)** as a first-class invariant: proofs, finite-state concurrency models, production C++ code, and cost/fuzz hunters MUST stay machine-linked rather than drifting as isolated artifacts.

## Evidence Order (Closed-Loop Verification Pyramid)

1. **Tier 1 — Unbounded Lean 4 Core Proofs & C++ Differential Oracle (`specs/verification/lean/`):**
   Required whenever changing `SharedControlRing`, `SharedPcmPool`, `SharedCursorTable`, `SharedCaptureRing`, epoch reclamation, wakeups, circular `Lock`/`Unlock` math, untrusted binary boundary validators (`wire_validate.hpp`), shared ID partitioning (`include/dxca/id_space.h`), `HeadTracker` SeqLock, XAudio2 send-graph DAG rules, OpenAL queue refcounts, `MixerRt` PCM/resampler/HRIR index bounds, or hot-switch barriers. Lean changes MUST pass `dxca-verify-lean-core` (zero `sorryAx`, core-only axioms, `-DwarningAsError=true`) and `dxca-core-lean-differential-spec`.
2. **Tier 2 — Bounded TLA+ Concurrency & Liveness (`specs/verification/tla/`):**
   Every concurrent protocol model (`9` safety + `3` progress configs) MUST have a paired negative-control mutation config (`*.counterexample.cfg`, `11` total) and pass `verify_tla.sh` + `gen_tla_transition_table.py --check`.
3. **Tier 3 — Tri-Oracle Closed-Loop Binding (`scripts/check/verify_tla_prop_binding.py`):**
   TLA+ counterexample traces for all 9 models MUST be replayed simultaneously against **both** the C++ protocol C ABI (`libdxca_ephyra_protocol.dylib`: safe PASS vs mutant exact `violationCode` FAIL) **and** `dxca-core-lean-oracle` (proving Lean 4 safe transitions preserve invariants on the exact TLC schedule). `verify_tla_prop_binding.py` auto-discovers `build-ephyra/` and `dxca-core-lean-oracle` when present so `meson test -C build` executes live tri-oracle replay automatically rather than silently skipping.
4. **Tier 4 — Native PBT, Offline PCM Oracle, Ephyra Fuzz & Temporal Hunting (`tests/native/`, `tests/ephyra/`, `scripts/run_suites/`):**
   - DSP changes use `tests/native/support/pcm_oracle.hpp` (`renderBlock()`, RMS/SNR/Goertzel frequency/discontinuity checks).
   - Stateful protocol/queue changes use `tests/native/support/pbt_harness.hpp` (`*_prop_spec.cpp`) with deterministic seeds, independent serial reference oracles, and `ScenarioHits::requireAll` coverage gates.
   - Offline seeded Rust Ephyra drivers (`tests/ephyra/`) and `scripts/run_suites/hunt_ephyra.py` drive the exact `libdxca_ephyra_protocol.dylib` bound in Tier 3, pinning `require_hits!` and deterministic `--replay`.
   - Cost-guided temporal hunting (`scripts/run_suites/hunt_temporal.py`) verifies `ring-doorbell` and `epoch-reclaim` schedules step-by-step against `dxca-core-lean-oracle` (when built) and runs live `AudioSession`/`MixerRt` schedules (`runtime-*`) via `dxca-runtime-hunt` before live CoP (`snd_targets=32`) qualification.

## Replay & Coverage Gate Rules

- A passing property campaign that hits zero instances of a required edge scenario (`ring_full`, `sleep_recheck_abort`, `reclaim_deferred`, `cursor_wrap`, `lock_rejected_overlap`) MUST fail via `requireAll` / `require_hits!`.
- On failure, record `seed`, `case`, `step`, `firstMismatch`, and preserve the concrete trace before shrinking or editing generators.
- Keep normal `meson test -C build` runs free of Cargo or physical audio hardware requirements (`--suite cpu`, `--suite audits`).
