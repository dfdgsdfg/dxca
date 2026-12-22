------------------------- MODULE AudioCircularCursor -------------------------
EXTENDS Naturals, CircularCursorTable

CONSTANTS BufferBytes, LeadBytes, MaxSteps, AllowUnsafeOverlap

VARIABLES playPos, prevPlayPos, totalPlayed, lockedStart, lockedLen, isLocked

vars == <<playPos, prevPlayPos, totalPlayed, lockedStart, lockedLen, isLocked>>

InRangeCircular(pos, start, len) ==
  /\ len > 0
  /\ \/ len >= BufferBytes
     \/ (pos >= start /\ pos < start + len)
     \/ (start + len > BufferBytes /\ pos < (start + len) % BufferBytes)

TypeOK ==
  /\ playPos \in 0..(BufferBytes - 1)
  /\ prevPlayPos \in 0..(BufferBytes - 1)
  /\ totalPlayed \in 0..MaxSteps
  /\ lockedStart \in 0..(BufferBytes - 1)
  /\ lockedLen \in 0..BufferBytes
  /\ isLocked \in BOOLEAN

Init ==
  /\ playPos = 0
  /\ prevPlayPos = 0
  /\ totalPlayed = 0
  /\ lockedStart = 0
  /\ lockedLen = 0
  /\ isLocked = FALSE

AdvancePlay ==
  /\ totalPlayed < MaxSteps
  /\ LET nextPlay == (playPos + 1) % BufferBytes
     IN /\ CircularCursorCanAdvance(isLocked, InRangeCircular(nextPlay, lockedStart, lockedLen), AllowUnsafeOverlap)
        /\ prevPlayPos' = playPos
        /\ playPos' = nextPlay
        /\ totalPlayed' = totalPlayed + 1
        /\ UNCHANGED <<lockedStart, lockedLen, isLocked>>

BeginSafeLock ==
  /\ ~isLocked
  /\ \E len \in 1..(BufferBytes - LeadBytes) :
       /\ lockedStart' = (playPos + LeadBytes) % BufferBytes
       /\ lockedLen' = len
       /\ isLocked' = CircularCursorNextLocked(isLocked, "BeginSafeLock")
       /\ UNCHANGED <<playPos, prevPlayPos, totalPlayed>>

BeginUnsafeOverlapLock ==
  /\ AllowUnsafeOverlap
  /\ ~isLocked
  /\ lockedStart' = playPos
  /\ lockedLen' = 1
  /\ isLocked' = CircularCursorNextLocked(isLocked, "BeginUnsafeOverlapLock")
  /\ UNCHANGED <<playPos, prevPlayPos, totalPlayed>>

EndLock ==
  /\ isLocked
  /\ isLocked' = CircularCursorNextLocked(isLocked, "EndLock")
  /\ lockedLen' = 0
  /\ UNCHANGED <<playPos, prevPlayPos, totalPlayed, lockedStart>>

Done ==
  /\ totalPlayed = MaxSteps
  /\ ~isLocked
  /\ UNCHANGED vars

Next ==
  \/ AdvancePlay
  \/ BeginSafeLock
  \/ BeginUnsafeOverlapLock
  \/ EndLock
  \/ Done

Spec == Init /\ [][Next]_vars

PlayCursorMonotonicModN ==
  (totalPlayed = 0) \/ (playPos = (prevPlayPos + 1) % BufferBytes)

NoReadWhileWriteOverlap ==
  ~(isLocked /\ InRangeCircular(playPos, lockedStart, lockedLen))

=============================================================================
