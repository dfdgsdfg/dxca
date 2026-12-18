# SAPI 5 Text-to-Speech (`sapi.dll`) Guide

`dxca` provides an opt-in, clean-room LGPL-2.1-or-later **Microsoft SAPI 5.4** (`sapi.dll`) COM server that translates Windows text-to-speech (`ISpVoice::Speak`, `ISpObjectTokenCategory`, SAPI XML tags, and stream capture) to native macOS speech synthesis on the host Unix side (`winedxca.so`).

All rendered speech flows back into `dxca`'s unified `MixerRt` pipeline (or directly into a caller-supplied `ISpStreamFormat`), inheriting independent SAPI bus gain (`tts_gain_db`), background focus muting, and `DXCA_TAP_WAV_PATH` capture while keeping Objective-C and speech daemon work completely off the hard real-time CoreAudio `AUHAL` IOProc.

---

## Quick Start

### 1. Stage `sapi.dll`

`sapi.dll` is opt-in so Wine's default stub stays untouched unless requested:

```sh
# Install core audio DLLs plus sapi.dll into your Wine distribution and prefix
./install.sh --wine-root /path/to/wine/dist --prefix /path/to/pfx --include-sapi
```

And include `sapi` in `WINEDLLOVERRIDES` when running manually:

```sh
WINEDLLOVERRIDES="sapi,openal32,dsound,winedxca=b" wine your_app.exe
```

If an application activates `CLSID_SpVoice` via registry lookup (`CoCreateInstance`) rather than loading `sapi.dll` directly, register the COM server once in your prefix (`install.sh --include-sapi` stages both `lib/wine/*-windows/sapi.dll` and `<prefix>/drive_c/windows/{syswow64,system32}/Speech/Common/sapi.dll` when present):

```sh
wine regsvr32 'C:\windows\system32\Speech\Common\sapi.dll'
```

---

## Choosing a TTS Backend (`tts_backend` / `DXCA_TTS_BACKEND`)

`dxca` implements two macOS speech synthesis backends plus a deterministic offline fallback:

| Value | Aliases | Engine | Best for |
| --- | --- | --- | --- |
| **`avspeech`** *(compiled default)* | `a`, `macos`, `auto` | **`AVFAudio` (`AVSpeechSynthesizer`)** rendering directly into in-memory `AVAudioPCMBuffer` frames | Interactive macOS Wine desktop sessions (GUI games, screen readers, TTS utilities). Fastest startup, no temp files. Automatically falls back to `say` in headless console Wine sessions where `NSRunLoop` is not pumped on the Unix main thread. |
| **`say`** | `b` | **`/usr/bin/say`** POSIX subprocess (`LEI16@22050` WAV output) | Headless/CLI Wine sessions, batch tools, or when you specifically want the exact `/usr/bin/say` voice rendering without AppKit/main-thread dispatch. |
| **`ipc`** | — | **External `AF_UNIX` (`DTTS` v1) socket bridge** (`tts_ipc_socket`, default `/tmp/dxca-tts.sock`) | Neural voices (`mlx-audio`, Kokoro, Piper, OpenAI `/v1/audio/speech`) and optional LLM translation hooks out-of-process. Falls back cleanly (`ipc` → `avspeech` → `say` → `tone`) when no companion daemon is listening. |
| **`tone`** | `offline` | Deterministic clean-room formant/syllable PCM synthesizer | CI pipelines, offline regression testing, and environments without macOS speech daemons. |

> [!NOTE]
> `avspeech` is the compiled default. On macOS, `AVSpeechSynthesizer::writeUtterance:toBufferCallback:` requires the process's main `NSRunLoop` / main dispatch queue to drain callbacks. Under windowed Wine (`winemac.drv`), this works directly; under a pure headless CLI run where the main thread sits inside `wineserver` wait, `dxca` detects the un-pumped queue within ~450 ms and seamlessly falls back to `say` (`Backend b`) so `Speak()` never hangs.

---

## Selecting a macOS Voice (`tts_voice` / `DXCA_TTS_VOICE`)

Windows apps enumerate voices through `ISpObjectTokenCategory` (`CLSID_SpObjectTokenCategory`) and pick a voice via `ISpVoice::SetVoice(...)`, or speak directly using the default voice. You can pin a specific macOS voice globally or per executable in [`dxca.conf`](configuration.md):

```ini
[default]
tts_backend = avspeech

[app:nvda.exe]
tts_backend = avspeech
tts_voice = Samantha

[app:tts_cli_tool.exe]
tts_backend = say
tts_voice = Yuna
```

Or override on the command line via environment variables:

```sh
# Use Backend a (AVSpeechSynthesizer, default) with Samantha
DXCA_TTS_VOICE=Samantha wine app.exe

# Force Backend b (/usr/bin/say) with Korean voice Yuna
DXCA_TTS_BACKEND=say DXCA_TTS_VOICE=Yuna wine app.exe

# Scale SAPI voice output independently (-3.0 dB) relative to game audio
DXCA_TTS_GAIN_DB=-3.0 wine app.exe

# Verify available macOS voice names from Terminal
/usr/bin/say -v '?'
```

---

## External Neural TTS & LLM Translation Bridge (`tts_backend = ipc`)

To keep `winedxca.so` dependency-minimal while supporting neural TTS engines (`mlx-audio`, Kokoro, Piper, OpenAI `/v1/audio/speech`) and local LLMs (Ollama, MLX-LM), `dxca` provides an out-of-process `AF_UNIX` companion bridge at [`scripts/tools/dxca_tts_bridge.py`](../scripts/tools/dxca_tts_bridge.py) speaking the zero-dependency `DTTS` v1 binary protocol:

```sh
# 1. Start companion bridge (translates English dialogue to Korean via local Ollama, then synthesizes via OpenAI-compatible TTS)
./scripts/run_python.sh scripts/tools/dxca_tts_bridge.py \
  --socket /tmp/dxca-tts.sock \
  --endpoint http://127.0.0.1:8880/v1/audio/speech \
  --tts-model kokoro --tts-voice af_heart \
  --llm-endpoint http://127.0.0.1:11434/v1/chat/completions \
  --llm-model qwen2.5:7b \
  --translate-to Korean

# 2. Point dxca at the companion socket
DXCA_TTS_BACKEND=ipc DXCA_TTS_IPC_SOCKET=/tmp/dxca-tts.sock wine app.exe
```

If `--llm-endpoint` times out or returns an error, `dxca_tts_bridge.py` falls back cleanly to the untranslated input text; if the socket itself is unreachable, `dxca` falls back cleanly (`ipc → avspeech → say → tone`).

Voice matching checks:
1. Exact macOS identifier (e.g., `com.apple.voice.compact.en-US.Samantha`)
2. Exact voice name case-insensitively (e.g., `Samantha`, `Yuna`, `Daniel`)
3. Partial name or BCP-47 language match (e.g., `en-US`, `ko-KR`, `ja-JP`)

---

## Supported SAPI 5 Features

- **COM Classes (`DllGetClassObject` / `DllRegisterServer`):** `CLSID_SpVoice`, `CLSID_SpObjectTokenCategory`, `CLSID_SpObjectToken`, `CLSID_SpObjectTokenEnum`.
- **`ISpVoice` Control:** `Speak` (`SPF_DEFAULT`, `SPF_ASYNC`, `SPF_PURGEBEFORESPEAK`, `SPF_IS_XML`, `SPF_IS_NOT_XML`, `SPF_IS_FILENAME`), `SpeakStream`, `Pause`, `Resume`, `SetRate`/`GetRate` (`-10..+10`), `SetVolume`/`GetVolume` (`0..100`), `SetVoice`/`GetVoice`, `SetOutput`/`GetOutputStream`, `WaitUntilDone`, `SpeakCompleteEvent`, `GetStatus` (`SPRS_IS_SPEAKING` / `SPRS_DONE`), and `ISpEventSource` (`SPEI_START_INPUT_STREAM`, `SPEI_END_INPUT_STREAM`).
- **SAPI XML Markup:** `<rate absspeed=".." speed="..">`, `<volume level="..">`, `<pitch absmiddle=".." middle="..">`, `<silence msec=".."/>`, `<emph>`, and XML entity unescaping (`&lt;`, `&gt;`, `&amp;`, `&quot;`, `&apos;`).
- **Stream Capture (`SetOutput`):** Passing an `IStream` / `ISpStreamFormat` renders synthesized 22050 Hz mono 16-bit PCM directly into `IStream::Write(...)` instead of the speaker mixer.

---

## Verifying SAPI TTS

Run the native macOS unit suite (exercises XML parsing plus `avspeech`, `say`, and `tone` backends directly):

```sh
meson test -C build dxca-sapi-core-spec dxca-tts-bridge-spec --print-errorlogs
```

Run the live Wine 32-bit harness across each backend:

```sh
scripts/run_python.sh scripts/run_apps/run_experiment.py --app harness-sapi-x86 --leg dxca --tap-wav --metrics
DXCA_TTS_BACKEND=say scripts/run_python.sh scripts/run_apps/run_experiment.py --app harness-sapi-x86 --leg dxca --tap-wav --metrics
DXCA_TTS_BACKEND=tone scripts/run_python.sh scripts/run_apps/run_experiment.py --app harness-sapi-x86 --leg dxca --tap-wav --metrics
```
