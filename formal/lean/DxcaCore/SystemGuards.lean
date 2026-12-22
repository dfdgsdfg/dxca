-- SPDX-License-Identifier: LGPL-2.1-or-later
-- Formal guards for AVRT (avrt.dll), PE<->Unix Bridge (winedxca),
-- and binary codec/asset parsers (XWMA, HRIR/SOFA).

namespace DxcaCore.SystemGuards

structure AvrtPrioAdjFlat where
  relPrio : Int
  periodUs : Nat
  deriving Repr, DecidableEq

structure MachRtPolicyFlat where
  useRt : Bool
  clampedRelPrio : Int
  periodTicks : Nat
  compTicks : Nat
  constraintTicks : Nat
  deriving Repr, DecidableEq

structure BridgeSessionRefFlat where
  nextRef : Nat
  shouldCreate : Bool
  shouldDestroy : Bool
  deriving Repr, DecidableEq

structure XwmaCumStepFlat where
  valid : Bool
  nextPrev : Nat
  deriving Repr, DecidableEq

-- ============================================================================
-- Priority 1: AVRT (avrt.dll)
-- ============================================================================

def selectMaxAvrtTask (rankA : Nat) (relPrioA : Int) (rankB : Nat) (relPrioB : Int) : Bool :=
  if rankA != rankB then rankA > rankB else relPrioA >= relPrioB

theorem selectMaxAvrtTask_higher_rank_wins
    (rankA : Nat) (relPrioA : Int) (rankB : Nat) (relPrioB : Int)
    (h : rankA > rankB) :
    selectMaxAvrtTask rankA relPrioA rankB relPrioB = true := by
  unfold selectMaxAvrtTask
  have hne : (rankA != rankB) = true := by
    simp only [bne_iff_ne, ne_eq]
    omega
  rw [hne]
  simp only [↓reduceIte, decide_eq_true_eq]
  omega

def resolveAvrtPriorityAdjust
    (isRealtimeQos : Bool) (baseRelPrio : Int) (basePeriodUs : Nat)
    (isAudioRt : Bool) (avrtPrio : Int) : AvrtPrioAdjFlat :=
  if avrtPrio == 2 then
    { relPrio := 0
      periodUs := if isAudioRt then (if basePeriodUs > 0 then basePeriodUs else 10000) else basePeriodUs }
  else if avrtPrio == 1 then
    let rp := if baseRelPrio < -15 then -15 else if baseRelPrio > 0 then 0 else baseRelPrio
    { relPrio := rp
      periodUs := if isRealtimeQos then (if basePeriodUs > 0 then basePeriodUs else 10000) else basePeriodUs }
  else if avrtPrio == 0 then
    let s := baseRelPrio - 1
    let rp := if s < -15 then -15 else if s > 0 then 0 else s
    { relPrio := rp
      periodUs := if isRealtimeQos && !isAudioRt then 0 else basePeriodUs }
  else if avrtPrio == -1 then
    { relPrio := -4, periodUs := 0 }
  else
    { relPrio := -8, periodUs := 0 }

theorem resolveAvrtPriorityAdjust_relPrio_in_bounds
    (isRealtimeQos : Bool) (baseRelPrio : Int) (basePeriodUs : Nat)
    (isAudioRt : Bool) (avrtPrio : Int) :
    let r := resolveAvrtPriorityAdjust isRealtimeQos baseRelPrio basePeriodUs isAudioRt avrtPrio;
    -15 ≤ r.relPrio ∧ r.relPrio ≤ 0 := by
  unfold resolveAvrtPriorityAdjust
  split
  · dsimp only; omega
  · split
    · dsimp only
      split
      · omega
      · split <;> omega
    · split
      · dsimp only
        split
        · omega
        · split <;> omega
      · split <;> (dsimp only; omega)

theorem resolveAvrtPriorityAdjust_low_clears_period
    (isRealtimeQos : Bool) (baseRelPrio : Int) (basePeriodUs : Nat)
    (isAudioRt : Bool) (avrtPrio : Int)
    (h : avrtPrio = -1 ∨ avrtPrio = -2) :
    (resolveAvrtPriorityAdjust isRealtimeQos baseRelPrio basePeriodUs isAudioRt avrtPrio).periodUs = 0 := by
  rcases h with rfl | rfl <;> rfl

def computeAvrtPeriodTicks (periodHns qpcFreq : Nat) : Nat :=
  let raw := (periodHns / 10000000) * qpcFreq + ((periodHns % 10000000) * qpcFreq) / 10000000
  if raw > 0 then raw else 1

theorem computeAvrtPeriodTicks_pos (periodHns qpcFreq : Nat) :
    computeAvrtPeriodTicks periodHns qpcFreq ≥ 1 := by
  unfold computeAvrtPeriodTicks
  dsimp only
  split <;> omega

def stepAvrtGroupMembers (memberCount : Nat) (isJoin : Bool) : Nat :=
  if isJoin then
    if memberCount < 0xFFFFFFFF then memberCount + 1 else 0xFFFFFFFF
  else if memberCount > 0 then memberCount - 1
  else 0

theorem stepAvrtGroupMembers_join_leave (n : Nat) (h : n < 0xFFFFFFFF) :
    stepAvrtGroupMembers (stepAvrtGroupMembers n true) false = n := by
  unfold stepAvrtGroupMembers
  simp only [h, ↓reduceIte, Bool.false_eq_true]
  have hpos : n + 1 > 0 := by omega
  simp only [hpos, ↓reduceIte]
  omega

def validateAvrtCreateGroupArgs
    (hasCtx hasPeriod : Bool) (periodHns : Int) (hasGuid : Bool) : Bool :=
  hasCtx && hasPeriod && decide (periodHns > 0) && decide (periodHns ≤ 36000000000) && hasGuid

theorem validateAvrtCreateGroupArgs_requires_pos_period
    (hasCtx hasPeriod : Bool) (periodHns : Int) (hasGuid : Bool)
    (h : validateAvrtCreateGroupArgs hasCtx hasPeriod periodHns hasGuid = true) :
    periodHns > 0 ∧ periodHns ≤ 36000000000 := by
  unfold validateAvrtCreateGroupArgs at h
  simp only [Bool.and_eq_true, decide_eq_true_eq] at h
  exact ⟨h.1.1.2, h.1.2⟩

-- ============================================================================
-- Priority 2: PE<->Unix Bridge (winedxca.dll / winedxca.so)
-- ============================================================================

def computeFocusAttenMilli
    (muteEnabled : Bool) (bgVolumeMilli : Nat)
    (hasOwnedWindow isForeground : Bool) : Nat :=
  if !muteEnabled || !hasOwnedWindow || isForeground then
    0
  else
    let clamped := if bgVolumeMilli > 1000 then 1000 else bgVolumeMilli
    1000 - clamped

theorem computeFocusAttenMilli_bounded
    (m : Bool) (b : Nat) (o f : Bool) :
    computeFocusAttenMilli m b o f ≤ 1000 := by
  unfold computeFocusAttenMilli
  split
  · omega
  · dsimp only
    split <;> omega

theorem computeFocusAttenMilli_foreground_zero (m : Bool) (b : Nat) (o : Bool) :
    computeFocusAttenMilli m b o true = 0 := by
  unfold computeFocusAttenMilli
  simp only [Bool.or_true, ↓reduceIte]

def validateBridgeHandshake
    (clientHash serverHash clientVer serverVer : Nat) : Bool :=
  (clientHash == serverHash) && (clientVer == serverVer)

theorem validateBridgeHandshake_exact
    (ch sh cv sv : Nat) :
    validateBridgeHandshake ch sh cv sv = true ↔ ch = sh ∧ cv = sv := by
  unfold validateBridgeHandshake
  simp only [Bool.and_eq_true, beq_iff_eq]

def validateBridgeSessionCreate
    (descAbiVer expectedAbiVer ringAddr cursorAddr : Nat) : Bool :=
  (descAbiVer == expectedAbiVer) && (ringAddr != 0) && (cursorAddr != 0)

theorem validateBridgeSessionCreate_nonnull
    (d e r c : Nat)
    (h : validateBridgeSessionCreate d e r c = true) :
    d = e ∧ r ≠ 0 ∧ c ≠ 0 := by
  unfold validateBridgeSessionCreate at h
  simp only [Bool.and_eq_true, beq_iff_eq, bne_iff_ne, ne_eq] at h
  exact ⟨h.1.1, h.1.2, h.2⟩

def validateBridgePacketPayload (payloadBytes maxPayload : Nat) : Bool :=
  (payloadBytes % 8 == 0) && decide (payloadBytes ≤ maxPayload)

theorem validateBridgePacketPayload_aligned
    (p m : Nat) (h : validateBridgePacketPayload p m = true) :
    p % 8 = 0 ∧ p ≤ m := by
  unfold validateBridgePacketPayload at h
  simp only [Bool.and_eq_true, beq_iff_eq, decide_eq_true_eq] at h
  exact h

def validateBridgeSyncUpload
    (hasSession : Bool) (peDataAddr byteSize maxBytes : Nat) : Bool :=
  hasSession && (peDataAddr != 0) && decide (byteSize > 0) && decide (byteSize ≤ maxBytes)

theorem validateBridgeSyncUpload_bounds
    (hs : Bool) (addr sz maxSz : Nat)
    (h : validateBridgeSyncUpload hs addr sz maxSz = true) :
    hs = true ∧ addr ≠ 0 ∧ sz > 0 ∧ sz ≤ maxSz := by
  unfold validateBridgeSyncUpload at h
  simp only [Bool.and_eq_true, bne_iff_ne, ne_eq, decide_eq_true_eq] at h
  exact ⟨h.1.1.1, h.1.1.2, h.1.2, h.2⟩

def planMachRtPolicy
    (isRtQos : Bool) (relPrio : Int) (periodUs tbNumer tbDenom : Nat) : MachRtPolicyFlat :=
  let rp := if relPrio < -15 then -15 else if relPrio > 0 then 0 else relPrio
  if isRtQos && decide (periodUs > 0) && decide (tbNumer > 0) then
    let clampedUs := if periodUs < 1000 then 1000 else if periodUs > 50000 then 50000 else periodUs
    let rawTicks := (clampedUs * 1000 * tbDenom) / tbNumer
    let pTicks := if rawTicks > 0 then rawTicks else 1
    let cTicks := if pTicks / 4 > 0 then pTicks / 4 else 1
    let kTicks := if pTicks / 2 > 0 then pTicks / 2 else 1
    { useRt := true
      clampedRelPrio := rp
      periodTicks := pTicks
      compTicks := cTicks
      constraintTicks := kTicks }
  else
    { useRt := false
      clampedRelPrio := rp
      periodTicks := 0
      compTicks := 0
      constraintTicks := 0 }

theorem planMachRtPolicy_kernel_invariant
    (isRtQos : Bool) (relPrio : Int) (periodUs tbNumer tbDenom : Nat) :
    let r := planMachRtPolicy isRtQos relPrio periodUs tbNumer tbDenom;
    -15 ≤ r.clampedRelPrio ∧ r.clampedRelPrio ≤ 0 ∧
    (r.useRt = true → 1 ≤ r.compTicks ∧ r.compTicks ≤ r.constraintTicks ∧ r.constraintTicks ≤ r.periodTicks) := by
  unfold planMachRtPolicy
  dsimp only
  have hrp :
      let rp := if relPrio < -15 then -15 else if relPrio > 0 then 0 else relPrio;
      -15 ≤ rp ∧ rp ≤ 0 := by
    dsimp only
    split
    · omega
    · split <;> omega
  split
  · refine ⟨hrp.1, hrp.2, ?_⟩
    intro _
    have hpt : ∀ raw : Nat,
        let p := if raw > 0 then raw else 1
        let c := if p / 4 > 0 then p / 4 else 1
        let k := if p / 2 > 0 then p / 2 else 1
        1 ≤ c ∧ c ≤ k ∧ k ≤ p := by
      intro raw
      dsimp only
      split <;> split <;> (try split) <;> omega
    exact hpt _
  · refine ⟨hrp.1, hrp.2, ?_⟩
    intro h
    cases h

def stepBridgeSessionRef (refCount : Nat) (isOpen isAcquire : Bool) : BridgeSessionRefFlat :=
  if isAcquire then
    if isOpen then
      { nextRef := refCount + 1, shouldCreate := false, shouldDestroy := false }
    else
      { nextRef := 1, shouldCreate := true, shouldDestroy := false }
  else
    let nextRef := if refCount > 0 then refCount - 1 else 0
    { nextRef := nextRef
      shouldCreate := false
      shouldDestroy := isOpen && (nextRef == 0) }

theorem stepBridgeSessionRef_exclusive (refCount : Nat) (isOpen isAcquire : Bool) :
    let r := stepBridgeSessionRef refCount isOpen isAcquire
    ¬(r.shouldCreate = true ∧ r.shouldDestroy = true) := by
  unfold stepBridgeSessionRef
  cases isAcquire <;> cases isOpen <;> simp

def validateBridgeTtsSynthIn
    (textBytes maxText : Nat) (hasTextAddr : Bool)
    (voiceBytes maxVoice : Nat) (hasVoiceAddr : Bool) : Bool :=
  decide (textBytes ≤ maxText) && ((textBytes == 0) || hasTextAddr) &&
  decide (voiceBytes ≤ maxVoice) && ((voiceBytes == 0) || hasVoiceAddr)

theorem validateBridgeTtsSynthIn_bounds
    (tb mt : Nat) (ht : Bool) (vb mv : Nat) (hv : Bool)
    (h : validateBridgeTtsSynthIn tb mt ht vb mv hv = true) :
    tb ≤ mt ∧ vb ≤ mv := by
  unfold validateBridgeTtsSynthIn at h
  simp only [Bool.and_eq_true, decide_eq_true_eq] at h
  exact ⟨h.1.1.1, h.1.2⟩

def classifyBridgeTtsSynthOut
    (needBytes maxOutBytes : Nat) (hasOutAddr : Bool) (outCap : Nat) : Nat :=
  if needBytes > maxOutBytes then 1
  else if needBytes == 0 then 0
  else if !hasOutAddr || outCap < needBytes then 2
  else 0

theorem classifyBridgeTtsSynthOut_ok_safe
    (needBytes maxOutBytes : Nat) (hasOutAddr : Bool) (outCap : Nat)
    (h : classifyBridgeTtsSynthOut needBytes maxOutBytes hasOutAddr outCap = 0) :
    needBytes ≤ maxOutBytes ∧ (needBytes > 0 → hasOutAddr = true ∧ needBytes ≤ outCap) := by
  unfold classifyBridgeTtsSynthOut at h
  split at h
  · omega
  · split at h
    · rename_i h1 h2
      have hz : needBytes = 0 := by simpa using h2
      refine ⟨by omega, fun hp => by omega⟩
    · split at h
      · omega
      · rename_i h1 h2 h3
        have hha : hasOutAddr = true := by
          cases hasOutAddr
          · simp at h3
          · rfl
        have hcap : ¬(outCap < needBytes) := by
          intro hlt
          have : (!hasOutAddr || decide (outCap < needBytes)) = true := by simp [hlt]
          exact h3 this
        exact ⟨by omega, fun _ => ⟨hha, by omega⟩⟩

def validateBridgeMidiPayload
    (hasAddr : Bool) (dataBytes minBytes maxBytes : Nat) : Bool :=
  hasAddr && decide (dataBytes ≥ minBytes) && decide (dataBytes ≤ maxBytes)

theorem validateBridgeMidiPayload_bounds
    (ha : Bool) (db lo hi : Nat)
    (h : validateBridgeMidiPayload ha db lo hi = true) :
    ha = true ∧ lo ≤ db ∧ db ≤ hi := by
  unfold validateBridgeMidiPayload at h
  simp only [Bool.and_eq_true, decide_eq_true_eq] at h
  exact ⟨h.1.1, h.1.2, h.2⟩

-- ============================================================================
-- Priority 3: Binary Codec & Asset Parsers (XWMA, HRIR/SOFA)
-- ============================================================================

def validateXwmaBufferHeader
    (hasMeta hasTable : Bool) (packetCount blockAlign audioBytes : Nat) : Bool :=
  hasMeta && hasTable && decide (packetCount > 0) && decide (blockAlign > 0) &&
  decide (packetCount * blockAlign ≥ audioBytes)

theorem validateXwmaBufferHeader_covers_audio
    (hm ht : Bool) (pc ba ab : Nat)
    (h : validateXwmaBufferHeader hm ht pc ba ab = true) :
    pc > 0 ∧ ba > 0 ∧ pc * ba ≥ ab := by
  unfold validateXwmaBufferHeader at h
  simp only [Bool.and_eq_true, decide_eq_true_eq] at h
  exact ⟨h.1.1.2, h.1.2, h.2⟩

def stepXwmaCumulativeBytes (prevBytes curBytes maxDecodedBytes : Nat) : XwmaCumStepFlat :=
  if curBytes < prevBytes || curBytes > maxDecodedBytes then
    { valid := false, nextPrev := prevBytes }
  else
    { valid := true, nextPrev := curBytes }

theorem stepXwmaCumulativeBytes_monotonic_bounded
    (prev cur maxB : Nat)
    (h : (stepXwmaCumulativeBytes prev cur maxB).valid = true) :
    prev ≤ (stepXwmaCumulativeBytes prev cur maxB).nextPrev ∧
    (stepXwmaCumulativeBytes prev cur maxB).nextPrev ≤ maxB := by
  unfold stepXwmaCumulativeBytes at h ⊢
  split at h
  · cases h
  · rename_i hnot
    have h1 : ¬(cur < prev) := by
      intro hlt
      exact hnot (by simp [hlt])
    have h2 : ¬(cur > maxB) := by
      intro hgt
      exact hnot (by simp [hgt])
    have hbf : (decide (cur < prev) || decide (cur > maxB)) = false := by
      simp [h1, h2]
    simp only [hbf, Bool.false_eq_true, ↓reduceIte]
    omega

def validateHrirTableDims
    (azBins elBins taps maxAz maxEl maxTaps : Nat) : Bool :=
  decide (azBins > 0) && decide (azBins ≤ maxAz) &&
  decide (elBins > 0) && decide (elBins ≤ maxEl) &&
  decide (taps > 0) && decide (taps ≤ maxTaps)

theorem validateHrirTableDims_bounds
    (az el t maz mel mt : Nat)
    (h : validateHrirTableDims az el t maz mel mt = true) :
    0 < az ∧ az ≤ maz ∧ 0 < el ∧ el ≤ mel ∧ 0 < t ∧ t ≤ mt := by
  unfold validateHrirTableDims at h
  simp only [Bool.and_eq_true, decide_eq_true_eq] at h
  exact ⟨h.1.1.1.1.1, h.1.1.1.1.2, h.1.1.1.2, h.1.1.2, h.1.2, h.2⟩

def sanitizeHrirSampleRate (sr fallbackSr : Nat) : Nat :=
  if sr ≥ 8000 && sr ≤ 192000 then sr else fallbackSr

theorem sanitizeHrirSampleRate_in_range
    (sr fb : Nat) (hfb : 8000 ≤ fb ∧ fb ≤ 192000) :
    8000 ≤ sanitizeHrirSampleRate sr fb ∧ sanitizeHrirSampleRate sr fb ≤ 192000 := by
  unfold sanitizeHrirSampleRate
  split
  · rename_i h
    simp only [Bool.and_eq_true, decide_eq_true_eq] at h
    omega
  · exact hfb

def clampHrirDelayTap (delayRounded : Int) (taps : Nat) : Nat :=
  if taps == 0 then 0
  else
    let maxD : Int := Int.ofNat (taps - 1)
    if delayRounded ≤ 0 then 0
    else if delayRounded ≥ maxD then taps - 1
    else delayRounded.toNat

theorem clampHrirDelayTap_lt_taps (delayRounded : Int) (taps : Nat) (ht : taps > 0) :
    clampHrirDelayTap delayRounded taps < taps := by
  unfold clampHrirDelayTap
  have hne : (taps == 0) = false := by
    simp only [beq_eq_false_iff_ne, ne_eq]
    omega
  rw [hne]
  simp only [Bool.false_eq_true, ↓reduceIte]
  split
  · omega
  · split
    · omega
    · rename_i h1 h2
      simp only [Int.ofNat_eq_natCast] at h2
      omega

end DxcaCore.SystemGuards
