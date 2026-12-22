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
| Architecture | partial | [architecture/gap](architecture/gap.md) | [architecture/log](architecture/log.md) | 4-binary PE/Unix split, unified DSP IR, 3-plane + capture transport, hard-RT `AUHAL` IOProc, and 6-arch builds verified (live `x86_64`/`ARM64EC` Wine sessions pending). |
| Bridge | partial | [bridge/gap](bridge/gap.md) | [bridge/log](bridge/log.md) | Code-generated `wine_unix_call` (`DXCA_OP_SET_THREAD_QOS` / `avrt.dll`), ABI hash lockstep, `x86_64`/`arm64` unixlib + `i386`/`x86_64`/`arm64ec`/`aarch64` PE builds verified (live 64-bit/ARM64EC Wine runs pending). |
| Backend | partial | [backend/gap](backend/gap.md) | [backend/log](backend/log.md) | `HALOutput` multi-rate hot-switch, optional `DXCA_HRTF`, full DSP/EFX pipeline (`dxca-bench` `<5.4%`), and `DXCA_CAPTURE=auto` safe fallback verified (physical Bluetooth/USB route switch & interactive TCC mic pending). |
| OpenAL | done | [openal/gap](openal/gap.md) | [openal/log](openal/log.md) | Phase 1 `openal32.dll` + full `ALC_EXT_EFX` (13 EFX) + `AL_SOFT_{loop_points,source_latency,block_alignment,MSADPCM}` + `AL_EXT_IMA4` + `ALC_SOFT_{pause_device,loopback,HRTF}` + TLC verified. |
| DirectSound | partial | [dsound/gap](dsound/gap.md) | [dsound/log](dsound/log.md) | `dsound.dll` + `dsdmo.dll` COM, `SetFX`, EAX 1–5, DS3D, `Notify`, capture, 7/7 conformance, `harness-dsound-fx-x86`, and 45s SFIV A/B pass (GUI full-scene/mic pending). |
| WASAPI | partial | [wasapi/gap](wasapi/gap.md) | [wasapi/log](wasapi/log.md) | `mmdevapi.dll` shared/exclusive, loopback, volume, meter, clock, spatial, and `harness-wasapi-mmcss-x86` (`rt_underruns=0`) pass (wild middleware pending). |
| XAudio2 | partial | [xaudio2/gap](xaudio2/gap.md) | [xaudio2/log](xaudio2/log.md) | `xaudio2_0..9`, `xapofx`, `x3daudio`, custom `IXAPO`, `xWMA`, and `harness-xaudio2-scene-x86` (`32` voices, `rt_underruns=0`) pass (wild titles pending). |
| WinMM / MIDI | partial | [winmm/gap](winmm/gap.md) | [winmm/log](winmm/log.md) | `waveOut`, `DLSSynth` MIDI Out, `CoreMIDI` Out/In (`MIDIGetNumberOfDestinations`/`Sources`), harnesses, and `coremidi` specs pass (wild titles pending). |
| ASIO | partial | [asio/gap](asio/gap.md) | [asio/log](asio/log.md) | Clean-room LGPL-2.1-or-later `dxcaasio.dll` COM (`__thiscall`, `Int32LSB`, QoS QPC pump), `dxca-asio-core-spec`, and `harness-asio-x86` pass (DAW/rhythm hosts pending). |
| DirectMusic | partial | [dmusic/gap](dmusic/gap.md) | [dmusic/log](dmusic/log.md) | 8 COM DLLs, SMF/DMSG/WAVE/DLS parsers, `DXCA_MIDI_ACT_LOAD_BANK`, `dxca-dmusic-core-spec`, and Wine `harness-dmusic-x86` (`rt_underruns=0`, AUHAL `p99=28.54us`) verified (wild DX8/DX9 games pending). |
| XACT | partial | [xact/gap](xact/gap.md) | [xact/log](xact/log.md) | 19 COM DLLs (`xactengine2_0`–`3_7`), WBND/SDBK/XGSF parsers, ADPCM, `dxca-xact-core-spec`, and Wine `harness-xact-x86` (`rt_underruns=0`, AUHAL `p99=13.71us`) verified (wild XNA titles pending). |
| SAPI TTS | partial | [sapi/gap](sapi/gap.md) | [sapi/log](sapi/log.md) | Clean-room `sapi.dll` COM (`ISpVoice`, tokens, XML), `DXCA_OP_TTS_COMMAND` (`avspeech` default + `say` + `tone`), `dxca.conf`, `dxca-sapi-core-spec`, and Wine `harness-sapi-x86` verified (commercial apps pending). |
| Configuration | partial | [configuration/gap](configuration/gap.md) | [configuration/log](configuration/log.md) | `dxca.conf`, `DXCA_*` precedence, per-app profiles, clamping, log sink, and cold POD snapshot implemented (`dxca-config-parser-spec`; wild per-game profiles pending). |
| Deployment | partial | [deploy/gap](deploy/gap.md) | [deploy/log](deploy/log.md) | Multi-arch cross builds, `install_name` audits, `package_release.py`, `packaging/install.sh`, and `dxmt9` coexistence test verified (live Rosetta/ARM64EC title runs pending). |
| Tests | partial | [tests/gap](tests/gap.md) | [tests/log](tests/log.md) | Offline PCM/EFX/ring/frontends PBT + RT DSP Jury/FDN stability suite, 7/7 `dsound` conformance, 9 Ephyra PBTs, 4 runtime hunters, and 21 Wine PE harnesses (`11` WAV-tap PCM-gated + `conf-multiapi-x86` 44-DLL negative/ABI suite + `stress-concurrency-x86` MT stress) pass (GUI SFIV & wild titles pending). |
| Tracing | partial | [tracing/gap](tracing/gap.md) | [tracing/log](tracing/log.md) | Hard-RT `RtTraceRing`, JSON/Perfetto drain, PE QPC/Mach clock brackets, PE Perfetto build guard, and `.gitignore` retention verified (optional `.pftrace` SDK subproject pending). |
| Verification | done | [verification/gap](verification/gap.md) | [verification/log](verification/log.md) | 37 TLA+ configs (`14/14` bidirectional tables), 32 Lean 4 modules (`736` thm), `13` generated headers (`435` `@lean-extracted` fns, `229` SDK-verified ABI constants), `60` `@formal-binding` files (`34/34` `F-*`), `300`-export ABI/swprintf audit, RT DSP stability + 9/9 tri-oracle replay, `--strict` CI gates, and RT symbol audits verified. |
| Benchmarks | partial | [benchmarks/gap](benchmarks/gap.md) | [benchmarks/log](benchmarks/log.md) | `dxca-bench`, `openal_efx_bench_x86`, 9 Wine harness runs (`rt_underruns=0`), SFIV 45s A/B, and CoP `snd_efx on` pass (CoP `FEX_DISKCACHE=1` & GUI SFIV pending). |

## Update Rule

Update the owning domain `gap.md` when a requirement is partial, missing, or newly evidenced. Update this root index only when domain ownership, overall status, or navigation changes.
