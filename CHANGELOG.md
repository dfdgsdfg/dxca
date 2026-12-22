# Changelog

All notable changes to **dxca** are documented in this file.

## [Unreleased]

## [0.2.0] - 2026-12-22

### Added
- **Full-Surface Formal Verification & Direct Runtime Coupling:** Expanded `DxcaCore` from 15 to **32 Lean 4 proof modules** (**736** core-axiom theorems, 100% public coverage, zero `sorryAx`) and **12 Lean→C++23 generated headers** (**435** `@lean-extracted` functions with transitive runtime reachability), plus **14/14** bidirectional `protocol_tables.toml` TLA+↔C++ production-coupled transition tables across 37 TLC configs (`14 safety + 3 progress + 20 counterexamples`) and 60 `@formal-binding` files covering **34/34 `F-*`** obligations across all 10 API domains.
- **SDK-Verified ABI Constants Generator:** Added `formal/specs/abi_constants.toml` + `formal/generator/gen_abi_constants.py` generating `AbiConstants.lean` and `abi_constants_check.generated.hpp` (**229** constants across 7 domains) verified directly against real `llvm-mingw` Windows SDK headers via `i686-w64-mingw32-clang++ -fsyntax-only`.
- **RT DSP Stability Proofs & Property Suite:** Proved 2nd-order IIR Jury pole stability (`isBiquadJuryStableMicro`) and orthogonal FDN/delay feedback contraction (`validateDspFeedbackMilli`) in Lean 4, coupled them into `efx_dsp_rt.cpp`, and added an extreme/adversarial RT DSP stability suite in `dsp_differential_spec` alongside a 5-layer property/fuzz infrastructure.
- **Zero `E_NOTIMPL` Across All 60 PE DLLs:** Completed remaining XACT (`PrepareInMemoryWave`, `PrepareStreamingWave` with formal Lean arg guards), DirectMusic (`DxcaReferenceClock`, `DxcaInstrument`, `DxcaDownloadedInstrument`, `DxcaMusicBuffer`, `DxcaMusicPort`, `GetSegmentState`, `AllocPMsg`/`ClonePMsg`/`FreePMsg`, `DownloadInstrument`, `MIDIToMusic`/`MusicToMIDI`, `TimeToRhythm`/`RhythmToTime`, `GetTrackGroup`, `Compose`), and SAPI 5 (`GetStorageFileName`, `RemoveStorageFileName`, `Remove`, `DisplayUI`) COM methods.
- **EAX 1.0–5.0, DirectSound 8 + 9 DMOs, OpenAL 1.1/EFX, and XAudio2/X3DAudio Parity:** Unified EFX IR schema and formal lowering across EAX 1.0–5.0, all 9 DirectSound DMOs + I3DL2 presets, OpenAL 1.1/EFX/EAX/loopback/capture, XAudio2 2.0–2.9 (`OperationSet` atomic commits, 6 filter types, XAPOFX, multi-hop Submix), X3DAudio 1.0–1.7 curves/cones/ITD, WASAPI/WinMM, XACT, DirectMusic, SAPI, ASIO, AVRT, and PE↔Unix bridge codegen.
- **Integration Quality Gates:** Added WAV-tap PCM auto-verification (`expected_wav_tap`) across 11 Wine playback harnesses, `conf-multiapi-x86` (5 suites / 153 checks including live load of all 44 versioned DLLs), and `stress-concurrency-x86` (multi-threaded DS8/OpenAL/XAudio2 stress).

### Fixed
- Fixed `ntdll!swprintf` 2-argument ABI crash in `dsound.dll` (`probe-dsound-x86`) and enforced a repository-wide static + PE binary import guard banning `swprintf`/`vswprintf` across all 300 PE DLL exports/imports.
- Fixed Windows SDK ABI mask/limit mismatches caught by `gen_abi_constants.py` (`DSBCAPS_CTRLFX` `0x80→0x200`, `DSBCAPS_PRIMARY_ILLEGAL` `0x7C1A2→0x7C322`, `DSCBCAPS_CTRLFX` `0x80000000→0x200`, `DSBSIZE_MAX` `0x10000000→0x0FFFFFFF`) and `IDirectMusicPerformance8::{MIDIToMusic,MusicToMIDI}` `WORD` ABI signatures.
- Resolved P0/P1 EAX filter aliasing, AuxSlot partitioning, DirectSound deferred/notify/capture/lock-hierarchy defects, XAudio2 queue-loop/filter-starvation/UAF bugs, and MS-ADPCM UB.

### Changed
- Modularized `openal32`, `dsound`, `mmdevapi`, `xaudio2`, `xact`, `dmusic`, `sapi`, `mixer_rt`, `audio_session`, and Lean `CodegenMain`/`OracleMain` into unidirectional domain DAGs with Safe C++23 ADTs, ObjC++ hardening, centralized `DXCA_*` environment knobs, and repo-wide `clang-format` enforcement (`.git-blame-ignore-revs`).

## [0.1.2] - 2026-12-20

### Fixed
- Enforced exact `dwSize` validation across `dsound.dll` (`DSCAPS`, `DSBCAPS`, `DS3DLISTENER`, `DS3DBUFFER`, `DSEFFECTDESC`, `DSCCAPS`, `DSCBCAPS`, `DSBUFFERDESC`/`DSCBUFFERDESC`) and `dmusic.dll` (`DMUS_OBJECTDESC`), and fixed `IDirectSound::GetCaps` zeroing past `sizeof(DSCAPS)` on uninitialized caller `dwSize` (fixes `0xC0000409` stack cookie overrun in *Oblivion*'s `BSAudioManager`).
- Switched DirectSound buffer & capture tearoffs (`IDirectSoundBuffer(8)`, `IDirectSound3DBuffer`, `IDirectSound3DListener`, `IDirectSoundNotify`, `IKsPropertySet`) to Windows-parity per-interface COM reference counts with zero-underflow protection and internal snapshot pin isolation (fixes 100% CPU `while (pDS3DB->Release() != 0)` UAF spin loop in *Oblivion*'s `~BSWin32AudioBuffer`), and added monotonic virtual cursor progression & non-zero `dwBufferBytes` for playing primary buffers.
- Fixed unbounded caller-length `memset` in `mmdevapi.cpp` (`MIDM_GETDEVCAPS`/`MODM_GETDEVCAPS`) and `dxca_xapo.hpp` (`VolumeMeter` `GetParameters`), and unified `WAVEFORMATEX` header validation across `dsound.dll` and `mmdevapi.dll`.

### Added
- Proved DirectSound `dwSize`/DS7-DS8 flag, per-interface COM refcount (`stepDsoundIfaceReleaseFlat`), primary virtual cursor (`computePrimaryCursorFlat`), WinMM `GETDEVCAPS` write-bound, XAPO out-copy clamping, and shared `WAVEFORMATEX` invariants in Lean 4 (`DxcaCore.CircularCursor`, `DxcaCore.FrontendProtocols`, **236 total core-axiom theorems**), reflected 9 new `@lean-extracted` helpers into `frontend_math.generated.hpp` (**59 total**), bound `dsound.cpp`, `mmdevapi.cpp`, `dxca_xapo.hpp`, and `dmusic_com.cpp` directly to them, and added a static `audit_pe_boundary.py` guard forbidding untrusted caller lengths in `memset`/`memcpy`.
- Added `THIRD_PARTY_NOTICES.md` (Perfetto, GenMC, Ephyra, Lean 4, TLA+/TLC, LLVM/`llvm-mingw`, Wine, and clean-room / trademark disclaimers) and bundled it alongside `LICENSE` inside every packaged release tarball.

## [0.1.1] - 2026-12-20

### Added
- Wild audio benchmark harness (`experiments/launchers/`, 15 wild targets in `experiments/CATALOGUE.toml` covering OpenAL/EFX, DirectSound 7/8, XAudio2/X3DAudio, WASAPI/WinMM, DirectMusic, and XACT), `wild_conditions.py`, `sfiv_config.py`, and `cleanup_dxca_temp_prefixes.py`.
- Manifest-backed PE `.def` export ABI audit (`dxca-pe-exports-audit`, 38 `.def`/`.def.in` files, 300 exports).
- Prebaked DXHR v2 (`DXH2`) custom HRIR loader (`src/dxca/runtime/hrir_loader.hpp`).
- Dedicated hard-RT capture IOProc unit (`auhal_capture_ioproc_rt.{hpp,cpp}`) audited by `dxca-rt-symbols-audit`.

### Changed
- Expanded Lean 4 `DxcaCore` to 213 core-axiom theorems, Lean kernel-Expr C++23 reflection to 50 `@lean-extracted` functions across 5 headers, 5/5 `control_ring_table.toml` SSOT sync, and `formal/MANIFEST.toml` `bound_sources` SSOT (41 bound files, 22/22 `F-*` obligations).
- Expanded `dxca-core-lean-differential-spec` to 16 suites / 17,253 Lean oracle queries, including live `MixerRt` voice-queue replay, live byte-buffer `SharedControlRing` round-trips, and production binary-parser mutation checks (WBND, SDBK, XGSF, SMF, DXHR v1/v2).
- Bundled the full `LGPL-2.1-or-later` `LICENSE` inside every packaged release tarball (`scripts/tools/package_release.py`).

### Fixed
- Resolved P0/P1/P2 concurrency, UAF, integer-overflow, NaN-guard, and resource-lifecycle defects across the Unix runtime, CoreAudio/MIDI backends, and all 9 Windows PE frontends.
- Accepted `CLSID_XAudio2_6` (and debug) plus XAudio2 2.7 debug XAPO CLSIDs (`AudioReverbDebug`, `AudioVolumeMeterDebug`) in `xaudio2_7.dll`.
- Allowed `DSBCAPS_CTRL3D | DSBCAPS_CTRLPAN` together on DirectSound 7 instances (`DirectSoundCreate` / `CLSID_DirectSound`, e.g., 3DMark2001SE `sndmfc.dll`) while keeping DirectSound 8 strict rejection and `E_NOINTERFACE` for `IID_IDirectSound8` on DS7 objects.

## [0.1.0] - 2026-12-19

### Added
- **CoreAudio `AUHAL` Offload:** Lock-free shared-memory transport (`SharedControlRing`, `SharedPcmPool`, `SharedCursorTable`, `SharedCaptureRing`), hard-RT zero-allocation IOProc, and epoch-waterline resource reclamation.
- **Multi-Arch Packaging (60 PE DLLs + 2 Unix Providers):** `i386`, `x86_64`, `arm64ec`, and hybrid `ARM64X` (`aarch64`) PE DLLs paired with `arm64` and `x86_64` `winedxca.so`:
  - Core: `winedxca`, `avrt`, `openal32` (OpenAL 1.1 + EFX + EAX 2.0 + capture/loopback), `dsound` + `dsdmo` (DirectSound 8 + DS3D + Notify + EAX 1–5 + capture), `dxcaasio`.
  - Opt-in: `mmdevapi` (WASAPI + WinMM `waveOut` + `DLSSynth` / `CoreMIDI` In/Out), `xaudio2_0..9` / `x3daudio1_0..7` / `xapofx1_0..5` (ADPCM, xWMA, custom `IXAPO`), DirectMusic 8 (`dmusic`/`dmime`/`dmloader`/`dmsynth` + companions), XACT2/XACT3 (`xactengine2_0..3_7`), and SAPI 5.4 TTS (`sapi.dll`).
  - Out-of-process status monitor (`dxca-mon`).
- **Spatial & QoL:** Auto headphone HRTF / KEMAR HRIR (`DXCA_HRTF=auto`), Bluetooth pop guard (`DXCA_BT_POP_GUARD=1`), focus-loss ducking (`mute_on_focus_lost=1`), and optional AirPods/CoreMotion head-tracking bridge.
- **Verification Suite:** Lean 4 `DxcaCore` proofs & C++23 reflection, TLA+ safety/liveness + 9/9 tri-oracle replay, GenMC C11/RC11 memory-model harnesses, libFuzzer + ASan/UBSan codec fuzzing, offline PCM oracles, and hard-RT symbol audits.

### License
- Licensed under **LGPL-2.1-or-later** (`LICENSE`).

[Unreleased]: https://github.com/dfdgsdfg/dxca/compare/v0.2.0...HEAD
[0.2.0]: https://github.com/dfdgsdfg/dxca/compare/v0.1.2...v0.2.0
[0.1.2]: https://github.com/dfdgsdfg/dxca/compare/v0.1.1...v0.1.2
[0.1.1]: https://github.com/dfdgsdfg/dxca/compare/v0.1.0...v0.1.1
[0.1.0]: https://github.com/dfdgsdfg/dxca/releases/tag/v0.1.0
