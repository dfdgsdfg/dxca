---
type: "Spec Gap"
title: "DirectSound Frontend Gaps"
description: "Active implementation and evidence gaps for dsound.dll."
tags: [specs, dsound, gap]
---

# DirectSound Frontend Gaps

Active divergences against [requirements](requirements.md) and [spec](spec.md).

| Gap | Requirements | Status | Missing work / evidence |
|---|---|---|---|
| DirectSound 8 COM surface | `R-DS-1.1`–`1.2` | not started | Exports, COM vtables, cooperative levels, and Wine test oracle runs missing. |
| Circular `Lock` & `SharedCursorTable` | `R-DS-2.1`–`2.4` | not started | Circular slab `Lock`/`Unlock`, `DuplicateSoundBuffer`, and atomic cursors missing. |
| DS3D, `Notify` & EAX 1–5 | `R-DS-3.1`–`3.3` | not started | `CommitDeferredSettings`, `IDirectSoundNotify` signaling, and `IKsPropertySet` EAX missing. |
| `DirectSoundCapture` 8 | `R-DS-4.1`–`4.2` | not started | `IDirectSoundCapture8` / `CaptureBuffer8` over `SharedCaptureRing` missing. |
