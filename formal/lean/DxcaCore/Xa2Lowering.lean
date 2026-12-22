import DxcaCore.EfxSchema
import DxcaCore.EaxLowering

/-!
# Formal XAudio2 / XAPOFX Semantic Lowering (`DxcaCore.Xa2Lowering`)

SSOT for lowering XAudio2 `XAUDIO2FX_REVERB_PARAMETERS` (2.7 & 2.9 with
`disableLateField` / `wetDryMix`), `FXECHO`, `FXMASTERINGLIMITER`, voice filters,
`FXEQ`, `FXReverb`, and `XAudio2FXReverbConvertI3DL2ToNative` onto `DxcaCore.EfxSchema`.
-/

namespace DxcaCore.Xa2Lowering

open DxcaCore.EfxSchema DxcaCore.EaxLowering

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

end DxcaCore.Xa2Lowering
