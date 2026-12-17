---
type: "Spec"
title: "Bridge Specification"
description: "Design of the winedxca PE/Unix bridge, ABI lockstep, shared-memory transport planes, and WoW64 memory rules."
tags: [specs, bridge, spec]
---

# Bridge Specification

## Overview

`winedxca.dll` (PE) and `winedxca.so` (Unix Mach-O) form the single shared transport layer used by `openal32.dll`, `dsound.dll`, and optional Phase 3–4 frontends (`mmdevapi.dll`, `xaudio2_7`/`2_9`, `winmm_midi`). See [requirements](requirements.md), [log](log.md), and [gap](gap.md).

## Context & Boundaries

```mermaid
sequenceDiagram
    participant FE as openal32 / dsound / wasapi / xaudio2 / midi (PE)
    participant BR as winedxca.dll (PE)
    participant UX as winedxca.so (Unix)

    FE->>BR: dxcaBridgeAttach(configPod)
    BR->>UX: wine_unix_call(DXCAC_HANDSHAKE, abiHash, version)
    UX-->>BR: OK (sharedSectionHandles / poolDescriptors)
    BR->>BR: Map ControlRing, PcmPool, CursorTable, CaptureRing into PE VA
    BR-->>FE: BridgeSession handle + mapped plane pointers
```

## Building Blocks

| Plane / Module | Layout | Producer -> Consumer |
|---|---|---|
| Cold Control Ops (`dxcac_*`) | Generated `wine_unix_call` table | PE <-> Unix (attach, device open/close, slab alloc, doorbell, teardown) |
| `SharedControlRing` | Fixed-capacity SPSC/MPSC-guarded ring of 8-byte aligned POD packets | PE -> Unix control thread |
| `SharedPcmPool` | Low-4GB slab-allocated shared memory region (byte offsets only) | PE writes PCM -> Unix RT reads PCM |
| `SharedCursorTable` | Flat array of `alignas(64)` atomic slot telemetry structs | Unix RT writes -> PE polls lock-free |
| `SharedCaptureRing` | Low-4GB SPSC byte/frame ring with atomic write/read offsets | Unix RT writes captured/silent PCM -> PE polls/reads |

## Constraints & Solution Strategy

1. **WoW64 Low-4GB Guarantee (`R-BRG-2.3`):** On 32-bit `i686` games running under Rosetta `x86_64` Wine or native `arm64` Wine + `FEX`, PE addresses are 32-bit. `winedxca.dll` and `winedxca.so` reference PCM buffers strictly by `(slabId, byteOffset, byteLength)` so neither side exchanges raw pointers across the boundary.
2. **Copy-Once TOCTOU Validation (`R-BRG-3.1`):** Because PE can mutate shared memory concurrently, the Unix control thread copies each ring packet into local stack/slot storage once, checks all bounds and enum ranges, and only then updates IR state.
3. **Single Bridge for Dual Frontends:** Sharing one `winedxca.dll`/`winedxca.so` pair prevents duplicate `AUHAL` instances when a title loads both `dsound.dll` and `openal32.dll` (for example, legacy Creative wrappers or mixed middleware).
4. **Caller Isolation & Submission Policy (`R-BRG-3.4`):** Commands split into two classes — idempotent/coalesceable parameter updates (latest-value-wins under ring pressure, tracked via `control_ring_coalesced`) and ordered/structural commands that must never be dropped. Because the non-RT Unix control thread drains `SharedControlRing` independently of `AUHAL` render periods, `DXCA_ASYNC_SUBMIT=1` (default) keeps callers non-blocking under normal load and limits extreme structural saturation to bounded control-thread backpressure (`control_ring_stalls`), whereas `DXCA_ASYNC_SUBMIT=0` forces per-command synchronous flush for A/B debugging.

## Failure Policy

- **ABI hash mismatch:** `winedxca.dll` refuses initialization and reports failure to the frontend DLL rather than risking silent memory corruption.
- **Malformed ring packet:** Unix control thread drops the malformed packet, increments an error diagnostic counter, and advances the ring head without crashing the host audio daemon thread.

## Verification

| Requirement | Verification Target |
|---|---|
| `R-BRG-1.1`–`1.2` | Codegen build check + ABI mismatch negative test |
| `R-BRG-2.1`–`2.4` | `static_assert` layout tests across `i686`/`x86_64`/`arm64ec`/`aarch64` + `SharedCaptureRing` wrap tests |
| `R-BRG-3.1`–`3.4` | Fuzz/bounds unit test on `SharedControlRing`, coalescing, zero-drop backpressure, `DXCA_ASYNC_SUBMIT=0` sync-flush tests, and TLA+ ring/doorbell model |
| `R-BRG-4.1` | Repeated attach/detach lifecycle test + Wine process-exit check |
