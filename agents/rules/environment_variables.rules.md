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
| `DXCA_HRTF` | `0` \| `1` \| `auto` | `auto` | `specs/backend/` | Enable headphone HRTF binaural spatialization (`auto` enables on headphones/Bluetooth). |
| `DXCA_HRTF_PROFILE` | `fast` \| `kemar` \| `sofa` | `fast` | `specs/backend/` | Spec'd HRTF impulse backend (`fast` = lightweight ITD/head-shadow, `kemar` = compact KEMAR HRIR FIR, `sofa` = custom table). |
| `DXCA_HRTF_SOFA_PATH` | file path | unset | `specs/backend/` | Spec'd external HRIR/SOFA dataset path when `DXCA_HRTF_PROFILE=sofa`. |
| `DXCA_HEAD_TRACKING` | `0` \| `1` \| `auto` | `0` | `specs/backend/` | Spec'd AirPods/Beats `CoreMotion` 3D listener head tracking on non-RT helper thread. |
| `DXCA_BT_POP_GUARD` | `0` \| `1` | `1` | `specs/backend/` | Bluetooth safe period floor (>=512 frames) + 10ms de-click fade-in on start/hot-switch. |
| `DXCA_NIGHT_MODE` | `0` \| `1` | `0` | `specs/backend/` | Enable Night Mode dynamic range compressor on final mix output (`night_mode` in `dxca.conf`). |
| `DXCA_MASTER_GAIN_DB` | `-48.0..12.0` | `0.0` | `specs/backend/` | Master output trim in dB (`master_gain_db` in `dxca.conf`). |
| `DXCA_DIALOGUE_BOOST_DB` | `0.0..12.0` | `0.0` | `specs/backend/` | Spec'd vocal presence peaking biquad boost around 1.8–2.2 kHz (`0.0` = bypass). |
| `DXCA_MUTE_ON_FOCUS_LOST` | `0` \| `1` | `1` | `specs/bridge/` | Automatically attenuate/mute game audio when owned Win32 window loses focus. |
| `DXCA_BG_VOLUME` | `0.0..1.0` | `0.0` | `specs/bridge/` | Linear gain multiplier applied when backgrounded (`0.0` = mute). |
| `DXCA_MAX_VOICES` | `16..512` | `128` | `specs/backend/` | Hard voice slot cap in the unified DSP mixer. |
| `DXCA_EAX` | `0` \| `1` | `1` | `specs/dsound/`, `specs/openal/` | Enable EAX 1.0–5.0 / `ALC_EXT_EFX` reverb processing. |
| `DXCA_FORCE_STEREO` | `0` \| `1` | `0` | `specs/backend/` | Force stereo downmix output regardless of host multichannel layout. |
| `DXCA_CAPTURE` | `off` \| `silence` \| `auto` | `silence` | `specs/backend/`, `specs/openal/`, `specs/dsound/` | Control capture input (`silence` returns valid zeroed frames without mic TCC prompt). |
| `DXCA_CAPTURE_VOICE_PROCESSING` | `0` \| `1` | `0` | `specs/backend/` | Spec'd opt-in `kAudioUnitSubType_VoiceProcessingIO` capture (hardware AEC/AGC/NS) when `DXCA_CAPTURE=auto`. |
| `DXCA_MIDI_SYNTH` | `0` \| `1` | `1` | `specs/winmm/` | Enable isolated `kAudioUnitSubType_DLSSynth` MIDI synthesis (Phase 4). |
| `DXCA_MIDI_GAIN_DB` | `-48.0..12.0` | `0.0` | `specs/winmm/` | Gain trim in dB applied to `DLSSynth` MIDI output relative to game PCM (`midi_gain_db`). |
| `DXCA_SOUNDFONT_AUTO` | `0` \| `1` | `1` | `specs/winmm/` | Auto-discover `.sf2`/`.dls` banks in `~/Library/Audio/Sounds/Banks` and `/Library/Audio/Sounds/Banks`. |
| `DXCA_SOUNDFONT_PATH` | file path | built-in DLS | `specs/winmm/` | Optional DLS/SF2 soundbank path for `DLSSynth` MIDI output (overrides auto-discovery). |
| `DXCA_COREMIDI_VIRTUAL_PORTS` | `0` \| `1` | `1` | `specs/winmm/` | Auto-create CoreMIDI `"dxca Virtual Out"` / `"dxca Virtual In"` endpoints for DAW & WebMIDI routing. |
| `DXCA_TTS_BACKEND` | `avspeech` \| `say` \| `ipc` \| `tone` \| `auto` | `avspeech` | `specs/sapi/` | SAPI 5 speech synthesis backend (`avspeech` = `AVFAudio` `AVSpeechSynthesizer` with headless auto-fallback; `say` = `/usr/bin/say`; `ipc` = spec'd `AF_UNIX` external daemon; `tone` = offline PCM). |
| `DXCA_TTS_VOICE` | voice name / ID | system default | `specs/sapi/` | Optional macOS voice name, identifier, or BCP-47 tag override for `sapi.dll`. |
| `DXCA_TTS_IPC_SOCKET` | file path | `/tmp/dxca-tts.sock` | `specs/sapi/` | Spec'd `AF_UNIX` socket path for external neural/LLM TTS daemon when `DXCA_TTS_BACKEND=ipc`. |
| `DXCA_TTS_GAIN_DB` | `-48.0..12.0` | `0.0` | `specs/backend/`, `specs/sapi/` | Spec'd independent gain trim in dB applied to SAPI TTS output bus relative to game PCM. |
| `DXCA_ASIO_HEADLESS` | `0` \| `1` | `0` | `specs/asio/` | Bypass interactive Win32 dialog inside `dxcaasio.dll::controlPanel()` for non-interactive runs. |
| `DXCA_STATUS_ENABLE` | `0` \| `1` | `1` | `specs/tracing/` | Publish non-RT `DxcaLiveStatusSnapshot` mmap telemetry for `dxca-mon`. |
| `DXCA_STATUS_DIR` | directory path | `/tmp` | `specs/tracing/` | Override directory where `dxca-status-<pid>-<inst>.bin` files are written. |
| `DXCA_LOG_LEVEL` | `none` \| `err` \| `warn` \| `info` \| `trace` | `err` | `specs/configuration/` | Cold diagnostic log verbosity (never logged on RT IOProc). |
| `DXCA_LOG_PATH` | file path | stderr / disabled | `specs/configuration/` | Optional log sink path. |
| `DXCA_METRICS` | `0` \| `1` | `0` | `specs/benchmarks/` | Enable lock-free atomic mixer/underrun/bridge counters. |
| `DXCA_TAP_WAV_PATH` | file path | unset | `specs/tests/` | Optional debug ring-buffered post-mix WAV capture (non-RT writer thread). |
| `DXCA_TRACE_PATH` | file path | unset | `specs/tracing/` | Optional Unix-side Chrome/Perfetto JSON trace output drained from `RtTraceRing`. |

See `specs/configuration/requirements.md` (`R-CFG-*`) for validation and clamping behavior.
