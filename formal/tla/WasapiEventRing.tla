--------------------------- MODULE WasapiEventRing ----------------------------
EXTENDS Naturals, WasapiEventRingTable

CONSTANTS BufferFrames, MaxTotal, AllowUnsafeOverflow

VARIABLES written, played, running, eventSignaled

vars == <<written, played, running, eventSignaled>>

TypeOK ==
  /\ written \in 0..MaxTotal
  /\ played \in 0..MaxTotal
  /\ running \in BOOLEAN
  /\ eventSignaled \in BOOLEAN

Init ==
  /\ written = 0
  /\ played = 0
  /\ running = FALSE
  /\ eventSignaled = FALSE

StartStream ==
  /\ WasapiRingTransitionAllowed(running, "StartStream")
  /\ running' = WasapiRingNextRunning(running, "StartStream")
  /\ UNCHANGED <<written, played, eventSignaled>>

StopStream ==
  /\ WasapiRingTransitionAllowed(running, "StopStream")
  /\ running' = WasapiRingNextRunning(running, "StopStream")
  /\ UNCHANGED <<written, played, eventSignaled>>

RewindStream ==
  /\ WasapiRingTransitionAllowed(running, "RewindStream")
  /\ written' = 0
  /\ played' = 0
  /\ eventSignaled' = FALSE
  /\ UNCHANGED <<running>>

WriteFrames ==
  /\ written < MaxTotal
  /\ WasapiWriteAllowed(written, played, BufferFrames, AllowUnsafeOverflow)
  /\ written' = written + 1
  /\ UNCHANGED <<played, running, eventSignaled>>

AdvancePlay ==
  /\ WasapiRingTransitionAllowed(running, "AdvancePlay")
  /\ played < MaxTotal
  /\ LET nextPlayed == played + 1
         nextWritten == IF nextPlayed > written THEN nextPlayed ELSE written
     IN /\ played' = nextPlayed
        /\ written' = nextWritten
        /\ eventSignaled' = TRUE
        /\ UNCHANGED <<running>>

ConsumeEvent ==
  /\ eventSignaled
  /\ eventSignaled' = FALSE
  /\ UNCHANGED <<written, played, running>>

Done ==
  /\ played = MaxTotal
  /\ written = MaxTotal
  /\ UNCHANGED vars

Next ==
  \/ StartStream
  \/ StopStream
  \/ RewindStream
  \/ WriteFrames
  \/ AdvancePlay
  \/ ConsumeEvent
  \/ Done

Spec == Init /\ [][Next]_vars

ProgressSpec == Spec /\ WF_vars(AdvancePlay) /\ WF_vars(ConsumeEvent)

PaddingBounded ==
  /\ written >= played
  /\ (written - played) <= BufferFrames

EventuallyDrained ==
  [] ((running /\ written > played) => <> (eventSignaled \/ played = MaxTotal \/ ~running))

================================================================================
