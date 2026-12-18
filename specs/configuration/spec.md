---
type: "Spec"
title: "Configuration Specification"
description: "Configuration parser, per-app profile matching, and cold POD snapshot delivery across winedxca."
tags: [specs, configuration, spec]
---

# Configuration Specification

## Overview

`dxca` resolves `dxca.conf` and `DXCA_*` environment variables once on bridge attach into a fixed-width `DxcaRuntimeConfig` POD snapshot (`R-CFG-1.1`–`3.1`). See [requirements](requirements.md), [log](log.md), and [gap](gap.md).

## Resolution Pipeline

```mermaid
flowchart LR
    File["dxca.conf (DXCA_CONFIG / app-dir / user-dir)"] --> Merge["Profile Merge ([default] + [app:exe])"]
    Env["DXCA_* Environment Overrides"] --> Merge
    Merge --> Clamp["Clamp & Validate Ranges"]
    Clamp --> POD["DxcaRuntimeConfig POD -> wine_unix_call(attach)"]
```

## Knobs Summary

The authoritative master knob table lives in `agents/rules/environment_variables.rules.md` (`DXCA_CONFIG`, `DXCA_ASYNC_SUBMIT`, `DXCA_PERIOD_FRAMES`, `DXCA_SAMPLE_RATE`, `DXCA_RESAMPLER`, `DXCA_HRTF`, `DXCA_HRTF_PROFILE`, `DXCA_HRTF_SOFA_PATH`, `DXCA_HEAD_TRACKING`, `DXCA_BT_POP_GUARD`, `DXCA_NIGHT_MODE`, `DXCA_MASTER_GAIN_DB`, `DXCA_DIALOGUE_BOOST_DB`, `DXCA_MUTE_ON_FOCUS_LOST`, `DXCA_BG_VOLUME`, `DXCA_MAX_VOICES`, `DXCA_EAX`, `DXCA_FORCE_STEREO`, `DXCA_CAPTURE`, `DXCA_CAPTURE_VOICE_PROCESSING`, `DXCA_MIDI_SYNTH`, `DXCA_MIDI_GAIN_DB`, `DXCA_SOUNDFONT_AUTO`, `DXCA_SOUNDFONT_PATH`, `DXCA_COREMIDI_VIRTUAL_PORTS`, `DXCA_TTS_BACKEND`, `DXCA_TTS_VOICE`, `DXCA_TTS_IPC_SOCKET`, `DXCA_TTS_GAIN_DB`, `DXCA_ASIO_HEADLESS`, `DXCA_STATUS_ENABLE`, `DXCA_STATUS_DIR`, `DXCA_LOG_LEVEL`, `DXCA_LOG_PATH`, `DXCA_METRICS`, `DXCA_TAP_WAV_PATH`).

## Verification

| Requirement | Verification Target |
|---|---|
| `R-CFG-1.1`–`1.2` | Native INI parser & precedence unit tests (`env > app > default > compiled`) |
| `R-CFG-2.1`–`2.2` | Invalid/out-of-range clamping tests + POD layout `static_assert`s |
| `R-CFG-3.1` | Default-off assertion + non-RT WAV tap ring drain test |
