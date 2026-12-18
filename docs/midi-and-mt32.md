# MIDI, SoundFonts & Roland MT-32 Guide

How `dxca` routes WinMM MIDI, `DLSSynth`, custom SoundFonts, hardware/software
**Roland MT-32 / Sound Canvas** synths, `CoreMIDI` input controllers, and
DirectMusic 8 on macOS.

## 1. Staging & Prerequisites

WinMM MIDI (`modMessage` / `midMessage`) lives in `mmdevapi.dll`. Stage with
`--include-mmdevapi`, and add `--include-dmusic` if the game uses DirectMusic 8:

```sh
./install.sh --wine-root /path/to/wine/dist --prefix /path/to/pfx \
  --include-mmdevapi --include-dmusic
```

Force the Wine builtins when launching:

```sh
WINEDLLOVERRIDES="mmdevapi,dmusic,dmime,dmloader,dmsynth,dmband,dmstyle,dmcompos,dmscript,winedxca=b" wine Game.exe
```

## 2. Built-in `DLSSynth` & Custom SoundFonts (`.sf2` / `.dls`)

With `midi_synth = 1` (default), `dxca` renders GM/GS MIDI in an isolated
AudioToolbox `DLSSynth` unit and mixes it into `AUHAL`:

- **Auto-discovery (`soundfont_auto = 1`, default):** When no explicit bank is
  configured, `dxca` searches `~/Library/Audio/Sounds/Banks` and then
  `/Library/Audio/Sounds/Banks` for the first `.sf2` or `.dls` file, falling
  back to macOS's built-in DLS bank if none is found.
- **Explicit SoundFont & MIDI volume balance:**

```ini
[app:OldRpg.exe]
soundfont_path = "/Users/you/Library/Audio/Sounds/Banks/FluidR3_GM.sf2"
midi_gain_db = 4.5
```

Or via environment variables:

```sh
DXCA_SOUNDFONT_PATH="$HOME/Library/Audio/Sounds/Banks/SC-55.sf2" \
  DXCA_MIDI_GAIN_DB=3.0 wine OldRpg.exe
```

## 3. Connecting Roland MT-32 / Sound Canvas (`CoreMIDI` Out)

`dxca`'s `modMessage` enumerates both the internal synth and every macOS
`CoreMIDI` output destination:

| `midi_synth` (`dxca.conf` / `DXCA_MIDI_SYNTH`) | WinMM Device `0` (`MIDI_MAPPER`) | WinMM Devices `1..N` |
| --- | --- | --- |
| `1` (default) | `dxca macOS DLSSynth` (`MOD_SYNTH`) | macOS `CoreMIDI` destinations (`MOD_MIDIPORT`) |
| `0` | First macOS `CoreMIDI` destination | Remaining `CoreMIDI` destinations |

Setting `midi_synth = 0` promotes the first `CoreMIDI` destination to device
`0`, which is essential for older games or DOS/Windows launchers that hardcode
`MIDI_MAPPER` / device `0` without a port selector.

### Software MT-32 via Munt (`mt32emu-qt`)

1. Install **Munt** (`mt32emu-qt`) on macOS and point it at valid MT-32 or
   CM-32L control and PCM ROMs.
2. Expose a `CoreMIDI` destination to Wine:
   - Either keep Munt's own `CoreMIDI` input port active, or open macOS
     **Audio MIDI Setup → Window → Show MIDI Studio → IAC Driver**, check
     **Device is online**, and select that IAC bus in Munt.
3. Either choose the Munt / IAC destination inside the game's MIDI setup, or
   route device `0` automatically in `dxca.conf`:

```ini
[app:SierraGame.exe]
midi_synth = 0
```

### Hardware Roland MT-32 / SC-55 (USB-MIDI)

1. Connect your USB-MIDI interface and verify the port appears in macOS
   **Audio MIDI Setup → Show MIDI Studio**.
2. Select that `CoreMIDI` port in-game, or set `midi_synth = 0` if it is your
   first `CoreMIDI` destination (disable unused virtual ports so the hardware
   port sits at index `0`).

### SysEx & Playback Notes

- `midiOutLongMsg` (`MODM_LONGDATA`) forwards full MT-32 / GS / GM SysEx
  messages (`0xF0..0xF7`) through `CoreMIDI` `MIDISend` without truncation.
- `midiOutSetVolume` scales `DLSSynth` output; external `CoreMIDI` ports ignore
  software volume attenuation and expect control on the target synth/mixer.

## 4. External MIDI Keyboards & Controllers (`CoreMIDI` In)

When `--include-mmdevapi` is staged, macOS `CoreMIDI` input sources are exposed
automatically through WinMM `midMessage` (`midiInGetNumDevs` / `midiInOpen` /
`midiInStart`), delivering both short MIDI notes/CCs and multi-buffer `SysEx`
(`MIDM_ADDBUFFER` / `MIM_LONGDATA`) to Windows DAWs, notation tools, and apps.

## 5. Virtual MIDI Ports & WebMIDI (Chrome / Edge / Firefox)

By default (`coremidi_virtual_ports = 1`), `dxca` automatically exposes two CoreMIDI virtual endpoints while MIDI is active — no manual macOS IAC Driver setup required:

- **`dxca Virtual Out`:** Appears as the final WinMM `midiOut` port in Windows games/DAWs and broadcasts to CoreMIDI receivers (macOS DAWs or browser **WebMIDI** `requestMIDIAccess().inputs`).
- **`dxca Virtual In`:** Appears as the final WinMM `midiIn` port inside Windows DAWs and receives notes/CCs/SysEx sent from external tools or browser **WebMIDI** (`requestMIDIAccess({ sysex: true }).outputs`).

To disable these virtual endpoints (for example, if using only hardware USB-MIDI ports or IAC):

```ini
[default]
coremidi_virtual_ports = 0
```

> [!TIP]
> In Chromium browsers on macOS, WebMIDI reads CoreMIDI endpoints directly. Grant MIDI/SysEx permission in Site Settings when driving Munt/SoundFont web players or web MIDI controllers through `dxca Virtual Out` / `dxca Virtual In`.

## 6. Apple Network MIDI (iPad / iOS RTP-MIDI)

macOS integrates RFC 6295 **Network MIDI (RTP-MIDI)** natively into CoreMIDI:

1. Open **Audio MIDI Setup → Window → Show MIDI Studio → Network**.
2. Create or enable a **Session**, connect to your iPad/iPhone/remote Mac on the same Wi-Fi/LAN, and check its **Live Routings** as needed.
3. The connected Network Session immediately appears in `dxca`'s `CoreMIDI` output and input port lists (`midi_synth = 0` routes Windows game MIDI `0` straight to your iPad synth over the network).

## 7. DirectMusic 8 Games (`dmusic` / `dmime` / `dmloader`)

For DirectX 8/9 titles using DirectMusic:

1. Stage with `--include-dmusic` (plus `--include-mmdevapi` if WinMM MIDI is
   also used).
2. If the game instantiates DirectMusic via COM in a fresh Wine prefix, register
   the loader and performance DLLs once:
   ```sh
   wine regsvr32 dmloader.dll dmime.dll
   ```
3. `RIFF WAVE` segments decode directly into `MixerRt` / `AUHAL`, while SMF
   MIDI, `RIFF DMSG`, and `RIFF DLS` soundbank segments offload to `DLSSynth`
   (`DXCA_MIDI_ACT_LOAD_BANK`).

See [`configuration.md`](configuration.md) for all `DXCA_MIDI_*` and
`DXCA_SOUNDFONT_*` knobs, [`asio-and-daw.md`](asio-and-daw.md) for pairing with
low-latency ASIO hosts, and [`troubleshooting.md`](troubleshooting.md) if a MIDI
port stays silent.
