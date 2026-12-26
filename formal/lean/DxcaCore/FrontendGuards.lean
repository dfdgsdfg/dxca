import DxcaCore.Generated.AbiConstants

/-!
# DirectSound, X3DAudio, XAudio2 & AVRT Frontend Guards (`DxcaCore.FrontendGuards`)

Formal guards for DirectSound per-interface COM refcount release, primary cursor
progression, cooperative level policy, EAX 4/5 bounded send count, X3DAudio calc
flag constants, `DSPROPERTY_DIRECTSOUNDDEVICE` mapping, XAudio2 loop expansion,
discontinuity stepping, bus gain resolution, and AVRT pacing.
-/

namespace DxcaCore.FrontendGuards

open DxcaCore.Generated.AbiConstants

/-! ## 5. DirectSound Per-Interface COM Refcount & Primary Cursor Progression -/

/-- Flat POD projection for a DirectSound per-interface `Release()` step.
    Windows `dsound.dll` tracks independent interface refcounts (`IDirectSoundBuffer(8)`,
    `IDirectSound3DBuffer`, `IDirectSound3DListener`, `IDirectSoundNotify`, `IKsPropertySet`)
    so patterns like `while (pDSB8->Release() != 0); while (pDS3DB->Release() != 0);`
    drain each interface without prematurely destroying the object or underflowing to `-1`. -/
structure DsIfaceReleaseFlat where
  nextIfaceRef : Nat
  nextTotalRef : Nat
  shouldDestroy : Bool
  deriving DecidableEq, Repr

def stepDsoundIfaceReleaseFlat (ifaceRef totalRef : Nat) : DsIfaceReleaseFlat :=
  if ifaceRef = 0 then
    { nextIfaceRef := 0, nextTotalRef := totalRef, shouldDestroy := false }
  else
    let nextIface := ifaceRef - 1
    let nextTotal := if totalRef > 0 then totalRef - 1 else 0
    { nextIfaceRef := nextIface, nextTotalRef := nextTotal, shouldDestroy := nextTotal = 0 }

theorem dsoundIfaceRelease_no_underflow (totalRef : Nat) :
    let r := stepDsoundIfaceReleaseFlat 0 totalRef
    r.nextIfaceRef = 0 ∧ r.nextTotalRef = totalRef ∧ r.shouldDestroy = false := by
  simp [stepDsoundIfaceReleaseFlat]

theorem dsoundIfaceRelease_no_early_destroy (ifaceRef totalRef : Nat)
    (hother : ifaceRef < totalRef) :
    let r := stepDsoundIfaceReleaseFlat ifaceRef totalRef
    r.shouldDestroy = false ∧ r.nextTotalRef > 0 := by
  unfold stepDsoundIfaceReleaseFlat
  split
  · dsimp; exact ⟨rfl, by omega⟩
  · rename_i hne0
    dsimp only
    have hgt : totalRef > 0 := by omega
    have hne : totalRef - 1 ≠ 0 := by omega
    simp only [hgt, ↓reduceIte]
    exact ⟨by simp [hne], by omega⟩

theorem dsoundIfaceRelease_destroys_iff_last (ifaceRef totalRef : Nat)
    (hpos : ifaceRef > 0) (hle : ifaceRef ≤ totalRef) :
    (stepDsoundIfaceReleaseFlat ifaceRef totalRef).shouldDestroy = true ↔ totalRef = 1 := by
  unfold stepDsoundIfaceReleaseFlat
  have hne : ifaceRef ≠ 0 := by omega
  have htpos : totalRef > 0 := by omega
  simp [hne, htpos]
  omega

theorem dsoundIfaceRelease_preserves_other_refs (ifaceRef totalRef : Nat)
    (hpos : ifaceRef > 0) (hle : ifaceRef ≤ totalRef) :
    let r := stepDsoundIfaceReleaseFlat ifaceRef totalRef
    r.nextTotalRef - r.nextIfaceRef = totalRef - ifaceRef := by
  unfold stepDsoundIfaceReleaseFlat
  have hne : ifaceRef ≠ 0 := by omega
  have htpos : totalRef > 0 := by omega
  simp [hne, htpos]
  omega

theorem dsoundIfaceRelease_strict_progress (ifaceRef totalRef : Nat) (hpos : ifaceRef > 0) :
    (stepDsoundIfaceReleaseFlat ifaceRef totalRef).nextIfaceRef < ifaceRef := by
  unfold stepDsoundIfaceReleaseFlat
  have hne : ifaceRef ≠ 0 := by omega
  simp [hne]
  omega

/-- Flat POD projection for DirectSound primary buffer virtual cursor progression. -/
structure PrimaryCursorFlat where
  playCursor : Nat
  writeCursor : Nat
  deriving DecidableEq, Repr

def computePrimaryCursorFlat (elapsedMs avgBytesPerSec blockAlign ringBytes leadBytes : Nat) :
    PrimaryCursorFlat :=
  if blockAlign = 0 ∨ ringBytes < blockAlign then
    { playCursor := 0, writeCursor := 0 }
  else
    let alignedRing := (ringBytes / blockAlign) * blockAlign
    if alignedRing = 0 then
      { playCursor := 0, writeCursor := 0 }
    else
      let rawBytes := (elapsedMs * avgBytesPerSec) / 1000
      let alignedPlay := ((rawBytes / blockAlign) * blockAlign) % alignedRing
      let rawLead := if leadBytes ≥ alignedRing then alignedRing - blockAlign else leadBytes
      let alignedLead := (rawLead / blockAlign) * blockAlign
      let writeCur := (alignedPlay + alignedLead) % alignedRing
      { playCursor := alignedPlay, writeCursor := writeCur }

theorem primaryCursor_in_bounds (elapsedMs avgBytesPerSec blockAlign ringBytes leadBytes : Nat)
    (hba : blockAlign > 0) (hring : ringBytes ≥ blockAlign) :
    let c := computePrimaryCursorFlat elapsedMs avgBytesPerSec blockAlign ringBytes leadBytes
    c.playCursor < ringBytes ∧ c.writeCursor < ringBytes := by
  unfold computePrimaryCursorFlat
  have hcond : ¬(blockAlign = 0 ∨ ringBytes < blockAlign) := by omega
  simp only [hcond, ↓reduceIte]
  have hq : ringBytes / blockAlign ≥ 1 := Nat.div_pos hring hba
  have halPos : (ringBytes / blockAlign) * blockAlign > 0 := Nat.mul_pos hq hba
  have halNe : (ringBytes / blockAlign) * blockAlign ≠ 0 := by omega
  have halLe : (ringBytes / blockAlign) * blockAlign ≤ ringBytes := Nat.div_mul_le_self ringBytes blockAlign
  simp only [halNe, ↓reduceIte]
  constructor
  · exact Nat.lt_of_lt_of_le (Nat.mod_lt _ halPos) halLe
  · exact Nat.lt_of_lt_of_le (Nat.mod_lt _ halPos) halLe

theorem primaryCursor_block_aligned (elapsedMs avgBytesPerSec blockAlign ringBytes leadBytes : Nat)
    (hba : blockAlign > 0) (hring : ringBytes ≥ blockAlign) :
    let c := computePrimaryCursorFlat elapsedMs avgBytesPerSec blockAlign ringBytes leadBytes
    c.playCursor % blockAlign = 0 ∧ c.writeCursor % blockAlign = 0 := by
  unfold computePrimaryCursorFlat
  have hcond : ¬(blockAlign = 0 ∨ ringBytes < blockAlign) := by omega
  simp only [hcond, ↓reduceIte]
  have hq : ringBytes / blockAlign ≥ 1 := Nat.div_pos hring hba
  have halPos : (ringBytes / blockAlign) * blockAlign > 0 := Nat.mul_pos hq hba
  have halNe : (ringBytes / blockAlign) * blockAlign ≠ 0 := by omega
  simp only [halNe, ↓reduceIte]
  have hdvd : blockAlign ∣ (ringBytes / blockAlign) * blockAlign := Nat.dvd_mul_left blockAlign _
  have hmodMul : ∀ k m : Nat, (k * blockAlign) % ((ringBytes / blockAlign) * blockAlign) % blockAlign = 0 := by
    intro k _
    rw [Nat.mod_mod_of_dvd _ hdvd]
    exact Nat.mul_mod_left k blockAlign
  have hplay : (((elapsedMs * avgBytesPerSec) / 1000 / blockAlign) * blockAlign) %
      ((ringBytes / blockAlign) * blockAlign) % blockAlign = 0 :=
    hmodMul _ 0
  refine ⟨hplay, ?_⟩
  rw [Nat.mod_mod_of_dvd _ hdvd]
  rw [Nat.add_mod, hplay, Nat.mul_mod_left]
  simp

theorem primaryCursor_zero_guard (elapsedMs avgBytesPerSec ringBytes leadBytes : Nat) :
    computePrimaryCursorFlat elapsedMs avgBytesPerSec 0 ringBytes leadBytes =
      { playCursor := 0, writeCursor := 0 } := by
  simp [computePrimaryCursorFlat]

/-! ## 6. DirectSound Cooperative Level Policy & EAX 4/5 Bounded Send Array Count -/

/-- DirectSound `SetCooperativeLevel` validation matching Windows Vista+/Wine `dsound.dll`:
    `0` = `DSERR_INVALIDPARAM`, `1` = `DS_OK`, `2` = `DSERR_UNSUPPORTED` (`DSSCL_WRITEPRIMARY`).
    Rejecting `DSSCL_WRITEPRIMARY` (4) ensures Miles Sound System (`mss32.dll`, e.g.
    *The Witcher 1*) falls back cleanly to `DSSCL_PRIORITY` + secondary streaming buffer
    instead of calling `Primary->Lock()`. -/
def validateDsCoopLevel (hasHwnd : Bool) (dwLevel : Nat) : Nat :=
  if dwLevel < DSSCL_NORMAL ∨ dwLevel > DSSCL_WRITEPRIMARY then
    0
  else if hasHwnd then
    if dwLevel = DSSCL_WRITEPRIMARY then 2 else 1
  else
    if dwLevel = DSSCL_NORMAL then 1 else 0

theorem dsCoopLevel_writeprimary_unsupported :
    validateDsCoopLevel true 4 = 2 := by
  rfl

theorem dsCoopLevel_normal_allows_null_hwnd :
    validateDsCoopLevel false 1 = 1 := by
  rfl

theorem dsCoopLevel_non_normal_requires_hwnd (dwLevel : Nat) (hne : dwLevel ≠ 1) :
    validateDsCoopLevel false dwLevel = 0 := by
  unfold validateDsCoopLevel
  split
  · rfl
  · simp only [Bool.false_eq_true, ↓reduceIte]

theorem dsCoopLevel_out_of_range_invalid (hasHwnd : Bool) (dwLevel : Nat)
    (h : dwLevel = 0 ∨ dwLevel > 4) :
    validateDsCoopLevel hasHwnd dwLevel = 0 := by
  unfold validateDsCoopLevel
  dsimp only [DSSCL_NORMAL, DSSCL_WRITEPRIMARY]
  split
  · rfl
  · omega

theorem dsCoopLevel_valid_levels_ok (dwLevel : Nat) (h1 : dwLevel ≥ 1) (h2 : dwLevel ≤ 3) :
    validateDsCoopLevel true dwLevel = 1 := by
  unfold validateDsCoopLevel
  dsimp only [DSSCL_NORMAL, DSSCL_WRITEPRIMARY]
  split
  · omega
  · have hne4 : dwLevel ≠ 4 := by omega
    simp [hne4]

/-- Bounded element count for EAX 4.0/5.0 source array properties (`EAXSOURCE_SENDPARAMETERS`
    0x17, `EAXSOURCE_OBSTRUCTIONSENDPARAMETERS` 0x18, `EAXSOURCE_OCCLUSIONSENDPARAMETERS` 0x19,
    `EAXSOURCE_EXCLUSIONSENDPARAMETERS` 0x1A, `EAXSOURCE_ACTIVEFXSLOTID` 0x1B).
    Guarantees callers never over-read or over-write past `cbPropData` or `maxElems`. -/
def eax4SendArrayCount (cbPropData elemBytes maxElems : Nat) : Nat :=
  if elemBytes = 0 then
    0
  else
    let n := cbPropData / elemBytes
    if n ≤ maxElems then n else maxElems

theorem eax4SendArrayCount_le_max (cb elem maxE : Nat) :
    eax4SendArrayCount cb elem maxE ≤ maxE := by
  unfold eax4SendArrayCount
  split
  · omega
  · dsimp only
    split <;> omega

theorem eax4SendArrayCount_bytes_le_caller (cb elem maxE : Nat) :
    eax4SendArrayCount cb elem maxE * elem ≤ cb := by
  unfold eax4SendArrayCount
  split
  · rename_i hz; subst hz; simp
  · dsimp only
    have hdiv : (cb / elem) * elem ≤ cb := Nat.div_mul_le_self cb elem
    split
    · exact hdiv
    · rename_i hgt
      have hle : maxE ≤ cb / elem := by omega
      exact Nat.le_trans (Nat.mul_le_mul_right elem hle) hdiv

theorem eax4SendArrayCount_zero_elem_safe (cb maxE : Nat) :
    eax4SendArrayCount cb 0 maxE = 0 := by
  rfl

theorem eax4SendArrayCount_exact_fit (n elem maxE : Nat) (he : elem > 0) (hle : n ≤ maxE) :
    eax4SendArrayCount (n * elem) elem maxE = n := by
  unfold eax4SendArrayCount
  have hne : elem ≠ 0 := by omega
  simp [hne, Nat.mul_div_cancel _ he, hle]

/-! ## 6. X3DAudio Flags, DSPROPERTY_DIRECTSOUNDDEVICE SSOT, XAudio2 Loop/Bus & AVRT Pacing -/

def kX3dCalcMatrix : Nat := X3DAUDIO_CALCULATE_MATRIX
def kX3dCalcDelay : Nat := X3DAUDIO_CALCULATE_DELAY
def kX3dCalcLpfDirect : Nat := X3DAUDIO_CALCULATE_LPF_DIRECT
def kX3dCalcLpfReverb : Nat := X3DAUDIO_CALCULATE_LPF_REVERB
def kX3dCalcReverb : Nat := X3DAUDIO_CALCULATE_REVERB
def kX3dCalcDoppler : Nat := X3DAUDIO_CALCULATE_DOPPLER
def kX3dCalcEmitterAngle : Nat := X3DAUDIO_CALCULATE_EMITTER_ANGLE
def kX3dCalcZeroCenter : Nat := X3DAUDIO_CALCULATE_ZEROCENTER
def kX3dCalcRedirectToLfe : Nat := X3DAUDIO_CALCULATE_REDIRECT_TO_LFE

/-- Guarantees `X3DAUDIO_CALCULATE_ZEROCENTER` (0x10000) and `X3DAUDIO_CALCULATE_REDIRECT_TO_LFE`
    (0x20000) are strictly disjoint bits. -/
theorem x3dFlags_zeroCenter_redirectToLfe_disjoint :
    Nat.land kX3dCalcZeroCenter kX3dCalcRedirectToLfe = 0 ∧
    kX3dCalcZeroCenter ≠ kX3dCalcRedirectToLfe := by
  decide

/-- Canonical `dsconf.h` `DSPROPERTY_DIRECTSOUNDDEVICE_*` property ID classifier:
    1=WaveMapA, 2=Desc1, 3=Enum1, 4=WaveMapW, 5=DescA, 6=DescW, 7=EnumA, 8=EnumW, 0=Unsupported. -/
def dsPrivatePropKind (propId : Nat) : Nat :=
  if 1 ≤ propId ∧ propId ≤ 8 then propId else 0

theorem dsPrivatePropKind_spec_distinct :
    dsPrivatePropKind 1 = 1 ∧
    dsPrivatePropKind 4 = 4 ∧
    dsPrivatePropKind 5 = 5 ∧
    dsPrivatePropKind 7 = 7 ∧
    dsPrivatePropKind 8 = 8 ∧
    dsPrivatePropKind 0 = 0 ∧
    dsPrivatePropKind 9 = 0 := by
  decide

/-- XAudio2 finite/infinite loop expansion plan (`[intro][loop * reps][outro]`).
    Fixes outro-before-loop ordering and `LoopLength == 0` (loop to end of buffer). -/
structure Xa2LoopPlanFlat where
  hasLoop : Bool
  infinite : Bool
  introFrames : Nat
  loopStart : Nat
  loopFrames : Nat
  loopReps : Nat
  outroStart : Nat
  outroFrames : Nat
  deriving DecidableEq, Repr

def computeXa2LoopPlan (effPlayFrames relLoopStart loopLength loopCount : Nat) : Xa2LoopPlanFlat :=
  if loopCount = 0 ∨ effPlayFrames = 0 then
    { hasLoop := false, infinite := false, introFrames := effPlayFrames,
      loopStart := 0, loopFrames := 0, loopReps := 0,
      outroStart := effPlayFrames, outroFrames := 0 }
  else if loopCount = XAUDIO2_LOOP_INFINITE ∨ loopCount = 0xFFFFFFFF then
    let ls := if relLoopStart ≤ effPlayFrames then relLoopStart else effPlayFrames
    let avail := effPlayFrames - ls
    let lf := if loopLength = 0 then avail else if loopLength ≤ avail then loopLength else avail
    { hasLoop := true, infinite := true, introFrames := effPlayFrames,
      loopStart := ls, loopFrames := lf, loopReps := 0,
      outroStart := effPlayFrames, outroFrames := 0 }
  else
    let ls := if relLoopStart ≤ effPlayFrames then relLoopStart else effPlayFrames
    let avail := effPlayFrames - ls
    let lf := if loopLength = 0 then avail else if loopLength ≤ avail then loopLength else avail
    let reps := if loopCount ≤ XAUDIO2_MAX_LOOP_COUNT then loopCount else XAUDIO2_MAX_LOOP_COUNT
    if lf = 0 then
      { hasLoop := false, infinite := false, introFrames := effPlayFrames,
        loopStart := ls, loopFrames := 0, loopReps := 0,
        outroStart := effPlayFrames, outroFrames := 0 }
    else
      let outStart := ls + lf
      { hasLoop := true, infinite := false, introFrames := ls,
        loopStart := ls, loopFrames := lf, loopReps := reps + 1,
        outroStart := outStart, outroFrames := effPlayFrames - outStart }

theorem xa2LoopPlan_slices_in_bounds (eff rel len cnt : Nat) :
    let p := computeXa2LoopPlan eff rel len cnt
    p.introFrames ≤ eff ∧
    p.loopStart + p.loopFrames ≤ eff ∧
    p.outroStart ≤ eff ∧
    p.outroStart + p.outroFrames = eff := by
  unfold computeXa2LoopPlan
  by_cases h0 : cnt = 0 ∨ eff = 0
  · simp only [h0, ↓reduceIte]; omega
  · simp only [h0, ↓reduceIte]
    by_cases hinf : cnt = 255 ∨ cnt = 0xFFFFFFFF
    · simp only [hinf, ↓reduceIte]
      by_cases hrel : rel ≤ eff
      · simp only [hrel, ↓reduceIte]
        by_cases hlen : len = 0
        · simp only [hlen, ↓reduceIte]; omega
        · simp only [hlen, ↓reduceIte]
          by_cases hle : len ≤ eff - rel
          · simp only [hle, ↓reduceIte]; omega
          · simp only [hle, ↓reduceIte]; omega
      · simp only [hrel, ↓reduceIte]
        by_cases hlen : len = 0
        · simp only [hlen, ↓reduceIte]; omega
        · simp only [hlen, ↓reduceIte]
          by_cases hle : len ≤ eff - eff
          · simp only [hle, ↓reduceIte]; omega
          · simp only [hle, ↓reduceIte]; omega
    · simp only [hinf, ↓reduceIte]
      by_cases hrel : rel ≤ eff
      · simp only [hrel, ↓reduceIte]
        by_cases hlen : len = 0
        · simp only [hlen, ↓reduceIte]
          split <;> (dsimp only; omega)
        · simp only [hlen, ↓reduceIte]
          by_cases hle : len ≤ eff - rel
          · simp only [hle, ↓reduceIte]
            split <;> (dsimp only; omega)
          · simp only [hle, ↓reduceIte]
            split <;> (dsimp only; omega)
      · simp only [hrel, ↓reduceIte]
        by_cases hlen : len = 0
        · simp only [hlen, ↓reduceIte]
          split <;> (dsimp only; omega)
        · simp only [hlen, ↓reduceIte]
          by_cases hle : len ≤ eff - eff
          · simp only [hle, ↓reduceIte]
            split <;> (dsimp only; omega)
          · simp only [hle, ↓reduceIte]
            split <;> (dsimp only; omega)

theorem xa2LoopPlan_zero_length_loops_to_end (eff rel cnt : Nat)
    (heff : eff > 0) (hrel : rel < eff) (hcnt1 : cnt ≥ 1) (hcnt2 : cnt < 255) :
    let p := computeXa2LoopPlan eff rel 0 cnt
    p.hasLoop = true ∧ p.infinite = false ∧ p.loopStart = rel ∧
    p.loopFrames = eff - rel ∧ p.outroFrames = 0 ∧ p.loopReps = cnt + 1 := by
  unfold computeXa2LoopPlan
  have h1 : ¬(cnt = 0 ∨ eff = 0) := by omega
  have h2 : ¬(cnt = 255 ∨ cnt = 0xFFFFFFFF) := by omega
  have h3 : rel ≤ eff := by omega
  have h4 : eff - rel ≠ 0 := by omega
  have h5 : cnt ≤ 254 := by omega
  simp [h1, h2, h3, h4, h5]

/-- XAudio2 stream discontinuity state transition:
    op=0 (Discontinuity) -> true; op=1 (Submit) | op=2 (Flush) | op=3 (Start) -> false;
    other ops preserve `cur`. -/
def stepXa2Discontinuity (cur : Bool) (op : Nat) : Bool :=
  if op = 0 then true
  else if op ≤ 3 then false
  else cur

theorem xa2Discontinuity_cleared_on_submit_flush_start (cur : Bool) (op : Nat)
    (h1 : 1 ≤ op) (h2 : op ≤ 3) :
    stepXa2Discontinuity cur op = false := by
  unfold stepXa2Discontinuity
  have hne : op ≠ 0 := by omega
  simp only [hne, h2, ↓reduceIte]

/-- XAudio2 bus gain combiner in milli-gain units (1000 = 1.0x):
    - `hasExplicitSends = true` with `sendCount = 0` is sinkless (gain = 0).
    - `hasExplicitSends = false` routes directly to MasteringVoice (`masterGainMilli`).
    - Explicit sends use `maxSendGainMilli` (no averaging dilution with muted aux sends)
      and multiply by `masterGainMilli` only when routing via a submix (no double master). -/
def xa2ResolveBusGainMilli
    (hasExplicitSends : Bool) (sendCount maxSendGainMilli : Nat)
    (routesViaSubmix : Bool) (masterGainMilli : Nat) : Nat :=
  if !hasExplicitSends then
    masterGainMilli
  else if sendCount = 0 then
    0
  else if routesViaSubmix then
    (maxSendGainMilli * masterGainMilli) / 1000
  else
    maxSendGainMilli

theorem xa2BusGain_sinkless_is_zero (maxG mG : Nat) (sub : Bool) :
    xa2ResolveBusGainMilli true 0 maxG sub mG = 0 := rfl

theorem xa2BusGain_default_uses_master (sc maxG mG : Nat) (sub : Bool) :
    xa2ResolveBusGainMilli false sc maxG sub mG = mG := rfl

theorem xa2BusGain_direct_master_no_double (sc maxG mG : Nat) (hsc : sc > 0) :
    xa2ResolveBusGainMilli true sc maxG false mG = maxG := by
  unfold xa2ResolveBusGainMilli
  have hne : sc ≠ 0 := by omega
  simp [hne]

/-- AVRT thread-ordering-group deadline pacing without >1s drift or 64-bit overflow. -/
structure AvrtPacingFlat where
  waitMs : Nat
  nextTargetTicks : Nat
  completed : Bool
  deriving DecidableEq, Repr

def avrtComputePacing
    (nowTicks targetTicks periodTicks qpcFreq maxWaitMs : Nat) : AvrtPacingFlat :=
  let effPeriod := if periodTicks = 0 then 1 else periodTicks
  if qpcFreq = 0 ∨ targetTicks ≤ nowTicks then
    { waitMs := 0, nextTargetTicks := nowTicks + effPeriod, completed := true }
  else
    let remTicks := targetTicks - nowTicks
    let rawMs := (remTicks * 1000) / qpcFreq
    let fullMs := if rawMs = 0 then 1 else rawMs
    if fullMs ≤ maxWaitMs then
      { waitMs := fullMs, nextTargetTicks := targetTicks + effPeriod, completed := true }
    else
      { waitMs := maxWaitMs, nextTargetTicks := targetTicks, completed := false }

theorem avrtPacing_wait_bounded (now target per freq maxW : Nat) :
    (avrtComputePacing now target per freq maxW).waitMs ≤ maxW := by
  unfold avrtComputePacing
  by_cases h1 : freq = 0 ∨ target ≤ now
  · simp only [h1, ↓reduceIte]; exact Nat.zero_le _
  · simp only [h1, ↓reduceIte]
    by_cases h2 : (if (target - now) * 1000 / freq = 0 then 1 else (target - now) * 1000 / freq) ≤ maxW
    · simp only [h2, ↓reduceIte]
    · simp only [h2, ↓reduceIte]; exact Nat.le_refl _

theorem avrtPacing_no_premature_advance_on_chunk (now target per freq maxW : Nat)
    (hchunk : (avrtComputePacing now target per freq maxW).completed = false) :
    (avrtComputePacing now target per freq maxW).nextTargetTicks = target := by
  unfold avrtComputePacing at hchunk ⊢
  by_cases h1 : freq = 0 ∨ target ≤ now
  · simp only [h1, ↓reduceIte] at hchunk
    exact absurd hchunk (by decide)
  · simp only [h1, ↓reduceIte] at hchunk ⊢
    by_cases h2 : (if (target - now) * 1000 / freq = 0 then 1 else (target - now) * 1000 / freq) ≤ maxW
    · simp only [h2, ↓reduceIte] at hchunk
      exact absurd hchunk (by decide)
    · simp only [h2, ↓reduceIte]

/-! ## DirectSound Lazy Voice Leasing Victim Selection -/

/-- DirectSound lazy voice-stealing comparator:
    prefers eligible (leased, non-pending) candidates with lowest priority,
    tie-breaking non-looping before looping, then oldest monotonic play serial. -/
def dsShouldPreferVoiceVictim
    (candHasVoice candPending : Bool)
    (candPriority : Nat) (candLooping : Bool) (candSerial : Nat)
    (hasBest : Bool) (bestPriority : Nat) (bestLooping : Bool) (bestSerial : Nat) : Bool :=
  if !candHasVoice || candPending then
    false
  else if !hasBest then
    true
  else if candPriority < bestPriority then
    true
  else if candPriority > bestPriority then
    false
  else if !candLooping && bestLooping then
    true
  else if candLooping && !bestLooping then
    false
  else
    decide (candSerial < bestSerial)

theorem dsVictim_rejects_unleased
    (candPending : Bool) (candPriority : Nat) (candLooping : Bool) (candSerial : Nat)
    (hasBest : Bool) (bestPriority : Nat) (bestLooping : Bool) (bestSerial : Nat) :
    dsShouldPreferVoiceVictim false candPending candPriority candLooping candSerial
      hasBest bestPriority bestLooping bestSerial = false := by
  rfl

theorem dsVictim_rejects_pending
    (candHasVoice : Bool) (candPriority : Nat) (candLooping : Bool) (candSerial : Nat)
    (hasBest : Bool) (bestPriority : Nat) (bestLooping : Bool) (bestSerial : Nat) :
    dsShouldPreferVoiceVictim candHasVoice true candPriority candLooping candSerial
      hasBest bestPriority bestLooping bestSerial = false := by
  cases candHasVoice <;> rfl

theorem dsVictim_accepts_first_eligible
    (candPriority : Nat) (candLooping : Bool) (candSerial : Nat)
    (bestPriority : Nat) (bestLooping : Bool) (bestSerial : Nat) :
    dsShouldPreferVoiceVictim true false candPriority candLooping candSerial
      false bestPriority bestLooping bestSerial = true := by
  rfl

theorem dsVictim_prefers_lower_priority
    (candPriority : Nat) (candLooping : Bool) (candSerial : Nat)
    (bestPriority : Nat) (bestLooping : Bool) (bestSerial : Nat)
    (hlt : candPriority < bestPriority) :
    dsShouldPreferVoiceVictim true false candPriority candLooping candSerial
      true bestPriority bestLooping bestSerial = true := by
  unfold dsShouldPreferVoiceVictim
  simp [hlt]

theorem dsVictim_prefers_nonlooping_on_tie
    (prio candSerial bestSerial : Nat) :
    dsShouldPreferVoiceVictim true false prio false candSerial
      true prio true bestSerial = true := by
  unfold dsShouldPreferVoiceVictim
  simp

theorem dsVictim_prefers_older_serial_on_tie
    (prio candSerial bestSerial : Nat) (loop : Bool) (hlt : candSerial < bestSerial) :
    dsShouldPreferVoiceVictim true false prio loop candSerial
      true prio loop bestSerial = true := by
  unfold dsShouldPreferVoiceVictim
  cases loop <;> simp [hlt]

end DxcaCore.FrontendGuards
