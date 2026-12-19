---
type: "Spec Requirements"
title: "Configuration Requirements"
description: "Runtime configuration (dxca.conf), DXCA_* environment variable precedence, per-app profiles, and cold POD config snapshot contracts."
tags: [specs, configuration, requirements]
---

# Configuration Requirements

Defines configuration parsing, precedence, and cold bridge delivery for `dxca`.

## 1. Sources & Precedence

**R-CFG-1.1** Runtime settings MUST resolve deterministically in descending precedence:

1. Explicit `DXCA_*` environment variables.
2. Matching per-executable profile section (`[app:<exe_basename>]`, case-insensitive) in `dxca.conf`.
3. `[default]` / top-level keys in `dxca.conf`.
4. Compiled defaults.

**R-CFG-1.2** `dxca.conf` discovery MUST check `DXCA_CONFIG` (when set), then `<app_dir>/dxca.conf`, then `<user_config>/dxca/dxca.conf`, failing silently to defaults if no file exists unless `DXCA_CONFIG` points to a missing explicit path (which logs a warning).

## 2. Cold POD Snapshot & Validation

**R-CFG-2.1** Configuration MUST be parsed once at PE/Unix bridge initialization into a fixed-layout POD `DxcaRuntimeConfig` struct and passed cold across `wine_unix_call`. Hot audio loops MUST NOT re-parse files or call `getenv`.

**R-CFG-2.2** Out-of-range numeric values (e.g., `DXCA_PERIOD_FRAMES` outside `64..2048`, `DXCA_MAX_VOICES` outside `16..512`, invalid `DXCA_SAMPLE_RATE`) MUST clamp or fall back to safe defaults with a single diagnostic warning, never crashing or causing divide-by-zero in the DSP engine.

**R-CFG-2.3** Audio capture and MIDI knobs (`DXCA_CAPTURE` defaulting to `silence`, `DXCA_MIDI_SYNTH` defaulting to `1`, and `DXCA_SOUNDFONT_PATH` optional DLS/SF2 path) MUST resolve cold into `DxcaRuntimeConfig` with the same precedence rules (`R-CFG-1.1`).

**R-CFG-2.4** `DXCA_ASYNC_SUBMIT` (`0` | `1`, default `1`) MUST resolve cold into `DxcaRuntimeConfig` with the same precedence rules (`R-CFG-1.1`). Invalid values MUST fall back to `1` and log a single diagnostic warning.

**R-CFG-2.5** SAPI 5 TTS and CoreMIDI virtual-port knobs (`tts_backend` / `DXCA_TTS_BACKEND` = `avspeech` | `say` | `tone` | `auto`, default `avspeech`, optional `tts_voice` / `DXCA_TTS_VOICE`, and `coremidi_virtual_ports` / `DXCA_COREMIDI_VIRTUAL_PORTS` = `0` | `1`, default `1`) MUST resolve cold into `DxcaRuntimeConfig` and `ResolvedConfig` using standard precedence (`R-CFG-1.1`).

**R-CFG-2.6** Spatial, voice-processing, pre-mix bus, and external IPC knobs (`tts_backend = ipc`, `tts_ipc_socket` / `DXCA_TTS_IPC_SOCKET`, `tts_gain_db` / `DXCA_TTS_GAIN_DB` clamped `-48.0..12.0`, `head_tracking` / `DXCA_HEAD_TRACKING` = `0|1|auto|ipc`, `head_tracking_socket` / `DXCA_HEAD_TRACKING_SOCKET`, `hrtf_profile` / `DXCA_HRTF_PROFILE` = `fast|kemar|sofa`, `hrtf_sofa_path` / `DXCA_HRTF_SOFA_PATH`, and `capture_voice_processing` / `DXCA_CAPTURE_VOICE_PROCESSING` = `0|1`) MUST follow cold snapshot parsing and precedence rules (`R-CFG-1.1`, `R-CFG-2.1`).

## 3. Diagnostic Knobs

**R-CFG-3.1** Diagnostic outputs (`DXCA_LOG_LEVEL`, `DXCA_LOG_PATH`, `DXCA_METRICS`, `DXCA_TAP_WAV_PATH`) MUST default to minimal/off (`err`, no WAV capture, zero runtime overhead) and MUST NEVER write files directly from the `AUHAL` RT IOProc.

## 4. Formal Obligations (`F-CFG-*`)

**F-CFG-1.1** *(Traces to `R-CFG-1.1`, `R-CFG-2.1`)* Four-tier runtime configuration resolution (`env > app > global > default`) MUST satisfy strict precedence monotonicity, and `avrt::resolveAvrtPriority` MUST reject out-of-range priority adjustments (`[-2, +2]`) and never promote non-audio tasks to `DXCA_THREAD_QOS_REALTIME_AUDIO` (`DxcaCore.UpperStateMachines`). *Exclusions:* OS filesystem INI encoding errors and macOS `pthread_set_qos_class_self_np` scheduler internals.
