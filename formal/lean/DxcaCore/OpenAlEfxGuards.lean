import DxcaCore.OpenAlGuards
import DxcaCore.Generated.AbiConstants

/-!
# OpenAL EFX Float/Int, Pause, Capture, Queue & EAX Residual Guards (`DxcaCore.OpenAlEfxGuards`)

Formal Batch 2 residual guards for OpenAL filter/effect parameters, capture run state,
loopback advance/context attributes, device pause, stream bind, seek target, latency
packing, max voices, ADPCM decoded bytes, queue shadow FSM, EAX 4.5 slot sub-ops,
effect GUID mapping, and batch emission checks.
-/

namespace DxcaCore.OpenAlEfxGuards

open DxcaCore.OpenAlGuards
open DxcaCore.Generated.AbiConstants

/-! ## 6. OpenAL Batch 2 Complete Residual Guards (EFX Float Table, Pause/Capture/Queue FSMs, EAX/Loopback Safety) -/

/-- Canonical `AL_FILTER_TYPE` allowlist (`0=NULL, 1=LOWPASS, 2=HIGHPASS, 3=BANDPASS`). -/
def validateOalFilterType (alType : Nat) : Bool :=
  if alType ≤ AL_FILTER_BANDPASS then true else false

theorem validateOalFilterType_allowlist :
    validateOalFilterType 0 = true ∧
    validateOalFilterType 3 = true ∧
    validateOalFilterType 4 = false := by
  decide

/-- Strict OpenAL boolean int validator (`AL_FALSE=0` or `AL_TRUE=1`). -/
def validateOalBoolInt (v : Int) : Bool :=
  if v == 0 || v == 1 then true else false

theorem validateOalBoolInt_exact :
    validateOalBoolInt 0 = true ∧
    validateOalBoolInt 1 = true ∧
    validateOalBoolInt 2 = false ∧
    validateOalBoolInt (-1) = false := by
  decide

/-- Helper for micro-scaled closed-interval checks (`0=OK`, `2=AL_INVALID_VALUE`). -/
def oalInRangeMicro (valMicro lo hi : Int) : Nat :=
  if lo ≤ valMicro ∧ valMicro ≤ hi then 0 else 2

/-- Unified OpenAL EFX 1.0 float parameter range table (micro-scaled `val * 10^6`):
    Checks enum BEFORE value! Returns `0=OK`, `1=AL_INVALID_ENUM`, `2=AL_INVALID_VALUE`. -/
def validateOalEffectFloatParamMicro (effType param : Nat) (valMicro : Int) : Nat :=
  if effType == AL_EFFECT_REVERB then
    if param == AL_REVERB_DENSITY then oalInRangeMicro valMicro 0 1000000
    else if param == AL_REVERB_DIFFUSION then oalInRangeMicro valMicro 0 1000000
    else if param == AL_REVERB_GAIN then oalInRangeMicro valMicro 0 1000000
    else if param == AL_REVERB_GAINHF then oalInRangeMicro valMicro 0 1000000
    else if param == AL_REVERB_DECAY_TIME then oalInRangeMicro valMicro 100000 20000000
    else if param == AL_REVERB_DECAY_HFRATIO then oalInRangeMicro valMicro 100000 2000000
    else if param == AL_REVERB_REFLECTIONS_GAIN then oalInRangeMicro valMicro 0 3160000
    else if param == AL_REVERB_REFLECTIONS_DELAY then oalInRangeMicro valMicro 0 300000
    else if param == AL_REVERB_LATE_REVERB_GAIN then oalInRangeMicro valMicro 0 10000000
    else if param == AL_REVERB_LATE_REVERB_DELAY then oalInRangeMicro valMicro 0 100000
    else if param == AL_REVERB_AIR_ABSORPTION_GAINHF then oalInRangeMicro valMicro 892000 1000000
    else if param == AL_REVERB_ROOM_ROLLOFF_FACTOR then oalInRangeMicro valMicro 0 10000000
    else 1
  else if effType == AL_EFFECT_EAXREVERB then
    if param == AL_EAXREVERB_DENSITY then oalInRangeMicro valMicro 0 1000000
    else if param == AL_EAXREVERB_DIFFUSION then oalInRangeMicro valMicro 0 1000000
    else if param == AL_EAXREVERB_GAIN then oalInRangeMicro valMicro 0 1000000
    else if param == AL_EAXREVERB_GAINHF then oalInRangeMicro valMicro 0 1000000
    else if param == AL_EAXREVERB_GAINLF then oalInRangeMicro valMicro 0 1000000
    else if param == AL_EAXREVERB_DECAY_TIME then oalInRangeMicro valMicro 100000 20000000
    else if param == AL_EAXREVERB_DECAY_HFRATIO then oalInRangeMicro valMicro 100000 2000000
    else if param == AL_EAXREVERB_DECAY_LFRATIO then oalInRangeMicro valMicro 100000 2000000
    else if param == AL_EAXREVERB_REFLECTIONS_GAIN then oalInRangeMicro valMicro 0 3160000
    else if param == AL_EAXREVERB_REFLECTIONS_DELAY then oalInRangeMicro valMicro 0 300000
    else if param == AL_EAXREVERB_LATE_REVERB_GAIN then oalInRangeMicro valMicro 0 10000000
    else if param == AL_EAXREVERB_LATE_REVERB_DELAY then oalInRangeMicro valMicro 0 100000
    else if param == AL_EAXREVERB_ECHO_TIME then oalInRangeMicro valMicro 75000 250000
    else if param == AL_EAXREVERB_ECHO_DEPTH then oalInRangeMicro valMicro 0 1000000
    else if param == AL_EAXREVERB_MODULATION_TIME then oalInRangeMicro valMicro 40000 4000000
    else if param == AL_EAXREVERB_MODULATION_DEPTH then oalInRangeMicro valMicro 0 1000000
    else if param == AL_EAXREVERB_AIR_ABSORPTION_GAINHF then oalInRangeMicro valMicro 892000 1000000
    else if param == AL_EAXREVERB_HFREFERENCE then oalInRangeMicro valMicro 1000000000 20000000000
    else if param == AL_EAXREVERB_LFREFERENCE then oalInRangeMicro valMicro 20000000 1000000000
    else if param == AL_EAXREVERB_ROOM_ROLLOFF_FACTOR then oalInRangeMicro valMicro 0 10000000
    else 1
  else if effType == AL_EFFECT_CHORUS then
    if param == AL_CHORUS_RATE then oalInRangeMicro valMicro 0 10000000
    else if param == AL_CHORUS_DEPTH then oalInRangeMicro valMicro 0 1000000
    else if param == AL_CHORUS_FEEDBACK then oalInRangeMicro valMicro (-1000000) 1000000
    else if param == AL_CHORUS_DELAY then oalInRangeMicro valMicro 0 16000
    else 1
  else if effType == AL_EFFECT_DISTORTION then
    if param == AL_DISTORTION_EDGE then oalInRangeMicro valMicro 0 1000000
    else if param == AL_DISTORTION_GAIN then oalInRangeMicro valMicro 10000 1000000
    else if param == AL_DISTORTION_LOWPASS_CUTOFF then oalInRangeMicro valMicro 80000000 24000000000
    else if param == AL_DISTORTION_EQCENTER then oalInRangeMicro valMicro 80000000 24000000000
    else if param == AL_DISTORTION_EQBANDWIDTH then oalInRangeMicro valMicro 80000000 24000000000
    else 1
  else if effType == AL_EFFECT_ECHO then
    if param == AL_ECHO_DELAY then oalInRangeMicro valMicro 0 207000
    else if param == AL_ECHO_LRDELAY then oalInRangeMicro valMicro 0 404000
    else if param == AL_ECHO_DAMPING then oalInRangeMicro valMicro 0 990000
    else if param == AL_ECHO_FEEDBACK then oalInRangeMicro valMicro 0 1000000
    else if param == AL_ECHO_SPREAD then oalInRangeMicro valMicro (-1000000) 1000000
    else 1
  else if effType == AL_EFFECT_FLANGER then
    if param == AL_FLANGER_RATE then oalInRangeMicro valMicro 0 10000000
    else if param == AL_FLANGER_DEPTH then oalInRangeMicro valMicro 0 1000000
    else if param == AL_FLANGER_FEEDBACK then oalInRangeMicro valMicro (-1000000) 1000000
    else if param == AL_FLANGER_DELAY then oalInRangeMicro valMicro 0 4000
    else 1
  else if effType == AL_EFFECT_FREQUENCY_SHIFTER then
    if param == AL_FREQUENCY_SHIFTER_FREQUENCY then oalInRangeMicro valMicro 0 24000000000 else 1
  else if effType == AL_EFFECT_VOCAL_MORPHER then
    if param == AL_VOCAL_MORPHER_RATE then oalInRangeMicro valMicro 0 10000000 else 1
  else if effType == AL_EFFECT_RING_MODULATOR then
    if param == AL_RING_MODULATOR_FREQUENCY then oalInRangeMicro valMicro 0 8000000000
    else if param == AL_RING_MODULATOR_HIGHPASS_CUTOFF then oalInRangeMicro valMicro 0 24000000000
    else 1
  else if effType == AL_EFFECT_AUTOWAH then
    if param == AL_AUTOWAH_ATTACK_TIME then oalInRangeMicro valMicro 100 1000000
    else if param == AL_AUTOWAH_RELEASE_TIME then oalInRangeMicro valMicro 100 1000000
    else if param == AL_AUTOWAH_RESONANCE then oalInRangeMicro valMicro 2000000 1000000000
    else if param == AL_AUTOWAH_PEAK_GAIN then oalInRangeMicro valMicro 30 31621000000
    else 1
  else if effType == AL_EFFECT_EQUALIZER then
    if param == AL_EQUALIZER_LOW_GAIN then oalInRangeMicro valMicro 126000 7943000
    else if param == AL_EQUALIZER_LOW_CUTOFF then oalInRangeMicro valMicro 50000000 800000000
    else if param == AL_EQUALIZER_MID1_GAIN then oalInRangeMicro valMicro 126000 7943000
    else if param == AL_EQUALIZER_MID1_CENTER then oalInRangeMicro valMicro 200000000 3000000000
    else if param == AL_EQUALIZER_MID1_WIDTH then oalInRangeMicro valMicro 10000 1000000
    else if param == AL_EQUALIZER_MID2_GAIN then oalInRangeMicro valMicro 126000 7943000
    else if param == AL_EQUALIZER_MID2_CENTER then oalInRangeMicro valMicro 1000000000 8000000000
    else if param == AL_EQUALIZER_MID2_WIDTH then oalInRangeMicro valMicro 10000 1000000
    else if param == AL_EQUALIZER_HIGH_GAIN then oalInRangeMicro valMicro 126000 7943000
    else if param == AL_EQUALIZER_HIGH_CUTOFF then oalInRangeMicro valMicro 4000000000 16000000000
    else 1
  else if effType == AL_EFFECT_DEDICATED_LFE || effType == AL_EFFECT_DEDICATED_DIALOGUE then
    if param == AL_DEDICATED_GAIN then oalInRangeMicro valMicro 0 1000000000 else 1
  else
    1

theorem validateOalEffectFloatParamMicro_bounds :
    validateOalEffectFloatParamMicro 0x0001 0x0005 1490000 = 0 ∧
    validateOalEffectFloatParamMicro 0x0001 0x0005 (-1) = 2 ∧
    validateOalEffectFloatParamMicro 0x0000 0x0001 (-999) = 1 ∧
    validateOalEffectFloatParamMicro 0x000A 0x0004 30 = 0 ∧
    validateOalEffectFloatParamMicro 0x000A 0x0004 29 = 2 ∧
    validateOalEffectFloatParamMicro 0x9000 0x0001 (-1) = 2 := by
  decide

/-- Clamps `AL_DEDICATED_GAIN` (milli-units) to `[0, 1000000]` (0.0 .. 1000.0). -/
def sanitizeOalDedicatedGainMilli (gainMilli : Int) : Int :=
  if gainMilli < 0 then 0
  else if gainMilli > 1000000 then 1000000
  else gainMilli

theorem sanitizeOalDedicatedGainMilli_in_range (g : Int) :
    0 ≤ sanitizeOalDedicatedGainMilli g ∧ sanitizeOalDedicatedGainMilli g ≤ 1000000 := by
  unfold sanitizeOalDedicatedGainMilli
  split <;> (try split) <;> omega

/-- Idempotent `ALC_EXT_CAPTURE` start/stop FSM (`shouldEmit = false` on redundant calls). -/
structure OalCaptureRunFlat where
  shouldEmit : Bool
  nextRunning : Bool
  deriving DecidableEq, Repr

def stepOalCaptureRunState (running startOp : Bool) : OalCaptureRunFlat :=
  if startOp then
    if running then { shouldEmit := false, nextRunning := true }
    else { shouldEmit := true, nextRunning := true }
  else
    if running then { shouldEmit := true, nextRunning := false }
    else { shouldEmit := false, nextRunning := false }

theorem stepOalCaptureRunState_idempotent (r : Bool) :
    (stepOalCaptureRunState r r).shouldEmit = false ∧
    (stepOalCaptureRunState r r).nextRunning = r := by
  cases r <;> decide

/-- Canonical 6-format OpenAL capture allowlist -> `DXCA_FMT_*` (`0` = unsupported). -/
def mapOalCaptureFormat (alFmt : Nat) : Nat :=
  if alFmt == AL_FORMAT_MONO8 then 1
  else if alFmt == AL_FORMAT_MONO16 then 2
  else if alFmt == AL_FORMAT_STEREO8 then 3
  else if alFmt == AL_FORMAT_STEREO16 then 4
  else if alFmt == AL_FORMAT_MONO_FLOAT32 then 5
  else if alFmt == AL_FORMAT_STEREO_FLOAT32 then 6
  else 0

theorem mapOalCaptureFormat_bounds (f : Nat) :
    mapOalCaptureFormat f ≤ 6 := by
  unfold mapOalCaptureFormat
  repeat (split <;> try omega)

/-- Guards `alcRenderSamplesSOFT` against 32-bit `size_t` overflow (`samples * dstCh ≤ 134217728`). -/
def validateOalLoopbackRenderArgs (samples dstCh : Nat) : Bool :=
  if 1 ≤ dstCh ∧ dstCh ≤ 8 ∧ samples ≤ 16777216 then true else false

theorem validateOalLoopbackRenderArgs_no_overflow (samples dstCh : Nat)
    (h : validateOalLoopbackRenderArgs samples dstCh = true) :
    samples * dstCh ≤ 134217728 := by
  unfold validateOalLoopbackRenderArgs at h
  split at h
  · rename_i hc
    have h1 : samples ≤ 16777216 := hc.2.2
    have h2 : dstCh ≤ 8 := hc.2.1
    calc samples * dstCh ≤ 16777216 * 8 := Nat.mul_le_mul h1 h2
      _ = 134217728 := by decide
  · simp at h

/-- O(1) modulo advance for loopback playback (eliminates infinite `while` wrap loops on huge pitch). -/
structure OalLoopAdvFlat where
  wrapped : Bool
  reachedEnd : Bool
  nextPosMilli : Nat
  deriving DecidableEq, Repr

def stepOalLoopbackAdvance
    (posMilli stepMilli loopStartMilli loopEndMilli : Nat) (looping : Bool) : OalLoopAdvFlat :=
  let clampedStep := min stepMilli 100000000
  let nxt := posMilli + clampedStep
  if loopEndMilli ≤ loopStartMilli then
    { wrapped := false, reachedEnd := true, nextPosMilli := loopStartMilli }
  else if nxt < loopEndMilli then
    { wrapped := false, reachedEnd := false, nextPosMilli := nxt }
  else if looping then
    let span := loopEndMilli - loopStartMilli
    let rem := (nxt - loopStartMilli) % span
    { wrapped := true, reachedEnd := false, nextPosMilli := loopStartMilli + rem }
  else
    { wrapped := false, reachedEnd := true, nextPosMilli := loopEndMilli }

theorem stepOalLoopbackAdvance_in_span (pos step ls le : Nat) (hspan : ls < le) :
    let r := stepOalLoopbackAdvance pos step ls le true
    r.nextPosMilli < le ∧ (r.wrapped = true → ls ≤ r.nextPosMilli) := by
  unfold stepOalLoopbackAdvance
  have hnotle : ¬ (le ≤ ls) := by omega
  simp only [hnotle, ↓reduceIte]
  split
  · dsimp only
    constructor
    · omega
    · intro h; simp at h
  · dsimp only
    have hposSpan : 0 < le - ls := by omega
    have hmod : (pos + min step 100000000 - ls) % (le - ls) < le - ls :=
      Nat.mod_lt _ hposSpan
    omega

/-- Idempotent `ALC_SOFT_pause_device` transition preventing double-pause `pausedOnSuspend` wipe. -/
structure OalDevicePauseFlat where
  shouldTransition : Bool
  nextPaused : Bool
  deriving DecidableEq, Repr

def stepOalDevicePause (paused pauseOp : Bool) : OalDevicePauseFlat :=
  if pauseOp then
    if paused then { shouldTransition := false, nextPaused := true }
    else { shouldTransition := true, nextPaused := true }
  else
    if paused then { shouldTransition := true, nextPaused := false }
    else { shouldTransition := false, nextPaused := false }

theorem stepOalDevicePause_idempotent (p : Bool) :
    (stepOalDevicePause p p).shouldTransition = false ∧
    (stepOalDevicePause p p).nextPaused = p := by
  cases p <;> decide

/-- Enforces all 3 mandatory `ALC_SOFT_loopback` context attributes are present & valid. -/
def validateOalLoopbackContextAttrs
    (hasFreq hasCh hasType : Bool) (freq : Int) (chEnum typeEnum : Nat) : Bool :=
  if hasFreq && hasCh && hasType then
    validateOalLoopbackFormat freq chEnum typeEnum
  else false

theorem validateOalLoopbackContextAttrs_requires_all :
    validateOalLoopbackContextAttrs false true true 48000 0x1501 0x1406 = false ∧
    validateOalLoopbackContextAttrs true false true 48000 0x1501 0x1406 = false ∧
    validateOalLoopbackContextAttrs true true false 48000 0x1501 0x1406 = false ∧
    validateOalLoopbackContextAttrs true true true 48000 0x1501 0x1406 = true := by
  decide

/-- OpenAL 1.1 `alSourcei(AL_BUFFER)` validator including streaming-source rejection (`0=OK, 1=NAME, 2=OP`). -/
def validateOalSourceBufferBindStream
    (curState bid base count : Nat) (allocated queueMode : Bool) (fifoCount : Nat) : Nat :=
  let baseCode := validateOalSourceBufferBind curState bid base count allocated
  if baseCode != 0 then baseCode
  else if bid != 0 && queueMode && fifoCount > 0 then 2
  else 0

theorem validateOalSourceBufferBindStream_rejects_streaming :
    validateOalSourceBufferBindStream 0x1014 1 1 64 true true 2 = 2 ∧
    validateOalSourceBufferBindStream 0x1014 0 1 64 false true 2 = 0 := by
  decide

/-- Validates seek offset (`0=OK`, `1=NO_BUFFER_NOOP`, `2=AL_INVALID_VALUE`). -/
def validateOalSeekTarget (hasBuf : Bool) (targetFrame totalFrames : Nat) : Nat :=
  if !hasBuf then 1
  else if targetFrame > totalFrames then 2
  else 0

theorem validateOalSeekTarget_bounds (tf tot : Nat)
    (hok : validateOalSeekTarget true tf tot = 0) :
    tf ≤ tot := by
  unfold validateOalSeekTarget at hok
  simp only [Bool.not_true, Bool.false_eq_true, ↓reduceIte] at hok
  split at hok
  · simp at hok
  · omega

/-- Unsigned-safe 32.32 fixed-point packing for `AL_SAMPLE_OFFSET_LATENCY_SOFT` (no signed-shift UB). -/
def packOalSoftLatencyQ32 (whole fracQ32 : Nat) : Nat :=
  let w := whole % 2147483648
  let f := fracQ32 % 4294967296
  w * 4294967296 + f

theorem packOalSoftLatencyQ32_fits_i64 (w f : Nat) :
    packOalSoftLatencyQ32 w f < 9223372036854775808 := by
  unfold packOalSoftLatencyQ32
  dsimp only
  have hw : w % 2147483648 < 2147483648 := Nat.mod_lt _ (by decide)
  have hf : f % 4294967296 < 4294967296 := Nat.mod_lt _ (by decide)
  omega

/-- Formalized OpenAL `maxVoices` clamp (`[16, openalCap]`, fallback `openalCap`). -/
def validateOalMaxVoices (cfgMax openalCap : Nat) : Nat :=
  if cfgMax ≥ 16 ∧ cfgMax ≤ openalCap then cfgMax else openalCap

theorem validateOalMaxVoices_le_cap (c cap : Nat) :
    validateOalMaxVoices c cap ≤ cap := by
  unfold validateOalMaxVoices
  split <;> omega

/-- Guards ADPCM decoded byte count against `size_t -> ALsizei` signed 32-bit overflow. -/
def validateOalAdpcmDecodedBytes (sampleCount : Nat) : Bool :=
  if sampleCount * 2 ≤ 2147483647 then true else false

theorem validateOalAdpcmDecodedBytes_safe (n : Nat)
    (h : validateOalAdpcmDecodedBytes n = true) :
    n * 2 ≤ 2147483647 := by
  unfold validateOalAdpcmDecodedBytes at h
  split at h
  · assumption
  · simp at h

/-- Write-side PE<->Unix queue shadow FSM (`op`: `0=Queue(nb), 1=Stop, 2=Play, 3=Rewind, 4=Unqueue(nb), 5=DetachAll`).
    Preserves `optimisticStop` when queueing onto an already-stopped source until `Play`/`Rewind` or full drain. -/
structure OalQueueShadowFlat where
  fifoCount : Nat
  nextSeq : Nat
  unqueuedTotal : Nat
  optimisticStop : Bool
  optimisticStopSeq : Nat
  unixQueueCleared : Bool
  deriving DecidableEq, Repr

def stepOalQueueShadow
    (op fifoCount nextSeq unqueuedTotal : Nat)
    (optimisticStop : Bool) (optStopSeq : Nat) (unixQueueCleared : Bool) (arg : Nat) :
    OalQueueShadowFlat :=
  match op with
  | 0 =>  -- Queue(nb)
    { fifoCount := fifoCount + arg
      nextSeq := nextSeq + arg
      unqueuedTotal := unqueuedTotal
      optimisticStop := optimisticStop
      optimisticStopSeq := optStopSeq
      unixQueueCleared := unixQueueCleared }
  | 1 =>  -- Stop
    { fifoCount := fifoCount
      nextSeq := nextSeq
      unqueuedTotal := unqueuedTotal
      optimisticStop := true
      optimisticStopSeq := nextSeq
      unixQueueCleared := true }
  | 2 =>  -- Play
    { fifoCount := fifoCount
      nextSeq := nextSeq
      unqueuedTotal := unqueuedTotal
      optimisticStop := false
      optimisticStopSeq := 0
      unixQueueCleared := false }
  | 3 =>  -- Rewind
    { fifoCount := fifoCount
      nextSeq := nextSeq
      unqueuedTotal := unqueuedTotal
      optimisticStop := false
      optimisticStopSeq := 0
      unixQueueCleared := false }
  | 4 =>  -- Unqueue(nb)
    let nb := min arg fifoCount
    let rem := fifoCount - nb
    { fifoCount := rem
      nextSeq := nextSeq
      unqueuedTotal := unqueuedTotal + nb
      optimisticStop := if rem == 0 then false else optimisticStop
      optimisticStopSeq := if rem == 0 then 0 else optStopSeq
      unixQueueCleared := if rem == 0 then false else unixQueueCleared }
  | 5 =>  -- DetachAll
    { fifoCount := 0
      nextSeq := nextSeq
      unqueuedTotal := nextSeq
      optimisticStop := false
      optimisticStopSeq := 0
      unixQueueCleared := false }
  | _ =>
    { fifoCount := fifoCount
      nextSeq := nextSeq
      unqueuedTotal := unqueuedTotal
      optimisticStop := optimisticStop
      optimisticStopSeq := optStopSeq
      unixQueueCleared := unixQueueCleared }

theorem stepOalQueueShadow_queue_preserves_stop (fc ns uq oss nb : Nat) :
    let s1 := stepOalQueueShadow 1 fc ns uq false oss false 0
    let s2 := stepOalQueueShadow 0 s1.fifoCount s1.nextSeq s1.unqueuedTotal
                s1.optimisticStop s1.optimisticStopSeq s1.unixQueueCleared nb
    s2.optimisticStop = true ∧ s2.optimisticStopSeq = ns ∧ s2.fifoCount = fc + nb := by
  simp [stepOalQueueShadow]

/-- Unified EAX 4.5 slot lock/effect-load validator (`0=OK, 1=AL_INVALID_OPERATION, 2=AL_INVALID_VALUE`). -/
def validateOalEax45SlotSubOp (sub : Nat) (locked sameEffect : Bool) (lockVal : Int) : Nat :=
  match sub with
  | 1 => if locked && !sameEffect then 1 else 0   -- ALLPARAMETERS
  | 2 => if locked && !sameEffect then 1 else 0   -- LOADEFFECT
  | 4 => if lockVal == 0 || lockVal == 1 then 0 else 2  -- LOCK
  | _ => 0

theorem validateOalEax45SlotSubOp_consistent (locked sameEff : Bool) :
    validateOalEax45SlotSubOp 1 locked sameEff 0 =
    validateOalEax45SlotSubOp 2 locked sameEff 0 := rfl

/-- Prevents EAX 2/3 listener commit from forcibly re-attaching a source whose EAX room send is muted. -/
def shouldForceReattachEaxSlot (curSlotId : Nat) (eaxRoomMuted : Bool) : Bool :=
  if curSlotId == 0 && !eaxRoomMuted then true else false

theorem shouldForceReattachEaxSlot_respects_mute (slot : Nat) :
    shouldForceReattachEaxSlot slot true = false := by
  simp [shouldForceReattachEaxSlot]

/-- Bounded `[0, 1000]` EAX 4.5 per-slot send product `(min a 1000 * min b 1000) / 1000`. -/
def computeOalEaxSendProductMilli (sendMilli roomMilli : Nat) : Nat :=
  (min sendMilli 1000 * min roomMilli 1000) / 1000

theorem computeOalEaxSendProductMilli_le_1000 (a b : Nat) :
    computeOalEaxSendProductMilli a b ≤ 1000 := by
  unfold computeOalEaxSendProductMilli
  have ha : min a 1000 ≤ 1000 := Nat.min_le_right _ _
  have hb : min b 1000 ≤ 1000 := Nat.min_le_right _ _
  have hprod : min a 1000 * min b 1000 ≤ 1000 * 1000 := Nat.mul_le_mul ha hb
  omega

/-- Maps EAX effect GUID code (`0=NULL, 1..11=known EAX effects, ≥12=unknown -> NULL`). -/
def resolveOalEffectGuidKind (guidCode : Nat) : Nat :=
  match guidCode with
  | 0 => 0    -- DXCA_EFX_EFFECT_NULL
  | 1 => 12   -- DXCA_EFX_EFFECT_EAXREVERB
  | 2 => 2    -- DXCA_EFX_EFFECT_CHORUS
  | 3 => 3    -- DXCA_EFX_EFFECT_DISTORTION
  | 4 => 4    -- DXCA_EFX_EFFECT_ECHO
  | 5 => 5    -- DXCA_EFX_EFFECT_FLANGER
  | 6 => 6    -- DXCA_EFX_EFFECT_FREQUENCY_SHIFTER
  | 7 => 7    -- DXCA_EFX_EFFECT_VOCAL_MORPHER
  | 8 => 8    -- DXCA_EFX_EFFECT_PITCH_SHIFTER
  | 9 => 9    -- DXCA_EFX_EFFECT_RING_MODULATOR
  | 10 => 10  -- DXCA_EFX_EFFECT_AUTOWAH
  | 11 => 11  -- DXCA_EFX_EFFECT_COMPRESSOR
  | 12 => 13  -- DXCA_EFX_EFFECT_EQUALIZER
  | _ => 0    -- Unknown GUID -> NULL (never silently fallback to reverb!)

theorem resolveOalEffectGuidKind_unknown_is_null (c : Nat) (hc : c ≥ 13) :
    resolveOalEffectGuidKind c = 0 := by
  unfold resolveOalEffectGuidKind
  split <;> omega

/-- Batch emission policy (`OalBatchGuard` suppressed in loopback; never wakes on begin). -/
def shouldEmitOalBatch (isLoopback : Bool) : Bool := !isLoopback

theorem shouldEmitOalBatch_loopback_false :
    shouldEmitOalBatch true = false := rfl

/-- Shared batch array argument validator (`0=OK`, `1=NOOP_ZERO`, `2=AL_INVALID_VALUE`). -/
def validateOalBatchCount (n : Int) (hasPtr : Bool) : Nat :=
  if n < 0 then 2
  else if n == 0 then 1
  else if !hasPtr then 2
  else 0

theorem validateOalBatchCount_guards :
    validateOalBatchCount (-1) true = 2 ∧
    validateOalBatchCount 0 false = 1 ∧
    validateOalBatchCount 1 false = 2 ∧
    validateOalBatchCount 4 true = 0 := by
  decide

end DxcaCore.OpenAlEfxGuards
