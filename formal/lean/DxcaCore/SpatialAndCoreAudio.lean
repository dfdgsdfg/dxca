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

/-- Bit-exact IEEE-754 float32 Z-axis sign-bit flip (`bits ^^^ 0x80000000`).
    Unconditionally involutive on all 32-bit patterns with zero quantization error and zero UB. -/
def flipZFloat32Bits (bits : Nat) : Nat :=
  bits ^^^ 2147483648

theorem flipZFloat32Bits_involutive (bits : Nat) :
    flipZFloat32Bits (flipZFloat32Bits bits) = bits := by
  unfold flipZFloat32Bits
  rw [Nat.xor_assoc, Nat.xor_self, Nat.xor_zero]

/-- LH <-> RH Z-axis flip scalar primitive (for integer geometry proofs). -/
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

/-- Fixed-point distance attenuation gain in micro-units (`1000000 = 1.0x`) for
    None(0), Inverse(1), InverseClamped(2), Linear(3), LinearClamped(4).
    Inputs `(distU, refU, maxU)` are scale-invariant distance units clamped to `≤ 10^6` and
    `rolloffMicro` is in micro-units (`1000000 = 1.0`, clamped to `≤ 10^8`), so all
    intermediate products stay strictly below `10^18 < UINT64_MAX` (zero fixed-width overflow)
    with `1e-6` precision. (Exponent models 5/6 use `clampDistForModel` + `pow` in C++). -/
def computeDistanceGainMicro (model distU refU maxU rolloffMicro : Nat) : Nat :=
  if model == 0 || rolloffMicro == 0 then
    1000000
  else
    let refEff := clampNat refU 1 1000000
    let maxEff := clampNat maxU refEff 1000000
    let dRaw := clampNat distU 0 1000000
    let rEff := min rolloffMicro 100000000
    let d := clampDistForModel model dRaw refEff maxEff
    if model == 1 || model == 2 then
      if d ≤ refEff then
        let sub := rEff * (refEff - d)
        let refScaled := refEff * 1000000
        if sub ≥ refScaled then 1000000
        else
          let denom := refScaled - sub
          if denom == 0 then 1000000 else min ((refEff * 1000000000000) / denom) 16000000
      else
        let denom := refEff * 1000000 + rEff * (d - refEff)
        (refEff * 1000000000000) / denom
    else if model == 3 || model == 4 then
      if maxEff ≤ refEff then
        1000000
      else if d ≤ refEff then
        1000000
      else
        let span := maxEff - refEff
        let atten := (rEff * (d - refEff)) / span
        if atten ≥ 1000000 then 0 else 1000000 - atten
    else
      1000000

theorem distanceGain_none_unity (distU refU maxU rolloffMicro : Nat) :
    computeDistanceGainMicro 0 distU refU maxU rolloffMicro = 1000000 := by
  unfold computeDistanceGainMicro
  simp

theorem distanceGain_zero_rolloff_unity (model distU refU maxU : Nat) :
    computeDistanceGainMicro model distU refU maxU 0 = 1000000 := by
  unfold computeDistanceGainMicro
  simp

theorem distanceGain_linear_bounded (distU refU maxU rolloffMicro : Nat) :
    computeDistanceGainMicro 3 distU refU maxU rolloffMicro ≤ 1000000 ∧
    computeDistanceGainMicro 4 distU refU maxU rolloffMicro ≤ 1000000 := by
  constructor <;>
  · unfold computeDistanceGainMicro
    by_cases hr : rolloffMicro = 0
    · simp [hr]
    · have hrb : (rolloffMicro == 0) = false := by simp [hr]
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
          · exact Nat.sub_le 1000000 _

theorem distanceGain_linear_clamped_antitone (d1 d2 refU maxU rolloffMicro : Nat) (h : d1 ≤ d2) :
    computeDistanceGainMicro 4 d2 refU maxU rolloffMicro ≤
    computeDistanceGainMicro 4 d1 refU maxU rolloffMicro := by
  unfold computeDistanceGainMicro
  by_cases hr : rolloffMicro = 0
  · simp [hr]
  · have hrb : (rolloffMicro == 0) = false := by simp [hr]
    simp only [hrb, (by decide : (4 == 0 || false) = false),
               (by decide : (4 == 1 || 4 == 2) = false),
               (by decide : (4 == 3 || 4 == 4) = true),
               Bool.false_eq_true, ↓reduceIte]
    have hRaw : clampNat d1 0 1000000 ≤ clampNat d2 0 1000000 :=
      clampNat_mono d1 d2 0 1000000 (by omega) h
    have hd := clampDistForModel_mono 4 (clampNat d1 0 1000000) (clampNat d2 0 1000000)
      (clampNat refU 1 1000000) (clampNat maxU (clampNat refU 1 1000000) 1000000) hRaw
    by_cases hSpan : clampNat maxU (clampNat refU 1 1000000) 1000000 ≤ clampNat refU 1 1000000
    · simp [hSpan]
    · simp only [hSpan, ↓reduceIte]
      by_cases h1 : clampDistForModel 4 (clampNat d1 0 1000000) (clampNat refU 1 1000000)
                      (clampNat maxU (clampNat refU 1 1000000) 1000000) ≤
                    clampNat refU 1 1000000
      · by_cases h2 : clampDistForModel 4 (clampNat d2 0 1000000) (clampNat refU 1 1000000)
                        (clampNat maxU (clampNat refU 1 1000000) 1000000) ≤
                      clampNat refU 1 1000000
        · simp [h1, h2]
        · simp only [h1, h2, ↓reduceIte]
          split
          · omega
          · exact Nat.sub_le 1000000 _
      · have h2 : ¬ (clampDistForModel 4 (clampNat d2 0 1000000) (clampNat refU 1 1000000)
                       (clampNat maxU (clampNat refU 1 1000000) 1000000) ≤
                     clampNat refU 1 1000000) := by omega
        simp only [h1, h2, ↓reduceIte]
        have hSub : clampDistForModel 4 (clampNat d1 0 1000000) (clampNat refU 1 1000000)
                      (clampNat maxU (clampNat refU 1 1000000) 1000000) -
                    clampNat refU 1 1000000 ≤
                    clampDistForModel 4 (clampNat d2 0 1000000) (clampNat refU 1 1000000)
                      (clampNat maxU (clampNat refU 1 1000000) 1000000) -
                    clampNat refU 1 1000000 := by omega
        have hMul := Nat.mul_le_mul_left (min rolloffMicro 100000000) hSub
        have hDiv := Nat.div_le_div_right
          (c := clampNat maxU (clampNat refU 1 1000000) 1000000 - clampNat refU 1 1000000) hMul
        split <;> split <;> omega

theorem distanceGain_inverse_clamped_le_unity (distU refU maxU rolloffMicro : Nat) :
    computeDistanceGainMicro 2 distU refU maxU rolloffMicro ≤ 1000000 := by
  unfold computeDistanceGainMicro
  by_cases hr : rolloffMicro = 0
  · simp [hr]
  · have hrb : (rolloffMicro == 0) = false := by simp [hr]
    simp only [hrb, (by decide : (2 == 0 || false) = false),
               (by decide : (2 == 1 || 2 == 2) = true),
               Bool.false_eq_true, ↓reduceIte]
    have hRefGe1 : 1 ≤ clampNat refU 1 1000000 := (clampNat_bounds refU 1 1000000 (by omega)).1
    have hGe := (clampDistForModel_clamped_bounds 2 (clampNat distU 0 1000000)
      (clampNat refU 1 1000000) (clampNat maxU (clampNat refU 1 1000000) 1000000) (Or.inl rfl)).1
    have hPos : 0 < clampNat refU 1 1000000 * 1000000 := by omega
    have hExact : (clampNat refU 1 1000000 * 1000000000000) / (clampNat refU 1 1000000 * 1000000) = 1000000 := by
      have hEq1 : clampNat refU 1 1000000 * 1000000000000 = (clampNat refU 1 1000000 * 1000000) * 1000000 := by omega
      rw [hEq1]
      exact Nat.mul_div_cancel_left 1000000 hPos
    by_cases hEq : clampDistForModel 2 (clampNat distU 0 1000000) (clampNat refU 1 1000000)
                     (clampNat maxU (clampNat refU 1 1000000) 1000000) ≤
                   clampNat refU 1 1000000
    · have hSame : clampDistForModel 2 (clampNat distU 0 1000000) (clampNat refU 1 1000000)
                     (clampNat maxU (clampNat refU 1 1000000) 1000000) =
                   clampNat refU 1 1000000 := by omega
      have hNotGe : ¬ (0 ≥ clampNat refU 1 1000000 * 1000000) := by omega
      have hNe0 : (clampNat refU 1 1000000 * 1000000 == 0) = false := by
        cases h0 : (clampNat refU 1 1000000 * 1000000 == 0)
        · rfl
        · exfalso; have := beq_iff_eq.mp h0; omega
      simp only [hSame, Nat.le_refl, ↓reduceIte, Nat.sub_self, Nat.mul_zero,
                 hNotGe, Nat.sub_zero, hNe0, Bool.false_eq_true, hExact]
      omega
    · simp only [hEq, ↓reduceIte]
      have hDen : clampNat refU 1 1000000 * 1000000 ≤
                  clampNat refU 1 1000000 * 1000000 +
                  min rolloffMicro 100000000 *
                    (clampDistForModel 2 (clampNat distU 0 1000000) (clampNat refU 1 1000000)
                      (clampNat maxU (clampNat refU 1 1000000) 1000000) - clampNat refU 1 1000000) :=
        Nat.le_add_right _ _
      have hDiv := Nat.div_le_div_left (a := clampNat refU 1 1000000 * 1000000000000) hDen hPos
      omega

theorem distanceGain_inverse_clamped_antitone (d1 d2 refU maxU rolloffMicro : Nat) (h : d1 ≤ d2) :
    computeDistanceGainMicro 2 d2 refU maxU rolloffMicro ≤
    computeDistanceGainMicro 2 d1 refU maxU rolloffMicro := by
  unfold computeDistanceGainMicro
  by_cases hr : rolloffMicro = 0
  · simp [hr]
  · have hrb : (rolloffMicro == 0) = false := by simp [hr]
    simp only [hrb, (by decide : (2 == 0 || false) = false),
               (by decide : (2 == 1 || 2 == 2) = true),
               Bool.false_eq_true, ↓reduceIte]
    have hRefGe1 : 1 ≤ clampNat refU 1 1000000 := (clampNat_bounds refU 1 1000000 (by omega)).1
    have hRaw := clampNat_mono d1 d2 0 1000000 (by omega) h
    have hd := clampDistForModel_mono 2 (clampNat d1 0 1000000) (clampNat d2 0 1000000)
      (clampNat refU 1 1000000) (clampNat maxU (clampNat refU 1 1000000) 1000000) hRaw
    have hGe1 := (clampDistForModel_clamped_bounds 2 (clampNat d1 0 1000000)
      (clampNat refU 1 1000000) (clampNat maxU (clampNat refU 1 1000000) 1000000) (Or.inl rfl)).1
    have hGe2 := (clampDistForModel_clamped_bounds 2 (clampNat d2 0 1000000)
      (clampNat refU 1 1000000) (clampNat maxU (clampNat refU 1 1000000) 1000000) (Or.inl rfl)).1
    have hPos : 0 < clampNat refU 1 1000000 * 1000000 := by omega
    have hExact : (clampNat refU 1 1000000 * 1000000000000) / (clampNat refU 1 1000000 * 1000000) = 1000000 := by
      have hEq1 : clampNat refU 1 1000000 * 1000000000000 = (clampNat refU 1 1000000 * 1000000) * 1000000 := by omega
      rw [hEq1]
      exact Nat.mul_div_cancel_left 1000000 hPos
    by_cases h1 : clampDistForModel 2 (clampNat d1 0 1000000) (clampNat refU 1 1000000)
                    (clampNat maxU (clampNat refU 1 1000000) 1000000) ≤
                  clampNat refU 1 1000000
    · have hSame1 : clampDistForModel 2 (clampNat d1 0 1000000) (clampNat refU 1 1000000)
                      (clampNat maxU (clampNat refU 1 1000000) 1000000) =
                    clampNat refU 1 1000000 := by omega
      have hNotGe : ¬ (0 ≥ clampNat refU 1 1000000 * 1000000) := by omega
      have hNe0 : (clampNat refU 1 1000000 * 1000000 == 0) = false := by
        cases h0 : (clampNat refU 1 1000000 * 1000000 == 0)
        · rfl
        · exfalso; have := beq_iff_eq.mp h0; omega
      simp only [hSame1, Nat.le_refl, ↓reduceIte, Nat.sub_self, Nat.mul_zero,
                 hNotGe, Nat.sub_zero, hNe0, Bool.false_eq_true, hExact]
      by_cases h2 : clampDistForModel 2 (clampNat d2 0 1000000) (clampNat refU 1 1000000)
                      (clampNat maxU (clampNat refU 1 1000000) 1000000) ≤
                    clampNat refU 1 1000000
      · have hSame2 : clampDistForModel 2 (clampNat d2 0 1000000) (clampNat refU 1 1000000)
                        (clampNat maxU (clampNat refU 1 1000000) 1000000) =
                      clampNat refU 1 1000000 := by omega
        simp only [hSame2, Nat.le_refl, ↓reduceIte, Nat.sub_self, Nat.mul_zero,
                   hNotGe, Nat.sub_zero, hNe0, Bool.false_eq_true, hExact]
      · simp only [h2, ↓reduceIte]
        have hDen : clampNat refU 1 1000000 * 1000000 ≤
                    clampNat refU 1 1000000 * 1000000 +
                    min rolloffMicro 100000000 *
                      (clampDistForModel 2 (clampNat d2 0 1000000) (clampNat refU 1 1000000)
                        (clampNat maxU (clampNat refU 1 1000000) 1000000) - clampNat refU 1 1000000) :=
          Nat.le_add_right _ _
        have hDiv := Nat.div_le_div_left (a := clampNat refU 1 1000000 * 1000000000000) hDen hPos
        omega
    · have h2 : ¬ (clampDistForModel 2 (clampNat d2 0 1000000) (clampNat refU 1 1000000)
                     (clampNat maxU (clampNat refU 1 1000000) 1000000) ≤
                   clampNat refU 1 1000000) := by omega
      simp only [h1, h2, ↓reduceIte]
      have hSub : clampDistForModel 2 (clampNat d1 0 1000000) (clampNat refU 1 1000000)
                    (clampNat maxU (clampNat refU 1 1000000) 1000000) -
                  clampNat refU 1 1000000 ≤
                  clampDistForModel 2 (clampNat d2 0 1000000) (clampNat refU 1 1000000)
                    (clampNat maxU (clampNat refU 1 1000000) 1000000) -
                  clampNat refU 1 1000000 := by omega
      have hMul := Nat.mul_le_mul_left (min rolloffMicro 100000000) hSub
      have hDen : clampNat refU 1 1000000 * 1000000 +
                  min rolloffMicro 100000000 *
                    (clampDistForModel 2 (clampNat d1 0 1000000) (clampNat refU 1 1000000)
                      (clampNat maxU (clampNat refU 1 1000000) 1000000) - clampNat refU 1 1000000) ≤
                  clampNat refU 1 1000000 * 1000000 +
                  min rolloffMicro 100000000 *
                    (clampDistForModel 2 (clampNat d2 0 1000000) (clampNat refU 1 1000000)
                      (clampNat maxU (clampNat refU 1 1000000) 1000000) - clampNat refU 1 1000000) := by omega
      exact Nat.div_le_div_left (a := clampNat refU 1 1000000 * 1000000000000) hDen
        (Nat.lt_of_lt_of_le hPos (Nat.le_add_right _ _))

/-- Clamped Doppler pitch ratio in nano-units (`[125000000, 4000000000]`, i.e., `[0.125x, 4.0x]`).
    Scale-invariant velocities `(effSpeedU, vLU, vSU)` are clamped (`effSpeedU ≤ 10^8`, 8-digit
    float32-exact resolution) and `dopplerFactorMicro` is in micro-units (`1000000 = 1.0`,
    clamped to `≤ 10^8`). Uses 3-step base-1000 long division so all 64-bit intermediates stay
    below `2 * 10^17 < UINT64_MAX` (zero overflow, `< 1e-9` IEEE-754 float-exact ratio). -/
def computeDopplerPitchNano (effSpeedU dopplerFactorMicro vLU vSU : Int) : Nat :=
  if dopplerFactorMicro ≤ 0 || effSpeedU ≤ 1000 then
    1000000000
  else
    let speedN : Nat := min effSpeedU.toNat 100000000
    let factorN : Nat := min dopplerFactorMicro.toNat 100000000
    let effFactor : Nat := max factorN 10000
    let maxV : Int := Int.ofNat ((speedN * 950000) / effFactor)
    let cL : Int := clampInt vLU (-maxV) maxV
    let cS : Int := clampInt vSU (-maxV) maxV
    let speedScaled : Int := Int.ofNat speedN * 1000000
    let numI : Int := speedScaled - Int.ofNat factorN * cL
    let denI : Int := speedScaled - Int.ofNat factorN * cS
    if denI ≤ 1000000 then
      4000000000
    else if numI ≤ 0 then
      125000000
    else
      let numN : Nat := numI.toNat
      let denN : Nat := denI.toNat
      let q0 : Nat := numN / denN
      if q0 ≥ 4 then
        4000000000
      else
        let r0 : Nat := numN % denN
        let q1 : Nat := (r0 * 1000) / denN
        let r1 : Nat := (r0 * 1000) % denN
        let q2 : Nat := (r1 * 1000) / denN
        let r2 : Nat := (r1 * 1000) % denN
        let q3 : Nat := (r2 * 1000) / denN
        let ratio : Nat := q0 * 1000000000 + q1 * 1000000 + q2 * 1000 + q3
        clampNat ratio 125000000 4000000000

theorem dopplerPitch_bounds (effSpeedU dopplerFactorMicro vLU vSU : Int) :
    125000000 ≤ computeDopplerPitchNano effSpeedU dopplerFactorMicro vLU vSU ∧
    computeDopplerPitchNano effSpeedU dopplerFactorMicro vLU vSU ≤ 4000000000 := by
  unfold computeDopplerPitchNano
  split
  · omega
  · dsimp only
    split
    · omega
    · split
      · omega
      · split
        · omega
        · exact clampNat_bounds _ 125000000 4000000000 (by omega)

theorem dopplerPitch_zero_factor_unity (effSpeedU vLU vSU : Int)
    (hZero : dopplerFactorMicro ≤ 0) :
    computeDopplerPitchNano effSpeedU dopplerFactorMicro vLU vSU = 1000000000 := by
  unfold computeDopplerPitchNano
  simp [hZero]

theorem dopplerPitch_zero_vel_unity (effSpeedU dopplerFactorMicro : Int) :
    computeDopplerPitchNano effSpeedU dopplerFactorMicro 0 0 = 1000000000 := by
  unfold computeDopplerPitchNano
  by_cases h1 : dopplerFactorMicro ≤ 0
  · simp [h1]
  · by_cases h2 : effSpeedU ≤ 1000
    · simp [h1, h2]
    · simp only [h1, h2, Bool.false_or, decide_false, Bool.false_eq_true, ↓reduceIte]
      have hClamp0 : ∀ (n : Nat), clampInt 0 (-Int.ofNat n) (Int.ofNat n) = 0 := by
        intro n; unfold clampInt
        have ha : ¬ ((0 : Int) < -Int.ofNat n) := by simp only [Int.ofNat_eq_natCast]; omega
        have hb : ¬ ((0 : Int) > Int.ofNat n) := by simp only [Int.ofNat_eq_natCast]; omega
        simp only [ha, hb, ↓reduceIte]
      rw [hClamp0]
      simp only [Int.mul_zero, Int.sub_zero]
      have hSpeedGe : 1001 ≤ min effSpeedU.toNat 100000000 := by omega
      have hDenPos : ¬ (Int.ofNat (min effSpeedU.toNat 100000000) * 1000000 ≤ 1000000) := by
        simp only [Int.ofNat_eq_natCast]; omega
      have hNumPos : ¬ (Int.ofNat (min effSpeedU.toNat 100000000) * 1000000 ≤ 0) := by
        simp only [Int.ofNat_eq_natCast]; omega
      simp only [hDenPos, hNumPos, ↓reduceIte]
      have hToNat : (Int.ofNat (min effSpeedU.toNat 100000000) * 1000000).toNat =
                    min effSpeedU.toNat 100000000 * 1000000 := by
        simp only [Int.ofNat_eq_natCast]; omega
      rw [hToNat]
      have hPos : 0 < min effSpeedU.toNat 100000000 * 1000000 := by omega
      rw [Nat.div_self hPos, Nat.mod_self]
      have hNotGe4 : ¬ (1 ≥ 4) := by omega
      simp only [hNotGe4, ↓reduceIte, Nat.zero_mul, Nat.zero_div, Nat.zero_mod, Nat.add_zero, Nat.one_mul]
      unfold clampNat
      have ha : ¬ (1000000000 < 125000000) := by omega
      have hb : ¬ (1000000000 > 4000000000) := by omega
      simp [ha, hb]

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

/-- Canonical multichannel output-matrix stereo gain/pan lowering (XAudio2 & XACT).
    Uses peak-preserving `(max(L, R), (R - L) / max(L, R))` without dividing by `srcChannels`,
    so a 2x2 stereo identity matrix (`L=1000, R=1000`) produces unity `(1000, 0)` (no -6 dB drop). -/
def computeMatrixGainPanMilli (leftSumMilli rightSumMilli maxGainMilli : Nat) : WasapiGainPanFlat :=
  let l := min leftSumMilli 100000000
  let r := min rightSumMilli 100000000
  let lrMax := max l r
  let g := min lrMax maxGainMilli
  if lrMax == 0 then
    { gainMilli := 0, panMilli := 0 }
  else if r ≥ l then
    { gainMilli := g, panMilli := Int.ofNat (((r - l) * 1000) / lrMax) }
  else
    { gainMilli := g, panMilli := -Int.ofNat (((l - r) * 1000) / lrMax) }

theorem matrixGainPan_identity_unity :
    computeMatrixGainPanMilli 1000 1000 4000 = ⟨1000, 0⟩ := by
  decide

theorem matrixGainPan_bounds (leftSumMilli rightSumMilli maxGainMilli : Nat) :
    let gp := computeMatrixGainPanMilli leftSumMilli rightSumMilli maxGainMilli
    gp.gainMilli ≤ maxGainMilli ∧ (-1000 : Int) ≤ gp.panMilli ∧ gp.panMilli ≤ 1000 := by
  unfold computeMatrixGainPanMilli
  dsimp only
  by_cases hz : max (min leftSumMilli 100000000) (min rightSumMilli 100000000) = 0
  · simp [hz]
  · have hzB : (max (min leftSumMilli 100000000) (min rightSumMilli 100000000) == 0) = false := by
      simp [hz]
    simp only [hzB, Bool.false_eq_true, ↓reduceIte]
    have hPos : 0 < max (min leftSumMilli 100000000) (min rightSumMilli 100000000) := by omega
    by_cases hrl : min rightSumMilli 100000000 ≥ min leftSumMilli 100000000
    · simp only [hrl, ↓reduceIte]
      have hDiff : min rightSumMilli 100000000 - min leftSumMilli 100000000 ≤
                   max (min leftSumMilli 100000000) (min rightSumMilli 100000000) := by omega
      have hDiv : ((min rightSumMilli 100000000 - min leftSumMilli 100000000) * 1000) /
                  max (min leftSumMilli 100000000) (min rightSumMilli 100000000) ≤ 1000 := by
        have hD := Nat.div_le_div_right
          (c := max (min leftSumMilli 100000000) (min rightSumMilli 100000000))
          (Nat.mul_le_mul_right 1000 hDiff)
        rw [Nat.mul_div_cancel_left 1000 hPos] at hD
        exact hD
      have hDivI : Int.ofNat (((min rightSumMilli 100000000 - min leftSumMilli 100000000) * 1000) /
                   max (min leftSumMilli 100000000) (min rightSumMilli 100000000)) ≤ 1000 :=
        Int.ofNat_le.mpr hDiv
      have hNn : (0 : Int) ≤ Int.ofNat (((min rightSumMilli 100000000 - min leftSumMilli 100000000) * 1000) /
                 max (min leftSumMilli 100000000) (min rightSumMilli 100000000)) :=
        Int.natCast_nonneg _
      exact ⟨by omega, by omega, hDivI⟩
    · simp only [hrl, ↓reduceIte]
      have hDiff : min leftSumMilli 100000000 - min rightSumMilli 100000000 ≤
                   max (min leftSumMilli 100000000) (min rightSumMilli 100000000) := by omega
      have hDiv : ((min leftSumMilli 100000000 - min rightSumMilli 100000000) * 1000) /
                  max (min leftSumMilli 100000000) (min rightSumMilli 100000000) ≤ 1000 := by
        have hD := Nat.div_le_div_right
          (c := max (min leftSumMilli 100000000) (min rightSumMilli 100000000))
          (Nat.mul_le_mul_right 1000 hDiff)
        rw [Nat.mul_div_cancel_left 1000 hPos] at hD
        exact hD
      have hDivI : Int.ofNat (((min leftSumMilli 100000000 - min rightSumMilli 100000000) * 1000) /
                   max (min leftSumMilli 100000000) (min rightSumMilli 100000000)) ≤ 1000 :=
        Int.ofNat_le.mpr hDiv
      have hNn : (0 : Int) ≤ Int.ofNat (((min leftSumMilli 100000000 - min rightSumMilli 100000000) * 1000) /
                 max (min leftSumMilli 100000000) (min rightSumMilli 100000000)) :=
        Int.natCast_nonneg _
      exact ⟨by omega, by omega, by omega⟩

/-- WASAPI `IAudioClockAdjustment::SetSampleRate` pitch ratio in micro-units (`[62500, 16000000]`),
    or `0` when `targetRateMilli ∉ [100000, 200000000]` or `baseRate == 0`. -/
def computeWasapiPitchRatioMicro (targetRateMilli baseRate : Nat) : Nat :=
  if targetRateMilli < 100000 || targetRateMilli > 200000000 || baseRate == 0 then
    0
  else
    clampNat ((targetRateMilli * 1000) / baseRate) 62500 16000000

theorem wasapiPitchRatio_invalid_zero (targetRateMilli baseRate : Nat)
    (hBad : targetRateMilli < 100000 ∨ targetRateMilli > 200000000 ∨ baseRate = 0) :
    computeWasapiPitchRatioMicro targetRateMilli baseRate = 0 := by
  unfold computeWasapiPitchRatioMicro
  rcases hBad with h | h | h
  · simp [h]
  · simp [h]
  · subst h; simp

theorem wasapiPitchRatio_valid_bounds (targetRateMilli baseRate : Nat)
    (hLo : 100000 ≤ targetRateMilli) (hHi : targetRateMilli ≤ 200000000) (hBase : 0 < baseRate) :
    62500 ≤ computeWasapiPitchRatioMicro targetRateMilli baseRate ∧
    computeWasapiPitchRatioMicro targetRateMilli baseRate ≤ 16000000 := by
  unfold computeWasapiPitchRatioMicro
  have h1 : ¬ (targetRateMilli < 100000) := by omega
  have h2 : ¬ (targetRateMilli > 200000000) := by omega
  have h3 : (baseRate == 0) = false := by
    cases hb : (baseRate == 0)
    · rfl
    · exfalso; have := beq_iff_eq.mp hb; omega
  simp only [h1, h2, h3, decide_false, Bool.false_or, Bool.false_eq_true, ↓reduceIte]
  exact clampNat_bounds _ 62500 16000000 (by omega)

-- =============================================================================
-- X3DAudio 1.0 - 1.7 Spatial DSP Semantics SSOT
-- =============================================================================

/-- X3DAudio default volume curve (`pVolumeCurve == NULL`): inverse-distance clamped
    (`1.0` for `normDist ≤ 1.0`, `1 / normDist` for `normDist > 1.0`), in milli-units `[0, 1000]`. -/
def x3dDefaultVolumeGainMilli (normDistMilli : Nat) : Nat :=
  if normDistMilli ≤ 1000 then 1000
  else 1000000 / normDistMilli

theorem x3dDefaultVolumeGainMilli_bounds (normDistMilli : Nat) :
    x3dDefaultVolumeGainMilli normDistMilli ≤ 1000 := by
  unfold x3dDefaultVolumeGainMilli
  split
  · omega
  · rename_i hgt
    have hPos : 1000 < normDistMilli := by omega
    have hle : 1000000 / normDistMilli ≤ 1000000 / 1000 :=
      Nat.div_le_div_left (by omega) (by omega)
    omega

theorem x3dDefaultVolumeGainMilli_unit_inside (normDistMilli : Nat) (h : normDistMilli ≤ 1000) :
    x3dDefaultVolumeGainMilli normDistMilli = 1000 := by
  unfold x3dDefaultVolumeGainMilli; simp [h]

/-- X3DAudio default LFE curve (`X3DAudioDefault_LinearCurve`: `(0, 1) -> (1, 0)`),
    strictly bounded in `[0, 1000]` milli-units. -/
def x3dDefaultLfeGainMilli (normDistMilli : Nat) : Nat :=
  1000 - min normDistMilli 1000

theorem x3dDefaultLfeGainMilli_bounds (normDistMilli : Nat) :
    x3dDefaultLfeGainMilli normDistMilli ≤ 1000 := by
  unfold x3dDefaultLfeGainMilli; omega

theorem x3dDefaultLfeGainMilli_antitone (d1 d2 : Nat) (h : d1 ≤ d2) :
    x3dDefaultLfeGainMilli d2 ≤ x3dDefaultLfeGainMilli d1 := by
  unfold x3dDefaultLfeGainMilli; omega

/-- X3DAudio default LPFDirect curve (`(0, 1.0) -> (1.0, 0.75)`), bounded in `[750, 1000]`. -/
def x3dDefaultLpfDirectMilli (normDistMilli : Nat) : Nat :=
  1000 - (min normDistMilli 1000) / 4

theorem x3dDefaultLpfDirectMilli_bounds (normDistMilli : Nat) :
    750 ≤ x3dDefaultLpfDirectMilli normDistMilli ∧
    x3dDefaultLpfDirectMilli normDistMilli ≤ 1000 := by
  unfold x3dDefaultLpfDirectMilli; omega

/-- X3DAudio default LPFReverb curve (flat `0.75` = `750` milli). -/
def x3dDefaultLpfReverbMilli (normDistMilli : Nat) : Nat :=
  if normDistMilli ≤ 1000 then 750 else 750

theorem x3dDefaultLpfReverbMilli_const (normDistMilli : Nat) :
    x3dDefaultLpfReverbMilli normDistMilli = 750 := by
  unfold x3dDefaultLpfReverbMilli; split <;> rfl

/-- X3DAudio default Reverb send curve (`(0, 0.0) -> (1.0, 0.25)` clamped),
    strictly bounded in `[0, 250]` milli-units. -/
def x3dDefaultReverbGainMilli (normDistMilli : Nat) : Nat :=
  (min normDistMilli 1000) / 4

theorem x3dDefaultReverbGainMilli_bounds (normDistMilli : Nat) :
    x3dDefaultReverbGainMilli normDistMilli ≤ 250 := by
  unfold x3dDefaultReverbGainMilli; omega

/-- X3DAudio custom distance curve segment linear interpolation (`evalCurve`),
    in milli-units. Clamps endpoints, guards degenerate/non-monotonic segments (`d1 ≤ d0`)
    without division by zero, and bounds output to `[0, maxValMilli]`. -/
def x3dLerpCurveSegmentMilli
    (d0Milli v0Milli d1Milli v1Milli normDistMilli maxValMilli : Nat) : Nat :=
  let v0 := min v0Milli maxValMilli
  let v1 := min v1Milli maxValMilli
  if normDistMilli ≤ d0Milli then
    v0
  else if normDistMilli ≥ d1Milli ∨ d1Milli ≤ d0Milli then
    v1
  else
    let span := d1Milli - d0Milli
    let delta := normDistMilli - d0Milli
    if v1 ≥ v0 then
      min (v0 + ((v1 - v0) * delta) / span) maxValMilli
    else
      v0 - min (((v0 - v1) * delta) / span) v0

theorem x3dLerpCurveSegmentMilli_bounds
    (d0 v0 d1 v1 nd mv : Nat) :
    x3dLerpCurveSegmentMilli d0 v0 d1 v1 nd mv ≤ mv := by
  unfold x3dLerpCurveSegmentMilli
  dsimp only
  split
  · exact Nat.min_le_right _ _
  · split
    · exact Nat.min_le_right _ _
    · split
      · exact Nat.min_le_right _ _
      · exact Nat.le_trans (Nat.sub_le _ _) (Nat.min_le_right _ _)

theorem x3dLerpCurveSegmentMilli_left_exact
    (d0 v0 d1 v1 nd mv : Nat) (h : nd ≤ d0) :
    x3dLerpCurveSegmentMilli d0 v0 d1 v1 nd mv = min v0 mv := by
  unfold x3dLerpCurveSegmentMilli; simp [h]

theorem x3dLerpCurveSegmentMilli_right_exact
    (d0 v0 d1 v1 nd mv : Nat) (h1 : d0 < nd) (h2 : d1 ≤ nd) :
    x3dLerpCurveSegmentMilli d0 v0 d1 v1 nd mv = min v1 mv := by
  unfold x3dLerpCurveSegmentMilli
  have hna : ¬ (nd ≤ d0) := by omega
  have hr : nd ≥ d1 ∨ d1 ≤ d0 := Or.inl h2
  simp [hna, hr]

theorem x3dLerpCurveSegmentMilli_zero_span_safe
    (d0 v0 d1 v1 nd mv : Nat) (h1 : d0 < nd) (h2 : d1 ≤ d0) :
    x3dLerpCurveSegmentMilli d0 v0 d1 v1 nd mv = min v1 mv := by
  unfold x3dLerpCurveSegmentMilli
  have hna : ¬ (nd ≤ d0) := by omega
  have hr : nd ≥ d1 ∨ d1 ≤ d0 := Or.inr h2
  simp [hna, hr]

/-- X3DAudio cone LPF attenuation multiplier: maps cone LPF value `[0, 1000]` to
    multiplicative LPF factor `clamp(1.0 - 0.5 * coneLpf, 0.05, 1.0)` in `[50, 1000]`. -/
def x3dCombineConeLpfMilli (coneLpfMilli : Nat) : Nat :=
  clampNat (1000 - (min coneLpfMilli 1000) / 2) 50 1000

theorem x3dCombineConeLpfMilli_bounds (coneLpfMilli : Nat) :
    50 ≤ x3dCombineConeLpfMilli coneLpfMilli ∧
    x3dCombineConeLpfMilli coneLpfMilli ≤ 1000 := by
  unfold x3dCombineConeLpfMilli
  exact clampNat_bounds _ 50 1000 (by omega)

theorem x3dCombineConeLpfMilli_antitone (a b : Nat) (h : a ≤ b) :
    x3dCombineConeLpfMilli b ≤ x3dCombineConeLpfMilli a := by
  unfold x3dCombineConeLpfMilli clampNat
  split
  · omega
  · split
    · omega
    · split
      · omega
      · split <;> omega

/-- Combines two X3DAudio milli-unit gain factors `(base * factor) / 1000`, clamped to `maxMilli`. -/
def x3dCombineGainMilli (baseMilli factorMilli maxMilli : Nat) : Nat :=
  min ((baseMilli * factorMilli) / 1000) maxMilli

theorem x3dCombineGainMilli_bounds (baseMilli factorMilli maxMilli : Nat) :
    x3dCombineGainMilli baseMilli factorMilli maxMilli ≤ maxMilli := by
  unfold x3dCombineGainMilli
  exact Nat.min_le_right _ _

/-- X3DAudio cone attenuation evaluator (`innerAngle..outerAngle` in milli-radians, values in milli-units).
    Supports `[0, 2000]` for volume/reverb (`[0.0, 2.0]`) and `[0, 1000]` for LPF (`[0.0, 1.0]`),
    safely handling zero-cones (`inner = outer = 0`) and inverted angles without division by zero. -/
def x3dEvalConeMilli
    (angleMilliRad innerAngleMilliRad outerAngleMilliRad
     innerValMilli outerValMilli maxValMilli : Nat) : Nat :=
  let inV := min innerValMilli maxValMilli
  let outV := min outerValMilli maxValMilli
  if angleMilliRad ≤ innerAngleMilliRad then
    inV
  else if angleMilliRad ≥ outerAngleMilliRad ∨ outerAngleMilliRad ≤ innerAngleMilliRad then
    outV
  else
    let span := outerAngleMilliRad - innerAngleMilliRad
    let delta := angleMilliRad - innerAngleMilliRad
    if outV ≥ inV then
      min (inV + ((outV - inV) * delta) / span) maxValMilli
    else
      inV - min (((inV - outV) * delta) / span) inV

theorem x3dEvalConeMilli_bounds
    (a i o iv ov mv : Nat) :
    x3dEvalConeMilli a i o iv ov mv ≤ mv := by
  unfold x3dEvalConeMilli
  dsimp only
  split
  · exact Nat.min_le_right _ _
  · split
    · exact Nat.min_le_right _ _
    · split
      · exact Nat.min_le_right _ _
      · exact Nat.le_trans (Nat.sub_le _ _) (Nat.min_le_right _ _)

theorem x3dEvalConeMilli_inner_exact (a i o iv ov mv : Nat) (h : a ≤ i) :
    x3dEvalConeMilli a i o iv ov mv = min iv mv := by
  unfold x3dEvalConeMilli; simp [h]

theorem x3dEvalConeMilli_outer_exact (a i o iv ov mv : Nat) (h1 : i < a) (h2 : o ≤ a) :
    x3dEvalConeMilli a i o iv ov mv = min ov mv := by
  unfold x3dEvalConeMilli
  have hna : ¬ (a ≤ i) := by omega
  have ho : a ≥ o ∨ o ≤ i := Or.inl h2
  simp [hna, ho]

/-- X3DAudio Doppler factor in milli-units (`[125, 8000]` = `[0.125x, 8.0x]`).
    `dopplerFactor = clamp((c + vL * dScale) / (c + vE * dScale), 0.125, 8.0)`. -/
def x3dComputeDopplerMilli
    (speedMmPerSec dopplerScalerMilli vListenerMmPerSec vEmitterMmPerSec : Int) : Nat :=
  if speedMmPerSec ≤ 0 ∨ dopplerScalerMilli ≤ 0 then
    1000
  else
    let c : Int := clampInt speedMmPerSec 1000 100000000
    let ds : Int := clampInt dopplerScalerMilli 0 100000
    let cScaled : Int := c * 1000
    let minTerm : Int := c * 10
    let num : Int := max minTerm (cScaled + vListenerMmPerSec * ds)
    let den : Int := max minTerm (cScaled + vEmitterMmPerSec * ds)
    if den ≤ 0 then 8000
    else if num ≤ 0 then 125
    else clampNat ((num.toNat * 1000) / den.toNat) 125 8000

theorem x3dComputeDopplerMilli_bounds (c ds vL vE : Int) :
    125 ≤ x3dComputeDopplerMilli c ds vL vE ∧ x3dComputeDopplerMilli c ds vL vE ≤ 8000 := by
  unfold x3dComputeDopplerMilli
  split
  · omega
  · dsimp only
    split
    · omega
    · split
      · omega
      · exact clampNat_bounds _ 125 8000 (by omega)

theorem x3dComputeDopplerMilli_zero_scaler_unity (c vL vE : Int) (h : ds ≤ 0) :
    x3dComputeDopplerMilli c ds vL vE = 1000 := by
  unfold x3dComputeDopplerMilli
  have hd : c ≤ 0 ∨ ds ≤ 0 := Or.inr h
  simp [hd]

/-- X3DAudio relative inter-channel delay (ITD) in microseconds (`[0, 600]` us = `[0.0, 0.6]` ms).
    `panMilli > 0` (+X right) delays left speakers; `panMilli < 0` (-X left) delays right speakers. -/
def x3dComputeRelativeDelayMicro (panMilli : Int) (isLeftCh isRightCh : Bool) : Nat :=
  let p : Int := clampInt panMilli (-1000) 1000
  if isLeftCh && p > 0 then
    (p.toNat * 600) / 1000
  else if isRightCh && p < 0 then
    ((0 - p).toNat * 600) / 1000
  else
    0

theorem x3dComputeRelativeDelayMicro_bounds (panMilli : Int) (isL isR : Bool) :
    x3dComputeRelativeDelayMicro panMilli isL isR ≤ 600 := by
  unfold x3dComputeRelativeDelayMicro
  dsimp only
  have hp := clampInt_bounds panMilli (-1000) 1000 (by omega)
  split
  · omega
  · split <;> omega

theorem x3dComputeRelativeDelayMicro_center_zero (isL isR : Bool) :
    x3dComputeRelativeDelayMicro 0 isL isR = 0 := by
  unfold x3dComputeRelativeDelayMicro clampInt
  cases isL <;> cases isR <;> decide

/-- Maps a Windows `WAVEFORMATEXTENSIBLE` speaker bit index (0..10) to canonical X3DAudio role:
    `0=FL, 1=FR, 2=FC, 3=LFE, 4=BL, 5=BR, 6=BC, 7=SL, 8=SR, 9=Mono/Other`. -/
def x3dBitToSpeakerRole (bitIdx : Nat) : Nat :=
  match bitIdx with
  | 0 => 0   -- SPEAKER_FRONT_LEFT (0x001)
  | 1 => 1   -- SPEAKER_FRONT_RIGHT (0x002)
  | 2 => 2   -- SPEAKER_FRONT_CENTER (0x004)
  | 3 => 3   -- SPEAKER_LOW_FREQUENCY (0x008)
  | 4 => 4   -- SPEAKER_BACK_LEFT (0x010)
  | 5 => 5   -- SPEAKER_BACK_RIGHT (0x020)
  | 6 => 0   -- SPEAKER_FRONT_LEFT_OF_CENTER (0x040)
  | 7 => 1   -- SPEAKER_FRONT_RIGHT_OF_CENTER (0x080)
  | 8 => 6   -- SPEAKER_BACK_CENTER (0x100)
  | 9 => 7   -- SPEAKER_SIDE_LEFT (0x200)
  | 10 => 8  -- SPEAKER_SIDE_RIGHT (0x400)
  | _ => 9

/-- Decodes the canonical speaker role for output matrix slot `slotIdx` given `speakerMask`
    and `dstCh`. Correctly handles 1.0, 2.0, 2.1 (`0xB`), 4.0 (`0x33`), 4.1 (`0x3B`),
    5.0 (`0x37`/`0x607`), 5.1 (`0x3F`/`0x60F`), 6.1 (`0x13F`), and 7.1 (`0x63F`). -/
def x3dSpeakerRoleForSlot (speakerMask slotIdx dstCh : Nat) : Nat :=
  if dstCh ≤ 1 then
    9
  else
    let rec findBit (bit seen : Nat) : Nat :=
      if bit ≥ 11 then
        if slotIdx == 0 then 0 else if slotIdx == 1 then 1 else 9
      else
        let isSet := ((speakerMask >>> bit) &&& 1) != 0
        if isSet then
          if seen == slotIdx then x3dBitToSpeakerRole bit
          else findBit (bit + 1) (seen + 1)
        else
          findBit (bit + 1) seen
    termination_by 11 - bit
    findBit 0 0

private theorem x3dBitToSpeakerRole_le_9 (bitIdx : Nat) :
    x3dBitToSpeakerRole bitIdx ≤ 9 := by
  match bitIdx with
  | 0 | 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 | 9 | 10 => decide
  | n + 11 => simp [x3dBitToSpeakerRole]

/-- Non-recursive bit-scan decoder for clean C++23 kernel extraction via `dxca_cpp_fn%`. -/
def x3dSpeakerRoleForSlotFlat (speakerMask slotIdx dstCh : Nat) : Nat :=
  if dstCh ≤ 1 then 9
  else
    let b0 := if (speakerMask &&& 0x001) != 0 then 1 else 0
    if (b0 == 1) && (slotIdx == 0) then 0
    else
      let b1 := b0 + (if (speakerMask &&& 0x002) != 0 then 1 else 0)
      if ((speakerMask &&& 0x002) != 0) && (b0 == slotIdx) then 1
      else
        let b2 := b1 + (if (speakerMask &&& 0x004) != 0 then 1 else 0)
        if ((speakerMask &&& 0x004) != 0) && (b1 == slotIdx) then 2
        else
          let b3 := b2 + (if (speakerMask &&& 0x008) != 0 then 1 else 0)
          if ((speakerMask &&& 0x008) != 0) && (b2 == slotIdx) then 3
          else
            let b4 := b3 + (if (speakerMask &&& 0x010) != 0 then 1 else 0)
            if ((speakerMask &&& 0x010) != 0) && (b3 == slotIdx) then 4
            else
              let b5 := b4 + (if (speakerMask &&& 0x020) != 0 then 1 else 0)
              if ((speakerMask &&& 0x020) != 0) && (b4 == slotIdx) then 5
              else
                let b6 := b5 + (if (speakerMask &&& 0x040) != 0 then 1 else 0)
                if ((speakerMask &&& 0x040) != 0) && (b5 == slotIdx) then 0
                else
                  let b7 := b6 + (if (speakerMask &&& 0x080) != 0 then 1 else 0)
                  if ((speakerMask &&& 0x080) != 0) && (b6 == slotIdx) then 1
                  else
                    let b8 := b7 + (if (speakerMask &&& 0x100) != 0 then 1 else 0)
                    if ((speakerMask &&& 0x100) != 0) && (b7 == slotIdx) then 6
                    else
                      let b9 := b8 + (if (speakerMask &&& 0x200) != 0 then 1 else 0)
                      if ((speakerMask &&& 0x200) != 0) && (b8 == slotIdx) then 7
                      else
                        if ((speakerMask &&& 0x400) != 0) && (b9 == slotIdx) then 8
                        else if slotIdx == 0 then 0
                        else if slotIdx == 1 then 1
                        else 9

private theorem ite_le_9 {p : Prop} [Decidable p] {a b : Nat} (ha : a ≤ 9) (hb : b ≤ 9) :
    (if p then a else b) ≤ 9 := by
  split <;> assumption

theorem x3dSpeakerRoleForSlotFlat_bounds (speakerMask slotIdx dstCh : Nat) :
    x3dSpeakerRoleForSlotFlat speakerMask slotIdx dstCh ≤ 9 := by
  unfold x3dSpeakerRoleForSlotFlat
  dsimp only
  apply ite_le_9 (by decide)
  apply ite_le_9 (by decide)
  apply ite_le_9 (by decide)
  apply ite_le_9 (by decide)
  apply ite_le_9 (by decide)
  apply ite_le_9 (by decide)
  apply ite_le_9 (by decide)
  apply ite_le_9 (by decide)
  apply ite_le_9 (by decide)
  apply ite_le_9 (by decide)
  apply ite_le_9 (by decide)
  apply ite_le_9 (by decide)
  apply ite_le_9 (by decide)
  apply ite_le_9 (by decide)
  exact Nat.le_refl 9

theorem x3dSpeakerRoleForSlotFlat_layouts :
    x3dSpeakerRoleForSlotFlat 0x00B 2 3 = 3 ∧
    x3dSpeakerRoleForSlotFlat 0x03B 2 5 = 3 ∧
    x3dSpeakerRoleForSlotFlat 0x03B 3 5 = 4 ∧
    x3dSpeakerRoleForSlotFlat 0x037 3 5 = 4 ∧
    x3dSpeakerRoleForSlotFlat 0x03F 2 6 = 2 ∧
    x3dSpeakerRoleForSlotFlat 0x03F 3 6 = 3 ∧
    x3dSpeakerRoleForSlotFlat 0x63F 6 8 = 7 ∧
    x3dSpeakerRoleForSlotFlat 0x63F 7 8 = 8 := by
  decide

/-- X3DAudio `InnerRadius` / `InnerRadiusAngle` stereo-collapse spread factor in `[0, 1000]`.
    Outside `innerRadius` (or when `innerRadius == 0`), returns `1000` (full directional panning).
    Inside `innerRadius`, linearly collapses panning toward `0` as `dist -> 0`, scaled by `innerRadiusAngle`. -/
def x3dComputeInnerSpreadMilli (distMm innerRadiusMm innerAngleMilliRad : Nat) : Nat :=
  if innerRadiusMm ≤ 0 ∨ distMm ≥ innerRadiusMm then
    1000
  else
    let rFrac := (distMm * 1000) / innerRadiusMm
    let angRed := min ((innerAngleMilliRad * 500) / 3142) 500
    let angScale := 1000 - angRed
    min ((rFrac * angScale) / 1000) 1000

theorem x3dComputeInnerSpreadMilli_bounds (distMm innerRadiusMm innerAngleMilliRad : Nat) :
    x3dComputeInnerSpreadMilli distMm innerRadiusMm innerAngleMilliRad ≤ 1000 := by
  unfold x3dComputeInnerSpreadMilli
  split
  · omega
  · exact Nat.min_le_right _ _

theorem x3dComputeInnerSpreadMilli_outside (distMm innerRadiusMm innerAngleMilliRad : Nat)
    (h : innerRadiusMm ≤ distMm) :
    x3dComputeInnerSpreadMilli distMm innerRadiusMm innerAngleMilliRad = 1000 := by
  unfold x3dComputeInnerSpreadMilli
  split
  · rfl
  · omega

theorem x3dComputeInnerSpreadMilli_zero_radius (distMm innerAngleMilliRad : Nat) :
    x3dComputeInnerSpreadMilli distMm 0 innerAngleMilliRad = 1000 := by
  unfold x3dComputeInnerSpreadMilli; simp

/-- X3DAudio spec: source channel azimuth `≥ X3DAUDIO_2PI` (`~6.283 rad` = `6280` milli-rad threshold)
    identifies a dedicated LFE source channel routed exclusively to LFE output. -/
def x3dIsDedicatedLfeAzimuth (azimuthMilliRad : Nat) : Bool :=
  if azimuthMilliRad ≥ 6280 then true else false

theorem x3dIsDedicatedLfeAzimuth_two_pi :
    x3dIsDedicatedLfeAzimuth 6283 = true ∧ x3dIsDedicatedLfeAzimuth 0 = false := by
  decide

/-- Multichannel emitter `channelRadius` spatial blend weight in `[0, 1000]`.
    When both `channelRadiusMm > 0` and `distMm > 0`, returns `channelRadius / (dist + channelRadius)`;
    otherwise returns canonical `350` (`0.35`). -/
def x3dComputeChannelRadiusWeightMilli (distMm channelRadiusMm : Nat) : Nat :=
  if channelRadiusMm > 0 ∧ distMm > 0 then
    min ((channelRadiusMm * 1000) / (distMm + channelRadiusMm)) 1000
  else
    350

theorem x3dComputeChannelRadiusWeightMilli_bounds (distMm channelRadiusMm : Nat) :
    x3dComputeChannelRadiusWeightMilli distMm channelRadiusMm ≤ 1000 := by
  unfold x3dComputeChannelRadiusWeightMilli
  split
  · exact Nat.min_le_right _ _
  · omega

theorem x3dComputeChannelRadiusWeightMilli_zero_fallback (distMm channelRadiusMm : Nat)
    (h : distMm = 0 ∨ channelRadiusMm = 0) :
    x3dComputeChannelRadiusWeightMilli distMm channelRadiusMm = 350 := by
  unfold x3dComputeChannelRadiusWeightMilli
  rcases h with rfl | rfl <;> simp

private theorem ite_le_2000 {p : Prop} [Decidable p] {a b : Nat} (ha : a ≤ 2000) (hb : b ≤ 2000) :
    (if p then a else b) ≤ 2000 := by
  split <;> assumption

/-- X3DAudio output-matrix coefficient synthesizer per canonical speaker role (`0..9`) in milli-units
    `[0, 2000]`, strictly enforcing `X3DAUDIO_CALCULATE_ZEROCENTER` (`0x10000`) and
    `X3DAUDIO_CALCULATE_REDIRECT_TO_LFE` (`0x20000`) / explicit LFE curve gating. -/
def x3dComputeSpeakerSlotGainMilli
    (role flags : Nat) (hasExplicitLfeCurve hasSurround : Bool)
    (distGainMilli lBaseMilli rBaseMilli lfeGainMilli : Nat)
    (panMilli frontDotMilli : Int) : Nat :=
  let dg := min distGainMilli 2000
  let lb := min lBaseMilli 2000
  let rb := min rBaseMilli 2000
  let lfe := min lfeGainMilli 2000
  let p := clampInt panMilli (-1000) 1000
  let f := clampInt frontDotMilli (-1000) 1000
  let absP : Nat := if p ≥ 0 then p.toNat else (0 - p).toNat
  let absF : Nat := if f ≥ 0 then f.toNat else (0 - f).toNat
  let fPlus : Nat := (f + 1000).toNat
  let fMinus : Nat := (1000 - f).toNat
  let frontWeight : Nat := if hasSurround then clampNat (fPlus / 2) 150 1000 else 1000
  let backWeight : Nat := clampNat (fMinus / 2) 0 850
  let sideWeight : Nat := (1000 - min absF 1000) / 2
  let posF : Nat := if f > 0 then min f.toNat 1000 else 0
  let negF : Nat := if f < 0 then min (0 - f).toNat 1000 else 0
  let centerPan : Nat := 1000 - min absP 1000
  if role == 9 then
    dg
  else if role == 0 then
    min ((lb * frontWeight) / 1000) 2000
  else if role == 1 then
    min ((rb * frontWeight) / 1000) 2000
  else if role == 2 then
    if (flags &&& 0x10000) == 0 then
      min (((dg * posF) / 1000 * centerPan) / 2000) 2000
    else
      0
  else if role == 3 then
    if ((flags &&& 0x20000) != 0) || hasExplicitLfeCurve then lfe else 0
  else if role == 4 then
    min ((lb * backWeight) / 1000) 2000
  else if role == 5 then
    min ((rb * backWeight) / 1000) 2000
  else if role == 6 then
    min (((dg * negF) / 1000 * centerPan) / 2000) 2000
  else if role == 7 then
    min ((lb * sideWeight) / 1000) 2000
  else if role == 8 then
    min ((rb * sideWeight) / 1000) 2000
  else
    0

theorem x3dComputeSpeakerSlotGainMilli_bounds
    (role flags : Nat) (hLfe hSur : Bool) (dg lb rb lfe : Nat) (p f : Int) :
    x3dComputeSpeakerSlotGainMilli role flags hLfe hSur dg lb rb lfe p f ≤ 2000 := by
  unfold x3dComputeSpeakerSlotGainMilli
  dsimp only
  apply ite_le_2000 (Nat.min_le_right _ _)
  apply ite_le_2000 (Nat.min_le_right _ _)
  apply ite_le_2000 (Nat.min_le_right _ _)
  apply ite_le_2000 (ite_le_2000 (Nat.min_le_right _ _) (by omega))
  apply ite_le_2000 (ite_le_2000 (Nat.min_le_right _ _) (by omega))
  apply ite_le_2000 (Nat.min_le_right _ _)
  apply ite_le_2000 (Nat.min_le_right _ _)
  apply ite_le_2000 (Nat.min_le_right _ _)
  apply ite_le_2000 (Nat.min_le_right _ _)
  apply ite_le_2000 (Nat.min_le_right _ _)
  omega

theorem x3dComputeSpeakerSlotGainMilli_zeroCenter
    (flags : Nat) (hLfe hSur : Bool) (dg lb rb lfe : Nat) (p f : Int)
    (hZero : (flags &&& 0x10000) != 0) :
    x3dComputeSpeakerSlotGainMilli 2 flags hLfe hSur dg lb rb lfe p f = 0 := by
  unfold x3dComputeSpeakerSlotGainMilli
  have hEq : ((flags &&& 0x10000) == 0) = false := by
    cases hc : (flags &&& 0x10000 == 0)
    · rfl
    · exfalso; simp [bne, hc] at hZero
  simp [hEq]

theorem x3dComputeSpeakerSlotGainMilli_lfe_gated
    (flags : Nat) (hSur : Bool) (dg lb rb lfe : Nat) (p f : Int)
    (hNoRedir : (flags &&& 0x20000) == 0) :
    x3dComputeSpeakerSlotGainMilli 3 flags false hSur dg lb rb lfe p f = 0 := by
  unfold x3dComputeSpeakerSlotGainMilli
  have hNeq : ((flags &&& 0x20000) != 0) = false := by
    simp [bne, hNoRedir]
  simp [hNeq]

/-- Validates `X3DAudioInitialize` arguments: rejects non-positive `speedMmPerSec` by returning `0`;
    otherwise resolves `speakerChannelMask == 0` to stereo fallback `0x3` (`FL|FR`). -/
def x3dResolveInitMask (speakerChannelMask : Nat) (speedMmPerSec : Int) : Nat :=
  if speedMmPerSec ≤ 0 then 0
  else if speakerChannelMask == 0 then 3
  else speakerChannelMask

theorem x3dResolveInitMask_rejects_nonpositive_speed (mask : Nat) (spd : Int) (h : spd ≤ 0) :
    x3dResolveInitMask mask spd = 0 := by
  unfold x3dResolveInitMask; simp [h]

theorem x3dResolveInitMask_zero_mask_stereo (spd : Int) (h : 0 < spd) :
    x3dResolveInitMask 0 spd = 3 := by
  unfold x3dResolveInitMask
  have hn : ¬ (spd ≤ 0) := by omega
  simp [hn]

/-- Guard for writing `pMatrixCoefficients`: requires `X3DAUDIO_CALCULATE_MATRIX` (`0x1`),
    `srcCh > 0`, and `dstCh > 0` (prevents 0-channel OOB writes). -/
def x3dShouldWriteMatrix (flags srcCh dstCh : Nat) : Bool :=
  ((flags &&& 0x1) != 0) && (srcCh != 0) && (dstCh != 0)

theorem x3dShouldWriteMatrix_zero_ch_safe (flags srcCh dstCh : Nat) (h : srcCh = 0 ∨ dstCh = 0) :
    x3dShouldWriteMatrix flags srcCh dstCh = false := by
  unfold x3dShouldWriteMatrix
  rcases h with rfl | rfl <;> simp

/-- Guard for writing `pDelayTimes`: requires `X3DAUDIO_CALCULATE_DELAY` (`0x2`) and `dstCh > 0`. -/
def x3dShouldWriteDelay (flags dstCh : Nat) : Bool :=
  ((flags &&& 0x2) != 0) && (dstCh != 0)

theorem x3dShouldWriteDelay_zero_ch_safe (flags : Nat) :
    x3dShouldWriteDelay flags 0 = false := by
  unfold x3dShouldWriteDelay; simp

/-- Guard for updating `EmitterToListenerAngle`: written when `X3DAUDIO_CALCULATE_EMITTER_ANGLE`
    (`0x40`) is set or an emitter cone is attached. -/
def x3dShouldWriteEmitterAngle (flags : Nat) (hasEmitterCone : Bool) : Bool :=
  ((flags &&& 0x40) != 0) || hasEmitterCone

theorem x3dShouldWriteEmitterAngle_cone_forces_write (flags : Nat) :
    x3dShouldWriteEmitterAngle flags true = true := by
  unfold x3dShouldWriteEmitterAngle; simp

/-- Returns true iff `speakerMask` includes any surround speaker bit
    (`BL=0x10 | BR=0x20 | BC=0x100 | SL=0x200 | SR=0x400`, mask `0x730`). -/
def x3dHasSurroundSpeakers (speakerMask : Nat) : Bool :=
  (speakerMask &&& 0x730) != 0

theorem x3dHasSurroundSpeakers_layouts :
    x3dHasSurroundSpeakers 0x003 = false ∧
    x3dHasSurroundSpeakers 0x00B = false ∧
    x3dHasSurroundSpeakers 0x03F = true ∧
    x3dHasSurroundSpeakers 0x63F = true := by
  decide

/-- Classifies a canonical speaker role as left-side (`FL=0`, `BL=4`, `SL=7`) for ITD delay. -/
def x3dRoleIsLeft (role : Nat) : Bool :=
  (role == 0) || (role == 4) || (role == 7)

/-- Classifies a canonical speaker role as right-side (`FR=1`, `BR=5`, `SR=8`) for ITD delay. -/
def x3dRoleIsRight (role : Nat) : Bool :=
  (role == 1) || (role == 5) || (role == 8)

theorem x3dRoleLeftRight_disjoint (role : Nat) :
    ¬ (x3dRoleIsLeft role = true ∧ x3dRoleIsRight role = true) := by
  unfold x3dRoleIsLeft x3dRoleIsRight
  match role with
  | 0 | 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 => decide
  | n + 9 => simp

/-- Matrix coefficient for a dedicated LFE source channel (`azimuth ≥ X3DAUDIO_2PI`):
    routes `min lfeGainMilli 2000` exclusively to LFE output (`role == 3`), `0` elsewhere. -/
def x3dComputeDedicatedLfeSlotGainMilli (role lfeGainMilli : Nat) : Nat :=
  if role == 3 then min lfeGainMilli 2000 else 0

theorem x3dComputeDedicatedLfeSlotGainMilli_bounds (role lfeGainMilli : Nat) :
    x3dComputeDedicatedLfeSlotGainMilli role lfeGainMilli ≤ 2000 := by
  unfold x3dComputeDedicatedLfeSlotGainMilli
  split
  · exact Nat.min_le_right _ _
  · omega

theorem x3dComputeDedicatedLfeSlotGainMilli_non_lfe_zero (role lfeGainMilli : Nat) (h : role ≠ 3) :
    x3dComputeDedicatedLfeSlotGainMilli role lfeGainMilli = 0 := by
  unfold x3dComputeDedicatedLfeSlotGainMilli
  have hne : (role == 3) = false := by
    cases hc : (role == 3)
    · rfl
    · exfalso; exact h (beq_iff_eq.mp hc)
  simp [hne]

/-- Conditional write guard for scalar X3DAudio DSP output fields:
    `kind = 0 -> LPFDirect (0x4)`, `1 -> LPFReverb (0x8)`,
    `2 -> Reverb (0x10)`, `3 -> Doppler (0x20)`. -/
def x3dShouldWriteFlaggedOutput (flags kind : Nat) : Bool :=
  if kind == 0 then (flags &&& 0x4) != 0
  else if kind == 1 then (flags &&& 0x8) != 0
  else if kind == 2 then (flags &&& 0x10) != 0
  else if kind == 3 then (flags &&& 0x20) != 0
  else false

theorem x3dShouldWriteFlaggedOutput_zero_flags (kind : Nat) :
    x3dShouldWriteFlaggedOutput 0 kind = false := by
  unfold x3dShouldWriteFlaggedOutput
  match kind with
  | 0 | 1 | 2 | 3 => decide
  | n + 4 => simp

/-- Piecewise distance curve segment-match predicate (`normDistMilli ≤ segD1Milli`). -/
def x3dCurveSegmentMatches (normDistMilli segD1Milli : Nat) : Bool :=
  if normDistMilli ≤ segD1Milli then true else false

theorem x3dCurveSegmentMatches_mono (nd d1 d2 : Nat) (h : d1 ≤ d2)
    (hm : x3dCurveSegmentMatches nd d1 = true) :
    x3dCurveSegmentMatches nd d2 = true := by
  unfold x3dCurveSegmentMatches at hm ⊢
  split at hm
  · split
    · rfl
    · omega
  · contradiction

/-- Sanitizes an X3DAudio handle's `speedOfSound` (in mm/s) before calculation:
    non-positive values recover to `X3DAUDIO_SPEED_OF_SOUND` (`343.5 m/s = 343500 mm/s`). -/
def x3dSanitizeSpeedOfSoundMm (speedMmPerSec : Int) : Int :=
  if speedMmPerSec ≤ 0 then 343500 else speedMmPerSec

theorem x3dSanitizeSpeedOfSoundMm_positive (s : Int) :
    0 < x3dSanitizeSpeedOfSoundMm s := by
  unfold x3dSanitizeSpeedOfSoundMm
  split <;> omega

/-- Validates pointer non-nullability and parameters for `X3DAudioInitialize`. -/
def x3dValidateInitArgs (hasInstance : Bool) (speakerChannelMask : Nat) (speedMmPerSec : Int) : Nat :=
  if !hasInstance then 0 else x3dResolveInitMask speakerChannelMask speedMmPerSec

theorem x3dValidateInitArgs_null_rejects (mask : Nat) (spd : Int) :
    x3dValidateInitArgs false mask spd = 0 := rfl

/-- Validates pointer non-nullability for `X3DAudioCalculate`
    (`instance`, `listener`, `emitter`, and `dspSettings` MUST all be non-null). -/
def x3dValidateCalcArgs (hasInstance hasListener hasEmitter hasDspSettings : Bool) : Bool :=
  hasInstance && hasListener && hasEmitter && hasDspSettings

theorem x3dValidateCalcArgs_requires_all (i l e d : Bool) :
    x3dValidateCalcArgs i l e d = true ↔ (i = true ∧ l = true ∧ e = true ∧ d = true) := by
  unfold x3dValidateCalcArgs
  cases i <;> cases l <;> cases e <;> cases d <;> decide

end DxcaCore.SpatialAndCoreAudio
