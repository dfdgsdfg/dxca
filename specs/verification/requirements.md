---
type: "Spec Requirements"
title: "Verification Meta-Requirements"
description: "Meta-only formal verification policy: 5-stage loop, F-<DOMAIN>-* ownership, Lean 4 / TLA+ hygiene, reflection, 9/9 tri-oracle replay, and RT-safety audits."
tags: [specs, verification, requirements]
---

# Verification Meta-Requirements

`specs/verification/` is **meta-only** (`R-VERIF-5.1`): it defines methodology,
evidence ladders, toolchain hygiene, reflection and binding contracts, tri-oracle
replay, hunting discipline, and CI strictness. Domain-specific machine-checked
proof obligations live in their owning `specs/<domain>/requirements.md` under
the independent `F-<DOMAIN>-<N>.<M>` prefix.

## 1. Bounded TLA+ Concurrency & Liveness Policy

**R-VERIF-1.1** Bounded TLA+ models MUST declare explicit safety invariants,
weak-fair progress properties where liveness is claimed, and named
negative-control counterexample configs (`*.counterexample.cfg`) for every
modeled concurrency protocol.

**R-VERIF-1.2** Extracted C++->TLA+ transition tables
(`src/dxca/protocol/control_ring_table.inc` -> `ControlRingTransitionTable.tla`)
MUST stay byte-exact via `gen_tla_transition_table.py --check`, and every
on-disk `.cfg` MUST be registered once in `scripts/check/verify_tla.sh`.

**R-VERIF-1.3** Opt-in seeded Rust Ephyra drivers (`tests/verification/fuzz/MANIFEST.toml`)
MUST remain decoupled from external crate networks and default builds, enforce
`require_hits!` coverage gates, and preserve minimized traces under ignored
`tests/verification/fuzz/out/`.

## 2. Real-Time IOProc Safety Audits

**R-VERIF-2.1** Automated symbol/binary audits MUST verify that the compiled
`AUHAL` render callback entry point and its transitive DSP callees do not
reference heap allocators (`malloc`, `calloc`, `realloc`, `free`,
`operator new`), blocking locks (`pthread_mutex_lock`, `os_unfair_lock_lock`),
or Objective-C dispatch (`objc_msgSend`).

**R-VERIF-2.2** Debug builds (`dxca_rt_alloc_guard`) MUST trap or fail tests
immediately if any heap allocation occurs while executing inside the RT render
scope.

## 3. Unbounded Lean 4 Core Proof & Differential Policy

**R-VERIF-3.1** The `DxcaCore` Lean 4 proof package (`Lean 4.37.1`,
`-DwarningAsError=true`) MUST use pure `Init`/`Std` only (zero `Mathlib`, zero
network fetches, zero `sorry`, zero `admit`, zero custom `axiom`), depend only
on core axioms (`propext`, `Classical.choice`, `Quot.sound`; zero `sorryAx`),
and remain strictly dev/test-only (never linked into `winedxca.so`,
`winedxca.dll`, or any PE audio DLL).

**R-VERIF-3.2** `scripts/check/verify_lean_core.sh` (`dxca-verify-lean-core`)
MUST build all `DxcaCore` modules and `dxca-core-lean-oracle`, audit
`DxcaCore/AxiomAudit.lean` for core-only axioms (`>= 190` theorems), smoke-test
the oracle line protocol, and exit `77` locally when `lake` is absent (unless
`--strict` is passed per `R-VERIF-5.6`).

**R-VERIF-3.3** Production C++ protocol state machines (`src/dxca/protocol/`),
boundary validators (`wire_validate.hpp`), shared ID constants (`id_space.h`),
and domain discrete math headers MUST be differentially cross-checked against
`dxca-core-lean-oracle` via `dxca-core-lean-differential-spec`.

## 4. First-Class Tri-Oracle Closed-Loop Binding & Lean-Checked Hunting

**R-VERIF-4.1** `scripts/check/verify_tla_prop_binding.py`
(`dxca-tla-binding-self-test`) MUST close the direct
`TLA+ <-> C++ <-> Lean 4` loop across all 9 TLA+ models: every parsed TLC
counterexample trace MUST replay simultaneously against both
`libdxca_ephyra_protocol.dylib` (safe PASS vs unsafe mutant exact
`violationCode` FAIL) and `dxca-core-lean-oracle` (verifying Lean 4 safe
transitions preserve invariants on the exact TLC schedule). Both artifacts MUST
be auto-discovered from default build paths when present so
`meson test -C build` runs live tri-oracle replay without manual flags.

**R-VERIF-4.2** Cost-guided temporal hunting (`tests/verification/hunt/hunt_temporal.py`)
MUST validate `ring-doorbell` and `epoch-reclaim` schedules step-by-step
against `dxca-core-lean-oracle` (auto-discovered when built) alongside the 4
live C++ `AudioSession`/`MixerRt` targets (`runtime-*`), and
`tests/verification/hunt/hunt_ephyra.py` MUST cross-check all 9 protocol targets
against `libdxca_ephyra_protocol.dylib` with deterministic `--replay`.

## 5. First-Class Formal Architecture & Reflection Policy

**R-VERIF-5.1** `specs/verification/` MUST remain meta-only. Every domain-owned
machine-checked proof or reflection obligation MUST live in its owning
`specs/<domain>/requirements.md` under the independent `F-<DOMAIN>-<N>.<M>`
prefix, tracing to functional `R-*` requirement(s), naming its Lean/TLA+
artifact, and declaring explicit exclusions.

**R-VERIF-5.2** Model-bound pure C++ headers under `src/` and `include/dxca/`
MUST carry `@formal-binding` annotations referencing their owning
`F-<DOMAIN>-*` ID(s), Lean module, and/or TLA+ model, and MUST stay synced via
automated check scripts.

**R-VERIF-5.3** Finite total decision tables proved in Lean 4 (shared frontend
ID partitions, 25-format `DXCA_FMT_*` decode layout, and MIDI 1.0 short-message
length table) SHOULD be emitted from Lean 4 as checked-in, zero-dependency
C++23 `constexpr` headers (`src/dxca/generated/*.generated.hpp` with PE-safe
standard-only includes) verified byte-exact by a `--check` drift gate.

**R-VERIF-5.4** Formal-bound verification MUST keep valid-grammar differential
and PBT checks strictly separate from malformed/adversarial fuzzing and
cost-guided hunting so oracle mismatches, expected parser rejections, and valid
high-cost schedules are never conflated.

**R-VERIF-5.5** `dxca` uses **Lean 4 + TLA+** exclusively for formal modeling
(standalone SMT verifiers such as Dafny/Boogie, LLVM Alive2, and `z3-solver`
are explicitly not adopted).

**R-VERIF-5.6** Verification runners (`verify_lean_core.sh`,
`verify_tla_prop_binding.py`, `verify_tla.sh`, and any Lean reflection `--check`
script) MUST support a `--strict` mode for CI/release gates that fails (never
exits `77` or skips) whenever toolchains, `dxca-core-lean-oracle`,
`libdxca_ephyra_protocol.dylib`, or generated tables are missing or drifted.
