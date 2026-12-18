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
    Worker -->|auto: macOS Speech / tone: CI PCM| Pcm["Decoded PCM Slabs"]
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

- **Pros:** Keeps speech audio synchronized with `dxca`'s single `AUHAL` stream, respects Night Mode DRC, focus mute, WAV tap (`DXCA_TAP_WAV_PATH`), and `ISpStreamFormat` stream capture, and keeps Objective-C/Speech calls completely out of the IOProc.
- **Cons:** Adds slight buffering latency (~10–20 ms chunk granularity) while rendering the initial phrase frames.
- **Why this won:** Screen-reader and game narration audio shares `dxca`'s focus/gain rules and enables deterministic CI verification via `DXCA_TTS_BACKEND=tone` without requiring GUI speech daemons.

## Verification

| Requirement | Verification Target |
|---|---|
| `R-SAPI-1.1`–`1.2` | Multi-arch PE build + COM registration / token enumeration unit tests |
| `R-SAPI-2.1`–`2.2` | `dxca-sapi-core-spec` (XML `<rate>`/`<volume>`/`<pitch>`/`<silence>`, `SPF_ASYNC`, purge state machine) |
| `R-SAPI-3.1`–`3.2` | Wine `harness-sapi-x86` (`Speak`, `WaitUntilDone`, `Pause`/`Resume`, WAV tap signal verification) |
