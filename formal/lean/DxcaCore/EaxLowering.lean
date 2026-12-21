import DxcaCore.EfxSchema

/-!
# Formal EAX 1.0-5.0, DirectSound DSFX & XAudio2/XAPOFX Semantic Lowering (`DxcaCore.EaxLowering`)

Single Source of Truth (SSOT) for lowering Windows audio effect APIs onto the
canonical `DxcaCore.EfxSchema` IR:
- Monotonic millibel (`mB`) -> milli-gain transfer (`mbToGainMilli`)
- Canonical EAX 2.0/3.0/4.0/5.0/I3DL2 environment-size -> cubic density and reverb lowering
  (eliminating semantic drift between `dsound.dll` and `openal32.dll`)
- EAX 1.0 26-preset decay table & generic-environment silence invariant
- Active EAX version exclusivity (`selectActiveEaxSourceMb`)
- DirectSound SetFX DMO lowering (`lowerDsfxEchoIr`, `dsfxChorusPhaseDeg`, `lowerDsfxGargleIr`)
- XAudio2 `XAUDIO2FX_REVERB_PARAMETERS` (`disableLateField`, `wetDryMix`),
  `FXECHO` delay-split conservation, and `FXMASTERINGLIMITER` bounds.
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

/-- DirectSound DSFX Chorus/Flanger phase index (`0..4`) -> phase degrees (`-180..+180`). -/
def dsfxChorusPhaseDeg (phaseIdx : Int) : Int :=
  if phaseIdx ≤ 0 then -180
  else if phaseIdx == 1 then -90
  else if phaseIdx == 2 then 0
  else if phaseIdx == 3 then 90
  else 180

theorem dsfxChorusPhaseDeg_bounds (phaseIdx : Int) :
    (-180 : Int) ≤ dsfxChorusPhaseDeg phaseIdx ∧ dsfxChorusPhaseDeg phaseIdx ≤ 180 := by
  unfold dsfxChorusPhaseDeg
  repeat (split <;> try omega)

/-- DirectSound DSFX Echo lowering -> canonical `EchoIrFlat` (full `[1, 2000]` ms L/R delays,
    preserving `R < L` via negative spread swap, flat `dampingMilli = 0`, and `wetDryMilli` in `gainMilli`). -/
def lowerDsfxEchoIr (leftDelayUs rightDelayUs feedbackMilli : Int) (panDelay : Int) (wetDryMilli : Int) : EchoIrFlat :=
  let lUs : Int := clampInt leftDelayUs 1000 2000000
  let rUs : Int := clampInt rightDelayUs 1000 2000000
  let swap : Bool := rUs < lUs
  let minUs : Int := if swap then rUs else lUs
  let diffUs : Int := if swap then lUs - rUs else rUs - lUs
  let spreadM : Int :=
    if panDelay == 0 then
      if swap then -1 else 0
    else
      if swap then -1000 else 1000
  sanitizeEchoIr minUs diffUs 0 feedbackMilli spreadM wetDryMilli

theorem lowerDsfxEchoIr_stable (leftDelayUs rightDelayUs feedbackMilli panDelay wetDryMilli : Int) :
    let e := lowerDsfxEchoIr leftDelayUs rightDelayUs feedbackMilli panDelay wetDryMilli
    e.delayUs ≤ 2000000 ∧ e.lrDelayUs ≤ 1999000 ∧ e.feedbackMilli ≤ 980 ∧ e.gainMilli ≤ 1000 := by
  unfold lowerDsfxEchoIr sanitizeEchoIr
  simp only
  have hL := clampInt_bounds leftDelayUs 1000 2000000 (by omega)
  have hR := clampInt_bounds rightDelayUs 1000 2000000 (by omega)
  have hClampIn : ∀ (x lo hi : Int), lo ≤ x → x ≤ hi → clampInt x lo hi = x := by
    intro x lo hi ha hb; unfold clampInt
    have hna : ¬ (x < lo) := by omega
    have hnb : ¬ (x > hi) := by omega
    simp [hna, hnb]
  have hMinBounds : 1000 ≤ (if decide (clampInt rightDelayUs 1000 2000000 < clampInt leftDelayUs 1000 2000000) = true
      then clampInt rightDelayUs 1000 2000000 else clampInt leftDelayUs 1000 2000000) ∧
      (if decide (clampInt rightDelayUs 1000 2000000 < clampInt leftDelayUs 1000 2000000) = true
      then clampInt rightDelayUs 1000 2000000 else clampInt leftDelayUs 1000 2000000) ≤ 2000000 := by
    split <;> omega
  have hDiffBounds : 0 ≤ (if decide (clampInt rightDelayUs 1000 2000000 < clampInt leftDelayUs 1000 2000000) = true
      then clampInt leftDelayUs 1000 2000000 - clampInt rightDelayUs 1000 2000000
      else clampInt rightDelayUs 1000 2000000 - clampInt leftDelayUs 1000 2000000) ∧
      (if decide (clampInt rightDelayUs 1000 2000000 < clampInt leftDelayUs 1000 2000000) = true
      then clampInt leftDelayUs 1000 2000000 - clampInt rightDelayUs 1000 2000000
      else clampInt rightDelayUs 1000 2000000 - clampInt leftDelayUs 1000 2000000) ≤ 1999000 := by
    split <;> (rename_i h; simp only [decide_eq_true_eq] at h; omega)
  have hMEq := hClampIn _ 0 2000000 (by omega) hMinBounds.2
  have hDEq := hClampIn _ 0 2000000 hDiffBounds.1 (by omega)
  have hFb := clampInt_bounds feedbackMilli 0 980 (by omega)
  have hWd := clampInt_bounds wetDryMilli 0 1000 (by omega)
  rw [hMEq, hDEq]
  exact ⟨by omega, by omega, by omega, by omega⟩

/-- DirectSound DSFX Gargle lowering -> Ring Modulator parameters (`rateHz`, `waveform`):
    `DSFXGARGLE_WAVE_TRIANGLE (0) -> 3 (true triangle)`, `DSFXGARGLE_WAVE_SQUARE (1) -> 2 (square)`. -/
structure GargleIrFlat where
  rateHz : Nat
  waveform : Nat
  deriving Repr, DecidableEq

def lowerDsfxGargleIr (rateHz waveShape : Nat) : GargleIrFlat :=
  { rateHz := clampNat rateHz 1 1000
    waveform := if waveShape == 1 then 2 else 3 }

theorem lowerDsfxGargleIr_bounds (rateHz waveShape : Nat) :
    let g := lowerDsfxGargleIr rateHz waveShape
    1 ≤ g.rateHz ∧ g.rateHz ≤ 1000 ∧ (g.waveform = 2 ∨ g.waveform = 3) := by
  unfold lowerDsfxGargleIr
  simp only
  have hb := clampNat_bounds rateHz 1 1000 (by omega)
  refine ⟨hb.1, hb.2, ?_⟩
  split <;> omega

/-- XAudio2 `XAUDIO2FX_REVERB_PARAMETERS` (2.7 & 2.9 with `disableLateField`) -> `ReverbIrFlat` + `wetGainMilli`. -/
structure Xa2ReverbIrFlat where
  reverb : ReverbIrFlat
  wetGainMilli : Nat
  hfRefHz : Nat
  deriving Repr, DecidableEq

def lowerXa2ReverbIr
    (wetDryMilli densityPctMilli lateDiff : Int)
    (highEqGain : Int)
    (roomFilterMainMb roomFilterHfMb reflectionsMb reverbMb : Int)
    (reflectionsDelayMs reverbDelayMs decayTimeMs roomFilterFreqHz : Int)
    (disableLateField : Bool) : Xa2ReverbIrFlat :=
  let densM : Int := clampInt (if densityPctMilli < 0 then 0 else Int.ofNat (densityPctMilli.toNat / 100)) 0 1000
  let diffC : Int := clampInt lateDiff 0 15
  let diffM : Int := Int.ofNat ((diffC.toNat * 1000) / 15)
  let eqC : Int := clampInt highEqGain 0 12
  let decayHfM : Int := 500 + Int.ofNat ((eqC.toNat * 1000) / 16)
  let gainM : Int := Int.ofNat (mbToGainMilli roomFilterMainMb 1000)
  let gainHfM : Int := Int.ofNat (mbToGainMilli roomFilterHfMb 1000)
  let reflM : Int := Int.ofNat (mbToGainMilli reflectionsMb 3160)
  let lateM : Int := if disableLateField then 0 else Int.ofNat (mbToGainMilli reverbMb 10000)
  let reflUs : Int := clampInt reflectionsDelayMs 0 300 * 1000
  let lateUs : Int := clampInt reverbDelayMs 0 100 * 1000
  let wetC : Int := clampInt wetDryMilli 0 100000
  let rev := sanitizeReverbIr
    densM diffM gainM gainHfM 1000
    decayTimeMs decayHfM reflM reflUs
    lateM lateUs 994 0 1
  { reverb := rev
    wetGainMilli := wetC.toNat / 100
    hfRefHz := (clampInt roomFilterFreqHz 20 20000).toNat }

theorem lowerXa2ReverbIr_bounds
    (wetDryMilli densityPctMilli lateDiff highEqGain
     roomFilterMainMb roomFilterHfMb reflectionsMb reverbMb
     reflectionsDelayMs reverbDelayMs decayTimeMs roomFilterFreqHz : Int)
    (disableLateField : Bool) :
    let x := lowerXa2ReverbIr wetDryMilli densityPctMilli lateDiff highEqGain
               roomFilterMainMb roomFilterHfMb reflectionsMb reverbMb
               reflectionsDelayMs reverbDelayMs decayTimeMs roomFilterFreqHz disableLateField
    ReverbIrBounds x.reverb ∧ x.wetGainMilli ≤ 1000 ∧ 20 ≤ x.hfRefHz ∧ x.hfRefHz ≤ 20000 := by
  unfold lowerXa2ReverbIr
  simp only
  refine ⟨sanitizeReverbIr_bounds _ _ _ _ _ _ _ _ _ _ _ _ _ _, ?_, ?_, ?_⟩
  · have hb := clampInt_bounds wetDryMilli 0 100000 (by omega)
    omega
  · have hb := clampInt_bounds roomFilterFreqHz 20 20000 (by omega)
    omega
  · have hb := clampInt_bounds roomFilterFreqHz 20 20000 (by omega)
    omega

theorem lowerXa2ReverbIr_disableLateField_zeros_late
    (wetDryMilli densityPctMilli lateDiff highEqGain
     roomFilterMainMb roomFilterHfMb reflectionsMb reverbMb
     reflectionsDelayMs reverbDelayMs decayTimeMs roomFilterFreqHz : Int) :
    (lowerXa2ReverbIr wetDryMilli densityPctMilli lateDiff highEqGain
      roomFilterMainMb roomFilterHfMb reflectionsMb reverbMb
      reflectionsDelayMs reverbDelayMs decayTimeMs roomFilterFreqHz true).reverb.lateGainMilli = 0 := by
  unfold lowerXa2ReverbIr sanitizeReverbIr clampInt
  simp

theorem lowerXa2ReverbIr_zero_wet_dry
    (densityPctMilli lateDiff highEqGain
     roomFilterMainMb roomFilterHfMb reflectionsMb reverbMb
     reflectionsDelayMs reverbDelayMs decayTimeMs roomFilterFreqHz : Int)
    (disableLateField : Bool) :
    (lowerXa2ReverbIr 0 densityPctMilli lateDiff highEqGain
      roomFilterMainMb roomFilterHfMb reflectionsMb reverbMb
      reflectionsDelayMs reverbDelayMs decayTimeMs roomFilterFreqHz disableLateField).wetGainMilli = 0 := by
  unfold lowerXa2ReverbIr clampInt
  simp

/-- XAudio2 `FXECHO` lowering -> split `EchoIrFlat` + `wetGainMilli` (full `[1, 2000] ms` range). -/
structure Xa2EchoIrFlat where
  echo : EchoIrFlat
  wetGainMilli : Nat
  deriving Repr, DecidableEq

def lowerXa2FxEchoIr (delayUs feedbackMilli wetDryMilli : Int) : Xa2EchoIrFlat :=
  let totalUs : Int := clampInt delayUs 1000 2000000
  let firstUs : Int := min totalUs 1000000
  let remUs : Int := totalUs - firstUs
  { echo := sanitizeEchoIr firstUs remUs 150 feedbackMilli 150 1000
    wetGainMilli := (clampInt wetDryMilli 0 1000).toNat }

theorem lowerXa2FxEchoIr_split_bounds (delayUs feedbackMilli wetDryMilli : Int) :
    let x := lowerXa2FxEchoIr delayUs feedbackMilli wetDryMilli
    x.echo.delayUs ≤ 1000000 ∧
    x.echo.lrDelayUs ≤ 1000000 ∧
    x.echo.feedbackMilli ≤ 980 ∧
    x.wetGainMilli ≤ 1000 := by
  unfold lowerXa2FxEchoIr sanitizeEchoIr
  simp only
  have hTotal := clampInt_bounds delayUs 1000 2000000 (by omega)
  have hClampIn : ∀ (x lo hi : Int), lo ≤ x → x ≤ hi → clampInt x lo hi = x := by
    intro x lo hi ha hb; unfold clampInt
    have hna : ¬ (x < lo) := by omega
    have hnb : ¬ (x > hi) := by omega
    simp [hna, hnb]
  have hFirstEq := hClampIn (min (clampInt delayUs 1000 2000000) 1000000) 0 2000000 (by omega) (by omega)
  have hRemEq := hClampIn (clampInt delayUs 1000 2000000 - min (clampInt delayUs 1000 2000000) 1000000) 0 2000000 (by omega) (by omega)
  have hFb := clampInt_bounds feedbackMilli 0 980 (by omega)
  have hWet := clampInt_bounds wetDryMilli 0 1000 (by omega)
  rw [hFirstEq, hRemEq]
  exact ⟨by omega, by omega, by omega, by omega⟩

theorem lowerXa2FxEchoIr_conserves_delay_up_to_2000ms
    (delayUs feedbackMilli wetDryMilli : Int)
    (hLo : 1000 ≤ delayUs) (hHi : delayUs ≤ 2000000) :
    let x := lowerXa2FxEchoIr delayUs feedbackMilli wetDryMilli
    x.echo.delayUs + x.echo.lrDelayUs = delayUs.toNat := by
  unfold lowerXa2FxEchoIr sanitizeEchoIr
  simp only
  have hClampIn : ∀ (x lo hi : Int), lo ≤ x → x ≤ hi → clampInt x lo hi = x := by
    intro x lo hi ha hb; unfold clampInt
    have hna : ¬ (x < lo) := by omega
    have hnb : ¬ (x > hi) := by omega
    simp [hna, hnb]
  rw [hClampIn delayUs 1000 2000000 hLo hHi]
  rw [hClampIn (min delayUs 1000000) 0 2000000 (by omega) (by omega)]
  rw [hClampIn (delayUs - min delayUs 1000000) 0 2000000 (by omega) (by omega)]
  omega

/-- XAudio2 `FXMASTERINGLIMITER` lowering -> `CompressorIrFlat`
    (`release ∈ [1, 20] ms` exact, `loudness ∈ [1, 1800]`, brickwall `20:1`, `thresh ∈ [-24, -0.5] dB`). -/
def lowerXa2FxLimiterIr (releaseMs loudness : Nat) : CompressorIrFlat :=
  let relMs : Nat := clampNat releaseMs 1 20
  let relUs : Int := Int.ofNat (relMs * 1000)
  let loudC : Nat := clampNat loudness 1 1800
  let threshMag : Int := clampInt (Int.ofNat ((loudC * 2400) / 1800)) 50 2400
  let makeupM : Int := clampInt (Int.ofNat (1000 + (loudC * 500) / 1800)) 1000 1500
  sanitizeCompressorIr 1 1000 relUs (-threshMag) 2000 makeupM

theorem lowerXa2FxLimiterIr_bounds (releaseMs loudness : Nat) :
    let c := lowerXa2FxLimiterIr releaseMs loudness
    c.onOff = 1 ∧
    c.attackUs = 1000 ∧
    1000 ≤ c.releaseUs ∧ c.releaseUs ≤ 20000 ∧
    (-2400 : Int) ≤ c.threshCentiDb ∧ c.threshCentiDb ≤ (-50 : Int) ∧
    c.ratioCenti = 2000 ∧
    1000 ≤ c.makeupMilli ∧ c.makeupMilli ≤ 1500 := by
  unfold lowerXa2FxLimiterIr sanitizeCompressorIr
  simp only
  have hRel := clampNat_bounds releaseMs 1 20 (by omega)
  have hRelMul : 1000 ≤ clampNat releaseMs 1 20 * 1000 ∧ clampNat releaseMs 1 20 * 1000 ≤ 20000 := by omega
  have hTh := clampInt_bounds (Int.ofNat (clampNat loudness 1 1800 * 2400 / 1800)) 50 2400 (by omega)
  have hMk := clampInt_bounds (Int.ofNat (1000 + clampNat loudness 1 1800 * 500 / 1800)) 1000 1500 (by omega)
  have hClampIn : ∀ (x lo hi : Int), lo ≤ x → x ≤ hi → clampInt x lo hi = x := by
    intro x lo hi h1 h2
    unfold clampInt
    have ha : ¬ (x < lo) := by omega
    have hb : ¬ (x > hi) := by omega
    simp [ha, hb]
  have hRelEq := hClampIn (↑(clampNat releaseMs 1 20 * 1000)) 1000 3000000
    (show (1000 : Int) ≤ ↑(clampNat releaseMs 1 20 * 1000) from Int.ofNat_le.mpr hRelMul.1)
    (show (↑(clampNat releaseMs 1 20 * 1000) : Int) ≤ 3000000 from Int.ofNat_le.mpr (Nat.le_trans hRelMul.2 (by decide)))
  have hThEq := hClampIn (-(clampInt (Int.ofNat (clampNat loudness 1 1800 * 2400 / 1800)) 50 2400)) (-6000) 0 (by omega) (by omega)
  have hMkEq := hClampIn (clampInt (Int.ofNat (1000 + clampNat loudness 1 1800 * 500 / 1800)) 1000 1500) 1 100000 (by omega) (by omega)
  rw [show Int.ofNat (clampNat releaseMs 1 20 * 1000) = ↑(clampNat releaseMs 1 20 * 1000) from rfl]
  rw [hRelEq, hThEq, hMkEq, Int.toNat_natCast]
  refine ⟨by decide, by decide, hRelMul.1, hRelMul.2, by omega, by omega, by decide, by omega, by omega⟩

theorem lowerXa2FxLimiterIr_release_exact (releaseMs loudness : Nat)
    (h1 : 1 ≤ releaseMs) (h2 : releaseMs ≤ 20) :
    (lowerXa2FxLimiterIr releaseMs loudness).releaseUs = releaseMs * 1000 := by
  unfold lowerXa2FxLimiterIr sanitizeCompressorIr
  simp only
  have hNatIn : clampNat releaseMs 1 20 = releaseMs := by
    unfold clampNat
    have ha : ¬ (releaseMs < 1) := by omega
    have hb : ¬ (releaseMs > 20) := by omega
    simp [ha, hb]
  rw [hNatIn]
  have hClampIn : ∀ (x lo hi : Int), lo ≤ x → x ≤ hi → clampInt x lo hi = x := by
    intro x lo hi ha hb
    unfold clampInt
    have hna : ¬ (x < lo) := by omega
    have hnb : ¬ (x > hi) := by omega
    simp [hna, hnb]
  have hMulLo : 1000 ≤ releaseMs * 1000 := by omega
  have hMulHi : releaseMs * 1000 ≤ 3000000 := by omega
  rw [show Int.ofNat (releaseMs * 1000) = ↑(releaseMs * 1000) from rfl]
  rw [hClampIn (↑(releaseMs * 1000)) 1000 3000000
    (Int.ofNat_le.mpr hMulLo) (Int.ofNat_le.mpr hMulHi), Int.toNat_natCast]

/-- XAudio2 6-filter lowering (`LowPass=0, BandPass=1, HighPass=2, Notch=3,
    LowPassOnePole=4, HighPassOnePole=5`) -> canonical `DxcaCmdEfxFilterPayload` fields. -/
structure Xa2FilterIrFlat where
  filterType : Nat
  gainMilli : Nat
  gainHfMilli : Nat
  gainLfMilli : Nat
  deriving Repr, DecidableEq

def lowerXa2FilterIr (xaFilterType : Nat) (freqMilli oneOverQMilli : Int) : Xa2FilterIrFlat :=
  let w : Nat := (clampInt freqMilli 20 1000).toNat
  let qInv : Nat := (clampInt oneOverQMilli 125 1500).toNat
  let damp : Nat := (clampInt (Int.ofNat (qInv / 2)) 62 990).toNat
  if xaFilterType == 0 then
    -- 2-pole SVF LowPass: cutoff in gainHf, 1/(2Q) damping in gainLf (< 1000 triggers Q modulation)
    { filterType := 1, gainMilli := 1000, gainHfMilli := w, gainLfMilli := damp }
  else if xaFilterType == 1 then
    -- 2-pole SVF BandPass
    { filterType := 3, gainMilli := 1000, gainHfMilli := w, gainLfMilli := damp }
  else if xaFilterType == 2 then
    -- 2-pole SVF HighPass: HP cutoff encoded in gainLf, Q damping in gainHf
    let hpCut : Nat := (clampInt (1000 - Int.ofNat ((w * 900) / 1000)) 20 1000).toNat
    { filterType := 2, gainMilli := 1000, gainHfMilli := damp, gainLfMilli := hpCut }
  else if xaFilterType == 3 then
    -- 2-pole SVF Notch (`DXCA_EFX_FILTER_NOTCH = 4`)
    { filterType := 4, gainMilli := 1000, gainHfMilli := w, gainLfMilli := damp }
  else if xaFilterType == 4 then
    -- 1-pole LowPass (`DXCA_EFX_FILTER_LOWPASS_1P = 5`, -6 dB/oct)
    { filterType := 5, gainMilli := 1000, gainHfMilli := w, gainLfMilli := 1000 }
  else if xaFilterType == 5 then
    -- 1-pole HighPass (`DXCA_EFX_FILTER_HIGHPASS_1P = 6`, -6 dB/oct)
    let hpCut : Nat := (clampInt (1000 - Int.ofNat ((w * 900) / 1000)) 20 1000).toNat
    { filterType := 6, gainMilli := 1000, gainHfMilli := 1000, gainLfMilli := hpCut }
  else
    { filterType := 0, gainMilli := 1000, gainHfMilli := 1000, gainLfMilli := 1000 }

theorem lowerXa2FilterIr_bounds (xaFilterType : Nat) (freqMilli oneOverQMilli : Int) :
    let f := lowerXa2FilterIr xaFilterType freqMilli oneOverQMilli
    f.filterType ≤ 6 ∧
    f.gainMilli ≤ 1000 ∧
    20 ≤ f.gainHfMilli ∧ f.gainHfMilli ≤ 1000 ∧
    20 ≤ f.gainLfMilli ∧ f.gainLfMilli ≤ 1000 := by
  unfold lowerXa2FilterIr
  simp only
  have hw := clampInt_bounds freqMilli 20 1000 (by omega)
  have hd := clampInt_bounds (Int.ofNat ((clampInt oneOverQMilli 125 1500).toNat / 2)) 62 990 (by omega)
  have hh := clampInt_bounds (1000 - Int.ofNat ((clampInt freqMilli 20 1000).toNat * 900 / 1000)) 20 1000 (by omega)
  repeat (first | split | (dsimp only; omega))

theorem lowerXa2FilterIr_notch_active (freqMilli oneOverQMilli : Int) :
    (lowerXa2FilterIr 3 freqMilli oneOverQMilli).filterType = 4 := by
  unfold lowerXa2FilterIr; rfl

theorem lowerXa2FilterIr_onepole_distinct (freqMilli oneOverQMilli : Int) :
    (lowerXa2FilterIr 4 freqMilli oneOverQMilli).filterType = 5 ∧
    (lowerXa2FilterIr 5 freqMilli oneOverQMilli).filterType = 6 := by
  unfold lowerXa2FilterIr; exact ⟨rfl, rfl⟩

/-- XAudio2 `FXEQ` 4-band lowering -> canonical `EqualizerIrFlat`, preserving all 4 bands
    including low/high shelf corner shaping from `bw0` / `bw3`. -/
def lowerXa2FxEqIr
    (freq0Hz gain0Milli bw0Milli
     freq1Hz gain1Milli bw1Milli
     freq2Hz gain2Milli bw2Milli
     freq3Hz gain3Milli bw3Milli : Int) : EqualizerIrFlat :=
  let bw0C : Nat := (clampInt bw0Milli 100 2000).toNat
  let bw3C : Nat := (clampInt bw3Milli 100 2000).toNat
  let lowCut : Int := clampInt (freq0Hz + (Int.ofNat bw0C - 1000) / 20) 50 800
  let highCut : Int := clampInt (freq3Hz + (1000 - Int.ofNat bw3C) / 2) 4000 16000
  sanitizeEqualizerIr
    gain0Milli lowCut
    gain1Milli freq1Hz bw1Milli
    gain2Milli freq2Hz bw2Milli
    gain3Milli highCut

theorem lowerXa2FxEqIr_bounds
    (freq0Hz gain0Milli bw0Milli
     freq1Hz gain1Milli bw1Milli
     freq2Hz gain2Milli bw2Milli
     freq3Hz gain3Milli bw3Milli : Int) :
    EqualizerIrBounds
      (lowerXa2FxEqIr freq0Hz gain0Milli bw0Milli
        freq1Hz gain1Milli bw1Milli
        freq2Hz gain2Milli bw2Milli
        freq3Hz gain3Milli bw3Milli) := by
  unfold lowerXa2FxEqIr
  exact sanitizeEqualizerIr_bounds _ _ _ _ _ _ _ _ _ _

/-- XAudio2 `FXREVERB` simple 2-parameter lowering -> canonical `Xa2ReverbIrFlat`. -/
def lowerXa2FxReverbIr (diffusionMilli roomSizeMilli : Int) : Xa2ReverbIrFlat :=
  let diffC : Nat := (clampInt diffusionMilli 0 1000).toNat
  let roomC : Nat := (clampInt roomSizeMilli 1 1000).toNat
  let diffN : Int := Int.ofNat ((diffC * 15 + 500) / 1000)
  let densPctMilli : Int := Int.ofNat (roomC * 100)
  let decayMs : Int := Int.ofNat (300 + (roomC * 2700) / 1000)
  let wetDryMilli : Int := Int.ofNat (40000 + diffC * 40)
  lowerXa2ReverbIr wetDryMilli densPctMilli diffN 8 0 0 0 0 5 5 decayMs 5000 false

theorem lowerXa2FxReverbIr_bounds (diffusionMilli roomSizeMilli : Int) :
    let x := lowerXa2FxReverbIr diffusionMilli roomSizeMilli
    ReverbIrBounds x.reverb ∧ x.wetGainMilli ≤ 1000 ∧ 20 ≤ x.hfRefHz ∧ x.hfRefHz ≤ 20000 := by
  unfold lowerXa2FxReverbIr
  exact lowerXa2ReverbIr_bounds _ _ _ _ _ _ _ _ _ _ _ _ false

/-- Canonical `ReverbConvertI3DL2ToNative` output (`XAUDIO2FX_REVERB_PARAMETERS` integer fields). -/
structure Xa2ReverbNativeParamsFlat where
  wetDryMixMilli : Nat
  reflectionsDelayMs : Nat
  reverbDelayMs : Nat
  rearDelayMs : Nat
  sideDelayMs : Nat
  earlyDiffusion : Nat
  lateDiffusion : Nat
  lowEqGain : Nat
  lowEqCutoff : Nat
  highEqGain : Nat
  highEqCutoff : Nat
  roomFilterFreqHz : Nat
  roomFilterMainCentiDb : Int
  roomFilterHfCentiDb : Int
  reflectionsGainCentiDb : Int
  reverbGainCentiDb : Int
  decayTimeMs : Nat
  densityPctMilli : Nat
  roomSizeFeetMilli : Nat
  disableLateField : Bool
  deriving Repr, DecidableEq

/-- Formally proved `ReverbConvertI3DL2ToNative` (supports XAudio2 2.7 2-arg and 2.9 3-arg
    `sevenDotOneReverb`). Maps `XAUDIO2FX_REVERB_I3DL2_PARAMETERS` into strictly bounded
    `XAUDIO2FX_REVERB_PARAMETERS` ranges. -/
def convertI3dl2ToXa2Reverb
    (wetDryMixMilli roomMb roomHfMb decayTimeMs decayHfRatioMilli
     reflectionsMb reflectionsDelayUs reverbMb reverbDelayUs
     diffusionPctMilli densityPctMilli hfRefHz : Int)
    (sevenDotOneReverb : Bool) : Xa2ReverbNativeParamsFlat :=
  let wetM : Nat := (clampInt wetDryMixMilli 0 100000).toNat
  let reflDelayMs : Nat := (clampInt (reflectionsDelayUs / 1000) 0 300).toNat
  let revDelayMs : Nat := (clampInt (reverbDelayUs / 1000) 0 85).toNat
  let diffPct : Nat := (clampInt diffusionPctMilli 0 100000).toNat
  let diffStep : Nat := min ((diffPct * 15 + 50000) / 100000) 15
  let decayMs : Nat := (clampInt decayTimeMs 100 20000).toNat
  let hfRatio : Nat := (clampInt decayHfRatioMilli 100 2000).toNat
  let hiEqG : Nat := min ((hfRatio * 8) / 1000) 8
  let hiEqCut : Nat :=
    if hfRefHz < 1500 then 0 else if hfRefHz < 3000 then 3
    else if hfRefHz < 5000 then 6 else if hfRefHz < 8000 then 9 else 12
  let mainCenti : Int := clampInt roomMb (-10000) 0
  let hfCenti : Int := clampInt roomHfMb (-10000) 0
  let reflCenti : Int := clampInt reflectionsMb (-10000) 2000
  let revCenti : Int := clampInt reverbMb (-10000) 2000
  let densM : Nat := (clampInt densityPctMilli 0 100000).toNat
  let rfHz : Nat := (clampInt hfRefHz 20 20000).toNat
  let sideD : Nat := if sevenDotOneReverb then 5 else 0
  { wetDryMixMilli := wetM
    reflectionsDelayMs := reflDelayMs
    reverbDelayMs := revDelayMs
    rearDelayMs := 5
    sideDelayMs := sideD
    earlyDiffusion := diffStep
    lateDiffusion := diffStep
    lowEqGain := 8
    lowEqCutoff := 4
    highEqGain := hiEqG
    highEqCutoff := hiEqCut
    roomFilterFreqHz := rfHz
    roomFilterMainCentiDb := mainCenti
    roomFilterHfCentiDb := hfCenti
    reflectionsGainCentiDb := reflCenti
    reverbGainCentiDb := revCenti
    decayTimeMs := decayMs
    densityPctMilli := densM
    roomSizeFeetMilli := 100000
    disableLateField := false }

theorem convertI3dl2ToXa2Reverb_bounds
    (wetDryMixMilli roomMb roomHfMb decayTimeMs decayHfRatioMilli
     reflectionsMb reflectionsDelayUs reverbMb reverbDelayUs
     diffusionPctMilli densityPctMilli hfRefHz : Int)
    (sevenDotOneReverb : Bool) :
    let n := convertI3dl2ToXa2Reverb wetDryMixMilli roomMb roomHfMb decayTimeMs decayHfRatioMilli
               reflectionsMb reflectionsDelayUs reverbMb reverbDelayUs
               diffusionPctMilli densityPctMilli hfRefHz sevenDotOneReverb
    n.wetDryMixMilli ≤ 100000 ∧
    n.reflectionsDelayMs ≤ 300 ∧
    n.reverbDelayMs ≤ 85 ∧
    n.sideDelayMs ≤ 5 ∧
    n.earlyDiffusion ≤ 15 ∧
    n.lateDiffusion ≤ 15 ∧
    n.highEqGain ≤ 8 ∧
    n.highEqCutoff ≤ 14 ∧
    20 ≤ n.roomFilterFreqHz ∧ n.roomFilterFreqHz ≤ 20000 ∧
    (-10000 : Int) ≤ n.roomFilterMainCentiDb ∧ n.roomFilterMainCentiDb ≤ 0 ∧
    100 ≤ n.decayTimeMs ∧ n.decayTimeMs ≤ 20000 ∧
    n.densityPctMilli ≤ 100000 := by
  unfold convertI3dl2ToXa2Reverb
  simp only
  have hW := clampInt_bounds wetDryMixMilli 0 100000 (by omega)
  have hRd := clampInt_bounds (reflectionsDelayUs / 1000) 0 300 (by omega)
  have hVd := clampInt_bounds (reverbDelayUs / 1000) 0 85 (by omega)
  have hDc := clampInt_bounds decayTimeMs 100 20000 (by omega)
  have hMain := clampInt_bounds roomMb (-10000) 0 (by omega)
  have hDen := clampInt_bounds densityPctMilli 0 100000 (by omega)
  have hRf := clampInt_bounds hfRefHz 20 20000 (by omega)
  have hSide : (if sevenDotOneReverb = true then 5 else 0) ≤ 5 := by cases sevenDotOneReverb <;> decide
  have hHiCut : (if hfRefHz < 1500 then 0 else if hfRefHz < 3000 then 3
                 else if hfRefHz < 5000 then 6 else if hfRefHz < 8000 then 9 else 12) ≤ 14 := by
    repeat (first | split | omega)
  exact ⟨by omega, by omega, by omega, hSide, Nat.min_le_right _ _, Nat.min_le_right _ _,
         Nat.min_le_right _ _, hHiCut, by omega, by omega, hMain.1, hMain.2,
         by omega, by omega, by omega⟩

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

private theorem clampInt_eq_lo_of_le (x lo hi : Int) (hLH : lo ≤ hi) (hLo : x ≤ lo) :
    clampInt x lo hi = lo := by
  unfold clampInt
  by_cases h1 : x < lo
  · simp [h1]
  · have hEq : x = lo := by omega
    subst hEq
    have h2 : ¬ (x > hi) := by omega
    simp [h1, h2]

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

-- =============================================================================
-- DirectSound DMO (9 Standard Effects) Validation, I3DL2 Preset Table & Lowering
-- =============================================================================

/-- Canonical 30-entry `DSFX_I3DL2_ENVIRONMENT_PRESET_*` table (`0=DEFAULT, 1=GENERIC,
    2=PADDEDCELL, ..., 23=UNDERWATER, 24=SMALLROOM, 25=MEDIUMROOM, 26=LARGEROOM,
    27=MEDIUMHALL, 28=LARGEHALL, 29=PLATE`), eliminating the off-by-one shift against EAX 2.0. -/
def lookupI3dl2EnvPreset (preset : Nat) : EaxEnvPresetFlat :=
  match preset with
  | 0  => lookupEaxEnvPreset 0   -- DSFX_I3DL2_ENVIRONMENT_PRESET_DEFAULT
  | 1  => lookupEaxEnvPreset 0   -- DSFX_I3DL2_ENVIRONMENT_PRESET_GENERIC
  | 2  => lookupEaxEnvPreset 1   -- PADDEDCELL
  | 3  => lookupEaxEnvPreset 2   -- ROOM
  | 4  => lookupEaxEnvPreset 3   -- BATHROOM
  | 5  => lookupEaxEnvPreset 4   -- LIVINGROOM
  | 6  => lookupEaxEnvPreset 5   -- STONEROOM
  | 7  => lookupEaxEnvPreset 6   -- AUDITORIUM
  | 8  => lookupEaxEnvPreset 7   -- CONCERTHALL
  | 9  => lookupEaxEnvPreset 8   -- CAVE
  | 10 => lookupEaxEnvPreset 9   -- ARENA
  | 11 => lookupEaxEnvPreset 10  -- HANGAR
  | 12 => lookupEaxEnvPreset 11  -- CARPETEDHALLWAY
  | 13 => lookupEaxEnvPreset 12  -- HALLWAY
  | 14 => lookupEaxEnvPreset 13  -- STONECORRIDOR
  | 15 => lookupEaxEnvPreset 14  -- ALLEY
  | 16 => lookupEaxEnvPreset 15  -- FOREST
  | 17 => lookupEaxEnvPreset 16  -- CITY
  | 18 => lookupEaxEnvPreset 17  -- MOUNTAINS
  | 19 => lookupEaxEnvPreset 18  -- QUARRY
  | 20 => lookupEaxEnvPreset 19  -- PLAIN
  | 21 => lookupEaxEnvPreset 20  -- PARKINGLOT
  | 22 => lookupEaxEnvPreset 21  -- SEWERPIPE
  | 23 => lookupEaxEnvPreset 22  -- UNDERWATER
  | 24 => ⟨-1000, -600,  2200, 1000, 1100, 830,  -400,  5000,   500, 10000, -5, 1000⟩ -- SMALLROOM
  | 25 => ⟨-1000, -600,  4000, 1000, 1300, 830, -1000, 10000,  -200, 20000, -5, 1000⟩ -- MEDIUMROOM
  | 26 => ⟨-1000, -600,  7500, 1000, 1500, 830, -1600, 20000, -1000, 40000, -5, 1000⟩ -- LARGEROOM
  | 27 => ⟨-1000, -600, 10000, 1000, 1800, 700, -1300, 15000,  -800, 30000, -5, 1000⟩ -- MEDIUMHALL
  | 28 => ⟨-1000, -600, 18000, 1000, 1800, 700, -2000, 30000, -1400, 60000, -5, 1000⟩ -- LARGEHALL
  | 29 => ⟨-1000, -200,  6000, 1000, 1300, 900,     0,  2000,     0, 10000, -5,  750⟩ -- PLATE
  | _  => lookupEaxEnvPreset 0

theorem lookupI3dl2EnvPreset_bounds (preset : Nat) :
    EaxEnvPresetBounds (lookupI3dl2EnvPreset preset) := by
  match preset with
  | 0 | 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 | 9 | 10 | 11 | 12 | 13 | 14 | 15
  | 16 | 17 | 18 | 19 | 20 | 21 | 22 | 23 =>
    exact lookupEaxEnvPreset_bounds _
  | 24 | 25 | 26 | 27 | 28 | 29 =>
    unfold EaxEnvPresetBounds lookupI3dl2EnvPreset; decide
  | n + 30 =>
    exact lookupEaxEnvPreset_bounds 0

theorem lookupI3dl2EnvPreset_default_and_underwater :
    lookupI3dl2EnvPreset 0 = lookupI3dl2EnvPreset 1 ∧
    (lookupI3dl2EnvPreset 23).roomHfMb = -4000 ∧
    (lookupI3dl2EnvPreset 27).decayTimeMs = 1800 ∧
    (lookupI3dl2EnvPreset 28).reverbDelayUs = 60000 := by
  decide

/-- Validates `DSFXGargle` (`rateHz ∈ [1, 1000]`, `waveShape ∈ {0, 1}`). -/
def validateDsfxGargleParams (rateHz waveShape : Nat) : Bool :=
  if 1 ≤ rateHz ∧ rateHz ≤ 1000 ∧ waveShape ≤ 1 then true else false

/-- Validates `DSFXChorus` (`wetDry/depth ∈ [0,100]%`, `fb ∈ [-99,99]%`, `freq ∈ [0,10] Hz`,
    `waveform ∈ {0,1}`, `delay ∈ [0,20] ms`, `phase ∈ {0..4}`). -/
def validateDsfxChorusParams
    (wetDryMilli depthMilli feedbackMilli freqMilliHz : Int)
    (waveform : Nat) (delayUs phase : Int) : Bool :=
  if 0 ≤ wetDryMilli ∧ wetDryMilli ≤ 100000 ∧
     0 ≤ depthMilli ∧ depthMilli ≤ 100000 ∧
     -99000 ≤ feedbackMilli ∧ feedbackMilli ≤ 99000 ∧
     0 ≤ freqMilliHz ∧ freqMilliHz ≤ 10000 ∧
     waveform ≤ 1 ∧
     0 ≤ delayUs ∧ delayUs ≤ 20000 ∧
     0 ≤ phase ∧ phase ≤ 4 then true else false

/-- Validates `DSFXFlanger` (same as Chorus except `delay ∈ [0, 4] ms`). -/
def validateDsfxFlangerParams
    (wetDryMilli depthMilli feedbackMilli freqMilliHz : Int)
    (waveform : Nat) (delayUs phase : Int) : Bool :=
  if 0 ≤ wetDryMilli ∧ wetDryMilli ≤ 100000 ∧
     0 ≤ depthMilli ∧ depthMilli ≤ 100000 ∧
     -99000 ≤ feedbackMilli ∧ feedbackMilli ≤ 99000 ∧
     0 ≤ freqMilliHz ∧ freqMilliHz ≤ 10000 ∧
     waveform ≤ 1 ∧
     0 ≤ delayUs ∧ delayUs ≤ 4000 ∧
     0 ≤ phase ∧ phase ≤ 4 then true else false

/-- Validates `DSFXEcho` (`wetDry/fb ∈ [0,100]%`, `L/R delay ∈ [1,2000] ms`, `panDelay ∈ {0,1}`). -/
def validateDsfxEchoParams
    (wetDryMilli feedbackMilli leftDelayUs rightDelayUs panDelay : Int) : Bool :=
  if 0 ≤ wetDryMilli ∧ wetDryMilli ≤ 100000 ∧
     0 ≤ feedbackMilli ∧ feedbackMilli ≤ 100000 ∧
     1000 ≤ leftDelayUs ∧ leftDelayUs ≤ 2000000 ∧
     1000 ≤ rightDelayUs ∧ rightDelayUs ≤ 2000000 ∧
     0 ≤ panDelay ∧ panDelay ≤ 1 then true else false

/-- Validates `DSFXDistortion` (`gain ∈ [-60,0] dB`, `edge ∈ [0,100]%`, freqs `∈ [100,8000] Hz`). -/
def validateDsfxDistortionParams
    (gainCentiDb edgeMilli postEqCenterHz postEqBwHz preLpHz : Int) : Bool :=
  if -6000 ≤ gainCentiDb ∧ gainCentiDb ≤ 0 ∧
     0 ≤ edgeMilli ∧ edgeMilli ≤ 100000 ∧
     100 ≤ postEqCenterHz ∧ postEqCenterHz ≤ 8000 ∧
     100 ≤ postEqBwHz ∧ postEqBwHz ≤ 8000 ∧
     100 ≤ preLpHz ∧ preLpHz ≤ 8000 then true else false

/-- Validates `DSFXCompressor` (`gain ∈ [-60,60] dB`, `attack ∈ [0.01,500] ms`,
    `release ∈ [50,3000] ms`, `thresh ∈ [-60,0] dB`, `ratio ∈ [1,100]`, `predelay ∈ [0,4] ms`). -/
def validateDsfxCompressorParams
    (gainCentiDb attackUs releaseUs threshCentiDb ratioCenti predelayUs : Int) : Bool :=
  if -6000 ≤ gainCentiDb ∧ gainCentiDb ≤ 6000 ∧
     10 ≤ attackUs ∧ attackUs ≤ 500000 ∧
     50000 ≤ releaseUs ∧ releaseUs ≤ 3000000 ∧
     -6000 ≤ threshCentiDb ∧ threshCentiDb ≤ 0 ∧
     100 ≤ ratioCenti ∧ ratioCenti ≤ 10000 ∧
     0 ≤ predelayUs ∧ predelayUs ≤ 4000 then true else false

/-- Validates `DSFXParamEq` (`center ∈ [80,16000] Hz`, `bw ∈ [1,36]` semitones, `gain ∈ [-15,15] dB`). -/
def validateDsfxParamEqParams
    (centerHz bwCentiSemitones gainCentiDb : Int) : Bool :=
  if 80 ≤ centerHz ∧ centerHz ≤ 16000 ∧
     100 ≤ bwCentiSemitones ∧ bwCentiSemitones ≤ 3600 ∧
     -1500 ≤ gainCentiDb ∧ gainCentiDb ≤ 1500 then true else false

/-- Validates `DSFXWavesReverb` (`inGain/mix ∈ [-96,0] dB`, `time ∈ [0.001,3000] ms`, `hfRt ∈ [0.001,0.999]`). -/
def validateDsfxWavesReverbParams
    (inGainCentiDb mixCentiDb timeUs hfRtMilli : Int) : Bool :=
  if -9600 ≤ inGainCentiDb ∧ inGainCentiDb ≤ 0 ∧
     -9600 ≤ mixCentiDb ∧ mixCentiDb ≤ 0 ∧
     1 ≤ timeUs ∧ timeUs ≤ 3000000 ∧
     1 ≤ hfRtMilli ∧ hfRtMilli ≤ 999 then true else false

/-- Validates `DSFXI3DL2Reverb` (all 12 SDK field bounds). -/
def validateDsfxI3dl2ReverbParams
    (lRoom lRoomHf roomRolloffMilli decayTimeMs decayHfRatioMilli
     lReflections reflDelayUs lReverb revDelayUs
     diffusionMilli densityMilli hfRefHz : Int) : Bool :=
  if -10000 ≤ lRoom ∧ lRoom ≤ 0 ∧
     -10000 ≤ lRoomHf ∧ lRoomHf ≤ 0 ∧
     0 ≤ roomRolloffMilli ∧ roomRolloffMilli ≤ 10000 ∧
     100 ≤ decayTimeMs ∧ decayTimeMs ≤ 20000 ∧
     100 ≤ decayHfRatioMilli ∧ decayHfRatioMilli ≤ 2000 ∧
     -10000 ≤ lReflections ∧ lReflections ≤ 1000 ∧
     0 ≤ reflDelayUs ∧ reflDelayUs ≤ 300000 ∧
     -10000 ≤ lReverb ∧ lReverb ≤ 2000 ∧
     0 ≤ revDelayUs ∧ revDelayUs ≤ 100000 ∧
     0 ≤ diffusionMilli ∧ diffusionMilli ≤ 100000 ∧
     0 ≤ densityMilli ∧ densityMilli ≤ 100000 ∧
     20 ≤ hfRefHz ∧ hfRefHz ≤ 20000 then true else false

theorem validateDsfx_all_nine_defaults_valid :
    validateDsfxGargleParams 20 0 = true ∧
    validateDsfxChorusParams 50000 10000 25000 1100 1 16000 3 = true ∧
    validateDsfxFlangerParams 50000 100000 (-50000) 250 1 2000 2 = true ∧
    validateDsfxEchoParams 50000 50000 500000 500000 0 = true ∧
    validateDsfxDistortionParams (-1800) 15000 2400 2400 8000 = true ∧
    validateDsfxCompressorParams 0 10000 200000 (-2000) 300 4000 = true ∧
    validateDsfxParamEqParams 8000 1200 0 = true ∧
    validateDsfxWavesReverbParams 0 0 1000000 1 = true ∧
    validateDsfxI3dl2ReverbParams (-1000) (-100) 0 1490 830 (-2602) 7000 200 11000 100000 100000 5000 = true := by
  decide

/-- Canonical `DSFXWavesReverb` lowering -> `ReverbIrFlat` without `mixGain^2` double-scaling
    and without crushing `gainHf` at default `hfRtRatio = 0.001`. -/
def lowerDsfxWavesReverbIr (inGainCentiDb mixCentiDb timeMs hfRtMilli : Int) : ReverbIrFlat :=
  let inGainM : Int := Int.ofNat (mbToGainMilli (clampInt inGainCentiDb (-9600) 0) 1000)
  let mixGainM : Int := Int.ofNat (mbToGainMilli (clampInt mixCentiDb (-9600) 0) 1000)
  let hfC : Int := clampInt hfRtMilli 1 999
  let gainHfM : Int := clampInt (500 + hfC / 2) 500 1000
  sanitizeReverbIr
    1000 1000 inGainM gainHfM 1000
    (clampInt timeMs 100 3000) (clampInt hfC 100 999)
    50 7000 mixGainM 11000 994 0 1

theorem lowerDsfxWavesReverbIr_bounds (inG mixG tMs hf : Int) :
    ReverbIrBounds (lowerDsfxWavesReverbIr inG mixG tMs hf) := by
  unfold lowerDsfxWavesReverbIr
  exact sanitizeReverbIr_bounds _ _ _ _ _ _ _ _ _ _ _ _ _ _

/-- Canonical `DSFXParamEq` lowering -> `EqualizerIrFlat` with exact integer semitones-to-octaves
    conversion (`bwCentiSemitones * 10 / 12` milli-octaves). -/
def lowerDsfxParamEqIr (centerHz bwCentiSemitones gainCentiDb : Int) : EqualizerIrFlat :=
  let bwC : Nat := (clampInt bwCentiSemitones 100 3600).toNat
  let octMilli : Int := Int.ofNat ((bwC * 10) / 12)
  let gMilli : Int := Int.ofNat (mbToGainMilli (clampInt gainCentiDb (-1500) 1500) 7943)
  sanitizeEqualizerIr 1000 100 gMilli centerHz octMilli 1000 3000 1000 1000 12000

theorem lowerDsfxParamEqIr_bounds (cHz bwC gC : Int) :
    EqualizerIrBounds (lowerDsfxParamEqIr cHz bwC gC) := by
  unfold lowerDsfxParamEqIr
  exact sanitizeEqualizerIr_bounds _ _ _ _ _ _ _ _ _ _

theorem lowerDsfxParamEqIr_one_octave :
    (lowerDsfxParamEqIr 1000 1200 0).mid1WidthMilli = 1000 := by
  unfold lowerDsfxParamEqIr sanitizeEqualizerIr
  have h1 : clampInt 1200 100 3600 = 1200 := by decide
  simp only [h1]
  decide

/-- Maps DirectSound Chorus/Flanger `lWaveform` (`0=TRIANGLE, 1=SIN`) to EFX `triangleWave` (`1=triangle, 0=sin`). -/
def dsfxWaveformToEfx (waveform : Int) : Nat :=
  if waveform == 0 then 1 else 0

theorem dsfxWaveformToEfx_bounds (w : Int) : dsfxWaveformToEfx w ≤ 1 := by
  unfold dsfxWaveformToEfx
  split <;> omega

/-- Validates `IDirectSoundFXI3DL2Reverb` preset index (`0..29`) and quality level (`0..3`). -/
def validateI3dl2PresetAndQuality (preset : Nat) (quality : Int) : Bool :=
  if preset ≤ 29 ∧ 0 ≤ quality ∧ quality ≤ 3 then true else false

theorem validateI3dl2PresetAndQuality_bounds :
    validateI3dl2PresetAndQuality 29 3 = true ∧
    validateI3dl2PresetAndQuality 30 2 = false ∧
    validateI3dl2PresetAndQuality 0 4 = false := by
  decide

/-- Per-voice auxiliary send slot allocation & inline LPF flag calculation. -/
structure VoiceAuxSendPlanFlat where
  emit : Bool
  nextSendIdx : Nat
  inlineFlagBit : Nat
  deriving DecidableEq, Repr

def planVoiceAuxSendSlot
    (sendIdx maxSends sendGainMilli hfGainMilli : Nat) : VoiceAuxSendPlanFlat :=
  if sendIdx < 4 ∧ sendIdx < maxSends ∧ sendGainMilli > 0 then
    let fl := if sendGainMilli < 1000 ∨ hfGainMilli < 1000 then (1 <<< (1 + sendIdx)) else 0
    { emit := true, nextSendIdx := sendIdx + 1, inlineFlagBit := fl }
  else
    { emit := false, nextSendIdx := sendIdx, inlineFlagBit := 0 }

theorem planVoiceAuxSendSlot_bounded (s m g hf : Nat)
    (he : (planVoiceAuxSendSlot s m g hf).emit = true) :
    s < 4 ∧ (planVoiceAuxSendSlot s m g hf).nextSendIdx = s + 1 := by
  unfold planVoiceAuxSendSlot at he ⊢
  split at he
  · rename_i h; simp [h]
  · simp at he

/-- Canonical `IKsPropertySet::QuerySupport` capability matrix across all 10 DirectSound/EAX property sets:
    `propSetKind`: `0=VoiceManager, 1=Eax10Listener, 2=Eax10Buffer, 3=Eax20Listener, 4=Eax20Buffer,
                    5=Eax30Listener, 6=Eax30Buffer, 7=Eax45Context, 8=Eax45Slot, 9=Eax45Source`.
    Returns `0=UNSUPPORTED`, `1=KSPROPERTY_SUPPORT_GET`, `3=GET|SET`. -/
def queryEaxPropSupport (propSetKind propId : Nat) : Nat :=
  match propSetKind with
  | 0 => if propId ≤ 1 then 3 else if propId == 2 then 1 else 0
  | 1 => if propId ≤ 4 then 3 else 0
  | 2 => if propId ≤ 1 then 3 else 0
  | 3 => if propId ≤ 15 then 3 else 0
  | 4 => if propId ≤ 14 then 3 else 0
  | 5 => if propId ≤ 25 then 3 else 0
  | 6 => if propId ≤ 22 then 3 else 0
  | 7 => if propId == 6 then 1 else if propId ≤ 9 then 3 else 0
  | 8 => if propId ≥ 0x10000 then (if (propId &&& 0xFFFF) ≤ 7 then 3 else 0)
         else (if propId ≤ 27 then 3 else 0)
  | 9 => if propId ≤ 30 then 3 else 0
  | _ => 0

theorem queryEaxPropSupport_readonly_props :
    queryEaxPropSupport 0 2 = 1 ∧
    queryEaxPropSupport 7 6 = 1 ∧
    queryEaxPropSupport 9 31 = 0 ∧
    queryEaxPropSupport 8 0x10007 = 3 := by
  decide

/-- Canonical minimum wire payload bytes for DirectSound/EAX `IKsPropertySet::Set/Get`.
    `propSetKind`: `0=VoiceManager, 1=Eax10Listener, 2=Eax10Buffer, 3=Eax20Listener, 4=Eax20Buffer,
                    5=Eax30Listener, 6=Eax30Buffer, 7=Eax45Context, 8=Eax45Slot, 9=Eax45Source`.
    Returns `0` for commit-only (`propId == 0` in EAX 2.0+) or unsupported IDs. -/
def eaxPropMinPayloadBytes (propSetKind propId : Nat) : Nat :=
  match propSetKind with
  | 0 => if propId ≤ 2 then 4 else 0
  | 1 => if propId == 0 then 16 else if propId ≤ 4 then 4 else 0
  | 2 => if propId ≤ 1 then 4 else 0
  | 3 => if propId == 0 then 0 else if propId == 1 then 56 else if propId ≤ 15 then 4 else 0
  | 4 => if propId == 0 then 0 else if propId == 1 then 52 else if propId ≤ 14 then 4 else 0
  | 5 =>
    if propId == 0 then 0
    else if propId == 1 then 112
    else if propId == 13 || propId == 16 then 12
    else if propId ≤ 25 then 4
    else 0
  | 6 =>
    if propId == 0 then 0
    else if propId == 1 then 72
    else if propId == 2 || propId == 4 then 8
    else if propId == 3 then 16
    else if propId ≤ 22 then 4
    else 0
  | 7 =>
    if propId == 0 then 0
    else if propId == 1 then 28
    else if propId == 2 then 16
    else if propId == 8 then 8
    else if propId ≤ 9 then 4
    else 0
  | 8 =>
    if propId ≥ 0x10000 then
      let sub := propId &&& 0xFFFF
      if sub == 0 then 0
      else if sub == 1 then 28
      else if sub == 2 then 16
      else if sub ≤ 7 then 4
      else 0
    else if propId == 0 then 0
    else if propId == 1 then 4
    else if propId ≤ 25 then 4
    else 0
  | 9 =>
    if propId == 0 then 0
    else if propId == 1 then 4
    else if propId == 2 || propId == 4 || propId == 29 then 8
    else if propId == 3 || propId == 27 then 16
    else if propId == 23 || propId == 26 then 24
    else if propId == 24 then 48
    else if propId == 25 then 32
    else if propId == 30 then 20
    else if propId ≤ 28 then 4
    else 0
  | _ => 0

def validateEaxPropPayloadSize (propSetKind propId cbPropData : Nat) : Bool :=
  let need := eaxPropMinPayloadBytes propSetKind propId
  if need > 0 && cbPropData ≥ need then true else false

theorem eaxPropMinPayloadBytes_commit_zero :
    eaxPropMinPayloadBytes 3 0 = 0 ∧
    eaxPropMinPayloadBytes 5 1 = 112 ∧
    eaxPropMinPayloadBytes 5 13 = 12 ∧
    eaxPropMinPayloadBytes 6 1 = 72 ∧
    eaxPropMinPayloadBytes 9 24 = 48 := by
  decide

theorem validateEaxPropPayloadSize_rejects_short :
    validateEaxPropPayloadSize 5 13 8 = false ∧
    validateEaxPropPayloadSize 5 13 12 = true ∧
    validateEaxPropPayloadSize 7 1 27 = false ∧
    validateEaxPropPayloadSize 7 1 28 = true := by
  decide

end DxcaCore.EaxLowering
