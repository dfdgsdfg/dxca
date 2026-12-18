------------------------- MODULE AsioDoubleBufferPump --------------------------
EXTENDS Naturals

CONSTANTS MaxSwitches, AllowUnsafeDispose

VARIABLES pumpState, activeBuf, hostInCallback, hostBuf, switches

vars == <<pumpState, activeBuf, hostInCallback, hostBuf, switches>>

PumpStates == {"Idle", "Prepared", "Running", "Disposing"}

TypeOK ==
  /\ pumpState \in PumpStates
  /\ activeBuf \in 0..1
  /\ hostInCallback \in BOOLEAN
  /\ hostBuf \in 0..1
  /\ switches \in 0..MaxSwitches

Init ==
  /\ pumpState = "Idle"
  /\ activeBuf = 0
  /\ hostInCallback = FALSE
  /\ hostBuf = 0
  /\ switches = 0

CreateBuffers ==
  /\ pumpState = "Idle"
  /\ pumpState' = "Prepared"
  /\ activeBuf' = 0
  /\ hostBuf' = 0
  /\ UNCHANGED <<hostInCallback, switches>>

StartPump ==
  /\ pumpState = "Prepared"
  /\ ~hostInCallback
  /\ pumpState' = "Running"
  /\ UNCHANGED <<activeBuf, hostInCallback, hostBuf, switches>>

BeginBufferSwitch ==
  /\ pumpState = "Running"
  /\ ~hostInCallback
  /\ switches < MaxSwitches
  /\ LET nextBuf == 1 - activeBuf
     IN /\ activeBuf' = nextBuf
        /\ hostBuf' = nextBuf
        /\ hostInCallback' = TRUE
        /\ UNCHANGED <<pumpState, switches>>

EndBufferSwitch ==
  /\ hostInCallback
  /\ hostInCallback' = FALSE
  /\ switches' = IF switches < MaxSwitches THEN switches + 1 ELSE switches
  /\ UNCHANGED <<pumpState, activeBuf, hostBuf>>

StopPump ==
  /\ pumpState = "Running"
  /\ ~hostInCallback
  /\ pumpState' = "Prepared"
  /\ UNCHANGED <<activeBuf, hostInCallback, hostBuf, switches>>

DisposeBuffers ==
  /\ (AllowUnsafeDispose \/ (pumpState = "Prepared" /\ ~hostInCallback))
  /\ pumpState \in {"Prepared", "Running"}
  /\ pumpState' = "Disposing"
  /\ UNCHANGED <<activeBuf, hostInCallback, hostBuf, switches>>

FinishDispose ==
  /\ pumpState = "Disposing"
  /\ ~hostInCallback
  /\ pumpState' = "Idle"
  /\ UNCHANGED <<activeBuf, hostInCallback, hostBuf, switches>>

Done ==
  /\ switches = MaxSwitches
  /\ ~hostInCallback
  /\ UNCHANGED vars

Next ==
  \/ CreateBuffers
  \/ StartPump
  \/ BeginBufferSwitch
  \/ EndBufferSwitch
  \/ StopPump
  \/ DisposeBuffers
  \/ FinishDispose
  \/ Done

Spec == Init /\ [][Next]_vars

NoUseDuringDispose ==
  ~(pumpState = "Disposing" /\ hostInCallback)

NoBufferSwitchRace ==
  ~hostInCallback \/ hostBuf = activeBuf

================================================================================
