---
type: "Spec Gap"
title: "Backend Gaps"
description: "Active implementation and evidence gaps for CoreAudio AUHAL and the unified DSP backend."
tags: [specs, backend, gap]
---

# Backend Gaps

Active divergences against [requirements](requirements.md) and [spec](spec.md).

| Gap | Requirements | Status | Missing work / evidence |
|---|---|---|---|
| Physical Bluetooth/USB hardware checks | `R-BACK-1.2`, `R-BACK-3.3` | partial | `HALOutput`, hardware enumeration, CoreAudio listeners, multi-step hot-switch stress (`dxca-audio-session-spec`), optional RT head-shadow HRTF (`dxca-mixer-rt-spec`), and full stereo/3D/EFX DSP (`dxca-bench`) verified; physical Bluetooth/USB route switch test pending hardware-in-loop. |
| Physical mic TCC capture check | `R-BACK-4.1`–`4.2` | partial | `SharedCaptureRing` drop-oldest overrun handling, silence fallback, and `DXCA_CAPTURE_AUTO` safe initialization verified (`dxca-audio-session-spec`, `openal_probe_x86.exe`); live hardware mic capture with granted TCC permission pending interactive test. |
| Head tracking (`CoreMotion` + `DHTR` v1 IPC) | `R-BACK-3.6` | partial | Non-RT `CMHeadphoneMotionManager` adapter, `DHTR` v1 `AF_UNIX SOCK_DGRAM` receiver (`HeadTracker`), `scripts/tools/dxca_headtrack_bridge.py` (`dxca-headtrack-bridge-spec`), lock-free seqlock quaternion propagation into `MixerRt`, and synthetic yaw rotation tests (`dxca-mixer-rt-spec`, `dxca-audio-session-spec`) implemented; physical AirPods sensor-in-the-loop check pending hardware run. |
| KEMAR / SOFA binaural HRIR convolution | `R-BACK-3.7` | partial | `DXCA_HRTF_PROFILE=fast\|kemar\|sofa` (`DXCA_HRTF_SOFA_PATH`), 32-tap KEMAR HRIR table (`hrtf_hrir.cpp`), cold `DXHR` loader + epoch-gated retirement (`dxca-mixer-rt-spec`, `dxca-audio-session-spec`) implemented; commercial game perceptual run pending. |
| Independent SAPI TTS & MIDI bus gain | `R-BACK-3.8` | partial | `DXCA_TTS_GAIN_DB` independent SAPI bus scaling alongside `DXCA_MIDI_GAIN_DB` (`config_parser_spec`, `sapi_com.cpp`) implemented; commercial voiceover mix tuning pending. |
| Opt-in `VoiceProcessingIO` AEC/NS capture | `R-BACK-4.3` | partial | `AuhalCapture` `kAudioUnitSubType_VoiceProcessingIO` path (`DXCA_CAPTURE_VOICE_PROCESSING=1`) with automatic `HALOutput` fallback and config wiring (`dxca-audio-session-spec`) implemented; live TCC mic VoIP loop check pending interactive test. |
| `DXHR` v2 container & expanded `-90°..+90°` / 64-tap grid | `R-BACK-3.9` | partial | `"DXH2"` v2 header validation (`GraphAndHrir.validateDxhrV2Spec`) and backward-compatible v1/v2 parsing landed in `hrir_loader.hpp`; expanded 64-tap runtime FIR storage and `-90°..+90°` elevation table interpolation in `HrirTable` remain pending. |
| Measured KEMAR dataset & `.sofa → .dxhr` converter | `R-BACK-3.10` | missing | Spec'd offline `scripts/tools/sofa_to_dxhr.py` preprocessor (min-phase/ITD split, diffuse-field EQ, grid resample) and baked measured MIT KEMAR default table pending implementation. |
| HRIR chunk crossfade & ARM64 NEON FIR fuzz gate | `R-BACK-3.11` | missing | Spec'd 16–32-sample coefficient/ITD crossfade, `vfmaq_f32` ARM64 NEON FIR vectorization, and `dxca-fuzz-bench` 128-voice `kemar` + head-tracking latency lane pending implementation. |
