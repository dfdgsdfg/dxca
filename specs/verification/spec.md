---
type: "Spec"
title: "Verification Specification"
description: "Planned TLA+ model matrix, model-code binding discipline, and hard-RT IOProc static/runtime verification."
tags: [specs, verification, spec]
---

# Verification Specification

## Overview

Real-time audio bugs (use-after-free on retired PCM slabs, lost doorbell wakes, cursor tearing, or mutex stalls inside `AUHAL`) are difficult to catch by listening tests alone. `dxca` models its lock-free concurrency protocols in TLA+ and enforces RT-safety in builds. See [requirements](requirements.md), [log](log.md), and [gap](gap.md).

## Active TLA+ Model Matrix (`5 safety + 2 progress + 7 counterexamples`)

| Model | Protocol Verified | Key Invariants / Liveness |
|---|---|---|
| `SharedControlRing.tla` | Ring + `ControlRingTransitionTable.tla` doorbell wake | `NoLostWakeup`, `NoSlotOverwrite`, `HeadTailBounded`, `EventuallyDrained` |
| `AudioCircularCursor.tla` | `dsound` circular `Lock`/`Unlock` + IOProc cursor advance | `PlayCursorMonotonicModN`, `NoReadWhileWriteOverlap` |
| `AudioEpochLifetime.tla` | Control-thread retirement vs IOProc `completedRenderEpoch` | `NoUseAfterFree`, `EventuallyReclaimed` |
| `SharedCaptureRing.tla` | Lock-free input ring drop-oldest overrun handling | `ReaderNotAheadOfWriter`, `NoCaptureRingOverflow` |
| `AudioHotSwitch.tla` | CoreAudio device switch barrier & rate handoff | `NoStaleRateMix` |

## Hard-RT Enforcement Pipeline

1. **Static Symbol Audit:** Inspect object/Mach-O symbol tables and callgraphs rooted at the `AUHAL` IOProc symbol (`dxcaAudioHalRenderCallback`) to reject `malloc`/`free`/`pthread_mutex_lock`/`objc_msgSend`.
2. **Runtime Alloc Guard (`dxca_rt_alloc_guard`):** Sets a thread-local RT-active flag around `renderBlock()` in debug unit tests and `AUHAL` debug builds to catch accidental allocations immediately.

## Verification

| Requirement | Verification Target |
|---|---|
| `R-VERIF-1.1`–`1.3` | `verify_tla.sh` (14 configs), `gen_tla_transition_table.py --check`, `verify_tla_prop_binding.py`, `check_ephyra_manifest.py`, `hunt_ephyra.py` |
| `R-VERIF-2.1`–`2.2` | `dxca-rt-symbols-audit` (`--require-symbol _dxcaAudioHalRenderCallback`) + debug `dxca_rt_alloc_guard` tests |
