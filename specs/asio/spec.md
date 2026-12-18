---
type: "Spec"
title: "ASIO Driver Specification"
description: "Clean-room LGPL-2.1-or-later ASIO COM server (dxcaasio.dll) architecture bridging planar Int32LSB buffers to winedxca."
tags: [specs, asio, spec]
---

# ASIO Driver Specification

## Overview

Digital audio workstations, amp sims, and rhythm games on Windows expect an in-process COM ASIO driver (`dxcaasio.dll`) registered under `HKLM\SOFTWARE\ASIO`. `dxcaasio.dll` implements the 24-slot ASIO vtable in LGPL-2.1-or-later clean-room C++, converts planar `Int32LSB` host buffers into interleaved `float32` slabs inside `SharedPcmPool`, and streams through `winedxca.so` `AUHAL`. See [requirements](requirements.md), [log](log.md), and [gap](gap.md).

## Architecture

```mermaid
flowchart LR
    Host["Windows ASIO Host (32/64-bit)"] -->|__thiscall / stdcall| COM["dxcaasio.dll (CLSID {D9CA4510-...})"]
    COM -->|bufferSwitch / bufferSwitchTimeInfo| Host
    COM -->|QoS QPC pump + Int32LSB<->float32| Pool["SharedPcmPool + SharedControlRing"]
    Pool --> Unix["winedxca.so AUHAL Mixer (voice 199, bufs 3760..3791)"]
```

## Contract Summary

- **Registration:** `DllRegisterServer` writes `HKLM\SOFTWARE\Classes\CLSID\{D9CA4510-7A21-4E8B-9C31-445843410101}\InprocServer32` (`ThreadingModel=Apartment`) and `HKLM\SOFTWARE\ASIO\dxca ASIO`.
- **Buffer contract:** Output buffers convert normalized `Int32LSB` slots into `SharedPcmPool` stereo `float32` slabs submitted via `DXCA_CMD_VOICE_QUEUE_BUFFER` on dedicated voice `199u` (`buffers 3760..3791`); capture buffers read live capture ring frames when active or emit clean silence otherwise.
- **Control panel (`controlPanel()`):** Self-contained PE Win32 modal popup (buffer frames & sample rate persisted in `HKCU\SOFTWARE\dxca\ASIO`, no external `.rc` dependencies, `DXCA_ASIO_HEADLESS=1` non-blocking bypass) notifying the host via `kAsioMsgResetRequest` on change.
- **Verification:** `dxca-asio-core-spec` (unit/format/state-machine checks) and Wine `harness-asio-x86` (`dxca` 48 kHz / 256 frames / 406 buffer switches / `rt_underruns=0`, `AUHAL p99=18.875us`).
