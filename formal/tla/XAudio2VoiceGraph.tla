-------------------------- MODULE XAudio2VoiceGraph ----------------------------
EXTENDS Naturals, Xa2VoiceGraphTable

CONSTANTS MaxQueue, MaxProcessed, AllowUnsafeDestroy

VARIABLES sourceState, submixState, routesToSubmix, queued, processed

vars == <<sourceState, submixState, routesToSubmix, queued, processed>>

VoiceStates == {"Active", "Destroyed"}

TypeOK ==
  /\ sourceState \in VoiceStates
  /\ submixState \in VoiceStates
  /\ routesToSubmix \in BOOLEAN
  /\ queued \in 0..MaxQueue
  /\ processed \in 0..MaxProcessed

Init ==
  /\ sourceState = "Active"
  /\ submixState = "Active"
  /\ routesToSubmix = FALSE
  /\ queued = 0
  /\ processed = 0

SubmitBuffer ==
  /\ sourceState = "Active"
  /\ queued < MaxQueue
  /\ queued' = queued + 1
  /\ UNCHANGED <<sourceState, submixState, routesToSubmix, processed>>

FlushBuffers ==
  /\ sourceState = "Active"
  /\ queued > 0
  /\ queued' = 0
  /\ UNCHANGED <<sourceState, submixState, routesToSubmix, processed>>

RouteToSubmix ==
  /\ sourceState = "Active"
  /\ submixState = "Active"
  /\ ~routesToSubmix
  /\ routesToSubmix' = TRUE
  /\ UNCHANGED <<sourceState, submixState, queued, processed>>

RouteToMaster ==
  /\ sourceState = "Active"
  /\ routesToSubmix
  /\ routesToSubmix' = FALSE
  /\ UNCHANGED <<sourceState, submixState, queued, processed>>

ProcessTick ==
  /\ sourceState = "Active"
  /\ queued > 0
  /\ processed < MaxProcessed
  /\ queued' = queued - 1
  /\ processed' = processed + 1
  /\ UNCHANGED <<sourceState, submixState, routesToSubmix>>

DestroySubmix ==
  /\ Xa2CanDestroySubmix(submixState, sourceState, routesToSubmix, AllowUnsafeDestroy)
  /\ submixState' = Xa2VoiceNextState(submixState, "DestroySubmix")
  /\ UNCHANGED <<sourceState, routesToSubmix, queued, processed>>

DestroySource ==
  /\ sourceState = "Active"
  /\ sourceState' = Xa2VoiceNextState(sourceState, "DestroySource")
  /\ queued' = 0
  /\ routesToSubmix' = FALSE
  /\ UNCHANGED <<submixState, processed>>

Done ==
  /\ sourceState = "Destroyed"
  /\ submixState = "Destroyed"
  /\ UNCHANGED vars

Next ==
  \/ SubmitBuffer
  \/ FlushBuffers
  \/ RouteToSubmix
  \/ RouteToMaster
  \/ ProcessTick
  \/ DestroySubmix
  \/ DestroySource
  \/ Done

Spec == Init /\ [][Next]_vars

NoDanglingSendTarget ==
  ~(sourceState = "Active" /\ routesToSubmix /\ submixState = "Destroyed")

QueueDepthBounded ==
  queued <= MaxQueue

================================================================================
