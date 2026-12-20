/-!
# DirectSound Circular Buffer Slices, Notify Crossing & Unbounded Cursor Safety

Proves unbounded modular-arithmetic safety for:
1. `dxca::dsound::computeCircularLockSlices` (2-segment circular Lock/Unlock split)
2. `dxca::dsound::circularOffsetCrossed` (circular notification threshold crossing)
3. `dxca::protocol::CircularCursorModel` (zero read-while-write overlap for any `bufferBytes > leadBytes`)
-/

namespace DxcaCore.CircularCursor

/-! ## 1. DirectSound 2-Segment Circular Lock Split -/

structure LockSlices where
  off1 : Nat
  len1 : Nat
  off2 : Nat
  len2 : Nat
  deriving DecidableEq, Repr

/-- Exact Nat model of `dxca::dsound::computeCircularLockSlices`. -/
def computeCircularLockSlices (bufBytes offset reqBytes : Nat) (entireBuffer : Bool) :
    Option LockSlices :=
  if bufBytes = 0 then
    none
  else if entireBuffer then
    some { off1 := 0, len1 := bufBytes, off2 := 0, len2 := 0 }
  else if offset ≥ bufBytes ∨ reqBytes = 0 ∨ reqBytes > bufBytes then
    none
  else
    let tail := bufBytes - offset
    if reqBytes ≤ tail then
      some { off1 := offset, len1 := reqBytes, off2 := 0, len2 := 0 }
    else
      some { off1 := offset, len1 := tail, off2 := 0, len2 := reqBytes - tail }

theorem lockSlices_sum (bufBytes offset reqBytes : Nat) (entire : Bool) (sl : LockSlices)
    (h : computeCircularLockSlices bufBytes offset reqBytes entire = some sl) :
    sl.len1 + sl.len2 = (if entire then bufBytes else reqBytes) := by
  unfold computeCircularLockSlices at h
  split at h
  · cases h
  · split at h
    · rename_i _ hent
      injection h with h; subst h
      simp [hent]
    · rename_i _ hnent
      split at h
      · cases h
      · dsimp only at h
        split at h
        · injection h with h; subst h; simp [hnent]
        · injection h with h; subst h; simp [hnent]; omega

theorem lockSlices_in_bounds (bufBytes offset reqBytes : Nat) (entire : Bool) (sl : LockSlices)
    (h : computeCircularLockSlices bufBytes offset reqBytes entire = some sl) :
    sl.off1 + sl.len1 ≤ bufBytes ∧ sl.off2 + sl.len2 ≤ bufBytes := by
  unfold computeCircularLockSlices at h
  split at h
  · cases h
  · split at h
    · injection h with h; subst h; dsimp; omega
    · split at h
      · cases h
      · dsimp only at h
        split at h
        · injection h with h; subst h; dsimp; omega
        · injection h with h; subst h; dsimp; omega

theorem lockSlices_disjoint (bufBytes offset reqBytes : Nat) (entire : Bool) (sl : LockSlices)
    (h : computeCircularLockSlices bufBytes offset reqBytes entire = some sl)
    (hwrap : sl.len2 > 0) :
    sl.off2 = 0 ∧ sl.off2 + sl.len2 ≤ sl.off1 := by
  unfold computeCircularLockSlices at h
  split at h
  · cases h
  · split at h
    · injection h with h; subst h; simp at hwrap
    · split at h
      · cases h
      · dsimp only at h
        split at h
        · injection h with h; subst h; simp at hwrap
        · injection h with h; subst h; dsimp; omega

theorem lockSlices_rejects_zero_buf (offset reqBytes : Nat) (entire : Bool) :
    computeCircularLockSlices 0 offset reqBytes entire = none := by
  simp [computeCircularLockSlices]

/-! ## 2. DirectSound Circular Notification Crossing -/

/-- Exact Nat model of `dxca::dsound::circularOffsetCrossed`. -/
def circularOffsetCrossed (prevPos curPos targetPos bufBytes : Nat) : Bool :=
  if bufBytes = 0 ∨ targetPos ≥ bufBytes then
    false
  else
    let p := prevPos % bufBytes
    let c := curPos % bufBytes
    if p = c then
      false
    else if p < c then
      decide (targetPos > p ∧ targetPos ≤ c)
    else
      decide (targetPos > p ∨ targetPos ≤ c)

theorem crossed_same_pos_false (prevPos curPos targetPos bufBytes : Nat)
    (heq : prevPos % bufBytes = curPos % bufBytes) :
    circularOffsetCrossed prevPos curPos targetPos bufBytes = false := by
  unfold circularOffsetCrossed
  split
  · rfl
  · simp [heq]

theorem crossed_oob_target_false (prevPos curPos targetPos bufBytes : Nat)
    (hoob : bufBytes = 0 ∨ targetPos ≥ bufBytes) :
    circularOffsetCrossed prevPos curPos targetPos bufBytes = false := by
  unfold circularOffsetCrossed
  simp [hoob]

theorem crossed_step_one_iff (p target bufBytes : Nat)
    (hbuf : bufBytes ≥ 2) (hp : p < bufBytes) (ht : target < bufBytes) :
    circularOffsetCrossed p ((p + 1) % bufBytes) target bufBytes =
      decide (target = (p + 1) % bufBytes) := by
  unfold circularOffsetCrossed
  have hnotoob : ¬(bufBytes = 0 ∨ target ≥ bufBytes) := by omega
  have hpmod : p % bufBytes = p := Nat.mod_eq_of_lt hp
  have hcmod : ((p + 1) % bufBytes) % bufBytes = (p + 1) % bufBytes := Nat.mod_mod _ _
  simp only [hnotoob, ↓reduceIte, hpmod, hcmod]
  by_cases hwrap : p + 1 < bufBytes
  · have hstep : (p + 1) % bufBytes = p + 1 := Nat.mod_eq_of_lt hwrap
    have hne : p ≠ p + 1 := by omega
    have hlt : p < p + 1 := by omega
    simp only [hstep, hne, ↓reduceIte, hlt]
    by_cases heq : target = p + 1
    · subst heq; simp
    · simp [heq]; omega
  · have hpeq : p + 1 = bufBytes := by omega
    have hstep : (p + 1) % bufBytes = 0 := by rw [hpeq, Nat.mod_self]
    have hne : p ≠ 0 := by omega
    have hnotlt : ¬(p < 0) := by omega
    simp only [hstep, hne, ↓reduceIte, hnotlt]
    by_cases heq : target = 0
    · subst heq; simp
    · simp [heq]; omega

/-! ## 3. Unbounded `CircularCursorModel` Read/Write Separation -/

structure State where
  bufferBytes : Nat
  leadBytes : Nat
  playPos : Nat
  lockedStart : Nat
  lockedLen : Nat
  isLocked : Bool
  cursorWraps : Nat
  safeLockCommits : Nat
  rejectedOverlapLocks : Nat
  deriving DecidableEq, Repr

def inRangeCircular (bufferBytes pos start len : Nat) : Bool :=
  if len = 0 ∨ bufferBytes = 0 then
    false
  else if len ≥ bufferBytes then
    true
  else
    let endPos := start + len
    if pos ≥ start ∧ pos < endPos then
      true
    else
      decide (endPos > bufferBytes ∧ pos < endPos % bufferBytes)

def init (bufferBytes leadBytes : Nat) : State :=
  { bufferBytes := bufferBytes
    leadBytes := leadBytes
    playPos := 0
    lockedStart := 0
    lockedLen := 0
    isLocked := false
    cursorWraps := 0
    safeLockCommits := 0
    rejectedOverlapLocks := 0 }

def noReadWhileWriteOverlap (s : State) : Prop :=
  ¬(s.isLocked = true ∧ inRangeCircular s.bufferBytes s.playPos s.lockedStart s.lockedLen = true)

def Inv (s : State) : Prop :=
  s.bufferBytes > 0 ∧
  s.leadBytes > 0 ∧
  s.leadBytes < s.bufferBytes ∧
  s.playPos < s.bufferBytes ∧
  noReadWhileWriteOverlap s

def advancePlay (s : State) : Option State :=
  if s.bufferBytes = 0 then
    none
  else
    let nextPlay := (s.playPos + 1) % s.bufferBytes
    if s.isLocked ∧ inRangeCircular s.bufferBytes nextPlay s.lockedStart s.lockedLen then
      none
    else
      some { s with
        playPos := nextPlay
        cursorWraps := if nextPlay < s.playPos then s.cursorWraps + 1 else s.cursorWraps }

def beginLockWrite (s : State) (len : Nat) (forceOverlapOnPlay : Bool) : Option State :=
  if s.isLocked ∨ len = 0 ∨ s.bufferBytes ≤ s.leadBytes then
    none
  else
    let maxSafeLen := s.bufferBytes - s.leadBytes
    if len > maxSafeLen then
      none
    else if forceOverlapOnPlay then
      none
    else
      let start := (s.playPos + s.leadBytes) % s.bufferBytes
      some { s with lockedStart := start, lockedLen := len, isLocked := true }

def endLockWrite (s : State) : Option State :=
  if !s.isLocked then
    none
  else
    some { s with isLocked := false, lockedLen := 0, safeLockCommits := s.safeLockCommits + 1 }

theorem init_inv (buf lead : Nat) (hlead : lead > 0) (hlt : lead < buf) :
    Inv (init buf lead) := by
  refine ⟨by dsimp [init]; omega, hlead, hlt, by dsimp [init]; omega, ?_⟩
  intro ⟨hlock, _⟩
  cases hlock

theorem inv_noReadWhileWriteOverlap (s : State) (h : Inv s) : noReadWhileWriteOverlap s := h.2.2.2.2

theorem advancePlay_inv (s s' : State) (h : Inv s) (hstep : advancePlay s = some s') : Inv s' := by
  unfold advancePlay at hstep
  split at hstep
  · cases hstep
  · rename_i hne
    dsimp only at hstep
    split at hstep
    · cases hstep
    · rename_i hsafe
      injection hstep with hstep
      subst hstep
      rcases h with ⟨hbuf, hlead, hlt, _, _⟩
      refine ⟨hbuf, hlead, hlt, Nat.mod_lt _ hbuf, ?_⟩
      intro ⟨hlock, hin⟩
      exact hsafe ⟨hlock, hin⟩

private theorem safe_lock_excludes_play (buf lead play len : Nat)
    (hlead : lead > 0) (hlt : lead < buf) (hplay : play < buf)
    (hlenPos : len > 0) (hlenMax : len ≤ buf - lead) :
    inRangeCircular buf play ((play + lead) % buf) len = false := by
  unfold inRangeCircular
  have h1 : ¬(len = 0 ∨ buf = 0) := by omega
  have h2 : ¬(len ≥ buf) := by omega
  simp only [h1, h2, ↓reduceIte]
  by_cases hsum : play + lead < buf
  · have hstart : (play + lead) % buf = play + lead := Nat.mod_eq_of_lt hsum
    have hnot1 : ¬(play ≥ play + lead ∧ play < play + lead + len) := by omega
    simp only [hstart, hnot1, ↓reduceIte, decide_eq_false_iff_not, not_and]
    intro hover
    have hrem : (play + lead + len) % buf = play + lead + len - buf := by
      have hlt2 : play + lead + len - buf < buf := by omega
      have heq : play + lead + len = (play + lead + len - buf) + buf := by omega
      conv => lhs; rw [heq]
      rw [Nat.add_mod_right, Nat.mod_eq_of_lt hlt2]
    omega
  · have hstart : (play + lead) % buf = play + lead - buf := by
      have hlt2 : play + lead - buf < buf := by omega
      have heq : play + lead = (play + lead - buf) + buf := by omega
      conv => lhs; rw [heq]
      rw [Nat.add_mod_right, Nat.mod_eq_of_lt hlt2]
    have hnot1 : ¬(play ≥ play + lead - buf ∧ play < play + lead - buf + len) := by omega
    simp only [hstart, hnot1, ↓reduceIte, decide_eq_false_iff_not, not_and]
    intro hover
    omega

theorem beginLockWrite_inv (s s' : State) (len : Nat) (forceOverlap : Bool) (h : Inv s)
    (hstep : beginLockWrite s len forceOverlap = some s') : Inv s' := by
  unfold beginLockWrite at hstep
  split at hstep
  · cases hstep
  · rename_i hpre
    dsimp only at hstep
    split at hstep
    · cases hstep
    · rename_i hlenok
      split at hstep
      · cases hstep
      · injection hstep with hstep
        subst hstep
        rcases h with ⟨hbuf, hlead, hlt, hplay, _⟩
        refine ⟨hbuf, hlead, hlt, hplay, ?_⟩
        intro ⟨_, hin⟩
        have hfalse := safe_lock_excludes_play s.bufferBytes s.leadBytes s.playPos len
          hlead hlt hplay (by omega) (by omega)
        rw [hfalse] at hin
        cases hin

theorem endLockWrite_inv (s s' : State) (h : Inv s)
    (hstep : endLockWrite s = some s') : Inv s' := by
  unfold endLockWrite at hstep
  split at hstep
  · cases hstep
  · injection hstep with hstep
    subst hstep
    rcases h with ⟨hbuf, hlead, hlt, hplay, _⟩
    refine ⟨hbuf, hlead, hlt, hplay, ?_⟩
    intro ⟨hlock, _⟩
    cases hlock

/-- Flat POD projection of `computeCircularLockSlices` for direct C++23 `dxca_cpp_fn%` extraction. -/
structure LockSlicesFlat where
  ok : Bool
  off1 : Nat
  len1 : Nat
  off2 : Nat
  len2 : Nat
  deriving DecidableEq, Repr

def computeCircularLockSlicesFlat (bufBytes offset reqBytes : Nat) (entireBuffer : Bool) :
    LockSlicesFlat :=
  if bufBytes = 0 then
    { ok := false, off1 := 0, len1 := 0, off2 := 0, len2 := 0 }
  else if entireBuffer then
    { ok := true, off1 := 0, len1 := bufBytes, off2 := 0, len2 := 0 }
  else if offset ≥ bufBytes ∨ reqBytes = 0 ∨ reqBytes > bufBytes then
    { ok := false, off1 := 0, len1 := 0, off2 := 0, len2 := 0 }
  else
    let tail := bufBytes - offset
    if reqBytes ≤ tail then
      { ok := true, off1 := offset, len1 := reqBytes, off2 := 0, len2 := 0 }
    else
      { ok := true, off1 := offset, len1 := tail, off2 := 0, len2 := reqBytes - tail }

theorem computeCircularLockSlicesFlat_matches (bufBytes offset reqBytes : Nat) (entire : Bool) :
    (computeCircularLockSlicesFlat bufBytes offset reqBytes entire).ok =
      (computeCircularLockSlices bufBytes offset reqBytes entire).isSome := by
  unfold computeCircularLockSlicesFlat computeCircularLockSlices
  split
  · rfl
  · split
    · rfl
    · split
      · rfl
      · dsimp only; split <;> rfl

/-- Exact-size validation for fixed-size DirectSound COM structs (`DSCAPS`, `DSBCAPS`,
    `DS3DLISTENER`, `DS3DBUFFER`, `DSEFFECTDESC`, `DSCCAPS`, `DSCBCAPS`). -/
def validateDsStructSize (actualSize expectedSize : Nat) : Bool :=
  actualSize == expectedSize

/-- Bounded write length for DirectSound out-structs: returns `expectedSize` iff
    `actualSize = expectedSize`, and `0` otherwise so uninitialized oversized `dwSize`
    values (e.g., Oblivion `BSAudioManager`) can never overrun caller stack memory. -/
def boundedDsStructWriteBytes (actualSize expectedSize : Nat) : Nat :=
  if actualSize = expectedSize then expectedSize else 0

/-- Versioned DirectSound struct size check (`DSBUFFERDESC1`/`DSBUFFERDESC`,
    `DSCBUFFERDESC1`/`DSCBUFFERDESC`). -/
def validateDsVersionedStructSize (actualSize legacySize currentSize : Nat) : Bool :=
  actualSize == legacySize || actualSize == currentSize

/-- DirectSound secondary buffer flag compatibility: DirectSound 8 rejects
    `DSBCAPS_CTRL3D (0x10) | DSBCAPS_CTRLPAN (0x40)` (`0x50 = 80`) together, whereas
    DirectSound 7 (`DirectSoundCreate` / `CLSID_DirectSound`, e.g., 3DMark2001SE
    `sndmfc.dll`) allows them together. -/
def validateDsSecondaryFlags (isDs8 : Bool) (dwFlags : Nat) : Bool :=
  if isDs8 then
    (dwFlags &&& 80) != 80
  else
    true

theorem boundedDsStructWriteBytes_le_expected (actual expected : Nat) :
    boundedDsStructWriteBytes actual expected ≤ expected := by
  unfold boundedDsStructWriteBytes
  split <;> omega

theorem boundedDsStructWriteBytes_rejects_oversize (actual expected : Nat)
    (h : actual > expected) :
    boundedDsStructWriteBytes actual expected = 0 := by
  unfold boundedDsStructWriteBytes
  have hne : actual ≠ expected := by omega
  simp [hne]

theorem boundedDsStructWriteBytes_rejects_undersize (actual expected : Nat)
    (h : actual < expected) :
    boundedDsStructWriteBytes actual expected = 0 := by
  unfold boundedDsStructWriteBytes
  have hne : actual ≠ expected := by omega
  simp [hne]

theorem boundedDsStructWriteBytes_exact_iff (actual expected : Nat) (hpos : expected > 0) :
    boundedDsStructWriteBytes actual expected = expected ↔
      validateDsStructSize actual expected = true := by
  unfold boundedDsStructWriteBytes validateDsStructSize
  by_cases h : actual = expected
  · simp [h]
  · simp [h]; omega

theorem validateDsVersionedStructSize_rejects_other (actual legacy current : Nat)
    (h1 : actual ≠ legacy) (h2 : actual ≠ current) :
    validateDsVersionedStructSize actual legacy current = false := by
  unfold validateDsVersionedStructSize
  simp [h1, h2]

theorem validateDsSecondaryFlags_ds7_allows_all (dwFlags : Nat) :
    validateDsSecondaryFlags false dwFlags = true := by
  rfl

theorem validateDsSecondaryFlags_ds8_rejects_ctrl3d_ctrlpan (dwFlags : Nat)
    (h : (dwFlags &&& 80) = 80) :
    validateDsSecondaryFlags true dwFlags = false := by
  unfold validateDsSecondaryFlags
  simp [h]

end DxcaCore.CircularCursor
