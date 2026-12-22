import DxcaCore.Generated.AbiConstants

/-!
# XAudio2 Core Engine, Voice, OperationSet & XAPO Formal Guards (`DxcaCore.Xa2Guards`)

Single Source of Truth (SSOT) extracted directly to C++23
(`src/dxca/generated/xa2_guards.generated.hpp`) for:
1. `SourceVoiceCore` format, frequency ratio (`NOPITCH`), and sample rate (`NOSRC`) guards.
2. `submitBuffer` play/loop range bounds, 64-buffer queue & 64 MiB upload/expansion caps.
3. OperationSet commit-event selection (`CommitAll`/`CommitMatch`/`CommitMismatch`),
   effect-chain index, channel volumes, output matrix, submix & mastering channel masks.
4. `DxcaXapoObject` versioned reverb struct dispatch (2.7 / 2.8 / 2.9), volume meter
   channel clamping, and FXEcho max-delay clamping.
-/

namespace DxcaCore.Xa2Guards

open DxcaCore.Generated.AbiConstants

/-! ## 1. SourceVoice Format, Frequency Ratio & Sample Rate -/

def validateXa2SourceFormat (channels sampleRate : Nat) : Bool :=
  channels ≥ 1 && channels ≤ XAUDIO2_MAX_AUDIO_CHANNELS &&
  sampleRate ≥ XAUDIO2_MIN_SAMPLE_RATE && sampleRate ≤ XAUDIO2_MAX_SAMPLE_RATE

theorem validateXa2SourceFormat_bounds (ch sr : Nat)
    (h : validateXa2SourceFormat ch sr = true) :
    1 ≤ ch ∧ ch ≤ 64 ∧ 1000 ≤ sr ∧ sr ≤ 200000 := by
  unfold validateXa2SourceFormat at h
  simp only [Bool.and_eq_true, decide_eq_true_eq,
             XAUDIO2_MAX_AUDIO_CHANNELS, XAUDIO2_MIN_SAMPLE_RATE, XAUDIO2_MAX_SAMPLE_RATE] at h
  omega

/-- Frequency ratio guard in micro-units (`1.0 = 1000000`, `1/1024 ≈ 976`).
    `NOPITCH` flag = `0x0002`. -/
def validateXa2FreqRatioMicro
    (creationFlags : Nat) (ratioMicro maxRatioMicro : Int) : Bool :=
  let noPitch := (creationFlags &&& XAUDIO2_VOICE_NOPITCH) != 0
  if noPitch && ratioMicro ≠ 1000000 then false
  else ratioMicro ≥ 976 && ratioMicro ≤ maxRatioMicro

theorem validateXa2FreqRatioMicro_nopitch_locks_unity (r maxR : Int) (hne : r ≠ 1000000) :
    validateXa2FreqRatioMicro XAUDIO2_VOICE_NOPITCH r maxR = false := by
  unfold validateXa2FreqRatioMicro
  simp [hne]

/-- `SetSourceSampleRate` guard: `[1000, 200000]` Hz, no `NOSRC (0x4)` flag, queue empty. -/
def validateXa2SourceSampleRate (creationFlags queuedCount newRate : Nat) : Bool :=
  let noSrc := (creationFlags &&& XAUDIO2_VOICE_NOSRC) != 0
  !noSrc && queuedCount = 0 && newRate ≥ XAUDIO2_MIN_SAMPLE_RATE && newRate ≤ XAUDIO2_MAX_SAMPLE_RATE

theorem validateXa2SourceSampleRate_requires_empty_queue (flags q sr : Nat)
    (h : validateXa2SourceSampleRate flags q sr = true) :
    q = 0 ∧ 1000 ≤ sr ∧ sr ≤ 200000 := by
  unfold validateXa2SourceSampleRate at h
  simp only [Bool.and_eq_true, decide_eq_true_eq,
             XAUDIO2_MIN_SAMPLE_RATE, XAUDIO2_MAX_SAMPLE_RATE] at h
  omega

/-! ## 2. Buffer Submission Play/Loop Bounds & Capacity Caps -/

structure Xa2BufferRangeFlat where
  valid : Bool
  effPlayFrames : Nat
  isInfiniteLoop : Bool
  deriving DecidableEq, Repr

/-- Validates `XAUDIO2_BUFFER` play and loop ranges against `totalFrames`. -/
def validateXa2BufferRange
    (totalFrames playBegin playLength loopBegin loopLength loopCount : Nat) :
    Xa2BufferRangeFlat :=
  if playBegin > totalFrames then
    { valid := false, effPlayFrames := 0, isInfiniteLoop := false }
  else if playLength > 0 && playBegin + playLength > totalFrames then
    { valid := false, effPlayFrames := 0, isInfiniteLoop := false }
  else
    let effPlay := if playLength > 0 then playLength else totalFrames - playBegin
    if loopCount > XAUDIO2_MAX_LOOP_COUNT && loopCount ≠ XAUDIO2_LOOP_INFINITE && loopCount ≠ 0xFFFFFFFF then
      { valid := false, effPlayFrames := 0, isInfiniteLoop := false }
    else if loopCount > 0 &&
        (loopBegin < playBegin || loopBegin > playBegin + effPlay ||
         (loopLength > 0 && loopBegin + loopLength > totalFrames)) then
      { valid := false, effPlayFrames := 0, isInfiniteLoop := false }
    else
      let inf := (loopCount == XAUDIO2_LOOP_INFINITE || loopCount == 0xFFFFFFFF)
      { valid := true, effPlayFrames := effPlay, isInfiniteLoop := inf }

theorem validateXa2BufferRange_in_bounds
    (tot pb pl lb ll lc : Nat)
    (hok : (validateXa2BufferRange tot pb pl lb ll lc).valid = true) :
    pb + (validateXa2BufferRange tot pb pl lb ll lc).effPlayFrames ≤ tot := by
  unfold validateXa2BufferRange at hok ⊢
  by_cases h1 : pb > tot
  · simp [h1] at hok
  · simp only [h1, ↓reduceIte] at hok ⊢
    by_cases h2 : (decide (pl > 0) && decide (pb + pl > tot)) = true
    · simp [h2] at hok
    · simp only [h2, Bool.false_eq_true, ↓reduceIte] at hok ⊢
      have hle : pb + (if pl > 0 then pl else tot - pb) ≤ tot := by
        by_cases hpl : pl > 0
        · simp only [hpl, ↓reduceIte]
          simp only [Bool.and_eq_true, decide_eq_true_eq] at h2
          omega
        · simp only [hpl, ↓reduceIte]; omega
      have hgen : ∀ e : Nat, pb + e ≤ tot →
          (if (decide (lc > 254) && decide (lc ≠ 255) && decide (lc ≠ 4294967295)) = true then
            { valid := false, effPlayFrames := 0, isInfiniteLoop := false : Xa2BufferRangeFlat }
          else if (decide (lc > 0) && (decide (lb < pb) || decide (lb > pb + e) ||
              (decide (ll > 0) && decide (lb + ll > tot)))) = true then
            { valid := false, effPlayFrames := 0, isInfiniteLoop := false }
          else { valid := true, effPlayFrames := e, isInfiniteLoop := (lc == 255 || lc == 4294967295) }).valid = true →
          pb + (if (decide (lc > 254) && decide (lc ≠ 255) && decide (lc ≠ 4294967295)) = true then
            { valid := false, effPlayFrames := 0, isInfiniteLoop := false : Xa2BufferRangeFlat }
          else if (decide (lc > 0) && (decide (lb < pb) || decide (lb > pb + e) ||
              (decide (ll > 0) && decide (lb + ll > tot)))) = true then
            { valid := false, effPlayFrames := 0, isInfiniteLoop := false }
          else { valid := true, effPlayFrames := e, isInfiniteLoop := (lc == 255 || lc == 4294967295) }).effPlayFrames ≤ tot := by
        intro e he hvalid
        by_cases h3 : (decide (lc > 254) && decide (lc ≠ 255) && decide (lc ≠ 4294967295)) = true
        · simp only [h3, ↓reduceIte] at hvalid; cases hvalid
        · simp only [h3] at hvalid ⊢
          by_cases h4 : (decide (lc > 0) && (decide (lb < pb) || decide (lb > pb + e) ||
              (decide (ll > 0) && decide (lb + ll > tot)))) = true
          · simp only [h4, ↓reduceIte] at hvalid; cases hvalid
          · simp only [h4]
            exact he
      exact hgen _ hle hok

def validateXa2SubmitCapacity
    (queuedCount maxQueued uploadBytes maxUploadBytes : Nat) : Bool :=
  queuedCount < maxQueued && uploadBytes ≤ maxUploadBytes

theorem validateXa2SubmitCapacity_enforces_caps (q mq u mu : Nat)
    (h : validateXa2SubmitCapacity q mq u mu = true) :
    q < mq ∧ u ≤ mu := by
  unfold validateXa2SubmitCapacity at h
  simp only [Bool.and_eq_true, decide_eq_true_eq] at h
  exact h

def clampXa2FiniteLoopReps (loopReps loopBytes maxExpandedBytes : Nat) : Nat :=
  if loopBytes = 0 || loopReps = 0 then 0
  else
    let maxReps := maxExpandedBytes / loopBytes
    if loopReps ≤ maxReps then loopReps else maxReps

theorem clampXa2FiniteLoopReps_bounded (reps lb maxB : Nat) :
    clampXa2FiniteLoopReps reps lb maxB * lb ≤ maxB := by
  unfold clampXa2FiniteLoopReps
  by_cases h0 : (decide (lb = 0) || decide (reps = 0)) = true
  · simp [h0]
  · simp only [h0, Bool.false_eq_true, ↓reduceIte]
    have hdiv : (maxB / lb) * lb ≤ maxB := Nat.div_mul_le_self maxB lb
    by_cases hle : reps ≤ maxB / lb
    · simp only [hle, ↓reduceIte]
      exact Nat.le_trans (Nat.mul_le_mul_right lb hle) hdiv
    · simp only [hle, ↓reduceIte]
      exact hdiv

/-! ## 3. OperationSet, Effect Chain, Matrix, Submix & Mastering Guards -/

/-- Selects exact `Xa2OperationSetTable` event:
    `0=NOOP(empty)`, `1=CommitAll`, `2=CommitMatch`, `3=CommitMismatch`. -/
def selectXa2OpSetCommitEvent (hasStaged isCommitAll hasMatch : Bool) : Nat :=
  if !hasStaged then 0
  else if isCommitAll then 1
  else if hasMatch then 2
  else 3

theorem selectXa2OpSetCommitEvent_mismatch_distinct :
    selectXa2OpSetCommitEvent true false false = 3 ∧
    selectXa2OpSetCommitEvent true false true = 2 ∧
    selectXa2OpSetCommitEvent true true false = 1 ∧
    selectXa2OpSetCommitEvent false true true = 0 := by
  decide

/-- Effect index + parameter pointer guard (`0=OK, 1=INVALID_CALL(oob), 2=E_INVALIDARG`). -/
def validateXa2EffectOp
    (effectIdx effectCount bytes : Nat) (hasParams : Bool) : Nat :=
  if effectIdx ≥ effectCount then 1
  else if bytes > 0 && !hasParams then 2
  else 0

theorem validateXa2EffectOp_rejects_oob (idx cnt b : Nat) (hp : Bool) (h : idx ≥ cnt) :
    validateXa2EffectOp idx cnt b hp = 1 := by
  unfold validateXa2EffectOp
  simp [h]

def validateXa2ChannelVolumes (hasPtr : Bool) (channels expectedChannels : Nat) : Bool :=
  hasPtr && channels == expectedChannels

def validateXa2OutputMatrix (hasPtr : Bool) (srcCh dstCh : Nat) : Bool :=
  hasPtr && srcCh > 0 && dstCh > 0

def validateXa2SubmixCreate (channels sampleRate : Nat) : Bool :=
  channels > 0 && sampleRate ≥ 1000

def xa2MasteringChannelMask (channels : Nat) : Nat :=
  if channels = 1 then SPEAKER_MASK_MONO
  else if channels = 2 then SPEAKER_MASK_STEREO
  else if channels = 4 then SPEAKER_MASK_QUAD
  else if channels = 6 then SPEAKER_MASK_5POINT1
  else if channels = 8 then SPEAKER_MASK_7POINT1
  else SPEAKER_MASK_STEREO

theorem xa2MasteringChannelMask_nonzero (ch : Nat) :
    xa2MasteringChannelMask ch > 0 := by
  unfold xa2MasteringChannelMask
  split <;> (try split) <;> (try split) <;> (try split) <;> (try split) <;> decide

/-! ## 4. XAPO Versioned Reverb Struct Dispatch & Clamps -/

/-- Classifies `XAUDIO2FX_REVERB_PARAMETERS` size (`0=empty, 1=v27, 2=v28, 3=v29`). -/
def classifyXa2ReverbParamSize (paramsLen sz28 sz29 : Nat) : Nat :=
  if paramsLen = 0 then 0
  else if paramsLen ≥ sz29 then 3
  else if paramsLen = sz28 then 2
  else 1

theorem classifyXa2ReverbParamSize_versions :
    classifyXa2ReverbParamSize 57 53 57 = 3 ∧
    classifyXa2ReverbParamSize 53 53 57 = 2 ∧
    classifyXa2ReverbParamSize 52 53 57 = 1 ∧
    classifyXa2ReverbParamSize 0 53 57 = 0 := by
  decide

def clampXa2VolumeMeterChannels (reqCh maxCh : Nat) : Nat :=
  if reqCh ≤ maxCh then reqCh else maxCh

theorem clampXa2VolumeMeterChannels_le (req maxC : Nat) :
    clampXa2VolumeMeterChannels req maxC ≤ maxC := by
  unfold clampXa2VolumeMeterChannels
  split <;> omega

def clampXa2EchoMaxDelayMilli (rawMilli : Int) : Int :=
  if rawMilli < 1000 then 1000 else if rawMilli > 2000000 then 2000000 else rawMilli

theorem clampXa2EchoMaxDelayMilli_bounds (m : Int) :
    1000 ≤ clampXa2EchoMaxDelayMilli m ∧ clampXa2EchoMaxDelayMilli m ≤ 2000000 := by
  unfold clampXa2EchoMaxDelayMilli
  split <;> (try split) <;> omega

end DxcaCore.Xa2Guards
