---
type: "Spec Log"
title: "DirectSound Frontend Log"
description: "Accepted architectural decisions for the dsound.dll frontend."
tags: [specs, dsound, log]
---

# DirectSound Frontend Log

Append accepted decisions only. Newest at the bottom. See [gap](gap.md) for active gaps.

## [2026-12-14] decision | Drive GetCurrentPosition from SharedCursorTable atomics instead of unix calls

- Context: Audio middleware (Miles, FMOD, Bink) and games using `dsound.dll` poll `IDirectSoundBuffer::GetCurrentPosition` at high frequency to pace circular streaming writes.
- Decision: Have the `AUHAL` IOProc publish `playByteOffset` and `writeSafeByteOffset` directly into `SharedCursorTable` atomics, serving `GetCurrentPosition` with zero `wine_unix_call` overhead.
- Consequences: Eliminates syscall/emulation jitter on cursor polling while requiring a separate non-RT helper to translate offset crossings into Win32 `IDirectSoundNotify` events.
