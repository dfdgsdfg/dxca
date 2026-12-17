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
| Live `x86_64` & `ARM64EC` Wine runtime | `R-ARCH-4.1`–`4.2` | partial | All 4 module boundaries, 3-plane + capture shared memory, hard-RT `AUHAL` IOProc (`_dxcaAudioHalRenderCallback`), `renderBlock()` DSP, and 6-arch cross builds (`arm64`/`x86_64` unixlib + `i386`/`x86_64`/`arm64ec`/`aarch64` PE) verified; live 64-bit/`ARM64EC` Wine sessions pending. |
