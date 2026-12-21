/-!
# Multi-Frontend Shared MixerRt Resource ID Partitioning

Models `include/dxca/id_space.h` and proves that every PE frontend
(`openal32`, `dsound`, `xaudio2`, `mmdevapi`/WASAPI, `sapi`, `dxcaasio`)
operates on strictly bounded (`[1, kMax)`), pairwise-disjoint resource ID
intervals across Voices, Buffers, EFX/EAX Effects, and EFX Filters.
-/

namespace DxcaCore.IdSpace

structure IdRange where
  base : Nat
  count : Nat
  deriving DecidableEq, Repr

def IdRange.hi (r : IdRange) : Nat := r.base + r.count

def IdRange.contains (r : IdRange) (id : Nat) : Prop :=
  r.base ≤ id ∧ id < r.hi

def IdRange.withinCap (r : IdRange) (cap : Nat) : Bool :=
  decide (r.count > 0 ∧ 1 ≤ r.base ∧ r.hi ≤ cap)

def IdRange.disjoint (a b : IdRange) : Bool :=
  decide (a.hi ≤ b.base ∨ b.hi ≤ a.base)

def allWithinCap (rs : List IdRange) (cap : Nat) : Bool :=
  rs.all (fun r => r.withinCap cap)

def allDisjointWith (r : IdRange) (rs : List IdRange) : Bool :=
  rs.all (fun other => r.disjoint other)

def allPairwiseDisjoint : List IdRange → Bool
  | [] => true
  | r :: rest => allDisjointWith r rest && allPairwiseDisjoint rest

def totalCount (rs : List IdRange) : Nat :=
  rs.foldl (fun acc r => acc + r.count) 0

-- Global MixerRt capacities (matches include/dxca/id_space.h and mixer_rt.hpp).
def kMaxVoices : Nat := 256
def kMaxBuffers : Nat := 4096
def kMaxEfxEffects : Nat := 64
def kMaxEfxFilters : Nat := 64
def kMaxAuxSlots : Nat := 18

-- Voice ranges: exact partition of [1, 255].
def rOpenAlVoice : IdRange := ⟨1, 64⟩
def rDsoundVoice : IdRange := ⟨65, 64⟩
def rXAudio2Voice : IdRange := ⟨129, 64⟩
def rXactVoice : IdRange := ⟨193, 28⟩
def rWasapiVoice : IdRange := ⟨221, 16⟩
def rSapiVoice : IdRange := ⟨237, 7⟩
def rAsioVoice : IdRange := ⟨244, 4⟩
def rDmusVoice : IdRange := ⟨248, 8⟩

def voiceRanges : List IdRange :=
  [rOpenAlVoice, rDsoundVoice, rXAudio2Voice, rXactVoice,
   rWasapiVoice, rSapiVoice, rAsioVoice, rDmusVoice]

-- Buffer ranges: exact partition of [1, 4095].
def rOpenAlBuffer : IdRange := ⟨1, 1535⟩
def rDsoundBuffer : IdRange := ⟨1536, 512⟩
def rXAudio2Buffer : IdRange := ⟨2048, 1504⟩
def rXactBuffer : IdRange := ⟨3552, 200⟩
def rDmusBuffer : IdRange := ⟨3752, 8⟩
def rAsioBuffer : IdRange := ⟨3760, 40⟩
def rWasapiBuffer : IdRange := ⟨3800, 232⟩
def rSapiBuffer : IdRange := ⟨4032, 64⟩

def bufferRanges : List IdRange :=
  [rOpenAlBuffer, rDsoundBuffer, rXAudio2Buffer, rXactBuffer,
   rDmusBuffer, rAsioBuffer, rWasapiBuffer, rSapiBuffer]

-- EFX/EAX Effect ranges within [1, 63].
def rOpenAlEffect : IdRange := ⟨1, 48⟩
def rDsoundFxEffect : IdRange := ⟨49, 4⟩
def rDsoundEaxEffect : IdRange := ⟨53, 4⟩
def rOpenAlEax20Effect : IdRange := ⟨57, 4⟩
def rXAudio2FxEffect : IdRange := ⟨61, 1⟩
def rXAudio2ReverbEffect : IdRange := ⟨62, 1⟩

def effectRanges : List IdRange :=
  [rOpenAlEffect, rDsoundFxEffect, rDsoundEaxEffect,
   rOpenAlEax20Effect, rXAudio2FxEffect, rXAudio2ReverbEffect]

-- EFX Filter ranges: exact partition of [1, 63].
def rOpenAlFilter : IdRange := ⟨1, 32⟩
def rOpenAlEaxFilter : IdRange := ⟨33, 8⟩
def rDsoundEaxFilter : IdRange := ⟨41, 7⟩
def rXAudio2Filter : IdRange := ⟨48, 16⟩

def filterRanges : List IdRange :=
  [rOpenAlFilter, rOpenAlEaxFilter, rDsoundEaxFilter, rXAudio2Filter]

-- AuxSlot ranges: exact 1-based pairwise-disjoint partition of [1, 18].
def rOpenAlAuxSlot : IdRange := ⟨1, 4⟩
def rOpenAlEaxAuxSlot : IdRange := ⟨5, 4⟩
def rDsoundEaxAuxSlot : IdRange := ⟨9, 4⟩
def rDsoundFxAuxSlot : IdRange := ⟨13, 4⟩
def rXAudio2AuxSlot : IdRange := ⟨17, 2⟩

def auxSlotRanges : List IdRange :=
  [rOpenAlAuxSlot, rOpenAlEaxAuxSlot, rDsoundEaxAuxSlot, rDsoundFxAuxSlot, rXAudio2AuxSlot]

/-- Soundness of the boolean `disjoint` check: no ID can belong to both ranges. -/
theorem disjoint_no_overlap (a b : IdRange) (h : a.disjoint b = true) (id : Nat)
    (ha : a.contains id) (hb : b.contains id) : False := by
  unfold IdRange.disjoint at h
  simp only [decide_eq_true_eq] at h
  rcases ha with ⟨ha1, ha2⟩
  rcases hb with ⟨hb1, hb2⟩
  omega

/-- Soundness of `withinCap`: every ID in the range is non-zero and strictly below `cap`. -/
theorem withinCap_bounds (r : IdRange) (cap id : Nat)
    (hw : r.withinCap cap = true) (hc : r.contains id) :
    1 ≤ id ∧ id < cap := by
  unfold IdRange.withinCap at hw
  simp only [decide_eq_true_eq] at hw
  rcases hw with ⟨_, hbase, hhi⟩
  rcases hc with ⟨hc1, hc2⟩
  omega

theorem voices_within_cap : allWithinCap voiceRanges kMaxVoices = true := by decide
theorem voices_pairwise_disjoint : allPairwiseDisjoint voiceRanges = true := by decide
theorem voices_exact_partition : totalCount voiceRanges = kMaxVoices - 1 := by decide

theorem buffers_within_cap : allWithinCap bufferRanges kMaxBuffers = true := by decide
theorem buffers_pairwise_disjoint : allPairwiseDisjoint bufferRanges = true := by decide
theorem buffers_exact_partition : totalCount bufferRanges = kMaxBuffers - 1 := by decide

theorem effects_within_cap : allWithinCap effectRanges kMaxEfxEffects = true := by decide
theorem effects_pairwise_disjoint : allPairwiseDisjoint effectRanges = true := by decide

theorem filters_within_cap : allWithinCap filterRanges kMaxEfxFilters = true := by decide
theorem filters_pairwise_disjoint : allPairwiseDisjoint filterRanges = true := by decide
theorem filters_exact_partition : totalCount filterRanges = kMaxEfxFilters - 1 := by decide

/-- DirectSound EAX 4.0/5.0 4-slot effect IDs (`base + slotIdx`) stay strictly in `[1, 64)`. -/
theorem dsound_eax45_slots_in_bounds (slotIdx : Nat) (h : slotIdx < 4) :
    1 ≤ rDsoundEaxEffect.base + slotIdx ∧ rDsoundEaxEffect.base + slotIdx < kMaxEfxEffects := by
  simp only [rDsoundEaxEffect, kMaxEfxEffects]
  omega

/-- DirectSound SetFX 4-slot effect IDs (`base + slotIdx`) stay strictly in `[1, 64)`. -/
theorem dsound_fx_slots_in_bounds (slotIdx : Nat) (h : slotIdx < 4) :
    1 ≤ rDsoundFxEffect.base + slotIdx ∧ rDsoundFxEffect.base + slotIdx < kMaxEfxEffects := by
  simp only [rDsoundFxEffect, kMaxEfxEffects]
  omega

/-- OpenAL EAX 2.0-5.0 4-slot effect IDs (`base + slotIdx`) stay strictly in `[1, 64)`. -/
theorem openal_eax45_slots_in_bounds (slotIdx : Nat) (h : slotIdx < 4) :
    1 ≤ rOpenAlEax20Effect.base + slotIdx ∧ rOpenAlEax20Effect.base + slotIdx < kMaxEfxEffects := by
  simp only [rOpenAlEax20Effect, kMaxEfxEffects]
  omega

/-- DirectSound EAX Direct+Aux filter IDs (`base + idx`) stay strictly in `[1, 64)`. -/
theorem dsound_eax_filters_in_bounds (idx : Nat) (h : idx < 7) :
    1 ≤ rDsoundEaxFilter.base + idx ∧ rDsoundEaxFilter.base + idx < kMaxEfxFilters := by
  simp only [rDsoundEaxFilter, kMaxEfxFilters]
  omega

/-- OpenAL EAX Direct+Aux filter IDs (`base + idx`) stay strictly in `[1, 64)`. -/
theorem openal_eax_filters_in_bounds (idx : Nat) (h : idx < 8) :
    1 ≤ rOpenAlEaxFilter.base + idx ∧ rOpenAlEaxFilter.base + idx < kMaxEfxFilters := by
  simp only [rOpenAlEaxFilter, kMaxEfxFilters]
  omega

theorem auxSlots_within_cap : allWithinCap auxSlotRanges (kMaxAuxSlots + 1) = true := by decide
theorem auxSlots_pairwise_disjoint : allPairwiseDisjoint auxSlotRanges = true := by decide
theorem auxSlots_exact_partition : totalCount auxSlotRanges = kMaxAuxSlots := by decide

theorem dsound_eax_aux_slots_in_bounds (slotIdx : Nat) (h : slotIdx < 4) :
    1 ≤ rDsoundEaxAuxSlot.base + slotIdx ∧ rDsoundEaxAuxSlot.base + slotIdx ≤ kMaxAuxSlots := by
  simp only [rDsoundEaxAuxSlot, kMaxAuxSlots]
  omega

theorem dsound_fx_aux_slots_in_bounds (slotIdx : Nat) (h : slotIdx < 4) :
    1 ≤ rDsoundFxAuxSlot.base + slotIdx ∧ rDsoundFxAuxSlot.base + slotIdx ≤ kMaxAuxSlots := by
  simp only [rDsoundFxAuxSlot, kMaxAuxSlots]
  omega

theorem openal_eax_aux_slots_in_bounds (slotIdx : Nat) (h : slotIdx < 4) :
    1 ≤ rOpenAlEaxAuxSlot.base + slotIdx ∧ rOpenAlEaxAuxSlot.base + slotIdx ≤ kMaxAuxSlots := by
  simp only [rOpenAlEaxAuxSlot, kMaxAuxSlots]
  omega

theorem xaudio2_aux_slots_in_bounds (slotIdx : Nat) (h : slotIdx < 2) :
    1 ≤ rXAudio2AuxSlot.base + slotIdx ∧ rXAudio2AuxSlot.base + slotIdx ≤ kMaxAuxSlots := by
  simp only [rXAudio2AuxSlot, kMaxAuxSlots]
  omega

/-- Per-voice inline LPF filter storage index (`voiceId * 5 + sendIdx`, where `0 = direct`, `1..4 = aux[0..3]`). -/
def voiceInlineFilterSlot (voiceId sendIdx : Nat) : Nat :=
  voiceId * 5 + sendIdx

/-- Distinct voices NEVER alias each other's inline EAX direct or aux LPF filter state. -/
theorem voiceInlineFilter_no_aliasing (v1 v2 s1 s2 : Nat)
    (hs1 : s1 < 5) (hs2 : s2 < 5) (hne : v1 ≠ v2) :
    voiceInlineFilterSlot v1 s1 ≠ voiceInlineFilterSlot v2 s2 := by
  unfold voiceInlineFilterSlot
  omega

theorem voiceInlineFilter_in_bounds (v s : Nat) (hv : v < kMaxVoices) (hs : s < 5) :
    voiceInlineFilterSlot v s < kMaxVoices * 5 := by
  unfold voiceInlineFilterSlot
  omega

/-- Owned slot lease projection: returns `0` (invalid sentinel) whenever a frontend
    failed to acquire a slot (`owned = false`) or `slotIdx ≥ count`, preventing slot-0 aliasing. -/
def slotLeaseId (owned : Bool) (slotIdx base count : Nat) : Nat :=
  if owned = true ∧ slotIdx < count then base + slotIdx else 0

theorem slotLeaseId_zero_when_unowned (slotIdx base count : Nat) :
    slotLeaseId false slotIdx base count = 0 := rfl

theorem slotLeaseId_in_range (slotIdx base count : Nat) (h : slotIdx < count) :
    slotLeaseId true slotIdx base count = base + slotIdx ∧
    base ≤ slotLeaseId true slotIdx base count ∧
    slotLeaseId true slotIdx base count < base + count := by
  unfold slotLeaseId
  simp only [true_and, h, ↓reduceIte]
  omega

/-- Oracle helper: validate a single range `(base, count, cap)`. -/
def checkRangeWithin (base count cap : Nat) : Bool :=
  (IdRange.mk base count).withinCap cap

/-- Oracle helper: validate pairwise disjointness of two ranges. -/
def checkRangesDisjoint (b1 c1 b2 c2 : Nat) : Bool :=
  (IdRange.mk b1 c1).disjoint (IdRange.mk b2 c2)

end DxcaCore.IdSpace
