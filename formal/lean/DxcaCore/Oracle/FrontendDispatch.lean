import DxcaCore.Oracle.Protocol

open DxcaCore

namespace DxcaCore.Oracle

def dispatchFrontend (sess : Session) (toks : Array String) : Session × Option String :=
  match toks[0]! with
    -- Area 4 (Candidate 1): WASAPI, ASIO, MidiInFifo
    | "wasapi_hns2f" =>
      if toks.size == 3 then
        match parseNat? toks[1]!, parseNat? toks[2]! with
        | some hns, some sr => (sess, some s!"{FrontendProtocols.hnsToFrames hns sr}")
        | _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "wasapi_f2hns" =>
      if toks.size == 3 then
        match parseNat? toks[1]!, parseNat? toks[2]! with
        | some f, some sr => (sess, some s!"{FrontendProtocols.framesToHns f sr}")
        | _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "wasapi_pad" =>
      if toks.size == 4 then
        match parseNat? toks[1]!, parseNat? toks[2]!, parseNat? toks[3]! with
        | some w, some p, some b =>
          (sess, some s!"{FrontendProtocols.computeWasapiPaddingFrames w p b}")
        | _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "wasapi_init" =>
      if toks.size == 3 then
        match parseNat? toks[1]!, parseNat? toks[2]! with
        | some buf, some mt =>
          let st := FrontendProtocols.wasapiInit buf mt
          ({ sess with wasapi := st }, some (fmtWasapi "ok" st))
        | _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "wasapi_start" =>
      match FrontendProtocols.wasapiStart sess.wasapi with
      | some st' => ({ sess with wasapi := st' }, some (fmtWasapi "ok" st'))
      | none => (sess, some (fmtWasapi "err" sess.wasapi))
    | "wasapi_stop" =>
      match FrontendProtocols.wasapiStop sess.wasapi with
      | some st' => ({ sess with wasapi := st' }, some (fmtWasapi "ok" st'))
      | none => (sess, some (fmtWasapi "err" sess.wasapi))
    | "wasapi_rewind" =>
      match FrontendProtocols.wasapiRewind sess.wasapi with
      | some st' => ({ sess with wasapi := st' }, some (fmtWasapi "ok" st'))
      | none => (sess, some (fmtWasapi "err" sess.wasapi))
    | "wasapi_write" =>
      match FrontendProtocols.wasapiWrite sess.wasapi with
      | some st' => ({ sess with wasapi := st' }, some (fmtWasapi "ok" st'))
      | none => (sess, some (fmtWasapi "err" sess.wasapi))
    | "wasapi_play" =>
      match FrontendProtocols.wasapiAdvancePlay sess.wasapi with
      | some st' => ({ sess with wasapi := st' }, some (fmtWasapi "ok" st'))
      | none => (sess, some (fmtWasapi "err" sess.wasapi))
    | "wasapi_consume" =>
      match FrontendProtocols.wasapiConsumeEvent sess.wasapi with
      | some st' => ({ sess with wasapi := st' }, some (fmtWasapi "ok" st'))
      | none => (sess, some (fmtWasapi "err" sess.wasapi))
    | "asio_split64" =>
      match toks[1]? >>= parseNat? with
      | some v =>
        let (hi, lo) := FrontendProtocols.encodeSplit64 v
        let dec := FrontendProtocols.decodeSplit64 hi lo
        (sess, some s!"{hi} {lo} {dec}")
      | none => (sess, some "error bad_args")
    | "asio_clamp" =>
      match toks[1]? >>= parseNat? with
      | some req => (sess, some s!"{FrontendProtocols.clampBufferFrames req}")
      | none => (sess, some "error bad_args")
    | "asio_init" =>
      match toks[1]? >>= parseNat? with
      | some ms =>
        let st := FrontendProtocols.asioInit ms
        ({ sess with asio := st }, some (fmtAsio "ok" st))
      | none => (sess, some "error bad_args")
    | "asio_create" =>
      match FrontendProtocols.asioCreateBuffers sess.asio with
      | some st' => ({ sess with asio := st' }, some (fmtAsio "ok" st'))
      | none => (sess, some (fmtAsio "err" sess.asio))
    | "asio_start" =>
      match FrontendProtocols.asioStartPump sess.asio with
      | some st' => ({ sess with asio := st' }, some (fmtAsio "ok" st'))
      | none => (sess, some (fmtAsio "err" sess.asio))
    | "asio_begin" =>
      match FrontendProtocols.asioBeginSwitch sess.asio with
      | some st' => ({ sess with asio := st' }, some (fmtAsio "ok" st'))
      | none => (sess, some (fmtAsio "err" sess.asio))
    | "asio_end" =>
      match FrontendProtocols.asioEndSwitch sess.asio with
      | some st' => ({ sess with asio := st' }, some (fmtAsio "ok" st'))
      | none => (sess, some (fmtAsio "err" sess.asio))
    | "asio_stop" =>
      match FrontendProtocols.asioStopPump sess.asio with
      | some st' => ({ sess with asio := st' }, some (fmtAsio "ok" st'))
      | none => (sess, some (fmtAsio "err" sess.asio))
    | "asio_dispose" =>
      match FrontendProtocols.asioDisposeBuffers sess.asio with
      | some st' => ({ sess with asio := st' }, some (fmtAsio "ok" st'))
      | none => (sess, some (fmtAsio "err" sess.asio))
    | "asio_finish" =>
      match FrontendProtocols.asioFinishDispose sess.asio with
      | some st' => ({ sess with asio := st' }, some (fmtAsio "ok" st'))
      | none => (sess, some (fmtAsio "err" sess.asio))
    | "midi_init" =>
      if toks.size == 3 then
        match parseNat? toks[1]!, parseNat? toks[2]! with
        | some mq, some me =>
          let st := FrontendProtocols.midiInit mq me
          ({ sess with midi := st }, some (fmtMidi "ok" st))
        | _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "midi_start" =>
      match FrontendProtocols.midiStart sess.midi with
      | some st' => ({ sess with midi := st' }, some (fmtMidi "ok" st'))
      | none => (sess, some (fmtMidi "err" sess.midi))
    | "midi_stop" =>
      match FrontendProtocols.midiStop sess.midi with
      | some st' => ({ sess with midi := st' }, some (fmtMidi "ok" st'))
      | none => (sess, some (fmtMidi "err" sess.midi))
    | "midi_reset" =>
      let st' := FrontendProtocols.midiReset sess.midi
      ({ sess with midi := st' }, some (fmtMidi "ok" st'))
    | "midi_short" =>
      match FrontendProtocols.midiIngestShort sess.midi with
      | some st' => ({ sess with midi := st' }, some (fmtMidi "ok" st'))
      | none => (sess, some (fmtMidi "err" sess.midi))
    | "midi_sysex_start" =>
      match FrontendProtocols.midiSysExStart sess.midi with
      | some st' => ({ sess with midi := st' }, some (fmtMidi "ok" st'))
      | none => (sess, some (fmtMidi "err" sess.midi))
    | "midi_sysex_end" =>
      match FrontendProtocols.midiSysExEnd sess.midi with
      | some st' => ({ sess with midi := st' }, some (fmtMidi "ok" st'))
      | none => (sess, some (fmtMidi "err" sess.midi))
    | "midi_poll" =>
      match FrontendProtocols.midiPoll sess.midi with
      | some st' => ({ sess with midi := st' }, some (fmtMidi "ok" st'))
      | none => (sess, some (fmtMidi "err" sess.midi))

    -- Area 5 (Candidate 2): XACT SDBK/XGSF, DMusic SMF/RIFF, ADPCM/xWMA
    | "val_table_entry" =>
      if toks.size == 5 then
        match parseNat? toks[1]!, parseNat? toks[2]!, parseNat? toks[3]!, parseNat? toks[4]! with
        | some fsz, some off, some idx, some stride =>
          (sess, some (boolTo01 (AssetCodecs.validateTableEntrySlice fsz off idx stride)))
        | _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "val_sdbk" =>
      if toks.size == 6 then
        match parseNat? toks[1]!, parseNat? toks[2]!, parseNat? toks[3]!,
              parseNat? toks[4]!, parseNat? toks[5]! with
        | some m, some ver, some fsz, some sc, some cc =>
          (sess, some (boolTo01 (AssetCodecs.validateSoundBankHeader m ver fsz sc cc)))
        | _, _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "val_xgsf" =>
      if toks.size == 7 then
        match parseNat? toks[1]!, parseNat? toks[2]!, parseNat? toks[3]!,
              parseNat? toks[4]!, parseNat? toks[5]!, parseNat? toks[6]! with
        | some m, some ver, some fsz, some cats, some vars, some rpcs =>
          (sess, some (boolTo01 (AssetCodecs.validateGlobalSettingsHeader m ver fsz cats vars rpcs)))
        | _, _, _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "xact_packed_fmt" =>
      match toks[1]? >>= parseNat? with
      | some packed =>
        let f := AssetCodecs.decodePackedWaveFormat packed
        (sess, some s!"{f.codec} {f.channels} {f.sampleRate} {f.bitsPerSample} {f.blockAlign}")
      | none => (sess, some "error bad_args")
    | "val_smf" =>
      if toks.size == 7 then
        match parseNat? toks[1]!, parseNat? toks[2]!, parseNat? toks[3]!,
              parseNat? toks[4]!, parseNat? toks[5]!, parseNat? toks[6]! with
        | some m, some fsz, some hlen, some fmt, some trk, some div =>
          (sess, some (boolTo01 (AssetCodecs.validateSmfHeader m fsz hlen fmt trk div)))
        | _, _, _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "riff_step" =>
      if toks.size == 4 then
        match parseNat? toks[1]!, parseNat? toks[2]!, parseNat? toks[3]! with
        | some total, some pos, some csz =>
          match AssetCodecs.stepRiffChunk total pos csz with
          | some st => (sess, some s!"1 {st.bodyStart} {st.bodyLen} {st.nextPos}")
          | none => (sess, some "0 0 0 0")
        | _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "val_ms_adpcm" =>
      if toks.size == 3 then
        match parseNat? toks[1]!, parseNat? toks[2]! with
        | some ch, some ba =>
          let ok := AssetCodecs.validateMsAdpcmConfig ch ba
          let spb := AssetCodecs.msAdpcmDefaultSamplesPerBlock ch ba
          (sess, some s!"{boolTo01 ok} {spb}")
        | _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "val_ima_adpcm" =>
      if toks.size == 3 then
        match parseNat? toks[1]!, parseNat? toks[2]! with
        | some ch, some ba =>
          let ok := AssetCodecs.validateImaAdpcmConfig ch ba
          let spb := AssetCodecs.imaAdpcmDefaultSamplesPerBlock ch ba
          (sess, some s!"{boolTo01 ok} {spb}")
        | _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "val_xwma" =>
      if toks.size == 5 then
        match parseNat? toks[1]!, parseNat? toks[2]!, parseNat? toks[3]!, parseNat? toks[4]! with
        | some tag, some ch, some sr, some ba =>
          (sess, some (boolTo01 (AssetCodecs.validateXwmaFormat tag ch sr ba)))
        | _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")

    -- Area 6 (Candidate 3): SharedPcmPool & XAudio2 Queue Watermark
    | "val_pcm_pool" =>
      if toks.size == 5 then
        match parseNat? toks[1]!, parseNat? toks[2]!, parseNat? toks[3]!, parseNat? toks[4]! with
        | some poolSz, some off, some len, some allowEmpty =>
          (sess, some (boolTo01 (PoolAndQueue.validatePcmPoolSlice poolSz off len (allowEmpty != 0))))
        | _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "val_pcm_patch" =>
      if toks.size == 6 then
        match parseNat? toks[1]!, parseNat? toks[2]!, parseNat? toks[3]!,
              parseNat? toks[4]!, parseNat? toks[5]! with
        | some poolSz, some pOff, some len, some dstSz, some dOff =>
          (sess, some (boolTo01 (PoolAndQueue.validatePcmBufferPatch poolSz pOff len dstSz dOff)))
        | _, _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "xa2q_init" =>
      let st := PoolAndQueue.queueInit
      ({ sess with xa2q := st }, some (fmtXa2q st 0))
    | "xa2q_enq" =>
      let st' := PoolAndQueue.queueEnqueue sess.xa2q
      ({ sess with xa2q := st' }, some (fmtXa2q st' 0))
    | "xa2q_adv" =>
      match toks[1]? >>= parseNat? with
      | some raw =>
        let (st', done) := PoolAndQueue.queueAdvanceByCount sess.xa2q raw
        ({ sess with xa2q := st' }, some (fmtXa2q st' done))
      | none => (sess, some "error bad_args")
    | "xa2q_flush" =>
      let (st', fl) := PoolAndQueue.queueFlush sess.xa2q
      ({ sess with xa2q := st' }, some (fmtXa2q st' fl))
    | "xa2q_sync" =>
      match toks[1]? >>= parseNat? with
      | some raw =>
        let st' := PoolAndQueue.queueSyncWatermark sess.xa2q raw
        ({ sess with xa2q := st' }, some (fmtXa2q st' 0))
      | none => (sess, some "error bad_args")

    -- Area 7: MixerRt SPSC Rings, VoiceQueue & RtTraceRing
    | "rtcmd_init" =>
      match toks[1]? >>= parseNat? with
      | some cap =>
        let st := RtRings.cmdRingInit cap
        ({ sess with rtCmd := st }, some s!"ok {st.writeIdx} {st.readIdx} {RtRings.cmdRingUsed st}")
      | none => (sess, some "error bad_args")
    | "rtcmd_push" =>
      match RtRings.cmdRingPush sess.rtCmd with
      | some st' => ({ sess with rtCmd := st' }, some s!"ok {st'.writeIdx} {st'.readIdx} {RtRings.cmdRingUsed st'}")
      | none => (sess, some s!"err {sess.rtCmd.writeIdx} {sess.rtCmd.readIdx} {RtRings.cmdRingUsed sess.rtCmd}")
    | "rtcmd_pop" =>
      match RtRings.cmdRingPop sess.rtCmd with
      | some st' => ({ sess with rtCmd := st' }, some s!"ok {st'.writeIdx} {st'.readIdx} {RtRings.cmdRingUsed st'}")
      | none => (sess, some s!"err {sess.rtCmd.writeIdx} {sess.rtCmd.readIdx} {RtRings.cmdRingUsed sess.rtCmd}")
    | "spsc_init" =>
      match toks[1]? >>= parseNat? with
      | some cap =>
        let st := RtRings.spscInit cap
        ({ sess with rtSpsc := st }, some s!"ok {st.writeIdx} {st.readIdx} {st.dropped}")
      | none => (sess, some "error bad_args")
    | "spsc_push" =>
      let (st', ok) := RtRings.spscTryPush sess.rtSpsc
      ({ sess with rtSpsc := st' }, some s!"{if ok then "ok" else "err"} {st'.writeIdx} {st'.readIdx} {st'.dropped}")
    | "spsc_pop" =>
      let (st', ok) := RtRings.spscTryPop sess.rtSpsc
      ({ sess with rtSpsc := st' }, some s!"{if ok then "ok" else "err"} {st'.writeIdx} {st'.readIdx} {st'.dropped}")
    | "vq_init" =>
      match toks[1]? >>= parseNat? with
      | some cap =>
        let st := RtRings.vqInit cap
        ({ sess with rtVq := st }, some s!"ok {st.head} {st.count} {st.buffersProcessed} 0")
      | none => (sess, some "error bad_args")
    | "vq_enq" =>
      match RtRings.vqEnqueue sess.rtVq with
      | some (st', tail) => ({ sess with rtVq := st' }, some s!"ok {st'.head} {st'.count} {st'.buffersProcessed} {tail}")
      | none => (sess, some s!"err {sess.rtVq.head} {sess.rtVq.count} {sess.rtVq.buffersProcessed} 0")
    | "vq_consume" =>
      match RtRings.vqConsumeHead sess.rtVq with
      | some st' => ({ sess with rtVq := st' }, some s!"ok {st'.head} {st'.count} {st'.buffersProcessed} 0")
      | none => (sess, some s!"err {sess.rtVq.head} {sess.rtVq.count} {sess.rtVq.buffersProcessed} 0")
    | "vq_reset" =>
      let st' := RtRings.vqResetStatic sess.rtVq
      ({ sess with rtVq := st' }, some s!"ok {st'.head} {st'.count} {st'.buffersProcessed} 0")

    -- Area 8: PE Control-Ring Writer Plan & SharedPcmPool Allocator
    | "pe_write_plan" =>
      if toks.size == 5 then
        match parseNat? toks[1]!, parseNat? toks[2]!, parseNat? toks[3]!, parseNat? toks[4]! with
        | some cap, some r, some w, some pb =>
          match BridgeRoundTrip.planPeControlWrite cap r w pb with
          | none => (sess, some "0 0 0 0 0")
          | some p =>
            let (mCode, nopPb) := match p.mode with
              | .direct => (1, 0)
              | .wrapPad => (2, 0)
              | .wrapNop np => (3, np)
            (sess, some s!"1 {mCode} {nopPb} {p.pktRingPos} {p.nextWrite}")
        | _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "pcm_alloc_plan" =>
      if toks.size == 5 then
        match parseNat? toks[1]!, parseNat? toks[2]!, parseNat? toks[3]!, parseNat? toks[4]! with
        | some poolSz, some cur, some sz, some align =>
          match BridgeRoundTrip.planPcmPoolAlloc poolSz cur sz align with
          | none => (sess, some "0 0 0 0")
          | some p => (sess, some s!"1 {p.offset} {p.nextCursor} {boolTo01 p.needsFlush}")
        | _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")

    -- Area 9: Upper State Machines (DMusic loop, SAPI queue, AVRT priority)
    | "dmus_loop_step" =>
      if toks.size == 6 then
        match parseNat? toks[1]!, parseNat? toks[2]!, parseNat? toks[3]!,
              parseNat? toks[4]!, parseNat? toks[5]! with
        | some dur, some rmax, some comp, some cur, some fin =>
          let st' := UpperStateMachines.dmusStepLoop
            { loopDur := dur, repeatsMax := rmax, completedRepeats := comp,
              cursorUs := cur, finished := fin != 0 }
          (sess, some s!"{st'.completedRepeats} {st'.cursorUs} {boolTo01 st'.finished}")
        | _, _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "sapi_init" =>
      let st := UpperStateMachines.sapiInit
      ({ sess with sapi := st }, some s!"{st.pending} {st.nextStreamNumber} {st.currentStream} {st.generation} {boolTo01 st.speaking} {boolTo01 (UpperStateMachines.sapiIsRunning st)}")
    | "sapi_enq" =>
      match toks[1]? >>= parseNat? with
      | some purge =>
        let (st', num) := UpperStateMachines.sapiEnqueue sess.sapi (purge != 0)
        ({ sess with sapi := st' }, some s!"{st'.pending} {num} {st'.currentStream} {st'.generation} {boolTo01 st'.speaking} {boolTo01 (UpperStateMachines.sapiIsRunning st')}")
      | none => (sess, some "error bad_args")
    | "sapi_pop" =>
      match toks[1]? >>= parseNat? with
      | some snum =>
        match UpperStateMachines.sapiPopNext sess.sapi snum with
        | some st' => ({ sess with sapi := st' }, some s!"1 {st'.pending} {st'.currentStream} {st'.generation} {boolTo01 st'.speaking} {boolTo01 (UpperStateMachines.sapiIsRunning st')}")
        | none => (sess, some s!"0 {sess.sapi.pending} {sess.sapi.currentStream} {sess.sapi.generation} {boolTo01 sess.sapi.speaking} {boolTo01 (UpperStateMachines.sapiIsRunning sess.sapi)}")
      | none => (sess, some "error bad_args")
    | "sapi_finish" =>
      match toks[1]? >>= parseNat? with
      | some snum =>
        let st' := UpperStateMachines.sapiFinishCurrent sess.sapi snum
        ({ sess with sapi := st' }, some s!"{st'.pending} {st'.currentStream} {st'.generation} {boolTo01 st'.speaking} {boolTo01 (UpperStateMachines.sapiIsRunning st')}")
      | none => (sess, some "error bad_args")
    | "sapi_purge" =>
      let st' := UpperStateMachines.sapiPurgeAll sess.sapi
      ({ sess with sapi := st' }, some s!"{st'.pending} {st'.currentStream} {st'.generation} {boolTo01 st'.speaking} {boolTo01 (UpperStateMachines.sapiIsRunning st')}")
    | "avrt_prio" =>
      if toks.size == 5 then
        match parseNat? toks[1]!, parseInt? toks[2]!, parseNat? toks[3]!, parseInt? toks[4]! with
        | some qos, some winP, some isRt, some avrtP =>
          match UpperStateMachines.resolveAvrtPriority
              { qosClass := qos, winPriority := winP, isAudioRealtime := isRt != 0 } avrtP with
          | none => (sess, some "0 0 0")
          | some out => (sess, some s!"1 {out.qosClass} {out.winPriority}")
        | _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")

    -- Area 10: Multi-Frontend Shared ID Partitioning
    | "id_within" =>
      if toks.size == 4 then
        match parseNat? toks[1]!, parseNat? toks[2]!, parseNat? toks[3]! with
        | some base, some count, some cap =>
          (sess, some (boolTo01 (IdSpace.checkRangeWithin base count cap)))
        | _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "id_disjoint" =>
      if toks.size == 5 then
        match parseNat? toks[1]!, parseNat? toks[2]!, parseNat? toks[3]!, parseNat? toks[4]! with
        | some b1, some c1, some b2, some c2 =>
          (sess, some (boolTo01 (IdSpace.checkRangesDisjoint b1 c1 b2 c2)))
        | _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")

    -- Area 11: RT Peripherals (Capture Ring Push & MIDI 1.0/SysEx Framing)
    | "cap_push_plan" =>
      if toks.size == 5 then
        match parseNat? toks[1]!, parseNat? toks[2]!, parseNat? toks[3]!, parseNat? toks[4]! with
        | some w, some r, some cap, some sz =>
          match RtPeripherals.planCaptureRingPush w r cap sz with
          | none => (sess, some "0 0 0 0 0 0 0 0")
          | some p =>
            (sess, some s!"1 {p.srcSkip} {p.writeLen} {p.pos} {p.firstLen} {p.secondLen} {p.overrunDelta} {p.nextWriteOff}")
        | _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "midi_short_len" =>
      match toks[1]? >>= parseNat? with
      | some st => (sess, some s!"{RtPeripherals.encodeMidiShortMsgLen st}")
      | none => (sess, some "error bad_args")
    | "midi_sysex_step" =>
      if toks.size == 3 then
        match parseNat? toks[1]!, parseNat? toks[2]! with
        | some accum, some b =>
          let r := RtPeripherals.stepMidiInSysEx accum b
          (sess, some s!"{boolTo01 r.nextInSysEx} {boolTo01 r.appendByte} {boolTo01 r.emitEvent} {r.nextAccumLen}")
        | _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")

    -- Area 12: XAudio2 Voice Send-Graph DAG & DXHR v2 Spec / Bilinear HRIR LUT
    | "xa2_dag_edge" =>
      if toks.size == 5 then
        match parseNat? toks[1]!, parseNat? toks[2]!, parseNat? toks[3]!, parseNat? toks[4]! with
        | some sk, some ss, some dk, some ds =>
          (sess, some (boolTo01 (GraphAndHrir.sendEdgeAllowedNat sk ss dk ds)))
        | _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "val_dxhr_v2_spec" =>
      if toks.size == 9 then
        match parseNat? toks[1]!, parseNat? toks[2]!, parseNat? toks[3]!, parseNat? toks[4]!,
              parseNat? toks[5]!, parseNat? toks[6]!, parseNat? toks[7]!, parseNat? toks[8]! with
        | some m, some ver, some fl, some fsz, some sr, some az, some el, some taps =>
          (sess, some (boolTo01 (GraphAndHrir.validateDxhrV2Spec m ver fl fsz sr az el taps)))
        | _, _, _, _, _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "hrir_bilinear" =>
      if toks.size == 5 then
        match parseNat? toks[1]!, parseNat? toks[2]!, parseNat? toks[3]!, parseNat? toks[4]! with
        | some azB, some elB, some azI, some elI =>
          match GraphAndHrir.planHrirBilinearLookup azB elB azI elI with
          | none => (sess, some "0 0 0 0 0")
          | some r => (sess, some s!"1 {r.i00} {r.i10} {r.i01} {r.i11}")
        | _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")

    -- Area 13: OpenAL Queue Refcounts & MixerRt PCM Layout / Resampler / HRIR History Index
    | "pcm_layout" =>
      if toks.size == 3 then
        match parseNat? toks[1]!, parseNat? toks[2]! with
        | some fmt, some blen =>
          match OpenAlAndDspBounds.computeDecodedLayout fmt blen with
          | none => (sess, some "0 0 0 0")
          | some l => (sess, some s!"1 {l.outChannels} {l.frames} {l.inBytesPerFrame}")
        | _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "wrap_resample" =>
      if toks.size == 4 then
        match parseInt? toks[1]!, parseNat? toks[2]!, parseNat? toks[3]! with
        | some idx, some fc, some w =>
          (sess, some s!"{OpenAlAndDspBounds.wrapResampleIndex idx fc (w != 0)}")
        | _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "hrir_hist_idx" =>
      if toks.size == 5 then
        match parseNat? toks[1]!, parseNat? toks[2]!, parseNat? toks[3]!, parseNat? toks[4]! with
        | some wi, some del, some tap, some taps =>
          (sess, some s!"{OpenAlAndDspBounds.hrirHistoryReadIdx wi del tap taps}")
        | _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")

    | _ => (sess, some unhandledSentinel)

end DxcaCore.Oracle
