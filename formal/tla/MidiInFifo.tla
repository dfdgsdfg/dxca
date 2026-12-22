------------------------------ MODULE MidiInFifo -------------------------------
EXTENDS Naturals, MidiInFifoTable

CONSTANTS MaxQueue, MaxEvents, AllowUnsafeOverflow

VARIABLES started, queueLen, inSysEx, dropped, totalIngested

vars == <<started, queueLen, inSysEx, dropped, totalIngested>>

TypeOK ==
  /\ started \in BOOLEAN
  /\ queueLen \in 0..MaxEvents
  /\ inSysEx \in BOOLEAN
  /\ dropped \in 0..MaxEvents
  /\ totalIngested \in 0..MaxEvents

Init ==
  /\ started = FALSE
  /\ queueLen = 0
  /\ inSysEx = FALSE
  /\ dropped = 0
  /\ totalIngested = 0

StartMidi ==
  /\ MidiInTransitionAllowed(started, "StartMidi")
  /\ started' = MidiInNextStarted(started, "StartMidi")
  /\ UNCHANGED <<queueLen, inSysEx, dropped, totalIngested>>

StopMidi ==
  /\ MidiInTransitionAllowed(started, "StopMidi")
  /\ started' = MidiInNextStarted(started, "StopMidi")
  /\ UNCHANGED <<queueLen, inSysEx, dropped, totalIngested>>

ResetMidi ==
  /\ MidiInTransitionAllowed(started, "ResetMidi")
  /\ queueLen' = 0
  /\ inSysEx' = FALSE
  /\ UNCHANGED <<started, dropped, totalIngested>>

IngestShort ==
  /\ started
  /\ totalIngested < MaxEvents
  /\ totalIngested' = totalIngested + 1
  /\ IF MidiInShouldDropOnPush(queueLen, MaxQueue, AllowUnsafeOverflow)
     THEN /\ queueLen' = MaxQueue
          /\ dropped' = dropped + 1
          /\ UNCHANGED <<started, inSysEx>>
     ELSE /\ queueLen' = queueLen + 1
          /\ UNCHANGED <<started, inSysEx, dropped>>

IngestSysExStart ==
  /\ started
  /\ ~inSysEx
  /\ inSysEx' = TRUE
  /\ UNCHANGED <<started, queueLen, dropped, totalIngested>>

IngestSysExEnd ==
  /\ started
  /\ inSysEx
  /\ totalIngested < MaxEvents
  /\ inSysEx' = FALSE
  /\ totalIngested' = totalIngested + 1
  /\ IF MidiInShouldDropOnPush(queueLen, MaxQueue, AllowUnsafeOverflow)
     THEN /\ queueLen' = MaxQueue
          /\ dropped' = dropped + 1
          /\ UNCHANGED <<started>>
     ELSE /\ queueLen' = queueLen + 1
          /\ UNCHANGED <<started, dropped>>

PollEvent ==
  /\ queueLen > 0
  /\ queueLen' = queueLen - 1
  /\ UNCHANGED <<started, inSysEx, dropped, totalIngested>>

Done ==
  /\ totalIngested = MaxEvents
  /\ UNCHANGED vars

Next ==
  \/ StartMidi
  \/ StopMidi
  \/ ResetMidi
  \/ IngestShort
  \/ IngestSysExStart
  \/ IngestSysExEnd
  \/ PollEvent
  \/ Done

Spec == Init /\ [][Next]_vars

QueueBounded == queueLen <= MaxQueue

================================================================================
