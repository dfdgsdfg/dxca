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

- `SharedControlRing` + conditional doorbell wake (no lost wakeups, no overwrite of unread slots).
- `SharedCursorTable` + `dsound` circular `Lock`/`Unlock` cursor monotonicity (no play-cursor regression, safe write lead preserved).
- Audio RT epoch-waterline reclamation (`completedRenderEpoch` strictly precedes slab/voice reuse; zero use-after-free while IOProc reads).

## 2. Real-Time IOProc Safety Audits

**R-VERIF-2.1** Automated symbol/binary audits MUST verify that the compiled `AUHAL` render callback entry point and its transitive DSP callees do not reference heap allocators (`malloc`, `calloc`, `realloc`, `free`, `operator new`), blocking locks (`pthread_mutex_lock`, `os_unfair_lock_lock`), or Objective-C dispatch (`objc_msgSend`).

**R-VERIF-2.2** Debug builds (`dxca_rt_alloc_guard`) MUST trap or fail tests immediately if any heap allocation occurs while executing inside the RT render scope.
