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
| Bridge | partial | [bridge/gap](bridge/gap.md) | [bridge/log](bridge/log.md) | Code-generated `wine_unix_call`, ABI hash lockstep, control/PCM/cursor/capture planes (`x86_64`/`arm64ec` pending). |
| Backend | partial | [backend/gap](backend/gap.md) | [backend/log](backend/log.md) | `HALOutput` hot-switch, full DSP pipeline (`dxca-bench` `<5.4%`), capture ring (live mic/`HRTF` pending). |
| OpenAL | done | [openal/gap](openal/gap.md) | [openal/log](openal/log.md) | Phase 1 `openal32.dll` + `ALC_EXT_EFX` + `EAX2.0` + `alcCapture*` + TLC (CoP `snd_efx on` & EFX bench verified). |
| DirectSound | partial | [dsound/gap](dsound/gap.md) | [dsound/log](dsound/log.md) | `dsound.dll` COM, circular `Lock`/`Unlock`, DS3D, `Notify`, EAX 2.0, capture implemented (`dsound_probe_x86`; Wine conformance/wild game pending). |
| WASAPI | partial | [wasapi/gap](wasapi/gap.md) | [wasapi/log](wasapi/log.md) | `mmdevapi.dll` shared-mode ring, rate conversion, atomic `IAudioClock`, capture implemented (`wasapi_probe_x86` & `winmm waveOut` wired; wild middleware/hot-switch pending). |
| XAudio2 | partial | [xaudio2/gap](xaudio2/gap.md) | [xaudio2/log](xaudio2/log.md) | `xaudio2_7`/`2_9` & `x3daudio1_7` COM/voice graph, FIFO callbacks, zero-syscall `GetState`, XAPO reverb, ADPCM, and `X3DAudio` implemented (`dxca-xaudio2-core-spec`, `xaudio2_probe_x86`; wild commercial titles/xWMA pending). |
| WinMM / MIDI | partial | [winmm/gap](winmm/gap.md) | [winmm/log](winmm/log.md) | `waveOut` over `dxca` WASAPI verified (`wasapi_probe_x86`) and isolated `DLSSynth` MIDI (`dxca-dlssynth-midi-spec`, `midi_probe_x86`) wired (wild title/SF2 runs pending). |
| Configuration | not started | [configuration/gap](configuration/gap.md) | [configuration/log](configuration/log.md) | `dxca.conf`, `DXCA_*` precedence, per-app profiles, cold POD snapshot. |
| Deployment | not started | [deploy/gap](deploy/gap.md) | [deploy/log](deploy/log.md) | Builtin/app-local Wine staging, Rosetta + ARM64 Wine, `install_name` audit. |
| Tests | partial | [tests/gap](tests/gap.md) | [tests/log](tests/log.md) | Offline PCM/EFX/ring PBT (`mixer_efx_prop`, `runtime_ring_prop`), real `hunt_temporal`, and CoP `snd_efx on` verified (`dsound` oracle pending Phase 2). |
| Tracing | partial | [tracing/gap](tracing/gap.md) | [tracing/log](tracing/log.md) | RT bounded trace ring, non-RT JSON/Perfetto export, clock brackets. |
| Verification | partial | [verification/gap](verification/gap.md) | [verification/log](verification/log.md) | 10-config TLA+, Ephyra replay, RT audits, and real-runtime PBT/temporal hunt verified (Phase 2 `dsound` counters pending). |
| Benchmarks | partial | [benchmarks/gap](benchmarks/gap.md) | [benchmarks/log](benchmarks/log.md) | `dxca-bench`, `openal_efx_bench_x86` (`3.1x–3.6x` CPU win), and CoP `snd_efx on` verified (`FEX_DISKCACHE=1` CoP parity pending). |

## Update Rule

Update the owning domain `gap.md` when a requirement is partial, missing, or newly evidenced. Update this root index only when domain ownership, overall status, or navigation changes.
