------------------------- MODULE EaxDeferredCommit --------------------------
EXTENDS Naturals, EaxDeferredCommitTable

CONSTANTS MaxVal, AllowDeferredLeak, AllowTornDrain

VARIABLES
  dirtyState,
  stagedVal,
  committedVal,
  lastCommittedVal,
  everCommitted,
  emitStage,
  emitVal,
  ringHasEffect,
  ringEffectVal,
  ringHasVoice,
  ringVoiceVal,
  batchOpen,
  dspEffectVal,
  dspVoiceVal

vars == <<
  dirtyState, stagedVal, committedVal, lastCommittedVal, everCommitted,
  emitStage, emitVal, ringHasEffect, ringEffectVal, ringHasVoice, ringVoiceVal,
  batchOpen, dspEffectVal, dspVoiceVal
>>

TypeOK ==
  /\ dirtyState \in {"Clean", "Dirty"}
  /\ stagedVal \in 0..MaxVal
  /\ committedVal \in 0..MaxVal
  /\ lastCommittedVal \in 0..MaxVal
  /\ everCommitted \subseteq (0..MaxVal)
  /\ emitStage \in {"Idle", "NeedVoice"}
  /\ emitVal \in 0..MaxVal
  /\ ringHasEffect \in BOOLEAN
  /\ ringEffectVal \in 0..MaxVal
  /\ ringHasVoice \in BOOLEAN
  /\ ringVoiceVal \in 0..MaxVal
  /\ batchOpen \in BOOLEAN
  /\ dspEffectVal \in 0..MaxVal
  /\ dspVoiceVal \in 0..MaxVal

Init ==
  /\ dirtyState = "Clean"
  /\ stagedVal = 0
  /\ committedVal = 0
  /\ lastCommittedVal = 0
  /\ everCommitted = {0}
  /\ emitStage = "Idle"
  /\ emitVal = 0
  /\ ringHasEffect = FALSE
  /\ ringEffectVal = 0
  /\ ringHasVoice = FALSE
  /\ ringVoiceVal = 0
  /\ batchOpen = FALSE
  /\ dspEffectVal = 0
  /\ dspVoiceVal = 0

\* PE begins publishing a multi-packet EAX batch (DXCA_CMD_BATCH_BEGIN + EFFECT_SET)
\* into SharedControlRing. VOICE_SET_EFX + DXCA_CMD_BATCH_END follow in EmitBatchTail.
StartBatchPublish(v) ==
  /\ emitStage' = "NeedVoice"
  /\ emitVal' = v
  /\ ringHasEffect' = TRUE
  /\ ringEffectVal' = v
  /\ batchOpen' = TRUE
  /\ UNCHANGED <<ringHasVoice, ringVoiceVal, dspEffectVal, dspVoiceVal>>

SetDeferred(v) ==
  /\ v \in 0..MaxVal
  /\ emitStage = "Idle"
  /\ ~ringHasEffect /\ ~ringHasVoice
  /\ stagedVal' = v
  /\ dirtyState' = EaxDeferredNextState(dirtyState, "SetDeferred")
  /\ IF EaxDeferredPublishesLive(dirtyState, "SetDeferred", AllowDeferredLeak)
       THEN /\ committedVal' = v
            /\ StartBatchPublish(v)
       ELSE /\ UNCHANGED <<committedVal, emitStage, emitVal, ringHasEffect,
                           ringEffectVal, ringHasVoice, ringVoiceVal, batchOpen,
                           dspEffectVal, dspVoiceVal>>
  /\ UNCHANGED <<lastCommittedVal, everCommitted>>

SetImmediate(v) ==
  /\ v \in 0..MaxVal
  /\ emitStage = "Idle"
  /\ ~ringHasEffect /\ ~ringHasVoice
  /\ stagedVal' = v
  /\ dirtyState' = EaxDeferredNextState(dirtyState, "SetImmediate")
  /\ committedVal' = v
  /\ lastCommittedVal' = v
  /\ everCommitted' = everCommitted \cup {v}
  /\ StartBatchPublish(v)

Commit ==
  /\ emitStage = "Idle"
  /\ ~ringHasEffect /\ ~ringHasVoice
  /\ dirtyState' = EaxDeferredNextState(dirtyState, "Commit")
  /\ IF EaxDeferredPublishesLive(dirtyState, "Commit", AllowDeferredLeak)
       THEN /\ committedVal' = stagedVal
            /\ lastCommittedVal' = stagedVal
            /\ everCommitted' = everCommitted \cup {stagedVal}
            /\ StartBatchPublish(stagedVal)
       ELSE /\ UNCHANGED <<committedVal, lastCommittedVal, everCommitted,
                           emitStage, emitVal, ringHasEffect, ringEffectVal,
                           ringHasVoice, ringVoiceVal, batchOpen,
                           dspEffectVal, dspVoiceVal>>
  /\ UNCHANGED stagedVal

\* PE finishes the multi-packet batch (VOICE_SET_EFX + DXCA_CMD_BATCH_END).
EmitBatchTail ==
  /\ emitStage = "NeedVoice"
  /\ emitStage' = "Idle"
  /\ ringHasVoice' = TRUE
  /\ ringVoiceVal' = emitVal
  /\ batchOpen' = FALSE
  /\ UNCHANGED <<dirtyState, stagedVal, committedVal, lastCommittedVal,
                 everCommitted, emitVal, ringHasEffect, ringEffectVal,
                 dspEffectVal, dspVoiceVal>>

\* Asynchronous AUHAL IOProc command drain (models MixerRt::renderBlock + planBatchSafeDrainCount).
IoProcDrain ==
  /\ (ringHasEffect \/ ringHasVoice)
  /\ IF batchOpen /\ ~AllowTornDrain
       THEN \* Batch is still open: hold off drain until DXCA_CMD_BATCH_END arrives.
            UNCHANGED vars
       ELSE /\ dspEffectVal' = IF ringHasEffect THEN ringEffectVal ELSE dspEffectVal
            /\ dspVoiceVal' = IF ringHasVoice THEN ringVoiceVal ELSE dspVoiceVal
            /\ ringHasEffect' = FALSE
            /\ ringHasVoice' = FALSE
            /\ UNCHANGED <<dirtyState, stagedVal, committedVal, lastCommittedVal,
                           everCommitted, emitStage, emitVal, ringEffectVal,
                           ringVoiceVal, batchOpen>>

Next ==
  \/ (\E v \in 0..MaxVal : SetDeferred(v))
  \/ (\E v \in 0..MaxVal : SetImmediate(v))
  \/ Commit
  \/ EmitBatchTail
  \/ IoProcDrain

Spec == Init /\ [][Next]_vars

\* Clean state guarantees staged buffer equals committed state.
CleanImpliesSynced ==
  dirtyState = "Clean" => stagedVal = committedVal

\* Once the ring is quiescent, live DSP matches committed state.
SyncedWhenQuiescent ==
  (emitStage = "Idle" /\ ~ringHasEffect /\ ~ringHasVoice) =>
    (dspEffectVal = committedVal /\ dspVoiceVal = committedVal)

\* Deferred writes must NEVER leak into live committed or DSP state before Commit/SetImmediate.
NoUncommittedLiveLeak ==
  /\ committedVal = lastCommittedVal
  /\ dspEffectVal \in everCommitted
  /\ dspVoiceVal \in everCommitted

\* AUHAL IOProc must NEVER observe a torn half-committed multi-packet batch.
NoTornBatchRender ==
  dspEffectVal = dspVoiceVal

=============================================================================
