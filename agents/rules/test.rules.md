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

- For unbounded Lean 4 proofs, TLA+ models, and Lean→C++23 `generated/` reflection, see [formal.rules.md](formal.rules.md) (`formal_proven.rules.md`, `formal_temporal.rules.md`).
- For `@formal-binding`, Lean↔C++ differential specs, 9/9 tri-oracle counterexample replay, Ephyra fuzzing, and cost/temporal hunting, see [verification.rules.md](verification.rules.md).
- For hard-RT DSP, offline PCM oracles, and `AUHAL` symbol/alloc audits, see [realtime_audio_correctness.rules.md](realtime_audio_correctness.rules.md).

## Traditional Domain & Runtime Evidence Order

1. **Formal & formal-bound layers first:** Run `dxca-verify-lean-core`, `dxca-core-lean-differential-spec`, and `dxca-tla-binding-self-test` before debugging runtime symptoms when protocols, rings, cursors, wire parsers, or ID spaces changed.
2. **Native unit & offline PCM oracle tests (`tests/native/`):**
   - DSP changes use `tests/native/support/pcm_oracle.hpp` (`renderBlock()`, RMS/SNR/Goertzel frequency/discontinuity checks).
   - Single-domain stateful changes use `tests/native/support/pbt_harness.hpp` (`*_prop_spec.cpp`) with deterministic seeds, serial reference oracles, and `ScenarioHits::requireAll`.
3. **RT safety & hygiene audits:** `dxca-rt-symbols-audit`, `dxca-pe-boundary-audit`, `dxca-specs-hygiene-audit`, `dxca-code-style-audit`, `dxca-harness-manifest-check`, `dxca-bench-gate`, `dxca-fuzz-bench-gate`.
4. **Wine PE conformance & workload harnesses (`tests/conformance/`, `tests/integration/`):** Verify COM/HRESULT parity, vtables, and zero-underrun `AUHAL` audio under Wine before running full titles.
5. **Wild runs (`experiments/CATALOGUE.toml`):** Final A/B qualification on real games (e.g., S.T.A.L.K.E.R. CoP `snd_targets=32`, SFIV, Unigine Heaven) with `audiotrace` / `xctrace`.

## Replay & Isolation Rules

- A passing property campaign that hits zero instances of a required edge scenario MUST fail via `requireAll` / `require_hits!`.
- On failure, record `seed`, `case`, `step`, `firstMismatch`, and preserve the concrete trace before shrinking or editing generators.
- Keep normal `meson test -C build` runs free of Cargo or physical audio hardware requirements (`--suite cpu`, `--suite audits`).
