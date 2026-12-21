# AGENTS.md

This file provides orientation for agents working in **dxca** — a Wine-hosted Windows audio (`OpenAL32.dll`, `dsound.dll`, plus specified Phase 3–4 `mmdevapi.dll` WASAPI, `xaudio2_7/9`, and `DLSSynth` MIDI) to macOS native CoreAudio (`AUHAL`) translation layer. **Initial implementation focuses on Phase 1 (`openal32.dll` + bridge + `AUHAL`).**

## Read These First

| Rule / Spec | When It Applies |
|---|---|
| `agents/rules/codebase_conventions.rules.md` | Any C/C++/ObjC++/Meson change — PE/Unix/CoreAudio boundary, hard-RT IOProc rules, formatting, clean-room LGPL-2.1-or-later policy. |
| `agents/rules/build.rules.md` | Driving builds — uv Python contract, build-dir naming contract, `install_name` fixup, ABI lockstep, Wine staging pitfalls. |
| `agents/rules/environment_variables.rules.md` | Any `DXCA_*` runtime knob (must match `specs/configuration/`). |
| `agents/rules/formal.rules.md` (`formal_proven`, `formal_temporal`) | First-class formal modeling (`R-VERIF-5.1`): `specs/ -> formal/ -> src/ -> tests/`, `generator` <-> `generated` reflection, Lean 4 (`DxcaCore`) theorem proving, TLA+/TLC temporal models, `F-<DOMAIN>-*` obligations. |
| `agents/rules/verification.rules.md` (`verification_audio`) | Formal-bound verification (`@formal-binding`, Lean<->C++ differential oracles, 9/9 `TLA+ <-> C++ <-> Lean 4` tri-oracle replay, Ephyra/temporal hunting) and real-time audio correctness gates (offline PCM oracle, RT-safety audit, epoch waterline). |
| `agents/rules/test.rules.md` | Traditional domain unit, offline PCM oracle, Wine conformance, and wild game qualification tests. |
| `agents/rules/trace_perfetto.rules.md` | RT trace ring (`RtTraceRing`), `DXCA_TRACE_PATH` JSON drain, and private Unix Perfetto boundary. |
| `agents/rules/trace_xctrace.rules.md` | CPU/scheduler profiling via `xcrun xctrace` and `audiotrace` (`agents/skills/audiotrace/SKILL.md`). |
| `agents/rules/debug_rea.rules.md` | Target Windows audio binary inspection (`audioprobe` Tier-1 PE audit and `rea` Tier-2 rules). |
| `agents/rules/documentation*.rules.md` | Writing specs, gap trackers, ADR logs, or rules (`agents/rules/` and `specs/` are English-only). |
| `agents/rules/codebase_git.rules.md` | Commit message format and commit-body vs `specs/**/log.md` ADR boundary. |
| `specs/index.md`, `specs/gap.md` | Full specification map and active implementation/evidence gap status. |

## Architecture

dxca uses a **four-binary runtime split** across the Wine PE/Unix boundary:

| Binary | Kind | Role |
|---|---|---|
| `openal32.dll` | PE DLL | **Phase 1 focus:** OpenAL 1.1 + `ALC_EXT_EFX` + capture + extensions. Validates API calls and records state/commands; never calls CoreAudio. |
| `dsound.dll` | PE DLL | **Phase 2:** DirectSound 8 COM surface (`IDirectSound8`, `IDirectSoundBuffer8`, DS3D, `IDirectSoundNotify`, EAX `IKsPropertySet`, capture). Owns COM refcounts, `HRESULT` parity, and circular `Lock`/`Unlock` views. |
| `mmdevapi.dll` | PE DLL | **Phase 3 (spec'd):** WASAPI shared-mode ring, `IAudioClock`, capture, and hot-switch endpoint (covers `winmm waveOut` and middleware). |
| `xaudio2_7/9.dll` + MIDI | PE DLLs / drv | **Phase 4 (spec'd):** XAudio2 2.7/2.9 + `x3daudio1_7` + isolated `DLSSynth` MIDI bridge. |
| `winedxca.dll` | PE DLL | Shared PE bridge for all dxca frontends. Dispatches `dxcac_*` ops over `wine_unix_call` and maps shared memory. |
| `winedxca.so` | Wine unixlib (Mach-O) | Host Unix provider (`x86_64` for Rosetta Wine, `arm64` for ARM64 Wine). Owns unified DSP IR (`Voice`/`Buffer`/`Bus`/`Effect`), lock-free mixer, and CoreAudio `AUHAL`. |

**Hot-path transport (three shared-memory planes):**
1. `SharedControlRing` — lock-free POD command packets from PE to Unix with conditional doorbell wake.
2. `SharedPcmPool` — low-4GB WoW64-safe shared PCM buffer backing (`alBufferData` and `IDirectSoundBuffer::Lock`/`Unlock`).
3. `SharedCursorTable` — lock-free atomic telemetry updated by the `AUHAL` IOProc (`completedRenderEpoch`, `playByteOffset`, `writeSafeByteOffset`, `buffersProcessed`, `voiceState`) for zero-syscall `GetCurrentPosition` and `alGetSourcei`.

**Hard boundaries:**
- **PE code never calls CoreAudio, AudioToolbox, Foundation, or macOS APIs.**
- **Cross-boundary records are pointer-free, little-endian, fixed-width POD**, safe for 32-bit WoW64 (`i686` PE -> 64-bit `x86_64` or `arm64` unixlib) and `ARM64EC`.
- **The CoreAudio `AUHAL` IOProc is hard real-time:** zero heap allocation/free, zero blocking locks, zero Objective-C messaging, zero syscalls, zero PE memory waits.
- **Resource reclamation is epoch-waterline gated:** Unix never frees PCM slabs or voice slots until `completedRenderEpoch` passes their retirement epoch.

### Generated Bridge & Bidirectional Formal Tables

- **Build-time PE<->Unix bridge codegen** (`scripts/codegen/gen_wine_bridge.py`, Meson `dxca_bridge_codegen`): parses `include/dxca/shared_planes.h`, `include/dxca/audio_c.h`, and `src/winedxca/winedxca_bridge_args.h` to emit `dxca_bridge_ops.generated.h`, `dxca_bridge_table.generated.h`, `dxca_wine_unix_entries.generated.h`, and `dxca_wine_pe_dispatch.generated.h`, protected by `DXCA_WINEDXCA_CALL_ABI_HASH`. Never hand-edit `*.generated.{h,hpp,inc,cpp}` files; edit the schema/header/spec/generator and rebuild PE and Unix build dirs in lockstep.
- **Formal generators** (`scripts/run_python.sh formal/generator/generate.py --write|--check`): forward-generates both Lean 4 -> C++23 headers (`src/dxca/generated/*.generated.hpp`) and bidirectional protocol tables (`formal/specs/protocol_tables.toml` -> `formal/tla/generated/*.tla` + `src/dxca/generated/*.generated.inc`).

## Build & Test

Toolchain is **Meson + Ninja, C++23 / C17**. Python tooling runs exclusively through `scripts/run_python.sh` (uv-owned `.venv`, pinned by `.python-version` and `uv.lock`).

| Dir | Cross/Native File | Produces |
|---|---|---|
| `build/` | native host | Native unit/DSP/spec tests — fastest inner loop. |
| `build-x86_64-builtin/` | `cross/x86_64-macos.ini` | `winedxca.so` unixlib for Rosetta `x86_64` Wine. |
| `build-arm64-builtin/` | `cross/arm64-macos.ini` | `winedxca.so` unixlib for native `arm64` Wine (`WoW64`/`FEX`). |
| `build-win32-x86-builtin/` | `cross/i686-windows.ini` | 32-bit WoW64 builtin PE DLLs. |
| `build-win32-x64-builtin/` | `cross/x86_64-windows.ini` | 64-bit builtin PE DLLs. |
| `build-win32-arm64ec/` | `cross/arm64ec-windows.ini` | ARM64EC PE DLLs for `arm64` Wine + FEX. |
| `build-win32-arm64/` | `cross/aarch64-windows.ini` | Native ARM64 PE DLLs. |
| `build-win32-arm64x/` | `scripts/build/link_arm64x.py` | Hybrid ARM64X (`0xA64E`) PE DLLs combining `arm64` + `arm64ec` for ARM64 WoW64 Wine (`aarch64-windows`). |
| `build-ephyra/` | `-Ddxca_ephyra=true` | Offline Rust Ephyra C ABI protocol library & TLA↔C++ counterexample replay. |

```sh
meson setup build
meson compile -C build
meson test -C build --print-errorlogs
```

- Harness inventory: `tests/HARNESS_MANIFEST.toml` (audited by `dxca-harness-manifest-check`).
- Wild & PE A/B runner: `experiments/CATALOGUE.toml` via `scripts/run_python.sh scripts/run_apps/run_experiment.py`.
- Formal verification facade: `scripts/run_python.sh scripts/verify/cli.py all --strict` (reads `formal/MANIFEST.toml`).
- Offline Ephyra & temporal hunters: `tests/verification/hunt/{hunt_ephyra.py,hunt_temporal.py}`.
- Audio tracing & WAV tap qualification: `agents/skills/audiotrace/SKILL.md`.

## License & Oracle Policy

`dxca` is strictly **LGPL-2.1-or-later clean-room**:
- Wine's `dlls/dsound/tests/*` and OpenAL 1.1 / EFX specifications are **behavioral oracles only**.
- **Never copy** GPL or unattributed third-party source code from Wine (`dlls/dsound`, `dlls/openal32`, `dlls/winecoreaudio.drv`) or OpenAL Soft into `dxca`.
