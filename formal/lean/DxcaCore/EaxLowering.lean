import DxcaCore.EfxSchema

/-!
# Formal EAX Core Gain, Reverb & Preset Lowering (`DxcaCore.EaxLowering`)

Single Source of Truth (SSOT) for core EAX lowering onto `DxcaCore.EfxSchema`:
- Monotonic millibel (`mB`) -> micro/milli-gain transfer (`mbToGainMicro`, `mbToGainMilli`)
- Canonical EAX 2.0/3.0/4.0/5.0/I3DL2 environment-size -> cubic density and reverb lowering
- EAX 1.0 26-preset decay table & generic-environment silence invariant
- Active EAX version exclusivity (`selectActiveEaxSourceMb`)
- Canonical 30-entry environment preset table (`lookupEaxEnvPreset`) and EAX 1.0 buffer mix
- Session/source/speaker lowering lives in `DxcaCore.EaxSessionLowering`,
  XAudio2 FX lowering in `DxcaCore.Xa2Lowering`, and DirectSound DSFX/DMO lowering
  in `DxcaCore.DsoundFxLowering`.
-/

namespace DxcaCore.EaxLowering

open DxcaCore.EfxSchema

/-- 1 dB (100 mB) decade attenuation table in micro-units: `round(1000000 * 10^(-d/20))`. -/
def negDecadeGainMicro (d : Nat) : Nat :=
  match d with
  | 0 => 1000000 | 1 => 891251 | 2 => 794328 | 3 => 707946 | 4 => 630957
  | 5 => 562341 | 6 => 501187 | 7 => 446684 | 8 => 398107 | 9 => 354813
  | 10 => 316228 | 11 => 281838 | 12 => 251189 | 13 => 223872 | 14 => 199526
  | 15 => 177828 | 16 => 158489 | 17 => 141254 | 18 => 125893 | 19 => 112202
  | _ => 100000

/-- 1 dB (100 mB) decade boost table in micro-units: `round(1000000 * 10^(d/20))`. -/
def posDecadeGainMicro (d : Nat) : Nat :=
  match d with
  | 0 => 1000000 | 1 => 1122018 | 2 => 1258925 | 3 => 1412538 | 4 => 1584893
  | 5 => 1778279 | 6 => 1995262 | 7 => 2238721 | 8 => 2511886 | 9 => 2818383
  | 10 => 3162278 | 11 => 3548134 | 12 => 3981072 | 13 => 4466836 | 14 => 5011872
  | 15 => 5623413 | 16 => 6309573 | 17 => 7079458 | 18 => 7943282 | 19 => 8912509
  | _ => 10000000

private theorem negDecadeGainMicro_antitone_step (d : Nat) :
    negDecadeGainMicro (d + 1) ≤ negDecadeGainMicro d := by
  match d with
  | 0 | 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 | 9
  | 10 | 11 | 12 | 13 | 14 | 15 | 16 | 17 | 18 | 19 => decide
  | n + 20 => simp [negDecadeGainMicro]

private theorem negDecadeGainMicro_antitone (a b : Nat) (h : a ≤ b) :
    negDecadeGainMicro b ≤ negDecadeGainMicro a := by
  induction h with
  | refl => exact Nat.le_refl _
  | step _ ih => exact Nat.le_trans (negDecadeGainMicro_antitone_step _) ih

private theorem negDecadeGainMicro_bounds (d : Nat) :
    100000 ≤ negDecadeGainMicro d ∧ negDecadeGainMicro d ≤ 1000000 := by
  match d with
  | 0 | 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 | 9
  | 10 | 11 | 12 | 13 | 14 | 15 | 16 | 17 | 18 | 19 => decide
  | n + 20 => simp [negDecadeGainMicro]

private theorem posDecadeGainMicro_mono_step (d : Nat) :
    posDecadeGainMicro d ≤ posDecadeGainMicro (d + 1) := by
  match d with
  | 0 | 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 | 9
  | 10 | 11 | 12 | 13 | 14 | 15 | 16 | 17 | 18 | 19 => decide
  | n + 20 => simp [posDecadeGainMicro]

private theorem posDecadeGainMicro_mono (a b : Nat) (h : a ≤ b) :
    posDecadeGainMicro a ≤ posDecadeGainMicro b := by
  induction h with
  | refl => exact Nat.le_refl _
  | step _ ih => exact Nat.le_trans ih (posDecadeGainMicro_mono_step _)

private theorem posDecadeGainMicro_bounds (d : Nat) :
    1000000 ≤ posDecadeGainMicro d ∧ posDecadeGainMicro d ≤ 10000000 := by
  match d with
  | 0 | 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 | 9
  | 10 | 11 | 12 | 13 | 14 | 15 | 16 | 17 | 18 | 19 => decide
  | n + 20 => simp [posDecadeGainMicro]

/-- High-resolution linear micro-gain (`1000000 = 1.0x`) for attenuation `att ∈ [0, 9999]` mB
    (`-99.99 dB` to `0 dB` with zero `-60 dB` cliff: `-80 dB = 100`, `-96 dB = 15`). -/
def negAttenToGainMicro (att : Nat) : Nat :=
  let decade := att / 2000
  let rem := att % 2000
  let idx := rem / 100
  let frac := rem % 100
  let g0 := negDecadeGainMicro idx
  let g1 := negDecadeGainMicro (idx + 1)
  let interp := g0 - ((g0 - g1) * frac) / 100
  if decade == 0 then interp
  else if decade == 1 then interp / 10
  else if decade == 2 then interp / 100
  else if decade == 3 then interp / 1000
  else if decade == 4 then interp / 10000
  else 0

/-- High-resolution linear micro-gain for positive boost `boost ∈ [0, 2000]` mB (`1.0x .. 10.0x`). -/
def posBoostToGainMicro (boost : Nat) : Nat :=
  let b := min boost 2000
  let idx := b / 100
  let frac := b % 100
  let g0 := posDecadeGainMicro idx
  let g1 := posDecadeGainMicro (idx + 1)
  g0 + ((g1 - g0) * frac) / 100

/-- Canonical millibel (`mB`, 1/100 dB) to linear micro-gain (`1000000 = 1.0x`),
    strictly muted for `mb ≤ -10000`, continuous across `-60..-99.99 dB`, and clamped to `maxMicro`. -/
def mbToGainMicro (mb : Int) (maxMicro : Nat) : Nat :=
  if mb ≤ -10000 then 0
  else if mb < 0 then
    let att := (0 - mb).toNat
    min (negAttenToGainMicro att) maxMicro
  else
    let boost := mb.toNat
    min (posBoostToGainMicro boost) maxMicro

theorem mbToGainMicro_mute (mb : Int) (maxMicro : Nat) (h : mb ≤ -10000) :
    mbToGainMicro mb maxMicro = 0 := by
  unfold mbToGainMicro; simp [h]

theorem mbToGainMicro_zero (maxMicro : Nat) :
    mbToGainMicro 0 maxMicro = min 1000000 maxMicro := by
  unfold mbToGainMicro posBoostToGainMicro posDecadeGainMicro; simp

theorem mbToGainMicro_le_max (mb : Int) (maxMicro : Nat) :
    mbToGainMicro mb maxMicro ≤ maxMicro := by
  unfold mbToGainMicro
  split
  · omega
  · split <;> (dsimp only; omega)

theorem mbToGainMicro_minus80db_nonzero :
    mbToGainMicro (-8000) 1000000 = 100 := by
  unfold mbToGainMicro negAttenToGainMicro negDecadeGainMicro
  have h1 : ¬ ((-8000 : Int) ≤ -10000) := by omega
  have h2 : (-8000 : Int) < 0 := by omega
  simp only [h1, h2, ↓reduceIte]
  have hAtt : (0 - (-8000 : Int)).toNat = 8000 := by omega
  rw [hAtt]
  have hDiv : 8000 / 2000 = 4 := by omega
  have hMod : 8000 % 2000 = 0 := by omega
  simp only [hDiv, hMod]
  decide

theorem negAttenToGainMicro_le_1000000 (att : Nat) :
    negAttenToGainMicro att ≤ 1000000 := by
  unfold negAttenToGainMicro
  dsimp only
  have hb := negDecadeGainMicro_bounds ((att % 2000) / 100)
  repeat (first | split | omega)

theorem posBoostToGainMicro_ge_1000000 (boost : Nat) :
    1000000 ≤ posBoostToGainMicro boost := by
  unfold posBoostToGainMicro
  dsimp only
  have hb := posDecadeGainMicro_bounds ((min boost 2000) / 100)
  omega

theorem negAttenToGainMicro_antitone (a b : Nat) (h : a ≤ b) :
    negAttenToGainMicro b ≤ negAttenToGainMicro a := by
  unfold negAttenToGainMicro
  dsimp only
  have hRange : ∀ (r : Nat),
      let idx := r / 100
      let frac := r % 100
      let g0 := negDecadeGainMicro idx
      let g1 := negDecadeGainMicro (idx + 1)
      100000 ≤ g0 - ((g0 - g1) * frac) / 100 ∧ g0 - ((g0 - g1) * frac) / 100 ≤ 1000000 := by
    intro r; dsimp only
    have hb0 := negDecadeGainMicro_bounds (r / 100)
    have hb1 := negDecadeGainMicro_bounds (r / 100 + 1)
    have hstep := negDecadeGainMicro_antitone_step (r / 100)
    have hfrac : r % 100 < 100 := Nat.mod_lt r (by omega)
    have hmul : (negDecadeGainMicro (r / 100) - negDecadeGainMicro (r / 100 + 1)) * (r % 100) ≤
                (negDecadeGainMicro (r / 100) - negDecadeGainMicro (r / 100 + 1)) * 100 :=
      Nat.mul_le_mul_left _ (by omega)
    have hdiv : ((negDecadeGainMicro (r / 100) - negDecadeGainMicro (r / 100 + 1)) * (r % 100)) / 100 ≤
                negDecadeGainMicro (r / 100) - negDecadeGainMicro (r / 100 + 1) := by omega
    omega
  have haR := hRange (a % 2000)
  have hbR := hRange (b % 2000)
  dsimp only at haR hbR
  by_cases hDec : a / 2000 = b / 2000
  · have hRem : a % 2000 ≤ b % 2000 := by omega
    have hInterp :
        negDecadeGainMicro (b % 2000 / 100) -
          (negDecadeGainMicro (b % 2000 / 100) - negDecadeGainMicro (b % 2000 / 100 + 1)) * (b % 2000 % 100) / 100 ≤
        negDecadeGainMicro (a % 2000 / 100) -
          (negDecadeGainMicro (a % 2000 / 100) - negDecadeGainMicro (a % 2000 / 100 + 1)) * (a % 2000 % 100) / 100 := by
      by_cases hIdx : a % 2000 / 100 = b % 2000 / 100
      · rw [hIdx]
        have hFr : a % 2000 % 100 ≤ b % 2000 % 100 := by omega
        have hM := Nat.mul_le_mul_left
          (negDecadeGainMicro (b % 2000 / 100) - negDecadeGainMicro (b % 2000 / 100 + 1)) hFr
        have hD := Nat.div_le_div_right (c := 100) hM
        omega
      · have hIdxLt : a % 2000 / 100 + 1 ≤ b % 2000 / 100 := by omega
        have hA1 := negDecadeGainMicro_antitone _ _ hIdxLt
        have hStepA := negDecadeGainMicro_antitone_step (a % 2000 / 100)
        have hFracA : a % 2000 % 100 < 100 := Nat.mod_lt _ (by omega)
        have hMulA : (negDecadeGainMicro (a % 2000 / 100) - negDecadeGainMicro (a % 2000 / 100 + 1)) * (a % 2000 % 100) ≤
                     (negDecadeGainMicro (a % 2000 / 100) - negDecadeGainMicro (a % 2000 / 100 + 1)) * 100 :=
          Nat.mul_le_mul_left _ (by omega)
        omega
    rw [hDec]
    repeat (first | split | (simp only [beq_iff_eq] at *; omega))
  · have hDecLt : a / 2000 < b / 2000 := by omega
    repeat (first | split | (simp only [beq_iff_eq] at *; omega))

theorem posBoostToGainMicro_mono (a b : Nat) (h : a ≤ b) :
    posBoostToGainMicro a ≤ posBoostToGainMicro b := by
  unfold posBoostToGainMicro
  dsimp only
  have hMin : min a 2000 ≤ min b 2000 := by omega
  by_cases hIdx : min a 2000 / 100 = min b 2000 / 100
  · rw [hIdx]
    have hFr : min a 2000 % 100 ≤ min b 2000 % 100 := by omega
    have hM := Nat.mul_le_mul_left
      (posDecadeGainMicro (min b 2000 / 100 + 1) - posDecadeGainMicro (min b 2000 / 100)) hFr
    have hD := Nat.div_le_div_right (c := 100) hM
    omega
  · have hIdxLt : min a 2000 / 100 + 1 ≤ min b 2000 / 100 := by omega
    have hA1 := posDecadeGainMicro_mono _ _ hIdxLt
    have hStepA := posDecadeGainMicro_mono_step (min a 2000 / 100)
    have hFracA : min a 2000 % 100 < 100 := Nat.mod_lt _ (by omega)
    have hMulA : (posDecadeGainMicro (min a 2000 / 100 + 1) - posDecadeGainMicro (min a 2000 / 100)) * (min a 2000 % 100) ≤
                 (posDecadeGainMicro (min a 2000 / 100 + 1) - posDecadeGainMicro (min a 2000 / 100)) * 100 :=
      Nat.mul_le_mul_left _ (by omega)
    omega

theorem mbToGainMicro_mono (a b : Int) (maxMicro : Nat) (h : a ≤ b) :
    mbToGainMicro a maxMicro ≤ mbToGainMicro b maxMicro := by
  unfold mbToGainMicro
  by_cases haM : a ≤ -10000
  · simp [haM]
  · have hbM : ¬ (b ≤ -10000) := by omega
    simp only [haM, hbM, ↓reduceIte]
    by_cases haN : a < 0
    · by_cases hbN : b < 0
      · simp only [haN, hbN, ↓reduceIte]
        have hAtt : (0 - b).toNat ≤ (0 - a).toNat := by omega
        have hAnt := negAttenToGainMicro_antitone _ _ hAtt
        omega
      · simp only [haN, hbN, ↓reduceIte]
        have hLe := negAttenToGainMicro_le_1000000 (0 - a).toNat
        have hGe := posBoostToGainMicro_ge_1000000 b.toNat
        omega
    · have hbN : ¬ (b < 0) := by omega
      simp only [haN, hbN, ↓reduceIte]
      have hNat : a.toNat ≤ b.toNat := by omega
      have hM := posBoostToGainMicro_mono _ _ hNat
      omega

/-- 1 dB (100 mB) decade attenuation table: `round(1000 * 10^(-d/20))` for `d ∈ 0..20`. -/
def negDecadeGainMilli (d : Nat) : Nat :=
  match d with
  | 0 => 1000
  | 1 => 891
  | 2 => 794
  | 3 => 708
  | 4 => 631
  | 5 => 562
  | 6 => 501
  | 7 => 447
  | 8 => 398
  | 9 => 355
  | 10 => 316
  | 11 => 282
  | 12 => 251
  | 13 => 224
  | 14 => 200
  | 15 => 178
  | 16 => 158
  | 17 => 141
  | 18 => 126
  | 19 => 112
  | _ => 100

/-- 1 dB (100 mB) decade boost table: `round(1000 * 10^(d/20))` for `d ∈ 0..20`. -/
def posDecadeGainMilli (d : Nat) : Nat :=
  match d with
  | 0 => 1000
  | 1 => 1122
  | 2 => 1259
  | 3 => 1413
  | 4 => 1585
  | 5 => 1778
  | 6 => 1995
  | 7 => 2239
  | 8 => 2512
  | 9 => 2818
  | 10 => 3162
  | 11 => 3548
  | 12 => 3981
  | 13 => 4467
  | 14 => 5012
  | 15 => 5623
  | 16 => 6310
  | 17 => 7079
  | 18 => 7943
  | 19 => 8913
  | _ => 10000

private theorem negDecadeGainMilli_antitone_step (d : Nat) :
    negDecadeGainMilli (d + 1) ≤ negDecadeGainMilli d := by
  match d with
  | 0 | 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 | 9
  | 10 | 11 | 12 | 13 | 14 | 15 | 16 | 17 | 18 | 19 => decide
  | n + 20 => simp [negDecadeGainMilli]

private theorem negDecadeGainMilli_antitone (a b : Nat) (h : a ≤ b) :
    negDecadeGainMilli b ≤ negDecadeGainMilli a := by
  induction h with
  | refl => exact Nat.le_refl _
  | step _ ih => exact Nat.le_trans (negDecadeGainMilli_antitone_step _) ih

private theorem negDecadeGainMilli_bounds (d : Nat) :
    100 ≤ negDecadeGainMilli d ∧ negDecadeGainMilli d ≤ 1000 := by
  match d with
  | 0 | 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 | 9
  | 10 | 11 | 12 | 13 | 14 | 15 | 16 | 17 | 18 | 19 => decide
  | n + 20 => simp [negDecadeGainMilli]

private theorem posDecadeGainMilli_mono_step (d : Nat) :
    posDecadeGainMilli d ≤ posDecadeGainMilli (d + 1) := by
  match d with
  | 0 | 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 | 9
  | 10 | 11 | 12 | 13 | 14 | 15 | 16 | 17 | 18 | 19 => decide
  | n + 20 => simp [posDecadeGainMilli]

private theorem posDecadeGainMilli_mono (a b : Nat) (h : a ≤ b) :
    posDecadeGainMilli a ≤ posDecadeGainMilli b := by
  induction h with
  | refl => exact Nat.le_refl _
  | step _ ih => exact Nat.le_trans ih (posDecadeGainMilli_mono_step _)

private theorem posDecadeGainMilli_bounds (d : Nat) :
    1000 ≤ posDecadeGainMilli d ∧ posDecadeGainMilli d ≤ 10000 := by
  match d with
  | 0 | 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 | 9
  | 10 | 11 | 12 | 13 | 14 | 15 | 16 | 17 | 18 | 19 => decide
  | n + 20 => simp [posDecadeGainMilli]

/-- Unclamped linear milli-gain for attenuation `att ∈ [0, 9999]` mB (`mb = -att`). -/
def negAttenToGainMilli (att : Nat) : Nat :=
  let decade := att / 2000
  let rem := att % 2000
  let idx := rem / 100
  let frac := rem % 100
  let g0 := negDecadeGainMilli idx
  let g1 := negDecadeGainMilli (idx + 1)
  let interp := g0 - ((g0 - g1) * frac) / 100
  if decade == 0 then interp
  else if decade == 1 then interp / 10
  else if decade == 2 then interp / 100
  else if decade == 3 then interp / 1000
  else 0

/-- Unclamped linear milli-gain for positive boost `boost ∈ [0, 2000]` mB. -/
def posBoostToGainMilli (boost : Nat) : Nat :=
  let b := min boost 2000
  let idx := b / 100
  let frac := b % 100
  let g0 := posDecadeGainMilli idx
  let g1 := posDecadeGainMilli (idx + 1)
  g0 + ((g1 - g0) * frac) / 100

/-- Canonical millibel (`mB`, 1/100 dB) to linear milli-gain (`1000 = 1.0x`),
    strictly muted for `mb ≤ -10000` and clamped to `maxMilli`. -/
def mbToGainMilli (mb : Int) (maxMilli : Nat) : Nat :=
  if mb ≤ -10000 then 0
  else if mb < 0 then
    let att := (0 - mb).toNat
    min (negAttenToGainMilli att) maxMilli
  else
    let boost := mb.toNat
    min (posBoostToGainMilli boost) maxMilli

theorem mbToGainMilli_mute (mb : Int) (maxMilli : Nat) (h : mb ≤ -10000) :
    mbToGainMilli mb maxMilli = 0 := by
  unfold mbToGainMilli
  simp [h]

theorem mbToGainMilli_zero (maxMilli : Nat) :
    mbToGainMilli 0 maxMilli = min 1000 maxMilli := by
  unfold mbToGainMilli posBoostToGainMilli posDecadeGainMilli
  simp

theorem mbToGainMilli_le_max (mb : Int) (maxMilli : Nat) :
    mbToGainMilli mb maxMilli ≤ maxMilli := by
  unfold mbToGainMilli
  split
  · omega
  · split <;> exact Nat.min_le_right _ _

private theorem negInterp_bounds (rem : Nat) (hRem : rem < 2000) :
    let idx := rem / 100
    let frac := rem % 100
    let g0 := negDecadeGainMilli idx
    let g1 := negDecadeGainMilli (idx + 1)
    100 ≤ g0 - ((g0 - g1) * frac) / 100 ∧ g0 - ((g0 - g1) * frac) / 100 ≤ 1000 := by
  dsimp only
  have hIdx : rem / 100 < 20 := by omega
  have hFrac : rem % 100 < 100 := by omega
  have hb0 := negDecadeGainMilli_bounds (rem / 100)
  have hb1 := negDecadeGainMilli_bounds (rem / 100 + 1)
  have hstep := negDecadeGainMilli_antitone_step (rem / 100)
  have hdiv : ((negDecadeGainMilli (rem / 100) - negDecadeGainMilli (rem / 100 + 1)) * (rem % 100)) / 100 ≤
              negDecadeGainMilli (rem / 100) - negDecadeGainMilli (rem / 100 + 1) := by
    have hmul : (negDecadeGainMilli (rem / 100) - negDecadeGainMilli (rem / 100 + 1)) * (rem % 100) ≤
                (negDecadeGainMilli (rem / 100) - negDecadeGainMilli (rem / 100 + 1)) * 100 :=
      Nat.mul_le_mul_left _ (by omega)
    omega
  omega

private theorem negInterp_antitone (r1 r2 : Nat) (h12 : r1 ≤ r2) (_h2 : r2 < 2000) :
    let f := fun r =>
      let idx := r / 100
      let frac := r % 100
      let g0 := negDecadeGainMilli idx
      let g1 := negDecadeGainMilli (idx + 1)
      g0 - ((g0 - g1) * frac) / 100
    f r2 ≤ f r1 := by
  dsimp only
  by_cases hSame : r1 / 100 = r2 / 100
  · rw [hSame]
    have hFrac : r1 % 100 ≤ r2 % 100 := by omega
    have hmul : (negDecadeGainMilli (r2 / 100) - negDecadeGainMilli (r2 / 100 + 1)) * (r1 % 100) ≤
                (negDecadeGainMilli (r2 / 100) - negDecadeGainMilli (r2 / 100 + 1)) * (r2 % 100) :=
      Nat.mul_le_mul_left _ hFrac
    have hdiv := Nat.div_le_div_right (c := 100) hmul
    omega
  · have hLt : r1 / 100 + 1 ≤ r2 / 100 := by omega
    have hTrans := negDecadeGainMilli_antitone (r1 / 100 + 1) (r2 / 100) hLt
    have hstep1 := negDecadeGainMilli_antitone_step (r1 / 100)
    have hFrac1 : r1 % 100 < 100 := by omega
    have hmul1 : (negDecadeGainMilli (r1 / 100) - negDecadeGainMilli (r1 / 100 + 1)) * (r1 % 100) ≤
                 (negDecadeGainMilli (r1 / 100) - negDecadeGainMilli (r1 / 100 + 1)) * 100 :=
      Nat.mul_le_mul_left _ (by omega)
    have hLow1 : negDecadeGainMilli (r1 / 100 + 1) ≤
                 negDecadeGainMilli (r1 / 100) -
                 ((negDecadeGainMilli (r1 / 100) - negDecadeGainMilli (r1 / 100 + 1)) * (r1 % 100)) / 100 := by
      omega
    have hUp2 : negDecadeGainMilli (r2 / 100) -
                ((negDecadeGainMilli (r2 / 100) - negDecadeGainMilli (r2 / 100 + 1)) * (r2 % 100)) / 100 ≤
                negDecadeGainMilli (r2 / 100) := Nat.sub_le _ _
    omega

theorem negAttenToGainMilli_antitone (a1 a2 : Nat) (h : a1 ≤ a2) :
    negAttenToGainMilli a2 ≤ negAttenToGainMilli a1 := by
  unfold negAttenToGainMilli
  have hb1 := negInterp_bounds (a1 % 2000) (by omega)
  have hb2 := negInterp_bounds (a2 % 2000) (by omega)
  dsimp only at hb1 hb2 ⊢
  by_cases hDec : a1 / 2000 = a2 / 2000
  · rw [hDec]
    have hRem : a1 % 2000 ≤ a2 % 2000 := by omega
    have hMono := negInterp_antitone (a1 % 2000) (a2 % 2000) hRem (by omega)
    dsimp only at hMono
    split
    · exact hMono
    · split
      · exact Nat.div_le_div_right hMono
      · split
        · exact Nat.div_le_div_right hMono
        · split
          · exact Nat.div_le_div_right hMono
          · omega
  · have hDecLt : a1 / 2000 < a2 / 2000 := by omega
    simp only [beq_iff_eq]
    repeat (split <;> try omega)

theorem posBoostToGainMilli_mono (b1 b2 : Nat) (h : b1 ≤ b2) :
    posBoostToGainMilli b1 ≤ posBoostToGainMilli b2 := by
  unfold posBoostToGainMilli
  dsimp only
  have hm : min b1 2000 ≤ min b2 2000 := by omega
  by_cases hSame : min b1 2000 / 100 = min b2 2000 / 100
  · rw [hSame]
    have hFrac : min b1 2000 % 100 ≤ min b2 2000 % 100 := by omega
    have hmul := Nat.mul_le_mul_left
      (posDecadeGainMilli (min b2 2000 / 100 + 1) - posDecadeGainMilli (min b2 2000 / 100)) hFrac
    have hdiv := Nat.div_le_div_right (c := 100) hmul
    omega
  · have hLt : min b1 2000 / 100 + 1 ≤ min b2 2000 / 100 := by omega
    have hTrans := posDecadeGainMilli_mono (min b1 2000 / 100 + 1) (min b2 2000 / 100) hLt
    have hstep1 := posDecadeGainMilli_mono_step (min b1 2000 / 100)
    have hmul1 : (posDecadeGainMilli (min b1 2000 / 100 + 1) - posDecadeGainMilli (min b1 2000 / 100)) *
                 (min b1 2000 % 100) ≤
                 (posDecadeGainMilli (min b1 2000 / 100 + 1) - posDecadeGainMilli (min b1 2000 / 100)) * 100 :=
      Nat.mul_le_mul_left _ (by omega)
    omega

theorem negAttenToGainMilli_le_1000 (att : Nat) :
    negAttenToGainMilli att ≤ 1000 := by
  have h := negAttenToGainMilli_antitone 0 att (Nat.zero_le att)
  have h0 : negAttenToGainMilli 0 = 1000 := by decide
  omega

theorem posBoostToGainMilli_ge_1000 (boost : Nat) :
    1000 ≤ posBoostToGainMilli boost := by
  have h := posBoostToGainMilli_mono 0 boost (Nat.zero_le boost)
  have h0 : posBoostToGainMilli 0 = 1000 := by decide
  omega

theorem mbToGainMilli_mono (a b : Int) (maxMilli : Nat) (h : a ≤ b) :
    mbToGainMilli a maxMilli ≤ mbToGainMilli b maxMilli := by
  unfold mbToGainMilli
  by_cases ha1 : a ≤ -10000
  · simp [ha1]
  · have hb1 : ¬ (b ≤ -10000) := by omega
    simp only [ha1, hb1, ↓reduceIte]
    by_cases ha2 : a < 0
    · by_cases hb2 : b < 0
      · simp only [ha2, hb2, ↓reduceIte]
        have hAtt : (0 - b).toNat ≤ (0 - a).toNat := by omega
        have hG := negAttenToGainMilli_antitone _ _ hAtt
        omega
      · simp only [ha2, hb2, ↓reduceIte]
        have hA := negAttenToGainMilli_le_1000 (0 - a).toNat
        have hB := posBoostToGainMilli_ge_1000 b.toNat
        omega
    · have hb2 : ¬ (b < 0) := by omega
      simp only [ha2, hb2, ↓reduceIte]
      have hB : a.toNat ≤ b.toNat := by omega
      have hG := posBoostToGainMilli_mono _ _ hB
      omega

/-- Canonical EAX 2.0/3.0 environment size (`[1000, 7500]` milli-meters) -> EFX cubic density `[0, 1000]`.
    Uses 64-bit safe arithmetic: `s^3 * 1000 / 7500^3` (`7500^3 * 1000 = 421,875,000,000,000 < 2^49`). -/
def eaxEnvSizeToDensityMilli (envSizeMilli : Int) : Nat :=
  let s : Nat := (clampInt envSizeMilli 1000 7500).toNat
  (s * s * s * 1000) / 421875000000

theorem eaxEnvSizeToDensity_bounds (envSizeMilli : Int) :
    eaxEnvSizeToDensityMilli envSizeMilli ≤ 1000 := by
  unfold eaxEnvSizeToDensityMilli
  dsimp only
  have hs : (clampInt envSizeMilli 1000 7500).toNat ≤ 7500 := by
    have hb := clampInt_bounds envSizeMilli 1000 7500 (by omega)
    omega
  have h2 := Nat.mul_le_mul hs hs
  have h3 := Nat.mul_le_mul h2 hs
  have h4 : (clampInt envSizeMilli 1000 7500).toNat * (clampInt envSizeMilli 1000 7500).toNat *
      (clampInt envSizeMilli 1000 7500).toNat * 1000 ≤ 421875000000 * 1000 := by omega
  omega

theorem eaxEnvSizeToDensity_max (envSizeMilli : Int) (h : 7500 ≤ envSizeMilli) :
    eaxEnvSizeToDensityMilli envSizeMilli = 1000 := by
  unfold eaxEnvSizeToDensityMilli clampInt
  have h1 : ¬ (envSizeMilli < 1000) := by omega
  by_cases h2 : envSizeMilli > 7500
  · simp [h1, h2]
  · have heq : envSizeMilli = 7500 := by omega
    subst heq
    simp

theorem eaxEnvSizeToDensity_mono (a b : Int) (h : a ≤ b) :
    eaxEnvSizeToDensityMilli a ≤ eaxEnvSizeToDensityMilli b := by
  unfold eaxEnvSizeToDensityMilli
  have hc := clampInt_mono a b 1000 7500 (by omega) h
  have hba := clampInt_bounds a 1000 7500 (by omega)
  have hbb := clampInt_bounds b 1000 7500 (by omega)
  have hs : (clampInt a 1000 7500).toNat ≤ (clampInt b 1000 7500).toNat := by omega
  have h2 := Nat.mul_le_mul hs hs
  have h3 := Nat.mul_le_mul h2 hs
  have h4 := Nat.mul_le_mul_right 1000 h3
  exact Nat.div_le_div_right h4

/-- Unified canonical lowering for EAX 2.0 / EAX 3.0 / EAX 4.0-5.0 / DSFX I3DL2 Reverb -> `ReverbIrFlat`.
    Shared between `dsound.dll` and `openal32.dll` to guarantee zero semantic drift. -/
def lowerEaxReverbIr
    (lRoom lRoomHf lRoomLf lReflections lReverb airAbsMb : Int)
    (envSizeMilli diffusionMilli decayTimeMs decayHfRatioMilli
     reflDelayUs lateDelayUs roomRolloffMilli : Int)
    (flags : Nat) (useEnvSize : Bool) (densityMilliOverride : Int) : ReverbIrFlat :=
  let dens : Int :=
    if useEnvSize then Int.ofNat (eaxEnvSizeToDensityMilli envSizeMilli)
    else densityMilliOverride
  let gainM : Int := Int.ofNat (mbToGainMilli lRoom 1000)
  let gainHfM : Int := Int.ofNat (mbToGainMilli lRoomHf 1000)
  let gainLfM : Int := Int.ofNat (mbToGainMilli lRoomLf 1000)
  let reflM : Int := Int.ofNat (mbToGainMilli lReflections 3160)
  let lateM : Int := Int.ofNat (mbToGainMilli lReverb 10000)
  let airM : Int := Int.ofNat (mbToGainMilli airAbsMb 1000)
  let hfLim : Nat := if (flags &&& 32) == 0 then 0 else 1
  sanitizeReverbIr
    dens diffusionMilli gainM gainHfM gainLfM
    decayTimeMs decayHfRatioMilli reflM reflDelayUs
    lateM lateDelayUs airM roomRolloffMilli hfLim

theorem lowerEaxReverbIr_bounds
    (lRoom lRoomHf lRoomLf lReflections lReverb airAbsMb : Int)
    (envSizeMilli diffusionMilli decayTimeMs decayHfRatioMilli
     reflDelayUs lateDelayUs roomRolloffMilli : Int)
    (flags : Nat) (useEnvSize : Bool) (densityMilliOverride : Int) :
    ReverbIrBounds
      (lowerEaxReverbIr lRoom lRoomHf lRoomLf lReflections lReverb airAbsMb
        envSizeMilli diffusionMilli decayTimeMs decayHfRatioMilli
        reflDelayUs lateDelayUs roomRolloffMilli flags useEnvSize densityMilliOverride) := by
  unfold lowerEaxReverbIr
  exact sanitizeReverbIr_bounds _ _ _ _ _ _ _ _ _ _ _ _ _ _

theorem lowerEaxReverbIr_muted_room
    (lRoom lRoomHf lRoomLf lReflections lReverb airAbsMb : Int)
    (envSizeMilli diffusionMilli decayTimeMs decayHfRatioMilli
     reflDelayUs lateDelayUs roomRolloffMilli : Int)
    (flags : Nat) (useEnvSize : Bool) (densityMilliOverride : Int)
    (hMute : lRoom ≤ -10000) :
    (lowerEaxReverbIr lRoom lRoomHf lRoomLf lReflections lReverb airAbsMb
      envSizeMilli diffusionMilli decayTimeMs decayHfRatioMilli
      reflDelayUs lateDelayUs roomRolloffMilli flags useEnvSize densityMilliOverride).gainMilli = 0 := by
  unfold lowerEaxReverbIr
  rw [mbToGainMilli_mute lRoom 1000 hMute]
  exact sanitizeReverbIr_zero_gain _ _ 0 _ _ _ _ _ _ _ _ _ _ _ (by omega)

/-- Canonical EAX 1.0 preset decay time table (in milliseconds, environments 0..25). -/
def eax10PresetDecayMs (env : Nat) : Nat :=
  match env with
  | 0 => 1490
  | 1 => 1490
  | 2 => 2310
  | 3 => 430
  | 4 => 380
  | 5 => 1220
  | 6 => 1490
  | 7 => 2390
  | 8 => 4310
  | 9 => 3920
  | 10 => 2710
  | 11 => 4180
  | 12 => 2860
  | 13 => 2390
  | 14 => 1490
  | 15 => 2910
  | 16 => 7240
  | 17 => 1540
  | 18 => 1690
  | 19 => 1990
  | 20 => 1380
  | 21 => 1720
  | 22 => 1490
  | 23 => 1800
  | 24 => 1650
  | 25 => 1500
  | _ => 1490

theorem eax10PresetDecayMs_bounds (env : Nat) :
    380 ≤ eax10PresetDecayMs env ∧ eax10PresetDecayMs env ≤ 7240 := by
  match env with
  | 0 | 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 | 9
  | 10 | 11 | 12 | 13 | 14 | 15 | 16 | 17 | 18 | 19
  | 20 | 21 | 22 | 23 | 24 | 25 => decide
  | n + 26 => simp [eax10PresetDecayMs]

/-- Canonical EAX 1.0 lowering (`env = 0` generic produces zero wet gain). -/
def lowerEax10ReverbIr (env : Nat) (volumeMilli decayTimeMs dampingMilli : Int) : ReverbIrFlat :=
  let volC : Int := clampInt volumeMilli 0 10000
  let dampC : Int := clampInt dampingMilli 50 1000
  let diffM : Int := if env == 0 then 0 else 1000
  let gainM : Int := if env == 0 then 0 else Int.ofNat ((volC.toNat * 450) / 1000)
  let baseDecay : Int := if decayTimeMs > 0 then decayTimeMs else Int.ofNat (eax10PresetDecayMs env)
  let decayHfM : Int := 500 + Int.ofNat (dampC.toNat / 2)
  let reflM : Int := Int.ofNat ((volC.toNat * 250) / 1000)
  sanitizeReverbIr
    1000 diffM gainM dampC 1000
    baseDecay decayHfM reflM 7000
    volC 11000 994 0 1

theorem lowerEax10ReverbIr_generic_silent (volumeMilli decayTimeMs dampingMilli : Int) :
    (lowerEax10ReverbIr 0 volumeMilli decayTimeMs dampingMilli).gainMilli = 0 := by
  unfold lowerEax10ReverbIr
  simp only [BEq.refl, ↓reduceIte]
  exact sanitizeReverbIr_zero_gain _ _ 0 _ _ _ _ _ _ _ _ _ _ _ (by omega)

theorem lowerEax10ReverbIr_bounds (env : Nat) (volumeMilli decayTimeMs dampingMilli : Int) :
    ReverbIrBounds (lowerEax10ReverbIr env volumeMilli decayTimeMs dampingMilli) := by
  unfold lowerEax10ReverbIr
  exact sanitizeReverbIr_bounds _ _ _ _ _ _ _ _ _ _ _ _ _ _

/-- Active EAX version source-attenuation selector (`0=none, 2=EAX2, 3=EAX3, 4=EAX4/5`). -/
structure EaxSourceMbFlat where
  directMb : Int
  occlusionMb : Int
  obstructionMb : Int
  deriving Repr, DecidableEq

def selectActiveEaxSourceMb (activeVer : Nat)
    (d2 o2 b2 d3 o3 b3 d4 o4 b4 : Int) : EaxSourceMbFlat :=
  if activeVer == 4 then { directMb := d4, occlusionMb := o4, obstructionMb := b4 }
  else if activeVer == 3 then { directMb := d3, occlusionMb := o3, obstructionMb := b3 }
  else if activeVer == 2 then { directMb := d2, occlusionMb := o2, obstructionMb := b2 }
  else { directMb := 0, occlusionMb := 0, obstructionMb := 0 }

theorem selectActiveEaxSourceMb_none_unity (d2 o2 b2 d3 o3 b3 d4 o4 b4 : Int) :
    selectActiveEaxSourceMb 0 d2 o2 b2 d3 o3 b3 d4 o4 b4 = ⟨0, 0, 0⟩ := by
  rfl

theorem selectActiveEaxSourceMb_exclusive (d2 o2 b2 d3 o3 b3 d4 o4 b4 : Int) :
    selectActiveEaxSourceMb 2 d2 o2 b2 d3 o3 b3 d4 o4 b4 = ⟨d2, o2, b2⟩ ∧
    selectActiveEaxSourceMb 3 d2 o2 b2 d3 o3 b3 d4 o4 b4 = ⟨d3, o3, b3⟩ ∧
    selectActiveEaxSourceMb 4 d2 o2 b2 d3 o3 b3 d4 o4 b4 = ⟨d4, o4, b4⟩ := by
  refine ⟨rfl, rfl, rfl⟩

-- =============================================================================
-- Complete EAX 1.0 - 5.0 & I3DL2 Formal Semantics
-- =============================================================================

/-- Canonical EAX 2.0 / EAX 3.0 / EAX 4.0-5.0 / I3DL2 acoustic environment preset (0..29).
    Shared across `dsound.dll` (EAX 2/3/4/5 + I3DL2), `dsdmo.dll` (I3DL2 DMO), and `openal32.dll` (EAX 2.0). -/
structure EaxEnvPresetFlat where
  roomMb : Int
  roomHfMb : Int
  envSizeMilli : Nat
  diffusionMilli : Nat
  decayTimeMs : Nat
  decayHfRatioMilli : Nat
  reflMb : Int
  reflDelayUs : Nat
  reverbMb : Int
  reverbDelayUs : Nat
  airAbsMb : Int
  densityMilli : Nat
  deriving Repr, DecidableEq

/-- Canonical 30-environment acoustic preset table (0..25 EAX 1/2/3/I3DL2 + 26..29 I3DL2 room/hall/plate). -/
def lookupEaxEnvPreset (env : Nat) : EaxEnvPresetFlat :=
  match env with
  | 0  => ⟨-1000,  -100,   7500, 1000,  1490,  830, -2602,   7000,   200, 11000, -5, 1000⟩ -- Generic
  | 1  => ⟨-1000, -6000,   1400, 1000,   170,  100, -1204,   1000,   207,  2000, -5, 1000⟩ -- PaddedCell
  | 2  => ⟨-1000,  -454,   1900, 1000,   400,  830, -1646,   2000,    53,  3000, -5, 1000⟩ -- Room
  | 3  => ⟨-1000, -1200,   1400, 1000,  1490,  540,  -370,   7000,  1030, 11000, -5, 1000⟩ -- Bathroom
  | 4  => ⟨-1000, -6000,   2500, 1000,   500,  100, -1376,   3000, -1104,  4000, -5, 1000⟩ -- LivingRoom
  | 5  => ⟨-1000,  -300,  11600, 1000,  2310,  640,  -711,  12000,    83, 17000, -5, 1000⟩ -- StoneRoom
  | 6  => ⟨-1000,  -476,  21600, 1000,  4320,  590,  -789,  20000,  -289, 30000, -5, 1000⟩ -- Auditorium
  | 7  => ⟨-1000,  -500,  19600, 1000,  3920,  700, -1230,  20000,    -2, 29000, -5, 1000⟩ -- ConcertHall
  | 8  => ⟨-1000,     0,  14600, 1000,  2910, 1300,  -602,  15000,  -302, 22000, -5, 1000⟩ -- Cave
  | 9  => ⟨-1000,  -698,  36200, 1000,  7240,  330, -1166,  20000,    16, 30000, -5, 1000⟩ -- Arena
  | 10 => ⟨-1000, -1000,  50300, 1000, 10050,  230,  -602,  20000,   198, 30000, -5, 1000⟩ -- Hangar
  | 11 => ⟨-1000, -4000,   1900, 1000,   300,  100, -1831,   2000, -1630, 30000, -5, 1000⟩ -- CarpetedHallway
  | 12 => ⟨-1000,  -300,   1800, 1000,  1490,  590, -1219,   7000,   441, 11000, -5, 1000⟩ -- Hallway
  | 13 => ⟨-1000,  -237,  13500, 1000,  2700,  790, -1214,  13000,   395, 20000, -5, 1000⟩ -- StoneCorridor
  | 14 => ⟨-1000,  -270,   7500, 1000,  1490,  860, -1204,   7000,    -4, 11000, -5, 1000⟩ -- Alley
  | 15 => ⟨-1000, -3300,  38000,  300,  1490,  540, -2560, 162000,  -229, 88000, -5,  790⟩ -- Forest
  | 16 => ⟨-1000,  -800,   7500,  500,  1490,  670, -2273,   7000, -1691, 11000, -5, 1000⟩ -- City
  | 17 => ⟨-1000, -2500, 100000,  270,  1490,  210, -2780, 300000, -1434, 100000, -5, 1000⟩ -- Mountains
  | 18 => ⟨-1000, -1000,  17500, 1000,  1490,  830, -10000, 61000,   500, 25000, -5, 1000⟩ -- Quarry
  | 19 => ⟨-1000, -2000,  42500,  210,  1490,  500, -2466, 179000, -1926, 100000, -5, 1000⟩ -- Plain
  | 20 => ⟨-1000,     0,   8300, 1000,  1650, 1500, -1363,   8000, -1153, 12000, -5, 1000⟩ -- ParkingLot
  | 21 => ⟨-1000, -1000,   1700,  800,  2810,  140,   429,  14000,  1023, 21000, -5,  600⟩ -- SewerPipe
  | 22 => ⟨-1000, -4000,   1800, 1000,  1490,  100,  -449,   7000,  1700, 11000, -5, 1000⟩ -- Underwater
  | 23 => ⟨-1000,     0,   1900,  500,  8390, 1390,  -115,   2000,   985, 30000, -5, 1000⟩ -- Drugged
  | 24 => ⟨-1000,  -400,   1800,  600, 17230,  560, -1713,  20000,  -613, 30000, -5, 1000⟩ -- Dizzy
  | 25 => ⟨-1000,  -151,   1000,  500,  7560,  910,  -626,  20000,   774, 30000, -5, 1000⟩ -- Psychotic
  | 26 => ⟨-1000,  -600,   2200, 1000,  1100,  830,  -400,   5000,   500, 10000, -5, 1000⟩ -- I3DL2 SmallRoom
  | 27 => ⟨-1000,  -600,   4000, 1000,  1300,  830, -1000,  10000,  -200, 20000, -5, 1000⟩ -- I3DL2 MediumRoom
  | 28 => ⟨-1000,  -600,   7500, 1000,  1500,  830, -1600,  20000, -1000, 40000, -5, 1000⟩ -- I3DL2 LargeRoom
  | 29 => ⟨-1000,  -200,   6000, 1000,  1300,  900,     0,   2000,     0, 10000, -5,  750⟩ -- I3DL2 Plate
  | _  => ⟨-1000,  -100,   7500, 1000,  1490,  830, -2602,   7000,   200, 11000, -5, 1000⟩

def EaxEnvPresetBounds (p : EaxEnvPresetFlat) : Prop :=
  (-10000 : Int) ≤ p.roomMb ∧ p.roomMb ≤ 0 ∧
  (-10000 : Int) ≤ p.roomHfMb ∧ p.roomHfMb ≤ 0 ∧
  1000 ≤ p.envSizeMilli ∧ p.envSizeMilli ≤ 100000 ∧
  p.diffusionMilli ≤ 1000 ∧
  100 ≤ p.decayTimeMs ∧ p.decayTimeMs ≤ 20000 ∧
  100 ≤ p.decayHfRatioMilli ∧ p.decayHfRatioMilli ≤ 2000 ∧
  (-10000 : Int) ≤ p.reflMb ∧ p.reflMb ≤ 1000 ∧
  p.reflDelayUs ≤ 300000 ∧
  (-10000 : Int) ≤ p.reverbMb ∧ p.reverbMb ≤ 2000 ∧
  p.reverbDelayUs ≤ 100000 ∧
  (-100 : Int) ≤ p.airAbsMb ∧ p.airAbsMb ≤ 0 ∧
  p.densityMilli ≤ 1000

theorem lookupEaxEnvPreset_bounds (env : Nat) :
    EaxEnvPresetBounds (lookupEaxEnvPreset env) := by
  unfold EaxEnvPresetBounds
  match env with
  | 0 | 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 | 9
  | 10 | 11 | 12 | 13 | 14 | 15 | 16 | 17 | 18 | 19
  | 20 | 21 | 22 | 23 | 24 | 25 | 26 | 27 | 28 | 29 => decide
  | _ + 30 =>
    simp only [lookupEaxEnvPreset]
    decide

theorem lookupEaxEnvPreset_reverb_bounds (env : Nat) :
    let p := lookupEaxEnvPreset env
    ReverbIrBounds
      (lowerEaxReverbIr p.roomMb p.roomHfMb 0 p.reflMb p.reverbMb p.airAbsMb
        (Int.ofNat p.envSizeMilli) (Int.ofNat p.diffusionMilli)
        (Int.ofNat p.decayTimeMs) (Int.ofNat p.decayHfRatioMilli)
        (Int.ofNat p.reflDelayUs) (Int.ofNat p.reverbDelayUs) 0 32 true (Int.ofNat p.densityMilli)) := by
  exact lowerEaxReverbIr_bounds _ _ _ _ _ _ _ _ _ _ _ _ _ _ _ _

/-- EAX 1.0 buffer reverb mix (`< 0` = `EAX_REVERBMIX_USEDISTANCE` auto full send `1000`,
    `0` = dry/silent, `(0..1000]` = explicit wet send). -/
def lowerEax10BufferMixMilli (mixMilli : Int) : Nat :=
  if mixMilli < 0 then 1000
  else (clampInt mixMilli 0 1000).toNat

theorem lowerEax10BufferMixMilli_bounds (mixMilli : Int) :
    lowerEax10BufferMixMilli mixMilli ≤ 1000 := by
  unfold lowerEax10BufferMixMilli
  split
  · omega
  · have hb := clampInt_bounds mixMilli 0 1000 (by omega)
    omega

theorem lowerEax10BufferMixMilli_auto_negative (mixMilli : Int) (hNeg : mixMilli < 0) :
    lowerEax10BufferMixMilli mixMilli = 1000 := by
  unfold lowerEax10BufferMixMilli
  simp [hNeg]

theorem lowerEax10BufferMixMilli_zero_dry :
    lowerEax10BufferMixMilli 0 = 0 := by
  decide

end DxcaCore.EaxLowering
