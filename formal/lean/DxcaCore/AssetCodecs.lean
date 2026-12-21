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

/-- Inverse encoder for XACT packed wave mini-format header (`XACT_WAVEBANKMINIWAVEFORMAT`).
    For ADPCM (`codec = 2`), encodes `alignField = (blockAlign / channels) - 22` so
    `decodePackedWaveFormat (encodePackedWaveFormat ...)` round-trips cleanly. -/
def encodePackedWaveFormat (codec channels sampleRate blockAlign : Nat) (is16Bit : Bool) : Nat :=
  let ch := if channels = 0 then 1 else if channels > 7 then 7 else channels
  let alignField :=
    if codec = 2 then
      let perCh := blockAlign / ch
      if perCh ≥ 22 then (perCh - 22) % 256 else 0
    else
      blockAlign % 256
  let bitsBit := if is16Bit then 2147483648 else 0
  (codec % 4) + (ch % 8) * 4 + (sampleRate % 262144) * 32 + (alignField % 256) * 8388608 + bitsBit

private theorem packed_div_mod (a q m : Nat) (hm : m > 0) (ha : a < m) :
    (a + q * m) / m = q ∧ (a + q * m) % m = a := by
  constructor
  · rw [Nat.add_mul_div_right _ _ hm, Nat.div_eq_of_lt ha, Nat.zero_add]
  · rw [Nat.add_mul_mod_self_right, Nat.mod_eq_of_lt ha]

private theorem unpack_packed_fields (c ch sr af b : Nat)
    (hc : c < 4) (hch : ch < 8) (hsr : sr < 262144) (haf : af < 256) (hb : b < 2) :
    let p := c + ch * 4 + sr * 32 + af * 8388608 + 2147483648 * b
    p % 4 = c ∧ (p / 4) % 8 = ch ∧ (p / 32) % 262144 = sr ∧
    (p / 8388608) % 256 = af ∧ (p / 2147483648) % 2 = b := by
  have h1 : c + ch * 4 + sr * 32 + af * 8388608 + 2147483648 * b =
      c + (ch + sr * 8 + af * 2097152 + 536870912 * b) * 4 := by omega
  have h2 : c + ch * 4 + sr * 32 + af * 8388608 + 2147483648 * b =
      (c + ch * 4) + (sr + af * 262144 + 67108864 * b) * 32 := by omega
  have h3 : c + ch * 4 + sr * 32 + af * 8388608 + 2147483648 * b =
      (c + ch * 4 + sr * 32) + (af + 256 * b) * 8388608 := by omega
  have h4 : c + ch * 4 + sr * 32 + af * 8388608 + 2147483648 * b =
      (c + ch * 4 + sr * 32 + af * 8388608) + b * 2147483648 := by omega
  have hc4 : (c + (ch + sr * 8 + af * 2097152 + 536870912 * b) * 4) / 4 =
      ch + (sr + af * 262144 + 67108864 * b) * 8 := by
    rw [(packed_div_mod c _ 4 (by omega) hc).1]; omega
  have hMod4 : (c + (ch + sr * 8 + af * 2097152 + 536870912 * b) * 4) % 4 = c :=
    (packed_div_mod c _ 4 (by omega) hc).2
  have hDiv32 : ((c + ch * 4) + (sr + af * 262144 + 67108864 * b) * 32) / 32 =
      sr + (af + 256 * b) * 262144 := by
    rw [(packed_div_mod (c + ch * 4) _ 32 (by omega) (by omega)).1]; omega
  have hDiv8M : ((c + ch * 4 + sr * 32) + (af + 256 * b) * 8388608) / 8388608 =
      af + 256 * b :=
    (packed_div_mod (c + ch * 4 + sr * 32) _ 8388608 (by omega) (by omega)).1
  have hDiv2G : ((c + ch * 4 + sr * 32 + af * 8388608) + b * 2147483648) / 2147483648 = b :=
    (packed_div_mod (c + ch * 4 + sr * 32 + af * 8388608) _ 2147483648 (by omega) (by omega)).1
  refine ⟨?_, ?_, ?_, ?_, ?_⟩
  · rw [h1]; exact hMod4
  · rw [h1, hc4]; exact (packed_div_mod ch _ 8 (by omega) hch).2
  · rw [h2, hDiv32]; exact (packed_div_mod sr _ 262144 (by omega) hsr).2
  · rw [h3, hDiv8M, Nat.mul_comm 256 b]; exact (packed_div_mod af b 256 (by omega) haf).2
  · rw [h4, hDiv2G, Nat.mod_eq_of_lt hb]

theorem encodePackedWaveFormat_roundtrip_pcm
    (channels sampleRate blockAlign : Nat) (is16 : Bool)
    (hch1 : 1 ≤ channels) (hch2 : channels ≤ 7)
    (hsr1 : 1 ≤ sampleRate) (hsr2 : sampleRate < 262144)
    (hba1 : 1 ≤ blockAlign) (hba2 : blockAlign < 256) :
    let f := decodePackedWaveFormat (encodePackedWaveFormat 0 channels sampleRate blockAlign is16)
    f.codec = 0 ∧ f.channels = channels ∧ f.sampleRate = sampleRate ∧
    f.blockAlign = blockAlign ∧ f.bitsPerSample = (if is16 then 16 else 8) := by
  have hch0 : channels ≠ 0 := by omega
  have hchgt : ¬(channels > 7) := by omega
  have hchM : channels % 8 = channels := Nat.mod_eq_of_lt (by omega)
  have hsrM : sampleRate % 262144 = sampleRate := Nat.mod_eq_of_lt hsr2
  have hbaM : blockAlign % 256 = blockAlign := Nat.mod_eq_of_lt hba2
  have hsr0 : sampleRate ≠ 0 := by omega
  have hba0 : blockAlign ≠ 0 := by omega
  have h02 : (0 : Nat) ≠ 2 := by omega
  cases is16
  · have hp : encodePackedWaveFormat 0 channels sampleRate blockAlign false =
        0 + channels * 4 + sampleRate * 32 + blockAlign * 8388608 + 2147483648 * 0 := by
      unfold encodePackedWaveFormat
      simp only [hch0, hchgt, h02, ↓reduceIte, Bool.false_eq_true, Nat.zero_mod, hchM, hsrM, hbaM,
                 Nat.mul_zero]
    have hu := unpack_packed_fields 0 channels sampleRate blockAlign 0
      (by omega) (by omega) hsr2 hba2 (by omega)
    dsimp only at hu
    have hf : decodePackedWaveFormat (encodePackedWaveFormat 0 channels sampleRate blockAlign false) =
        { codec := 0, channels := channels, sampleRate := sampleRate,
          bitsPerSample := 8, blockAlign := blockAlign } := by
      rw [hp]
      unfold decodePackedWaveFormat
      dsimp only
      rw [hu.1, hu.2.1, hu.2.2.1, hu.2.2.2.1, hu.2.2.2.2]
      simp only [hch0, hsr0, hba0, ↓reduceIte, Nat.zero_ne_one, ne_eq, not_false_eq_true]
    dsimp only
    rw [hf]
    simp
  · have hp : encodePackedWaveFormat 0 channels sampleRate blockAlign true =
        0 + channels * 4 + sampleRate * 32 + blockAlign * 8388608 + 2147483648 * 1 := by
      unfold encodePackedWaveFormat
      simp only [hch0, hchgt, h02, ↓reduceIte, Nat.zero_mod, hchM, hsrM, hbaM, Nat.mul_one]
    have hu := unpack_packed_fields 0 channels sampleRate blockAlign 1
      (by omega) (by omega) hsr2 hba2 (by omega)
    dsimp only at hu
    have hf : decodePackedWaveFormat (encodePackedWaveFormat 0 channels sampleRate blockAlign true) =
        { codec := 0, channels := channels, sampleRate := sampleRate,
          bitsPerSample := 16, blockAlign := blockAlign } := by
      rw [hp]
      unfold decodePackedWaveFormat
      dsimp only
      rw [hu.1, hu.2.1, hu.2.2.1, hu.2.2.2.1, hu.2.2.2.2]
      simp only [hch0, hsr0, hba0, ↓reduceIte, ne_eq, not_false_eq_true]
    dsimp only
    rw [hf]
    simp

theorem encodePackedWaveFormat_roundtrip_adpcm
    (channels sampleRate alignField : Nat)
    (hch1 : 1 ≤ channels) (hch2 : channels ≤ 7)
    (hsr1 : 1 ≤ sampleRate) (hsr2 : sampleRate < 262144)
    (haf : alignField < 256) :
    let ba := (alignField + 22) * channels
    let f := decodePackedWaveFormat (encodePackedWaveFormat 2 channels sampleRate ba false)
    f.codec = 2 ∧ f.channels = channels ∧ f.sampleRate = sampleRate ∧
    f.bitsPerSample = 4 ∧ f.blockAlign = ba := by
  have hch0 : channels ≠ 0 := by omega
  have hchgt : ¬(channels > 7) := by omega
  have hdiv : ((alignField + 22) * channels) / channels = alignField + 22 :=
    Nat.mul_div_cancel (alignField + 22) (by omega)
  have hge : alignField + 22 ≥ 22 := by omega
  have hsub : alignField + 22 - 22 = alignField := by omega
  have hchM : channels % 8 = channels := Nat.mod_eq_of_lt (by omega)
  have hsrM : sampleRate % 262144 = sampleRate := Nat.mod_eq_of_lt hsr2
  have hafM : alignField % 256 = alignField := Nat.mod_eq_of_lt haf
  have hsr0 : sampleRate ≠ 0 := by omega
  have h20 : (2 : Nat) ≠ 0 := by omega
  have hp : encodePackedWaveFormat 2 channels sampleRate ((alignField + 22) * channels) false =
      2 + channels * 4 + sampleRate * 32 + alignField * 8388608 + 2147483648 * 0 := by
    unfold encodePackedWaveFormat
    simp only [hch0, hchgt, ↓reduceIte, Bool.false_eq_true, hdiv, hge, hsub,
               hchM, hsrM, hafM, Nat.mul_zero]
  have hu := unpack_packed_fields 2 channels sampleRate alignField 0
    (by omega) (by omega) hsr2 haf (by omega)
  dsimp only at hu
  have hf : decodePackedWaveFormat (encodePackedWaveFormat 2 channels sampleRate ((alignField + 22) * channels) false) =
      { codec := 2, channels := channels, sampleRate := sampleRate,
        bitsPerSample := 4, blockAlign := (alignField + 22) * channels } := by
    rw [hp]
    unfold decodePackedWaveFormat
    dsimp only
    rw [hu.1, hu.2.1, hu.2.2.1, hu.2.2.2.1, hu.2.2.2.2]
    simp only [hch0, hsr0, h20, ↓reduceIte]
  dsimp only
  rw [hf]
  simp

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
