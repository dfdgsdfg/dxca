---
description: Bounded concurrency, temporal logic, and model-checking rules (TLA+ / TLC) for protocols, wakeups, liveness, negative controls, and tri-oracle replay
paths:
  - "formal/tla/**"
  - "specs/verification/tla/**"
  - "scripts/check/verify_tla*"
  - "scripts/codegen/gen_tla_*"
globs: "{formal/tla/**,specs/verification/tla/**,scripts/check/verify_tla*,scripts/codegen/gen_tla_*}"
alwaysApply: false
---

# Bounded Temporal Modeling (`formal_temporal.rules.md`)

See [formal.rules.md](formal.rules.md) for overall topology and
[specs/verification/requirements.md](../../specs/verification/requirements.md)
(`R-VERIF-1.*`, `R-VERIF-4.*`, `R-VERIF-5.*`).

## When Temporal Modeling Is Required

Author or update bounded TLA+ / TLC models when a change touches:

- Interleavings of two or more concurrent agents (PE thread, Unix control
  thread, CoreAudio `AUHAL` IOProc, CoreAudio route-change listener, ASIO pump
  thread, CoreMIDI callback).
- Protocols tracked by monotonically advancing counters (`writeByteOffset`,
  `readByteOffset`, `completedRenderEpoch`, `publishedStateEpoch`,
  `playByteOffset`, sequence/generation IDs).
- `SharedControlRing` doorbell handoffs, `AudioEpochLifetime` slab retirement
  and reclamation, `AudioCircularCursor` lock/play overlap, `SharedCaptureRing`
  drop-oldest overrun, `AudioHotSwitch` rate barriers, `WasapiEventRing`
  padding/event progress, `AsioDoubleBufferPump` dispose barriers, `MidiInFifo`
  bounded queuing, or `XAudio2VoiceGraph` teardown guards.

## Safety, Progress & Named Negative Controls

- Separate **admission**, **publication**, **completion**, **observation**, and
  **retirement** as distinct states; restrict order only at real suspension or
  handoff points.
- Every progress claim (`SharedControlRing.progress`,
  `AudioEpochLifetime.progress`, `WasapiEventRing.progress`) MUST state its
  weak-fairness assumptions and pair with a negative control breaking liveness
  or safety.
- Pair every positive safety/progress configuration (`9 safety + 3 progress`)
  with named negative controls (`11` `*.counterexample.cfg`). Verify the exact
  expected invariant/temporal violation — a timeout, syntax error, or a
  negative control turning green is a verification failure.

## Small Domains, Code Binding & 9/9 Tri-Oracle Replay

- Prefer small counterexample-rich domains (`Capacity = 2..4`, `MaxEpoch = 4`,
  `2` voices/buffers) and document finite TLC bounds alongside production
  capacities (`specs/verification/spec.md`) rather than treating bounded search
  as an unbounded proof (unbounded proofs live in [formal_proven.rules.md](formal_proven.rules.md)).
- Bind model transitions to production code:
  - Keep `src/dxca/protocol/control_ring_table.inc` ↔
    `ControlRingTransitionTable.tla` byte-exact via
    `scripts/codegen/gen_tla_transition_table.py --check`.
  - Replay all 9 TLC counterexample traces simultaneously against **both**
    `libdxca_ephyra_protocol.dylib` (safe PASS vs mutant exact `violationCode`
    FAIL) **and** `dxca-core-lean-oracle` (safe invariant preservation) via
    `scripts/check/verify_tla_prop_binding.py` (`R-VERIF-4.1`).
- Recheck model-to-code bindings after any change to `src/dxca/protocol/`.

## Execution & Exclusions

```sh
bash scripts/check/verify_tla.sh --inventory-only
bash scripts/check/verify_tla.sh --skip-if-missing
./scripts/run_python.sh scripts/check/verify_tla_prop_binding.py --offline-traces
meson test -C build dxca-tla-table-check dxca-tla-inventory-audit dxca-tla-binding-self-test
```

Every on-disk `.cfg` must be declared once in `verify_tla.sh` (missing pairs,
duplicates, extras, and count drift fail before TLC). TLA+ / TLC does not prove
hardware weak-memory reordering, allocator behavior, CoreAudio driver
internals, PCM audio fidelity, or RT wall-clock latency.
