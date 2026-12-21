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
    - op=4 (Unqueue(nb)): decrements both `fifoCount` and `queueIdx` by `nb` (when `nb ≤ queueIdx ∧ nb ≤ fifoCount`). -/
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
          · dsimp only; split <;> omega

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

end DxcaCore.OpenAlAndDspBounds
