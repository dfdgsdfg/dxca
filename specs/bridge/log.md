---
type: "Spec Log"
title: "Bridge Log"
description: "Accepted architectural decisions for the winedxca PE/Unix bridge."
tags: [specs, bridge, log]
---

# Bridge Log

Append accepted decisions only. Newest at the bottom. See [gap](gap.md) for active gaps.

## [2026-12-14] decision | Share one winedxca bridge pair between openal32.dll and dsound.dll

- Context: Games and middleware sometimes load both `dsound.dll` and `openal32.dll` in the same process; separate unixlibs would open competing `AUHAL` streams and duplicate shared-memory plumbing.
- Decision: Route both `openal32.dll` and `dsound.dll` through one shared `winedxca.dll` + `winedxca.so` bridge pair using a code-generated `dxcac_*` ABI and `DXCA_WINEDXCA_CALL_ABI_HASH` lockstep verification.
- Consequences: Guarantees a single mixer/CoreAudio device instance per process and eliminates duplicated bridge codegen, at the cost of keeping `winedxca.*` version-locked with both frontend DLLs.

## [2026-12-17] decision | Default-on non-blocking async submit (DXCA_ASYNC_SUBMIT=1) with zero-drop structural backpressure

- Context: Protecting game main/render threads from audio lock contention and micro-stutters requires keeping callers decoupled from `AUHAL` period boundaries, while silently dropping state-changing commands (such as queue/upload/play/stop) would break game audio correctness and streaming progress.
- Decision: Make `DXCA_ASYNC_SUBMIT=1` the default policy: cursor reads stay lock-free, resource freeing uses Unix epoch reclamation, idempotent parameter updates may coalesce latest-value-wins (`control_ring_coalesced`), and ordered/structural commands apply bounded backpressure waiting only on the non-RT Unix control thread (`control_ring_stalls`) rather than dropping. Retain `DXCA_ASYNC_SUBMIT=0` as an explicit sync-flush mode for A/B diagnostics.
- Consequences: Eliminates `AUHAL`-period blocking and silent structural command loss under normal and bursty workloads while exposing stall/coalesce counters (`control_ring_stalls`, `control_ring_coalesced`) for tuning ring capacity and diagnosing contention.
