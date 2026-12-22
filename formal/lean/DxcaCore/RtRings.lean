/-!
# MixerRt Internal RT SPSC Rings, Per-Voice Circular Queue & RtTraceRing Proofs

Proves unbounded safety, bounds, and accounting conservation for all lock-free
rings/queues inside the hard-RT `MixerRt` IOProc and `RtTraceRing`:
1. `RtCmdRing` (one-empty-slot circular SPSC ring: `MixerRt::tryPushCommand`)
2. `MonotoneSpscRing` (unbounded monotone-index SPSC ring: `RtTraceRing` & `MixerRt` Tap WAV ring)
3. `VoiceQueue` (per-voice `QueueEntry[128]` circular queue + `buffersProcessed` monotonicity)
-/

namespace DxcaCore.RtRings

/-! ## 1. One-Empty-Slot SPSC Ring (`MixerRt::cmdRing_`) -/

structure CmdRingState where
  cap : Nat
  writeIdx : Nat
  readIdx : Nat
  deriving DecidableEq, Repr

def cmdRingInit (cap : Nat) : CmdRingState :=
  { cap := cap, writeIdx := 0, readIdx := 0 }

def CmdRingInv (s : CmdRingState) : Prop :=
  s.cap ≥ 2 ∧ s.writeIdx < s.cap ∧ s.readIdx < s.cap

def cmdRingUsed (s : CmdRingState) : Nat :=
  if s.writeIdx ≥ s.readIdx then s.writeIdx - s.readIdx
  else s.cap - s.readIdx + s.writeIdx

def cmdRingPush (s : CmdRingState) : Option CmdRingState :=
  if s.cap < 2 then
    none
  else
    let next := (s.writeIdx + 1) % s.cap
    if next = s.readIdx then none
    else some { s with writeIdx := next }

def cmdRingPop (s : CmdRingState) : Option CmdRingState :=
  if s.cap < 2 ∨ s.readIdx = s.writeIdx then
    none
  else
    some { s with readIdx := (s.readIdx + 1) % s.cap }

theorem cmdRingInit_inv (cap : Nat) (hcap : cap ≥ 2) : CmdRingInv (cmdRingInit cap) :=
  ⟨hcap, by dsimp [cmdRingInit]; omega, by dsimp [cmdRingInit]; omega⟩

theorem cmdRingUsed_lt_cap (s : CmdRingState) (h : CmdRingInv s) : cmdRingUsed s < s.cap := by
  unfold cmdRingUsed
  rcases h with ⟨_, hw, hr⟩
  split <;> omega

theorem cmdRingPush_inv (s s' : CmdRingState) (h : CmdRingInv s)
    (hstep : cmdRingPush s = some s') : CmdRingInv s' := by
  unfold cmdRingPush at hstep
  split at hstep
  · cases hstep
  · dsimp only at hstep
    split at hstep
    · cases hstep
    · injection hstep with hstep; subst hstep
      rcases h with ⟨hcap, _, hr⟩
      exact ⟨hcap, Nat.mod_lt _ (by omega), hr⟩

theorem cmdRingPop_inv (s s' : CmdRingState) (h : CmdRingInv s)
    (hstep : cmdRingPop s = some s') : CmdRingInv s' := by
  unfold cmdRingPop at hstep
  split at hstep
  · cases hstep
  · injection hstep with hstep; subst hstep
    rcases h with ⟨hcap, hw, _⟩
    exact ⟨hcap, hw, Nat.mod_lt _ (by omega)⟩

theorem cmdRingPush_pop_roundtrip (s s1 s2 : CmdRingState) (h : CmdRingInv s)
    (hpush : cmdRingPush s = some s1) (hpop : cmdRingPop s1 = some s2) :
    cmdRingUsed s2 = cmdRingUsed s := by
  unfold cmdRingPush at hpush
  split at hpush
  · cases hpush
  · dsimp only at hpush
    split at hpush
    · cases hpush
    · rename_i hge hne
      injection hpush with hpush; subst hpush
      unfold cmdRingPop at hpop
      split at hpop
      · cases hpop
      · injection hpop with hpop; subst hpop
        rcases h with ⟨hcap, hw, hr⟩
        unfold cmdRingUsed
        dsimp only
        by_cases h1 : s.writeIdx + 1 < s.cap <;> by_cases h2 : s.readIdx + 1 < s.cap
        · have hwn : (s.writeIdx + 1) % s.cap = s.writeIdx + 1 := Nat.mod_eq_of_lt h1
          have hrn : (s.readIdx + 1) % s.cap = s.readIdx + 1 := Nat.mod_eq_of_lt h2
          rw [hwn, hrn] at *; split <;> split <;> omega
        · have hwn : (s.writeIdx + 1) % s.cap = s.writeIdx + 1 := Nat.mod_eq_of_lt h1
          have hrn : (s.readIdx + 1) % s.cap = 0 := by
            have heq : s.readIdx + 1 = s.cap := by omega
            rw [heq, Nat.mod_self]
          rw [hwn, hrn] at *; split <;> split <;> omega
        · have hwn : (s.writeIdx + 1) % s.cap = 0 := by
            have heq : s.writeIdx + 1 = s.cap := by omega
            rw [heq, Nat.mod_self]
          have hrn : (s.readIdx + 1) % s.cap = s.readIdx + 1 := Nat.mod_eq_of_lt h2
          rw [hwn, hrn] at *; split <;> split <;> omega
        · have hwn : (s.writeIdx + 1) % s.cap = 0 := by
            have heq : s.writeIdx + 1 = s.cap := by omega
            rw [heq, Nat.mod_self]
          have hrn : (s.readIdx + 1) % s.cap = 0 := by
            have heq : s.readIdx + 1 = s.cap := by omega
            rw [heq, Nat.mod_self]
          rw [hwn, hrn] at *; split <;> split <;> omega

/-! ## 2. Unbounded Monotone-Index SPSC Ring (`RtTraceRing` & `MixerRt` Tap Ring) -/

structure SpscState where
  cap : Nat
  writeIdx : Nat
  readIdx : Nat
  dropped : Nat
  pushed : Nat
  popped : Nat
  deriving DecidableEq, Repr

def spscInit (cap : Nat) : SpscState :=
  { cap := cap, writeIdx := 0, readIdx := 0, dropped := 0, pushed := 0, popped := 0 }

def SpscInv (s : SpscState) : Prop :=
  s.cap > 0 ∧
  s.readIdx ≤ s.writeIdx ∧
  s.writeIdx - s.readIdx ≤ s.cap ∧
  s.pushed = s.popped + (s.writeIdx - s.readIdx)

def spscTryPush (s : SpscState) : SpscState × Bool :=
  if s.writeIdx - s.readIdx ≥ s.cap then
    ({ s with dropped := s.dropped + 1 }, false)
  else
    ({ s with writeIdx := s.writeIdx + 1, pushed := s.pushed + 1 }, true)

def spscTryPop (s : SpscState) : SpscState × Bool :=
  if s.readIdx ≥ s.writeIdx then
    (s, false)
  else
    ({ s with readIdx := s.readIdx + 1, popped := s.popped + 1 }, true)

theorem spscInit_inv (cap : Nat) (hcap : cap > 0) : SpscInv (spscInit cap) :=
  ⟨hcap, Nat.le_refl 0, Nat.zero_le cap, rfl⟩

theorem spscTryPush_inv (s : SpscState) (h : SpscInv s) : SpscInv (spscTryPush s).1 := by
  unfold spscTryPush
  rcases h with ⟨hcap, hle, hdiff, hcons⟩
  split
  · exact ⟨hcap, hle, hdiff, hcons⟩
  · exact ⟨hcap, by dsimp; omega, by dsimp; omega, by dsimp; omega⟩

theorem spscTryPop_inv (s : SpscState) (h : SpscInv s) : SpscInv (spscTryPop s).1 := by
  unfold spscTryPop
  rcases h with ⟨hcap, hle, hdiff, hcons⟩
  split
  · exact ⟨hcap, hle, hdiff, hcons⟩
  · exact ⟨hcap, by dsimp; omega, by dsimp; omega, by dsimp; omega⟩

theorem spscTryPush_slot_in_bounds (s : SpscState) (h : SpscInv s) :
    s.writeIdx % s.cap < s.cap := Nat.mod_lt _ h.1

/-! ## 3. Per-Voice Circular Queue (`MixerRt::VoiceSlot`) -/

structure VoiceQueueState where
  cap : Nat
  head : Nat
  count : Nat
  buffersProcessed : Nat
  deriving DecidableEq, Repr

def vqInit (cap : Nat) : VoiceQueueState :=
  { cap := cap, head := 0, count := 0, buffersProcessed := 0 }

def VqInv (s : VoiceQueueState) : Prop :=
  s.cap > 0 ∧ s.head < s.cap ∧ s.count ≤ s.cap

def vqEnqueue (s : VoiceQueueState) : Option (VoiceQueueState × Nat) :=
  if s.cap = 0 ∨ s.count ≥ s.cap then
    none
  else
    let tail := (s.head + s.count) % s.cap
    some ({ s with count := s.count + 1 }, tail)

def vqConsumeHead (s : VoiceQueueState) : Option VoiceQueueState :=
  if s.cap = 0 ∨ s.count = 0 then
    none
  else
    some { s with
      head := (s.head + 1) % s.cap
      count := s.count - 1
      buffersProcessed := s.buffersProcessed + 1 }

def vqResetStatic (s : VoiceQueueState) : VoiceQueueState :=
  { s with head := 0, count := 0 }

theorem vqInit_inv (cap : Nat) (hcap : cap > 0) : VqInv (vqInit cap) :=
  ⟨hcap, hcap, Nat.zero_le cap⟩

theorem vqEnqueue_inv (s s' : VoiceQueueState) (tail : Nat) (h : VqInv s)
    (hstep : vqEnqueue s = some (s', tail)) :
    VqInv s' ∧ tail < s.cap := by
  unfold vqEnqueue at hstep
  split at hstep
  · cases hstep
  · injection hstep with hpair
    injection hpair with hs htail
    subst hs; subst htail
    rcases h with ⟨hcap, hhd, hcnt⟩
    exact ⟨⟨hcap, hhd, by dsimp; omega⟩, Nat.mod_lt _ hcap⟩

theorem vqConsumeHead_inv (s s' : VoiceQueueState) (h : VqInv s)
    (hstep : vqConsumeHead s = some s') :
    VqInv s' ∧ s.buffersProcessed < s'.buffersProcessed := by
  unfold vqConsumeHead at hstep
  split at hstep
  · cases hstep
  · injection hstep with hstep; subst hstep
    rcases h with ⟨hcap, _, hcnt⟩
    exact ⟨⟨hcap, Nat.mod_lt _ hcap, by dsimp; omega⟩, by dsimp; omega⟩

theorem vqResetStatic_inv (s : VoiceQueueState) (h : VqInv s) : VqInv (vqResetStatic s) :=
  ⟨h.1, h.1, Nat.zero_le _⟩

/-! ## 4. Flat POD Projections for Direct C++23 `dxca_cpp_fn%` Extraction -/

structure RtRingStepFlat where
  ok : Bool
  slotIdx : Nat
  nextIdx : Nat
  deriving DecidableEq, Repr

def cmdRingUsedFlat (cap writeIdx readIdx : Nat) : Nat :=
  if writeIdx ≥ readIdx then writeIdx - readIdx
  else cap - readIdx + writeIdx

def cmdRingPushFlat (cap writeIdx readIdx : Nat) : RtRingStepFlat :=
  if cap < 2 then
    { ok := false, slotIdx := 0, nextIdx := writeIdx }
  else
    let next := (writeIdx + 1) % cap
    if next == readIdx then
      { ok := false, slotIdx := 0, nextIdx := writeIdx }
    else
      { ok := true, slotIdx := writeIdx % cap, nextIdx := next }

def cmdRingPopFlat (cap writeIdx readIdx : Nat) : RtRingStepFlat :=
  if cap < 2 || readIdx == writeIdx then
    { ok := false, slotIdx := 0, nextIdx := readIdx }
  else
    { ok := true, slotIdx := readIdx % cap, nextIdx := (readIdx + 1) % cap }

def spscTryPushFlat (cap writeIdx readIdx : Nat) : RtRingStepFlat :=
  if cap == 0 || writeIdx < readIdx || writeIdx - readIdx ≥ cap then
    { ok := false, slotIdx := 0, nextIdx := writeIdx }
  else
    { ok := true, slotIdx := writeIdx % cap, nextIdx := writeIdx + 1 }

def spscTryPopFlat (cap writeIdx readIdx : Nat) : RtRingStepFlat :=
  if cap == 0 || readIdx ≥ writeIdx then
    { ok := false, slotIdx := 0, nextIdx := readIdx }
  else
    { ok := true, slotIdx := readIdx % cap, nextIdx := readIdx + 1 }

structure VqStepFlat where
  ok : Bool
  slotIdx : Nat
  nextHead : Nat
  nextCount : Nat
  deriving DecidableEq, Repr

def vqEnqueueFlat (cap head count : Nat) : VqStepFlat :=
  if cap == 0 || count ≥ cap then
    { ok := false, slotIdx := 0, nextHead := head, nextCount := count }
  else
    { ok := true, slotIdx := (head + count) % cap, nextHead := head, nextCount := count + 1 }

def vqConsumeHeadFlat (cap head count : Nat) : VqStepFlat :=
  if cap == 0 || count == 0 then
    { ok := false, slotIdx := 0, nextHead := head, nextCount := count }
  else
    { ok := true, slotIdx := head % cap, nextHead := (head + 1) % cap, nextCount := count - 1 }

theorem cmdRingPushFlat_matches (s : CmdRingState) :
    (cmdRingPushFlat s.cap s.writeIdx s.readIdx).ok = (cmdRingPush s).isSome := by
  unfold cmdRingPushFlat cmdRingPush
  by_cases hcap : s.cap < 2
  · simp [hcap]
  · simp only [hcap, ↓reduceIte]
    by_cases hfull : (s.writeIdx + 1) % s.cap = s.readIdx
    · simp [hfull]
    · simp [hfull]

theorem cmdRingPopFlat_matches (s : CmdRingState) :
    (cmdRingPopFlat s.cap s.writeIdx s.readIdx).ok = (cmdRingPop s).isSome := by
  unfold cmdRingPopFlat cmdRingPop
  by_cases h1 : s.cap < 2
  · simp [h1]
  · by_cases h2 : s.readIdx = s.writeIdx
    · simp [h1, h2]
    · simp [h1, h2]

theorem spscTryPushFlat_matches (s : SpscState) (h : SpscInv s) :
    (spscTryPushFlat s.cap s.writeIdx s.readIdx).ok = (spscTryPush s).2 := by
  rcases h with ⟨hcap, hle, _, _⟩
  unfold spscTryPushFlat spscTryPush
  have hnz : (s.cap == 0) = false := by simp [Nat.ne_of_gt hcap]
  have hnlt : ¬ (s.writeIdx < s.readIdx) := by omega
  by_cases hfull : s.writeIdx - s.readIdx ≥ s.cap
  · simp [hnz, hnlt, hfull]
  · simp [hnz, hnlt, hfull]

theorem spscTryPopFlat_matches (s : SpscState) (h : SpscInv s) :
    (spscTryPopFlat s.cap s.writeIdx s.readIdx).ok = (spscTryPop s).2 := by
  rcases h with ⟨hcap, _, _, _⟩
  unfold spscTryPopFlat spscTryPop
  have hnz : (s.cap == 0) = false := by simp [Nat.ne_of_gt hcap]
  by_cases hempty : s.readIdx ≥ s.writeIdx
  · simp [hnz, hempty]
  · simp [hnz, hempty]

theorem vqEnqueueFlat_matches (s : VoiceQueueState) :
    (vqEnqueueFlat s.cap s.head s.count).ok = (vqEnqueue s).isSome := by
  unfold vqEnqueueFlat vqEnqueue
  by_cases h1 : s.cap = 0
  · simp [h1]
  · by_cases h2 : s.count ≥ s.cap
    · simp [h1, h2]
    · simp [h1, h2]

theorem vqConsumeHeadFlat_matches (s : VoiceQueueState) :
    (vqConsumeHeadFlat s.cap s.head s.count).ok = (vqConsumeHead s).isSome := by
  unfold vqConsumeHeadFlat vqConsumeHead
  by_cases h1 : s.cap = 0
  · simp [h1]
  · by_cases h2 : s.count = 0
    · simp [h1, h2]
    · simp [h1, h2]

end DxcaCore.RtRings
