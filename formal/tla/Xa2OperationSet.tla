--------------------------- MODULE Xa2OperationSet ---------------------------
EXTENDS Naturals, Xa2OperationSetTable

CONSTANTS MaxVal, AllowDeferredLeak, AllowTornDrain

VARIABLES
  voiceAlive,
  op1State,
  op1Val,
  op2State,
  op2Val,
  committedVal,
  lastCommittedVal,
  everCommitted,
  emitStage,
  emitVal,
  ringHasParam,
  ringParamVal,
  ringHasFilter,
  ringFilterVal,
  batchOpen,
  dspParamVal,
  dspFilterVal,
  committedToDestroyed

vars == <<
  voiceAlive, op1State, op1Val, op2State, op2Val,
  committedVal, lastCommittedVal, everCommitted,
  emitStage, emitVal, ringHasParam, ringParamVal, ringHasFilter, ringFilterVal,
  batchOpen, dspParamVal, dspFilterVal, committedToDestroyed
>>

TypeOK ==
  /\ voiceAlive \in BOOLEAN
  /\ op1State \in {"Empty", "Staged"}
  /\ op1Val \in 0..MaxVal
  /\ op2State \in {"Empty", "Staged"}
  /\ op2Val \in 0..MaxVal
  /\ committedVal \in 0..MaxVal
  /\ lastCommittedVal \in 0..MaxVal
  /\ everCommitted \subseteq (0..MaxVal)
  /\ emitStage \in {"Idle", "NeedFilter"}
  /\ emitVal \in 0..MaxVal
  /\ ringHasParam \in BOOLEAN
  /\ ringParamVal \in 0..MaxVal
  /\ ringHasFilter \in BOOLEAN
  /\ ringFilterVal \in 0..MaxVal
  /\ batchOpen \in BOOLEAN
  /\ dspParamVal \in 0..MaxVal
  /\ dspFilterVal \in 0..MaxVal
  /\ committedToDestroyed \in BOOLEAN

Init ==
  /\ voiceAlive = TRUE
  /\ op1State = "Empty"
  /\ op1Val = 0
  /\ op2State = "Empty"
  /\ op2Val = 0
  /\ committedVal = 0
  /\ lastCommittedVal = 0
  /\ everCommitted = {0}
  /\ emitStage = "Idle"
  /\ emitVal = 0
  /\ ringHasParam = FALSE
  /\ ringParamVal = 0
  /\ ringHasFilter = FALSE
  /\ ringFilterVal = 0
  /\ batchOpen = FALSE
  /\ dspParamVal = 0
  /\ dspFilterVal = 0
  /\ committedToDestroyed = FALSE

StartBatchPublish(v) ==
  /\ emitStage' = "NeedFilter"
  /\ emitVal' = v
  /\ ringHasParam' = TRUE
  /\ ringParamVal' = v
  /\ batchOpen' = TRUE
  /\ UNCHANGED <<ringHasFilter, ringFilterVal, dspParamVal, dspFilterVal>>

StageOp1(v) ==
  /\ voiceAlive
  /\ v \in 1..MaxVal
  /\ emitStage = "Idle"
  /\ ~ringHasParam /\ ~ringHasFilter
  /\ op1Val' = v
  /\ op1State' = Xa2OpSetNextState(op1State, "StageOp")
  /\ IF Xa2OpSetPublishesLive(op1State, "StageOp", AllowDeferredLeak)
       THEN /\ committedVal' = v
            /\ StartBatchPublish(v)
       ELSE /\ UNCHANGED <<committedVal, emitStage, emitVal, ringHasParam,
                           ringParamVal, ringHasFilter, ringFilterVal, batchOpen,
                           dspParamVal, dspFilterVal>>
  /\ UNCHANGED <<voiceAlive, op2State, op2Val, lastCommittedVal, everCommitted,
                 committedToDestroyed>>

StageOp2(v) ==
  /\ voiceAlive
  /\ v \in 1..MaxVal
  /\ emitStage = "Idle"
  /\ ~ringHasParam /\ ~ringHasFilter
  /\ op2Val' = v
  /\ op2State' = Xa2OpSetNextState(op2State, "StageOp")
  /\ IF Xa2OpSetPublishesLive(op2State, "StageOp", AllowDeferredLeak)
       THEN /\ committedVal' = v
            /\ StartBatchPublish(v)
       ELSE /\ UNCHANGED <<committedVal, emitStage, emitVal, ringHasParam,
                           ringParamVal, ringHasFilter, ringFilterVal, batchOpen,
                           dspParamVal, dspFilterVal>>
  /\ UNCHANGED <<voiceAlive, op1State, op1Val, lastCommittedVal, everCommitted,
                 committedToDestroyed>>

CommitOp1 ==
  /\ emitStage = "Idle"
  /\ ~ringHasParam /\ ~ringHasFilter
  /\ op1State' = Xa2OpSetNextState(op1State, "CommitMatch")
  /\ op2State' = Xa2OpSetNextState(op2State, "CommitMismatch")
  /\ IF Xa2OpSetPublishesLive(op1State, "CommitMatch", AllowDeferredLeak)
       THEN /\ committedVal' = op1Val
            /\ lastCommittedVal' = op1Val
            /\ everCommitted' = everCommitted \cup {op1Val}
            /\ committedToDestroyed' = (committedToDestroyed \/ ~voiceAlive)
            /\ StartBatchPublish(op1Val)
       ELSE /\ UNCHANGED <<committedVal, lastCommittedVal, everCommitted,
                           committedToDestroyed, emitStage, emitVal,
                           ringHasParam, ringParamVal, ringHasFilter, ringFilterVal,
                           batchOpen, dspParamVal, dspFilterVal>>
  /\ UNCHANGED <<voiceAlive, op1Val, op2Val>>

CommitOp2 ==
  /\ emitStage = "Idle"
  /\ ~ringHasParam /\ ~ringHasFilter
  /\ op1State' = Xa2OpSetNextState(op1State, "CommitMismatch")
  /\ op2State' = Xa2OpSetNextState(op2State, "CommitMatch")
  /\ IF Xa2OpSetPublishesLive(op2State, "CommitMatch", AllowDeferredLeak)
       THEN /\ committedVal' = op2Val
            /\ lastCommittedVal' = op2Val
            /\ everCommitted' = everCommitted \cup {op2Val}
            /\ committedToDestroyed' = (committedToDestroyed \/ ~voiceAlive)
            /\ StartBatchPublish(op2Val)
       ELSE /\ UNCHANGED <<committedVal, lastCommittedVal, everCommitted,
                           committedToDestroyed, emitStage, emitVal,
                           ringHasParam, ringParamVal, ringHasFilter, ringFilterVal,
                           batchOpen, dspParamVal, dspFilterVal>>
  /\ UNCHANGED <<voiceAlive, op1Val, op2Val>>

CommitAll ==
  /\ emitStage = "Idle"
  /\ ~ringHasParam /\ ~ringHasFilter
  /\ op1State' = Xa2OpSetNextState(op1State, "CommitAll")
  /\ op2State' = Xa2OpSetNextState(op2State, "CommitAll")
  /\ LET pub1 == Xa2OpSetPublishesLive(op1State, "CommitAll", AllowDeferredLeak)
         pub2 == Xa2OpSetPublishesLive(op2State, "CommitAll", AllowDeferredLeak)
         chosen == IF pub2 THEN op2Val ELSE op1Val
     IN IF pub1 \/ pub2
          THEN /\ committedVal' = chosen
               /\ lastCommittedVal' = chosen
               /\ everCommitted' = everCommitted \cup {chosen}
               /\ committedToDestroyed' = (committedToDestroyed \/ ~voiceAlive)
               /\ StartBatchPublish(chosen)
          ELSE /\ UNCHANGED <<committedVal, lastCommittedVal, everCommitted,
                              committedToDestroyed, emitStage, emitVal,
                              ringHasParam, ringParamVal, ringHasFilter, ringFilterVal,
                              batchOpen, dspParamVal, dspFilterVal>>
  /\ UNCHANGED <<voiceAlive, op1Val, op2Val>>

DestroyVoice ==
  /\ voiceAlive
  /\ emitStage = "Idle"
  /\ ~ringHasParam /\ ~ringHasFilter
  /\ voiceAlive' = FALSE
  /\ op1State' = Xa2OpSetNextState(op1State, "VoiceDestroy")
  /\ op2State' = Xa2OpSetNextState(op2State, "VoiceDestroy")
  /\ UNCHANGED <<op1Val, op2Val, committedVal, lastCommittedVal, everCommitted,
                 emitStage, emitVal, ringHasParam, ringParamVal, ringHasFilter,
                 ringFilterVal, batchOpen, dspParamVal, dspFilterVal,
                 committedToDestroyed>>

EmitBatchTail ==
  /\ emitStage = "NeedFilter"
  /\ emitStage' = "Idle"
  /\ ringHasFilter' = TRUE
  /\ ringFilterVal' = emitVal
  /\ batchOpen' = FALSE
  /\ UNCHANGED <<voiceAlive, op1State, op1Val, op2State, op2Val,
                 committedVal, lastCommittedVal, everCommitted, emitVal,
                 ringHasParam, ringParamVal, dspParamVal, dspFilterVal,
                 committedToDestroyed>>

IoProcDrain ==
  /\ (ringHasParam \/ ringHasFilter)
  /\ IF batchOpen /\ ~AllowTornDrain
       THEN UNCHANGED vars
       ELSE /\ dspParamVal' = IF ringHasParam THEN ringParamVal ELSE dspParamVal
            /\ dspFilterVal' = IF ringHasFilter THEN ringFilterVal ELSE dspFilterVal
            /\ ringHasParam' = FALSE
            /\ ringHasFilter' = FALSE
            /\ UNCHANGED <<voiceAlive, op1State, op1Val, op2State, op2Val,
                           committedVal, lastCommittedVal, everCommitted,
                           emitStage, emitVal, ringParamVal, ringFilterVal,
                           batchOpen, committedToDestroyed>>

Next ==
  \/ (\E v \in 1..MaxVal : StageOp1(v))
  \/ (\E v \in 1..MaxVal : StageOp2(v))
  \/ CommitOp1
  \/ CommitOp2
  \/ CommitAll
  \/ DestroyVoice
  \/ EmitBatchTail
  \/ IoProcDrain

Spec == Init /\ [][Next]_vars

\* Deferred OperationSet writes must NEVER leak to live DSP before CommitChanges.
NoUncommittedOpLeak ==
  /\ committedVal = lastCommittedVal
  /\ dspParamVal \in everCommitted
  /\ dspFilterVal \in everCommitted

\* AUHAL IOProc must NEVER observe a torn half-committed OperationSet batch.
NoTornCommitBatch ==
  dspParamVal = dspFilterVal

\* Destroying a voice must prune all staged OperationSet entries for that voice.
NoDestroyedVoiceCommit ==
  ~committedToDestroyed

\* When quiescent, DSP matches the last committed value.
SyncedWhenQuiescent ==
  (emitStage = "Idle" /\ ~ringHasParam /\ ~ringHasFilter) =>
    (dspParamVal = committedVal /\ dspFilterVal = committedVal)

=============================================================================
