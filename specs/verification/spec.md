---
type: "Spec"
title: "Verification Specification"
description: "Planned TLA+ model matrix, model-code binding discipline, and hard-RT IOProc static/runtime verification."
tags: [specs, verification, spec]
---

# Verification Specification

## Overview

Real-time audio bugs (use-after-free on retired PCM slabs, lost doorbell wakes, cursor tearing, or mutex stalls inside `AUHAL`) are difficult to catch by listening tests alone. `dxca` models its lock-free concurrency protocols in TLA+ and enforces RT-safety in builds. See [requirements](requirements.md), [log](log.md), and [gap](gap.md).

## Active TLA+ Model Matrix (`9 safety + 3 progress + 11 counterexamples`)

| Model | Protocol Verified | Key Invariants / Liveness |
|---|---|---|
| `SharedControlRing.tla` | Ring + `ControlRingTransitionTable.tla` doorbell wake | `NoLostWakeup`, `NoSlotOverwrite`, `HeadTailBounded`, `EventuallyDrained` |
| `AudioCircularCursor.tla` | `dsound` circular `Lock`/`Unlock` + IOProc cursor advance | `PlayCursorMonotonicModN`, `NoReadWhileWriteOverlap` |
| `AudioEpochLifetime.tla` | Control-thread retirement vs IOProc `completedRenderEpoch` | `NoUseAfterFree`, `EventuallyReclaimed` |
| `SharedCaptureRing.tla` | Lock-free input ring drop-oldest overrun handling | `ReaderNotAheadOfWriter`, `NoCaptureRingOverflow` |
| `AudioHotSwitch.tla` | CoreAudio device switch barrier & rate handoff | `NoStaleRateMix` |
| `WasapiEventRing.tla` | WASAPI event-driven buffer padding, rewind, and wake signaling | `PaddingBounded`, `EventuallyDrained` |
| `AsioDoubleBufferPump.tla` | ASIO double-buffer host callback lifecycle & dispose barrier | `NoUseDuringDispose`, `NoBufferSwitchRace` |
| `MidiInFifo.tla` | Bounded CoreMIDI In 1024-event FIFO, SysEx state, & drop-oldest guard | `QueueBounded` |
| `XAudio2VoiceGraph.tla` | Source->Submix voice routing, buffer queue depth, & teardown order | `NoDanglingSendTarget`, `QueueDepthBounded` |

## Hard-RT Enforcement Pipeline

1. **Static Symbol Audit:** Inspect object/Mach-O symbol tables and callgraphs rooted at the `AUHAL` IOProc symbol (`dxcaAudioHalRenderCallback`) to reject `malloc`/`free`/`pthread_mutex_lock`/`objc_msgSend`.
2. **Runtime Alloc Guard (`dxca_rt_alloc_guard`):** Sets a thread-local RT-active flag around `renderBlock()` in debug unit tests and `AUHAL` debug builds to catch accidental allocations immediately.

## Unbounded Lean 4 Core Proof Matrix (`specs/verification/lean/`, 139 theorems across 11 modules)

| Module | Production Binding | Key Proven Theorems |
|---|---|---|
| `DxcaCore/ControlRing.lean` | `ControlRingModel`, `AudioSession::drainControlRing`, `stepControlRingDrain` | `inv_headTailBounded`, `inv_noLostWakeup`, `drainStep_bounded`, `drainStep_strict_progress`, `drainStep_dispatch_in_bounds` |
| `DxcaCore/CircularCursor.lean` | `computeCircularLockSlices`, `circularOffsetCrossed`, `CircularCursorModel` | `lockSlices_sum`, `lockSlices_in_bounds`, `lockSlices_disjoint`, `crossed_step_one_iff`, `beginLockWrite_inv` |
| `DxcaCore/EpochLifetime.lean` | `EpochLifetimeModel`, `CaptureRingModel` | `inv_noUseAfterFree`, `finishRender_completed_monotone`, `produceChunk_overrun_exact`, `consumeChunk_inv` |
| `DxcaCore/WireValidate.lean` | `wire_validate.hpp`, `hrir_loader.hpp`, `macos_tts.cpp`, `head_tracker_coremotion.mm`, `xact_core.hpp` | `dxhrV1_accept_in_bounds`, `dxhrV2_accept_in_bounds`, `dtts_accept_bounded`, `dhtr_accept_valid_len`, `wbnd_accept_segments_in_bounds`, `wbnd_entry_name_slice_in_bounds` |
| `DxcaCore/VoiceAndSwitch.lean` | `XAudio2GraphModel`, `sendEdgeAllowed`, `HotSwitchModel` | `xa2DestroySubmix_inv`, `stage_monotone_acyclic`, `destroyVoice_preserves_noDangling`, `hsCompleteSwitchBarrier_inv` |
| `DxcaCore/FrontendProtocols.lean` | `WasapiEventRingModel`, `wasapi_math.hpp`, `AsioPumpModel`, `asio_core.hpp`, `MidiInFifoModel` | `wasapiWrite_inv`, `wasapiPadding_bounded`, `split64_roundtrip`, `clampBufferFrames_bounds`, `asioDisposeBuffers_inv`, `midiIngestShort_inv` |
| `DxcaCore/AssetCodecs.lean` | `xact_core.hpp` (`SDBK`/`XGSF`/packed fmt), `dmusic_core.hpp` (SMF/VLQ/RIFF), `xaudio2_math.hpp`, `xwma_decoder.hpp` | `tableEntrySlice_in_bounds`, `decodePackedWaveFormat_nonzero`, `smfHeader_in_bounds`, `riffStep_strict_progress`, `vlqAccum_bounded_28bit`, `msAdpcm_config_safe`, `imaAdpcm_config_safe`, `xwmaFormat_safe` |
| `DxcaCore/PoolAndQueue.lean` | `audio_session.cpp` (`SharedPcmPool`), `XAudio2QueueShadow` (`xaudio2_math.hpp`) | `pcmPoolSlice_wow64_safe`, `pcmBufferPatch_in_bounds`, `queueAdvance_inv`, `queueAdvance_idempotent`, `queueFlush_inv` |
| `DxcaCore/RtRings.lean` | `MixerRt` (`cmdRing_`, `tapRing_`, `VoiceSlot::queue`), `RtTraceRing` | `cmdRingPush_pop_roundtrip`, `spscTryPush_inv`, `spscTryPop_inv`, `vqEnqueue_inv`, `vqConsumeHead_inv` |
| `DxcaCore/BridgeRoundTrip.lean` | `winedxca_bridge.cpp` (`submitPacketLocked`, `winedxca_alloc_pcm_slice`) <-> `AudioSession::drainControlRing` | `peWrite_drainStep_direct_roundtrip`, `peWrite_drainStep_wrapPad_roundtrip`, `peWrite_drainStep_wrapNop_roundtrip`, `pcmAlloc_in_bounds`, `pcmAlloc_wrap_flushes` |
| `DxcaCore/UpperStateMachines.lean` | `DmusTimelinePlayer`, `acquireCategorySlot`, `SapiQueueState`, `resolveAvrtPriority`, `resolveRuntimeConfig` | `dmusStepLoop_terminates_or_decreases`, `findMinKey_le_all`, `acquireCategoryCount_bounded`, `sapiPurgeAll_idles_and_bumps_gen`, `avrt_nonAudio_never_realtime`, `config_env_always_wins` |
| `DxcaCore/IdSpace.lean` | `include/dxca/id_space.h` across all 6 PE frontends (`openal32`, `dsound`, `xaudio2`, `mmdevapi`, `sapi`, `dxcaasio`) | `voices_pairwise_disjoint`, `buffers_pairwise_disjoint`, `effects_pairwise_disjoint`, `filters_pairwise_disjoint`, `dsound_eax45_slots_in_bounds` |
| `DxcaCore/RtPeripherals.lean` | `HeadTracker` SeqLock, `AuhalCapture::pushCapturedPcm`, `CoreMidiOutput::encodeShortMsgBytes`, `CoreMidiInput` SysEx | `seqReader_tear_free`, `seqReader_rejects_odd`, `capturePush_in_bounds`, `encodeMidiShortMsgLen_range`, `midiSysEx_accum_bounded`, `midiSysEx_realtime_preserves_state` |
| `DxcaCore/GraphAndHrir.lean` | `VoiceCore::setSends` XAudio2 DAG (`xaudio2_engine.hpp`), `DXHR` v2 (`"DXH2"`) header & bilinear HRIR LUT | `xaudio2_send_graph_acyclic`, `xaudio2_master_outdegree_zero`, `dxhrV1_v2_magic_disjoint`, `dxhrV2Spec_entry_in_bounds`, `hrirBilinear_corners_in_bounds` |
| `DxcaCore/OpenAlAndDspBounds.lean` | `openal32.cpp` queue/`attachedCount`, `MixerRt::computeDecodedLayout` / `wrapResampleIndex` / `hrirHist_` | `oalQueueBuffers_inv`, `oalDeleteBuffer_requires_detached`, `pcmLayout_bounds_and_no_overflow`, `wrapResampleIndex_in_bounds`, `hrirHistory_no_underflow` |

## First-Class Tri-Oracle Closed-Loop Architecture (`R-VERIF-4.1`–`4.2`)

```mermaid
flowchart LR
    Lean["Tier 1: Lean 4 DxcaCore (15 modules / 192 thm)"]
    Oracle["dxca-core-lean-oracle"]
    Cpp["Production C++ Models & Helpers (src/dxca/protocol/, wire_validate.hpp, id_space.h)"]
    TLA["Tier 2: TLA+ 9 Models / 23 Configs (Safety + Progress + Counterexamples)"]
    Tri["Tier 3: verify_tla_prop_binding.py (9/9 Tri-Oracle Replay)"]
    Hunt["Tier 4: Ephyra PBT / hunt_ephyra.py / hunt_temporal.py + dxca-runtime-hunt"]

    Lean --> Oracle
    Oracle <-->|"dxca-core-lean-differential-spec"| Cpp
    Cpp <-->|"gen_tla_transition_table.py + libdxca_ephyra_protocol"| TLA
    TLA -->|"9 TLC Counterexamples"| Tri
    Oracle -->|"Safe Invariant Check"| Tri
    Cpp -->|"Safe PASS vs Mutant FAIL"| Tri
    Cpp --> Hunt
    Oracle -->|"ring-doorbell / epoch-reclaim Step Check"| Hunt
```

## Verification

| Requirement | Verification Target |
|---|---|
| `R-VERIF-1.1`–`1.3` | `verify_tla.sh` (23 configs), `gen_tla_transition_table.py --check`, `verify_tla_prop_binding.py` (9/9 models), `check_ephyra_manifest.py` (9 targets), `hunt_ephyra.py`, `hunt_temporal.py`, `dxca-frontends-prop-spec` |
| `R-VERIF-2.1`–`2.2` | `dxca-rt-symbols-audit` (`--require-symbol _dxcaAudioHalRenderCallback`) + debug `dxca_rt_alloc_guard` tests |
| `R-VERIF-3.1`–`3.3` | `dxca-verify-lean-core` (`scripts/check/verify_lean_core.sh`, 192 audited theorems, zero `sorryAx`) + `dxca-core-lean-differential-spec` |
| `R-VERIF-4.1`–`4.2` | `dxca-tla-binding-self-test` (live 9/9 `TLA+ <-> C++ <-> Lean 4` tri-oracle replay with auto-discovered `libdxca_ephyra_protocol.dylib` + `dxca-core-lean-oracle`), `dxca-test-hunt-temporal` (Lean-checked `ring-doorbell`/`epoch-reclaim` + 4 live C++ `runtime-*` targets), `dxca-test-hunt-ephyra` (9/9 Ephyra campaign + replay) |
