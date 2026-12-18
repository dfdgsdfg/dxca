---
type: "Spec Log"
title: "ASIO Driver Log"
description: "Accepted architectural decisions for dxcaasio.dll."
tags: [specs, asio, log]
---

# ASIO Driver Log

Append accepted decisions only. Newest at the bottom. See [gap](gap.md) for active gaps.

## [2026-12-18] decision | Implement clean-room LGPL-2.1-or-later dxcaasio.dll over SharedPcmPool and QPC pump

- Context: Windows DAWs, low-latency audio apps, and rhythm titles rely on COM ASIO drivers (`HKLM\SOFTWARE\ASIO`) whose proprietary SDK prohibits inclusion in LGPL-2.1-or-later repos.
- Decision: Implement `dxcaasio.dll` using clean-room binary-compatible POD layouts (`Int32LSB`, `DXCA_ASIO_THISCALL` on i386) backed by a QoS-promoted PE QPC pump over `SharedPcmPool` and dedicated voice `199u` (`buffers 3760..3791`), leaving `winedxca.so` `AUHAL` IOProc untouched.
- Consequences: Avoids all proprietary SDK code and preserves hard-RT `AUHAL` determinism while enabling 256-frame ASIO buffer switches under Wine (`x86`, `x64`, `arm64ec`, `aarch64`).
