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

/-- Result of atomic COM `tryAddRef` without resurrection when `totalRef = 0`. -/
structure DsTryAddRefFlat where
  ok : Bool
  nextIfaceRef : Nat
  nextTotalRef : Nat
  deriving DecidableEq, Repr

def stepDsoundTryAddRef (ifaceRef totalRef : Nat) (bumpIface : Bool) : DsTryAddRefFlat :=
  if totalRef == 0 then
    { ok := false, nextIfaceRef := ifaceRef, nextTotalRef := 0 }
  else
    { ok := true, nextIfaceRef := if bumpIface then ifaceRef + 1 else ifaceRef,
      nextTotalRef := totalRef + 1 }

theorem stepDsoundTryAddRef_no_resurrection (i : Nat) (b : Bool) :
    (stepDsoundTryAddRef i 0 b).ok = false ∧ (stepDsoundTryAddRef i 0 b).nextTotalRef = 0 := by
  unfold stepDsoundTryAddRef; simp

/-- Result of internal `releaseInternal()` on a DirectSound buffer. -/
structure DsInternalReleaseFlat where
  nextTotalRef : Nat
  shouldDestroy : Bool
  deriving DecidableEq, Repr

def stepDsoundInternalRelease (totalRef : Nat) : DsInternalReleaseFlat :=
  if totalRef == 0 then
    { nextTotalRef := 0, shouldDestroy := false }
  else
    { nextTotalRef := totalRef - 1, shouldDestroy := totalRef == 1 }

theorem stepDsoundInternalRelease_destroys_iff_one :
    (stepDsoundInternalRelease 1).shouldDestroy = true ∧
    (stepDsoundInternalRelease 0).shouldDestroy = false ∧
    (stepDsoundInternalRelease 2).shouldDestroy = false := by
  decide

/-- Bounds predicate for fixed-range DirectSound slot allocators (voices, buffers, FX slots). -/
def validateDsSlotId (slot base count : Nat) : Bool :=
  if base ≤ slot ∧ slot < base + count then true else false

theorem validateDsSlotId_rejects_zero_when_base_pos (base count : Nat) (h : base > 0) :
    validateDsSlotId 0 base count = false := by
  unfold validateDsSlotId
  have hle : ¬ (base ≤ 0) := by omega
  simp [hle]

/-- DirectSound device `QueryInterface` (`0=IUnknown/IDirectSound`, `1=IDirectSound8`). -/
def resolveDsDeviceQi (isDs8 : Bool) (riidKind : Nat) : Bool :=
  if riidKind == 0 then true
  else if riidKind == 1 then isDs8
  else false

theorem resolveDsDeviceQi_ds7_rejects_ds8 :
    resolveDsDeviceQi false 1 = false ∧ resolveDsDeviceQi true 1 = true := by
  decide

/-- DirectSound `Initialize` guard (`0=DS_OK`, `1=ALREADYINITIALIZED`, `2=NODRIVER`). -/
def validateDsInit (initialized guidAllowed : Bool) : Nat :=
  if initialized then 1
  else if !guidAllowed then 2
  else 0

theorem validateDsInit_already_first (g : Bool) :
    validateDsInit true g = 1 := rfl

/-- `GetDeviceID` alias classification (`0=unknown->NODRIVER`, `1=defaultPlayback`, `2=defaultCapture`, `3=identity`). -/
def resolveDsGetDeviceId (srcKind : Nat) : Nat :=
  if srcKind == 1 || srcKind == 2 then 1
  else if srcKind == 3 || srcKind == 4 then 2
  else if srcKind == 5 then 3
  else 0

theorem resolveDsGetDeviceId_aliases :
    resolveDsGetDeviceId 1 = 1 ∧ resolveDsGetDeviceId 2 = 1 ∧
    resolveDsGetDeviceId 3 = 2 ∧ resolveDsGetDeviceId 4 = 2 ∧
    resolveDsGetDeviceId 5 = 3 ∧ resolveDsGetDeviceId 0 = 0 := by
  decide

/-- Precondition check for `DSSCL_PRIORITY`-gated operations (`Compact`, primary `SetFormat`):
    `0=DS_OK`, `1=DSERR_UNINITIALIZED`, `2=DSERR_PRIOLEVELNEEDED`. -/
def validateDsPriorityOp (initialized coopSet : Bool) (coopLevel : Nat) : Nat :=
  if !initialized then 1
  else if !coopSet || coopLevel < 2 then 2
  else 0

theorem validateDsPriorityOp_requires_priority :
    validateDsPriorityOp true true 1 = 2 ∧ validateDsPriorityOp true true 2 = 0 := by
  decide

/-- Validates `IDirectSound::SetSpeakerConfig` (`cfg ∈ [0..9]`, `geom = 0 ∨ geom ∈ [5..180]`). -/
def validateDsSpeakerConfig (dwSpeakerConfig : Nat) : Bool :=
  let cfg := dwSpeakerConfig &&& 0xFFFF
  let geom := (dwSpeakerConfig >>> 16) &&& 0xFFFF
  if cfg ≤ 9 ∧ (geom == 0 ∨ (5 ≤ geom ∧ geom ≤ 180)) then true else false

theorem validateDsSpeakerConfig_standard_layouts :
    validateDsSpeakerConfig 0x00140004 = true ∧
    validateDsSpeakerConfig 4 = true ∧
    validateDsSpeakerConfig 0x000000FF = false := by
  decide

/-- Validates `IDirectSound::DuplicateSoundBuffer`:
    `0=DS_OK`, `1=DSERR_UNINITIALIZED`, `2=DSERR_INVALIDPARAM`, `3=DSERR_INVALIDCALL`. -/
def validateDsDuplicateBuffer
    (initialized foundInDevice isPrimary hasSlab : Bool) (flags : Nat) : Nat :=
  if !initialized then 1
  else if !foundInDevice || isPrimary || !hasSlab then 2
  else if (flags &&& 0x80) != 0 then 3
  else 0

theorem validateDsDuplicateBuffer_rejects_ctrlfx_and_primary :
    validateDsDuplicateBuffer true true true true 0 = 2 ∧
    validateDsDuplicateBuffer true true false true 0x80 = 3 ∧
    validateDsDuplicateBuffer true true false true 0x20 = 0 := by
  decide

/-- Validates `IDirectSoundBuffer::SetVolume`: `0=DS_OK`, `1=CONTROLUNAVAIL`, `2=INVALIDPARAM`. -/
def validateDsVolume (hasCtrlVol : Bool) (volMb : Int) : Nat :=
  if !hasCtrlVol then 1
  else if volMb < -10000 ∨ volMb > 0 then 2
  else 0

theorem validateDsVolume_bounds :
    validateDsVolume false 0 = 1 ∧
    validateDsVolume true (-10000) = 0 ∧
    validateDsVolume true 0 = 0 ∧
    validateDsVolume true 1 = 2 ∧
    validateDsVolume true (-10001) = 2 := by
  decide

/-- Validates `IDirectSoundBuffer::SetPan`: `0=DS_OK`, `1=CONTROLUNAVAIL`, `2=INVALIDPARAM`. -/
def validateDsPan (hasCtrlPan : Bool) (panMb : Int) : Nat :=
  if !hasCtrlPan then 1
  else if panMb < -10000 ∨ panMb > 10000 then 2
  else 0

theorem validateDsPan_bounds :
    validateDsPan false 0 = 1 ∧
    validateDsPan true (-10000) = 0 ∧
    validateDsPan true 10000 = 0 ∧
    validateDsPan true 10001 = 2 := by
  decide

/-- Result of `IDirectSoundBuffer::SetFrequency` (`0=DS_OK`, `1=CONTROLUNAVAIL`, `2=INVALIDPARAM`). -/
structure DsFreqResultFlat where
  status : Nat
  nextFreq : Nat
  deriving DecidableEq, Repr

def resolveDsFrequency
    (isPrimary hasSlab hasCtrlFreq : Bool) (reqFreq origFreq : Nat) : DsFreqResultFlat :=
  if isPrimary || !hasSlab || !hasCtrlFreq then
    { status := 1, nextFreq := 0 }
  else if reqFreq == 0 then
    { status := 0, nextFreq := origFreq }
  else if reqFreq < 100 || reqFreq > 200000 then
    { status := 2, nextFreq := 0 }
  else
    { status := 0, nextFreq := reqFreq }

theorem resolveDsFrequency_zero_restores_orig :
    resolveDsFrequency false true true 0 44100 = ⟨0, 44100⟩ ∧
    (resolveDsFrequency false true true 99 44100).status = 2 ∧
    (resolveDsFrequency true true true 44100 44100).status = 1 := by
  decide

/-- Computes fallback write cursor ahead of play cursor when shared cursor epoch is stale. -/
def computeFallbackWriteLead (playPos byteSize bytesPerFrame : Nat) (playing : Bool) : Nat :=
  if byteSize == 0 then 0
  else if !playing || bytesPerFrame == 0 || byteSize ≤ bytesPerFrame then playPos % byteSize
  else
    let lead := min (byteSize - bytesPerFrame) (bytesPerFrame * 256)
    (playPos + lead) % byteSize

theorem computeFallbackWriteLead_in_bounds
    (playPos byteSize bytesPerFrame : Nat) (playing : Bool) (h : byteSize > 0) :
    computeFallbackWriteLead playPos byteSize bytesPerFrame playing < byteSize := by
  unfold computeFallbackWriteLead
  have hne : (byteSize == 0) = false := beq_false_of_ne (by omega)
  simp only [hne, Bool.false_eq_true, ↓reduceIte]
  split
  · exact Nat.mod_lt _ h
  · exact Nat.mod_lt _ h

/-- Composes `DSBSTATUS_PLAYING (1)` and `DSBSTATUS_LOOPING (4)` bits. -/
def composeDsStatusFlags (isPrimary curPlaying looping : Bool) : Nat :=
  if !curPlaying then 0
  else if isPrimary || looping then 5
  else 1

theorem composeDsStatusFlags_primary_always_loops :
    composeDsStatusFlags true true false = 5 ∧
    composeDsStatusFlags false true false = 1 ∧
    composeDsStatusFlags false false true = 0 := by
  decide

/-- Validates `IDirectSoundBuffer::Lock` arguments (`0=OK`, `1=INVALIDCALL`, `2=INVALIDPARAM`). -/
def validateDsLockArgs
    (isPrimary hasSlab : Bool) (dwFlags : Nat) (hasP1 hasB1 hasP2 hasB2 : Bool) : Nat :=
  if isPrimary || !hasSlab then 1
  else if !hasP1 || !hasB1 || ((dwFlags &&& 3) != dwFlags) || (hasP2 && !hasB2) then 2
  else 0

theorem validateDsLockArgs_rejects_primary_and_bad_flags :
    validateDsLockArgs true true 0 true true false false = 1 ∧
    validateDsLockArgs false true 4 true true false false = 2 ∧
    validateDsLockArgs false true 3 true true true true = 0 := by
  decide

/-- Validates an active lock token match during `IDirectSoundBuffer::Unlock` / capture `Unlock`. -/
def validateDsUnlockMatch
    (p1Match : Bool) (cb1 len1 : Nat) (p2Null : Bool) (cb2 : Nat)
    (p2Match : Bool) (len2 : Nat) : Bool :=
  if p1Match && (cb1 ≤ len1) && ((p2Null && cb2 == 0) || (p2Match && cb2 ≤ len2)) then
    true
  else
    false

theorem validateDsUnlockMatch_rejects_overrun :
    validateDsUnlockMatch true 101 100 true 0 false 0 = false ∧
    validateDsUnlockMatch true 100 100 true 0 false 0 = true := by
  decide

/-- Plans Unix PCM upload mode on `Unlock` (`0=none`, `1=patch`, `2=full`). -/
def planSlabUpload (uploadedOnce : Bool) (dstOff bytes byteSize maxInline : Nat) : Nat :=
  if bytes == 0 || byteSize == 0 then 0
  else if !uploadedOnce || (dstOff == 0 && bytes == byteSize) || bytes > maxInline then 2
  else 1

theorem planSlabUpload_first_always_full :
    planSlabUpload false 0 64 4096 65536 = 2 ∧
    planSlabUpload true 64 64 4096 65536 = 1 := by
  decide

/-- Result of `IDirectSoundBuffer::SetCurrentPosition` (`0=OK`, `1=INVALIDCALL`, `2=INVALIDPARAM`). -/
structure DsSeekPlanFlat where
  status : Nat
  frameOffset : Nat
  deriving DecidableEq, Repr

def validateDsSeekPos
    (isPrimary hasSlab : Bool) (newPos byteSize bytesPerFrame : Nat) : DsSeekPlanFlat :=
  if isPrimary || !hasSlab then { status := 1, frameOffset := 0 }
  else if newPos ≥ byteSize then { status := 2, frameOffset := 0 }
  else { status := 0, frameOffset := if bytesPerFrame > 0 then newPos / bytesPerFrame else 0 }

theorem validateDsSeekPos_rejects_oob :
    validateDsSeekPos false true 4096 4096 4 = ⟨2, 0⟩ ∧
    validateDsSeekPos false true 400 4096 4 = ⟨0, 100⟩ := by
  decide

/-- Per-element validation step for `IDirectSoundNotify::SetNotificationPositions`
    (non-null event, in-bounds or `DSBPN_OFFSETSTOP`, strictly increasing offsets). -/
def validateDsNotifyOffsetStep
    (idx : Nat) (hasEvent : Bool) (off prevOff byteSize : Nat) : Bool :=
  let stopOff := 0xFFFFFFFF
  if !hasEvent then false
  else if (off != stopOff) && (off ≥ byteSize) then false
  else if (idx > 0) && (off ≤ prevOff) then false
  else true

theorem validateDsNotifyOffsetStep_monotonic :
    validateDsNotifyOffsetStep 1 true 100 100 4096 = false ∧
    validateDsNotifyOffsetStep 1 true 0xFFFFFFFF 100 4096 = true := by
  decide

/-- Validates `IDirectSoundCaptureBuffer::Start` flags (`0` or `DSCBSTART_LOOPING=1`). -/
def validateDsCaptureStart (dwFlags : Nat) : Bool :=
  if (dwFlags &&& 1) == dwFlags then true else false

/-- Validates `IDirectSoundCaptureBuffer8::GetFXStatus` arguments. -/
def validateDsCaptureFxStatus (effectsCount chainLen : Nat) (hasOutPtr : Bool) : Bool :=
  if hasOutPtr && effectsCount > 0 && effectsCount ≤ chainLen then true else false

/-- Validates `IDirectSoundCaptureBuffer::QueryInterface` (`0=IUnknown/DSCB`, `1=DSCB8`, `2=DSNotify`). -/
def resolveDsCaptureBufferQi (isDs8 : Bool) (riidKind : Nat) : Bool :=
  if riidKind == 0 || riidKind == 2 then true
  else if riidKind == 1 then isDs8
  else false

/-- Plan for `DxcaCaptureBuffer::pumpRingLocked` overrun drop & block-aligned read length. -/
structure CaptureConsumePlanFlat where
  valid : Bool
  alignedReadOff : Nat
  toReadBytes : Nat
  deriving DecidableEq, Repr

def stepCaptureRingConsume (writeOff readOff ringCap bpf : Nat) : CaptureConsumePlanFlat :=
  if ringCap == 0 || bpf == 0 || writeOff ≤ readOff then
    { valid := false, alignedReadOff := readOff, toReadBytes := 0 }
  else
    let r1 :=
      if writeOff - readOff > ringCap then
        let drop := (writeOff - readOff) - ringCap
        let alignedDrop := ((drop + bpf - 1) / bpf) * bpf
        if readOff + alignedDrop ≤ writeOff then readOff + alignedDrop else writeOff
      else
        readOff
    let avail := writeOff - r1
    let toRead := (avail / bpf) * bpf
    if toRead == 0 then
      { valid := false, alignedReadOff := r1, toReadBytes := 0 }
    else
      { valid := true, alignedReadOff := r1, toReadBytes := toRead }

theorem stepCaptureRingConsume_safe (w r cap bpf : Nat)
    (hv : (stepCaptureRingConsume w r cap bpf).valid = true) :
    let p := stepCaptureRingConsume w r cap bpf
    p.alignedReadOff + p.toReadBytes ≤ w ∧ p.toReadBytes % bpf = 0 := by
  unfold stepCaptureRingConsume at hv ⊢
  by_cases h1 : (cap == 0 || bpf == 0 || decide (w ≤ r)) = true
  · simp [h1] at hv
  · simp only [h1, Bool.false_eq_true, ↓reduceIte] at hv ⊢
    have hr1 : (if w - r > cap then
        if r + (w - r - cap + bpf - 1) / bpf * bpf ≤ w
        then r + (w - r - cap + bpf - 1) / bpf * bpf else w
      else r) ≤ w := by
      split
      · split <;> omega
      · simp only [Bool.or_eq_true, beq_iff_eq, decide_eq_true_eq, not_or] at h1
        omega
    generalize (if w - r > cap then
        if r + (w - r - cap + bpf - 1) / bpf * bpf ≤ w
        then r + (w - r - cap + bpf - 1) / bpf * bpf else w
      else r) = r1 at hv hr1 ⊢
    by_cases h2 : ((w - r1) / bpf * bpf == 0) = true
    · simp [h2] at hv
    · simp only [h2, Bool.false_eq_true, ↓reduceIte]
      have hMulLe : (w - r1) / bpf * bpf ≤ w - r1 := Nat.div_mul_le_self _ _
      exact ⟨by omega, Nat.mul_mod_left _ _⟩

/-- Validates `DxcaDirectSoundPrivate::Get` buffer length for a resolved property kind. -/
def validateDsPrivatePropSize (kind cbPropData minBytes : Nat) : Bool :=
  if kind > 0 && cbPropData ≥ minBytes then true else false

/-- Validates `dsdmo.dll` audio media-type `WAVEFORMATEX` / `WAVEFORMATEXTENSIBLE` consistency. -/
def validateDmoWaveFormat
    (formatTag channels sampleRate bitsPerSample blockAlign avgBytesPerSec : Nat)
    (isExtensible isFloatSub : Bool) : Bool :=
  let validCh := channels == 1 || channels == 2
  let validTag := formatTag == 1 || formatTag == 3 || (isExtensible && formatTag == 0xFFFE)
  let validBits :=
    if isFloatSub then bitsPerSample == 32
    else bitsPerSample == 16 || bitsPerSample == 8
  let expectedBa := channels * (bitsPerSample / 8)
  if validCh && sampleRate > 0 && validTag && validBits &&
     blockAlign == expectedBa && avgBytesPerSec == sampleRate * expectedBa then
    true
  else
    false

theorem validateDmoWaveFormat_standard :
    validateDmoWaveFormat 3 2 48000 32 8 384000 false true = true ∧
    validateDmoWaveFormat 1 2 44100 16 4 176400 false false = true ∧
    validateDmoWaveFormat 1 2 44100 16 2 176400 false false = false := by
  decide

/-- Transition result for `IMediaObject::SetInputType` / `SetOutputType`:
    `code`: `0=S_OK`, `1=DMO_E_INVALIDSTREAMINDEX`, `2=DMO_E_INVALIDTYPE`. -/
structure DmoSetTypeStepFlat where
  code : Nat
  nextInputSet : Bool
  nextOutputSet : Bool
  commitFormat : Bool
  deriving DecidableEq, Repr

def stepDmoSetType
    (isOutput inputSet outputSet : Bool) (streamIdx flags : Nat)
    (typeValid matchesOther : Bool) : DmoSetTypeStepFlat :=
  if streamIdx != 0 then
    { code := 1, nextInputSet := inputSet, nextOutputSet := outputSet, commitFormat := false }
  else if (flags &&& 2) != 0 then
    { code := 0,
      nextInputSet := if isOutput then inputSet else false,
      nextOutputSet := if isOutput then false else outputSet,
      commitFormat := false }
  else if !typeValid then
    { code := 2, nextInputSet := inputSet, nextOutputSet := outputSet, commitFormat := false }
  else if (if isOutput then inputSet else outputSet) && !matchesOther then
    { code := 2, nextInputSet := inputSet, nextOutputSet := outputSet, commitFormat := false }
  else if (flags &&& 1) != 0 then
    { code := 0, nextInputSet := inputSet, nextOutputSet := outputSet, commitFormat := false }
  else
    { code := 0,
      nextInputSet := if isOutput then inputSet else true,
      nextOutputSet := if isOutput then true else outputSet,
      commitFormat := true }

theorem stepDmoSetType_test_only_no_commit (io inp out tv mo : Bool) :
    (stepDmoSetType io inp out 0 1 tv mo).commitFormat = false := by
  cases io <;> cases inp <;> cases out <;> cases tv <;> cases mo <;> decide

/-- Transition result for `IMediaObject::ProcessOutput`:
    `code`: `0=S_OK`, `1=S_FALSE`, `2=DMO_E_TYPE_NOT_SET`. -/
structure DmoStreamOutPlanFlat where
  code : Nat
  copyBytes : Nat
  nextStagedBytes : Nat
  outStatus : Nat
  discardInPlace : Bool
  deriving DecidableEq, Repr

def stepDmoStreamOutput
    (inputSet outputSet : Bool) (stagedBytes maxOutBytes bpf : Nat)
    (hasOutBuf : Bool) (dwFlags : Nat) : DmoStreamOutPlanFlat :=
  if !inputSet || !outputSet then
    { code := 2, copyBytes := 0, nextStagedBytes := stagedBytes, outStatus := 0, discardInPlace := false }
  else if stagedBytes == 0 then
    { code := 1, copyBytes := 0, nextStagedBytes := 0, outStatus := 0, discardInPlace := false }
  else if !hasOutBuf then
    if (dwFlags &&& 1) != 0 then
      { code := 0, copyBytes := 0, nextStagedBytes := 0, outStatus := 0, discardInPlace := true }
    else
      { code := 1, copyBytes := 0, nextStagedBytes := stagedBytes, outStatus := 0, discardInPlace := false }
  else
    let rawCopy := min stagedBytes maxOutBytes
    let copyBytes := if bpf > 0 then (rawCopy / bpf) * bpf else rawCopy
    if copyBytes == 0 then
      { code := 1, copyBytes := 0, nextStagedBytes := stagedBytes, outStatus := 0, discardInPlace := false }
    else
      let rem := stagedBytes - copyBytes
      let st := if rem > 0 then 0x01000001 else 1
      { code := 0, copyBytes := copyBytes, nextStagedBytes := rem, outStatus := st, discardInPlace := false }

theorem stepDmoStreamOutput_bounds
    (i o hb : Bool) (sb mo bpf fl : Nat) :
    let p := stepDmoStreamOutput i o sb mo bpf hb fl
    p.copyBytes ≤ sb ∧ p.copyBytes ≤ mo ∧ p.nextStagedBytes ≤ sb := by
  unfold stepDmoStreamOutput
  split
  · simp
  · split
    · simp
    · split
      · split <;> simp
      · dsimp only
        have hle : (if bpf > 0 then min sb mo / bpf * bpf else min sb mo) ≤ min sb mo := by
          split
          · exact Nat.div_mul_le_self _ _
          · exact Nat.le_refl _
        generalize (if bpf > 0 then min sb mo / bpf * bpf else min sb mo) = cpy at hle ⊢
        by_cases hz : (cpy == 0) = true
        · simp only [hz, ↓reduceIte]; omega
        · simp only [hz, Bool.false_eq_true, ↓reduceIte]; omega

/-- Result plan for `IMediaObjectInPlace::Process`:
    `code`: `0=S_OK`, `1=E_POINTER`, `2=E_INVALIDARG`, `3=DMO_E_TYPE_NOT_SET`. -/
structure DmoInPlacePlanFlat where
  code : Nat
  frames : Nat
  zeroIn : Bool
  deriving DecidableEq, Repr

def planDmoInPlaceProcess
    (hasData : Bool) (ulSize dwFlags : Nat) (inputSet outputSet : Bool) (bpf : Nat) :
    DmoInPlacePlanFlat :=
  if !hasData && ulSize > 0 then
    { code := 1, frames := 0, zeroIn := false }
  else if (dwFlags &&& 1) != dwFlags then
    { code := 2, frames := 0, zeroIn := false }
  else if !inputSet || !outputSet then
    { code := 3, frames := 0, zeroIn := false }
  else
    { code := 0, frames := if bpf > 0 then ulSize / bpf else 0, zeroIn := (dwFlags &&& 1) != 0 }

theorem planDmoInPlaceProcess_rejects_bad_flags :
    planDmoInPlaceProcess true 64 2 true true 4 = ⟨2, 0, false⟩ ∧
    planDmoInPlaceProcess true 64 0 true false 4 = ⟨3, 0, false⟩ := by
  decide

/-! ## DirectSound 8 + DMO Batch 4 Residual Formalization -/

/-- Validates `IDirectSoundCaptureBuffer::Lock` arguments (`DSCBLOCK_ENTIREBUFFER = 1`). -/
def validateDsCaptureLockArgs
    (dwFlags : Nat) (hasP1 hasB1 hasP2 hasB2 : Bool) : Bool :=
  if !hasP1 || !hasB1 || ((dwFlags &&& 1) != dwFlags) || (hasP2 && !hasB2) then
    false
  else
    true

theorem validateDsCaptureLockArgs_rejects_bad_flags :
    validateDsCaptureLockArgs 2 true true false false = false ∧
    validateDsCaptureLockArgs 1 true true true false = false ∧
    validateDsCaptureLockArgs 1 true true true true = true := by
  decide

/-- Composes `DSCBSTATUS_CAPTURING (1)` and `DSCBSTATUS_LOOPING (2)` flags. -/
def composeDsCaptureStatusFlags (capturing looping : Bool) : Nat :=
  if !capturing then 0
  else if looping then 3
  else 1

theorem composeDsCaptureStatusFlags_bits :
    composeDsCaptureStatusFlags false true = 0 ∧
    composeDsCaptureStatusFlags true false = 1 ∧
    composeDsCaptureStatusFlags true true = 3 := by
  decide

/-- Validates `DSCFXAec::dwMode` (`0=PASS_THROUGH`, `1=HALF_DUPLEX`, `2=FULL_DUPLEX`). -/
def validateDsCaptureFxAecMode (dwMode : Nat) : Bool :=
  if dwMode ≤ 2 then true else false

/-- Maps `DSCFXAec::fEnable` to `IDirectSoundCaptureFXAec::GetStatus` status bits. -/
def resolveDsCaptureFxAecStatus (enabled : Bool) : Nat :=
  if enabled then 1 else 0

theorem validateDsCaptureFxAecMode_range :
    validateDsCaptureFxAecMode 0 = true ∧
    validateDsCaptureFxAecMode 2 = true ∧
    validateDsCaptureFxAecMode 3 = false := by
  decide

/-- Bounds check for enumerated DirectSound device GUID slot delta (`slotDelta < maxSlots`). -/
def validateDsEnumeratedGuidSlot (slotDelta maxSlots : Nat) : Bool :=
  if slotDelta < maxSlots then true else false

theorem validateDsEnumeratedGuidSlot_bound (s m : Nat) :
    validateDsEnumeratedGuidSlot s m = true ↔ s < m := by
  unfold validateDsEnumeratedGuidSlot
  split <;> simp_all

/-- Computes bounded speed of sound in mm/s (`343.3 m/s / flDistanceFactor`, clamped to `[1, 1e6]` m/s). -/
def computeDsSpeedOfSoundMm (distFactorMicro : Nat) : Nat :=
  if distFactorMicro == 0 then 343300
  else
    let raw := (343300 * 1000000) / distFactorMicro
    if raw < 1000 then 1000
    else if raw > 1000000000 then 1000000000
    else raw

theorem computeDsSpeedOfSoundMm_bounded (d : Nat) :
    1000 ≤ computeDsSpeedOfSoundMm d ∧ computeDsSpeedOfSoundMm d ≤ 1000000000 := by
  unfold computeDsSpeedOfSoundMm
  split
  · omega
  · dsimp only
    split
    · omega
    · split <;> omega

/-- Computes bounded pitch ratio in micro-units (`freq / baseRate`, clamped to `[0.0001, 64.0]`). -/
def computeDsPitchRatioMicro (freq baseRate : Nat) : Nat :=
  if baseRate == 0 then 1000000
  else
    let raw := (freq * 1000000) / baseRate
    if raw < 100 then 100
    else if raw > 64000000 then 64000000
    else raw

theorem computeDsPitchRatioMicro_bounded (f b : Nat) :
    100 ≤ computeDsPitchRatioMicro f b ∧ computeDsPitchRatioMicro f b ≤ 64000000 := by
  unfold computeDsPitchRatioMicro
  split
  · omega
  · dsimp only
    split
    · omega
    · split <;> omega

/-- Predicate for `DSBCAPS_MUTE3DATMAXDISTANCE`: mutes when flag is set and `dist² >= maxDist²`. -/
def shouldMuteDs3dAtMaxDist (hasMuteFlag : Bool) (distSqMicro maxDistSqMicro : Nat) : Bool :=
  if hasMuteFlag && (distSqMicro ≥ maxDistSqMicro) then true else false

theorem shouldMuteDs3dAtMaxDist_false_without_flag (d m : Nat) :
    shouldMuteDs3dAtMaxDist false d m = false := rfl

/-- Predicate verifying 3D listener orientation vectors are non-collinear (`|front × top|² > 0`). -/
def validateDs3dOrientationNonCollinear (crossSqMicro : Nat) : Bool :=
  if crossSqMicro > 0 then true else false

theorem validateDs3dOrientationNonCollinear_rejects_zero :
    validateDs3dOrientationNonCollinear 0 = false ∧
    validateDs3dOrientationNonCollinear 1 = true := by
  decide

/-- Validates EAX 4.0/5.0 `lSpeakerID ∈ [0, 7]`. -/
def validateEax45SpeakerId (speakerId : Int) : Bool :=
  if 0 ≤ speakerId ∧ speakerId < 8 then true else false

/-- Clamps EAX 4.0/5.0 `lSpeakerID` into valid array index `[0, 7]` (invalid defaults to `0`). -/
def clampEax45SpeakerIdx (speakerId : Int) : Nat :=
  if 0 ≤ speakerId ∧ speakerId < 8 then speakerId.toNat else 0

theorem clampEax45SpeakerIdx_in_bounds (s : Int) :
    clampEax45SpeakerIdx s < 8 := by
  unfold clampEax45SpeakerIdx
  split
  · omega
  · omega

/-- Resolves EAX 4.0/5.0 primary FX slot index into `[0, 3]` (fallback `0`). -/
def resolveEax45PrimarySlot (matchedIdx : Nat) : Nat :=
  if matchedIdx < 4 then matchedIdx else 0

theorem resolveEax45PrimarySlot_in_bounds (m : Nat) :
    resolveEax45PrimarySlot m < 4 := by
  unfold resolveEax45PrimarySlot
  split <;> omega

/-- Validates EAX 4.0/5.0 non-reverb slot scalar property ID (`prop ∈ [2, 13]` -> `prop - 2 < 12`). -/
def validateEax45FxPropIndex (prop : Nat) : Bool :=
  if 2 ≤ prop ∧ prop ≤ 13 then true else false

theorem validateEax45FxPropIndex_in_bounds (p : Nat)
    (h : validateEax45FxPropIndex p = true) : p ≥ 2 ∧ p - 2 < 12 := by
  unfold validateEax45FxPropIndex at h
  split at h
  · omega
  · simp at h

/-- Clamps EAX 4.0/5.0 `ulMaxActiveSends` into `[1, 4]`. -/
def clampEax45MaxSends (raw : Nat) : Nat :=
  if raw < 1 then 1
  else if raw > 4 then 4
  else raw

theorem clampEax45MaxSends_bounds (r : Nat) :
    1 ≤ clampEax45MaxSends r ∧ clampEax45MaxSends r ≤ 4 := by
  unfold clampEax45MaxSends
  split
  · omega
  · split <;> omega

/-- Transition guard for `IMediaObject::ProcessInput`:
    `0=S_OK`, `1=DMO_E_INVALIDSTREAMINDEX`, `2=E_POINTER`, `3=DMO_E_TYPE_NOT_SET`, `4=DMO_E_NOTACCEPTING`. -/
def stepDmoProcessInput
    (streamIdx : Nat) (hasBuf inputSet outputSet hasStaged : Bool) : Nat :=
  if streamIdx != 0 then 1
  else if !hasBuf then 2
  else if !inputSet || !outputSet then 3
  else if hasStaged then 4
  else 0

theorem stepDmoProcessInput_rejects_full_stage :
    stepDmoProcessInput 0 true true true true = 4 ∧
    stepDmoProcessInput 0 true true true false = 0 ∧
    stepDmoProcessInput 1 true true true false = 1 := by
  decide

/-- Result plan for `IMediaObject::GetInputSizeInfo` / `GetOutputSizeInfo`. -/
structure DmoSizeInfoFlat where
  code : Nat
  minSize : Nat
  align : Nat
  deriving DecidableEq, Repr

def computeDmoSizeInfo
    (streamIdx : Nat) (hasOutPtrs inputSet outputSet : Bool) (blockAlign : Nat) :
    DmoSizeInfoFlat :=
  if streamIdx != 0 then { code := 1, minSize := 0, align := 0 }
  else if !hasOutPtrs then { code := 2, minSize := 0, align := 0 }
  else if !inputSet || !outputSet then { code := 3, minSize := 0, align := 0 }
  else
    { code := 0,
      minSize := if blockAlign < 4 then 4 else blockAlign,
      align := if blockAlign < 1 then 1 else blockAlign }

theorem computeDmoSizeInfo_nonzero_when_ok (ba : Nat) :
    let s := computeDmoSizeInfo 0 true true true ba
    s.code = 0 ∧ s.minSize ≥ 4 ∧ s.align ≥ 1 := by
  unfold computeDmoSizeInfo
  simp only [bne_self_eq_false, Bool.false_eq_true, ↓reduceIte, Bool.not_true, Bool.or_self]
  refine ⟨trivial, ?_, ?_⟩ <;> split <;> omega

/-- Result plan for `IMediaObject::GetInputStatus`. -/
structure DmoInputStatusFlat where
  code : Nat
  flags : Nat
  deriving DecidableEq, Repr

def computeDmoInputStatus (streamIdx : Nat) (hasFlags hasStaged : Bool) : DmoInputStatusFlat :=
  if streamIdx != 0 then { code := 1, flags := 0 }
  else if !hasFlags then { code := 2, flags := 0 }
  else { code := 0, flags := if hasStaged then 0 else 1 }

theorem computeDmoInputStatus_accepts_iff_empty :
    computeDmoInputStatus 0 true false = ⟨0, 1⟩ ∧
    computeDmoInputStatus 0 true true = ⟨0, 0⟩ := by
  decide

/-- Converts DMO Compressor predelay in microseconds (`[0, 4000] µs`) to 100ns HNS (`[0, 40000]`). -/
def computeDmoCompressorLatencyHns (predelayUs : Int) : Nat :=
  let clamped :=
    if predelayUs < 0 then 0
    else if predelayUs > 4000 then 4000
    else predelayUs.toNat
  clamped * 10

theorem computeDmoCompressorLatencyHns_bounded (p : Int) :
    computeDmoCompressorLatencyHns p ≤ 40000 := by
  unfold computeDmoCompressorLatencyHns
  dsimp only
  split
  · omega
  · split <;> omega

/-- Bounds-safe DMO delay-line frame offset (`1 ≤ result < ringFrames` whenever `ringFrames ≥ 2`). -/
def computeDmoRingDelayFrames
    (delayUs sampleRate maxDelayFrames ringFrames : Nat) : Nat :=
  if ringFrames < 2 then 0
  else
    let hi := min maxDelayFrames (ringFrames - 1)
    let effHi := if hi < 1 then 1 else hi
    let raw := (delayUs * sampleRate) / 1000000
    if raw < 1 then 1
    else if raw > effHi then effHi
    else raw

theorem computeDmoRingDelayFrames_in_bounds
    (dUs sr maxD ring : Nat) (hring : ring ≥ 2) :
    let d := computeDmoRingDelayFrames dUs sr maxD ring
    1 ≤ d ∧ d < ring := by
  unfold computeDmoRingDelayFrames
  have hnot : ¬ (ring < 2) := by omega
  simp only [hnot, ↓reduceIte]
  split
  · omega
  · split
    · split <;> omega
    · split <;> omega

/-- BIBO-stable feedback clamp in milli-units (`|fb| ≤ 950`, non-negative when `allowNeg = false`). -/
def clampDmoFeedbackMilli (fbMilli : Int) (allowNeg : Bool) : Int :=
  let lo : Int := if allowNeg then -950 else 0
  if fbMilli < lo then lo
  else if fbMilli > 950 then 950
  else fbMilli

theorem clampDmoFeedbackMilli_bibo_stable (fb : Int) (an : Bool) :
    -950 ≤ clampDmoFeedbackMilli fb an ∧ clampDmoFeedbackMilli fb an ≤ 950 := by
  unfold clampDmoFeedbackMilli
  cases an <;> dsimp only
  · split
    · omega
    · split <;> omega
  · split
    · omega
    · split <;> omega

/-! ## DirectSound 8 + DMO Batch 5 Final Residual Formalization -/

/-- Transition result for `DsGlobalState::acquireSession`. -/
structure DsSessionAcquireFlat where
  ok : Bool
  nextRefs : Nat
  resetPools : Bool
  deriving DecidableEq, Repr

def stepDsSessionAcquire (sessionRefs : Nat) (openOk : Bool) : DsSessionAcquireFlat :=
  if sessionRefs == 0 then
    if openOk then { ok := true, nextRefs := 1, resetPools := true }
    else { ok := false, nextRefs := 0, resetPools := false }
  else
    { ok := true, nextRefs := sessionRefs + 1, resetPools := false }

theorem stepDsSessionAcquire_opens_iff_zero (r : Nat) (ok : Bool) :
    (stepDsSessionAcquire r ok).resetPools = true ↔ (r = 0 ∧ ok = true) := by
  unfold stepDsSessionAcquire
  cases r with
  | zero => cases ok <;> decide
  | succ n => simp

/-- Transition result for `DsGlobalState::releaseSession`. -/
structure DsSessionReleaseFlat where
  nextRefs : Nat
  callClose : Bool
  deriving DecidableEq, Repr

def stepDsSessionRelease (sessionRefs : Nat) : DsSessionReleaseFlat :=
  if sessionRefs == 0 then { nextRefs := 0, callClose := false }
  else if sessionRefs == 1 then { nextRefs := 0, callClose := true }
  else { nextRefs := sessionRefs - 1, callClose := false }

theorem stepDsSessionRelease_closes_iff_one (r : Nat) :
    (stepDsSessionRelease r).callClose = true ↔ r = 1 := by
  unfold stepDsSessionRelease
  match r with
  | 0 => decide
  | 1 => decide
  | n + 2 => simp

/-- Pool slot allocation/release transition guard preventing double-alloc and double-free. -/
def validateDsPoolTransition (isAlloc currentlyUsed : Bool) : Bool :=
  if isAlloc then !currentlyUsed else currentlyUsed

theorem validateDsPoolTransition_no_double :
    validateDsPoolTransition true true = false ∧
    validateDsPoolTransition false false = false ∧
    validateDsPoolTransition true false = true ∧
    validateDsPoolTransition false true = true := by
  decide

/-- Stale shared-cursor epoch guard (`slotEpoch >= lastLifecycleSeq`). -/
def shouldAcceptCursorSlotState (slotEpoch lastLifecycleSeq : Nat) : Bool :=
  if slotEpoch ≥ lastLifecycleSeq then true else false

theorem shouldAcceptCursorSlotState_monotone (e1 e2 seq : Nat) (hle : e1 ≤ e2)
    (hacc : shouldAcceptCursorSlotState e1 seq = true) :
    shouldAcceptCursorSlotState e2 seq = true := by
  unfold shouldAcceptCursorSlotState at hacc ⊢
  split at hacc
  · have : e2 ≥ seq := by omega
    simp [this]
  · simp at hacc

/-- Accumulates Primary virtual clock elapsed milliseconds monotonically when playing. -/
def stepPrimaryClockAccum (accumMs startMs nowMs : Nat) (wasPlaying : Bool) : Nat :=
  if wasPlaying && nowMs > startMs then accumMs + (nowMs - startMs) else accumMs

theorem stepPrimaryClockAccum_monotone (a s n : Nat) (p : Bool) :
    a ≤ stepPrimaryClockAccum a s n p := by
  unfold stepPrimaryClockAccum
  split <;> omega

/-- State transition for Primary buffer virtual clock on `Play()`. -/
structure PrimaryClockFlat where
  nextAccumMs : Nat
  nextStartMs : Nat
  deriving DecidableEq, Repr

def resolvePrimaryClockOnPlay (accumMs startMs nowMs : Nat) (wasPlaying : Bool) : PrimaryClockFlat :=
  if wasPlaying then { nextAccumMs := accumMs, nextStartMs := startMs }
  else { nextAccumMs := accumMs, nextStartMs := nowMs }

theorem resolvePrimaryClockOnPlay_idempotent (a s n : Nat) :
    resolvePrimaryClockOnPlay a s n true = ⟨a, s⟩ := rfl

/-- Single-stream DMO stream index guard (`idx == 0`). -/
def validateDmoStreamIndex (idx : Nat) : Bool :=
  if idx == 0 then true else false

theorem validateDmoStreamIndex_zero (i : Nat) :
    validateDmoStreamIndex i = true ↔ i = 0 := by
  unfold validateDmoStreamIndex
  cases i <;> simp

/-- `IMediaObject::GetInputType`/`GetOutputType` guard (`0=S_OK`, `1=INVALIDSTREAMINDEX`, `2=NO_MORE_ITEMS`). -/
def validateDmoSupportedTypeIndex (streamIdx typeIdx : Nat) : Nat :=
  if streamIdx != 0 then 1
  else if typeIdx ≥ 2 then 2
  else 0

theorem validateDmoSupportedTypeIndex_bounds :
    validateDmoSupportedTypeIndex 0 0 = 0 ∧
    validateDmoSupportedTypeIndex 0 1 = 0 ∧
    validateDmoSupportedTypeIndex 0 2 = 2 ∧
    validateDmoSupportedTypeIndex 1 0 = 1 := by
  decide

/-- `IMediaObject::GetInputCurrentType`/`GetOutputCurrentType` guard:
    `0=S_OK`, `1=INVALIDSTREAMINDEX`, `2=E_POINTER`, `3=TYPE_NOT_SET`. -/
def validateDmoCurrentTypeQuery (streamIdx : Nat) (hasOutPtr typeSet : Bool) : Nat :=
  if streamIdx != 0 then 1
  else if !hasOutPtr then 2
  else if !typeSet then 3
  else 0

theorem validateDmoCurrentTypeQuery_ok_iff (s : Nat) (hp ts : Bool) :
    validateDmoCurrentTypeQuery s hp ts = 0 ↔ (s = 0 ∧ hp = true ∧ ts = true) := by
  unfold validateDmoCurrentTypeQuery
  cases s with
  | zero => cases hp <;> cases ts <;> decide
  | succ n => simp

/-- Transition plan for `IMediaObject::Lock(LONG bLock)` preventing underflow double-leave. -/
structure DmoLockStepFlat where
  shouldEnter : Bool
  shouldLeave : Bool
  nextDepth : Nat
  deriving DecidableEq, Repr

def stepDmoLock (bLock : Bool) (depth : Nat) : DmoLockStepFlat :=
  if bLock then
    { shouldEnter := true, shouldLeave := false, nextDepth := depth + 1 }
  else if depth > 0 then
    { shouldEnter := false, shouldLeave := true, nextDepth := depth - 1 }
  else
    { shouldEnter := false, shouldLeave := false, nextDepth := 0 }

theorem stepDmoLock_no_underflow (d : Nat) :
    (stepDmoLock false 0).shouldLeave = false ∧
    (stepDmoLock false 0).nextDepth = 0 ∧
    (stepDmoLock true d).nextDepth = d + 1 := by
  unfold stepDmoLock
  simp

end DxcaCore.CircularCursor
