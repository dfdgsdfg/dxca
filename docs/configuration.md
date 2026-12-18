# Configuration

User-facing runtime configuration options for `dxca`.

`DXCA_*` is the canonical environment variable prefix, and `dxca.conf` uses
matching snake_case INI keys. Configuration is resolved once when `winedxca`
attaches to the process — changes made after startup have no effect. For
boolean keys, `"1"`, `"true"`, `"yes"`, or `"on"` enables the option, while
`"0"`, `"false"`, `"no"`, or `"off"` disables it (matching case-insensitively).
Numeric values outside their allowed range are clamped.

## Configuration File (`dxca.conf`) & Precedence

Place `dxca.conf` next to the target Windows executable or at
`~/.config/dxca/dxca.conf` (or point `DXCA_CONFIG` directly at a file). A
commented template is included at [`packaging/dxca.conf`](../packaging/dxca.conf).

```ini
# Global options (section optional; [default] is implied at top of file)
[default]
period_frames = 256
hrtf = auto
bt_pop_guard = 1
night_mode = 0
mute_on_focus_lost = 1
bg_volume = 0.0

# Per-executable overrides (case-insensitive exe basename)
[app:xrEngine.exe]
resampler = cubic
eax = 1
hrtf = 1

[app:reaper.exe]
mute_on_focus_lost = 0
midi_gain_db = -3.0
```

Both `#` and `;` start comment lines, and optional surrounding double quotes on
values (such as file paths) are stripped.

Precedence from highest to lowest:
1. Individual `DXCA_*` environment variable
2. Matching `[app:<exe_basename>]` section in the selected `dxca.conf`
3. `[default]` (or top-level) keys in the selected `dxca.conf`
4. Compiled defaults

Configuration file selection order:
1. `DXCA_CONFIG=/path/to/dxca.conf` (when set and readable)
2. `<exe_dir>/dxca.conf` (beside the launching Windows executable)
3. `$XDG_CONFIG_HOME/dxca/dxca.conf` (or `~/.config/dxca/dxca.conf`)

## Quick Start

```sh
# Enable Night Mode compressor and attenuate master level by 3 dB
DXCA_NIGHT_MODE=1 DXCA_MASTER_GAIN_DB=-3.0 wine Game.exe

# Keep audio playing quietly at 20% volume when Alt+Tabbed to background
DXCA_MUTE_ON_FOCUS_LOST=1 DXCA_BG_VOLUME=0.2 wine Game.exe

# Use a custom SF2 soundbank and boost MIDI balance by +4.5 dB
DXCA_SOUNDFONT_PATH="$HOME/Library/Audio/Sounds/Banks/FluidR3_GM.sf2" \
  DXCA_MIDI_GAIN_DB=4.5 wine Game.exe

# Inspect active audio sessions from macOS Terminal in another window
./build/dxca-mon

# Write info-level logs and capture post-mix WAV + Perfetto Chrome JSON trace
DXCA_LOG_LEVEL=info DXCA_LOG_PATH=/tmp/dxca.log \
  DXCA_TAP_WAV_PATH=/tmp/out.wav DXCA_TRACE_PATH=/tmp/trace.json wine Game.exe
```

## CoreAudio Output & Mixer

| Key / Variable | Values / Format | Default | Purpose |
| --- | --- | --- | --- |
| `period_frames` / `DXCA_PERIOD_FRAMES` | `64..2048` (frames) | `256` | Requested CoreAudio `AUHAL` IO buffer size (lower reduces latency; higher adds stability). |
| `sample_rate` / `DXCA_SAMPLE_RATE` | `0` (host) or `44100..192000` (Hz) | `0` | Mixer output sample rate (`0` matches the host CoreAudio device nominal rate). |
| `resampler` / `DXCA_RESAMPLER` | `linear` / `cubic` / `sinc` | `cubic` | Pitch/sample-rate interpolation filter quality. |
| `max_voices` / `DXCA_MAX_VOICES` | `16..512` (clamped at 256 active mixer slots) | `128` | Hard voice cap in the Unix DSP mixer. |
| `force_stereo` / `DXCA_FORCE_STEREO` | `0` / `1` (`off` / `on`) | `0` | Forces 2-channel stereo output regardless of host multichannel layout. |
| `async_submit` / `DXCA_ASYNC_SUBMIT` | `0` / `1` | `1` | Enables lock-free non-blocking `SharedControlRing` submission (`0` forces synchronous flush per command). |

## Spatialization, Bluetooth & Dynamics

| Key / Variable | Values / Format | Default | Purpose |
| --- | --- | --- | --- |
| `hrtf` / `DXCA_HRTF` | `0` / `1` / `auto` | `auto` | Enables headphone HRTF binaural spatialization (`auto` enables on headphones/Bluetooth and updates on hot-switch). |
| `hrtf_profile` / `DXCA_HRTF_PROFILE` | `fast` / `kemar` / `sofa` | `fast` | Selects zero-regression 1-pole head-shadow (`fast`), embedded 32-tap KEMAR HRIR (`kemar`), or custom prebaked `DXHR` binary HRIR table (`sofa`). |
| `hrtf_sofa_path` / `DXCA_HRTF_SOFA_PATH` | `.dxhr` binary HRIR path | unset | Custom `DXHR` HRIR dataset path loaded cold when `hrtf_profile = sofa` (falls back to `kemar` if missing/invalid). |
| `head_tracking` / `DXCA_HEAD_TRACKING` | `0` / `1` / `auto` | `off` | Enables non-RT `CoreMotion` (`CMHeadphoneMotionManager`) AirPods/Beats head tracking (`auto` tracks only on headphone output routes). |
| `bt_pop_guard` / `DXCA_BT_POP_GUARD` | `0` / `1` | `1` | Enforces `>=512` IO frames on Bluetooth output and applies a 10 ms de-click fade-in on start/hot-switch. |
| `eax` / `DXCA_EAX` | `0` / `1` | `1` | Enables EAX 1.0–5.0, `ALC_EXT_EFX`, and XAPOFX reverb/effect processing. |
| `night_mode` / `DXCA_NIGHT_MODE` | `0` / `1` | `0` | Enables soft-knee Night Mode dynamic range compressor (boosts quiet detail, tames loud peaks). |
| `dialogue_boost_db` / `DXCA_DIALOGUE_BOOST_DB` | `0.0..12.0` (dB) | `0.0` | Peaking EQ boost centered at `2000 Hz` (`Q=0.85`) for speech/dialogue clarity (`0.0` stays in exact unity bypass). |
| `master_gain_db` / `DXCA_MASTER_GAIN_DB` | `-48.0..12.0` (dB) | `0.0` | Master output trim in dB (`0.0` keeps the zero-overhead fast unity path active). |

## Background Focus & Capture

| Key / Variable | Values / Format | Default | Purpose |
| --- | --- | --- | --- |
| `mute_on_focus_lost` / `DXCA_MUTE_ON_FOCUS_LOST` | `0` / `1` | `1` | Smoothly ramps audio to `bg_volume` (~20 ms) when the Win32 foreground window does not belong to this process. |
| `bg_volume` / `DXCA_BG_VOLUME` | `0.0..1.0` | `0.0` | Linear gain multiplier applied when backgrounded (`0.0` = mute, `0.2` = quiet background). |
| `capture` / `DXCA_CAPTURE` | `off` / `silence` / `auto` | `silence` | Mic capture policy (`silence` returns valid zeroed frames without triggering a macOS microphone prompt). |
| `capture_voice_processing` / `DXCA_CAPTURE_VOICE_PROCESSING` | `0` / `1` | `0` | Requests `kAudioUnitSubType_VoiceProcessingIO` hardware AEC/AGC/NS when `capture = auto`, seamlessly falling back to `HALOutput`. |

## MIDI & SoundFont

| Key / Variable | Values / Format | Default | Purpose |
| --- | --- | --- | --- |
| `midi_synth` / `DXCA_MIDI_SYNTH` | `0` / `1` | `1` | Enables isolated macOS `DLSSynth` MIDI synthesis. |
| `midi_gain_db` / `DXCA_MIDI_GAIN_DB` | `-48.0..12.0` (dB) | `0.0` | Gain balance in dB applied to `DLSSynth` MIDI output relative to game PCM. |
| `soundfont_auto` / `DXCA_SOUNDFONT_AUTO` | `0` / `1` | `1` | Auto-discovers `.sf2` / `.dls` banks in `~/Library/Audio/Sounds/Banks` then `/Library/Audio/Sounds/Banks` when no explicit path is set. |
| `soundfont_path` / `DXCA_SOUNDFONT_PATH` | file path | auto / built-in DLS | Explicit `.sf2` or `.dls` soundbank path (overrides `soundfont_auto`). |
| `coremidi_virtual_ports` / `DXCA_COREMIDI_VIRTUAL_PORTS` | `0` / `1` | `1` | Auto-exposes `"dxca Virtual Out"` and `"dxca Virtual In"` CoreMIDI endpoints for zero-config DAW and browser WebMIDI routing. |

## SAPI 5 Text-to-Speech (`sapi.dll`)

| Key / Variable | Values / Format | Default | Purpose |
| --- | --- | --- | --- |
| `tts_backend` / `DXCA_TTS_BACKEND` | `avspeech` / `say` / `ipc` / `tone` / `auto` | `avspeech` | Speech synthesis engine (`avspeech` = `AVFAudio` `AVSpeechSynthesizer` with automatic headless fallback; `say` = `/usr/bin/say`; `ipc` = `AF_UNIX` `DTTS` v1 daemon; `tone` = deterministic offline PCM synth). |
| `tts_voice` / `DXCA_TTS_VOICE` | voice name or ID | system English default | Preferred macOS voice name, ID, or language (e.g. `Samantha`, `Yuna`). |
| `tts_ipc_socket` / `DXCA_TTS_IPC_SOCKET` | Unix socket path | `/tmp/dxca-tts.sock` | Socket path used when `tts_backend = ipc` (`scripts/tools/dxca_tts_bridge.py`). |
| `tts_gain_db` / `DXCA_TTS_GAIN_DB` | `-48.0..12.0` (dB) | `0.0` | Independent gain balance in dB applied to synthesized SAPI speech entering `MixerRt`. |

## ASIO & Live Monitoring (Environment Only)

These runtime controls apply before `dxca.conf` or outside the mixer config
parser:

| Variable | Values / Format | Default | Purpose |
| --- | --- | --- | --- |
| `DXCA_ASIO_HEADLESS` | `0` / `1` | `0` | Skips the Win32 modal dialog inside `dxcaasio.dll::controlPanel()` for unattended runs. Interactive settings persist under `HKCU\SOFTWARE\dxca\ASIO`. |
| `DXCA_STATUS_ENABLE` | `0` / `1` | `1` | Publishes non-RT `DxcaLiveStatusSnapshot` files for `dxca-mon`. |
| `DXCA_STATUS_DIR` | directory path | `/tmp` | Directory where `dxca-status-<pid>-<inst>.bin` files are created and unlinked on shutdown. |

## Logging, Metrics & Tracing

| Key / Variable | Values / Format | Default | Purpose |
| --- | --- | --- | --- |
| `log_level` / `DXCA_LOG_LEVEL` | `none` / `err` / `warn` / `info` / `trace` | `err` | Cold diagnostic log verbosity (never logged on the RT `AUHAL` IOProc). |
| `log_path` / `DXCA_LOG_PATH` | file path | `stderr` | Optional output file for cold diagnostic logs. |
| `metrics` / `DXCA_METRICS` | `0` / `1` | `0` | Enables lock-free atomic mixer/underrun/bridge counters. |
| `tap_wav_path` / `DXCA_TAP_WAV_PATH` | file path | unset | Captures post-mix stereo PCM to a WAV file via non-RT ring drain. |
| `trace_path` / `DXCA_TRACE_PATH` | file path | unset | Exports `RtTraceRing` events as Chrome/Perfetto JSON (`traces/*.json`). |

See [`packaging/dxca.conf`](../packaging/dxca.conf) for a copy-paste template,
[`midi-and-mt32.md`](midi-and-mt32.md) for `CoreMIDI` / MT-32 / DirectMusic setup,
[`sapi-tts.md`](sapi-tts.md) for SAPI 5 TTS backend and macOS voice selection,
[`asio-and-daw.md`](asio-and-daw.md) for low-latency DAW profiles,
[`troubleshooting.md`](troubleshooting.md) for diagnostics,
[`README.md`](../README.md) for installation and verification, and
[`specs/configuration/spec.md`](../specs/configuration/spec.md) for the cold POD
resolution pipeline.
