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

/-! ## 5. Control-Ring Command Framing, EFX ID Bounds & Atomic Batch Drain Cutoff -/

/-- Exact control-ring command payload & voiceId validator mirroring `shared_planes.h`.
    Opcodes: 0=NOP, 1=SET_LISTENER(56), 2=BUFFER_DATA(24), 3=BUFFER_DELETE(8),
    4..5,9..12=VOICE_LIFECYCLE(0), 6=VOICE_SET_PARAMS(72), 7..8=VOICE_BUF(24),
    13=FLUSH_SYNC(8), 14=SET_GLOBAL_MODEL(24), 15=VOICE_SEEK(16),
    16=EFX_EFFECT_SET(64), 17=EFX_FILTER_SET(24), 18=EFX_SLOT_SET(16),
    19=VOICE_SET_EFX(128), 20=CAPTURE_CONTROL(16), 21=BUFFER_PATCH(24),
    22=BATCH_BEGIN(0), 23=BATCH_END(0). -/
def validateControlPacketPayload (opcode payloadBytes voiceId : Nat) : Bool :=
  let voiceOk := decide (1 ≤ voiceId ∧ voiceId < 256)
  if opcode = 0 then decide (payloadBytes ≤ 256 ∧ payloadBytes % 8 = 0)
  else if opcode = 1 then decide (payloadBytes = 56)
  else if opcode = 2 then decide (payloadBytes = 24)
  else if opcode = 3 then decide (payloadBytes = 8)
  else if opcode = 4 ∨ opcode = 5 ∨ opcode = 9 ∨ opcode = 10 ∨ opcode = 11 ∨ opcode = 12 then
    decide (payloadBytes = 0) && voiceOk
  else if opcode = 6 then decide (payloadBytes = 72) && voiceOk
  else if opcode = 7 ∨ opcode = 8 then decide (payloadBytes = 24) && voiceOk
  else if opcode = 13 then decide (payloadBytes = 8)
  else if opcode = 14 then decide (payloadBytes = 24)
  else if opcode = 15 then decide (payloadBytes = 16) && voiceOk
  else if opcode = 16 then decide (payloadBytes = 64)
  else if opcode = 17 then decide (payloadBytes = 24)
  else if opcode = 18 then decide (payloadBytes = 16)
  else if opcode = 19 then decide (payloadBytes = 128) && voiceOk
  else if opcode = 20 then decide (payloadBytes = 16)
  else if opcode = 21 then decide (payloadBytes = 24)
  else if opcode = 22 ∨ opcode = 23 then decide (payloadBytes = 0)
  else false

theorem controlPacket_accept_payload_bounded (opcode payloadBytes voiceId : Nat)
    (hok : validateControlPacketPayload opcode payloadBytes voiceId = true) :
    payloadBytes ≤ 256 ∧ payloadBytes % 8 = 0 := by
  unfold validateControlPacketPayload at hok
  dsimp only at hok
  by_cases h0 : opcode = 0
  · subst h0; simp at hok; exact hok
  by_cases h1 : opcode = 1
  · subst h1; simp at hok; omega
  by_cases h2 : opcode = 2
  · subst h2; simp at hok; omega
  by_cases h3 : opcode = 3
  · subst h3; simp at hok; omega
  by_cases h4 : opcode = 4 ∨ opcode = 5 ∨ opcode = 9 ∨ opcode = 10 ∨ opcode = 11 ∨ opcode = 12
  · simp only [h0, h1, h2, h3, h4, ↓reduceIte, Bool.and_eq_true, decide_eq_true_eq] at hok; omega
  by_cases h6 : opcode = 6
  · subst h6; simp at hok; omega
  by_cases h7 : opcode = 7 ∨ opcode = 8
  · simp only [h0, h1, h2, h3, h4, h6, h7, ↓reduceIte, Bool.and_eq_true, decide_eq_true_eq] at hok; omega
  by_cases h13 : opcode = 13
  · subst h13; simp at hok; omega
  by_cases h14 : opcode = 14
  · subst h14; simp at hok; omega
  by_cases h15 : opcode = 15
  · subst h15; simp at hok; omega
  by_cases h16 : opcode = 16
  · subst h16; simp at hok; omega
  by_cases h17 : opcode = 17
  · subst h17; simp at hok; omega
  by_cases h18 : opcode = 18
  · subst h18; simp at hok; omega
  by_cases h19 : opcode = 19
  · subst h19; simp at hok; omega
  by_cases h20 : opcode = 20
  · subst h20; simp at hok; omega
  by_cases h21 : opcode = 21
  · subst h21; simp at hok; omega
  by_cases h22 : opcode = 22 ∨ opcode = 23
  · simp only [h0, h1, h2, h3, h4, h6, h7, h13, h14, h15, h16, h17, h18, h19, h20, h21, h22,
               ↓reduceIte, decide_eq_true_eq] at hok; omega
  · simp only [h0, h1, h2, h3, h4, h6, h7, h13, h14, h15, h16, h17, h18, h19, h20, h21, h22,
               ↓reduceIte] at hok
    cases hok

theorem controlPacket_voice_efx_requires_valid_voice (payloadBytes voiceId : Nat)
    (hok : validateControlPacketPayload 19 payloadBytes voiceId = true) :
    payloadBytes = 128 ∧ 1 ≤ voiceId ∧ voiceId < 256 := by
  unfold validateControlPacketPayload at hok
  simp at hok
  exact ⟨hok.1, hok.2.1, hok.2.2⟩

/-- Bounds validator for EFX resource IDs in `MixerRt::applyCommand`:
    opcode 16 (`SetEfxEffect`): `id1 = effectId ∈ [1, 64)`
    opcode 17 (`SetEfxFilter`): `id1 = filterId ∈ [1, 64)`
    opcode 18 (`SetEfxSlot`):   `id1 = slotId ∈ [1, 18]`, `id2 = effectId < 64`. -/
def validateEfxCommandIds (opcode id1 id2 : Nat) : Bool :=
  if opcode = 16 then decide (1 ≤ id1 ∧ id1 < 64)
  else if opcode = 17 then decide (1 ≤ id1 ∧ id1 < 64)
  else if opcode = 18 then decide (1 ≤ id1 ∧ id1 ≤ 18 ∧ id2 < 64)
  else false

theorem efxCommandIds_effect_in_bounds (eid aux : Nat)
    (hok : validateEfxCommandIds 16 eid aux = true) :
    1 ≤ eid ∧ eid < 64 := by
  unfold validateEfxCommandIds at hok
  simpa [decide_eq_true_eq] using hok

theorem efxCommandIds_slot_in_bounds (sid eid : Nat)
    (hok : validateEfxCommandIds 18 sid eid = true) :
    1 ≤ sid ∧ sid ≤ 18 ∧ eid < 64 := by
  unfold validateEfxCommandIds at hok
  simpa [decide_eq_true_eq] using hok

/-- Bounds validator for all direct & 4x aux send slot/filter IDs on a `VoiceSetEfx` command. -/
def validateVoiceEfxSlots
    (directFlt auxS0 auxS1 auxS2 auxS3 auxF0 auxF1 auxF2 auxF3 : Nat) : Bool :=
  decide (
    directFlt < 64 ∧
    auxS0 ≤ 18 ∧ auxS1 ≤ 18 ∧ auxS2 ≤ 18 ∧ auxS3 ≤ 18 ∧
    auxF0 < 64 ∧ auxF1 < 64 ∧ auxF2 < 64 ∧ auxF3 < 64)

theorem voiceEfxSlots_accept_in_bounds
    (d s0 s1 s2 s3 f0 f1 f2 f3 : Nat)
    (hok : validateVoiceEfxSlots d s0 s1 s2 s3 f0 f1 f2 f3 = true) :
    d < 64 ∧ s0 ≤ 18 ∧ s1 ≤ 18 ∧ s2 ≤ 18 ∧ s3 ≤ 18 ∧
    f0 < 64 ∧ f1 < 64 ∧ f2 < 64 ∧ f3 < 64 := by
  unfold validateVoiceEfxSlots at hok
  simpa [decide_eq_true_eq] using hok

/-- Atomic batch-boundary drain cutoff for `MixerRt::renderBlock`:
    - When `openBatchDepth = 0`, all `pendingCount` commands are complete and drained.
    - When `openBatchDepth > 0` (mid-batch) and `pendingCount < cap / 2`, only drain up to
      `min lastSafeCount pendingCount` so IOProc NEVER renders a torn half-committed batch.
    - When `pendingCount ≥ cap / 2` (ring saturation guard), force-drain all `pendingCount`
      so an orphaned/unclosed batch can never deadlock the ring. -/
def planBatchSafeDrainCount (pendingCount lastSafeCount openBatchDepth cap : Nat) : Nat :=
  let safe := min lastSafeCount pendingCount
  if openBatchDepth = 0 then pendingCount
  else if pendingCount * 2 ≥ cap then pendingCount
  else safe

theorem planBatchSafeDrainCount_le_pending (pending lastSafe depth cap : Nat) :
    planBatchSafeDrainCount pending lastSafe depth cap ≤ pending := by
  unfold planBatchSafeDrainCount
  split
  · exact Nat.le_refl _
  · split
    · exact Nat.le_refl _
    · exact Nat.min_le_right _ _

theorem planBatchSafeDrainCount_no_torn_when_not_full
    (pending lastSafe depth cap : Nat)
    (hopen : depth > 0) (hnotfull : pending * 2 < cap) (hle : lastSafe ≤ pending) :
    planBatchSafeDrainCount pending lastSafe depth cap = lastSafe := by
  unfold planBatchSafeDrainCount
  have hne : depth ≠ 0 := by omega
  have hge : ¬ (pending * 2 ≥ cap) := by omega
  simp [hne, hge, Nat.min_eq_left hle]

theorem planBatchSafeDrainCount_liveness_on_half_full
    (pending lastSafe depth cap : Nat)
    (hfull : pending * 2 ≥ cap) :
    planBatchSafeDrainCount pending lastSafe depth cap = pending := by
  unfold planBatchSafeDrainCount
  dsimp only
  split
  · rfl
  · rfl

theorem planBatchSafeDrainCount_closed_drains_all (pending lastSafe cap : Nat) :
    planBatchSafeDrainCount pending lastSafe 0 cap = pending := by
  unfold planBatchSafeDrainCount
  simp

end DxcaCore.WireValidate
