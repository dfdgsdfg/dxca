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

Choose the earliest deterministic verification layer that can observe a change, rather than jumping straight to wild game runs.

## Evidence Order

1. **Bounded TLA+ safety & progress (`specs/verification/tla/`) and unbounded Lean 4 core proofs (`specs/verification/lean/`):** Required whenever changing `SharedControlRing`, `SharedCursorTable`, `SharedCaptureRing`, epoch reclamation, wakeups, circular `Lock`/`Unlock` math, untrusted binary boundary validators (`wire_validate.hpp`), XAudio2 send-graph rules, or hot-switch barriers. Every positive TLA+ config MUST have a paired negative control (`*.counterexample.cfg`), and Lean changes MUST pass `dxca-verify-lean-core` (zero `sorryAx`, core-only axioms) and `dxca-core-lean-differential-spec`.
2. **Production transition-table & counterexample binding (`scripts/check/verify_tla_prop_binding.py`, `gen_tla_transition_table.py`):** Compare TLC counterexample schedules directly against C++ safe vs mutant protocol models (`src/dxca/protocol/`).
3. **Native unit, offline PCM oracle & property tests (`tests/native/`):**
   - DSP changes use `tests/native/support/pcm_oracle.hpp` (`renderBlock()`, RMS/SNR/Goertzel frequency/discontinuity checks).
   - Stateful protocol/queue changes use `tests/native/support/pbt_harness.hpp` (`*_prop_spec.cpp`) with deterministic seeds, independent serial reference oracles, and `ScenarioHits::requireAll` coverage gates.
4. **Offline seeded Rust Ephyra drivers (`tests/ephyra/`):** Opt-in `-Ddxca_ephyra=true` campaign drivers pinning `require_hits!`, saving minimized traces (`--save-case`), and replaying (`--replay`).
5. **Cost-guided search (`scripts/run_suites/hunt_temporal.py`) & wild runs:** Search legal schedules for doorbell wake or retired-slab cost amplification before live CoP (`snd_targets=32`) qualification.

## Replay & Coverage Gate Rules

- A passing property campaign that hits zero instances of a required edge scenario (`ring_full`, `sleep_recheck_abort`, `reclaim_deferred`, `cursor_wrap`, `lock_rejected_overlap`) MUST fail via `requireAll` / `require_hits!`.
- On failure, record `seed`, `case`, `step`, `firstMismatch`, and preserve the concrete trace before shrinking or editing generators.
- Keep normal `meson test -C build` runs free of Cargo or physical audio hardware requirements (`--suite cpu`, `--suite audits`).
