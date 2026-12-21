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

/-- DirectSound `CreateSoundBuffer` flag & buffer-size validation (DS7 & DS8):
    returns `0 = DS_OK`, `1 = DSERR_INVALIDPARAM`, `2 = DSERR_BUFFERTOOSMALL`.
    Enforces primary illegal-flag mask (`0x7C1A2`), secondary `LOCHARDWARE|LOCSOFTWARE` and
    `LOCDEFER` exclusions, DS8 `CTRL3D|CTRLPAN`, `MUTE3DATMAXDISTANCE -> CTRL3D`,
    DS8-only `CTRLFX` (no `STATIC`/`LOCHARDWARE`, min 150 ms `DSBSIZE_FX_MIN`),
    and `[DSBSIZE_MIN=4, DSBSIZE_MAX=0x10000000]` block-aligned size. -/
def validateDsBufferDescFlags
    (isDs8 isPrimary : Bool) (dwFlags bufBytes blockAlign avgBytesPerSec : Nat) : Nat :=
  if isPrimary then
    if (dwFlags &&& 0x7C1A2) != 0 then 1 else 0
  else if (dwFlags &&& 0xC) == 0xC then
    1
  else if ((dwFlags &&& 0x40000) != 0) && ((dwFlags &&& 0xC) != 0) then
    1
  else if isDs8 && ((dwFlags &&& 0x50) == 0x50) then
    1
  else if ((dwFlags &&& 0x20000) != 0) && ((dwFlags &&& 0x10) == 0) then
    1
  else if ((dwFlags &&& 0x80) != 0) && (!isDs8 || ((dwFlags &&& 0x6) != 0)) then
    1
  else if blockAlign == 0 ∨ bufBytes < 4 ∨ bufBytes > 268435456 ∨ (bufBytes % blockAlign != 0) then
    1
  else if ((dwFlags &&& 0x80) != 0) && (bufBytes * 1000 < avgBytesPerSec * 150) then
    2
  else
    0

theorem validateDsBufferDescFlags_primary_rejects_ctrlfx (isDs8 : Bool) (b ba bps : Nat) :
    validateDsBufferDescFlags isDs8 true 0x81 b ba bps = 1 := by
  unfold validateDsBufferDescFlags; simp

theorem validateDsBufferDescFlags_ds7_rejects_ctrlfx (b ba bps : Nat) :
    validateDsBufferDescFlags false false 0x80 b ba bps = 1 := by
  unfold validateDsBufferDescFlags; simp

theorem validateDsBufferDescFlags_ctrlfx_too_small :
    validateDsBufferDescFlags true false 0x80 4096 4 192000 = 2 := by
  decide

/-- Capability-gated `IDirectSoundBuffer::QueryInterface` permission check:
    `riidKind`: `0=IUnknown/DSB, 1=DSB8, 2=DS3DListener, 3=DS3DBuffer, 4=DSNotify, 5=IKsPropertySet`. -/
def resolveDsBufferQi (isDs8 isPrimary : Bool) (dwFlags riidKind : Nat) : Bool :=
  if riidKind == 0 then true
  else if riidKind == 1 then isDs8 && !isPrimary
  else if riidKind == 2 then isPrimary && ((dwFlags &&& 0x10) != 0)
  else if riidKind == 3 then !isPrimary && ((dwFlags &&& 0x10) != 0)
  else if riidKind == 4 then !isPrimary && ((dwFlags &&& 0x100) != 0)
  else if riidKind == 5 then true
  else false

theorem resolveDsBufferQi_ds7_rejects_dsb8 (isPrimary : Bool) (dwFlags : Nat) :
    resolveDsBufferQi false isPrimary dwFlags 1 = false := by
  unfold resolveDsBufferQi; simp

theorem resolveDsBufferQi_listener_requires_primary_ctrl3d (isDs8 : Bool) :
    resolveDsBufferQi isDs8 true 0x1 2 = false ∧
    resolveDsBufferQi isDs8 true 0x11 2 = true ∧
    resolveDsBufferQi isDs8 false 0x10 2 = false := by
  cases isDs8 <;> decide

/-- DirectSound `IDirectSoundBuffer::Play` argument & flag validation. -/
def validateDsPlayFlags
    (isPrimary : Bool) (bufFlags dwReserved1 dwReserved2 dwFlags : Nat) : Bool :=
  if dwReserved1 != 0 then false
  else if (dwReserved2 != 0) && ((bufFlags &&& 0x40000) == 0) then false
  else if dwFlags > 0x3F then false
  else if isPrimary then
    (dwFlags &&& 0x1) != 0
  else if (dwFlags &&& 0x6) == 0x6 then
    false
  else if ((dwFlags &&& 0x38) != 0) && ((bufFlags &&& 0x40000) == 0) then
    false
  else
    true

theorem validateDsPlayFlags_primary_requires_looping (bf : Nat) :
    validateDsPlayFlags true bf 0 0 0 = false ∧
    validateDsPlayFlags true bf 0 0 1 = true := by
  unfold validateDsPlayFlags; simp

theorem validateDsPlayFlags_rejects_hw_sw_conflict (bf : Nat) :
    validateDsPlayFlags false bf 0 0 0x6 = false := by
  unfold validateDsPlayFlags; simp

/-- Result plan for `IDirectSoundBuffer::GetFormat` / `IDirectSoundCaptureBuffer::GetFormat`. -/
structure DsGetFormatPlanFlat where
  ok : Bool
  copyBytes : Nat
  writtenBytes : Nat
  deriving DecidableEq, Repr

def planDsGetFormat
    (isExtensible hasOutPtr : Bool) (allocBytes : Nat) (hasWrittenPtr : Bool) :
    DsGetFormatPlanFlat :=
  let need := if isExtensible then 40 else 18
  if !hasOutPtr then
    { ok := hasWrittenPtr, copyBytes := 0, writtenBytes := need }
  else if isExtensible && (allocBytes < 40) then
    { ok := false, copyBytes := 0, writtenBytes := 0 }
  else if allocBytes < 16 then
    { ok := false, copyBytes := 0, writtenBytes := 0 }
  else
    let cpy := min allocBytes need
    { ok := true, copyBytes := cpy, writtenBytes := cpy }

theorem planDsGetFormat_no_extensible_truncation (alloc : Nat) (hw : Bool) (hlt : alloc < 40) :
    (planDsGetFormat true true alloc hw).ok = false := by
  unfold planDsGetFormat
  have h1 : decide (alloc < 40) = true := decide_eq_true hlt
  simp [h1]

theorem planDsGetFormat_copy_le_alloc (isExt hasOut : Bool) (alloc : Nat) (hw : Bool) :
    (planDsGetFormat isExt hasOut alloc hw).copyBytes ≤ alloc := by
  unfold planDsGetFormat
  cases isExt <;> cases hasOut <;>
    simp only [Bool.not_false, Bool.not_true, Bool.false_and, Bool.true_and,
               Bool.false_eq_true, ↓reduceIte]
  · omega
  · split <;> dsimp <;> omega
  · omega
  · split
    · dsimp; omega
    · split <;> dsimp <;> omega

/-- Validates `dwApply` for DirectSound 3D (`DS3D_IMMEDIATE=0`, `DS3D_DEFERRED=1`). -/
def validateDs3dApply (dwApply : Nat) : Bool :=
  if dwApply ≤ 1 then true else false

theorem validateDs3dApply_rejects_gt1 (a : Nat) (h : a > 1) :
    validateDs3dApply a = false := by
  unfold validateDs3dApply
  have hle : ¬ (a ≤ 1) := by omega
  simp [hle]

/-- Validates scalar parameters of `DS3DBUFFER` (`inCone ≤ outCone ≤ 360`, `dwMode ≤ 2`,
    `0 < minDist ≤ maxDist`, `coneVol ∈ [-10000, 0]`). -/
def validateDs3dBufferScalars
    (inConeDeg outConeDeg dwMode : Nat) (minDistMicro maxDistMicro coneVolMb : Int) : Bool :=
  if inConeDeg ≤ outConeDeg ∧ outConeDeg ≤ 360 ∧ dwMode ≤ 2 ∧
     minDistMicro > 0 ∧ minDistMicro ≤ maxDistMicro ∧
     -10000 ≤ coneVolMb ∧ coneVolMb ≤ 0 then
    true
  else
    false

theorem validateDs3dBufferScalars_rejects_inverted_cones
    (i o m : Nat) (mn mx cv : Int) (h : o < i) :
    validateDs3dBufferScalars i o m mn mx cv = false := by
  unfold validateDs3dBufferScalars
  have hn : ¬ (i ≤ o ∧ o ≤ 360 ∧ m ≤ 2 ∧ mn > 0 ∧ mn ≤ mx ∧ -10000 ≤ cv ∧ cv ≤ 0) := by omega
  simp [hn]

theorem validateDs3dBufferScalars_rejects_min_gt_max
    (i o m : Nat) (mn mx cv : Int) (h : mx < mn) :
    validateDs3dBufferScalars i o m mn mx cv = false := by
  unfold validateDs3dBufferScalars
  have hn : ¬ (i ≤ o ∧ o ≤ 360 ∧ m ≤ 2 ∧ mn > 0 ∧ mn ≤ mx ∧ -10000 ≤ cv ∧ cv ≤ 0) := by omega
  simp [hn]

/-- Validates scalar parameters of `DS3DLISTENER` (`distFactor > 0`, `doppler/rolloff ∈ [0, 10.0]`). -/
def validateDs3dListenerScalars (distFactorMicro dopplerMilli rolloffMilli : Int) : Bool :=
  if distFactorMicro > 0 ∧ 0 ≤ dopplerMilli ∧ dopplerMilli ≤ 10000 ∧
     0 ≤ rolloffMilli ∧ rolloffMilli ≤ 10000 then
    true
  else
    false

theorem validateDs3dListenerScalars_rejects_nonpositive_dist (d dp ro : Int) (h : d ≤ 0) :
    validateDs3dListenerScalars d dp ro = false := by
  unfold validateDs3dListenerScalars
  have hn : ¬ (d > 0 ∧ 0 ≤ dp ∧ dp ≤ 10000 ∧ 0 ≤ ro ∧ ro ≤ 10000) := by omega
  simp [hn]

/-- Validates `IDirectSoundBuffer8::SetFX` preconditions:
    `0=DS_OK`, `1=DSERR_CONTROLUNAVAIL`, `2=DSERR_INVALIDCALL`, `3=DSERR_INVALIDPARAM`. -/
def validateSetFxPreconditions
    (isPrimary hasCtrlFx isPlaying hasLocks : Bool)
    (effectsCount : Nat) (hasDescPtr hasResultPtr : Bool) : Nat :=
  if isPrimary || !hasCtrlFx then 1
  else if isPlaying || hasLocks then 2
  else if (effectsCount == 0) && (hasDescPtr || hasResultPtr) then 3
  else if (effectsCount != 0) && !hasDescPtr then 3
  else 0

theorem validateSetFxPreconditions_rejects_no_ctrlfx
    (pl lk hd hr : Bool) (c : Nat) :
    validateSetFxPreconditions false false pl lk c hd hr = 1 := by
  unfold validateSetFxPreconditions; rfl

theorem validateSetFxPreconditions_zero_requires_null (pl lk : Bool) :
    validateSetFxPreconditions false true false false 0 true false = 3 ∧
    validateSetFxPreconditions false true false false 0 false true = 3 ∧
    validateSetFxPreconditions false true false false 0 false false = 0 ∧
    (pl = true → validateSetFxPreconditions false true pl lk 0 false false = 2) := by
  refine ⟨by decide, by decide, by decide, ?_⟩
  intro h; subst h; unfold validateSetFxPreconditions; rfl

/-- Classifies a `DSEFFECTDESC` entry for `SetFX`:
    `0=DSFXR_LOCSOFTWARE` (valid), `1=DSFXR_FAILED` (invalid size/flags/reserved/HW-only),
    `2=DSFXR_UNKNOWN` (unknown CLSID). -/
def classifyDsEffectDesc
    (dwSize expectedSize dwFlags dwReserved1 dwReserved2 : Nat) (knownDmo : Bool) : Nat :=
  if dwSize != expectedSize || dwReserved1 != 0 || dwReserved2 != 0 then 1
  else if dwFlags > 3 || dwFlags == 3 || dwFlags == 1 then 1
  else if !knownDmo then 2
  else 0

theorem classifyDsEffectDesc_rejects_bad_size (sz exp fl r1 r2 : Nat) (k : Bool) (h : sz ≠ exp) :
    classifyDsEffectDesc sz exp fl r1 r2 k = 1 := by
  unfold classifyDsEffectDesc
  have hne : (sz != exp) = true := by
    cases hc : (sz == exp)
    · simp [bne, hc]
    · exfalso; exact h (beq_iff_eq.mp hc)
  simp [hne]

theorem classifyDsEffectDesc_rejects_hw_only (sz : Nat) (k : Bool) :
    classifyDsEffectDesc sz sz 1 0 0 k = 1 := by
  unfold classifyDsEffectDesc; simp

/-- Validates `IDirectSoundBuffer8::AcquireResources`:
    `0=DS_OK`, `1=DSERR_CONTROLUNAVAIL`, `2=DSERR_INVALIDCALL`, `3=DSERR_INVALIDPARAM`. -/
def validateAcquireResources
    (isPrimary hasCtrlFx hasLocDefer : Bool)
    (dwFlags effectsCount chainLen : Nat) (hasResultPtr : Bool) : Nat :=
  if isPrimary || (!hasLocDefer && !hasCtrlFx) then 2
  else if dwFlags > 0x3F || ((dwFlags &&& 0x6) == 0x6) then 3
  else if (effectsCount != 0) && !hasCtrlFx then 1
  else if (effectsCount != 0) && (!hasResultPtr || effectsCount != chainLen) then 3
  else 0

theorem validateAcquireResources_rejects_primary (cf ld hr : Bool) (fl ec cl : Nat) :
    validateAcquireResources true cf ld fl ec cl hr = 2 := rfl

theorem validateAcquireResources_exact_count (ld : Bool) :
    validateAcquireResources false true ld 0x4 2 4 true = 3 ∧
    validateAcquireResources false true ld 0x4 4 4 true = 0 := by
  cases ld <;> decide

/-- Validates `IDirectSoundCapture::CreateCaptureBuffer` parameters:
    `0=DS_OK`, `1=DSERR_INVALIDPARAM`. -/
def validateDsCaptureCreate
    (dwFlags bufBytes blockAlign fxCount : Nat) (hasFxPtr : Bool) : Nat :=
  if blockAlign == 0 ∨ bufBytes < 4 ∨ bufBytes > 268435456 ∨ (bufBytes % blockAlign != 0) then
    1
  else if (fxCount != 0) && (((dwFlags &&& 0x80000000) == 0) || !hasFxPtr) then
    1
  else
    0

theorem validateDsCaptureCreate_fx_requires_flag (buf ba : Nat) (h : fxCount > 0) :
    validateDsCaptureCreate 0 buf ba fxCount true = 1 := by
  unfold validateDsCaptureCreate
  split
  · rfl
  · have hne : (fxCount != 0) = true := by
      cases hc : (fxCount == 0)
      · simp [bne, hc]
      · exfalso; have := beq_iff_eq.mp hc; omega
    simp [hne]

end DxcaCore.CircularCursor
