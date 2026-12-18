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
| `sapi.dll` COM server & XML parser | `R-SAPI-1.1`–`2.2` | missing | Clean-room `ISpVoice`/`ISpObjectTokenCategory`, SAPI XML parser, and `dxca-sapi-core-spec` not yet implemented. |
| Unix `DXCA_OP_TTS_COMMAND` worker & playback | `R-SAPI-3.1`–`3.2` | missing | Bridge op, macOS Speech Synthesis PCM worker (`DXCA_TTS_BACKEND`), `MixerRt` routing, and `harness-sapi-x86` not yet implemented. |
| Commercial SAPI TTS app qualification | `R-SAPI-1.1`–`3.2` | missing | Wild validation with screen-reader / simulation apps pending after `sapi.dll` lands. |
