---
type: "Spec Gap Index"
title: "Spec Gap Overview"
description: "Root rollup for domain-owned dxca implementation and evidence gaps."
tags: [specs, gap, index]
---

# Spec Gap Overview

Project-level gap index. Detailed rows live in each topic's `gap.md`; accepted decisions live in each topic's `log.md`.

## Domain Overview

| Domain | Status | Current gap | Log | Scope |
|---|---|---|---|---|
| Architecture | not started | [architecture/gap](architecture/gap.md) | [architecture/log](architecture/log.md) | 4-binary PE/Unix split, unified DSP IR, 3-plane shared transport, WoW64/ARM64 readiness. |
| Bridge | partial | [bridge/gap](bridge/gap.md) | [bridge/log](bridge/log.md) | Code-generated `wine_unix_call` dispatch, ABI hash lockstep, `SharedControlRing`/`SharedPcmPool`/`SharedCursorTable`. |
| Backend | not started | [backend/gap](backend/gap.md) | [backend/log](backend/log.md) | CoreAudio `AUHAL` output/capture, hot-switch, hard-RT mixer/resampler/3D/EFX, epoch reclamation. |
| OpenAL | not started | [openal/gap](openal/gap.md) | [openal/log](openal/log.md) | `openal32.dll` OpenAL 1.1 + `ALC_EXT_EFX` + capture + Phase 1 CoP qualification. |
| DirectSound | not started | [dsound/gap](dsound/gap.md) | [dsound/log](dsound/log.md) | `dsound.dll` COM, circular `Lock`/`Unlock`, DS3D, `IDirectSoundNotify`, EAX 1–5, capture. |
| WASAPI | not started | [wasapi/gap](wasapi/gap.md) | [wasapi/log](wasapi/log.md) | `mmdevapi.dll` shared-mode ring, rate conversion, atomic `IAudioClock`, hot-switch (Phase 3). |
| XAudio2 | not started | [xaudio2/gap](xaudio2/gap.md) | [xaudio2/log](xaudio2/log.md) | `xaudio2_7`/`2_9` & `x3daudio1_7` voice graph, callbacks, XAPO reverb (Phase 4). |
| WinMM / MIDI | not started | [winmm/gap](winmm/gap.md) | [winmm/log](winmm/log.md) | `waveOut` over WASAPI and isolated `DLSSynth` MIDI offload (Phase 4). |
| Configuration | not started | [configuration/gap](configuration/gap.md) | [configuration/log](configuration/log.md) | `dxca.conf`, `DXCA_*` precedence, per-app profiles, cold POD snapshot. |
| Deployment | not started | [deploy/gap](deploy/gap.md) | [deploy/log](deploy/log.md) | Builtin/app-local Wine staging, Rosetta + ARM64 Wine, `install_name` audit. |
| Tests | partial | [tests/gap](tests/gap.md) | [tests/log](tests/log.md) | Native PCM oracle, PBT/Ephyra, cost-guided hunt, Wine `dsound` oracle, wild runs. |
| Tracing | partial | [tracing/gap](tracing/gap.md) | [tracing/log](tracing/log.md) | RT bounded trace ring, non-RT JSON/Perfetto export, clock brackets. |
| Verification | partial | [verification/gap](verification/gap.md) | [verification/log](verification/log.md) | 10-config TLA+ suite, TLA↔C++ counterexample replay, RT alloc/symbol audits. |
| Benchmarks | not started | [benchmarks/gap](benchmarks/gap.md) | [benchmarks/log](benchmarks/log.md) | `dxca-bench` DSP CPU budget, zero-syscall polling budget, CoP A/B gates. |

## Update Rule

Update the owning domain `gap.md` when a requirement is partial, missing, or newly evidenced. Update this root index only when domain ownership, overall status, or navigation changes.
