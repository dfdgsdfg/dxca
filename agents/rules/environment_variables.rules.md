---
description: Master inventory of DXCA_* environment variables synchronized with specs/configuration/
paths:
  - "**/*"
alwaysApply: false
---

# Environment Variables (`DXCA_*`)

All runtime knobs are parsed cold into a POD config snapshot and passed across the PE/Unix bridge at device/context initialization. Precedence: `DXCA_*` environment variable > per-app profile in `dxca.conf` > global `dxca.conf` > compiled default.

| Variable | Type / Range | Default | Owner | Purpose |
|---|---|---|---|---|
| `DXCA_CONFIG` | file path | auto-search | `specs/configuration/` | Override path to `dxca.conf`. |
| `DXCA_ASYNC_SUBMIT` | `0` \| `1` | `1` | `specs/bridge/` | Enable default-on non-blocking PE->Unix control-ring submission (`0` forces per-command sync flush for A/B debugging). |
| `DXCA_PERIOD_FRAMES` | `64..2048` | `256` | `specs/backend/` | Requested CoreAudio `AUHAL` IO buffer frame count. |
| `DXCA_SAMPLE_RATE` | `0` (host) or `44100..192000` | `0` | `specs/backend/` | Mixer output sample rate (`0` = follow host device nominal rate). |
| `DXCA_RESAMPLER` | `linear` \| `cubic` \| `sinc` | `cubic` | `specs/backend/` | Pitch/sample-rate interpolation filter quality. |
| `DXCA_HRTF` | `0` \| `1` \| `auto` | `0` | `specs/backend/` | Enable headphone HRTF binaural spatialization (`TBD(Q-BACK-1)`). |
| `DXCA_MAX_VOICES` | `16..512` | `128` | `specs/backend/` | Hard voice slot cap in the unified DSP mixer. |
| `DXCA_EAX` | `0` \| `1` | `1` | `specs/dsound/`, `specs/openal/` | Enable EAX 1.0–5.0 / `ALC_EXT_EFX` reverb processing. |
| `DXCA_FORCE_STEREO` | `0` \| `1` | `0` | `specs/backend/` | Force stereo downmix output regardless of host multichannel layout. |
| `DXCA_CAPTURE` | `off` \| `silence` \| `auto` | `silence` | `specs/backend/`, `specs/openal/`, `specs/dsound/` | Control capture input (`silence` returns valid zeroed frames without mic TCC prompt). |
| `DXCA_MIDI_SYNTH` | `0` \| `1` | `1` | `specs/winmm/` | Enable isolated `kAudioUnitSubType_DLSSynth` MIDI synthesis (Phase 4). |
| `DXCA_SOUNDFONT_PATH` | file path | built-in DLS | `specs/winmm/` | Optional DLS/SF2 soundbank path for `DLSSynth` MIDI output (Phase 4). |
| `DXCA_LOG_LEVEL` | `none` \| `err` \| `warn` \| `info` \| `trace` | `err` | `specs/configuration/` | Cold diagnostic log verbosity (never logged on RT IOProc). |
| `DXCA_LOG_PATH` | file path | stderr / disabled | `specs/configuration/` | Optional log sink path. |
| `DXCA_METRICS` | `0` \| `1` | `0` | `specs/benchmarks/` | Enable lock-free atomic mixer/underrun/bridge counters. |
| `DXCA_TAP_WAV_PATH` | file path | unset | `specs/tests/` | Optional debug ring-buffered post-mix WAV capture (non-RT writer thread). |
| `DXCA_TRACE_PATH` | file path | unset | `specs/tracing/` | Optional Unix-side Chrome/Perfetto JSON trace output drained from `RtTraceRing`. |

See `specs/configuration/requirements.md` (`R-CFG-*`) for validation and clamping behavior.
