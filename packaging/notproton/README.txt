dxca — NotProton Plugin Package
================================

Per-game Windows audio offload to macOS CoreAudio (AUHAL) for NotProton
(supports both CrossOver ARM64/FEX and CrossOver Rosetta x86_64 runners).

Contents
--------
  plugins/dxca.conf            Steam Compatibility panel plugin & DXCA_* controls
  variants/dxca-bridge.conf    Zero-collision runner variant (winedxca.so + winedxca.dll)
  dxca/bridge/                 Signed winedxca.so + builtin-stamped winedxca.dll
  dxca/core/                   OpenAL, DirectSound/EAX/DMO, AVRT, ASIO
  dxca/wasapi/                 mmdevapi.dll (WASAPI + WinMM waveOut + DLSSynth/CoreMIDI)
  dxca/xaudio2/                XAudio2 2.0-2.9, X3DAudio 1.0-1.7, XAPOFX 1.0-1.5
  dxca/dmusic/                 DirectMusic 8 (DLSSynth)
  dxca/xact/                   XACT 2.0-3.7
  dxca/sapi/                   SAPI 5 Text-to-Speech (AVSpeechSynthesizer)
  install-notproton.sh         Automated installer / uninstaller

Install
-------
  1. Quit any running games and fully quit Steam.
  2. Run:
       ./install-notproton.sh
     (Or manually copy plugins/dxca.conf, variants/dxca-bridge.conf, and dxca/
      into ~/Library/Application Support/notproton/.)
  3. Reopen Steam -> Library -> [Game] -> Properties -> Compatibility:
       - Choose a CrossOver Rosetta or FEX runner.
       - Enable "dxca Audio -> Enable dxca CoreAudio offload".
       - Optionally enable WASAPI, XAudio2, DirectMusic, XACT, or SAPI toggles
         and tune HRTF / resampler / capture / focus-mute per game.

Notes
-----
  - dxca handles macOS output device hot-switching natively; disable other
    output-switching plugins (such as notproton-audio) for games with dxca on.
  - Because variants/dxca-bridge.conf adds only new bridge files (winedxca.so
    and winedxca.dll), it never replaces CrossOver's own files and works across
    CrossOver updates without version pinning.
  - Disabling "dxca Audio" for a game automatically restores the runner's
    original audio DLLs on next launch.

Uninstall
---------
  ./install-notproton.sh --uninstall
