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
