/-!
# Remaining Unbounded Frontend Protocols: WASAPI, ASIO & CoreMIDI In

Completes 9/9 unbounded Lean 4 parity with `specs/verification/tla/`:
1. `WasapiEventRing` + `hnsToFrames` / `framesToHns` / `computeWasapiPaddingFrames`
2. `AsioDoubleBufferPump` + `encodeSplit64`/`decodeSplit64` + `clampBufferFrames`
3. `MidiInFifo` (bounded FIFO + SysEx state machine)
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

/-! ## 5. DirectSound Per-Interface COM Refcount & Primary Cursor Progression -/

/-- Flat POD projection for a DirectSound per-interface `Release()` step.
    Windows `dsound.dll` tracks independent interface refcounts (`IDirectSoundBuffer(8)`,
    `IDirectSound3DBuffer`, `IDirectSound3DListener`, `IDirectSoundNotify`, `IKsPropertySet`)
    so patterns like `while (pDSB8->Release() != 0); while (pDS3DB->Release() != 0);`
    drain each interface without prematurely destroying the object or underflowing to `-1`. -/
structure DsIfaceReleaseFlat where
  nextIfaceRef : Nat
  nextTotalRef : Nat
  shouldDestroy : Bool
  deriving DecidableEq, Repr

def stepDsoundIfaceReleaseFlat (ifaceRef totalRef : Nat) : DsIfaceReleaseFlat :=
  if ifaceRef = 0 then
    { nextIfaceRef := 0, nextTotalRef := totalRef, shouldDestroy := false }
  else
    let nextIface := ifaceRef - 1
    let nextTotal := if totalRef > 0 then totalRef - 1 else 0
    { nextIfaceRef := nextIface, nextTotalRef := nextTotal, shouldDestroy := nextTotal = 0 }

theorem dsoundIfaceRelease_no_underflow (totalRef : Nat) :
    let r := stepDsoundIfaceReleaseFlat 0 totalRef
    r.nextIfaceRef = 0 ∧ r.nextTotalRef = totalRef ∧ r.shouldDestroy = false := by
  simp [stepDsoundIfaceReleaseFlat]

theorem dsoundIfaceRelease_no_early_destroy (ifaceRef totalRef : Nat)
    (hother : ifaceRef < totalRef) :
    let r := stepDsoundIfaceReleaseFlat ifaceRef totalRef
    r.shouldDestroy = false ∧ r.nextTotalRef > 0 := by
  unfold stepDsoundIfaceReleaseFlat
  split
  · dsimp; exact ⟨rfl, by omega⟩
  · rename_i hne0
    dsimp only
    have hgt : totalRef > 0 := by omega
    have hne : totalRef - 1 ≠ 0 := by omega
    simp only [hgt, ↓reduceIte]
    exact ⟨by simp [hne], by omega⟩

theorem dsoundIfaceRelease_destroys_iff_last (ifaceRef totalRef : Nat)
    (hpos : ifaceRef > 0) (hle : ifaceRef ≤ totalRef) :
    (stepDsoundIfaceReleaseFlat ifaceRef totalRef).shouldDestroy = true ↔ totalRef = 1 := by
  unfold stepDsoundIfaceReleaseFlat
  have hne : ifaceRef ≠ 0 := by omega
  have htpos : totalRef > 0 := by omega
  simp [hne, htpos]
  omega

theorem dsoundIfaceRelease_preserves_other_refs (ifaceRef totalRef : Nat)
    (hpos : ifaceRef > 0) (hle : ifaceRef ≤ totalRef) :
    let r := stepDsoundIfaceReleaseFlat ifaceRef totalRef
    r.nextTotalRef - r.nextIfaceRef = totalRef - ifaceRef := by
  unfold stepDsoundIfaceReleaseFlat
  have hne : ifaceRef ≠ 0 := by omega
  have htpos : totalRef > 0 := by omega
  simp [hne, htpos]
  omega

theorem dsoundIfaceRelease_strict_progress (ifaceRef totalRef : Nat) (hpos : ifaceRef > 0) :
    (stepDsoundIfaceReleaseFlat ifaceRef totalRef).nextIfaceRef < ifaceRef := by
  unfold stepDsoundIfaceReleaseFlat
  have hne : ifaceRef ≠ 0 := by omega
  simp [hne]
  omega

/-- Flat POD projection for DirectSound primary buffer virtual cursor progression. -/
structure PrimaryCursorFlat where
  playCursor : Nat
  writeCursor : Nat
  deriving DecidableEq, Repr

def computePrimaryCursorFlat (elapsedMs avgBytesPerSec blockAlign ringBytes leadBytes : Nat) :
    PrimaryCursorFlat :=
  if blockAlign = 0 ∨ ringBytes < blockAlign then
    { playCursor := 0, writeCursor := 0 }
  else
    let alignedRing := (ringBytes / blockAlign) * blockAlign
    if alignedRing = 0 then
      { playCursor := 0, writeCursor := 0 }
    else
      let rawBytes := (elapsedMs * avgBytesPerSec) / 1000
      let alignedPlay := ((rawBytes / blockAlign) * blockAlign) % alignedRing
      let rawLead := if leadBytes ≥ alignedRing then alignedRing - blockAlign else leadBytes
      let alignedLead := (rawLead / blockAlign) * blockAlign
      let writeCur := (alignedPlay + alignedLead) % alignedRing
      { playCursor := alignedPlay, writeCursor := writeCur }

theorem primaryCursor_in_bounds (elapsedMs avgBytesPerSec blockAlign ringBytes leadBytes : Nat)
    (hba : blockAlign > 0) (hring : ringBytes ≥ blockAlign) :
    let c := computePrimaryCursorFlat elapsedMs avgBytesPerSec blockAlign ringBytes leadBytes
    c.playCursor < ringBytes ∧ c.writeCursor < ringBytes := by
  unfold computePrimaryCursorFlat
  have hcond : ¬(blockAlign = 0 ∨ ringBytes < blockAlign) := by omega
  simp only [hcond, ↓reduceIte]
  have hq : ringBytes / blockAlign ≥ 1 := Nat.div_pos hring hba
  have halPos : (ringBytes / blockAlign) * blockAlign > 0 := Nat.mul_pos hq hba
  have halNe : (ringBytes / blockAlign) * blockAlign ≠ 0 := by omega
  have halLe : (ringBytes / blockAlign) * blockAlign ≤ ringBytes := Nat.div_mul_le_self ringBytes blockAlign
  simp only [halNe, ↓reduceIte]
  constructor
  · exact Nat.lt_of_lt_of_le (Nat.mod_lt _ halPos) halLe
  · exact Nat.lt_of_lt_of_le (Nat.mod_lt _ halPos) halLe

theorem primaryCursor_block_aligned (elapsedMs avgBytesPerSec blockAlign ringBytes leadBytes : Nat)
    (hba : blockAlign > 0) (hring : ringBytes ≥ blockAlign) :
    let c := computePrimaryCursorFlat elapsedMs avgBytesPerSec blockAlign ringBytes leadBytes
    c.playCursor % blockAlign = 0 ∧ c.writeCursor % blockAlign = 0 := by
  unfold computePrimaryCursorFlat
  have hcond : ¬(blockAlign = 0 ∨ ringBytes < blockAlign) := by omega
  simp only [hcond, ↓reduceIte]
  have hq : ringBytes / blockAlign ≥ 1 := Nat.div_pos hring hba
  have halPos : (ringBytes / blockAlign) * blockAlign > 0 := Nat.mul_pos hq hba
  have halNe : (ringBytes / blockAlign) * blockAlign ≠ 0 := by omega
  simp only [halNe, ↓reduceIte]
  have hdvd : blockAlign ∣ (ringBytes / blockAlign) * blockAlign := Nat.dvd_mul_left blockAlign _
  have hmodMul : ∀ k m : Nat, (k * blockAlign) % ((ringBytes / blockAlign) * blockAlign) % blockAlign = 0 := by
    intro k _
    rw [Nat.mod_mod_of_dvd _ hdvd]
    exact Nat.mul_mod_left k blockAlign
  have hplay : (((elapsedMs * avgBytesPerSec) / 1000 / blockAlign) * blockAlign) %
      ((ringBytes / blockAlign) * blockAlign) % blockAlign = 0 :=
    hmodMul _ 0
  refine ⟨hplay, ?_⟩
  rw [Nat.mod_mod_of_dvd _ hdvd]
  rw [Nat.add_mod, hplay, Nat.mul_mod_left]
  simp

theorem primaryCursor_zero_guard (elapsedMs avgBytesPerSec ringBytes leadBytes : Nat) :
    computePrimaryCursorFlat elapsedMs avgBytesPerSec 0 ringBytes leadBytes =
      { playCursor := 0, writeCursor := 0 } := by
  simp [computePrimaryCursorFlat]

/-! ## 6. DirectSound Cooperative Level Policy & EAX 4/5 Bounded Send Array Count -/

/-- DirectSound `SetCooperativeLevel` validation matching Windows Vista+/Wine `dsound.dll`:
    `0` = `DSERR_INVALIDPARAM`, `1` = `DS_OK`, `2` = `DSERR_UNSUPPORTED` (`DSSCL_WRITEPRIMARY`).
    Rejecting `DSSCL_WRITEPRIMARY` (4) ensures Miles Sound System (`mss32.dll`, e.g.
    *The Witcher 1*) falls back cleanly to `DSSCL_PRIORITY` + secondary streaming buffer
    instead of calling `Primary->Lock()`. -/
def validateDsCoopLevel (hasHwnd : Bool) (dwLevel : Nat) : Nat :=
  if dwLevel < 1 ∨ dwLevel > 4 then
    0
  else if hasHwnd then
    if dwLevel = 4 then 2 else 1
  else
    if dwLevel = 1 then 1 else 0

theorem dsCoopLevel_writeprimary_unsupported :
    validateDsCoopLevel true 4 = 2 := by
  rfl

theorem dsCoopLevel_normal_allows_null_hwnd :
    validateDsCoopLevel false 1 = 1 := by
  rfl

theorem dsCoopLevel_non_normal_requires_hwnd (dwLevel : Nat) (hne : dwLevel ≠ 1) :
    validateDsCoopLevel false dwLevel = 0 := by
  unfold validateDsCoopLevel
  split
  · rfl
  · simp only [Bool.false_eq_true, ↓reduceIte]

theorem dsCoopLevel_out_of_range_invalid (hasHwnd : Bool) (dwLevel : Nat)
    (h : dwLevel = 0 ∨ dwLevel > 4) :
    validateDsCoopLevel hasHwnd dwLevel = 0 := by
  unfold validateDsCoopLevel
  split
  · rfl
  · omega

theorem dsCoopLevel_valid_levels_ok (dwLevel : Nat) (h1 : dwLevel ≥ 1) (h2 : dwLevel ≤ 3) :
    validateDsCoopLevel true dwLevel = 1 := by
  unfold validateDsCoopLevel
  split
  · omega
  · have hne4 : dwLevel ≠ 4 := by omega
    simp [hne4]

/-- Bounded element count for EAX 4.0/5.0 source array properties (`EAXSOURCE_SENDPARAMETERS`
    0x17, `EAXSOURCE_OBSTRUCTIONSENDPARAMETERS` 0x18, `EAXSOURCE_OCCLUSIONSENDPARAMETERS` 0x19,
    `EAXSOURCE_EXCLUSIONSENDPARAMETERS` 0x1A, `EAXSOURCE_ACTIVEFXSLOTID` 0x1B).
    Guarantees callers never over-read or over-write past `cbPropData` or `maxElems`. -/
def eax4SendArrayCount (cbPropData elemBytes maxElems : Nat) : Nat :=
  if elemBytes = 0 then
    0
  else
    let n := cbPropData / elemBytes
    if n ≤ maxElems then n else maxElems

theorem eax4SendArrayCount_le_max (cb elem maxE : Nat) :
    eax4SendArrayCount cb elem maxE ≤ maxE := by
  unfold eax4SendArrayCount
  split
  · omega
  · dsimp only
    split <;> omega

theorem eax4SendArrayCount_bytes_le_caller (cb elem maxE : Nat) :
    eax4SendArrayCount cb elem maxE * elem ≤ cb := by
  unfold eax4SendArrayCount
  split
  · rename_i hz; subst hz; simp
  · dsimp only
    have hdiv : (cb / elem) * elem ≤ cb := Nat.div_mul_le_self cb elem
    split
    · exact hdiv
    · rename_i hgt
      have hle : maxE ≤ cb / elem := by omega
      exact Nat.le_trans (Nat.mul_le_mul_right elem hle) hdiv

theorem eax4SendArrayCount_zero_elem_safe (cb maxE : Nat) :
    eax4SendArrayCount cb 0 maxE = 0 := by
  rfl

theorem eax4SendArrayCount_exact_fit (n elem maxE : Nat) (he : elem > 0) (hle : n ≤ maxE) :
    eax4SendArrayCount (n * elem) elem maxE = n := by
  unfold eax4SendArrayCount
  have hne : elem ≠ 0 := by omega
  simp [hne, Nat.mul_div_cancel _ he, hle]

/-! ## 6. X3DAudio Flags, DSPROPERTY_DIRECTSOUNDDEVICE SSOT, XAudio2 Loop/Bus & AVRT Pacing -/

def kX3dCalcMatrix : Nat := 0x00000001
def kX3dCalcDelay : Nat := 0x00000002
def kX3dCalcLpfDirect : Nat := 0x00000004
def kX3dCalcLpfReverb : Nat := 0x00000008
def kX3dCalcReverb : Nat := 0x00000010
def kX3dCalcDoppler : Nat := 0x00000020
def kX3dCalcEmitterAngle : Nat := 0x00000040
def kX3dCalcZeroCenter : Nat := 0x00010000
def kX3dCalcRedirectToLfe : Nat := 0x00020000

/-- Guarantees `X3DAUDIO_CALCULATE_ZEROCENTER` (0x10000) and `X3DAUDIO_CALCULATE_REDIRECT_TO_LFE`
    (0x20000) are strictly disjoint bits. -/
theorem x3dFlags_zeroCenter_redirectToLfe_disjoint :
    Nat.land kX3dCalcZeroCenter kX3dCalcRedirectToLfe = 0 ∧
    kX3dCalcZeroCenter ≠ kX3dCalcRedirectToLfe := by
  decide

/-- Canonical `dsconf.h` `DSPROPERTY_DIRECTSOUNDDEVICE_*` property ID classifier:
    1=WaveMapA, 2=Desc1, 3=Enum1, 4=WaveMapW, 5=DescA, 6=DescW, 7=EnumA, 8=EnumW, 0=Unsupported. -/
def dsPrivatePropKind (propId : Nat) : Nat :=
  if 1 ≤ propId ∧ propId ≤ 8 then propId else 0

theorem dsPrivatePropKind_spec_distinct :
    dsPrivatePropKind 1 = 1 ∧
    dsPrivatePropKind 4 = 4 ∧
    dsPrivatePropKind 5 = 5 ∧
    dsPrivatePropKind 7 = 7 ∧
    dsPrivatePropKind 8 = 8 ∧
    dsPrivatePropKind 0 = 0 ∧
    dsPrivatePropKind 9 = 0 := by
  decide

/-- XAudio2 finite/infinite loop expansion plan (`[intro][loop * reps][outro]`).
    Fixes outro-before-loop ordering and `LoopLength == 0` (loop to end of buffer). -/
structure Xa2LoopPlanFlat where
  hasLoop : Bool
  infinite : Bool
  introFrames : Nat
  loopStart : Nat
  loopFrames : Nat
  loopReps : Nat
  outroStart : Nat
  outroFrames : Nat
  deriving DecidableEq, Repr

def computeXa2LoopPlan (effPlayFrames relLoopStart loopLength loopCount : Nat) : Xa2LoopPlanFlat :=
  if loopCount = 0 ∨ effPlayFrames = 0 then
    { hasLoop := false, infinite := false, introFrames := effPlayFrames,
      loopStart := 0, loopFrames := 0, loopReps := 0,
      outroStart := effPlayFrames, outroFrames := 0 }
  else if loopCount = 255 ∨ loopCount = 0xFFFFFFFF then
    let ls := if relLoopStart ≤ effPlayFrames then relLoopStart else effPlayFrames
    let avail := effPlayFrames - ls
    let lf := if loopLength = 0 then avail else if loopLength ≤ avail then loopLength else avail
    { hasLoop := true, infinite := true, introFrames := effPlayFrames,
      loopStart := ls, loopFrames := lf, loopReps := 0,
      outroStart := effPlayFrames, outroFrames := 0 }
  else
    let ls := if relLoopStart ≤ effPlayFrames then relLoopStart else effPlayFrames
    let avail := effPlayFrames - ls
    let lf := if loopLength = 0 then avail else if loopLength ≤ avail then loopLength else avail
    let reps := if loopCount ≤ 254 then loopCount else 254
    if lf = 0 then
      { hasLoop := false, infinite := false, introFrames := effPlayFrames,
        loopStart := ls, loopFrames := 0, loopReps := 0,
        outroStart := effPlayFrames, outroFrames := 0 }
    else
      let outStart := ls + lf
      { hasLoop := true, infinite := false, introFrames := ls,
        loopStart := ls, loopFrames := lf, loopReps := reps + 1,
        outroStart := outStart, outroFrames := effPlayFrames - outStart }

theorem xa2LoopPlan_slices_in_bounds (eff rel len cnt : Nat) :
    let p := computeXa2LoopPlan eff rel len cnt
    p.introFrames ≤ eff ∧
    p.loopStart + p.loopFrames ≤ eff ∧
    p.outroStart ≤ eff ∧
    p.outroStart + p.outroFrames = eff := by
  unfold computeXa2LoopPlan
  by_cases h0 : cnt = 0 ∨ eff = 0
  · simp only [h0, ↓reduceIte]; omega
  · simp only [h0, ↓reduceIte]
    by_cases hinf : cnt = 255 ∨ cnt = 0xFFFFFFFF
    · simp only [hinf, ↓reduceIte]
      by_cases hrel : rel ≤ eff
      · simp only [hrel, ↓reduceIte]
        by_cases hlen : len = 0
        · simp only [hlen, ↓reduceIte]; omega
        · simp only [hlen, ↓reduceIte]
          by_cases hle : len ≤ eff - rel
          · simp only [hle, ↓reduceIte]; omega
          · simp only [hle, ↓reduceIte]; omega
      · simp only [hrel, ↓reduceIte]
        by_cases hlen : len = 0
        · simp only [hlen, ↓reduceIte]; omega
        · simp only [hlen, ↓reduceIte]
          by_cases hle : len ≤ eff - eff
          · simp only [hle, ↓reduceIte]; omega
          · simp only [hle, ↓reduceIte]; omega
    · simp only [hinf, ↓reduceIte]
      by_cases hrel : rel ≤ eff
      · simp only [hrel, ↓reduceIte]
        by_cases hlen : len = 0
        · simp only [hlen, ↓reduceIte]
          split <;> (dsimp only; omega)
        · simp only [hlen, ↓reduceIte]
          by_cases hle : len ≤ eff - rel
          · simp only [hle, ↓reduceIte]
            split <;> (dsimp only; omega)
          · simp only [hle, ↓reduceIte]
            split <;> (dsimp only; omega)
      · simp only [hrel, ↓reduceIte]
        by_cases hlen : len = 0
        · simp only [hlen, ↓reduceIte]
          split <;> (dsimp only; omega)
        · simp only [hlen, ↓reduceIte]
          by_cases hle : len ≤ eff - eff
          · simp only [hle, ↓reduceIte]
            split <;> (dsimp only; omega)
          · simp only [hle, ↓reduceIte]
            split <;> (dsimp only; omega)

theorem xa2LoopPlan_zero_length_loops_to_end (eff rel cnt : Nat)
    (heff : eff > 0) (hrel : rel < eff) (hcnt1 : cnt ≥ 1) (hcnt2 : cnt < 255) :
    let p := computeXa2LoopPlan eff rel 0 cnt
    p.hasLoop = true ∧ p.infinite = false ∧ p.loopStart = rel ∧
    p.loopFrames = eff - rel ∧ p.outroFrames = 0 ∧ p.loopReps = cnt + 1 := by
  unfold computeXa2LoopPlan
  have h1 : ¬(cnt = 0 ∨ eff = 0) := by omega
  have h2 : ¬(cnt = 255 ∨ cnt = 0xFFFFFFFF) := by omega
  have h3 : rel ≤ eff := by omega
  have h4 : eff - rel ≠ 0 := by omega
  have h5 : cnt ≤ 254 := by omega
  simp [h1, h2, h3, h4, h5]

/-- XAudio2 stream discontinuity state transition:
    op=0 (Discontinuity) -> true; op=1 (Submit) | op=2 (Flush) | op=3 (Start) -> false;
    other ops preserve `cur`. -/
def stepXa2Discontinuity (cur : Bool) (op : Nat) : Bool :=
  if op = 0 then true
  else if op ≤ 3 then false
  else cur

theorem xa2Discontinuity_cleared_on_submit_flush_start (cur : Bool) (op : Nat)
    (h1 : 1 ≤ op) (h2 : op ≤ 3) :
    stepXa2Discontinuity cur op = false := by
  unfold stepXa2Discontinuity
  have hne : op ≠ 0 := by omega
  simp only [hne, h2, ↓reduceIte]

/-- XAudio2 bus gain combiner in milli-gain units (1000 = 1.0x):
    - `hasExplicitSends = true` with `sendCount = 0` is sinkless (gain = 0).
    - `hasExplicitSends = false` routes directly to MasteringVoice (`masterGainMilli`).
    - Explicit sends use `maxSendGainMilli` (no averaging dilution with muted aux sends)
      and multiply by `masterGainMilli` only when routing via a submix (no double master). -/
def xa2ResolveBusGainMilli
    (hasExplicitSends : Bool) (sendCount maxSendGainMilli : Nat)
    (routesViaSubmix : Bool) (masterGainMilli : Nat) : Nat :=
  if !hasExplicitSends then
    masterGainMilli
  else if sendCount = 0 then
    0
  else if routesViaSubmix then
    (maxSendGainMilli * masterGainMilli) / 1000
  else
    maxSendGainMilli

theorem xa2BusGain_sinkless_is_zero (maxG mG : Nat) (sub : Bool) :
    xa2ResolveBusGainMilli true 0 maxG sub mG = 0 := rfl

theorem xa2BusGain_default_uses_master (sc maxG mG : Nat) (sub : Bool) :
    xa2ResolveBusGainMilli false sc maxG sub mG = mG := rfl

theorem xa2BusGain_direct_master_no_double (sc maxG mG : Nat) (hsc : sc > 0) :
    xa2ResolveBusGainMilli true sc maxG false mG = maxG := by
  unfold xa2ResolveBusGainMilli
  have hne : sc ≠ 0 := by omega
  simp [hne]

/-- AVRT thread-ordering-group deadline pacing without >1s drift or 64-bit overflow. -/
structure AvrtPacingFlat where
  waitMs : Nat
  nextTargetTicks : Nat
  completed : Bool
  deriving DecidableEq, Repr

def avrtComputePacing
    (nowTicks targetTicks periodTicks qpcFreq maxWaitMs : Nat) : AvrtPacingFlat :=
  let effPeriod := if periodTicks = 0 then 1 else periodTicks
  if qpcFreq = 0 ∨ targetTicks ≤ nowTicks then
    { waitMs := 0, nextTargetTicks := nowTicks + effPeriod, completed := true }
  else
    let remTicks := targetTicks - nowTicks
    let rawMs := (remTicks * 1000) / qpcFreq
    let fullMs := if rawMs = 0 then 1 else rawMs
    if fullMs ≤ maxWaitMs then
      { waitMs := fullMs, nextTargetTicks := targetTicks + effPeriod, completed := true }
    else
      { waitMs := maxWaitMs, nextTargetTicks := targetTicks, completed := false }

theorem avrtPacing_wait_bounded (now target per freq maxW : Nat) :
    (avrtComputePacing now target per freq maxW).waitMs ≤ maxW := by
  unfold avrtComputePacing
  by_cases h1 : freq = 0 ∨ target ≤ now
  · simp only [h1, ↓reduceIte]; exact Nat.zero_le _
  · simp only [h1, ↓reduceIte]
    by_cases h2 : (if (target - now) * 1000 / freq = 0 then 1 else (target - now) * 1000 / freq) ≤ maxW
    · simp only [h2, ↓reduceIte]
    · simp only [h2, ↓reduceIte]; exact Nat.le_refl _

theorem avrtPacing_no_premature_advance_on_chunk (now target per freq maxW : Nat)
    (hchunk : (avrtComputePacing now target per freq maxW).completed = false) :
    (avrtComputePacing now target per freq maxW).nextTargetTicks = target := by
  unfold avrtComputePacing at hchunk ⊢
  by_cases h1 : freq = 0 ∨ target ≤ now
  · simp only [h1, ↓reduceIte] at hchunk
    exact absurd hchunk (by decide)
  · simp only [h1, ↓reduceIte] at hchunk ⊢
    by_cases h2 : (if (target - now) * 1000 / freq = 0 then 1 else (target - now) * 1000 / freq) ≤ maxW
    · simp only [h2, ↓reduceIte] at hchunk
      exact absurd hchunk (by decide)
    · simp only [h2, ↓reduceIte]

end DxcaCore.FrontendProtocols
