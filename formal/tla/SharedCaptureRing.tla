-------------------------- MODULE SharedCaptureRing --------------------------
EXTENDS Naturals

CONSTANTS Capacity, MaxWrite, AllowOverflowCorrupt

VARIABLES writeOffset, readOffset, overrunCount, active

vars == <<writeOffset, readOffset, overrunCount, active>>

UsedBytes(w, r) == w - r

TypeOK ==
  /\ writeOffset \in 0..MaxWrite
  /\ readOffset \in 0..MaxWrite
  /\ overrunCount \in 0..MaxWrite
  /\ active \in BOOLEAN

Init ==
  /\ writeOffset = 0
  /\ readOffset = 0
  /\ overrunCount = 0
  /\ active = TRUE

ProduceChunk(n) ==
  /\ active
  /\ n \in 1..Capacity
  /\ writeOffset + n <= MaxWrite
  /\ LET nextW == writeOffset + n
         usedNext == nextW - readOffset
     IN IF usedNext > Capacity /\ ~AllowOverflowCorrupt
        THEN /\ writeOffset' = nextW
             /\ readOffset' = nextW - Capacity
             /\ overrunCount' = overrunCount + 1
             /\ UNCHANGED <<active>>
        ELSE /\ writeOffset' = nextW
             /\ UNCHANGED <<readOffset, overrunCount, active>>

ConsumeChunk(n) ==
  /\ active
  /\ n \in 1..Capacity
  /\ readOffset + n <= writeOffset
  /\ readOffset' = readOffset + n
  /\ UNCHANGED <<writeOffset, overrunCount, active>>

Done ==
  /\ writeOffset = MaxWrite
  /\ UNCHANGED vars

Next ==
  \/ (\E n \in 1..Capacity : ProduceChunk(n) \/ ConsumeChunk(n))
  \/ Done

Spec == Init /\ [][Next]_vars

ReaderNotAheadOfWriter == readOffset <= writeOffset

NoCaptureRingOverflow == UsedBytes(writeOffset, readOffset) <= Capacity

================================================================================
