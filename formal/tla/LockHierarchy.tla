---------------------------- MODULE LockHierarchy ----------------------------
EXTENDS Naturals, LockHierarchyTable

CONSTANTS AllowInversion

\* Lock levels sourced from formal/tla/generated/LockHierarchyTable.tla.
\* Strict descending acquisition order prevents AB-BA deadlock across all pairs.
VARIABLES held1, wait1, held2, wait2

vars == <<held1, wait1, held2, wait2>>

Locks == LockLevelSet

TypeOK ==
  /\ held1 \subseteq Locks
  /\ held2 \subseteq Locks
  /\ wait1 \in LockWaitSet
  /\ wait2 \in LockWaitSet

Init ==
  /\ held1 = {}
  /\ wait1 = 0
  /\ held2 = {}
  /\ wait2 = 0

CanOrder(held, L) ==
  LockAcquireOrdered(held, L)

Request1(L) ==
  /\ wait1 = 0
  /\ L \notin held1
  /\ (AllowInversion \/ CanOrder(held1, L))
  /\ IF L \notin held2
     THEN /\ held1' = held1 \union {L}
          /\ wait1' = 0
     ELSE /\ held1' = held1
          /\ wait1' = L
  /\ UNCHANGED <<held2, wait2>>

Grant1 ==
  /\ wait1 /= 0
  /\ wait1 \notin held2
  /\ held1' = held1 \union {wait1}
  /\ wait1' = 0
  /\ UNCHANGED <<held2, wait2>>

Release1(L) ==
  /\ wait1 = 0
  /\ L \in held1
  /\ held1' = held1 \ {L}
  /\ UNCHANGED <<wait1, held2, wait2>>

Request2(L) ==
  /\ wait2 = 0
  /\ L \notin held2
  /\ (AllowInversion \/ CanOrder(held2, L))
  /\ IF L \notin held1
     THEN /\ held2' = held2 \union {L}
          /\ wait2' = 0
     ELSE /\ held2' = held2
          /\ wait2' = L
  /\ UNCHANGED <<held1, wait1>>

Grant2 ==
  /\ wait2 /= 0
  /\ wait2 \notin held1
  /\ held2' = held2 \union {wait2}
  /\ wait2' = 0
  /\ UNCHANGED <<held1, wait1>>

Release2(L) ==
  /\ wait2 = 0
  /\ L \in held2
  /\ held2' = held2 \ {L}
  /\ UNCHANGED <<held1, wait1, wait2>>

Next ==
  \/ \E L \in Locks : Request1(L)
  \/ Grant1
  \/ \E L \in Locks : Release1(L)
  \/ \E L \in Locks : Request2(L)
  \/ Grant2
  \/ \E L \in Locks : Release2(L)

Spec == Init /\ [][Next]_vars

MutualExclusion ==
  (held1 \intersect held2) = {}

NoAbbaDeadlock ==
  ~(wait1 \in held2 /\ wait2 \in held1)

================================================================================
