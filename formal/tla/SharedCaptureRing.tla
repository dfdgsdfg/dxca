-------------------------- MODULE SharedCaptureRing --------------------------
EXTENDS Naturals, CaptureRingTable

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
  /\ overrunCount < MaxWrite
  /\ LET nextW == writeOffset + n
         usedNext == nextW - readOffset
     IN /\ writeOffset' = CaptureRingNextWrite(writeOffset, nextW, readOffset, Capacity, AllowOverflowCorrupt)
        /\ readOffset' = CaptureRingNextRead(readOffset, nextW, Capacity, AllowOverflowCorrupt)
        /\ overrunCount' = CaptureRingNextOverrun(overrunCount, usedNext, Capacity, AllowOverflowCorrupt)
        /\ UNCHANGED <<active>>

ConsumeChunk(n) ==
  /\ active
  /\ n \in 1..Capacity
  /\ readOffset + n <= writeOffset
  /\ readOffset' = readOffset + n
  /\ UNCHANGED <<writeOffset, overrunCount, active>>

Done ==
  /\ (writeOffset = MaxWrite \/ overrunCount = MaxWrite)
  /\ UNCHANGED vars

Next ==
  \/ (\E n \in 1..Capacity : ProduceChunk(n) \/ ConsumeChunk(n))
  \/ Done

Spec == Init /\ [][Next]_vars

ReaderNotAheadOfWriter == readOffset <= writeOffset

NoCaptureRingOverflow == UsedBytes(writeOffset, readOffset) <= Capacity

================================================================================
