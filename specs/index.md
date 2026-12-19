---
type: "Spec Index"
title: "Specifications Index"
description: "Entry point for durable dxca specifications."
tags: [specs, index]
---

# Specifications Index

Entry point for durable **dxca** specifications. Use [README](README.md) for terminology and concept mapping, [gap](gap.md) for active implementation gaps, and [log](log.md) for root specification decisions.

## Root Documents

- [README](README.md) - terminology, `dxmt9` concept mapping, and API layering.
- [Gap index](gap.md) - root rollup for domain-owned implementation and evidence gaps.
- [Spec log](log.md) - root spec-tree maintenance decisions.

## Gap Documents

- [architecture/gap](architecture/gap.md) - 4-binary split, unified IR, 3-plane shared transport, and ARM64/WoW64 gaps.
- [bridge/gap](bridge/gap.md) - `winedxca` codegen, ABI-hash handshake, WoW64 low-4GB pools, and doorbell gaps.
- [backend/gap](backend/gap.md) - CoreAudio `AUHAL`, dynamic device hot-switch, hard-RT mixer, resampler, 3D/HRTF, and EFX/EAX gaps.
- [openal/gap](openal/gap.md) - `openal32.dll` OpenAL 1.1, streaming queue, EFX, capture, and CoP qualification gaps.
- [dsound/gap](dsound/gap.md) - `dsound.dll` COM, circular `Lock`/`Unlock`, DS3D, `IDirectSoundNotify`, EAX 1–5, and capture gaps.
- [wasapi/gap](wasapi/gap.md) - `mmdevapi.dll` WASAPI shared-mode ring, `IAudioClock`, hot-switch, and capture gaps.
- [xaudio2/gap](xaudio2/gap.md) - `xaudio2_7`/`2_9` and `x3daudio1_7` COM, voice graph, callbacks, and reverb gaps.
- [winmm/gap](winmm/gap.md) - `winmm` `waveOut` delegation, native `DLSSynth` MIDI offload, and CoreMIDI In gaps.
- [asio/gap](asio/gap.md) - clean-room LGPL-2.1-or-later `dxcaasio.dll` ASIO COM driver and low-latency pump gaps.
- [dmusic/gap](dmusic/gap.md) - DirectMusic 8 COM servers, RIFF/SMF/DLS loader, and `DLSSynth`/`MixerRt` offload gaps.
- [xact/gap](xact/gap.md) - `xactengine2_0`–`3_7.dll` COM servers, XWB/XSB/XGS parsers, and `MixerRt` lowering gaps.
- [sapi/gap](sapi/gap.md) - clean-room `sapi.dll` COM, XML parser, and non-RT macOS Speech Synthesis PCM gaps.
- [configuration/gap](configuration/gap.md) - `dxca.conf`, `DXCA_*` env precedence, per-app profiles, and cold POD config gaps.
- [deploy/gap](deploy/gap.md) - builtin/app-local staging, ARM64/Rosetta manifests, and `install_name` audit gaps.
- [tests/gap](tests/gap.md) - offline PCM oracle tests, PBT/Ephyra coverage, Wine `dsound` conformance, and wild qualification gaps.
- [tracing/gap](tracing/gap.md) - RT bounded trace ring, JSON/Perfetto export, and clock bracket gaps.
- [verification/gap](verification/gap.md) - meta-verification, `@formal-binding`, Tier 1 Lean reflection, and `--strict` CI gaps.
- [benchmarks/gap](benchmarks/gap.md) - `dxca-bench` DSP CPU budget, bridge op-count budget, and CoP A/B qualification gaps.

## Domain Logs

- [architecture/log](architecture/log.md) - architecture ADR log.
- [bridge/log](bridge/log.md) - bridge ADR log.
- [backend/log](backend/log.md) - CoreAudio & DSP backend ADR log.
- [openal/log](openal/log.md) - OpenAL frontend ADR log.
- [dsound/log](dsound/log.md) - DirectSound frontend ADR log.
- [wasapi/log](wasapi/log.md) - WASAPI frontend ADR log.
- [xaudio2/log](xaudio2/log.md) - XAudio2 frontend ADR log.
- [winmm/log](winmm/log.md) - WinMM audio & MIDI ADR log.
- [asio/log](asio/log.md) - ASIO driver ADR log.
- [dmusic/log](dmusic/log.md) - DirectMusic frontend ADR log.
- [xact/log](xact/log.md) - XACT engine frontend ADR log.
- [sapi/log](sapi/log.md) - SAPI 5 TTS frontend ADR log.
- [configuration/log](configuration/log.md) - configuration ADR log.
- [deploy/log](deploy/log.md) - deployment ADR log.
- [tests/log](tests/log.md) - testing ADR log.
- [tracing/log](tracing/log.md) - tracing & observability ADR log.
- [verification/log](verification/log.md) - formal verification & RT-audit ADR log.
- [benchmarks/log](benchmarks/log.md) - benchmark & regression policy ADR log.

## Topics

- architecture: [requirements](architecture/requirements.md), [spec](architecture/spec.md) - 4-binary split, unified IR, 3-plane transport, WoW64/ARM64 readiness (`R-ARCH-*`).
- bridge: [requirements](bridge/requirements.md), [spec](bridge/spec.md) - `wine_unix_call` dispatch, ABI lockstep, shared rings/pools/tables (`R-BRG-*`).
- backend: [requirements](backend/requirements.md), [spec](backend/spec.md) - CoreAudio `AUHAL`, hard-RT IOProc, epoch reclamation, unified DSP (`R-BACK-*`).
- openal: [requirements](openal/requirements.md), [spec](openal/spec.md) - OpenAL 1.1 + `ALC_EXT_EFX` + Phase 1 CoP target (`R-OAL-*`).
- dsound: [requirements](dsound/requirements.md), [spec](dsound/spec.md) - DirectSound 8 COM, circular buffers, DS3D, EAX 1.0–5.0 (`R-DS-*`).
- wasapi: [requirements](wasapi/requirements.md), [spec](wasapi/spec.md) - `mmdevapi.dll` WASAPI shared-mode ring, `IAudioClock`, hot-switch (`R-WASAPI-*`).
- xaudio2: [requirements](xaudio2/requirements.md), [spec](xaudio2/spec.md) - `xaudio2_7`/`2_9` & `x3daudio1_7` voice graph offload (`R-XA2-*`).
- winmm: [requirements](winmm/requirements.md), [spec](winmm/spec.md) - `waveOut` delegation via WASAPI, `DLSSynth` MIDI Out, and CoreMIDI In (`R-WINMM-*`).
- asio: [requirements](asio/requirements.md), [spec](asio/spec.md) - clean-room LGPL-2.1-or-later COM ASIO driver (`R-ASIO-*`).
- dmusic: [requirements](dmusic/requirements.md), [spec](dmusic/spec.md) - DirectMusic 8 COM (`dmusic`, `dmime`, `dmloader`, `dmsynth`) offload (`R-DMUS-*`).
- xact: [requirements](xact/requirements.md), [spec](xact/spec.md) - `xactengine2_0`–`3_7.dll` XWB/XSB/XGS cue engine over `MixerRt` (`R-XACT-*`).
- sapi: [requirements](sapi/requirements.md), [spec](sapi/spec.md) - `sapi.dll` SAPI 5 TTS COM over non-RT macOS Speech Synthesis PCM (`R-SAPI-*`).
- configuration: [requirements](configuration/requirements.md), [spec](configuration/spec.md) - `dxca.conf`, `DXCA_*` precedence, cold POD snapshot (`R-CFG-*`).
- deploy: [requirements](deploy/requirements.md), [spec](deploy/spec.md) - Wine builtin/app-local staging, Rosetta & ARM64 Wine, `install_name` (`R-DEPLOY-*`).
- tests: [requirements](tests/requirements.md), [spec](tests/spec.md) - deterministic offline PCM oracle, PBT/Ephyra, Wine conformance, wild runs (`R-TEST-*`).
- tracing: [requirements](tracing/requirements.md), [spec](tracing/spec.md) - RT trace ring, non-RT Chrome/Perfetto export, clocks (`R-TRACE-*`).
- verification: [requirements](verification/requirements.md), [spec](verification/spec.md) - meta-only formal verification policy, 5-stage loop, 9/9 tri-oracle replay, reflection hygiene, and RT audits (`R-VERIF-*`; domain proofs use `F-<DOMAIN>-*`).
- benchmarks: [requirements](benchmarks/requirements.md), [spec](benchmarks/spec.md) - DSP CPU budget, zero-syscall polling budget, CoP A/B gates (`R-BENCH-*`).
