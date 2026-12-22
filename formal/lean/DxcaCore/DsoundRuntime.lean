import DxcaCore.Generated.AbiConstants

/-!
# DirectSound 7/8 COM, Buffer, Capture, Session & Clock Guards (`DxcaCore.DsoundRuntime`)

Formal validation and transition guards for DirectSound struct sizing, buffer/play/lock
flags, QI resolution, 3D listener/buffer scalars, FX preconditions, refcount stepping,
capture buffer lifecycle, EAX 4.5 slot/speaker guards, session acquire/release, pool
transitions, and primary clock progression.
-/

namespace DxcaCore.DsoundRuntime

open DxcaCore.Generated.AbiConstants

/-- Exact-size validation for fixed-size DirectSound COM structs (`DSCAPS`, `DSBCAPS`,
    `DS3DLISTENER`, `DS3DBUFFER`, `DSEFFECTDESC`, `DSCCAPS`, `DSCBCAPS`). -/
def validateDsStructSize (actualSize expectedSize : Nat) : Bool :=
  actualSize == expectedSize

/-- Bounded write length for DirectSound out-structs: returns `expectedSize` iff
    `actualSize = expectedSize`, and `0` otherwise so uninitialized oversized `dwSize`
    values (e.g., Oblivion `BSAudioManager`) can never overrun caller stack memory. -/
def boundedDsStructWriteBytes (actualSize expectedSize : Nat) : Nat :=
  if actualSize = expectedSize then expectedSize else 0

/-- Versioned DirectSound struct size check (`DSBUFFERDESC1`/`DSBUFFERDESC`,
    `DSCBUFFERDESC1`/`DSCBUFFERDESC`). -/
def validateDsVersionedStructSize (actualSize legacySize currentSize : Nat) : Bool :=
  actualSize == legacySize || actualSize == currentSize

/-- DirectSound secondary buffer flag compatibility: DirectSound 8 rejects
    `DSBCAPS_CTRL3D (0x10) | DSBCAPS_CTRLPAN (0x40)` (`0x50 = 80`) together, whereas
    DirectSound 7 (`DirectSoundCreate` / `CLSID_DirectSound`, e.g., 3DMark2001SE
    `sndmfc.dll`) allows them together. -/
def validateDsSecondaryFlags (isDs8 : Bool) (dwFlags : Nat) : Bool :=
  if isDs8 then
    (dwFlags &&& DSBCAPS_CTRL3D_AND_PAN) != DSBCAPS_CTRL3D_AND_PAN
  else
    true

theorem boundedDsStructWriteBytes_le_expected (actual expected : Nat) :
    boundedDsStructWriteBytes actual expected ≤ expected := by
  unfold boundedDsStructWriteBytes
  split <;> omega

theorem boundedDsStructWriteBytes_rejects_oversize (actual expected : Nat)
    (h : actual > expected) :
    boundedDsStructWriteBytes actual expected = 0 := by
  unfold boundedDsStructWriteBytes
  have hne : actual ≠ expected := by omega
  simp [hne]

theorem boundedDsStructWriteBytes_rejects_undersize (actual expected : Nat)
    (h : actual < expected) :
    boundedDsStructWriteBytes actual expected = 0 := by
  unfold boundedDsStructWriteBytes
  have hne : actual ≠ expected := by omega
  simp [hne]

theorem boundedDsStructWriteBytes_exact_iff (actual expected : Nat) (hpos : expected > 0) :
    boundedDsStructWriteBytes actual expected = expected ↔
      validateDsStructSize actual expected = true := by
  unfold boundedDsStructWriteBytes validateDsStructSize
  by_cases h : actual = expected
  · simp [h]
  · simp [h]; omega

theorem validateDsVersionedStructSize_rejects_other (actual legacy current : Nat)
    (h1 : actual ≠ legacy) (h2 : actual ≠ current) :
    validateDsVersionedStructSize actual legacy current = false := by
  unfold validateDsVersionedStructSize
  simp [h1, h2]

theorem validateDsSecondaryFlags_ds7_allows_all (dwFlags : Nat) :
    validateDsSecondaryFlags false dwFlags = true := by
  rfl

theorem validateDsSecondaryFlags_ds8_rejects_ctrl3d_ctrlpan (dwFlags : Nat)
    (h : (dwFlags &&& 80) = 80) :
    validateDsSecondaryFlags true dwFlags = false := by
  unfold validateDsSecondaryFlags
  simp [h]

/-- DirectSound `CreateSoundBuffer` flag & buffer-size validation (DS7 & DS8):
    returns `0 = DS_OK`, `1 = DSERR_INVALIDPARAM`, `2 = DSERR_BUFFERTOOSMALL`.
    Enforces primary illegal-flag mask (`0x7C322`: `STATIC|CTRLFREQUENCY|CTRLPOSITIONNOTIFY|CTRLFX|STICKYFOCUS|GLOBALFOCUS|GETCURRENTPOSITION2|MUTE3DATMAXDISTANCE|LOCDEFER`,
    allowing `CTRL3D|CTRLPAN|CTRLVOLUME|LOCHARDWARE|LOCSOFTWARE`), secondary
    `LOCHARDWARE|LOCSOFTWARE` and `LOCDEFER` exclusions, DS8 `CTRL3D|CTRLPAN`,
    `MUTE3DATMAXDISTANCE -> CTRL3D`, DS8-only `CTRLFX` (`0x200`, no `STATIC`/`LOCHARDWARE`,
    min 150 ms `DSBSIZE_FX_MIN`), and `[DSBSIZE_MIN=4, DSBSIZE_MAX=0x10000000]`
    block-aligned size. -/
def validateDsBufferDescFlags
    (isDs8 isPrimary : Bool) (dwFlags bufBytes blockAlign avgBytesPerSec : Nat) : Nat :=
  if isPrimary then
    if (dwFlags &&& DSBCAPS_PRIMARY_ILLEGAL) != 0 then 1 else 0
  else if (dwFlags &&& DSBCAPS_LOC_BOTH) == DSBCAPS_LOC_BOTH then
    1
  else if ((dwFlags &&& DSBCAPS_LOCDEFER) != 0) && ((dwFlags &&& DSBCAPS_LOC_BOTH) != 0) then
    1
  else if isDs8 && ((dwFlags &&& DSBCAPS_CTRL3D_AND_PAN) == DSBCAPS_CTRL3D_AND_PAN) then
    1
  else if ((dwFlags &&& DSBCAPS_MUTE3DATMAXDISTANCE) != 0) && ((dwFlags &&& DSBCAPS_CTRL3D) == 0) then
    1
  else if ((dwFlags &&& DSBCAPS_CTRLFX) != 0) && (!isDs8 || ((dwFlags &&& DSBCAPS_STATIC_OR_LOCHARDWARE) != 0)) then
    1
  else if blockAlign == 0 ∨ bufBytes < DSBSIZE_MIN ∨ bufBytes > DSBSIZE_MAX ∨ (bufBytes % blockAlign != 0) then
    1
  else if ((dwFlags &&& DSBCAPS_CTRLFX) != 0) && (bufBytes * 1000 < avgBytesPerSec * DSBSIZE_FX_MIN_MS) then
    2
  else
    0

theorem validateDsBufferDescFlags_primary_rejects_ctrlfx (isDs8 : Bool) (b ba bps : Nat) :
    validateDsBufferDescFlags isDs8 true (DSBCAPS_PRIMARYBUFFER + DSBCAPS_CTRLFX) b ba bps = 1 := by
  unfold validateDsBufferDescFlags; simp

theorem validateDsBufferDescFlags_ds7_rejects_ctrlfx (b ba bps : Nat) :
    validateDsBufferDescFlags false false DSBCAPS_CTRLFX b ba bps = 1 := by
  unfold validateDsBufferDescFlags; simp

theorem validateDsBufferDescFlags_ctrlfx_too_small :
    validateDsBufferDescFlags true false DSBCAPS_CTRLFX 4096 4 192000 = 2 := by
  decide

/-- Capability-gated `IDirectSoundBuffer::QueryInterface` permission check:
    `riidKind`: `0=IUnknown/DSB, 1=DSB8, 2=DS3DListener, 3=DS3DBuffer, 4=DSNotify, 5=IKsPropertySet`. -/
def resolveDsBufferQi (isDs8 isPrimary : Bool) (dwFlags riidKind : Nat) : Bool :=
  if riidKind == 0 then true
  else if riidKind == 1 then isDs8 && !isPrimary
  else if riidKind == 2 then isPrimary && ((dwFlags &&& DSBCAPS_CTRL3D) != 0)
  else if riidKind == 3 then !isPrimary && ((dwFlags &&& DSBCAPS_CTRL3D) != 0)
  else if riidKind == 4 then !isPrimary && ((dwFlags &&& DSBCAPS_CTRLPOSITIONNOTIFY) != 0)
  else if riidKind == 5 then true
  else false

theorem resolveDsBufferQi_ds7_rejects_dsb8 (isPrimary : Bool) (dwFlags : Nat) :
    resolveDsBufferQi false isPrimary dwFlags 1 = false := by
  unfold resolveDsBufferQi; simp

theorem resolveDsBufferQi_listener_requires_primary_ctrl3d (isDs8 : Bool) :
    resolveDsBufferQi isDs8 true 0x1 2 = false ∧
    resolveDsBufferQi isDs8 true 0x11 2 = true ∧
    resolveDsBufferQi isDs8 false 0x10 2 = false := by
  cases isDs8 <;> decide

/-- DirectSound `IDirectSoundBuffer::Play` argument & flag validation. -/
def validateDsPlayFlags
    (isPrimary : Bool) (bufFlags dwReserved1 dwReserved2 dwFlags : Nat) : Bool :=
  if dwReserved1 != 0 then false
  else if (dwReserved2 != 0) && ((bufFlags &&& DSBCAPS_LOCDEFER) == 0) then false
  else if dwFlags > DSBPLAY_ALL_VALID then false
  else if isPrimary then
    (dwFlags &&& DSBPLAY_LOOPING) != 0
  else if (dwFlags &&& DSBPLAY_LOC_BOTH) == DSBPLAY_LOC_BOTH then
    false
  else if ((dwFlags &&& DSBPLAY_TERMINATEBY_MASK) != 0) && ((bufFlags &&& DSBCAPS_LOCDEFER) == 0) then
    false
  else
    true

theorem validateDsPlayFlags_primary_requires_looping (bf : Nat) :
    validateDsPlayFlags true bf 0 0 0 = false ∧
    validateDsPlayFlags true bf 0 0 1 = true := by
  unfold validateDsPlayFlags; simp

theorem validateDsPlayFlags_rejects_hw_sw_conflict (bf : Nat) :
    validateDsPlayFlags false bf 0 0 0x6 = false := by
  unfold validateDsPlayFlags; simp

/-- Result plan for `IDirectSoundBuffer::GetFormat` / `IDirectSoundCaptureBuffer::GetFormat`. -/
structure DsGetFormatPlanFlat where
  ok : Bool
  copyBytes : Nat
  writtenBytes : Nat
  deriving DecidableEq, Repr

def planDsGetFormat
    (isExtensible hasOutPtr : Bool) (allocBytes : Nat) (hasWrittenPtr : Bool) :
    DsGetFormatPlanFlat :=
  let need := if isExtensible then 40 else 18
  if !hasOutPtr then
    { ok := hasWrittenPtr, copyBytes := 0, writtenBytes := need }
  else if isExtensible && (allocBytes < 40) then
    { ok := false, copyBytes := 0, writtenBytes := 0 }
  else if allocBytes < 16 then
    { ok := false, copyBytes := 0, writtenBytes := 0 }
  else
    let cpy := min allocBytes need
    { ok := true, copyBytes := cpy, writtenBytes := cpy }

theorem planDsGetFormat_no_extensible_truncation (alloc : Nat) (hw : Bool) (hlt : alloc < 40) :
    (planDsGetFormat true true alloc hw).ok = false := by
  unfold planDsGetFormat
  have h1 : decide (alloc < 40) = true := decide_eq_true hlt
  simp [h1]

theorem planDsGetFormat_copy_le_alloc (isExt hasOut : Bool) (alloc : Nat) (hw : Bool) :
    (planDsGetFormat isExt hasOut alloc hw).copyBytes ≤ alloc := by
  unfold planDsGetFormat
  cases isExt <;> cases hasOut <;>
    simp only [Bool.not_false, Bool.not_true, Bool.false_and, Bool.true_and,
               Bool.false_eq_true, ↓reduceIte]
  · omega
  · split <;> dsimp <;> omega
  · omega
  · split
    · dsimp; omega
    · split <;> dsimp <;> omega

/-- Validates `dwApply` for DirectSound 3D (`DS3D_IMMEDIATE=0`, `DS3D_DEFERRED=1`). -/
def validateDs3dApply (dwApply : Nat) : Bool :=
  if dwApply ≤ DS3D_DEFERRED then true else false

theorem validateDs3dApply_rejects_gt1 (a : Nat) (h : a > 1) :
    validateDs3dApply a = false := by
  unfold validateDs3dApply
  have hle : ¬ (a ≤ 1) := by omega
  simp [hle]

/-- Validates scalar parameters of `DS3DBUFFER` (`inCone ≤ outCone ≤ 360`, `dwMode ≤ 2`,
    `0 < minDist ≤ maxDist`, `coneVol ∈ [-10000, 0]`). -/
def validateDs3dBufferScalars
    (inConeDeg outConeDeg dwMode : Nat) (minDistMicro maxDistMicro coneVolMb : Int) : Bool :=
  if inConeDeg ≤ outConeDeg ∧ outConeDeg ≤ 360 ∧ dwMode ≤ DS3DMODE_DISABLE ∧
     minDistMicro > 0 ∧ minDistMicro ≤ maxDistMicro ∧
     -10000 ≤ coneVolMb ∧ coneVolMb ≤ 0 then
    true
  else
    false

theorem validateDs3dBufferScalars_rejects_inverted_cones
    (i o m : Nat) (mn mx cv : Int) (h : o < i) :
    validateDs3dBufferScalars i o m mn mx cv = false := by
  unfold validateDs3dBufferScalars
  have hn : ¬ (i ≤ o ∧ o ≤ 360 ∧ m ≤ 2 ∧ mn > 0 ∧ mn ≤ mx ∧ -10000 ≤ cv ∧ cv ≤ 0) := by omega
  simp [hn]

theorem validateDs3dBufferScalars_rejects_min_gt_max
    (i o m : Nat) (mn mx cv : Int) (h : mx < mn) :
    validateDs3dBufferScalars i o m mn mx cv = false := by
  unfold validateDs3dBufferScalars
  have hn : ¬ (i ≤ o ∧ o ≤ 360 ∧ m ≤ 2 ∧ mn > 0 ∧ mn ≤ mx ∧ -10000 ≤ cv ∧ cv ≤ 0) := by omega
  simp [hn]

/-- Validates scalar parameters of `DS3DLISTENER` (`distFactor > 0`, `doppler/rolloff ∈ [0, 10.0]`). -/
def validateDs3dListenerScalars (distFactorMicro dopplerMilli rolloffMilli : Int) : Bool :=
  if distFactorMicro > 0 ∧ 0 ≤ dopplerMilli ∧ dopplerMilli ≤ 10000 ∧
     0 ≤ rolloffMilli ∧ rolloffMilli ≤ 10000 then
    true
  else
    false

theorem validateDs3dListenerScalars_rejects_nonpositive_dist (d dp ro : Int) (h : d ≤ 0) :
    validateDs3dListenerScalars d dp ro = false := by
  unfold validateDs3dListenerScalars
  have hn : ¬ (d > 0 ∧ 0 ≤ dp ∧ dp ≤ 10000 ∧ 0 ≤ ro ∧ ro ≤ 10000) := by omega
  simp [hn]

/-- Validates `IDirectSoundBuffer8::SetFX` preconditions:
    `0=DS_OK`, `1=DSERR_CONTROLUNAVAIL`, `2=DSERR_INVALIDCALL`, `3=DSERR_INVALIDPARAM`. -/
def validateSetFxPreconditions
    (isPrimary hasCtrlFx isPlaying hasLocks : Bool)
    (effectsCount : Nat) (hasDescPtr hasResultPtr : Bool) : Nat :=
  if isPrimary || !hasCtrlFx then 1
  else if isPlaying || hasLocks then 2
  else if (effectsCount == 0) && (hasDescPtr || hasResultPtr) then 3
  else if (effectsCount != 0) && !hasDescPtr then 3
  else 0

theorem validateSetFxPreconditions_rejects_no_ctrlfx
    (pl lk hd hr : Bool) (c : Nat) :
    validateSetFxPreconditions false false pl lk c hd hr = 1 := by
  unfold validateSetFxPreconditions; rfl

theorem validateSetFxPreconditions_zero_requires_null (pl lk : Bool) :
    validateSetFxPreconditions false true false false 0 true false = 3 ∧
    validateSetFxPreconditions false true false false 0 false true = 3 ∧
    validateSetFxPreconditions false true false false 0 false false = 0 ∧
    (pl = true → validateSetFxPreconditions false true pl lk 0 false false = 2) := by
  refine ⟨by decide, by decide, by decide, ?_⟩
  intro h; subst h; unfold validateSetFxPreconditions; rfl

/-- Classifies a `DSEFFECTDESC` entry for `SetFX`:
    `0=DSFXR_LOCSOFTWARE` (valid), `1=DSFXR_FAILED` (invalid size/flags/reserved/HW-only),
    `2=DSFXR_UNKNOWN` (unknown CLSID). -/
def classifyDsEffectDesc
    (dwSize expectedSize dwFlags dwReserved1 dwReserved2 : Nat) (knownDmo : Bool) : Nat :=
  if dwSize != expectedSize || dwReserved1 != 0 || dwReserved2 != 0 then 1
  else if dwFlags > (DSFX_LOCHARDWARE + DSFX_LOCSOFTWARE) ||
          dwFlags == (DSFX_LOCHARDWARE + DSFX_LOCSOFTWARE) ||
          dwFlags == DSFX_LOCHARDWARE then 1
  else if !knownDmo then 2
  else 0

theorem classifyDsEffectDesc_rejects_bad_size (sz exp fl r1 r2 : Nat) (k : Bool) (h : sz ≠ exp) :
    classifyDsEffectDesc sz exp fl r1 r2 k = 1 := by
  unfold classifyDsEffectDesc
  have hne : (sz != exp) = true := by
    cases hc : (sz == exp)
    · simp [bne, hc]
    · exfalso; exact h (beq_iff_eq.mp hc)
  simp [hne]

theorem classifyDsEffectDesc_rejects_hw_only (sz : Nat) (k : Bool) :
    classifyDsEffectDesc sz sz 1 0 0 k = 1 := by
  unfold classifyDsEffectDesc; simp

/-- Validates `IDirectSoundBuffer8::AcquireResources`:
    `0=DS_OK`, `1=DSERR_CONTROLUNAVAIL`, `2=DSERR_INVALIDCALL`, `3=DSERR_INVALIDPARAM`. -/
def validateAcquireResources
    (isPrimary hasCtrlFx hasLocDefer : Bool)
    (dwFlags effectsCount chainLen : Nat) (hasResultPtr : Bool) : Nat :=
  if isPrimary || (!hasLocDefer && !hasCtrlFx) then 2
  else if dwFlags > DSBPLAY_ALL_VALID || ((dwFlags &&& DSBPLAY_LOC_BOTH) == DSBPLAY_LOC_BOTH) then 3
  else if (effectsCount != 0) && !hasCtrlFx then 1
  else if (effectsCount != 0) && (!hasResultPtr || effectsCount != chainLen) then 3
  else 0

theorem validateAcquireResources_rejects_primary (cf ld hr : Bool) (fl ec cl : Nat) :
    validateAcquireResources true cf ld fl ec cl hr = 2 := rfl

theorem validateAcquireResources_exact_count (ld : Bool) :
    validateAcquireResources false true ld 0x4 2 4 true = 3 ∧
    validateAcquireResources false true ld 0x4 4 4 true = 0 := by
  cases ld <;> decide

/-- Validates `IDirectSoundCapture::CreateCaptureBuffer` parameters:
    `0=DS_OK`, `1=DSERR_INVALIDPARAM`. -/
def validateDsCaptureCreate
    (dwFlags bufBytes blockAlign fxCount : Nat) (hasFxPtr : Bool) : Nat :=
  if blockAlign == 0 ∨ bufBytes < DSBSIZE_MIN ∨ bufBytes > DSBSIZE_MAX ∨ (bufBytes % blockAlign != 0) then
    1
  else if (fxCount != 0) && (((dwFlags &&& DSCBCAPS_CTRLFX) == 0) || !hasFxPtr) then
    1
  else
    0

theorem validateDsCaptureCreate_fx_requires_flag (buf ba : Nat) (h : fxCount > 0) :
    validateDsCaptureCreate 0 buf ba fxCount true = 1 := by
  unfold validateDsCaptureCreate
  split
  · rfl
  · have hne : (fxCount != 0) = true := by
      cases hc : (fxCount == 0)
      · simp [bne, hc]
      · exfalso; have := beq_iff_eq.mp hc; omega
    simp [hne]

/-- Result of atomic COM `tryAddRef` without resurrection when `totalRef = 0`. -/
structure DsTryAddRefFlat where
  ok : Bool
  nextIfaceRef : Nat
  nextTotalRef : Nat
  deriving DecidableEq, Repr

def stepDsoundTryAddRef (ifaceRef totalRef : Nat) (bumpIface : Bool) : DsTryAddRefFlat :=
  if totalRef == 0 then
    { ok := false, nextIfaceRef := ifaceRef, nextTotalRef := 0 }
  else
    { ok := true, nextIfaceRef := if bumpIface then ifaceRef + 1 else ifaceRef,
      nextTotalRef := totalRef + 1 }

theorem stepDsoundTryAddRef_no_resurrection (i : Nat) (b : Bool) :
    (stepDsoundTryAddRef i 0 b).ok = false ∧ (stepDsoundTryAddRef i 0 b).nextTotalRef = 0 := by
  unfold stepDsoundTryAddRef; simp

/-- Result of internal `releaseInternal()` on a DirectSound buffer. -/
structure DsInternalReleaseFlat where
  nextTotalRef : Nat
  shouldDestroy : Bool
  deriving DecidableEq, Repr

def stepDsoundInternalRelease (totalRef : Nat) : DsInternalReleaseFlat :=
  if totalRef == 0 then
    { nextTotalRef := 0, shouldDestroy := false }
  else
    { nextTotalRef := totalRef - 1, shouldDestroy := totalRef == 1 }

theorem stepDsoundInternalRelease_destroys_iff_one :
    (stepDsoundInternalRelease 1).shouldDestroy = true ∧
    (stepDsoundInternalRelease 0).shouldDestroy = false ∧
    (stepDsoundInternalRelease 2).shouldDestroy = false := by
  decide

/-- Bounds predicate for fixed-range DirectSound slot allocators (voices, buffers, FX slots). -/
def validateDsSlotId (slot base count : Nat) : Bool :=
  if base ≤ slot ∧ slot < base + count then true else false

theorem validateDsSlotId_rejects_zero_when_base_pos (base count : Nat) (h : base > 0) :
    validateDsSlotId 0 base count = false := by
  unfold validateDsSlotId
  have hle : ¬ (base ≤ 0) := by omega
  simp [hle]

/-- DirectSound device `QueryInterface` (`0=IUnknown/IDirectSound`, `1=IDirectSound8`). -/
def resolveDsDeviceQi (isDs8 : Bool) (riidKind : Nat) : Bool :=
  if riidKind == 0 then true
  else if riidKind == 1 then isDs8
  else false

theorem resolveDsDeviceQi_ds7_rejects_ds8 :
    resolveDsDeviceQi false 1 = false ∧ resolveDsDeviceQi true 1 = true := by
  decide

/-- DirectSound `Initialize` guard (`0=DS_OK`, `1=ALREADYINITIALIZED`, `2=NODRIVER`). -/
def validateDsInit (initialized guidAllowed : Bool) : Nat :=
  if initialized then 1
  else if !guidAllowed then 2
  else 0

theorem validateDsInit_already_first (g : Bool) :
    validateDsInit true g = 1 := rfl

/-- `GetDeviceID` alias classification (`0=unknown->NODRIVER`, `1=defaultPlayback`, `2=defaultCapture`, `3=identity`). -/
def resolveDsGetDeviceId (srcKind : Nat) : Nat :=
  if srcKind == 1 || srcKind == 2 then 1
  else if srcKind == 3 || srcKind == 4 then 2
  else if srcKind == 5 then 3
  else 0

theorem resolveDsGetDeviceId_aliases :
    resolveDsGetDeviceId 1 = 1 ∧ resolveDsGetDeviceId 2 = 1 ∧
    resolveDsGetDeviceId 3 = 2 ∧ resolveDsGetDeviceId 4 = 2 ∧
    resolveDsGetDeviceId 5 = 3 ∧ resolveDsGetDeviceId 0 = 0 := by
  decide

/-- Precondition check for `DSSCL_PRIORITY`-gated operations (`Compact`, primary `SetFormat`):
    `0=DS_OK`, `1=DSERR_UNINITIALIZED`, `2=DSERR_PRIOLEVELNEEDED`. -/
def validateDsPriorityOp (initialized coopSet : Bool) (coopLevel : Nat) : Nat :=
  if !initialized then 1
  else if !coopSet || coopLevel < DSSCL_PRIORITY then 2
  else 0

theorem validateDsPriorityOp_requires_priority :
    validateDsPriorityOp true true 1 = 2 ∧ validateDsPriorityOp true true 2 = 0 := by
  decide

/-- Validates `IDirectSound::SetSpeakerConfig` (`cfg ∈ [0..9]`, `geom = 0 ∨ geom ∈ [5..180]`). -/
def validateDsSpeakerConfig (dwSpeakerConfig : Nat) : Bool :=
  let cfg := dwSpeakerConfig &&& 0xFFFF
  let geom := (dwSpeakerConfig >>> 16) &&& 0xFFFF
  if cfg ≤ DSSPEAKER_5POINT1_SURROUND ∧
     (geom == 0 ∨ (DSSPEAKER_GEOMETRY_MIN ≤ geom ∧ geom ≤ DSSPEAKER_GEOMETRY_MAX)) then true else false

theorem validateDsSpeakerConfig_standard_layouts :
    validateDsSpeakerConfig 0x00140004 = true ∧
    validateDsSpeakerConfig 4 = true ∧
    validateDsSpeakerConfig 0x000000FF = false := by
  decide

/-- Validates `IDirectSound::DuplicateSoundBuffer`:
    `0=DS_OK`, `1=DSERR_UNINITIALIZED`, `2=DSERR_INVALIDPARAM`, `3=DSERR_INVALIDCALL`. -/
def validateDsDuplicateBuffer
    (initialized foundInDevice isPrimary hasSlab : Bool) (flags : Nat) : Nat :=
  if !initialized then 1
  else if !foundInDevice || isPrimary || !hasSlab then 2
  else if (flags &&& DSBCAPS_CTRLFX) != 0 then 3
  else 0

theorem validateDsDuplicateBuffer_rejects_ctrlfx_and_primary :
    validateDsDuplicateBuffer true true true true 0 = 2 ∧
    validateDsDuplicateBuffer true true false true DSBCAPS_CTRLFX = 3 ∧
    validateDsDuplicateBuffer true true false true DSBCAPS_CTRLVOLUME = 0 := by
  decide

/-- Validates `IDirectSoundBuffer::SetVolume`: `0=DS_OK`, `1=CONTROLUNAVAIL`, `2=INVALIDPARAM`. -/
def validateDsVolume (hasCtrlVol : Bool) (volMb : Int) : Nat :=
  if !hasCtrlVol then 1
  else if volMb < -10000 ∨ volMb > 0 then 2
  else 0

theorem validateDsVolume_bounds :
    validateDsVolume false 0 = 1 ∧
    validateDsVolume true (-10000) = 0 ∧
    validateDsVolume true 0 = 0 ∧
    validateDsVolume true 1 = 2 ∧
    validateDsVolume true (-10001) = 2 := by
  decide

/-- Validates `IDirectSoundBuffer::SetPan`: `0=DS_OK`, `1=CONTROLUNAVAIL`, `2=INVALIDPARAM`. -/
def validateDsPan (hasCtrlPan : Bool) (panMb : Int) : Nat :=
  if !hasCtrlPan then 1
  else if panMb < -10000 ∨ panMb > 10000 then 2
  else 0

theorem validateDsPan_bounds :
    validateDsPan false 0 = 1 ∧
    validateDsPan true (-10000) = 0 ∧
    validateDsPan true 10000 = 0 ∧
    validateDsPan true 10001 = 2 := by
  decide

/-- Result of `IDirectSoundBuffer::SetFrequency` (`0=DS_OK`, `1=CONTROLUNAVAIL`, `2=INVALIDPARAM`). -/
structure DsFreqResultFlat where
  status : Nat
  nextFreq : Nat
  deriving DecidableEq, Repr

def resolveDsFrequency
    (isPrimary hasSlab hasCtrlFreq : Bool) (reqFreq origFreq : Nat) : DsFreqResultFlat :=
  if isPrimary || !hasSlab || !hasCtrlFreq then
    { status := 1, nextFreq := 0 }
  else if reqFreq == 0 then
    { status := 0, nextFreq := origFreq }
  else if reqFreq < DSBFREQUENCY_MIN || reqFreq > DSBFREQUENCY_MAX_DX8 then
    { status := 2, nextFreq := 0 }
  else
    { status := 0, nextFreq := reqFreq }

theorem resolveDsFrequency_zero_restores_orig :
    resolveDsFrequency false true true 0 44100 = ⟨0, 44100⟩ ∧
    (resolveDsFrequency false true true 99 44100).status = 2 ∧
    (resolveDsFrequency true true true 44100 44100).status = 1 := by
  decide

/-- Computes fallback write cursor ahead of play cursor when shared cursor epoch is stale. -/
def computeFallbackWriteLead (playPos byteSize bytesPerFrame : Nat) (playing : Bool) : Nat :=
  if byteSize == 0 then 0
  else if !playing || bytesPerFrame == 0 || byteSize ≤ bytesPerFrame then playPos % byteSize
  else
    let lead := min (byteSize - bytesPerFrame) (bytesPerFrame * 256)
    (playPos + lead) % byteSize

theorem computeFallbackWriteLead_in_bounds
    (playPos byteSize bytesPerFrame : Nat) (playing : Bool) (h : byteSize > 0) :
    computeFallbackWriteLead playPos byteSize bytesPerFrame playing < byteSize := by
  unfold computeFallbackWriteLead
  have hne : (byteSize == 0) = false := beq_false_of_ne (by omega)
  simp only [hne, Bool.false_eq_true, ↓reduceIte]
  split
  · exact Nat.mod_lt _ h
  · exact Nat.mod_lt _ h

/-- Composes `DSBSTATUS_PLAYING (1)` and `DSBSTATUS_LOOPING (4)` bits. -/
def composeDsStatusFlags (isPrimary curPlaying looping : Bool) : Nat :=
  if !curPlaying then 0
  else if isPrimary || looping then DSBSTATUS_PLAYING_LOOPING
  else DSBSTATUS_PLAYING

theorem composeDsStatusFlags_primary_always_loops :
    composeDsStatusFlags true true false = 5 ∧
    composeDsStatusFlags false true false = 1 ∧
    composeDsStatusFlags false false true = 0 := by
  decide

/-- Validates `IDirectSoundBuffer::Lock` arguments (`0=OK`, `1=INVALIDCALL`, `2=INVALIDPARAM`). -/
def validateDsLockArgs
    (isPrimary hasSlab : Bool) (dwFlags : Nat) (hasP1 hasB1 hasP2 hasB2 : Bool) : Nat :=
  if isPrimary || !hasSlab then 1
  else if !hasP1 || !hasB1 || ((dwFlags &&& DSBLOCK_VALID_MASK) != dwFlags) || (hasP2 && !hasB2) then 2
  else 0

theorem validateDsLockArgs_rejects_primary_and_bad_flags :
    validateDsLockArgs true true 0 true true false false = 1 ∧
    validateDsLockArgs false true 4 true true false false = 2 ∧
    validateDsLockArgs false true 3 true true true true = 0 := by
  decide

/-- Validates an active lock token match during `IDirectSoundBuffer::Unlock` / capture `Unlock`. -/
def validateDsUnlockMatch
    (p1Match : Bool) (cb1 len1 : Nat) (p2Null : Bool) (cb2 : Nat)
    (p2Match : Bool) (len2 : Nat) : Bool :=
  if p1Match && (cb1 ≤ len1) && ((p2Null && cb2 == 0) || (p2Match && cb2 ≤ len2)) then
    true
  else
    false

theorem validateDsUnlockMatch_rejects_overrun :
    validateDsUnlockMatch true 101 100 true 0 false 0 = false ∧
    validateDsUnlockMatch true 100 100 true 0 false 0 = true := by
  decide

/-- Plans Unix PCM upload mode on `Unlock` (`0=none`, `1=patch`, `2=full`). -/
def planSlabUpload (uploadedOnce : Bool) (dstOff bytes byteSize maxInline : Nat) : Nat :=
  if bytes == 0 || byteSize == 0 then 0
  else if !uploadedOnce || (dstOff == 0 && bytes == byteSize) || bytes > maxInline then 2
  else 1

theorem planSlabUpload_first_always_full :
    planSlabUpload false 0 64 4096 65536 = 2 ∧
    planSlabUpload true 64 64 4096 65536 = 1 := by
  decide

/-- Result of `IDirectSoundBuffer::SetCurrentPosition` (`0=OK`, `1=INVALIDCALL`, `2=INVALIDPARAM`). -/
structure DsSeekPlanFlat where
  status : Nat
  frameOffset : Nat
  deriving DecidableEq, Repr

def validateDsSeekPos
    (isPrimary hasSlab : Bool) (newPos byteSize bytesPerFrame : Nat) : DsSeekPlanFlat :=
  if isPrimary || !hasSlab then { status := 1, frameOffset := 0 }
  else if newPos ≥ byteSize then { status := 2, frameOffset := 0 }
  else { status := 0, frameOffset := if bytesPerFrame > 0 then newPos / bytesPerFrame else 0 }

theorem validateDsSeekPos_rejects_oob :
    validateDsSeekPos false true 4096 4096 4 = ⟨2, 0⟩ ∧
    validateDsSeekPos false true 400 4096 4 = ⟨0, 100⟩ := by
  decide

/-- Per-element validation step for `IDirectSoundNotify::SetNotificationPositions`
    (non-null event, in-bounds or `DSBPN_OFFSETSTOP`, strictly increasing offsets). -/
def validateDsNotifyOffsetStep
    (idx : Nat) (hasEvent : Bool) (off prevOff byteSize : Nat) : Bool :=
  let stopOff := DSBPN_OFFSETSTOP
  if !hasEvent then false
  else if (off != stopOff) && (off ≥ byteSize) then false
  else if (idx > 0) && (off ≤ prevOff) then false
  else true

theorem validateDsNotifyOffsetStep_monotonic :
    validateDsNotifyOffsetStep 1 true 100 100 4096 = false ∧
    validateDsNotifyOffsetStep 1 true 0xFFFFFFFF 100 4096 = true := by
  decide

/-- Validates `IDirectSoundCaptureBuffer::Start` flags (`0` or `DSCBSTART_LOOPING=1`). -/
def validateDsCaptureStart (dwFlags : Nat) : Bool :=
  if (dwFlags &&& DSCBSTART_LOOPING) == dwFlags then true else false

/-- Validates `IDirectSoundCaptureBuffer8::GetFXStatus` arguments. -/
def validateDsCaptureFxStatus (effectsCount chainLen : Nat) (hasOutPtr : Bool) : Bool :=
  if hasOutPtr && effectsCount > 0 && effectsCount ≤ chainLen then true else false

/-- Validates `IDirectSoundCaptureBuffer::QueryInterface` (`0=IUnknown/DSCB`, `1=DSCB8`, `2=DSNotify`). -/
def resolveDsCaptureBufferQi (isDs8 : Bool) (riidKind : Nat) : Bool :=
  if riidKind == 0 || riidKind == 2 then true
  else if riidKind == 1 then isDs8
  else false

/-- Plan for `DxcaCaptureBuffer::pumpRingLocked` overrun drop & block-aligned read length. -/
structure CaptureConsumePlanFlat where
  valid : Bool
  alignedReadOff : Nat
  toReadBytes : Nat
  deriving DecidableEq, Repr

def stepCaptureRingConsume (writeOff readOff ringCap bpf : Nat) : CaptureConsumePlanFlat :=
  if ringCap == 0 || bpf == 0 || writeOff ≤ readOff then
    { valid := false, alignedReadOff := readOff, toReadBytes := 0 }
  else
    let r1 :=
      if writeOff - readOff > ringCap then
        let drop := (writeOff - readOff) - ringCap
        let alignedDrop := ((drop + bpf - 1) / bpf) * bpf
        if readOff + alignedDrop ≤ writeOff then readOff + alignedDrop else writeOff
      else
        readOff
    let avail := writeOff - r1
    let toRead := (avail / bpf) * bpf
    if toRead == 0 then
      { valid := false, alignedReadOff := r1, toReadBytes := 0 }
    else
      { valid := true, alignedReadOff := r1, toReadBytes := toRead }

theorem stepCaptureRingConsume_safe (w r cap bpf : Nat)
    (hv : (stepCaptureRingConsume w r cap bpf).valid = true) :
    let p := stepCaptureRingConsume w r cap bpf
    p.alignedReadOff + p.toReadBytes ≤ w ∧ p.toReadBytes % bpf = 0 := by
  unfold stepCaptureRingConsume at hv ⊢
  by_cases h1 : (cap == 0 || bpf == 0 || decide (w ≤ r)) = true
  · simp [h1] at hv
  · simp only [h1, Bool.false_eq_true, ↓reduceIte] at hv ⊢
    have hr1 : (if w - r > cap then
        if r + (w - r - cap + bpf - 1) / bpf * bpf ≤ w
        then r + (w - r - cap + bpf - 1) / bpf * bpf else w
      else r) ≤ w := by
      split
      · split <;> omega
      · simp only [Bool.or_eq_true, beq_iff_eq, decide_eq_true_eq, not_or] at h1
        omega
    generalize (if w - r > cap then
        if r + (w - r - cap + bpf - 1) / bpf * bpf ≤ w
        then r + (w - r - cap + bpf - 1) / bpf * bpf else w
      else r) = r1 at hv hr1 ⊢
    by_cases h2 : ((w - r1) / bpf * bpf == 0) = true
    · simp [h2] at hv
    · simp only [h2, Bool.false_eq_true, ↓reduceIte]
      have hMulLe : (w - r1) / bpf * bpf ≤ w - r1 := Nat.div_mul_le_self _ _
      exact ⟨by omega, Nat.mul_mod_left _ _⟩

/-- Validates `DxcaDirectSoundPrivate::Get` buffer length for a resolved property kind. -/
def validateDsPrivatePropSize (kind cbPropData minBytes : Nat) : Bool :=
  if kind > 0 && cbPropData ≥ minBytes then true else false

/-! ## DirectSound 8 + DMO Batch 4 Residual Formalization -/

/-- Validates `IDirectSoundCaptureBuffer::Lock` arguments (`DSCBLOCK_ENTIREBUFFER = 1`). -/
def validateDsCaptureLockArgs
    (dwFlags : Nat) (hasP1 hasB1 hasP2 hasB2 : Bool) : Bool :=
  if !hasP1 || !hasB1 || ((dwFlags &&& DSCBLOCK_ENTIREBUFFER) != dwFlags) || (hasP2 && !hasB2) then
    false
  else
    true

theorem validateDsCaptureLockArgs_rejects_bad_flags :
    validateDsCaptureLockArgs 2 true true false false = false ∧
    validateDsCaptureLockArgs 1 true true true false = false ∧
    validateDsCaptureLockArgs 1 true true true true = true := by
  decide

/-- Composes `DSCBSTATUS_CAPTURING (1)` and `DSCBSTATUS_LOOPING (2)` flags. -/
def composeDsCaptureStatusFlags (capturing looping : Bool) : Nat :=
  if !capturing then 0
  else if looping then DSCBSTATUS_CAPTURING_LOOPING
  else DSCBSTATUS_CAPTURING

theorem composeDsCaptureStatusFlags_bits :
    composeDsCaptureStatusFlags false true = 0 ∧
    composeDsCaptureStatusFlags true false = 1 ∧
    composeDsCaptureStatusFlags true true = 3 := by
  decide

/-- Validates `DSCFXAec::dwMode` (`0=PASS_THROUGH`, `1=HALF_DUPLEX`, `2=FULL_DUPLEX`). -/
def validateDsCaptureFxAecMode (dwMode : Nat) : Bool :=
  if dwMode ≤ 2 then true else false

/-- Maps `DSCFXAec::fEnable` to `IDirectSoundCaptureFXAec::GetStatus` status bits. -/
def resolveDsCaptureFxAecStatus (enabled : Bool) : Nat :=
  if enabled then 1 else 0

theorem validateDsCaptureFxAecMode_range :
    validateDsCaptureFxAecMode 0 = true ∧
    validateDsCaptureFxAecMode 2 = true ∧
    validateDsCaptureFxAecMode 3 = false := by
  decide

/-- Bounds check for enumerated DirectSound device GUID slot delta (`slotDelta < maxSlots`). -/
def validateDsEnumeratedGuidSlot (slotDelta maxSlots : Nat) : Bool :=
  if slotDelta < maxSlots then true else false

theorem validateDsEnumeratedGuidSlot_bound (s m : Nat) :
    validateDsEnumeratedGuidSlot s m = true ↔ s < m := by
  unfold validateDsEnumeratedGuidSlot
  split <;> simp_all

/-- Computes bounded speed of sound in mm/s (`343.3 m/s / flDistanceFactor`, clamped to `[1, 1e6]` m/s). -/
def computeDsSpeedOfSoundMm (distFactorMicro : Nat) : Nat :=
  if distFactorMicro == 0 then 343300
  else
    let raw := (343300 * 1000000) / distFactorMicro
    if raw < 1000 then 1000
    else if raw > 1000000000 then 1000000000
    else raw

theorem computeDsSpeedOfSoundMm_bounded (d : Nat) :
    1000 ≤ computeDsSpeedOfSoundMm d ∧ computeDsSpeedOfSoundMm d ≤ 1000000000 := by
  unfold computeDsSpeedOfSoundMm
  split
  · omega
  · dsimp only
    split
    · omega
    · split <;> omega

/-- Computes bounded pitch ratio in micro-units (`freq / baseRate`, clamped to `[0.0001, 64.0]`). -/
def computeDsPitchRatioMicro (freq baseRate : Nat) : Nat :=
  if baseRate == 0 then 1000000
  else
    let raw := (freq * 1000000) / baseRate
    if raw < 100 then 100
    else if raw > 64000000 then 64000000
    else raw

theorem computeDsPitchRatioMicro_bounded (f b : Nat) :
    100 ≤ computeDsPitchRatioMicro f b ∧ computeDsPitchRatioMicro f b ≤ 64000000 := by
  unfold computeDsPitchRatioMicro
  split
  · omega
  · dsimp only
    split
    · omega
    · split <;> omega

/-- Predicate for `DSBCAPS_MUTE3DATMAXDISTANCE`: mutes when flag is set and `dist² >= maxDist²`. -/
def shouldMuteDs3dAtMaxDist (hasMuteFlag : Bool) (distSqMicro maxDistSqMicro : Nat) : Bool :=
  if hasMuteFlag && (distSqMicro ≥ maxDistSqMicro) then true else false

theorem shouldMuteDs3dAtMaxDist_false_without_flag (d m : Nat) :
    shouldMuteDs3dAtMaxDist false d m = false := rfl

/-- Predicate verifying 3D listener orientation vectors are non-collinear (`|front × top|² > 0`). -/
def validateDs3dOrientationNonCollinear (crossSqMicro : Nat) : Bool :=
  if crossSqMicro > 0 then true else false

theorem validateDs3dOrientationNonCollinear_rejects_zero :
    validateDs3dOrientationNonCollinear 0 = false ∧
    validateDs3dOrientationNonCollinear 1 = true := by
  decide

/-- Validates EAX 4.0/5.0 `lSpeakerID ∈ [0, 7]`. -/
def validateEax45SpeakerId (speakerId : Int) : Bool :=
  if 0 ≤ speakerId ∧ speakerId < 8 then true else false

/-- Clamps EAX 4.0/5.0 `lSpeakerID` into valid array index `[0, 7]` (invalid defaults to `0`). -/
def clampEax45SpeakerIdx (speakerId : Int) : Nat :=
  if 0 ≤ speakerId ∧ speakerId < 8 then speakerId.toNat else 0

theorem clampEax45SpeakerIdx_in_bounds (s : Int) :
    clampEax45SpeakerIdx s < 8 := by
  unfold clampEax45SpeakerIdx
  split
  · omega
  · omega

/-- Resolves EAX 4.0/5.0 primary FX slot index into `[0, 3]` (fallback `0`). -/
def resolveEax45PrimarySlot (matchedIdx : Nat) : Nat :=
  if matchedIdx < 4 then matchedIdx else 0

theorem resolveEax45PrimarySlot_in_bounds (m : Nat) :
    resolveEax45PrimarySlot m < 4 := by
  unfold resolveEax45PrimarySlot
  split <;> omega

/-- Validates EAX 4.0/5.0 non-reverb slot scalar property ID (`prop ∈ [2, 13]` -> `prop - 2 < 12`). -/
def validateEax45FxPropIndex (prop : Nat) : Bool :=
  if 2 ≤ prop ∧ prop ≤ 13 then true else false

theorem validateEax45FxPropIndex_in_bounds (p : Nat)
    (h : validateEax45FxPropIndex p = true) : p ≥ 2 ∧ p - 2 < 12 := by
  unfold validateEax45FxPropIndex at h
  split at h
  · omega
  · simp at h

/-- Clamps EAX 4.0/5.0 `ulMaxActiveSends` into `[1, 4]`. -/
def clampEax45MaxSends (raw : Nat) : Nat :=
  if raw < 1 then 1
  else if raw > 4 then 4
  else raw

theorem clampEax45MaxSends_bounds (r : Nat) :
    1 ≤ clampEax45MaxSends r ∧ clampEax45MaxSends r ≤ 4 := by
  unfold clampEax45MaxSends
  split
  · omega
  · split <;> omega

/-! ## DirectSound 8 + DMO Batch 5 Final Residual Formalization -/

/-- Transition result for `DsGlobalState::acquireSession`. -/
structure DsSessionAcquireFlat where
  ok : Bool
  nextRefs : Nat
  resetPools : Bool
  deriving DecidableEq, Repr

def stepDsSessionAcquire (sessionRefs : Nat) (openOk : Bool) : DsSessionAcquireFlat :=
  if sessionRefs == 0 then
    if openOk then { ok := true, nextRefs := 1, resetPools := true }
    else { ok := false, nextRefs := 0, resetPools := false }
  else
    { ok := true, nextRefs := sessionRefs + 1, resetPools := false }

theorem stepDsSessionAcquire_opens_iff_zero (r : Nat) (ok : Bool) :
    (stepDsSessionAcquire r ok).resetPools = true ↔ (r = 0 ∧ ok = true) := by
  unfold stepDsSessionAcquire
  cases r with
  | zero => cases ok <;> decide
  | succ n => simp

/-- Transition result for `DsGlobalState::releaseSession`. -/
structure DsSessionReleaseFlat where
  nextRefs : Nat
  callClose : Bool
  deriving DecidableEq, Repr

def stepDsSessionRelease (sessionRefs : Nat) : DsSessionReleaseFlat :=
  if sessionRefs == 0 then { nextRefs := 0, callClose := false }
  else if sessionRefs == 1 then { nextRefs := 0, callClose := true }
  else { nextRefs := sessionRefs - 1, callClose := false }

theorem stepDsSessionRelease_closes_iff_one (r : Nat) :
    (stepDsSessionRelease r).callClose = true ↔ r = 1 := by
  unfold stepDsSessionRelease
  match r with
  | 0 => decide
  | 1 => decide
  | n + 2 => simp

/-- Pool slot allocation/release transition guard preventing double-alloc and double-free. -/
def validateDsPoolTransition (isAlloc currentlyUsed : Bool) : Bool :=
  if isAlloc then !currentlyUsed else currentlyUsed

theorem validateDsPoolTransition_no_double :
    validateDsPoolTransition true true = false ∧
    validateDsPoolTransition false false = false ∧
    validateDsPoolTransition true false = true ∧
    validateDsPoolTransition false true = true := by
  decide

/-- Stale shared-cursor epoch guard (`slotEpoch >= lastLifecycleSeq`). -/
def shouldAcceptCursorSlotState (slotEpoch lastLifecycleSeq : Nat) : Bool :=
  if slotEpoch ≥ lastLifecycleSeq then true else false

theorem shouldAcceptCursorSlotState_monotone (e1 e2 seq : Nat) (hle : e1 ≤ e2)
    (hacc : shouldAcceptCursorSlotState e1 seq = true) :
    shouldAcceptCursorSlotState e2 seq = true := by
  unfold shouldAcceptCursorSlotState at hacc ⊢
  split at hacc
  · have : e2 ≥ seq := by omega
    simp [this]
  · simp at hacc

/-- Accumulates Primary virtual clock elapsed milliseconds monotonically when playing. -/
def stepPrimaryClockAccum (accumMs startMs nowMs : Nat) (wasPlaying : Bool) : Nat :=
  if wasPlaying && nowMs > startMs then accumMs + (nowMs - startMs) else accumMs

theorem stepPrimaryClockAccum_monotone (a s n : Nat) (p : Bool) :
    a ≤ stepPrimaryClockAccum a s n p := by
  unfold stepPrimaryClockAccum
  split <;> omega

/-- State transition for Primary buffer virtual clock on `Play()`. -/
structure PrimaryClockFlat where
  nextAccumMs : Nat
  nextStartMs : Nat
  deriving DecidableEq, Repr

def resolvePrimaryClockOnPlay (accumMs startMs nowMs : Nat) (wasPlaying : Bool) : PrimaryClockFlat :=
  if wasPlaying then { nextAccumMs := accumMs, nextStartMs := startMs }
  else { nextAccumMs := accumMs, nextStartMs := nowMs }

theorem resolvePrimaryClockOnPlay_idempotent (a s n : Nat) :
    resolvePrimaryClockOnPlay a s n true = ⟨a, s⟩ := rfl

end DxcaCore.DsoundRuntime
