---
type: "Spec Gap"
title: "SAPI 5 TTS Frontend Gaps"
description: "Active implementation and evidence gaps for sapi.dll."
tags: [specs, sapi, gap]
---

# SAPI 5 TTS Frontend Gaps

Active divergences against [requirements](requirements.md) and [spec](spec.md).

| Gap | Requirements | Status | Missing work / evidence |
|---|---|---|---|
| `sapi.dll` COM server & XML parser | `R-SAPI-1.1`–`2.2` | partial | Clean-room `ISpVoice`/`ISpObjectTokenCategory`/`ISpObjectToken`, SAPI XML parser, and `dxca-sapi-core-spec` implemented and verified; awaiting commercial title runs. |
| Unix `DXCA_OP_TTS_COMMAND` worker & playback | `R-SAPI-3.1`–`3.2` | partial | `DXCA_OP_TTS_COMMAND`, both macOS `avspeech` (`AVSpeechSynthesizer`) and `say` (`/usr/bin/say`) + `tone` backends, `MixerRt` routing, `docs/sapi-tts.md`, and live Wine `harness-sapi-x86` verified (`rt_underruns=0`); awaiting commercial app validation. |
| Pluggable `ITtsBackend` & `AF_UNIX` external TTS IPC | `R-SAPI-3.3`–`3.5` | missing | Spec'd `DTTS` v1 `AF_UNIX` socket client (`DXCA_TTS_BACKEND=ipc`, `DXCA_TTS_IPC_SOCKET`), `scripts/tools/dxca_tts_bridge.py` companion daemon with optional LLM hook, and mock-socket/HTTP tests pending implementation. |
| Commercial SAPI TTS app qualification | `R-SAPI-1.1`–`3.5` | missing | Wild validation with screen-reader / simulation apps pending after core suite acceptance. |
