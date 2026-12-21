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

**R-SAPI-3.2** Rendered PCM frames MUST submit either into `SharedPcmPool` + a dedicated `MixerRt` voice slot (inheriting `dxca` SAPI bus gain `tts_gain_db`, focus mute, and WAV tap) or directly into a bound caller `ISpStreamFormat` (`SetOutput`), with `DXCA_TTS_BACKEND=tone` providing a deterministic offline PCM synthesizer for CI tests without TCC/speech-daemon dependencies.

**R-SAPI-3.3** `winedxca.so` MUST organize speech backends behind a pluggable internal `ITtsBackend` interface covering both built-in engines (`avspeech`, `say`, `tone`) and an external **POSIX Unix Domain Socket (`AF_UNIX`, `SOCK_STREAM`) binary IPC backend** selectable via `tts_backend` / `DXCA_TTS_BACKEND=ipc` (socket path set via `tts_ipc_socket` / `DXCA_TTS_IPC_SOCKET`, default `/tmp/dxca-tts.sock`).

**R-SAPI-3.4** The `ipc` backend MUST use zero third-party C++ HTTP, TLS, gRPC, or Protobuf libraries inside `winedxca.so` (pure POSIX sockets only), enforce bounded connect and I/O timeouts, validate response bounds, and fall back to `avspeech -> say -> tone` when the external socket is absent or unresponsive unless strict fallback suppression is requested.

**R-SAPI-3.5** `dxca` MUST provide a zero-dependency Python standard-library reference companion daemon (`scripts/tools/dxca_tts_bridge.py`) implementing the `AF_UNIX` `DTTS` v1 server backed by any OpenAI-compatible `/v1/audio/speech` HTTP endpoint (`--socket`, `--endpoint`, `--model`, `--voice`, `--api-key`, `--response-format`), plus an optional pre-synthesis OpenAI `/v1/chat/completions` LLM translation/rewrite hook (`--llm-endpoint`, `--llm-model`, `--translate-to`, `--system-prompt`, `--llm-timeout`) with bounded timeouts and passthrough fallback to the original utterance on LLM failure.

## 4. Formal Obligations (`F-SAPI-*`)

**F-SAPI-1.1** *(Traces to `R-SAPI-2.1`, `R-SAPI-3.3`, `R-SAPI-3.4`)* `DTTS` v1 Unix-socket TTS response framing MUST reject invalid magic/version/status or payloads `> 32 MiB`, `SapiQueueState` MUST keep `streamNumber` strictly monotone and bump `generation` while idling on `purgeAll`, and SAPI Voice/Buffer IDs MUST stay within their disjoint `id_space.h` slices (`DxcaCore.WireValidate`, `DxcaCore.UpperStateMachines`, `DxcaCore.IdSpace`). *Exclusions:* `AVSpeechSynthesizer`/`say` prosody and external HTTP TTS server availability.

**F-SAPI-2.1** *(Traces to `R-SAPI-2.2`, `R-SAPI-3.1`)* SAPI 5 voice parameter sanitization (`sanitizeSapiVoiceParams`: `rate ∈ [-10, 10]`, `pitch ∈ [-10, 10]`, `volume ∈ [0, 100]`), monotonic macOS `say` WPM lowering (`sapiRateToSayWpm ∈ [80, 420]`), and linear volume scaling (`sapiVolumeToGainMilli ∈ [0, 1000]`, zero at `volume = 0`) MUST satisfy `DxcaCore.PeripheralSemantics`. *Exclusions:* `AVSpeechSynthesizer` acoustic voice timbre.
