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
| DirectSound | partial | [dsound/gap](dsound/gap.md) | [dsound/log](dsound/log.md) | `dsound.dll` + `dsdmo.dll` COM, `SetFX` (9 DMOs + custom third-party COM DMOs) + `DSCFX` AEC/NS, EAX 1.0–5.0, DS3D, `Notify`, capture, 7/7 Wine-oracle suites, and SFIV A/B verified (full-scene / live mic pending). |
| WASAPI | partial | [wasapi/gap](wasapi/gap.md) | [wasapi/log](wasapi/log.md) | `mmdevapi.dll` shared + exclusive mode, loopback, `IAudioEndpointVolume{,Ex}`, `IAudioMeterInformation`, `IAudioClockAdjustment`, `IPolicyConfig{,Vista}`, `ISpatialAudio{Client,MetadataClient}`, and `winmm` verified (wild runs pending). |
| XAudio2 | partial | [xaudio2/gap](xaudio2/gap.md) | [xaudio2/log](xaudio2/log.md) | `xaudio2_0..9.dll`, `xapofx1_0..1_5.dll`, `x3daudio1_0..1_7.dll`, XAPOFX DSP, Source/Submix/Master custom `IXAPO::Process`, ADPCM, MF `xWMA` + fallback, and `X3DAudio` verified (wild titles pending). |
| WinMM / MIDI | partial | [winmm/gap](winmm/gap.md) | [winmm/log](winmm/log.md) | `waveOut` over `dxca` WASAPI (`wasapi_probe_x86`), isolated `DLSSynth` MIDI, cold `DXCA_MIDI_SYNTH`/`DXCA_SOUNDFONT_PATH`, and SF2 fallback verified (`dxca-dlssynth-midi-spec`, `midi_probe_x86`; wild title runs pending). |
| Configuration | partial | [configuration/gap](configuration/gap.md) | [configuration/log](configuration/log.md) | `dxca.conf`, `DXCA_*` precedence, per-app profiles, clamping, log sink, and cold POD snapshot implemented (`dxca-config-parser-spec`; wild per-game profiles pending). |
| Deployment | partial | [deploy/gap](deploy/gap.md) | [deploy/log](deploy/log.md) | Multi-arch cross builds, `install_name` audits, `package_release.py`, `packaging/install.sh`, and `dxmt9` coexistence test verified (live Rosetta/ARM64EC title runs pending). |
| Tests | partial | [tests/gap](tests/gap.md) | [tests/log](tests/log.md) | Offline PCM/EFX/ring PBT, `7/7` Wine-oracle `dsound` conformance suites, `hunt_temporal`, CoP `snd_efx on`, and 45s SFIV `dsound` + `dxmt9` A/B verified (wild WASAPI/XAudio2 titles & live mic pending). |
| Tracing | partial | [tracing/gap](tracing/gap.md) | [tracing/log](tracing/log.md) | Hard-RT `RtTraceRing`, JSON/Perfetto drain, PE QPC/Mach clock brackets, PE Perfetto build guard, and `.gitignore` retention verified (optional `.pftrace` SDK subproject pending). |
| Verification | done | [verification/gap](verification/gap.md) | [verification/log](verification/log.md) | All 14 TLA+ TLC configs (`5 safety + 2 progress + 7 counterexamples`), live `control_ring`/`epoch`/`dsound_circular_cursor` Ephyra replay + counters, and `_dxcaAudioHalRenderCallback` RT symbol audit verified. |
| Benchmarks | partial | [benchmarks/gap](benchmarks/gap.md) | [benchmarks/log](benchmarks/log.md) | `dxca-bench`, `openal_efx_bench_x86` (`3.1x–3.6x` CPU win), SFIV 45s wild A/B, and CoP `snd_efx on` / `FEX_DISKCACHE=1` isolation verified (repeatable `FEX_DISKCACHE=1` CoP full-scene parity pending). |

## Update Rule

Update the owning domain `gap.md` when a requirement is partial, missing, or newly evidenced. Update this root index only when domain ownership, overall status, or navigation changes.
