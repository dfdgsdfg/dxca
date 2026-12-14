---
type: "Spec Log"
title: "WASAPI Frontend Log"
description: "Accepted architectural decisions for the mmdevapi.dll WASAPI frontend."
tags: [specs, wasapi, log]
---

# WASAPI Frontend Log

Append accepted decisions only. Newest at the bottom. See [gap](gap.md) for active gaps.

## [2026-12-14] decision | Route Wine winmm waveOut and modern middleware through dxca WASAPI

- Context: Modern middleware (`FMOD`, `Wwise`, `FAudio`, `SDL2`) and Wine's builtin `winmm` `waveOut` layer all emit audio through `mmdevapi.dll` (WASAPI), whereas replacing `winmm.dll` wholesale would pull in non-audio timers, joysticks, and MCI.
- Decision: Add `mmdevapi.dll` (WASAPI) as a Phase 3 `dxca` frontend sharing `winedxca.*` and `AUHAL`, and let Wine's `winmm` `waveOut` ride on top of it.
- Consequences: Extends `dxca`'s sample-rate conversion, lock-free cursors, and CoreAudio hot-switch resilience across modern games and legacy `waveOut` titles without duplicating `winmm` non-audio code.
