/-!
# Formal EFX Effect IR Schema & DSP Stability Bounds (`DxcaCore.EfxSchema`)

Defines the canonical producer<->consumer IR contract for `DxcaCmdEfxEffectPayload`
shared across all frontends (`openal32.dll`, `dsound.dll`, `xaudio2_*.dll`) and
the hard-RT `MixerRt` consumer (`FdnReverbState`, `AuxEffectState`).

All quantities are encoded in exact fixed-point integer units (milli-units,
microseconds, centi-dB, Hz) so stability, boundedness, zero-gain silence, and
table-index safety are kernel-proved in Lean 4 and extracted directly to C++23
`constexpr` via `dxca_cpp_fn%`.
-/

namespace DxcaCore.EfxSchema

/-- Clamps a natural number into `[lo, hi]`. -/
def clampNat (v lo hi : Nat) : Nat :=
  if v < lo then lo else if v > hi then hi else v

/-- Clamps a signed integer into `[lo, hi]`. -/
def clampInt (v lo hi : Int) : Int :=
  if v < lo then lo else if v > hi then hi else v

theorem clampNat_bounds (v lo hi : Nat) (h : lo ≤ hi) :
    lo ≤ clampNat v lo hi ∧ clampNat v lo hi ≤ hi := by
  unfold clampNat
  by_cases h1 : v < lo
  · simp [h1]; omega
  · by_cases h2 : v > hi <;> simp [h1, h2] <;> omega

theorem clampNat_mono (a b lo hi : Nat) (h : lo ≤ hi) (hab : a ≤ b) :
    clampNat a lo hi ≤ clampNat b lo hi := by
  unfold clampNat
  by_cases ha1 : a < lo <;> by_cases ha2 : a > hi <;>
  by_cases hb1 : b < lo <;> by_cases hb2 : b > hi <;>
  simp [ha1, ha2, hb1, hb2] <;> omega

theorem clampNat_idempotent (v lo hi : Nat) (h : lo ≤ hi) :
    clampNat (clampNat v lo hi) lo hi = clampNat v lo hi := by
  have hb := clampNat_bounds v lo hi h
  unfold clampNat
  by_cases h1 : v < lo
  · simp [h1]; omega
  · by_cases h2 : v > hi <;> simp [h1, h2] <;> omega

theorem clampInt_bounds (v lo hi : Int) (h : lo ≤ hi) :
    lo ≤ clampInt v lo hi ∧ clampInt v lo hi ≤ hi := by
  unfold clampInt
  by_cases h1 : v < lo
  · simp [h1]; omega
  · by_cases h2 : v > hi <;> simp [h1, h2] <;> omega

theorem clampInt_mono (a b lo hi : Int) (h : lo ≤ hi) (hab : a ≤ b) :
    clampInt a lo hi ≤ clampInt b lo hi := by
  unfold clampInt
  by_cases ha1 : a < lo <;> by_cases ha2 : a > hi <;>
  by_cases hb1 : b < lo <;> by_cases hb2 : b > hi <;>
  simp [ha1, ha2, hb1, hb2] <;> omega

theorem clampInt_idempotent (v lo hi : Int) (h : lo ≤ hi) :
    clampInt (clampInt v lo hi) lo hi = clampInt v lo hi := by
  unfold clampInt
  by_cases h1 : v < lo
  · simp [h1]; omega
  · by_cases h2 : v > hi <;> simp [h1, h2] <;> omega

private theorem clampInt_toNat_le (v : Int) (lo hi : Nat) (h : lo ≤ hi) :
    lo ≤ (clampInt v (lo : Int) (hi : Int)).toNat ∧
    (clampInt v (lo : Int) (hi : Int)).toNat ≤ hi := by
  have hb := clampInt_bounds v (lo : Int) (hi : Int) (by omega)
  omega

/-- Flat fixed-point EFX Reverb / EAXReverb IR payload. -/
structure ReverbIrFlat where
  densityMilli : Nat
  diffusionMilli : Nat
  gainMilli : Nat
  gainHfMilli : Nat
  gainLfMilli : Nat
  decayTimeMs : Nat
  decayHfRatioMilli : Nat
  reflGainMilli : Nat
  reflDelayUs : Nat
  lateGainMilli : Nat
  lateDelayUs : Nat
  airAbsMilli : Nat
  roomRolloffMilli : Nat
  decayHfLimit : Nat
  deriving Repr, DecidableEq

/-- Canonical DSP stability predicate for `ReverbIrFlat`. -/
def ReverbIrBounds (r : ReverbIrFlat) : Prop :=
  r.densityMilli ≤ 1000 ∧
  r.diffusionMilli ≤ 1000 ∧
  r.gainMilli ≤ 1000 ∧
  r.gainHfMilli ≤ 1000 ∧
  r.gainLfMilli ≤ 1000 ∧
  100 ≤ r.decayTimeMs ∧ r.decayTimeMs ≤ 20000 ∧
  100 ≤ r.decayHfRatioMilli ∧ r.decayHfRatioMilli ≤ 2000 ∧
  r.reflGainMilli ≤ 3160 ∧
  r.reflDelayUs ≤ 300000 ∧
  r.lateGainMilli ≤ 10000 ∧
  r.lateDelayUs ≤ 100000 ∧
  892 ≤ r.airAbsMilli ∧ r.airAbsMilli ≤ 1000 ∧
  r.roomRolloffMilli ≤ 10000 ∧
  r.decayHfLimit ≤ 1

/-- Sanitizes raw signed fixed-point reverb parameters into DSP-safe bounds. -/
def sanitizeReverbIr
    (densityMilli diffusionMilli gainMilli gainHfMilli gainLfMilli
     decayTimeMs decayHfRatioMilli reflGainMilli reflDelayUs
     lateGainMilli lateDelayUs airAbsMilli roomRolloffMilli : Int)
    (decayHfLimit : Nat) : ReverbIrFlat :=
  { densityMilli := (clampInt densityMilli 0 1000).toNat
    diffusionMilli := (clampInt diffusionMilli 0 1000).toNat
    gainMilli := (clampInt gainMilli 0 1000).toNat
    gainHfMilli := (clampInt gainHfMilli 0 1000).toNat
    gainLfMilli := (clampInt gainLfMilli 0 1000).toNat
    decayTimeMs := (clampInt decayTimeMs 100 20000).toNat
    decayHfRatioMilli := (clampInt decayHfRatioMilli 100 2000).toNat
    reflGainMilli := (clampInt reflGainMilli 0 3160).toNat
    reflDelayUs := (clampInt reflDelayUs 0 300000).toNat
    lateGainMilli := (clampInt lateGainMilli 0 10000).toNat
    lateDelayUs := (clampInt lateDelayUs 0 100000).toNat
    airAbsMilli := (clampInt airAbsMilli 892 1000).toNat
    roomRolloffMilli := (clampInt roomRolloffMilli 0 10000).toNat
    decayHfLimit := if decayHfLimit == 0 then 0 else 1 }

theorem sanitizeReverbIr_bounds
    (densityMilli diffusionMilli gainMilli gainHfMilli gainLfMilli
     decayTimeMs decayHfRatioMilli reflGainMilli reflDelayUs
     lateGainMilli lateDelayUs airAbsMilli roomRolloffMilli : Int)
    (decayHfLimit : Nat) :
    ReverbIrBounds
      (sanitizeReverbIr densityMilli diffusionMilli gainMilli gainHfMilli gainLfMilli
        decayTimeMs decayHfRatioMilli reflGainMilli reflDelayUs
        lateGainMilli lateDelayUs airAbsMilli roomRolloffMilli decayHfLimit) := by
  unfold ReverbIrBounds sanitizeReverbIr
  simp only
  have h1 := clampInt_toNat_le densityMilli 0 1000 (by omega)
  have h2 := clampInt_toNat_le diffusionMilli 0 1000 (by omega)
  have h3 := clampInt_toNat_le gainMilli 0 1000 (by omega)
  have h4 := clampInt_toNat_le gainHfMilli 0 1000 (by omega)
  have h5 := clampInt_toNat_le gainLfMilli 0 1000 (by omega)
  have h6 := clampInt_toNat_le decayTimeMs 100 20000 (by omega)
  have h7 := clampInt_toNat_le decayHfRatioMilli 100 2000 (by omega)
  have h8 := clampInt_toNat_le reflGainMilli 0 3160 (by omega)
  have h9 := clampInt_toNat_le reflDelayUs 0 300000 (by omega)
  have h10 := clampInt_toNat_le lateGainMilli 0 10000 (by omega)
  have h11 := clampInt_toNat_le lateDelayUs 0 100000 (by omega)
  have h12 := clampInt_toNat_le airAbsMilli 892 1000 (by omega)
  have h13 := clampInt_toNat_le roomRolloffMilli 0 10000 (by omega)
  have h14 : (if (decayHfLimit == 0) = true then 0 else 1) ≤ 1 := by split <;> omega
  exact ⟨h1.2, h2.2, h3.2, h4.2, h5.2, h6.1, h6.2, h7.1, h7.2, h8.2, h9.2, h10.2, h11.2, h12.1, h12.2, h13.2, h14⟩

theorem sanitizeReverbIr_zero_gain
    (densityMilli diffusionMilli gainMilli gainHfMilli gainLfMilli
     decayTimeMs decayHfRatioMilli reflGainMilli reflDelayUs
     lateGainMilli lateDelayUs airAbsMilli roomRolloffMilli : Int)
    (decayHfLimit : Nat)
    (hZero : gainMilli ≤ 0) :
    (sanitizeReverbIr densityMilli diffusionMilli gainMilli gainHfMilli gainLfMilli
      decayTimeMs decayHfRatioMilli reflGainMilli reflDelayUs
      lateGainMilli lateDelayUs airAbsMilli roomRolloffMilli decayHfLimit).gainMilli = 0 := by
  unfold sanitizeReverbIr clampInt
  simp only
  by_cases h1 : gainMilli < 0
  · simp [h1]
  · have heq : gainMilli = 0 := by omega
    subst heq
    simp

/-- Effective FDN wet gain in milli-units: `clamp(effectGain, 0..1000) * clamp(slotGain, 0..1000) / 1000`. -/
def computeFdnEffGainMilli (effectGainMilli slotGainMilli : Nat) : Nat :=
  (clampNat effectGainMilli 0 1000 * clampNat slotGainMilli 0 1000) / 1000

theorem fdnEffGain_bounded (effectGainMilli slotGainMilli : Nat) :
    computeFdnEffGainMilli effectGainMilli slotGainMilli ≤ 1000 := by
  unfold computeFdnEffGainMilli
  have h1 := (clampNat_bounds effectGainMilli 0 1000 (by omega)).2
  have h2 := (clampNat_bounds slotGainMilli 0 1000 (by omega)).2
  have hmul : clampNat effectGainMilli 0 1000 * clampNat slotGainMilli 0 1000 ≤ 1000 * 1000 :=
    Nat.mul_le_mul h1 h2
  omega

theorem fdnEffGain_zero_left (slotGainMilli : Nat) :
    computeFdnEffGainMilli 0 slotGainMilli = 0 := by
  unfold computeFdnEffGainMilli clampNat
  simp

theorem fdnEffGain_zero_right (effectGainMilli : Nat) :
    computeFdnEffGainMilli effectGainMilli 0 = 0 := by
  unfold computeFdnEffGainMilli clampNat
  simp

theorem fdnEffGain_mono_left (e1 e2 s : Nat) (h : e1 ≤ e2) :
    computeFdnEffGainMilli e1 s ≤ computeFdnEffGainMilli e2 s := by
  unfold computeFdnEffGainMilli
  have hc : clampNat e1 0 1000 ≤ clampNat e2 0 1000 := clampNat_mono e1 e2 0 1000 (by omega) h
  exact Nat.div_le_div_right (Nat.mul_le_mul_right _ hc)

/-- Bounded pre-delay sample index in `[1, maxLen - 1]` for `FdnReverbState`. -/
def computeFdnPreDelaySamples (reflDelayUs lateDelayUs sampleRate maxLen : Nat) : Nat :=
  if maxLen < 2 then 0
  else
    let rUs := min reflDelayUs 300000
    let lUs := min lateDelayUs 100000
    let totalUs := min (rUs + lUs / 2) 40000
    let samples := (totalUs * sampleRate) / 1000000
    clampNat samples 1 (maxLen - 1)

theorem fdnPreDelay_in_bounds (reflDelayUs lateDelayUs sampleRate maxLen : Nat)
    (hMax : 2 ≤ maxLen) :
    1 ≤ computeFdnPreDelaySamples reflDelayUs lateDelayUs sampleRate maxLen ∧
    computeFdnPreDelaySamples reflDelayUs lateDelayUs sampleRate maxLen < maxLen := by
  unfold computeFdnPreDelaySamples
  have hNot : ¬ (maxLen < 2) := by omega
  simp only [hNot, ↓reduceIte]
  have hb := clampNat_bounds
    ((min (min reflDelayUs 300000 + min lateDelayUs 100000 / 2) 40000 * sampleRate) / 1000000)
    1 (maxLen - 1) (by omega)
  omega

/-- Bounded effective FDN delay line length in `[min 64 baseLen, baseLen]`. -/
def computeFdnLineLen (baseLen densityMilli : Nat) : Nat :=
  let scale := 500 + clampNat densityMilli 0 1000 / 2
  let scaled := (baseLen * scale) / 1000
  let lo := min 64 baseLen
  clampNat scaled lo baseLen

theorem fdnLineLen_in_bounds (baseLen densityMilli : Nat) (hBase : 64 ≤ baseLen) :
    64 ≤ computeFdnLineLen baseLen densityMilli ∧
    computeFdnLineLen baseLen densityMilli ≤ baseLen := by
  unfold computeFdnLineLen
  have hlo : min 64 baseLen = 64 := by omega
  simp only [hlo]
  exact clampNat_bounds ((baseLen * (500 + clampNat densityMilli 0 1000 / 2)) / 1000) 64 baseLen hBase

/-- Flat fixed-point Echo IR payload. -/
structure EchoIrFlat where
  delayUs : Nat
  lrDelayUs : Nat
  dampingMilli : Nat
  feedbackMilli : Nat
  spreadMilli : Int
  gainMilli : Nat
  deriving Repr, DecidableEq

/-- Sanitizes Echo IR into BIBO-stable delay/feedback/gain bounds (`delay ≤ 2000ms`, `feedback ≤ 0.98`, `gain ≤ 1.0`). -/
def sanitizeEchoIr (delayUs lrDelayUs dampingMilli feedbackMilli spreadMilli gainMilli : Int) : EchoIrFlat :=
  { delayUs := (clampInt delayUs 0 2000000).toNat
    lrDelayUs := (clampInt lrDelayUs 0 2000000).toNat
    dampingMilli := (clampInt dampingMilli 0 990).toNat
    feedbackMilli := (clampInt feedbackMilli 0 980).toNat
    spreadMilli := clampInt spreadMilli (-1000) 1000
    gainMilli := (clampInt gainMilli 0 1000).toNat }

theorem sanitizeEchoIr_stable (delayUs lrDelayUs dampingMilli feedbackMilli spreadMilli gainMilli : Int) :
    let e := sanitizeEchoIr delayUs lrDelayUs dampingMilli feedbackMilli spreadMilli gainMilli
    e.delayUs ≤ 2000000 ∧
    e.lrDelayUs ≤ 2000000 ∧
    e.dampingMilli ≤ 990 ∧
    e.feedbackMilli ≤ 980 ∧
    (-1000 : Int) ≤ e.spreadMilli ∧ e.spreadMilli ≤ 1000 ∧
    e.gainMilli ≤ 1000 := by
  unfold sanitizeEchoIr
  simp only
  have h1 := clampInt_toNat_le delayUs 0 2000000 (by omega)
  have h2 := clampInt_toNat_le lrDelayUs 0 2000000 (by omega)
  have h3 := clampInt_toNat_le dampingMilli 0 990 (by omega)
  have h4 := clampInt_toNat_le feedbackMilli 0 980 (by omega)
  have h5 := clampInt_bounds spreadMilli (-1000) 1000 (by omega)
  have h6 := clampInt_toNat_le gainMilli 0 1000 (by omega)
  exact ⟨h1.2, h2.2, h3.2, h4.2, h5.1, h5.2, h6.2⟩

/-- Flat fixed-point Chorus / Flanger IR payload. -/
structure ModIrFlat where
  triangleWave : Nat
  phaseDeg : Int
  rateMilliHz : Nat
  depthMilli : Nat
  feedbackMilli : Int
  delayUs : Nat
  gainMilli : Nat
  deriving Repr, DecidableEq

/-- Sanitizes Chorus/Flanger IR into BIBO-stable feedback `[-990, 990]` and delay bounds (`≤ 20 ms` Chorus, `≤ 4 ms` Flanger). -/
def sanitizeModIr (isFlanger : Bool) (waveform : Nat)
    (phaseDeg rateMilliHz depthMilli feedbackMilli delayUs gainMilli : Int) : ModIrFlat :=
  let maxDelay : Int := if isFlanger then 4000 else 20000
  { triangleWave := if waveform == 0 then 0 else 1
    phaseDeg := clampInt phaseDeg (-180) 180
    rateMilliHz := (clampInt rateMilliHz 0 10000).toNat
    depthMilli := (clampInt depthMilli 0 1000).toNat
    feedbackMilli := clampInt feedbackMilli (-990) 990
    delayUs := (clampInt delayUs 0 maxDelay).toNat
    gainMilli := (clampInt gainMilli 0 1000).toNat }

theorem sanitizeModIr_stable (isFlanger : Bool) (waveform : Nat)
    (phaseDeg rateMilliHz depthMilli feedbackMilli delayUs gainMilli : Int) :
    let m := sanitizeModIr isFlanger waveform phaseDeg rateMilliHz depthMilli feedbackMilli delayUs gainMilli
    m.triangleWave ≤ 1 ∧
    (-180 : Int) ≤ m.phaseDeg ∧ m.phaseDeg ≤ 180 ∧
    m.rateMilliHz ≤ 10000 ∧
    m.depthMilli ≤ 1000 ∧
    (-990 : Int) ≤ m.feedbackMilli ∧ m.feedbackMilli ≤ 990 ∧
    m.delayUs ≤ (if isFlanger then 4000 else 20000) ∧
    m.gainMilli ≤ 1000 := by
  unfold sanitizeModIr
  simp only
  have h0 : (if (waveform == 0) = true then 0 else 1) ≤ 1 := by split <;> omega
  have h1 := clampInt_bounds phaseDeg (-180) 180 (by omega)
  have h2 := clampInt_toNat_le rateMilliHz 0 10000 (by omega)
  have h3 := clampInt_toNat_le depthMilli 0 1000 (by omega)
  have h4 := clampInt_bounds feedbackMilli (-990) 990 (by omega)
  have h6 := clampInt_toNat_le gainMilli 0 1000 (by omega)
  cases isFlanger
  · simp only [Bool.false_eq_true, ↓reduceIte]
    have h5 := clampInt_toNat_le delayUs 0 20000 (by omega)
    exact ⟨h0, h1.1, h1.2, h2.2, h3.2, h4.1, h4.2, h5.2, h6.2⟩
  · simp only [↓reduceIte]
    have h5 := clampInt_toNat_le delayUs 0 4000 (by omega)
    exact ⟨h0, h1.1, h1.2, h2.2, h3.2, h4.1, h4.2, h5.2, h6.2⟩

/-- Flat fixed-point Distortion IR payload. -/
structure DistortionIrFlat where
  edgeMilli : Nat
  gainMilli : Nat
  lpCutHz : Nat
  eqCenterHz : Nat
  eqBwHz : Nat
  deriving Repr, DecidableEq

def sanitizeDistortionIr (edgeMilli gainMilli lpCutHz eqCenterHz eqBwHz : Int) : DistortionIrFlat :=
  { edgeMilli := (clampInt edgeMilli 0 1000).toNat
    gainMilli := (clampInt gainMilli 1 1000).toNat
    lpCutHz := (clampInt lpCutHz 80 24000).toNat
    eqCenterHz := (clampInt eqCenterHz 80 24000).toNat
    eqBwHz := (clampInt eqBwHz 80 24000).toNat }

theorem sanitizeDistortionIr_bounds (edgeMilli gainMilli lpCutHz eqCenterHz eqBwHz : Int) :
    let d := sanitizeDistortionIr edgeMilli gainMilli lpCutHz eqCenterHz eqBwHz
    d.edgeMilli ≤ 1000 ∧
    1 ≤ d.gainMilli ∧ d.gainMilli ≤ 1000 ∧
    80 ≤ d.lpCutHz ∧ d.lpCutHz ≤ 24000 ∧
    80 ≤ d.eqCenterHz ∧ d.eqCenterHz ≤ 24000 ∧
    80 ≤ d.eqBwHz ∧ d.eqBwHz ≤ 24000 := by
  unfold sanitizeDistortionIr
  simp only
  have h1 := clampInt_toNat_le edgeMilli 0 1000 (by omega)
  have h2 := clampInt_toNat_le gainMilli 1 1000 (by omega)
  have h3 := clampInt_toNat_le lpCutHz 80 24000 (by omega)
  have h4 := clampInt_toNat_le eqCenterHz 80 24000 (by omega)
  have h5 := clampInt_toNat_le eqBwHz 80 24000 (by omega)
  exact ⟨h1.2, h2.1, h2.2, h3.1, h3.2, h4.1, h4.2, h5.1, h5.2⟩

/-- Flat fixed-point Compressor IR payload. -/
structure CompressorIrFlat where
  onOff : Nat
  attackUs : Nat
  releaseUs : Nat
  threshCentiDb : Int
  ratioCenti : Nat
  makeupMilli : Nat
  deriving Repr, DecidableEq

def sanitizeCompressorIr (onOff : Nat)
    (attackUs releaseUs threshCentiDb ratioCenti makeupMilli : Int) : CompressorIrFlat :=
  { onOff := if onOff == 0 then 0 else 1
    attackUs := (clampInt attackUs 10 500000).toNat
    releaseUs := (clampInt releaseUs 1000 3000000).toNat
    threshCentiDb := clampInt threshCentiDb (-6000) 0
    ratioCenti := (clampInt ratioCenti 100 10000).toNat
    makeupMilli := (clampInt makeupMilli 1 100000).toNat }

theorem sanitizeCompressorIr_bounds (onOff : Nat)
    (attackUs releaseUs threshCentiDb ratioCenti makeupMilli : Int) :
    let c := sanitizeCompressorIr onOff attackUs releaseUs threshCentiDb ratioCenti makeupMilli
    c.onOff ≤ 1 ∧
    10 ≤ c.attackUs ∧ c.attackUs ≤ 500000 ∧
    1000 ≤ c.releaseUs ∧ c.releaseUs ≤ 3000000 ∧
    (-6000 : Int) ≤ c.threshCentiDb ∧ c.threshCentiDb ≤ 0 ∧
    100 ≤ c.ratioCenti ∧ c.ratioCenti ≤ 10000 ∧
    1 ≤ c.makeupMilli ∧ c.makeupMilli ≤ 100000 := by
  unfold sanitizeCompressorIr
  simp only
  have h0 : (if (onOff == 0) = true then 0 else 1) ≤ 1 := by split <;> omega
  have h1 := clampInt_toNat_le attackUs 10 500000 (by omega)
  have h2 := clampInt_toNat_le releaseUs 1000 3000000 (by omega)
  have h3 := clampInt_bounds threshCentiDb (-6000) 0 (by omega)
  have h4 := clampInt_toNat_le ratioCenti 100 10000 (by omega)
  have h5 := clampInt_toNat_le makeupMilli 1 100000 (by omega)
  exact ⟨h0, h1.1, h1.2, h2.1, h2.2, h3.1, h3.2, h4.1, h4.2, h5.1, h5.2⟩

/-- Flat fixed-point Vocal Morpher IR payload (guarantees formant table index `< 30`). -/
structure VocalMorphIrFlat where
  phonemeA : Nat
  phonemeB : Nat
  waveform : Nat
  rateMilliHz : Nat
  deriving Repr, DecidableEq

def sanitizeVocalMorphIr (phA phB wave : Nat) (rateMilliHz : Int) : VocalMorphIrFlat :=
  { phonemeA := min phA 29
    phonemeB := min phB 29
    waveform := min wave 2
    rateMilliHz := (clampInt rateMilliHz 0 10000).toNat }

theorem sanitizeVocalMorphIr_in_table (phA phB wave : Nat) (rateMilliHz : Int) :
    let v := sanitizeVocalMorphIr phA phB wave rateMilliHz
    v.phonemeA < 30 ∧ v.phonemeB < 30 ∧ v.waveform ≤ 2 ∧ v.rateMilliHz ≤ 10000 := by
  unfold sanitizeVocalMorphIr
  simp only
  have h4 := clampInt_toNat_le rateMilliHz 0 10000 (by omega)
  exact ⟨(by omega), (by omega), (by omega), h4.2⟩

/-- Flat fixed-point Pitch Shifter IR payload. -/
structure PitchShiftIrFlat where
  coarseSemitones : Int
  fineCents : Int
  deriving Repr, DecidableEq

def sanitizePitchShiftIr (coarseSemitones fineCents : Int) : PitchShiftIrFlat :=
  { coarseSemitones := clampInt coarseSemitones (-12) 12
    fineCents := clampInt fineCents (-50) 50 }

theorem sanitizePitchShiftIr_bounds (coarseSemitones fineCents : Int) :
    let p := sanitizePitchShiftIr coarseSemitones fineCents;
    (-12 : Int) ≤ p.coarseSemitones ∧ p.coarseSemitones ≤ 12 ∧
    (-50 : Int) ≤ p.fineCents ∧ p.fineCents ≤ 50 := by
  unfold sanitizePitchShiftIr
  simp only
  have h1 := clampInt_bounds coarseSemitones (-12) 12 (by omega)
  have h2 := clampInt_bounds fineCents (-50) 50 (by omega)
  exact ⟨h1.1, h1.2, h2.1, h2.2⟩

/-- Bit-packs Frequency Shifter L/R shift directions (`0=down, 1=up, 2=off`). -/
def packFreqShifterDirs (dirL dirR : Nat) : Nat :=
  (min dirL 2) ||| ((min dirR 2) <<< 2)

/-- Extracts Frequency Shifter left direction (`≤ 2`). -/
def unpackFreqShifterDirL (packed : Nat) : Nat :=
  min (packed &&& 3) 2

/-- Extracts Frequency Shifter right direction (`≤ 2`). -/
def unpackFreqShifterDirR (packed : Nat) : Nat :=
  min ((packed >>> 2) &&& 3) 2

theorem freqShifterDirs_roundtrip (dirL dirR : Nat) (hL : dirL ≤ 2) (hR : dirR ≤ 2) :
    unpackFreqShifterDirL (packFreqShifterDirs dirL dirR) = dirL ∧
    unpackFreqShifterDirR (packFreqShifterDirs dirL dirR) = dirR := by
  have hLcases : dirL = 0 ∨ dirL = 1 ∨ dirL = 2 := by omega
  have hRcases : dirR = 0 ∨ dirR = 1 ∨ dirR = 2 := by omega
  rcases hLcases with rfl | rfl | rfl <;> rcases hRcases with rfl | rfl | rfl <;> decide

theorem unpackFreqShifterDirs_bounded (packed : Nat) :
    unpackFreqShifterDirL packed ≤ 2 ∧ unpackFreqShifterDirR packed ≤ 2 := by
  unfold unpackFreqShifterDirL unpackFreqShifterDirR
  omega

/-- Flat fixed-point 4-band Equalizer IR payload (shared by EFX Equalizer, EAX 4/5 EQ, and DSFXParamEq). -/
structure EqualizerIrFlat where
  lowGainMilli : Nat
  lowCutHz : Nat
  mid1GainMilli : Nat
  mid1CenterHz : Nat
  mid1WidthMilli : Nat
  mid2GainMilli : Nat
  mid2CenterHz : Nat
  mid2WidthMilli : Nat
  highGainMilli : Nat
  highCutHz : Nat
  deriving Repr, DecidableEq

/-- Canonical DSP bounds predicate for `EqualizerIrFlat`. -/
def EqualizerIrBounds (e : EqualizerIrFlat) : Prop :=
  126 ≤ e.lowGainMilli ∧ e.lowGainMilli ≤ 7943 ∧
  50 ≤ e.lowCutHz ∧ e.lowCutHz ≤ 800 ∧
  126 ≤ e.mid1GainMilli ∧ e.mid1GainMilli ≤ 7943 ∧
  80 ≤ e.mid1CenterHz ∧ e.mid1CenterHz ≤ 16000 ∧
  10 ≤ e.mid1WidthMilli ∧ e.mid1WidthMilli ≤ 3000 ∧
  126 ≤ e.mid2GainMilli ∧ e.mid2GainMilli ≤ 7943 ∧
  1000 ≤ e.mid2CenterHz ∧ e.mid2CenterHz ≤ 8000 ∧
  10 ≤ e.mid2WidthMilli ∧ e.mid2WidthMilli ≤ 1000 ∧
  126 ≤ e.highGainMilli ∧ e.highGainMilli ≤ 7943 ∧
  4000 ≤ e.highCutHz ∧ e.highCutHz ≤ 16000

/-- Sanitizes raw 4-band Equalizer IR parameters into biquad/shelf-safe bounds. -/
def sanitizeEqualizerIr
    (lowGainMilli lowCutHz mid1GainMilli mid1CenterHz mid1WidthMilli
     mid2GainMilli mid2CenterHz mid2WidthMilli highGainMilli highCutHz : Int) : EqualizerIrFlat :=
  { lowGainMilli := (clampInt lowGainMilli 126 7943).toNat
    lowCutHz := (clampInt lowCutHz 50 800).toNat
    mid1GainMilli := (clampInt mid1GainMilli 126 7943).toNat
    mid1CenterHz := (clampInt mid1CenterHz 80 16000).toNat
    mid1WidthMilli := (clampInt mid1WidthMilli 10 3000).toNat
    mid2GainMilli := (clampInt mid2GainMilli 126 7943).toNat
    mid2CenterHz := (clampInt mid2CenterHz 1000 8000).toNat
    mid2WidthMilli := (clampInt mid2WidthMilli 10 1000).toNat
    highGainMilli := (clampInt highGainMilli 126 7943).toNat
    highCutHz := (clampInt highCutHz 4000 16000).toNat }

theorem sanitizeEqualizerIr_bounds
    (lowGainMilli lowCutHz mid1GainMilli mid1CenterHz mid1WidthMilli
     mid2GainMilli mid2CenterHz mid2WidthMilli highGainMilli highCutHz : Int) :
    EqualizerIrBounds
      (sanitizeEqualizerIr lowGainMilli lowCutHz mid1GainMilli mid1CenterHz mid1WidthMilli
        mid2GainMilli mid2CenterHz mid2WidthMilli highGainMilli highCutHz) := by
  unfold EqualizerIrBounds sanitizeEqualizerIr
  simp only
  have h1 := clampInt_toNat_le lowGainMilli 126 7943 (by omega)
  have h2 := clampInt_toNat_le lowCutHz 50 800 (by omega)
  have h3 := clampInt_toNat_le mid1GainMilli 126 7943 (by omega)
  have h4 := clampInt_toNat_le mid1CenterHz 80 16000 (by omega)
  have h5 := clampInt_toNat_le mid1WidthMilli 10 3000 (by omega)
  have h6 := clampInt_toNat_le mid2GainMilli 126 7943 (by omega)
  have h7 := clampInt_toNat_le mid2CenterHz 1000 8000 (by omega)
  have h8 := clampInt_toNat_le mid2WidthMilli 10 1000 (by omega)
  have h9 := clampInt_toNat_le highGainMilli 126 7943 (by omega)
  have h10 := clampInt_toNat_le highCutHz 4000 16000 (by omega)
  exact ⟨h1.1, h1.2, h2.1, h2.2, h3.1, h3.2, h4.1, h4.2, h5.1, h5.2,
         h6.1, h6.2, h7.1, h7.2, h8.1, h8.2, h9.1, h9.2, h10.1, h10.2⟩

/-- Flat fixed-point AutoWah IR payload (`resonanceCenti` in `[200, 100000]` = `[2.0, 1000.0]`,
    `peakGainMicro` in `[30, 32000000]` = `[0.00003, 32.0]`). -/
structure AutoWahIrFlat where
  attackUs : Nat
  releaseUs : Nat
  resonanceCenti : Nat
  peakGainMicro : Nat
  deriving Repr, DecidableEq

def AutoWahIrBounds (w : AutoWahIrFlat) : Prop :=
  100 ≤ w.attackUs ∧ w.attackUs ≤ 1000000 ∧
  100 ≤ w.releaseUs ∧ w.releaseUs ≤ 1000000 ∧
  200 ≤ w.resonanceCenti ∧ w.resonanceCenti ≤ 100000 ∧
  30 ≤ w.peakGainMicro ∧ w.peakGainMicro ≤ 32000000

def sanitizeAutoWahIr (attackUs releaseUs resonanceCenti peakGainMicro : Int) : AutoWahIrFlat :=
  { attackUs := (clampInt attackUs 100 1000000).toNat
    releaseUs := (clampInt releaseUs 100 1000000).toNat
    resonanceCenti := (clampInt resonanceCenti 200 100000).toNat
    peakGainMicro := (clampInt peakGainMicro 30 32000000).toNat }

theorem sanitizeAutoWahIr_bounds (attackUs releaseUs resonanceCenti peakGainMicro : Int) :
    AutoWahIrBounds (sanitizeAutoWahIr attackUs releaseUs resonanceCenti peakGainMicro) := by
  unfold AutoWahIrBounds sanitizeAutoWahIr
  simp only
  have h1 := clampInt_toNat_le attackUs 100 1000000 (by omega)
  have h2 := clampInt_toNat_le releaseUs 100 1000000 (by omega)
  have h3 := clampInt_toNat_le resonanceCenti 200 100000 (by omega)
  have h4 := clampInt_toNat_le peakGainMicro 30 32000000 (by omega)
  exact ⟨h1.1, h1.2, h2.1, h2.2, h3.1, h3.2, h4.1, h4.2⟩

/-- Flat fixed-point Ring Modulator IR payload (shared by EFX RingMod, EAX 4/5 RingMod, and DSFX Gargle). -/
structure RingModIrFlat where
  freqMilliHz : Nat
  hpCutHz : Nat
  waveform : Nat
  unipolarAm : Nat
  deriving Repr, DecidableEq

def RingModIrBounds (r : RingModIrFlat) : Prop :=
  r.freqMilliHz ≤ 8000000 ∧
  r.hpCutHz ≤ 24000 ∧
  r.waveform ≤ 3 ∧
  r.unipolarAm ≤ 1

def sanitizeRingModIr (freqMilliHz hpCutHz : Int) (waveform unipolarAm : Nat) : RingModIrFlat :=
  { freqMilliHz := (clampInt freqMilliHz 0 8000000).toNat
    hpCutHz := (clampInt hpCutHz 0 24000).toNat
    waveform := min waveform 3
    unipolarAm := if unipolarAm == 0 then 0 else 1 }

theorem sanitizeRingModIr_bounds (freqMilliHz hpCutHz : Int) (waveform unipolarAm : Nat) :
    RingModIrBounds (sanitizeRingModIr freqMilliHz hpCutHz waveform unipolarAm) := by
  unfold RingModIrBounds sanitizeRingModIr
  simp only
  have h1 := clampInt_toNat_le freqMilliHz 0 8000000 (by omega)
  have h2 := clampInt_toNat_le hpCutHz 0 24000 (by omega)
  have h3 : min waveform 3 ≤ 3 := by omega
  have h4 : (if (unipolarAm == 0) = true then 0 else 1) ≤ 1 := by split <;> omega
  exact ⟨h1.2, h2.2, h3, h4⟩

/-- Flat fixed-point Frequency Shifter IR payload (`freqMilliHz ∈ [0, 24000000]`, packed L/R dirs `≤ 2`). -/
structure FreqShifterIrFlat where
  freqMilliHz : Nat
  packedDirs : Nat
  deriving Repr, DecidableEq

def FreqShifterIrBounds (f : FreqShifterIrFlat) : Prop :=
  f.freqMilliHz ≤ 24000000 ∧
  unpackFreqShifterDirL f.packedDirs ≤ 2 ∧
  unpackFreqShifterDirR f.packedDirs ≤ 2

def sanitizeFreqShifterIr (freqMilliHz : Int) (dirL dirR : Nat) : FreqShifterIrFlat :=
  { freqMilliHz := (clampInt freqMilliHz 0 24000000).toNat
    packedDirs := packFreqShifterDirs dirL dirR }

theorem sanitizeFreqShifterIr_bounds (freqMilliHz : Int) (dirL dirR : Nat) :
    FreqShifterIrBounds (sanitizeFreqShifterIr freqMilliHz dirL dirR) := by
  unfold FreqShifterIrBounds sanitizeFreqShifterIr
  simp only
  have h1 := clampInt_toNat_le freqMilliHz 0 24000000 (by omega)
  have h2 := unpackFreqShifterDirs_bounded (packFreqShifterDirs dirL dirR)
  exact ⟨h1.2, h2.1, h2.2⟩

end DxcaCore.EfxSchema
