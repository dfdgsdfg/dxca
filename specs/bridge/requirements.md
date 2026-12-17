---
type: "Spec Requirements"
title: "Bridge Requirements"
description: "Wine PE/unix bridge ABI, codegen, shared memory transport, WoW64 safety, and lifecycle contracts."
tags: [specs, bridge, requirements]
---

# Bridge Requirements

Defines contracts for `winedxca.dll` and `winedxca.so` crossing the Wine PE/Unix boundary.

## 1. Generated Dispatch & ABI Lockstep

**R-BRG-1.1** All `wine_unix_call` opcodes and cold POD signatures MUST be code-generated from `include/dxca/audio_c.h` and the bridge schema header rather than hand-maintained across PE and Unix dispatch tables.

**R-BRG-1.2** `winedxca.dll` and `winedxca.so` MUST perform an attach-time handshake verifying `DXCA_WINEDXCA_CALL_ABI_HASH` and `DXCA_ABI_VERSION`. Any mismatch MUST fail attach cleanly with an error status rather than continuing with misaligned structs.

## 2. Wire Records & WoW64 Invariance

**R-BRG-2.1** Every wire struct, ring packet, and shared-table entry MUST be little-endian, fixed-width (`<stdint.h>`), 8-byte aligned for 64-bit fields, and identical in `sizeof`/`offsetof` across `i686`, `x86_64`, `arm64ec`, and `aarch64`.

**R-BRG-2.2** Wire payloads MUST NOT embed PE pointers, Unix pointers, COM interfaces, or `size_t`/`long` fields whose width differs between 32-bit WoW64 and 64-bit Unix.

**R-BRG-2.3** `SharedControlRing`, `SharedPcmPool`, `SharedCursorTable`, and `SharedCaptureRing` MUST be mapped via Wine-compatible shared sections or low-4GB Unix allocations guaranteed addressable by 32-bit WoW64 PE processes.

**R-BRG-2.4** `SharedCaptureRing` MUST be a fixed-layout SPSC byte/frame ring (Unix RT producer -> PE consumer) using atomic `writeByteOffset` and `readByteOffset` cursors with non-blocking drop-oldest overwrite semantics on PE overrun.

## 3. Validation, TOCTOU Safety & Doorbell

**R-BRG-3.1** Unix ring consumers MUST copy each packet header/payload once into private storage and validate `opcode`, `payloadBytes`, `poolOffset`, `poolBytes`, and handle indices before mutating IR state or retaining slabs.

**R-BRG-3.2** PE producers MUST emit a conditional `wine_unix_call` doorbell only when transitioning `SharedControlRing` from idle/sleeping to non-empty or when waiting for slab space; steady-state streaming MUST NOT require one `wine_unix_call` per command.

**R-BRG-3.3** Oversized cold uploads exceeding `SharedControlRing` / `SharedPcmPool` inline limits MUST fall back cleanly to bounded synchronous `wine_unix_call` transfer without dropping audio data.

**R-BRG-3.4** With `DXCA_ASYNC_SUBMIT=1` (default), PE producers MUST NOT block caller threads on `AUHAL` render periods: cursor and status queries read `SharedCursorTable` lock-free, resource destruction delegates asynchronously to Unix epoch reclamation, idempotent parameter updates (e.g., source/listener position, velocity, gain, pitch) MAY coalesce latest-value-wins (`control_ring_coalesced`), and ordered/structural commands (e.g., `Play`/`Stop`, buffer queue/upload, object lifecycle) MUST NOT be silently dropped — on `SharedControlRing` saturation, PE MUST ring the doorbell and apply bounded backpressure waiting only for the non-RT Unix control thread to drain ring space while incrementing `control_ring_stalls`. With `DXCA_ASYNC_SUBMIT=0`, PE producers MUST synchronously flush and await Unix control-thread acknowledgment per command for deterministic A/B diagnosis.

## 4. Lifecycle & Process Teardown

**R-BRG-4.1** On `DLL_PROCESS_DETACH` or context destruction, `winedxca.so` MUST stop audio playback, quiesce the `AUHAL` render callback, release CoreAudio units, and unmap shared regions deterministically without hanging process exit.
