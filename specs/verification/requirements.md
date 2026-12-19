---
type: "Spec Requirements"
title: "Verification Requirements"
description: "TLA+ formal models for lock-free rings/cursors/epoch reclamation and static/runtime RT-IOProc safety audits."
tags: [specs, verification, requirements]
---

# Verification Requirements

Defines formal concurrency models and real-time safety enforcement for `dxca`.

## 1. TLA+ Concurrency Models

**R-VERIF-1.1** `specs/verification/` MUST maintain TLA+ models with explicit safety invariants, liveness/progress properties, and negative-control counterexample configs for:

- `SharedControlRing` + conditional doorbell wake (no lost wakeups, no overwrite of unread slots, `EventuallyDrained` progress).
- `SharedCursorTable` + `dsound` circular `Lock`/`Unlock` cursor monotonicity (no play-cursor regression, safe write lead preserved).
- Audio RT epoch-waterline reclamation (`completedRenderEpoch` strictly precedes slab/voice reuse; zero use-after-free while IOProc reads; `EventuallyReclaimed` progress).

**R-VERIF-1.2** Doorbell transition tables MUST stay synced between C++ (`src/dxca/protocol/control_ring_table.inc`) and TLA+ (`ControlRingTransitionTable.tla`) via `gen_tla_transition_table.py --check`, and TLC counterexamples MUST replay deterministically against the C++ safe vs mutant protocol models (`verify_tla_prop_binding.py`).

**R-VERIF-1.3** Opt-in seeded Ephyra drivers (`tests/ephyra/MANIFEST.toml`) MUST remain decoupled from external crate networks, enforce `require_hits!` coverage gates, and preserve minimized traces under ignored `tests/ephyra/out/`.

## 2. Real-Time IOProc Safety Audits

**R-VERIF-2.1** Automated symbol/binary audits MUST verify that the compiled `AUHAL` render callback entry point and its transitive DSP callees do not reference heap allocators (`malloc`, `calloc`, `realloc`, `free`, `operator new`), blocking locks (`pthread_mutex_lock`, `os_unfair_lock_lock`), or Objective-C dispatch (`objc_msgSend`).

**R-VERIF-2.2** Debug builds (`dxca_rt_alloc_guard`) MUST trap or fail tests immediately if any heap allocation occurs while executing inside the RT render scope.

## 3. Unbounded Lean 4 Core Proofs and Differential Oracle

**R-VERIF-3.1** `specs/verification/lean/` (`DxcaCore`, Lean 4.37.1, `-DwarningAsError=true`) MUST prove unbounded safety invariants with zero `sorry`, zero `admit`, and core-only axioms (`propext`, `Classical.choice`, `Quot.sound`) for:

- Unbounded ring, circular-cursor, epoch, and frontend protocols covering all 9 TLA+ models (`ControlRing` doorbell + byte-ring `drainStep` bounds/progress, DirectSound 2-segment `computeCircularLockSlices` + `circularOffsetCrossed` + `CircularCursor`, `EpochLifetime`, `SharedCaptureRing`, `WasapiEventRing` + `hnsToFrames`/`framesToHns`, `AsioDoubleBufferPump` + `AsioSplit64`/`clampBufferFrames`, and `MidiInFifo`).
- Cross-boundary binary header/framing and asset/codec validators (`WireValidate`: `DXHR` v1/v2, `DTTS` v1, `DHTR` v1, XACT `WBND`; `AssetCodecs`: XACT `SDBK`/`XGSF`/packed format/64-bit table slices, DirectMusic SMF/VLQ/RIFF termination, XAudio2 MS-ADPCM/IMA-ADPCM/xWMA).
- Discrete graph, pool, RT-ring, round-trip, ID-space, peripheral, and upper state-machine invariants (`VoiceAndSwitch`: `XAudio2Graph`, general N-node processing-stage DAG acyclicity & guarded teardown, `AudioHotSwitch`; `PoolAndQueue`: `SharedPcmPool` WoW64 bounds and `XAudio2QueueShadow` completion conservation & idempotence; `RtRings`: `MixerRt` SPSC/voice queues & `RtTraceRing`; `BridgeRoundTrip`: PE control-ring writer <-> Unix `drainStep` lossless round-trip and `SharedPcmPool` allocator; `UpperStateMachines`: `DmusTimelinePlayer` repeat termination, XACT category stealing optimality, `SapiQueueState`, `AvrtPriority`, and 4-tier config precedence; `IdSpace`: pairwise-disjoint `[1, kMax)` partitioning across all 6 PE frontends; `RtPeripherals`: `HeadTracker` SeqLock tear-free invariant, `AuhalCapture` split-copy push bounds, MIDI 1.0 short-message length & SysEx framing; `GraphAndHrir`: XAudio2 voice send-graph DAG acyclicity and `DXHR` v2 `"DXH2"` header / bilinear HRIR LUT bounds; `OpenAlAndDspBounds`: OpenAL source queue / `attachedCount` refcount conservation (`DXCA_ID_MAX_VOICE_QUEUE = 128`) and `MixerRt` PCM decode layout / resampler / HRIR history index safety).

**R-VERIF-3.2** `scripts/check/verify_lean_core.sh` (`dxca-verify-lean-core`) MUST build all `DxcaCore` proof modules and `dxca-core-lean-oracle`, audit `DxcaCore/AxiomAudit.lean` for core-only axioms (>= 190 theorems), and exit `77` (Meson SKIP) when `lake` is unavailable.

**R-VERIF-3.3** Production C++ validators (`src/dxca/protocol/wire_validate.hpp`), protocol state machines (`src/dxca/protocol/`), and DirectSound circular-buffer math (`src/dsound/dsound_math.hpp`) MUST be differentially cross-checked against `dxca-core-lean-oracle` via `dxca-core-lean-differential-spec`.

## 4. First-Class Tri-Oracle Closed-Loop Binding & Lean-Checked Hunting

**R-VERIF-4.1** `scripts/check/verify_tla_prop_binding.py` (`dxca-tla-binding-self-test`) MUST close the direct `TLA+ <-> C++ <-> Lean 4` loop across all 9 TLA+ models: every parsed TLC counterexample trace MUST replay against both `libdxca_ephyra_protocol.dylib` (safe PASS vs unsafe mutant exact `violationCode` FAIL) and `dxca-core-lean-oracle` (verifying Lean 4 safe transitions preserve invariants on the exact TLC schedule). Both artifacts MUST be auto-discovered from default build paths (`build-ephyra/` and `specs/verification/lean/.lake/build/bin/`) when present so `meson test -C build` runs live tri-oracle replay without manual flags.

**R-VERIF-4.2** Cost-guided temporal hunting (`scripts/run_suites/hunt_temporal.py`) MUST validate `ring-doorbell` and `epoch-reclaim` schedules step-by-step against `dxca-core-lean-oracle` (auto-discovered when built) alongside the 4 live C++ `AudioSession`/`MixerRt` targets (`runtime-*`), and `scripts/run_suites/hunt_ephyra.py` MUST cross-check all 9 protocol targets against `libdxca_ephyra_protocol.dylib` with deterministic `--replay`.
