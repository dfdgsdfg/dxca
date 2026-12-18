# Troubleshooting dxca

Common setup, override, Bluetooth, focus-mute, microphone, MIDI, and diagnostic
checks for running Windows audio apps with `dxca`.

## 1. Confirm `dxca` Actually Loaded

Run the app and inspect live status or cold logs from macOS Terminal:

```sh
DXCA_METRICS=1 DXCA_LOG_LEVEL=info DXCA_LOG_PATH=/tmp/dxca.log wine Game.exe
```

In another Terminal window, check active shared-memory status snapshots:

```sh
./build/dxca-mon --once
```

If `/tmp/dxca.log` is empty and `dxca-mon` reports no active sessions, Wine loaded
its own builtin audio DLL instead of `dxca` (or the app uses a DLL family that
requires opt-in staging — see Section 3).

## 2. macOS Gatekeeper / Quarantine Blocks Binaries

Downloaded archives may carry `com.apple.quarantine`, preventing `winedxca.so`
or PE DLLs from loading:

```sh
xattr -dr com.apple.quarantine /path/to/dxca-bundle
```

## 3. Game Uses Wine Builtin Audio or Fails to Load WASAPI / XAudio2 / DirectMusic / XACT

`install.sh` stages core DLLs (`winedxca`, `avrt`, `dxcaasio`, `openal32`,
`dsound`, `dsdmo`) by default. Other frontends are opt-in:

1. **Include the needed frontends when staging:**
   ```sh
   ./install.sh --wine-root /path/to/wine/dist --prefix /path/to/pfx \
     --include-mmdevapi --include-xaudio2 --include-dmusic --include-xact
   ```
2. **Set `WINEDLLOVERRIDES=...=b` explicitly if the Wine prefix overrides them:**
   ```sh
   WINEDLLOVERRIDES="openal32,dsound,dsdmo,mmdevapi,xaudio2_7,xaudio2_9,winedxca=b" wine Game.exe
   ```
3. **Register COM servers once per prefix** when apps discover `dxcaasio.dll`,
   DirectMusic, or XACT via `CoCreateInstance`:
   ```sh
   wine regsvr32 dxcaasio.dll xactengine3_7.dll dmloader.dll dmime.dll
   ```

## 4. Bluetooth Crackling or Unexpected Soundstage

- `bt_pop_guard = 1` (default) enforces a `>=512`-frame floor and a 10 ms
  de-click fade-in on Bluetooth output. If crackles remain on unstable
  headsets, raise `period_frames = 512` (or `1024`) in `dxca.conf`.
- `hrtf = auto` (default) enables headphone binaural spatialization whenever
  macOS routes to wired headphones or Bluetooth. Set `hrtf = 0` in
  `[app:<exe>]` if you prefer unspatialized stereo or your game already renders
  its own HRTF.

## 5. Audio Mutes When Switching Windows (`Alt+Tab`)

`mute_on_focus_lost = 1` with `bg_volume = 0.0` is enabled by default for games.
For DAWs, background music players, or windowed testing, adjust your profile in
`dxca.conf`:

```ini
[app:reaper.exe]
mute_on_focus_lost = 0

# Or keep background audio at 20% volume:
[app:Game.exe]
mute_on_focus_lost = 1
bg_volume = 0.2
```

## 6. Microphone / Audio Input Records Only Silence

`capture = silence` is the default so games that probe mic devices do not
trigger macOS microphone permission popups unnecessarily. To enable live
CoreAudio capture:

```sh
DXCA_CAPTURE=auto wine App.exe
```

And grant **Microphone** permission to your Terminal app (or Wine bundle) in
macOS **System Settings → Privacy & Security → Microphone**.

## 7. MIDI Is Silent, Too Quiet, or Uses the Wrong Synth

- Ensure `--include-mmdevapi` was passed to `install.sh` (WinMM `waveOut`,
  `DLSSynth`, and `CoreMIDI` Out/In live in `mmdevapi.dll`).
- Check balance relative to game SFX using `midi_gain_db` / `DXCA_MIDI_GAIN_DB`
  (e.g. `DXCA_MIDI_GAIN_DB=4.5`).
- Place `.sf2` / `.dls` banks in `~/Library/Audio/Sounds/Banks` or set
  `DXCA_SOUNDFONT_PATH=/path/to/bank.sf2`.
- For games that lock onto MIDI device `0` (`MIDI_MAPPER`) when targeting an
  external Roland MT-32 / Munt / USB-MIDI synth, set `midi_synth = 0` (see
  [`midi-and-mt32.md`](midi-and-mt32.md)).

## 8. Coexisting with `dxmt9` or DXVK

`dxca` only replaces audio DLLs and never touches `d3d9.dll`. Combine graphics
and audio overrides in one `WINEDLLOVERRIDES` string:

```sh
WINEDLLOVERRIDES="d3d9,winemetal_dxmt9,openal32,dsound,dsdmo,winedxca=b" wine Game.exe
```

## 9. Collecting Logs, WAV Tap & Perfetto Trace

Capture cold diagnostic logs, a post-mix stereo WAV recording, and a Perfetto /
Chrome JSON callback trace in a single run:

```sh
DXCA_METRICS=1 \
DXCA_LOG_LEVEL=info DXCA_LOG_PATH=/tmp/dxca.log \
DXCA_TAP_WAV_PATH=/tmp/dxca_tap.wav \
DXCA_TRACE_PATH=/tmp/dxca_trace.json \
  wine Game.exe
```

Open `/tmp/dxca_trace.json` in `ui.perfetto.dev`, check `rt_underruns` /
`control_ring_stalls` in `stderr`, and verify `/tmp/dxca_tap.wav` separates
Wine/PE stalls from CoreAudio rendering glitches.

See [`configuration.md`](configuration.md) for the complete `dxca.conf` and
`DXCA_*` reference.
