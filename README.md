# dxca

**dxca** (*DirectX Audio to CoreAudio*) is an LGPL-2.1-or-later-licensed, clean-room Wine translation layer that offloads Windows audio APIs (`OpenAL32.dll`, `dsound.dll`, and planned Phase 3–4 `mmdevapi.dll` WASAPI / `xaudio2_7`–`2_9` / `midiOut`) directly to macOS native **CoreAudio (`AUHAL`)** on the host Unix side. **Initial implementation focuses strictly on Phase 1 (`openal32.dll` + core bridge + `AUHAL`)**.

## Why dxca

Legacy Windows D3D9/OpenGL games on Apple Silicon often run as 32-bit x86 (`WoW64`) binaries under Rosetta 2 or native ARM64 Wine (`FEX`). Under stock Wine:

- Creative's legacy `OpenAL32.dll` (`wrap_oal.dll`) routes back into `dsound.dll` -> `mmdevapi` -> `winecoreaudio.drv`, stacking software mixing, resampling, and lock contention inside x86 emulation (e.g., *S.T.A.L.K.E.R.: Call of Pripyat* with `snd_targets 32`).
- Wine's builtin `dsound` lacks full DS3D spatialization and EAX 1.0–5.0 reverb, and timer-driven `mmdevapi` polling can introduce cursor jitter and crackling.

**dxca** moves voice mixing, resampling, 3D spatialization, and EFX/EAX reverb out of x86/PE into a lock-free native host Unix library (`winedxca.so`) driving CoreAudio `AUHAL` directly, while keeping hot cursor/status reads (`GetCurrentPosition`, `alGetSourcei`) zero-syscall through shared memory.

## Architecture (4-Binary Split)

| Binary | Kind | Target Roles |
|---|---|---|
| `openal32.dll` | PE DLL (`i386`, `x86_64`, `arm64ec`, `aarch64`) | **Phase 1:** OpenAL 1.1 + `ALC_EXT_EFX` + capture + extensions |
| `dsound.dll` | PE DLL (`i386`, `x86_64`, `arm64ec`, `aarch64`) | **Phase 2:** DirectSound 8 COM, circular buffers, DS3D, EAX 1.0–5.0, capture |
| `mmdevapi.dll` | PE DLL (opt-in Phase 3) | **Phase 3:** WASAPI shared-mode ring, rate conversion, `IAudioClock` (covers `winmm waveOut` & middleware) |
| `xaudio2_7/9.dll` + MIDI | PE DLLs / driver (opt-in Phase 4) | **Phase 4:** XAudio2 2.7/2.9 + `x3daudio1_7` + isolated `DLSSynth` MIDI |
| `winedxca.dll` | PE bridge DLL | Shared `wine_unix_call` bridge + shared-memory region mapper |
| `winedxca.so` | Wine unixlib (Mach-O `x86_64` / `arm64`) | Unified DSP IR, lock-free mixer/resampler/EFX-EAX, CoreAudio `AUHAL` |

## Roadmap

1. **Phase 1 (Active Focus):** Shared bridge + CoreAudio `AUHAL` + unified DSP mixer + `openal32.dll` (primary target: 32-bit WoW64 *S.T.A.L.K.E.R.: Call of Pripyat* at `snd_targets 32` with EFX).
2. **Phase 2 (M2):** `dsound.dll` (DirectSound 8 + DS3D + circular `Lock`/`Unlock` + `IDirectSoundNotify` + EAX 1.0–5.0) + capture (`SharedCaptureRing`).
3. **Phase 3 (M3):** `mmdevapi.dll` (WASAPI for FMOD/Wwise/FAudio/`winmm waveOut`), native ARM64 Wine (`WoW64`/`FEX` + `ARM64EC`), TLA+ concurrency verification, and wild benchmark qualification.
4. **Phase 4 (M4):** Scoped XAudio2 (`xaudio2_7.dll`, `xaudio2_9.dll`, `x3daudio1_7.dll`) + isolated macOS `DLSSynth` MIDI (`midiOut*`).

## Quickstart (Current Bootstrap)

```sh
meson setup build
meson compile -C build
meson test -C build --print-errorlogs
```

See [AGENTS.md](AGENTS.md) for repo orientation and [specs/index.md](specs/index.md) for the full specification tree.

## License

LGPL-2.1-or-later License ([LICENSE](LICENSE)). Clean-room implementation: Wine `dlls/dsound/tests/*` is used strictly as a behavioral oracle; no LGPL code from Wine or OpenAL Soft is copied into `dxca`.
