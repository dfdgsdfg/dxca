/-!
# XAudio2 Voice Graph, General Send-Graph DAG Acyclicity & AudioHotSwitch Proofs

Proves unbounded safety and graph/state-transition invariants for:
1. `dxca::protocol::XAudio2GraphModel` (source/submix send safety & queue depth)
2. General N-node XAudio2 Send-Graph DAG: strict processing-stage monotonicity
   implies zero cycles of ANY length, and guarded voice teardown preserves no-dangling edges.
3. `dxca::protocol::HotSwitchModel` (CoreAudio sample-rate hot-switch barrier)
-/

namespace DxcaCore.VoiceAndSwitch

/-! ## 1. Unbounded `XAudio2GraphModel` -/

inductive VoiceState where
  | active
  | destroyed
  deriving DecidableEq, Repr

structure Xa2State where
  maxQueue : Nat
  maxProcessed : Nat
  sourceState : VoiceState
  submixState : VoiceState
  routesToSubmix : Bool
  queued : Nat
  processedCount : Nat
  deriving DecidableEq, Repr

def xa2Init (maxQueue maxProcessed : Nat) : Xa2State :=
  { maxQueue := maxQueue
    maxProcessed := maxProcessed
    sourceState := .active
    submixState := .active
    routesToSubmix := false
    queued := 0
    processedCount := 0 }

def noDanglingSendTarget (s : Xa2State) : Prop :=
  ¬(s.sourceState = .active ∧ s.routesToSubmix = true ∧ s.submixState = .destroyed)

def queueDepthBounded (s : Xa2State) : Prop :=
  s.queued ≤ s.maxQueue

def Xa2Inv (s : Xa2State) : Prop :=
  noDanglingSendTarget s ∧ queueDepthBounded s

def xa2SubmitBuffer (s : Xa2State) : Option Xa2State :=
  if s.sourceState = .active ∧ s.queued < s.maxQueue then
    some { s with queued := s.queued + 1 }
  else
    none

def xa2FlushBuffers (s : Xa2State) : Option Xa2State :=
  if s.sourceState = .active ∧ s.queued > 0 then
    some { s with queued := 0 }
  else
    none

def xa2RouteToSubmix (s : Xa2State) : Option Xa2State :=
  if s.sourceState = .active ∧ s.submixState = .active ∧ !s.routesToSubmix then
    some { s with routesToSubmix := true }
  else
    none

def xa2RouteToMaster (s : Xa2State) : Option Xa2State :=
  if s.sourceState = .active ∧ s.routesToSubmix then
    some { s with routesToSubmix := false }
  else
    none

def xa2ProcessTick (s : Xa2State) : Option Xa2State :=
  if s.sourceState = .active ∧ s.queued > 0 ∧ s.processedCount < s.maxProcessed then
    some { s with queued := s.queued - 1, processedCount := s.processedCount + 1 }
  else
    none

def xa2DestroySubmix (s : Xa2State) : Option Xa2State :=
  if s.submixState = .active ∧ ¬(s.sourceState ≠ .destroyed ∧ s.routesToSubmix = true) then
    some { s with submixState := .destroyed }
  else
    none

def xa2DestroySource (s : Xa2State) : Option Xa2State :=
  if s.sourceState = .active then
    some { s with sourceState := .destroyed, queued := 0, routesToSubmix := false }
  else
    none

theorem xa2Init_inv (mq mp : Nat) : Xa2Inv (xa2Init mq mp) :=
  ⟨fun ⟨_, hr, _⟩ => Bool.noConfusion hr, Nat.zero_le mq⟩

theorem xa2SubmitBuffer_inv (s s' : Xa2State) (h : Xa2Inv s)
    (hstep : xa2SubmitBuffer s = some s') : Xa2Inv s' := by
  unfold xa2SubmitBuffer at hstep
  split at hstep
  · rename_i hcond
    injection hstep with hstep; subst hstep
    exact ⟨h.1, by dsimp [queueDepthBounded]; omega⟩
  · cases hstep

theorem xa2FlushBuffers_inv (s s' : Xa2State) (h : Xa2Inv s)
    (hstep : xa2FlushBuffers s = some s') : Xa2Inv s' := by
  unfold xa2FlushBuffers at hstep
  split at hstep
  · injection hstep with hstep; subst hstep
    exact ⟨h.1, Nat.zero_le _⟩
  · cases hstep

theorem xa2RouteToSubmix_inv (s s' : Xa2State) (h : Xa2Inv s)
    (hstep : xa2RouteToSubmix s = some s') : Xa2Inv s' := by
  unfold xa2RouteToSubmix at hstep
  split at hstep
  · rename_i hcond
    injection hstep with hstep; subst hstep
    refine ⟨?_, h.2⟩
    intro ⟨_, _, hdest⟩
    rw [hcond.2.1] at hdest; cases hdest
  · cases hstep

theorem xa2RouteToMaster_inv (s s' : Xa2State) (h : Xa2Inv s)
    (hstep : xa2RouteToMaster s = some s') : Xa2Inv s' := by
  unfold xa2RouteToMaster at hstep
  split at hstep
  · injection hstep with hstep; subst hstep
    exact ⟨fun ⟨_, hr, _⟩ => Bool.noConfusion hr, h.2⟩
  · cases hstep

theorem xa2ProcessTick_inv (s s' : Xa2State) (h : Xa2Inv s)
    (hstep : xa2ProcessTick s = some s') : Xa2Inv s' := by
  unfold xa2ProcessTick at hstep
  split at hstep
  · injection hstep with hstep; subst hstep
    exact ⟨h.1, by have := h.2; dsimp [queueDepthBounded] at *; omega⟩
  · cases hstep

theorem xa2DestroySubmix_inv (s s' : Xa2State) (h : Xa2Inv s)
    (hstep : xa2DestroySubmix s = some s') : Xa2Inv s' := by
  unfold xa2DestroySubmix at hstep
  split at hstep
  · rename_i hcond
    injection hstep with hstep; subst hstep
    refine ⟨?_, h.2⟩
    intro ⟨hact, hroute, _⟩
    apply hcond.2
    refine ⟨?_, hroute⟩
    rw [hact]; intro hc; cases hc
  · cases hstep

theorem xa2DestroySource_inv (s s' : Xa2State) (_h : Xa2Inv s)
    (hstep : xa2DestroySource s = some s') : Xa2Inv s' := by
  unfold xa2DestroySource at hstep
  split at hstep
  · injection hstep with hstep; subst hstep
    exact ⟨fun ⟨hact, _, _⟩ => VoiceState.noConfusion hact, Nat.zero_le _⟩
  · cases hstep

/-! ## 2. General N-Node XAudio2 Send-Graph DAG Acyclicity & Safe Teardown -/

/-- A valid XAudio2 send edge requires strict processing-stage increase:
    Source (stage 0) -> Submix (stage 1..S) -> Master (stage S+1). -/
def sendEdgeAllowed (srcStage dstStage : Nat) (srcActive dstActive : Bool) : Bool :=
  decide (srcActive = true ∧ dstActive = true ∧ srcStage < dstStage)

/-- Inductive directed path of length ≥ 1 in an arbitrary edge relation `E`. -/
inductive NonEmptyPath (E : Nat → Nat → Prop) : Nat → Nat → Prop where
  | single {u v : Nat} : E u v → NonEmptyPath E u v
  | step {u v w : Nat} : E u v → NonEmptyPath E v w → NonEmptyPath E u w

theorem stage_monotone_path_increases
    (stage : Nat → Nat) (E : Nat → Nat → Prop)
    (hmono : ∀ u v, E u v → stage u < stage v)
    {u v : Nat} (p : NonEmptyPath E u v) :
    stage u < stage v := by
  induction p with
  | single huv => exact hmono _ _ huv
  | step huv _ ih => exact Nat.lt_trans (hmono _ _ huv) ih

/-- Any send graph whose edges strictly increase processing stage is strictly acyclic
    (no self-loops and no cycles of any length ≥ 1). -/
theorem stage_monotone_acyclic
    (stage : Nat → Nat) (E : Nat → Nat → Prop)
    (hmono : ∀ u v, E u v → stage u < stage v)
    (u : Nat) : ¬NonEmptyPath E u u := by
  intro hcyc
  have hlt := stage_monotone_path_increases stage E hmono hcyc
  exact Nat.lt_irrefl (stage u) hlt

/-- Safe voice destruction guard for an arbitrary N-node graph:
    no active voice has an outgoing edge to `target`. -/
def canDestroyVoice (active : Nat → Bool) (edges : List (Nat × Nat)) (target : Nat) : Bool :=
  active target && !(edges.any fun e => active e.1 && decide (e.2 = target))

def graphNoDangling (active : Nat → Bool) (edges : List (Nat × Nat)) : Prop :=
  ∀ e ∈ edges, active e.1 = true → active e.2 = true

theorem destroyVoice_preserves_noDangling
    (active : Nat → Bool) (edges : List (Nat × Nat)) (target : Nat)
    (hinv : graphNoDangling active edges)
    (hcan : canDestroyVoice active edges target = true) :
    let active' := fun v => if v = target then false else active v
    graphNoDangling active' edges := by
  intro active' e he hsrc
  unfold canDestroyVoice at hcan
  simp only [Bool.and_eq_true, Bool.not_eq_true', List.any_eq_false, decide_eq_true_eq] at hcan
  have hneTargetSrc : e.1 ≠ target := by
    intro heq
    simp [active', heq] at hsrc
  have hsrcOld : active e.1 = true := by
    simpa [active', hneTargetSrc] using hsrc
  have hdstOld : active e.2 = true := hinv e he hsrcOld
  have hnotDst : ¬(active e.1 = true ∧ e.2 = target) := by
    have hfor := hcan.2 e he
    intro ⟨ha, hdt⟩
    simp [ha, hdt] at hfor
  have hneTargetDst : e.2 ≠ target := fun hdt => hnotDst ⟨hsrcOld, hdt⟩
  simpa [active', hneTargetDst] using hdstOld

/-! ## 3. Unbounded `AudioHotSwitch` Barrier Protocol -/

structure HotSwitchState where
  maxSwitches : Nat
  unitRunning : Bool
  configuredRate : Nat
  pendingRate : Nat
  reconfigCount : Nat
  lastMixedRate : Nat
  inCallback : Bool
  deriving DecidableEq, Repr

def hsInit (maxSwitches initRate : Nat) : HotSwitchState :=
  { maxSwitches := maxSwitches
    unitRunning := true
    configuredRate := initRate
    pendingRate := initRate
    reconfigCount := 0
    lastMixedRate := initRate
    inCallback := false }

def noStaleRateMix (s : HotSwitchState) : Prop :=
  s.inCallback = true → s.lastMixedRate = s.configuredRate

def HsInv (s : HotSwitchState) : Prop :=
  s.configuredRate > 0 ∧ noStaleRateMix s

def hsEnterCallback (s : HotSwitchState) : Option HotSwitchState :=
  if s.unitRunning ∧ !s.inCallback then
    some { s with inCallback := true, lastMixedRate := s.configuredRate }
  else
    none

def hsExitCallback (s : HotSwitchState) : Option HotSwitchState :=
  if s.inCallback then
    some { s with inCallback := false }
  else
    none

def hsRequestSwitch (s : HotSwitchState) (rate : Nat) : Option HotSwitchState :=
  if rate = 0 ∨ rate = s.configuredRate ∨ s.reconfigCount ≥ s.maxSwitches then
    none
  else
    some { s with pendingRate := rate }

def hsPauseForSwitch (s : HotSwitchState) : Option HotSwitchState :=
  if s.pendingRate = s.configuredRate ∨ !s.unitRunning ∨ s.inCallback then
    none
  else
    some { s with unitRunning := false }

def hsCompleteSwitchBarrier (s : HotSwitchState) : Option HotSwitchState :=
  if s.pendingRate = s.configuredRate ∨ s.pendingRate = 0 ∨ s.inCallback then
    none
  else
    some { s with
      unitRunning := true
      configuredRate := s.pendingRate
      lastMixedRate := s.pendingRate
      reconfigCount := s.reconfigCount + 1 }

theorem hsInit_inv (maxSw rate : Nat) (hr : rate > 0) : HsInv (hsInit maxSw rate) :=
  ⟨hr, fun hc => by cases hc⟩

theorem hsEnterCallback_inv (s s' : HotSwitchState) (h : HsInv s)
    (hstep : hsEnterCallback s = some s') : HsInv s' := by
  unfold hsEnterCallback at hstep
  split at hstep
  · injection hstep with hstep; subst hstep
    exact ⟨h.1, fun _ => rfl⟩
  · cases hstep

theorem hsExitCallback_inv (s s' : HotSwitchState) (h : HsInv s)
    (hstep : hsExitCallback s = some s') : HsInv s' := by
  unfold hsExitCallback at hstep
  split at hstep
  · injection hstep with hstep; subst hstep
    exact ⟨h.1, fun hc => by cases hc⟩
  · cases hstep

theorem hsRequestSwitch_inv (s s' : HotSwitchState) (rate : Nat) (h : HsInv s)
    (hstep : hsRequestSwitch s rate = some s') : HsInv s' := by
  unfold hsRequestSwitch at hstep
  split at hstep
  · cases hstep
  · injection hstep with hstep; subst hstep
    exact h

theorem hsPauseForSwitch_inv (s s' : HotSwitchState) (h : HsInv s)
    (hstep : hsPauseForSwitch s = some s') : HsInv s' := by
  unfold hsPauseForSwitch at hstep
  split at hstep
  · cases hstep
  · injection hstep with hstep; subst hstep
    exact h

theorem hsCompleteSwitchBarrier_inv (s s' : HotSwitchState) (_h : HsInv s)
    (hstep : hsCompleteSwitchBarrier s = some s') : HsInv s' := by
  unfold hsCompleteSwitchBarrier at hstep
  split at hstep
  · cases hstep
  · rename_i hcond
    injection hstep with hstep; subst hstep
    exact ⟨by dsimp; omega, fun _ => rfl⟩

/-- Direct runtime hot-switch request guard (`started ∧ newRate > 0 ∧ newRate ≠ curRate`). -/
def canRequestHotSwitch (started : Bool) (newRate curRate : Nat) : Bool :=
  if started && newRate > 0 && newRate != curRate then true else false

/-- Direct runtime hot-switch reconfigure barrier guard (`started ∧ pending`). -/
def canBeginHotSwitchBarrier (started pending : Bool) : Bool :=
  started && pending

theorem canRequestHotSwitch_rejects_zero_or_same (st : Bool) (r : Nat) :
    canRequestHotSwitch st 0 r = false ∧ canRequestHotSwitch st r r = false := by
  unfold canRequestHotSwitch
  constructor
  · simp
  · simp

/-- Direct runtime XAudio2 submix destroy guard (`submixActive ∧ !hasActiveInboundSend`). -/
def canDestroyXa2Submix (submixActive hasInboundSend : Bool) : Bool :=
  submixActive && !hasInboundSend

theorem canDestroyXa2Submix_matches (s : Xa2State) :
    canDestroyXa2Submix (s.submixState == .active)
      (s.sourceState != .destroyed && s.routesToSubmix) =
      (xa2DestroySubmix s).isSome := by
  unfold canDestroyXa2Submix xa2DestroySubmix
  cases s.submixState <;> cases s.sourceState <;> cases s.routesToSubmix <;> simp

end DxcaCore.VoiceAndSwitch
