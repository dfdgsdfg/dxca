import DxcaCore

/-!
# Executable Lean 4 Differential Oracle (`dxca-core-lean-oracle`)

Line-oriented stdin/stdout protocol used by `dxca-core-lean-differential-spec`
to cross-check production C++ protocols, circular-buffer arithmetic, binary
boundary validators, voice graph rules, and hot-switch barriers against the
formally proven Lean 4 specifications.
-/

open DxcaCore

private def parseNat? (s : String) : Option Nat := s.toNat?
private def parseInt? (s : String) : Option Int := s.toInt?
private def boolTo01 (b : Bool) : String := if b then "1" else "0"

private def dbToNat : ControlRing.DoorbellState → Nat
  | .idle => 0
  | .awake => 1
  | .sleeping => 2

private def prodPcToNat : ControlRing.ProdPc → Nat
  | .ready => 0
  | .checkDoorbell => 1

private def consPcToNat : ControlRing.ConsPc → Nat
  | .running => 0
  | .setSleep => 1
  | .recheck => 2
  | .asleep => 3

private def ioStateToNat : EpochLifetime.IoState → Nat
  | .idle => 0
  | .rendering => 1

private def slabStateToNat : EpochLifetime.SlabState → Nat
  | .inUse => 0
  | .retired => 1
  | .freed => 2

private def voiceStateToNat : VoiceAndSwitch.VoiceState → Nat
  | .active => 0
  | .destroyed => 1

private def dhtrActionToNat : WireValidate.DhtrAction → Nat
  | .reject => 0
  | .orientation => 1
  | .recenter => 2

private def asioStateToNat : FrontendProtocols.AsioPumpState → Nat
  | .idle => 0
  | .prepared => 1
  | .running => 2
  | .disposing => 3

structure Session where
  ctrl : ControlRing.State
  cur : CircularCursor.State
  ep : EpochLifetime.State
  cap : EpochLifetime.CaptureState
  xa2 : VoiceAndSwitch.Xa2State
  hs : VoiceAndSwitch.HotSwitchState
  wasapi : FrontendProtocols.WasapiState
  asio : FrontendProtocols.AsioState
  midi : FrontendProtocols.MidiState
  xa2q : PoolAndQueue.QueueState
  rtCmd : RtRings.CmdRingState
  rtSpsc : RtRings.SpscState
  rtVq : RtRings.VoiceQueueState
  sapi : UpperStateMachines.SapiState

private def initSession : Session :=
  { ctrl := ControlRing.init 2
    cur := CircularCursor.init 4 1
    ep := EpochLifetime.init 4
    cap := EpochLifetime.captureInit 4 16
    xa2 := VoiceAndSwitch.xa2Init 4 32
    hs := VoiceAndSwitch.hsInit 4 48000
    wasapi := FrontendProtocols.wasapiInit 2 16
    asio := FrontendProtocols.asioInit 8
    midi := FrontendProtocols.midiInit 4 32
    xa2q := PoolAndQueue.queueInit
    rtCmd := RtRings.cmdRingInit 1024
    rtSpsc := RtRings.spscInit 16384
    rtVq := RtRings.vqInit 128
    sapi := UpperStateMachines.sapiInit }

private def fmtCtrl (tag : String) (s : ControlRing.State) : String :=
  s!"{tag} {s.writePos} {s.readPos} {dbToNat s.doorbell} {prodPcToNat s.prodPc} {consPcToNat s.consPc} {s.doorbellWakes} {s.packetsSent}"

private def fmtCur (tag : String) (s : CircularCursor.State) : String :=
  s!"{tag} {s.playPos} {s.lockedStart} {s.lockedLen} {boolTo01 s.isLocked} {s.cursorWraps} {s.safeLockCommits}"

private def fmtEp (tag : String) (s : EpochLifetime.State) : String :=
  s!"{tag} {s.publishedEpoch} {s.completedEpoch} {ioStateToNat s.ioState} {s.ioEpoch} {slabStateToNat s.slabState} {s.retiredAtEpoch}"

private def fmtCap (tag : String) (s : EpochLifetime.CaptureState) : String :=
  s!"{tag} {s.writeOffset} {s.readOffset} {s.overrunCount} {s.producedBytes}"

private def fmtXa2 (tag : String) (s : VoiceAndSwitch.Xa2State) : String :=
  s!"{tag} {voiceStateToNat s.sourceState} {voiceStateToNat s.submixState} {boolTo01 s.routesToSubmix} {s.queued} {s.processedCount}"

private def fmtHs (tag : String) (s : VoiceAndSwitch.HotSwitchState) : String :=
  s!"{tag} {boolTo01 s.unitRunning} {s.configuredRate} {s.pendingRate} {s.reconfigCount} {s.lastMixedRate} {boolTo01 s.inCallback}"

private def fmtWasapi (tag : String) (s : FrontendProtocols.WasapiState) : String :=
  s!"{tag} {s.written} {s.played} {boolTo01 s.running} {boolTo01 s.eventSignaled} {s.eventsSignaled}"

private def fmtAsio (tag : String) (s : FrontendProtocols.AsioState) : String :=
  s!"{tag} {asioStateToNat s.pumpState} {s.activeBuf} {boolTo01 s.hostInCallback} {s.hostBuf} {s.switchesCompleted}"

private def fmtMidi (tag : String) (s : FrontendProtocols.MidiState) : String :=
  s!"{tag} {boolTo01 s.started} {s.queueLen} {boolTo01 s.inSysEx} {s.droppedCount} {s.totalIngested}"

private def fmtXa2q (s : PoolAndQueue.QueueState) (delta : Nat) : String :=
  s!"{s.queued} {s.watermark} {s.totalEnqueued} {s.totalCompleted} {s.totalFlushed} {delta}"

private def handleLine (sess : Session) (line : String) : Session × Option String :=
  let toks := (line.trimAscii.toString.splitOn " ").filter (· ≠ "") |>.toArray
  if toks.isEmpty then
    (sess, some "")
  else
    match toks[0]! with
    | "quit" => (sess, none)
    | "ping" => (sess, some "pong")

    -- Area 1a: ControlRing stateful + byte-ring drain step
    | "ctrl_init" =>
      match toks[1]? >>= parseNat? with
      | some cap =>
        let st := ControlRing.init cap
        ({ sess with ctrl := st }, some (fmtCtrl "ok" st))
      | none => (sess, some "error bad_args")
    | "ctrl_prod_write" =>
      match ControlRing.prodWrite sess.ctrl with
      | some st' => ({ sess with ctrl := st' }, some (fmtCtrl "ok" st'))
      | none => (sess, some (fmtCtrl "err" sess.ctrl))
    | "ctrl_prod_check" =>
      match ControlRing.prodCheckDoorbell sess.ctrl with
      | some st' => ({ sess with ctrl := st' }, some (fmtCtrl "ok" st'))
      | none => (sess, some (fmtCtrl "err" sess.ctrl))
    | "ctrl_cons_consume" =>
      match ControlRing.consConsume sess.ctrl with
      | some st' => ({ sess with ctrl := st' }, some (fmtCtrl "ok" st'))
      | none => (sess, some (fmtCtrl "err" sess.ctrl))
    | "ctrl_cons_trysleep" =>
      match ControlRing.consTrySleep sess.ctrl with
      | some st' => ({ sess with ctrl := st' }, some (fmtCtrl "ok" st'))
      | none => (sess, some (fmtCtrl "err" sess.ctrl))
    | "ctrl_cons_setsleep" =>
      match ControlRing.consSetSleep sess.ctrl with
      | some st' => ({ sess with ctrl := st' }, some (fmtCtrl "ok" st'))
      | none => (sess, some (fmtCtrl "err" sess.ctrl))
    | "ctrl_cons_recheck" =>
      match ControlRing.consRecheck sess.ctrl with
      | some st' => ({ sess with ctrl := st' }, some (fmtCtrl "ok" st'))
      | none => (sess, some (fmtCtrl "err" sess.ctrl))
    | "ctrl_cons_wake" =>
      match ControlRing.consWake sess.ctrl with
      | some st' => ({ sess with ctrl := st' }, some (fmtCtrl "ok" st'))
      | none => (sess, some (fmtCtrl "err" sess.ctrl))
    | "ctrl_drain_step" =>
      if toks.size == 5 then
        match parseNat? toks[1]!, parseNat? toks[2]!, parseNat? toks[3]!, parseNat? toks[4]! with
        | some cap, some r, some w, some payload =>
          let res := ControlRing.drainStep cap r w payload
          let resp := match res.action with
            | .idle => s!"idle {res.nextRead} 0 0"
            | .skipWrapPad => s!"wrap {res.nextRead} 0 0"
            | .dispatchPacket rp pb => s!"dispatch {res.nextRead} {rp} {pb}"
            | .dropAndSkip d => s!"drop {res.nextRead} {d} 0"
          (sess, some resp)
        | _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")

    -- Area 1b: DirectSound circular slices, notify crossing & cursor model
    | "ds_lock" =>
      if toks.size == 5 then
        match parseNat? toks[1]!, parseNat? toks[2]!, parseNat? toks[3]!, parseNat? toks[4]! with
        | some buf, some off, some req, some ent =>
          match CircularCursor.computeCircularLockSlices buf off req (ent != 0) with
          | some sl => (sess, some s!"1 {sl.off1} {sl.len1} {sl.off2} {sl.len2}")
          | none => (sess, some "0 0 0 0 0")
        | _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "ds_crossed" =>
      if toks.size == 5 then
        match parseNat? toks[1]!, parseNat? toks[2]!, parseNat? toks[3]!, parseNat? toks[4]! with
        | some prev, some cur, some target, some buf =>
          let b := CircularCursor.circularOffsetCrossed prev cur target buf
          (sess, some (boolTo01 b))
        | _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "cur_init" =>
      if toks.size == 3 then
        match parseNat? toks[1]!, parseNat? toks[2]! with
        | some buf, some lead =>
          let st := CircularCursor.init buf lead
          ({ sess with cur := st }, some (fmtCur "ok" st))
        | _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "cur_advance" =>
      match CircularCursor.advancePlay sess.cur with
      | some st' => ({ sess with cur := st' }, some (fmtCur "ok" st'))
      | none => (sess, some (fmtCur "err" sess.cur))
    | "cur_lock" =>
      if toks.size == 3 then
        match parseNat? toks[1]!, parseNat? toks[2]! with
        | some len, some force =>
          match CircularCursor.beginLockWrite sess.cur len (force != 0) with
          | some st' => ({ sess with cur := st' }, some (fmtCur "ok" st'))
          | none => (sess, some (fmtCur "err" sess.cur))
        | _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "cur_unlock" =>
      match CircularCursor.endLockWrite sess.cur with
      | some st' => ({ sess with cur := st' }, some (fmtCur "ok" st'))
      | none => (sess, some (fmtCur "err" sess.cur))

    -- Area 1c: EpochLifetime & CaptureRing
    | "ep_init" =>
      match toks[1]? >>= parseNat? with
      | some maxEp =>
        let st := EpochLifetime.init maxEp
        ({ sess with ep := st }, some (fmtEp "ok" st))
      | none => (sess, some "error bad_args")
    | "ep_start" =>
      match EpochLifetime.startRender sess.ep with
      | some st' => ({ sess with ep := st' }, some (fmtEp "ok" st'))
      | none => (sess, some (fmtEp "err" sess.ep))
    | "ep_finish" =>
      match EpochLifetime.finishRender sess.ep with
      | some st' => ({ sess with ep := st' }, some (fmtEp "ok" st'))
      | none => (sess, some (fmtEp "err" sess.ep))
    | "ep_retire" =>
      match EpochLifetime.retireSlab sess.ep with
      | some st' => ({ sess with ep := st' }, some (fmtEp "ok" st'))
      | none => (sess, some (fmtEp "err" sess.ep))
    | "ep_reclaim" =>
      match EpochLifetime.reclaimSlab sess.ep with
      | some st' => ({ sess with ep := st' }, some (fmtEp "ok" st'))
      | none => (sess, some (fmtEp "err" sess.ep))
    | "cap_init" =>
      if toks.size == 3 then
        match parseNat? toks[1]!, parseNat? toks[2]! with
        | some c, some mw =>
          let st := EpochLifetime.captureInit c mw
          ({ sess with cap := st }, some (fmtCap "ok" st))
        | _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "cap_prod" =>
      match toks[1]? >>= parseNat? with
      | some n =>
        match EpochLifetime.produceChunk sess.cap n with
        | some st' => ({ sess with cap := st' }, some (fmtCap "ok" st'))
        | none => (sess, some (fmtCap "err" sess.cap))
      | none => (sess, some "error bad_args")
    | "cap_cons" =>
      match toks[1]? >>= parseNat? with
      | some n =>
        match EpochLifetime.consumeChunk sess.cap n with
        | some st' => ({ sess with cap := st' }, some (fmtCap "ok" st'))
        | none => (sess, some (fmtCap "err" sess.cap))
      | none => (sess, some "error bad_args")

    -- Area 2: Cross-boundary binary validators
    | "val_dxhr_v1" =>
      if toks.size == 6 then
        match parseNat? toks[1]!, parseNat? toks[2]!, parseNat? toks[3]!,
              parseNat? toks[4]!, parseNat? toks[5]! with
        | some m, some fsz, some az, some el, some taps =>
          (sess, some (boolTo01 (WireValidate.validateDxhrV1Header m fsz az el taps)))
        | _, _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "val_dxhr_v2" =>
      if toks.size == 8 then
        match parseNat? toks[1]!, parseNat? toks[2]!, parseNat? toks[3]!, parseNat? toks[4]!,
              parseNat? toks[5]!, parseNat? toks[6]!, parseNat? toks[7]! with
        | some m, some ver, some fsz, some sr, some az, some el, some taps =>
          (sess, some (boolTo01 (WireValidate.validateDxhrV2Header m ver fsz sr az el taps)))
        | _, _, _, _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "val_dtts" =>
      if toks.size == 5 then
        match parseNat? toks[1]!, parseNat? toks[2]!, parseNat? toks[3]!, parseNat? toks[4]! with
        | some m, some ver, some status, some payload =>
          (sess, some (boolTo01 (WireValidate.validateDttsResponseHeader m ver status payload)))
        | _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "val_dhtr" =>
      if toks.size == 5 then
        match parseNat? toks[1]!, parseNat? toks[2]!, parseNat? toks[3]!, parseNat? toks[4]! with
        | some len, some m, some ver, some flags =>
          (sess, some s!"{dhtrActionToNat (WireValidate.validateDhtrDatagramHeader len m ver flags)}")
        | _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "val_wbnd" =>
      if toks.size == 13 then
        match parseNat? toks[1]!, parseNat? toks[2]!, parseNat? toks[3]!, parseNat? toks[4]!,
              parseNat? toks[5]!, parseNat? toks[6]!, parseNat? toks[7]!, parseNat? toks[8]!,
              parseNat? toks[9]!, parseNat? toks[10]!, parseNat? toks[11]!, parseNat? toks[12]! with
        | some m, some ver, some fsz, some bOff, some bLen, some mOff, some mLen,
          some wOff, some wLen, some cnt, some elemSz, some cmp =>
          let ok := WireValidate.validateWaveBankHeader m ver fsz bOff bLen mOff mLen
            wOff wLen cnt elemSz (cmp != 0)
          (sess, some (boolTo01 ok))
        | _, _, _, _, _, _, _, _, _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "val_wbnd_slice" =>
      if toks.size == 5 then
        match parseNat? toks[1]!, parseNat? toks[2]!, parseNat? toks[3]!, parseNat? toks[4]! with
        | some fsz, some baseOff, some playOff, some playLen =>
          (sess, some (boolTo01 (WireValidate.validateWaveEntrySlice fsz baseOff playOff playLen)))
        | _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "val_wbnd_name" =>
      if toks.size == 6 then
        match parseNat? toks[1]!, parseNat? toks[2]!, parseNat? toks[3]!,
              parseNat? toks[4]!, parseNat? toks[5]! with
        | some fsz, some nOff, some nLen, some elemSz, some idx =>
          (sess, some (boolTo01 (WireValidate.validateWaveEntryNameSlice fsz nOff nLen elemSz idx)))
        | _, _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")

    -- Area 3: XAudio2VoiceGraph, Send-Graph DAG & AudioHotSwitch
    | "xa2_init" =>
      if toks.size == 3 then
        match parseNat? toks[1]!, parseNat? toks[2]! with
        | some mq, some mp =>
          let st := VoiceAndSwitch.xa2Init mq mp
          ({ sess with xa2 := st }, some (fmtXa2 "ok" st))
        | _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "xa2_submit" =>
      match VoiceAndSwitch.xa2SubmitBuffer sess.xa2 with
      | some st' => ({ sess with xa2 := st' }, some (fmtXa2 "ok" st'))
      | none => (sess, some (fmtXa2 "err" sess.xa2))
    | "xa2_flush" =>
      match VoiceAndSwitch.xa2FlushBuffers sess.xa2 with
      | some st' => ({ sess with xa2 := st' }, some (fmtXa2 "ok" st'))
      | none => (sess, some (fmtXa2 "err" sess.xa2))
    | "xa2_to_submix" =>
      match VoiceAndSwitch.xa2RouteToSubmix sess.xa2 with
      | some st' => ({ sess with xa2 := st' }, some (fmtXa2 "ok" st'))
      | none => (sess, some (fmtXa2 "err" sess.xa2))
    | "xa2_to_master" =>
      match VoiceAndSwitch.xa2RouteToMaster sess.xa2 with
      | some st' => ({ sess with xa2 := st' }, some (fmtXa2 "ok" st'))
      | none => (sess, some (fmtXa2 "err" sess.xa2))
    | "xa2_tick" =>
      match VoiceAndSwitch.xa2ProcessTick sess.xa2 with
      | some st' => ({ sess with xa2 := st' }, some (fmtXa2 "ok" st'))
      | none => (sess, some (fmtXa2 "err" sess.xa2))
    | "xa2_destroy_submix" =>
      match VoiceAndSwitch.xa2DestroySubmix sess.xa2 with
      | some st' => ({ sess with xa2 := st' }, some (fmtXa2 "ok" st'))
      | none => (sess, some (fmtXa2 "err" sess.xa2))
    | "xa2_destroy_source" =>
      match VoiceAndSwitch.xa2DestroySource sess.xa2 with
      | some st' => ({ sess with xa2 := st' }, some (fmtXa2 "ok" st'))
      | none => (sess, some (fmtXa2 "err" sess.xa2))
    | "dag_edge" =>
      if toks.size == 5 then
        match parseNat? toks[1]!, parseNat? toks[2]!, parseNat? toks[3]!, parseNat? toks[4]! with
        | some sStage, some dStage, some sAct, some dAct =>
          let ok := VoiceAndSwitch.sendEdgeAllowed sStage dStage (sAct != 0) (dAct != 0)
          (sess, some (boolTo01 ok))
        | _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "hs_init" =>
      if toks.size == 3 then
        match parseNat? toks[1]!, parseNat? toks[2]! with
        | some ms, some rate =>
          let st := VoiceAndSwitch.hsInit ms rate
          ({ sess with hs := st }, some (fmtHs "ok" st))
        | _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "hs_enter" =>
      match VoiceAndSwitch.hsEnterCallback sess.hs with
      | some st' => ({ sess with hs := st' }, some (fmtHs "ok" st'))
      | none => (sess, some (fmtHs "err" sess.hs))
    | "hs_exit" =>
      match VoiceAndSwitch.hsExitCallback sess.hs with
      | some st' => ({ sess with hs := st' }, some (fmtHs "ok" st'))
      | none => (sess, some (fmtHs "err" sess.hs))
    | "hs_req" =>
      match toks[1]? >>= parseNat? with
      | some rate =>
        match VoiceAndSwitch.hsRequestSwitch sess.hs rate with
        | some st' => ({ sess with hs := st' }, some (fmtHs "ok" st'))
        | none => (sess, some (fmtHs "err" sess.hs))
      | none => (sess, some "error bad_args")
    | "hs_pause" =>
      match VoiceAndSwitch.hsPauseForSwitch sess.hs with
      | some st' => ({ sess with hs := st' }, some (fmtHs "ok" st'))
      | none => (sess, some (fmtHs "err" sess.hs))
    | "hs_complete" =>
      match VoiceAndSwitch.hsCompleteSwitchBarrier sess.hs with
      | some st' => ({ sess with hs := st' }, some (fmtHs "ok" st'))
      | none => (sess, some (fmtHs "err" sess.hs))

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

    -- Area 14: Semantic Lowering SSOT (EfxSchema, EaxLowering, SpatialAndCoreAudio, PeripheralSemantics)
    | "efx_sanitize_reverb" =>
      if toks.size == 15 then
        match parseInt? toks[1]!, parseInt? toks[2]!, parseInt? toks[3]!, parseInt? toks[4]!,
              parseInt? toks[5]!, parseInt? toks[6]!, parseInt? toks[7]!, parseInt? toks[8]!,
              parseInt? toks[9]!, parseInt? toks[10]!, parseInt? toks[11]!, parseInt? toks[12]!,
              parseInt? toks[13]!, parseNat? toks[14]! with
        | some d, some df, some g, some gh, some gl, some dt, some dhf,
          some rg, some rd, some lg, some ld, some aa, some rr, some lim =>
          let r := EfxSchema.sanitizeReverbIr d df g gh gl dt dhf rg rd lg ld aa rr lim
          (sess, some s!"{r.densityMilli} {r.diffusionMilli} {r.gainMilli} {r.gainHfMilli} {r.gainLfMilli} {r.decayTimeMs} {r.decayHfRatioMilli} {r.reflGainMilli} {r.reflDelayUs} {r.lateGainMilli} {r.lateDelayUs} {r.airAbsMilli} {r.roomRolloffMilli} {r.decayHfLimit}")
        | _, _, _, _, _, _, _, _, _, _, _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "efx_sanitize_echo" =>
      if toks.size == 7 then
        match parseInt? toks[1]!, parseInt? toks[2]!, parseInt? toks[3]!, parseInt? toks[4]!,
              parseInt? toks[5]!, parseInt? toks[6]! with
        | some dl, some lrd, some dmp, some fb, some spr, some g =>
          let r := EfxSchema.sanitizeEchoIr dl lrd dmp fb spr g
          (sess, some s!"{r.delayUs} {r.lrDelayUs} {r.dampingMilli} {r.feedbackMilli} {r.spreadMilli} {r.gainMilli}")
        | _, _, _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "efx_sanitize_mod" =>
      if toks.size == 9 then
        match parseNat? toks[1]!, parseNat? toks[2]!, parseInt? toks[3]!, parseInt? toks[4]!,
              parseInt? toks[5]!, parseInt? toks[6]!, parseInt? toks[7]!, parseInt? toks[8]! with
        | some isFl, some tri, some ph, some rt, some dp, some fb, some dl, some g =>
          let r := EfxSchema.sanitizeModIr (isFl != 0) tri ph rt dp fb dl g
          (sess, some s!"{r.triangleWave} {r.phaseDeg} {r.rateMilliHz} {r.depthMilli} {r.feedbackMilli} {r.delayUs} {r.gainMilli}")
        | _, _, _, _, _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "efx_sanitize_comp" =>
      if toks.size == 7 then
        match parseNat? toks[1]!, parseInt? toks[2]!, parseInt? toks[3]!, parseInt? toks[4]!,
              parseInt? toks[5]!, parseInt? toks[6]! with
        | some on, some att, some rel, some thr, some rat, some mk =>
          let r := EfxSchema.sanitizeCompressorIr on att rel thr rat mk
          (sess, some s!"{r.onOff} {r.attackUs} {r.releaseUs} {r.threshCentiDb} {r.ratioCenti} {r.makeupMilli}")
        | _, _, _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "eax_mb_gain" =>
      if toks.size == 3 then
        match parseInt? toks[1]!, parseNat? toks[2]! with
        | some mb, some maxM => (sess, some s!"{EaxLowering.mbToGainMilli mb maxM}")
        | _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "eax_mb_gain_micro" =>
      if toks.size == 3 then
        match parseInt? toks[1]!, parseNat? toks[2]! with
        | some mb, some maxM => (sess, some s!"{EaxLowering.mbToGainMicro mb maxM}")
        | _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "eax_lower_reverb" =>
      if toks.size == 17 then
        match parseInt? toks[1]!, parseInt? toks[2]!, parseInt? toks[3]!, parseInt? toks[4]!,
              parseInt? toks[5]!, parseInt? toks[6]!, parseInt? toks[7]!, parseInt? toks[8]!,
              parseInt? toks[9]!, parseInt? toks[10]!, parseInt? toks[11]!, parseInt? toks[12]!,
              parseInt? toks[13]!, parseNat? toks[14]!, parseNat? toks[15]!, parseInt? toks[16]! with
        | some lr, some lrh, some lrl, some lrf, some lrv, some aa, some es, some df,
          some dt, some dhf, some rd, some ld, some rr, some fl, some ues, some dOv =>
          let r := EaxLowering.lowerEaxReverbIr lr lrh lrl lrf lrv aa es df dt dhf rd ld rr fl (ues != 0) dOv
          (sess, some s!"{r.densityMilli} {r.diffusionMilli} {r.gainMilli} {r.gainHfMilli} {r.gainLfMilli} {r.decayTimeMs} {r.decayHfRatioMilli} {r.reflGainMilli} {r.reflDelayUs} {r.lateGainMilli} {r.lateDelayUs} {r.airAbsMilli} {r.roomRolloffMilli} {r.decayHfLimit}")
        | _, _, _, _, _, _, _, _, _, _, _, _, _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "eax_env_preset" =>
      match toks[1]? >>= parseNat? with
      | some env =>
        let p := EaxLowering.lookupEaxEnvPreset env
        (sess, some s!"{p.roomMb} {p.roomHfMb} {p.envSizeMilli} {p.diffusionMilli} {p.decayTimeMs} {p.decayHfRatioMilli} {p.reflMb} {p.reflDelayUs} {p.reverbMb} {p.reverbDelayUs} {p.airAbsMb} {p.densityMilli}")
      | none => (sess, some "error bad_args")
    | "eax10_buf_mix" =>
      match toks[1]? >>= parseInt? with
      | some m => (sess, some s!"{EaxLowering.lowerEax10BufferMixMilli m}")
      | none => (sess, some "error bad_args")
    | "eax_source_lower" =>
      if toks.size == 13 then
        match parseInt? toks[1]!, parseInt? toks[2]!, parseInt? toks[3]!, parseInt? toks[4]!,
              parseInt? toks[5]!, parseInt? toks[6]!, parseInt? toks[7]!, parseInt? toks[8]!,
              parseInt? toks[9]!, parseInt? toks[10]!, parseInt? toks[11]!, parseInt? toks[12]! with
        | some ld, some ldh, some lr, some lrh, some lob, some loc, some lex,
          some odr, some orr, some ovh, some aa, some rr =>
          let r := EaxLowering.lowerEaxSourceParams ld ldh lr lrh lob loc lex odr orr ovh aa rr
          (sess, some s!"{r.directGainMicro} {r.roomSendGainMilli} {r.directHfGainMilli} {r.roomHfGainMilli} {r.coneOuterGainHfMilli} {r.airAbsMilli} {r.roomRolloffMilli}")
        | _, _, _, _, _, _, _, _, _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "eax45_session" =>
      if toks.size == 4 then
        match parseInt? toks[1]!, parseInt? toks[2]!, parseInt? toks[3]! with
        | some v, some ms, some mf =>
          let s := EaxLowering.sanitizeEax45Session v ms mf
          (sess, some s!"{boolTo01 s.valid} {s.version} {s.maxActiveSends} {s.macroFxMilli}")
        | _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "eax45_slot_gain" =>
      if toks.size == 3 then
        match parseInt? toks[1]!, parseInt? toks[2]! with
        | some lv, some lo => (sess, some s!"{EaxLowering.computeEax45SlotGainMilli lv lo}")
        | _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "eax45_send_gain" =>
      if toks.size == 4 then
        match parseInt? toks[1]!, parseInt? toks[2]!, parseInt? toks[3]! with
        | some ls, some lo, some le => (sess, some s!"{EaxLowering.computeEax45SendGainMilli ls lo le}")
        | _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "eax_lower_eq" =>
      if toks.size == 11 then
        match parseInt? toks[1]!, parseInt? toks[2]!, parseInt? toks[3]!, parseInt? toks[4]!,
              parseInt? toks[5]!, parseInt? toks[6]!, parseInt? toks[7]!, parseInt? toks[8]!,
              parseInt? toks[9]!, parseInt? toks[10]! with
        | some lg, some lc, some m1g, some m1c, some m1w, some m2g, some m2c, some m2w, some hg, some hc =>
          let r := EaxLowering.lowerEaxEqualizerIr lg lc m1g m1c m1w m2g m2c m2w hg hc
          (sess, some s!"{r.lowGainMilli} {r.lowCutHz} {r.mid1GainMilli} {r.mid1CenterHz} {r.mid1WidthMilli} {r.mid2GainMilli} {r.mid2CenterHz} {r.mid2WidthMilli} {r.highGainMilli} {r.highCutHz}")
        | _, _, _, _, _, _, _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "eax_lower_autowah" =>
      if toks.size == 5 then
        match parseInt? toks[1]!, parseInt? toks[2]!, parseInt? toks[3]!, parseInt? toks[4]! with
        | some att, some rel, some res, some pk =>
          let r := EaxLowering.lowerEaxAutoWahIr att rel res pk
          (sess, some s!"{r.attackUs} {r.releaseUs} {r.resonanceCenti} {r.peakGainMicro}")
        | _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "eax_lower_ringmod" =>
      if toks.size == 4 then
        match parseInt? toks[1]!, parseInt? toks[2]!, parseNat? toks[3]! with
        | some fr, some hp, some wv =>
          let r := EaxLowering.lowerEaxRingModIr fr hp wv
          (sess, some s!"{r.freqMilliHz} {r.hpCutHz} {r.waveform} {r.unipolarAm}")
        | _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "eax_lower_fshift" =>
      if toks.size == 4 then
        match parseInt? toks[1]!, parseNat? toks[2]!, parseNat? toks[3]! with
        | some fr, some dl, some dr =>
          let r := EaxLowering.lowerEaxFreqShifterIr fr dl dr
          (sess, some s!"{r.freqMilliHz} {r.packedDirs}")
        | _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "eax_env_scale" =>
      if toks.size == 9 then
        match parseInt? toks[1]!, parseInt? toks[2]!, parseInt? toks[3]!, parseInt? toks[4]!,
              parseInt? toks[5]!, parseInt? toks[6]!, parseInt? toks[7]!, parseNat? toks[8]! with
        | some os, some ns, some dm, some rd, some vd, some rm, some vm, some fl =>
          let r := EaxLowering.scaleEaxReverbByEnvSize os ns dm rd vd rm vm fl
          (sess, some s!"{r.decayTimeMs} {r.reflDelayUs} {r.reverbDelayUs} {r.reflMb} {r.reverbMb}")
        | _, _, _, _, _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "eax30_lower_reverb" =>
      if toks.size == 18 then
        match parseInt? toks[1]!, parseInt? toks[2]!, parseInt? toks[3]!, parseInt? toks[4]!,
              parseInt? toks[5]!, parseInt? toks[6]!, parseInt? toks[7]!, parseInt? toks[8]!,
              parseInt? toks[9]!, parseInt? toks[10]!, parseInt? toks[11]!, parseInt? toks[12]!,
              parseInt? toks[13]!, parseInt? toks[14]!, parseInt? toks[15]!, parseInt? toks[16]!,
              parseNat? toks[17]! with
        | some lr, some lrh, some lrl, some lrf, some lrv, some aa, some es, some df,
          some dt, some dhf, some dlf, some rd, some ld, some ed, some md, some rr, some fl =>
          let r := EaxLowering.lowerEax30ReverbIr lr lrh lrl lrf lrv aa es df dt dhf dlf rd ld ed md rr fl
          (sess, some s!"{r.densityMilli} {r.diffusionMilli} {r.gainMilli} {r.gainHfMilli} {r.gainLfMilli} {r.decayTimeMs} {r.decayHfRatioMilli} {r.reflGainMilli} {r.reflDelayUs} {r.lateGainMilli} {r.lateDelayUs} {r.airAbsMilli} {r.roomRolloffMilli} {r.decayHfLimit}")
        | _, _, _, _, _, _, _, _, _, _, _, _, _, _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "eax_src_filter" =>
      if toks.size == 9 then
        match parseInt? toks[1]!, parseInt? toks[2]!, parseInt? toks[3]!, parseInt? toks[4]!,
              parseInt? toks[5]!, parseInt? toks[6]!, parseInt? toks[7]!, parseInt? toks[8]! with
        | some dhf, some rhf, some lob, some obl, some loc, some ocl, some lex, some exl =>
          let r := EaxLowering.computeEaxSourceFilterParams dhf rhf lob obl loc ocl lex exl
          (sess, some s!"{r.directLpGainHfMilli} {r.roomLpGainHfMilli}")
        | _, _, _, _, _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "eax45_slot_lock" =>
      if toks.size == 3 then
        match parseNat? toks[1]!, parseNat? toks[2]! with
        | some lk, some isL =>
          (sess, some (boolTo01 (EaxLowering.eax45SlotWriteAllowed (lk != 0) (isL != 0))))
        | _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "eax_src_3d_factors" =>
      if toks.size == 6 then
        match parseInt? toks[1]!, parseInt? toks[2]!, parseInt? toks[3]!, parseInt? toks[4]!, parseNat? toks[5]! with
        | some lr, some sr, some ld, some sd, some ver =>
          let r := EaxLowering.computeEaxSource3dFactors lr sr ld sd ver
          (sess, some s!"{r.effectiveRolloffMilli} {r.effectiveDopplerMilli}")
        | _, _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "eax50_speaker_mix" =>
      if toks.size == 9 then
        match parseInt? toks[1]!, parseInt? toks[2]!, parseInt? toks[3]!, parseInt? toks[4]!,
              parseInt? toks[5]!, parseInt? toks[6]!, parseInt? toks[7]!, parseInt? toks[8]! with
        | some fl, some fr, some c, some lfe, some rl, some rr, some sl, some sr =>
          let m := EaxLowering.computeEax50SpeakerGainPanMilli fl fr c lfe rl rr sl sr
          (sess, some s!"{m.gainMilli} {m.panMilli}")
        | _, _, _, _, _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "xa2_reverb" =>
      if toks.size == 14 then
        match parseInt? toks[1]!, parseInt? toks[2]!, parseInt? toks[3]!, parseInt? toks[4]!,
              parseInt? toks[5]!, parseInt? toks[6]!, parseInt? toks[7]!, parseInt? toks[8]!,
              parseInt? toks[9]!, parseInt? toks[10]!, parseInt? toks[11]!, parseInt? toks[12]!,
              parseNat? toks[13]! with
        | some wd, some dn, some ld, some heq, some rm, some rhf, some rfg, some rvg,
          some rfd, some rvd, some dt, some rfq, some dlf =>
          let x := EaxLowering.lowerXa2ReverbIr wd dn ld heq rm rhf rfg rvg rfd rvd dt rfq (dlf != 0)
          (sess, some s!"{x.reverb.densityMilli} {x.reverb.diffusionMilli} {x.reverb.gainMilli} {x.reverb.gainHfMilli} {x.reverb.decayTimeMs} {x.reverb.decayHfRatioMilli} {x.reverb.reflGainMilli} {x.reverb.reflDelayUs} {x.reverb.lateGainMilli} {x.reverb.lateDelayUs} {x.hfRefHz} {x.wetGainMilli}")
        | _, _, _, _, _, _, _, _, _, _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "sp_flip_z_bits" =>
      match toks[1]? >>= parseNat? with
      | some bits => (sess, some s!"{SpatialAndCoreAudio.flipZFloat32Bits bits}")
      | none => (sess, some "error bad_args")
    | "sp_dist_gain" =>
      if toks.size == 6 then
        match parseNat? toks[1]!, parseNat? toks[2]!, parseNat? toks[3]!, parseNat? toks[4]!, parseNat? toks[5]! with
        | some m, some d, some r, some mx, some ro =>
          (sess, some s!"{SpatialAndCoreAudio.computeDistanceGainMicro m d r mx ro}")
        | _, _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "sp_doppler" =>
      if toks.size == 5 then
        match parseInt? toks[1]!, parseInt? toks[2]!, parseInt? toks[3]!, parseInt? toks[4]! with
        | some sp, some fac, some vl, some vs =>
          (sess, some s!"{SpatialAndCoreAudio.computeDopplerPitchNano sp fac vl vs}")
        | _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "sp_downmix" =>
      match toks[1]? >>= parseNat? with
      | some ch =>
        let w := SpatialAndCoreAudio.lookupDownmixWeights ch
        (sess, some s!"{w.frontNano} {w.centerNano} {w.lfeNano} {w.rearNano} {w.sideNano} {w.backCenterNano}")
      | none => (sess, some "error bad_args")
    | "sp_auhal_period" =>
      if toks.size == 4 then
        match parseNat? toks[1]!, parseNat? toks[2]!, parseNat? toks[3]! with
        | some req, some guard, some bt =>
          (sess, some s!"{SpatialAndCoreAudio.negotiateAuhalPeriodFrames req (guard != 0) (bt != 0)}")
        | _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "sp_wasapi_gp" =>
      if toks.size == 8 then
        match parseNat? toks[1]!, parseNat? toks[2]!, parseNat? toks[3]!, parseNat? toks[4]!,
              parseNat? toks[5]!, parseNat? toks[6]!, parseNat? toks[7]! with
        | some m, some p, some l, some r, some hc, some sc, some mt =>
          let gp := SpatialAndCoreAudio.computeWasapiGainPanMilli m p l r (hc != 0) (sc != 0) (mt != 0)
          (sess, some s!"{gp.gainMilli} {gp.panMilli}")
        | _, _, _, _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "sp_mat_gp" =>
      if toks.size == 4 then
        match parseNat? toks[1]!, parseNat? toks[2]!, parseNat? toks[3]! with
        | some l, some r, some mx =>
          let gp := SpatialAndCoreAudio.computeMatrixGainPanMilli l r mx
          (sess, some s!"{gp.gainMilli} {gp.panMilli}")
        | _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "sp_wasapi_pitch" =>
      if toks.size == 3 then
        match parseNat? toks[1]!, parseNat? toks[2]! with
        | some tr, some br => (sess, some s!"{SpatialAndCoreAudio.computeWasapiPitchRatioMicro tr br}")
        | _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "periph_dls_vol" =>
      if toks.size == 3 then
        match parseInt? toks[1]!, parseInt? toks[2]! with
        | some w, some g => (sess, some s!"{PeripheralSemantics.clampDlsSynthVolumeCenti w g}")
        | _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "periph_dmus_time" =>
      if toks.size == 3 then
        match parseNat? toks[1]!, parseNat? toks[2]! with
        | some mt, some bpm => (sess, some s!"{PeripheralSemantics.dmusMusicTimeToMicros mt bpm}")
        | _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "periph_dmus_inv_time" =>
      if toks.size == 3 then
        match parseNat? toks[1]!, parseNat? toks[2]! with
        | some us, some bpm => (sess, some s!"{PeripheralSemantics.dmusMicrosToMusicTime us bpm}")
        | _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "periph_sapi_delta" =>
      if toks.size == 5 then
        match parseInt? toks[1]!, parseInt? toks[2]!, parseInt? toks[3]!, parseInt? toks[4]! with
        | some b, some d, some lo, some hi =>
          (sess, some s!"{PeripheralSemantics.applySapiXmlDelta b d lo hi}")
        | _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "periph_dmus_atten" =>
      match toks[1]? >>= parseInt? with
      | some mb => (sess, some s!"{PeripheralSemantics.dmusAttenMbToWinmmVol mb}")
      | none => (sess, some "error bad_args")
    | "periph_sapi_wpm" =>
      match toks[1]? >>= parseInt? with
      | some r => (sess, some s!"{PeripheralSemantics.sapiRateToSayWpm r}")
      | none => (sess, some "error bad_args")
    | "periph_asio_sample" =>
      match toks[1]? >>= parseInt? with
      | some s => (sess, some s!"{PeripheralSemantics.asioScaleSampleNanoToInt32 s}")
      | none => (sess, some "error bad_args")
    | "val_ctrl_pkt" =>
      if toks.size == 4 then
        match parseNat? toks[1]!, parseNat? toks[2]!, parseNat? toks[3]! with
        | some op, some pb, some vid =>
          (sess, some (boolTo01 (WireValidate.validateControlPacketPayload op pb vid)))
        | _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "val_efx_ids" =>
      if toks.size == 4 then
        match parseNat? toks[1]!, parseNat? toks[2]!, parseNat? toks[3]! with
        | some op, some i1, some i2 =>
          (sess, some (boolTo01 (WireValidate.validateEfxCommandIds op i1 i2)))
        | _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "val_voice_efx_slots" =>
      if toks.size == 10 then
        match parseNat? toks[1]!, parseNat? toks[2]!, parseNat? toks[3]!, parseNat? toks[4]!,
              parseNat? toks[5]!, parseNat? toks[6]!, parseNat? toks[7]!, parseNat? toks[8]!,
              parseNat? toks[9]! with
        | some d, some s0, some s1, some s2, some s3, some f0, some f1, some f2, some f3 =>
          (sess, some (boolTo01 (WireValidate.validateVoiceEfxSlots d s0 s1 s2 s3 f0 f1 f2 f3)))
        | _, _, _, _, _, _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "plan_batch_drain" =>
      if toks.size == 5 then
        match parseNat? toks[1]!, parseNat? toks[2]!, parseNat? toks[3]!, parseNat? toks[4]! with
        | some p, some ls, some d, some cap =>
          (sess, some s!"{WireValidate.planBatchSafeDrainCount p ls d cap}")
        | _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "x3d_defaults" =>
      match toks[1]? >>= parseNat? with
      | some nd =>
        let v := SpatialAndCoreAudio.x3dDefaultVolumeGainMilli nd
        let lfe := SpatialAndCoreAudio.x3dDefaultLfeGainMilli nd
        let lpfd := SpatialAndCoreAudio.x3dDefaultLpfDirectMilli nd
        let lpfr := SpatialAndCoreAudio.x3dDefaultLpfReverbMilli nd
        let rev := SpatialAndCoreAudio.x3dDefaultReverbGainMilli nd
        (sess, some s!"{v} {lfe} {lpfd} {lpfr} {rev}")
      | none => (sess, some "error bad_args")
    | "x3d_lerp_seg" =>
      if toks.size == 7 then
        match parseNat? toks[1]!, parseNat? toks[2]!, parseNat? toks[3]!, parseNat? toks[4]!,
              parseNat? toks[5]!, parseNat? toks[6]! with
        | some d0, some v0, some d1, some v1, some nd, some mv =>
          (sess, some s!"{SpatialAndCoreAudio.x3dLerpCurveSegmentMilli d0 v0 d1 v1 nd mv}")
        | _, _, _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "x3d_cone_lpf" =>
      match toks[1]? >>= parseNat? with
      | some c => (sess, some s!"{SpatialAndCoreAudio.x3dCombineConeLpfMilli c}")
      | none => (sess, some "error bad_args")
    | "x3d_combine_gain" =>
      if toks.size == 4 then
        match parseNat? toks[1]!, parseNat? toks[2]!, parseNat? toks[3]! with
        | some b, some f, some m =>
          (sess, some s!"{SpatialAndCoreAudio.x3dCombineGainMilli b f m}")
        | _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "x3d_eval_cone" =>
      if toks.size == 7 then
        match parseNat? toks[1]!, parseNat? toks[2]!, parseNat? toks[3]!, parseNat? toks[4]!,
              parseNat? toks[5]!, parseNat? toks[6]! with
        | some a, some i, some o, some iv, some ov, some mv =>
          (sess, some s!"{SpatialAndCoreAudio.x3dEvalConeMilli a i o iv ov mv}")
        | _, _, _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "x3d_doppler" =>
      if toks.size == 5 then
        match parseInt? toks[1]!, parseInt? toks[2]!, parseInt? toks[3]!, parseInt? toks[4]! with
        | some c, some ds, some vl, some ve =>
          (sess, some s!"{SpatialAndCoreAudio.x3dComputeDopplerMilli c ds vl ve}")
        | _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "x3d_delay" =>
      if toks.size == 4 then
        match parseInt? toks[1]!, parseNat? toks[2]!, parseNat? toks[3]! with
        | some p, some isL, some isR =>
          (sess, some s!"{SpatialAndCoreAudio.x3dComputeRelativeDelayMicro p (isL != 0) (isR != 0)}")
        | _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "x3d_role" =>
      if toks.size == 4 then
        match parseNat? toks[1]!, parseNat? toks[2]!, parseNat? toks[3]! with
        | some mask, some slot, some dstCh =>
          (sess, some s!"{SpatialAndCoreAudio.x3dSpeakerRoleForSlotFlat mask slot dstCh}")
        | _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "x3d_inner_spread" =>
      if toks.size == 4 then
        match parseNat? toks[1]!, parseNat? toks[2]!, parseNat? toks[3]! with
        | some d, some ir, some ia =>
          (sess, some s!"{SpatialAndCoreAudio.x3dComputeInnerSpreadMilli d ir ia}")
        | _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "x3d_lfe_az" =>
      match toks[1]? >>= parseNat? with
      | some az => (sess, some (boolTo01 (SpatialAndCoreAudio.x3dIsDedicatedLfeAzimuth az)))
      | none => (sess, some "error bad_args")
    | "x3d_ch_rad_w" =>
      if toks.size == 3 then
        match parseNat? toks[1]!, parseNat? toks[2]! with
        | some d, some r =>
          (sess, some s!"{SpatialAndCoreAudio.x3dComputeChannelRadiusWeightMilli d r}")
        | _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "x3d_slot_gain" =>
      if toks.size == 11 then
        match parseNat? toks[1]!, parseNat? toks[2]!, parseNat? toks[3]!, parseNat? toks[4]!,
              parseNat? toks[5]!, parseNat? toks[6]!, parseNat? toks[7]!, parseNat? toks[8]!,
              parseInt? toks[9]!, parseInt? toks[10]! with
        | some role, some fl, some hLfe, some hSur, some dg, some lb, some rb, some lfe, some p, some f =>
          (sess, some s!"{SpatialAndCoreAudio.x3dComputeSpeakerSlotGainMilli role fl (hLfe != 0) (hSur != 0) dg lb rb lfe p f}")
        | _, _, _, _, _, _, _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "x3d_init_mask" =>
      if toks.size == 3 then
        match parseNat? toks[1]!, parseInt? toks[2]! with
        | some mask, some spd =>
          (sess, some s!"{SpatialAndCoreAudio.x3dResolveInitMask mask spd}")
        | _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "x3d_write_guards" =>
      if toks.size == 5 then
        match parseNat? toks[1]!, parseNat? toks[2]!, parseNat? toks[3]!, parseNat? toks[4]! with
        | some fl, some sc, some dc, some hc =>
          let wm := boolTo01 (SpatialAndCoreAudio.x3dShouldWriteMatrix fl sc dc)
          let wd := boolTo01 (SpatialAndCoreAudio.x3dShouldWriteDelay fl dc)
          let wa := boolTo01 (SpatialAndCoreAudio.x3dShouldWriteEmitterAngle fl (hc != 0))
          (sess, some s!"{wm} {wd} {wa}")
        | _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "x3d_glue" =>
      if toks.size == 9 then
        match parseNat? toks[1]!, parseNat? toks[2]!, parseNat? toks[3]!, parseNat? toks[4]!,
              parseNat? toks[5]!, parseNat? toks[6]!, parseInt? toks[7]!, parseNat? toks[8]! with
        | some mask, some role, some lfeM, some fl, some kind, some nd, some spd, some ptrBits =>
          let sur := boolTo01 (SpatialAndCoreAudio.x3dHasSurroundSpeakers mask)
          let isL := boolTo01 (SpatialAndCoreAudio.x3dRoleIsLeft role)
          let isR := boolTo01 (SpatialAndCoreAudio.x3dRoleIsRight role)
          let lfeSlot := SpatialAndCoreAudio.x3dComputeDedicatedLfeSlotGainMilli role lfeM
          let scW := boolTo01 (SpatialAndCoreAudio.x3dShouldWriteFlaggedOutput fl kind)
          let segM := boolTo01 (SpatialAndCoreAudio.x3dCurveSegmentMatches nd lfeM)
          let sanS := SpatialAndCoreAudio.x3dSanitizeSpeedOfSoundMm spd
          let initV := SpatialAndCoreAudio.x3dValidateInitArgs ((ptrBits &&& 1) != 0) mask spd
          let calcV := boolTo01 (SpatialAndCoreAudio.x3dValidateCalcArgs
            ((ptrBits &&& 1) != 0) ((ptrBits &&& 2) != 0)
            ((ptrBits &&& 4) != 0) ((ptrBits &&& 8) != 0))
          (sess, some s!"{sur} {isL} {isR} {lfeSlot} {scW} {segM} {sanS} {initV} {calcV}")
        | _, _, _, _, _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "ds_lock_overlap" =>
      if toks.size == 6 then
        match parseNat? toks[1]!, parseNat? toks[2]!, parseNat? toks[3]!, parseNat? toks[4]!, parseNat? toks[5]! with
        | some b, some oa, some la, some ob, some lb =>
          (sess, some (boolTo01 (CircularCursor.locksOverlapCircular b oa la ob lb)))
        | _, _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "ds_notify_safe" =>
      if toks.size == 7 then
        match parseNat? toks[1]!, parseNat? toks[2]!, parseNat? toks[3]!, parseNat? toks[4]!,
              parseNat? toks[5]!, parseNat? toks[6]! with
        | some pr, some cu, some tg, some b, some lp, some pl =>
          (sess, some (boolTo01 (CircularCursor.notifyOffsetCrossedSafe pr cu tg b (lp != 0) (pl != 0))))
        | _, _, _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "ds_cap_cursors" =>
      if toks.size == 5 then
        match parseNat? toks[1]!, parseNat? toks[2]!, parseNat? toks[3]!, parseNat? toks[4]! with
        | some rc, some ba, some b, some cap =>
          let c := CircularCursor.computeCaptureCursorsFlat rc ba b (cap != 0)
          (sess, some s!"{c.capturePos} {c.readPos}")
        | _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "ds_combine_pan" =>
      if toks.size == 3 then
        match parseInt? toks[1]!, parseInt? toks[2]! with
        | some sp, some pp =>
          let m := EaxLowering.combineDsPanGainMilli sp pp
          (sess, some s!"{m.gainMilli} {m.panMilli}")
        | _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "ds_p1_buf_flags" =>
      if toks.size == 7 then
        match parseNat? toks[1]!, parseNat? toks[2]!, parseNat? toks[3]!, parseNat? toks[4]!,
              parseNat? toks[5]!, parseNat? toks[6]! with
        | some d8, some pr, some fl, some bb, some ba, some bps =>
          (sess, some s!"{CircularCursor.validateDsBufferDescFlags (d8 != 0) (pr != 0) fl bb ba bps}")
        | _, _, _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "ds_p1_qi_play_fmt" =>
      if toks.size == 10 then
        match parseNat? toks[1]!, parseNat? toks[2]!, parseNat? toks[3]!, parseNat? toks[4]!,
              parseNat? toks[5]!, parseNat? toks[6]!, parseNat? toks[7]!, parseNat? toks[8]!,
              parseNat? toks[9]! with
        | some d8, some pr, some bf, some rk, some r1, some r2, some pf, some ext, some alloc =>
          let qi := boolTo01 (CircularCursor.resolveDsBufferQi (d8 != 0) (pr != 0) bf rk)
          let pl := boolTo01 (CircularCursor.validateDsPlayFlags (pr != 0) bf r1 r2 pf)
          let gf := CircularCursor.planDsGetFormat (ext != 0) (r1 == 0) alloc (r2 == 0)
          (sess, some s!"{qi} {pl} {boolTo01 gf.ok} {gf.copyBytes} {gf.writtenBytes}")
        | _, _, _, _, _, _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "ds_p1_3d" =>
      if toks.size == 11 then
        match parseNat? toks[1]!, parseNat? toks[2]!, parseNat? toks[3]!, parseNat? toks[4]!,
              parseInt? toks[5]!, parseInt? toks[6]!, parseInt? toks[7]!, parseInt? toks[8]!,
              parseInt? toks[9]!, parseInt? toks[10]! with
        | some ap, some ic, some oc, some md, some mn, some mx, some cv, some df, some dp, some ro =>
          let va := boolTo01 (CircularCursor.validateDs3dApply ap)
          let vb := boolTo01 (CircularCursor.validateDs3dBufferScalars ic oc md mn mx cv)
          let vl := boolTo01 (CircularCursor.validateDs3dListenerScalars df dp ro)
          (sess, some s!"{va} {vb} {vl}")
        | _, _, _, _, _, _, _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "ds_p1_fx_cap" =>
      if toks.size == 11 then
        match parseNat? toks[1]!, parseNat? toks[2]!, parseNat? toks[3]!, parseNat? toks[4]!,
              parseNat? toks[5]!, parseNat? toks[6]!, parseNat? toks[7]!, parseNat? toks[8]!,
              parseNat? toks[9]!, parseNat? toks[10]! with
        | some bmask, some ec, some cl, some sz, some fl, some r1, some bb, some ba, some fxc, some kd =>
          let pre := CircularCursor.validateSetFxPreconditions
            ((bmask &&& 1) != 0) ((bmask &&& 2) != 0) ((bmask &&& 4) != 0) ((bmask &&& 8) != 0)
            ec ((bmask &&& 16) != 0) ((bmask &&& 32) != 0)
          let desc := CircularCursor.classifyDsEffectDesc sz 36 fl r1 0 (kd != 0)
          let acq := CircularCursor.validateAcquireResources
            ((bmask &&& 1) != 0) ((bmask &&& 2) != 0) ((bmask &&& 64) != 0)
            fl ec cl ((bmask &&& 32) != 0)
          let cap := CircularCursor.validateDsCaptureCreate fl bb ba fxc ((bmask &&& 16) != 0)
          (sess, some s!"{pre} {desc} {acq} {cap}")
        | _, _, _, _, _, _, _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "dsfx_i3dl2_preset" =>
      match toks[1]? >>= parseNat? with
      | some pr =>
        let p := EaxLowering.lookupI3dl2EnvPreset pr
        (sess, some s!"{p.roomMb} {p.roomHfMb} {p.decayTimeMs} {p.decayHfRatioMilli} {p.reflMb} {p.reflDelayUs} {p.reverbMb} {p.reverbDelayUs} {p.diffusionMilli} {p.densityMilli}")
      | none => (sess, some "error bad_args")
    | "dsfx_validate_core" =>
      if toks.size == 11 then
        match parseNat? toks[1]!, parseNat? toks[2]!, parseInt? toks[3]!, parseInt? toks[4]!,
              parseInt? toks[5]!, parseInt? toks[6]!, parseInt? toks[7]!, parseInt? toks[8]!,
              parseInt? toks[9]!, parseInt? toks[10]! with
        | some gr, some gw, some wd, some dp, some fb, some fr, some dl, some ph, some gDb, some hz =>
          let vg := boolTo01 (EaxLowering.validateDsfxGargleParams gr gw)
          let vc := boolTo01 (EaxLowering.validateDsfxChorusParams wd dp fb fr gw dl ph)
          let vf := boolTo01 (EaxLowering.validateDsfxFlangerParams wd dp fb fr gw dl ph)
          let ve := boolTo01 (EaxLowering.validateDsfxEchoParams wd fb dl dl ph)
          let vd := boolTo01 (EaxLowering.validateDsfxDistortionParams gDb wd hz hz hz)
          let vco := boolTo01 (EaxLowering.validateDsfxCompressorParams gDb dl 200000 gDb 300 4000)
          let vpe := boolTo01 (EaxLowering.validateDsfxParamEqParams hz 1200 gDb)
          let vwr := boolTo01 (EaxLowering.validateDsfxWavesReverbParams gDb gDb 1000000 500)
          (sess, some s!"{vg} {vc} {vf} {ve} {vd} {vco} {vpe} {vwr}")
        | _, _, _, _, _, _, _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "dsfx_validate_i3dl2" =>
      if toks.size == 13 then
        match parseInt? toks[1]!, parseInt? toks[2]!, parseInt? toks[3]!, parseInt? toks[4]!,
              parseInt? toks[5]!, parseInt? toks[6]!, parseInt? toks[7]!, parseInt? toks[8]!,
              parseInt? toks[9]!, parseInt? toks[10]!, parseInt? toks[11]!, parseInt? toks[12]! with
        | some rm, some rhf, some rr, some dt, some dhf, some rf,
          some rfd, some rv, some rvd, some df, some dn, some hfr =>
          (sess, some (boolTo01 (EaxLowering.validateDsfxI3dl2ReverbParams rm rhf rr dt dhf rf rfd rv rvd df dn hfr)))
        | _, _, _, _, _, _, _, _, _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "dsfx_lower_new" =>
      if toks.size == 11 then
        match parseInt? toks[1]!, parseInt? toks[2]!, parseInt? toks[3]!, parseInt? toks[4]!,
              parseInt? toks[5]!, parseNat? toks[6]!, parseNat? toks[7]!,
              parseInt? toks[8]!, parseInt? toks[9]!, parseInt? toks[10]! with
        | some lUs, some rUs, some fb, some pan, some wd, some gr, some gw, some wIn, some wMix, some peBw =>
          let ec := EaxLowering.lowerDsfxEchoIr lUs rUs fb pan wd
          let ga := EaxLowering.lowerDsfxGargleIr gr gw
          let wr := EaxLowering.lowerDsfxWavesReverbIr wIn wMix 1500 500
          let pe := EaxLowering.lowerDsfxParamEqIr 1000 peBw wIn
          (sess, some s!"{ec.delayUs} {ec.lrDelayUs} {ec.spreadMilli} {ga.rateHz} {ga.waveform} {wr.gainMilli} {wr.lateGainMilli} {pe.mid1WidthMilli} {pe.mid1GainMilli}")
        | _, _, _, _, _, _, _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "ds_b123_ctrl" =>
      if toks.size == 10 then
        match parseNat? toks[1]!, parseNat? toks[2]!, parseInt? toks[3]!, parseNat? toks[4]!,
              parseNat? toks[5]!, parseNat? toks[6]!, parseNat? toks[7]!, parseNat? toks[8]!,
              parseNat? toks[9]! with
        | some bm, some spk, some vMb, some freq, some playP, some sz, some fl, some pKind, some pId =>
          let ta := CircularCursor.stepDsoundTryAddRef 1 spk ((bm &&& 1) != 0)
          let ir := CircularCursor.stepDsoundInternalRelease spk
          let dv := CircularCursor.validateDsVolume ((bm &&& 2) != 0) vMb
          let dp := CircularCursor.validateDsPan ((bm &&& 2) != 0) vMb
          let fr := CircularCursor.resolveDsFrequency ((bm &&& 4) != 0) ((bm &&& 8) != 0) ((bm &&& 2) != 0) freq 44100
          let wl := CircularCursor.computeFallbackWriteLead playP sz 4 ((bm &&& 16) != 0)
          let st := CircularCursor.composeDsStatusFlags ((bm &&& 4) != 0) ((bm &&& 16) != 0) ((bm &&& 32) != 0)
          let lk := CircularCursor.validateDsLockArgs ((bm &&& 4) != 0) ((bm &&& 8) != 0) fl true true ((bm &&& 1) != 0) ((bm &&& 2) != 0)
          let sk := CircularCursor.validateDsSeekPos ((bm &&& 4) != 0) ((bm &&& 8) != 0) playP sz 4
          let qs := EaxLowering.queryEaxPropSupport pKind pId
          let ax := EaxLowering.planVoiceAuxSendSlot (pKind % 5) 4 (freq % 1500) (sz % 1500)
          (sess, some s!"{boolTo01 ta.ok} {ta.nextTotalRef} {ir.nextTotalRef} {boolTo01 ir.shouldDestroy} {boolTo01 (CircularCursor.validateDsSpeakerConfig spk)} {dv} {dp} {fr.status} {fr.nextFreq} {wl} {st} {lk} {sk.status} {sk.frameOffset} {qs} {boolTo01 ax.emit} {ax.nextSendIdx} {ax.inlineFlagBit}")
        | _, _, _, _, _, _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "ds_b123_cap_dmo" =>
      if toks.size == 10 then
        match parseNat? toks[1]!, parseNat? toks[2]!, parseNat? toks[3]!, parseNat? toks[4]!,
              parseNat? toks[5]!, parseNat? toks[6]!, parseNat? toks[7]!, parseNat? toks[8]!,
              parseNat? toks[9]! with
        | some w, some r, some cap, some bpf, some bm, some sIdx, some fl, some stg, some maxO =>
          let cc := CircularCursor.stepCaptureRingConsume w r cap bpf
          let dt := CircularCursor.stepDmoSetType ((bm &&& 1) != 0) ((bm &&& 2) != 0) ((bm &&& 4) != 0) sIdx fl ((bm &&& 8) != 0) ((bm &&& 16) != 0)
          let ds := CircularCursor.stepDmoStreamOutput ((bm &&& 2) != 0) ((bm &&& 4) != 0) stg maxO bpf ((bm &&& 32) != 0) fl
          let di := CircularCursor.planDmoInPlaceProcess ((bm &&& 32) != 0) stg fl ((bm &&& 2) != 0) ((bm &&& 4) != 0) bpf
          let dw := CircularCursor.validateDmoWaveFormat (if (bm &&& 1) != 0 then 3 else 1) (if (bm &&& 2) != 0 then 2 else 1) 48000 (if (bm &&& 1) != 0 then 32 else 16) bpf (48000 * bpf) false ((bm &&& 1) != 0)
          (sess, some s!"{boolTo01 cc.valid} {cc.alignedReadOff} {cc.toReadBytes} {dt.code} {boolTo01 dt.commitFormat} {ds.code} {ds.copyBytes} {ds.nextStagedBytes} {ds.outStatus} {boolTo01 ds.discardInPlace} {di.code} {di.frames} {boolTo01 dw}")
        | _, _, _, _, _, _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "ds_b4_residual" =>
      if toks.size == 11 then
        match parseNat? toks[1]!, parseNat? toks[2]!, parseNat? toks[3]!, parseNat? toks[4]!,
              parseInt? toks[5]!, parseNat? toks[6]!, parseNat? toks[7]!, parseInt? toks[8]!,
              parseNat? toks[9]!, parseNat? toks[10]! with
        | some bm, some fl, some dfMicro, some freq, some spkId, some prop, some sIdx, some pdUs,
          some dUs, some maxD =>
          let cl := boolTo01 (CircularCursor.validateDsCaptureLockArgs fl ((bm &&& 1) != 0) ((bm &&& 2) != 0) ((bm &&& 4) != 0) ((bm &&& 8) != 0))
          let cs := CircularCursor.composeDsCaptureStatusFlags ((bm &&& 1) != 0) ((bm &&& 2) != 0)
          let am := boolTo01 (CircularCursor.validateDsCaptureFxAecMode fl)
          let ast := CircularCursor.resolveDsCaptureFxAecStatus ((bm &&& 1) != 0)
          let eg := boolTo01 (CircularCursor.validateDsEnumeratedGuidSlot fl 16)
          let sos := CircularCursor.computeDsSpeedOfSoundMm dfMicro
          let pr := CircularCursor.computeDsPitchRatioMicro freq 48000
          let mt := boolTo01 (CircularCursor.shouldMuteDs3dAtMaxDist ((bm &&& 4) != 0) dfMicro freq)
          let nc := boolTo01 (CircularCursor.validateDs3dOrientationNonCollinear dfMicro)
          let sv := boolTo01 (CircularCursor.validateEax45SpeakerId spkId)
          let si := CircularCursor.clampEax45SpeakerIdx spkId
          let ps := CircularCursor.resolveEax45PrimarySlot fl
          let fp := boolTo01 (CircularCursor.validateEax45FxPropIndex prop)
          let ms := CircularCursor.clampEax45MaxSends fl
          let pi := CircularCursor.stepDmoProcessInput sIdx ((bm &&& 1) != 0) ((bm &&& 2) != 0) ((bm &&& 4) != 0) ((bm &&& 8) != 0)
          let sz := CircularCursor.computeDmoSizeInfo sIdx ((bm &&& 1) != 0) ((bm &&& 2) != 0) ((bm &&& 4) != 0) fl
          let ist := CircularCursor.computeDmoInputStatus sIdx ((bm &&& 1) != 0) ((bm &&& 8) != 0)
          let clat := CircularCursor.computeDmoCompressorLatencyHns pdUs
          let rd := CircularCursor.computeDmoRingDelayFrames dUs 48000 maxD 65536
          let fb := CircularCursor.clampDmoFeedbackMilli pdUs ((bm &&& 16) != 0)
          (sess, some s!"{cl} {cs} {am} {ast} {eg} {sos} {pr} {mt} {nc} {sv} {si} {ps} {fp} {ms} {pi} {sz.code} {sz.minSize} {sz.align} {ist.code} {ist.flags} {clat} {rd} {fb}")
        | _, _, _, _, _, _, _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "ds_b5_final" =>
      if toks.size == 10 then
        match parseNat? toks[1]!, parseNat? toks[2]!, parseNat? toks[3]!, parseNat? toks[4]!,
              parseNat? toks[5]!, parseNat? toks[6]!, parseNat? toks[7]!, parseNat? toks[8]!,
              parseNat? toks[9]! with
        | some bm, some refs, some ep, some seq, some acc, some st, some now, some pKind, some pId =>
          let acq := CircularCursor.stepDsSessionAcquire refs ((bm &&& 1) != 0)
          let rel := CircularCursor.stepDsSessionRelease refs
          let pt := boolTo01 (CircularCursor.validateDsPoolTransition ((bm &&& 1) != 0) ((bm &&& 2) != 0))
          let ce := boolTo01 (CircularCursor.shouldAcceptCursorSlotState ep seq)
          let pa := CircularCursor.stepPrimaryClockAccum acc st now ((bm &&& 4) != 0)
          let pp := CircularCursor.resolvePrimaryClockOnPlay acc st now ((bm &&& 4) != 0)
          let si := boolTo01 (CircularCursor.validateDmoStreamIndex (refs % 3))
          let ti := CircularCursor.validateDmoSupportedTypeIndex (refs % 3) (ep % 4)
          let ct := CircularCursor.validateDmoCurrentTypeQuery (refs % 3) ((bm &&& 1) != 0) ((bm &&& 2) != 0)
          let lk := CircularCursor.stepDmoLock ((bm &&& 8) != 0) refs
          let em := EaxLowering.eaxPropMinPayloadBytes pKind pId
          let ev := boolTo01 (EaxLowering.validateEaxPropPayloadSize pKind pId now)
          (sess, some s!"{boolTo01 acq.ok} {acq.nextRefs} {boolTo01 acq.resetPools} {rel.nextRefs} {boolTo01 rel.callClose} {pt} {ce} {pa} {pp.nextAccumMs} {pp.nextStartMs} {si} {ti} {ct} {boolTo01 lk.shouldEnter} {boolTo01 lk.shouldLeave} {lk.nextDepth} {em} {ev}")
        | _, _, _, _, _, _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "oal_b1_core" =>
      if toks.size == 10 then
        match parseNat? toks[1]!, parseNat? toks[2]!, parseInt? toks[3]!, parseNat? toks[4]!,
              parseNat? toks[5]!, parseNat? toks[6]!, parseNat? toks[7]!, parseNat? toks[8]!,
              parseNat? toks[9]! with
        | some bm, some id, some nVal, some w, some r, some cap, some bpf, some req, some chE =>
          let oid := boolTo01 (OpenAlAndDspBounds.validateOalObjectId id 1 64)
          let gc := OpenAlAndDspBounds.validateOalGenCount nVal 16 ((bm &&& 1) != 0)
          let ar := OpenAlAndDspBounds.stepOalAttachRef id ((bm &&& 2) != 0)
          let db := OpenAlAndDspBounds.validateOalDeleteBuffer id 1 64 (req % 4) ((bm &&& 1) != 0)
          let dr := OpenAlAndDspBounds.validateOalDeleteResource id 1 64 ((bm &&& 1) != 0) ((bm &&& 4) != 0)
          let le := OpenAlAndDspBounds.latchOalError (id % 3) (0xA001 + (req % 5))
          let dopen := OpenAlAndDspBounds.stepOalDeviceOpen ((bm &&& 1) != 0) ((bm &&& 2) != 0)
          let cop := boolTo01 (OpenAlAndDspBounds.validateOalCaptureOpen (nVal * 1000) (Int.ofNat req) ((bm &&& 1) != 0) ((bm &&& 2) != 0))
          let cav := OpenAlAndDspBounds.computeOalCaptureAvailableSamples w r cap bpf
          let crd := OpenAlAndDspBounds.stepOalCaptureSamples w r cap bpf req
          let lbOk := boolTo01 (OpenAlAndDspBounds.validateOalLoopbackFormat (nVal * 1000) chE (0x1400 + (id % 9)))
          let adp := OpenAlAndDspBounds.validateOalAdpcmBlockAlign ((bm &&& 8) != 0) (id % 4) req
          (sess, some s!"{oid} {gc} {ar} {db} {dr} {le} {boolTo01 dopen.ok} {boolTo01 dopen.callSessionOpen} {cop} {cav} {boolTo01 crd.ok} {crd.alignedReadOff} {crd.firstLen} {crd.secondLen} {crd.nextReadOff} {lbOk} {boolTo01 adp.valid} {adp.samplesPerBlock} {adp.blockAlign}")
        | _, _, _, _, _, _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "oal_b2_state" =>
      if toks.size == 10 then
        match parseNat? toks[1]!, parseNat? toks[2]!, parseNat? toks[3]!, parseNat? toks[4]!,
              parseNat? toks[5]!, parseNat? toks[6]!, parseNat? toks[7]!, parseInt? toks[8]!,
              parseInt? toks[9]! with
        | some bm, some st, some op, some fc, some qi, some ds, some ls, some v1, some v2 =>
          let bda := OpenAlAndDspBounds.validateOalBufferDataArgs v1 v2 ((bm &&& 1) != 0) ((bm &&& 2) != 0) (op % 8)
          let lp := OpenAlAndDspBounds.validateOalLoopPoints (ds % 3) v1 v2 fc
          let dm := OpenAlAndDspBounds.oalMapDistanceModel (if op == 0 then 0 else 0xD000 + op)
          let ss := OpenAlAndDspBounds.stepOalSourceState (0x1011 + (st % 4)) (op % 6) ((bm &&& 4) != 0)
          let sbb := OpenAlAndDspBounds.validateOalSourceBufferBind (0x1011 + (st % 4)) qi 1 64 ((bm &&& 1) != 0)
          let qb := OpenAlAndDspBounds.validateOalQueueBuffers ((bm &&& 8) != 0) (ds % 3) fc qi 128
          let pr := OpenAlAndDspBounds.computeOalProcessedCount ((bm &&& 16) != 0) qi fc ds ls (ds + qi) ((bm &&& 4) != 0) (ds + 2) ls
          let rs := OpenAlAndDspBounds.resolveOalSourceState ((bm &&& 16) != 0) (0x1011 + (st % 4)) ds ls (op % 5)
          let sp := OpenAlAndDspBounds.resolveOalLoopbackLoopSpan ((bm &&& 8) != 0) qi ds fc
          let rp := OpenAlAndDspBounds.stepOalLoopbackReadIndices qi fc
          let lb := OpenAlAndDspBounds.oalLoopbackStep fc qi ds ((bm &&& 1) != 0) (op % 6) ls
          (sess, some s!"{bda} {lp} {boolTo01 dm.valid} {dm.dxcaModel} {ss} {sbb} {qb} {pr} {rs} {sp.startPos} {sp.endPos} {sp.span} {rp.idx0} {rp.idx1} {lb.fifoCount} {lb.queueIdx} {lb.framePos} {boolTo01 lb.seekPending}")
        | _, _, _, _, _, _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "oal_b3_efx" =>
      if toks.size == 7 then
        match parseNat? toks[1]!, parseNat? toks[2]!, parseNat? toks[3]!, parseNat? toks[4]!,
              parseInt? toks[5]!, parseInt? toks[6]! with
        | some kind, some effT, some param, some fltT, some valI, some valM =>
          let ss := boolTo01 (OpenAlAndDspBounds.validateOalSourceScalarMilli kind valM)
          let ls := boolTo01 (OpenAlAndDspBounds.validateOalListenerScalarMilli (kind % 3) valM)
          let et := boolTo01 (OpenAlAndDspBounds.validateOalEffectType effT)
          let ei := OpenAlAndDspBounds.validateOalEffectIntParam effT param valI
          let fp := OpenAlAndDspBounds.validateOalFilterParam fltT param valM
          let ag := boolTo01 (OpenAlAndDspBounds.validateOalAuxSlotGainMilli valM)
          (sess, some s!"{ss} {ls} {et} {ei.code} {ei.clampedVal} {fp} {ag}")
        | _, _, _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "oal_b4_residual" =>
      if toks.size == 10 then
        match parseNat? toks[1]!, parseNat? toks[2]!, parseNat? toks[3]!, parseInt? toks[4]!,
              parseNat? toks[5]!, parseNat? toks[6]!, parseNat? toks[7]!, parseNat? toks[8]!,
              parseNat? toks[9]! with
        | some bm, some effT, some param, some valMicro, some n1, some n2, some n3, some n4,
          some op =>
          let ft := boolTo01 (OpenAlAndDspBounds.validateOalFilterType (n1 % 6))
          let bi := boolTo01 (OpenAlAndDspBounds.validateOalBoolInt (Int.ofNat (n1 % 4) - 1))
          let ef := OpenAlAndDspBounds.validateOalEffectFloatParamMicro effT param valMicro
          let dg := OpenAlAndDspBounds.sanitizeOalDedicatedGainMilli valMicro
          let cr := OpenAlAndDspBounds.stepOalCaptureRunState ((bm &&& 1) != 0) ((bm &&& 2) != 0)
          let cf := OpenAlAndDspBounds.mapOalCaptureFormat n2
          let lr := boolTo01 (OpenAlAndDspBounds.validateOalLoopbackRenderArgs n3 (n1 % 10))
          let la := OpenAlAndDspBounds.stepOalLoopbackAdvance n1 n2 n3 (n3 + n4) ((bm &&& 4) != 0)
          let dp := OpenAlAndDspBounds.stepOalDevicePause ((bm &&& 1) != 0) ((bm &&& 2) != 0)
          let lc := boolTo01 (OpenAlAndDspBounds.validateOalLoopbackContextAttrs ((bm &&& 1) != 0) ((bm &&& 2) != 0) ((bm &&& 4) != 0) (Int.ofNat n2) (0x1500 + (n1 % 8)) (0x1400 + (n1 % 8)))
          let sb := OpenAlAndDspBounds.validateOalSourceBufferBindStream (0x1011 + (op % 4)) (n1 % 70) 1 64 ((bm &&& 1) != 0) ((bm &&& 8) != 0) (n4 % 4)
          let sk := OpenAlAndDspBounds.validateOalSeekTarget ((bm &&& 1) != 0) n1 n4
          let q32 := OpenAlAndDspBounds.packOalSoftLatencyQ32 n1 n2
          let mv := OpenAlAndDspBounds.validateOalMaxVoices n1 64
          let ab := boolTo01 (OpenAlAndDspBounds.validateOalAdpcmDecodedBytes (n3 * 100000))
          let qs := OpenAlAndDspBounds.stepOalQueueShadow (op % 7) (n1 % 32) n2 n3 ((bm &&& 1) != 0) n4 ((bm &&& 2) != 0) (n4 % 5)
          let es := OpenAlAndDspBounds.validateOalEax45SlotSubOp (op % 6) ((bm &&& 1) != 0) ((bm &&& 2) != 0) (Int.ofNat (n1 % 4) - 1)
          let fr := boolTo01 (OpenAlAndDspBounds.shouldForceReattachEaxSlot (n1 % 3) ((bm &&& 1) != 0))
          let sp := OpenAlAndDspBounds.computeOalEaxSendProductMilli n1 n2
          let gk := OpenAlAndDspBounds.resolveOalEffectGuidKind (n1 % 16)
          let eb := boolTo01 (OpenAlAndDspBounds.shouldEmitOalBatch ((bm &&& 1) != 0))
          let bc := OpenAlAndDspBounds.validateOalBatchCount (Int.ofNat (n1 % 5) - 1) ((bm &&& 2) != 0)
          (sess, some s!"{ft} {bi} {ef} {dg} {boolTo01 cr.shouldEmit} {boolTo01 cr.nextRunning} {cf} {lr} {boolTo01 la.wrapped} {boolTo01 la.reachedEnd} {la.nextPosMilli} {boolTo01 dp.shouldTransition} {boolTo01 dp.nextPaused} {lc} {sb} {sk} {q32} {mv} {ab} {qs.fifoCount} {qs.nextSeq} {qs.unqueuedTotal} {boolTo01 qs.optimisticStop} {qs.optimisticStopSeq} {boolTo01 qs.unixQueueCleared} {es} {fr} {sp} {gk} {eb} {bc}")
        | _, _, _, _, _, _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")

    | _ => (sess, some "error unknown_command")

partial def loop (stdin stdout : IO.FS.Stream) (sess : Session) : IO Unit := do
  let line ← stdin.getLine
  if line.isEmpty then
    return ()
  let (sess', resp?) := handleLine sess line
  match resp? with
  | none => return ()
  | some "" => loop stdin stdout sess'
  | some resp =>
    stdout.putStrLn resp
    stdout.flush
    loop stdin stdout sess'

def main : IO Unit := do
  let stdin ← IO.getStdin
  let stdout ← IO.getStdout
  loop stdin stdout initSession
