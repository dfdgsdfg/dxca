/-!
# SharedControlRing Unbounded Protocol & Byte-Ring Framing Proofs

Proves safety and byte-framing bounds for `dxca::protocol::ControlRingModel`
and `AudioSession::drainControlRing()` over arbitrary unbounded `Nat` positions
and capacities (lifting the finite `MaxSeq` bound of TLA+ TLC).
-/

namespace DxcaCore.ControlRing

inductive DoorbellState where
  | idle
  | awake
  | sleeping
  deriving DecidableEq, Repr

inductive ProdPc where
  | ready
  | checkDoorbell
  deriving DecidableEq, Repr

inductive ConsPc where
  | running
  | setSleep
  | recheck
  | asleep
  deriving DecidableEq, Repr

structure State where
  capacity : Nat
  writePos : Nat
  readPos : Nat
  doorbell : DoorbellState
  prodPc : ProdPc
  consPc : ConsPc
  doorbellWakes : Nat
  packetsSent : Nat
  deriving DecidableEq, Repr

def init (cap : Nat) : State :=
  { capacity := cap
    writePos := 0
    readPos := 0
    doorbell := .idle
    prodPc := .ready
    consPc := .running
    doorbellWakes := 0
    packetsSent := 0 }

def headTailBounded (s : State) : Prop :=
  s.readPos ≤ s.writePos ∧ s.writePos - s.readPos ≤ s.capacity

def noLostWakeup (s : State) : Prop :=
  ¬(s.consPc = .asleep ∧ s.prodPc = .ready ∧ s.writePos > s.readPos ∧ s.doorbell = .sleeping)

/-- Inductive invariant strengthening `headTailBounded` and `noLostWakeup`. -/
def Inv (s : State) : Prop :=
  s.capacity > 0 ∧
  headTailBounded s ∧
  ((s.consPc = .recheck ∨ s.consPc = .asleep) → s.doorbell ≠ .idle) ∧
  (s.consPc = .asleep →
    s.doorbell = .awake ∨ s.writePos = s.readPos ∨ s.prodPc = .checkDoorbell)

def prodWrite (s : State) : Option State :=
  if s.prodPc = .ready ∧ s.writePos - s.readPos < s.capacity then
    some { s with
      writePos := s.writePos + 1
      packetsSent := s.packetsSent + 1
      prodPc := .checkDoorbell }
  else
    none

def prodCheckDoorbell (s : State) : Option State :=
  if s.prodPc = .checkDoorbell then
    if s.doorbell = .sleeping then
      some { s with
        doorbell := .awake
        doorbellWakes := s.doorbellWakes + 1
        prodPc := .ready }
    else
      some { s with prodPc := .ready }
  else
    none

def consConsume (s : State) : Option State :=
  if s.consPc = .running ∧ s.readPos < s.writePos then
    some { s with readPos := s.readPos + 1 }
  else
    none

def consTrySleep (s : State) : Option State :=
  if s.consPc = .running ∧ s.writePos = s.readPos then
    some { s with consPc := .setSleep }
  else
    none

def consSetSleep (s : State) : Option State :=
  if s.consPc = .setSleep then
    some { s with doorbell := .sleeping, consPc := .recheck }
  else
    none

def consRecheck (s : State) : Option State :=
  if s.consPc = .recheck then
    if s.readPos < s.writePos then
      some { s with doorbell := .awake, consPc := .running }
    else
      some { s with consPc := .asleep }
  else
    none

def consWake (s : State) : Option State :=
  if s.consPc = .asleep ∧ s.doorbell = .awake then
    some { s with consPc := .running, doorbell := .idle }
  else
    none

theorem init_inv (cap : Nat) (hcap : cap > 0) : Inv (init cap) := by
  refine ⟨hcap, ⟨Nat.le_refl 0, Nat.zero_le cap⟩, ?_, ?_⟩
  · intro h; rcases h with h | h <;> cases h
  · intro h; cases h

theorem inv_headTailBounded (s : State) (h : Inv s) : headTailBounded s := h.2.1

theorem inv_noLostWakeup (s : State) (h : Inv s) : noLostWakeup s := by
  intro ⟨hasleep, hready, hgt, hsleep⟩
  have hdisj := h.2.2.2 hasleep
  rcases hdisj with hawake | heq | hchk
  · rw [hsleep] at hawake; cases hawake
  · omega
  · rw [hready] at hchk; cases hchk

theorem prodWrite_inv (s s' : State) (h : Inv s) (hstep : prodWrite s = some s') : Inv s' := by
  unfold prodWrite at hstep
  split at hstep
  · rename_i hcond
    injection hstep with hstep
    subst hstep
    rcases h with ⟨hcap, ⟨hle, hdiff⟩, hnonidle, _⟩
    refine ⟨hcap, ⟨by dsimp; omega, by dsimp; omega⟩, hnonidle, ?_⟩
    intro _
    exact Or.inr (Or.inr rfl)
  · cases hstep

theorem prodCheckDoorbell_inv (s s' : State) (h : Inv s)
    (hstep : prodCheckDoorbell s = some s') : Inv s' := by
  unfold prodCheckDoorbell at hstep
  split at hstep
  · split at hstep
    · injection hstep with hstep
      subst hstep
      rcases h with ⟨hcap, hht, _, _⟩
      refine ⟨hcap, hht, ?_, fun _ => Or.inl rfl⟩
      intro _ hidle
      cases hidle
    · rename_i hchk hnsleep
      injection hstep with hstep
      subst hstep
      rcases h with ⟨hcap, hht, hnonidle, _⟩
      refine ⟨hcap, hht, hnonidle, ?_⟩
      intro hasleep
      have hne := hnonidle (Or.inr hasleep)
      cases hdb : s.doorbell with
      | idle => exact absurd hdb hne
      | sleeping => exact absurd hdb hnsleep
      | awake => exact Or.inl rfl
  · cases hstep

theorem consConsume_inv (s s' : State) (h : Inv s) (hstep : consConsume s = some s') : Inv s' := by
  unfold consConsume at hstep
  split at hstep
  · rename_i hcond
    injection hstep with hstep
    subst hstep
    rcases h with ⟨hcap, ⟨hle, hdiff⟩, hnonidle, hasleep⟩
    refine ⟨hcap, ⟨by dsimp; omega, by dsimp; omega⟩, ?_, ?_⟩
    · intro hpc
      rcases hpc with hpc | hpc <;> rw [hcond.1] at hpc <;> cases hpc
    · intro hpc
      rw [hcond.1] at hpc; cases hpc
  · cases hstep

theorem consTrySleep_inv (s s' : State) (h : Inv s)
    (hstep : consTrySleep s = some s') : Inv s' := by
  unfold consTrySleep at hstep
  split at hstep
  · injection hstep with hstep
    subst hstep
    rcases h with ⟨hcap, hht, _, _⟩
    refine ⟨hcap, hht, ?_, ?_⟩
    · intro hpc; rcases hpc with hpc | hpc <;> cases hpc
    · intro hpc; cases hpc
  · cases hstep

theorem consSetSleep_inv (s s' : State) (h : Inv s)
    (hstep : consSetSleep s = some s') : Inv s' := by
  unfold consSetSleep at hstep
  split at hstep
  · injection hstep with hstep
    subst hstep
    rcases h with ⟨hcap, hht, _, _⟩
    refine ⟨hcap, hht, ?_, ?_⟩
    · intro _ hidle; cases hidle
    · intro hpc; cases hpc
  · cases hstep

theorem consRecheck_inv (s s' : State) (h : Inv s)
    (hstep : consRecheck s = some s') : Inv s' := by
  unfold consRecheck at hstep
  split at hstep
  · rename_i hrec
    split at hstep
    · injection hstep with hstep
      subst hstep
      rcases h with ⟨hcap, hht, _, _⟩
      refine ⟨hcap, hht, ?_, ?_⟩
      · intro hpc; rcases hpc with hpc | hpc <;> cases hpc
      · intro hpc; cases hpc
    · rename_i hnotlt
      injection hstep with hstep
      subst hstep
      rcases h with ⟨hcap, ⟨hle, hdiff⟩, hnonidle, _⟩
      refine ⟨hcap, ⟨hle, hdiff⟩, ?_, ?_⟩
      · intro _
        exact hnonidle (Or.inl hrec)
      · intro _
        exact Or.inr (Or.inl (by dsimp; omega))
  · cases hstep

theorem consWake_inv (s s' : State) (h : Inv s) (hstep : consWake s = some s') : Inv s' := by
  unfold consWake at hstep
  split at hstep
  · injection hstep with hstep
    subst hstep
    rcases h with ⟨hcap, hht, _, _⟩
    refine ⟨hcap, hht, ?_, ?_⟩
    · intro hpc; rcases hpc with hpc | hpc <;> cases hpc
    · intro hpc; cases hpc
  · cases hstep

/-!
## Byte-Ring Drain Framing (`AudioSession::drainControlRing`)

Models one iteration of `AudioSession::drainControlRing()` over arbitrary
unbounded byte offsets `r ≤ w` and ring capacity `cap > 0`.
-/

def kPacketHeaderBytes : Nat := 16
def kMaxPayloadBytes : Nat := 256

inductive DrainAction where
  | idle
  | skipWrapPad
  | dispatchPacket (ringPos payloadBytes : Nat)
  | dropAndSkip (dropped : Nat)
  deriving DecidableEq, Repr

structure DrainStepResult where
  action : DrainAction
  nextRead : Nat
  deriving DecidableEq, Repr

/-- Exact single-step model of `AudioSession::drainControlRing()`. -/
def drainStep (cap r w pktPayload : Nat) : DrainStepResult :=
  if r < w then
    if cap = 0 then
      { action := .dropAndSkip 1, nextRead := w }
    else
      let avail := w - r
      let ringPos := r % cap
      let contigToEnd := cap - ringPos
      if contigToEnd < kPacketHeaderBytes then
        if avail < contigToEnd then
          { action := .dropAndSkip 1, nextRead := w }
        else
          { action := .skipWrapPad, nextRead := r + contigToEnd }
      else if avail < kPacketHeaderBytes then
        { action := .dropAndSkip 1, nextRead := w }
      else
        let totalBytes := kPacketHeaderBytes + pktPayload
        if pktPayload > kMaxPayloadBytes ∨ pktPayload % 8 ≠ 0 ∨
           totalBytes > avail ∨ totalBytes > contigToEnd then
          let cand :=
            if pktPayload = 0 ∧ totalBytes ≤ contigToEnd ∧ totalBytes ≤ avail then
              r + kPacketHeaderBytes
            else
              r + contigToEnd
          let nextR := if cand > w then w else cand
          { action := .dropAndSkip 1, nextRead := nextR }
        else
          { action := .dispatchPacket ringPos pktPayload, nextRead := r + totalBytes }
  else
    { action := .idle, nextRead := r }

theorem drainStep_bounded (cap r w pktPayload : Nat) (hle : r ≤ w) :
    let res := drainStep cap r w pktPayload
    r ≤ res.nextRead ∧ res.nextRead ≤ w := by
  unfold drainStep
  split
  · split
    · exact ⟨hle, Nat.le_refl w⟩
    · rename_i hlt hcap
      have hpos : 0 < cap := Nat.pos_of_ne_zero hcap
      have hmod : r % cap < cap := Nat.mod_lt r hpos
      dsimp only
      split
      · split
        · exact ⟨hle, Nat.le_refl w⟩
        · dsimp; omega
      · split
        · exact ⟨hle, Nat.le_refl w⟩
        · split
          · split <;> split <;> (dsimp; omega)
          · dsimp; omega
  · exact ⟨Nat.le_refl r, hle⟩

theorem drainStep_strict_progress (cap r w pktPayload : Nat) (hlt : r < w) :
    r < (drainStep cap r w pktPayload).nextRead := by
  unfold drainStep
  simp only [hlt, ↓reduceIte]
  split
  · exact hlt
  · rename_i hcap
    have hpos : 0 < cap := Nat.pos_of_ne_zero hcap
    have hmod : r % cap < cap := Nat.mod_lt r hpos
    split
    · split
      · exact hlt
      · dsimp; omega
    · split
      · exact hlt
      · split
        · split <;> split <;> (dsimp; omega)
        · dsimp [kPacketHeaderBytes]; omega

theorem drainStep_dispatch_in_bounds (cap r w pktPayload ringPos payloadBytes : Nat)
    (hact : (drainStep cap r w pktPayload).action = .dispatchPacket ringPos payloadBytes) :
    cap > 0 ∧
    payloadBytes ≤ kMaxPayloadBytes ∧
    payloadBytes % 8 = 0 ∧
    ringPos + kPacketHeaderBytes + payloadBytes ≤ cap ∧
    r + kPacketHeaderBytes + payloadBytes ≤ w := by
  unfold drainStep at hact
  split at hact
  · split at hact
    · cases hact
    · rename_i hlt hcap
      have hpos : 0 < cap := Nat.pos_of_ne_zero hcap
      have hmod : r % cap < cap := Nat.mod_lt r hpos
      dsimp only at hact
      split at hact
      · split at hact <;> cases hact
      · split at hact
        · cases hact
        · split at hact
          · cases hact
          · rename_i hnotbad
            injection hact with hrp hpb
            subst hrp; subst hpb
            omega
  · cases hact

/-- Flat POD projection of `drainStep` for direct C++23 `dxca_cpp_fn%` extraction. -/
structure ControlRingDrainStepFlat where
  actionCode : Nat
  ringPos : Nat
  payloadBytes : Nat
  nextRead : Nat
  dropped : Nat
  deriving DecidableEq, Repr

def drainStepFlat (cap r w pktPayload : Nat) : ControlRingDrainStepFlat :=
  if r < w then
    if cap = 0 then
      { actionCode := 3, ringPos := 0, payloadBytes := 0, nextRead := w, dropped := 1 }
    else
      let avail := w - r
      let ringPos := r % cap
      let contigToEnd := cap - ringPos
      if contigToEnd < kPacketHeaderBytes then
        if avail < contigToEnd then
          { actionCode := 3, ringPos := 0, payloadBytes := 0, nextRead := w, dropped := 1 }
        else
          { actionCode := 1, ringPos := 0, payloadBytes := 0, nextRead := r + contigToEnd, dropped := 0 }
      else if avail < kPacketHeaderBytes then
        { actionCode := 3, ringPos := 0, payloadBytes := 0, nextRead := w, dropped := 1 }
      else
        let totalBytes := kPacketHeaderBytes + pktPayload
        if pktPayload > kMaxPayloadBytes ∨ pktPayload % 8 ≠ 0 ∨
           totalBytes > avail ∨ totalBytes > contigToEnd then
          let cand :=
            if pktPayload = 0 ∧ totalBytes ≤ contigToEnd ∧ totalBytes ≤ avail then
              r + kPacketHeaderBytes
            else
              r + contigToEnd
          let nextR := if cand > w then w else cand
          { actionCode := 3, ringPos := 0, payloadBytes := 0, nextRead := nextR, dropped := 1 }
        else
          { actionCode := 2, ringPos := ringPos, payloadBytes := pktPayload,
            nextRead := r + totalBytes, dropped := 0 }
  else
    { actionCode := 0, ringPos := 0, payloadBytes := 0, nextRead := r, dropped := 0 }

theorem drainStepFlat_matches_drainStep (cap r w pktPayload : Nat) :
    (drainStepFlat cap r w pktPayload).nextRead = (drainStep cap r w pktPayload).nextRead := by
  unfold drainStepFlat drainStep
  split
  · split
    · rfl
    · dsimp only
      split
      · split <;> rfl
      · split
        · rfl
        · split <;> rfl
  · rfl

end DxcaCore.ControlRing
