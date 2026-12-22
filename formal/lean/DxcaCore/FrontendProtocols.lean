/-!
# Unbounded Frontend Protocols: WASAPI, ASIO, CoreMIDI In & WinMM (`DxcaCore.FrontendProtocols`)

Covers:
1. `WasapiEventRing` + `hnsToFrames` / `framesToHns` / `computeWasapiPaddingFrames`
2. `AsioDoubleBufferPump` + `encodeSplit64` / `decodeSplit64` / `clampBufferFrames`
3. `MidiInFifo`
4. `boundedOutCopyBytes`, `selectWinmmCapsWriteFlat`, `validateWaveFormatEx`.

DirectSound COM/cursor/coop guards, X3DAudio flag constants, XAudio2 loop/bus
planning, and AVRT pacing live in `DxcaCore.FrontendGuards`.
-/

namespace DxcaCore.FrontendProtocols

/-! ## 1. Unbounded `WasapiEventRing` & Time/Padding Arithmetic -/

def kHnsPerSecond : Nat := 10000000
def kU32Max : Nat := 4294967295
def kI64Max : Nat := 9223372036854775807
def kU64Max : Nat := 18446744073709551615

def hnsToFrames (hns sampleRate : Nat) : Nat :=
  if hns = 0 ∨ sampleRate = 0 then
    0
  else
    let wholeSec := hns / kHnsPerSecond
    let remHns := hns % kHnsPerSecond
    let wholeFrames := wholeSec * sampleRate
    let remFrames := (remHns * sampleRate + (kHnsPerSecond - 1)) / kHnsPerSecond
    let total := wholeFrames + remFrames
    if total > kU32Max then kU32Max else total

/-- Overflow-guarded 64-bit equivalent of `hnsToFrames` extracted directly to C++23. -/
def hnsToFramesSafe (hns sampleRate : Nat) : Nat :=
  if hns = 0 ∨ sampleRate = 0 then
    0
  else
    let wholeSec := hns / kHnsPerSecond
    let remHns := hns % kHnsPerSecond
    if wholeSec > kU64Max / sampleRate then
      kU32Max
    else
      let wholeFrames := wholeSec * sampleRate
      let remFrames := (remHns * sampleRate + (kHnsPerSecond - 1)) / kHnsPerSecond
      if wholeFrames > kU64Max - remFrames then
        kU32Max
      else
        let total := wholeFrames + remFrames
        if total > kU32Max then kU32Max else total

def framesToHns (frames sampleRate : Nat) : Nat :=
  if frames = 0 ∨ sampleRate = 0 then
    0
  else
    let wholeSec := frames / sampleRate
    let remFrames := frames % sampleRate
    let wholeHns := wholeSec * kHnsPerSecond
    let remHns := (remFrames * kHnsPerSecond) / sampleRate
    let total := wholeHns + remHns
    if total > kI64Max then kI64Max else total

/-- Overflow-guarded 64-bit equivalent of `framesToHns` extracted directly to C++23. -/
def framesToHnsSafe (frames sampleRate : Nat) : Nat :=
  if frames = 0 ∨ sampleRate = 0 then
    0
  else
    let wholeSec := frames / sampleRate
    let remFrames := frames % sampleRate
    if wholeSec > kI64Max / kHnsPerSecond then
      kI64Max
    else
      let wholeHns := wholeSec * kHnsPerSecond
      let remHns := (remFrames * kHnsPerSecond) / sampleRate
      if wholeHns > kI64Max - remHns then
        kI64Max
      else
        wholeHns + remHns

def computeWasapiPaddingFrames (writtenFrames playedFrames bufferFrames : Nat) : Nat :=
  if bufferFrames = 0 ∨ writtenFrames ≤ playedFrames then
    0
  else
    let diff := writtenFrames - playedFrames
    if diff ≤ bufferFrames then diff else bufferFrames

theorem wasapiPadding_bounded (written played buf : Nat) :
    computeWasapiPaddingFrames written played buf ≤ buf := by
  unfold computeWasapiPaddingFrames
  split
  · exact Nat.zero_le buf
  · dsimp only; split <;> omega

theorem wasapiPadding_zero_when_le (written played buf : Nat) (hle : written ≤ played) :
    computeWasapiPaddingFrames written played buf = 0 := by
  unfold computeWasapiPaddingFrames
  simp [hle]

/-- Negative control: lock-time underrun (`written < played`) clamps padding to `0` rather than
    underflowing or exceeding `buf`. -/
theorem wasapiPadding_underrun_never_underflows (written played buf : Nat)
    (hlt : written < played) :
    computeWasapiPaddingFrames written played buf = 0 ∧
    computeWasapiPaddingFrames written played buf ≤ buf :=
  ⟨wasapiPadding_zero_when_le written played buf (Nat.le_of_lt hlt),
   wasapiPadding_bounded written played buf⟩

theorem hnsToFrames_bounded (hns sr : Nat) : hnsToFrames hns sr ≤ kU32Max := by
  unfold hnsToFrames
  split
  · exact Nat.zero_le _
  · dsimp only; split <;> omega

theorem framesToHns_bounded (frames sr : Nat) : framesToHns frames sr ≤ kI64Max := by
  unfold framesToHns
  split
  · exact Nat.zero_le _
  · dsimp only; split <;> omega

theorem hnsToFramesSafe_eq (hns sr : Nat) : hnsToFramesSafe hns sr = hnsToFrames hns sr := by
  unfold hnsToFramesSafe hnsToFrames
  split
  · rfl
  · rename_i hne
    have hsrPos : 0 < sr := by omega
    dsimp only
    by_cases h1 : hns / kHnsPerSecond > kU64Max / sr
    · simp only [h1, ↓reduceIte]
      have hmul : kU64Max < (hns / kHnsPerSecond) * sr := by
        have hle : kU64Max / sr + 1 ≤ hns / kHnsPerSecond := h1
        have hstep := Nat.mul_le_mul_right sr hle
        have hdiv : (kU64Max / sr + 1) * sr > kU64Max := by
          have := Nat.div_add_mod kU64Max sr
          have hmod := Nat.mod_lt kU64Max hsrPos
          rw [Nat.add_mul, Nat.one_mul, Nat.mul_comm (kU64Max / sr) sr]
          omega
        omega
      have hgt : kU32Max < (hns / kHnsPerSecond) * sr +
          (hns % kHnsPerSecond * sr + (kHnsPerSecond - 1)) / kHnsPerSecond := by
        have h32 : kU32Max < kU64Max := by decide
        exact Nat.lt_of_lt_of_le (Nat.lt_trans h32 hmul) (Nat.le_add_right _ _)
      simp [hgt]
    · simp only [h1, ↓reduceIte]
      by_cases h2 : (hns / kHnsPerSecond) * sr >
          kU64Max - (hns % kHnsPerSecond * sr + (kHnsPerSecond - 1)) / kHnsPerSecond
      · simp only [h2, ↓reduceIte]
        have hgt : kU32Max < (hns / kHnsPerSecond) * sr +
            (hns % kHnsPerSecond * sr + (kHnsPerSecond - 1)) / kHnsPerSecond := by
          have hsum : kU64Max < (hns / kHnsPerSecond) * sr +
              (hns % kHnsPerSecond * sr + (kHnsPerSecond - 1)) / kHnsPerSecond := by omega
          have h32 : kU32Max < kU64Max := by decide
          exact Nat.lt_trans h32 hsum
        simp [hgt]
      · simp only [h2, ↓reduceIte]

theorem framesToHnsSafe_eq (frames sr : Nat) : framesToHnsSafe frames sr = framesToHns frames sr := by
  unfold framesToHnsSafe framesToHns
  split
  · rfl
  · rename_i hne
    have hsrPos : 0 < sr := by omega
    dsimp only
    by_cases h1 : frames / sr > kI64Max / kHnsPerSecond
    · simp only [h1, ↓reduceIte]
      have hmul : kI64Max < (frames / sr) * kHnsPerSecond := by
        have hle : kI64Max / kHnsPerSecond + 1 ≤ frames / sr := h1
        have hstep := Nat.mul_le_mul_right kHnsPerSecond hle
        have hdiv : (kI64Max / kHnsPerSecond + 1) * kHnsPerSecond > kI64Max := by
          decide
        omega
      have hgt : kI64Max < (frames / sr) * kHnsPerSecond + (frames % sr * kHnsPerSecond) / sr :=
        Nat.lt_of_lt_of_le hmul (Nat.le_add_right _ _)
      simp [hgt]
    · simp only [h1, ↓reduceIte]
      have hremLt : (frames % sr * kHnsPerSecond) / sr < kHnsPerSecond := by
        have hmod : frames % sr < sr := Nat.mod_lt frames hsrPos
        have hmulLt : frames % sr * kHnsPerSecond < sr * kHnsPerSecond :=
          Nat.mul_lt_mul_of_pos_right hmod (by decide : 0 < kHnsPerSecond)
        exact Nat.div_lt_of_lt_mul hmulLt
      have hremLeMax : (frames % sr * kHnsPerSecond) / sr ≤ kI64Max := by
        have h10m : kHnsPerSecond ≤ kI64Max := by decide
        omega
      by_cases h2 : (frames / sr) * kHnsPerSecond > kI64Max - (frames % sr * kHnsPerSecond) / sr
      · simp only [h2, ↓reduceIte]
        have hgt : kI64Max < (frames / sr) * kHnsPerSecond + (frames % sr * kHnsPerSecond) / sr := by
          omega
        simp [hgt]
      · simp only [h2, ↓reduceIte]
        have hle : ¬ (kI64Max < (frames / sr) * kHnsPerSecond + (frames % sr * kHnsPerSecond) / sr) := by
          omega
        simp [hle]

structure WasapiState where
  bufferFrames : Nat
  maxTotal : Nat
  written : Nat
  played : Nat
  running : Bool
  eventSignaled : Bool
  eventsSignaled : Nat
  deriving DecidableEq, Repr

def wasapiInit (bufFrames maxTotal : Nat) : WasapiState :=
  { bufferFrames := bufFrames
    maxTotal := maxTotal
    written := 0
    played := 0
    running := false
    eventSignaled := false
    eventsSignaled := 0 }

def WasapiInv (s : WasapiState) : Prop :=
  s.played ≤ s.written ∧ s.written - s.played ≤ s.bufferFrames

def wasapiStart (s : WasapiState) : Option WasapiState :=
  if s.running then none else some { s with running := true }

def wasapiStop (s : WasapiState) : Option WasapiState :=
  if !s.running then none else some { s with running := false }

def wasapiRewind (s : WasapiState) : Option WasapiState :=
  if s.running then none
  else some { s with written := 0, played := 0, eventSignaled := false }

def wasapiWrite (s : WasapiState) : Option WasapiState :=
  if s.written ≥ s.maxTotal ∨ s.written < s.played ∨ s.written - s.played ≥ s.bufferFrames then
    none
  else
    some { s with written := s.written + 1 }

def wasapiAdvancePlay (s : WasapiState) : Option WasapiState :=
  if !s.running ∨ s.played ≥ s.maxTotal then
    none
  else
    let nextPlayed := s.played + 1
    let nextWritten := if nextPlayed > s.written then nextPlayed else s.written
    some { s with
      played := nextPlayed
      written := nextWritten
      eventSignaled := true
      eventsSignaled := s.eventsSignaled + 1 }

def wasapiConsumeEvent (s : WasapiState) : Option WasapiState :=
  if !s.eventSignaled then none else some { s with eventSignaled := false }

theorem wasapiInit_inv (buf maxTotal : Nat) : WasapiInv (wasapiInit buf maxTotal) :=
  ⟨Nat.le_refl 0, Nat.zero_le buf⟩

theorem wasapiStart_inv (s s' : WasapiState) (h : WasapiInv s)
    (hstep : wasapiStart s = some s') : WasapiInv s' := by
  unfold wasapiStart at hstep; split at hstep
  · cases hstep
  · injection hstep with hstep; subst hstep; exact h

theorem wasapiStop_inv (s s' : WasapiState) (h : WasapiInv s)
    (hstep : wasapiStop s = some s') : WasapiInv s' := by
  unfold wasapiStop at hstep; split at hstep
  · cases hstep
  · injection hstep with hstep; subst hstep; exact h

theorem wasapiRewind_inv (s s' : WasapiState) (_h : WasapiInv s)
    (hstep : wasapiRewind s = some s') : WasapiInv s' := by
  unfold wasapiRewind at hstep; split at hstep
  · cases hstep
  · injection hstep with hstep; subst hstep; exact ⟨Nat.le_refl 0, Nat.zero_le _⟩

theorem wasapiWrite_inv (s s' : WasapiState) (h : WasapiInv s)
    (hstep : wasapiWrite s = some s') : WasapiInv s' := by
  unfold wasapiWrite at hstep; split at hstep
  · cases hstep
  · rename_i hcond
    injection hstep with hstep; subst hstep
    rcases h with ⟨hle, hdiff⟩
    exact ⟨by dsimp; omega, by dsimp; omega⟩

theorem wasapiAdvancePlay_inv (s s' : WasapiState) (h : WasapiInv s)
    (hstep : wasapiAdvancePlay s = some s') : WasapiInv s' := by
  unfold wasapiAdvancePlay at hstep; split at hstep
  · cases hstep
  · injection hstep with hstep; subst hstep
    rcases h with ⟨hle, hdiff⟩
    dsimp [WasapiInv]
    split <;> omega

theorem wasapiConsumeEvent_inv (s s' : WasapiState) (h : WasapiInv s)
    (hstep : wasapiConsumeEvent s = some s') : WasapiInv s' := by
  unfold wasapiConsumeEvent at hstep; split at hstep
  · cases hstep
  · injection hstep with hstep; subst hstep; exact h

/-! ## 2. Unbounded `AsioDoubleBufferPump`, `AsioSplit64` & `clampBufferFrames` -/

def kTwo32 : Nat := 4294967296
def kTwo64 : Nat := 2 ^ 64

def encodeSplit64 (v : Nat) : Nat × Nat :=
  ((v / kTwo32) % kTwo32, v % kTwo32)

def decodeSplit64 (hi lo : Nat) : Nat :=
  hi * kTwo32 + lo

theorem split64_roundtrip (v : Nat) (hv : v < kTwo64) :
    let (hi, lo) := encodeSplit64 v
    decodeSplit64 hi lo = v := by
  dsimp [encodeSplit64, decodeSplit64]
  have hdiv : v / kTwo32 < kTwo32 := by
    have hpow : kTwo64 = kTwo32 * kTwo32 := by decide
    rw [hpow] at hv
    exact Nat.div_lt_of_lt_mul hv
  rw [Nat.mod_eq_of_lt hdiv, Nat.mul_comm]
  exact Nat.div_add_mod v kTwo32

def clampBufferFrames (req : Nat) : Nat :=
  if req = 0 then
    256
  else
    let clamped := if req < 64 then 64 else if req > 2048 then 2048 else req
    let aligned := ((clamped + 63) / 64) * 64
    if aligned < 64 then 64 else if aligned > 2048 then 2048 else aligned

theorem clampBufferFrames_bounds (req : Nat) :
    64 ≤ clampBufferFrames req ∧ clampBufferFrames req ≤ 2048 ∧ clampBufferFrames req % 64 = 0 := by
  unfold clampBufferFrames
  split
  · decide
  · dsimp only
    split
    · decide
    · split
      · decide
      · split
        · decide
        · split
          · decide
          · refine ⟨by omega, by omega, Nat.mul_mod_left _ _⟩

inductive AsioPumpState where
  | idle
  | prepared
  | running
  | disposing
  deriving DecidableEq, Repr

structure AsioState where
  maxSwitches : Nat
  pumpState : AsioPumpState
  activeBuf : Nat
  hostInCallback : Bool
  hostBuf : Nat
  switchesCompleted : Nat
  deriving DecidableEq, Repr

def asioInit (maxSwitches : Nat) : AsioState :=
  { maxSwitches := maxSwitches
    pumpState := .idle
    activeBuf := 0
    hostInCallback := false
    hostBuf := 0
    switchesCompleted := 0 }

def AsioInv (s : AsioState) : Prop :=
  s.activeBuf ≤ 1 ∧
  ¬(s.pumpState = .disposing ∧ s.hostInCallback = true) ∧
  (s.hostInCallback = true → s.hostBuf = s.activeBuf)

def asioCreateBuffers (s : AsioState) : Option AsioState :=
  if s.pumpState ≠ .idle then none
  else some { s with pumpState := .prepared, activeBuf := 0, hostBuf := 0 }

def asioStartPump (s : AsioState) : Option AsioState :=
  if s.pumpState ≠ .prepared ∨ s.hostInCallback then none
  else some { s with pumpState := .running }

def asioBeginSwitch (s : AsioState) : Option AsioState :=
  if s.pumpState ≠ .running ∨ s.hostInCallback ∨ s.switchesCompleted ≥ s.maxSwitches then
    none
  else
    let nextBuf := 1 - s.activeBuf
    some { s with activeBuf := nextBuf, hostBuf := nextBuf, hostInCallback := true }

def asioEndSwitch (s : AsioState) : Option AsioState :=
  if !s.hostInCallback then none
  else
    let nextSw := if s.switchesCompleted < s.maxSwitches then s.switchesCompleted + 1 else s.switchesCompleted
    some { s with hostInCallback := false, switchesCompleted := nextSw }

def asioStopPump (s : AsioState) : Option AsioState :=
  if s.pumpState ≠ .running ∨ s.hostInCallback then none
  else some { s with pumpState := .prepared }

def asioDisposeBuffers (s : AsioState) : Option AsioState :=
  if s.pumpState ≠ .prepared ∨ s.hostInCallback then none
  else some { s with pumpState := .disposing }

def asioFinishDispose (s : AsioState) : Option AsioState :=
  if s.pumpState ≠ .disposing ∨ s.hostInCallback then none
  else some { s with pumpState := .idle }

theorem asioInit_inv (ms : Nat) : AsioInv (asioInit ms) :=
  ⟨Nat.zero_le 1, fun ⟨hd, _⟩ => AsioPumpState.noConfusion hd, fun hc => Bool.noConfusion hc⟩

theorem asioCreateBuffers_inv (s s' : AsioState) (_h : AsioInv s)
    (hstep : asioCreateBuffers s = some s') : AsioInv s' := by
  unfold asioCreateBuffers at hstep; split at hstep
  · cases hstep
  · injection hstep with hstep; subst hstep
    exact ⟨Nat.zero_le 1, fun ⟨hd, _⟩ => AsioPumpState.noConfusion hd, fun _ => rfl⟩

theorem asioStartPump_inv (s s' : AsioState) (h : AsioInv s)
    (hstep : asioStartPump s = some s') : AsioInv s' := by
  unfold asioStartPump at hstep; split at hstep
  · cases hstep
  · injection hstep with hstep; subst hstep
    exact ⟨h.1, fun ⟨hd, _⟩ => AsioPumpState.noConfusion hd, h.2.2⟩

theorem asioBeginSwitch_inv (s s' : AsioState) (_h : AsioInv s)
    (hstep : asioBeginSwitch s = some s') : AsioInv s' := by
  unfold asioBeginSwitch at hstep; split at hstep
  · cases hstep
  · rename_i hcond
    injection hstep with hstep; subst hstep
    have hrun : s.pumpState = .running := by
      cases hp : s.pumpState with
      | running => rfl
      | idle => exfalso; exact hcond (Or.inl (by simp [hp]))
      | prepared => exfalso; exact hcond (Or.inl (by simp [hp]))
      | disposing => exfalso; exact hcond (Or.inl (by simp [hp]))
    refine ⟨by dsimp; omega, ?_, fun _ => rfl⟩
    intro ⟨hd, _⟩
    dsimp at hd
    rw [hrun] at hd; cases hd

theorem asioEndSwitch_inv (s s' : AsioState) (h : AsioInv s)
    (hstep : asioEndSwitch s = some s') : AsioInv s' := by
  unfold asioEndSwitch at hstep; split at hstep
  · cases hstep
  · injection hstep with hstep; subst hstep
    exact ⟨h.1, fun ⟨_, hc⟩ => Bool.noConfusion hc, fun hc => Bool.noConfusion hc⟩

theorem asioStopPump_inv (s s' : AsioState) (h : AsioInv s)
    (hstep : asioStopPump s = some s') : AsioInv s' := by
  unfold asioStopPump at hstep; split at hstep
  · cases hstep
  · injection hstep with hstep; subst hstep
    exact ⟨h.1, fun ⟨hd, _⟩ => AsioPumpState.noConfusion hd, h.2.2⟩

theorem asioDisposeBuffers_inv (s s' : AsioState) (h : AsioInv s)
    (hstep : asioDisposeBuffers s = some s') : AsioInv s' := by
  unfold asioDisposeBuffers at hstep; split at hstep
  · cases hstep
  · rename_i hcond
    injection hstep with hstep; subst hstep
    have hnh : s.hostInCallback = false := by
      cases hc : s.hostInCallback with
      | false => rfl
      | true => exfalso; exact hcond (Or.inr hc)
    refine ⟨h.1, ?_, h.2.2⟩
    intro ⟨_, hc⟩
    dsimp at hc
    rw [hnh] at hc; cases hc

theorem asioFinishDispose_inv (s s' : AsioState) (h : AsioInv s)
    (hstep : asioFinishDispose s = some s') : AsioInv s' := by
  unfold asioFinishDispose at hstep; split at hstep
  · cases hstep
  · injection hstep with hstep; subst hstep
    exact ⟨h.1, fun ⟨hd, _⟩ => AsioPumpState.noConfusion hd, h.2.2⟩

/-! ## 3. Unbounded `MidiInFifo` -/

structure MidiState where
  maxQueue : Nat
  maxEvents : Nat
  started : Bool
  queueLen : Nat
  inSysEx : Bool
  droppedCount : Nat
  totalIngested : Nat
  deriving DecidableEq, Repr

def midiInit (maxQueue maxEvents : Nat) : MidiState :=
  { maxQueue := maxQueue
    maxEvents := maxEvents
    started := false
    queueLen := 0
    inSysEx := false
    droppedCount := 0
    totalIngested := 0 }

def MidiInv (s : MidiState) : Prop :=
  s.queueLen ≤ s.maxQueue

def midiStart (s : MidiState) : Option MidiState :=
  if s.started then none else some { s with started := true }

def midiStop (s : MidiState) : Option MidiState :=
  if !s.started then none else some { s with started := false }

def midiReset (s : MidiState) : MidiState :=
  { s with queueLen := 0, inSysEx := false }

def midiIngestShort (s : MidiState) : Option MidiState :=
  if !s.started ∨ s.totalIngested ≥ s.maxEvents then
    none
  else if s.queueLen = s.maxQueue then
    some { s with totalIngested := s.totalIngested + 1, droppedCount := s.droppedCount + 1 }
  else
    some { s with totalIngested := s.totalIngested + 1, queueLen := s.queueLen + 1 }

def midiSysExStart (s : MidiState) : Option MidiState :=
  if !s.started ∨ s.inSysEx then none else some { s with inSysEx := true }

def midiSysExEnd (s : MidiState) : Option MidiState :=
  if !s.started ∨ !s.inSysEx ∨ s.totalIngested ≥ s.maxEvents then
    none
  else if s.queueLen = s.maxQueue then
    some { s with
      inSysEx := false
      totalIngested := s.totalIngested + 1
      droppedCount := s.droppedCount + 1 }
  else
    some { s with
      inSysEx := false
      totalIngested := s.totalIngested + 1
      queueLen := s.queueLen + 1 }

def midiPoll (s : MidiState) : Option MidiState :=
  if s.queueLen = 0 then none else some { s with queueLen := s.queueLen - 1 }

theorem midiInit_inv (mq me : Nat) : MidiInv (midiInit mq me) := Nat.zero_le mq

theorem midiReset_inv (s : MidiState) : MidiInv (midiReset s) := Nat.zero_le _

theorem midiIngestShort_inv (s s' : MidiState) (h : MidiInv s)
    (hstep : midiIngestShort s = some s') : MidiInv s' := by
  unfold midiIngestShort at hstep
  split at hstep
  · cases hstep
  · split at hstep
    · injection hstep with hstep; subst hstep; exact h
    · rename_i _ hne
      injection hstep with hstep; subst hstep
      dsimp [MidiInv] at *; omega

theorem midiSysExEnd_inv (s s' : MidiState) (h : MidiInv s)
    (hstep : midiSysExEnd s = some s') : MidiInv s' := by
  unfold midiSysExEnd at hstep
  split at hstep
  · cases hstep
  · split at hstep
    · injection hstep with hstep; subst hstep; exact h
    · rename_i _ hne
      injection hstep with hstep; subst hstep
      dsimp [MidiInv] at *; omega

theorem midiPoll_inv (s s' : MidiState) (h : MidiInv s)
    (hstep : midiPoll s = some s') : MidiInv s' := by
  unfold midiPoll at hstep; split at hstep
  · cases hstep
  · injection hstep with hstep; subst hstep
    dsimp [MidiInv] at *; omega

/-- Flat POD projection of `encodeSplit64` for direct C++23 `dxca_cpp_fn%` extraction. -/
structure AsioSplit64Flat where
  hi : Nat
  lo : Nat
  deriving DecidableEq, Repr

def encodeSplit64Flat (v : Nat) : AsioSplit64Flat :=
  { hi := (v / kTwo32) % kTwo32, lo := v % kTwo32 }

theorem encodeSplit64Flat_matches (v : Nat) :
    let s := encodeSplit64Flat v
    (s.hi, s.lo) = encodeSplit64 v := by
  rfl

/-! ## 4. WinMM Caps Write Bounds, XAPO Out-Copy Clamping & `WAVEFORMATEX` Validation -/

/-- Bounded out-buffer copy/clear length: never exceeds caller buffer or struct size. -/
def boundedOutCopyBytes (callerLen structSize : Nat) : Nat :=
  if callerLen ≤ structSize then callerLen else structSize

theorem boundedOutCopyBytes_le_caller (callerLen structSize : Nat) :
    boundedOutCopyBytes callerLen structSize ≤ callerLen := by
  unfold boundedOutCopyBytes
  split <;> omega

theorem boundedOutCopyBytes_le_struct (callerLen structSize : Nat) :
    boundedOutCopyBytes callerLen structSize ≤ structSize := by
  unfold boundedOutCopyBytes
  split <;> omega

/-- Flat POD projection for WinMM `GETDEVCAPS` ANSI/Wide selection with bounded write size.
    `mode = 0` invalid, `mode = 1` ANSI (`ansiSize`), `mode = 2` Wide (`wideSize`). -/
structure WinmmCapsWriteFlat where
  mode : Nat
  writeBytes : Nat
  deriving DecidableEq, Repr

def selectWinmmCapsWriteFlat (cbSize ansiSize wideSize : Nat) : WinmmCapsWriteFlat :=
  if cbSize ≥ wideSize then
    { mode := 2, writeBytes := wideSize }
  else if cbSize ≥ ansiSize then
    { mode := 1, writeBytes := ansiSize }
  else
    { mode := 0, writeBytes := 0 }

theorem winmmCapsWrite_le_caller (cbSize ansiSize wideSize : Nat) :
    (selectWinmmCapsWriteFlat cbSize ansiSize wideSize).writeBytes ≤ cbSize := by
  unfold selectWinmmCapsWriteFlat
  split
  · dsimp; omega
  · split <;> (dsimp; omega)

theorem winmmCapsWrite_le_max (cbSize ansiSize wideSize : Nat) (h : ansiSize ≤ wideSize) :
    (selectWinmmCapsWriteFlat cbSize ansiSize wideSize).writeBytes ≤ wideSize := by
  unfold selectWinmmCapsWriteFlat
  split
  · dsimp; omega
  · split <;> (dsimp; omega)

theorem winmmCapsWrite_rejects_short (cbSize ansiSize wideSize : Nat)
    (hlt : cbSize < ansiSize) (hle : ansiSize ≤ wideSize) :
    (selectWinmmCapsWriteFlat cbSize ansiSize wideSize).mode = 0 ∧
      (selectWinmmCapsWriteFlat cbSize ansiSize wideSize).writeBytes = 0 := by
  unfold selectWinmmCapsWriteFlat
  have h1 : ¬(cbSize ≥ wideSize) := by omega
  have h2 : ¬(cbSize ≥ ansiSize) := by omega
  simp [h1, h2]

/-- Single-source-of-truth `WAVEFORMATEX` / `WAVEFORMATEXTENSIBLE` header validation
    shared by DirectSound (`dsound.dll`) and WASAPI (`mmdevapi.dll`). -/
def validateWaveFormatEx (formatTag channels sampleRate bitsPerSample blockAlign
    avgBytesPerSec cbSize minRate maxRate maxChannels : Nat) : Bool :=
  if channels = 0 ∨ channels > maxChannels ∨ sampleRate < minRate ∨ sampleRate > maxRate ∨
      bitsPerSample = 0 ∨ bitsPerSample % 8 ≠ 0 then
    false
  else
    let expectedAlign := (channels * bitsPerSample) / 8
    if expectedAlign = 0 ∨ blockAlign ≠ expectedAlign ∨
        avgBytesPerSec ≠ sampleRate * expectedAlign then
      false
    else if formatTag = 65534 then
      cbSize ≥ 22
    else
      formatTag = 1 ∨ formatTag = 3

theorem validateWaveFormatEx_align_exact
    (tag ch sr bits align avg cb minR maxR maxCh : Nat)
    (h : validateWaveFormatEx tag ch sr bits align avg cb minR maxR maxCh = true) :
    align = (ch * bits) / 8 ∧ align > 0 := by
  unfold validateWaveFormatEx at h
  split at h
  · cases h
  · dsimp only at h
    split at h
    · cases h
    · rename_i hbad
      omega

theorem validateWaveFormatEx_avg_exact
    (tag ch sr bits align avg cb minR maxR maxCh : Nat)
    (h : validateWaveFormatEx tag ch sr bits align avg cb minR maxR maxCh = true) :
    avg = sr * align := by
  unfold validateWaveFormatEx at h
  split at h
  · cases h
  · dsimp only at h
    split at h
    · cases h
    · rename_i hbad
      have h1 : align = (ch * bits) / 8 := by omega
      have h2 : avg = sr * ((ch * bits) / 8) := by omega
      rw [h1]
      exact h2

theorem validateWaveFormatEx_extensible_cbSize
    (ch sr bits align avg cb minR maxR maxCh : Nat)
    (h : validateWaveFormatEx 65534 ch sr bits align avg cb minR maxR maxCh = true) :
    cb ≥ 22 := by
  unfold validateWaveFormatEx at h
  split at h
  · cases h
  · dsimp only at h
    split at h
    · cases h
    · simp only [↓reduceIte, decide_eq_true_eq] at h
      exact h

/-! ## 5. Direct C++23 Flat-POD Extractions for WASAPI, ASIO Pump & MIDI In FIFO -/

structure WasapiObserveFlat where
  updated : Bool
  nextLastPlayFrame : Nat
  nextPlayedTotal : Nat
  nextWrittenTotal : Nat
  nextWriteFramePos : Nat
  deriving DecidableEq, Repr

/-- Direct C++23 extraction of `WasapiRingTracker::observeCursor`:
    advances monotonic `playedTotal` with wraparound delta and catches up
    `writtenTotal`/`writeFramePos` on underrun when not write-locked. -/
def wasapiObserveCursorFlat (bufferFrames blockAlign writeFramePos lastPlayFrame : Nat)
    (writtenTotal playedTotal rawPlayByteOffset : Nat)
    (notifyEpoch startLifecycleSeq : Nat) (running writeLocked : Bool) : WasapiObserveFlat :=
  if !running ∨ bufferFrames = 0 ∨ blockAlign = 0 ∨ notifyEpoch < startLifecycleSeq then
    { updated := false
      nextLastPlayFrame := lastPlayFrame
      nextPlayedTotal := playedTotal
      nextWrittenTotal := writtenTotal
      nextWriteFramePos := writeFramePos }
  else
    let curPlayFrame := (rawPlayByteOffset / blockAlign) % bufferFrames
    let delta :=
      if curPlayFrame ≥ lastPlayFrame then curPlayFrame - lastPlayFrame
      else (bufferFrames - lastPlayFrame) + curPlayFrame
    let nextPlayed := playedTotal + delta
    if !writeLocked ∧ nextPlayed > writtenTotal then
      { updated := true
        nextLastPlayFrame := curPlayFrame
        nextPlayedTotal := nextPlayed
        nextWrittenTotal := nextPlayed
        nextWriteFramePos := curPlayFrame }
    else
      { updated := true
        nextLastPlayFrame := curPlayFrame
        nextPlayedTotal := nextPlayed
        nextWrittenTotal := writtenTotal
        nextWriteFramePos := writeFramePos }

theorem wasapiObserveCursorFlat_frame_lt_buf
    (buf align wPos lPos wTot pTot rawOff nEp sSeq : Nat) (run wLock : Bool)
    (hbuf : buf > 0) (hw : wPos < buf) (hl : lPos < buf) :
    let r := wasapiObserveCursorFlat buf align wPos lPos wTot pTot rawOff nEp sSeq run wLock
    r.nextLastPlayFrame < buf ∧ r.nextWriteFramePos < buf := by
  unfold wasapiObserveCursorFlat
  split
  · exact ⟨hl, hw⟩
  · dsimp only
    have hmod : (rawOff / align) % buf < buf := Nat.mod_lt _ hbuf
    split <;> (split <;> simp [hmod, hw])

theorem wasapiObserveCursorFlat_unlocked_no_underrun
    (buf align wPos lPos wTot pTot rawOff nEp sSeq : Nat)
    (hle : pTot ≤ wTot) :
    let r := wasapiObserveCursorFlat buf align wPos lPos wTot pTot rawOff nEp sSeq true false
    r.nextPlayedTotal ≤ r.nextWrittenTotal := by
  unfold wasapiObserveCursorFlat
  split
  · exact hle
  · dsimp only
    split <;> (split <;> simp_all <;> omega)

structure WasapiReleaseWriteFlat where
  nextWriteFramePos : Nat
  nextWrittenTotal : Nat
  deriving DecidableEq, Repr

/-- Direct C++23 extraction of `WasapiRingTracker::onReleaseWrite`:
    re-anchors `writeFramePos` after lock-time underrun and clamps normal writes
    to `bufferFrames - padding` so `WasapiInv` holds for all frame counts. -/
def wasapiReleaseWriteFlat (bufferFrames writeFramePos lastPlayFrame framesWritten : Nat)
    (writtenTotal playedTotal : Nat) : WasapiReleaseWriteFlat :=
  if bufferFrames = 0 then
    { nextWriteFramePos := writeFramePos, nextWrittenTotal := writtenTotal }
  else if playedTotal > writtenTotal then
    let eff := if framesWritten ≤ bufferFrames then framesWritten else bufferFrames
    { nextWriteFramePos := (lastPlayFrame + eff) % bufferFrames
      nextWrittenTotal := playedTotal + eff }
  else if framesWritten = 0 then
    { nextWriteFramePos := writeFramePos, nextWrittenTotal := writtenTotal }
  else
    let pad := computeWasapiPaddingFrames writtenTotal playedTotal bufferFrames
    let avail := if bufferFrames > pad then bufferFrames - pad else 0
    let eff := if framesWritten ≤ avail then framesWritten else avail
    if eff = 0 then
      { nextWriteFramePos := writeFramePos, nextWrittenTotal := writtenTotal }
    else
      { nextWriteFramePos := (writeFramePos + eff) % bufferFrames
        nextWrittenTotal := writtenTotal + eff }

theorem wasapiReleaseWriteFlat_inv
    (buf wPos lPos fw wTot pTot : Nat) (hbuf : buf > 0)
    (hinv : pTot ≤ wTot → wTot - pTot ≤ buf) :
    let r := wasapiReleaseWriteFlat buf wPos lPos fw wTot pTot
    pTot ≤ r.nextWrittenTotal ∧ r.nextWrittenTotal - pTot ≤ buf := by
  unfold wasapiReleaseWriteFlat
  have hne : ¬(buf = 0) := by omega
  simp only [hne, ↓reduceIte]
  split
  · dsimp only
    split <;> simp <;> omega
  · rename_i hle
    have hpw : pTot ≤ wTot := by omega
    have hdiff := hinv hpw
    have hpadEq : computeWasapiPaddingFrames wTot pTot buf = wTot - pTot := by
      unfold computeWasapiPaddingFrames
      by_cases hwe : wTot ≤ pTot
      · have : buf = 0 ∨ wTot ≤ pTot := Or.inr hwe
        simp only [this, ↓reduceIte]; omega
      · have hcond : ¬(buf = 0 ∨ wTot ≤ pTot) := by omega
        simp only [hcond, ↓reduceIte, hdiff]
    split
    · exact ⟨hpw, hdiff⟩
    · rw [hpadEq]
      split <;> (try split) <;> (try split) <;> simp <;> omega

/-- Flat POD projection of `AsioDoubleBufferPump` FSM transitions:
    state: 0=Idle, 1=Prepared, 2=Running, 3=Disposing;
    op: 0=CreateBuffers, 1=Start, 2=BeginSwitch, 3=EndSwitch, 4=Stop, 5=DisposeBuffers, 6=FinishDispose. -/
structure AsioPumpStepFlat where
  ok : Bool
  nextState : Nat
  nextActiveBuf : Nat
  nextHostInCb : Bool
  nextHostBuf : Nat
  deriving DecidableEq, Repr

def asioPumpStepFlat (state activeBuf op : Nat) (hostInCb : Bool) (hostBuf : Nat) : AsioPumpStepFlat :=
  if op = 0 then
    if state ≠ 0 then
      { ok := false, nextState := state, nextActiveBuf := activeBuf, nextHostInCb := hostInCb, nextHostBuf := hostBuf }
    else
      { ok := true, nextState := 1, nextActiveBuf := 0, nextHostInCb := hostInCb, nextHostBuf := 0 }
  else if op = 1 then
    if state ≠ 1 ∨ hostInCb then
      { ok := false, nextState := state, nextActiveBuf := activeBuf, nextHostInCb := hostInCb, nextHostBuf := hostBuf }
    else
      { ok := true, nextState := 2, nextActiveBuf := activeBuf, nextHostInCb := hostInCb, nextHostBuf := hostBuf }
  else if op = 2 then
    if state ≠ 2 ∨ hostInCb then
      { ok := false, nextState := state, nextActiveBuf := activeBuf, nextHostInCb := hostInCb, nextHostBuf := hostBuf }
    else
      let nextBuf := if activeBuf = 0 then 1 else 0
      { ok := true, nextState := 2, nextActiveBuf := nextBuf, nextHostInCb := true, nextHostBuf := nextBuf }
  else if op = 3 then
    if !hostInCb then
      { ok := false, nextState := state, nextActiveBuf := activeBuf, nextHostInCb := hostInCb, nextHostBuf := hostBuf }
    else
      { ok := true, nextState := state, nextActiveBuf := activeBuf, nextHostInCb := false, nextHostBuf := hostBuf }
  else if op = 4 then
    if state ≠ 2 ∨ hostInCb then
      { ok := false, nextState := state, nextActiveBuf := activeBuf, nextHostInCb := hostInCb, nextHostBuf := hostBuf }
    else
      { ok := true, nextState := 1, nextActiveBuf := activeBuf, nextHostInCb := hostInCb, nextHostBuf := hostBuf }
  else if op = 5 then
    if state ≠ 1 ∨ hostInCb then
      { ok := false, nextState := state, nextActiveBuf := activeBuf, nextHostInCb := hostInCb, nextHostBuf := hostBuf }
    else
      { ok := true, nextState := 3, nextActiveBuf := activeBuf, nextHostInCb := hostInCb, nextHostBuf := hostBuf }
  else if op = 6 then
    if state ≠ 3 ∨ hostInCb then
      { ok := false, nextState := state, nextActiveBuf := activeBuf, nextHostInCb := hostInCb, nextHostBuf := hostBuf }
    else
      { ok := true, nextState := 0, nextActiveBuf := activeBuf, nextHostInCb := hostInCb, nextHostBuf := hostBuf }
  else
    { ok := false, nextState := state, nextActiveBuf := activeBuf, nextHostInCb := hostInCb, nextHostBuf := hostBuf }

theorem asioPumpStepFlat_inv (state activeBuf op : Nat) (hostInCb : Bool) (hostBuf : Nat)
    (hbuf : activeBuf ≤ 1)
    (hnodisp : ¬(state = 3 ∧ hostInCb = true))
    (hcb : hostInCb = true → hostBuf = activeBuf) :
    let r := asioPumpStepFlat state activeBuf op hostInCb hostBuf
    r.nextActiveBuf ≤ 1 ∧
    ¬(r.nextState = 3 ∧ r.nextHostInCb = true) ∧
    (r.nextHostInCb = true → r.nextHostBuf = r.nextActiveBuf) := by
  unfold asioPumpStepFlat
  by_cases h0 : op = 0
  · simp only [h0, ↓reduceIte]
    split
    · exact ⟨hbuf, hnodisp, hcb⟩
    · exact ⟨by simp, by simp, fun _ => rfl⟩
  · simp only [h0, ↓reduceIte]
    by_cases h1 : op = 1
    · simp only [h1, ↓reduceIte]
      split
      · exact ⟨hbuf, hnodisp, hcb⟩
      · exact ⟨hbuf, by simp, hcb⟩
    · simp only [h1, ↓reduceIte]
      by_cases h2 : op = 2
      · simp only [h2, ↓reduceIte]
        split
        · exact ⟨hbuf, hnodisp, hcb⟩
        · dsimp only
          split <;> exact ⟨by simp, by simp, fun _ => rfl⟩
      · simp only [h2, ↓reduceIte]
        by_cases h3 : op = 3
        · simp only [h3, ↓reduceIte]
          split
          · exact ⟨hbuf, hnodisp, hcb⟩
          · exact ⟨hbuf, by simp, by simp⟩
        · simp only [h3, ↓reduceIte]
          by_cases h4 : op = 4
          · simp only [h4, ↓reduceIte]
            split
            · exact ⟨hbuf, hnodisp, hcb⟩
            · exact ⟨hbuf, by simp, hcb⟩
          · simp only [h4, ↓reduceIte]
            by_cases h5 : op = 5
            · simp only [h5, ↓reduceIte]
              split
              · exact ⟨hbuf, hnodisp, hcb⟩
              · rename_i hcond
                have hnh : hostInCb = false := by
                  cases hostInCb with
                  | false => rfl
                  | true => exfalso; exact hcond (Or.inr rfl)
                refine ⟨hbuf, ?_, ?_⟩
                · intro ⟨_, hc⟩; rw [hnh] at hc; cases hc
                · intro hc; rw [hnh] at hc; cases hc
            · simp only [h5, ↓reduceIte]
              by_cases h6 : op = 6
              · simp only [h6, ↓reduceIte]
                split
                · exact ⟨hbuf, hnodisp, hcb⟩
                · exact ⟨hbuf, by simp, hcb⟩
              · simp only [h6, ↓reduceIte]
                exact ⟨hbuf, hnodisp, hcb⟩

/-- Flat POD projection for `CoreMidiInput::pushEventLocked` (bounded drop-oldest ring). -/
structure MidiInPushFlat where
  accept : Bool
  dropOldest : Bool
  nextQueueLen : Nat
  deriving DecidableEq, Repr

def midiInPushPlanFlat (started : Bool) (queueLen maxQueue : Nat) : MidiInPushFlat :=
  if !started ∨ maxQueue = 0 then
    { accept := false, dropOldest := false, nextQueueLen := queueLen }
  else if queueLen ≥ maxQueue then
    { accept := true, dropOldest := true, nextQueueLen := maxQueue }
  else
    { accept := true, dropOldest := false, nextQueueLen := queueLen + 1 }

theorem midiInPushPlanFlat_bounded (started : Bool) (queueLen maxQueue : Nat)
    (hle : queueLen ≤ maxQueue) :
    (midiInPushPlanFlat started queueLen maxQueue).nextQueueLen ≤ maxQueue := by
  unfold midiInPushPlanFlat
  split
  · exact hle
  · split <;> (dsimp; omega)

def midiInCanPoll (openFlag started : Bool) (queueLen : Nat) : Bool :=
  openFlag && started && decide (queueLen > 0)

theorem midiInCanPoll_requires_nonempty (openFlag started : Bool) (queueLen : Nat)
    (h : midiInCanPoll openFlag started queueLen = true) :
    openFlag = true ∧ started = true ∧ queueLen > 0 := by
  unfold midiInCanPoll at h
  cases openFlag <;> cases started <;> simp at h
  exact ⟨rfl, rfl, h⟩

end DxcaCore.FrontendProtocols
