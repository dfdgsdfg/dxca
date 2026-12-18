---
type: "Spec Gap"
title: "Configuration Gaps"
description: "Active implementation and evidence gaps for dxca runtime configuration."
tags: [specs, configuration, gap]
---

# Configuration Gaps

Active divergences against [requirements](requirements.md) and [spec](spec.md).

| Gap | Requirements | Status | Missing work / evidence |
|---|---|---|---|
| Wild per-app `dxca.conf` tuning | `R-CFG-1.1`–`2.5`, `R-CFG-3.1` | partial | `config_parser.hpp`, `DXCA_*` precedence, clamping, log sink, `tts_backend`/`tts_voice`, and `dxca-config-parser-spec` implemented; per-game wild profiles under commercial benchmarks pending. |
| Future spatial, voice-processing & TTS IPC knobs | `R-CFG-2.6` | partial | `tts_backend=ipc`, `tts_ipc_socket`, `tts_gain_db`, `head_tracking`, `hrtf_profile`, `hrtf_sofa_path`, `capture_voice_processing`, `dialogue_boost_db` parser, POD config (`112 B`), and `dxca-config-parser-spec` / `dxca-bridge-abi-spec` implemented and verified; wild `.conf` game profiles pending. |
