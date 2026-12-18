---
type: "Spec Log"
title: "SAPI 5 TTS Frontend Log"
description: "Accepted architectural decisions for clean-room sapi.dll support."
tags: [specs, sapi, log]
---

# SAPI 5 TTS Frontend Log

Append accepted decisions only. Newest at the bottom. See [gap](gap.md) for active gaps.

## [2026-12-18] decision | Isolate macOS Speech Synthesis on a non-RT Unix worker feeding MixerRt PCM

- Context: Windows apps and accessibility tools call `sapi.dll` (`ISpVoice::Speak`), whereas macOS Speech Synthesis APIs allocate memory, spawn Objective-C/daemon IPC, and cannot run inside the hard-RT `AUHAL` IOProc or in PE code.
- Decision: Implement `sapi.dll` as a clean-room LGPL-2.1-or-later PE COM frontend (`--include-sapi`) dispatching `DXCA_OP_TTS_COMMAND` to a non-RT Unix worker in `winedxca.so` that renders speech into PCM frames fed into `MixerRt` (or caller `ISpStreamFormat`), with a deterministic `DXCA_TTS_BACKEND=tone` test fallback.
- Consequences: Preserves strict `AUHAL` RT safety and PE/Unix isolation, routes spoken audio through `dxca` gain/focus-mute/WAV-tap controls, and enables headless deterministic testing without macOS speech daemon flakiness.

## [2026-12-18] decision | Support both AVFAudio AVSpeechSynthesizer (default) and /usr/bin/say backends

- Context: `AVSpeechSynthesizer::writeUtterance:toBufferCallback:` renders macOS speech cleanly in memory without temporary files, whereas headless CLI Wine processes that do not pump the Unix main `NSRunLoop` require a fallback path without AppKit main-queue dependency.
- Decision: Implement both Backend a (`avspeech`, compiled default via `macos_tts_avspeech.mm`) and Backend b (`say` POSIX subprocess via `/usr/bin/say`) alongside `tone`, configurable via `tts_backend` / `DXCA_TTS_BACKEND` and `tts_voice` / `DXCA_TTS_VOICE`, with `avspeech` automatically falling back to `say` if the host main queue does not start callbacks within 450 ms.
- Consequences: Interactive desktop Wine sessions use zero-tempfile `AVSpeechSynthesizer` synthesis by default while console/CI harnesses stay fast and hang-free via `/usr/bin/say` or explicit `say`/`tone` selection.

## [2026-12-18] decision | Use pluggable ITtsBackend + zero-dependency AF_UNIX binary IPC instead of linking HTTP/gRPC into winedxca.so

- Context: Integrating neural TTS or local LLM translation pipelines (Kokoro-82M, Piper, `mlx-audio`, Ollama) directly inside C++ `winedxca.so` would drag HTTP/TLS/gRPC/Protobuf dependencies across multi-arch unixlib builds.
- Decision: Standardize an internal `ITtsBackend` interface with a zero-dependency POSIX `AF_UNIX` (`DTTS` v1) binary IPC client (`tts_backend = ipc`) delegating external AI/network orchestration to an optional host companion daemon.
- Consequences: Preserves `winedxca.so` strict install-name hygiene (`audit_winedxca_install_names.py`) and instant clean fallback to `avspeech` / `say` / `tone`, while letting external gateways speak HTTP, gRPC, or local MLX APIs freely.

## [2026-12-18] decision | Ship stdlib-only Python companion bridge (with LLM hook) as reference DTTS v1 daemon

- Context: Users connecting `tts_backend = ipc` to OpenAI-compatible TTS endpoints (`mlx-audio`, Kokoro, Piper) or local LLM translation pipelines need a zero-setup reference server without introducing extra compiled toolchains (e.g. Go/Rust/HTTP libs) into `meson.build`.
- Decision: Standardize `scripts/tools/dxca_tts_bridge.py` using only the Python standard library (`socket`, `urllib.request`, `json`, `wave`) to translate `DTTS` v1 requests through an optional `/v1/chat/completions` rewrite/translation hook into `/v1/audio/speech` PCM responses.
- Consequences: Keeps the C++ unixlib dependency graph unchanged and gives users a single easily customizable reference script for neural voices and real-time LLM translation.
