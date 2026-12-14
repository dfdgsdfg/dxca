---
type: "Spec"
title: "Verification Specification"
description: "Planned TLA+ model matrix, model-code binding discipline, and hard-RT IOProc static/runtime verification."
tags: [specs, verification, spec]
---

# Verification Specification

## Overview

Real-time audio bugs (use-after-free on retired PCM slabs, lost doorbell wakes, cursor tearing, or mutex stalls inside `AUHAL`) are difficult to catch by listening tests alone. `dxca` models its lock-free concurrency protocols in TLA+ and enforces RT-safety in builds. See [requirements](requirements.md), [log](log.md), and [gap](gap.md).

## Planned TLA+ Model Matrix

| Model | Protocol Verified | Key Invariants |
|---|---|---|
| `SharedControlRing.tla` | SPSC/MPSC ring + doorbell state (`Idle`/`Awake`/`Sleeping`) | `NoLostWakeup`, `NoSlotOverwrite`, `HeadTailBounded` |
| `AudioCircularCursor.tla` | `dsound` circular `Lock`/`Unlock` + IOProc cursor advance | `PlayCursorMonotonicModN`, `NoReadWhileWriteOverlap` |
| `AudioEpochLifetime.tla` | Control-thread retirement vs IOProc `completedRenderEpoch` | `NoUseAfterFree`, `BoundedReclamationLiveness` |

## Hard-RT Enforcement Pipeline

1. **Static Symbol Audit:** Inspect object/Mach-O symbol tables and callgraphs rooted at the `AUHAL` IOProc symbol (`dxcaAudioHalRenderCallback`) to reject `malloc`/`free`/`pthread_mutex_lock`/`objc_msgSend`.
2. **Runtime Alloc Guard (`dxca_rt_alloc_guard`):** Sets a thread-local RT-active flag around `renderBlock()` in debug unit tests and `AUHAL` debug builds to catch accidental allocations immediately.

## Verification

| Requirement | Verification Target |
|---|---|
| `R-VERIF-1.1` | `dxca-verify-tla` TLC runner (safety + liveness + negative-control configs) |
| `R-VERIF-2.1`–`2.2` | Symbol audit Meson test + debug `dxca_rt_alloc_guard` native test |
