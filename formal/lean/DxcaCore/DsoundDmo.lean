/-!
# DirectSound DMO Media-Object State Machines & Guards (`DxcaCore.DsoundDmo`)

Formal validation and transition guards for `dsdmo.dll` audio media types,
`SetType`, `ProcessInput`, `ProcessOutput`, in-place processing, size info,
input status, compressor latency, ring delay frames, feedback clamping,
stream/type queries, and `Lock`.
-/

namespace DxcaCore.DsoundDmo

/-- Validates `dsdmo.dll` audio media-type `WAVEFORMATEX` / `WAVEFORMATEXTENSIBLE` consistency. -/
def validateDmoWaveFormat
    (formatTag channels sampleRate bitsPerSample blockAlign avgBytesPerSec : Nat)
    (isExtensible isFloatSub : Bool) : Bool :=
  let validCh := channels == 1 || channels == 2
  let validTag := formatTag == 1 || formatTag == 3 || (isExtensible && formatTag == 0xFFFE)
  let validBits :=
    if isFloatSub then bitsPerSample == 32
    else bitsPerSample == 16 || bitsPerSample == 8
  let expectedBa := channels * (bitsPerSample / 8)
  if validCh && sampleRate > 0 && validTag && validBits &&
     blockAlign == expectedBa && avgBytesPerSec == sampleRate * expectedBa then
    true
  else
    false

theorem validateDmoWaveFormat_standard :
    validateDmoWaveFormat 3 2 48000 32 8 384000 false true = true ∧
    validateDmoWaveFormat 1 2 44100 16 4 176400 false false = true ∧
    validateDmoWaveFormat 1 2 44100 16 2 176400 false false = false := by
  decide

/-- Transition result for `IMediaObject::SetInputType` / `SetOutputType`:
    `code`: `0=S_OK`, `1=DMO_E_INVALIDSTREAMINDEX`, `2=DMO_E_INVALIDTYPE`. -/
structure DmoSetTypeStepFlat where
  code : Nat
  nextInputSet : Bool
  nextOutputSet : Bool
  commitFormat : Bool
  deriving DecidableEq, Repr

def stepDmoSetType
    (isOutput inputSet outputSet : Bool) (streamIdx flags : Nat)
    (typeValid matchesOther : Bool) : DmoSetTypeStepFlat :=
  if streamIdx != 0 then
    { code := 1, nextInputSet := inputSet, nextOutputSet := outputSet, commitFormat := false }
  else if (flags &&& 2) != 0 then
    { code := 0,
      nextInputSet := if isOutput then inputSet else false,
      nextOutputSet := if isOutput then false else outputSet,
      commitFormat := false }
  else if !typeValid then
    { code := 2, nextInputSet := inputSet, nextOutputSet := outputSet, commitFormat := false }
  else if (if isOutput then inputSet else outputSet) && !matchesOther then
    { code := 2, nextInputSet := inputSet, nextOutputSet := outputSet, commitFormat := false }
  else if (flags &&& 1) != 0 then
    { code := 0, nextInputSet := inputSet, nextOutputSet := outputSet, commitFormat := false }
  else
    { code := 0,
      nextInputSet := if isOutput then inputSet else true,
      nextOutputSet := if isOutput then true else outputSet,
      commitFormat := true }

theorem stepDmoSetType_test_only_no_commit (io inp out tv mo : Bool) :
    (stepDmoSetType io inp out 0 1 tv mo).commitFormat = false := by
  cases io <;> cases inp <;> cases out <;> cases tv <;> cases mo <;> decide

/-- Transition result for `IMediaObject::ProcessOutput`:
    `code`: `0=S_OK`, `1=S_FALSE`, `2=DMO_E_TYPE_NOT_SET`. -/
structure DmoStreamOutPlanFlat where
  code : Nat
  copyBytes : Nat
  nextStagedBytes : Nat
  outStatus : Nat
  discardInPlace : Bool
  deriving DecidableEq, Repr

def stepDmoStreamOutput
    (inputSet outputSet : Bool) (stagedBytes maxOutBytes bpf : Nat)
    (hasOutBuf : Bool) (dwFlags : Nat) : DmoStreamOutPlanFlat :=
  if !inputSet || !outputSet then
    { code := 2, copyBytes := 0, nextStagedBytes := stagedBytes, outStatus := 0, discardInPlace := false }
  else if stagedBytes == 0 then
    { code := 1, copyBytes := 0, nextStagedBytes := 0, outStatus := 0, discardInPlace := false }
  else if !hasOutBuf then
    if (dwFlags &&& 1) != 0 then
      { code := 0, copyBytes := 0, nextStagedBytes := 0, outStatus := 0, discardInPlace := true }
    else
      { code := 1, copyBytes := 0, nextStagedBytes := stagedBytes, outStatus := 0, discardInPlace := false }
  else
    let rawCopy := min stagedBytes maxOutBytes
    let copyBytes := if bpf > 0 then (rawCopy / bpf) * bpf else rawCopy
    if copyBytes == 0 then
      { code := 1, copyBytes := 0, nextStagedBytes := stagedBytes, outStatus := 0, discardInPlace := false }
    else
      let rem := stagedBytes - copyBytes
      let st := if rem > 0 then 0x01000001 else 1
      { code := 0, copyBytes := copyBytes, nextStagedBytes := rem, outStatus := st, discardInPlace := false }

theorem stepDmoStreamOutput_bounds
    (i o hb : Bool) (sb mo bpf fl : Nat) :
    let p := stepDmoStreamOutput i o sb mo bpf hb fl
    p.copyBytes ≤ sb ∧ p.copyBytes ≤ mo ∧ p.nextStagedBytes ≤ sb := by
  unfold stepDmoStreamOutput
  split
  · simp
  · split
    · simp
    · split
      · split <;> simp
      · dsimp only
        have hle : (if bpf > 0 then min sb mo / bpf * bpf else min sb mo) ≤ min sb mo := by
          split
          · exact Nat.div_mul_le_self _ _
          · exact Nat.le_refl _
        generalize (if bpf > 0 then min sb mo / bpf * bpf else min sb mo) = cpy at hle ⊢
        by_cases hz : (cpy == 0) = true
        · simp only [hz, ↓reduceIte]; omega
        · simp only [hz, Bool.false_eq_true, ↓reduceIte]; omega

/-- Result plan for `IMediaObjectInPlace::Process`:
    `code`: `0=S_OK`, `1=E_POINTER`, `2=E_INVALIDARG`, `3=DMO_E_TYPE_NOT_SET`. -/
structure DmoInPlacePlanFlat where
  code : Nat
  frames : Nat
  zeroIn : Bool
  deriving DecidableEq, Repr

def planDmoInPlaceProcess
    (hasData : Bool) (ulSize dwFlags : Nat) (inputSet outputSet : Bool) (bpf : Nat) :
    DmoInPlacePlanFlat :=
  if !hasData && ulSize > 0 then
    { code := 1, frames := 0, zeroIn := false }
  else if (dwFlags &&& 1) != dwFlags then
    { code := 2, frames := 0, zeroIn := false }
  else if !inputSet || !outputSet then
    { code := 3, frames := 0, zeroIn := false }
  else
    { code := 0, frames := if bpf > 0 then ulSize / bpf else 0, zeroIn := (dwFlags &&& 1) != 0 }

theorem planDmoInPlaceProcess_rejects_bad_flags :
    planDmoInPlaceProcess true 64 2 true true 4 = ⟨2, 0, false⟩ ∧
    planDmoInPlaceProcess true 64 0 true false 4 = ⟨3, 0, false⟩ := by
  decide

/-- Transition guard for `IMediaObject::ProcessInput`:
    `0=S_OK`, `1=DMO_E_INVALIDSTREAMINDEX`, `2=E_POINTER`, `3=DMO_E_TYPE_NOT_SET`, `4=DMO_E_NOTACCEPTING`. -/
def stepDmoProcessInput
    (streamIdx : Nat) (hasBuf inputSet outputSet hasStaged : Bool) : Nat :=
  if streamIdx != 0 then 1
  else if !hasBuf then 2
  else if !inputSet || !outputSet then 3
  else if hasStaged then 4
  else 0

theorem stepDmoProcessInput_rejects_full_stage :
    stepDmoProcessInput 0 true true true true = 4 ∧
    stepDmoProcessInput 0 true true true false = 0 ∧
    stepDmoProcessInput 1 true true true false = 1 := by
  decide

/-- Result plan for `IMediaObject::GetInputSizeInfo` / `GetOutputSizeInfo`. -/
structure DmoSizeInfoFlat where
  code : Nat
  minSize : Nat
  align : Nat
  deriving DecidableEq, Repr

def computeDmoSizeInfo
    (streamIdx : Nat) (hasOutPtrs inputSet outputSet : Bool) (blockAlign : Nat) :
    DmoSizeInfoFlat :=
  if streamIdx != 0 then { code := 1, minSize := 0, align := 0 }
  else if !hasOutPtrs then { code := 2, minSize := 0, align := 0 }
  else if !inputSet || !outputSet then { code := 3, minSize := 0, align := 0 }
  else
    { code := 0,
      minSize := if blockAlign < 4 then 4 else blockAlign,
      align := if blockAlign < 1 then 1 else blockAlign }

theorem computeDmoSizeInfo_nonzero_when_ok (ba : Nat) :
    let s := computeDmoSizeInfo 0 true true true ba
    s.code = 0 ∧ s.minSize ≥ 4 ∧ s.align ≥ 1 := by
  unfold computeDmoSizeInfo
  simp only [bne_self_eq_false, Bool.false_eq_true, ↓reduceIte, Bool.not_true, Bool.or_self]
  refine ⟨trivial, ?_, ?_⟩ <;> split <;> omega

/-- Result plan for `IMediaObject::GetInputStatus`. -/
structure DmoInputStatusFlat where
  code : Nat
  flags : Nat
  deriving DecidableEq, Repr

def computeDmoInputStatus (streamIdx : Nat) (hasFlags hasStaged : Bool) : DmoInputStatusFlat :=
  if streamIdx != 0 then { code := 1, flags := 0 }
  else if !hasFlags then { code := 2, flags := 0 }
  else { code := 0, flags := if hasStaged then 0 else 1 }

theorem computeDmoInputStatus_accepts_iff_empty :
    computeDmoInputStatus 0 true false = ⟨0, 1⟩ ∧
    computeDmoInputStatus 0 true true = ⟨0, 0⟩ := by
  decide

/-- Converts DMO Compressor predelay in microseconds (`[0, 4000] µs`) to 100ns HNS (`[0, 40000]`). -/
def computeDmoCompressorLatencyHns (predelayUs : Int) : Nat :=
  let clamped :=
    if predelayUs < 0 then 0
    else if predelayUs > 4000 then 4000
    else predelayUs.toNat
  clamped * 10

theorem computeDmoCompressorLatencyHns_bounded (p : Int) :
    computeDmoCompressorLatencyHns p ≤ 40000 := by
  unfold computeDmoCompressorLatencyHns
  dsimp only
  split
  · omega
  · split <;> omega

/-- Bounds-safe DMO delay-line frame offset (`1 ≤ result < ringFrames` whenever `ringFrames ≥ 2`). -/
def computeDmoRingDelayFrames
    (delayUs sampleRate maxDelayFrames ringFrames : Nat) : Nat :=
  if ringFrames < 2 then 0
  else
    let hi := min maxDelayFrames (ringFrames - 1)
    let effHi := if hi < 1 then 1 else hi
    let raw := (delayUs * sampleRate) / 1000000
    if raw < 1 then 1
    else if raw > effHi then effHi
    else raw

theorem computeDmoRingDelayFrames_in_bounds
    (dUs sr maxD ring : Nat) (hring : ring ≥ 2) :
    let d := computeDmoRingDelayFrames dUs sr maxD ring
    1 ≤ d ∧ d < ring := by
  unfold computeDmoRingDelayFrames
  have hnot : ¬ (ring < 2) := by omega
  simp only [hnot, ↓reduceIte]
  split
  · omega
  · split
    · split <;> omega
    · split <;> omega

/-- BIBO-stable feedback clamp in milli-units (`|fb| ≤ 950`, non-negative when `allowNeg = false`). -/
def clampDmoFeedbackMilli (fbMilli : Int) (allowNeg : Bool) : Int :=
  let lo : Int := if allowNeg then -950 else 0
  if fbMilli < lo then lo
  else if fbMilli > 950 then 950
  else fbMilli

theorem clampDmoFeedbackMilli_bibo_stable (fb : Int) (an : Bool) :
    -950 ≤ clampDmoFeedbackMilli fb an ∧ clampDmoFeedbackMilli fb an ≤ 950 := by
  unfold clampDmoFeedbackMilli
  cases an <;> dsimp only
  · split
    · omega
    · split <;> omega
  · split
    · omega
    · split <;> omega

/-- Single-stream DMO stream index guard (`idx == 0`). -/
def validateDmoStreamIndex (idx : Nat) : Bool :=
  if idx == 0 then true else false

theorem validateDmoStreamIndex_zero (i : Nat) :
    validateDmoStreamIndex i = true ↔ i = 0 := by
  unfold validateDmoStreamIndex
  cases i <;> simp

/-- `IMediaObject::GetInputType`/`GetOutputType` guard (`0=S_OK`, `1=INVALIDSTREAMINDEX`, `2=NO_MORE_ITEMS`). -/
def validateDmoSupportedTypeIndex (streamIdx typeIdx : Nat) : Nat :=
  if streamIdx != 0 then 1
  else if typeIdx ≥ 2 then 2
  else 0

theorem validateDmoSupportedTypeIndex_bounds :
    validateDmoSupportedTypeIndex 0 0 = 0 ∧
    validateDmoSupportedTypeIndex 0 1 = 0 ∧
    validateDmoSupportedTypeIndex 0 2 = 2 ∧
    validateDmoSupportedTypeIndex 1 0 = 1 := by
  decide

/-- `IMediaObject::GetInputCurrentType`/`GetOutputCurrentType` guard:
    `0=S_OK`, `1=INVALIDSTREAMINDEX`, `2=E_POINTER`, `3=TYPE_NOT_SET`. -/
def validateDmoCurrentTypeQuery (streamIdx : Nat) (hasOutPtr typeSet : Bool) : Nat :=
  if streamIdx != 0 then 1
  else if !hasOutPtr then 2
  else if !typeSet then 3
  else 0

theorem validateDmoCurrentTypeQuery_ok_iff (s : Nat) (hp ts : Bool) :
    validateDmoCurrentTypeQuery s hp ts = 0 ↔ (s = 0 ∧ hp = true ∧ ts = true) := by
  unfold validateDmoCurrentTypeQuery
  cases s with
  | zero => cases hp <;> cases ts <;> decide
  | succ n => simp

/-- Transition plan for `IMediaObject::Lock(LONG bLock)` preventing underflow double-leave. -/
structure DmoLockStepFlat where
  shouldEnter : Bool
  shouldLeave : Bool
  nextDepth : Nat
  deriving DecidableEq, Repr

def stepDmoLock (bLock : Bool) (depth : Nat) : DmoLockStepFlat :=
  if bLock then
    { shouldEnter := true, shouldLeave := false, nextDepth := depth + 1 }
  else if depth > 0 then
    { shouldEnter := false, shouldLeave := true, nextDepth := depth - 1 }
  else
    { shouldEnter := false, shouldLeave := false, nextDepth := 0 }

theorem stepDmoLock_no_underflow (d : Nat) :
    (stepDmoLock false 0).shouldLeave = false ∧
    (stepDmoLock false 0).nextDepth = 0 ∧
    (stepDmoLock true d).nextDepth = d + 1 := by
  unfold stepDmoLock
  simp

end DxcaCore.DsoundDmo
