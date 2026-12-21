/-!
# OpenAL Source Queue Refcount Conservation & MixerRt PCM/Resampler/HRIR Index Bounds

Final discrete safety seal for `dxca`:
1. OpenAL PE source queue (`src/openal/openal32.cpp`) synchronized with `MixerRt::kMaxVoiceQueue`
   via `DXCA_ID_MAX_VOICE_QUEUE = 128` (`include/dxca/id_space.h`), plus exact `attachedCount`
   reference-count conservation across static bind, queue, unqueue, detach-all, and delete-buffer.
2. `MixerRt::computeDecodedLayout` / `decodePcmToFloat` (`src/dxca/dsp/mixer_rt.cpp`):
   proves for all 25 `DXCA_FMT_*` formats that `frames * outChannels ≤ byteLength`
   (32-bit overflow freedom) and `frames * inBpf ≤ byteLength` (source read bounds).
3. `MixerRt::sampleVoice` (`wrapResampleIndex`) and `hrirHist_` circular delay-line indexing:
   proves unconditional in-bounds array indexing and zero unsigned underflow.
-/

namespace DxcaCore.OpenAlAndDspBounds

/-! ## 1. OpenAL Source Queue & Buffer `attachedCount` Refcount Conservation -/

def kMaxSourceFifo : Nat := 128

structure OalSourceBufState where
  queueCap : Nat
  fifoCount : Nat
  staticAttached : Bool
  attachedCount : Nat
  deriving DecidableEq, Repr

def oalInit (cap : Nat := kMaxSourceFifo) : OalSourceBufState :=
  { queueCap := cap, fifoCount := 0, staticAttached := false, attachedCount := 0 }

def oalRefInv (st : OalSourceBufState) : Prop :=
  st.fifoCount ≤ st.queueCap ∧
  st.attachedCount = st.fifoCount + (if st.staticAttached then 1 else 0)

def oalSetStatic (st : OalSourceBufState) (attach : Bool) : OalSourceBufState :=
  -- Detach existing static & queued refs first, then optionally bind a static buffer.
  { queueCap := st.queueCap
    fifoCount := 0
    staticAttached := attach
    attachedCount := if attach then 1 else 0 }

def oalQueueBuffers (st : OalSourceBufState) (nb : Nat) : Option OalSourceBufState :=
  if st.staticAttached ∨ st.fifoCount + nb > st.queueCap then
    none
  else
    some { st with
      fifoCount := st.fifoCount + nb
      attachedCount := st.attachedCount + nb }

def oalUnqueueBuffers (st : OalSourceBufState) (nb processed : Nat) : Option OalSourceBufState :=
  if nb > processed ∨ nb > st.fifoCount then
    none
  else
    some { st with
      fifoCount := st.fifoCount - nb
      attachedCount := st.attachedCount - nb }

def oalDetachAll (st : OalSourceBufState) : OalSourceBufState :=
  { st with fifoCount := 0, staticAttached := false, attachedCount := 0 }

def oalCanDeleteBuffer (st : OalSourceBufState) : Bool :=
  decide (st.attachedCount = 0)

theorem oalInit_inv (cap : Nat) : oalRefInv (oalInit cap) := by
  simp [oalRefInv, oalInit]

theorem oalSetStatic_inv (st : OalSourceBufState) (attach : Bool) :
    oalRefInv (oalSetStatic st attach) := by
  cases attach <;> simp [oalRefInv, oalSetStatic]

theorem oalQueueBuffers_inv (st st' : OalSourceBufState) (nb : Nat)
    (hinv : oalRefInv st) (h : oalQueueBuffers st nb = some st') :
    oalRefInv st' ∧ st'.fifoCount ≤ st.queueCap := by
  unfold oalQueueBuffers at h
  split at h
  · cases h
  · rename_i hok
    cases h
    rcases hinv with ⟨hcap, hcnt⟩
    dsimp only [oalRefInv]
    have hns : st.staticAttached = false := by
      cases hs : st.staticAttached
      · rfl
      · exfalso; exact hok (Or.inl hs)
    rw [hns] at hcnt ⊢
    simp only [Bool.false_eq_true, ↓reduceIte, Nat.add_zero] at hcnt ⊢
    omega

theorem oalUnqueueBuffers_inv (st st' : OalSourceBufState) (nb proc : Nat)
    (hinv : oalRefInv st) (h : oalUnqueueBuffers st nb proc = some st') :
    oalRefInv st' := by
  unfold oalUnqueueBuffers at h
  split at h
  · cases h
  · rename_i hok
    cases h
    rcases hinv with ⟨hcap, hcnt⟩
    dsimp only [oalRefInv]
    cases hs : st.staticAttached <;> simp only [hs, Bool.false_eq_true, ↓reduceIte] at hcnt ⊢ <;> omega

theorem oalDetachAll_zeros_refs (st : OalSourceBufState) :
    let st' := oalDetachAll st
    oalRefInv st' ∧ st'.fifoCount = 0 ∧ st'.staticAttached = false ∧ st'.attachedCount = 0 := by
  simp [oalDetachAll, oalRefInv]

theorem oalDeleteBuffer_rejects_attached (st : OalSourceBufState) (h : st.attachedCount > 0) :
    oalCanDeleteBuffer st = false := by
  unfold oalCanDeleteBuffer
  simp only [decide_eq_false_iff_not]
  omega

theorem oalDeleteBuffer_requires_detached (st : OalSourceBufState)
    (hinv : oalRefInv st) (hdel : oalCanDeleteBuffer st = true) :
    st.fifoCount = 0 ∧ st.staticAttached = false := by
  unfold oalCanDeleteBuffer at hdel
  simp only [decide_eq_true_eq] at hdel
  rcases hinv with ⟨_, hcnt⟩
  cases hs : st.staticAttached
  · simp only [hs, Bool.false_eq_true, ↓reduceIte] at hcnt
    exact ⟨by omega, rfl⟩
  · simp only [hs, ↓reduceIte] at hcnt
    omega

/-! ## 2. PCM Decode Layout (`computeDecodedLayout` / `decodePcmToFloat`) -/

structure PcmFormatSpec where
  inChannels : Nat
  outChannels : Nat
  sampleBits : Nat
  isFloat : Bool
  deriving DecidableEq, Repr

/-- Exact format table matching `include/dxca/shared_planes.h` and `mixer_rt.cpp::inspectFormat`. -/
def inspectFormat (fmt : Nat) : Option PcmFormatSpec :=
  match fmt with
  | 1  => some ⟨1, 1, 8,  false⟩  -- DXCA_FMT_MONO8
  | 2  => some ⟨1, 1, 16, false⟩  -- DXCA_FMT_MONO16
  | 3  => some ⟨2, 2, 8,  false⟩  -- DXCA_FMT_STEREO8
  | 4  => some ⟨2, 2, 16, false⟩  -- DXCA_FMT_STEREO16
  | 5  => some ⟨1, 1, 32, true⟩   -- DXCA_FMT_MONO_F32
  | 6  => some ⟨2, 2, 32, true⟩   -- DXCA_FMT_STEREO_F32
  | 7  => some ⟨1, 1, 24, false⟩  -- DXCA_FMT_MONO24
  | 8  => some ⟨2, 2, 24, false⟩  -- DXCA_FMT_STEREO24
  | 9  => some ⟨1, 1, 32, false⟩  -- DXCA_FMT_MONO32
  | 10 => some ⟨2, 2, 32, false⟩  -- DXCA_FMT_STEREO32
  | 11 => some ⟨4, 2, 8,  false⟩  -- DXCA_FMT_QUAD8
  | 12 => some ⟨4, 2, 16, false⟩  -- DXCA_FMT_QUAD16
  | 13 => some ⟨4, 2, 32, true⟩   -- DXCA_FMT_QUAD_F32
  | 14 => some ⟨2, 2, 8,  false⟩  -- DXCA_FMT_REAR8
  | 15 => some ⟨2, 2, 16, false⟩  -- DXCA_FMT_REAR16
  | 16 => some ⟨2, 2, 32, true⟩   -- DXCA_FMT_REAR_F32
  | 17 => some ⟨6, 2, 8,  false⟩  -- DXCA_FMT_51CHN8
  | 18 => some ⟨6, 2, 16, false⟩  -- DXCA_FMT_51CHN16
  | 19 => some ⟨6, 2, 32, true⟩   -- DXCA_FMT_51CHN_F32
  | 20 => some ⟨7, 2, 8,  false⟩  -- DXCA_FMT_61CHN8
  | 21 => some ⟨7, 2, 16, false⟩  -- DXCA_FMT_61CHN16
  | 22 => some ⟨7, 2, 32, true⟩   -- DXCA_FMT_61CHN_F32
  | 23 => some ⟨8, 2, 8,  false⟩  -- DXCA_FMT_71CHN8
  | 24 => some ⟨8, 2, 16, false⟩  -- DXCA_FMT_71CHN16
  | 25 => some ⟨8, 2, 32, true⟩   -- DXCA_FMT_71CHN_F32
  | _  => none

structure DecodedLayout where
  outChannels : Nat
  frames : Nat
  inBytesPerFrame : Nat
  deriving DecidableEq, Repr

def computeDecodedLayout (fmt byteLen : Nat) : Option DecodedLayout :=
  match inspectFormat fmt with
  | none => none
  | some spec =>
    let inBpf := spec.inChannels * (spec.sampleBits / 8)
    some {
      outChannels := spec.outChannels
      frames := byteLen / inBpf
      inBytesPerFrame := inBpf
    }

theorem inspectFormat_spec_bounds (fmt : Nat) (spec : PcmFormatSpec)
    (h : inspectFormat fmt = some spec) :
    let inBpf := spec.inChannels * (spec.sampleBits / 8)
    1 ≤ inBpf ∧ spec.outChannels ≤ inBpf ∧ (spec.outChannels = 1 ∨ spec.outChannels = 2) := by
  unfold inspectFormat at h
  split at h <;> cases h <;> simp

/-- For all 25 valid PCM formats and arbitrary `byteLen`, source reads stay in-bounds and
    `frames * outChannels ≤ byteLen` (so `frames * outChannels` never overflows 32-bit `uint32_t`). -/
theorem pcmLayout_bounds_and_no_overflow (fmt byteLen : Nat) (lay : DecodedLayout)
    (h : computeDecodedLayout fmt byteLen = some lay) :
    1 ≤ lay.inBytesPerFrame ∧
    lay.frames * lay.inBytesPerFrame ≤ byteLen ∧
    lay.frames * lay.outChannels ≤ byteLen := by
  unfold computeDecodedLayout at h
  cases hspec : inspectFormat fmt with
  | none => rw [hspec] at h; cases h
  | some spec =>
    rw [hspec] at h
    cases h
    have ⟨hbpfPos, houtLe, _⟩ := inspectFormat_spec_bounds fmt spec hspec
    dsimp only at hbpfPos houtLe ⊢
    have hdiv : (byteLen / (spec.inChannels * (spec.sampleBits / 8))) *
        (spec.inChannels * (spec.sampleBits / 8)) ≤ byteLen :=
      Nat.div_mul_le_self byteLen (spec.inChannels * (spec.sampleBits / 8))
    have hmul : (byteLen / (spec.inChannels * (spec.sampleBits / 8))) * spec.outChannels ≤
        (byteLen / (spec.inChannels * (spec.sampleBits / 8))) *
        (spec.inChannels * (spec.sampleBits / 8)) :=
      Nat.mul_le_mul_left _ houtLe
    exact ⟨hbpfPos, hdiv, Nat.le_trans hmul hdiv⟩

/-- Flat POD projection of `computeDecodedLayout` reusing `lookupPcmFormat` SSOT. -/
structure DecodedLayoutFlat where
  valid : Bool
  outChannels : Nat
  frames : Nat
  inBytesPerFrame : Nat
  deriving DecidableEq, Repr

def computeDecodedLayoutFromSpec (valid : Bool) (inChannels outChannels sampleBits byteLen : Nat) :
    DecodedLayoutFlat :=
  if !valid then
    { valid := false, outChannels := 0, frames := 0, inBytesPerFrame := 0 }
  else
    let inBpf := inChannels * (sampleBits / 8)
    if inBpf = 0 then
      { valid := false, outChannels := 0, frames := 0, inBytesPerFrame := 0 }
    else
      { valid := true
        outChannels := outChannels
        frames := byteLen / inBpf
        inBytesPerFrame := inBpf }

theorem computeDecodedLayoutFromSpec_matches (fmt byteLen : Nat) :
    match inspectFormat fmt with
    | none =>
      (computeDecodedLayoutFromSpec false 0 0 0 byteLen).valid = false ∧
      computeDecodedLayout fmt byteLen = none
    | some spec =>
      let flat := computeDecodedLayoutFromSpec true spec.inChannels spec.outChannels spec.sampleBits byteLen
      ∃ lay, computeDecodedLayout fmt byteLen = some lay ∧
        flat.valid = true ∧
        flat.outChannels = lay.outChannels ∧
        flat.frames = lay.frames ∧
        flat.inBytesPerFrame = lay.inBytesPerFrame := by
  cases hspec : inspectFormat fmt with
  | none =>
    simp [computeDecodedLayoutFromSpec, computeDecodedLayout, hspec]
  | some spec =>
    have ⟨hbpfPos, _, _⟩ := inspectFormat_spec_bounds fmt spec hspec
    have hbpfNe : spec.inChannels * (spec.sampleBits / 8) ≠ 0 := by omega
    refine ⟨{ outChannels := spec.outChannels
              frames := byteLen / (spec.inChannels * (spec.sampleBits / 8))
              inBytesPerFrame := spec.inChannels * (spec.sampleBits / 8) }, ?_, ?_, ?_, ?_, ?_⟩
    · simp [computeDecodedLayout, hspec]
    · simp [computeDecodedLayoutFromSpec, hbpfNe]
    · simp [computeDecodedLayoutFromSpec, hbpfNe]
    · simp [computeDecodedLayoutFromSpec, hbpfNe]
    · simp [computeDecodedLayoutFromSpec, hbpfNe]

/-! ## 3. Resampler & HRIR History Circular Indexing (`MixerRt`) -/

def wrapResampleIndex (idx : Int) (frameCount : Nat) (wrapLoop : Bool) : Nat :=
  if frameCount = 0 then
    0
  else if idx < 0 then
    if !wrapLoop then
      0
    else
      Int.toNat (idx % (frameCount : Int))
  else
    let u := Int.toNat idx
    if u ≥ frameCount then
      if wrapLoop then u % frameCount else frameCount - 1
    else
      u

theorem wrapResampleIndex_in_bounds (idx : Int) (frameCount : Nat) (wrapLoop : Bool)
    (hfc : frameCount > 0) :
    wrapResampleIndex idx frameCount wrapLoop < frameCount := by
  unfold wrapResampleIndex
  have hne : frameCount ≠ 0 := by omega
  simp only [hne, ↓reduceIte]
  split
  · cases wrapLoop
    · simp only [Bool.not_false, ↓reduceIte]; exact hfc
    · simp only [Bool.not_true, Bool.false_eq_true, ↓reduceIte]
      have hfcPos : (0 : Int) < (frameCount : Int) := by omega
      have hhi : idx % (frameCount : Int) < (frameCount : Int) :=
        Int.emod_lt_of_pos idx hfcPos
      omega
  · split
    · cases wrapLoop
      · simp only [Bool.false_eq_true, ↓reduceIte]; omega
      · simp only [↓reduceIte]; exact Nat.mod_lt _ hfc
    · omega

def hrirHistoryReadIdx (writeIdx delay tap taps : Nat) : Nat :=
  if taps = 0 then
    0
  else
    let histSize := taps * 2
    let effDelay := if delay < taps then delay else taps - 1
    let effTap := if tap < taps then tap else taps - 1
    ((writeIdx % histSize) + histSize - (effDelay + effTap)) % histSize

/-- Proves `effDelay + effTap < 2 * taps`, so `writeIdx + histSize - (effDelay + effTap)`
    cannot underflow unsigned arithmetic in `MixerRt`'s HRIR convolution loop. -/
theorem hrirHistory_no_underflow (delay tap taps : Nat) (ht : taps > 0) :
    let effDelay := if delay < taps then delay else taps - 1
    let effTap := if tap < taps then tap else taps - 1
    effDelay + effTap < taps * 2 := by
  dsimp only
  split <;> split <;> omega

theorem hrirHistoryReadIdx_in_bounds (writeIdx delay tap taps : Nat) (ht : taps > 0) :
    hrirHistoryReadIdx writeIdx delay tap taps < taps * 2 := by
  unfold hrirHistoryReadIdx
  have hne : taps ≠ 0 := by omega
  simp only [hne, ↓reduceIte]
  exact Nat.mod_lt _ (by omega)

/-- Negative control: out-of-range PCM format codes (`0` or `> 25`) are unconditionally rejected
    by `computeDecodedLayout`. -/
theorem pcmLayout_rejects_invalid_format (fmt byteLen : Nat) (hbad : fmt = 0 ∨ fmt > 25) :
    computeDecodedLayout fmt byteLen = none := by
  have hnone : inspectFormat fmt = none := by
    unfold inspectFormat
    split <;> first | rfl | omega
  simp [computeDecodedLayout, hnone]

/-! ## 4. OpenAL Loopback Queue & Offset FSM (`openal32.cpp`) -/

structure OalLoopbackStepFlat where
  fifoCount : Nat
  queueIdx : Nat
  framePos : Nat
  seekPending : Bool
  deriving DecidableEq, Repr

/-- Discrete transition for OpenAL loopback source queue & seek cursor:
    - op=0 (Play): preserves `framePos` if `seekPending`, else resets `framePos = 0`; clears `seekPending`.
    - op=1 (Seek): sets `framePos = arg` and `seekPending = true`.
    - op=2 (AdvanceBuffer): increments `queueIdx` (clamped to `fifoCount`), resets `framePos = 0`.
    - op=3 (Stop): marks all queued buffers processed (`queueIdx = fifoCount`), resets `framePos = 0`.
    - op=4 (Unqueue(nb)): decrements both `fifoCount` and `queueIdx` by `nb` (when `nb ≤ queueIdx ∧ nb ≤ fifoCount`).
    - op=5 (Rewind): resets `queueIdx = 0`, `framePos = 0`, `seekPending = false`. -/
def oalLoopbackStep
    (fifoCount queueIdx framePos : Nat) (seekPending : Bool) (op arg : Nat) :
    OalLoopbackStepFlat :=
  let safeIdx := if queueIdx ≤ fifoCount then queueIdx else fifoCount
  if op = 0 then
    { fifoCount := fifoCount
      queueIdx := safeIdx
      framePos := if seekPending then framePos else 0
      seekPending := false }
  else if op = 1 then
    { fifoCount := fifoCount
      queueIdx := safeIdx
      framePos := arg
      seekPending := true }
  else if op = 2 then
    let nextIdx := if safeIdx < fifoCount then safeIdx + 1 else fifoCount
    { fifoCount := fifoCount, queueIdx := nextIdx, framePos := 0, seekPending := false }
  else if op = 3 then
    { fifoCount := fifoCount, queueIdx := fifoCount, framePos := 0, seekPending := false }
  else if op = 4 then
    let nb := if arg ≤ safeIdx then arg else 0
    { fifoCount := fifoCount - nb
      queueIdx := safeIdx - nb
      framePos := framePos
      seekPending := seekPending }
  else if op = 5 then
    { fifoCount := fifoCount, queueIdx := 0, framePos := 0, seekPending := false }
  else
    { fifoCount := fifoCount, queueIdx := safeIdx, framePos := framePos, seekPending := seekPending }

theorem oalLoopbackStep_preserves_bound (fc qi fp : Nat) (sp : Bool) (op arg : Nat) :
    let r := oalLoopbackStep fc qi fp sp op arg
    r.queueIdx ≤ r.fifoCount := by
  unfold oalLoopbackStep
  dsimp only
  split
  · dsimp only; split <;> omega
  · split
    · dsimp only; split <;> omega
    · split
      · dsimp only; split <;> (split <;> omega)
      · split
        · dsimp only; omega
        · split
          · dsimp only; split <;> (split <;> omega)
          · split
            · dsimp only; omega
            · dsimp only; split <;> omega

theorem oalLoopbackRewind_resets (fc qi fp : Nat) (sp : Bool) :
    let r := oalLoopbackStep fc qi fp sp 5 0
    r.fifoCount = fc ∧ r.queueIdx = 0 ∧ r.framePos = 0 ∧ r.seekPending = false := by
  simp [oalLoopbackStep]

theorem oalLoopbackStop_marks_all_processed (fc qi fp : Nat) (sp : Bool) :
    let r := oalLoopbackStep fc qi fp sp 3 0
    r.queueIdx = fc ∧ r.framePos = 0 ∧ r.seekPending = false := by
  simp [oalLoopbackStep]

theorem oalLoopbackUnqueue_decrements_both (fc qi fp nb : Nat) (sp : Bool)
    (hle : qi ≤ fc) (hnb : nb ≤ qi) :
    let r := oalLoopbackStep fc qi fp sp 4 nb
    r.fifoCount = fc - nb ∧ r.queueIdx = qi - nb := by
  unfold oalLoopbackStep
  simp [hle, hnb]

theorem oalLoopbackPlay_preserves_seek (fc qi seekFrame : Nat) :
    let s1 := oalLoopbackStep fc qi 0 false 1 seekFrame
    let s2 := oalLoopbackStep s1.fifoCount s1.queueIdx s1.framePos s1.seekPending 0 0
    s2.framePos = seekFrame ∧ s2.seekPending = false := by
  simp [oalLoopbackStep]

/-! ## 5. OpenAL 1.1 / EFX / ALC / Capture / Loopback Complete Formal Guards -/

/-- Enforces OpenAL object ID partition `[base, base + count)` (prevents EAX-reserved ID aliasing). -/
def validateOalObjectId (id base count : Nat) : Bool :=
  if id ≥ base ∧ id < base + count then true else false

theorem validateOalObjectId_bounds (id base count : Nat)
    (h : validateOalObjectId id base count = true) :
    base ≤ id ∧ id < base + count := by
  unfold validateOalObjectId at h
  split at h
  · assumption
  · simp at h

/-- Validates `alGen*` count & pointer (`0=OK`, `1=AL_INVALID_VALUE`, `2=AL_OUT_OF_MEMORY`). -/
def validateOalGenCount (n avail : Int) (hasPtr : Bool) : Nat :=
  if n < 0 || (n > 0 && !hasPtr) then 1
  else if n > avail then 2
  else 0

theorem validateOalGenCount_rejects_neg_and_oom :
    validateOalGenCount (-1) 10 true = 1 ∧
    validateOalGenCount 1 10 false = 1 ∧
    validateOalGenCount 0 0 false = 0 ∧
    validateOalGenCount 5 4 true = 2 ∧
    validateOalGenCount 4 4 true = 0 := by
  decide

/-- Saturating buffer `attachedCount` transition (`isAttach=true` increments, `false` decrements). -/
def stepOalAttachRef (attachedCount : Nat) (isAttach : Bool) : Nat :=
  if isAttach then attachedCount + 1
  else if attachedCount > 0 then attachedCount - 1
  else 0

theorem stepOalAttachRef_roundtrip (c : Nat) :
    stepOalAttachRef (stepOalAttachRef c true) false = c := by
  simp [stepOalAttachRef]

/-- Validates `alDeleteBuffers` entry (`0=OK`, `1=SKIP_ZERO`, `2=AL_INVALID_NAME`, `3=AL_INVALID_OPERATION`). -/
def validateOalDeleteBuffer (bid base count attachedCount : Nat) (allocated : Bool) : Nat :=
  if bid == 0 then 1
  else if !validateOalObjectId bid base count || !allocated then 2
  else if attachedCount > 0 then 3
  else 0

theorem validateOalDeleteBuffer_in_use_rejected (bid base count att : Nat)
    (hid : validateOalObjectId bid base count = true) (hpos : bid > 0) (hatt : att > 0) :
    validateOalDeleteBuffer bid base count att true = 3 := by
  unfold validateOalDeleteBuffer
  have hnz : (bid == 0) = false := by simp [Nat.ne_of_gt hpos]
  simp [hnz, hid, hatt]

/-- Validates `alDelete{Sources,Effects,Filters,AuxiliaryEffectSlots}` entry:
    `0=OK`, `1=AL_INVALID_NAME`, `2=AL_INVALID_OPERATION`. -/
def validateOalDeleteResource (id base count : Nat) (allocated inUse : Bool) : Nat :=
  if !validateOalObjectId id base count || !allocated then 1
  else if inUse then 2
  else 0

theorem validateOalDeleteResource_in_use_rejected (id base count : Nat)
    (hid : validateOalObjectId id base count = true) :
    validateOalDeleteResource id base count true true = 2 := by
  simp [validateOalDeleteResource, hid]

/-- OpenAL/ALC first-error latch: preserves the first non-zero error until cleared by read. -/
def latchOalError (currentErr newErr : Nat) : Nat :=
  if currentErr == 0 then newErr else currentErr

theorem latchOalError_preserves_first (cur nxt : Nat) (h : cur ≠ 0) :
    latchOalError cur nxt = cur := by
  unfold latchOalError
  have hnz : (cur == 0) = false := by simp [h]
  simp [hnz]

/-- OpenAL singleton device open transition preventing double `winedxca_session_open` leaks. -/
structure OalDeviceOpenFlat where
  ok : Bool
  callSessionOpen : Bool
  nextOpen : Bool
  deriving DecidableEq, Repr

def stepOalDeviceOpen (alreadyOpen openOk : Bool) : OalDeviceOpenFlat :=
  if alreadyOpen then
    { ok := true, callSessionOpen := false, nextOpen := true }
  else if openOk then
    { ok := true, callSessionOpen := true, nextOpen := true }
  else
    { ok := false, callSessionOpen := false, nextOpen := false }

theorem stepOalDeviceOpen_no_double_open (ok : Bool) :
    (stepOalDeviceOpen true ok).callSessionOpen = false := rfl

/-- Validates `alcCaptureOpenDevice` arguments (`8000 ≤ freq ≤ 192000 ∧ bufferSize > 0`). -/
def validateOalCaptureOpen (freq bufferSize : Int) (formatValid nameValid : Bool) : Bool :=
  if freq ≥ 8000 ∧ freq ≤ 192000 ∧ bufferSize > 0 ∧ formatValid ∧ nameValid then true else false

theorem validateOalCaptureOpen_bounds :
    validateOalCaptureOpen 44100 1024 true true = true ∧
    validateOalCaptureOpen 7999 1024 true true = false ∧
    validateOalCaptureOpen 192001 1024 true true = false ∧
    validateOalCaptureOpen 44100 0 true true = false := by
  decide

/-- Unified overrun-aligned capture availability shared by `ALC_CAPTURE_SAMPLES` and `alcCaptureSamples`. -/
def computeOalCaptureAvailableSamples (writeOff readOff ringCap bpf : Nat) : Nat :=
  if ringCap == 0 || bpf == 0 || writeOff ≤ readOff then 0
  else
    let delta := writeOff - readOff
    let alignedRead :=
      if delta > ringCap then
        let drop := delta - ringCap
        let alignedDrop := ((drop + bpf - 1) / bpf) * bpf
        if readOff + alignedDrop ≤ writeOff then readOff + alignedDrop else writeOff
      else readOff
    (writeOff - alignedRead) / bpf

structure OalCaptureReadFlat where
  ok : Bool
  alignedReadOff : Nat
  needBytes : Nat
  pos : Nat
  firstLen : Nat
  secondLen : Nat
  nextReadOff : Nat
  deriving DecidableEq, Repr

def stepOalCaptureSamples (writeOff readOff ringCap bpf reqSamples : Nat) : OalCaptureReadFlat :=
  if ringCap == 0 || bpf == 0 || reqSamples == 0 || writeOff ≤ readOff then
    { ok := false, alignedReadOff := readOff, needBytes := 0, pos := 0, firstLen := 0, secondLen := 0, nextReadOff := readOff }
  else
    let delta := writeOff - readOff
    let alignedRead :=
      if delta > ringCap then
        let drop := delta - ringCap
        let alignedDrop := ((drop + bpf - 1) / bpf) * bpf
        if readOff + alignedDrop ≤ writeOff then readOff + alignedDrop else writeOff
      else readOff
    let availBytes := writeOff - alignedRead
    let needBytes := reqSamples * bpf
    if availBytes < needBytes || needBytes > ringCap then
      { ok := false, alignedReadOff := alignedRead, needBytes := needBytes, pos := 0, firstLen := 0, secondLen := 0, nextReadOff := alignedRead }
    else
      let pos := alignedRead % ringCap
      let first := min needBytes (ringCap - pos)
      let second := needBytes - first
      { ok := true, alignedReadOff := alignedRead, needBytes := needBytes, pos := pos,
        firstLen := first, secondLen := second, nextReadOff := alignedRead + needBytes }

theorem stepOalCaptureSamples_in_bounds (w r cap bpf req : Nat)
    (hok : (stepOalCaptureSamples w r cap bpf req).ok = true) :
    let p := stepOalCaptureSamples w r cap bpf req
    p.firstLen + p.secondLen = p.needBytes ∧
    p.pos + p.firstLen ≤ cap ∧
    p.secondLen ≤ cap ∧
    p.nextReadOff ≤ w := by
  unfold stepOalCaptureSamples at hok ⊢
  by_cases hpre : (cap == 0 || bpf == 0 || req == 0 || decide (w ≤ r)) = true
  · simp [hpre] at hok
  · simp only [hpre, Bool.false_eq_true, ↓reduceIte] at hok ⊢
    have hcapPos : cap > 0 := by
      cases cap with
      | zero => simp at hpre
      | succ k => omega
    have hwr : ¬ (w ≤ r) := by
      intro hle
      have : (cap == 0 || bpf == 0 || req == 0 || decide (w ≤ r)) = true := by simp [hle]
      exact hpre this
    generalize hal : (if w - r > cap then
        if r + (w - r - cap + bpf - 1) / bpf * bpf ≤ w then
          r + (w - r - cap + bpf - 1) / bpf * bpf
        else w
      else r) = alignedRead at hok ⊢
    have halLe : alignedRead ≤ w := by
      rw [← hal]
      split
      · split <;> omega
      · omega
    by_cases hge : (decide (w - alignedRead < req * bpf) || decide (req * bpf > cap)) = true
    · simp [hge] at hok
    · simp only [hge, Bool.false_eq_true, ↓reduceIte]
      have hposLt : alignedRead % cap < cap := Nat.mod_lt _ hcapPos
      have hnb1 : ¬ (w - alignedRead < req * bpf) := by
        intro hlt
        have : (decide (w - alignedRead < req * bpf) || decide (req * bpf > cap)) = true := by
          simp [hlt]
        exact hge this
      have hnb2 : ¬ (req * bpf > cap) := by
        intro hgt
        have : (decide (w - alignedRead < req * bpf) || decide (req * bpf > cap)) = true := by
          simp [hgt]
        exact hge this
      omega

/-- Loopback channel count for `ALC_*_SOFT` channel enums (`0` = unsupported). -/
def oalLoopbackChannelCount (chEnum : Nat) : Nat :=
  match chEnum with
  | 0x1500 => 1  -- ALC_MONO_SOFT
  | 0x1501 => 2  -- ALC_STEREO_SOFT
  | 0x1503 => 4  -- ALC_QUAD_SOFT
  | 0x1504 => 6  -- ALC_5POINT1_SOFT
  | 0x1505 => 7  -- ALC_6POINT1_SOFT
  | 0x1506 => 8  -- ALC_7POINT1_SOFT
  | _ => 0

def isValidOalLoopbackType (typeEnum : Nat) : Bool :=
  if typeEnum ≥ 0x1400 ∧ typeEnum ≤ 0x1406 then true else false

def validateOalLoopbackFormat (freq : Int) (chEnum typeEnum : Nat) : Bool :=
  if freq > 0 ∧ oalLoopbackChannelCount chEnum > 0 ∧ isValidOalLoopbackType typeEnum then
    true
  else
    false

theorem oalLoopbackChannelCount_bounds (ch : Nat) :
    oalLoopbackChannelCount ch ≤ 8 := by
  unfold oalLoopbackChannelCount
  split <;> omega

/-- Safe IMA4 / MSADPCM block alignment (`blockAlign ≤ 65535` prevents `uint16_t` truncation). -/
structure OalAdpcmFrameFlat where
  valid : Bool
  samplesPerBlock : Nat
  blockAlign : Nat
  deriving DecidableEq, Repr

def validateOalAdpcmBlockAlign (isMsAdpcm : Bool) (channels unpackAlign : Nat) : OalAdpcmFrameFlat :=
  if channels != 1 && channels != 2 then
    { valid := false, samplesPerBlock := 0, blockAlign := 0 }
  else
    let spb := if unpackAlign ≥ 2 then unpackAlign else (if isMsAdpcm then 64 else 65)
    let ba :=
      if isMsAdpcm then channels * (7 + (spb - 2) / 2)
      else channels * (4 + (spb - 1) / 2)
    if ba == 0 || ba > 65535 then
      { valid := false, samplesPerBlock := 0, blockAlign := 0 }
    else
      { valid := true, samplesPerBlock := spb, blockAlign := ba }

theorem validateOalAdpcmBlockAlign_u16_safe (ms : Bool) (ch ua : Nat)
    (hv : (validateOalAdpcmBlockAlign ms ch ua).valid = true) :
    let r := validateOalAdpcmBlockAlign ms ch ua
    1 ≤ r.blockAlign ∧ r.blockAlign ≤ 65535 := by
  unfold validateOalAdpcmBlockAlign at hv ⊢
  by_cases hch : (ch != 1 && ch != 2) = true
  · simp [hch] at hv
  · simp only [hch, Bool.false_eq_true, ↓reduceIte] at hv ⊢
    generalize hba : (if ms = true then
        ch * (7 + ((if ua ≥ 2 then ua else if ms = true then 64 else 65) - 2) / 2)
      else
        ch * (4 + ((if ua ≥ 2 then ua else if ms = true then 64 else 65) - 1) / 2)) = ba at hv ⊢
    by_cases hbad : (ba == 0 || decide (ba > 65535)) = true
    · simp [hbad] at hv
    · simp only [hbad, Bool.false_eq_true, ↓reduceIte]
      have hnz : ba ≠ 0 := by
        intro h0
        have : (ba == 0 || decide (ba > 65535)) = true := by simp [h0]
        exact hbad this
      have hle : ¬ (ba > 65535) := by
        intro hgt
        have : (ba == 0 || decide (ba > 65535)) = true := by simp [hgt]
        exact hbad this
      omega

/-- Validates `alBufferData` arguments (`0=OK`, `1=AL_INVALID_VALUE`, `2=AL_INVALID_ENUM`). -/
def validateOalBufferDataArgs (size freq : Int) (hasData : Bool) (formatValid : Bool) (bpf : Nat) : Nat :=
  if size < 0 || freq ≤ 0 || (size > 0 && !hasData) then 1
  else if !formatValid then 2
  else if bpf > 0 && (size.toNat % bpf) != 0 then 1
  else 0

theorem validateOalBufferDataArgs_align :
    validateOalBufferDataArgs 100 44100 true true 4 = 0 ∧
    validateOalBufferDataArgs 102 44100 true true 4 = 1 ∧
    validateOalBufferDataArgs 100 44100 true false 0 = 2 ∧
    validateOalBufferDataArgs (-4) 44100 true true 4 = 1 := by
  decide

/-- Validates `AL_LOOP_POINTS_SOFT` (`0=OK`, `1=AL_INVALID_OPERATION`, `2=AL_INVALID_VALUE`). -/
def validateOalLoopPoints (attachedCount : Nat) (loopStart loopEnd : Int) (frameCount : Nat) : Nat :=
  if attachedCount > 0 then 1
  else if loopStart < 0 || loopEnd ≤ loopStart || loopEnd > Int.ofNat frameCount then 2
  else 0

theorem validateOalLoopPoints_strict_order (att fc : Nat) (ls le : Int)
    (hok : validateOalLoopPoints att ls le fc = 0) :
    att = 0 ∧ 0 ≤ ls ∧ ls < le ∧ le ≤ Int.ofNat fc := by
  unfold validateOalLoopPoints at hok
  by_cases h1 : att > 0
  · simp [h1] at hok
  · simp only [h1, ↓reduceIte] at hok
    simp at hok ⊢
    omega

/-- Maps OpenAL distance model enum to `DXCA_DIST_*`. -/
structure OalDistModelFlat where
  valid : Bool
  dxcaModel : Nat
  deriving DecidableEq, Repr

def oalMapDistanceModel (alModel : Nat) : OalDistModelFlat :=
  match alModel with
  | 0      => { valid := true, dxcaModel := 0 }
  | 0xD001 => { valid := true, dxcaModel := 1 }
  | 0xD002 => { valid := true, dxcaModel := 2 }
  | 0xD003 => { valid := true, dxcaModel := 3 }
  | 0xD004 => { valid := true, dxcaModel := 4 }
  | 0xD005 => { valid := true, dxcaModel := 5 }
  | 0xD006 => { valid := true, dxcaModel := 6 }
  | _      => { valid := false, dxcaModel := 2 }

theorem oalMapDistanceModel_bounds (m : Nat) :
    (oalMapDistanceModel m).dxcaModel ≤ 6 := by
  unfold oalMapDistanceModel
  split <;> decide

/-- Maps `DXCA_VOICE_*` (0..3) to OpenAL `AL_INITIAL..AL_STOPPED` (`0x1011..0x1014`). -/
def oalMapVoiceState (dxcaState : Nat) : Nat :=
  match dxcaState with
  | 1 => 0x1012  -- AL_PLAYING
  | 2 => 0x1013  -- AL_PAUSED
  | 3 => 0x1014  -- AL_STOPPED
  | _ => 0x1011  -- AL_INITIAL

theorem oalMapVoiceState_valid_enum (s : Nat) :
    0x1011 ≤ oalMapVoiceState s ∧ oalMapVoiceState s ≤ 0x1014 := by
  unfold oalMapVoiceState
  split <;> omega

/-- Canonical OpenAL 1.1 source transport state transition:
    `op`: `0=Play`, `1=Stop`, `2=Pause`, `3=Rewind`, `4=SetBuffer`. -/
def stepOalSourceState (curState op : Nat) (hasAudio : Bool) : Nat :=
  match op with
  | 0 => if hasAudio then 0x1012 else 0x1014  -- Play
  | 1 => 0x1014                               -- Stop
  | 2 => if curState == 0x1012 then 0x1013 else curState  -- Pause
  | 3 => 0x1011                               -- Rewind
  | 4 => 0x1011                               -- SetBuffer
  | _ => curState

theorem stepOalSourceState_valid_enum (cur op : Nat) (ha : Bool)
    (hcur : 0x1011 ≤ cur ∧ cur ≤ 0x1014) :
    0x1011 ≤ stepOalSourceState cur op ha ∧ stepOalSourceState cur op ha ≤ 0x1014 := by
  unfold stepOalSourceState
  split
  · split <;> omega
  · omega
  · split <;> omega
  · omega
  · omega
  · exact hcur

/-- Validates `alSourcei(AL_BUFFER)`: `0=OK`, `1=AL_INVALID_NAME`, `2=AL_INVALID_OPERATION`. -/
def validateOalSourceBufferBind (curState bid base count : Nat) (allocated : Bool) : Nat :=
  if bid != 0 && (!validateOalObjectId bid base count || !allocated) then 1
  else if curState == 0x1012 || curState == 0x1013 then 2
  else 0

theorem validateOalSourceBufferBind_rejects_playing :
    validateOalSourceBufferBind 0x1012 0 1 2048 false = 2 ∧
    validateOalSourceBufferBind 0x1013 0 1 2048 false = 2 ∧
    validateOalSourceBufferBind 0x1014 0 1 2048 false = 0 := by
  decide

/-- Validates `alSourceQueueBuffers` preconditions (`0=OK`, `1=AL_INVALID_OPERATION`, `2=AL_OUT_OF_MEMORY`). -/
def validateOalQueueBuffers (queueMode : Bool) (staticBid fifoCount nb cap : Nat) : Nat :=
  if !queueMode && staticBid != 0 then 1
  else if fifoCount + nb > cap then 2
  else 0

theorem validateOalQueueBuffers_rejects_static_and_overflow :
    validateOalQueueBuffers false 5 0 1 128 = 1 ∧
    validateOalQueueBuffers true 0 120 9 128 = 2 ∧
    validateOalQueueBuffers true 0 120 8 128 = 0 := by
  decide

/-- Unified processed-buffer count clamped to `[0, fifoCount]` across loopback and hardware modes. -/
def computeOalProcessedCount
    (isLoopback : Bool) (loopbackQueueIdx fifoCount doneSeq lastSeq rtProcessed : Nat)
    (optimisticStop : Bool) (optStopSeq unqueuedTotal : Nat) : Nat :=
  if isLoopback then
    min loopbackQueueIdx fifoCount
  else
    let baseSeq := if doneSeq ≥ lastSeq then rtProcessed else 0
    let rtSeq := if optimisticStop && optStopSeq > baseSeq then optStopSeq else baseSeq
    if rtSeq ≤ unqueuedTotal then 0
    else min (rtSeq - unqueuedTotal) fifoCount

theorem computeOalProcessedCount_le_fifo
    (lb : Bool) (lqi fc ds ls rtp : Nat) (os : Bool) (oss uq : Nat) :
    computeOalProcessedCount lb lqi fc ds ls rtp os oss uq ≤ fc := by
  unfold computeOalProcessedCount
  cases lb
  · simp only [Bool.false_eq_true, ↓reduceIte]
    generalize (if (os && decide (oss > if ds ≥ ls then rtp else 0)) = true then oss
                else if ds ≥ ls then rtp else 0) = rtSeq
    split
    · omega
    · exact Nat.min_le_right _ _
  · simp only [↓reduceIte]
    exact Nat.min_le_right _ _

/-- Unified source state query across loopback and hardware cursor-slot epoch guard. -/
def resolveOalSourceState
    (isLoopback : Bool) (expectedState doneSeq lastSeq rtVoiceState : Nat) : Nat :=
  if isLoopback then expectedState
  else if doneSeq < lastSeq then expectedState
  else oalMapVoiceState rtVoiceState

theorem resolveOalSourceState_loopback_uses_expected (e d l r : Nat) :
    resolveOalSourceState true e d l r = e := rfl

/-- Bounds-safe loopback static/queue loop span. -/
structure OalLoopSpanFlat where
  startPos : Nat
  endPos : Nat
  span : Nat
  deriving DecidableEq, Repr

def resolveOalLoopbackLoopSpan
    (queueMode : Bool) (loopStart loopEnd frameCount : Nat) : OalLoopSpanFlat :=
  if frameCount == 0 then { startPos := 0, endPos := 0, span := 0 }
  else if !queueMode && loopEnd > loopStart && loopEnd ≤ frameCount then
    { startPos := loopStart, endPos := loopEnd, span := loopEnd - loopStart }
  else
    { startPos := 0, endPos := frameCount, span := frameCount }

theorem resolveOalLoopbackLoopSpan_in_bounds (qm : Bool) (ls le fc : Nat) (hfc : fc > 0) :
    let r := resolveOalLoopbackLoopSpan qm ls le fc
    r.startPos < r.endPos ∧ r.endPos ≤ fc ∧ r.span = r.endPos - r.startPos := by
  unfold resolveOalLoopbackLoopSpan
  have hnz : (fc == 0) = false := by simp [Nat.ne_of_gt hfc]
  simp only [hnz, Bool.false_eq_true, ↓reduceIte]
  split
  · rename_i h
    simp only [Bool.and_eq_true, decide_eq_true_eq] at h
    dsimp only
    omega
  · dsimp only
    omega

/-- Bounds-safe linear-interpolation read pair `(idx0, idx1)` for loopback mixer. -/
structure OalReadPairFlat where
  idx0 : Nat
  idx1 : Nat
  deriving DecidableEq, Repr

def stepOalLoopbackReadIndices (framePos frameCount : Nat) : OalReadPairFlat :=
  if frameCount == 0 then { idx0 := 0, idx1 := 0 }
  else
    let i0 := if framePos < frameCount then framePos else frameCount - 1
    let i1 := if i0 + 1 < frameCount then i0 + 1 else i0
    { idx0 := i0, idx1 := i1 }

theorem stepOalLoopbackReadIndices_in_bounds (fp fc : Nat) (hfc : fc > 0) :
    let p := stepOalLoopbackReadIndices fp fc
    p.idx0 < fc ∧ p.idx1 < fc := by
  unfold stepOalLoopbackReadIndices
  have hnz : (fc == 0) = false := by simp [Nat.ne_of_gt hfc]
  simp only [hnz, Bool.false_eq_true, ↓reduceIte]
  split <;> (split <;> omega)

/-- Validates OpenAL source scalar parameters (milli-scaled floats & discrete enum ints):
    `kind`: `0=nonneg(GAIN,REF_DIST,MAX_DIST,ROLLOFF,OFFSET)`, `1=pos(PITCH)`,
            `2=unit01(MIN/MAX_GAIN,CONE_OUTER_GAIN/HF)`, `3=angle360(CONE_INNER/OUTER)`,
            `4=range0_10(AIR_ABS,ROOM_ROLLOFF)`, `5=resampler0_2`, `6=spatialize0_2`. -/
def validateOalSourceScalarMilli (kind : Nat) (valMilli : Int) : Bool :=
  match kind with
  | 0 => if valMilli ≥ 0 then true else false
  | 1 => if valMilli > 0 then true else false
  | 2 => if valMilli ≥ 0 ∧ valMilli ≤ 1000 then true else false
  | 3 => if valMilli ≥ 0 ∧ valMilli ≤ 360000 then true else false
  | 4 => if valMilli ≥ 0 ∧ valMilli ≤ 10000 then true else false
  | 5 => if valMilli ≥ 0 ∧ valMilli ≤ 2 then true else false
  | 6 => if valMilli ≥ 0 ∧ valMilli ≤ 2 then true else false
  | _ => false

theorem validateOalSourceScalarMilli_bounds :
    validateOalSourceScalarMilli 0 (-1) = false ∧
    validateOalSourceScalarMilli 1 0 = false ∧
    validateOalSourceScalarMilli 2 1001 = false ∧
    validateOalSourceScalarMilli 3 360000 = true ∧
    validateOalSourceScalarMilli 4 10001 = false ∧
    validateOalSourceScalarMilli 5 3 = false := by
  decide

/-- Validates OpenAL listener & global scalars:
    `kind`: `0=nonneg(GAIN,DOPPLER_FACTOR)`, `1=pos(METERS_PER_UNIT,DOPPLER_VELOCITY,SPEED_OF_SOUND)`. -/
def validateOalListenerScalarMilli (kind : Nat) (valMilli : Int) : Bool :=
  match kind with
  | 0 => if valMilli ≥ 0 then true else false
  | 1 => if valMilli > 0 then true else false
  | _ => false

theorem validateOalListenerScalarMilli_bounds :
    validateOalListenerScalarMilli 0 0 = true ∧
    validateOalListenerScalarMilli 0 (-1) = false ∧
    validateOalListenerScalarMilli 1 0 = false ∧
    validateOalListenerScalarMilli 1 1 = true := by
  decide

/-- Canonical 16-member `AL_EFFECT_TYPE` allowlist (`AL_EFFECT_NULL..AL_EFFECT_DEDICATED_DIALOGUE`). -/
def validateOalEffectType (alType : Nat) : Bool :=
  if alType ≤ 0x000C || alType == 0x8000 || alType == 0x9000 || alType == 0x9001 then true
  else false

theorem validateOalEffectType_allowlist :
    validateOalEffectType 0x0000 = true ∧
    validateOalEffectType 0x000C = true ∧
    validateOalEffectType 0x000D = false ∧
    validateOalEffectType 0x8000 = true ∧
    validateOalEffectType 0x9001 = true ∧
    validateOalEffectType 0x9002 = false := by
  decide

/-- Validates/bounds all discrete EFX integer effect parameters:
    `code`: `0=OK`, `1=AL_INVALID_ENUM`, `2=AL_INVALID_VALUE`. -/
structure OalEffectIntStepFlat where
  code : Nat
  clampedVal : Int
  deriving DecidableEq, Repr

def validateOalEffectIntParam (effType param : Nat) (val : Int) : OalEffectIntStepFlat :=
  if (effType == 0x0001 && param == 0x000D) || (effType == 0x8000 && param == 0x0017) then
    if val == 0 || val == 1 then { code := 0, clampedVal := val } else { code := 2, clampedVal := 0 }
  else if (effType == 0x0002 || effType == 0x0005) && param == 0x0001 then
    if val == 0 || val == 1 then { code := 0, clampedVal := val } else { code := 2, clampedVal := 0 }
  else if (effType == 0x0002 || effType == 0x0005) && param == 0x0002 then
    if -180 ≤ val ∧ val ≤ 180 then { code := 0, clampedVal := val } else { code := 2, clampedVal := 0 }
  else if effType == 0x0009 && param == 0x0003 then
    if 0 ≤ val ∧ val ≤ 2 then { code := 0, clampedVal := val } else { code := 2, clampedVal := 0 }
  else if effType == 0x000B && param == 0x0001 then
    if val == 0 || val == 1 then { code := 0, clampedVal := val } else { code := 2, clampedVal := 0 }
  else if effType == 0x0006 && (param == 0x0002 || param == 0x0003) then
    if 0 ≤ val ∧ val ≤ 2 then { code := 0, clampedVal := val } else { code := 2, clampedVal := 0 }
  else if effType == 0x0007 && (param == 0x0001 || param == 0x0003) then
    if 0 ≤ val ∧ val ≤ 29 then { code := 0, clampedVal := val } else { code := 2, clampedVal := 0 }
  else if effType == 0x0007 && (param == 0x0002 || param == 0x0004) then
    if -24 ≤ val ∧ val ≤ 24 then { code := 0, clampedVal := val } else { code := 2, clampedVal := 0 }
  else if effType == 0x0007 && param == 0x0005 then
    if 0 ≤ val ∧ val ≤ 2 then { code := 0, clampedVal := val } else { code := 2, clampedVal := 0 }
  else if effType == 0x0008 && param == 0x0001 then
    if -12 ≤ val ∧ val ≤ 12 then { code := 0, clampedVal := val } else { code := 2, clampedVal := 0 }
  else if effType == 0x0008 && param == 0x0002 then
    if -50 ≤ val ∧ val ≤ 50 then { code := 0, clampedVal := val } else { code := 2, clampedVal := 0 }
  else
    { code := 1, clampedVal := 0 }

theorem validateOalEffectIntParam_bounds :
    (validateOalEffectIntParam 0x0002 0x0002 180).code = 0 ∧
    (validateOalEffectIntParam 0x0002 0x0002 181).code = 2 ∧
    (validateOalEffectIntParam 0x0007 0x0001 29).code = 0 ∧
    (validateOalEffectIntParam 0x0007 0x0001 30).code = 2 ∧
    (validateOalEffectIntParam 0x0008 0x0001 (-13)).code = 2 ∧
    (validateOalEffectIntParam 0x0000 0x0001 0).code = 1 := by
  decide

/-- Validates `alFilterf` (`0=OK`, `1=AL_INVALID_VALUE`, `2=AL_INVALID_ENUM`). -/
def validateOalFilterParam (filterType param : Nat) (valMilli : Int) : Nat :=
  if valMilli < 0 || valMilli > 1000 then 1
  else match filterType with
  | 1 => if param == 1 || param == 2 then 0 else 2          -- LOWPASS: GAIN, GAINHF
  | 2 => if param == 1 || param == 2 then 0 else 2          -- HIGHPASS: GAIN, GAINLF
  | 3 => if param == 1 || param == 2 || param == 3 then 0 else 2  -- BANDPASS: GAIN, GAINLF, GAINHF
  | _ => 2

theorem validateOalFilterParam_null_rejected (p : Nat) (v : Int) (hv : 0 ≤ v ∧ v ≤ 1000) :
    validateOalFilterParam 0 p v = 2 := by
  unfold validateOalFilterParam
  have h1 : ¬ (v < 0) := by omega
  have h2 : ¬ (v > 1000) := by omega
  simp [h1, h2]

/-- Validates `AL_EFFECTSLOT_GAIN` (`0.0 .. 1.0`). -/
def validateOalAuxSlotGainMilli (valMilli : Int) : Bool :=
  if 0 ≤ valMilli ∧ valMilli ≤ 1000 then true else false

theorem validateOalAuxSlotGainMilli_bounds :
    validateOalAuxSlotGainMilli 0 = true ∧
    validateOalAuxSlotGainMilli 1000 = true ∧
    validateOalAuxSlotGainMilli (-1) = false ∧
    validateOalAuxSlotGainMilli 1001 = false := by
  decide

end DxcaCore.OpenAlAndDspBounds
