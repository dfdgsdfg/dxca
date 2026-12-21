import DxcaCore

-- Area 1a: SharedControlRing & Byte-Ring Framing
#print axioms DxcaCore.ControlRing.init_inv
#print axioms DxcaCore.ControlRing.inv_headTailBounded
#print axioms DxcaCore.ControlRing.inv_noLostWakeup
#print axioms DxcaCore.ControlRing.prodWrite_inv
#print axioms DxcaCore.ControlRing.prodCheckDoorbell_inv
#print axioms DxcaCore.ControlRing.consConsume_inv
#print axioms DxcaCore.ControlRing.consTrySleep_inv
#print axioms DxcaCore.ControlRing.consSetSleep_inv
#print axioms DxcaCore.ControlRing.consRecheck_inv
#print axioms DxcaCore.ControlRing.consWake_inv
#print axioms DxcaCore.ControlRing.drainStep_bounded
#print axioms DxcaCore.ControlRing.drainStep_strict_progress
#print axioms DxcaCore.ControlRing.drainStep_dispatch_in_bounds

-- Area 1b: DirectSound Circular Buffer Slices, Notify Crossing & Cursor Safety
#print axioms DxcaCore.CircularCursor.lockSlices_sum
#print axioms DxcaCore.CircularCursor.lockSlices_in_bounds
#print axioms DxcaCore.CircularCursor.lockSlices_disjoint
#print axioms DxcaCore.CircularCursor.lockSlices_rejects_zero_buf
#print axioms DxcaCore.CircularCursor.crossed_same_pos_false
#print axioms DxcaCore.CircularCursor.crossed_oob_target_false
#print axioms DxcaCore.CircularCursor.crossed_step_one_iff
#print axioms DxcaCore.CircularCursor.init_inv
#print axioms DxcaCore.CircularCursor.inv_noReadWhileWriteOverlap
#print axioms DxcaCore.CircularCursor.advancePlay_inv
#print axioms DxcaCore.CircularCursor.beginLockWrite_inv
#print axioms DxcaCore.CircularCursor.endLockWrite_inv
#print axioms DxcaCore.CircularCursor.boundedDsStructWriteBytes_le_expected
#print axioms DxcaCore.CircularCursor.boundedDsStructWriteBytes_rejects_oversize
#print axioms DxcaCore.CircularCursor.boundedDsStructWriteBytes_rejects_undersize
#print axioms DxcaCore.CircularCursor.boundedDsStructWriteBytes_exact_iff
#print axioms DxcaCore.CircularCursor.validateDsVersionedStructSize_rejects_other
#print axioms DxcaCore.CircularCursor.validateDsSecondaryFlags_ds7_allows_all
#print axioms DxcaCore.CircularCursor.validateDsSecondaryFlags_ds8_rejects_ctrl3d_ctrlpan

-- Area 1c: Epoch Lifetime & SharedCaptureRing
#print axioms DxcaCore.EpochLifetime.init_inv
#print axioms DxcaCore.EpochLifetime.inv_noUseAfterFree
#print axioms DxcaCore.EpochLifetime.startRender_inv
#print axioms DxcaCore.EpochLifetime.finishRender_inv
#print axioms DxcaCore.EpochLifetime.finishRender_completed_monotone
#print axioms DxcaCore.EpochLifetime.retireSlab_inv
#print axioms DxcaCore.EpochLifetime.reclaimSlab_inv
#print axioms DxcaCore.EpochLifetime.captureInit_inv
#print axioms DxcaCore.EpochLifetime.produceChunk_inv
#print axioms DxcaCore.EpochLifetime.produceChunk_overrun_exact
#print axioms DxcaCore.EpochLifetime.consumeChunk_inv

-- Area 2: Cross-Boundary Binary Validators (DXHR, DTTS, DHTR, XACT WBND)
#print axioms DxcaCore.WireValidate.dxhrV1_accept_in_bounds
#print axioms DxcaCore.WireValidate.dxhrV1_reject_truncated
#print axioms DxcaCore.WireValidate.dxhrV2_accept_in_bounds
#print axioms DxcaCore.WireValidate.dtts_accept_bounded
#print axioms DxcaCore.WireValidate.dtts_reject_oversize
#print axioms DxcaCore.WireValidate.dhtr_reject_short
#print axioms DxcaCore.WireValidate.dhtr_accept_valid_len
#print axioms DxcaCore.WireValidate.wbnd_accept_segments_in_bounds
#print axioms DxcaCore.WireValidate.wbnd_entry_slice_in_bounds
#print axioms DxcaCore.WireValidate.wbnd_entry_name_slice_in_bounds

-- Area 3: XAudio2 Voice Graph, Send-Graph DAG & AudioHotSwitch
#print axioms DxcaCore.VoiceAndSwitch.xa2Init_inv
#print axioms DxcaCore.VoiceAndSwitch.xa2SubmitBuffer_inv
#print axioms DxcaCore.VoiceAndSwitch.xa2FlushBuffers_inv
#print axioms DxcaCore.VoiceAndSwitch.xa2RouteToSubmix_inv
#print axioms DxcaCore.VoiceAndSwitch.xa2RouteToMaster_inv
#print axioms DxcaCore.VoiceAndSwitch.xa2ProcessTick_inv
#print axioms DxcaCore.VoiceAndSwitch.xa2DestroySubmix_inv
#print axioms DxcaCore.VoiceAndSwitch.xa2DestroySource_inv
#print axioms DxcaCore.VoiceAndSwitch.stage_monotone_path_increases
#print axioms DxcaCore.VoiceAndSwitch.stage_monotone_acyclic
#print axioms DxcaCore.VoiceAndSwitch.destroyVoice_preserves_noDangling
#print axioms DxcaCore.VoiceAndSwitch.hsInit_inv
#print axioms DxcaCore.VoiceAndSwitch.hsEnterCallback_inv
#print axioms DxcaCore.VoiceAndSwitch.hsExitCallback_inv
#print axioms DxcaCore.VoiceAndSwitch.hsRequestSwitch_inv
#print axioms DxcaCore.VoiceAndSwitch.hsPauseForSwitch_inv
#print axioms DxcaCore.VoiceAndSwitch.hsCompleteSwitchBarrier_inv

-- Area 4 (Candidate 1): Remaining Unbounded Frontend Protocols (WASAPI, ASIO, MidiInFifo)
#print axioms DxcaCore.FrontendProtocols.wasapiPadding_bounded
#print axioms DxcaCore.FrontendProtocols.wasapiPadding_zero_when_le
#print axioms DxcaCore.FrontendProtocols.hnsToFrames_bounded
#print axioms DxcaCore.FrontendProtocols.framesToHns_bounded
#print axioms DxcaCore.FrontendProtocols.wasapiInit_inv
#print axioms DxcaCore.FrontendProtocols.wasapiStart_inv
#print axioms DxcaCore.FrontendProtocols.wasapiStop_inv
#print axioms DxcaCore.FrontendProtocols.wasapiRewind_inv
#print axioms DxcaCore.FrontendProtocols.wasapiWrite_inv
#print axioms DxcaCore.FrontendProtocols.wasapiAdvancePlay_inv
#print axioms DxcaCore.FrontendProtocols.wasapiConsumeEvent_inv
#print axioms DxcaCore.FrontendProtocols.split64_roundtrip
#print axioms DxcaCore.FrontendProtocols.clampBufferFrames_bounds
#print axioms DxcaCore.FrontendProtocols.asioInit_inv
#print axioms DxcaCore.FrontendProtocols.asioCreateBuffers_inv
#print axioms DxcaCore.FrontendProtocols.asioStartPump_inv
#print axioms DxcaCore.FrontendProtocols.asioBeginSwitch_inv
#print axioms DxcaCore.FrontendProtocols.asioEndSwitch_inv
#print axioms DxcaCore.FrontendProtocols.asioStopPump_inv
#print axioms DxcaCore.FrontendProtocols.asioDisposeBuffers_inv
#print axioms DxcaCore.FrontendProtocols.asioFinishDispose_inv
#print axioms DxcaCore.FrontendProtocols.midiInit_inv
#print axioms DxcaCore.FrontendProtocols.midiReset_inv
#print axioms DxcaCore.FrontendProtocols.midiIngestShort_inv
#print axioms DxcaCore.FrontendProtocols.midiSysExEnd_inv
#print axioms DxcaCore.FrontendProtocols.midiPoll_inv
#print axioms DxcaCore.FrontendProtocols.boundedOutCopyBytes_le_caller
#print axioms DxcaCore.FrontendProtocols.boundedOutCopyBytes_le_struct
#print axioms DxcaCore.FrontendProtocols.winmmCapsWrite_le_caller
#print axioms DxcaCore.FrontendProtocols.winmmCapsWrite_le_max
#print axioms DxcaCore.FrontendProtocols.winmmCapsWrite_rejects_short
#print axioms DxcaCore.FrontendProtocols.validateWaveFormatEx_align_exact
#print axioms DxcaCore.FrontendProtocols.validateWaveFormatEx_avg_exact
#print axioms DxcaCore.FrontendProtocols.validateWaveFormatEx_extensible_cbSize

-- Area 5 (Candidate 2): Untrusted Asset Parsers & Codec Framing (XACT SDBK/XGSF, DMusic, ADPCM/xWMA)
#print axioms DxcaCore.AssetCodecs.tableEntrySlice_in_bounds
#print axioms DxcaCore.AssetCodecs.sdbk_accept_bounds
#print axioms DxcaCore.AssetCodecs.xgsf_accept_bounds
#print axioms DxcaCore.AssetCodecs.decodePackedWaveFormat_nonzero
#print axioms DxcaCore.AssetCodecs.smfHeader_in_bounds
#print axioms DxcaCore.AssetCodecs.riffStep_body_in_bounds
#print axioms DxcaCore.AssetCodecs.riffStep_strict_progress
#print axioms DxcaCore.AssetCodecs.vlqAccum_bounded_28bit
#print axioms DxcaCore.AssetCodecs.msAdpcm_config_safe
#print axioms DxcaCore.AssetCodecs.imaAdpcm_config_safe
#print axioms DxcaCore.AssetCodecs.xwmaFormat_safe

-- Area 6 (Candidate 3): SharedPcmPool WoW64 Bounds & XAudio2 Queue Watermark Idempotence
#print axioms DxcaCore.PoolAndQueue.pcmPoolSlice_in_bounds
#print axioms DxcaCore.PoolAndQueue.pcmPoolSlice_wow64_safe
#print axioms DxcaCore.PoolAndQueue.pcmBufferPatch_in_bounds
#print axioms DxcaCore.PoolAndQueue.queueInit_inv
#print axioms DxcaCore.PoolAndQueue.queueEnqueue_inv
#print axioms DxcaCore.PoolAndQueue.queueAdvance_inv
#print axioms DxcaCore.PoolAndQueue.queueAdvance_idempotent
#print axioms DxcaCore.PoolAndQueue.queueFlush_inv
#print axioms DxcaCore.PoolAndQueue.queueSyncWatermark_inv

-- Area 7: MixerRt Internal SPSC Rings, Per-Voice Circular Queue & RtTraceRing
#print axioms DxcaCore.RtRings.cmdRingInit_inv
#print axioms DxcaCore.RtRings.cmdRingUsed_lt_cap
#print axioms DxcaCore.RtRings.cmdRingPush_inv
#print axioms DxcaCore.RtRings.cmdRingPop_inv
#print axioms DxcaCore.RtRings.cmdRingPush_pop_roundtrip
#print axioms DxcaCore.RtRings.spscInit_inv
#print axioms DxcaCore.RtRings.spscTryPush_inv
#print axioms DxcaCore.RtRings.spscTryPop_inv
#print axioms DxcaCore.RtRings.spscTryPush_slot_in_bounds
#print axioms DxcaCore.RtRings.vqInit_inv
#print axioms DxcaCore.RtRings.vqEnqueue_inv
#print axioms DxcaCore.RtRings.vqConsumeHead_inv
#print axioms DxcaCore.RtRings.vqResetStatic_inv

-- Area 8: PE Control-Ring Writer <-> Unix drainStep Round-Trip & SharedPcmPool Allocator
#print axioms DxcaCore.BridgeRoundTrip.peWrite_preserves_ring_bound
#print axioms DxcaCore.BridgeRoundTrip.peWrite_drainStep_direct_roundtrip
#print axioms DxcaCore.BridgeRoundTrip.peWrite_drainStep_wrapPad_roundtrip
#print axioms DxcaCore.BridgeRoundTrip.peWrite_drainStep_wrapNop_roundtrip
#print axioms DxcaCore.BridgeRoundTrip.pcmAlloc_in_bounds
#print axioms DxcaCore.BridgeRoundTrip.pcmAlloc_wrap_flushes

-- Area 9: Upper Discrete State Machines (DMusic Timeline, XACT Stealing, SAPI, AVRT, Config)
#print axioms DxcaCore.UpperStateMachines.dmusStepLoop_terminates_or_decreases
#print axioms DxcaCore.UpperStateMachines.dmusStepLoop_finite_repeat_bounded
#print axioms DxcaCore.UpperStateMachines.findMinKey_le_all
#print axioms DxcaCore.UpperStateMachines.acquireCategoryCount_bounded
#print axioms DxcaCore.UpperStateMachines.sapiEnqueue_stream_monotone
#print axioms DxcaCore.UpperStateMachines.sapiPurgeAll_idles_and_bumps_gen
#print axioms DxcaCore.UpperStateMachines.avrt_reject_oob
#print axioms DxcaCore.UpperStateMachines.avrt_nonAudio_never_realtime
#print axioms DxcaCore.UpperStateMachines.config_env_always_wins
#print axioms DxcaCore.UpperStateMachines.config_app_beats_global
#print axioms DxcaCore.UpperStateMachines.config_global_beats_default

-- Area 10: Multi-Frontend Shared MixerRt Resource ID Partitioning
#print axioms DxcaCore.IdSpace.disjoint_no_overlap
#print axioms DxcaCore.IdSpace.withinCap_bounds
#print axioms DxcaCore.IdSpace.voices_within_cap
#print axioms DxcaCore.IdSpace.voices_pairwise_disjoint
#print axioms DxcaCore.IdSpace.voices_exact_partition
#print axioms DxcaCore.IdSpace.buffers_within_cap
#print axioms DxcaCore.IdSpace.buffers_pairwise_disjoint
#print axioms DxcaCore.IdSpace.buffers_exact_partition
#print axioms DxcaCore.IdSpace.effects_within_cap
#print axioms DxcaCore.IdSpace.effects_pairwise_disjoint
#print axioms DxcaCore.IdSpace.filters_within_cap
#print axioms DxcaCore.IdSpace.filters_pairwise_disjoint
#print axioms DxcaCore.IdSpace.filters_exact_partition
#print axioms DxcaCore.IdSpace.dsound_eax45_slots_in_bounds
#print axioms DxcaCore.IdSpace.dsound_fx_slots_in_bounds

-- Area 11: RT Peripherals (HeadTracker SeqLock, Capture Ring Push, MIDI 1.0/SysEx Framing)
#print axioms DxcaCore.RtPeripherals.seqLockInit_inv
#print axioms DxcaCore.RtPeripherals.seqBeginWrite_inv
#print axioms DxcaCore.RtPeripherals.seqWritePayload_inv
#print axioms DxcaCore.RtPeripherals.seqEndWrite_inv
#print axioms DxcaCore.RtPeripherals.seqReader_tear_free
#print axioms DxcaCore.RtPeripherals.seqReader_rejects_odd
#print axioms DxcaCore.RtPeripherals.capturePush_in_bounds
#print axioms DxcaCore.RtPeripherals.capturePush_overrun_bounded
#print axioms DxcaCore.RtPeripherals.encodeMidiShortMsgLen_range
#print axioms DxcaCore.RtPeripherals.encodeMidiShortMsgLen_rejects_data_and_sysex
#print axioms DxcaCore.RtPeripherals.encodeMidiShortMsgLen_realtime_one
#print axioms DxcaCore.RtPeripherals.midiSysEx_accum_bounded
#print axioms DxcaCore.RtPeripherals.midiSysEx_realtime_preserves_state
#print axioms DxcaCore.RtPeripherals.midiSysEx_eox_emits_and_resets

-- Area 12: XAudio2 Voice Send-Graph DAG & DXHR v2 Binary / Bilinear HRIR LUT Bounds
#print axioms DxcaCore.GraphAndHrir.sendEdge_implies_voiceLt
#print axioms DxcaCore.GraphAndHrir.voiceLt_trans
#print axioms DxcaCore.GraphAndHrir.voiceLt_irrefl
#print axioms DxcaCore.GraphAndHrir.sendPath_implies_voiceLt
#print axioms DxcaCore.GraphAndHrir.xaudio2_send_graph_acyclic
#print axioms DxcaCore.GraphAndHrir.xaudio2_send_irreflexive
#print axioms DxcaCore.GraphAndHrir.xaudio2_master_outdegree_zero
#print axioms DxcaCore.GraphAndHrir.xaudio2_source_indegree_zero
#print axioms DxcaCore.GraphAndHrir.dxhrV1_v2_magic_disjoint
#print axioms DxcaCore.GraphAndHrir.dxhrV2Spec_accept_in_bounds
#print axioms DxcaCore.GraphAndHrir.dxhrV2Spec_entry_in_bounds
#print axioms DxcaCore.GraphAndHrir.hrirBilinear_corners_in_bounds

-- Area 13: OpenAL Source Queue Refcount Conservation & MixerRt PCM/Resampler/HRIR Index Bounds
#print axioms DxcaCore.OpenAlAndDspBounds.oalInit_inv
#print axioms DxcaCore.OpenAlAndDspBounds.oalSetStatic_inv
#print axioms DxcaCore.OpenAlAndDspBounds.oalQueueBuffers_inv
#print axioms DxcaCore.OpenAlAndDspBounds.oalUnqueueBuffers_inv
#print axioms DxcaCore.OpenAlAndDspBounds.oalDetachAll_zeros_refs
#print axioms DxcaCore.OpenAlAndDspBounds.oalDeleteBuffer_rejects_attached
#print axioms DxcaCore.OpenAlAndDspBounds.oalDeleteBuffer_requires_detached
#print axioms DxcaCore.OpenAlAndDspBounds.inspectFormat_spec_bounds
#print axioms DxcaCore.OpenAlAndDspBounds.pcmLayout_bounds_and_no_overflow
#print axioms DxcaCore.OpenAlAndDspBounds.wrapResampleIndex_in_bounds
#print axioms DxcaCore.OpenAlAndDspBounds.hrirHistory_no_underflow
#print axioms DxcaCore.OpenAlAndDspBounds.hrirHistoryReadIdx_in_bounds

-- Area 14: Flat POD Extraction Equivalence & Refinement Theorems
#print axioms DxcaCore.ControlRing.drainStepFlat_matches_drainStep
#print axioms DxcaCore.AssetCodecs.stepRiffChunkFlat_matches_stepRiffChunk
#print axioms DxcaCore.BridgeRoundTrip.planPeControlWriteFlat_matches
#print axioms DxcaCore.BridgeRoundTrip.planPcmPoolAllocFlat_matches
#print axioms DxcaCore.RtPeripherals.seqReaderAcceptBool_matches
#print axioms DxcaCore.RtPeripherals.planCaptureRingPushFlat_matches
#print axioms DxcaCore.GraphAndHrir.planHrirBilinearLookupFlat_matches
#print axioms DxcaCore.CircularCursor.computeCircularLockSlicesFlat_matches
#print axioms DxcaCore.FrontendProtocols.encodeSplit64Flat_matches
#print axioms DxcaCore.OpenAlAndDspBounds.computeDecodedLayoutFromSpec_matches
#print axioms DxcaCore.FrontendProtocols.hnsToFramesSafe_eq
#print axioms DxcaCore.FrontendProtocols.framesToHnsSafe_eq
#print axioms DxcaCore.UpperStateMachines.dmusStepLoopFlat_matches
#print axioms DxcaCore.UpperStateMachines.sapiEnqueueFlat_matches
#print axioms DxcaCore.UpperStateMachines.sapiFinishCurrentSpeaking_matches
#print axioms DxcaCore.UpperStateMachines.sapiIsRunningFlat_matches
#print axioms DxcaCore.UpperStateMachines.resolveAvrtPriorityFlat_matches
#print axioms DxcaCore.EpochLifetime.waterlineMargin2_refines_noUseAfterFree
#print axioms DxcaCore.FrontendProtocols.wasapiPadding_underrun_never_underflows
#print axioms DxcaCore.RtPeripherals.capturePush_oversize_truncates_and_counts_overrun
#print axioms DxcaCore.OpenAlAndDspBounds.pcmLayout_rejects_invalid_format
#print axioms DxcaCore.FrontendProtocols.dsoundIfaceRelease_no_underflow
#print axioms DxcaCore.FrontendProtocols.dsoundIfaceRelease_no_early_destroy
#print axioms DxcaCore.FrontendProtocols.dsoundIfaceRelease_destroys_iff_last
#print axioms DxcaCore.FrontendProtocols.dsoundIfaceRelease_preserves_other_refs
#print axioms DxcaCore.FrontendProtocols.dsoundIfaceRelease_strict_progress
#print axioms DxcaCore.FrontendProtocols.primaryCursor_in_bounds
#print axioms DxcaCore.FrontendProtocols.primaryCursor_block_aligned
#print axioms DxcaCore.FrontendProtocols.primaryCursor_zero_guard
#print axioms DxcaCore.FrontendProtocols.dsCoopLevel_writeprimary_unsupported
#print axioms DxcaCore.FrontendProtocols.dsCoopLevel_normal_allows_null_hwnd
#print axioms DxcaCore.FrontendProtocols.dsCoopLevel_non_normal_requires_hwnd
#print axioms DxcaCore.FrontendProtocols.dsCoopLevel_out_of_range_invalid
#print axioms DxcaCore.FrontendProtocols.dsCoopLevel_valid_levels_ok
#print axioms DxcaCore.FrontendProtocols.eax4SendArrayCount_le_max
#print axioms DxcaCore.FrontendProtocols.eax4SendArrayCount_bytes_le_caller
#print axioms DxcaCore.FrontendProtocols.eax4SendArrayCount_zero_elem_safe
#print axioms DxcaCore.FrontendProtocols.eax4SendArrayCount_exact_fit

-- Area 15: Pass 3 Formal SSOT Extensions (SlotLease, PackedWave Round-Trip, X3D/DSPrivate,
--          XAudio2 Loop/Discontinuity/BusGain, AVRT Pacing, OpenAL Loopback FSM)
#print axioms DxcaCore.IdSpace.slotLeaseId_zero_when_unowned
#print axioms DxcaCore.IdSpace.slotLeaseId_in_range
#print axioms DxcaCore.AssetCodecs.encodePackedWaveFormat_roundtrip_pcm
#print axioms DxcaCore.AssetCodecs.encodePackedWaveFormat_roundtrip_adpcm
#print axioms DxcaCore.FrontendProtocols.x3dFlags_zeroCenter_redirectToLfe_disjoint
#print axioms DxcaCore.FrontendProtocols.dsPrivatePropKind_spec_distinct
#print axioms DxcaCore.FrontendProtocols.xa2LoopPlan_slices_in_bounds
#print axioms DxcaCore.FrontendProtocols.xa2LoopPlan_zero_length_loops_to_end
#print axioms DxcaCore.FrontendProtocols.xa2Discontinuity_cleared_on_submit_flush_start
#print axioms DxcaCore.FrontendProtocols.xa2BusGain_sinkless_is_zero
#print axioms DxcaCore.FrontendProtocols.xa2BusGain_default_uses_master
#print axioms DxcaCore.FrontendProtocols.xa2BusGain_direct_master_no_double
#print axioms DxcaCore.FrontendProtocols.avrtPacing_wait_bounded
#print axioms DxcaCore.FrontendProtocols.avrtPacing_no_premature_advance_on_chunk
#print axioms DxcaCore.OpenAlAndDspBounds.oalLoopbackStep_preserves_bound
#print axioms DxcaCore.OpenAlAndDspBounds.oalLoopbackStop_marks_all_processed
#print axioms DxcaCore.OpenAlAndDspBounds.oalLoopbackUnqueue_decrements_both
#print axioms DxcaCore.OpenAlAndDspBounds.oalLoopbackPlay_preserves_seek

-- Area 16: Phase S1 EFX IR Schema & EAX/DSFX/XAudio2 Semantic Lowering SSOT
#print axioms DxcaCore.EfxSchema.clampNat_bounds
#print axioms DxcaCore.EfxSchema.clampNat_mono
#print axioms DxcaCore.EfxSchema.clampNat_idempotent
#print axioms DxcaCore.EfxSchema.clampInt_bounds
#print axioms DxcaCore.EfxSchema.clampInt_mono
#print axioms DxcaCore.EfxSchema.clampInt_idempotent
#print axioms DxcaCore.EfxSchema.sanitizeReverbIr_bounds
#print axioms DxcaCore.EfxSchema.sanitizeReverbIr_zero_gain
#print axioms DxcaCore.EfxSchema.fdnEffGain_bounded
#print axioms DxcaCore.EfxSchema.fdnEffGain_zero_left
#print axioms DxcaCore.EfxSchema.fdnEffGain_zero_right
#print axioms DxcaCore.EfxSchema.fdnEffGain_mono_left
#print axioms DxcaCore.EfxSchema.fdnPreDelay_in_bounds
#print axioms DxcaCore.EfxSchema.fdnLineLen_in_bounds
#print axioms DxcaCore.EfxSchema.sanitizeEchoIr_stable
#print axioms DxcaCore.EfxSchema.sanitizeModIr_stable
#print axioms DxcaCore.EfxSchema.sanitizeDistortionIr_bounds
#print axioms DxcaCore.EfxSchema.sanitizeCompressorIr_bounds
#print axioms DxcaCore.EfxSchema.sanitizeVocalMorphIr_in_table
#print axioms DxcaCore.EfxSchema.sanitizePitchShiftIr_bounds
#print axioms DxcaCore.EfxSchema.freqShifterDirs_roundtrip
#print axioms DxcaCore.EfxSchema.unpackFreqShifterDirs_bounded
#print axioms DxcaCore.EaxLowering.mbToGainMicro_mute
#print axioms DxcaCore.EaxLowering.mbToGainMicro_zero
#print axioms DxcaCore.EaxLowering.mbToGainMicro_le_max
#print axioms DxcaCore.EaxLowering.mbToGainMicro_minus80db_nonzero
#print axioms DxcaCore.EaxLowering.negAttenToGainMicro_le_1000000
#print axioms DxcaCore.EaxLowering.posBoostToGainMicro_ge_1000000
#print axioms DxcaCore.EaxLowering.negAttenToGainMicro_antitone
#print axioms DxcaCore.EaxLowering.posBoostToGainMicro_mono
#print axioms DxcaCore.EaxLowering.mbToGainMicro_mono
#print axioms DxcaCore.EaxLowering.mbToGainMilli_mute
#print axioms DxcaCore.EaxLowering.mbToGainMilli_zero
#print axioms DxcaCore.EaxLowering.mbToGainMilli_le_max
#print axioms DxcaCore.EaxLowering.negAttenToGainMilli_antitone
#print axioms DxcaCore.EaxLowering.posBoostToGainMilli_mono
#print axioms DxcaCore.EaxLowering.negAttenToGainMilli_le_1000
#print axioms DxcaCore.EaxLowering.posBoostToGainMilli_ge_1000
#print axioms DxcaCore.EaxLowering.mbToGainMilli_mono
#print axioms DxcaCore.EaxLowering.eaxEnvSizeToDensity_bounds
#print axioms DxcaCore.EaxLowering.eaxEnvSizeToDensity_max
#print axioms DxcaCore.EaxLowering.eaxEnvSizeToDensity_mono
#print axioms DxcaCore.EaxLowering.lowerEaxReverbIr_bounds
#print axioms DxcaCore.EaxLowering.lowerEaxReverbIr_muted_room
#print axioms DxcaCore.EaxLowering.eax10PresetDecayMs_bounds
#print axioms DxcaCore.EaxLowering.lowerEax10ReverbIr_generic_silent
#print axioms DxcaCore.EaxLowering.lowerEax10ReverbIr_bounds
#print axioms DxcaCore.EaxLowering.selectActiveEaxSourceMb_none_unity
#print axioms DxcaCore.EaxLowering.selectActiveEaxSourceMb_exclusive
#print axioms DxcaCore.EaxLowering.dsfxChorusPhaseDeg_bounds
#print axioms DxcaCore.EaxLowering.lowerDsfxEchoIr_stable
#print axioms DxcaCore.EaxLowering.lowerDsfxGargleIr_bounds
#print axioms DxcaCore.EaxLowering.lowerXa2ReverbIr_bounds
#print axioms DxcaCore.EaxLowering.lowerXa2ReverbIr_disableLateField_zeros_late
#print axioms DxcaCore.EaxLowering.lowerXa2ReverbIr_zero_wet_dry
#print axioms DxcaCore.EaxLowering.lowerXa2FxEchoIr_split_bounds
#print axioms DxcaCore.EaxLowering.lowerXa2FxEchoIr_conserves_delay_up_to_600ms
#print axioms DxcaCore.EaxLowering.lowerXa2FxLimiterIr_bounds

-- Area 17: Phase S2 Spatial 3D, Multichannel Downmix, CoreAudio AUHAL, WASAPI & XACT Semantics
#print axioms DxcaCore.SpatialAndCoreAudio.flipZFloat32Bits_involutive
#print axioms DxcaCore.SpatialAndCoreAudio.flipZ_involutive
#print axioms DxcaCore.SpatialAndCoreAudio.flipZ_preserves_dot
#print axioms DxcaCore.SpatialAndCoreAudio.flipZ_preserves_distSq
#print axioms DxcaCore.SpatialAndCoreAudio.clampDistForModel_clamped_bounds
#print axioms DxcaCore.SpatialAndCoreAudio.clampDistForModel_mono
#print axioms DxcaCore.SpatialAndCoreAudio.distanceGain_none_unity
#print axioms DxcaCore.SpatialAndCoreAudio.distanceGain_zero_rolloff_unity
#print axioms DxcaCore.SpatialAndCoreAudio.distanceGain_linear_bounded
#print axioms DxcaCore.SpatialAndCoreAudio.distanceGain_linear_clamped_antitone
#print axioms DxcaCore.SpatialAndCoreAudio.distanceGain_inverse_clamped_le_unity
#print axioms DxcaCore.SpatialAndCoreAudio.distanceGain_inverse_clamped_antitone
#print axioms DxcaCore.SpatialAndCoreAudio.dopplerPitch_bounds
#print axioms DxcaCore.SpatialAndCoreAudio.dopplerPitch_zero_factor_unity
#print axioms DxcaCore.SpatialAndCoreAudio.dopplerPitch_zero_vel_unity
#print axioms DxcaCore.SpatialAndCoreAudio.downmixWeights_no_clip
#print axioms DxcaCore.SpatialAndCoreAudio.downmixWeights_surround_preserve_center_lfe
#print axioms DxcaCore.SpatialAndCoreAudio.negotiateAuhalRate_bounds
#print axioms DxcaCore.SpatialAndCoreAudio.negotiateAuhalPeriod_bounds
#print axioms DxcaCore.SpatialAndCoreAudio.negotiateAuhalPeriod_bt_guard
#print axioms DxcaCore.SpatialAndCoreAudio.focusGain_bounds
#print axioms DxcaCore.SpatialAndCoreAudio.focusGain_antitone
#print axioms DxcaCore.SpatialAndCoreAudio.focusGain_muted_at_1000
#print axioms DxcaCore.SpatialAndCoreAudio.focusGain_unity_at_0
#print axioms DxcaCore.SpatialAndCoreAudio.wasapiGainPan_muted_silent
#print axioms DxcaCore.SpatialAndCoreAudio.wasapiGainPan_bounds
#print axioms DxcaCore.SpatialAndCoreAudio.xactPitchCents_bounds
#print axioms DxcaCore.SpatialAndCoreAudio.xactGainMilli_bounds
#print axioms DxcaCore.SpatialAndCoreAudio.matrixGainPan_identity_unity
#print axioms DxcaCore.SpatialAndCoreAudio.matrixGainPan_bounds
#print axioms DxcaCore.SpatialAndCoreAudio.wasapiPitchRatio_invalid_zero
#print axioms DxcaCore.SpatialAndCoreAudio.wasapiPitchRatio_valid_bounds

-- Area 18: Phase S3 Peripheral Audio Semantics (WinMM/DLSSynth, DirectMusic, SAPI 5, ASIO)
#print axioms DxcaCore.PeripheralSemantics.winmmVolWordToMilli_zero
#print axioms DxcaCore.PeripheralSemantics.winmmVolWordToMilli_max
#print axioms DxcaCore.PeripheralSemantics.winmmVolWordToMilli_bounds
#print axioms DxcaCore.PeripheralSemantics.clampDlsSynthGainCenti_bounds
#print axioms DxcaCore.PeripheralSemantics.clampDlsSynthVolumeCenti_bounds
#print axioms DxcaCore.PeripheralSemantics.clampDlsSynthVolumeCenti_exact
#print axioms DxcaCore.PeripheralSemantics.dmusTempoMilli_bounds
#print axioms DxcaCore.PeripheralSemantics.dmusAttenMbToWinmmVol_mute
#print axioms DxcaCore.PeripheralSemantics.dmusAttenMbToWinmmVol_unity
#print axioms DxcaCore.PeripheralSemantics.dmusAttenMbToWinmmVol_minus70db_nonzero
#print axioms DxcaCore.PeripheralSemantics.dmusMusicTimeToMicros_zero
#print axioms DxcaCore.PeripheralSemantics.dmusMusicTimeToMicros_mono
#print axioms DxcaCore.PeripheralSemantics.dmusMusicTimeToMicros_quarter_120bpm
#print axioms DxcaCore.PeripheralSemantics.dmusMicrosToMusicTime_bounds
#print axioms DxcaCore.PeripheralSemantics.dmusMicrosToMusicTime_quarter_120bpm
#print axioms DxcaCore.PeripheralSemantics.applySapiXmlDelta_bounds
#print axioms DxcaCore.PeripheralSemantics.sanitizeSapiVoiceParams_bounds
#print axioms DxcaCore.PeripheralSemantics.sapiRateToSayWpm_bounds
#print axioms DxcaCore.PeripheralSemantics.sapiRateToSayWpm_mono
#print axioms DxcaCore.PeripheralSemantics.sapiVolumeToGainMilli_bounds
#print axioms DxcaCore.PeripheralSemantics.sapiVolumeToGainMilli_zero
#print axioms DxcaCore.PeripheralSemantics.sapiVolumeToGainMilli_mono
#print axioms DxcaCore.PeripheralSemantics.asioLatencies_bounds
#print axioms DxcaCore.PeripheralSemantics.asioScaleSampleNanoToInt32_zero
#print axioms DxcaCore.PeripheralSemantics.asioScaleSampleNanoToInt32_bounds
