---
description: First-class formal modeling architecture, dependency DAG, generator/generated symmetry, meta-spec vs. domain ownership, and formal sub-rule router
paths:
  - "formal/**"
  - "specs/**"
  - "src/**/generated/**"
  - "scripts/check/verify_*"
  - "scripts/codegen/gen_lean_*"
  - "scripts/codegen/gen_tla_*"
globs: "{formal/**,specs/verification/**,src/**/generated/**,scripts/check/verify_*,scripts/codegen/gen_{lean,tla}_*}"
alwaysApply: false
---

# First-Class Formal Modeling (`formal*.rules.md`)

Formal modeling is a primary engineering pillar of **dxca**, not an optional lint
pass. Normative meta-contracts live in
[specs/verification/requirements.md](../../specs/verification/requirements.md)
(`R-VERIF-5.1`–`5.6`) and
[specs/verification/spec.md](../../specs/verification/spec.md).

## Sub-Rule Router

| Rule file | Owns |
|---|---|
| [formal_proven.rules.md](formal_proven.rules.md) | Unbounded theorem proving and formal-to-code reflection (Lean 4 `DxcaCore`: `Init`/`Std` hygiene, independent API/wire modeling, Tier 1 `*.generated.hpp` reflection, Tier 2 executable oracles) |
| [formal_temporal.rules.md](formal_temporal.rules.md) | Bounded concurrency, temporal logic, and model checking (TLA+ / TLC: safety, weak-fair progress, named negative controls, `ControlRingTransitionTable.tla` parity, 9/9 tri-oracle replay) |
| *(not adopted: standalone SMT / Alive2 / Z3)* | Standalone SMT verifiers (Dafny/Boogie), LLVM `Alive2`, and `z3-solver` are **not** adopted (`dxca` has no shader SSA IR optimizer). Formal modeling uses **Lean 4 + TLA+** exclusively. |

For formal-bound differential checks, `@formal-binding`, valid-grammar PBT,
malformed fuzzing, and cost/temporal hunting, see
[verification.rules.md](verification.rules.md). For traditional domain unit,
offline PCM oracle, Wine conformance, and wild tests, see
[test.rules.md](test.rules.md).

## Five-Stage Verification Loop

Follow the unidirectional evidence loop for every ring, lifetime, cursor,
binary-framing, ID-partition, voice-graph, queue, or RT-indexing change:

```text
Spec (WHAT) -> Prove (MODEL) -> Generate / Bind (CODE) -> Falsify (VERIFY) -> Ground (PCM/WINE/WILD)
```

1. **Spec (`specs/<domain>/`)**: Define serial/reference semantics, observable
   `R-*` contracts, machine-checked `F-<DOMAIN>-*` obligations, and explicit
   exclusions in the owning domain spec.
2. **Prove (`specs/verification/{lean,tla}` / target `formal/`)**: Prove
   unbounded parametric safety/bounds ([formal_proven.rules.md](formal_proven.rules.md))
   and bounded concurrency/liveness + negative controls
   ([formal_temporal.rules.md](formal_temporal.rules.md)).
3. **Generate / Bind (`src/dxca/generated/`, `@formal-binding`)**: Emit finite
   total tables from proved Lean models into checked-in C++23 `constexpr`
   headers and share pure decision headers (`src/dxca/protocol/`) across PE,
   Unix, and tests.
4. **Falsify (`tests/native/verification/`, `tests/ephyra/`, `scripts/run_suites/hunt_*.py`)**:
   Run executable Lean↔C++ differential oracles, 9/9 `TLA+ <-> C++ <-> Lean 4`
   tri-oracle counterexample replay, domain PBT (`requireAll`), Ephyra fuzzing,
   and Lean-checked temporal/cost hunts ([verification.rules.md](verification.rules.md)).
5. **Ground (`tests/native/` PCM oracles, `tests/conformance/`, `experiments/`)**:
   Verify concrete PCM SNR/RMS/frequency parity via `renderBlock()`, RT symbol
   hygiene (`dxca-rt-symbols-audit`), Wine PE conformance/harnesses, and wild
   app audio stability ([test.rules.md](test.rules.md),
   [realtime_audio_correctness.rules.md](realtime_audio_correctness.rules.md)).

## Dependency DAG & Directory Ownership

Enforce the strict acyclic flow `specs/ -> formal/ -> src/ -> tests/` (never
reverse-include across layers):

| Pillar | Owns | Must NOT own |
|---|---|---|
| `specs/` | Pure Markdown normative specs, `R-*` & `F-<DOMAIN>-*` obligations, gap trackers, and ADRs | Test-input fuzz generators or runtime libraries |
| `specs/verification/{lean,tla}` *(target `formal/`)* | `DxcaCore` Lean 4 proof modules, executable `dxca-core-lean-oracle`, Lean reflection generator, TLA+ models/configs (`9 safety + 3 progress + 11 counterexamples`) | Runtime DLL/SO linkage, test-input fuzz generators |
| `src/dxca/generated/` *(target)* | Checked-in Lean-generated C++23 `constexpr` headers (`id_space`, 25-format PCM layout, MIDI status length) safe for both PE and Unix | Hand-edits, CoreAudio/ObjC/Windows headers, or Lean FFI |
| `tests/native/<domain>/` | Domain-scoped unit tests, offline PCM oracles (`renderBlock()`), and domain PBT (`*_prop_spec.cpp`) | Production code generators (`src/` must never depend on `tests/`) |
| `tests/native/verification/` + `tests/ephyra/` + `scripts/run_suites/hunt_*.py` | Cross-cutting valid-grammar Lean↔C++ differential specs, 9/9 tri-oracle replay, Ephyra C ABI/Rust PBT, malformed fuzzing, and cost/temporal hunters | Production code generators |
| `experiments/` | Wild & PE workload catalogue (`CATALOGUE.toml`) and A/B harness runner | Unit/differential test ownership |

## Generating-Source Rule (`generator` ↔ `generated`)

Keep generator classes strictly separated:

- **Formal-to-code reflection (Lean → `src/dxca/generated/*.generated.hpp` and `scripts/codegen/gen_tla_transition_table.py` → `ControlRingTransitionTable.tla`)**:
  Never hand-edit generated outputs; regenerate and pass byte-exact `--check`
  drift verification.
- **Test-input generation (`tests/ephyra/`, `scripts/run_suites/hunt_*.py`)**:
  Synthesizes valid/malformed runtime traces, shrunk witnesses, and workload
  schedules consumed by differential, fuzz, and hunt runners.
- **Wine bridge ABI codegen (`scripts/codegen/gen_wine_bridge.py`)**:
  Reserved strictly for `include/dxca/audio_c.h` → build-tree
  `winedxca_bridge*.generated.*`.

## Meta-Spec vs. Domain-Owned Formal Specs

- **`specs/verification/` is meta-only (`R-VERIF-5.1`)**: author methodology,
  evidence ladders, tri-oracle loop contracts, binding conventions, reflection
  hygiene, and CI strictness rules there.
- **Independent `F-<DOMAIN>-<N>.<M>` formal obligation prefix**: every
  domain-owned formal proof obligation in `specs/<domain>/requirements.md` MUST
  use the independent `F-<DOMAIN>-<N>.<M>` prefix (`F-BRG-*`, `F-BACK-*`,
  `F-OAL-*`, `F-DS-*`, `F-WASAPI-*`, `F-XA2-*`, `F-WINMM-*`, `F-ASIO-*`,
  `F-DMUS-*`, `F-XACT-*`, `F-SAPI-*`, `F-CFG-*`, `F-TRACE-*`) rather than
  overloading functional `R-*` or appending unbounded `R-VERIF-*` IDs. Every
  `F-*` obligation must trace to its functional `R-*` requirement(s), declare
  its proof/reflection mechanism, and state explicit exclusions.
- Do not renumber legacy `R-VERIF-1`–`4` IDs.

## CI Strictness & Current Staging Paths

- Local developer runs may exit `77` (Meson SKIP) when optional toolchains
  (`lake`, TLC) are absent. CI and `--strict` gates MUST fail on missing
  toolchains, axiom violations, negative-control regressions, tri-oracle
  skips, or `generated/` drift (`R-VERIF-5.6`).
- **Staging note:** Formal packages currently reside under
  `specs/verification/{lean,tla}` and are verified by
  `scripts/check/verify_lean_core.sh`, `scripts/check/verify_tla.sh`, and
  `scripts/check/verify_tla_prop_binding.py` while items tracked in
  [specs/verification/gap.md](../../specs/verification/gap.md) complete.
