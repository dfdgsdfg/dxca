---
type: "Spec Gap"
title: "Bridge Gaps"
description: "Active implementation and evidence gaps for the winedxca PE/Unix bridge."
tags: [specs, bridge, gap]
---

# Bridge Gaps

Active divergences against [requirements](requirements.md) and [spec](spec.md).

| Gap | Requirements | Status | Missing work / evidence |
|---|---|---|---|
| Live `x86_64` & `arm64ec` Wine execution | `R-BRG-1.1`–`2.4` | partial | `build-arm64-builtin`, `build-x86_64-builtin`, `build-win32-x86-builtin`, `build-win32-x64-builtin`, `build-win32-arm64ec`, and `build-win32-arm64` compile under `-Werror` alongside live `i686` <-> `arm64` Wine probes; live 64-bit/ARM64EC Wine session runs pending. |
