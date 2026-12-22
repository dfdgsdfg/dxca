import DxcaCore.Generated.AbiConstants

/-!
# WASAPI (`mmdevapi.dll`) & WinMM MIDI Driver Formal Guards (`DxcaCore.WasapiGuards`)

Single Source of Truth (SSOT) extracted directly to C++23
(`src/dxca/generated/wasapi_guards.generated.hpp`) for:
1. Format negotiation (`defaultChannelMask`, `WAVEFORMATEXTENSIBLE`, `IsFormatSupported`).
2. `IAudioClient` / `IAudioClient2` / `IAudioClient3` initialization, sizing, period,
   transport (`Start`/`Stop`/`Reset`/`SetEventHandle`), and `GetService` guards.
3. Render and Capture/Loopback lock/commit buffer slicing, underrun re-anchoring,
   and overrun discontinuity clamping.
4. Endpoint enumeration/activation, volume range & step clamping, Spatial Audio
   stream/object guards, and WinMM `midMessage`/`modMessage` header & device-index guards.
-/

namespace DxcaCore.WasapiGuards

open DxcaCore.Generated.AbiConstants

/-! ## 1. Format Negotiation & Channel Mask -/

def wasapiDefaultChannelMask (channels : Nat) : Nat :=
  if channels = 1 then SPEAKER_MASK_MONO
  else if channels = 2 then SPEAKER_MASK_STEREO
  else if channels = 4 then SPEAKER_MASK_QUAD
  else if channels = 6 then SPEAKER_MASK_5POINT1
  else if channels = 7 then SPEAKER_MASK_6POINT1
  else if channels = 8 then SPEAKER_MASK_7POINT1
  else 0

theorem wasapiDefaultChannelMask_standard :
    wasapiDefaultChannelMask 1 = 0x4 ∧
    wasapiDefaultChannelMask 2 = 0x3 ∧
    wasapiDefaultChannelMask 6 = 0x3F ∧
    wasapiDefaultChannelMask 8 = 0x63F ∧
    wasapiDefaultChannelMask 3 = 0 := by
  decide

/-- Validates `WAVEFORMATEXTENSIBLE` extra fields (`subformatKind`: `1=PCM`, `2=IEEE_FLOAT`). -/
def validateWasapiWaveExtensible (validBits bitsPerSample subformatKind : Nat) : Bool :=
  validBits ≤ bitsPerSample && (subformatKind == 1 || subformatKind == 2)

theorem validateWasapiWaveExtensible_rejects_oversize (vb bps sf : Nat) (h : vb > bps) :
    validateWasapiWaveExtensible vb bps sf = false := by
  unfold validateWasapiWaveExtensible
  have hle : ¬(vb ≤ bps) := by omega
  simp [hle]

/-- `IAudioClient::IsFormatSupported` verdict:
    `0=S_OK`, `1=E_POINTER`, `2=E_INVALIDARG`, `3=S_FALSE(closest)`, `4=AUDCLNT_E_UNSUPPORTED_FORMAT`. -/
def validateWasapiIsFormatSupported
    (hasFmt : Bool) (shareMode : Nat) (hasClosest formatOk : Bool) : Nat :=
  if !hasFmt then 1
  else if shareMode > 1 then 2
  else if shareMode = 0 && !hasClosest then 1
  else if formatOk then 0
  else if shareMode = 0 then 3
  else 4

theorem validateWasapiIsFormatSupported_shared_needs_closest :
    validateWasapiIsFormatSupported true 0 false true = 1 ∧
    validateWasapiIsFormatSupported true 0 true false = 3 ∧
    validateWasapiIsFormatSupported true 1 false false = 4 := by
  decide

/-! ## 2. `IAudioClient` 1/2/3 Initialization, Sizing & Transport Guards -/

/-- `IAudioClient::Initialize` precondition verdict:
    `0=OK`, `1=E_POINTER`, `2=E_INVALIDARG`, `3=UNSUPPORTED_FORMAT`,
    `4=WRONG_ENDPOINT_TYPE`, `5=ALREADY_INITIALIZED`, `6=SERVICE_NOT_RUNNING`,
    `7=INVALID_DEVICE_PERIOD`. -/
def validateWasapiInitArgs
    (hasFmt : Bool) (shareMode : Nat)
    (formatOk reqLoopback isRender initialized sessionOpen : Bool)
    (hnsPeriodicity defaultPeriodHns : Int) (checkSharedPeriod : Bool) : Nat :=
  if checkSharedPeriod && shareMode = 0 && hnsPeriodicity ≠ 0 && hnsPeriodicity ≠ defaultPeriodHns then 7
  else if !hasFmt then 1
  else if shareMode > 1 then 2
  else if !formatOk then 3
  else if reqLoopback && shareMode = 1 then 2
  else if reqLoopback && !isRender then 4
  else if initialized then 5
  else if !sessionOpen then 6
  else 0

theorem validateWasapiInitArgs_loopback_guards :
    validateWasapiInitArgs true 1 true true true false true 0 100000 false = 2 ∧
    validateWasapiInitArgs true 0 true true false false true 0 100000 false = 4 ∧
    validateWasapiInitArgs true 0 true false true false true 50000 100000 true = 7 := by
  decide

structure WasapiBufferPlanFlat where
  effPeriodFrames : Nat
  bufferFrames : Nat
  deriving DecidableEq, Repr

/-- Computes bounded WASAPI engine period and ring buffer frame count. -/
def computeWasapiBufferPlan
    (sampleRate defaultPerFrames reqPerFrames reqBufFrames : Nat) (isExclusive : Bool) :
    WasapiBufferPlanFlat :=
  let baseDefault := if defaultPerFrames ≥ 64 then defaultPerFrames else 64
  let reqPer := if reqPerFrames > 0 then reqPerFrames else baseDefault
  let effPer := if reqPer ≥ 64 then reqPer else 64
  let rawBuf :=
    if reqBufFrames > 0 then reqBufFrames
    else if isExclusive then effPer * 2
    else effPer * 4
  let minBuf := if effPer * 2 ≥ 512 then effPer * 2 else 512
  let floored := if rawBuf ≥ minBuf then rawBuf else minBuf
  let maxBuf := sampleRate * 2
  let finalBuf := if maxBuf > 0 && floored > maxBuf then maxBuf else floored
  { effPeriodFrames := effPer, bufferFrames := finalBuf }

theorem computeWasapiBufferPlan_bounds (sr dPer rPer rBuf : Nat) (excl : Bool) (hsr : sr ≥ 256) :
    let p := computeWasapiBufferPlan sr dPer rPer rBuf excl
    p.effPeriodFrames ≥ 64 ∧ p.bufferFrames ≤ sr * 2 := by
  have hcap : ∀ x y : Nat, y > 0 → (if (decide (y > 0) && decide (x > y)) = true then y else x) ≤ y := by
    intro x y hy
    by_cases hgt : x > y
    · simp [hy, hgt]
    · simp [hy, hgt]; omega
  unfold computeWasapiBufferPlan
  dsimp only
  constructor
  · by_cases h : (if rPer > 0 then rPer else if dPer ≥ 64 then dPer else 64) ≥ 64
    · simp only [h, ↓reduceIte]
    · simp only [h, ↓reduceIte]; exact Nat.le_refl 64
  · exact hcap _ (sr * 2) (by omega)

structure WasapiSharedPeriodsFlat where
  fundamental : Nat
  defaultFrames : Nat
  minFrames : Nat
  maxFrames : Nat
  deriving DecidableEq, Repr

def computeWasapiSharedPeriods (sampleRate : Nat) : WasapiSharedPeriodsFlat :=
  let fund := if sampleRate / 1000 ≥ 1 then sampleRate / 1000 else 1
  { fundamental := fund
    defaultFrames := fund * 10
    minFrames := fund * 2
    maxFrames := fund * 20 }

theorem computeWasapiSharedPeriods_ordered (sr : Nat) :
    let p := computeWasapiSharedPeriods sr
    p.fundamental ≥ 1 ∧ p.minFrames ≤ p.defaultFrames ∧ p.defaultFrames ≤ p.maxFrames := by
  unfold computeWasapiSharedPeriods
  dsimp only
  split <;> simp <;> omega

/-- `IAudioClient2::SetClientProperties` (`0=OK, 1=E_POINTER, 2=E_INVALIDARG, 3=ALREADY_INIT`). -/
def validateWasapiClientProps
    (hasPtr : Bool) (cbSize expectedSize : Nat) (initialized : Bool) : Nat :=
  if !hasPtr then 1
  else if cbSize ≠ 16 && cbSize ≠ expectedSize then 2
  else if initialized then 3
  else 0

theorem validateWasapiClientProps_rejects_post_init :
    validateWasapiClientProps true 16 24 true = 3 ∧
    validateWasapiClientProps true 8 24 false = 2 := by
  decide

/-- `IAudioClient::Start` (`0=OK, 1=NOT_INITIALIZED, 2=NOT_STOPPED, 3=EVENTHANDLE_NOT_SET`). -/
def validateWasapiStart (initialized started eventCallback hasEventHandle : Bool) : Nat :=
  if !initialized then 1
  else if started then 2
  else if eventCallback && !hasEventHandle then 3
  else 0

theorem validateWasapiStart_requires_event_handle :
    validateWasapiStart true false true false = 3 ∧
    validateWasapiStart true false true true = 0 := by
  decide

/-- `IAudioClient::Stop` (`0=OK, 1=NOT_INITIALIZED, 2=S_FALSE`). -/
def validateWasapiStop (initialized started : Bool) : Nat :=
  if !initialized then 1
  else if !started then 2
  else 0

/-- `IAudioClient::Reset` (`0=OK, 1=NOT_INITIALIZED, 2=NOT_STOPPED, 3=BUFFER_OP_PENDING`). -/
def validateWasapiReset
    (initialized started renderLocked : Bool) (captureLockedFrames : Nat) : Nat :=
  if !initialized then 1
  else if started then 2
  else if renderLocked || captureLockedFrames > 0 then 3
  else 0

theorem validateWasapiReset_rejects_locked :
    validateWasapiReset true false true 0 = 3 ∧
    validateWasapiReset true false false 128 = 3 ∧
    validateWasapiReset true false false 0 = 0 := by
  decide

/-- `IAudioClient::SetEventHandle` (`0=OK, 1=E_INVALIDARG, 2=NOT_INITIALIZED, 3=NOT_EXPECTED`). -/
def validateWasapiSetEventHandle (hasHandle initialized eventCallback : Bool) : Nat :=
  if !hasHandle then 1
  else if !initialized then 2
  else if !eventCallback then 3
  else 0

/-- `IAudioClient::GetService` (`svcKind`: `1=Render, 2=Capture, 3=Other, 0=Unknown`;
    returns `0=OK, 1=NOT_INITIALIZED, 2=WRONG_ENDPOINT_TYPE, 3=E_NOINTERFACE`). -/
def validateWasapiGetService (initialized isCapturePath : Bool) (svcKind : Nat) : Nat :=
  if !initialized then 1
  else if svcKind = 1 then if isCapturePath then 2 else 0
  else if svcKind = 2 then if !isCapturePath then 2 else 0
  else if svcKind = 3 then 0
  else 3

theorem validateWasapiGetService_endpoint_match :
    validateWasapiGetService true true 1 = 2 ∧
    validateWasapiGetService true false 2 = 2 ∧
    validateWasapiGetService true false 1 = 0 ∧
    validateWasapiGetService true true 2 = 0 := by
  decide

/-! ## 3. Render & Capture/Loopback Lock/Commit Protocols -/

structure WasapiRenderLockFlat where
  code : Nat
  useDirectRing : Bool
  lockFrames : Nat
  deriving DecidableEq, Repr

/-- `IAudioRenderClient::GetBuffer` (`code`: `0=OK, 1=NOT_INIT, 2=WRONG_EP, 3=OUT_OF_ORDER, 4=TOO_LARGE`). -/
def planWasapiRenderGetBuffer
    (initialized isCapturePath renderLocked : Bool)
    (reqFrames availFrames writeFramePos bufFrames : Nat) : WasapiRenderLockFlat :=
  if !initialized then { code := 1, useDirectRing := false, lockFrames := 0 }
  else if isCapturePath then { code := 2, useDirectRing := false, lockFrames := 0 }
  else if renderLocked then { code := 3, useDirectRing := false, lockFrames := 0 }
  else if reqFrames > availFrames then { code := 4, useDirectRing := false, lockFrames := 0 }
  else if reqFrames = 0 then { code := 0, useDirectRing := false, lockFrames := 0 }
  else
    let direct := decide (writeFramePos + reqFrames ≤ bufFrames)
    { code := 0, useDirectRing := direct, lockFrames := reqFrames }

theorem planWasapiRenderGetBuffer_direct_in_bounds
    (init cap locked : Bool) (req avail wPos buf : Nat)
    (hdir : (planWasapiRenderGetBuffer init cap locked req avail wPos buf).useDirectRing = true) :
    wPos + req ≤ buf := by
  unfold planWasapiRenderGetBuffer at hdir
  split at hdir
  · cases hdir
  · split at hdir
    · cases hdir
    · split at hdir
      · cases hdir
      · split at hdir
        · cases hdir
        · split at hdir
          · cases hdir
          · dsimp only at hdir
            exact of_decide_eq_true hdir

structure WasapiRenderReleaseFlat where
  code : Nat
  underran : Bool
  dstStartFrame : Nat
  tailFrames : Nat
  headFrames : Nat
  deriving DecidableEq, Repr

/-- `IAudioRenderClient::ReleaseBuffer` (`code`: `0=OK, 1=NOT_INIT, 2=OUT_OF_ORDER, 3=INVALID_SIZE`). -/
def planWasapiRenderRelease
    (initialized renderLocked : Bool)
    (writtenFrames lockedFrames lockStartFrame lastPlayFrame bufFrames : Nat)
    (playedTotal writtenTotal : Nat) : WasapiRenderReleaseFlat :=
  if !initialized then
    { code := 1, underran := false, dstStartFrame := 0, tailFrames := 0, headFrames := 0 }
  else if !renderLocked then
    { code := 2, underran := false, dstStartFrame := 0, tailFrames := 0, headFrames := 0 }
  else if writtenFrames > lockedFrames then
    { code := 3, underran := false, dstStartFrame := 0, tailFrames := 0, headFrames := 0 }
  else if writtenFrames = 0 then
    let und := decide (playedTotal > writtenTotal)
    { code := 0, underran := und, dstStartFrame := 0, tailFrames := 0, headFrames := 0 }
  else
    let und := decide (playedTotal > writtenTotal)
    let dst := if und then lastPlayFrame else lockStartFrame
    let dstClamped := if dst < bufFrames then dst else 0
    let remToEnd := bufFrames - dstClamped
    let tail := if writtenFrames ≤ remToEnd then writtenFrames else remToEnd
    let head := writtenFrames - tail
    { code := 0, underran := und, dstStartFrame := dstClamped, tailFrames := tail, headFrames := head }

theorem planWasapiRenderRelease_slices_sum
    (init locked : Bool) (wFrames lFrames lStart lPlay buf pTot wTot : Nat)
    (hok : (planWasapiRenderRelease init locked wFrames lFrames lStart lPlay buf pTot wTot).code = 0) :
    let p := planWasapiRenderRelease init locked wFrames lFrames lStart lPlay buf pTot wTot
    p.tailFrames + p.headFrames = wFrames ∧ p.dstStartFrame + p.tailFrames ≤ buf := by
  unfold planWasapiRenderRelease at hok ⊢
  by_cases h1 : (!init) = true
  · simp [h1] at hok
  · simp only [h1] at hok ⊢
    by_cases h2 : (!locked) = true
    · simp [h2] at hok
    · simp only [h2] at hok ⊢
      by_cases h3 : wFrames > lFrames
      · simp [h3] at hok
      · simp only [h3, ↓reduceIte] at hok ⊢
        by_cases hw0 : wFrames = 0
        · simp [hw0]
        · simp only [hw0, ↓reduceIte]
          have hdst : ∀ d : Nat,
              let dc := if d < buf then d else 0
              let rem := buf - dc
              let t := if wFrames ≤ rem then wFrames else rem
              t + (wFrames - t) = wFrames ∧ dc + t ≤ buf := by
            intro d; dsimp only
            by_cases hd : d < buf
            · simp only [hd, ↓reduceIte]
              by_cases ht : wFrames ≤ buf - d <;> simp only [ht, ↓reduceIte] <;> omega
            · simp only [hd, ↓reduceIte]
              by_cases ht : wFrames ≤ buf - 0 <;> simp only [ht, ↓reduceIte] <;> omega
          exact hdst (if decide (pTot > wTot) = true then lPlay else lStart)

structure WasapiCaptureLockFlat where
  code : Nat
  discontinuity : Bool
  alignedReadOff : Nat
  availFrames : Nat
  bytesToCopy : Nat
  deriving DecidableEq, Repr

/-- `IAudioCaptureClient::GetBuffer` (`code`: `0=OK, 1=NOT_INIT, 2=WRONG_EP, 3=OUT_OF_ORDER, 4=EMPTY`). -/
def planWasapiCaptureGetBuffer
    (initialized isCapturePath : Bool) (captureLockedFrames : Nat)
    (writeOff readOff capBytes blockAlign bufFrames : Nat) : WasapiCaptureLockFlat :=
  if !initialized then
    { code := 1, discontinuity := false, alignedReadOff := readOff, availFrames := 0, bytesToCopy := 0 }
  else if !isCapturePath then
    { code := 2, discontinuity := false, alignedReadOff := readOff, availFrames := 0, bytesToCopy := 0 }
  else if captureLockedFrames > 0 then
    { code := 3, discontinuity := false, alignedReadOff := readOff, availFrames := 0, bytesToCopy := 0 }
  else if capBytes = 0 ∨ blockAlign = 0 ∨ writeOff ≤ readOff then
    { code := 4, discontinuity := false, alignedReadOff := readOff, availFrames := 0, bytesToCopy := 0 }
  else
    let overrun := decide (writeOff - readOff > capBytes)
    let rAligned :=
      if overrun then
        let drop := (writeOff - readOff) - capBytes
        let alignedDrop := ((drop + blockAlign - 1) / blockAlign) * blockAlign
        if readOff + alignedDrop ≤ writeOff then readOff + alignedDrop else writeOff
      else readOff
    let rawFrames := (writeOff - rAligned) / blockAlign
    if rawFrames = 0 then
      { code := 4, discontinuity := overrun, alignedReadOff := rAligned, availFrames := 0, bytesToCopy := 0 }
    else
      let frames := if rawFrames ≤ bufFrames then rawFrames else bufFrames
      { code := 0
        discontinuity := overrun
        alignedReadOff := rAligned
        availFrames := frames
        bytesToCopy := frames * blockAlign }

theorem planWasapiCaptureGetBuffer_bounded
    (init cap : Bool) (locked wOff rOff capB align buf : Nat)
    (hok : (planWasapiCaptureGetBuffer init cap locked wOff rOff capB align buf).code = 0) :
    let p := planWasapiCaptureGetBuffer init cap locked wOff rOff capB align buf
    p.availFrames ≤ buf ∧ p.alignedReadOff ≤ wOff := by
  unfold planWasapiCaptureGetBuffer at hok ⊢
  by_cases h1 : (!init) = true
  · simp [h1] at hok
  · simp only [h1] at hok ⊢
    by_cases h2 : (!cap) = true
    · simp [h2] at hok
    · simp only [h2] at hok ⊢
      by_cases h3 : locked > 0
      · simp [h3] at hok
      · simp only [h3, ↓reduceIte] at hok ⊢
        by_cases h4 : capB = 0 ∨ align = 0 ∨ wOff ≤ rOff
        · simp [h4] at hok
        · simp only [h4, ↓reduceIte] at hok ⊢
          have hrle : rOff ≤ wOff := by omega
          have hgen : ∀ rA : Nat, rA ≤ wOff →
              (if (wOff - rA) / align = 0 then
                { code := 4, discontinuity := decide (wOff - rOff > capB), alignedReadOff := rA, availFrames := 0, bytesToCopy := 0 : WasapiCaptureLockFlat }
              else
                let frames := if (wOff - rA) / align ≤ buf then (wOff - rA) / align else buf
                { code := 0, discontinuity := decide (wOff - rOff > capB), alignedReadOff := rA, availFrames := frames, bytesToCopy := frames * align }).code = 0 →
              (let p := if (wOff - rA) / align = 0 then
                { code := 4, discontinuity := decide (wOff - rOff > capB), alignedReadOff := rA, availFrames := 0, bytesToCopy := 0 : WasapiCaptureLockFlat }
              else
                let frames := if (wOff - rA) / align ≤ buf then (wOff - rA) / align else buf
                { code := 0, discontinuity := decide (wOff - rOff > capB), alignedReadOff := rA, availFrames := frames, bytesToCopy := frames * align }
              p.availFrames ≤ buf ∧ p.alignedReadOff ≤ wOff) := by
            intro rA hrA hcode
            by_cases hraw0 : (wOff - rA) / align = 0
            · simp [hraw0] at hcode
            · simp only [hraw0, ↓reduceIte]
              constructor
              · split <;> omega
              · exact hrA
          have hrAl : (if decide (wOff - rOff > capB) = true then
              if rOff + (wOff - rOff - capB + align - 1) / align * align ≤ wOff then
                rOff + (wOff - rOff - capB + align - 1) / align * align
              else wOff
            else rOff) ≤ wOff := by
            by_cases hov : decide (wOff - rOff > capB) = true
            · simp only [hov, ↓reduceIte]; split <;> omega
            · simp only [hov]; exact hrle
          exact hgen _ hrAl hok

/-- `IAudioCaptureClient::ReleaseBuffer` (`0=OK, 1=NOT_INIT, 2=OUT_OF_ORDER, 3=INVALID_SIZE, 4=NOOP_OK`). -/
def validateWasapiCaptureRelease
    (initialized : Bool) (captureLockedFrames numFramesRead : Nat) : Nat :=
  if !initialized then 1
  else if captureLockedFrames = 0 then
    if numFramesRead = 0 then 4 else 2
  else if numFramesRead ≠ 0 && numFramesRead ≠ captureLockedFrames then 3
  else 0

theorem validateWasapiCaptureRelease_rejects_partial :
    validateWasapiCaptureRelease true 480 240 = 3 ∧
    validateWasapiCaptureRelease true 480 480 = 0 ∧
    validateWasapiCaptureRelease true 0 0 = 4 ∧
    validateWasapiCaptureRelease true 0 1 = 2 := by
  decide

/-! ## 4. Endpoints, Volume Step, Spatial Audio & WinMM MIDI Guards -/

def validateWasapiEndpointEnum (flow role : Nat) (checkRole : Bool) : Bool :=
  if checkRole then flow ≤ 1 && role ≤ 2
  else flow ≤ 2

/-- `IMMDevice::Activate` endpoint-flow match (`targetKind`: `0=Any, 1=SpatialRender, 2=DsRender, 3=DscCapture`). -/
def validateWasapiEndpointActivate (isCapture : Bool) (targetKind : Nat) : Bool :=
  if targetKind = 1 || targetKind = 2 then !isCapture
  else if targetKind = 3 then isCapture
  else true

theorem validateWasapiEndpointActivate_flow_enforced :
    validateWasapiEndpointActivate true 1 = false ∧
    validateWasapiEndpointActivate true 2 = false ∧
    validateWasapiEndpointActivate false 3 = false ∧
    validateWasapiEndpointActivate false 1 = true := by
  decide

def validateWasapiRangeMilli (valMilli minMilli maxMilli : Int) : Bool :=
  valMilli ≥ minMilli && valMilli ≤ maxMilli

def stepWasapiVolumeStep (curStep stepCount : Nat) (isUp : Bool) : Nat :=
  if stepCount ≤ 1 then 0
  else if isUp then
    if curStep + 1 < stepCount then curStep + 1 else stepCount - 1
  else
    if curStep > 0 then
      if curStep - 1 < stepCount then curStep - 1 else stepCount - 1
    else 0

theorem stepWasapiVolumeStep_in_bounds (cur cnt : Nat) (isUp : Bool) (hpos : cnt > 0) :
    stepWasapiVolumeStep cur cnt isUp < cnt := by
  unfold stepWasapiVolumeStep
  split
  · omega
  · split <;> split <;> (try split) <;> omega

def computeWasapiSpatialPeriodMs (sampleRate periodFrames : Nat) : Nat :=
  let raw := if sampleRate > 0 then (periodFrames * 1000) / sampleRate else 10
  if raw < 2 then 2 else if raw > 50 then 50 else raw

theorem computeWasapiSpatialPeriodMs_bounds (sr pf : Nat) :
    2 ≤ computeWasapiSpatialPeriodMs sr pf ∧ computeWasapiSpatialPeriodMs sr pf ≤ 50 := by
  unfold computeWasapiSpatialPeriodMs
  dsimp only
  split <;> (try split) <;> (try split) <;> omega

def canActivateWasapiSpatialObj (isDynamic : Bool) (activeDyn maxDyn : Nat) : Bool :=
  !isDynamic || decide (activeDyn < maxDyn)

/-- WinMM `MIDIHDR` operation guard (`op`: `0=PREPARE, 1=UNPREPARE, 2=ADDBUFFER_IN, 3=LONGDATA_OUT`;
    `flags`: `MHDR_PREPARED=2`, `MHDR_INQUEUE=4`;
    returns `0=NOERROR, 1=INVALPARAM, 2=UNPREPARED, 3=STILLPLAYING`). -/
def validateWinmmMidiHdrOp
    (op : Nat) (hasState hasHdr hasData : Bool) (bufLen flags : Nat) : Nat :=
  let prepared := (flags &&& 2) != 0
  let inQueue := (flags &&& 4) != 0
  if op = 0 then
    if !hasHdr || !hasData then 1 else 0
  else if op = 1 then
    if !hasHdr then 1 else if inQueue then 3 else 0
  else if op = 2 then
    if !hasState || !hasHdr || !hasData || bufLen = 0 then 1
    else if !prepared then 2
    else if inQueue then 3
    else 0
  else if op = 3 then
    if !hasHdr || !hasData then 1
    else if !prepared then 2
    else 0
  else 1

theorem validateWinmmMidiHdrOp_enforces_prepared_and_inqueue :
    validateWinmmMidiHdrOp 2 true true true 64 0 = 2 ∧
    validateWinmmMidiHdrOp 2 true true true 64 6 = 3 ∧
    validateWinmmMidiHdrOp 2 true true true 64 2 = 0 ∧
    validateWinmmMidiHdrOp 1 true true true 0 4 = 3 := by
  decide

structure WinmmMidiOutDevFlat where
  valid : Bool
  isSynth : Bool
  coreIdx : Nat
  deriving DecidableEq, Repr

def resolveWinmmMidiOutDevice (uDeviceID synthCount coreOutCount : Nat) : WinmmMidiOutDevFlat :=
  if uDeviceID ≥ synthCount + coreOutCount then
    { valid := false, isSynth := false, coreIdx := 0 }
  else if uDeviceID < synthCount then
    { valid := true, isSynth := true, coreIdx := 0 }
  else
    { valid := true, isSynth := false, coreIdx := uDeviceID - synthCount }

theorem resolveWinmmMidiOutDevice_in_bounds (id sCnt cCnt : Nat)
    (hv : (resolveWinmmMidiOutDevice id sCnt cCnt).valid = true)
    (hns : (resolveWinmmMidiOutDevice id sCnt cCnt).isSynth = false) :
    (resolveWinmmMidiOutDevice id sCnt cCnt).coreIdx < cCnt := by
  unfold resolveWinmmMidiOutDevice at hv hns ⊢
  by_cases hge : id ≥ sCnt + cCnt
  · simp [hge] at hv
  · simp only [hge, ↓reduceIte] at hv hns ⊢
    by_cases hlt : id < sCnt
    · simp [hlt] at hns
    · simp only [hlt, ↓reduceIte]
      omega

/-- Spatial audio metadata writer overflow plan (`0=APPEND, 1=OVERWRITE_BACK, 2=INSUFFICIENT_BUFFER`). -/
def planWasapiMetadataWrite (itemCount maxItemCount overflowMode : Nat) : Nat :=
  if itemCount < maxItemCount then 0
  else if overflowMode = 0 || itemCount = 0 then 2
  else 1

theorem planWasapiMetadataWrite_never_exceeds_max (cnt maxC mode : Nat)
    (h : planWasapiMetadataWrite cnt maxC mode = 0) : cnt < maxC := by
  unfold planWasapiMetadataWrite at h
  by_cases hlt : cnt < maxC
  · exact hlt
  · simp only [hlt, ↓reduceIte] at h
    split at h <;> cases h

/-- Bounded metadata copy count so `dst` never exceeds `maxDstCount` (when `maxDstCount > 0`). -/
def computeWasapiMetadataCopyCount
    (srcCount dstCount maxDstCount : Nat) (overwrite : Bool) : Nat :=
  if maxDstCount = 0 then srcCount
  else if overwrite then
    if srcCount ≤ maxDstCount then srcCount else maxDstCount
  else
    let room := if maxDstCount > dstCount then maxDstCount - dstCount else 0
    if srcCount ≤ room then srcCount else room

theorem computeWasapiMetadataCopyCount_bounded (src dst maxD : Nat) (ov : Bool)
    (hmax : maxD > 0) (hdst : dst ≤ maxD) :
    (if ov then 0 else dst) + computeWasapiMetadataCopyCount src dst maxD ov ≤ maxD := by
  unfold computeWasapiMetadataCopyCount
  have hne : ¬(maxD = 0) := by omega
  simp only [hne, ↓reduceIte]
  cases ov
  · simp only [Bool.false_eq_true, ↓reduceIte]
    split <;> split <;> omega
  · simp only [↓reduceIte]
    split <;> omega

/-- Spatial audio object format validator (mono 32-bit IEEE float, standard or extensible). -/
def validateWasapiSpatialFormat
    (tag channels bits cbSize : Nat) (isFloatSub : Bool) : Bool :=
  if channels ≠ 1 || bits ≠ 32 then false
  else if tag = 3 then true
  else if tag = 65534 && cbSize ≥ 22 && isFloatSub then true
  else false

theorem validateWasapiSpatialFormat_mono_f32 :
    validateWasapiSpatialFormat 3 1 32 0 false = true ∧
    validateWasapiSpatialFormat 65534 1 32 22 true = true ∧
    validateWasapiSpatialFormat 3 2 32 0 false = false ∧
    validateWasapiSpatialFormat 1 1 16 0 false = false := by
  decide

end DxcaCore.WasapiGuards
