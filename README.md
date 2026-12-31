# dxca

Windows Audio → CoreAudio (`AUHAL`) translation layer for Wine on macOS.

dxca offloads Windows audio APIs running under Wine directly into macOS native
**CoreAudio (`AUHAL`)**, **AudioToolbox (`DLSSynth`)**, and **`CoreMIDI`** on
the host Unix side. It keeps voice mixing, resampling, spatialization, and
EFX/EAX effects out of x86/PE emulation, and ships cleanly alongside graphics
translators such as [dxmt9](https://github.com/dfdgsdfg/dxmt9) or DXVK.

## How it works

```
game.exe / daw.exe
  └─ openal32 / dsound / dxcaasio / mmdevapi / xaudio2_* / avrt (PE)
       ├─ SharedControlRing, SharedPcmPool, SharedCursorTable, SharedCaptureRing
       └─ winedxca.dll (PE)    Wine unixcall bridge & QoS/focus telemetry
            └─ winedxca.so (unix)  DSP mixer / resampler / EFX-EAX → CoreAudio AUHAL
                 └─ CoreAudio (AUHAL) / AudioToolbox (DLSSynth) / CoreMIDI
```

Design points, stated plainly:

- **Hard-RT CoreAudio `AUHAL` offload.** Moves mixing, cubic/sinc resampling,
distance attenuation, headphone HRTF / KEMAR HRIR, and 13 EFX/EAX effects
into `winedxca.so`. The `AUHAL` IOProc performs zero heap allocations, locks,
Objective-C calls, or syscalls.
- **Lock-free shared-memory planes.** `SharedControlRing` streams POD audio
commands, `SharedPcmPool` backs WoW64-safe sample buffers, and
`SharedCursorTable` serves hot cursor/state reads (`GetCurrentPosition`,
`alGetSourcei`) without `wine_unix_call` round-trips. Resource reclamation is
epoch-waterline gated and verified in TLA+.
- **Focus & Bluetooth QoL.** Automatically enables headphone HRTF
(`DXCA_HRTF=auto`), enforces a `>=512`-frame floor and 10 ms de-click
fade-in on Bluetooth output (`DXCA_BT_POP_GUARD=1`), and smoothly ramps down
audio when unfocused (`mute_on_focus_lost=1`).
- **Out-of-process monitoring.** Non-RT control loops publish a 256-byte seqlock
status snapshot read by `dxca-mon`, keeping audio telemetry completely
decoupled from graphics swapchains.

## Supported DLLs

Built for PE targets `i386`, `x86_64`, `arm64ec`, and `aarch64`, paired with
native macOS `winedxca.so` (`arm64` and `x86_64`):


| Binary                                                                                           | Staging              | Implemented surface                                                                                                 |
| ------------------------------------------------------------------------------------------------ | -------------------- | ------------------------------------------------------------------------------------------------------------------- |
| `winedxca.dll`, `winedxca.so`                                                                    | Default              | `wine_unix_call` bridge, shared-memory transport, DSP engine, `AUHAL` I/O                                           |
| `avrt.dll`                                                                                       | Default              | MMCSS thread priority tasks mapped to macOS thread QoS / RT policy                                                  |
| `openal32.dll`                                                                                   | Default              | OpenAL 1.1, `ALC_EXT_EFX` (13 effects), EAX 2.0, `AL_SOFT_*`, capture, loopback                                     |
| `dsound.dll`, `dsdmo.dll`                                                                        | Default              | DirectSound 8 COM, circular `Lock`/`Unlock`, DS3D, `IDirectSoundNotify`, `SetFX`, EAX 1.0–5.0, capture              |
| `dxcaasio.dll`                                                                                   | Default              | Clean-room COM ASIO driver (`Int32LSB`, Win32 `controlPanel()` dialog, QPC pump)                                    |
| `mmdevapi.dll`                                                                                   | `--include-mmdevapi` | WASAPI shared/exclusive/loopback, `IAudioClock`, `winmm waveOut` delegation, `DLSSynth` MIDI Out, `CoreMIDI` Out/In |
| `xaudio2_0..9.dll`, `xaudio2_9redist.dll`                                                        | `--include-xaudio2`  | XAudio2 2.0–2.9 voice graphs, submix/mastering voices, `xWMA`, ADPCM, custom `IXAPO`                                |
| `x3daudio1_0..7.dll`, `xapofx1_0..5.dll`                                                         | `--include-xaudio2`  | X3DAudio spatial math and XAPOFX built-in effects                                                                   |
| `dmusic.dll`, `dmime.dll`, `dmloader.dll`, `dmsynth.dll`, `dmband/dmstyle/dmcompos/dmscript.dll` | `--include-dmusic`   | Clean-room DirectMusic 8 COM, SMF/DMSG/WAVE/DLS parsing, QPC sequencer -&gt; `DLSSynth` / `MixerRt`                 |
| `xactengine2_0..2_10.dll`, `xactengine3_0..3_7.dll`                                              | `--include-xact`     | Clean-room XACT2/XACT3 COM, XWB/XSB/XGS parsers, ADPCM, RPC/category stealing -&gt; `MixerRt`                       |
| `sapi.dll`                                                                                       | `--include-sapi`     | Clean-room SAPI 5.4 TTS COM (`ISpVoice`, tokens, XML) -&gt; macOS `AVSpeechSynthesizer` / `/usr/bin/say`            |
| `dxca-mon`                                                                                       | Host macOS CLI       | Live status monitor (`--once`, `--json`, `--dir`, `--interval-ms`)                                                  |


## Performance

Measured on Apple M1 (macOS 27.0.1) against a 48 kHz / 256-frame (`5.33 ms`)
callback budget:

### Native DSP & session microbenchmarks


| Benchmark         | Workload / lane           | Mean       | Budget (`5.33 ms`) | p99        |
| ----------------- | ------------------------- | ----------: | ------------------: | ----------: |
| `dxca-bench`      | 32 active voices          | `83.3 us`  | `1.56%`            | `88.5 us`  |
| `dxca-bench`      | 64 active voices          | `159.6 us` | `2.99%`            | `166.8 us` |
| `dxca-bench`      | 128 active voices         | `322.4 us` | `6.04%`            | `388.3 us` |
| `dxca-fuzz-bench` | `dsp-efx-fuzz`            | `162.6 us` | `3.05%`            | `187.8 us` |
| `dxca-fuzz-bench` | `session-ring-render`     | `1.4 us`   | `0.03%`            | `3.2 us`   |
| `dxca-fuzz-bench` | `session-control-drain`   | `0.6 us`   | `0.01%`            | `2.5 us`   |
| `dxca-fuzz-bench` | `asio-xaudio2-codec-fuzz` | `1.3 us`   | `0.02%`            | `3.7 us`   |
| `dxca-fuzz-bench` | `coremidi-wasapi-fuzz`    | `7.7 us`   | `0.15%`            | `24.3 us`  |


### Wine workloads (x86 / FEX / ARM64 host)


| Workload                          | Notes                                                                                  | Underruns | AUHAL p99         |
| --------------------------------- | -------------------------------------------------------------------------------------- | ---------: | -----------------: |
| 9 Wine API harnesses              | OpenAL, `dsound` FX, WASAPI MMCSS, XAudio2 (32v), MIDI In/Out, ASIO, XACT, DirectMusic | `0`       | `11.71–183.50 us` |
| `harness-xact-x86`                | `WBND`/`SDBK`/`XGSF`, MS-ADPCM, notifications (`0.960 s` WAV)                          | `0`       | `13.71 us`        |
| `harness-dmusic-x86`              | `WAVE` + SMF MIDI + `DMSG` + `DLS` (`1.040 s` WAV)                                     | `0`       | `28.54 us`        |
| `harness-asio-x86`                | 48 kHz / 256 frames / 406 buffer switches                                              | `0`       | `18.88 us`        |
| *Street Fighter IV* (45 s)        | `dsound` A/B capture (`42.77 s` WAV)                                                   | `0`       | `12.42 us`        |
| *S.T.A.L.K.E.R.: Call of Pripyat* | `snd_efx on`, `FEX_DISKCACHE=0`                                                        | `0`       | `12.88 us`        |


A/B highlights (`hadron-0.4.1` ARM64 Wine + FEX):

- **`openal_efx_bench_x86` (32 voices, EAX Reverb + Lowpass vs. `OpenAL Soft`):** `3.1–3.6x` lower CPU (`2.63–3.04 s` → `0.85 s`), `2.4–2.7x` fewer instructions, `7.4–8.9x` lower API p99 latency (`4.5–5.4 ms` → `0.61 ms`), and `~25 MB` lower peak memory.
- **`openal_efx_bench_x86` (64 voices, EAX Reverb + Lowpass vs. `OpenAL Soft`):** `3.4–3.5x` lower CPU (`4.58–4.75 s` → `1.36 s`) and `7.0–8.3x` lower API p99 latency (`8.2–9.2 ms` → `1.11 ms`).
- ***S.T.A.L.K.E.R.: Call of Pripyat* (`snd_targets=32`, `snd_efx on`):** `<0.6%` total audio + bridge CPU (`xctrace`), `0` underruns, `~300k` zero-syscall cursor polls, `-51%` voluntary context switches (`298,786` → `145,665`), and `+84%` → `+4.8%` max frame-time spike scaling across `snd_targets=4 → 32` (`225.33 ms` → `159.33 ms`).

## Requirements

- **macOS on Apple Silicon** (native ARM64 Wine with WoW64/FEX/ARM64EC, or x86_64 Wine under Rosetta 2 / Sikarugir).
- Audio-only Wine builtin DLLs — does not replace `d3d9.dll` or graphics layers, so it coexists cleanly with DXVK or WineD3D.

| Wine runtime | Works? | Notes |
| --- | --- | --- |
| CrossOver Preview (27 / ARM64 & Rosetta x86_64) | Yes (`--crossover` / `--notproton`) | Dual-host `WineArch` detection (`aarch64-unix`/`aarch64-windows` and `x86_64-unix`/`x86_64-windows`); leaves `CrossOver Preview.app` unmodified |
| CrossOver (stable / 26.x) | Yes (`--crossover` / `--notproton`) | Non-destructive per-bottle `CX_ROOT` overlay leaves code-signed `CrossOver.app` untouched |
| [NotProton](https://github.com/NotProtonNot/NotProton) (Steam Play on macOS) | Yes (`--notproton` plugin) | Per-game Steam Compatibility toggles (`plugins/dxca.conf`) + zero-collision `variants/dxca-bridge.conf` on both Rosetta and FEX |
| [Hadron](https://github.com/Broyojo/hadron) | Yes | Native ARM64 Wine (WoW64 / FEX / ARM64EC) via `--wine-root` / `--prefix` |
| [Sikarugir](https://github.com/Sikarugir-App) engines | Yes | x86_64 Wine under Rosetta 2 via `--wine-root` / `--prefix` |
| [Heroic Games Launcher](https://heroicgameslauncher.com) | Yes | Per-game `--prefix` + Wrapper Command (`dxca-wine`), `--wine-root` on Heroic Wine builds, or `--crossover` for CrossOver bottles |
| Stock WineHQ builds | Yes | x86_64 Wine under Rosetta 2 via `--wine-root` / `--prefix` |

## Installation

Download the archive matching your Wine host architecture from
[Releases](https://github.com/dfdgsdfg/dxca/releases):

- `dxca-<version>-arm64-wine.tar.gz` — Native ARM64 Wine (`aarch64-unix` + `i386`, `x86_64`, `arm64ec`, hybrid `ARM64X` PE)
- `dxca-<version>-x86_64-wine.tar.gz` — x86_64 Wine under Rosetta 2 (`x86_64-unix` + `i386`, `x86_64` PE)
- `dxca-<version>-universal.tar.gz` — Both Unix providers + all PE targets

### Per-prefix isolated install (leaves Wine root untouched)

Like DXMT / CrossOver overlays, you can install `dxca` into a single Wine
prefix without modifying your Wine distribution. `install.sh --prefix` creates
`<prefix>/.dxca/{lib/wine,env.sh,dxca-wine}` (`WINEDLLPATH` overlay containing
`winedxca.so` and enabled PE DLLs) and stages the prefix's
`drive_c/windows/{syswow64,system32}` with `.dxca_orig` backups:

```sh
./install.sh --prefix /path/to/pfx [--include-mmdevapi --include-xaudio2 ...]

# Launch via the generated wrapper (preserves existing WINEDLLPATH e.g. DXMT)
/path/to/pfx/.dxca/dxca-wine wine game.exe

# Or source the env snippet in your shell / launcher
source /path/to/pfx/.dxca/env.sh && wine game.exe

# Uninstall and restore original prefix DLLs
./install.sh --prefix /path/to/pfx --uninstall
```

### Wine-root install (shared across prefixes)

Extract the archive and stage into your Wine distribution and/or prefix using
[install.sh](packaging/install.sh) (`winedxca.so` is automatically ad-hoc
codesigned during staging):

```sh
# Core audio DLLs (winedxca, avrt, dxcaasio, openal32, dsound, dsdmo)
./install.sh --wine-root /path/to/wine/dist --prefix /path/to/pfx

# Include WASAPI / WinMM waveOut+MIDI, XAudio2, DirectMusic, XACT, and SAPI TTS
./install.sh --wine-root /path/to/wine/dist --prefix /path/to/pfx \
  --include-mmdevapi --include-xaudio2 --include-dmusic --include-xact --include-sapi
```

### CrossOver (26.x / Preview) bottle overlay

To avoid modifying a code-signed `CrossOver.app` bundle, `install.sh` creates
a non-destructive per-bottle `CX_ROOT` overlay under
`~/Library/Application Support/dxca/CrossOverBottles/` and updates `"CX_ROOT"`
in the bottle's `cxbottle.conf`. If the bottle already points `"CX_ROOT"` at
another overlay directory, `dxca` chains cleanly onto it without modifying
either the existing overlay or `CrossOver.app`:

```sh
./install.sh --crossover "<BottleName>"
./install.sh --crossover "<BottleName>" --include-mmdevapi --include-xaudio2
```

To remove the overlay and restore `cxbottle.conf` and bottle DLL backups:

```sh
./install.sh --crossover "<BottleName>" --uninstall
```

### NotProton per-game Steam plugin

For [NotProton](https://github.com/NotProtonNot/NotProton) (Steam Play on macOS
with CrossOver Rosetta or ARM64/FEX runners), `dxca` ships both a standalone
NotProton plugin archive (`package_notproton.py` → `install-notproton.sh`) and
built-in `--notproton` support in `install.sh`:

```sh
# From a standard dxca release archive:
./install.sh --notproton
# Or from a dedicated dxca-notproton archive:
./install-notproton.sh
```

This installs `variants/dxca-bridge.conf` (adding only `winedxca.so` +
`winedxca.dll`, with zero CrossOver version pinning) and `plugins/dxca.conf`
into `~/Library/Application Support/notproton/`. Restart Steam and enable
**dxca Audio → Enable dxca CoreAudio offload** per game under
**Library → [Game] → Properties → Compatibility** (optional WASAPI, XAudio2,
DirectMusic, XACT, SAPI layers and HRTF/resampler/capture knobs can be toggled
per game; turning `dxca Audio` off restores original runner DLLs automatically).

```sh
./install.sh --notproton --uninstall
```

### Heroic Games Launcher (macOS)

Heroic does not have a third-party plugin system, so the cleanest way to enable
`dxca` per game without modifying Heroic's Wine runners (and while coexisting
with DXMT) is the isolated `--prefix` overlay paired with Heroic's **Wrapper
Command**:

```sh
# Check the game's WinePrefix path in Heroic's game settings
# (typically under ~/Games/Heroic/Prefixes/default/<Game>)
./install.sh --prefix ~/Games/Heroic/Prefixes/default/<Game> \
  [--include-mmdevapi --include-xaudio2 ...]
```

1. Open **Game → Settings → Advanced → Wrapper Command** in Heroic.
2. Add the absolute path to `<prefix>/.dxca/dxca-wine` (leave **Arguments**
   empty and do **not** add `%command%`). `dxca-wine` prepends
   `<prefix>/.dxca/lib/wine` ahead of Heroic's existing `WINEDLLPATH` (e.g.,
   DXMT) before `exec "$@"`.
3. Optionally add `DXCA_*` environment variables (such as `DXCA_HRTF`,
   `DXCA_RESAMPLER`, or `DXCA_MUTE_ON_FOCUS_LOST`) under **Game → Settings →
   Advanced → Environment Variables**.

To uninstall, clear the Wrapper Command in Heroic and restore the prefix:

```sh
./install.sh --prefix ~/Games/Heroic/Prefixes/default/<Game> --uninstall
```

Alternatives for Heroic:

- **Shared Heroic Wine Manager runner (`--wine-root`):** run
  `./install.sh --wine-root "$HOME/Library/Application Support/heroic/tools/wine/<Wine-Version>/Contents/Resources/wine" --prefix <prefix>`
  (no Wrapper Command needed, though updating the Wine runner requires
  re-running `install.sh`).
- **CrossOver bottle in Heroic:** if the game uses a CrossOver bottle, use
  `./install.sh --crossover "<BottleName>"` instead.

If using `dxcaasio.dll` with Windows ASIO hosts, register the COM server once in
the prefix:

```sh
wine regsvr32 dxcaasio.dll
```

When running alongside `dxmt9` or forcing Wine builtins explicitly:

```sh
WINEDLLOVERRIDES="d3d9,winemetal_dxmt9,openal32,dsound,winedxca=b"
```

### Verifying installation

Inspect active sessions from another terminal using `dxca-mon`, or enable cold
diagnostic logs:

```sh
./build/dxca-mon --once
DXCA_LOG_LEVEL=info
```

### Uninstalling

Restore `.dxca_orig` backups and remove staged `dxca` files:

```sh
./install.sh --prefix /path/to/pfx --uninstall
# or for a Wine-root install:
./install.sh --wine-root /path/to/wine/dist --prefix /path/to/pfx --uninstall
```

### Configuration & Guides

See [Configuration](docs/configuration.md) for all `dxca.conf` keys, per-app
profiles (`[app:<exe>]`), and `DXCA_*` environment variables, or copy the
commented template from [packaging/dxca.conf](packaging/dxca.conf):

- [MIDI, SoundFonts & Roland MT-32](docs/midi-and-mt32.md) — `DLSSynth`, `.sf2`/`.dls` auto-discovery, `CoreMIDI` Out/In, Munt/hardware MT-32, DirectMusic
- [Spatial Head Tracking & `DHTR` IPC](docs/head-tracking.md) — built-in AirPods/Beats `CoreMotion` tracking, external `AF_UNIX` `DHTR` v1 OpenTrack bridge
- [SAPI 5 Text-to-Speech Guide](docs/sapi-tts.md) — `--include-sapi`, `avspeech` vs. `/usr/bin/say`, external `DTTS` IPC/LLM bridge, macOS voice selection, `dxca.conf`
- [Low-Latency ASIO & DAW Guide](docs/asio-and-daw.md) — `regsvr32`, control panel, DAW `dxca.conf` profile, `dxca-mon`
- [Troubleshooting](docs/troubleshooting.md) — DLL overrides, quarantine, Bluetooth/HRTF, focus mute, capture permissions, WAV/trace diagnostics

## Building from source

Requires Meson, Ninja, uv-managed Python, and `llvm-mingw` for PE cross-builds:

```sh
# Native unit, property, RT-audit, and dxca-mon build + tests
meson setup build
meson compile -C build
meson test -C build --print-errorlogs

# Unix providers
meson setup build-arm64-builtin --cross-file cross/arm64-macos.ini
meson compile -C build-arm64-builtin
meson setup build-x86_64-builtin --cross-file cross/x86_64-macos.ini
meson compile -C build-x86_64-builtin

# Windows PE DLLs (append llvm-mingw/bin to PATH)
meson setup build-win32-x86-builtin --cross-file cross/i686-windows.ini
meson compile -C build-win32-x86-builtin

# Optional: link hybrid ARM64X DLLs for ARM64 WoW64 Wine (aarch64-windows)
# Standalone -Dwine_builtin_dll=true builds stamp the exact 32-byte Wine
# builtin signature via scripts/tools/stamp_wine_builtin.py (no Wine tree needed).
meson setup build-win32-arm64 --cross-file cross/aarch64-windows.ini -Dwine_builtin_dll=true
meson setup build-win32-arm64ec --cross-file cross/arm64ec-windows.ini -Dwine_builtin_dll=true
meson compile -C build-win32-arm64 && meson compile -C build-win32-arm64ec
scripts/run_python.sh scripts/build/link_arm64x.py

# Assemble distributable bundle + SHA256SUMS
scripts/run_python.sh scripts/tools/package_release.py --out dist/dxca-bundle
```

See [AGENTS.md](AGENTS.md) and [specs/index.md](specs/index.md) for the full
build layout and domain specifications.

## Credits & Acknowledgments

dxca is an independent clean-room implementation (not forked from or affiliated
with Wine, OpenAL Soft, FAudio, or vendor audio SDKs), built on the shoulders of
open-source audio, Wine, emulation, and formal-methods work across the macOS
and Apple Silicon communities:

- [**Wine**](https://www.winehq.org) and **`winecoreaudio.drv`** (WineHQ,
CodeWeavers, and contributors) — for the Windows compatibility layer,
PE/unixlib ABI, macOS CoreAudio integration, and the `dsound`/audio
conformance suites used as behavioral oracles.

- [**OpenAL Soft**](https://openal-soft.org) (Chris Robinson and
contributors) — for the OpenAL 1.1 / `ALC_EXT_EFX` / `AL_SOFT_*` ecosystem
and serving as our A/B behavioral and performance reference.
- [**FAudio**](https://github.com/FNA-XNA/FAudio) (Ethan Lee / flibitijibibo
and contributors) — for XAudio2, X3DAudio, XAPOFX, and XACT behavioral
references.
- [**Perfetto**](https://github.com/google/perfetto) (Google / Android Open
Source Project) — for the optional host-Unix timeline tracing integration.

Thanks also to the broader Apple Silicon Wine, emulation, compiler, and
verification ecosystems that make running and verifying dxca possible:

[**Sikarugir**](https://github.com/Sikarugir-App),
[**CrossOver**](https://www.codeweavers.com/crossover) (CodeWeavers),
[**FEX**](https://github.com/FEX-Emu/FEX),
[**llvm-mingw**](https://github.com/mstorsjo/llvm-mingw) (Martin Storsjö),
[**Lean 4**](https://github.com/leanprover/lean4),
[**TLA+ / TLC**](https://github.com/tlaplus/tlaplus),
[**GenMC**](https://github.com/MPI-SWS/genmc) (MPI-SWS), the OpenAL 1.1 / EFX
and EAX specifications, Microsoft's DirectSound, DirectMusic, WASAPI, XAudio2,
XACT, and SAPI documentation, and Apple's CoreAudio, AudioToolbox, and CoreMIDI
documentation.

### Agentic coding

dxca was developed heavily with agentic coding workflows. Large-scale codebase
implementation, formal modeling, and test harness development were carried out
primarily with Neon, while Opus and Neon (among others) were used for
adversarial review, hardening, and debugging.

## License

[LGPL-2.1-or-later](LICENSE). See [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md)
for optional build/verification tool notices (Perfetto, GenMC, Lean 4, TLA+,
LLVM, Wine) and clean-room / trademark disclaimers.