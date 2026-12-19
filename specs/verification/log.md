---
type: "Spec Log"
title: "Verification Log"
description: "Accepted architectural decisions for formal verification and RT safety."
tags: [specs, verification, log]
---

# Verification Log

Append accepted decisions only. Newest at the bottom. See [gap](gap.md) for active gaps.

## [2026-12-17] decision | Bind property-based and cost-guided temporal hunters to real AudioSession and MixerRt execution

- Context: Previously, `dxca-control-ring-prop-spec`, `hunt_temporal.py`, and Ephyra (`tests/ephyra/`) tested only abstract C++ protocol models (`src/dxca/protocol/`) and Python simulators rather than production byte-ring, epoch-reclamation, and EFX/FDN DSP implementations. To test the real runtime paths directly, we added `AudioSession::createSteppable()` (`src/dxca/runtime/audio_session.{hpp,cpp}`), two production property suites (`tests/native/runtime/runtime_ring_prop_spec.cpp` and `tests/native/dsp/mixer_efx_prop_spec.cpp`), and the native temporal evaluator `dxca-runtime-hunt` (`tests/native/runtime/runtime_hunt_driver.cpp`) wired into `scripts/run_suites/hunt_temporal.py` and `agents/skills/workload-hunt/assets/cop-openal.json`.
- Bugs caught & fixed: On its very first run (`seed=0x4458434145465831`, `case=0`, `step=14`), `dxca-mixer-efx-prop-spec` exposed two real bugs in `src/dxca/dsp/mixer_rt.cpp`: (1) `clampFloat(v, lo, hi)` returned `NaN` because `NaN < lo` and `NaN > hi` are both `false` — letting `NaN`/`Inf` EFX/filter parameters poison `BiquadFilter::configure`, `FdnReverbState::processBlock`, `dcEst`, and `softClip(NaN)` indefinitely (`!(v >= lo)` + `std::isfinite` guards in `clampFloat`/`flushDenormal`/`softClip` fixed it); (2) `SetEfxSlot` / `renderBlock` lacked bounds clamping/checking on `slot.effectId < kMaxEfxEffects` (potentially reading out of bounds on `effects_[eid]`).
- Evidence:
  - `dxca-runtime-ring-prop-spec`: 64 valid randomized byte-ring cases (`512 B` `SharedControlRing` x 120 steps) + 32 malformed-packet recovery cases passed with `0` dropped valid packets, `0` RT allocation violations, and full `ScenarioHits::requireAll` coverage (`wrap8b=95`, `wrapNop=245`, `backpressure=836`, `sleepAbort=38`, `sleepWake=85`, `epochReclaimed=205`, `efxRenders=972`, `malformedRecovered=32`).
  - `dxca-mixer-efx-prop-spec`: 96 randomized multi-format (`MONO8/16/24/32/F32 + NaN/Inf`, `STEREO16`, `QUAD16`, `51CHN16`, `71CHN16`) x 80 steps passed with `0` RT alloc violations, `0` non-finite samples, monotonic `completedRenderEpoch`, and `ScenarioHits::requireAll` coverage (`advEfx=161`, `biquad=550`, `queueDrain=6`, `loopWrap=7631`, `doppler=163`, `rateSwitch=502`, `tailDecay=6`).
  - `hunt_temporal.py` (`--cases 256 --workload-profile agents/skills/workload-hunt/assets/cop-openal.json`): `runtime-ring-wrap` found and deterministically replayed a minimized 15-step schedule hitting `excess=24` (`ring_wraps=2`, `wrap_pad_8b=1`, `ring_stalls=2`, `wakes_actual=0` vs `wakes_eager=16`, `dropped=0`); `runtime-epoch-efx` found and replayed a minimized 15-step schedule driving `peak_retired=13`, `reclaimed=13`, `leaked=0`, `dropped=0`.
- Decision: Standardize `AudioSession::createSteppable` + `dxca-runtime-hunt` as the real-runtime PBT and cost-guided temporal hunting seam alongside the existing TLA+ model checks.
- Consequences: `R-VERIF-1.1`..`1.3` and `R-TEST-1.1`..`1.2` now directly exercise real PE/Unix byte rings, slab retirement epochs, biquads, and FDN reverb DSP on every `meson test -C build` run; Phase 2 work extends `dxca-runtime-hunt` / `MANIFEST.toml` when `dsound.dll` lands.

## [2026-12-17] decision | Qualify CoP xrSound.dll behavioral state machine via dual native and Wine PE property-based generators

- Context: Derived a clean-room behavioral generator directly from CoP's `xrSound.dll` (`31` `OpenAL32.dll` IAT imports + `DSPROPSETID_EAX20_ListenerProperties` props `2..15`) and ran it at both layers: natively on `AudioSession::createSteppable()` (`tests/native/runtime/cop_xrsound_prop_spec.cpp`) and end-to-end across PE `openal32.dll` -> `winedxca.dll` -> ARM64 `winedxca.so` under `hadron-0.4.1` (`tests/integration/cop_xrsound_pbt_x86.cpp`).
- Evidence:
  - `dxca-cop-xrsound-prop-spec` (24 randomized cases x 150 steps across 32 streaming targets x 3 `MONO16`/`STEREO16` buffers): passed with `0` RT allocation violations, `0` dropped packets, exact FIFO order preservation, `stop + AL_BUFFER=0` `AL_INITIAL` transitions, and zero leaked slabs (`starts=457`, `refills=207`, `underruns=41`, `rewinds=113`, `stopInitial=83`, `eaxSwitches=346`, `reclaimed=170`).
  - `cop_xrsound_pbt_x86.exe` under `hadron-0.4.1`: passed `OpenALDeviceList::Enumerate` (`devs=2`), `EAXTestSupport` immediate + deferred probes (`2..15`), `NaN` validation, 240 randomized ticks across 32 targets (`starts=137`, `refills=572`, `underruns=98`, `rewinds=127`, `stopInitial=121`, `eaxCommits=20`), zero-syscall polling burst, and clean `_destroy` (`bridge_unix_calls=1831`, `ring_packets_sent=5407`, `cursor_atomic_polls=1828`, `rt_underruns=0`, `epoch_reclaimed_slabs=1268`, `control_ring_stalls=0`, `control_ring_coalesced=4798`).
- Decision: Keep `dxca-cop-xrsound-prop-spec` in the default `meson test -C build` gate and `cop_xrsound_pbt_x86.exe` in the PE integration suite alongside `openal_probe_x86.exe` and `openal_efx_bench_x86.exe`.
- Consequences: Regression risk on any future `openal32.dll` / `MixerRt` / bridge refactor breaking CoP's OpenAL/EAX state transitions is caught deterministically before live game runs.

## [2026-12-18] decision | Extend TLA+, Ephyra 9-target PBT/hunter, frontend requireAll PBT, and runtime temporal hunter to all new frontends

- Context: Formal TLA+, Ephyra Rust/C++ protocol PBT, and temporal hunting previously covered only core ring/epoch/cursor protocols and OpenAL/CoP workloads, leaving `SharedCaptureRing`, `AudioHotSwitch`, WASAPI (`mmdevapi.dll`), `xaudio2_*`, `dxcaasio.dll`, `CoreMidiInput`, and `avrt.dll` without formal counterexample replay, production `requireAll` PBTs, or runtime hunters.
- Decision: Add 4 finite TLA+ specs (`WasapiEventRing`, `AsioDoubleBufferPump`, `MidiInFifo`, `XAudio2VoiceGraph` -> 23 TLC configs total), implement 6 pure-POD C++ mirrors (`src/dxca/protocol/frontend_protocol_state.{hpp,cpp}` in `dxca_protocol_rt_lib`), extend `tests/ephyra/` and `verify_tla_prop_binding.py` + `hunt_ephyra.py` from 3 to 9 targets, add `dxca-frontends-prop-spec` (`tests/native/frontends/frontends_prop_spec.cpp` across all 25 required scenarios), and add `runtime-asio-pump` and `runtime-wasapi-xaudio2` targets in `runtime_hunt_driver.cpp` + `hunt_temporal.py`.
- Consequences: All 23 TLC configs, 9/9 TLC<->C++ counterexample replays, 9 Ephyra Rust PBT binaries & `hunt_ephyra.py` targets, `dxca-frontends-prop-spec`, `dxca-rt-symbols-audit`, and `hunt_temporal.py` pass deterministically across native and `build-ephyra` trees.

## [2026-12-19] decision | Add minimal unbounded Lean 4 DxcaCore proof package and C++ differential oracle

- Context: Finite TLA+ model checks (`MaxSeq`/`MaxEpoch = 4`) leave unbounded integer wraparound, DirectSound 2-segment circular `Lock` split arithmetic, untrusted binary header/framing parsers (`DXHR`, `DTTS`, `DHTR`, XACT `WBND`), and N-node send-graph acyclicity unproved for arbitrary inputs. Full shader/DSP Lean semantics (as in `dxmt9`) would be over-engineered for audio, where offline PCM oracles and RT symbol audits cover floating-point DSP effectively.
- Bug caught & fixed while binding: Auditing `src/xact/xact_core.hpp` against `DxcaCore.WireValidate.validateWaveEntryNameSlice` exposed a 32-bit unsigned multiplication wrap in `(i + 1u) * elemNameSize <= entryNamesLen` (where `elemNameSize` is untrusted `uint32_t`). Production parsers (`audio_session.cpp`, `hrir_loader.hpp`, `macos_tts.cpp`, `head_tracker_coremotion.mm`, `xact_core.hpp`) now delegate directly to `src/dxca/protocol/wire_validate.hpp`.
- Decision: Add a compact single-package Lean 4.37.1 proof suite (`specs/verification/lean/`, `DxcaCore` across 5 modules: `ControlRing`, `CircularCursor`, `EpochLifetime`, `WireValidate`, `VoiceAndSwitch`; 63 theorems with `-DwarningAsError=true` and core-only axioms audited by `scripts/check/verify_lean_core.sh`), an executable oracle (`dxca-core-lean-oracle`), and the C++ differential test (`dxca-core-lean-differential-spec`).
- Consequences: Unbounded ring/cursor/epoch arithmetic, binary boundary validation, and XAudio2 send-graph/hot-switch invariants are formally proved and differentially cross-checked against production C++ on every `meson test -C build` run (skipping cleanly with exit `77` on hosts without `lake`).

## [2026-12-19] decision | Complete 9/9 unbounded TLA+->Lean parity, asset/codec parsers, SharedPcmPool bounds, and XAudio2QueueShadow idempotence

- Context: Three bounded TLA+ models (`WasapiEventRing`, `AsioDoubleBufferPump`, `MidiInFifo`), remaining untrusted asset/codec parsers (XACT `SDBK`/`XGSF`, DirectMusic SMF/VLQ/RIFF, XAudio2 ADPCM/xWMA), `SharedPcmPool` upload/patch bounds, and `XAudio2QueueShadow` completion watermarks remained outside Lean 4 proofs.
- Bugs caught & fixed while formalizing:
  1. `XAudio2QueueShadow::advanceCursor` (`src/xaudio2/xaudio2_math.hpp`) erased completed entries without advancing `processedBeforeQueueReset_`, causing repeated polls with an unchanged `rawBuffersProcessed` to prematurely emit `BufferEnd` for subsequent queued buffers; `reset()` also omitted zeroing `nextCumulativeByte_` and `processedBeforeQueueReset_`. Fixed and proved idempotent (`DxcaCore.PoolAndQueue.queueAdvance_idempotent`).
  2. `parseSoundBank`/`parseGlobalSettings` (`src/xact/xact_core.hpp`) used 32-bit `size_t` arithmetic on WoW64 PE (`tableOff + i * stride`), and `parseSmfEvents`/`parseRiffContent`/`scanDmsgChunks` (`src/dmusic/dmusic_core.hpp`) had 32-bit `8u + hdrLen`/`riffSize + 8u`/`chunkSize + 1u` wraps and unbounded recursive `LIST` nesting. All now delegate to 64-bit Lean-proven validators in `src/dxca/protocol/wire_validate.hpp` with a `depth < 16` cap.
- Decision: Add `DxcaCore/FrontendProtocols.lean`, `DxcaCore/AssetCodecs.lean`, and `DxcaCore/PoolAndQueue.lean` (bringing `DxcaCore` to 8 modules / 109 core-axiom theorems) and extend `dxca-core-lean-oracle` + `dxca-core-lean-differential-spec` to cross-check every new validator and live `XAudio2QueueShadow`.
- Consequences: All 9 TLA+ protocols now have unbounded Lean 4 proofs, every untrusted binary/codec parser uses verified 64-bit bounds checks, and `XAudio2QueueShadow` completion idempotence is proved and regression-tested.

## [2026-12-19] decision | Complete PE->Unix->RT Lean 4 seal (RtRings, BridgeRoundTrip, UpperStateMachines)

- Context: Remaining discrete core surfaces — `MixerRt` internal SPSC/voice queues, `RtTraceRing`, the PE packet writer <-> Unix `drainStep` round-trip, PE `SharedPcmPool` allocator, and upper state machines (`DmusTimelinePlayer`, XACT category stealing, `SapiQueueState`, `resolveAvrtPriority`, 4-tier config precedence) — were the final unproved discrete invariants before floating-point DSP / OS glue.
- Bugs caught & fixed while formalizing:
  1. `winedxca_alloc_pcm_slice` (`src/winedxca/pe/winedxca_bridge.cpp`) aligned with bitmask `& ~(align - 1u)`, which silently misaligns for non-power-of-two alignments; now delegates to Lean-proven division-based `planPcmPoolAlloc` in `src/dxca/protocol/wire_validate.hpp` (`submitPacketLocked` also delegates to `planPeControlWrite`).
  2. `DmusTimelinePlayer::advanceTo` (`src/dmusic/dmusic_core.hpp`) could loop infinitely if `midiEvents.back().timeUs == UINT64_MAX` wrapped `timeUs + 1` to `0` under infinite repeat; guarded `loopDur == 0ull` -> `finished_ = true`.
- Decision: Add `DxcaCore/RtRings.lean`, `DxcaCore/BridgeRoundTrip.lean`, and `DxcaCore/UpperStateMachines.lean` (11 modules / 139 core-axiom theorems total) and cross-check live `RtTraceRing`, `planPeControlWrite <-> stepControlRingDrain`, `planPcmPoolAlloc`, `DmusTimelinePlayer`, `SapiQueueState`, and `resolveAvrtPriority` in `dxca-core-lean-differential-spec`.
- Consequences: The entire discrete PE -> Unix -> RT IOProc pipeline is formally proved and differentially checked; Lean scope is now complete (floating-point DSP and thin COM/CoreAudio glue remain covered by offline PCM oracles, RT symbol audits, and live Wine harnesses).

## [2026-12-19] decision | Seal shared ID-space partitioning, RT peripherals, XAudio2 send DAG, and DXHR v2 magic in Lean 4 Wave 4

- Context: Auditing remaining discrete boundaries surfaced six concrete bugs/ambiguities: (1) overlapping voice/buffer IDs across `dxcaasio`/`xaudio2` and `sapi`/`mmdevapi` plus `dsound` EAX 4.0 `kEaxEffectId(63) + slotIdx` overflowing `kMaxEfxEffects(64)`; (2) missing ARM64 release/acquire fences in `HeadTracker`'s SeqLock (`head_tracker_coremotion.mm`); (3) unvalidated XAudio2 `SetOutputVoices` cycles/backward stages; and (4) `DXHR` v2 offset-4 `version | (flags << 16)` colliding with legacy v1 `[8000..192000]` `sampleRate` when `flags` is `1` or `2`.
- Decision: Centralize all frontend ID ranges in `include/dxca/id_space.h`, add `DxcaCore/{IdSpace,RtPeripherals,GraphAndHrir}.lean` (bringing `DxcaCore` to 14 modules / 180 core-axiom theorems), fix `HeadTracker`'s SeqLock fences, bind `AuhalCapture`, `CoreMidiInput`/`CoreMidiOutput`, and `VoiceCore::setSends` to verified planners/guards in `wire_validate.hpp`, and assign disjoint `"DXH2"` magic to `DXHR` v2.
- Consequences: Eliminates multi-frontend ID collisions, ARM64 SeqLock tearing, XAudio2 send cycles, and `DXHR` v1/v2 header ambiguity by construction and differential check.

## [2026-12-19] decision | Finalize DxcaCore with OpenAL queue-capacity SSOT, refcount conservation, and MixerRt PCM/resampler/HRIR index proofs

- Context: `openal32.cpp` previously allowed `kMaxSourceFifo = 256` queued buffers while `MixerRt::kMaxVoiceQueue` held `128`, silently dropping buffers 129..256 on Unix, and `MixerRt` PCM layout / resampler `wrapIdx` / `hrirHist_` index bounds were not yet formally tied to Lean.
- Decision: Unify both capacities under `DXCA_ID_MAX_VOICE_QUEUE = 128` in `include/dxca/id_space.h`, bind `MixerRt::sampleVoice` to `wire_validate.hpp::wrapResampleIndex`, and add `DxcaCore/OpenAlAndDspBounds.lean` (bringing `DxcaCore` to 15 modules / 192 core-axiom theorems) with live differential checks against `computeDecodedLayout`, `wrapResampleIndex`, and `hrirHistoryReadIdx`.
- Consequences: Completes the `dxca` Lean 4 formal verification series across all discrete control, memory-safety, and indexing boundaries.

## [2026-12-19] decision | Promote 4-tier closed-loop tri-oracle verification (`TLA+ <-> C++ <-> Lean 4 <-> Hunters`) to first-class

- Context: Auditing the end-to-end verification pyramid revealed three seams: (1) Lean 4 and TLA+ only met indirectly through C++ without replaying TLC counterexamples directly against `dxca-core-lean-oracle`; (2) `dxca-tla-binding-self-test` in `meson.build` omitted `--lib`, causing live C ABI replay to skip even when `build-ephyra/tests/ephyra/libdxca_ephyra_protocol.dylib` existed; and (3) `hunt_temporal.py`'s `ring-doorbell` and `epoch-reclaim` targets evaluated schedules only in inline Python without checking transitions against `dxca-core-lean-oracle`.
- Decision: Codify the 4-tier closed-loop pyramid in `agents/rules/{test,realtime_audio_correctness}.rules.md` and `specs/verification/{requirements,spec}.md` (`R-VERIF-4.1`–`4.2`), extend `verify_tla_prop_binding.py` with auto-discovery and simultaneous 9/9 `TLA+ <-> C++ <-> Lean 4` tri-oracle replay, rebuild `build-ephyra` in lockstep, and bind `hunt_temporal.py`'s `ring-doorbell` and `epoch-reclaim` targets to live `dxca-core-lean-oracle` step verification.
- Consequences: Every `meson test -C build` automatically closes the full formal-to-hunter loop whenever `build-ephyra` and `dxca-core-lean-oracle` are built, eliminating silent skip drift.

## [2026-12-19] decision | Align dxca formal rules and meta-spec with dxmt9 (formal*/verification rules, F-<DOMAIN>-* prefix, Tier 1 reflection, --strict CI)

- Context: Formal modeling rules previously lived inside `test.rules.md` and `realtime_audio_correctness.rules.md`, domain formal obligations were centralized in `specs/verification/requirements.md` under `R-VERIF-*`, and finite decision tables (`id_space`, 25 PCM formats, MIDI status lengths) were manually mirrored in C++ rather than reflected from Lean 4.
- Decision: Adopt `dxmt9`'s first-class rule and meta-spec separation: split `agents/rules/{formal,formal_proven,formal_temporal,verification}.rules.md` from `test.rules.md`; make `specs/verification/` strictly meta-only (`R-VERIF-5.1`–`5.6`); introduce the independent `F-<DOMAIN>-<N>.<M>` formal obligation prefix in all 13 owning domain `requirements.md` specs; keep `Lean 4 + TLA+` exclusively (`R-VERIF-5.5`) while preserving `dxca`'s live 9/9 `TLA+ <-> C++ <-> Lean 4` tri-oracle replay and Lean-checked `hunt_temporal`; and track `@formal-binding`, Tier 1 Lean->C++23 `*.generated.hpp` reflection, and `--strict` CI enforcement in `specs/verification/gap.md` for Phase 2 implementation.
- Consequences: Functional requirements (`R-*`), verification meta-policy (`R-VERIF-*`), and domain proof obligations (`F-<DOMAIN>-*`) are cleanly decoupled with `dxmt9`-grade discipline tailored to `dxca`'s audio architecture.

## [2026-12-19] decision | Implement Tier 1 Lean->C++23 reflection, @formal-binding audit, and --strict CI enforcement

- Context: `R-VERIF-5.2`, `R-VERIF-5.3`, and `R-VERIF-5.6` were tracked as planned gaps after aligning `dxca` rules and meta-specs with `dxmt9`.
- Decision: Add `DxcaCore/CodegenMain.lean` (`dxca-core-lean-codegen`) and `scripts/codegen/gen_lean_tables.sh` emitting checked-in PE-safe `src/dxca/generated/{id_space,pcm_format,midi_tables}.generated.hpp` consumed directly by `mixer_rt.cpp` and `wire_validate.hpp` (with compile-time `static_assert` parity against `include/dxca/id_space.h`), annotate all 17 model-bound headers with `@formal-binding` enforced by `scripts/check/check_formal_bindings.py` (`dxca-formal-binding-audit`, 22/22 `F-*` bound), and add `--strict` CI flags to `verify_lean_core.sh`, `verify_tla.sh`, `verify_tla_prop_binding.py`, and `gen_lean_tables.sh`.
- Consequences: Closes all remaining `specs/verification/gap.md` items; Lean 4 is now the single source of truth for finite total audio tables with zero manual C++ drift.

## [2026-12-19] decision | Promote executable formal suites to top-level formal/, tests/verification/property/, and scripts/verify/ facade

- Context: Executable Lean 4 (`DxcaCore`) and TLA+ (`23` configs) packages still resided under `specs/verification/{lean,tla}`, the Lean differential harness lived under `tests/native/verification/`, and no unified `formal/MANIFEST.toml` / `formal/prove.py` / `scripts/verify/cli.py` facade existed.
- Decision: Move Lean 4, TLA+, and `gen_lean_tables.sh` into top-level `formal/{lean,tla,generator}/` with `formal/MANIFEST.toml` (SSOT) and `formal/prove.py`; relocate `core_lean_differential_spec.cpp` to `tests/verification/property/`; add the thin `scripts/verify/cli.py` facade (`matrix`, `impact`, `prove`, `all`, `--strict`) and `.mise.toml` `verify:*` tasks; and keep `specs/verification/` strictly pure Markdown.
- Consequences: Completes full physical and operational parity with `dxmt9`'s first-class `specs/ -> formal/ -> src/ -> tests/` topology.

## [2026-12-19] decision | Consolidate Ephyra fuzzing, hunting drivers, and workload profiles into tests/verification/{fuzz,hunt,seeds}/

- Context: After moving Lean/TLA+ to `formal/` and `core_lean_differential_spec.cpp` to `tests/verification/property/`, Ephyra (`tests/ephyra/`), hunting scripts (`scripts/run_suites/hunt_*.py`), `runtime_hunt_driver.cpp` (`tests/native/runtime/`), and reviewed workload profiles (`agents/skills/workload-hunt/assets/`) remained split across four directories.
- Decision: Relocate `tests/ephyra/` -> `tests/verification/fuzz/`, `hunt_{ephyra,temporal}.py` + `runtime_hunt_driver.cpp` -> `tests/verification/hunt/`, and `cop-openal.json` + `PROVENANCE.json` -> `tests/verification/seeds/profiles/`, matching `dxmt9`'s 4-pillar `tests/verification/{property,fuzz,hunt,seeds}/` layout and removing the legacy `tests/ephyra/` directory.
- Consequences: All formal-bound verification assets live under one clear top-level `tests/verification/` umbrella, while `tests/native/` stays strictly single-domain unit/PCM/PBT tests.
