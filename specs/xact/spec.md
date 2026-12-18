---
type: "Spec"
title: "XACT Engine Frontend Specification"
description: "Version-parameterized clean-room XACT 2.x/3.x COM architecture lowering cues, wave banks, and RPC curves directly onto winedxca MixerRt."
tags: [specs, xact, spec]
---

# XACT Engine Frontend Specification

## Overview

XNA and late-2000s cross-platform PC titles (including *Stardew Valley* legacy builds, *Terraria*, *Magicka*, and *Super Meat Boy*) invoke **XACT** (`xactengine2_*.dll`, `xactengine3_*.dll`) directly for wave/sound bank streaming, randomized cue variations, and category ducking. `dxca` implements a single shared C++23 XACT core compiled per DLL revision, lowering cue playback directly onto `winedxca` without layering an extra XAudio2 proxy underneath. See [requirements](requirements.md), [log](log.md), and [gap](gap.md).

## Architecture

```mermaid
flowchart LR
    Game["Game (xactengine2_*/3_*)"] --> Xgs["XGS/XSB/XWB Clean-Room Parsers"]
    Xgs --> Eng["Shared XACT Engine Core (RPC + Category Stealing)"]
    Eng -->|DoWork() + SharedCursorTable| Notif["Non-RT XACT Notifications"]
    Eng -->|PCM / ADPCM -> SharedPcmPool| Mix["winedxca.so MixerRt -> AUHAL"]
```

## Mapping to Unified DSP IR

| XACT Concept | Unified `dxca` IR Target |
|---|---|
| `IXACT3Engine` / `XGS` Reverb | Master bus + shared `MixerRt` EFX reverb slot |
| `IXACT3WaveBank` (`WBND`) | Decoded `SharedPcmPool` slabs (or streaming ring chunks on `DoWork()`) |
| `IXACT3SoundBank` / `IXACT3Cue` | Cue state machine in PE driving `MixerRt` `Voice` slot(s) |
| `XGS` Category + RPC Curves | PE-evaluated linear volume/pitch/cutoff -> `DXCA_CMD_VOICE_SET_PARAMS` |
| `XACT3DCalculate` | Lowered directly to 3D `pos` / `vel` / `distance` voice parameters |

## Trade-offs / Pros & Cons

#### Approach: Direct Lowering to `MixerRt` vs. Layering XACT on top of `xaudio2_*.dll`

- **Pros:** Eliminates an extra COM+thread translation hop, shares ADPCM/xWMA decode and `SharedCursorTable` zero-syscall notifications cleanly, and keeps all 18 XACT DLL revisions under one thin ABI shim table.
- **Cons:** Must faithfully implement XACT2 vs. XACT3 binary struct layout differences (`WBND` v42–v44, `SDBK` v41–v46).
- **Why this won:** Direct lowering halves latency jitter during busy XNA cue bursts while keeping ABI maintenance isolated to a tiny version traits header.

## Verification

| Requirement | Verification Target |
|---|---|
| `R-XACT-1.1`–`1.2` | Multi-arch PE builds (`xactengine2_0..2_10`, `3_0..3_7`) + vtable layout assertions |
| `R-XACT-2.1`–`2.2` | `dxca-xact-core-spec` (synthetic `WBND`/`SDBK`/`XGSF` parsing, RPC curve, category steal tests) |
| `R-XACT-3.1`–`3.2` | Wine `harness-xact-x86` (bank prepare/cue play/3D/`DoWork()` notification ordering, zero underruns) |
