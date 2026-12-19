/-!
# Cross-Boundary Binary Header & Framing Validators

Proves bounds-safety and overflow freedom for every untrusted PE/IPC/asset
binary boundary in `dxca`:
1. `DXHR` v1 & v2 custom HRIR dataset headers (`src/dxca/runtime/hrir_loader.hpp`)
2. `DTTS` v1 TTS IPC response framing (`src/dxca/coreaudio/macos_tts.cpp`)
3. `DHTR` v1 Head-Tracking IPC datagram framing (`src/dxca/coreaudio/head_tracker_coremotion.mm`)
4. `XACT` WaveBank (`WBND`) header segments & wave entry PCM slices (`src/xact/xact_core.hpp`)
-/

namespace DxcaCore.WireValidate

/-! ## 1. DXHR v1 & v2 HRIR Table Validation -/

def kDxhrMagic : Nat := 0x52485844 -- "DXHR" little-endian
def kDxhrMaxFileBytes : Nat := 4 * 1024 * 1024
def kDxhrV1HeaderBytes : Nat := 20
def kDxhrV1AzBins : Nat := 24
def kDxhrV1ElBins : Nat := 5
def kDxhrV1Taps : Nat := 32

def dxhrV1RequiredBytes (azBins elBins taps : Nat) : Nat :=
  kDxhrV1HeaderBytes + azBins * elBins * (2 + 2 * taps * 4)

def validateDxhrV1Header (magic fileBytes azBins elBins taps : Nat) : Bool :=
  decide (
    magic = kDxhrMagic ∧
    fileBytes ≥ kDxhrV1HeaderBytes ∧
    fileBytes ≤ kDxhrMaxFileBytes ∧
    azBins = kDxhrV1AzBins ∧
    elBins = kDxhrV1ElBins ∧
    taps = kDxhrV1Taps ∧
    fileBytes ≥ dxhrV1RequiredBytes azBins elBins taps)

theorem dxhrV1_accept_in_bounds (magic fileBytes azBins elBins taps : Nat)
    (hok : validateDxhrV1Header magic fileBytes azBins elBins taps = true) :
    dxhrV1RequiredBytes azBins elBins taps = 30980 ∧
    30980 ≤ fileBytes ∧
    fileBytes ≤ kDxhrMaxFileBytes := by
  unfold validateDxhrV1Header at hok
  simp only [decide_eq_true_eq] at hok
  rcases hok with ⟨_, _, hmax, haz, hel, htaps, hneed⟩
  subst haz; subst hel; subst htaps
  exact ⟨by decide, by simpa [dxhrV1RequiredBytes, kDxhrV1HeaderBytes, kDxhrV1AzBins,
    kDxhrV1ElBins, kDxhrV1Taps] using hneed, hmax⟩

theorem dxhrV1_reject_truncated (magic fileBytes azBins elBins taps : Nat)
    (htrunc : fileBytes < 30980) :
    validateDxhrV1Header magic fileBytes azBins elBins taps = false := by
  unfold validateDxhrV1Header
  simp only [decide_eq_false_iff_not]
  intro ⟨_, _, _, haz, hel, htaps, hneed⟩
  subst haz; subst hel; subst htaps
  have hreq : dxhrV1RequiredBytes kDxhrV1AzBins kDxhrV1ElBins kDxhrV1Taps = 30980 := by decide
  omega

/-- DXHR v2 spec'd header (48-byte header, up to 360x181 bins, 32/64/128 taps, <= 16 MiB). -/
def kDxhrV2HeaderBytes : Nat := 48
def kDxhrV2MaxFileBytes : Nat := 16 * 1024 * 1024

def dxhrV2RequiredBytes (azBins elBins taps : Nat) : Nat :=
  kDxhrV2HeaderBytes + azBins * elBins * (4 + 2 * taps * 4)

def validateDxhrV2Header (magic version fileBytes sampleRate azBins elBins taps : Nat) : Bool :=
  decide (
    magic = kDxhrMagic ∧
    version = 2 ∧
    fileBytes ≥ kDxhrV2HeaderBytes ∧
    fileBytes ≤ kDxhrV2MaxFileBytes ∧
    sampleRate ≥ 8000 ∧ sampleRate ≤ 192000 ∧
    azBins ≥ 1 ∧ azBins ≤ 360 ∧
    elBins ≥ 1 ∧ elBins ≤ 181 ∧
    (taps = 32 ∨ taps = 64 ∨ taps = 128) ∧
    fileBytes ≥ dxhrV2RequiredBytes azBins elBins taps)

theorem dxhrV2_accept_in_bounds (magic version fileBytes sr az el taps : Nat)
    (hok : validateDxhrV2Header magic version fileBytes sr az el taps = true) :
    dxhrV2RequiredBytes az el taps ≤ fileBytes ∧
    fileBytes ≤ kDxhrV2MaxFileBytes ∧
    dxhrV2RequiredBytes az el taps < 2 ^ 32 := by
  unfold validateDxhrV2Header at hok
  simp only [decide_eq_true_eq] at hok
  rcases hok with ⟨_, _, _, hmax, _, _, _, _, _, _, _, hneed⟩
  refine ⟨hneed, hmax, ?_⟩
  have hcap : kDxhrV2MaxFileBytes < 2 ^ 32 := by decide
  omega

/-! ## 2. DTTS v1 TTS IPC Response Framing -/

def kDttsMagic : Nat := 0x53545444 -- "DTTS" little-endian
def kDttsVersion : Nat := 1
def kDttsResponseHeaderBytes : Nat := 20
def kDttsMaxPayloadBytes : Nat := 32 * 1024 * 1024

def validateDttsResponseHeader (magic version status payloadBytes : Nat) : Bool :=
  decide (
    magic = kDttsMagic ∧
    version = kDttsVersion ∧
    status = 0 ∧
    payloadBytes ≤ kDttsMaxPayloadBytes)

theorem dtts_accept_bounded (magic version status payloadBytes : Nat)
    (hok : validateDttsResponseHeader magic version status payloadBytes = true) :
    kDttsResponseHeaderBytes + payloadBytes ≤ kDttsResponseHeaderBytes + kDttsMaxPayloadBytes ∧
    kDttsResponseHeaderBytes + payloadBytes < 2 ^ 32 := by
  unfold validateDttsResponseHeader at hok
  simp only [decide_eq_true_eq] at hok
  have hmax : kDttsResponseHeaderBytes + kDttsMaxPayloadBytes < 2 ^ 32 := by decide
  omega

theorem dtts_reject_oversize (magic version status payloadBytes : Nat)
    (hover : payloadBytes > kDttsMaxPayloadBytes) :
    validateDttsResponseHeader magic version status payloadBytes = false := by
  unfold validateDttsResponseHeader
  simp only [decide_eq_false_iff_not]
  omega

/-! ## 3. DHTR v1 Head-Tracking IPC Datagram Framing -/

def kDhtrMagic : Nat := 0x52544844 -- "DHTR" little-endian
def kDhtrVersion : Nat := 1
def kDhtrMinBytes : Nat := 24

inductive DhtrAction where
  | reject
  | orientation
  | recenter
  deriving DecidableEq, Repr

def validateDhtrDatagramHeader (datagramLen magic version flags : Nat) : DhtrAction :=
  if datagramLen < kDhtrMinBytes ∨ magic ≠ kDhtrMagic ∨ version ≠ kDhtrVersion then
    .reject
  else if flags = 1 then
    .recenter
  else if flags = 0 then
    .orientation
  else
    .reject

theorem dhtr_reject_short (datagramLen magic version flags : Nat)
    (hshort : datagramLen < kDhtrMinBytes) :
    validateDhtrDatagramHeader datagramLen magic version flags = .reject := by
  unfold validateDhtrDatagramHeader
  simp [hshort]

theorem dhtr_accept_valid_len (datagramLen magic version flags : Nat)
    (hact : validateDhtrDatagramHeader datagramLen magic version flags ≠ .reject) :
    datagramLen ≥ kDhtrMinBytes ∧ magic = kDhtrMagic ∧ version = kDhtrVersion ∧
    (flags = 0 ∨ flags = 1) := by
  unfold validateDhtrDatagramHeader at hact
  split at hact
  · exact absurd rfl hact
  · rename_i hok
    split at hact
    · rename_i hf1; exact ⟨by omega, by omega, by omega, Or.inr hf1⟩
    · split at hact
      · rename_i _ hf0; exact ⟨by omega, by omega, by omega, Or.inl hf0⟩
      · exact absurd rfl hact

/-! ## 4. XACT WaveBank (WBND) Header & Wave Entry Slice Validation -/

def kWbndMagic : Nat := 0x444E4257 -- "WBND" little-endian
def kWbndMinBytes : Nat := 52
def kWbndMaxEntries : Nat := 65536

def wbndSegBase (version : Nat) : Nat :=
  if version ≥ 42 then 12 else 8

def wbndEntryStride (compactFormat : Bool) (elemMetaSize : Nat) : Nat :=
  if compactFormat then 4 else if elemMetaSize ≥ 24 then elemMetaSize else 24

def validateWaveBankHeader
    (magic version fileBytes
     bankDataOff bankDataLen
     entryMetaOff entryMetaLen
     waveDataOff waveDataLen
     entryCount elemMetaSize : Nat)
    (compactFormat : Bool) : Bool :=
  let segBase := wbndSegBase version
  let stride := wbndEntryStride compactFormat elemMetaSize
  let metaNeeded := entryCount * stride
  decide (
    magic = kWbndMagic ∧
    fileBytes ≥ kWbndMinBytes ∧
    version ≥ 40 ∧ version ≤ 64 ∧
    segBase + 40 ≤ fileBytes ∧
    bankDataLen ≥ 80 ∧
    bankDataOff + bankDataLen ≤ fileBytes ∧
    waveDataOff + waveDataLen ≤ fileBytes ∧
    entryCount ≤ kWbndMaxEntries ∧
    entryMetaOff + metaNeeded ≤ fileBytes ∧
    metaNeeded ≤ entryMetaLen)

theorem wbnd_accept_segments_in_bounds
    (magic version fileBytes
     bankDataOff bankDataLen
     entryMetaOff entryMetaLen
     waveDataOff waveDataLen
     entryCount elemMetaSize : Nat)
    (compactFormat : Bool)
    (hok : validateWaveBankHeader magic version fileBytes
      bankDataOff bankDataLen entryMetaOff entryMetaLen
      waveDataOff waveDataLen entryCount elemMetaSize compactFormat = true) :
    bankDataOff + 80 ≤ fileBytes ∧
    waveDataOff + waveDataLen ≤ fileBytes ∧
    entryMetaOff + entryCount * wbndEntryStride compactFormat elemMetaSize ≤ fileBytes := by
  unfold validateWaveBankHeader at hok
  simp only [decide_eq_true_eq] at hok
  rcases hok with ⟨_, _, _, _, _, hblen, hboob, hwoob, _, hmoob, _⟩
  exact ⟨by omega, hwoob, hmoob⟩

def validateWaveEntrySlice (fileBytes waveDataBaseOff playOffset playLength : Nat) : Bool :=
  decide (playLength > 0 ∧ waveDataBaseOff + playOffset + playLength ≤ fileBytes)

theorem wbnd_entry_slice_in_bounds (fileBytes baseOff playOff playLen : Nat)
    (hok : validateWaveEntrySlice fileBytes baseOff playOff playLen = true) :
    playLen > 0 ∧ baseOff + playOff + playLen ≤ fileBytes := by
  unfold validateWaveEntrySlice at hok
  simpa [decide_eq_true_eq] using hok

/-- Safe 64-bit entry-name slice check fixing potential 32-bit `(i + 1) * elemNameSize` wrap. -/
def validateWaveEntryNameSlice
    (fileBytes entryNamesOff entryNamesLen elemNameSize idx : Nat) : Bool :=
  decide (
    elemNameSize > 0 ∧
    entryNamesOff + (idx + 1) * elemNameSize ≤ fileBytes ∧
    (idx + 1) * elemNameSize ≤ entryNamesLen)

theorem wbnd_entry_name_slice_in_bounds
    (fileBytes namesOff namesLen elemSize idx : Nat)
    (hok : validateWaveEntryNameSlice fileBytes namesOff namesLen elemSize idx = true) :
    namesOff + idx * elemSize + elemSize ≤ fileBytes := by
  unfold validateWaveEntryNameSlice at hok
  simp only [decide_eq_true_eq] at hok
  have hmul : (idx + 1) * elemSize = idx * elemSize + elemSize := Nat.succ_mul idx elemSize
  omega

end DxcaCore.WireValidate
