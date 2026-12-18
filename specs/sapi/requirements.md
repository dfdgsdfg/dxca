---
type: "Spec Requirements"
title: "SAPI 5 TTS Frontend Requirements"
description: "Clean-room LGPL-2.1-or-later sapi.dll COM server, SAPI XML parsing, and non-RT macOS Speech Synthesis PCM offload contracts."
tags: [specs, sapi, requirements]
---

# SAPI 5 TTS Frontend Requirements

Defines contracts for clean-room LGPL-2.1-or-later **SAPI 5** (`sapi.dll`) text-to-speech COM interfaces under Wine, offloading speech synthesis to native macOS speech voices on a non-RT Unix worker and routing rendered PCM through `MixerRt`.

## 1. COM Server & Voice Token Enumeration

**R-SAPI-1.1** `dxca` MUST provide opt-in (`--include-sapi`) clean-room LGPL-2.1-or-later `sapi.dll` across `i386`, `x86_64`, `arm64ec`, and `aarch64`, exporting `DllGetClassObject`, `DllCanUnloadNow`, `DllRegisterServer`, and `DllUnregisterServer` for `SpVoice` (`CLSID_SpVoice`) and `SpObjectTokenCategory` (`CLSID_SpObjectTokenCategory`).

**R-SAPI-1.2** `ISpObjectTokenCategory::EnumTokens` and `IEnumSpObjectTokens` MUST enumerate available macOS Speech Synthesis voices (and deterministic fallback voice tokens) via `DXCA_OP_TTS_COMMAND` without blocking the audio callback or invoking Wine registry hacks.

## 2. `ISpVoice` Speech Control & XML Tags

**R-SAPI-2.1** `ISpVoice::Speak` MUST support `SPF_DEFAULT` (synchronous), `SPF_ASYNC`, `SPF_PURGEBEFORESPEAK`, `SPF_IS_XML`, and `SPF_IS_NOT_XML`, plus `SpeakStream`, `Pause`, `Resume`, `Skip`, `WaitUntilDone`, and `GetStatus`.

**R-SAPI-2.2** `ISpVoice` MUST parse clean-room SAPI 5 XML markup (`<rate>`, `<volume>`, `<pitch>`, `<silence msec="..."/>`) and apply `SetRate(-10..10)` and `SetVolume(0..100)` consistently across synthesized utterances.

## 3. Non-RT Synthesis Worker & `MixerRt` Playback

**R-SAPI-3.1** Native macOS speech synthesis (`AVSpeechSynthesizer` output buffers by default via `tts_backend` / `DXCA_TTS_BACKEND=avspeech|auto`, or `/usr/bin/say` POSIX subprocess via `say`, or deterministic `tone` PCM synth) MUST execute strictly on non-RT Unix threads inside `winedxca.so`, producing 16-bit/float PCM frames and never running inside the `AUHAL` IOProc.

**R-SAPI-3.2** Rendered PCM frames MUST submit either into `SharedPcmPool` + a dedicated `MixerRt` voice slot (inheriting `dxca` master gain, focus mute, Night Mode DRC, and WAV tap) or directly into a bound caller `ISpStreamFormat` (`SetOutput`), with `DXCA_TTS_BACKEND=tone` providing a deterministic offline PCM synthesizer for CI tests without TCC/speech-daemon dependencies.
