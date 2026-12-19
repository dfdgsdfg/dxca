// @formal-binding: F-BRG-1.1, F-BACK-1.1, F-BACK-1.3, F-DS-1.1 | lean: DxcaCore.ControlRing, DxcaCore.EpochLifetime, DxcaCore.CircularCursor | tla: SharedControlRing.tla, AudioEpochLifetime.tla, SharedCaptureRing.tla, AudioCircularCursor.tla
#pragma once

#include <cstdint>

namespace dxca::protocol {

enum class DoorbellState : uint8_t {
  Idle = 0u,
  Awake = 1u,
  Sleeping = 2u,
};

enum class ProdPc : uint8_t {
  Ready = 0u,
  CheckDoorbell = 1u,
};

enum class ConsPc : uint8_t {
  Running = 0u,
  SetSleep = 1u,
  Recheck = 2u,
  Asleep = 3u,
};

enum class IoState : uint8_t {
  Idle = 0u,
  Rendering = 1u,
};

enum class SlabState : uint8_t {
  InUse = 0u,
  Retired = 1u,
  Freed = 2u,
};

struct ControlRingModel {
  uint32_t capacity = 2u;
  uint32_t writePos = 0u;
  uint32_t readPos = 0u;
  DoorbellState doorbell = DoorbellState::Idle;
  ProdPc prodPc = ProdPc::Ready;
  ConsPc consPc = ConsPc::Running;
  bool allowUnsafeSleep = false;
  uint32_t doorbellWakes = 0u;
  uint32_t packetsSent = 0u;

  bool prodWrite() noexcept;
  bool prodCheckDoorbell() noexcept;
  bool consConsume() noexcept;
  bool consTrySleep() noexcept;
  bool consSetSleep() noexcept;
  bool consRecheck() noexcept;
  bool consWake() noexcept;

  bool headTailBounded() const noexcept;
  bool noLostWakeup() const noexcept;
};

struct EpochLifetimeModel {
  uint32_t maxEpoch = 4u;
  uint32_t publishedEpoch = 1u;
  uint32_t completedEpoch = 0u;
  IoState ioState = IoState::Idle;
  uint32_t ioEpoch = 0u;
  SlabState slabState = SlabState::InUse;
  uint32_t retiredAtEpoch = 0u;
  bool allowUnsafeEarlyReclaim = false;
  bool blockReclaim = false;

  bool startRender() noexcept;
  bool finishRender() noexcept;
  bool retireSlab() noexcept;
  bool reclaimSlab() noexcept;

  bool noUseAfterFree() const noexcept;
};

struct CircularCursorModel {
  uint32_t bufferBytes = 4u;
  uint32_t leadBytes = 1u;
  uint32_t playPos = 0u;
  uint32_t lockedStart = 0u;
  uint32_t lockedLen = 0u;
  bool isLocked = false;
  bool allowUnsafeOverlap = false;
  uint32_t cursorWraps = 0u;
  uint32_t safeLockCommits = 0u;
  uint32_t rejectedOverlapLocks = 0u;

  bool advancePlay() noexcept;
  bool beginLockWrite(uint32_t len, bool forceOverlapOnPlay = false) noexcept;
  bool endLockWrite() noexcept;

  bool inRangeCircular(uint32_t pos, uint32_t start, uint32_t len) const noexcept;
  bool noReadWhileWriteOverlap() const noexcept;
};

}  // namespace dxca::protocol
