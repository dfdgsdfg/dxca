import DxcaCore

open DxcaCore

namespace DxcaCore.Oracle

def parseNat? (s : String) : Option Nat := s.toNat?
def parseInt? (s : String) : Option Int := s.toInt?
def boolTo01 (b : Bool) : String := if b then "1" else "0"

def dbToNat : ControlRing.DoorbellState → Nat
  | .idle => 0
  | .awake => 1
  | .sleeping => 2

def prodPcToNat : ControlRing.ProdPc → Nat
  | .ready => 0
  | .checkDoorbell => 1

def consPcToNat : ControlRing.ConsPc → Nat
  | .running => 0
  | .setSleep => 1
  | .recheck => 2
  | .asleep => 3

def ioStateToNat : EpochLifetime.IoState → Nat
  | .idle => 0
  | .rendering => 1

def slabStateToNat : EpochLifetime.SlabState → Nat
  | .inUse => 0
  | .retired => 1
  | .freed => 2

def voiceStateToNat : VoiceAndSwitch.VoiceState → Nat
  | .active => 0
  | .destroyed => 1

def dhtrActionToNat : WireValidate.DhtrAction → Nat
  | .reject => 0
  | .orientation => 1
  | .recenter => 2

def asioStateToNat : FrontendProtocols.AsioPumpState → Nat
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

def initSession : Session :=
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

def fmtCtrl (tag : String) (s : ControlRing.State) : String :=
  s!"{tag} {s.writePos} {s.readPos} {dbToNat s.doorbell} {prodPcToNat s.prodPc} {consPcToNat s.consPc} {s.doorbellWakes} {s.packetsSent}"

def fmtCur (tag : String) (s : CircularCursor.State) : String :=
  s!"{tag} {s.playPos} {s.lockedStart} {s.lockedLen} {boolTo01 s.isLocked} {s.cursorWraps} {s.safeLockCommits}"

def fmtEp (tag : String) (s : EpochLifetime.State) : String :=
  s!"{tag} {s.publishedEpoch} {s.completedEpoch} {ioStateToNat s.ioState} {s.ioEpoch} {slabStateToNat s.slabState} {s.retiredAtEpoch}"

def fmtCap (tag : String) (s : EpochLifetime.CaptureState) : String :=
  s!"{tag} {s.writeOffset} {s.readOffset} {s.overrunCount} {s.producedBytes}"

def fmtXa2 (tag : String) (s : VoiceAndSwitch.Xa2State) : String :=
  s!"{tag} {voiceStateToNat s.sourceState} {voiceStateToNat s.submixState} {boolTo01 s.routesToSubmix} {s.queued} {s.processedCount}"

def fmtHs (tag : String) (s : VoiceAndSwitch.HotSwitchState) : String :=
  s!"{tag} {boolTo01 s.unitRunning} {s.configuredRate} {s.pendingRate} {s.reconfigCount} {s.lastMixedRate} {boolTo01 s.inCallback}"

def fmtWasapi (tag : String) (s : FrontendProtocols.WasapiState) : String :=
  s!"{tag} {s.written} {s.played} {boolTo01 s.running} {boolTo01 s.eventSignaled} {s.eventsSignaled}"

def fmtAsio (tag : String) (s : FrontendProtocols.AsioState) : String :=
  s!"{tag} {asioStateToNat s.pumpState} {s.activeBuf} {boolTo01 s.hostInCallback} {s.hostBuf} {s.switchesCompleted}"

def fmtMidi (tag : String) (s : FrontendProtocols.MidiState) : String :=
  s!"{tag} {boolTo01 s.started} {s.queueLen} {boolTo01 s.inSysEx} {s.droppedCount} {s.totalIngested}"

def fmtXa2q (s : PoolAndQueue.QueueState) (delta : Nat) : String :=
  s!"{s.queued} {s.watermark} {s.totalEnqueued} {s.totalCompleted} {s.totalFlushed} {delta}"

def unhandledSentinel : String := "__DXCA_ORACLE_UNHANDLED__"

def tryDispatch
    (fn : Session → Array String → Session × Option String)
    (sess : Session) (toks : Array String) : Option (Session × Option String) :=
  let r := fn sess toks
  if r.2 == some unhandledSentinel then none else some r

end DxcaCore.Oracle
