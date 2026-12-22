/-!
# Unbounded Epoch Lifetime Reclamation & SharedCaptureRing Overrun Proofs

Proves unbounded `Nat` safety and monotonicity for:
1. `dxca::protocol::EpochLifetimeModel` (lifting TLA+'s `MaxEpoch = 4` cap)
2. `dxca::protocol::CaptureRingModel` (drop-oldest overrun safety for any `capacity > 0`)
-/

namespace DxcaCore.EpochLifetime

/-! ## 1. Audio Epoch Reclamation Lifetime -/

inductive IoState where
  | idle
  | rendering
  deriving DecidableEq, Repr

inductive SlabState where
  | inUse
  | retired
  | freed
  deriving DecidableEq, Repr

structure State where
  maxEpoch : Nat
  publishedEpoch : Nat
  completedEpoch : Nat
  ioState : IoState
  ioEpoch : Nat
  slabState : SlabState
  retiredAtEpoch : Nat
  blockReclaim : Bool
  deriving DecidableEq, Repr

def init (maxEpoch : Nat) : State :=
  { maxEpoch := maxEpoch
    publishedEpoch := 1
    completedEpoch := 0
    ioState := .idle
    ioEpoch := 0
    slabState := .inUse
    retiredAtEpoch := 0
    blockReclaim := false }

def noUseAfterFree (s : State) : Prop :=
  ¬(s.slabState = .freed ∧ s.ioState = .rendering ∧ s.ioEpoch ≤ s.retiredAtEpoch)

/-- Inductive invariant proving `noUseAfterFree` for all unbounded epochs. -/
def Inv (s : State) : Prop :=
  s.completedEpoch ≤ s.publishedEpoch ∧
  (s.ioState = .rendering → s.completedEpoch < s.ioEpoch) ∧
  (s.slabState = .freed → s.retiredAtEpoch < s.completedEpoch)

def startRender (s : State) : Option State :=
  if s.ioState = .idle ∧ s.completedEpoch < s.maxEpoch then
    let nextIo := if s.publishedEpoch > s.completedEpoch then s.publishedEpoch else s.completedEpoch + 1
    some { s with ioState := .rendering, ioEpoch := nextIo }
  else
    none

def finishRender (s : State) : Option State :=
  if s.ioState = .rendering then
    let nextPub := if s.publishedEpoch < s.ioEpoch then s.ioEpoch else s.publishedEpoch
    some { s with
      completedEpoch := s.ioEpoch
      publishedEpoch := nextPub
      ioState := .idle }
  else
    none

def retireSlab (s : State) : Option State :=
  if s.slabState = .inUse ∧ s.publishedEpoch < s.maxEpoch then
    some { s with
      retiredAtEpoch := s.publishedEpoch
      publishedEpoch := s.publishedEpoch + 1
      slabState := .retired }
  else
    none

def reclaimSlab (s : State) : Option State :=
  if s.slabState = .retired ∧ !s.blockReclaim ∧ s.retiredAtEpoch < s.completedEpoch then
    some { s with slabState := .freed }
  else
    none

theorem init_inv (maxEpoch : Nat) : Inv (init maxEpoch) := by
  refine ⟨by dsimp [init]; omega, ?_, ?_⟩
  · intro h; cases h
  · intro h; cases h

theorem inv_noUseAfterFree (s : State) (h : Inv s) : noUseAfterFree s := by
  intro ⟨hfreed, hrend, hle⟩
  have h1 := h.2.1 hrend
  have h2 := h.2.2 hfreed
  omega

theorem startRender_inv (s s' : State) (h : Inv s) (hstep : startRender s = some s') : Inv s' := by
  unfold startRender at hstep
  split at hstep
  · injection hstep with hstep
    subst hstep
    rcases h with ⟨hcp, _, hfreed⟩
    refine ⟨hcp, ?_, hfreed⟩
    intro _
    dsimp only
    split <;> omega
  · cases hstep

theorem finishRender_inv (s s' : State) (h : Inv s) (hstep : finishRender s = some s') : Inv s' := by
  unfold finishRender at hstep
  split at hstep
  · rename_i hrend
    injection hstep with hstep
    subst hstep
    rcases h with ⟨_, hio, hfreed⟩
    have hgt := hio hrend
    refine ⟨by dsimp only; split <;> omega, ?_, ?_⟩
    · intro h2; cases h2
    · intro hf
      have hlt := hfreed hf
      dsimp only
      omega
  · cases hstep

theorem finishRender_completed_monotone (s s' : State) (h : Inv s)
    (hstep : finishRender s = some s') :
    s.completedEpoch < s'.completedEpoch := by
  unfold finishRender at hstep
  split at hstep
  · rename_i hrend
    injection hstep with hstep
    subst hstep
    exact h.2.1 hrend
  · cases hstep

theorem retireSlab_inv (s s' : State) (h : Inv s) (hstep : retireSlab s = some s') : Inv s' := by
  unfold retireSlab at hstep
  split at hstep
  · injection hstep with hstep
    subst hstep
    rcases h with ⟨hcp, hio, _⟩
    refine ⟨by dsimp only; omega, hio, ?_⟩
    intro hf; cases hf
  · cases hstep

theorem reclaimSlab_inv (s s' : State) (h : Inv s) (hstep : reclaimSlab s = some s') : Inv s' := by
  unfold reclaimSlab at hstep
  split at hstep
  · rename_i hcond
    injection hstep with hstep
    subst hstep
    rcases h with ⟨hcp, hio, _⟩
    refine ⟨hcp, hio, ?_⟩
    intro _
    exact hcond.2.2
  · cases hstep

/-- Refinement theorem connecting `AudioSession`'s runtime `completedRenderEpoch + 2`
    retirement waterline (`src/dxca/runtime/audio_session.cpp`) to `noUseAfterFree`:
    if the RT command unbinding the slab is enqueued while `completedRenderEpoch = c`,
    the current render in flight has epoch `≤ c + 1`, and the subsequent render drains
    the unbind before reading buffers (epoch `c + 2`), then reclaiming only once
    `completedNow ≥ c + 2` strictly exceeds every epoch that could observe the slab. -/
theorem waterlineMargin2_refines_noUseAfterFree
    (completedAtRetire ioEpochUsingSlab completedNow : Nat)
    (hUseBounded : ioEpochUsingSlab ≤ completedAtRetire + 1)
    (hReclaimReady : completedAtRetire + 2 ≤ completedNow) :
    ioEpochUsingSlab < completedNow := by
  omega

/-- Direct runtime waterline calculation (`completedRenderEpoch + 2`) extracted to C++23. -/
def computeRetireWaterline (completedEpoch : Nat) : Nat :=
  completedEpoch + 2

/-- Direct runtime reclamation predicate (`completedNow ≥ retireWaterline`) extracted to C++23. -/
def canReclaimAtEpoch (completedNow retireWaterline : Nat) : Bool :=
  if completedNow ≥ retireWaterline then true else false

theorem canReclaimAtEpoch_refines_noUseAfterFree
    (completedAtRetire ioEpochUsingSlab completedNow : Nat)
    (hUseBounded : ioEpochUsingSlab ≤ completedAtRetire + 1)
    (hReady : canReclaimAtEpoch completedNow (computeRetireWaterline completedAtRetire) = true) :
    ioEpochUsingSlab < completedNow := by
  unfold canReclaimAtEpoch computeRetireWaterline at hReady
  split at hReady
  · omega
  · simp at hReady

/-! ## 2. SharedCaptureRing Drop-Oldest Overrun Protocol -/

structure CaptureState where
  capacity : Nat
  maxWrite : Nat
  writeOffset : Nat
  readOffset : Nat
  overrunCount : Nat
  producedBytes : Nat
  active : Bool
  deriving DecidableEq, Repr

def captureInit (cap maxWrite : Nat) : CaptureState :=
  { capacity := cap
    maxWrite := maxWrite
    writeOffset := 0
    readOffset := 0
    overrunCount := 0
    producedBytes := 0
    active := true }

def captureInv (s : CaptureState) : Prop :=
  s.capacity > 0 ∧
  s.readOffset ≤ s.writeOffset ∧
  s.writeOffset - s.readOffset ≤ s.capacity

def produceChunk (s : CaptureState) (n : Nat) : Option CaptureState :=
  if !s.active ∨ n = 0 ∨ n > s.capacity ∨ s.writeOffset + n > s.maxWrite then
    none
  else
    let nextW := s.writeOffset + n
    let usedNext := nextW - s.readOffset
    if usedNext > s.capacity then
      some { s with
        writeOffset := nextW
        readOffset := nextW - s.capacity
        overrunCount := s.overrunCount + 1
        producedBytes := s.producedBytes + n }
    else
      some { s with
        writeOffset := nextW
        producedBytes := s.producedBytes + n }

def consumeChunk (s : CaptureState) (n : Nat) : Option CaptureState :=
  if !s.active ∨ n = 0 ∨ n > s.capacity ∨ s.readOffset + n > s.writeOffset then
    none
  else
    some { s with readOffset := s.readOffset + n }

theorem captureInit_inv (cap maxWrite : Nat) (hcap : cap > 0) :
    captureInv (captureInit cap maxWrite) :=
  ⟨hcap, Nat.le_refl 0, Nat.zero_le cap⟩

theorem produceChunk_inv (s s' : CaptureState) (n : Nat) (h : captureInv s)
    (hstep : produceChunk s n = some s') : captureInv s' := by
  unfold produceChunk at hstep
  split at hstep
  · cases hstep
  · dsimp only at hstep
    split at hstep
    · injection hstep with hstep
      subst hstep
      rcases h with ⟨hcap, hle, hdiff⟩
      exact ⟨hcap, by dsimp; omega, by dsimp; omega⟩
    · injection hstep with hstep
      subst hstep
      rcases h with ⟨hcap, hle, hdiff⟩
      exact ⟨hcap, by dsimp; omega, by dsimp; omega⟩

theorem produceChunk_overrun_exact (s s' : CaptureState) (n : Nat) (h : captureInv s)
    (hstep : produceChunk s n = some s') (hover : s.writeOffset + n - s.readOffset > s.capacity) :
    s'.writeOffset - s'.readOffset = s.capacity ∧ s'.overrunCount = s.overrunCount + 1 := by
  unfold produceChunk at hstep
  split at hstep
  · cases hstep
  · simp only [hover, ↓reduceIte] at hstep
    injection hstep with hstep
    subst hstep
    rcases h with ⟨_, _, _⟩
    exact ⟨by dsimp; omega, rfl⟩

theorem consumeChunk_inv (s s' : CaptureState) (n : Nat) (h : captureInv s)
    (hstep : consumeChunk s n = some s') : captureInv s' := by
  unfold consumeChunk at hstep
  split at hstep
  · cases hstep
  · injection hstep with hstep
    subst hstep
    rcases h with ⟨hcap, hle, hdiff⟩
    exact ⟨hcap, by dsimp; omega, by dsimp; omega⟩

end DxcaCore.EpochLifetime
