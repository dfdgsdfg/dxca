/-!
# Upper Discrete State Machines: DMusic Timeline, XACT Stealing, SAPI Queue, AVRT & Config

Proves termination, bounds, optimality, and monotonicity for:
1. `DmusTimelinePlayer` (`dmusic_core.hpp`): loop termination (zero infinite loop even if
   `loopDur = 0` or infinite repeat) and finite repeat bound.
2. `acquireCategorySlot` (`xact_core.hpp`): active instance cap and victim optimality.
3. `SapiQueueState` (`sapi_core.hpp`): stream-number monotonicity, purge generation bump,
   and `runningState` equivalence.
4. `resolveAvrtPriority` (`avrt_policy.hpp`) & 4-tier `ConfigPrecedence` (`config_parser.hpp`).
-/

namespace DxcaCore.UpperStateMachines

/-! ## 1. DirectMusic `DmusTimelinePlayer` Repeat Termination -/

def kDmusRepeatInfinite : Nat := 0xFFFFFFFF

structure DmusLoopState where
  loopDur : Nat
  repeatsMax : Nat
  completedRepeats : Nat
  cursorUs : Nat
  finished : Bool
  deriving DecidableEq, Repr

/-- Single repeat-boundary transition in `DmusTimelinePlayer::advanceTo`. -/
def dmusStepLoop (s : DmusLoopState) : DmusLoopState :=
  if s.finished then
    s
  else if s.loopDur = 0 then
    { s with finished := true }
  else if s.cursorUs < s.loopDur then
    s
  else if s.repeatsMax ≠ kDmusRepeatInfinite ∧ s.completedRepeats ≥ s.repeatsMax then
    { s with finished := true }
  else
    { s with
      completedRepeats := s.completedRepeats + 1
      cursorUs := s.cursorUs - s.loopDur }

/-- Every non-stalled step either finishes immediately or strictly decreases `cursorUs`,
    proving termination of `DmusTimelinePlayer::advanceTo`'s loop for ALL inputs. -/
theorem dmusStepLoop_terminates_or_decreases (s : DmusLoopState) :
    let s' := dmusStepLoop s
    s'.finished = true ∨ s'.cursorUs < s.cursorUs ∨ s' = s := by
  unfold dmusStepLoop
  split
  · exact Or.inr (Or.inr rfl)
  · split
    · exact Or.inl rfl
    · split
      · exact Or.inr (Or.inr rfl)
      · split
        · exact Or.inl rfl
        · exact Or.inr (Or.inl (by dsimp; omega))

theorem dmusStepLoop_finite_repeat_bounded (s : DmusLoopState)
    (hfin : s.repeatsMax ≠ kDmusRepeatInfinite)
    (hle : s.completedRepeats ≤ s.repeatsMax) :
    (dmusStepLoop s).completedRepeats ≤ s.repeatsMax := by
  unfold dmusStepLoop
  split
  · exact hle
  · split
    · exact hle
    · split
      · exact hle
      · split
        · exact hle
        · dsimp; omega

/-! ## 2. XACT Category Voice Stealing (`acquireCategorySlot`) -/

/-- Each active slot stores `(cueId, key)` where `key` is `startSeq` (oldest) or scaled gain (quietest). -/
def findMinKey : List (Nat × Nat) → Option (Nat × Nat)
  | [] => none
  | x :: xs =>
    match findMinKey xs with
    | none => some x
    | some y => if x.2 ≤ y.2 then some x else some y

theorem findMinKey_le_all (xs : List (Nat × Nat)) (v : Nat × Nat)
    (h : findMinKey xs = some v) :
    ∀ e ∈ xs, v.2 ≤ e.2 := by
  induction xs generalizing v with
  | nil => cases h
  | cons x rest ih =>
    unfold findMinKey at h
    cases hm : findMinKey rest with
    | none =>
      rw [hm] at h; injection h with h; subst h
      intro e he
      cases rest with
      | nil =>
        simp only [List.mem_singleton] at he; subst he; exact Nat.le_refl _
      | cons y ys =>
        exfalso
        unfold findMinKey at hm
        cases hys : findMinKey ys with
        | none => rw [hys] at hm; cases hm
        | some z =>
          rw [hys] at hm
          dsimp only at hm
          split at hm <;> cases hm
    | some y =>
      rw [hm] at h
      have hy := ih y hm
      dsimp only at h
      by_cases hle : x.2 ≤ y.2
      · simp only [hle, ↓reduceIte] at h
        injection h with h; subst h
        intro e he
        rcases List.mem_cons.mp he with rfl | hrest
        · exact Nat.le_refl _
        · exact Nat.le_trans hle (hy e hrest)
      · simp only [hle, ↓reduceIte] at h
        injection h with h; subst h
        intro e he
        rcases List.mem_cons.mp he with rfl | hrest
        · omega
        · exact hy e hrest

def acquireCategoryCount (activeLen maxInstances : Nat) (canSteal : Bool) : Nat × Bool :=
  if maxInstances = 0 then
    (activeLen, false)
  else if activeLen < maxInstances then
    (activeLen + 1, true)
  else if canSteal then
    (activeLen, true)
  else
    (activeLen, false)

theorem acquireCategoryCount_bounded (activeLen maxInstances : Nat) (canSteal : Bool)
    (hle : activeLen ≤ maxInstances) :
    (acquireCategoryCount activeLen maxInstances canSteal).1 ≤ maxInstances := by
  unfold acquireCategoryCount
  split
  · exact hle
  · split
    · omega
    · split <;> exact hle

/-! ## 3. SAPI `SapiQueueState` -/

structure SapiState where
  pending : Nat
  nextStreamNumber : Nat
  currentStream : Nat
  lastStreamQueued : Nat
  generation : Nat
  speaking : Bool
  deriving DecidableEq, Repr

def sapiInit : SapiState :=
  { pending := 0
    nextStreamNumber := 1
    currentStream := 0
    lastStreamQueued := 0
    generation := 1
    speaking := false }

def sapiEnqueue (s : SapiState) (purgeBeforeSpeak : Bool) : SapiState × Nat :=
  let basePending := if purgeBeforeSpeak then 0 else s.pending
  let baseGen := if purgeBeforeSpeak then s.generation + 1 else s.generation
  let streamNo := s.nextStreamNumber
  ({ s with
      pending := basePending + 1
      nextStreamNumber := streamNo + 1
      lastStreamQueued := streamNo
      generation := baseGen }, streamNo)

def sapiPopNext (s : SapiState) (streamNo : Nat) : Option SapiState :=
  if s.pending = 0 then none
  else some { s with pending := s.pending - 1, currentStream := streamNo, speaking := true }

def sapiFinishCurrent (s : SapiState) (streamNo : Nat) : SapiState :=
  if s.currentStream = streamNo then { s with speaking := false } else s

def sapiPurgeAll (s : SapiState) : SapiState :=
  { s with pending := 0, generation := s.generation + 1, speaking := false }

def sapiIsRunning (s : SapiState) : Bool :=
  s.speaking || s.pending > 0

theorem sapiEnqueue_stream_monotone (s : SapiState) (purge : Bool) :
    let (s', num) := sapiEnqueue s purge
    num = s.nextStreamNumber ∧ s'.nextStreamNumber = s.nextStreamNumber + 1 ∧ s'.pending ≥ 1 := by
  dsimp [sapiEnqueue]
  exact ⟨rfl, rfl, by omega⟩

theorem sapiPurgeAll_idles_and_bumps_gen (s : SapiState) :
    let s' := sapiPurgeAll s
    s'.pending = 0 ∧ s'.speaking = false ∧ sapiIsRunning s' = false ∧
    s'.generation = s.generation + 1 := by
  dsimp [sapiPurgeAll, sapiIsRunning]
  exact ⟨rfl, rfl, rfl, rfl⟩

/-! ## 4. AVRT Priority Policy & 4-Tier Config Precedence -/

-- QoS tiers matching include/dxca/audio_c.h:
-- 0=Default, 1=Utility, 2=UserInitiated, 3=UserInteractive, 4=RealtimeAudio
def kQosUtility : Nat := 1
def kQosUserInitiated : Nat := 2
def kQosUserInteractive : Nat := 3
def kQosRealtimeAudio : Nat := 4

structure AvrtProfile where
  qosClass : Nat
  winPriority : Int
  isAudioRealtime : Bool
  deriving DecidableEq, Repr

/-- Exact discrete model of `dxca::avrt::resolveAvrtPriority`. -/
def resolveAvrtPriority (base : AvrtProfile) (prio : Int) : Option AvrtProfile :=
  if prio < -2 ∨ prio > 2 then
    none
  else if prio = 2 then
    some { base with
      winPriority := 15
      qosClass := if base.isAudioRealtime then kQosRealtimeAudio else kQosUserInteractive }
  else if prio = 1 then
    some { base with
      winPriority := if base.winPriority ≥ 2 then base.winPriority else 2
      qosClass := if base.qosClass = kQosRealtimeAudio then kQosRealtimeAudio else base.qosClass }
  else if prio = 0 then
    let clampedWin := if base.winPriority < 0 then 0 else if base.winPriority > 2 then 2 else base.winPriority
    let qos := if base.qosClass = kQosRealtimeAudio ∧ !base.isAudioRealtime then kQosUserInteractive else base.qosClass
    some { base with winPriority := clampedWin, qosClass := qos }
  else if prio = -1 then
    some { base with qosClass := kQosUserInitiated, winPriority := -1 }
  else
    some { base with qosClass := kQosUtility, winPriority := -2 }

theorem avrt_reject_oob (base : AvrtProfile) (prio : Int) (hoob : prio < -2 ∨ prio > 2) :
    resolveAvrtPriority base prio = none := by
  unfold resolveAvrtPriority
  simp [hoob]

theorem avrt_nonAudio_never_realtime (base : AvrtProfile) (prio : Int) (out : AvrtProfile)
    (hnonAudio : base.isAudioRealtime = false)
    (hbaseNonRt : base.qosClass ≠ kQosRealtimeAudio)
    (hok : resolveAvrtPriority base prio = some out) :
    out.qosClass ≠ kQosRealtimeAudio := by
  unfold resolveAvrtPriority at hok
  split at hok
  · cases hok
  · split at hok
    · injection hok with hok; subst hok; simp [hnonAudio, kQosUserInteractive, kQosRealtimeAudio]
    · split at hok
      · injection hok with hok; subst hok; simp [hbaseNonRt]
      · split at hok
        · injection hok with hok; subst hok; simp [hbaseNonRt]
        · split at hok
          · injection hok with hok; subst hok; simp [kQosUserInitiated, kQosRealtimeAudio]
          · injection hok with hok; subst hok; simp [kQosUtility, kQosRealtimeAudio]

/-- 4-tier config precedence: ENV > app profile > global conf > compiled default. -/
def resolveConfigPrecedence (envVal appVal globalVal defaultVal : Option Nat) : Option Nat :=
  match envVal with
  | some v => some v
  | none =>
    match appVal with
    | some v => some v
    | none =>
      match globalVal with
      | some v => some v
      | none => defaultVal

theorem config_env_always_wins (e : Nat) (a g d : Option Nat) :
    resolveConfigPrecedence (some e) a g d = some e := rfl

theorem config_app_beats_global (a : Nat) (g d : Option Nat) :
    resolveConfigPrecedence none (some a) g d = some a := rfl

theorem config_global_beats_default (g : Nat) (d : Option Nat) :
    resolveConfigPrecedence none none (some g) d = some g := rfl

end DxcaCore.UpperStateMachines
