---
type: "Spec Log"
title: "XAudio2 Frontend Log"
description: "Accepted architectural decisions for the Phase 4 XAudio2 frontend."
tags: [specs, xaudio2, log]
---

# XAudio2 Frontend Log

Append accepted decisions only. Newest at the bottom. See [gap](gap.md) for active gaps.

## [2026-12-14] decision | Scope XAudio2 support to xaudio2_7 and xaudio2_9 in Phase 4

- Context: Wine already ships FAudio for XAudio2, yet 32-bit WoW64/FEX DX9 titles still pay x86 emulation costs for XAudio2 voice mixing unless offloaded, while XAudio2 itself spans 10 incompatible COM ABI revisions (`2_0` through `2_9`).
- Decision: Defer XAudio2 to Phase 4 and target `xaudio2_7.dll`, `xaudio2_9.dll`, and `x3daudio1_7.dll` on the unified Unix IR, leaving FAudio as the default fallback for unimplemented versions and pre-qualification builds.
- Consequences: Captures late-DX9 (`2_7`) and modern (`2_9`) workloads cleanly without bloating early milestones across rarely used SDK revisions.
