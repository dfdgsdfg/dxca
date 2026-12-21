------------------------- MODULE EaxDeferredCommit --------------------------
EXTENDS Naturals, EaxDeferredCommitTable

CONSTANTS MaxVal, AllowDeferredLeak

VARIABLES dirtyState, stagedVal, committedVal, dspVal, lastCommittedVal

vars == <<dirtyState, stagedVal, committedVal, dspVal, lastCommittedVal>>

TypeOK ==
  /\ dirtyState \in {"Clean", "Dirty"}
  /\ stagedVal \in 0..MaxVal
  /\ committedVal \in 0..MaxVal
  /\ dspVal \in 0..MaxVal
  /\ lastCommittedVal \in 0..MaxVal

Init ==
  /\ dirtyState = "Clean"
  /\ stagedVal = 0
  /\ committedVal = 0
  /\ dspVal = 0
  /\ lastCommittedVal = 0

SetDeferred(v) ==
  /\ v \in 0..MaxVal
  /\ stagedVal' = v
  /\ dirtyState' = EaxDeferredNextState(dirtyState, "SetDeferred")
  /\ IF EaxDeferredPublishesLive(dirtyState, "SetDeferred", AllowDeferredLeak)
       THEN /\ committedVal' = v
            /\ dspVal' = v
       ELSE /\ UNCHANGED <<committedVal, dspVal>>
  /\ UNCHANGED lastCommittedVal

SetImmediate(v) ==
  /\ v \in 0..MaxVal
  /\ stagedVal' = v
  /\ dirtyState' = EaxDeferredNextState(dirtyState, "SetImmediate")
  /\ committedVal' = v
  /\ dspVal' = v
  /\ lastCommittedVal' = v

Commit ==
  /\ dirtyState' = EaxDeferredNextState(dirtyState, "Commit")
  /\ IF EaxDeferredPublishesLive(dirtyState, "Commit", AllowDeferredLeak)
       THEN /\ committedVal' = stagedVal
            /\ dspVal' = stagedVal
            /\ lastCommittedVal' = stagedVal
       ELSE /\ UNCHANGED <<committedVal, dspVal, lastCommittedVal>>
  /\ UNCHANGED stagedVal

Next ==
  \/ (\E v \in 0..MaxVal : SetDeferred(v))
  \/ (\E v \in 0..MaxVal : SetImmediate(v))
  \/ Commit

Spec == Init /\ [][Next]_vars

\* Committed state and live DSP always match.
CommittedMatchesDsp ==
  committedVal = dspVal

\* Clean state guarantees staged buffer equals committed state.
CleanImpliesSynced ==
  dirtyState = "Clean" => stagedVal = committedVal

\* Deferred writes must NEVER leak into live committed/DSP state before explicit Commit/SetImmediate.
NoUncommittedLiveLeak ==
  committedVal = lastCommittedVal /\ dspVal = lastCommittedVal

=============================================================================
