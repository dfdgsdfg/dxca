---
type: "Spec Gap"
title: "DirectMusic Frontend Gaps"
description: "Active implementation and evidence gaps for DirectMusic PE DLLs and DLS offload."
tags: [specs, dmusic, gap]
---

# DirectMusic Frontend Gaps

Active divergences against [requirements](requirements.md) and [spec](spec.md).

| Gap | Requirements | Status | Missing work / evidence |
|---|---|---|---|
| DirectMusic COM DLLs (`dmusic`/`dmime`/`dmloader`/`dmsynth`) | `R-DMUS-1.1`–`2.2` | missing | Clean-room PE COM servers, RIFF `DMSG`/SMF/DLS/WAVE loader, QPC sequencer, and `dxca-dmusic-core-spec` not yet implemented. |
| Custom `.dls` bank offload & `AudioPath` bridge | `R-DMUS-3.1`–`3.2` | missing | Per-collection `.dls` upload to `DlsSynthMidi`, wave track routing to `MixerRt`, and `harness-dmusic-x86` not yet implemented. |
| Commercial DirectMusic game qualification | `R-DMUS-1.1`–`3.2` | missing | Wild validation against DirectMusic DX8/DX9 games pending after DLL implementation. |
