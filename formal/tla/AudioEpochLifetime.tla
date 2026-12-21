------------------------- MODULE AudioEpochLifetime -------------------------
EXTENDS Naturals, EpochLifetimeTransitionTable

CONSTANTS MaxEpoch, AllowUnsafeEarlyReclaim, BlockReclaim

VARIABLES publishedEpoch, completedEpoch, ioState, ioEpoch, slabState, retiredAtEpoch

vars == <<publishedEpoch, completedEpoch, ioState, ioEpoch, slabState, retiredAtEpoch>>

TypeOK ==
  /\ publishedEpoch \in 1..MaxEpoch
  /\ completedEpoch \in 0..MaxEpoch
  /\ ioState \in {"Idle", "Rendering"}
  /\ ioEpoch \in 0..MaxEpoch
  /\ slabState \in {"InUse", "Retired", "Freed"}
  /\ retiredAtEpoch \in 0..MaxEpoch

Init ==
  /\ publishedEpoch = 1
  /\ completedEpoch = 0
  /\ ioState = "Idle"
  /\ ioEpoch = 0
  /\ slabState = "InUse"
  /\ retiredAtEpoch = 0

StartRender ==
  /\ ioState = "Idle"
  /\ completedEpoch < MaxEpoch
  /\ ioState' = "Rendering"
  /\ ioEpoch' = IF publishedEpoch > completedEpoch THEN publishedEpoch ELSE completedEpoch + 1
  /\ UNCHANGED <<publishedEpoch, completedEpoch, slabState, retiredAtEpoch>>

FinishRender ==
  /\ ioState = "Rendering"
  /\ completedEpoch' = ioEpoch
  /\ publishedEpoch' = IF publishedEpoch < ioEpoch THEN ioEpoch ELSE publishedEpoch
  /\ ioState' = "Idle"
  /\ UNCHANGED <<ioEpoch, slabState, retiredAtEpoch>>

RetireSlab ==
  /\ slabState = "InUse"
  /\ publishedEpoch < MaxEpoch
  /\ retiredAtEpoch' = publishedEpoch
  /\ publishedEpoch' = publishedEpoch + 1
  /\ slabState' = EpochSlabNextState(slabState, "Retire")
  /\ UNCHANGED <<completedEpoch, ioState, ioEpoch>>

ReclaimSlab ==
  /\ slabState = "Retired"
  /\ ~BlockReclaim
  /\ EpochCanReclaim(retiredAtEpoch, completedEpoch, AllowUnsafeEarlyReclaim)
  /\ slabState' = EpochSlabNextState(slabState, "Reclaim")
  /\ UNCHANGED <<publishedEpoch, completedEpoch, ioState, ioEpoch, retiredAtEpoch>>

Done ==
  /\ ioState = "Idle"
  /\ completedEpoch = MaxEpoch
  /\ slabState # "Retired"
  /\ UNCHANGED vars

BlockedStutter ==
  /\ BlockReclaim
  /\ slabState = "Retired"
  /\ ioState = "Idle"
  /\ UNCHANGED vars

Next ==
  \/ StartRender
  \/ FinishRender
  \/ RetireSlab
  \/ ReclaimSlab
  \/ Done
  \/ BlockedStutter

Spec == Init /\ [][Next]_vars

FairSpec ==
  /\ Spec
  /\ WF_vars(StartRender)
  /\ WF_vars(FinishRender)
  /\ WF_vars(ReclaimSlab)

NoUseAfterFree ==
  ~(slabState = "Freed" /\ ioState = "Rendering" /\ ioEpoch <= retiredAtEpoch)

EventuallyReclaimed ==
  []((slabState = "Retired") ~> (slabState = "Freed"))

=============================================================================
