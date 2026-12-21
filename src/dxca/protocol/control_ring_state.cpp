#include "dxca/protocol/control_ring_state.hpp"
#include "dxca/generated/frontend_math.generated.hpp"

namespace dxca::protocol {

namespace {

constexpr bool strEqRt(const char* a, const char* b) noexcept {
  while (*a != '\0' && *b != '\0') {
    if (*a != *b) {
      return false;
    }
    ++a;
    ++b;
  }
  return *a == *b;
}

constexpr ConsPc parseConsPcRt(const char* name) noexcept {
  if (strEqRt(name, "Running")) {
    return ConsPc::Running;
  }
  if (strEqRt(name, "SetSleep")) {
    return ConsPc::SetSleep;
  }
  if (strEqRt(name, "Recheck")) {
    return ConsPc::Recheck;
  }
  if (strEqRt(name, "Asleep")) {
    return ConsPc::Asleep;
  }
  return ConsPc::Recheck;
}

ConsPc lookupConsNextPc(const char* fromPc, const char* evt, bool allowUnsafe) noexcept {
#define DXCA_DOORBELL_TRANSITION(FROM_PC, EVENT, SAFE_NEXT, UNSAFE_NEXT) \
  if (strEqRt(FROM_PC, fromPc) && strEqRt(EVENT, evt)) {                 \
    return parseConsPcRt(allowUnsafe ? (UNSAFE_NEXT) : (SAFE_NEXT));     \
  }
#include "dxca/generated/control_ring_transition_table.generated.inc"
#undef DXCA_DOORBELL_TRANSITION
  return parseConsPcRt(fromPc);
}

constexpr SlabState parseSlabStateRt(const char* name) noexcept {
  if (strEqRt(name, "InUse")) {
    return SlabState::InUse;
  }
  if (strEqRt(name, "Retired")) {
    return SlabState::Retired;
  }
  return SlabState::Freed;
}

SlabState lookupSlabNextState(const char* fromState, const char* evt) noexcept {
#define DXCA_EPOCH_SLAB_TRANSITION(FROM_STATE, EVENT, NEXT_STATE) \
  if (strEqRt(FROM_STATE, fromState) && strEqRt(EVENT, evt)) {    \
    return parseSlabStateRt(NEXT_STATE);                          \
  }
#define DXCA_EPOCH_RECLAIM_GUARD(SAFE_STRICT, UNSAFE_LEAD)
#include "dxca/generated/epoch_lifetime_transition_table.generated.inc"
#undef DXCA_EPOCH_RECLAIM_GUARD
#undef DXCA_EPOCH_SLAB_TRANSITION
  return parseSlabStateRt(fromState);
}

bool canReclaimSlabFromTable(uint32_t retiredAt,
                             uint32_t completed,
                             bool allowUnsafe) noexcept {
  bool safeStrict = true;
  uint32_t unsafeLead = 1u;
#define DXCA_EPOCH_SLAB_TRANSITION(FROM_STATE, EVENT, NEXT_STATE)
#define DXCA_EPOCH_RECLAIM_GUARD(SAFE_STRICT, UNSAFE_LEAD) \
  safeStrict = (SAFE_STRICT);                              \
  unsafeLead = (UNSAFE_LEAD);
#include "dxca/generated/epoch_lifetime_transition_table.generated.inc"
#undef DXCA_EPOCH_RECLAIM_GUARD
#undef DXCA_EPOCH_SLAB_TRANSITION
  if (allowUnsafe) {
    return retiredAt <= completed + unsafeLead;
  }
  return safeStrict ? (retiredAt < completed) : (retiredAt <= completed);
}

}  // namespace

bool ControlRingModel::prodWrite() noexcept {
  if (prodPc != ProdPc::Ready || (writePos - readPos) >= capacity) {
    return false;
  }
  ++writePos;
  ++packetsSent;
  prodPc = ProdPc::CheckDoorbell;
  return true;
}

bool ControlRingModel::prodCheckDoorbell() noexcept {
  if (prodPc != ProdPc::CheckDoorbell) {
    return false;
  }
  if (doorbell == DoorbellState::Sleeping) {
    doorbell = DoorbellState::Awake;
    ++doorbellWakes;
  }
  prodPc = ProdPc::Ready;
  return true;
}

bool ControlRingModel::consConsume() noexcept {
  if (consPc != ConsPc::Running || writePos <= readPos) {
    return false;
  }
  ++readPos;
  return true;
}

bool ControlRingModel::consTrySleep() noexcept {
  if (consPc != ConsPc::Running || writePos != readPos) {
    return false;
  }
  consPc = lookupConsNextPc("Running", "TrySleep", allowUnsafeSleep);
  return true;
}

bool ControlRingModel::consSetSleep() noexcept {
  if (consPc != ConsPc::SetSleep) {
    return false;
  }
  doorbell = DoorbellState::Sleeping;
  consPc = lookupConsNextPc("SetSleep", "CommitSleep", allowUnsafeSleep);
  return true;
}

bool ControlRingModel::consRecheck() noexcept {
  if (consPc != ConsPc::Recheck) {
    return false;
  }
  if (writePos > readPos) {
    doorbell = DoorbellState::Awake;
    consPc = lookupConsNextPc("Recheck", "QueueNonEmpty", allowUnsafeSleep);
  } else {
    consPc = lookupConsNextPc("Recheck", "QueueEmpty", allowUnsafeSleep);
  }
  return true;
}

bool ControlRingModel::consWake() noexcept {
  if (consPc != ConsPc::Asleep || doorbell != DoorbellState::Awake) {
    return false;
  }
  consPc = lookupConsNextPc("Asleep", "ProdWake", allowUnsafeSleep);
  doorbell = DoorbellState::Idle;
  return true;
}

bool ControlRingModel::headTailBounded() const noexcept {
  return readPos <= writePos && (writePos - readPos) <= capacity;
}

bool ControlRingModel::noLostWakeup() const noexcept {
  return !(consPc == ConsPc::Asleep && prodPc == ProdPc::Ready && writePos > readPos &&
           doorbell == DoorbellState::Sleeping);
}

bool EpochLifetimeModel::startRender() noexcept {
  if (ioState != IoState::Idle || completedEpoch >= maxEpoch) {
    return false;
  }
  ioState = IoState::Rendering;
  ioEpoch = (publishedEpoch > completedEpoch) ? publishedEpoch : (completedEpoch + 1u);
  return true;
}

bool EpochLifetimeModel::finishRender() noexcept {
  if (ioState != IoState::Rendering) {
    return false;
  }
  completedEpoch = ioEpoch;
  if (publishedEpoch < ioEpoch) {
    publishedEpoch = ioEpoch;
  }
  ioState = IoState::Idle;
  return true;
}

bool EpochLifetimeModel::retireSlab() noexcept {
  if (slabState != SlabState::InUse || publishedEpoch >= maxEpoch) {
    return false;
  }
  retiredAtEpoch = publishedEpoch;
  ++publishedEpoch;
  slabState = lookupSlabNextState("InUse", "Retire");
  return true;
}

bool EpochLifetimeModel::reclaimSlab() noexcept {
  if (slabState != SlabState::Retired || blockReclaim) {
    return false;
  }
  if (!canReclaimSlabFromTable(retiredAtEpoch, completedEpoch, allowUnsafeEarlyReclaim)) {
    return false;
  }
  slabState = lookupSlabNextState("Retired", "Reclaim");
  return true;
}

bool EpochLifetimeModel::noUseAfterFree() const noexcept {
  return !(slabState == SlabState::Freed && ioState == IoState::Rendering &&
           ioEpoch <= retiredAtEpoch);
}

bool CircularCursorModel::inRangeCircular(uint32_t pos, uint32_t start,
                                          uint32_t len) const noexcept {
  return dxca::generated::frontend_math::inRangeCircular(bufferBytes, pos, start, len);
}

bool CircularCursorModel::advancePlay() noexcept {
  if (bufferBytes == 0u) {
    return false;
  }
  const uint32_t nextPlay = (playPos + 1u) % bufferBytes;
  if (!allowUnsafeOverlap && isLocked && inRangeCircular(nextPlay, lockedStart, lockedLen)) {
    return false;
  }
  if (nextPlay < playPos) {
    ++cursorWraps;
  }
  playPos = nextPlay;
  return true;
}

bool CircularCursorModel::beginLockWrite(uint32_t len, bool forceOverlapOnPlay) noexcept {
  if (isLocked || len == 0u || bufferBytes <= leadBytes) {
    return false;
  }
  const uint32_t maxSafeLen = bufferBytes - leadBytes;
  if (len > maxSafeLen) {
    return false;
  }
  uint32_t start = (playPos + leadBytes) % bufferBytes;
  if (forceOverlapOnPlay) {
    if (!allowUnsafeOverlap) {
      ++rejectedOverlapLocks;
      return false;
    }
    start = playPos;
  }
  lockedStart = start;
  lockedLen = len;
  isLocked = true;
  return true;
}

bool CircularCursorModel::endLockWrite() noexcept {
  if (!isLocked) {
    return false;
  }
  isLocked = false;
  lockedLen = 0u;
  ++safeLockCommits;
  return true;
}

bool CircularCursorModel::noReadWhileWriteOverlap() const noexcept {
  return !(isLocked && inRangeCircular(playPos, lockedStart, lockedLen));
}

}  // namespace dxca::protocol
