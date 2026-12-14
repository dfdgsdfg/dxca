---
type: "Spec Log"
title: "Specifications Log"
description: "Root architectural decisions for the dxca specification tree."
tags: [specs, log]
---

# Specifications Log

Append accepted root decisions only. Newest at the bottom. See [gap](gap.md) for active domain status.

## [2026-12-14] decision | Bootstrap dxca as a standalone repository separate from dxmt9

- Context: `dxca` targets Windows `OpenAL32.dll` and `dsound.dll` offload to macOS CoreAudio for all Wine graphics stacks (`dxmt9`, DXMT, MoltenVK, D3DMetal, OpenGL), whereas `dxmt9` couples `d3d9.dll` to Metal 4 through `winemetal_dxmt9.*` and an extensive TLA+/Metal verification harness.
- Decision: Host `dxca` in its own LGPL-2.1-or-later-licensed repository (`winedxca.dll` + `winedxca.so`) replicating `dxmt9`'s PE/Unix governance, Meson cross-build conventions, and arc42+C4 spec hygiene without sharing runtime binaries or graphics ring state.
- Consequences: Audio translation remains independent of graphics backend choice, `dxmt9` benchmarks can toggle `dxca` cleanly as an external variable, and `dxca` can target both Rosetta `x86_64` Wine and native `arm64` Wine (`WoW64`/`FEX`) with minimal coupling.
