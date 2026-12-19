---
description: Formal-bound verification, @formal-binding, valid-grammar differential/PBT, malformed fuzzing, and Lean-checked cost/temporal hunting
paths:
  - "tests/verification/**"
  - "scripts/check/verify_tla_prop_binding.py"
  - "scripts/verify/**"
  - "specs/verification/**"
globs: "{tests/verification/**,scripts/check/verify_tla_prop_binding.py,scripts/verify/**}"
alwaysApply: false
---

# Formal-Bound Verification (`verification.rules.md`)

This rule bridges proved models ([formal.rules.md](formal.rules.md)) and
traditional domain/runtime tests ([test.rules.md](test.rules.md)). For real-time
audio DSP, offline PCM oracle, and hard-RT `AUHAL` correctness gates, see
[verification_audio.rules.md](verification_audio.rules.md). It owns
`@formal-binding`, valid-grammar Lean↔C++ differential checks, 9/9 tri-oracle
counterexample replay, malformed/adversarial fuzzing, and cost/temporal hunting.

## Placement Decision Table (`R-VERIF-5.4`)

| What you are building | Placement | Input class / oracle |
|---|---|---|
| Single-domain pure header / stateful PBT | `tests/native/<domain>/*_prop_spec.cpp` | Valid domain histories + independent serial reference + `ScenarioHits::requireAll` (zero Cargo, zero Lean binary) |
| Valid-grammar Lean oracle ↔ live C++ differential check | `tests/verification/property/core_lean_differential_spec.cpp` | Valid boundary & seeded inputs checked against `dxca-core-lean-oracle` across all 15 `DxcaCore` modules |
| 9/9 `TLA+ <-> C++ <-> Lean 4` tri-oracle replay | `scripts/check/verify_tla_prop_binding.py` | TLC counterexample schedules replayed against `libdxca_ephyra_protocol.dylib` (safe PASS vs mutant FAIL) + `dxca-core-lean-oracle` (safe PASS) |
| Seeded Rust Ephyra PBT & paired C ABI campaign hunter | `tests/verification/fuzz/` + `tests/verification/hunt/hunt_ephyra.py` | Opt-in `-Ddxca_ephyra=true` valid & edge schedules pinning `require_hits!` + deterministic `--replay` |
| Malformed / adversarial binary & wire fuzzing | `tests/verification/fuzz/` | Truncated, overflowing, or bad-magic inputs verifying pre-effect rejection & memory safety |
| Cost-guided temporal schedule search | `tests/verification/hunt/{hunt_temporal.py,runtime_hunt_driver.cpp}` + `tests/verification/seeds/profiles/` | Lean-verified `ring-doorbell`/`epoch-reclaim` + 4 live C++ `AudioSession`/`MixerRt` `runtime-*` targets |

- Production code generation (`Lean -> src/dxca/generated/`) MUST never live
  inside `tests/`; `src/` must never depend on `tests/`.

## 1. `@formal-binding` & Differential Specs (`R-VERIF-5.2`)

- Annotate model-bound pure C++ headers under `src/` and `include/dxca/`
  (`id_space.h`, `wire_validate.hpp`, `control_ring_state.hpp`,
  `frontend_protocol_state.hpp`, `dsound_math.hpp`, `wasapi_math.hpp`,
  `xaudio2_math.hpp`, `asio_core.hpp`, `avrt_policy.hpp`, `config_parser.hpp`,
  `dmusic_core.hpp`, `xact_core.hpp`, `sapi_core.hpp`) with `@formal-binding`
  naming the owning `F-<DOMAIN>-*` obligation, Lean module, and/or TLA+ model.
- Drive production C++ headers and `dxca-core-lean-oracle` on identical
  boundary and seeded traces in `dxca-core-lean-differential-spec`. Never
  duplicate production policy formulas inside tests.
- Keep `verify_tla_prop_binding.py` auto-discovering `build-ephyra/` and
  `dxca-core-lean-oracle` so `meson test -C build` executes live 9/9 tri-oracle
  replay automatically whenever artifacts exist (and fails under `--strict` if
  missing).

## 2. Valid-Grammar PBT vs. Malformed Fuzzing (`R-VERIF-5.4`)

- Keep valid-grammar model-bound generators strictly separate from
  malformed-input mutators so oracle mismatches are never conflated with
  expected parser rejections.
- Enforce positive scenario hit counts (`ScenarioHits::requireAll` in C++,
  `require_hits!` in Rust Ephyra): a passing run that never hits required edge
  scenarios (`ring_full`, `sleep_recheck_abort`, `reclaim_deferred`,
  `cursor_wrap`, `lock_rejected_overlap`, `overrun_drop`) MUST fail.
- Keep Cargo/Rust Ephyra drivers isolated from default native and cross-Wine
  builds (`tests/HARNESS_MANIFEST.toml` + `dxca-ephyra-manifest-check` run with
  zero Cargo dependency).
- Minimize every discovered mismatch into a permanent Cargo-free regression
  under `tests/native/` preserving `seed`, `case`, `step`, and `firstMismatch`.

## 3. Cost & Temporal Hunting (`R-VERIF-4.2`)

- Keep **correctness failures**, **hard latency/RT budget violations**, and
  **valid high-cost schedules** strictly separate.
- `hunt_temporal.py` MUST cross-check `ring-doorbell` and `epoch-reclaim`
  schedules step-by-step against `dxca-core-lean-oracle` (when built, reporting
  `leanVerified: true`) alongside the 4 live C++ `runtime-*` targets, and pass
  deterministic `--replay`.
- Coverage-instrumented or differential runs never supply RT timing evidence;
  promote stress seeds into clean release `dxca-bench` / `dxca-fuzz-bench` runs.

## Current Commands

```sh
meson test -C build dxca-verify-lean-core dxca-core-lean-differential-spec dxca-tla-binding-self-test
meson test -C build dxca-ephyra-manifest-check dxca-test-hunt-ephyra dxca-test-hunt-temporal
meson test -C build-ephyra dxca-ephyra-protocol-smoke dxca-tla-binding-self-test dxca-test-hunt-ephyra
```
