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
| Bridge codegen & ABI hash | `R-BRG-1.1`–`1.2` | not started | `include/dxca/audio_c.h` schema and Meson bridge generator are not implemented. |
| WoW64-safe wire & pools | `R-BRG-2.1`–`2.4` | not started | `SharedControlRing`, `SharedPcmPool`, `SharedCursorTable`, and `SharedCaptureRing` missing. |
| TOCTOU validator & doorbell | `R-BRG-3.1`–`3.3` | not started | Copy-once ring importer, conditional doorbell wake, and sync fallback missing. |
| Deterministic teardown | `R-BRG-4.1` | not started | `DLL_PROCESS_DETACH` quiesce and unmap tests missing. |
