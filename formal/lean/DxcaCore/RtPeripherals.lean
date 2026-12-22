/-!
# RT Peripherals: HeadTracker SeqLock, Capture Ring Push & MIDI 1.0/SysEx Framing

Formal proofs covering the three remaining non-mixer RT/peripheral boundaries:
1. Single-writer SeqLock (`src/dxca/coreaudio/head_tracker_coremotion.mm`)
2. `AuhalCapture::pushCapturedPcm` split-copy wraparound & overrun accounting
   (`src/dxca/coreaudio/auhal_capture.cpp`, `wire_validate.hpp`)
3. MIDI 1.0 short-message length encoding (`CoreMidiOutput::encodeShortMsgBytes`)
   and multi-packet SysEx + interleaved real-time framing (`CoreMidiInput::ingestPacketList`)
-/

namespace DxcaCore.RtPeripherals

/-! ## 1. Single-Writer SeqLock (`HeadTracker`) -/

structure SeqLock (α : Type) where
  seq : Nat
  payload : α
  published : α
  deriving DecidableEq, Repr

def seqLockInit {α : Type} (init : α) : SeqLock α :=
  { seq := 0, payload := init, published := init }

def seqLockInv {α : Type} (st : SeqLock α) : Prop :=
  st.seq % 2 = 0 → st.payload = st.published

def seqBeginWrite {α : Type} (st : SeqLock α) : Option (SeqLock α) :=
  if st.seq % 2 = 0 then
    some { st with seq := st.seq + 1 }
  else
    none

def seqWritePayload {α : Type} (st : SeqLock α) (v : α) : Option (SeqLock α) :=
  if st.seq % 2 = 1 then
    some { st with payload := v }
  else
    none

def seqEndWrite {α : Type} (st : SeqLock α) : Option (SeqLock α) :=
  if st.seq % 2 = 1 then
    some { seq := st.seq + 1, payload := st.payload, published := st.payload }
  else
    none

/-- A reader attempt observes `(s0, observedPayload, s1)` and accepts iff `s0` is even and `s0 = s1`. -/
def seqReaderAccept {α : Type} (s0 s1 : Nat) (obs : α) : Option α :=
  if s0 % 2 = 0 ∧ s0 = s1 then some obs else none

theorem seqLockInit_inv {α : Type} (init : α) : seqLockInv (seqLockInit init) := by
  intro _; rfl

theorem seqBeginWrite_inv {α : Type} (st st' : SeqLock α)
    (h : seqBeginWrite st = some st') :
    seqLockInv st' ∧ st'.seq % 2 = 1 := by
  unfold seqBeginWrite at h
  split at h
  · rename_i heven
    cases h
    dsimp only [seqLockInv]
    refine ⟨?_, by omega⟩
    intro hodd
    omega
  · cases h

theorem seqWritePayload_inv {α : Type} (st st' : SeqLock α) (v : α)
    (h : seqWritePayload st v = some st') :
    seqLockInv st' ∧ st'.seq % 2 = 1 := by
  unfold seqWritePayload at h
  split at h
  · rename_i hodd
    cases h
    dsimp only [seqLockInv]
    refine ⟨?_, hodd⟩
    intro heven
    omega
  · cases h

theorem seqEndWrite_inv {α : Type} (st st' : SeqLock α)
    (h : seqEndWrite st = some st') :
    seqLockInv st' ∧ st'.seq % 2 = 0 ∧ st'.payload = st'.published := by
  unfold seqEndWrite at h
  split at h
  · rename_i hodd
    cases h
    dsimp only [seqLockInv]
    refine ⟨fun _ => rfl, by omega, rfl⟩
  · cases h

/-- If a reader samples an even sequence `s0` matching `s1` with no intervening write (`st.seq = s0`),
    the accepted payload equals the committed `published` snapshot (tear-free guarantee). -/
theorem seqReader_tear_free {α : Type} (st : SeqLock α) (hinv : seqLockInv st)
    (s0 s1 : Nat) (hs0 : s0 = st.seq) (val : α)
    (hacc : seqReaderAccept s0 s1 st.payload = some val) :
    val = st.published := by
  unfold seqReaderAccept at hacc
  split at hacc
  · rename_i hcond
    cases hacc
    rcases hcond with ⟨heven, _⟩
    rw [hs0] at heven
    exact hinv heven
  · cases hacc

/-- An odd sequence number (writer in progress) is never accepted by a reader. -/
theorem seqReader_rejects_odd {α : Type} (s0 s1 : Nat) (obs : α) (hodd : s0 % 2 = 1) :
    seqReaderAccept s0 s1 obs = none := by
  unfold seqReaderAccept
  split
  · rename_i hcond
    omega
  · rfl

/-! ## 2. Capture Ring Push Planner (`AuhalCapture::pushCapturedPcm`) -/

structure CapturePushPlan where
  srcSkip : Nat
  writeLen : Nat
  pos : Nat
  firstLen : Nat
  secondLen : Nat
  overrunDelta : Nat
  nextWriteOff : Nat
  deriving DecidableEq, Repr

def planCaptureRingPush (writeOff readOff capBytes byteSize : Nat) : Option CapturePushPlan :=
  if capBytes = 0 ∨ byteSize = 0 then
    none
  else
    let used := if writeOff ≥ readOff then writeOff - readOff else 0
    if byteSize > capBytes ∨ used + byteSize > capBytes then
      -- Strict SPSC drop-newest on full or oversize push: never overwrite unread PE bytes.
      some {
        srcSkip := 0
        writeLen := 0
        pos := writeOff % capBytes
        firstLen := 0
        secondLen := 0
        overrunDelta := 1
        nextWriteOff := writeOff
      }
    else
      let pos := writeOff % capBytes
      let availTail := capBytes - pos
      let first := if byteSize < availTail then byteSize else availTail
      some {
        srcSkip := 0
        writeLen := byteSize
        pos := pos
        firstLen := first
        secondLen := byteSize - first
        overrunDelta := 0
        nextWriteOff := writeOff + byteSize
      }

theorem capturePush_in_bounds (w r cap sz : Nat) (p : CapturePushPlan)
    (h : planCaptureRingPush w r cap sz = some p) :
    p.writeLen ≤ cap ∧
    p.pos < cap ∧
    p.pos + p.firstLen ≤ cap ∧
    p.secondLen ≤ cap ∧
    p.firstLen + p.secondLen = p.writeLen ∧
    p.nextWriteOff = w + p.writeLen := by
  unfold planCaptureRingPush at h
  split at h
  · cases h
  · rename_i hne
    have hcap : cap > 0 := by omega
    have hpos : w % cap < cap := Nat.mod_lt w hcap
    dsimp only at h
    by_cases hov : sz > cap ∨ (if w ≥ r then w - r else 0) + sz > cap
    · simp only [hov, ↓reduceIte] at h
      cases h
      dsimp only
      exact ⟨Nat.zero_le cap, hpos, by omega, Nat.zero_le cap, rfl, by omega⟩
    · simp only [hov, ↓reduceIte] at h
      cases h
      dsimp only
      by_cases hlt : sz < cap - w % cap
      · simp only [hlt, ↓reduceIte]
        refine ⟨by omega, hpos, by omega, by omega, by omega, trivial⟩
      · simp only [hlt, ↓reduceIte]
        refine ⟨by omega, hpos, by omega, by omega, by omega, trivial⟩

/-- Negative control: an oversized capture push (`sz > cap`) drops newest (`writeLen = 0`,
    `nextWriteOff = w`) and records `overrunDelta = 1` without overwriting unread ring bytes. -/
theorem capturePush_oversize_truncates_and_counts_overrun (w r cap sz : Nat)
    (hcap : cap > 0) (hgt : sz > cap) :
    ∃ p, planCaptureRingPush w r cap sz = some p ∧
      p.writeLen = 0 ∧ p.nextWriteOff = w ∧ p.overrunDelta = 1 := by
  unfold planCaptureRingPush
  have hne : ¬ (cap = 0 ∨ sz = 0) := by omega
  have hov : sz > cap ∨ (if w ≥ r then w - r else 0) + sz > cap := Or.inl hgt
  simp only [hne, ↓reduceIte, hov]
  exact ⟨_, rfl, rfl, rfl, rfl⟩

theorem capturePush_overrun_bounded (w r cap sz : Nat) (p : CapturePushPlan)
    (h : planCaptureRingPush w r cap sz = some p) :
    p.overrunDelta ≤ 1 := by
  unfold planCaptureRingPush at h
  split at h
  · cases h
  · dsimp only at h
    by_cases hov : sz > cap ∨ (if w ≥ r then w - r else 0) + sz > cap
    · simp only [hov, ↓reduceIte] at h; cases h; dsimp only; omega
    · simp only [hov, ↓reduceIte] at h; cases h; dsimp only; omega

/-- Core drop-newest safety theorem: whenever `r ≤ w` and a capture push writes bytes
    (`p.writeLen > 0`), unread bytes are never overwritten (`(w - r) + p.writeLen ≤ cap`). -/
theorem capturePush_preserves_unread (w r cap sz : Nat) (p : CapturePushPlan)
    (hle : r ≤ w) (h : planCaptureRingPush w r cap sz = some p) (hw : p.writeLen > 0) :
    (w - r) + p.writeLen ≤ cap := by
  unfold planCaptureRingPush at h
  split at h
  · cases h
  · dsimp only at h
    split at h
    · cases h
      simp at hw
    · rename_i hov
      cases h
      dsimp only
      omega

/-! ## 3. MIDI 1.0 Short Message Length & SysEx Framing -/

def kMidiInMaxSysExBytes : Nat := 256

def encodeMidiShortMsgLen (status : Nat) : Nat :=
  if status < 0x80 ∨ status = 0xF0 ∨ status = 0xF4 ∨ status = 0xF5 ∨ status = 0xF7 ∨ status ≥ 0x100 then
    0
  else if status = 0xF6 ∨ status ≥ 0xF8 then
    1
  else
    let hi := (status / 16) * 16
    if hi = 0xC0 ∨ hi = 0xD0 ∨ status = 0xF1 ∨ status = 0xF3 then
      2
    else
      3

theorem encodeMidiShortMsgLen_range (status : Nat) :
    encodeMidiShortMsgLen status ≤ 3 := by
  unfold encodeMidiShortMsgLen
  split
  · omega
  · split
    · omega
    · dsimp only
      split <;> omega

theorem encodeMidiShortMsgLen_rejects_data_and_sysex (status : Nat)
    (h : status < 0x80 ∨ status = 0xF0 ∨ status = 0xF4 ∨ status = 0xF5 ∨ status = 0xF7) :
    encodeMidiShortMsgLen status = 0 := by
  unfold encodeMidiShortMsgLen
  have hc : status < 0x80 ∨ status = 0xF0 ∨ status = 0xF4 ∨ status = 0xF5 ∨ status = 0xF7 ∨ status ≥ 0x100 := by omega
  simp [hc]

theorem encodeMidiShortMsgLen_realtime_one (status : Nat)
    (hlo : 0xF8 ≤ status) (hhi : status < 0x100) :
    encodeMidiShortMsgLen status = 1 := by
  unfold encodeMidiShortMsgLen
  have h1 : ¬ (status < 0x80 ∨ status = 0xF0 ∨ status = 0xF4 ∨ status = 0xF5 ∨ status = 0xF7 ∨ status ≥ 0x100) := by omega
  have h2 : status = 0xF6 ∨ status ≥ 0xF8 := by omega
  simp [h1, h2]

structure MidiSysExStep where
  nextInSysEx : Bool
  appendByte : Bool
  emitEvent : Bool
  nextAccumLen : Nat
  deriving DecidableEq, Repr

def stepMidiInSysEx (accumLen byte : Nat) : MidiSysExStep :=
  if byte ≥ 0xF8 then
    { nextInSysEx := true, appendByte := false, emitEvent := false, nextAccumLen := accumLen }
  else
    let canAppend := decide (accumLen < kMidiInMaxSysExBytes)
    let afterAppend := if canAppend then accumLen + 1 else accumLen
    if byte = 0xF7 then
      { nextInSysEx := false, appendByte := canAppend, emitEvent := true, nextAccumLen := 0 }
    else if byte ≥ 0x80 then
      { nextInSysEx := false, appendByte := false, emitEvent := true, nextAccumLen := 0 }
    else
      { nextInSysEx := true, appendByte := canAppend, emitEvent := false, nextAccumLen := afterAppend }

theorem midiSysEx_accum_bounded (accumLen byte : Nat)
    (h : accumLen ≤ kMidiInMaxSysExBytes) :
    (stepMidiInSysEx accumLen byte).nextAccumLen ≤ kMidiInMaxSysExBytes := by
  unfold stepMidiInSysEx kMidiInMaxSysExBytes at *
  split
  · exact h
  · dsimp only
    split
    · dsimp only; omega
    · split
      · dsimp only; omega
      · dsimp only
        by_cases hlt : accumLen < 256 <;> simp [hlt] <;> omega

theorem midiSysEx_realtime_preserves_state (accumLen byte : Nat) (hrt : byte ≥ 0xF8) :
    let r := stepMidiInSysEx accumLen byte
    r.nextInSysEx = true ∧ r.appendByte = false ∧ r.emitEvent = false ∧ r.nextAccumLen = accumLen := by
  unfold stepMidiInSysEx
  simp [hrt]

theorem midiSysEx_eox_emits_and_resets (accumLen : Nat) :
    let r := stepMidiInSysEx accumLen 0xF7
    r.nextInSysEx = false ∧ r.emitEvent = true ∧ r.nextAccumLen = 0 := by
  unfold stepMidiInSysEx
  simp

/-- Boolean SeqLock reader acceptance predicate for direct C++23 `dxca_cpp_fn%` extraction. -/
def seqReaderAcceptBool (s0 s1 : Nat) : Bool :=
  decide (s0 % 2 = 0 ∧ s0 = s1)

theorem seqReaderAcceptBool_matches (s0 s1 : Nat) :
    seqReaderAcceptBool s0 s1 = (seqReaderAccept s0 s1 ()).isSome := by
  unfold seqReaderAcceptBool seqReaderAccept
  by_cases h : s0 % 2 = 0 ∧ s0 = s1
  · rcases h with ⟨h1, rfl⟩
    simp [h1]
  · simp [h]

/-- Flat POD projection of `planCaptureRingPush` for direct C++23 `dxca_cpp_fn%` extraction. -/
structure CapturePushPlanFlat where
  valid : Bool
  srcSkip : Nat
  writeLen : Nat
  pos : Nat
  firstLen : Nat
  secondLen : Nat
  overrunDelta : Nat
  nextWriteOff : Nat
  deriving DecidableEq, Repr

def planCaptureRingPushFlat (writeOff readOff capBytes byteSize : Nat) : CapturePushPlanFlat :=
  if capBytes = 0 ∨ byteSize = 0 then
    { valid := false, srcSkip := 0, writeLen := 0, pos := 0,
      firstLen := 0, secondLen := 0, overrunDelta := 0, nextWriteOff := 0 }
  else
    let used := if writeOff ≥ readOff then writeOff - readOff else 0
    if byteSize > capBytes ∨ used + byteSize > capBytes then
      { valid := true
        srcSkip := 0
        writeLen := 0
        pos := writeOff % capBytes
        firstLen := 0
        secondLen := 0
        overrunDelta := 1
        nextWriteOff := writeOff }
    else
      let pos := writeOff % capBytes
      let availTail := capBytes - pos
      let first := if byteSize < availTail then byteSize else availTail
      { valid := true
        srcSkip := 0
        writeLen := byteSize
        pos := pos
        firstLen := first
        secondLen := byteSize - first
        overrunDelta := 0
        nextWriteOff := writeOff + byteSize }

def CapturePushPlanFlat.toOption (f : CapturePushPlanFlat) : Option CapturePushPlan :=
  if f.valid then
    some {
      srcSkip := f.srcSkip
      writeLen := f.writeLen
      pos := f.pos
      firstLen := f.firstLen
      secondLen := f.secondLen
      overrunDelta := f.overrunDelta
      nextWriteOff := f.nextWriteOff
    }
  else
    none

theorem planCaptureRingPushFlat_matches (w r cap sz : Nat) :
    (planCaptureRingPushFlat w r cap sz).toOption = planCaptureRingPush w r cap sz := by
  unfold planCaptureRingPushFlat planCaptureRingPush CapturePushPlanFlat.toOption
  by_cases hne : cap = 0 ∨ sz = 0
  · simp only [hne, ↓reduceIte]
    rfl
  · simp only [hne, ↓reduceIte]
    by_cases hov : sz > cap ∨ (if w ≥ r then w - r else 0) + sz > cap
    · simp only [hov, ↓reduceIte]
    · simp only [hov, ↓reduceIte]

theorem planCaptureRingPushFlat_preserves_unread (w r cap sz : Nat)
    (hle : r ≤ w) (hvalid : (planCaptureRingPushFlat w r cap sz).valid = true)
    (hw : (planCaptureRingPushFlat w r cap sz).writeLen > 0) :
    (w - r) + (planCaptureRingPushFlat w r cap sz).writeLen ≤ cap := by
  have hm := planCaptureRingPushFlat_matches w r cap sz
  unfold CapturePushPlanFlat.toOption at hm
  simp only [hvalid, ↓reduceIte] at hm
  exact capturePush_preserves_unread w r cap sz _ hle hm.symm hw

end DxcaCore.RtPeripherals
