---
type: "Spec Requirements"
title: "XAudio2 Frontend Requirements"
description: "xaudio2_7.dll, xaudio2_9.dll, and x3daudio1_7.dll COM ABI, voice graph, callbacks, and reverb offload contracts (Phase 4)."
tags: [specs, xaudio2, requirements]
---

# XAudio2 Frontend Requirements

Defines contracts for Phase 4 native XAudio2 offload (`xaudio2_7.dll`, `xaudio2_9.dll`, `x3daudio1_7.dll`), targeting 32-bit WoW64/FEX DX9-era titles while leaving Wine's FAudio as fallback until qualified.

## 1. Scoped DLL & COM ABI Coverage

**R-XA2-1.1** `dxca` MUST target `xaudio2_7.dll` (DirectX SDK June 2010 COM ABI) and `xaudio2_9.dll` (Windows 10/11 ABI) plus `x3daudio1_7.dll` (`X3DAudioInitialize`, `X3DAudioCalculate`) in Phase 4, leaving older intermediate variants (`xaudio2_0`–`xaudio2_6`, `xaudio2_8`) out of initial scope.

**R-XA2-1.2** COM vtable layouts, `CreateMasteringVoice`, `CreateSourceVoice`, `CreateSubmixVoice`, and `HRESULT` codes MUST match Windows XAudio2 2.7 and 2.9 ABIs identically across `i686`, `x86_64`, `arm64ec`, and `aarch64`.

## 2. Voice Graph, Streaming Buffers & Callbacks

**R-XA2-2.1** `IXAudio2SourceVoice::SubmitSourceBuffer` MUST stage PCM/ADPCM/xWMA buffers into `SharedPcmPool` and preserve `XAUDIO2_BUFFER::LoopCount`, `LoopBegin`, `LoopLength`, `PlayBegin`, `PlayLength`, and `XAUDIO2_END_OF_STREAM` semantics.

**R-XA2-2.2** `IXAudio2SourceVoice::GetState` MUST read `SamplesPlayed` and `BuffersQueued` from `SharedCursorTable` atomics without synchronous `wine_unix_call` round-trips.

**R-XA2-2.3** `IXAudio2VoiceCallback` notifications (`OnVoiceProcessingPassStart`, `OnBufferStart`, `OnBufferEnd`, `OnLoopEnd`, `OnStreamEnd`, `OnVoiceError`) MUST execute on a PE callback thread driven by non-RT epoch progress without ever blocking the Unix `AUHAL` IOProc.

## 3. Submix Routing, Built-In Reverb & Codec Decode

**R-XA2-3.1** Voice send matrices (`SetOutputVoices`, `SetOutputMatrix`, `SetFrequencyRatio`, `SetFilterParameters`) and `XAudio2CreateReverb` (`XAUDIO2FX_REVERB_PARAMETERS`) MUST lower onto the unified Unix `Bus` and `Effect` IR (`specs/backend/`).

**R-XA2-3.2** Compressed buffer inputs (MS-ADPCM, IMA-ADPCM, and xWMA `TBD(Q-XA2-1)`) MUST decode deterministically before or during Unix voice staging without stalling the `AUHAL` RT callback.

## 4. Formal Obligations (`F-XA2-*`)

**F-XA2-1.1** *(Traces to `R-XA2-2.1`, `R-XA2-3.1`)* XAudio2 voice send edges (`Source -> Submix(stage) -> Submix(stage' > stage) -> Mastering`) MUST form a strict acyclic DAG with zero out-degree on mastering voices and zero in-degree on source voices, and submix teardown MUST be refused while any source routes to it (`DxcaCore.VoiceAndSwitch`, `DxcaCore.GraphAndHrir`, `XAudio2VoiceGraph.tla`, 9/9 tri-oracle replay). *Exclusions:* custom third-party `IXAPO` callback behavior and multichannel pan matrix floating-point gains.

**F-XA2-1.2** *(Traces to `R-XA2-2.2`, `R-XA2-2.3`)* `XAudio2QueueShadow` MUST conserve `queued + completed + flushed == totalEnqueued`, advance idempotently on repeated identical cursor polls, and keep all XAudio2 Voice/Buffer/Effect/Filter IDs within their disjoint `id_space.h` slices (`DxcaCore.PoolAndQueue`, `DxcaCore.IdSpace`). *Exclusions:* Win32 callback thread scheduling latency.

**F-XA2-1.3** *(Traces to `R-XA2-3.2`)* MS-ADPCM, IMA-ADPCM, and xWMA header/block-align validators MUST reject zero/under-sized block headers and guarantee positive samples-per-block before decode (`DxcaCore.AssetCodecs`). *Exclusions:* decoded waveform SNR and Apple `AudioConverter` internals.

**F-XA2-2.1** *(Traces to `R-XA2-3.1`)* XAudio2 built-in reverb (`lowerXa2ReverbIr`), `FXECHO` (`lowerXa2FxEchoIr`), and `FXMASTERINGLIMITER` (`lowerXa2FxLimiterIr`) lowering onto the unified Unix EFX IR MUST satisfy DSP stability bounds, strictly zero `lateReverbGain` when XAudio2.9 `DisableLateField != 0`, zero wet gain at `WetDryMix = 0`, and conserve total echo delay up to 600 ms (`DxcaCore.EfxSchema`, `DxcaCore.EaxLowering`). *Exclusions:* custom third-party `IXAPO::Process` callbacks.

**F-XA2-2.2** *(Traces to `R-XA2-1.1`, `R-XA2-1.2`)* X3DAudio 1.0–1.7 spatial DSP calculations — default Volume/LFE/LPFDirect/LPFReverb/Reverb distance curves, piecewise linear custom curve segment interpolation, cone attenuation and cone-LPF combination, Doppler factor bounds `[0.125, 8.0]`, ITD relative delay bounds `[0, 0.6]` ms, `InnerRadius`/`InnerRadiusAngle` spread collapse, multichannel `channelRadius` blending & `X3DAUDIO_2PI` dedicated LFE routing, canonical speaker-mask role decoding, speaker-slot matrix gain synthesis (`ZeroCenter` / `RedirectToLfe` gating), handle initialization validation, and 0-channel output-buffer write guards — MUST be single-sourced from `DxcaCore.SpatialAndCoreAudio` (`src/dxca/generated/spatial_ca.generated.hpp`) and differentially verified against `dxca-core-lean-oracle`. *Exclusions:* IEEE-754 floating-point transcendental vector dot/cross/acos/sqrt/sin/cos rounding.

## Open Questions

- **Q-XA2-1 (xWMA / XMA2 decode ownership):** Should xWMA (`WMAUDIO2`/`WMAUDIO3`) streams decode via an isolated PE/Unix codec helper or Apple `AudioToolbox` `AudioConverter`? Blocks `R-XA2-3.2` compressed-voice support. *Resolve when:* Phase 4 XAudio2 design begins and target game corpus codec usage is inventoried.
