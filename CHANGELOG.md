# Changelog

All notable changes to **dxca** are documented in this file.

## [Unreleased]

## [0.3.1] - 2026-12-31

### Added
- **Standalone Per-Prefix Isolated Install (`install.sh --prefix`):** Added `--prefix <path>` standalone mode without `--wine-root`, creating an isolated `<prefix>/.dxca/{lib/wine,env.sh,dxca-wine}` `WINEDLLPATH` overlay (with automatic ad-hoc Mach-O codesigning and pre-existing `WINEDLLPATH` preservation for DXMT coexistence) and staging `drive_c/windows/{syswow64,system32}` with `.dxca_orig` backups while leaving the Wine distribution root completely untouched (`--uninstall` restores original prefix DLLs and guards `.dxca` via `.dxca-prefix-overlay`).
- **NotProton Per-Game Steam Plugin & Dedicated Packager:** Added `packaging/notproton/{dxca.conf,dxca-bridge.conf,install-notproton.sh,README.txt}`, `scripts/tools/package_notproton.py`, `package_release.py` integration, and `install.sh --notproton [--notproton-dir <dir>] [--uninstall]`:
  - Zero-collision runner variant (`variants/dxca-bridge.conf`) supplying only `winedxca.so` + Wine-builtin-stamped `winedxca.dll` (`i386`, `x86_64`, hybrid `ARM64X`), requiring zero CrossOver version pinning across both Rosetta and ARM64/FEX runners.
  - Per-game Steam Compatibility toggles (`plugins/dxca.conf`) staging unstamped native PE frontend DLLs by API group (`core`, `wasapi`, `xaudio2`, `dmusic`, `xact`, `sapi`) with `=n,b` overrides and per-game `DXCA_*` dropdown controls (`DXCA_HRTF`, `DXCA_HRTF_PROFILE`, `DXCA_RESAMPLER`, `DXCA_CAPTURE`, `DXCA_MUTE_ON_FOCUS_LOST`).
- **Packaging Tests & Documentation:** Added `test_standalone_prefix_isolated_install_wrapper_and_uninstall`, `test_notproton_conf_schema_compliance`, and `test_notproton_packager_and_installers` to `tests/native/scripts/test_packaging.py` (9/9 passing) plus updated `README.md` and `packaging/README.txt`.

### Changed
- **README Cleanup:** Removed Gcenx references from `README.md` (`5feeb2a`).

## [0.3.0] - 2026-12-27

### Added
- **CrossOver Non-Destructive `CX_ROOT` Bottle Overlay:** Added `--crossover <bottle>`, `--crossover-app <path>`, and `--overlay-root <dir>` to `packaging/install.sh` (mutually exclusive with `--wine-root`), creating a managed overlay under `~/Library/Application Support/dxca/CrossOverBottles/<bottle>-<hash>/` with dual-host `WineArch` detection, `bin -> CrossOver-Hosted Application` symlink handling, real copies of `wineloader`/`ntdll.so`/`wine`/`wine.app`, symlink write-through protection, `cxbottle.conf` backup/restore, unmarked-directory refusal, and automatic chaining onto existing `CX_ROOT` overlays (preserving `base_cx_root` across re-installs to avoid self-chaining).
- **Automatic Ad-Hoc Mach-O Codesigning:** Added `codesign_if_macho()` to `packaging/install.sh` and invoked it during `stage_file()` and CrossOver overlay `winedxca.so` staging on ARM64 macOS.
- **Standalone Wine Builtin DLL Stamping & Release Audit:** Added `scripts/tools/stamp_wine_builtin.py` (exact 32-byte `Wine builtin DLL` DOS header signature at `0x40..0x60` with strict `MZ`/`e_lfanew`/`PE\0\0` checks), enabled standalone Wine-tree-free `-Dwine_builtin_dll=true` builds across all 10 PE `meson.build` files while preserving the existing Wine-tree lane, and enabled fail-closed builtin signature auditing in `scripts/tools/package_release.py` by default (`--skip-builtin-audit` opt-out).
- **Documentation & Tests:** Added a Wine runtime compatibility table, 3-archive download guide, CrossOver bottle overlay instructions, and standalone `-Dwine_builtin_dll=true` build note to `README.md` and `packaging/README.txt`, plus 3 new test cases in `tests/native/scripts/test_packaging.py` (`test_stamp_wine_builtin_roundtrip_and_errors`, `test_crossover_overlay_install_dual_host_and_uninstall`, `test_crossover_overlay_chains_onto_existing_cx_root`).

### Fixed
- **ARM64EC / ARM64X Builtin Signature Parity:** `arm64ec-windows` (and standalone `aarch64-windows`) PE DLLs now carry the exact 32-byte `Wine builtin DLL` signature at DOS offset `0x40..0x60`, and `scripts/build/link_arm64x.py` enforces exact 32-byte signature verification.
- **Installer Ordering:** Moved `stage_file()` above the CrossOver overlay branch in `packaging/install.sh`.

## [0.2.3] - 2026-12-27

### Added
- **XAudio2 Lazy Voice & Lazy Filter Leasing:** Split voice/filter allocation in `Xa2GlobalIdPool`, deferred `voiceId_`/`filterId_` leasing out of `CreateSourceVoice` until `Start()` or playing `SubmitSourceBuffer()`, allocated EFX filter slots lazily only when non-inline filters are active, replayed queued buffers (preserving loop regions and `DXCA_VBUF_FLAG_LOOP_INFINITE`) on `attachLeasedVoiceLocked()`, and added two-pass `acquireVoiceForPlay()` using the Lean-proved `dsShouldPreferVoiceVictim` order under `LockHierarchy`.
- **XACT Voice Reclaim & Victim Eviction:** Upgraded `DxcaXactEngine::allocateVoice()` to poll/reclaim naturally completed one-shots first and then evict the lowest-priority / non-looping / oldest wave or cue via `dsShouldPreferVoiceVictim`, deferring cue-stop callbacks safely outside `cs_`.
- **OpenAL 256-Handle / 64-Voice Lazy Leasing:** Widened PE source handle space to 256 (reporting `ALC_MONO_SOURCES` and `ALC_STEREO_SOURCES` as `256`), deferred unix voice creation until `alSourcePlay()`, guarded all `VOICE_*` and cursor-slot calls with `unixVoiceId`, released leases on `Stop`/`Rewind`/`Delete`/`Close`, and added two-pass reclaim/eviction via `dsShouldPreferVoiceVictim`.
- **Regression & Unit Tests:** Added TDD voice/filter exhaustion checks to `xaudio2_scene_harness_x86` (128 created voices, 17th voice filter round-trip, 70 concurrent `Start()`), `xact_harness_x86` (32 concurrent `Play()` burst + post-burst reclaim), and `openal_ext_harness_x86` (`alGenSources(128)` + 70 concurrent `alSourcePlayv()`), plus `XAudio2QueueShadow` replay unit tests in `xaudio2_core_spec.cpp`.
- **Documentation:** Added `Credits & Acknowledgments` and `Agentic coding` sections to `README.md`.

### Fixed
- **XAudio2:** Fixed `XAUDIO2_E_INVALID_CALL` on the 65th `CreateSourceVoice` and silent EFX filter-slot starvation after 16 non-filter voices.
- **XACT:** Fixed `E_FAIL` on the 29th concurrent `Play()` when finished one-shots had not been explicitly stopped.
- **OpenAL:** Fixed `AL_OUT_OF_MEMORY` on `alGenSources(>64)`.

## [0.2.2] - 2026-12-26

### Added
- **DirectSound Lazy Voice Leasing & Formal Victim-Selection Proof:** Added `dsShouldPreferVoiceVictim` with 6 core-axiom theorems in `DxcaCore.FrontendGuards` (raising `DxcaCore` to **744** audited theorems, 100% public coverage, zero `sorryAx`, and **436** `@lean-extracted` helpers), regenerated `frontend_math.generated.hpp`, and added unit tests (`dsound_core_spec.cpp`) plus the `lazy_voice_leasing` Wine conformance suite (144 buffers, 70 concurrent `Play()` calls with eviction, and `Stop`/`SetCurrentPosition`/re-`Play` cursor resume).
- **Single-DLL XACT Staging:** Added support for staging an individual XACT engine DLL instead of the full family (`a9dcba4`).

### Fixed
- **DirectSound `DSERR_OUTOFMEMORY` Beyond 64 Buffers:** Deferred unix voice allocation out of `CreateSoundBuffer`/`DuplicateSoundBuffer` (`voiceId_ = 0`) until `Play()`, reclaiming naturally stopped one-shots or evicting the lowest-priority / non-looping / oldest-serial victim via `dsShouldPreferVoiceVictim` under `LockHierarchy.tla` while preserving `trackedPlayByte_` on release (fixes *Tony Hawk's Pro Skater 2* demo `soundlib.cpp:1611` when loading `skate2.vab` + `mar.vab`). Also guarded `VOICE_SEEK` with `voiceId_ != 0`, re-checked `voiceId_` under `cs_` in `pushVoiceParams()`, and routed `GetStatus()` through `readCursorAndStateLocked()`.
- **Prefix Staging Rollback & Backup Preservation:** Preserved original Wine DLLs across repeated prefix staging and rollback (`b068d5c`).
- **`audioprobe` PE Export Directory Parsing:** Read named exports from the 40-byte PE export directory accurately (`c01e20d`).

## [0.2.1] - 2026-12-22

### Added
- **Compile-Time Concurrency & Hard-RT Safety Gates:** Enabled Clang Thread Safety Analysis (`-Wthread-safety` + `-Wthread-safety-beta`) across all C++/ObjC++ targets (`DXCA_GUARDED_BY`, `DXCA_REQUIRES`, `DXCA_EXCLUDES`, `DXCA_ACQUIRED_BEFORE`) and transitive `[[clang::nonblocking]]` (`-Wfunction-effects`) across the output (`dxcaAudioHalRenderCallback`, `AudioSession::rtRenderTrampoline`, `MixerRt`) and capture (`dxcaAudioHalInputCallback`) hard-RT IOProc paths, backed by negative compile-time tests (`dxca-static-safety-gates-spec`) and strict closed-world RT symbol allowlisting (`audit_rt_symbols.py`).
- **Unified Runtime Lock Hierarchy & First-Class ASan+UBSan Gate:** Unified `std::mutex`, `std::shared_mutex`, and Win32 `CRITICAL_SECTION` under `ScopedHierarchicalLock` (`LockHierarchy` runtime rank audit), added a first-class ASan+UBSan native test + temporal-hunt gate (`scripts/verify/cli.py sanitizer` / `--asan` in `build-asan/`), and added libc++ hardening (`_LIBCPP_HARDENING_MODE_EXTENSIVE`).
- **Lean 4 Environment Axiom Audit & Deferred-Batch TLA+ Guard:** Added `DxcaCore/EnvAudit.lean` walking the compiled Lean `Environment` with `Lean.collectAxioms` across all **7,003** `DxcaCore.*` declarations (738 public theorems, 100% coverage, core-only axioms, zero `sorryAx`, zero regex bypass), extended `AudioEpochLifetime.tla` to model deferred batch retirement (`batchOpen`/`retiredInBatch`), and hardened `verify_tla.sh`, `verify_tla_prop_binding.py`, and `cli.py` (fail-closed `meson introspect`, exact drop-newest capture replay, mandatory `INVARIANT`/`PROPERTY` cfg checks).

### Fixed
- **Four-Pass Adversarial Hardening (Neon + Opus Rounds 1–3, Zero P0 Remaining):**
  - **Core Runtime & CoreAudio:** Fixed `SharedPcmPool` wrap race (`wrapInProgress` + bounded timeout), `pollReconfigure` dispatch during RT command waits, `FreeLibrary` focus-watcher pin, Mach thread QoS non-RT policy (`THREAD_STANDARD_POLICY` `EPERM`), WASAPI loopback resampling + chunked ring pushes, head-tracker socket ownership/per-PID fallback, underrun accounting in `rtRenderSessionStep`, and deferred `BATCH_BEGIN`→`BUFFER_DELETE` `cmdSeq` slab reclamation (verified under ASan).
  - **XAudio2, WASAPI, DirectSound & OpenAL:** Extended `DxcaCmdVoiceBufferPayload` (24B, ABI-synced with Lean `WireValidate`) with per-entry loop regions and `DXCA_VBUF_FLAG_LOOP_INFINITE`; guarded recycled XAudio2 voice cursors with `createSeqId_`; fixed `SamplesPlayed` after `Stop+Flush+Submit`, EOS callback draining, final `IXAudio2::Release` watcher/voice shutdown, submix `SetOutputMatrix` self-deadlock, `SetEffectChain` XAPO retention, and XAPO/engine lock ordering; fixed polling WASAPI stale-buffer replay and doubled exclusive render rings; fixed OpenAL stopped-queue replay, deferred seek preservation, EFX live-binding isolation, and stereo spatialization; fixed DirectSound notify worker self-join, distance attenuation, and `midiInClose` callback UAF.
  - **XACT3, DirectMusic, SAPI, ASIO & AVRT:** Accepted genuine XACT3 tool-version 42 `XGSF` files with 5-byte RPC headers and 1/100 dB volume scaling; added real `SDBK` complex sound (clips/events) and variation-table cue parsing with weighted selection; fixed DirectMusic `GetFormat` 18-byte `WAVEFORMATEX` write, concurrent `PlaySegment` sequencer orphan, `Stop()` hang, `PackUnstructured` overflow, and infinite-repeat duration overflow; fixed SAPI final `Release` double-delete and callback replacement UAF; fixed ASIO bufferSwitch self-join and panel-resize OOB; fixed out-of-order `AvRevertMmThreadCharacteristics` baseline priority restoration.
  - **Installer & Release Tooling:** Embedded `DXCA_BINARY_V1` across all 60 PE DLLs so `is_dxca_binary` recognizes every dxca binary; fixed legacy `"staged"` marker upgrades after in-place Wine upgrades, interrupted-install backup rotation, dual-arch `winedxca.so` staging, prefix pre-flight validation, zero-PE-dir guard, `package_release.py` `--out` safety + required-DLL checks, and `link_arm64x.py` mandatory `llvm-readobj` verification.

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

[Unreleased]: https://github.com/dfdgsdfg/dxca/compare/v0.3.1...HEAD
[0.3.1]: https://github.com/dfdgsdfg/dxca/compare/v0.3.0...v0.3.1
[0.3.0]: https://github.com/dfdgsdfg/dxca/compare/v0.2.3...v0.3.0
[0.2.3]: https://github.com/dfdgsdfg/dxca/compare/v0.2.2...v0.2.3
[0.2.2]: https://github.com/dfdgsdfg/dxca/compare/v0.2.1...v0.2.2
[0.2.1]: https://github.com/dfdgsdfg/dxca/compare/v0.2.0...v0.2.1
[0.2.0]: https://github.com/dfdgsdfg/dxca/compare/v0.1.2...v0.2.0
[0.1.2]: https://github.com/dfdgsdfg/dxca/compare/v0.1.1...v0.1.2
[0.1.1]: https://github.com/dfdgsdfg/dxca/compare/v0.1.0...v0.1.1
[0.1.0]: https://github.com/dfdgsdfg/dxca/releases/tag/v0.1.0
