import DxcaCore.EfxSchema
import DxcaCore.EaxLowering

/-!
# Formal EAX 2.0-5.0 Source, Session, Slot & Speaker Lowering (`DxcaCore.EaxSessionLowering`)

Per-source lowering, EAX 4.5/5.0 session/slot sanitization, extended EAX effects
(Equalizer, AutoWah, RingMod, Frequency Shifter), environment-size scaling,
EAX 3.0 reverb lowering, source 3D/filter factors, speaker pan/gain, and
DirectSound pan gain combination.
-/

namespace DxcaCore.EaxSessionLowering

open DxcaCore.EfxSchema DxcaCore.EaxLowering

private theorem clampInt_eq_lo_of_le (x lo hi : Int) (hLH : lo ≤ hi) (hLo : x ≤ lo) :
    clampInt x lo hi = lo := by
  unfold clampInt
  by_cases h1 : x < lo
  · simp [h1]
  · have hEq : x = lo := by omega
    subst hEq
    have h2 : ¬ (x > hi) := by omega
    simp [h1, h2]

/-- Unified EAX 2.0 / 3.0 / 4.0 / 5.0 per-source lowering output (shared by `dsound.dll` and `openal32.dll`). -/
structure EaxSourceLoweringFlat where
  directGainMicro : Nat
  roomSendGainMilli : Nat
  directHfGainMilli : Nat
  roomHfGainMilli : Nat
  coneOuterGainHfMilli : Nat
  airAbsMilli : Nat
  roomRolloffMilli : Nat
  deriving Repr, DecidableEq

/-- Canonical EAX 2.0/3.0/4.0/5.0 source direct/HF/room/occlusion/obstruction/exclusion/cone/air lowering. -/
def lowerEaxSourceParams
    (lDirect lDirectHf lRoom lRoomHf lObstruction lOcclusion lExclusion : Int)
    (occDirectRatioMilli occRoomRatioMilli lOutsideVolumeHf airAbsFactorMilli roomRolloffMilli : Int) :
    EaxSourceLoweringFlat :=
  let obsC : Int := clampInt lObstruction (-10000) 0
  let exclC : Int := clampInt lExclusion (-10000) 0
  let occNeg : Nat := if lOcclusion < 0 then min (0 - lOcclusion).toNat 10000 else 0
  let occDirRat : Nat := (clampInt occDirectRatioMilli 0 10000).toNat
  let occRoomRat : Nat := (clampInt occRoomRatioMilli 0 10000).toNat
  let occDirAtten : Int := -(Int.ofNat ((occNeg * occDirRat) / 1000))
  let occRoomAtten : Int := -(Int.ofNat ((occNeg * occRoomRat) / 1000))
  let directSumMb : Int := clampInt (lDirect + obsC + occDirAtten) (-10000) 1000
  let roomSumMb : Int := clampInt (lRoom + occRoomAtten + exclC) (-10000) 1000
  { directGainMicro := mbToGainMicro directSumMb 3162278
    roomSendGainMilli := mbToGainMilli roomSumMb 1000
    directHfGainMilli := mbToGainMilli (clampInt lDirectHf (-10000) 0) 1000
    roomHfGainMilli := mbToGainMilli (clampInt lRoomHf (-10000) 0) 1000
    coneOuterGainHfMilli := mbToGainMilli (clampInt lOutsideVolumeHf (-10000) 0) 1000
    airAbsMilli := (clampInt airAbsFactorMilli 0 10000).toNat
    roomRolloffMilli := (clampInt roomRolloffMilli 0 10000).toNat }

theorem lowerEaxSourceParams_bounds
    (lDirect lDirectHf lRoom lRoomHf lObstruction lOcclusion lExclusion
     occDirectRatioMilli occRoomRatioMilli lOutsideVolumeHf airAbsFactorMilli roomRolloffMilli : Int) :
    let r := lowerEaxSourceParams lDirect lDirectHf lRoom lRoomHf lObstruction lOcclusion lExclusion
               occDirectRatioMilli occRoomRatioMilli lOutsideVolumeHf airAbsFactorMilli roomRolloffMilli
    r.directGainMicro ≤ 3162278 ∧
    r.roomSendGainMilli ≤ 1000 ∧
    r.directHfGainMilli ≤ 1000 ∧
    r.roomHfGainMilli ≤ 1000 ∧
    r.coneOuterGainHfMilli ≤ 1000 ∧
    r.airAbsMilli ≤ 10000 ∧
    r.roomRolloffMilli ≤ 10000 := by
  unfold lowerEaxSourceParams
  simp only
  have h1 := mbToGainMicro_le_max
    (clampInt (lDirect + clampInt lObstruction (-10000) 0 +
      -(Int.ofNat ((if lOcclusion < 0 then min (0 - lOcclusion).toNat 10000 else 0) *
        (clampInt occDirectRatioMilli 0 10000).toNat / 1000))) (-10000) 1000) 3162278
  have h2 := mbToGainMilli_le_max
    (clampInt (lRoom +
      -(Int.ofNat ((if lOcclusion < 0 then min (0 - lOcclusion).toNat 10000 else 0) *
        (clampInt occRoomRatioMilli 0 10000).toNat / 1000)) +
      clampInt lExclusion (-10000) 0) (-10000) 1000) 1000
  have h3 := mbToGainMilli_le_max (clampInt lDirectHf (-10000) 0) 1000
  have h4 := mbToGainMilli_le_max (clampInt lRoomHf (-10000) 0) 1000
  have h5 := mbToGainMilli_le_max (clampInt lOutsideVolumeHf (-10000) 0) 1000
  have h6 := clampInt_bounds airAbsFactorMilli 0 10000 (by omega)
  have h7 := clampInt_bounds roomRolloffMilli 0 10000 (by omega)
  exact ⟨h1, h2, h3, h4, h5, by omega, by omega⟩

theorem lowerEaxSourceParams_unity_defaults :
    let r := lowerEaxSourceParams 0 0 0 0 0 0 0 1000 1500 0 1000 0
    r.directGainMicro = 1000000 ∧
    r.roomSendGainMilli = 1000 ∧
    r.coneOuterGainHfMilli = 1000 ∧
    r.airAbsMilli = 1000 ∧
    r.roomRolloffMilli = 0 := by
  decide

theorem lowerEaxSourceParams_muted_direct
    (lDirect lDirectHf lRoom lRoomHf lObstruction lOcclusion lExclusion
     occDirectRatioMilli occRoomRatioMilli lOutsideVolumeHf airAbsFactorMilli roomRolloffMilli : Int)
    (hMute : lDirect ≤ -10000) :
    (lowerEaxSourceParams lDirect lDirectHf lRoom lRoomHf lObstruction lOcclusion lExclusion
      occDirectRatioMilli occRoomRatioMilli lOutsideVolumeHf airAbsFactorMilli roomRolloffMilli).directGainMicro = 0 := by
  unfold lowerEaxSourceParams
  simp only
  have hObs := clampInt_bounds lObstruction (-10000) 0 (by omega)
  have hNonNeg : (0 : Int) ≤
      Int.ofNat ((if lOcclusion < 0 then min (0 - lOcclusion).toNat 10000 else 0) *
        (clampInt occDirectRatioMilli 0 10000).toNat / 1000) := Int.natCast_nonneg _
  have hClamped := clampInt_eq_lo_of_le
    (lDirect + clampInt lObstruction (-10000) 0 +
      -(Int.ofNat ((if lOcclusion < 0 then min (0 - lOcclusion).toNat 10000 else 0) *
        (clampInt occDirectRatioMilli 0 10000).toNat / 1000)))
    (-10000) 1000 (by omega) (by omega)
  rw [hClamped]
  exact mbToGainMicro_mute (-10000) 3162278 (by omega)

theorem lowerEaxSourceParams_muted_room
    (lDirect lDirectHf lRoom lRoomHf lObstruction lOcclusion lExclusion
     occDirectRatioMilli occRoomRatioMilli lOutsideVolumeHf airAbsFactorMilli roomRolloffMilli : Int)
    (hMute : lRoom ≤ -10000) :
    (lowerEaxSourceParams lDirect lDirectHf lRoom lRoomHf lObstruction lOcclusion lExclusion
      occDirectRatioMilli occRoomRatioMilli lOutsideVolumeHf airAbsFactorMilli roomRolloffMilli).roomSendGainMilli = 0 := by
  unfold lowerEaxSourceParams
  simp only
  have hExcl := clampInt_bounds lExclusion (-10000) 0 (by omega)
  have hNonNeg : (0 : Int) ≤
      Int.ofNat ((if lOcclusion < 0 then min (0 - lOcclusion).toNat 10000 else 0) *
        (clampInt occRoomRatioMilli 0 10000).toNat / 1000) := Int.natCast_nonneg _
  have hClamped := clampInt_eq_lo_of_le
    (lRoom +
      -(Int.ofNat ((if lOcclusion < 0 then min (0 - lOcclusion).toNat 10000 else 0) *
        (clampInt occRoomRatioMilli 0 10000).toNat / 1000)) +
      clampInt lExclusion (-10000) 0)
    (-10000) 1000 (by omega) (by omega)
  rw [hClamped]
  exact mbToGainMilli_mute (-10000) 1000 (by omega)

/-- EAX 4.0 / 5.0 session validation & send-limit contract (`EAXCONTEXT_EAXSESSION`). -/
structure Eax45SessionConfigFlat where
  valid : Bool
  version : Nat
  maxActiveSends : Nat
  macroFxMilli : Nat
  deriving Repr, DecidableEq

/-- Validates EAX 4.0/5.0 session version (`4` caps active sends to `1..2`, `5` allows `1..4`)
    and clamps EAX 5.0 `flMacroFXFactor` into `[0, 1000]`. -/
def sanitizeEax45Session (ver maxSends macroFxMilli : Int) : Eax45SessionConfigFlat :=
  let ok : Bool := ver == 4 || ver == 5
  let normVer : Nat := if ver == 4 then 4 else 5
  let maxCap : Int := if ver == 4 then 2 else 4
  let sends : Nat := (clampInt maxSends 1 maxCap).toNat
  let macroM : Nat := (clampInt macroFxMilli 0 1000).toNat
  { valid := ok, version := normVer, maxActiveSends := sends, macroFxMilli := macroM }

theorem sanitizeEax45Session_bounds (ver maxSends macroFxMilli : Int) :
    let s := sanitizeEax45Session ver maxSends macroFxMilli
    (s.version = 4 ∨ s.version = 5) ∧
    1 ≤ s.maxActiveSends ∧ s.maxActiveSends ≤ 4 ∧
    s.macroFxMilli ≤ 1000 := by
  unfold sanitizeEax45Session
  simp only
  have hMac := clampInt_bounds macroFxMilli 0 1000 (by omega)
  by_cases h4 : (ver == 4) = true
  · simp only [h4, ↓reduceIte]
    have hs := clampInt_bounds maxSends 1 2 (by omega)
    exact ⟨Or.inl trivial, by omega, by omega, by omega⟩
  · have h4f : (ver == 4) = false := Bool.eq_false_iff.mpr h4
    simp only [h4f, Bool.false_eq_true, ↓reduceIte]
    have hs := clampInt_bounds maxSends 1 4 (by omega)
    exact ⟨Or.inr trivial, by omega, by omega, by omega⟩

theorem sanitizeEax45Session_eax4_max_two (maxSends macroFxMilli : Int) :
    let s := sanitizeEax45Session 4 maxSends macroFxMilli
    s.valid = true ∧ s.version = 4 ∧ 1 ≤ s.maxActiveSends ∧ s.maxActiveSends ≤ 2 := by
  unfold sanitizeEax45Session
  have h44 : ((4 : Int) == 4) = true := by decide
  simp only [h44, Bool.true_or, ↓reduceIte]
  have hs := clampInt_bounds maxSends 1 2 (by omega)
  refine ⟨trivial, trivial, by omega, by omega⟩

theorem sanitizeEax45Session_eax5_max_four (maxSends macroFxMilli : Int) :
    let s := sanitizeEax45Session 5 maxSends macroFxMilli
    s.valid = true ∧ s.version = 5 ∧ 1 ≤ s.maxActiveSends ∧ s.maxActiveSends ≤ 4 := by
  unfold sanitizeEax45Session
  have h54 : ((5 : Int) == 4) = false := by decide
  have h55 : ((5 : Int) == 5) = true := by decide
  simp only [h54, h55, Bool.false_or, Bool.false_eq_true, ↓reduceIte]
  have hs := clampInt_bounds maxSends 1 4 (by omega)
  refine ⟨trivial, trivial, by omega, by omega⟩

theorem sanitizeEax45Session_invalid_version (ver maxSends macroFxMilli : Int)
    (hNe4 : ver ≠ 4) (hNe5 : ver ≠ 5) :
    (sanitizeEax45Session ver maxSends macroFxMilli).valid = false := by
  unfold sanitizeEax45Session
  have h1 : (ver == 4) = false := by simp [hNe4]
  have h2 : (ver == 5) = false := by simp [hNe5]
  simp [h1, h2]

/-- EAX 4.0 / 5.0 FX slot wet gain combining slot `lVolume` and `lOcclusion` (`≤ 1000`). -/
def computeEax45SlotGainMilli (lVolume lOcclusion : Int) : Nat :=
  let v := mbToGainMilli (clampInt lVolume (-10000) 0) 1000
  let o := mbToGainMilli (clampInt lOcclusion (-10000) 0) 1000
  (v * o) / 1000

theorem computeEax45SlotGainMilli_bounds (lVolume lOcclusion : Int) :
    computeEax45SlotGainMilli lVolume lOcclusion ≤ 1000 := by
  unfold computeEax45SlotGainMilli
  have hv := mbToGainMilli_le_max (clampInt lVolume (-10000) 0) 1000
  have ho := mbToGainMilli_le_max (clampInt lOcclusion (-10000) 0) 1000
  have hm : mbToGainMilli (clampInt lVolume (-10000) 0) 1000 *
      mbToGainMilli (clampInt lOcclusion (-10000) 0) 1000 ≤ 1000 * 1000 := Nat.mul_le_mul hv ho
  have hd := Nat.div_le_div_right (c := 1000) hm
  omega

theorem computeEax45SlotGainMilli_muted_vol (lVolume lOcclusion : Int) (h : lVolume ≤ -10000) :
    computeEax45SlotGainMilli lVolume lOcclusion = 0 := by
  unfold computeEax45SlotGainMilli
  rw [clampInt_eq_lo_of_le lVolume (-10000) 0 (by omega) h]
  rw [mbToGainMilli_mute (-10000) 1000 (by omega)]
  simp

theorem computeEax45SlotGainMilli_muted_occ (lVolume lOcclusion : Int) (h : lOcclusion ≤ -10000) :
    computeEax45SlotGainMilli lVolume lOcclusion = 0 := by
  unfold computeEax45SlotGainMilli
  rw [clampInt_eq_lo_of_le lOcclusion (-10000) 0 (by omega) h]
  rw [mbToGainMilli_mute (-10000) 1000 (by omega)]
  simp

theorem computeEax45SlotGainMilli_unity :
    computeEax45SlotGainMilli 0 0 = 1000 := by
  decide

/-- EAX 4.0 / 5.0 per-slot voice send gain combining `lSend`, `lSendOcclusion`, and `lSendExclusion`. -/
def computeEax45SendGainMilli (lSend lSendOcclusion lSendExclusion : Int) : Nat :=
  let s := clampInt lSend (-10000) 1000
  let o := clampInt lSendOcclusion (-10000) 0
  let e := clampInt lSendExclusion (-10000) 0
  let total := clampInt (s + o + e) (-10000) 0
  mbToGainMilli total 1000

theorem computeEax45SendGainMilli_bounds (lSend lSendOcclusion lSendExclusion : Int) :
    computeEax45SendGainMilli lSend lSendOcclusion lSendExclusion ≤ 1000 := by
  unfold computeEax45SendGainMilli
  exact mbToGainMilli_le_max _ 1000

theorem computeEax45SendGainMilli_muted_send (lSend lSendOcclusion lSendExclusion : Int)
    (h : lSend ≤ -10000) :
    computeEax45SendGainMilli lSend lSendOcclusion lSendExclusion = 0 := by
  unfold computeEax45SendGainMilli
  have hs := clampInt_eq_lo_of_le lSend (-10000) 1000 (by omega) h
  have ho := clampInt_bounds lSendOcclusion (-10000) 0 (by omega)
  have he := clampInt_bounds lSendExclusion (-10000) 0 (by omega)
  dsimp only
  rw [hs]
  rw [clampInt_eq_lo_of_le (-10000 + clampInt lSendOcclusion (-10000) 0 + clampInt lSendExclusion (-10000) 0) (-10000) 0 (by omega) (by omega)]
  exact mbToGainMilli_mute (-10000) 1000 (by omega)

theorem computeEax45SendGainMilli_muted_occ (lSend lSendOcclusion lSendExclusion : Int)
    (hSend : lSend ≤ 0) (hOcc : lSendOcclusion ≤ -10000) :
    computeEax45SendGainMilli lSend lSendOcclusion lSendExclusion = 0 := by
  unfold computeEax45SendGainMilli
  have hsLe0 : clampInt lSend (-10000) 1000 ≤ 0 := by
    unfold clampInt
    by_cases h1 : lSend < -10000
    · simp [h1]
    · by_cases h2 : lSend > 1000 <;> simp [h1, h2] <;> omega
  have ho := clampInt_eq_lo_of_le lSendOcclusion (-10000) 0 (by omega) hOcc
  have he := clampInt_bounds lSendExclusion (-10000) 0 (by omega)
  dsimp only
  rw [ho]
  rw [clampInt_eq_lo_of_le (clampInt lSend (-10000) 1000 + -10000 + clampInt lSendExclusion (-10000) 0) (-10000) 0 (by omega) (by omega)]
  exact mbToGainMilli_mute (-10000) 1000 (by omega)

theorem computeEax45SendGainMilli_muted_excl (lSend lSendOcclusion lSendExclusion : Int)
    (hSend : lSend ≤ 0) (hExcl : lSendExclusion ≤ -10000) :
    computeEax45SendGainMilli lSend lSendOcclusion lSendExclusion = 0 := by
  unfold computeEax45SendGainMilli
  have hsLe0 : clampInt lSend (-10000) 1000 ≤ 0 := by
    unfold clampInt
    by_cases h1 : lSend < -10000
    · simp [h1]
    · by_cases h2 : lSend > 1000 <;> simp [h1, h2] <;> omega
  have ho := clampInt_bounds lSendOcclusion (-10000) 0 (by omega)
  have he := clampInt_eq_lo_of_le lSendExclusion (-10000) 0 (by omega) hExcl
  dsimp only
  rw [he]
  rw [clampInt_eq_lo_of_le (clampInt lSend (-10000) 1000 + clampInt lSendOcclusion (-10000) 0 + -10000) (-10000) 0 (by omega) (by omega)]
  exact mbToGainMilli_mute (-10000) 1000 (by omega)

theorem computeEax45SendGainMilli_unity :
    computeEax45SendGainMilli 0 0 0 = 1000 := by
  decide

/-- Canonical EAX 4.0/5.0 Equalizer lowering (`l*Gain` in mB `[-1800, +1800]`, exact EAX/EFX frequency bounds). -/
def lowerEaxEqualizerIr
    (lowGainMb lowCutHz mid1GainMb mid1CenterHz mid1WidthMilli
     mid2GainMb mid2CenterHz mid2WidthMilli highGainMb highCutHz : Int) : EqualizerIrFlat :=
  let gLow : Int := Int.ofNat (mbToGainMilli (clampInt lowGainMb (-1800) 1800) 7943)
  let gMid1 : Int := Int.ofNat (mbToGainMilli (clampInt mid1GainMb (-1800) 1800) 7943)
  let gMid2 : Int := Int.ofNat (mbToGainMilli (clampInt mid2GainMb (-1800) 1800) 7943)
  let gHigh : Int := Int.ofNat (mbToGainMilli (clampInt highGainMb (-1800) 1800) 7943)
  let m1c : Int := clampInt mid1CenterHz 200 3000
  let m1w : Int := clampInt mid1WidthMilli 10 1000
  sanitizeEqualizerIr gLow lowCutHz gMid1 m1c m1w gMid2 mid2CenterHz mid2WidthMilli gHigh highCutHz

theorem lowerEaxEqualizerIr_bounds
    (lowGainMb lowCutHz mid1GainMb mid1CenterHz mid1WidthMilli
     mid2GainMb mid2CenterHz mid2WidthMilli highGainMb highCutHz : Int) :
    EqualizerIrBounds
      (lowerEaxEqualizerIr lowGainMb lowCutHz mid1GainMb mid1CenterHz mid1WidthMilli
        mid2GainMb mid2CenterHz mid2WidthMilli highGainMb highCutHz) := by
  unfold lowerEaxEqualizerIr
  exact sanitizeEqualizerIr_bounds _ _ _ _ _ _ _ _ _ _

theorem lowerEaxEqualizerIr_flat_unity :
    let e := lowerEaxEqualizerIr 0 200 0 500 1000 0 3000 1000 0 6000
    e.lowGainMilli = 1000 ∧ e.mid1GainMilli = 1000 ∧
    e.mid2GainMilli = 1000 ∧ e.highGainMilli = 1000 := by
  decide

/-- Canonical EAX 4.0/5.0 AutoWah lowering (`resonanceMb ∈ [200, 6000]` -> `resonanceCenti ∈ [200, 100000]`,
    `peakLevelMb` -> `peakGainMicro ∈ [30, 32000000]`). Zero `pow`, exact multi-decade transfer. -/
def lowerEaxAutoWahIr (attackUs releaseUs resonanceMb peakLevelMb : Int) : AutoWahIrFlat :=
  let r : Nat := (clampInt resonanceMb 200 6000).toNat
  let rDec := r / 2000
  let rRem := r % 2000
  let rBase := posBoostToGainMilli rRem
  let resCenti : Int :=
    if rDec == 0 then Int.ofNat (rBase / 10)
    else if rDec == 1 then Int.ofNat rBase
    else if rDec == 2 then Int.ofNat (rBase * 10)
    else 100000
  let peakMicro : Int :=
    if peakLevelMb ≤ 0 then
      Int.ofNat (mbToGainMicro peakLevelMb 1000000)
    else
      let p : Nat := (clampInt peakLevelMb 0 3200).toNat
      let pDec := p / 2000
      let pRem := p % 2000
      let pBase := posBoostToGainMicro pRem
      if pDec == 0 then Int.ofNat pBase
      else if pDec == 1 then Int.ofNat (pBase * 10)
      else 32000000
  sanitizeAutoWahIr attackUs releaseUs resCenti peakMicro

theorem lowerEaxAutoWahIr_bounds (attackUs releaseUs resonanceMb peakLevelMb : Int) :
    AutoWahIrBounds (lowerEaxAutoWahIr attackUs releaseUs resonanceMb peakLevelMb) := by
  unfold lowerEaxAutoWahIr
  exact sanitizeAutoWahIr_bounds _ _ _ _

private theorem posBoostToGainMilli_le_10000 (boost : Nat) :
    posBoostToGainMilli boost ≤ 10000 := by
  have h2 : posBoostToGainMilli 2000 = 10000 := by decide
  have hm : posBoostToGainMilli boost = posBoostToGainMilli (min boost 2000) := by
    unfold posBoostToGainMilli
    have hmin : min (min boost 2000) 2000 = min boost 2000 := by omega
    rw [hmin]
  rw [hm]
  have h3 := posBoostToGainMilli_mono (min boost 2000) 2000 (by omega)
  omega

private theorem resCenti_mono (n1 n2 : Nat) (h : n1 ≤ n2) :
    (if (n1 / 2000 == 0) = true then Int.ofNat (posBoostToGainMilli (n1 % 2000) / 10)
     else if (n1 / 2000 == 1) = true then Int.ofNat (posBoostToGainMilli (n1 % 2000))
     else if (n1 / 2000 == 2) = true then Int.ofNat (posBoostToGainMilli (n1 % 2000) * 10)
     else (100000 : Int)) ≤
    (if (n2 / 2000 == 0) = true then Int.ofNat (posBoostToGainMilli (n2 % 2000) / 10)
     else if (n2 / 2000 == 1) = true then Int.ofNat (posBoostToGainMilli (n2 % 2000))
     else if (n2 / 2000 == 2) = true then Int.ofNat (posBoostToGainMilli (n2 % 2000) * 10)
     else (100000 : Int)) := by
  have hB1Lo := posBoostToGainMilli_ge_1000 (n1 % 2000)
  have hB1Hi := posBoostToGainMilli_le_10000 (n1 % 2000)
  have hB2Lo := posBoostToGainMilli_ge_1000 (n2 % 2000)
  have hB2Hi := posBoostToGainMilli_le_10000 (n2 % 2000)
  by_cases hDec : n1 / 2000 = n2 / 2000
  · rw [hDec]
    have hRem : n1 % 2000 ≤ n2 % 2000 := by omega
    have hBM := posBoostToGainMilli_mono _ _ hRem
    have hDiv := Nat.div_le_div_right (c := 10) hBM
    have hMul := Nat.mul_le_mul_right 10 hBM
    split
    · exact Int.ofNat_le.mpr hDiv
    · split
      · exact Int.ofNat_le.mpr hBM
      · split
        · exact Int.ofNat_le.mpr hMul
        · omega
  · have hDecLt : n1 / 2000 < n2 / 2000 := by omega
    have hDiv1 : posBoostToGainMilli (n1 % 2000) / 10 ≤ 1000 := by omega
    have hMul2Lo : 10000 ≤ posBoostToGainMilli (n2 % 2000) * 10 := by omega
    have hMul1Hi : posBoostToGainMilli (n1 % 2000) * 10 ≤ 100000 := by omega
    simp only [beq_iff_eq]
    by_cases ha0 : n1 / 2000 = 0
    · simp only [ha0, ↓reduceIte]
      have hb0 : ¬ (n2 / 2000 = 0) := by omega
      simp only [hb0, ↓reduceIte]
      split
      · exact Int.ofNat_le.mpr (by omega)
      · split
        · exact Int.ofNat_le.mpr (by omega)
        · exact Int.ofNat_le.mpr (show posBoostToGainMilli (n1 % 2000) / 10 ≤ 100000 by omega)
    · simp only [ha0, ↓reduceIte]
      have hb0 : ¬ (n2 / 2000 = 0) := by omega
      simp only [hb0, ↓reduceIte]
      by_cases ha1 : n1 / 2000 = 1
      · simp only [ha1, ↓reduceIte]
        have hb1 : ¬ (n2 / 2000 = 1) := by omega
        simp only [hb1, ↓reduceIte]
        split
        · exact Int.ofNat_le.mpr (by omega)
        · exact Int.ofNat_le.mpr (show posBoostToGainMilli (n1 % 2000) ≤ 100000 by omega)
      · simp only [ha1, ↓reduceIte]
        have hb1 : ¬ (n2 / 2000 = 1) := by omega
        simp only [hb1, ↓reduceIte]
        by_cases ha2 : n1 / 2000 = 2
        · simp only [ha2, ↓reduceIte]
          have hb2 : ¬ (n2 / 2000 = 2) := by omega
          simp only [hb2, ↓reduceIte]
          exact Int.ofNat_le.mpr (show posBoostToGainMilli (n1 % 2000) * 10 ≤ 100000 by omega)
        · simp only [ha2, ↓reduceIte]
          have hb2 : ¬ (n2 / 2000 = 2) := by omega
          simp only [hb2, ↓reduceIte]
          omega

theorem lowerEaxAutoWahIr_resonance_mono (attackUs releaseUs r1 r2 peakLevelMb : Int) (h : r1 ≤ r2) :
    (lowerEaxAutoWahIr attackUs releaseUs r1 peakLevelMb).resonanceCenti ≤
    (lowerEaxAutoWahIr attackUs releaseUs r2 peakLevelMb).resonanceCenti := by
  unfold lowerEaxAutoWahIr sanitizeAutoWahIr
  simp only
  have hc := clampInt_mono r1 r2 200 6000 (by omega) h
  have hb1 := clampInt_bounds r1 200 6000 (by omega)
  have hb2 := clampInt_bounds r2 200 6000 (by omega)
  have hNat : (clampInt r1 200 6000).toNat ≤ (clampInt r2 200 6000).toNat := by omega
  have hStep := resCenti_mono (clampInt r1 200 6000).toNat (clampInt r2 200 6000).toNat hNat
  have hCl := clampInt_mono _ _ 200 100000 (by omega) hStep
  exact Int.toNat_le_toNat hCl

/-- Canonical EAX 4.0/5.0 Ring Modulator lowering (bipolar ring modulation). -/
def lowerEaxRingModIr (freqMilliHz hpCutHz : Int) (waveform : Nat) : RingModIrFlat :=
  sanitizeRingModIr freqMilliHz hpCutHz (min waveform 2) 0

theorem lowerEaxRingModIr_bounds (freqMilliHz hpCutHz : Int) (waveform : Nat) :
    RingModIrBounds (lowerEaxRingModIr freqMilliHz hpCutHz waveform) ∧
    (lowerEaxRingModIr freqMilliHz hpCutHz waveform).unipolarAm = 0 := by
  unfold lowerEaxRingModIr
  refine ⟨sanitizeRingModIr_bounds _ _ _ _, rfl⟩

/-- Canonical EAX 4.0/5.0 Frequency Shifter lowering. -/
def lowerEaxFreqShifterIr (freqMilliHz : Int) (dirL dirR : Nat) : FreqShifterIrFlat :=
  sanitizeFreqShifterIr freqMilliHz dirL dirR

theorem lowerEaxFreqShifterIr_bounds (freqMilliHz : Int) (dirL dirR : Nat) :
    FreqShifterIrBounds (lowerEaxFreqShifterIr freqMilliHz dirL dirR) := by
  unfold lowerEaxFreqShifterIr
  exact sanitizeFreqShifterIr_bounds _ _ _

-- =============================================================================
-- Complete EAX 2.0-5.0 Extended Semantics: Env-Size Scaling, Extended Reverb,
-- Source LF/HF Filter Split, Slot Lock Policy, 3D Source Override & 5.0 2D Mix
-- =============================================================================

/-- Output of EAX 2.0/3.0/4.0/5.0 `ulFlags` environment-size scaling (`bits 0..4`). -/
structure EaxEnvSizeScaledFlat where
  decayTimeMs : Nat
  reflDelayUs : Nat
  reverbDelayUs : Nat
  reflMb : Int
  reverbMb : Int
  deriving Repr, DecidableEq

/-- Canonical EAX 2.0-5.0 environment-size scaling per `EAXLISTENERFLAGS_*`:
    - bit 0 (`0x01`): `DECAYTIMESCALE` (`decayTime * newSize / oldSize`)
    - bit 1 (`0x02`): `REFLECTIONSSCALE` (monotonic dB shift proportional to size ratio)
    - bit 2 (`0x04`): `REFLECTIONSDELAYSCALE` (`reflDelay * newSize / oldSize`)
    - bit 3 (`0x08`): `REVERBSCALE` (monotonic dB shift proportional to size ratio)
    - bit 4 (`0x10`): `REVERBDELAYSCALE` (`reverbDelay * newSize / oldSize`) -/
def scaleEaxReverbByEnvSize
    (oldSizeMm newSizeMm decayMs reflDelayUs reverbDelayUs reflMb reverbMb : Int)
    (flags : Nat) : EaxEnvSizeScaledFlat :=
  let o : Nat := (clampInt oldSizeMm 1000 100000).toNat
  let n : Nat := (clampInt newSizeMm 1000 100000).toNat
  let baseDecay : Nat := (clampInt decayMs 100 20000).toNat
  let baseReflD : Nat := (clampInt reflDelayUs 0 300000).toNat
  let baseRevD : Nat := (clampInt reverbDelayUs 0 100000).toNat
  let baseReflM : Int := clampInt reflMb (-10000) 1000
  let baseRevM : Int := clampInt reverbMb (-10000) 2000
  let sDecay : Int :=
    if (flags &&& 1) == 0 then Int.ofNat baseDecay
    else Int.ofNat ((baseDecay * n) / o)
  let sReflD : Int :=
    if (flags &&& 4) == 0 then Int.ofNat baseReflD
    else Int.ofNat ((baseReflD * n) / o)
  let sRevD : Int :=
    if (flags &&& 16) == 0 then Int.ofNat baseRevD
    else Int.ofNat ((baseRevD * n) / o)
  -- Smooth monotonic mB shift: -600 mB per doubling (`~ -2000*log10(n/o)`), 0 when `n == o`.
  let deltaMb : Int :=
    if n == o then 0
    else if n > o then -(Int.ofNat (min (((n - o) * 600) / o) 2400))
    else Int.ofNat (min (((o - n) * 600) / n) 2400)
  let sReflM : Int :=
    if (flags &&& 2) == 0 then baseReflM
    else clampInt (baseReflM + deltaMb) (-10000) 1000
  let sRevM : Int :=
    if (flags &&& 8) == 0 then baseRevM
    else clampInt (baseRevM + deltaMb) (-10000) 2000
  { decayTimeMs := (clampInt sDecay 100 20000).toNat
    reflDelayUs := (clampInt sReflD 0 300000).toNat
    reverbDelayUs := (clampInt sRevD 0 100000).toNat
    reflMb := sReflM
    reverbMb := sRevM }

theorem scaleEaxReverbByEnvSize_bounds
    (oldSizeMm newSizeMm decayMs reflDelayUs reverbDelayUs reflMb reverbMb : Int)
    (flags : Nat) :
    let r := scaleEaxReverbByEnvSize oldSizeMm newSizeMm decayMs reflDelayUs reverbDelayUs reflMb reverbMb flags
    100 ≤ r.decayTimeMs ∧ r.decayTimeMs ≤ 20000 ∧
    r.reflDelayUs ≤ 300000 ∧
    r.reverbDelayUs ≤ 100000 ∧
    (-10000 : Int) ≤ r.reflMb ∧ r.reflMb ≤ 1000 ∧
    (-10000 : Int) ≤ r.reverbMb ∧ r.reverbMb ≤ 2000 := by
  unfold scaleEaxReverbByEnvSize
  simp only
  have h1 := clampInt_bounds
    (if (flags &&& 1) == 0 then Int.ofNat (clampInt decayMs 100 20000).toNat
     else Int.ofNat ((clampInt decayMs 100 20000).toNat * (clampInt newSizeMm 1000 100000).toNat / (clampInt oldSizeMm 1000 100000).toNat))
    100 20000 (by omega)
  have h2 := clampInt_bounds
    (if (flags &&& 4) == 0 then Int.ofNat (clampInt reflDelayUs 0 300000).toNat
     else Int.ofNat ((clampInt reflDelayUs 0 300000).toNat * (clampInt newSizeMm 1000 100000).toNat / (clampInt oldSizeMm 1000 100000).toNat))
    0 300000 (by omega)
  have h3 := clampInt_bounds
    (if (flags &&& 16) == 0 then Int.ofNat (clampInt reverbDelayUs 0 100000).toNat
     else Int.ofNat ((clampInt reverbDelayUs 0 100000).toNat * (clampInt newSizeMm 1000 100000).toNat / (clampInt oldSizeMm 1000 100000).toNat))
    0 100000 (by omega)
  have h4b := clampInt_bounds reflMb (-10000) 1000 (by omega)
  have h5b := clampInt_bounds reverbMb (-10000) 2000 (by omega)
  refine ⟨by omega, by omega, by omega, by omega, ?_, ?_, ?_, ?_⟩
  · split
    · exact h4b.1
    · exact (clampInt_bounds _ (-10000) 1000 (by omega)).1
  · split
    · exact h4b.2
    · exact (clampInt_bounds _ (-10000) 1000 (by omega)).2
  · split
    · exact h5b.1
    · exact (clampInt_bounds _ (-10000) 2000 (by omega)).1
  · split
    · exact h5b.2
    · exact (clampInt_bounds _ (-10000) 2000 (by omega)).2

theorem scaleEaxReverbByEnvSize_same_size_identity
    (sizeMm decayMs reflDelayUs reverbDelayUs reflMb reverbMb : Int) (flags : Nat)
    (hS1 : 1000 ≤ sizeMm) (hS2 : sizeMm ≤ 100000)
    (hD1 : 100 ≤ decayMs) (hD2 : decayMs ≤ 20000)
    (hR1 : 0 ≤ reflDelayUs) (hR2 : reflDelayUs ≤ 300000)
    (hV1 : 0 ≤ reverbDelayUs) (hV2 : reverbDelayUs ≤ 100000)
    (hRm1 : -10000 ≤ reflMb) (hRm2 : reflMb ≤ 1000)
    (hVm1 : -10000 ≤ reverbMb) (hVm2 : reverbMb ≤ 2000) :
    let r := scaleEaxReverbByEnvSize sizeMm sizeMm decayMs reflDelayUs reverbDelayUs reflMb reverbMb flags
    r.decayTimeMs = decayMs.toNat ∧
    r.reflDelayUs = reflDelayUs.toNat ∧
    r.reverbDelayUs = reverbDelayUs.toNat ∧
    r.reflMb = reflMb ∧
    r.reverbMb = reverbMb := by
  have hClampIn : ∀ (x lo hi : Int), lo ≤ x → x ≤ hi → clampInt x lo hi = x := by
    intro x lo hi ha hb; unfold clampInt
    have hna : ¬ (x < lo) := by omega
    have hnb : ¬ (x > hi) := by omega
    simp [hna, hnb]
  unfold scaleEaxReverbByEnvSize
  simp only
  rw [hClampIn sizeMm 1000 100000 hS1 hS2,
      hClampIn decayMs 100 20000 hD1 hD2,
      hClampIn reflDelayUs 0 300000 hR1 hR2,
      hClampIn reverbDelayUs 0 100000 hV1 hV2,
      hClampIn reflMb (-10000) 1000 hRm1 hRm2,
      hClampIn reverbMb (-10000) 2000 hVm1 hVm2]
  have hPos : 0 < sizeMm.toNat := by omega
  have hDivD : decayMs.toNat * sizeMm.toNat / sizeMm.toNat = decayMs.toNat := Nat.mul_div_cancel _ hPos
  have hDivR : reflDelayUs.toNat * sizeMm.toNat / sizeMm.toNat = reflDelayUs.toNat := Nat.mul_div_cancel _ hPos
  have hDivV : reverbDelayUs.toNat * sizeMm.toNat / sizeMm.toNat = reverbDelayUs.toNat := Nat.mul_div_cancel _ hPos
  have hDInt : Int.ofNat decayMs.toNat = decayMs := Int.toNat_of_nonneg (by omega)
  have hRInt : Int.ofNat reflDelayUs.toNat = reflDelayUs := Int.toNat_of_nonneg (by omega)
  have hVInt : Int.ofNat reverbDelayUs.toNat = reverbDelayUs := Int.toNat_of_nonneg (by omega)
  rw [hDivD, hDivR, hDivV, hDInt, hRInt, hVInt]
  simp only [ite_self, beq_self_eq_true, ↓reduceIte, Int.add_zero]
  rw [hClampIn decayMs 100 20000 hD1 hD2,
      hClampIn reflDelayUs 0 300000 hR1 hR2,
      hClampIn reverbDelayUs 0 100000 hV1 hV2,
      hClampIn reflMb (-10000) 1000 hRm1 hRm2,
      hClampIn reverbMb (-10000) 2000 hVm1 hVm2]
  simp

/-- Extended EAX 3.0 / 4.0 / 5.0 Reverb lowering folding `flDecayLFRatio`, `flEchoDepth`,
    and `flModulationDepth` onto canonical `ReverbIrFlat` without breaking wire ABI. -/
def lowerEax30ReverbIr
    (lRoom lRoomHf lRoomLf lReflections lReverb airAbsMb : Int)
    (envSizeMilli diffusionMilli decayTimeMs decayHfRatioMilli decayLfRatioMilli
     reflDelayUs lateDelayUs echoDepthMilli modDepthMilli roomRolloffMilli : Int)
    (flags : Nat) : ReverbIrFlat :=
  let dens : Int := Int.ofNat (eaxEnvSizeToDensityMilli envSizeMilli)
  let gainM : Int := Int.ofNat (mbToGainMilli lRoom 1000)
  let gainHfM : Int := Int.ofNat (mbToGainMilli lRoomHf 1000)
  let baseLfM : Nat := mbToGainMilli lRoomLf 1000
  let lfRatio : Nat := (clampInt decayLfRatioMilli 100 2000).toNat
  let gainLfM : Int := Int.ofNat ((baseLfM * (500 + lfRatio / 2)) / 1000)
  let baseDiff : Nat := (clampInt diffusionMilli 0 1000).toNat
  let echoD : Nat := (clampInt echoDepthMilli 0 1000).toNat
  let modD : Nat := (clampInt modDepthMilli 0 1000).toNat
  let diffBoost : Int := Int.ofNat (min (baseDiff + (echoD + modD) / 8) 1000)
  let reflM : Int := Int.ofNat (mbToGainMilli lReflections 3160)
  let lateM : Int := Int.ofNat (mbToGainMilli lReverb 10000)
  let airM : Int := Int.ofNat (mbToGainMilli airAbsMb 1000)
  let hfLim : Nat := if (flags &&& 32) == 0 then 0 else 1
  sanitizeReverbIr
    dens diffBoost gainM gainHfM gainLfM
    decayTimeMs decayHfRatioMilli reflM reflDelayUs
    lateM lateDelayUs airM roomRolloffMilli hfLim

theorem lowerEax30ReverbIr_bounds
    (lRoom lRoomHf lRoomLf lReflections lReverb airAbsMb : Int)
    (envSizeMilli diffusionMilli decayTimeMs decayHfRatioMilli decayLfRatioMilli
     reflDelayUs lateDelayUs echoDepthMilli modDepthMilli roomRolloffMilli : Int)
    (flags : Nat) :
    ReverbIrBounds
      (lowerEax30ReverbIr lRoom lRoomHf lRoomLf lReflections lReverb airAbsMb
        envSizeMilli diffusionMilli decayTimeMs decayHfRatioMilli decayLfRatioMilli
        reflDelayUs lateDelayUs echoDepthMilli modDepthMilli roomRolloffMilli flags) := by
  unfold lowerEax30ReverbIr
  exact sanitizeReverbIr_bounds _ _ _ _ _ _ _ _ _ _ _ _ _ _

theorem lowerEax30ReverbIr_muted_room
    (lRoom lRoomHf lRoomLf lReflections lReverb airAbsMb : Int)
    (envSizeMilli diffusionMilli decayTimeMs decayHfRatioMilli decayLfRatioMilli
     reflDelayUs lateDelayUs echoDepthMilli modDepthMilli roomRolloffMilli : Int)
    (flags : Nat) (hMute : lRoom ≤ -10000) :
    (lowerEax30ReverbIr lRoom lRoomHf lRoomLf lReflections lReverb airAbsMb
      envSizeMilli diffusionMilli decayTimeMs decayHfRatioMilli decayLfRatioMilli
      reflDelayUs lateDelayUs echoDepthMilli modDepthMilli roomRolloffMilli flags).gainMilli = 0 := by
  unfold lowerEax30ReverbIr
  rw [mbToGainMilli_mute lRoom 1000 hMute]
  exact sanitizeReverbIr_zero_gain _ _ 0 _ _ _ _ _ _ _ _ _ _ _ (by omega)

/-- Effective Direct & Aux LPF HF-cutoff factors (`[0, 1000]`) combining `lDirectHF`/`lRoomHF`
    with LF-ratio-weighted HF attenuation from `lObstruction`, `lOcclusion`, and `lExclusion`. -/
structure EaxSourceFilterFlat where
  directLpGainHfMilli : Nat
  roomLpGainHfMilli : Nat
  deriving Repr, DecidableEq

def computeEaxSourceFilterParams
    (lDirectHf lRoomHf lObstruction obsLfRatioMilli
     lOcclusion occLfRatioMilli lExclusion exclLfRatioMilli : Int) : EaxSourceFilterFlat :=
  let dirHf : Int := clampInt lDirectHf (-10000) 0
  let roomHf : Int := clampInt lRoomHf (-10000) 0
  let obsNeg : Nat := if lObstruction < 0 then min (0 - lObstruction).toNat 10000 else 0
  let occNeg : Nat := if lOcclusion < 0 then min (0 - lOcclusion).toNat 10000 else 0
  let exclNeg : Nat := if lExclusion < 0 then min (0 - lExclusion).toNat 10000 else 0
  let obsHfWeight : Nat := 1000 - (clampInt obsLfRatioMilli 0 1000).toNat
  let occHfWeight : Nat := 1000 - (clampInt occLfRatioMilli 0 1000).toNat
  let exclHfWeight : Nat := 1000 - (clampInt exclLfRatioMilli 0 1000).toNat
  let obsHfAtten : Int := -(Int.ofNat ((obsNeg * obsHfWeight) / 1000))
  let occHfAtten : Int := -(Int.ofNat ((occNeg * occHfWeight) / 1000))
  let exclHfAtten : Int := -(Int.ofNat ((exclNeg * exclHfWeight) / 1000))
  let dirTotalMb : Int := clampInt (dirHf + obsHfAtten + occHfAtten) (-10000) 0
  let roomTotalMb : Int := clampInt (roomHf + occHfAtten + exclHfAtten) (-10000) 0
  { directLpGainHfMilli := mbToGainMilli dirTotalMb 1000
    roomLpGainHfMilli := mbToGainMilli roomTotalMb 1000 }

theorem computeEaxSourceFilterParams_bounds
    (lDirectHf lRoomHf lObstruction obsLfRatioMilli
     lOcclusion occLfRatioMilli lExclusion exclLfRatioMilli : Int) :
    let f := computeEaxSourceFilterParams lDirectHf lRoomHf lObstruction obsLfRatioMilli
               lOcclusion occLfRatioMilli lExclusion exclLfRatioMilli
    f.directLpGainHfMilli ≤ 1000 ∧ f.roomLpGainHfMilli ≤ 1000 := by
  unfold computeEaxSourceFilterParams
  exact ⟨mbToGainMilli_le_max _ 1000, mbToGainMilli_le_max _ 1000⟩

theorem computeEaxSourceFilterParams_unity_defaults :
    computeEaxSourceFilterParams 0 0 0 0 0 250 0 1000 = ⟨1000, 1000⟩ := by
  decide

theorem computeEaxSourceFilterParams_full_lf_ratio_no_extra_muffle
    (lObstruction lOcclusion lExclusion : Int) :
    (computeEaxSourceFilterParams 0 0 lObstruction 1000 lOcclusion 1000 lExclusion 1000) = ⟨1000, 1000⟩ := by
  unfold computeEaxSourceFilterParams
  have hc1000 : clampInt 1000 0 1000 = 1000 := by decide
  have ht1000 : (1000 : Int).toNat = 1000 := by decide
  have hc0 : clampInt 0 (-10000) 0 = 0 := by decide
  simp only [hc1000, ht1000, hc0, Nat.sub_self, Nat.mul_zero, Nat.zero_div]
  decide

theorem computeEaxSourceFilterParams_zero_lf_ratio_muffles_hf
    (lObstruction : Int) (hMute : lObstruction ≤ -10000) :
    (computeEaxSourceFilterParams 0 0 lObstruction 0 0 250 0 1000).directLpGainHfMilli = 0 := by
  unfold computeEaxSourceFilterParams
  simp only
  have hNeg : lObstruction < 0 := by omega
  have hMin : min (0 - lObstruction).toNat 10000 = 10000 := by omega
  have hc0a : clampInt 0 (-10000) 0 = 0 := by decide
  have hc0b : clampInt 0 0 1000 = 0 := by decide
  have hOcc0 : ¬ ((0 : Int) < 0) := by omega
  simp only [hNeg, hMin, hc0a, hc0b, hOcc0, ↓reduceIte]
  decide

/-- EAX 4.0 / 5.0 FX slot lock policy (`EAXFXSLOT_LOCKED`):
    loading a new effect or overwriting all slot params is rejected while `slotLocked = true`,
    except modifying the lock property itself (`isLockProp = true`). -/
def eax45SlotWriteAllowed (slotLocked isLockProp : Bool) : Bool :=
  !slotLocked || isLockProp

theorem eax45SlotWriteAllowed_unlocked (isLockProp : Bool) :
    eax45SlotWriteAllowed false isLockProp = true := by
  cases isLockProp <;> decide

theorem eax45SlotWriteAllowed_locked_rejects_load :
    eax45SlotWriteAllowed true false = false := by
  decide

theorem eax45SlotWriteAllowed_lock_prop_allowed (slotLocked : Bool) :
    eax45SlotWriteAllowed slotLocked true = true := by
  cases slotLocked <;> decide

/-- EAX 3.0 / 4.0 / 5.0 per-source 3D rolloff & Doppler factor combination. -/
structure EaxSource3dFactorsFlat where
  effectiveRolloffMilli : Nat
  effectiveDopplerMilli : Nat
  deriving Repr, DecidableEq

def computeEaxSource3dFactors
    (listenerRolloffMilli srcRolloffMilli listenerDopplerMilli srcDopplerMilli : Int)
    (activeVer : Nat) : EaxSource3dFactorsFlat :=
  let lRoll : Nat := (clampInt listenerRolloffMilli 0 10000).toNat
  let lDopp : Nat := (clampInt listenerDopplerMilli 0 10000).toNat
  if activeVer < 3 then
    { effectiveRolloffMilli := lRoll, effectiveDopplerMilli := lDopp }
  else
    let sRoll : Nat := (clampInt srcRolloffMilli 0 10000).toNat
    let sDopp : Nat := (clampInt srcDopplerMilli 0 10000).toNat
    let effRoll : Nat := if sRoll == 0 then lRoll else min ((lRoll * sRoll) / 1000) 10000
    let effDopp : Nat := if sDopp == 0 then lDopp else min ((lDopp * sDopp) / 1000) 10000
    { effectiveRolloffMilli := effRoll, effectiveDopplerMilli := effDopp }

theorem computeEaxSource3dFactors_bounds
    (listenerRolloffMilli srcRolloffMilli listenerDopplerMilli srcDopplerMilli : Int)
    (activeVer : Nat) :
    let r := computeEaxSource3dFactors listenerRolloffMilli srcRolloffMilli
               listenerDopplerMilli srcDopplerMilli activeVer
    r.effectiveRolloffMilli ≤ 10000 ∧ r.effectiveDopplerMilli ≤ 10000 := by
  unfold computeEaxSource3dFactors
  simp only
  have hR := clampInt_bounds listenerRolloffMilli 0 10000 (by omega)
  have hD := clampInt_bounds listenerDopplerMilli 0 10000 (by omega)
  split
  · dsimp only; exact ⟨by omega, by omega⟩
  · dsimp only; constructor <;> (split <;> omega)

theorem computeEaxSource3dFactors_eax2_keeps_listener
    (listenerRolloffMilli srcRolloffMilli listenerDopplerMilli srcDopplerMilli : Int) :
    computeEaxSource3dFactors listenerRolloffMilli srcRolloffMilli
      listenerDopplerMilli srcDopplerMilli 2 =
    ⟨(clampInt listenerRolloffMilli 0 10000).toNat, (clampInt listenerDopplerMilli 0 10000).toNat⟩ := by
  unfold computeEaxSource3dFactors
  have h2 : (2 : Nat) < 3 := by omega
  simp [h2]

/-- EAX 5.0 2D 8-speaker level mix (`EAXSOURCE_SPEAKERLEVELS`) -> stereo `(gainMilli, panMilli)`. -/
structure Eax50SpeakerMixFlat where
  gainMilli : Nat
  panMilli : Int
  deriving Repr, DecidableEq

def computeEax50SpeakerGainPanMilli
    (flMb frMb cMb lfeMb rlMb rrMb slMb srMb : Int) : Eax50SpeakerMixFlat :=
  let gFL := mbToGainMilli (clampInt flMb (-10000) 0) 1000
  let gFR := mbToGainMilli (clampInt frMb (-10000) 0) 1000
  let gC  := mbToGainMilli (clampInt cMb (-10000) 0) 1000
  let gLfe := mbToGainMilli (clampInt lfeMb (-10000) 0) 1000
  let gRL := mbToGainMilli (clampInt rlMb (-10000) 0) 1000
  let gRR := mbToGainMilli (clampInt rrMb (-10000) 0) 1000
  let gSL := mbToGainMilli (clampInt slMb (-10000) 0) 1000
  let gSR := mbToGainMilli (clampInt srMb (-10000) 0) 1000
  let centerHalf := (gC * 707 + gLfe * 500) / 1000
  let leftSum := gFL + (gRL * 707 + gSL * 707) / 1000 + centerHalf
  let rightSum := gFR + (gRR * 707 + gSR * 707) / 1000 + centerHalf
  let maxLR := max leftSum rightSum
  let gainM := min maxLR 1000
  let total := leftSum + rightSum
  let panM : Int :=
    if total == 0 then 0
    else if rightSum ≥ leftSum then
      Int.ofNat (((rightSum - leftSum) * 1000) / total)
    else
      -(Int.ofNat (((leftSum - rightSum) * 1000) / total))
  { gainMilli := gainM, panMilli := clampInt panM (-1000) 1000 }

theorem computeEax50SpeakerGainPanMilli_bounds
    (flMb frMb cMb lfeMb rlMb rrMb slMb srMb : Int) :
    let m := computeEax50SpeakerGainPanMilli flMb frMb cMb lfeMb rlMb rrMb slMb srMb
    m.gainMilli ≤ 1000 ∧ (-1000 : Int) ≤ m.panMilli ∧ m.panMilli ≤ 1000 := by
  unfold computeEax50SpeakerGainPanMilli
  dsimp only
  have hp := clampInt_bounds
    (if (mbToGainMilli (clampInt flMb (-10000) 0) 1000 +
          (mbToGainMilli (clampInt rlMb (-10000) 0) 1000 * 707 +
           mbToGainMilli (clampInt slMb (-10000) 0) 1000 * 707) / 1000 +
          (mbToGainMilli (clampInt cMb (-10000) 0) 1000 * 707 +
           mbToGainMilli (clampInt lfeMb (-10000) 0) 1000 * 500) / 1000 +
         (mbToGainMilli (clampInt frMb (-10000) 0) 1000 +
          (mbToGainMilli (clampInt rrMb (-10000) 0) 1000 * 707 +
           mbToGainMilli (clampInt srMb (-10000) 0) 1000 * 707) / 1000 +
          (mbToGainMilli (clampInt cMb (-10000) 0) 1000 * 707 +
           mbToGainMilli (clampInt lfeMb (-10000) 0) 1000 * 500) / 1000) == 0)
     then 0
     else if (mbToGainMilli (clampInt frMb (-10000) 0) 1000 +
               (mbToGainMilli (clampInt rrMb (-10000) 0) 1000 * 707 +
                mbToGainMilli (clampInt srMb (-10000) 0) 1000 * 707) / 1000 +
               (mbToGainMilli (clampInt cMb (-10000) 0) 1000 * 707 +
                mbToGainMilli (clampInt lfeMb (-10000) 0) 1000 * 500) / 1000) ≥
             (mbToGainMilli (clampInt flMb (-10000) 0) 1000 +
               (mbToGainMilli (clampInt rlMb (-10000) 0) 1000 * 707 +
                mbToGainMilli (clampInt slMb (-10000) 0) 1000 * 707) / 1000 +
               (mbToGainMilli (clampInt cMb (-10000) 0) 1000 * 707 +
                mbToGainMilli (clampInt lfeMb (-10000) 0) 1000 * 500) / 1000)
     then Int.ofNat (((mbToGainMilli (clampInt frMb (-10000) 0) 1000 +
               (mbToGainMilli (clampInt rrMb (-10000) 0) 1000 * 707 +
                mbToGainMilli (clampInt srMb (-10000) 0) 1000 * 707) / 1000 +
               (mbToGainMilli (clampInt cMb (-10000) 0) 1000 * 707 +
                mbToGainMilli (clampInt lfeMb (-10000) 0) 1000 * 500) / 1000 -
             (mbToGainMilli (clampInt flMb (-10000) 0) 1000 +
               (mbToGainMilli (clampInt rlMb (-10000) 0) 1000 * 707 +
                mbToGainMilli (clampInt slMb (-10000) 0) 1000 * 707) / 1000 +
               (mbToGainMilli (clampInt cMb (-10000) 0) 1000 * 707 +
                mbToGainMilli (clampInt lfeMb (-10000) 0) 1000 * 500) / 1000)) * 1000) /
            (mbToGainMilli (clampInt flMb (-10000) 0) 1000 +
               (mbToGainMilli (clampInt rlMb (-10000) 0) 1000 * 707 +
                mbToGainMilli (clampInt slMb (-10000) 0) 1000 * 707) / 1000 +
               (mbToGainMilli (clampInt cMb (-10000) 0) 1000 * 707 +
                mbToGainMilli (clampInt lfeMb (-10000) 0) 1000 * 500) / 1000 +
             (mbToGainMilli (clampInt frMb (-10000) 0) 1000 +
               (mbToGainMilli (clampInt rrMb (-10000) 0) 1000 * 707 +
                mbToGainMilli (clampInt srMb (-10000) 0) 1000 * 707) / 1000 +
               (mbToGainMilli (clampInt cMb (-10000) 0) 1000 * 707 +
                mbToGainMilli (clampInt lfeMb (-10000) 0) 1000 * 500) / 1000)))
     else -(Int.ofNat (((mbToGainMilli (clampInt flMb (-10000) 0) 1000 +
               (mbToGainMilli (clampInt rlMb (-10000) 0) 1000 * 707 +
                mbToGainMilli (clampInt slMb (-10000) 0) 1000 * 707) / 1000 +
               (mbToGainMilli (clampInt cMb (-10000) 0) 1000 * 707 +
                mbToGainMilli (clampInt lfeMb (-10000) 0) 1000 * 500) / 1000 -
             (mbToGainMilli (clampInt frMb (-10000) 0) 1000 +
               (mbToGainMilli (clampInt rrMb (-10000) 0) 1000 * 707 +
                mbToGainMilli (clampInt srMb (-10000) 0) 1000 * 707) / 1000 +
               (mbToGainMilli (clampInt cMb (-10000) 0) 1000 * 707 +
                mbToGainMilli (clampInt lfeMb (-10000) 0) 1000 * 500) / 1000)) * 1000) /
            (mbToGainMilli (clampInt flMb (-10000) 0) 1000 +
               (mbToGainMilli (clampInt rlMb (-10000) 0) 1000 * 707 +
                mbToGainMilli (clampInt slMb (-10000) 0) 1000 * 707) / 1000 +
               (mbToGainMilli (clampInt cMb (-10000) 0) 1000 * 707 +
                mbToGainMilli (clampInt lfeMb (-10000) 0) 1000 * 500) / 1000 +
             (mbToGainMilli (clampInt frMb (-10000) 0) 1000 +
               (mbToGainMilli (clampInt rrMb (-10000) 0) 1000 * 707 +
                mbToGainMilli (clampInt srMb (-10000) 0) 1000 * 707) / 1000 +
               (mbToGainMilli (clampInt cMb (-10000) 0) 1000 * 707 +
                mbToGainMilli (clampInt lfeMb (-10000) 0) 1000 * 500) / 1000)))))
    (-1000) 1000 (by omega)
  exact ⟨Nat.min_le_right _ _, hp.1, hp.2⟩

theorem computeEax50SpeakerGainPanMilli_all_muted :
    computeEax50SpeakerGainPanMilli (-10000) (-10000) (-10000) (-10000) (-10000) (-10000) (-10000) (-10000) = ⟨0, 0⟩ := by
  unfold computeEax50SpeakerGainPanMilli
  have hcM : clampInt (-10000) (-10000) 0 = -10000 := by decide
  have hmM : mbToGainMilli (-10000) 1000 = 0 := mbToGainMilli_mute (-10000) 1000 (by omega)
  simp only [hcM, hmM]
  decide

theorem computeEax50SpeakerGainPanMilli_balanced_stereo :
    computeEax50SpeakerGainPanMilli 0 0 (-10000) (-10000) (-10000) (-10000) (-10000) (-10000) = ⟨1000, 0⟩ := by
  unfold computeEax50SpeakerGainPanMilli
  have hc0 : clampInt 0 (-10000) 0 = 0 := by decide
  have hcM : clampInt (-10000) (-10000) 0 = -10000 := by decide
  have hm0 : mbToGainMilli 0 1000 = 1000 := by rw [mbToGainMilli_zero]; decide
  have hmM : mbToGainMilli (-10000) 1000 = 0 := mbToGainMilli_mute (-10000) 1000 (by omega)
  simp only [hc0, hcM, hm0, hmM]
  decide

/-- Independent L/R bus attenuation combination for DirectSound secondary + primary `SetPan`.
    Unlike algebraic `secPanMb + priPanMb` (which falsely cancels `-10000 + +10000 = 0`),
    each pan independently attenuates its opposite channel in mB, producing exact
    `(gainScaleMilli ∈ [0, 1000], panMilli ∈ [-1000, 1000])`. -/
def combineDsPanGainMilli (secPanMb priPanMb : Int) : Eax50SpeakerMixFlat :=
  let sp := clampInt secPanMb (-10000) 10000
  let pp := clampInt priPanMb (-10000) 10000
  let sL : Int := if sp > 0 then -sp else 0
  let sR : Int := if sp < 0 then sp else 0
  let pL : Int := if pp > 0 then -pp else 0
  let pR : Int := if pp < 0 then pp else 0
  let totL := clampInt (sL + pL) (-10000) 0
  let totR := clampInt (sR + pR) (-10000) 0
  let gL := mbToGainMilli totL 1000
  let gR := mbToGainMilli totR 1000
  let peak := max gL gR
  if peak == 0 then
    { gainMilli := 0, panMilli := 0 }
  else if gR < gL then
    let ratio := (gR * 1000) / gL
    let pMag := if ratio ≤ 1000 then 1000 - ratio else 0
    { gainMilli := min peak 1000, panMilli := clampInt (-(Int.ofNat pMag)) (-1000) 1000 }
  else if gL < gR then
    let ratio := (gL * 1000) / gR
    let pMag := if ratio ≤ 1000 then 1000 - ratio else 0
    { gainMilli := min peak 1000, panMilli := clampInt (Int.ofNat pMag) (-1000) 1000 }
  else
    { gainMilli := min peak 1000, panMilli := 0 }

private theorem combineDsPan_core_bounds (gL gR : Nat) :
    let peak := max gL gR
    let m : Eax50SpeakerMixFlat :=
      if peak == 0 then
        { gainMilli := 0, panMilli := 0 }
      else if gR < gL then
        let ratio := (gR * 1000) / gL
        let pMag := if ratio ≤ 1000 then 1000 - ratio else 0
        { gainMilli := min peak 1000, panMilli := clampInt (-(Int.ofNat pMag)) (-1000) 1000 }
      else if gL < gR then
        let ratio := (gL * 1000) / gR
        let pMag := if ratio ≤ 1000 then 1000 - ratio else 0
        { gainMilli := min peak 1000, panMilli := clampInt (Int.ofNat pMag) (-1000) 1000 }
      else
        { gainMilli := min peak 1000, panMilli := 0 }
    m.gainMilli ≤ 1000 ∧ -1000 ≤ m.panMilli ∧ m.panMilli ≤ 1000 := by
  dsimp only
  split
  · dsimp; omega
  · split
    · dsimp only
      exact ⟨Nat.min_le_right _ _, (clampInt_bounds _ (-1000) 1000 (by omega)).1,
             (clampInt_bounds _ (-1000) 1000 (by omega)).2⟩
    · split
      · dsimp only
        exact ⟨Nat.min_le_right _ _, (clampInt_bounds _ (-1000) 1000 (by omega)).1,
               (clampInt_bounds _ (-1000) 1000 (by omega)).2⟩
      · exact ⟨Nat.min_le_right _ _, by dsimp; omega, by dsimp; omega⟩

theorem combineDsPanGainMilli_bounds (secPanMb priPanMb : Int) :
    let m := combineDsPanGainMilli secPanMb priPanMb
    m.gainMilli ≤ 1000 ∧ -1000 ≤ m.panMilli ∧ m.panMilli ≤ 1000 := by
  unfold combineDsPanGainMilli
  exact combineDsPan_core_bounds _ _

theorem combineDsPanGainMilli_opposite_extremes_mute :
    combineDsPanGainMilli (-10000) 10000 = ⟨0, 0⟩ := by
  unfold combineDsPanGainMilli
  have h1 : clampInt (-10000) (-10000) 10000 = -10000 := by decide
  have h2 : clampInt 10000 (-10000) 10000 = 10000 := by decide
  have h3 : clampInt (-10000) (-10000) 0 = -10000 := by decide
  have hm : mbToGainMilli (-10000) 1000 = 0 := mbToGainMilli_mute (-10000) 1000 (by omega)
  simp only [h1, h2]
  have ha : (0 : Int) + -10000 = -10000 := by decide
  have hb : (-10000 : Int) + 0 = -10000 := by decide
  simp only [show ¬ ((-10000 : Int) > 0) by decide, show ((-10000 : Int) < 0) by decide,
             show ((10000 : Int) > 0) by decide, show ¬ ((10000 : Int) < 0) by decide,
             ↓reduceIte, ha, hb, h3, hm]
  decide

theorem combineDsPanGainMilli_center_unity :
    combineDsPanGainMilli 0 0 = ⟨1000, 0⟩ := by
  unfold combineDsPanGainMilli
  have h0 : clampInt 0 (-10000) 10000 = 0 := by decide
  have h00 : clampInt 0 (-10000) 0 = 0 := by decide
  have hm : mbToGainMilli 0 1000 = 1000 := by rw [mbToGainMilli_zero]; decide
  simp only [h0, show ¬ ((0 : Int) > 0) by decide,
             ↓reduceIte, Int.add_zero, h00, hm]
  decide

end DxcaCore.EaxSessionLowering
