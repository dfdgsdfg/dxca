------------------------- MODULE AsioDoubleBufferPump --------------------------
EXTENDS Naturals, AsioPumpTransitionTable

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
  /\ AsioPumpTransitionAllowed(pumpState, "CreateBuffers", hostInCallback)
  /\ pumpState' = AsioPumpNextState(pumpState, "CreateBuffers")
  /\ activeBuf' = 0
  /\ hostBuf' = 0
  /\ UNCHANGED <<hostInCallback, switches>>

StartPump ==
  /\ AsioPumpTransitionAllowed(pumpState, "StartPump", hostInCallback)
  /\ pumpState' = AsioPumpNextState(pumpState, "StartPump")
  /\ UNCHANGED <<activeBuf, hostInCallback, hostBuf, switches>>

BeginBufferSwitch ==
  /\ AsioPumpTransitionAllowed(pumpState, "BeginBufferSwitch", hostInCallback)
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
  /\ AsioPumpTransitionAllowed(pumpState, "StopPump", hostInCallback)
  /\ pumpState' = AsioPumpNextState(pumpState, "StopPump")
  /\ UNCHANGED <<activeBuf, hostInCallback, hostBuf, switches>>

DisposeBuffers ==
  /\ AsioPumpDisposeAllowed(pumpState, hostInCallback, AllowUnsafeDispose)
  /\ pumpState' = AsioPumpNextState(pumpState, "DisposeBuffers")
  /\ UNCHANGED <<activeBuf, hostInCallback, hostBuf, switches>>

FinishDispose ==
  /\ AsioPumpTransitionAllowed(pumpState, "FinishDispose", hostInCallback)
  /\ pumpState' = AsioPumpNextState(pumpState, "FinishDispose")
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
