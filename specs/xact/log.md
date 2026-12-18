---
type: "Spec Log"
title: "XACT Engine Frontend Log"
description: "Accepted architectural decisions for clean-room XACT 2.x/3.x support."
tags: [specs, xact, log]
---

# XACT Engine Frontend Log

Append accepted decisions only. Newest at the bottom. See [gap](gap.md) for active gaps.

## [2026-12-18] decision | Share a single version-parameterized XACT 2.x/3.x core over winedxca MixerRt

- Context: XNA and Xbox 360 PC ports ship pinned against 18 separate `xactengine2_0..3_7.dll` CLSIDs whose binary wave/sound bank formats (`WBND`/`SDBK`/`XGSF`) differ mainly in minor header offsets and COM struct layouts.
- Decision: Implement a shared clean-room LGPL-2.1-or-later XACT engine core (`src/xact/`) parameterized by XACT revision traits that parses banks cleanly in PE and submits voices directly to `SharedPcmPool` and `MixerRt` via `winedxca.dll`, staged opt-in with `--include-xact`.
- Consequences: Avoids 18 duplicate implementations and avoids double-hopping through `xaudio2_*.dll`, while inheriting `dxca`'s shared ADPCM/xWMA decoder, EFX reverb, focus mute, and lock-free `SharedCursorTable` cursor/notification polling.
