---
type: "Spec Gap"
title: "Architecture Gaps"
description: "Active implementation and evidence gaps for project-wide dxca architecture."
tags: [specs, architecture, gap]
---

# Architecture Gaps

Active divergences against [requirements](requirements.md) and [spec](spec.md).

| Gap | Requirements | Status | Missing work / evidence |
|---|---|---|---|
| Multi-frontend & bridge targets | `R-ARCH-1.1`–`1.4` | not started | `openal32.dll`, `dsound.dll`, `winedxca.*`, and Phase 3–4 frontends unbuilt. |
| 3-plane shared transport | `R-ARCH-2.1`–`2.3` | not started | `SharedControlRing`, `SharedPcmPool`, and `SharedCursorTable` shared-memory definitions are unbuilt. |
| Hard-RT `AUHAL` isolation | `R-ARCH-3.1`–`3.3` | not started | `AUHAL` IOProc and epoch-waterline reclamation runtime + RT audits are not implemented. |
| WoW64 & ARM64 cross builds | `R-ARCH-4.1`–`4.2` | not started | Cross-build `meson.build` targets and low-4GB WoW64 pool verification are missing. |
| Pure `renderBlock()` DSP | `R-ARCH-5.1` | not started | Native DSP transform library and offline PCM golden tests are not implemented yet. |
