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

/-- Exact Nat model of `dxca::dsound::computeCircularLockSlices`.
    Matches Windows DirectSound 8 semantics: when `entireBuffer = true`, locks `bufBytes`
    bytes starting at `offset` (wrapping `[offset..bufBytes)` + `[0..offset)` and rejecting
    `offset ≥ bufBytes`). -/
def computeCircularLockSlices (bufBytes offset reqBytes : Nat) (entireBuffer : Bool) :
    Option LockSlices :=
  if bufBytes = 0 ∨ offset ≥ bufBytes then
    none
  else
    let effReq := if entireBuffer then bufBytes else reqBytes
    if effReq = 0 ∨ effReq > bufBytes then
      none
    else
      let tail := bufBytes - offset
      if effReq ≤ tail then
        some { off1 := offset, len1 := effReq, off2 := 0, len2 := 0 }
      else
        some { off1 := offset, len1 := tail, off2 := 0, len2 := effReq - tail }

theorem lockSlices_sum (bufBytes offset reqBytes : Nat) (entire : Bool) (sl : LockSlices)
    (h : computeCircularLockSlices bufBytes offset reqBytes entire = some sl) :
    sl.len1 + sl.len2 = (if entire then bufBytes else reqBytes) := by
  unfold computeCircularLockSlices at h
  cases entire
  · simp only [Bool.false_eq_true, ↓reduceIte] at h ⊢
    split at h
    · cases h
    · split at h
      · cases h
      · split at h
        · injection h with h; subst h; simp
        · injection h with h; subst h; simp; omega
  · simp only [↓reduceIte] at h ⊢
    split at h
    · cases h
    · split at h
      · cases h
      · split at h
        · injection h with h; subst h; simp
        · injection h with h; subst h; simp

theorem lockSlices_in_bounds (bufBytes offset reqBytes : Nat) (entire : Bool) (sl : LockSlices)
    (h : computeCircularLockSlices bufBytes offset reqBytes entire = some sl) :
    sl.off1 + sl.len1 ≤ bufBytes ∧ sl.off2 + sl.len2 ≤ bufBytes := by
  unfold computeCircularLockSlices at h
  cases entire
  · simp only [Bool.false_eq_true, ↓reduceIte] at h
    split at h
    · cases h
    · split at h
      · cases h
      · split at h
        · injection h with h; subst h; dsimp; omega
        · injection h with h; subst h; dsimp; omega
  · simp only [↓reduceIte] at h
    split at h
    · cases h
    · split at h
      · cases h
      · split at h
        · injection h with h; subst h; dsimp; omega
        · injection h with h; subst h; dsimp; omega

theorem lockSlices_disjoint (bufBytes offset reqBytes : Nat) (entire : Bool) (sl : LockSlices)
    (h : computeCircularLockSlices bufBytes offset reqBytes entire = some sl)
    (hwrap : sl.len2 > 0) :
    sl.off2 = 0 ∧ sl.off2 + sl.len2 ≤ sl.off1 := by
  unfold computeCircularLockSlices at h
  cases entire
  · simp only [Bool.false_eq_true, ↓reduceIte] at h
    split at h
    · cases h
    · split at h
      · cases h
      · split at h
        · injection h with h; subst h; simp at hwrap
        · injection h with h; subst h; dsimp; omega
  · simp only [↓reduceIte] at h
    split at h
    · cases h
    · split at h
      · cases h
      · split at h
        · injection h with h; subst h; simp at hwrap
        · injection h with h; subst h; dsimp; omega

theorem lockSlices_rejects_zero_buf (offset reqBytes : Nat) (entire : Bool) :
    computeCircularLockSlices 0 offset reqBytes entire = none := by
  simp [computeCircularLockSlices]

theorem lockSlices_entire_offset_wrap (bufBytes offset reqBytes : Nat)
    (hpos : 0 < offset) (hlt : offset < bufBytes) :
    computeCircularLockSlices bufBytes offset reqBytes true =
      some { off1 := offset, len1 := bufBytes - offset, off2 := 0, len2 := offset } := by
  unfold computeCircularLockSlices
  have h1 : ¬ (bufBytes = 0 ∨ offset ≥ bufBytes) := by omega
  have h2 : ¬ (bufBytes = 0 ∨ bufBytes > bufBytes) := by omega
  have h3 : ¬ (bufBytes ≤ bufBytes - offset) := by omega
  simp only [h1, ↓reduceIte, h2, h3]
  have hsub : bufBytes - (bufBytes - offset) = offset := by omega
  simp [hsub]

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
  if bufBytes = 0 ∨ offset ≥ bufBytes then
    { ok := false, off1 := 0, len1 := 0, off2 := 0, len2 := 0 }
  else
    let effReq := if entireBuffer then bufBytes else reqBytes
    if effReq = 0 ∨ effReq > bufBytes then
      { ok := false, off1 := 0, len1 := 0, off2 := 0, len2 := 0 }
    else
      let tail := bufBytes - offset
      if effReq ≤ tail then
        { ok := true, off1 := offset, len1 := effReq, off2 := 0, len2 := 0 }
      else
        { ok := true, off1 := offset, len1 := tail, off2 := 0, len2 := effReq - tail }

theorem computeCircularLockSlicesFlat_matches (bufBytes offset reqBytes : Nat) (entire : Bool) :
    (computeCircularLockSlicesFlat bufBytes offset reqBytes entire).ok =
      (computeCircularLockSlices bufBytes offset reqBytes entire).isSome := by
  unfold computeCircularLockSlicesFlat computeCircularLockSlices
  cases entire
  · simp only [Bool.false_eq_true, ↓reduceIte]
    split
    · rfl
    · split
      · rfl
      · split <;> rfl
  · simp only [↓reduceIte]
    split
    · rfl
    · split
      · rfl
      · split <;> rfl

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

/-- Pairwise circular lock overlap test on `[0, bufBytes)`:
    two non-empty circular arcs `[offA, offA + lenA)` and `[offB, offB + lenB)` overlap
    iff `offA % bufBytes ∈ B` or `offB % bufBytes ∈ A`. -/
def locksOverlapCircular (bufBytes offA lenA offB lenB : Nat) : Bool :=
  if bufBytes = 0 ∨ lenA = 0 ∨ lenB = 0 then
    false
  else
    let a := offA % bufBytes
    let b := offB % bufBytes
    inRangeCircular bufBytes a b lenB || inRangeCircular bufBytes b a lenA

theorem locksOverlapCircular_symm (bufBytes offA lenA offB lenB : Nat) :
    locksOverlapCircular bufBytes offA lenA offB lenB =
      locksOverlapCircular bufBytes offB lenB offA lenA := by
  unfold locksOverlapCircular
  by_cases h : bufBytes = 0 ∨ lenA = 0 ∨ lenB = 0
  · have h2 : bufBytes = 0 ∨ lenB = 0 ∨ lenA = 0 := by omega
    simp [h, h2]
  · have h2 : ¬ (bufBytes = 0 ∨ lenB = 0 ∨ lenA = 0) := by omega
    simp only [h, h2, ↓reduceIte]
    exact Bool.or_comm _ _

theorem locksOverlapCircular_empty_false (bufBytes offA lenA offB lenB : Nat)
    (h : lenA = 0 ∨ lenB = 0) :
    locksOverlapCircular bufBytes offA lenA offB lenB = false := by
  unfold locksOverlapCircular
  have hc : bufBytes = 0 ∨ lenA = 0 ∨ lenB = 0 := by omega
  simp [hc]

theorem locksOverlapCircular_self_true (bufBytes off len : Nat)
    (hbuf : bufBytes > 0) (hlen : len > 0) :
    locksOverlapCircular bufBytes off len off len = true := by
  unfold locksOverlapCircular
  have hc : ¬ (bufBytes = 0 ∨ len = 0 ∨ len = 0) := by omega
  simp only [hc, ↓reduceIte]
  suffices hin : inRangeCircular bufBytes (off % bufBytes) (off % bufBytes) len = true by
    simp [hin]
  unfold inRangeCircular
  have h1 : ¬ (len = 0 ∨ bufBytes = 0) := by omega
  simp only [h1, ↓reduceIte]
  split
  · rfl
  · have h2 : off % bufBytes ≥ off % bufBytes ∧ off % bufBytes < off % bufBytes + len := by omega
    simp [h2]

/-- DirectSound `IDirectSoundNotify` offset-crossing predicate that suppresses false
    offset-0 notifications when a one-shot buffer naturally completes and resets its
    hardware cursor to `0` (`DSBPN_OFFSETSTOP` is signaled instead). -/
def notifyOffsetCrossedSafe
    (prevPos curPos targetPos bufBytes : Nat) (looping curPlaying : Bool) : Bool :=
  if bufBytes = 0 ∨ targetPos ≥ bufBytes then
    false
  else if !looping && !curPlaying && (curPos % bufBytes == 0) && (targetPos == 0) then
    false
  else
    circularOffsetCrossed prevPos curPos targetPos bufBytes

theorem notifyOffsetCrossedSafe_oneshot_eob_no_zero (prevPos bufBytes : Nat) :
    notifyOffsetCrossedSafe prevPos 0 0 bufBytes false false = false := by
  unfold notifyOffsetCrossedSafe
  split
  · rfl
  · simp

theorem notifyOffsetCrossedSafe_looping_eq (prevPos curPos targetPos bufBytes : Nat) (p : Bool) :
    notifyOffsetCrossedSafe prevPos curPos targetPos bufBytes true p =
      circularOffsetCrossed prevPos curPos targetPos bufBytes := by
  unfold notifyOffsetCrossedSafe
  split
  · rename_i hoob
    exact (crossed_oob_target_false prevPos curPos targetPos bufBytes hoob).symm
  · simp

/-- Block-aligned capture cursor pair (`capturePos`, `readPos`) for `IDirectSoundCaptureBuffer::GetCurrentPosition`. -/
structure CaptureCursorFlat where
  capturePos : Nat
  readPos : Nat
  deriving DecidableEq, Repr

def computeCaptureCursorsFlat (readCursor blockAlign bufBytes : Nat) (capturing : Bool) :
    CaptureCursorFlat :=
  if bufBytes = 0 ∨ blockAlign = 0 then
    { capturePos := 0, readPos := 0 }
  else
    let rp := ((readCursor % bufBytes) / blockAlign) * blockAlign
    if !capturing then
      { capturePos := rp, readPos := rp }
    else
      let maxLead := ((bufBytes / 4) / blockAlign) * blockAlign
      let lead := min (blockAlign * 64) maxLead
      let cp := (rp + lead) % bufBytes
      { capturePos := cp, readPos := rp }

theorem computeCaptureCursorsFlat_bounds (readCursor blockAlign bufBytes : Nat) (cap : Bool)
    (hbuf : bufBytes > 0) :
    let c := computeCaptureCursorsFlat readCursor blockAlign bufBytes cap
    c.capturePos < bufBytes ∧ c.readPos < bufBytes := by
  unfold computeCaptureCursorsFlat
  dsimp only
  split
  · exact ⟨hbuf, hbuf⟩
  · have hrp : ((readCursor % bufBytes) / blockAlign) * blockAlign < bufBytes := by
      have hdiv : ((readCursor % bufBytes) / blockAlign) * blockAlign ≤ readCursor % bufBytes :=
        Nat.mul_div_le (readCursor % bufBytes) blockAlign |> fun h => by rw [Nat.mul_comm]; exact h
      have hmod : readCursor % bufBytes < bufBytes := Nat.mod_lt _ hbuf
      omega
    split
    · exact ⟨hrp, hrp⟩
    · exact ⟨Nat.mod_lt _ hbuf, hrp⟩

theorem computeCaptureCursorsFlat_aligned (readCursor blockAlign bufBytes : Nat) (cap : Bool)
    (_hba : blockAlign > 0) (hdiv : bufBytes % blockAlign = 0) :
    let c := computeCaptureCursorsFlat readCursor blockAlign bufBytes cap
    c.capturePos % blockAlign = 0 ∧ c.readPos % blockAlign = 0 := by
  unfold computeCaptureCursorsFlat
  dsimp only
  split
  · exact ⟨Nat.zero_mod _, Nat.zero_mod _⟩
  · have hrp : (((readCursor % bufBytes) / blockAlign) * blockAlign) % blockAlign = 0 :=
      Nat.mul_mod_left _ _
    split
    · exact ⟨hrp, hrp⟩
    · refine ⟨?_, hrp⟩
      have hlead : min (blockAlign * 64) (((bufBytes / 4) / blockAlign) * blockAlign) % blockAlign = 0 := by
        by_cases hle : blockAlign * 64 ≤ ((bufBytes / 4) / blockAlign) * blockAlign
        · rw [Nat.min_eq_left hle]; exact Nat.mul_mod_right _ _
        · rw [Nat.min_eq_right (by omega)]; exact Nat.mul_mod_left _ _
      have hsum : ((((readCursor % bufBytes) / blockAlign) * blockAlign) +
          min (blockAlign * 64) (((bufBytes / 4) / blockAlign) * blockAlign)) % blockAlign = 0 := by
        rw [Nat.add_mod, hrp, hlead]; simp
      have hmod : ∀ x, (x % bufBytes) % blockAlign = x % blockAlign := by
        intro x
        have hq : bufBytes = blockAlign * (bufBytes / blockAlign) := by
          have := Nat.div_add_mod bufBytes blockAlign
          omega
        conv => lhs; rw [hq]
        exact Nat.mod_mul_right_mod x blockAlign (bufBytes / blockAlign)
      rw [hmod]
      exact hsum

end DxcaCore.CircularCursor
