import DxcaCore.Generated.AbiConstants

/-!
# OpenAL 1.1 / EFX / ALC / Capture / Loopback Formal Guards (`DxcaCore.OpenAlGuards`)

Formal guards for OpenAL loopback stepping, object ID partitioning, gen counts,
buffer/source attach refcounts, state transitions, distance models, ADPCM block
alignment, capture format/samples, and auxiliary slot gain bounds.
-/

namespace DxcaCore.OpenAlGuards

open DxcaCore.Generated.AbiConstants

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
  if chEnum == ALC_MONO_SOFT then 1
  else if chEnum == ALC_STEREO_SOFT then 2
  else if chEnum == ALC_QUAD_SOFT then 4
  else if chEnum == ALC_5POINT1_SOFT then 6
  else if chEnum == ALC_6POINT1_SOFT then 7
  else if chEnum == ALC_7POINT1_SOFT then 8
  else 0

def isValidOalLoopbackType (typeEnum : Nat) : Bool :=
  if typeEnum ≥ ALC_BYTE_SOFT ∧ typeEnum ≤ ALC_FLOAT_SOFT then true else false

def validateOalLoopbackFormat (freq : Int) (chEnum typeEnum : Nat) : Bool :=
  if freq > 0 ∧ oalLoopbackChannelCount chEnum > 0 ∧ isValidOalLoopbackType typeEnum then
    true
  else
    false

theorem oalLoopbackChannelCount_bounds (ch : Nat) :
    oalLoopbackChannelCount ch ≤ 8 := by
  unfold oalLoopbackChannelCount
  repeat (split <;> try omega)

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
  if alModel == 0 then { valid := true, dxcaModel := 0 }
  else if alModel == AL_INVERSE_DISTANCE then { valid := true, dxcaModel := 1 }
  else if alModel == AL_INVERSE_DISTANCE_CLAMPED then { valid := true, dxcaModel := 2 }
  else if alModel == AL_LINEAR_DISTANCE then { valid := true, dxcaModel := 3 }
  else if alModel == AL_LINEAR_DISTANCE_CLAMPED then { valid := true, dxcaModel := 4 }
  else if alModel == AL_EXPONENT_DISTANCE then { valid := true, dxcaModel := 5 }
  else if alModel == AL_EXPONENT_DISTANCE_CLAMPED then { valid := true, dxcaModel := 6 }
  else { valid := false, dxcaModel := 2 }

theorem oalMapDistanceModel_bounds (m : Nat) :
    (oalMapDistanceModel m).dxcaModel ≤ 6 := by
  unfold oalMapDistanceModel
  repeat (split <;> try decide)

/-- Maps `DXCA_VOICE_*` (0..3) to OpenAL `AL_INITIAL..AL_STOPPED` (`0x1011..0x1014`). -/
def oalMapVoiceState (dxcaState : Nat) : Nat :=
  match dxcaState with
  | 1 => AL_PLAYING
  | 2 => AL_PAUSED
  | 3 => AL_STOPPED
  | _ => AL_INITIAL

theorem oalMapVoiceState_valid_enum (s : Nat) :
    AL_INITIAL ≤ oalMapVoiceState s ∧ oalMapVoiceState s ≤ AL_STOPPED := by
  unfold oalMapVoiceState
  split <;> decide

/-- Canonical OpenAL 1.1 source transport state transition:
    `op`: `0=Play`, `1=Stop`, `2=Pause`, `3=Rewind`, `4=SetBuffer`. -/
def stepOalSourceState (curState op : Nat) (hasAudio : Bool) : Nat :=
  match op with
  | 0 => if hasAudio then AL_PLAYING else AL_STOPPED
  | 1 => AL_STOPPED
  | 2 => if curState == AL_PLAYING then AL_PAUSED else curState
  | 3 => AL_INITIAL
  | 4 => AL_INITIAL
  | _ => curState

theorem stepOalSourceState_valid_enum (cur op : Nat) (ha : Bool)
    (hcur : AL_INITIAL ≤ cur ∧ cur ≤ AL_STOPPED) :
    AL_INITIAL ≤ stepOalSourceState cur op ha ∧ stepOalSourceState cur op ha ≤ AL_STOPPED := by
  unfold stepOalSourceState
  split
  · split <;> decide
  · decide
  · split
    · decide
    · exact hcur
  · decide
  · decide
  · exact hcur

/-- Validates `alSourcei(AL_BUFFER)`: `0=OK`, `1=AL_INVALID_NAME`, `2=AL_INVALID_OPERATION`. -/
def validateOalSourceBufferBind (curState bid base count : Nat) (allocated : Bool) : Nat :=
  if bid != 0 && (!validateOalObjectId bid base count || !allocated) then 1
  else if curState == AL_PLAYING || curState == AL_PAUSED then 2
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
  if alType ≤ AL_EFFECT_EQUALIZER || alType == AL_EFFECT_EAXREVERB ||
     alType == AL_EFFECT_DEDICATED_LFE || alType == AL_EFFECT_DEDICATED_DIALOGUE then true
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
  if (effType == AL_EFFECT_REVERB && param == AL_REVERB_DECAY_HFLIMIT) ||
     (effType == AL_EFFECT_EAXREVERB && param == AL_EAXREVERB_DECAY_HFLIMIT) then
    if val == 0 || val == 1 then { code := 0, clampedVal := val } else { code := 2, clampedVal := 0 }
  else if (effType == AL_EFFECT_CHORUS && param == AL_CHORUS_WAVEFORM) ||
          (effType == AL_EFFECT_FLANGER && param == AL_FLANGER_WAVEFORM) then
    if val == 0 || val == 1 then { code := 0, clampedVal := val } else { code := 2, clampedVal := 0 }
  else if (effType == AL_EFFECT_CHORUS && param == AL_CHORUS_PHASE) ||
          (effType == AL_EFFECT_FLANGER && param == AL_FLANGER_PHASE) then
    if -180 ≤ val ∧ val ≤ 180 then { code := 0, clampedVal := val } else { code := 2, clampedVal := 0 }
  else if effType == AL_EFFECT_RING_MODULATOR && param == AL_RING_MODULATOR_WAVEFORM then
    if 0 ≤ val ∧ val ≤ 2 then { code := 0, clampedVal := val } else { code := 2, clampedVal := 0 }
  else if effType == AL_EFFECT_COMPRESSOR && param == AL_COMPRESSOR_ONOFF then
    if val == 0 || val == 1 then { code := 0, clampedVal := val } else { code := 2, clampedVal := 0 }
  else if effType == AL_EFFECT_FREQUENCY_SHIFTER &&
          (param == AL_FREQUENCY_SHIFTER_LEFT_DIRECTION || param == AL_FREQUENCY_SHIFTER_RIGHT_DIRECTION) then
    if 0 ≤ val ∧ val ≤ 2 then { code := 0, clampedVal := val } else { code := 2, clampedVal := 0 }
  else if effType == AL_EFFECT_VOCAL_MORPHER &&
          (param == AL_VOCAL_MORPHER_PHONEMEA || param == AL_VOCAL_MORPHER_PHONEMEB) then
    if 0 ≤ val ∧ val ≤ 29 then { code := 0, clampedVal := val } else { code := 2, clampedVal := 0 }
  else if effType == AL_EFFECT_VOCAL_MORPHER &&
          (param == AL_VOCAL_MORPHER_PHONEMEA_COARSE_TUNING || param == AL_VOCAL_MORPHER_PHONEMEB_COARSE_TUNING) then
    if -24 ≤ val ∧ val ≤ 24 then { code := 0, clampedVal := val } else { code := 2, clampedVal := 0 }
  else if effType == AL_EFFECT_VOCAL_MORPHER && param == AL_VOCAL_MORPHER_WAVEFORM then
    if 0 ≤ val ∧ val ≤ 2 then { code := 0, clampedVal := val } else { code := 2, clampedVal := 0 }
  else if effType == AL_EFFECT_PITCH_SHIFTER && param == AL_PITCH_SHIFTER_COARSE_TUNE then
    if -12 ≤ val ∧ val ≤ 12 then { code := 0, clampedVal := val } else { code := 2, clampedVal := 0 }
  else if effType == AL_EFFECT_PITCH_SHIFTER && param == AL_PITCH_SHIFTER_FINE_TUNE then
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

/-- Validates `alFilterf` with strict OpenAL enum-before-value precedence:
    `0=OK`, `1=AL_INVALID_VALUE`, `2=AL_INVALID_ENUM`. -/
def validateOalFilterParam (filterType param : Nat) (valMilli : Int) : Nat :=
  let validEnum :=
    match filterType with
    | 1 => param == 1 || param == 2          -- LOWPASS: GAIN, GAINHF
    | 2 => param == 1 || param == 2          -- HIGHPASS: GAIN, GAINLF
    | 3 => param == 1 || param == 2 || param == 3  -- BANDPASS: GAIN, GAINLF, GAINHF
    | _ => false
  if !validEnum then 2
  else if valMilli < 0 || valMilli > 1000 then 1
  else 0

theorem validateOalFilterParam_null_rejected (p : Nat) (v : Int) :
    validateOalFilterParam 0 p v = 2 := by
  simp [validateOalFilterParam]

/-- Validates `AL_EFFECTSLOT_GAIN` (`0.0 .. 1.0`). -/
def validateOalAuxSlotGainMilli (valMilli : Int) : Bool :=
  if 0 ≤ valMilli ∧ valMilli ≤ 1000 then true else false

theorem validateOalAuxSlotGainMilli_bounds :
    validateOalAuxSlotGainMilli 0 = true ∧
    validateOalAuxSlotGainMilli 1000 = true ∧
    validateOalAuxSlotGainMilli (-1) = false ∧
    validateOalAuxSlotGainMilli 1001 = false := by
  decide

end DxcaCore.OpenAlGuards
