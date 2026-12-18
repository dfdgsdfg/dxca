---
type: "Spec"
title: "Verification Specification"
description: "Planned TLA+ model matrix, model-code binding discipline, and hard-RT IOProc static/runtime verification."
tags: [specs, verification, spec]
---

# Verification Specification

## Overview

Real-time audio bugs (use-after-free on retired PCM slabs, lost doorbell wakes, cursor tearing, or mutex stalls inside `AUHAL`) are difficult to catch by listening tests alone. `dxca` models its lock-free concurrency protocols in TLA+ and enforces RT-safety in builds. See [requirements](requirements.md), [log](log.md), and [gap](gap.md).

## Active TLA+ Model Matrix (`9 safety + 3 progress + 11 counterexamples`)

| Model | Protocol Verified | Key Invariants / Liveness |
|---|---|---|
| `SharedControlRing.tla` | Ring + `ControlRingTransitionTable.tla` doorbell wake | `NoLostWakeup`, `NoSlotOverwrite`, `HeadTailBounded`, `EventuallyDrained` |
| `AudioCircularCursor.tla` | `dsound` circular `Lock`/`Unlock` + IOProc cursor advance | `PlayCursorMonotonicModN`, `NoReadWhileWriteOverlap` |
| `AudioEpochLifetime.tla` | Control-thread retirement vs IOProc `completedRenderEpoch` | `NoUseAfterFree`, `EventuallyReclaimed` |
| `SharedCaptureRing.tla` | Lock-free input ring drop-oldest overrun handling | `ReaderNotAheadOfWriter`, `NoCaptureRingOverflow` |
| `AudioHotSwitch.tla` | CoreAudio device switch barrier & rate handoff | `NoStaleRateMix` |
| `WasapiEventRing.tla` | WASAPI event-driven buffer padding, rewind, and wake signaling | `PaddingBounded`, `EventuallyDrained` |
| `AsioDoubleBufferPump.tla` | ASIO double-buffer host callback lifecycle & dispose barrier | `NoUseDuringDispose`, `NoBufferSwitchRace` |
| `MidiInFifo.tla` | Bounded CoreMIDI In 1024-event FIFO, SysEx state, & drop-oldest guard | `QueueBounded` |
| `XAudio2VoiceGraph.tla` | Source->Submix voice routing, buffer queue depth, & teardown order | `NoDanglingSendTarget`, `QueueDepthBounded` |

## Hard-RT Enforcement Pipeline

1. **Static Symbol Audit:** Inspect object/Mach-O symbol tables and callgraphs rooted at the `AUHAL` IOProc symbol (`dxcaAudioHalRenderCallback`) to reject `malloc`/`free`/`pthread_mutex_lock`/`objc_msgSend`.
2. **Runtime Alloc Guard (`dxca_rt_alloc_guard`):** Sets a thread-local RT-active flag around `renderBlock()` in debug unit tests and `AUHAL` debug builds to catch accidental allocations immediately.

## Verification

| Requirement | Verification Target |
|---|---|
| `R-VERIF-1.1`–`1.3` | `verify_tla.sh` (23 configs), `gen_tla_transition_table.py --check`, `verify_tla_prop_binding.py` (9/9 models), `check_ephyra_manifest.py` (9 targets), `hunt_ephyra.py`, `hunt_temporal.py`, `dxca-frontends-prop-spec` |
| `R-VERIF-2.1`–`2.2` | `dxca-rt-symbols-audit` (`--require-symbol _dxcaAudioHalRenderCallback`) + debug `dxca_rt_alloc_guard` tests |
