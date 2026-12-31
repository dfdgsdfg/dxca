dxca — Wine / Windows Audio to macOS CoreAudio (AUHAL) Translation Layer
=========================================================================

Contents
--------
  unix/aarch64-unix/winedxca.so      Native ARM64 macOS Wine unixlib
  unix/x86_64-unix/winedxca.so       Rosetta x86_64 macOS Wine unixlib
  pe/i386-windows/*.dll              32-bit WoW64 PE DLLs
  pe/x86_64-windows/*.dll            64-bit x86_64 PE DLLs (when built)
  pe/arm64ec-windows/*.dll           ARM64EC PE DLLs (when built)
  pe/aarch64-windows/*.dll           Hybrid ARM64X / native ARM64 PE DLLs (when built)
  dxca.conf                          Optional configuration template
  install.sh                         Safe Wine install/backup/uninstall helper

Included Audio Frontends
------------------------
  Core (always staged):
    - winedxca.dll / winedxca.so     Shared-memory transport & CoreAudio AUHAL
    - avrt.dll                       MMCSS thread QoS / RT priority bridge
    - dxcaasio.dll                   Clean-room ASIO COM driver (run regsvr32)
    - openal32.dll                   OpenAL 1.1 + ALC_EXT_EFX + EAX 2.0 + capture
    - dsound.dll / dsdmo.dll         DirectSound 8 + DS3D + Notify + EAX 1-5 + capture

  Opt-in Frontends:
    --include-mmdevapi               mmdevapi.dll (WASAPI shared/exclusive + waveOut + DLSSynth MIDI + CoreMIDI)
    --include-xaudio2                xaudio2_0..9.dll, xaudio2_9redist.dll, x3daudio1_0..7.dll, xapofx1_0..5.dll
    --include-dmusic                 dmusic.dll, dmime.dll, dmloader.dll, dmsynth.dll, dmband/dmstyle/dmcompos/dmscript.dll
    --include-xact                   xactengine2_0..2_10.dll, xactengine3_0..3_7.dll
    --include-sapi                   sapi.dll (SAPI 5.4 TTS COM -> macOS AVSpeechSynthesizer / say / IPC)

Installation
------------
  Isolated per-prefix install (leaves your Wine installation untouched):
    ./install.sh --prefix /path/to/pfx [--include-mmdevapi --include-xaudio2 ...]
    "/path/to/pfx/.dxca/dxca-wine" wine game.exe
    # or: source "/path/to/pfx/.dxca/env.sh" && wine game.exe
    ./install.sh --prefix /path/to/pfx --uninstall

  Install core audio DLLs into a Wine installation / prefix:
    ./install.sh --wine-root /path/to/wine/dist [--prefix /path/to/pfx]

  Include WASAPI / WinMM waveOut+MIDI, XAudio2, DirectMusic, XACT, and SAPI:
    ./install.sh --wine-root /path/to/wine/dist --include-mmdevapi --include-xaudio2 --include-dmusic --include-xact --include-sapi

  Register ASIO COM server in a Wine prefix (optional):
    wine regsvr32 dxcaasio.dll

  Non-destructive CrossOver (26.x / Preview) bottle overlay (leaves CrossOver.app untouched):
    ./install.sh --crossover "<BottleName>" [--include-mmdevapi --include-xaudio2 ...]
    ./install.sh --crossover "<BottleName>" --uninstall
    If cxbottle.conf already sets CX_ROOT to an existing overlay directory,
    install.sh chains onto it cleanly and restores it on --uninstall.

  NotProton per-game Steam plugin (supports both CrossOver Rosetta and ARM64/FEX runners):
    ./install.sh --notproton [--notproton-dir /path/to/notproton]
    ./install.sh --notproton --uninstall
    Restart Steam, then enable "dxca Audio" under Game -> Properties -> Compatibility.

  Heroic Games Launcher (macOS):
    ./install.sh --prefix ~/Games/Heroic/Prefixes/default/<Game> [--include-mmdevapi --include-xaudio2 ...]
    In Heroic: Game -> Settings -> Advanced -> Wrapper Command -> add the full path
    to <prefix>/.dxca/dxca-wine (no Arguments, no %command%; coexists with DXMT).
    Alternatives: --wine-root "$HOME/Library/Application Support/heroic/tools/wine/<Wine-Version>/Contents/Resources/wine"
    for a Heroic Wine Manager runner, or --crossover "<BottleName>" for a CrossOver bottle.
    Uninstall: clear the Wrapper Command and run ./install.sh --prefix <prefix> --uninstall

  Uninstall & restore original Wine builtins:
    ./install.sh --wine-root /path/to/wine/dist [--prefix /path/to/pfx] --uninstall

Coexistence with Graphics Translators (dxmt9 / DXMT)
----------------------------------------------------
  dxca touches only audio DLLs (winedxca, avrt, dxcaasio, openal32, dsound,
  dsdmo, and optional mmdevapi / xaudio2_* / x3daudio1_* / xapofx1_* / dm* /
  xactengine* / sapi). Graphics translators such as dxmt9 (d3d9.dll,
  winemetal_dxmt9.dll/so) remain untouched and can be toggled independently via
  WINEDLLOVERRIDES.

  Suggested WINEDLLOVERRIDES example alongside dxmt9:
    WINEDLLOVERRIDES="d3d9,winemetal_dxmt9,openal32,dsound,winedxca=b"
