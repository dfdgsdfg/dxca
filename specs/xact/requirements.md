---
type: "Spec Requirements"
title: "XACT Engine Frontend Requirements"
description: "Clean-room LGPL-2.1-or-later xactengine2_0..3_7.dll COM servers, XWB/XSB/XGS binary parsers, and MixerRt offload contracts."
tags: [specs, xact, requirements]
---

# XACT Engine Frontend Requirements

Defines contracts for clean-room LGPL-2.1-or-later **XACT** (`xactengine2_0.dll`–`xactengine2_10.dll` and `xactengine3_0.dll`–`xactengine3_7.dll`) COM servers targeting XNA and Xbox 360-era PC ports on macOS under Wine.

## 1. Versioned COM Engine & DLL Coverage

**R-XACT-1.1** `dxca` MUST provide opt-in (`--include-xact`) clean-room LGPL-2.1-or-later COM DLLs covering `xactengine2_0.dll`–`xactengine2_10.dll` and `xactengine3_0.dll`–`xactengine3_7.dll`, built from one shared version-parameterized PE core across `i386`, `x86_64`, `arm64ec`, and `aarch64`.

**R-XACT-1.2** Each DLL MUST export `DllGetClassObject`, `DllCanUnloadNow`, `DllRegisterServer`, and `DllUnregisterServer` matching Windows XACT2/XACT3 CLSIDs and vtable layouts for `IXACT3Engine`/`IXACTEngine`, `IXACT3WaveBank`, `IXACT3SoundBank`, `IXACT3Cue`, and `IXACT3Wave`.

## 2. XWB / XSB / XGS Format Parsing & Category Rules

**R-XACT-2.1** Clean-room binary parsers MUST load XACT Global Settings (`XGSF` / `.xgs` categories, variables, RPC curves, DSP reverb presets), Wave Banks (`WBND` / `.xwb` in-memory and streaming flags with PCM, MS-ADPCM, IMA-ADPCM, and xWMA codecs), and Sound Banks (`SDBK` / `.xsb` simple/complex cues, sound tracks, pitch/volume events, and variation tables).

**R-XACT-2.2** Category instance limits (`maxInstances` + steal policies: oldest/furthest/lowest-volume/fail), global/cue variables, and RPC curves (`Pitch`, `Volume`, `ReverbSend`, `FilterFrequency`) MUST evaluate deterministically in PE state before emitting `MixerRt` parameters.

## 3. Non-Blocking `DoWork()` & Unified DSP Lowering

**R-XACT-3.1** Cue voice playback MUST lower onto `SharedPcmPool` slabs and `MixerRt` voice/aux-reverb slots (`specs/backend/`), sharing spatial attenuation (`XACT3DInitialize`/`XACT3DCalculate`), master gain, focus mute, and `dxca-mon` voice telemetry without stalling `AUHAL`.

**R-XACT-3.2** `IXACT3Engine::DoWork()` MUST drain streaming chunks and dispatch registered callbacks (`XACT_NOTIFICATION_CUEDESTROYED`, `CUESTOP`, `WAVEBANKPREPARED`, `SOUNDBANKDESTROYED`) strictly on the caller's PE thread using lock-free `SharedCursorTable` atomics (`buffersProcessed`, `voiceState`), never performing blocking `wine_unix_call` round-trips per cue.

## 4. Formal Obligations (`F-XACT-*`)

**F-XACT-1.1** *(Traces to `R-XACT-2.1`, `R-XACT-2.2`)* XACT `WBND`/`SDBK`/`XGSF` header validators, 64-bit table/wave/name entry slices (`validateTableEntrySlice`, `validateWaveEntrySlice`, `validateWaveEntryNameSlice`), packed wave-format decoding (`decodePackedWaveFormat` nonzero channels/rate), and `acquireCategorySlot` voice-stealing optimality & instance cap MUST prevent OOB reads and enforce category limits (`DxcaCore.WireValidate`, `DxcaCore.AssetCodecs`, `DxcaCore.UpperStateMachines`). *Exclusions:* XACT RPC curve floating-point interpolation and COM refcount wrappers.

**F-XACT-2.1** *(Traces to `R-XACT-3.1`)* XACT cue pitch-cent and linear-gain lowering onto `MixerRt` (`clampXactPitchCents`, `clampXactGainMilli`) MUST clamp pitch into `[-2400, +2400]` cents (`[0.25x, 4.0x]`) and voice gain into `[0, 4000]` milli (`DxcaCore.SpatialAndCoreAudio`). *Exclusions:* custom XACT RPC spline interpolation details.
