---
type: "Spec Log"
title: "Bridge Log"
description: "Accepted architectural decisions for the winedxca PE/Unix bridge."
tags: [specs, bridge, log]
---

# Bridge Log

Append accepted decisions only. Newest at the bottom. See [gap](gap.md) for active gaps.

## [2026-12-14] decision | Share one winedxca bridge pair between openal32.dll and dsound.dll

- Context: Games and middleware sometimes load both `dsound.dll` and `openal32.dll` in the same process; separate unixlibs would open competing `AUHAL` streams and duplicate shared-memory plumbing.
- Decision: Route both `openal32.dll` and `dsound.dll` through one shared `winedxca.dll` + `winedxca.so` bridge pair using a code-generated `dxcac_*` ABI and `DXCA_WINEDXCA_CALL_ABI_HASH` lockstep verification.
- Consequences: Guarantees a single mixer/CoreAudio device instance per process and eliminates duplicated bridge codegen, at the cost of keeping `winedxca.*` version-locked with both frontend DLLs.
