---
type: "Spec Log"
title: "OpenAL Frontend Log"
description: "Accepted architectural decisions for the openal32.dll frontend."
tags: [specs, openal, log]
---

# OpenAL Frontend Log

Append accepted decisions only. Newest at the bottom. See [gap](gap.md) for active gaps.

## [2026-12-14] decision | Prioritize openal32.dll as Phase 1 frontend ahead of dsound.dll

- Context: *S.T.A.L.K.E.R.: Call of Pripyat* (`app-d3d9-stkcop-bench`) and several other D3D9 engines call `OpenAL32.dll` directly with ~50 core C functions, whereas `dsound.dll` requires full COM ABI, circular `Lock`/`Unlock`, and EAX property sets.
- Decision: Implement `openal32.dll` as the Phase 1 frontend on top of the shared `winedxca` bridge and CoreAudio `AUHAL` mixer, followed by `dsound.dll` in Phase 2.
- Consequences: Validates the shared bridge, `AUHAL` IOProc, 3D spatializer, and EFX reverb bus early against a real 32-voice game workload (`snd_targets=32`) before adding DirectSound COM complexity.
