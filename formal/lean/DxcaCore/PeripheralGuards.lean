import DxcaCore.Generated.AbiConstants

/-!
# Peripheral Frontends & Config Formal Guards (`DxcaCore.PeripheralGuards`)

Single Source of Truth (SSOT) extracted directly to C++23
(`src/dxca/generated/peripheral_guards.generated.hpp`) for:
1. XACT (`xactengine*.dll`): Wave/Cue pause FSM, global variable bounds, notification matching.
2. DirectMusic (`dm*.dll`): Primary/secondary segment voice slot selection, `SetGlobalParam`/
   `GetGlobalParam` validation, and `DxcaLoader::GetObject` `dwValidData` precedence.
3. SAPI 5 (`sapi.dll`): `pauseCount_` nesting without underflow, `GetStatus::dwRunningState`,
   and bounded event queue push/fetch.
4. ASIO (`dxcaasio.dll`): `createBuffers` geometry & channel bounds, capture ring overrun drop,
   and `future()` selector classification.
5. Configuration (`config_parser.hpp`): clamped integer parsing and 4-tier precedence resolution.
-/

namespace DxcaCore.PeripheralGuards

open DxcaCore.Generated.AbiConstants

/-! ## 1. XACT Guards -/

structure XactPauseStepFlat where
  shouldEmit : Bool
  nextState : Nat
  deriving DecidableEq, Repr

/-- XACT Wave/Cue pause transition (`0x08 = XACT_STATE_PLAYING`, `0x40 = XACT_STATE_PAUSED`). -/
def stepXactPlaybackPause (curState : Nat) (pauseOp : Bool) : XactPauseStepFlat :=
  if pauseOp then
    if curState = 8 then { shouldEmit := true, nextState := 64 }
    else { shouldEmit := false, nextState := curState }
  else
    if curState = 64 then { shouldEmit := true, nextState := 8 }
    else { shouldEmit := false, nextState := curState }

theorem stepXactPlaybackPause_roundtrip :
    let p := stepXactPlaybackPause 8 true
    let r := stepXactPlaybackPause p.nextState false
    p.shouldEmit = true ∧ p.nextState = 64 ∧ r.shouldEmit = true ∧ r.nextState = 8 := by
  decide

def validateXactVarIndex (idx maxVars : Nat) : Bool :=
  idx < maxVars

/-- Notification hook filter matching in `DxcaXactEngine::emitNotification`. -/
def matchXactNotification
    (hookType notifType hookCue notifCue : Nat)
    (hasHookCue sameCue hasHookSb sameSb hasHookWb sameWb : Bool) : Bool :=
  hookType = notifType &&
  (!hasHookCue || sameCue) &&
  (!hasHookSb || sameSb) &&
  (!hasHookWb || sameWb) &&
  (hookCue = XACTINDEX_INVALID || hookCue = notifCue)

theorem matchXactNotification_requires_type_match (ht nt hc nc : Nat)
    (b1 b2 b3 b4 b5 b6 : Bool) (hne : ht ≠ nt) :
    matchXactNotification ht nt hc nc b1 b2 b3 b4 b5 b6 = false := by
  unfold matchXactNotification
  simp [hne]

/-- Guard for `IXACT3Engine::PrepareInMemoryWave` / `PrepareStreamingWave`
    (`0=OK, 1=E_POINTER, 2=E_INVALIDARG`). -/
def validateXactDirectWaveArgs
    (hasOutPtr hasSource : Bool)
    (playLength channels sampleRate maxBytes : Nat) : Nat :=
  if !hasOutPtr then 1
  else if !hasSource || playLength = 0 || playLength > maxBytes ||
          channels = 0 || channels > 8 ||
          sampleRate < 1000 || sampleRate > 200000 then 2
  else 0

theorem validateXactDirectWaveArgs_bounds
    (hasOutPtr hasSource : Bool) (playLen ch sr maxB : Nat)
    (hok : validateXactDirectWaveArgs hasOutPtr hasSource playLen ch sr maxB = 0) :
    hasOutPtr = true ∧ hasSource = true ∧
    1 ≤ playLen ∧ playLen ≤ maxB ∧
    1 ≤ ch ∧ ch ≤ 8 ∧
    1000 ≤ sr ∧ sr ≤ 200000 := by
  unfold validateXactDirectWaveArgs at hok
  cases hasOutPtr
  · simp at hok
  · cases hasSource
    · simp at hok
    · simp only [Bool.not_true, Bool.false_eq_true, ↓reduceIte, Bool.false_or] at hok
      split at hok
      · omega
      · rename_i hneg
        simp only [Bool.or_eq_true, decide_eq_true_eq] at hneg
        exact ⟨rfl, rfl, by omega, by omega, by omega, by omega, by omega, by omega⟩

/-! ## 2. DirectMusic Guards -/

structure DmusSlotFlat where
  slot : Nat
  nextSecSlot : Nat
  deriving DecidableEq, Repr

/-- Selects primary slot `0` or secondary round-robin slot `1..(maxVoices-1)`. -/
def selectDmusSegmentSlot (isSecondary : Bool) (nextSecSlot maxVoices : Nat) : DmusSlotFlat :=
  if isSecondary && maxVoices > 1 then
    let secRange := maxVoices - 1
    { slot := 1 + (nextSecSlot % secRange), nextSecSlot := nextSecSlot + 1 }
  else
    { slot := 0, nextSecSlot := nextSecSlot }

theorem selectDmusSegmentSlot_in_bounds (isSec : Bool) (nxt maxV : Nat) (h : maxV > 1) :
    let r := selectDmusSegmentSlot isSec nxt maxV
    r.slot < maxV ∧ (isSec = true → 1 ≤ r.slot) := by
  unfold selectDmusSegmentSlot
  cases isSec
  · simp; omega
  · have hpos : maxV - 1 > 0 := by omega
    have hmod : nxt % (maxV - 1) < maxV - 1 := Nat.mod_lt nxt hpos
    simp only [Bool.true_and, decide_eq_true_eq, h, ↓reduceIte]
    omega

/-- `SetGlobalParam`/`GetGlobalParam` guard (`0=OK, 1=E_POINTER, 2=E_INVALIDARG, 3=UNSUPPORTED`). -/
def validateDmusGlobalParam (paramKind dwSize minSize : Nat) (hasPtr : Bool) : Nat :=
  if !hasPtr then 1
  else if paramKind = 0 then 3
  else if dwSize < minSize then 2
  else 0

theorem validateDmusGlobalParam_null_pointer_first (pk sz msz : Nat) :
    validateDmusGlobalParam pk sz msz false = 1 := by
  rfl

/-- `DxcaLoader::GetObject` `dwValidData` precedence (`1=Object, 2=Memory, 3=Stream, 4=File, 0=Invalid`). -/
def selectDmusLoaderSource
    (hasDefaultObj hasMem hasStream hasFile : Bool) : Nat :=
  if hasDefaultObj then 1
  else if hasMem then 2
  else if hasStream then 3
  else if hasFile then 4
  else 0

theorem selectDmusLoaderSource_precedence :
    selectDmusLoaderSource true true true true = 1 ∧
    selectDmusLoaderSource false true true true = 2 ∧
    selectDmusLoaderSource false false true true = 3 ∧
    selectDmusLoaderSource false false false true = 4 ∧
    selectDmusLoaderSource false false false false = 0 := by
  decide

/-! ## 3. SAPI 5 Guards -/

structure SapiPauseFlat where
  nextCount : Nat
  emitPause : Bool
  emitResume : Bool
  deriving DecidableEq, Repr

def stepSapiPauseCount (pauseCount : Nat) (isPause : Bool) : SapiPauseFlat :=
  if isPause then
    { nextCount := pauseCount + 1, emitPause := true, emitResume := false }
  else if pauseCount > 0 then
    let next := pauseCount - 1
    { nextCount := next, emitPause := false, emitResume := decide (next = 0) }
  else
    { nextCount := 0, emitPause := false, emitResume := false }

theorem stepSapiPauseCount_resume_only_at_one (n : Nat) :
    (stepSapiPauseCount n false).emitResume = true ↔ n = 1 := by
  unfold stepSapiPauseCount
  by_cases hpos : n > 0
  · simp only [Bool.false_eq_true, ↓reduceIte, hpos, decide_eq_true_eq]
    omega
  · simp only [Bool.false_eq_true, ↓reduceIte, hpos]
    constructor
    · intro h; cases h
    · intro h; omega

/-- Resolves `SPVOICESTATUS::dwRunningState` (`0=paused, 1=SPRS_DONE, 2=SPRS_IS_SPEAKING`). -/
def resolveSapiRunningState (pauseCount baseRunningState : Nat) : Nat :=
  if pauseCount > 0 && baseRunningState = 2 then 0 else baseRunningState

theorem resolveSapiRunningState_paused_speaking_zero (p : Nat) (hp : p > 0) :
    resolveSapiRunningState p 2 = 0 := by
  unfold resolveSapiRunningState
  simp [hp]

def computeSapiEventFetch (reqCount queueLen : Nat) : Nat :=
  if reqCount ≤ queueLen then reqCount else queueLen

theorem computeSapiEventFetch_bounded (req q : Nat) :
    computeSapiEventFetch req q ≤ req ∧ computeSapiEventFetch req q ≤ q := by
  unfold computeSapiEventFetch
  split <;> omega

def canPushSapiEvent (queueLen maxQueue : Nat) : Bool :=
  queueLen < maxQueue

/-! ## 4. ASIO Guards -/

def validateAsioCreateBuffersArgs
    (hasInfos : Bool) (numChannels : Int) (hasCbs hasAnyCb : Bool)
    (bufSize minBuf maxBuf gran : Int) : Bool :=
  hasInfos && numChannels > 0 && hasCbs && hasAnyCb &&
  bufSize ≥ minBuf && bufSize ≤ maxBuf && gran > 0 && (bufSize % gran == 0)

theorem validateAsioCreateBuffersArgs_requires_aligned (b : Int)
    (h : validateAsioCreateBuffersArgs true 2 true true b 64 2048 64 = true) :
    64 ≤ b ∧ b ≤ 2048 ∧ b % 64 = 0 := by
  unfold validateAsioCreateBuffersArgs at h
  simp only [Bool.and_eq_true, decide_eq_true_eq, beq_iff_eq] at h
  omega

def validateAsioChannelIndex
    (ch : Int) (maxCh : Nat) (alreadyActive : Bool) : Bool :=
  ch ≥ 0 && ch < (maxCh : Int) && !alreadyActive

structure AsioCapDropFlat where
  alignedReadOff : Nat
  gotFrames : Nat
  consumedBytes : Nat
  deriving DecidableEq, Repr

/-- Bounded ASIO capture overrun drop + frame-aligned read computation. -/
def planAsioCaptureDrop
    (writeOff readOff capBytes srcBpf reqFrames : Nat) : AsioCapDropFlat :=
  if capBytes = 0 || srcBpf = 0 || writeOff ≤ readOff then
    { alignedReadOff := readOff, gotFrames := 0, consumedBytes := 0 }
  else
    let rAligned :=
      if writeOff - readOff > capBytes then
        let drop := (writeOff - readOff) - capBytes
        let alignedDrop := ((drop + srcBpf - 1) / srcBpf) * srcBpf
        if readOff + alignedDrop ≤ writeOff then readOff + alignedDrop else writeOff
      else readOff
    let availBytes := writeOff - rAligned
    let wantBytes := reqFrames * srcBpf
    let takeBytes := if availBytes ≤ wantBytes then availBytes else wantBytes
    let got := takeBytes / srcBpf
    { alignedReadOff := rAligned, gotFrames := got, consumedBytes := got * srcBpf }

theorem planAsioCaptureDrop_in_bounds (w r cap bpf req : Nat) (hle : r ≤ w) :
    let p := planAsioCaptureDrop w r cap bpf req
    p.alignedReadOff + p.consumedBytes ≤ w ∧ p.gotFrames ≤ req := by
  unfold planAsioCaptureDrop
  by_cases h0 : (decide (cap = 0) || decide (bpf = 0) || decide (w ≤ r)) = true
  · simp only [h0, ↓reduceIte]; exact ⟨hle, Nat.zero_le _⟩
  · simp only [h0, Bool.false_eq_true, ↓reduceIte]
    have hbpf : bpf > 0 := by
      simp only [Bool.or_eq_true, decide_eq_true_eq] at h0; omega
    have hgen : ∀ rA : Nat, rA ≤ w →
        let takeB := if w - rA ≤ req * bpf then w - rA else req * bpf
        let got := takeB / bpf
        rA + got * bpf ≤ w ∧ got ≤ req := by
      intro rA hrA; dsimp only
      by_cases hle2 : w - rA ≤ req * bpf
      · simp only [hle2, ↓reduceIte]
        have hdm : (w - rA) / bpf * bpf ≤ w - rA := Nat.div_mul_le_self (w - rA) bpf
        have hq : (w - rA) / bpf ≤ req := by
          have := Nat.div_le_div_right (c := bpf) hle2
          rw [Nat.mul_div_cancel req hbpf] at this
          exact this
        exact ⟨by omega, hq⟩
      · simp only [hle2, ↓reduceIte]
        rw [Nat.mul_div_cancel req hbpf]
        exact ⟨by omega, Nat.le_refl req⟩
    have hrA : (if w - r > cap then
        if r + (w - r - cap + bpf - 1) / bpf * bpf ≤ w then
          r + (w - r - cap + bpf - 1) / bpf * bpf
        else w
      else r) ≤ w := by
      split
      · split <;> omega
      · exact hle
    exact hgen _ hrA

/-- `DxcaAsioDriver::future` selector verdict (`0=Success, 1=SuccessGetPcm, 2=InvalidParam, 3=NotPresent`). -/
def classifyAsioFutureSelector (selector : Nat) (hasOpt : Bool) (ioFmt : Int) : Nat :=
  if selector = 10 || selector = 11 || selector = 1 || selector = 2 then 0
  else if selector = ASIO_FUTURE_GET_IO_FORMAT then
    if hasOpt then 1 else 2
  else if selector = ASIO_FUTURE_SET_IO_FORMAT || selector = ASIO_FUTURE_CAN_DO_IO_FORMAT then
    if !hasOpt then 2
    else if ioFmt = 0 then 0
    else 3
  else 3

theorem classifyAsioFutureSelector_get_io_format :
    classifyAsioFutureSelector 0x23111983 true 0 = 1 ∧
    classifyAsioFutureSelector 0x23111983 false 0 = 2 ∧
    classifyAsioFutureSelector 0x23111961 true 1 = 3 := by
  decide

/-! ## 5. Configuration Parser Guards -/

structure ConfigClampFlat where
  clamped : Nat
  status : Nat
  deriving DecidableEq, Repr

/-- Clamps parsed signed config integer into `[minVal, maxVal]` (`status`: `0=ok, 1=min, 2=max`). -/
def clampConfigU32 (parsed : Int) (minVal maxVal : Nat) : ConfigClampFlat :=
  if parsed < (minVal : Int) then { clamped := minVal, status := 1 }
  else if parsed > (maxVal : Int) then { clamped := maxVal, status := 2 }
  else { clamped := parsed.toNat, status := 0 }

theorem clampConfigU32_bounds (p : Int) (lo hi : Nat) (hle : lo ≤ hi) :
    let r := clampConfigU32 p lo hi
    lo ≤ r.clamped ∧ r.clamped ≤ hi := by
  unfold clampConfigU32
  by_cases h1 : p < (lo : Int)
  · simp [h1, hle]
  · simp only [h1, ↓reduceIte]
    by_cases h2 : p > (hi : Int)
    · simp [h2, hle]
    · simp only [h2, ↓reduceIte]
      omega

/-- 4-tier config precedence projection (`ENV > App > Global > Default`). -/
def resolveConfigTierU32
    (hasEnv : Bool) (envVal : Nat)
    (hasApp : Bool) (appVal : Nat)
    (hasGlobal : Bool) (globalVal defaultVal : Nat) : Nat :=
  if hasEnv then envVal
  else if hasApp then appVal
  else if hasGlobal then globalVal
  else defaultVal

theorem resolveConfigTierU32_env_wins (e a g d : Nat) (ha hg : Bool) :
    resolveConfigTierU32 true e ha a hg g d = e := by
  rfl

end DxcaCore.PeripheralGuards
