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
| Bridge codegen & ABI hash | `R-BRG-1.1`–`1.2` | partial | `winedxca.dll` (`i686`) + `winedxca.so` (`arm64`) attach handshake verified (`dxca-bridge-abi-spec`, `openal_probe_x86.exe`, CoP Phase 1); `x86_64`/`arm64ec` runtime targets pending. |
| WoW64-safe wire & pools | `R-BRG-2.1`–`2.4` | partial | 8-byte POD wire, top-down `SharedControlRing` (incl. 8-byte wrap-pad regression in `dxca-audio-session-spec`), 16 MiB `SharedPcmPool`, and `SharedCursorTable` active; `SharedCaptureRing` and non-`i686` cross checks pending. |
| TOCTOU validator & doorbell | `R-BRG-3.1`–`3.4` | partial | Copy-once drain, conditional doorbell (`wakeMu_`-guarded), sync fallback, `DXCA_ASYNC_SUBMIT`, and coalescing verified in CoP (`control_ring_stalls=0`); PE `SharedCaptureRing` overrun tests pending. |
| Deterministic teardown | `R-BRG-4.1` | partial | `winedxca_pe_detach` quiesces `AudioSession` / `AUHAL` (`audio_session_spec`, `openal_probe_x86.exe`, CoP); multi-instance stress teardown tests pending. |
