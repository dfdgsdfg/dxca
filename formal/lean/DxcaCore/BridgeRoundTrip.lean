import DxcaCore.ControlRing

/-!
# PE Control-Ring Writer <-> Unix `drainStep` Round-Trip & SharedPcmPool Allocator

Proves end-to-end PE -> Unix framing fidelity:
1. Any valid packet planned by `planPeControlWrite` (`winedxca_bridge.cpp::submitPacketLocked`)
   is decoded losslessly with ZERO drops by Unix `DxcaCore.ControlRing.drainStep`
   across all three paths: direct write, wrap-pad (< 16B tail), and wrap-NOP (>= 16B tail).
2. `planPcmPoolAlloc` (`winedxca_bridge.cpp::winedxca_alloc_pcm_slice`) produces aligned,
   in-bounds, WoW64-safe slices and signals `needsFlush = true` whenever wrapping to offset 0.
-/

namespace DxcaCore.BridgeRoundTrip

open DxcaCore.ControlRing

/-! ## 1. PE Control-Ring Writer & Round-Trip Theorems -/

inductive PeWriteMode where
  | direct
  | wrapPad
  | wrapNop (nopPayload : Nat)
  deriving DecidableEq, Repr

structure PeWritePlan where
  mode : PeWriteMode
  pktRingPos : Nat
  nextWrite : Nat
  deriving DecidableEq, Repr

/-- Exact Nat model of `winedxca_bridge.cpp::submitPacketLocked`. -/
def planPeControlWrite (cap r w payloadBytes : Nat) : Option PeWritePlan :=
  if cap < kPacketHeaderBytes + kMaxPayloadBytes ∨ cap % 8 ≠ 0 ∨
     payloadBytes > kMaxPayloadBytes ∨ payloadBytes % 8 ≠ 0 ∨
     r > w ∨ w - r > cap then
    none
  else
    let totalBytes := kPacketHeaderBytes + payloadBytes
    let ringPos := w % cap
    let contig := cap - ringPos
    let freeBytes := cap - (w - r)
    if contig < totalBytes then
      if freeBytes < contig + totalBytes then
        none
      else if contig < kPacketHeaderBytes then
        some { mode := .wrapPad, pktRingPos := 0, nextWrite := w + contig + totalBytes }
      else
        some { mode := .wrapNop (contig - kPacketHeaderBytes),
               pktRingPos := 0,
               nextWrite := w + contig + totalBytes }
    else
      if freeBytes < totalBytes then
        none
      else
        some { mode := .direct, pktRingPos := ringPos, nextWrite := w + totalBytes }

theorem peWrite_preserves_ring_bound (cap r w payloadBytes : Nat) (plan : PeWritePlan)
    (hok : planPeControlWrite cap r w payloadBytes = some plan) :
    w < plan.nextWrite ∧ plan.nextWrite - r ≤ cap := by
  unfold planPeControlWrite at hok
  split at hok
  · cases hok
  · dsimp only at hok
    split at hok
    · split at hok
      · cases hok
      · split at hok <;> (injection hok with hok; subst hok; dsimp [kPacketHeaderBytes] at *; omega)
    · split at hok
      · cases hok
      · injection hok with hok; subst hok; dsimp [kPacketHeaderBytes] at *; omega

/-- Direct-write round-trip: Unix `drainStep` dispatches the exact PE packet at `w % cap`. -/
theorem peWrite_drainStep_direct_roundtrip (cap r w payloadBytes : Nat) (plan : PeWritePlan)
    (hok : planPeControlWrite cap r w payloadBytes = some plan)
    (hdirect : plan.mode = .direct) :
    drainStep cap w plan.nextWrite payloadBytes =
      { action := .dispatchPacket plan.pktRingPos payloadBytes, nextRead := plan.nextWrite } := by
  unfold planPeControlWrite at hok
  split at hok
  · cases hok
  · rename_i hpre
    dsimp only at hok
    split at hok
    · split at hok
      · cases hok
      · split at hok <;> (injection hok with hok; subst hok; cases hdirect)
    · rename_i hnotwrap
      split at hok
      · cases hok
      · injection hok with hok; subst hok
        unfold drainStep
        have hcapne : cap ≠ 0 := by dsimp [kPacketHeaderBytes, kMaxPayloadBytes] at hpre; omega
        have hlt : w < w + (kPacketHeaderBytes + payloadBytes) := by dsimp [kPacketHeaderBytes]; omega
        have hcge : ¬(cap - w % cap < kPacketHeaderBytes) := by omega
        have hage : ¬(w + (kPacketHeaderBytes + payloadBytes) - w < kPacketHeaderBytes) := by omega
        have hokpkt : ¬(payloadBytes > kMaxPayloadBytes ∨ payloadBytes % 8 ≠ 0 ∨
            kPacketHeaderBytes + payloadBytes > w + (kPacketHeaderBytes + payloadBytes) - w ∨
            kPacketHeaderBytes + payloadBytes > cap - w % cap) := by omega
        simp only [hlt, hcapne, hcge, hage, hokpkt, ↓reduceIte]

/-- Wrap-pad round-trip (tail < 16B): Step 1 skips wrap pad; Step 2 dispatches exact packet at 0. -/
theorem peWrite_drainStep_wrapPad_roundtrip (cap r w payloadBytes : Nat) (plan : PeWritePlan)
    (hok : planPeControlWrite cap r w payloadBytes = some plan)
    (hwrap : plan.mode = .wrapPad) :
    let wMid := w + (cap - w % cap)
    drainStep cap w plan.nextWrite 0 = { action := .skipWrapPad, nextRead := wMid } ∧
    drainStep cap wMid plan.nextWrite payloadBytes =
      { action := .dispatchPacket 0 payloadBytes, nextRead := plan.nextWrite } := by
  unfold planPeControlWrite at hok
  split at hok
  · cases hok
  · rename_i hpre
    dsimp only at hok
    split at hok
    · split at hok
      · cases hok
      · split at hok
        · rename_i _ _ htailLt
          injection hok with hok; subst hok
          have hcapPos : 0 < cap := by dsimp [kPacketHeaderBytes, kMaxPayloadBytes] at hpre; omega
          have hcapne : cap ≠ 0 := by omega
          have hmod : w % cap < cap := Nat.mod_lt w hcapPos
          have hmidMod : (w + (cap - w % cap)) % cap = 0 := by
            have h1 : w + (cap - w % cap) = (w / cap + 1) * cap := by
              have hdm := Nat.div_add_mod w cap
              rw [Nat.add_mul, Nat.one_mul, Nat.mul_comm (w / cap) cap]
              omega
            rw [h1, Nat.mul_mod_left]
          constructor
          · unfold drainStep
            have hlt1 : w < w + (cap - w % cap) + (kPacketHeaderBytes + payloadBytes) := by
              dsimp [kPacketHeaderBytes]; omega
            have hav1 : ¬(w + (cap - w % cap) + (kPacketHeaderBytes + payloadBytes) - w < cap - w % cap) := by
              omega
            simp only [hlt1, hcapne, htailLt, hav1, ↓reduceIte]
          · unfold drainStep
            have hlt2 : w + (cap - w % cap) < w + (cap - w % cap) + (kPacketHeaderBytes + payloadBytes) := by
              dsimp [kPacketHeaderBytes]; omega
            have hcge2 : ¬(cap - 0 < kPacketHeaderBytes) := by
              dsimp [kPacketHeaderBytes, kMaxPayloadBytes] at *; omega
            have hage2 : ¬(w + (cap - w % cap) + (kPacketHeaderBytes + payloadBytes) -
                (w + (cap - w % cap)) < kPacketHeaderBytes) := by omega
            have hok2 : ¬(payloadBytes > kMaxPayloadBytes ∨ payloadBytes % 8 ≠ 0 ∨
                kPacketHeaderBytes + payloadBytes >
                  w + (cap - w % cap) + (kPacketHeaderBytes + payloadBytes) - (w + (cap - w % cap)) ∨
                kPacketHeaderBytes + payloadBytes > cap - 0) := by
              dsimp [kPacketHeaderBytes, kMaxPayloadBytes] at *; omega
            simp only [hlt2, hcapne, hmidMod, hcge2, hage2, hok2, ↓reduceIte]
        · injection hok with hok; subst hok; cases hwrap
    · split at hok
      · cases hok
      · injection hok with hok; subst hok; cases hwrap

/-- Wrap-NOP round-trip (tail >= 16B and < totalBytes): Step 1 dispatches NOP covering tail;
    Step 2 dispatches the real packet at offset 0. -/
theorem peWrite_drainStep_wrapNop_roundtrip (cap r w payloadBytes nopPayload : Nat)
    (plan : PeWritePlan)
    (hw8 : w % 8 = 0)
    (hok : planPeControlWrite cap r w payloadBytes = some plan)
    (hwrap : plan.mode = .wrapNop nopPayload) :
    let wMid := w + (cap - w % cap)
    drainStep cap w plan.nextWrite nopPayload =
      { action := .dispatchPacket (w % cap) nopPayload, nextRead := wMid } ∧
    drainStep cap wMid plan.nextWrite payloadBytes =
      { action := .dispatchPacket 0 payloadBytes, nextRead := plan.nextWrite } := by
  unfold planPeControlWrite at hok
  split at hok
  · cases hok
  · rename_i hpre
    dsimp only at hok
    split at hok
    · split at hok
      · cases hok
      · split at hok
        · injection hok with hok; subst hok; cases hwrap
        · rename_i hwrapLt _ htailGe
          injection hok with hok; subst hok
          injection hwrap with hnopEq
          have hcapPos : 0 < cap := by dsimp [kPacketHeaderBytes, kMaxPayloadBytes] at hpre; omega
          have hcapne : cap ≠ 0 := by omega
          have hmod : w % cap < cap := Nat.mod_lt w hcapPos
          have hcap8 : cap % 8 = 0 := by omega
          have hmod8 : (w % cap) % 8 = 0 := by
            have hdm := Nat.div_add_mod w cap
            have hcapD : 8 ∣ cap := Nat.dvd_of_mod_eq_zero hcap8
            have hwD : 8 ∣ w := Nat.dvd_of_mod_eq_zero hw8
            have hmulD : 8 ∣ cap * (w / cap) := Nat.dvd_trans hcapD (Nat.dvd_mul_right cap _)
            have hremD : 8 ∣ w % cap := (Nat.dvd_add_right hmulD).mp (by rw [hdm]; exact hwD)
            exact Nat.mod_eq_zero_of_dvd hremD
          have hnop8 : nopPayload % 8 = 0 := by
            dsimp [kPacketHeaderBytes] at hnopEq htailGe
            omega
          have hmidMod : (w + (cap - w % cap)) % cap = 0 := by
            have h1 : w + (cap - w % cap) = (w / cap + 1) * cap := by
              have hdm := Nat.div_add_mod w cap
              rw [Nat.add_mul, Nat.one_mul, Nat.mul_comm (w / cap) cap]
              omega
            rw [h1, Nat.mul_mod_left]
          constructor
          · unfold drainStep
            have hlt1 : w < w + (cap - w % cap) + (kPacketHeaderBytes + payloadBytes) := by
              dsimp [kPacketHeaderBytes]; omega
            have hav1 : ¬(w + (cap - w % cap) + (kPacketHeaderBytes + payloadBytes) - w <
                kPacketHeaderBytes) := by omega
            have hok1 : ¬(nopPayload > kMaxPayloadBytes ∨ nopPayload % 8 ≠ 0 ∨
                kPacketHeaderBytes + nopPayload >
                  w + (cap - w % cap) + (kPacketHeaderBytes + payloadBytes) - w ∨
                kPacketHeaderBytes + nopPayload > cap - w % cap) := by
              dsimp [kPacketHeaderBytes, kMaxPayloadBytes] at *; omega
            have hnext1 : w + (kPacketHeaderBytes + nopPayload) = w + (cap - w % cap) := by omega
            simp only [hlt1, hcapne, htailGe, hav1, hok1, hnext1, ↓reduceIte]
          · unfold drainStep
            have hlt2 : w + (cap - w % cap) < w + (cap - w % cap) + (kPacketHeaderBytes + payloadBytes) := by
              dsimp [kPacketHeaderBytes]; omega
            have hcge2 : ¬(cap - 0 < kPacketHeaderBytes) := by
              dsimp [kPacketHeaderBytes, kMaxPayloadBytes] at *; omega
            have hage2 : ¬(w + (cap - w % cap) + (kPacketHeaderBytes + payloadBytes) -
                (w + (cap - w % cap)) < kPacketHeaderBytes) := by omega
            have hok2 : ¬(payloadBytes > kMaxPayloadBytes ∨ payloadBytes % 8 ≠ 0 ∨
                kPacketHeaderBytes + payloadBytes >
                  w + (cap - w % cap) + (kPacketHeaderBytes + payloadBytes) - (w + (cap - w % cap)) ∨
                kPacketHeaderBytes + payloadBytes > cap - 0) := by
              dsimp [kPacketHeaderBytes, kMaxPayloadBytes] at *; omega
            simp only [hlt2, hcapne, hmidMod, hcge2, hage2, hok2, ↓reduceIte]
    · split at hok
      · cases hok
      · injection hok with hok; subst hok; cases hwrap

/-! ## 2. PE SharedPcmPool Circular Slab Allocator (`winedxca_alloc_pcm_slice`) -/

structure PcmAllocPlan where
  offset : Nat
  nextCursor : Nat
  needsFlush : Bool
  deriving DecidableEq, Repr

def effPcmAlign (alignment : Nat) : Nat := max 16 alignment

/-- Exact Nat model of `winedxca_alloc_pcm_slice` with safe division-based alignment
    (valid for ANY `alignment`, not only powers of two). -/
def planPcmPoolAlloc (poolBytes cursor byteSize alignment : Nat) : Option PcmAllocPlan :=
  if byteSize = 0 ∨ poolBytes < 2 ∨ byteSize > poolBytes / 2 then
    none
  else
    let a := effPcmAlign alignment
    let alignedOff := ((cursor + (a - 1)) / a) * a
    if alignedOff + byteSize > poolBytes then
      some { offset := 0, nextCursor := byteSize, needsFlush := true }
    else
      some { offset := alignedOff, nextCursor := alignedOff + byteSize, needsFlush := false }

theorem pcmAlloc_in_bounds (poolBytes cursor byteSize alignment : Nat) (plan : PcmAllocPlan)
    (hok : planPcmPoolAlloc poolBytes cursor byteSize alignment = some plan) :
    plan.offset + byteSize ≤ poolBytes ∧
    plan.nextCursor = plan.offset + byteSize ∧
    plan.offset % effPcmAlign alignment = 0 := by
  unfold planPcmPoolAlloc at hok
  split at hok
  · cases hok
  · dsimp only at hok
    split at hok
    · injection hok with hok; subst hok
      exact ⟨by dsimp; omega, by dsimp; omega, Nat.zero_mod _⟩
    · injection hok with hok; subst hok
      exact ⟨by dsimp; omega, rfl, Nat.mul_mod_left _ _⟩

theorem pcmAlloc_wrap_flushes (poolBytes cursor byteSize alignment : Nat) (plan : PcmAllocPlan)
    (hok : planPcmPoolAlloc poolBytes cursor byteSize alignment = some plan)
    (hflush : plan.needsFlush = true) :
    plan.offset = 0 ∧ plan.nextCursor = byteSize := by
  unfold planPcmPoolAlloc at hok
  split at hok
  · cases hok
  · dsimp only at hok
    split at hok
    · injection hok with hok; subst hok; exact ⟨rfl, rfl⟩
    · injection hok with hok; subst hok; cases hflush

/-- Flat POD projection of `planPeControlWrite` for direct C++23 `dxca_cpp_fn%` extraction.
    `modeCode`: 0 = direct, 1 = wrapPad, 2 = wrapNop. -/
structure PeWritePlanFlat where
  ok : Bool
  modeCode : Nat
  nopPayloadBytes : Nat
  pktRingPos : Nat
  nextWrite : Nat
  deriving DecidableEq, Repr

def planPeControlWriteFlat (cap r w payloadBytes : Nat) : PeWritePlanFlat :=
  if cap < kPacketHeaderBytes + kMaxPayloadBytes ∨ cap % 8 ≠ 0 ∨
     payloadBytes > kMaxPayloadBytes ∨ payloadBytes % 8 ≠ 0 ∨
     r > w ∨ w - r > cap then
    { ok := false, modeCode := 0, nopPayloadBytes := 0, pktRingPos := 0, nextWrite := 0 }
  else
    let totalBytes := kPacketHeaderBytes + payloadBytes
    let ringPos := w % cap
    let contig := cap - ringPos
    let freeBytes := cap - (w - r)
    if contig < totalBytes then
      if freeBytes < contig + totalBytes then
        { ok := false, modeCode := 0, nopPayloadBytes := 0, pktRingPos := 0, nextWrite := 0 }
      else if contig < kPacketHeaderBytes then
        { ok := true, modeCode := 1, nopPayloadBytes := 0, pktRingPos := 0,
          nextWrite := w + contig + totalBytes }
      else
        { ok := true, modeCode := 2, nopPayloadBytes := contig - kPacketHeaderBytes,
          pktRingPos := 0, nextWrite := w + contig + totalBytes }
    else
      if freeBytes < totalBytes then
        { ok := false, modeCode := 0, nopPayloadBytes := 0, pktRingPos := 0, nextWrite := 0 }
      else
        { ok := true, modeCode := 0, nopPayloadBytes := 0, pktRingPos := ringPos,
          nextWrite := w + totalBytes }

theorem planPeControlWriteFlat_matches (cap r w payloadBytes : Nat) :
    (planPeControlWriteFlat cap r w payloadBytes).ok =
      (planPeControlWrite cap r w payloadBytes).isSome := by
  unfold planPeControlWriteFlat planPeControlWrite
  split
  · rfl
  · dsimp only
    split
    · split
      · rfl
      · split <;> rfl
    · split <;> rfl

/-- Flat POD projection of `planPcmPoolAlloc` for direct C++23 `dxca_cpp_fn%` extraction. -/
structure PcmAllocPlanFlat where
  ok : Bool
  offset : Nat
  nextCursor : Nat
  needsFlush : Bool
  deriving DecidableEq, Repr

def planPcmPoolAllocFlat (poolBytes cursor byteSize alignment : Nat) : PcmAllocPlanFlat :=
  if byteSize = 0 ∨ poolBytes < 2 ∨ byteSize > poolBytes / 2 then
    { ok := false, offset := 0, nextCursor := 0, needsFlush := false }
  else
    let a := effPcmAlign alignment
    let alignedOff := ((cursor + (a - 1)) / a) * a
    if alignedOff + byteSize > poolBytes then
      { ok := true, offset := 0, nextCursor := byteSize, needsFlush := true }
    else
      { ok := true, offset := alignedOff, nextCursor := alignedOff + byteSize, needsFlush := false }

theorem planPcmPoolAllocFlat_matches (poolBytes cursor byteSize alignment : Nat) :
    (planPcmPoolAllocFlat poolBytes cursor byteSize alignment).ok =
      (planPcmPoolAlloc poolBytes cursor byteSize alignment).isSome := by
  unfold planPcmPoolAllocFlat planPcmPoolAlloc
  split
  · rfl
  · dsimp only
    split <;> rfl

end DxcaCore.BridgeRoundTrip
