---
type: "Spec Gap"
title: "Bridge Gaps"
description: "Active implementation and evidence gaps for the winedxca PE/Unix bridge."
tags: [specs, bridge, gap]
---

# Bridge Gaps

Active divergences against [requirements](requirements.md) and [spec](spec.md).

| Gap | Requirements | Status | Missing work / evidence |
|---|---|---|---|
| Bridge codegen & ABI hash | `R-BRG-1.1`–`1.2` | partial | `audio_c.h` and `gen_wine_bridge.py` generate ABI hash/tables; `winedxca` runtime missing. |
| WoW64-safe wire & pools | `R-BRG-2.1`–`2.4` | partial | `shared_planes.h` POD headers checked via `static_assert`; ring/pool mappers missing. |
| TOCTOU validator & doorbell | `R-BRG-3.1`–`3.4` | not started | Copy-once ring importer, conditional doorbell wake, sync fallback, and `DXCA_ASYNC_SUBMIT` async/sync policy with backpressure/coalescing telemetry missing. |
| Deterministic teardown | `R-BRG-4.1` | not started | `DLL_PROCESS_DETACH` quiesce and unmap tests missing. |
