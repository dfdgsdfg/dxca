---
type: "Spec"
title: "Verification Meta-Specification"
description: "First-class 5-stage formal verification loop, 4-tier tri-oracle closed loop, dependency DAG, domain F-* ownership map, and RT-safety enforcement."
tags: [specs, verification, spec]
---

# Verification Meta-Specification

## Overview

Real-time audio bugs (use-after-free on retired PCM slabs, lost doorbell wakes,
cursor tearing, cross-frontend ID collisions, ARM64 SeqLock tearing, or mutex
stalls inside `AUHAL`) cannot be ruled out by listening tests alone. `dxca`
treats formal verification as a first-class engineering pillar (`R-VERIF-5.1`–`5.6`),
unifying unbounded Lean 4 proofs, bounded TLA+ concurrency models, Lean->C++23
reflection, live 9/9 tri-oracle replay, PBT/fuzzing, cost/temporal hunting, and
hard-RT audits. See [requirements](requirements.md), [log](log.md), and
[gap](gap.md).

## Five-Stage Verification Loop & Acyclic DAG (`R-VERIF-5.1`)

```mermaid
flowchart LR
    Spec["1. Spec (specs/<domain>/ R-* + F-<DOMAIN>-*)"]
    Prove["2. Prove (Lean 4 DxcaCore + TLA+ 23 cfgs)"]
    Bind["3. Generate / Bind (generated/*.generated.hpp + @formal-binding)"]
    Falsify["4. Falsify (Differential + 9/9 Tri-Oracle + Ephyra + Temporal Hunt)"]
    Ground["5. Ground (renderBlock PCM Oracle + RT Audit + Wine + Wild)"]

    Spec --> Prove --> Bind --> Falsify --> Ground
```

Strict acyclic ownership: `specs/ -> formal/ -> src/ -> tests/`.
Production code generation (`formal/generator/gen_lean_tables.sh` -> `src/dxca/generated/`,
`gen_wine_bridge.py`, `gen_tla_transition_table.py`) MUST stay completely
separate from test-input generation (`tests/ephyra/`, `scripts/run_suites/hunt_*.py`).
`formal/MANIFEST.toml` is the SSOT consumed by `formal/prove.py` and the thin
orchestration facade `scripts/verify/cli.py` (`.mise.toml` `verify:*` tasks).

## First-Class 4-Tier Tri-Oracle Closed Loop (`R-VERIF-4.1`–`4.2`)

```mermaid
flowchart LR
    Lean["Tier 1: Lean 4 DxcaCore (15 modules / 192 thm)"]
    Oracle["dxca-core-lean-oracle"]
    Gen["Tier 1 Reflection: src/dxca/generated/*.generated.hpp (--check)"]
    Cpp["Production C++ (@formal-binding: protocol/, wire_validate.hpp, id_space.h)"]
    TLA["Tier 2: TLA+ 9 Models / 23 Configs (Safety + Progress + Counterexamples)"]
    Tri["Tier 3: verify_tla_prop_binding.py (9/9 Tri-Oracle Replay)"]
    Hunt["Tier 4: Ephyra PBT / hunt_ephyra.py / hunt_temporal.py + dxca-runtime-hunt"]

    Lean --> Oracle
    Lean -->|"Tier 1 finite tables"| Gen
    Gen --> Cpp
    Oracle <-->|"dxca-core-lean-differential-spec"| Cpp
    Cpp <-->|"gen_tla_transition_table.py + libdxca_ephyra_protocol"| TLA
    TLA -->|"9 TLC Counterexamples"| Tri
    Oracle -->|"Safe Invariant Check"| Tri
    Cpp -->|"Safe PASS vs Mutant FAIL"| Tri
    Cpp --> Hunt
    Oracle -->|"ring-doorbell / epoch-reclaim Step Check"| Hunt
```

## Domain-Owned Formal Obligation Map (`F-<DOMAIN>-*`)

All 15 `DxcaCore` Lean 4 modules (`192` core-axiom theorems, zero `sorryAx`) and
all 9 TLA+ models (`9 safety + 3 progress + 11 counterexamples`) are owned by
their respective domain specs:

| Owning Spec | `F-*` IDs | Lean 4 Module(s) | TLA+ Model(s) | Reflection / Binding Target |
|---|---|---|---|---|
| [bridge/requirements](../bridge/requirements.md) | `F-BRG-1.1`–`1.4` | `ControlRing`, `BridgeRoundTrip`, `PoolAndQueue`, `IdSpace` | `SharedControlRing` | `control_ring_state.hpp`, `wire_validate.hpp`, `id_space.h` (Tier 1 reflection target) |
| [backend/requirements](../backend/requirements.md) | `F-BACK-1.1`–`1.5` | `EpochLifetime`, `VoiceAndSwitch`, `RtRings`, `RtPeripherals`, `WireValidate`, `GraphAndHrir`, `OpenAlAndDspBounds` | `AudioEpochLifetime`, `AudioHotSwitch`, `SharedCaptureRing` | `frontend_protocol_state.hpp`, `mixer_rt.cpp` (Tier 1 25-fmt table), `head_tracker_coremotion.mm`, `auhal_capture.cpp`, `wire_validate.hpp` |
| [openal/requirements](../openal/requirements.md) | `F-OAL-1.1` | `OpenAlAndDspBounds`, `IdSpace` | — | `openal32.cpp`, `id_space.h` |
| [dsound/requirements](../dsound/requirements.md) | `F-DS-1.1` | `CircularCursor` | `AudioCircularCursor` | `dsound_math.hpp`, `control_ring_state.hpp` |
| [wasapi/requirements](../wasapi/requirements.md) | `F-WASAPI-1.1` | `FrontendProtocols` | `WasapiEventRing` | `wasapi_math.hpp`, `frontend_protocol_state.hpp` |
| [xaudio2/requirements](../xaudio2/requirements.md) | `F-XA2-1.1`–`1.3` | `VoiceAndSwitch`, `GraphAndHrir`, `PoolAndQueue`, `AssetCodecs` | `XAudio2VoiceGraph` | `xaudio2_engine.hpp`, `xaudio2_math.hpp`, `xwma_decoder.hpp`, `wire_validate.hpp` |
| [winmm/requirements](../winmm/requirements.md) | `F-WINMM-1.1` | `FrontendProtocols`, `RtPeripherals` | `MidiInFifo` | `coremidi_input.cpp`, `coremidi_output.cpp` (Tier 1 MIDI len table), `wire_validate.hpp` |
| [asio/requirements](../asio/requirements.md) | `F-ASIO-1.1` | `FrontendProtocols` | `AsioDoubleBufferPump` | `asio_core.hpp`, `frontend_protocol_state.hpp` |
| [dmusic/requirements](../dmusic/requirements.md) | `F-DMUS-1.1` | `AssetCodecs`, `UpperStateMachines` | — | `dmusic_core.hpp`, `wire_validate.hpp` |
| [xact/requirements](../xact/requirements.md) | `F-XACT-1.1` | `WireValidate`, `AssetCodecs`, `UpperStateMachines` | — | `xact_core.hpp`, `wire_validate.hpp` |
| [sapi/requirements](../sapi/requirements.md) | `F-SAPI-1.1` | `WireValidate`, `UpperStateMachines` | — | `sapi_core.hpp`, `macos_tts.cpp`, `wire_validate.hpp` |
| [configuration/requirements](../configuration/requirements.md) | `F-CFG-1.1` | `UpperStateMachines` | — | `config_parser.hpp`, `avrt_policy.hpp` |
| [tracing/requirements](../tracing/requirements.md) | `F-TRACE-1.1` | `RtRings` | — | `rt_trace_ring.cpp`, `dxca/tracing.hpp` |

## Hard-RT Enforcement Pipeline (`R-VERIF-2.1`–`2.2`)

1. **Static Symbol Audit (`dxca-rt-symbols-audit`):** Inspect object/Mach-O
   symbol tables rooted at `_dxcaAudioHalRenderCallback` to reject
   `malloc`/`free`/`operator new`/`pthread_mutex_lock`/`os_unfair_lock_lock`/`objc_msgSend`.
2. **Runtime Alloc Guard (`dxca_rt_alloc_guard`):** Thread-local RT-active trap
   around `renderBlock()` in debug unit tests and `AUHAL` debug builds.

## Verification

| Requirement | Verification Target |
|---|---|
| `R-VERIF-1.1`–`1.3` | `verify_tla.sh` (23 configs), `gen_tla_transition_table.py --check`, `check_ephyra_manifest.py` (9 targets) |
| `R-VERIF-2.1`–`2.2` | `dxca-rt-symbols-audit` (`--require-symbol _dxcaAudioHalRenderCallback`) + debug `dxca_rt_alloc_guard` tests |
| `R-VERIF-3.1`–`3.3` | `dxca-verify-lean-core` (`scripts/check/verify_lean_core.sh`, 192 audited theorems, zero `sorryAx`) + `dxca-core-lean-differential-spec` (15 modules) |
| `R-VERIF-4.1`–`4.2` | `dxca-tla-binding-self-test` (live 9/9 `TLA+ <-> C++ <-> Lean 4` tri-oracle replay), `dxca-test-hunt-temporal` (Lean-verified `ring-doorbell`/`epoch-reclaim` + 4 live C++ `runtime-*`), `dxca-test-hunt-ephyra` (9/9 campaign + replay) |
| `R-VERIF-5.1`–`5.6` | `dxca-specs-hygiene-audit`, `dxca-formal-binding-audit` (`check_formal_bindings.py`, 22/22 `F-*` bound), `dxca-lean-tables-check` (`formal/generator/gen_lean_tables.sh --check` on 3 `src/dxca/generated/*.generated.hpp` headers), `formal/prove.py`, `scripts/verify/cli.py all --strict` |
