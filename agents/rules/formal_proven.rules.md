---
description: Unbounded theorem proving (Lean 4 DxcaCore) hygiene, independent API/wire modeling, and formal-to-code reflection generation
paths:
  - "formal/lean/**"
  - "specs/verification/lean/**"
  - "src/**/generated/**"
  - "scripts/check/verify_lean_*.sh"
  - "scripts/codegen/gen_lean_*.sh"
globs: "{formal/lean/**,specs/verification/lean/**,src/**/generated/**,scripts/check/verify_lean_*.sh,scripts/codegen/gen_lean_*.sh}"
alwaysApply: false
---

# Formal Theorem Proving (`formal_proven.rules.md`)

See [formal.rules.md](formal.rules.md) for overall topology and
[specs/verification/requirements.md](../../specs/verification/requirements.md)
(`R-VERIF-3.*`, `R-VERIF-5.*` meta-contracts; domain formal contracts live in
their owning `specs/<domain>/requirements.md` under `F-<DOMAIN>-*`).

## Pure Lean 4 Hygiene

- Use pure `Init`/`Std` only: zero `Mathlib`, zero network fetches, zero
  `sorry`, `admit`, or custom `axiom` declarations.
- Build with `-DwarningAsError=true` and pass core-only `#print axioms`
  auditing (`propext`, `Classical.choice`, `Quot.sound` only; zero `sorryAx`).
- Keep Lean artifacts strictly dev/test-only: never link Lean libraries or
  runtime symbols into `winedxca.so`, `winedxca.dll`, or any PE audio DLL.

## Independent Semantic & Wire Modeling

- Model Windows audio APIs and binary wire contracts directly from **raw wire
  fields, enum ordinals, byte offsets, and bitmasks** (e.g., `DXCA_FMT_*`,
  `DXHR`/`DXH2`, `DTTS`, `DHTR`, `WBND`/`SDBK`/`XGSF`, `MThd`/RIFF, MIDI 1.0
  status bytes, `DSBCAPS`/lock flags) rather than pre-decoded booleans that
  could hide PE↔Unix decoding drift.
- Prove conservation, round-trip, acyclicity, disjointness, and termination
  theorems against independent mathematical specifications (e.g., PE
  `planPeControlWrite` ↔ Unix `drainStep`, pairwise-disjoint ID intervals,
  inductive DAG reachability) — never restate a C++ expression as both spec and
  proof target.
- Route PE and Unix through shared pure C++ headers (`include/dxca/id_space.h`,
  `src/dxca/protocol/wire_validate.hpp`, `src/dxca/protocol/*_state.hpp`) so
  both sides execute the exact proved decision logic.
- Pair bug-prone boundaries with negative-control theorems or refutation tests
  (e.g., `dxhrV1_v2_magic_disjoint`, `avrt_nonAudio_never_realtime`,
  `oalDeleteBuffer_rejects_attached`, `xaudio2_send_graph_acyclic`).

## Three-Tier Formalization Scope (`R-VERIF-5.3`)

1. **Tier 1 (Lean → `src/dxca/generated/*.generated.hpp` reflection)**:
   Make Lean 4 the single source of truth for finite total decision tables and
   constants (`id_space`, 25-format `DXCA_FMT_*` decode layout, MIDI 1.0
   short-message lengths). Emit zero-overhead C++23 `constexpr` headers using
   only `<array>`/`<cstdint>` (no CoreAudio, ObjC, `<windows.h>`, or Lean FFI)
   and enforce byte-exact zero drift via `--check`.
2. **Tier 2 (`DxcaCore/OracleMain.lean` → `dxca-core-lean-oracle`)**:
   Unbounded state machines, ring/pool planners, circular-cursor arithmetic,
   parsers, and DAG predicates export an executable line-protocol oracle
   checked against live C++ by `dxca-core-lean-differential-spec`,
   `verify_tla_prop_binding.py`, and `hunt_temporal.py`.
3. **Tier 3 (PCM & runtime grounding)**:
   Deterministic offline `renderBlock()` PCM oracles (`tests/native/`), RT
   symbol audits (`dxca-rt-symbols-audit`), Wine conformance/harnesses, and
   wild runs ground floating-point DSP, CoreAudio `AUHAL`, and COM behavior.

## Current Staging Commands

```sh
bash scripts/check/verify_lean_core.sh
meson test -C build dxca-verify-lean-core dxca-core-lean-differential-spec
```

## Explicit Exclusions

Lean 4 proofs do not prove ARM64/x86 hardware weak-memory reordering (memory
ordering fences in `HeadTracker` SeqLock or lock-free rings require C++11/20
acquire/release audit), OS thread scheduling fairness, CoreAudio `AUHAL` driver
internals, floating-point biquad/reverb/HRTF numerical accuracy, or wall-clock
RT callback latency.
