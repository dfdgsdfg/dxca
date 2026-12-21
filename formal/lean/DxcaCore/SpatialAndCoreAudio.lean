import DxcaCore.EfxSchema

/-!
# Formal 3D Spatial, Multichannel Fold-Down & CoreAudio AUHAL Lowering (`DxcaCore.SpatialAndCoreAudio`)

Single Source of Truth (SSOT) for Phase S2 semantic lowering:
- Left-handed (DirectSound3D / X3DAudio) <-> Right-handed (OpenAL / MixerRt) Z-axis flip
  (involution, Euclidean distance preservation, orientation dot-product preservation)
- OpenAL / DirectSound3D 7 distance attenuation models (clamping, unity laws, monotonicity)
- Doppler pitch-ratio stability clamping (`[0.125x, 4.0x]`, zero-velocity unity)
- ITU-R BS.775 multichannel -> stereo fold-down weights (Quad/5.1/6.1/7.1 peak-safe sum <= 1000,
  non-zero Center & LFE preservation)
- CoreAudio `AUHAL` sample-rate & period negotiation (including Bluetooth pop-guard >= 512 frames)
- Focus-loss attenuation monotonicity, WASAPI stereo gain/pan, and XACT pitch/gain clamping.
-/

namespace DxcaCore.SpatialAndCoreAudio

open DxcaCore.EfxSchema

/-- Integer 3D vector for exact coordinate handedness proofs. -/
structure Vec3i where
  x : Int
  y : Int
  z : Int
  deriving Repr, DecidableEq

/-- LH <-> RH Z-axis flip scalar primitive. -/
def flipZScalar (z : Int) : Int := -z

/-- LH <-> RH 3D vector flip. -/
def flipZ (v : Vec3i) : Vec3i :=
  { x := v.x, y := v.y, z := flipZScalar v.z }

def dot3i (a b : Vec3i) : Int :=
  a.x * b.x + a.y * b.y + a.z * b.z

def distSq3i (a b : Vec3i) : Int :=
  let dx := a.x - b.x
  let dy := a.y - b.y
  let dz := a.z - b.z
  dx * dx + dy * dy + dz * dz

theorem flipZ_involutive (v : Vec3i) : flipZ (flipZ v) = v := by
  cases v with
  | mk x y z =>
    unfold flipZ flipZScalar
    simp

theorem flipZ_preserves_dot (a b : Vec3i) : dot3i (flipZ a) (flipZ b) = dot3i a b := by
  cases a with
  | mk ax ay az =>
    cases b with
    | mk bx by_ bz =>
      unfold flipZ flipZScalar dot3i
      simp only [Int.neg_mul_neg]

theorem flipZ_preserves_distSq (a b : Vec3i) : distSq3i (flipZ a) (flipZ b) = distSq3i a b := by
  cases a with
  | mk ax ay az =>
    cases b with
    | mk bx by_ bz =>
      unfold flipZ flipZScalar distSq3i
      simp only
      have hz : (-az - -bz) * (-az - -bz) = (az - bz) * (az - bz) := by
        have hneg : -az - -bz = -(az - bz) := by omega
        rw [hneg, Int.neg_mul_neg]
      omega

/-- Clamps distance (in millimeters) according to the 7 OpenAL/DS3D distance models:
    0=None, 1=Inverse, 2=InverseClamped, 3=Linear, 4=LinearClamped, 5=Exponent, 6=ExponentClamped. -/
def clampDistForModel (model distMm refMm maxMm : Nat) : Nat :=
  let refEff := max refMm 1
  let maxEff := max maxMm refEff
  if model == 2 || model == 4 || model == 6 then
    clampNat distMm refEff maxEff
  else if model == 3 then
    min distMm maxEff
  else if model == 5 then
    max distMm 1
  else
    distMm

theorem clampDistForModel_clamped_bounds (model distMm refMm maxMm : Nat)
    (hClamped : model = 2 ∨ model = 4 ∨ model = 6) :
    max refMm 1 ≤ clampDistForModel model distMm refMm maxMm ∧
    clampDistForModel model distMm refMm maxMm ≤ max maxMm (max refMm 1) := by
  unfold clampDistForModel
  rcases hClamped with rfl | rfl | rfl <;>
    (simp only [BEq.refl, Bool.true_or, Bool.or_true, ↓reduceIte];
     exact clampNat_bounds distMm (max refMm 1) (max maxMm (max refMm 1)) (by omega))

theorem clampDistForModel_mono (model d1 d2 refMm maxMm : Nat) (h : d1 ≤ d2) :
    clampDistForModel model d1 refMm maxMm ≤ clampDistForModel model d2 refMm maxMm := by
  unfold clampDistForModel
  dsimp only
  split
  · exact clampNat_mono d1 d2 (max refMm 1) (max maxMm (max refMm 1)) (by omega) h
  · split
    · omega
    · split <;> omega

/-- Fixed-point distance attenuation gain in milli-units (`1000 = 1.0x`) for
    None(0), Inverse(1), InverseClamped(2), Linear(3), LinearClamped(4).
    (Exponent models 5/6 use `clampDistForModel` + continuous `pow` in C++). -/
def computeDistanceGainMilli (model distMm refMm maxMm rolloffMilli : Nat) : Nat :=
  if model == 0 || rolloffMilli == 0 then
    1000
  else
    let refEff := max refMm 1
    let maxEff := max maxMm refEff
    let d := clampDistForModel model distMm refMm maxMm
    if model == 1 || model == 2 then
      if d ≤ refEff then
        let sub := (rolloffMilli * (refEff - d)) / 1000
        if sub ≥ refEff then 1000
        else
          let denom := refEff - sub
          if denom == 0 then 1000 else min ((refEff * 1000) / denom) 16000
      else
        let denom := refEff * 1000 + rolloffMilli * (d - refEff)
        (refEff * 1000000) / denom
    else if model == 3 || model == 4 then
      if maxEff ≤ refEff then
        1000
      else if d ≤ refEff then
        1000
      else
        let span := maxEff - refEff
        let atten := (rolloffMilli * (d - refEff)) / span
        if atten ≥ 1000 then 0 else 1000 - atten
    else
      1000

theorem distanceGain_none_unity (distMm refMm maxMm rolloffMilli : Nat) :
    computeDistanceGainMilli 0 distMm refMm maxMm rolloffMilli = 1000 := by
  unfold computeDistanceGainMilli
  simp

theorem distanceGain_zero_rolloff_unity (model distMm refMm maxMm : Nat) :
    computeDistanceGainMilli model distMm refMm maxMm 0 = 1000 := by
  unfold computeDistanceGainMilli
  simp

theorem distanceGain_linear_bounded (distMm refMm maxMm rolloffMilli : Nat) :
    computeDistanceGainMilli 3 distMm refMm maxMm rolloffMilli ≤ 1000 ∧
    computeDistanceGainMilli 4 distMm refMm maxMm rolloffMilli ≤ 1000 := by
  constructor <;>
  · unfold computeDistanceGainMilli
    by_cases hr : rolloffMilli = 0
    · simp [hr]
    · have hrb : (rolloffMilli == 0) = false := by simp [hr]
      simp only [hrb, (by decide : (3 == 0 || false) = false),
                 (by decide : (4 == 0 || false) = false),
                 (by decide : (3 == 1 || 3 == 2) = false),
                 (by decide : (4 == 1 || 4 == 2) = false),
                 (by decide : (3 == 3 || 3 == 4) = true),
                 (by decide : (4 == 3 || 4 == 4) = true),
                 Bool.false_eq_true, ↓reduceIte]
      split
      · omega
      · split
        · omega
        · split
          · omega
          · exact Nat.sub_le 1000 _

theorem distanceGain_linear_clamped_antitone (d1 d2 refMm maxMm rolloffMilli : Nat) (h : d1 ≤ d2) :
    computeDistanceGainMilli 4 d2 refMm maxMm rolloffMilli ≤
    computeDistanceGainMilli 4 d1 refMm maxMm rolloffMilli := by
  unfold computeDistanceGainMilli
  by_cases hr : rolloffMilli = 0
  · simp [hr]
  · have hrb : (rolloffMilli == 0) = false := by simp [hr]
    simp only [hrb, (by decide : (4 == 0 || false) = false),
               (by decide : (4 == 1 || 4 == 2) = false),
               (by decide : (4 == 3 || 4 == 4) = true),
               Bool.false_eq_true, ↓reduceIte]
    have hd : clampDistForModel 4 d1 refMm maxMm ≤ clampDistForModel 4 d2 refMm maxMm :=
      clampDistForModel_mono 4 d1 d2 refMm maxMm h
    by_cases hSpan : max maxMm (max refMm 1) ≤ max refMm 1
    · simp [hSpan]
    · simp only [hSpan, ↓reduceIte]
      by_cases h1 : clampDistForModel 4 d1 refMm maxMm ≤ max refMm 1
      · by_cases h2 : clampDistForModel 4 d2 refMm maxMm ≤ max refMm 1
        · simp [h1, h2]
        · simp only [h1, h2, ↓reduceIte]
          split
          · omega
          · exact Nat.sub_le 1000 _
      · have h2 : ¬ (clampDistForModel 4 d2 refMm maxMm ≤ max refMm 1) := by omega
        simp only [h1, h2, ↓reduceIte]
        have hSub : clampDistForModel 4 d1 refMm maxMm - max refMm 1 ≤
                    clampDistForModel 4 d2 refMm maxMm - max refMm 1 := by omega
        have hMul := Nat.mul_le_mul_left rolloffMilli hSub
        have hDiv := Nat.div_le_div_right (c := max maxMm (max refMm 1) - max refMm 1) hMul
        split <;> split <;> omega

theorem distanceGain_inverse_clamped_le_unity (distMm refMm maxMm rolloffMilli : Nat) :
    computeDistanceGainMilli 2 distMm refMm maxMm rolloffMilli ≤ 1000 := by
  unfold computeDistanceGainMilli
  by_cases hr : rolloffMilli = 0
  · simp [hr]
  · have hrb : (rolloffMilli == 0) = false := by simp [hr]
    simp only [hrb, (by decide : (2 == 0 || false) = false),
               (by decide : (2 == 1 || 2 == 2) = true),
               Bool.false_eq_true, ↓reduceIte]
    have hGe := (clampDistForModel_clamped_bounds 2 distMm refMm maxMm (Or.inl rfl)).1
    by_cases hEq : clampDistForModel 2 distMm refMm maxMm ≤ max refMm 1
    · have hSame : clampDistForModel 2 distMm refMm maxMm = max refMm 1 := by omega
      have hNotGe : ¬ (0 ≥ max refMm 1) := by omega
      have hNe0 : (max refMm 1 == 0) = false := by simp
      simp only [hSame, Nat.le_refl, ↓reduceIte, Nat.sub_self, Nat.mul_zero, Nat.zero_div,
                 hNotGe, Nat.sub_zero, hNe0, Bool.false_eq_true]
      have hDiv : (max refMm 1 * 1000) / max refMm 1 = 1000 :=
        Nat.mul_div_cancel_left 1000 (by omega)
      omega
    · simp only [hEq, ↓reduceIte]
      have hDen : max refMm 1 * 1000 ≤
                  max refMm 1 * 1000 + rolloffMilli * (clampDistForModel 2 distMm refMm maxMm - max refMm 1) :=
        Nat.le_add_right _ _
      have hPos : 0 < max refMm 1 * 1000 := by omega
      have hDiv := Nat.div_le_div_left (a := max refMm 1 * 1000000) hDen hPos
      have hExact : (max refMm 1 * 1000000) / (max refMm 1 * 1000) = 1000 := by
        have hEq1 : max refMm 1 * 1000000 = (max refMm 1 * 1000) * 1000 := by omega
        rw [hEq1]
        exact Nat.mul_div_cancel_left 1000 hPos
      omega

theorem distanceGain_inverse_clamped_antitone (d1 d2 refMm maxMm rolloffMilli : Nat) (h : d1 ≤ d2) :
    computeDistanceGainMilli 2 d2 refMm maxMm rolloffMilli ≤
    computeDistanceGainMilli 2 d1 refMm maxMm rolloffMilli := by
  unfold computeDistanceGainMilli
  by_cases hr : rolloffMilli = 0
  · simp [hr]
  · have hrb : (rolloffMilli == 0) = false := by simp [hr]
    simp only [hrb, (by decide : (2 == 0 || false) = false),
               (by decide : (2 == 1 || 2 == 2) = true),
               Bool.false_eq_true, ↓reduceIte]
    have hd := clampDistForModel_mono 2 d1 d2 refMm maxMm h
    have hGe1 := (clampDistForModel_clamped_bounds 2 d1 refMm maxMm (Or.inl rfl)).1
    have hGe2 := (clampDistForModel_clamped_bounds 2 d2 refMm maxMm (Or.inl rfl)).1
    have hPos : 0 < max refMm 1 * 1000 := by omega
    by_cases h1 : clampDistForModel 2 d1 refMm maxMm ≤ max refMm 1
    · have hSame1 : clampDistForModel 2 d1 refMm maxMm = max refMm 1 := by omega
      have hNotGe : ¬ (0 ≥ max refMm 1) := by omega
      have hNe0 : (max refMm 1 == 0) = false := by simp
      have hDiv1 : (max refMm 1 * 1000) / max refMm 1 = 1000 :=
        Nat.mul_div_cancel_left 1000 (by omega)
      simp only [hSame1, Nat.le_refl, ↓reduceIte, Nat.sub_self, Nat.mul_zero, Nat.zero_div,
                 hNotGe, Nat.sub_zero, hNe0, Bool.false_eq_true, hDiv1]
      by_cases h2 : clampDistForModel 2 d2 refMm maxMm ≤ max refMm 1
      · have hSame2 : clampDistForModel 2 d2 refMm maxMm = max refMm 1 := by omega
        simp only [hSame2, Nat.le_refl, ↓reduceIte, Nat.sub_self, Nat.mul_zero, Nat.zero_div,
                   hNotGe, Nat.sub_zero, hNe0, Bool.false_eq_true, hDiv1]
      · simp only [h2, ↓reduceIte]
        have hDen : max refMm 1 * 1000 ≤
                    max refMm 1 * 1000 + rolloffMilli * (clampDistForModel 2 d2 refMm maxMm - max refMm 1) :=
          Nat.le_add_right _ _
        have hDiv := Nat.div_le_div_left (a := max refMm 1 * 1000000) hDen hPos
        have hExact : (max refMm 1 * 1000000) / (max refMm 1 * 1000) = 1000 := by
          have hEq1 : max refMm 1 * 1000000 = (max refMm 1 * 1000) * 1000 := by omega
          rw [hEq1]
          exact Nat.mul_div_cancel_left 1000 hPos
        omega
    · have h2 : ¬ (clampDistForModel 2 d2 refMm maxMm ≤ max refMm 1) := by omega
      simp only [h1, h2, ↓reduceIte]
      have hSub : clampDistForModel 2 d1 refMm maxMm - max refMm 1 ≤
                  clampDistForModel 2 d2 refMm maxMm - max refMm 1 := by omega
      have hMul := Nat.mul_le_mul_left rolloffMilli hSub
      have hDen : max refMm 1 * 1000 + rolloffMilli * (clampDistForModel 2 d1 refMm maxMm - max refMm 1) ≤
                  max refMm 1 * 1000 + rolloffMilli * (clampDistForModel 2 d2 refMm maxMm - max refMm 1) := by omega
      exact Nat.div_le_div_left (a := max refMm 1 * 1000000) hDen (Nat.lt_of_lt_of_le hPos (Nat.le_add_right _ _))

/-- Clamped Doppler pitch ratio in milli-units (`[125, 4000]`, i.e., `[0.125x, 4.0x]`).
    Velocities `vLMmS`, `vSMmS` and `effSpeedMmS` are in mm/s; `dopplerFactorMilli` in 1/1000. -/
def computeDopplerPitchMilli (effSpeedMmS dopplerFactorMilli vLMmS vSMmS : Int) : Nat :=
  if dopplerFactorMilli ≤ 0 || effSpeedMmS ≤ 1000 then
    1000
  else
    let speedN : Nat := effSpeedMmS.toNat
    let factorN : Nat := dopplerFactorMilli.toNat
    let effFactor : Nat := max factorN 10
    let maxV : Int := Int.ofNat ((speedN * 950) / effFactor)
    let cL : Int := clampInt vLMmS (-maxV) maxV
    let cS : Int := clampInt vSMmS (-maxV) maxV
    let speedMilli : Int := Int.ofNat speedN * 1000
    let numI : Int := speedMilli - Int.ofNat factorN * cL
    let denI : Int := speedMilli - Int.ofNat factorN * cS
    if denI ≤ 1000 then
      4000
    else if numI ≤ 0 then
      125
    else
      let ratio : Nat := (numI.toNat * 1000) / denI.toNat
      clampNat ratio 125 4000

theorem dopplerPitch_bounds (effSpeedMmS dopplerFactorMilli vLMmS vSMmS : Int) :
    125 ≤ computeDopplerPitchMilli effSpeedMmS dopplerFactorMilli vLMmS vSMmS ∧
    computeDopplerPitchMilli effSpeedMmS dopplerFactorMilli vLMmS vSMmS ≤ 4000 := by
  unfold computeDopplerPitchMilli
  split
  · omega
  · dsimp only
    split
    · omega
    · split
      · omega
      · exact clampNat_bounds _ 125 4000 (by omega)

theorem dopplerPitch_zero_factor_unity (effSpeedMmS vLMmS vSMmS : Int)
    (hZero : dopplerFactorMilli ≤ 0) :
    computeDopplerPitchMilli effSpeedMmS dopplerFactorMilli vLMmS vSMmS = 1000 := by
  unfold computeDopplerPitchMilli
  simp [hZero]

theorem dopplerPitch_zero_vel_unity (effSpeedMmS dopplerFactorMilli : Int) :
    computeDopplerPitchMilli effSpeedMmS dopplerFactorMilli 0 0 = 1000 := by
  unfold computeDopplerPitchMilli
  by_cases h1 : dopplerFactorMilli ≤ 0
  · simp [h1]
  · by_cases h2 : effSpeedMmS ≤ 1000
    · simp [h1, h2]
    · simp only [h1, h2, Bool.false_or, decide_false, Bool.false_eq_true, ↓reduceIte]
      have hClamp0 : ∀ (n : Nat), clampInt 0 (-Int.ofNat n) (Int.ofNat n) = 0 := by
        intro n; unfold clampInt
        have ha : ¬ ((0 : Int) < -Int.ofNat n) := by simp only [Int.ofNat_eq_natCast]; omega
        have hb : ¬ ((0 : Int) > Int.ofNat n) := by simp only [Int.ofNat_eq_natCast]; omega
        simp only [ha, hb, ↓reduceIte]
      rw [hClamp0]
      simp only [Int.mul_zero, Int.sub_zero]
      have hDenPos : ¬ (Int.ofNat effSpeedMmS.toNat * 1000 ≤ 1000) := by
        simp only [Int.ofNat_eq_natCast]; omega
      have hNumPos : ¬ (Int.ofNat effSpeedMmS.toNat * 1000 ≤ 0) := by
        simp only [Int.ofNat_eq_natCast]; omega
      simp only [hDenPos, hNumPos, ↓reduceIte]
      have hToNat : (Int.ofNat effSpeedMmS.toNat * 1000).toNat = effSpeedMmS.toNat * 1000 := by
        simp only [Int.ofNat_eq_natCast]; omega
      rw [hToNat]
      have hPos : 0 < effSpeedMmS.toNat * 1000 := by omega
      have hDiv : (effSpeedMmS.toNat * 1000 * 1000) / (effSpeedMmS.toNat * 1000) = 1000 :=
        Nat.mul_div_cancel_left 1000 hPos
      rw [hDiv]
      decide

/-- Peak-normalized ITU-R BS.775 multichannel -> stereo downmix weights in nano-units (`1e-9`).
    Sum of all active weights per output channel is guaranteed `≤ 1000000000` (zero clipping)
    with `< 1e-9` precision (IEEE-754 float-exact against double-precision ITU-R BS.775 reference). -/
structure DownmixWeightsFlat where
  frontNano : Nat
  centerNano : Nat
  lfeNano : Nat
  rearNano : Nat
  sideNano : Nat
  backCenterNano : Nat
  deriving Repr, DecidableEq

def lookupDownmixWeights (channels : Nat) : DownmixWeightsFlat :=
  if channels == 4 then
    { frontNano := 585786437, centerNano := 0, lfeNano := 0, rearNano := 414213562, sideNano := 0, backCenterNano := 0 }
  else if channels == 6 then
    { frontNano := 361766548, centerNano := 255807579, lfeNano := 126618292, rearNano := 255807579, sideNano := 0, backCenterNano := 0 }
  else if channels == 7 then
    { frontNano := 327106663, centerNano := 231299340, lfeNano := 114487332, rearNano := 0, sideNano := 163553331, backCenterNano := 163553331 }
  else if channels == 8 then
    { frontNano := 306352504, centerNano := 216623933, lfeNano := 107223376, rearNano := 216623933, sideNano := 153176252, backCenterNano := 0 }
  else
    { frontNano := 1000000000, centerNano := 0, lfeNano := 0, rearNano := 0, sideNano := 0, backCenterNano := 0 }

theorem downmixWeights_no_clip (channels : Nat) :
    let w := lookupDownmixWeights channels
    w.frontNano + w.centerNano + w.lfeNano + w.rearNano + w.sideNano + w.backCenterNano ≤ 1000000000 := by
  unfold lookupDownmixWeights
  dsimp only
  split
  · simp only; omega
  · split
    · simp only; omega
    · split
      · simp only; omega
      · split
        · simp only; omega
        · simp only; omega

theorem downmixWeights_surround_preserve_center_lfe (channels : Nat)
    (hSurround : channels = 6 ∨ channels = 7 ∨ channels = 8) :
    let w := lookupDownmixWeights channels
    w.centerNano > 0 ∧ w.lfeNano > 0 := by
  rcases hSurround with rfl | rfl | rfl <;> (unfold lookupDownmixWeights; simp)

/-- CoreAudio `AUHAL` sample-rate negotiation into `[44100, 192000]` Hz. -/
def negotiateAuhalRate (requestedRate nominalRate : Nat) : Nat :=
  if 44100 ≤ requestedRate ∧ requestedRate ≤ 192000 then
    requestedRate
  else if 44100 ≤ nominalRate ∧ nominalRate ≤ 192000 then
    nominalRate
  else
    48000

theorem negotiateAuhalRate_bounds (requestedRate nominalRate : Nat) :
    44100 ≤ negotiateAuhalRate requestedRate nominalRate ∧
    negotiateAuhalRate requestedRate nominalRate ≤ 192000 := by
  unfold negotiateAuhalRate
  split
  · omega
  · split <;> omega

/-- CoreAudio `AUHAL` period frame negotiation (`[64, 2048]`, raised to `>= 512` on Bluetooth pop-guard). -/
def negotiateAuhalPeriodFrames (requestedFrames : Nat) (btPopGuard isBluetooth : Bool) : Nat :=
  let base := if requestedFrames == 0 then 256 else clampNat requestedFrames 64 2048
  if btPopGuard && isBluetooth then max base 512 else base

theorem negotiateAuhalPeriod_bounds (requestedFrames : Nat) (btPopGuard isBluetooth : Bool) :
    64 ≤ negotiateAuhalPeriodFrames requestedFrames btPopGuard isBluetooth ∧
    negotiateAuhalPeriodFrames requestedFrames btPopGuard isBluetooth ≤ 2048 := by
  unfold negotiateAuhalPeriodFrames
  have hb := clampNat_bounds requestedFrames 64 2048 (by omega)
  cases btPopGuard <;> cases isBluetooth <;>
    (simp only [Bool.and_self, Bool.and_false, Bool.false_and, Bool.false_eq_true, ↓reduceIte];
     split <;> omega)

theorem negotiateAuhalPeriod_bt_guard (requestedFrames : Nat) :
    512 ≤ negotiateAuhalPeriodFrames requestedFrames true true := by
  unfold negotiateAuhalPeriodFrames
  simp only [Bool.and_self, ↓reduceIte]
  omega

/-- Focus-loss linear gain in milli-units: `1000 - min(focusAttenMilli, 1000)`. -/
def computeFocusGainMilli (focusAttenMilli : Nat) : Nat :=
  1000 - min focusAttenMilli 1000

theorem focusGain_bounds (focusAttenMilli : Nat) :
    computeFocusGainMilli focusAttenMilli ≤ 1000 := by
  unfold computeFocusGainMilli; omega

theorem focusGain_antitone (a1 a2 : Nat) (h : a1 ≤ a2) :
    computeFocusGainMilli a2 ≤ computeFocusGainMilli a1 := by
  unfold computeFocusGainMilli; omega

theorem focusGain_muted_at_1000 (focusAttenMilli : Nat) (h : 1000 ≤ focusAttenMilli) :
    computeFocusGainMilli focusAttenMilli = 0 := by
  unfold computeFocusGainMilli; omega

theorem focusGain_unity_at_0 :
    computeFocusGainMilli 0 = 1000 := by
  decide

/-- WASAPI stereo gain & pan lowering in milli-units (`gain ∈ [0, 1000]`, `pan ∈ [-1000, 1000]`). -/
structure WasapiGainPanFlat where
  gainMilli : Nat
  panMilli : Int
  deriving Repr, DecidableEq

def computeWasapiGainPanMilli (masterMilli peakMilli leftMilli rightMilli : Nat)
    (hasChannels singleChannel muted : Bool) : WasapiGainPanFlat :=
  let m := min masterMilli 1000
  if muted then
    { gainMilli := 0, panMilli := 0 }
  else if !hasChannels then
    { gainMilli := m, panMilli := 0 }
  else
    let p := min peakMilli 1000
    let g := (m * p) / 1000
    if singleChannel then
      { gainMilli := g, panMilli := 0 }
    else
      let l := min leftMilli 1000
      let r := min rightMilli 1000
      let lrMax := max l r
      if lrMax == 0 then
        { gainMilli := g, panMilli := 0 }
      else if r ≥ l then
        { gainMilli := g, panMilli := Int.ofNat (((r - l) * 1000) / lrMax) }
      else
        { gainMilli := g, panMilli := -Int.ofNat (((l - r) * 1000) / lrMax) }

theorem wasapiGainPan_muted_silent (masterMilli peakMilli leftMilli rightMilli : Nat)
    (hasChannels singleChannel : Bool) :
    computeWasapiGainPanMilli masterMilli peakMilli leftMilli rightMilli hasChannels singleChannel true =
    ⟨0, 0⟩ := by
  unfold computeWasapiGainPanMilli
  simp

theorem wasapiGainPan_bounds (masterMilli peakMilli leftMilli rightMilli : Nat)
    (hasChannels singleChannel muted : Bool) :
    let gp := computeWasapiGainPanMilli masterMilli peakMilli leftMilli rightMilli hasChannels singleChannel muted
    gp.gainMilli ≤ 1000 ∧ (-1000 : Int) ≤ gp.panMilli ∧ gp.panMilli ≤ 1000 := by
  unfold computeWasapiGainPanMilli
  dsimp only
  have hm : min masterMilli 1000 ≤ 1000 := by omega
  have hp : min peakMilli 1000 ≤ 1000 := by omega
  have hmul : min masterMilli 1000 * min peakMilli 1000 ≤ 1000 * 1000 := Nat.mul_le_mul hm hp
  have hg : (min masterMilli 1000 * min peakMilli 1000) / 1000 ≤ 1000 := by omega
  cases muted
  · cases hasChannels
    · simp; omega
    · cases singleChannel
      · simp only [Bool.false_eq_true, ↓reduceIte, Bool.not_true]
        by_cases hz : max (min leftMilli 1000) (min rightMilli 1000) = 0
        · simp [hz]; omega
        · have hzB : (max (min leftMilli 1000) (min rightMilli 1000) == 0) = false := by
            simp [hz]
          simp only [hzB, Bool.false_eq_true, ↓reduceIte]
          by_cases hrl : min rightMilli 1000 ≥ min leftMilli 1000
          · simp only [hrl, ↓reduceIte]
            have hDiff : min rightMilli 1000 - min leftMilli 1000 ≤
                         max (min leftMilli 1000) (min rightMilli 1000) := by omega
            have hDiv : ((min rightMilli 1000 - min leftMilli 1000) * 1000) /
                        max (min leftMilli 1000) (min rightMilli 1000) ≤ 1000 := by
              have hle := Nat.mul_le_mul_right 1000 hDiff
              have hPos : 0 < max (min leftMilli 1000) (min rightMilli 1000) := by omega
              have hD := Nat.div_le_div_right (c := max (min leftMilli 1000) (min rightMilli 1000)) hle
              rw [Nat.mul_div_cancel_left 1000 hPos] at hD
              exact hD
            have hDivI : Int.ofNat (((min rightMilli 1000 - min leftMilli 1000) * 1000) /
                         max (min leftMilli 1000) (min rightMilli 1000)) ≤ 1000 := Int.ofNat_le.mpr hDiv
            have hNonneg : (0 : Int) ≤ Int.ofNat (((min rightMilli 1000 - min leftMilli 1000) * 1000) /
                         max (min leftMilli 1000) (min rightMilli 1000)) := Int.natCast_nonneg _
            exact ⟨hg, by omega, hDivI⟩
          · simp only [hrl, ↓reduceIte]
            have hDiff : min leftMilli 1000 - min rightMilli 1000 ≤
                         max (min leftMilli 1000) (min rightMilli 1000) := by omega
            have hDiv : ((min leftMilli 1000 - min rightMilli 1000) * 1000) /
                        max (min leftMilli 1000) (min rightMilli 1000) ≤ 1000 := by
              have hle := Nat.mul_le_mul_right 1000 hDiff
              have hPos : 0 < max (min leftMilli 1000) (min rightMilli 1000) := by omega
              have hD := Nat.div_le_div_right (c := max (min leftMilli 1000) (min rightMilli 1000)) hle
              rw [Nat.mul_div_cancel_left 1000 hPos] at hD
              exact hD
            have hDivI : Int.ofNat (((min leftMilli 1000 - min rightMilli 1000) * 1000) /
                         max (min leftMilli 1000) (min rightMilli 1000)) ≤ 1000 := Int.ofNat_le.mpr hDiv
            have hNonneg : (0 : Int) ≤ Int.ofNat (((min leftMilli 1000 - min rightMilli 1000) * 1000) /
                         max (min leftMilli 1000) (min rightMilli 1000)) := Int.natCast_nonneg _
            exact ⟨hg, by omega, by omega⟩
      · simp; omega
  · simp

/-- XACT pitch cents clamp (`[-2400, 2400]` cents = `[-2, +2]` octaves -> `[0.25x, 4.0x]`). -/
def clampXactPitchCents (cents : Int) : Int :=
  clampInt cents (-2400) 2400

/-- XACT voice linear gain clamp (`[0, 4000]` milli = `[0.0, 4.0]`). -/
def clampXactGainMilli (gainMilli : Nat) : Nat :=
  min gainMilli 4000

theorem xactPitchCents_bounds (cents : Int) :
    (-2400 : Int) ≤ clampXactPitchCents cents ∧ clampXactPitchCents cents ≤ 2400 :=
  clampInt_bounds cents (-2400) 2400 (by omega)

theorem xactGainMilli_bounds (gainMilli : Nat) :
    clampXactGainMilli gainMilli ≤ 4000 := by
  unfold clampXactGainMilli; omega

end DxcaCore.SpatialAndCoreAudio
