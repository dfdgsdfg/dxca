import DxcaCore.EfxSchema
import DxcaCore.EaxLowering

/-!
# Formal DirectSound DSFX / DMO Effect Validation & Lowering (`DxcaCore.DsoundFxLowering`)

SSOT for DirectSound SetFX DMO lowering (`dsfxChorusPhaseDeg`, `lowerDsfxEchoIr`,
`lowerDsfxGargleIr`, `lowerDsfxWavesReverbIr`, `lowerDsfxParamEqIr`), the 30-entry
`DSFX_I3DL2_ENVIRONMENT_PRESET_*` table, validation for all 9 standard DSFX effects,
auxiliary send slot planning, and EAX property support/payload checks.
-/

namespace DxcaCore.DsoundFxLowering

open DxcaCore.EfxSchema DxcaCore.EaxLowering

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

end DxcaCore.DsoundFxLowering
