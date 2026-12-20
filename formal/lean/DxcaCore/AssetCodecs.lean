/-!
# Untrusted Asset Parsers & Codec Framing Proofs

Proves bounds-safety, termination, and division/underflow freedom for:
1. XACT `SDBK` (SoundBank), `XGSF` (GlobalSettings), generic 64-bit table entry slices
   (`validateTableEntrySlice`), and packed wave format decoding (`xact_core.hpp`).
2. DirectMusic SMF header (`MThd`), 4-byte VLQ decoder bound, and RIFF chunk stepping
   termination (`dmusic_core.hpp`).
3. XAudio2 MS-ADPCM, IMA-ADPCM, and xWMA codec framing (`xaudio2_math.hpp`, `xwma_decoder.hpp`).
-/

namespace DxcaCore.AssetCodecs

/-! ## 1. XACT Generic Table Slices, SDBK & XGSF Headers -/

def kSdbkMagic : Nat := 0x4B424453 -- "SDBK" little-endian
def kXgsfMagic : Nat := 0x46534758 -- "XGSF" little-endian
def kMthdMagic : Nat := 0x6468544D -- "MThd" little-endian

/-- Overflow-safe 64-bit table-entry slice validator eliminating 32-bit WoW64 wraparound. -/
def validateTableEntrySlice (fileBytes tableOff idx stride : Nat) : Bool :=
  decide (stride > 0 ∧ tableOff + (idx + 1) * stride ≤ fileBytes)

theorem tableEntrySlice_in_bounds (fileBytes tableOff idx stride : Nat)
    (hok : validateTableEntrySlice fileBytes tableOff idx stride = true) :
    stride > 0 ∧ tableOff + idx * stride + stride ≤ fileBytes := by
  unfold validateTableEntrySlice at hok
  simp only [decide_eq_true_eq] at hok
  have hmul : (idx + 1) * stride = idx * stride + stride := Nat.succ_mul idx stride
  omega

def validateSoundBankHeader (magic version fileBytes simpleCount complexCount : Nat) : Bool :=
  decide (
    magic = kSdbkMagic ∧
    fileBytes ≥ 48 ∧
    version ≥ 35 ∧ version ≤ 64 ∧
    simpleCount + complexCount ≤ 65536)

theorem sdbk_accept_bounds (magic version fileBytes sc cc : Nat)
    (hok : validateSoundBankHeader magic version fileBytes sc cc = true) :
    fileBytes ≥ 48 ∧ 35 ≤ version ∧ version ≤ 64 ∧ sc + cc ≤ 65536 := by
  unfold validateSoundBankHeader at hok
  simp only [decide_eq_true_eq] at hok
  omega

def validateGlobalSettingsHeader
    (magic version fileBytes catCount varCount rpcCount : Nat) : Bool :=
  decide (
    magic = kXgsfMagic ∧
    fileBytes ≥ 32 ∧
    version ≥ 35 ∧ version ≤ 64 ∧
    catCount ≤ 64 ∧ varCount ≤ 256 ∧ rpcCount ≤ 1024)

theorem xgsf_accept_bounds (magic version fileBytes cats vars rpcs : Nat)
    (hok : validateGlobalSettingsHeader magic version fileBytes cats vars rpcs = true) :
    fileBytes ≥ 32 ∧ cats ≤ 64 ∧ vars ≤ 256 ∧ rpcs ≤ 1024 := by
  unfold validateGlobalSettingsHeader at hok
  simp only [decide_eq_true_eq] at hok
  omega

/-- Packed XACT wave format field decoder proving nonzero channels, sampleRate, and blockAlign. -/
structure PackedWaveInfo where
  codec : Nat
  channels : Nat
  sampleRate : Nat
  bitsPerSample : Nat
  blockAlign : Nat
  deriving DecidableEq, Repr

def decodePackedWaveFormat (packed : Nat) : PackedWaveInfo :=
  let codec := packed % 4
  let rawCh := (packed / 4) % 8
  let channels := if rawCh = 0 then 1 else rawCh
  let rawSr := (packed / 32) % 262144
  let sampleRate := if rawSr = 0 then 48000 else rawSr
  let alignField := (packed / 8388608) % 256
  let is16 := (packed / 2147483648) % 2 = 1
  let bits0 := if is16 then 16 else 8
  if codec = 0 then
    let ba := if alignField ≠ 0 then alignField else channels * (bits0 / 8)
    { codec := 0, channels := channels, sampleRate := sampleRate,
      bitsPerSample := bits0, blockAlign := ba }
  else if codec = 2 then
    { codec := 2, channels := channels, sampleRate := sampleRate,
      bitsPerSample := 4, blockAlign := (alignField + 22) * channels }
  else
    let minBa := channels * 2
    let ba := if alignField ≥ minBa then alignField else minBa
    { codec := codec, channels := channels, sampleRate := sampleRate,
      bitsPerSample := bits0, blockAlign := ba }

theorem decodePackedWaveFormat_nonzero (packed : Nat) :
    let f := decodePackedWaveFormat packed
    f.channels ≥ 1 ∧ f.channels ≤ 7 ∧ f.sampleRate ≥ 1 ∧ f.blockAlign ≥ 1 := by
  unfold decodePackedWaveFormat
  have hch : (packed / 4) % 8 < 8 := Nat.mod_lt _ (by decide)
  dsimp only
  split
  · dsimp only
    by_cases h16 : (packed / 2147483648) % 2 = 1
    · simp only [h16, ↓reduceIte]
      split <;> (split <;> (split <;> omega))
    · simp only [h16, ↓reduceIte]
      split <;> (split <;> (split <;> omega))
  · split
    · dsimp only
      have hpos : (if (packed / 4) % 8 = 0 then 1 else (packed / 4) % 8) ≥ 1 := by split <;> omega
      have hmul : ((packed / 8388608) % 256 + 22) *
          (if (packed / 4) % 8 = 0 then 1 else (packed / 4) % 8) ≥ 22 := by
        have h1 : (packed / 8388608) % 256 + 22 ≥ 22 := by omega
        exact Nat.le_trans (by omega) (Nat.mul_le_mul h1 hpos)
      refine ⟨hpos, by split <;> omega, by split <;> omega, by omega⟩
    · dsimp only
      split <;> (split <;> (split <;> omega))

/-! ## 2. DirectMusic SMF Header, VLQ Bounds & RIFF Chunk Stepping Termination -/

def kMaxSmfTracks : Nat := 64

def validateSmfHeader (magic fileBytes hdrLen format numTracks division : Nat) : Bool :=
  decide (
    magic = kMthdMagic ∧
    fileBytes ≥ 14 ∧
    hdrLen ≥ 6 ∧
    8 + hdrLen ≤ fileBytes ∧
    format ≤ 2 ∧
    numTracks ≥ 1 ∧ numTracks ≤ kMaxSmfTracks ∧
    division ≥ 1 ∧ division < 32768)

theorem smfHeader_in_bounds (magic fileBytes hdrLen fmt tracks div : Nat)
    (hok : validateSmfHeader magic fileBytes hdrLen fmt tracks div = true) :
    8 + hdrLen ≤ fileBytes ∧ 1 ≤ tracks ∧ tracks ≤ kMaxSmfTracks ∧ 1 ≤ div ∧ div < 32768 := by
  unfold validateSmfHeader at hok
  simp only [decide_eq_true_eq] at hok
  omega

/-- Single step of RIFF chunk iteration (`scanDmsgChunks` / `parseRiffContent`).
    Returns `some (bodyStart, bodyLen, nextPos)` or `none` to stop. -/
structure RiffChunkStep where
  bodyStart : Nat
  bodyLen : Nat
  nextPos : Nat
  deriving DecidableEq, Repr

def stepRiffChunk (total pos chunkSize : Nat) : Option RiffChunkStep :=
  if pos + 8 > total then
    none
  else if chunkSize > total - (pos + 8) then
    none
  else
    let padded := ((chunkSize + 1) / 2) * 2
    let adv := 8 + padded
    let nextPos := if adv > total - pos then total else pos + adv
    some { bodyStart := pos + 8, bodyLen := chunkSize, nextPos := nextPos }

theorem riffStep_body_in_bounds (total pos chunkSize : Nat) (st : RiffChunkStep)
    (hok : stepRiffChunk total pos chunkSize = some st) :
    st.bodyStart + st.bodyLen ≤ total := by
  unfold stepRiffChunk at hok
  split at hok
  · cases hok
  · split at hok
    · cases hok
    · injection hok with hok; subst hok; dsimp; omega

/-- Strict monotonic progress guarantees termination of RIFF chunk scanning in ≤ `total / 8` steps. -/
theorem riffStep_strict_progress (total pos chunkSize : Nat) (st : RiffChunkStep)
    (hok : stepRiffChunk total pos chunkSize = some st) :
    pos < st.nextPos ∧ st.nextPos ≤ total := by
  unfold stepRiffChunk at hok
  split at hok
  · cases hok
  · split at hok
    · cases hok
    · injection hok with hok; subst hok
      dsimp only
      split <;> omega

/-- 4-byte SMF VLQ accumulator bound: 4 groups of 7 bits always stay strictly below `2^28`. -/
def vlqAccum (bytes : List Nat) : Option Nat :=
  let rec go (acc step : Nat) (bs : List Nat) : Option Nat :=
    if step ≥ 4 then none
    else
      match bs with
      | [] => none
      | b :: rest =>
        let nextAcc := acc * 128 + (b % 128)
        if b % 256 < 128 then some nextAcc
        else go nextAcc (step + 1) rest
  go 0 0 bytes

private theorem vlq_go_bound (acc step : Nat) (bs : List Nat) (out : Nat)
    (hacc : acc < 128 ^ step) (hok : vlqAccum.go acc step bs = some out) :
    out < 128 ^ 4 := by
  induction bs generalizing acc step with
  | nil =>
    unfold vlqAccum.go at hok
    split at hok <;> cases hok
  | cons b rest ih =>
    unfold vlqAccum.go at hok
    split at hok
    · cases hok
    · rename_i hlt
      dsimp only at hok
      have hmod : b % 128 < 128 := Nat.mod_lt b (by decide)
      have hnext : acc * 128 + b % 128 < 128 ^ (step + 1) := by
        rw [Nat.pow_succ]
        have h1 : (acc + 1) * 128 ≤ 128 ^ step * 128 := Nat.mul_le_mul_right 128 hacc
        omega
      split at hok
      · injection hok with hok; subst hok
        have hpow : 128 ^ (step + 1) ≤ 128 ^ 4 := Nat.pow_le_pow_right (by decide) (by omega)
        exact Nat.lt_of_lt_of_le hnext hpow
      · exact ih (acc * 128 + b % 128) (step + 1) hnext hok

theorem vlqAccum_bounded_28bit (bs : List Nat) (out : Nat)
    (hok : vlqAccum bs = some out) : out < 2 ^ 28 := by
  have h := vlq_go_bound 0 0 bs out (by decide) hok
  have heq : 128 ^ 4 = 2 ^ 28 := by decide
  omega

/-! ## 3. XAudio2 ADPCM & xWMA Codec Framing -/

def validateMsAdpcmConfig (channels blockAlign : Nat) : Bool :=
  decide (channels ≥ 1 ∧ channels ≤ 2 ∧ blockAlign ≥ channels * 7)

def msAdpcmDefaultSamplesPerBlock (channels blockAlign : Nat) : Nat :=
  if validateMsAdpcmConfig channels blockAlign then
    ((blockAlign - channels * 7) * 2) / channels + 2
  else
    0

theorem msAdpcm_config_safe (channels blockAlign : Nat)
    (hok : validateMsAdpcmConfig channels blockAlign = true) :
    channels ≥ 1 ∧ channels * 7 ≤ blockAlign ∧
    msAdpcmDefaultSamplesPerBlock channels blockAlign ≥ 2 := by
  unfold validateMsAdpcmConfig at hok
  simp only [decide_eq_true_eq] at hok
  refine ⟨hok.1, hok.2.2, ?_⟩
  unfold msAdpcmDefaultSamplesPerBlock
  have hv : validateMsAdpcmConfig channels blockAlign = true := by
    unfold validateMsAdpcmConfig; simp [hok]
  simp [hv]

def validateImaAdpcmConfig (channels blockAlign : Nat) : Bool :=
  decide (channels ≥ 1 ∧ channels ≤ 2 ∧ blockAlign ≥ channels * 4)

def imaAdpcmDefaultSamplesPerBlock (channels blockAlign : Nat) : Nat :=
  if validateImaAdpcmConfig channels blockAlign then
    ((blockAlign - channels * 4) * 2) / channels + 1
  else
    0

theorem imaAdpcm_config_safe (channels blockAlign : Nat)
    (hok : validateImaAdpcmConfig channels blockAlign = true) :
    channels ≥ 1 ∧ channels * 4 ≤ blockAlign ∧
    imaAdpcmDefaultSamplesPerBlock channels blockAlign ≥ 1 := by
  unfold validateImaAdpcmConfig at hok
  simp only [decide_eq_true_eq] at hok
  refine ⟨hok.1, hok.2.2, ?_⟩
  unfold imaAdpcmDefaultSamplesPerBlock
  have hv : validateImaAdpcmConfig channels blockAlign = true := by
    unfold validateImaAdpcmConfig; simp [hok]
  simp [hv]

def kWaveFormatWmaAudio2 : Nat := 0x0161
def kWaveFormatWmaAudio3 : Nat := 0x0162

def validateXwmaFormat (resolvedTag channels sampleRate blockAlign : Nat) : Bool :=
  decide (
    (resolvedTag = kWaveFormatWmaAudio2 ∨ resolvedTag = kWaveFormatWmaAudio3) ∧
    channels ≥ 1 ∧ channels ≤ 8 ∧
    sampleRate ≥ 1000 ∧ sampleRate ≤ 200000 ∧
    blockAlign ≥ 1)

theorem xwmaFormat_safe (tag ch sr ba : Nat)
    (hok : validateXwmaFormat tag ch sr ba = true) :
    1 ≤ ch ∧ ch ≤ 8 ∧ 1000 ≤ sr ∧ ba ≥ 1 := by
  unfold validateXwmaFormat at hok
  simp only [decide_eq_true_eq] at hok
  omega

/-- Flat POD projection of `stepRiffChunk` for direct C++23 `dxca_cpp_fn%` extraction. -/
structure RiffChunkStepFlat where
  valid : Bool
  bodyStart : Nat
  bodyLen : Nat
  nextPos : Nat
  deriving DecidableEq, Repr

def stepRiffChunkFlat (total pos chunkSize : Nat) : RiffChunkStepFlat :=
  if pos > total ∨ total - pos < 8 then
    { valid := false, bodyStart := 0, bodyLen := 0, nextPos := 0 }
  else
    let rem := total - (pos + 8)
    if chunkSize > rem then
      { valid := false, bodyStart := 0, bodyLen := 0, nextPos := 0 }
    else
      let padded := ((chunkSize + 1) / 2) * 2
      let adv := 8 + padded
      let nextPos := if adv > total - pos then total else pos + adv
      { valid := true, bodyStart := pos + 8, bodyLen := chunkSize, nextPos := nextPos }

theorem stepRiffChunkFlat_matches_stepRiffChunk (total pos chunkSize : Nat) :
    (stepRiffChunkFlat total pos chunkSize).valid = (stepRiffChunk total pos chunkSize).isSome := by
  unfold stepRiffChunkFlat stepRiffChunk
  by_cases h1 : pos + 8 > total
  · have h1' : pos > total ∨ total - pos < 8 := by omega
    simp [h1, h1']
  · have h1' : ¬(pos > total ∨ total - pos < 8) := by omega
    simp only [h1, h1', ↓reduceIte]
    by_cases h2 : chunkSize > total - (pos + 8)
    · simp [h2]
    · simp [h2]

end DxcaCore.AssetCodecs
