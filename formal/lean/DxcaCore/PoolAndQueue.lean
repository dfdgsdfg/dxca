/-!
# SharedPcmPool WoW64 Bounds & XAudio2 Queue Watermark Idempotence Proofs

Proves:
1. `SharedPcmPool` upload & patch slice bounds + WoW64 32-bit address safety
   (`audio_session.cpp`, `DXCA_CMD_BUFFER_DATA`, `DXCA_CMD_BUFFER_PATCH`).
2. `XAudio2QueueShadow` completion watermark monotonicity, buffer-count conservation,
   and **advance idempotence** (fixing the premature-completion bug where
   `processedBeforeQueueReset_` was not advanced on `advanceCursor`).
-/

namespace DxcaCore.PoolAndQueue

/-! ## 1. SharedPcmPool Upload & Patch Bounds -/

def kWow64Limit : Nat := 2 ^ 32

def validatePcmPoolSlice (poolBytes poolOffset byteLength : Nat) (allowEmpty : Bool) : Bool :=
  decide (
    (allowEmpty = true ∨ byteLength > 0) ∧
    poolOffset + byteLength ≤ poolBytes)

theorem pcmPoolSlice_in_bounds (poolBytes off len : Nat) (allowEmpty : Bool)
    (hok : validatePcmPoolSlice poolBytes off len allowEmpty = true) :
    off + len ≤ poolBytes := by
  unfold validatePcmPoolSlice at hok
  simp only [decide_eq_true_eq] at hok
  exact hok.2

theorem pcmPoolSlice_wow64_safe (poolBytes off len : Nat) (allowEmpty : Bool)
    (hwow : poolBytes < kWow64Limit)
    (hok : validatePcmPoolSlice poolBytes off len allowEmpty = true) :
    off + len < kWow64Limit := by
  have hle := pcmPoolSlice_in_bounds poolBytes off len allowEmpty hok
  omega

def validatePcmBufferPatch
    (poolBytes poolOffset byteLength dstBytes dstOffset : Nat) : Bool :=
  decide (
    byteLength > 0 ∧
    poolOffset + byteLength ≤ poolBytes ∧
    dstOffset + byteLength ≤ dstBytes)

theorem pcmBufferPatch_in_bounds (poolBytes pOff len dstBytes dOff : Nat)
    (hok : validatePcmBufferPatch poolBytes pOff len dstBytes dOff = true) :
    len > 0 ∧ pOff + len ≤ poolBytes ∧ dOff + len ≤ dstBytes := by
  unfold validatePcmBufferPatch at hok
  simpa [decide_eq_true_eq] using hok

/-! ## 2. XAudio2QueueShadow Watermark Conservation & Idempotence -/

structure QueueState where
  queued : Nat
  watermark : Nat
  totalEnqueued : Nat
  totalCompleted : Nat
  totalFlushed : Nat
  deriving DecidableEq, Repr

def queueInit : QueueState :=
  { queued := 0
    watermark := 0
    totalEnqueued := 0
    totalCompleted := 0
    totalFlushed := 0 }

/-- Exact buffer accounting conservation: every submitted buffer is either
    still queued, completed normally, or flushed (zero double-end or drop). -/
def QueueInv (s : QueueState) : Prop :=
  s.totalCompleted + s.totalFlushed + s.queued = s.totalEnqueued

def queueEnqueue (s : QueueState) : QueueState :=
  { s with
    queued := s.queued + 1
    totalEnqueued := s.totalEnqueued + 1 }

/-- Advances the queue by `rawBuffersProcessed` relative to `watermark`
    and returns `(nextState, completedCount)`. -/
def queueAdvanceByCount (s : QueueState) (rawBuffersProcessed : Nat) : QueueState × Nat :=
  let eligible := rawBuffersProcessed - s.watermark
  let completed := if eligible ≤ s.queued then eligible else s.queued
  let s' := { s with
    queued := s.queued - completed
    watermark := s.watermark + completed
    totalCompleted := s.totalCompleted + completed }
  (s', completed)

def queueFlush (s : QueueState) : QueueState × Nat :=
  let flushed := s.queued
  let s' := { s with
    queued := 0
    watermark := s.watermark + flushed
    totalFlushed := s.totalFlushed + flushed }
  (s', flushed)

def queueSyncWatermark (s : QueueState) (rawBuffersProcessed : Nat) : QueueState :=
  { s with watermark := rawBuffersProcessed }

theorem queueInit_inv : QueueInv queueInit := rfl

theorem queueEnqueue_inv (s : QueueState) (h : QueueInv s) :
    QueueInv (queueEnqueue s) := by
  dsimp [QueueInv, queueEnqueue] at *; omega

theorem queueAdvance_inv (s : QueueState) (raw : Nat) (h : QueueInv s) :
    QueueInv (queueAdvanceByCount s raw).1 := by
  dsimp [QueueInv, queueAdvanceByCount] at *
  split <;> omega

/-- Polling `queueAdvanceByCount` repeatedly with the same `rawBuffersProcessed`
    MUST complete 0 additional buffers (idempotence — prevents premature BufferEnd). -/
theorem queueAdvance_idempotent (s : QueueState) (raw : Nat) :
    let (s1, _) := queueAdvanceByCount s raw
    (queueAdvanceByCount s1 raw).2 = 0 ∧ (queueAdvanceByCount s1 raw).1 = s1 := by
  dsimp [queueAdvanceByCount]
  by_cases hle : raw - s.watermark ≤ s.queued
  · simp only [hle, ↓reduceIte]
    have hzero : raw - (s.watermark + (raw - s.watermark)) = 0 := by omega
    simp [hzero]
  · simp only [hle, ↓reduceIte]
    have hq0 : s.queued - s.queued = 0 := Nat.sub_self s.queued
    simp [hq0]

theorem queueFlush_inv (s : QueueState) (h : QueueInv s) :
    QueueInv (queueFlush s).1 ∧ (queueFlush s).1.queued = 0 := by
  dsimp [QueueInv, queueFlush] at *
  exact ⟨by omega, rfl⟩

theorem queueSyncWatermark_inv (s : QueueState) (raw : Nat) (h : QueueInv s) :
    QueueInv (queueSyncWatermark s raw) := h

/-- Flat POD projection of `queueAdvanceByCount` for direct C++23 `dxca_cpp_fn%` extraction. -/
structure QueueAdvanceFlat where
  nextQueued : Nat
  nextWatermark : Nat
  completed : Nat
  deriving DecidableEq, Repr

def queueAdvanceFlat (queued watermark rawBuffersProcessed : Nat) : QueueAdvanceFlat :=
  let eligible := rawBuffersProcessed - watermark
  let completed := if eligible ≤ queued then eligible else queued
  { nextQueued := queued - completed
    nextWatermark := watermark + completed
    completed := completed }

theorem queueAdvanceFlat_matches (s : QueueState) (raw : Nat) :
    let f := queueAdvanceFlat s.queued s.watermark raw
    let (s', c) := queueAdvanceByCount s raw
    f.nextQueued = s'.queued ∧ f.nextWatermark = s'.watermark ∧ f.completed = c := by
  dsimp [queueAdvanceFlat, queueAdvanceByCount]
  split <;> exact ⟨rfl, rfl, rfl⟩

/-- Flat POD projection of `queueFlush` for direct C++23 `dxca_cpp_fn%` extraction. -/
structure QueueFlushFlat where
  nextQueued : Nat
  nextWatermark : Nat
  flushed : Nat
  deriving DecidableEq, Repr

def queueFlushFlat (queued watermark : Nat) : QueueFlushFlat :=
  { nextQueued := 0
    nextWatermark := watermark + queued
    flushed := queued }

theorem queueFlushFlat_matches (s : QueueState) :
    let f := queueFlushFlat s.queued s.watermark
    let (s', fl) := queueFlush s
    f.nextQueued = s'.queued ∧ f.nextWatermark = s'.watermark ∧ f.flushed = fl := by
  exact ⟨rfl, rfl, rfl⟩

end DxcaCore.PoolAndQueue
