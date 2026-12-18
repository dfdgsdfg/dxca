# Low-Latency ASIO & DAW Guide

Running Windows DAWs, trackers, synthesizers, and rhythm games on macOS through
`dxca`'s clean-room COM ASIO driver (`dxcaasio.dll`).

## 1. Staging & One-Time COM Registration

`dxcaasio.dll` is included in default `install.sh` staging:

```sh
./install.sh --wine-root /path/to/wine/dist --prefix /path/to/pfx
```

Register `dxcaasio.dll` once inside each Wine prefix so Windows ASIO hosts can
discover `dxca ASIO`:

```sh
WINEPREFIX=/path/to/pfx wine regsvr32 dxcaasio.dll
```

For 32-bit DAWs running inside a 64-bit WoW64 prefix, also ensure the 32-bit
registry view is populated:

```sh
WINEPREFIX=/path/to/pfx wine 'C:\windows\syswow64\regsvr32.exe' dxcaasio.dll
```

Registration creates `HKLM\SOFTWARE\ASIO\dxca ASIO` pointing to CLSID
`{D9CA4510-7A21-4E8B-9C31-445843410101}` (`Apartment` threading model).

## 2. Driver Capabilities & Control Panel

`dxca ASIO` exposes:

- **Channels:** 2 inputs (`Ch 0–1`), 2 outputs (`Ch 0–1`)
- **Sample format:** `Int32LSB` (`kAsioSampleTypeInt32Lsb`)
- **Supported sample rates:** `44100`, `48000`, `88200`, `96000` Hz (default `48000` Hz)
- **Supported buffer sizes:** `64`, `128`, `192`, `256`, `384`, `512`, `1024`,
  `2048` frames (default `256` frames)

Clicking **ASIO Control Panel** inside your DAW opens the native Win32 dialog
(`Buffer Size (Frames)` and `Sample Rate (Hz)`), saving choices per user in
`HKCU\SOFTWARE\dxca\ASIO`.

For automated launches or scripts that call `controlPanel()` without a GUI
prompt, set:

```sh
DXCA_ASIO_HEADLESS=1
```

## 3. Recommended `dxca.conf` Profile for DAWs

Game-oriented defaults (such as muting when switching macOS windows) are rarely
desired in a DAW. Add an `[app:<exe>]` section in
`~/.config/dxca/dxca.conf` (or next to the DAW executable):

```ini
[app:reaper.exe]
# Keep playing when switching to macOS Finder, browser, or Terminal
mute_on_focus_lost = 0
# Disable headphone binaural HRTF and Night Mode compression for studio monitoring
hrtf = 0
night_mode = 0
master_gain_db = 0.0
# Match low-latency AUHAL IO period (tune to 128 or 256 frames as needed)
period_frames = 128
# Enable CoreAudio mic/line-in only if recording audio inputs
capture = auto
```

Remember that Bluetooth output activates `bt_pop_guard = 1` by default, clamping
`AUHAL` periods to `>=512` frames; use wired headphones or an audio interface for
`64–256`-frame ASIO work.

## 4. Pairing with MIDI & Live Monitoring

- **MIDI keyboards & external synths:** Stage `--include-mmdevapi` and follow
  [`midi-and-mt32.md`](midi-and-mt32.md) so `CoreMIDI` In/Out ports appear
  inside the DAW alongside `dxca ASIO`.
- **Live buffer/underrun inspection:** Run `dxca-mon` in another Terminal window
  to verify `dxca` rate, period frames, active voices, and `0` underruns:

```sh
./build/dxca-mon
# Single JSON snapshot:
./build/dxca-mon --once --json
```

See [`configuration.md`](configuration.md) for all `dxca.conf` keys and
[`troubleshooting.md`](troubleshooting.md) if the ASIO device is not listed or
mutes in the background.
