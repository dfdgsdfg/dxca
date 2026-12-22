import DxcaCore.EfxSchema
import DxcaCore.Generated.AbiConstants

/-!
# X3DAudio 1.0 - 1.7 Spatial DSP Semantics SSOT (`DxcaCore.X3dAudio`)

Formal curves (default volume, LFE, LPF direct/reverb, reverb send), curve segment
interpolation, cone/LPF combination, Doppler, relative delay ITD, speaker role
assignment, inner radius spread, dedicated LFE azimuth, channel radius weighting,
slot gains, and init/calculate argument validation.
-/

namespace DxcaCore.X3dAudio

open DxcaCore.EfxSchema
open DxcaCore.Generated.AbiConstants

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
    let vL : Int := clampInt vListenerMmPerSec (-1000000000) 1000000000
    let vE : Int := clampInt vEmitterMmPerSec (-1000000000) 1000000000
    let cScaled : Int := c * 1000
    let minTerm : Int := c * 10
    let num : Int := max minTerm (cScaled + vL * ds)
    let den : Int := max minTerm (cScaled + vE * ds)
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
    let b0 := if (speakerMask &&& SPEAKER_FRONT_LEFT) != 0 then 1 else 0
    if (b0 == 1) && (slotIdx == 0) then 0
    else
      let b1 := b0 + (if (speakerMask &&& SPEAKER_FRONT_RIGHT) != 0 then 1 else 0)
      if ((speakerMask &&& SPEAKER_FRONT_RIGHT) != 0) && (b0 == slotIdx) then 1
      else
        let b2 := b1 + (if (speakerMask &&& SPEAKER_FRONT_CENTER) != 0 then 1 else 0)
        if ((speakerMask &&& SPEAKER_FRONT_CENTER) != 0) && (b1 == slotIdx) then 2
        else
          let b3 := b2 + (if (speakerMask &&& SPEAKER_LOW_FREQUENCY) != 0 then 1 else 0)
          if ((speakerMask &&& SPEAKER_LOW_FREQUENCY) != 0) && (b2 == slotIdx) then 3
          else
            let b4 := b3 + (if (speakerMask &&& SPEAKER_BACK_LEFT) != 0 then 1 else 0)
            if ((speakerMask &&& SPEAKER_BACK_LEFT) != 0) && (b3 == slotIdx) then 4
            else
              let b5 := b4 + (if (speakerMask &&& SPEAKER_BACK_RIGHT) != 0 then 1 else 0)
              if ((speakerMask &&& SPEAKER_BACK_RIGHT) != 0) && (b4 == slotIdx) then 5
              else
                let b6 := b5 + (if (speakerMask &&& SPEAKER_FRONT_LEFT_OF_CENTER) != 0 then 1 else 0)
                if ((speakerMask &&& SPEAKER_FRONT_LEFT_OF_CENTER) != 0) && (b5 == slotIdx) then 0
                else
                  let b7 := b6 + (if (speakerMask &&& SPEAKER_FRONT_RIGHT_OF_CENTER) != 0 then 1 else 0)
                  if ((speakerMask &&& SPEAKER_FRONT_RIGHT_OF_CENTER) != 0) && (b6 == slotIdx) then 1
                  else
                    let b8 := b7 + (if (speakerMask &&& SPEAKER_BACK_CENTER) != 0 then 1 else 0)
                    if ((speakerMask &&& SPEAKER_BACK_CENTER) != 0) && (b7 == slotIdx) then 6
                    else
                      let b9 := b8 + (if (speakerMask &&& SPEAKER_SIDE_LEFT) != 0 then 1 else 0)
                      if ((speakerMask &&& SPEAKER_SIDE_LEFT) != 0) && (b8 == slotIdx) then 7
                      else
                        if ((speakerMask &&& SPEAKER_SIDE_RIGHT) != 0) && (b9 == slotIdx) then 8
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
    if (flags &&& X3DAUDIO_CALCULATE_ZEROCENTER) == 0 then
      min (((dg * posF) / 1000 * centerPan) / 2000) 2000
    else
      0
  else if role == 3 then
    if ((flags &&& X3DAUDIO_CALCULATE_REDIRECT_TO_LFE) != 0) || hasExplicitLfeCurve then lfe else 0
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

end DxcaCore.X3dAudio
