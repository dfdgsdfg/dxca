# `tests/verification/`

Formal-bound verification harnesses bridging `formal/` (`DxcaCore` Lean 4 proofs
and TLA+ models) with production C++ code under `src/` and `include/`:

- `property/core_lean_differential_spec.cpp` — live valid-grammar Lean 4 ↔ C++
  differential oracle suite (`dxca-core-lean-differential-spec`) covering all 15
  `DxcaCore` modules.

Related cross-cutting drivers:
- `tests/ephyra/` — opt-in `-Ddxca_ephyra=true` C ABI & Rust PBT drivers (`libdxca_ephyra_protocol.dylib`).
- `scripts/check/verify_tla_prop_binding.py` — 9/9 `TLA+ <-> C++ <-> Lean 4` tri-oracle counterexample replay.
- `scripts/run_suites/hunt_ephyra.py` & `scripts/run_suites/hunt_temporal.py` — cost & temporal schedule hunters.
