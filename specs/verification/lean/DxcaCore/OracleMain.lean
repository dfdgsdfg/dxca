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

structure Session where
  ctrl : ControlRing.State
  cur : CircularCursor.State
  ep : EpochLifetime.State
  cap : EpochLifetime.CaptureState
  xa2 : VoiceAndSwitch.Xa2State
  hs : VoiceAndSwitch.HotSwitchState

private def initSession : Session :=
  { ctrl := ControlRing.init 2
    cur := CircularCursor.init 4 1
    ep := EpochLifetime.init 4
    cap := EpochLifetime.captureInit 4 16
    xa2 := VoiceAndSwitch.xa2Init 4 32
    hs := VoiceAndSwitch.hsInit 4 48000 }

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
