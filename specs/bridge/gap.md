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
| Non-`i686` PE/Unix arch matrix | `R-BRG-1.1`–`2.4` | partial | `i686` PE <-> `arm64` Unix attach, EFX/capture wire packets, `SharedCaptureRing`, and zero-syscall polling verified (`dxca-bridge-abi-spec`, `openal_probe_x86.exe`, CoP); `x86_64` and `arm64ec` build-and-run checks pending. |
