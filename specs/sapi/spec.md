---
type: "Spec"
title: "SAPI 5 TTS Frontend Specification"
description: "Clean-room SAPI 5 COM server isolating macOS Speech Synthesis on a non-RT Unix worker feeding MixerRt PCM."
tags: [specs, sapi, spec]
---

# SAPI 5 TTS Frontend Specification

## Overview

Screen readers, accessibility plugins, flight simulators, and narration-enabled Windows utilities invoke **Microsoft SAPI 5** (`sapi.dll`, `ISpVoice`) for speech synthesis. Stock Wine stubs or misses native voices. `dxca` implements a clean-room `sapi.dll` COM server forwarding speech synthesis requests across `DXCA_OP_TTS_COMMAND` to a dedicated non-RT worker in `winedxca.so`, which renders PCM back through `MixerRt` (`AUHAL`). See [requirements](requirements.md), [log](log.md), and [gap](gap.md).

## Architecture

```mermaid
flowchart LR
    App["Windows App (ISpVoice::Speak)"] --> Sapi["sapi.dll (SAPI XML + Token COM)"]
    Sapi -->|DXCA_OP_TTS_COMMAND| Worker["winedxca.so Non-RT TTS Worker"]
    Worker -->|avspeech (default) / say / ipc / tone| Pcm["Decoded PCM Slabs"]
    Worker <-->|AF_UNIX DTTS v1| Ext["scripts/tools/dxca_tts_bridge.py (Optional LLM Hook -> /v1/audio/speech)"]
    Pcm -->|Default playback| Mix["SharedPcmPool -> MixerRt -> AUHAL"]
    Pcm -->|ISpStreamFormat output| App
```

## Mapping to Backend Targets

| SAPI 5 Concept | `dxca` Lowering Target |
|---|---|
| `SpVoice` (`ISpVoice`) | PE utterance queue + `WaitUntilDone` event + `SPVOICESTATUS` tracker |
| `SpObjectTokenCategory` | Queries host voices via `DXCA_OP_TTS_COMMAND(ENUM_VOICES)` |
| SAPI XML `<rate>`/`<volume>`/`<silence>` | Clean-room PE parser mapped onto normalized rate/gain/silence spans |
| Synthesized speech PCM | Queued onto a dedicated `MixerRt` voice slot (or written to bound `ISpStreamFormat`) |
| `SPF_PURGEBEFORESPEAK` | Cancels queued utterances + `DXCA_CMD_VOICE_STOP` immediately |

## Trade-offs / Pros & Cons

#### Approach: Render Speech to PCM on Non-RT Worker -> `MixerRt` vs. Direct macOS Speaker Playback

- **Pros:** Keeps speech audio synchronized with `dxca`'s single `AUHAL` stream, respects `tts_gain_db` bus scaling, focus mute, WAV tap (`DXCA_TAP_WAV_PATH`), and `ISpStreamFormat` stream capture, and keeps Objective-C/Speech calls completely out of the IOProc.
- **Cons:** Adds slight buffering latency (~10–20 ms chunk granularity) while rendering the initial phrase frames.
- **Why this won:** Screen-reader and game narration audio shares `dxca`'s focus/gain rules and enables deterministic CI verification via `DXCA_TTS_BACKEND=tone` without requiring GUI speech daemons.

#### Approach: Pluggable `ITtsBackend` + Zero-Dependency `AF_UNIX` Binary IPC vs. Embedded C++ HTTP/gRPC Client

- **Pros:** Keeps `winedxca.so` dependency-minimal (`audit_winedxca_install_names.py` clean, fast multi-arch build, zero TLS/JSON/Protobuf ABI or security surface in-process) while allowing any external companion daemon (Python `mlx-audio`, Kokoro-82M, Piper, Ollama LLM translation + gRPC/HTTP gateway) to bridge over `/tmp/dxca-tts.sock`.
- **Cons:** External neural voices require running a host companion daemon pointing at the configured Unix socket.
- **Why this won:** Isolating HTTP/gRPC/LLM stacks out-of-process avoids coupling C++ Wine unixlib upgrades to fast-moving ML runtimes and guarantees clean fallback to native `avspeech`/`say` when no daemon is active.

## External IPC Wire Protocol (`AF_UNIX`, `DTTS` v1)

Length-prefixed little-endian binary frames over `AF_UNIX` `SOCK_STREAM` (single request/response per connection or persistent non-RT worker stream):

| Offset | Field | Type | Meaning |
|---|---|---|---|
| `0` | `magic` | `char[4]` | `"DTTS"` (`0x53545444`) |
| `4` | `version` | `uint16_t` | Protocol version (`1`) |
| `6` | `op` | `uint16_t` | `1` = `ENUM_VOICES`, `2` = `SYNTHESIZE` |
| `8` | `rate`, `pitch` | `int32_t[2]` | Normalized SAPI rate/pitch (`-10..+10`) |
| `16` | `volume` | `uint32_t` | Volume (`0..100`) |
| `20` | `voiceBytes`, `textBytes` | `uint32_t[2]` | Byte lengths of UTF-8 voice selector and UTF-8 utterance payload following header |

Response header (`20` bytes): `magic ("DTTS")`, `version (uint16_t, 1)`, `channels (uint16_t)`, `status (int32_t, 0 = ok)`, `sampleRate (uint32_t)`, `payloadBytes (uint32_t)`, followed by raw little-endian `int16_t` PCM frames (for `SYNTHESIZE`) or UTF-8 `id\tname\tlang\tgender\n` voice records (for `ENUM_VOICES`).

### Reference Companion Bridge & LLM Hook (`scripts/tools/dxca_tts_bridge.py`)

`dxca` ships a stdlib-only (`socket`, `urllib.request`, `json`, `wave`) companion bridge script:
1. Listens on `--socket` (`/tmp/dxca-tts.sock`) speaking `DTTS` v1.
2. When `--llm-endpoint` (e.g., Ollama / MLX-LM `/v1/chat/completions`) or `--translate-to <lang>` / `--system-prompt` is enabled, translates/rewrites the incoming UTF-8 text first with a bounded `--llm-timeout` (falling back to original text on error/timeout so speech is never dropped).
3. Forwards the final text to `--endpoint` (e.g., `mlx-audio`, Kokoro, Piper, OpenAI `/v1/audio/speech` requesting `pcm`/`wav`), parses/validates 16-bit PCM frames, and returns them over `DTTS` v1.

## Verification

| Requirement | Verification Target |
|---|---|
| `R-SAPI-1.1`–`1.2` | Multi-arch PE build + COM registration / token enumeration unit tests |
| `R-SAPI-2.1`–`2.2` | `dxca-sapi-core-spec` (XML `<rate>`/`<volume>`/`<pitch>`/`<silence>`, `SPF_ASYNC`, purge state machine) |
| `R-SAPI-3.1`–`3.2` | Wine `harness-sapi-x86` (`Speak`, `WaitUntilDone`, `Pause`/`Resume`, WAV tap signal verification) |
| `R-SAPI-3.3`–`3.5` | Native mock `AF_UNIX` `DTTS` v1 server round-trip, malformed-frame rejection, timeout/fallback test, and `dxca_tts_bridge.py` mock HTTP `/v1/chat/completions` + `/v1/audio/speech` test |
