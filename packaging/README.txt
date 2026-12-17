dxca — Wine / Windows Audio to macOS CoreAudio (AUHAL) Translation Layer
=========================================================================

Contents
--------
  unix/aarch64-unix/winedxca.so      Native ARM64 macOS Wine unixlib
  unix/x86_64-unix/winedxca.so       Rosetta x86_64 macOS Wine unixlib
  pe/i386-windows/*.dll              32-bit WoW64 PE DLLs
  pe/x86_64-windows/*.dll            64-bit x86_64 PE DLLs (when built)
  pe/aarch64-windows/*.dll           ARM64EC / ARM64 PE DLLs (when built)
  dxca.conf                          Optional configuration template
  install.sh                         Safe Wine install/backup/uninstall helper

Included Audio Frontends
------------------------
  Core (always staged):
    - winedxca.dll / winedxca.so     Shared-memory transport & CoreAudio AUHAL
    - openal32.dll                   OpenAL 1.1 + ALC_EXT_EFX + EAX 2.0 + capture
    - dsound.dll                     DirectSound 8 + DS3D + Notify + EAX 2.0 + capture

  Opt-in Frontends:
    --include-mmdevapi               mmdevapi.dll (WASAPI shared mode + waveOut + DLSSynth MIDI)
    --include-xaudio2                xaudio2_7.dll, xaudio2_9.dll, x3daudio1_7.dll

Installation
------------
  Install OpenAL + DirectSound into a Wine installation / prefix:
    ./install.sh --wine-root /path/to/wine/dist [--prefix /path/to/pfx]

  Include WASAPI / WinMM waveOut+MIDI and XAudio2:
    ./install.sh --wine-root /path/to/wine/dist --include-mmdevapi --include-xaudio2

  Uninstall & restore original Wine builtins:
    ./install.sh --wine-root /path/to/wine/dist [--prefix /path/to/pfx] --uninstall

Coexistence with Graphics Translators (dxmt9 / DXMT)
----------------------------------------------------
  dxca touches only audio DLLs (winedxca, openal32, dsound, and optional
  mmdevapi / xaudio2_7 / xaudio2_9 / x3daudio1_7). Graphics translators such as
  dxmt9 (d3d9.dll, winemetal_dxmt9.dll/so) remain untouched and can be toggled
  independently via WINEDLLOVERRIDES.

  Suggested WINEDLLOVERRIDES example alongside dxmt9:
    WINEDLLOVERRIDES="d3d9,winemetal_dxmt9,openal32,dsound,winedxca=b"
