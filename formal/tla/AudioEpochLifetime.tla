------------------------- MODULE AudioEpochLifetime -------------------------
EXTENDS Naturals, EpochLifetimeTransitionTable

CONSTANTS MaxEpoch, AllowUnsafeEarlyReclaim, BlockReclaim

VARIABLES publishedEpoch, completedEpoch, ioState, ioEpoch, slabState, retiredAtEpoch,
          batchOpen, retiredInBatch

vars == <<publishedEpoch, completedEpoch, ioState, ioEpoch, slabState, retiredAtEpoch,
          batchOpen, retiredInBatch>>

TypeOK ==
  /\ publishedEpoch \in 1..MaxEpoch
  /\ completedEpoch \in 0..MaxEpoch
  /\ ioState \in {"Idle", "Rendering"}
  /\ ioEpoch \in 0..MaxEpoch
  /\ slabState \in {"InUse", "Retired", "Freed"}
  /\ retiredAtEpoch \in 0..MaxEpoch
  /\ batchOpen \in BOOLEAN
  /\ retiredInBatch \in BOOLEAN

Init ==
  /\ publishedEpoch = 1
  /\ completedEpoch = 0
  /\ ioState = "Idle"
  /\ ioEpoch = 0
  /\ slabState = "InUse"
  /\ retiredAtEpoch = 0
  /\ batchOpen = FALSE
  /\ retiredInBatch = FALSE

StartRender ==
  /\ ioState = "Idle"
  /\ completedEpoch < MaxEpoch
  /\ ioState' = "Rendering"
  /\ ioEpoch' = IF publishedEpoch > completedEpoch THEN publishedEpoch ELSE completedEpoch + 1
  /\ UNCHANGED <<publishedEpoch, completedEpoch, slabState, retiredAtEpoch, batchOpen, retiredInBatch>>

FinishRender ==
  /\ ioState = "Rendering"
  /\ completedEpoch' = ioEpoch
  /\ publishedEpoch' = IF publishedEpoch < ioEpoch THEN ioEpoch ELSE publishedEpoch
  /\ ioState' = "Idle"
  /\ UNCHANGED <<ioEpoch, slabState, retiredAtEpoch, batchOpen, retiredInBatch>>

BeginBatch ==
  /\ ~batchOpen
  /\ slabState = "InUse"
  /\ batchOpen' = TRUE
  /\ UNCHANGED <<publishedEpoch, completedEpoch, ioState, ioEpoch, slabState, retiredAtEpoch, retiredInBatch>>

EndBatch ==
  /\ batchOpen
  /\ batchOpen' = FALSE
  /\ UNCHANGED <<publishedEpoch, completedEpoch, ioState, ioEpoch, slabState, retiredAtEpoch, retiredInBatch>>

RetireSlab ==
  /\ slabState = "InUse"
  /\ publishedEpoch < MaxEpoch
  /\ retiredAtEpoch' = publishedEpoch
  /\ publishedEpoch' = publishedEpoch + 1
  /\ slabState' = EpochSlabNextState(slabState, "Retire")
  /\ retiredInBatch' = batchOpen
  /\ UNCHANGED <<completedEpoch, ioState, ioEpoch, batchOpen>>

ReclaimSlab ==
  /\ slabState = "Retired"
  /\ ~BlockReclaim
  /\ EpochCanReclaim(retiredAtEpoch, completedEpoch, AllowUnsafeEarlyReclaim)
  /\ (~retiredInBatch \/ ~batchOpen \/ AllowUnsafeEarlyReclaim)
  /\ slabState' = EpochSlabNextState(slabState, "Reclaim")
  /\ UNCHANGED <<publishedEpoch, completedEpoch, ioState, ioEpoch, retiredAtEpoch, batchOpen, retiredInBatch>>

Done ==
  /\ ioState = "Idle"
  /\ completedEpoch = MaxEpoch
  /\ slabState # "Retired"
  /\ ~batchOpen
  /\ UNCHANGED vars

BlockedStutter ==
  /\ BlockReclaim
  /\ slabState = "Retired"
  /\ ioState = "Idle"
  /\ ~batchOpen
  /\ UNCHANGED vars

Next ==
  \/ StartRender
  \/ FinishRender
  \/ BeginBatch
  \/ EndBatch
  \/ RetireSlab
  \/ ReclaimSlab
  \/ Done
  \/ BlockedStutter

Spec == Init /\ [][Next]_vars

FairSpec ==
  /\ Spec
  /\ WF_vars(StartRender)
  /\ WF_vars(FinishRender)
  /\ WF_vars(EndBatch)
  /\ WF_vars(ReclaimSlab)

NoUseAfterFree ==
  ~(slabState = "Freed" /\ ((ioState = "Rendering" /\ ioEpoch <= retiredAtEpoch) \/ (retiredInBatch /\ batchOpen)))

EventuallyReclaimed ==
  []((slabState = "Retired") ~> (slabState = "Freed"))

=============================================================================
