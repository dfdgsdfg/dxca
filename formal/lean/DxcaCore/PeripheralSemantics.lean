import DxcaCore.EfxSchema
import DxcaCore.EaxLowering
import DxcaCore.FrontendProtocols

/-!
# Formal Peripheral Audio Semantics: MIDI/DLSSynth, DirectMusic, SAPI 5 & ASIO (`DxcaCore.PeripheralSemantics`)

Single Source of Truth (SSOT) for Phase S3 peripheral API semantic lowering:
- WinMM `midiOutSetVolume` 32-bit stereo word (`0xRRRRLLLL`) -> milli-gain & `DLSSynth` dB clamping
- DirectMusic master tempo clamping (`[0.25x, 4.0x]`), attenuation mB -> WinMM volume word,
  and overflow-safe `MUSIC_TIME` (768 PPQ) -> microseconds conversion
- SAPI 5 voice parameter sanitization (`rate ∈ [-10, 10]`, `pitch ∈ [-10, 10]`, `volume ∈ [0, 100]`),
  monotonic macOS `say` WPM mapping (`[80, 420]`), and linear volume milli-gain
- ASIO buffer latency calculation (`input = eff`, `output = 2 * eff`, 64-aligned in `[64, 2048]`)
  and planar `float32 <-> int32` sample scaling bounds (`[-2147483647, +2147483647]`).
-/

namespace DxcaCore.PeripheralSemantics

open DxcaCore.EfxSchema
open DxcaCore.EaxLowering
open DxcaCore.FrontendProtocols

/-- Converts WinMM stereo 16-bit volume word (`0xRRRRLLLL`) to linear milli-gain in `[0, 1000]`. -/
def winmmVolWordToMilli (volWord : Nat) : Nat :=
  let lo := volWord &&& 65535
  let hi := (volWord >>> 16) &&& 65535
  let avg := (lo + hi) / 2
  (avg * 1000) / 65535

theorem winmmVolWordToMilli_zero : winmmVolWordToMilli 0 = 0 := by
  decide

theorem winmmVolWordToMilli_max : winmmVolWordToMilli 4294967295 = 1000 := by
  unfold winmmVolWordToMilli
  have hlo : (4294967295 &&& 65535) = 65535 := by decide
  have hhi : ((4294967295 >>> 16) &&& 65535) = 65535 := by decide
  rw [hlo, hhi]

theorem winmmVolWordToMilli_bounds (volWord : Nat) :
    winmmVolWordToMilli volWord ≤ 1000 := by
  unfold winmmVolWordToMilli
  dsimp only
  have hlo : (volWord &&& 65535) ≤ 65535 := Nat.and_le_right
  have hhi : ((volWord >>> 16) &&& 65535) ≤ 65535 := Nat.and_le_right
  omega

/-- Clamps per-instance `DLSSynth` user gain into `[-4800, 1200]` centi-dB (`[-48 dB, +12 dB]`). -/
def clampDlsSynthGainCenti (gainCentiDb : Int) : Int :=
  clampInt gainCentiDb (-4800) 1200

/-- Clamps effective `DLSSynth` `kMusicDeviceParam_Volume` into `[-12000, 1200]` centi-dB.
    Pre-clamps `winmmDbCenti` into `[-120000, 120000]` so the sum never overflows 32-bit signed integers. -/
def clampDlsSynthVolumeCenti (winmmDbCenti gainCentiDb : Int) : Int :=
  let w := clampInt winmmDbCenti (-120000) 120000
  let g := clampDlsSynthGainCenti gainCentiDb
  clampInt (w + g) (-12000) 1200

theorem clampDlsSynthGainCenti_bounds (gainCentiDb : Int) :
    (-4800 : Int) ≤ clampDlsSynthGainCenti gainCentiDb ∧
    clampDlsSynthGainCenti gainCentiDb ≤ 1200 :=
  clampInt_bounds gainCentiDb (-4800) 1200 (by omega)

theorem clampDlsSynthVolumeCenti_bounds (winmmDbCenti gainCentiDb : Int) :
    (-12000 : Int) ≤ clampDlsSynthVolumeCenti winmmDbCenti gainCentiDb ∧
    clampDlsSynthVolumeCenti winmmDbCenti gainCentiDb ≤ 1200 :=
  clampInt_bounds _ (-12000) 1200 (by omega)

theorem clampDlsSynthVolumeCenti_exact (winmmDbCenti gainCentiDb : Int) :
    clampDlsSynthVolumeCenti winmmDbCenti gainCentiDb =
    clampInt (winmmDbCenti + clampDlsSynthGainCenti gainCentiDb) (-12000) 1200 := by
  unfold clampDlsSynthVolumeCenti
  have hg := clampDlsSynthGainCenti_bounds gainCentiDb
  dsimp only
  unfold clampInt
  repeat (first | split | omega)

/-- Clamps DirectMusic `GUID_PerfMasterTempo` scale into `[250, 4000]` milli (`[0.25x, 4.0x]`). -/
def clampDmusTempoMilli (scaleMilli : Int) : Nat :=
  (clampInt scaleMilli 250 4000).toNat

theorem dmusTempoMilli_bounds (scaleMilli : Int) :
    250 ≤ clampDmusTempoMilli scaleMilli ∧ clampDmusTempoMilli scaleMilli ≤ 4000 := by
  unfold clampDmusTempoMilli
  have hb := clampInt_bounds scaleMilli 250 4000 (by omega)
  omega

/-- Converts DirectMusic attenuation millibels (`0` = 0 dB, `<= -9600` = muted) into a
    stereo 16-bit WinMM volume word `0xRRRRLLLL` using high-resolution `mbToGainMicro`
    (eliminating the -60 dB cliff). -/
def dmusAttenMbToWinmmVol (mb : Int) : Nat :=
  if mb ≤ -9600 then 0
  else
    let g := mbToGainMicro mb 1000000
    let ch := (g * 65535) / 1000000
    (ch <<< 16) ||| ch

theorem dmusAttenMbToWinmmVol_mute (mb : Int) (h : mb ≤ -9600) :
    dmusAttenMbToWinmmVol mb = 0 := by
  unfold dmusAttenMbToWinmmVol
  simp [h]

theorem dmusAttenMbToWinmmVol_unity :
    dmusAttenMbToWinmmVol 0 = 4294967295 := by
  unfold dmusAttenMbToWinmmVol
  have hNot : ¬ ((0 : Int) ≤ -9600) := by omega
  simp only [hNot, ↓reduceIte, mbToGainMicro_zero]
  have hmin : min 1000000 1000000 = 1000000 := by decide
  rw [hmin]
  have hch : (1000000 * 65535) / 1000000 = 65535 := by omega
  rw [hch]
  decide

theorem dmusAttenMbToWinmmVol_minus70db_nonzero :
    dmusAttenMbToWinmmVol (-7000) > 0 := by
  unfold dmusAttenMbToWinmmVol mbToGainMicro negAttenToGainMicro negDecadeGainMicro
  have h1 : ¬ ((-7000 : Int) ≤ -9600) := by omega
  have h2 : ¬ ((-7000 : Int) ≤ -10000) := by omega
  have h3 : (-7000 : Int) < 0 := by omega
  simp only [h1, h2, h3, ↓reduceIte]
  have hAtt : (0 - (-7000 : Int)).toNat = 7000 := by omega
  rw [hAtt]
  have hDec : 7000 / 2000 = 3 := by omega
  have hRem : 7000 % 2000 = 1000 := by omega
  simp only [hDec, hRem]
  have hFr : 1000 % 100 = 0 := by omega
  simp only [hFr]
  decide

/-- Exact integer `MUSIC_TIME` (768 PPQ) -> microseconds conversion (`60,000,000,000 / 768 = 78,125,000`),
    with BPM clamped into `[10, 1000]` BPM (`[10000, 1000000]` milli-BPM).
    Uses quotient+remainder splitting and clamps `mtTime ≤ 200,000,000,000` ticks (~49 years at 10 BPM)
    so no 64-bit unsigned intermediate can ever wrap. -/
def dmusMusicTimeToMicros (mtTime bpmMilli : Nat) : Nat :=
  let mt := min mtTime 200000000000
  let effBpm := clampNat bpmMilli 10000 1000000
  let q := mt / effBpm
  let r := mt % effBpm
  q * 78125000 + (r * 78125000) / effBpm

private theorem dmus_qrem_eq (mt effBpm : Nat) (hPos : 0 < effBpm) :
    (mt / effBpm) * 78125000 + ((mt % effBpm) * 78125000) / effBpm = (mt * 78125000) / effBpm := by
  have hDivMod : effBpm * (mt / effBpm) + mt % effBpm = mt := Nat.div_add_mod mt effBpm
  have hExpand : mt * 78125000 = (mt % effBpm) * 78125000 + effBpm * ((mt / effBpm) * 78125000) := by
    calc mt * 78125000
      _ = (effBpm * (mt / effBpm) + mt % effBpm) * 78125000 := by rw [hDivMod]
      _ = effBpm * (mt / effBpm) * 78125000 + (mt % effBpm) * 78125000 := Nat.add_mul _ _ _
      _ = effBpm * ((mt / effBpm) * 78125000) + (mt % effBpm) * 78125000 := by rw [Nat.mul_assoc]
      _ = (mt % effBpm) * 78125000 + effBpm * ((mt / effBpm) * 78125000) := Nat.add_comm _ _
  rw [hExpand, Nat.add_mul_div_left _ _ hPos, Nat.add_comm]

theorem dmusMusicTimeToMicros_zero (bpmMilli : Nat) :
    dmusMusicTimeToMicros 0 bpmMilli = 0 := by
  unfold dmusMusicTimeToMicros
  simp

theorem dmusMusicTimeToMicros_mono (t1 t2 bpmMilli : Nat) (h : t1 ≤ t2) :
    dmusMusicTimeToMicros t1 bpmMilli ≤ dmusMusicTimeToMicros t2 bpmMilli := by
  unfold dmusMusicTimeToMicros
  dsimp only
  have hBpmPos : 0 < clampNat bpmMilli 10000 1000000 := by
    have hb := clampNat_bounds bpmMilli 10000 1000000 (by omega)
    omega
  rw [dmus_qrem_eq _ _ hBpmPos, dmus_qrem_eq _ _ hBpmPos]
  exact Nat.div_le_div_right (Nat.mul_le_mul_right 78125000 (by omega))

theorem dmusMusicTimeToMicros_quarter_120bpm :
    dmusMusicTimeToMicros 768 120000 = 500000 := by
  unfold dmusMusicTimeToMicros
  have hClamp : clampNat 120000 10000 1000000 = 120000 := by
    unfold clampNat
    have h1 : ¬ (120000 < 10000) := by omega
    have h2 : ¬ (120000 > 1000000) := by omega
    simp [h1, h2]
  dsimp only
  rw [hClamp]
  have hMin : min 768 200000000000 = 768 := by omega
  rw [hMin]

/-- Overflow-safe inverse conversion: microseconds -> `MUSIC_TIME` (768 PPQ), clamped to `INT32_MAX`. -/
def dmusMicrosToMusicTime (us bpmMilli : Nat) : Nat :=
  let u := min us 200000000000000
  let effBpm := clampNat bpmMilli 10000 1000000
  let q := u / 78125000
  let r := u % 78125000
  min (q * effBpm + (r * effBpm) / 78125000) 2147483647

theorem dmusMicrosToMusicTime_bounds (us bpmMilli : Nat) :
    dmusMicrosToMusicTime us bpmMilli ≤ 2147483647 := by
  unfold dmusMicrosToMusicTime
  dsimp only
  omega

theorem dmusMicrosToMusicTime_quarter_120bpm :
    dmusMicrosToMusicTime 500000 120000 = 768 := by
  unfold dmusMicrosToMusicTime
  have hClamp : clampNat 120000 10000 1000000 = 120000 := by
    unfold clampNat
    have h1 : ¬ (120000 < 10000) := by omega
    have h2 : ¬ (120000 > 1000000) := by omega
    simp [h1, h2]
  dsimp only
  rw [hClamp]
  have hMin : min 500000 200000000000000 = 500000 := by omega
  rw [hMin]
  omega

/-- Overflow-safe SAPI 5 XML relative attribute delta (`base + delta`, clamped into `[lo, hi]`). -/
def applySapiXmlDelta (base delta lo hi : Int) : Int :=
  let b := clampInt base (-1000000) 1000000
  let d := clampInt delta (-1000000) 1000000
  clampInt (b + d) lo hi

theorem applySapiXmlDelta_bounds (base delta lo hi : Int) (h : lo ≤ hi) :
    lo ≤ applySapiXmlDelta base delta lo hi ∧ applySapiXmlDelta base delta lo hi ≤ hi :=
  clampInt_bounds _ lo hi h

/-- Sanitized SAPI 5 voice parameters (`rate ∈ [-10, 10]`, `pitch ∈ [-10, 10]`, `volume ∈ [0, 100]`). -/
structure SapiVoiceParamsFlat where
  rate : Int
  pitch : Int
  volume : Nat
  deriving Repr, DecidableEq

def sanitizeSapiVoiceParams (rate pitch : Int) (volume : Nat) : SapiVoiceParamsFlat :=
  { rate := clampInt rate (-10) 10
    pitch := clampInt pitch (-10) 10
    volume := min volume 100 }

theorem sanitizeSapiVoiceParams_bounds (rate pitch : Int) (volume : Nat) :
    let p := sanitizeSapiVoiceParams rate pitch volume
    (-10 : Int) ≤ p.rate ∧ p.rate ≤ 10 ∧
    (-10 : Int) ≤ p.pitch ∧ p.pitch ≤ 10 ∧
    p.volume ≤ 100 := by
  unfold sanitizeSapiVoiceParams
  simp only
  have hr := clampInt_bounds rate (-10) 10 (by omega)
  have hp := clampInt_bounds pitch (-10) 10 (by omega)
  exact ⟨hr.1, hr.2, hp.1, hp.2, by omega⟩

/-- Maps SAPI 5 speech rate (`[-10, 10]`) monotonically to macOS `say` WPM in `[80, 420]`. -/
def sapiRateToSayWpm (rate : Int) : Nat :=
  let r := clampInt rate (-10) 10
  let raw : Int := 180 + r * 12
  (clampInt raw 80 420).toNat

theorem sapiRateToSayWpm_bounds (rate : Int) :
    80 ≤ sapiRateToSayWpm rate ∧ sapiRateToSayWpm rate ≤ 420 := by
  unfold sapiRateToSayWpm
  dsimp only
  have hb := clampInt_bounds (180 + clampInt rate (-10) 10 * 12) 80 420 (by omega)
  omega

theorem sapiRateToSayWpm_mono (r1 r2 : Int) (h : r1 ≤ r2) :
    sapiRateToSayWpm r1 ≤ sapiRateToSayWpm r2 := by
  unfold sapiRateToSayWpm
  dsimp only
  have hc := clampInt_mono r1 r2 (-10) 10 (by omega) h
  have hraw : 180 + clampInt r1 (-10) 10 * 12 ≤ 180 + clampInt r2 (-10) 10 * 12 := by omega
  have hm := clampInt_mono _ _ 80 420 (by omega) hraw
  have hb1 := clampInt_bounds (180 + clampInt r1 (-10) 10 * 12) 80 420 (by omega)
  have hb2 := clampInt_bounds (180 + clampInt r2 (-10) 10 * 12) 80 420 (by omega)
  omega

/-- Maps SAPI 5 volume (`[0, 100]`) to linear milli-gain (`[0, 1000]`). -/
def sapiVolumeToGainMilli (volume : Nat) : Nat :=
  min volume 100 * 10

theorem sapiVolumeToGainMilli_bounds (volume : Nat) :
    sapiVolumeToGainMilli volume ≤ 1000 := by
  unfold sapiVolumeToGainMilli; omega

theorem sapiVolumeToGainMilli_zero :
    sapiVolumeToGainMilli 0 = 0 := by
  decide

theorem sapiVolumeToGainMilli_mono (v1 v2 : Nat) (h : v1 ≤ v2) :
    sapiVolumeToGainMilli v1 ≤ sapiVolumeToGainMilli v2 := by
  unfold sapiVolumeToGainMilli; omega

/-- ASIO input/output latency frames computed from 64-aligned clamped buffer frames. -/
structure AsioLatenciesFlat where
  inputLatency : Nat
  outputLatency : Nat
  deriving Repr, DecidableEq

def computeAsioLatencies (requestedFrames : Nat) : AsioLatenciesFlat :=
  let eff := clampBufferFrames requestedFrames
  { inputLatency := eff, outputLatency := eff * 2 }

theorem asioLatencies_bounds (requestedFrames : Nat) :
    let l := computeAsioLatencies requestedFrames
    64 ≤ l.inputLatency ∧ l.inputLatency ≤ 2048 ∧
    l.outputLatency = l.inputLatency * 2 ∧
    l.inputLatency % 64 = 0 := by
  unfold computeAsioLatencies
  simp only
  have h := clampBufferFrames_bounds requestedFrames
  exact ⟨h.1, h.2.1, trivial, h.2.2⟩

/-- Clamps a signed normalized audio sample (in nano-units `[-1000000000, 1000000000]`,
    preserving full 24-bit float32 mantissa precision) and scales to symmetric `Int32LSB`
    range `[-2147483647, +2147483647]` (zero `INT32_MIN` overflow, `10^9 * 2^31 < 2^62`). -/
def asioScaleSampleNanoToInt32 (sampleNano : Int) : Int :=
  let c := clampInt sampleNano (-1000000000) 1000000000
  if c ≥ 0 then
    Int.ofNat ((c.toNat * 2147483647) / 1000000000)
  else
    -Int.ofNat (((0 - c).toNat * 2147483647) / 1000000000)

theorem asioScaleSampleNanoToInt32_zero :
    asioScaleSampleNanoToInt32 0 = 0 := by
  unfold asioScaleSampleNanoToInt32 clampInt
  simp

theorem asioScaleSampleNanoToInt32_bounds (sampleNano : Int) :
    (-2147483647 : Int) ≤ asioScaleSampleNanoToInt32 sampleNano ∧
    asioScaleSampleNanoToInt32 sampleNano ≤ 2147483647 := by
  unfold asioScaleSampleNanoToInt32
  have hb := clampInt_bounds sampleNano (-1000000000) 1000000000 (by omega)
  by_cases hPos : clampInt sampleNano (-1000000000) 1000000000 ≥ 0
  · simp only [hPos, ↓reduceIte]
    have hNat : (clampInt sampleNano (-1000000000) 1000000000).toNat ≤ 1000000000 := by omega
    have hMul : (clampInt sampleNano (-1000000000) 1000000000).toNat * 2147483647 ≤
                1000000000 * 2147483647 :=
      Nat.mul_le_mul_right 2147483647 hNat
    have hDiv : ((clampInt sampleNano (-1000000000) 1000000000).toNat * 2147483647) / 1000000000 ≤
                2147483647 := by
      omega
    have hI : Int.ofNat (((clampInt sampleNano (-1000000000) 1000000000).toNat * 2147483647) / 1000000000) ≤
              2147483647 :=
      Int.ofNat_le.mpr hDiv
    have hNn : (0 : Int) ≤
               Int.ofNat (((clampInt sampleNano (-1000000000) 1000000000).toNat * 2147483647) / 1000000000) :=
      Int.natCast_nonneg _
    exact ⟨by omega, hI⟩
  · simp only [hPos, ↓reduceIte]
    have hNat : (0 - clampInt sampleNano (-1000000000) 1000000000).toNat ≤ 1000000000 := by omega
    have hMul : (0 - clampInt sampleNano (-1000000000) 1000000000).toNat * 2147483647 ≤
                1000000000 * 2147483647 :=
      Nat.mul_le_mul_right 2147483647 hNat
    have hDiv : ((0 - clampInt sampleNano (-1000000000) 1000000000).toNat * 2147483647) / 1000000000 ≤
                2147483647 := by
      omega
    have hI : Int.ofNat (((0 - clampInt sampleNano (-1000000000) 1000000000).toNat * 2147483647) / 1000000000) ≤
              2147483647 :=
      Int.ofNat_le.mpr hDiv
    have hNn : (0 : Int) ≤
               Int.ofNat (((0 - clampInt sampleNano (-1000000000) 1000000000).toNat * 2147483647) / 1000000000) :=
      Int.natCast_nonneg _
    exact ⟨by omega, by omega⟩

end DxcaCore.PeripheralSemantics
