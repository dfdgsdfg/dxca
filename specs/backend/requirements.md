---
type: "Spec Requirements"
title: "Backend Requirements"
description: "CoreAudio AUHAL lifecycle, dynamic device hot-switch, hard-RT IOProc, epoch reclamation, and unified DSP pipeline contracts."
tags: [specs, backend, requirements]
---

# Backend Requirements

Defines contracts for `winedxca.so`'s CoreAudio `AUHAL` driver, unified audio IR, and DSP pipeline.

## 1. CoreAudio `AUHAL` & Dynamic Device Recovery

**R-BACK-1.1** Audio output MUST bind to macOS CoreAudio via `AudioComponentInstance` (`kAudioUnitSubType_HALOutput`) using float32 non-interleaved or interleaved canonical host PCM without Objective-C wrapper layers in the render path.

**R-BACK-1.2** `winedxca.so` MUST monitor `kAudioHardwarePropertyDefaultOutputDevice` and active device sample-rate/stream-format changes. On default-device switch (e.g., speakers <-> AirPods/USB DAC), the backend MUST transition output cleanly without crashing, leaking audio threads, or permanently silencing active voices.

**R-BACK-1.3** Device enumeration MUST return stable host device identifiers and names sufficient for both OpenAL `ALC_ENUMERATE_ALL_EXT` and `DirectSoundEnumerateA/W`.

## 2. Hard Real-Time IOProc & Epoch Reclamation

**R-BACK-2.1** The CoreAudio render callback MUST execute in bounded time with zero heap allocations/frees, zero blocking locks, zero Objective-C messaging, zero syscalls, and zero PE-thread waits.

**R-BACK-2.2** Control-thread updates to active voice lists, 3D listener state, and effect parameters MUST publish atomically (double-buffered/RCU-style snapshot or wait-free parameter ring) and retire old descriptors strictly behind `completedRenderEpoch`.

## 3. Unified DSP Pipeline

**R-BACK-3.1** The pure `renderBlock()` DSP engine MUST convert input PCM formats (`uint8`, `int16`, `int24`, `int32`, `float32`, mono/stereo/multichannel up to 7.1) into internal float32 mix buffers cleanly without clipping or NaN propagation.

**R-BACK-3.2** Voice playback MUST support continuous pitch/sample-rate conversion (`linear`, `cubic`, and `sinc` selectable via `DXCA_RESAMPLER`), maintaining fractional sample phase across block boundaries without clicks.

**R-BACK-3.3** 3D spatialization MUST implement distance attenuation (`Inverse`, `InverseClamped`, `Linear`, `LinearClamped`, `Exponent`, `ExponentClamped`, `None`), directional sound cones, Doppler pitch shift, stereo equal-power panning, and optional binaural HRTF (`R-BACK-3.7`).

**R-BACK-3.4** Auxiliary send buses MUST implement clean-room stereo algorithmic reverb covering `ALC_EXT_EFX` (`AL_EFFECT_REVERB` / `AL_EFFECT_EAXREVERB`) and DirectSound `EAX 1.0–5.0` presets/parameters, plus per-voice dry/wet low-pass/band-pass/high-pass biquad filters when `DXCA_EAX=1`.

**R-BACK-3.5** Master output summing MUST pass through a soft limiter / DC-block guard and smoothly zero-fade voices on buffer underrun or stop transitions to prevent pops.

**R-BACK-3.6** Optional spatial head tracking (`head_tracking` / `DXCA_HEAD_TRACKING = 0 | 1 | auto | ipc`, default `0`) MUST acquire headphone motion orientation via built-in `CoreMotion` (`CMHeadphoneMotionManager`) on non-RT threads or receive external 24-byte `DHTR` v1 `AF_UNIX SOCK_DGRAM` quaternion datagrams (`head_tracking_socket` / `DXCA_HEAD_TRACKING_SOCKET`, default `/tmp/dxca-headtrack.sock`) and publish lock-free atomic orientation quaternions composed onto `MixerRt`'s 3D listener basis (recentering on route connect/change), with zero `CoreMotion`, socket I/O, or Objective-C calls inside the `AUHAL` IOProc.

**R-BACK-3.7** Binaural HRTF rendering (`DXCA_HRTF=1|auto`) MUST support selectable HRIR profiles via `hrtf_profile` / `DXCA_HRTF_PROFILE = fast | kemar | sofa` (default `fast`, preserving the low-cost ITD/head-shadow path) and optional `hrtf_sofa_path` / `DXCA_HRTF_SOFA_PATH`. `kemar` embeds a compact MIT/public-domain minimum-phase HRIR impulse table (azimuth and elevation interpolation for front/back and vertical localization); external tables load cold on the non-RT control thread and swap behind `completedRenderEpoch` with fixed-size RT convolution buffers and zero RT allocations.

**R-BACK-3.8** Independent pre-mix bus gain controls (`tts_gain_db` / `DXCA_TTS_GAIN_DB = -48.0..12.0`, default `0.0`, alongside `midi_gain_db`) MUST scale injected SAPI TTS voices relative to game PCM before master summing without introducing master-bus EQ or dynamic range post-processing.

**R-BACK-3.9** Custom HRIR binary loading (`DXCA_HRTF_SOFA_PATH`) MUST support a forward-compatible `DXHR` v2 binary container alongside legacy `DXHR` v1 tables (`24 × 5 × 32`). `DXHR` v2 MUST support expanded elevation grids covering `-45°..+90°` or full `-90°..+90°`, configurable minimum-phase FIR tap counts in `{32, 64}`, explicit elevation axis breakpoints in degrees, fractional-sample ITD delays (`float` samples for left/right ears), strict file size (`<= 4 MiB`), finiteness checks, and fixed-size RT convolution buffers with zero RT heap allocations.

**R-BACK-3.10** `winedxca.so` MUST NOT link `libmysofa`, `libhdf5`, or `zlib`. Instead, `dxca` MUST provide a standalone offline preprocessor (`scripts/tools/sofa_to_dxhr.py`) that ingests AES69 `.sofa` HRIR datasets, resamples to target sample rates (`44100`/`48000` Hz), applies optional diffuse-field equalization, decomposes impulses into minimum-phase filters plus pure Woodworth/excess ITD delays, resamples spherical measurements onto uniform azimuth/elevation grids, and emits `DXHR` v2 files. The default embedded `kemar` profile MUST also upgrade from analytical approximations to a license-clean measured KEMAR table baked through the same minimum-phase pipeline.

**R-BACK-3.11** High-quality binaural rendering under rapid source motion or `CoreMotion`/`DHTR` head tracking MUST crossfade chunk transitions (`16–32` samples) when HRIR filter coefficients or ITD delays step to prevent audible zipper clicks, vectorize the `32`/`64`-tap FIR convolution loop on ARM64 via NEON `vfmaq_f32` (preserving scalar fallback on other targets), and enforce a `dxca-fuzz-bench` `kemar` 128-voice + head-tracking rotation gate within the `5.33 ms` callback budget.

## 4. CoreAudio Input / Capture Stream

**R-BACK-4.1** When audio capture is active (`DXCA_CAPTURE=auto`), `winedxca.so` MUST open an `AUHAL` input stream (`kAudioUnitScope_Input`) and write captured PCM frames into a lock-free Unix->PE `SharedCaptureRing` under the same hard-RT IOProc rules (`R-BACK-2.1`).

**R-BACK-4.2** When `DXCA_CAPTURE=silence` (default) or when macOS microphone TCC permission is denied or no capture hardware exists, capture devices MUST still initialize and enumerate cleanly while producing deterministic zero-filled silence frames without crashing or hanging callers.

**R-BACK-4.3** When `DXCA_CAPTURE=auto` and `capture_voice_processing` / `DXCA_CAPTURE_VOICE_PROCESSING = 1` (default `0`), `winedxca.so` MUST instantiate Apple's `kAudioUnitSubType_VoiceProcessingIO` for hardware acoustic echo cancellation (AEC), AGC, and noise suppression before pushing captured frames into `SharedCaptureRing`, automatically falling back to standard `HALOutput` input if unavailable or denied.

## 5. Formal Obligations (`F-BACK-*`)

**F-BACK-1.1** *(Traces to `R-BACK-2.2`)* Epoch-waterline reclamation MUST prevent freeing any slab/voice/HRIR snapshot whose `retiredAtEpoch >= completedRenderEpoch` and satisfy weak-fair `EventuallyReclaimed` progress (`DxcaCore.EpochLifetime`, `AudioEpochLifetime.tla`, 9/9 tri-oracle replay, Lean-checked `hunt_temporal --target epoch-reclaim`). *Exclusions:* host allocator fragmentation and OS scheduling delays.

**F-BACK-1.2** *(Traces to `R-BACK-1.2`, `R-BACK-1.3`)* CoreAudio hot-switch rate handoff MUST never mutate `configuredRate` while an `AUHAL` render callback is active (`DxcaCore.VoiceAndSwitch`, `AudioHotSwitch.tla`, 9/9 tri-oracle replay). *Exclusions:* CoreAudio HAL driver listener latency.

**F-BACK-1.3** *(Traces to `R-BACK-4.1`, `R-BACK-4.2`)* `SharedCaptureRing` drop-oldest overrun handling and `AuhalCapture::pushCapturedPcm` two-segment wraparound copy (`planCaptureRingPush`) MUST stay within `[0, capBytes)` and conserve written byte counts (`DxcaCore.EpochLifetime`, `DxcaCore.RtPeripherals`, `SharedCaptureRing.tla`). *Exclusions:* hardware microphone TCC permission prompts and audio ADC fidelity.

**F-BACK-1.4** *(Traces to `R-BACK-2.1`, `R-BACK-3.1`–`3.3`)* `MixerRt` internal RT SPSC command/tap rings, per-voice circular queue, 25-format `DXCA_FMT_*` decode layout (`frames * outChannels <= byteLength`, target Tier 1 Lean reflection), resampler `wrapResampleIndex`, and `hrirHist_` circular delay-line indexing MUST never overflow or index out of bounds (`DxcaCore.RtRings`, `DxcaCore.OpenAlAndDspBounds`). *Exclusions:* floating-point biquad/reverb/sinc SNR and wall-clock NEON latency (grounded by offline `renderBlock()` PCM oracles and `dxca-bench`).

**F-BACK-1.5** *(Traces to `R-BACK-3.6`, `R-BACK-3.7`, `R-BACK-3.9`)* `HeadTracker` single-writer SeqLock MUST guarantee tear-free snapshots on matching even sequence numbers, `DHTR` v1 datagrams MUST validate framing before quaternion mutation, legacy `DXHR` v1 (`"DXHR"`) and `DXHR` v2 (`"DXH2"`) magics MUST be strictly disjoint, and `DXHR` v2 entry offsets and bilinear 4-corner HRIR LUT indices MUST remain in bounds (`DxcaCore.WireValidate`, `DxcaCore.RtPeripherals`, `DxcaCore.GraphAndHrir`). *Exclusions:* ARM64/x86 hardware fence verification beyond C++11 acquire/release semantics and acoustic HRIR quality.

**F-BACK-2.1** *(Traces to `R-BACK-3.3`)* `MixerRt` effect consumers (`FdnReverbState::processBlock`, `AuxEffectState::processBlock`) MUST unpack all `DxcaCmdEfxEffectPayload` records through the Lean-extracted `DxcaCore.EfxSchema` sanitizers (`sanitizeReverbIr`, `computeFdnEffGainMilli`, `computeFdnPreDelaySamples`, `computeFdnLineLen`, `sanitizeEchoIr`, `sanitizeModIr`, `sanitizeDistortionIr`, `sanitizeCompressorIr`, `sanitizeVocalMorphIr`, `sanitizePitchShiftIr`, `unpackFreqShifterDirL/R`), guaranteeing BIBO-stable feedback (`|fb| < 1`), in-bounds delay-line and formant table indices (`phoneme < 30`), and strict silence at zero effect/slot gain. *Exclusions:* floating-point biquad/FDN spectral coloration beyond finite/bounded RMS invariants.

**F-BACK-2.2** *(Traces to `R-BACK-1.1`, `R-BACK-1.3`, `R-BACK-3.1`, `R-BACK-3.2`)* Spatial distance attenuation (`clampDistForModel`, `computeDistanceGainMilli`), Doppler pitch bounds (`computeDopplerPitchMilli ∈ [0.125x, 4.0x]`), LH<->RH Z-flip involution (`flipZScalar`), ITU-R BS.775 multichannel->stereo fold-down (`lookupDownmixWeights`, peak sum `<= 1000000000` nano with non-zero Center/LFE on 5.1/6.1/7.1), CoreAudio `AUHAL` rate/period negotiation (`negotiateAuhalRate ∈ [44100, 192000]`, `negotiateAuhalPeriodFrames ∈ [64, 2048]` and `>= 512` on Bluetooth pop-guard), and focus-loss attenuation (`computeFocusGainMilli`) MUST satisfy the Lean-extracted `DxcaCore.SpatialAndCoreAudio` invariants. *Exclusions:* hardware DAC latency and Bluetooth A2DP codec jitter.
