------------------------- MODULE SharedControlRing -------------------------
EXTENDS Naturals, ControlRingTransitionTable

CONSTANTS Capacity, MaxOps, AllowUnsafeSleep

VARIABLES writePos, readPos, doorbell, prodPc, consPc

vars == <<writePos, readPos, doorbell, prodPc, consPc>>

TypeOK ==
  /\ writePos \in 0..MaxOps
  /\ readPos \in 0..MaxOps
  /\ doorbell \in {"Idle", "Awake", "Sleeping"}
  /\ prodPc \in {"Ready", "CheckDoorbell"}
  /\ consPc \in {"Running", "SetSleep", "Recheck", "Asleep"}

Init ==
  /\ writePos = 0
  /\ readPos = 0
  /\ doorbell = "Idle"
  /\ prodPc = "Ready"
  /\ consPc = "Running"

ProdWrite ==
  /\ prodPc = "Ready"
  /\ writePos < MaxOps
  /\ (writePos - readPos) < Capacity
  /\ writePos' = writePos + 1
  /\ prodPc' = "CheckDoorbell"
  /\ UNCHANGED <<readPos, doorbell, consPc>>

ProdCheckDoorbell ==
  /\ prodPc = "CheckDoorbell"
  /\ doorbell' = IF doorbell = "Sleeping" THEN "Awake" ELSE doorbell
  /\ prodPc' = "Ready"
  /\ UNCHANGED <<writePos, readPos, consPc>>

ConsConsume ==
  /\ consPc = "Running"
  /\ writePos > readPos
  /\ readPos' = readPos + 1
  /\ UNCHANGED <<writePos, doorbell, prodPc, consPc>>

ConsTrySleep ==
  /\ consPc = "Running"
  /\ writePos = readPos
  /\ consPc' = ControlRingNextPc("Running", "TrySleep", AllowUnsafeSleep)
  /\ UNCHANGED <<writePos, readPos, doorbell, prodPc>>

ConsSetSleep ==
  /\ consPc = "SetSleep"
  /\ doorbell' = "Sleeping"
  /\ consPc' = DoorbellCommitNextPc(AllowUnsafeSleep)
  /\ UNCHANGED <<writePos, readPos, prodPc>>

ConsRecheck ==
  /\ consPc = "Recheck"
  /\ IF writePos > readPos
       THEN /\ doorbell' = "Awake"
            /\ consPc' = ControlRingNextPc("Recheck", "QueueNonEmpty", AllowUnsafeSleep)
       ELSE /\ doorbell' = doorbell
            /\ consPc' = ControlRingNextPc("Recheck", "QueueEmpty", AllowUnsafeSleep)
  /\ UNCHANGED <<writePos, readPos, prodPc>>

ConsWake ==
  /\ consPc = "Asleep"
  /\ doorbell = "Awake"
  /\ consPc' = ControlRingNextPc("Asleep", "ProdWake", AllowUnsafeSleep)
  /\ doorbell' = "Idle"
  /\ UNCHANGED <<writePos, readPos, prodPc>>

Done ==
  /\ writePos = MaxOps
  /\ readPos = MaxOps
  /\ prodPc = "Ready"
  /\ consPc = "Asleep"
  /\ UNCHANGED vars

LostWakeupStutter ==
  /\ AllowUnsafeSleep
  /\ consPc = "Asleep"
  /\ prodPc = "Ready"
  /\ writePos > readPos
  /\ doorbell = "Sleeping"
  /\ UNCHANGED vars

Next ==
  \/ ProdWrite
  \/ ProdCheckDoorbell
  \/ ConsConsume
  \/ ConsTrySleep
  \/ ConsSetSleep
  \/ ConsRecheck
  \/ ConsWake
  \/ Done
  \/ LostWakeupStutter

Spec == Init /\ [][Next]_vars

FairSpec ==
  /\ Spec
  /\ WF_vars(ConsConsume)
  /\ WF_vars(ConsSetSleep)
  /\ WF_vars(ConsRecheck)
  /\ WF_vars(ConsWake)
  /\ WF_vars(ProdCheckDoorbell)

HeadTailBounded ==
  /\ readPos <= writePos
  /\ (writePos - readPos) <= Capacity

NoSlotOverwrite == (writePos - readPos) <= Capacity

NoLostWakeup ==
  ~(consPc = "Asleep" /\ prodPc = "Ready" /\ writePos > readPos /\ doorbell = "Sleeping")

EventuallyDrained ==
  []((writePos > readPos) ~> (readPos = writePos))

=============================================================================
