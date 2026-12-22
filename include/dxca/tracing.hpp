// @formal-binding: F-TRACE-1.1 | lean: DxcaCore.RtRings
#pragma once

#include "dxca/rt_annotations.hpp"

#include <atomic>
#include <cstdint>
#include <string>

namespace dxca::tracing {

enum class TraceCategory : uint16_t {
  AuhalCallback = 1u,
  ControlRing = 2u,
  EpochReclaim = 3u,
  DspMix = 4u,
  ClockSync = 5u,
};

enum class TracePhase : uint8_t {
  Begin = 'B',
  End = 'E',
  Instant = 'i',
  Counter = 'C',
};

struct alignas(32) DxcaTraceEvent {
  uint64_t timestampNs;
  uint64_t arg0;
  uint32_t eventId;
  uint32_t threadId;
  uint16_t category;
  uint8_t phase;
  uint8_t reserved;
  uint32_t arg1;
};

static_assert(sizeof(DxcaTraceEvent) == 32u);

// Hard-RT bounded SPSC trace ring (zero heap alloc, zero mutex, zero ObjC).
class RtTraceRing {
public:
  static constexpr uint32_t kCapacity = 256u;

  bool tryPush(const DxcaTraceEvent& ev) noexcept DXCA_RT_NONBLOCKING;
  bool tryPop(DxcaTraceEvent& outEv) noexcept DXCA_RT_NONBLOCKING;
  uint64_t droppedCount() const noexcept DXCA_RT_NONBLOCKING;
  uint32_t approxSize() const noexcept DXCA_RT_NONBLOCKING;

private:
  DxcaTraceEvent slots_[kCapacity]{};
  alignas(64) std::atomic<uint64_t> writeIdx_{0u};
  alignas(64) std::atomic<uint64_t> readIdx_{0u};
  std::atomic<uint64_t> dropped_{0u};
};

struct ClockBracket {
  uint64_t peQpcBefore = 0u;
  uint64_t peQpcAfter = 0u;
  uint64_t peQpcFreqHz = 0u;
  uint64_t hostMachNs = 0u;
};

bool isValidClockBracket(const ClockBracket& bracket) noexcept;
uint64_t bracketUncertaintyNs(const ClockBracket& bracket) noexcept;
uint64_t peQpcToHostNs(uint64_t peQpc, const ClockBracket& bracket) noexcept;
std::string formatClockBracketJson(const ClockBracket& bracket);

// Non-RT drain helper converting queued events into Chrome/Perfetto JSON trace events.
std::string drainToChromeTraceJson(RtTraceRing& ring, const ClockBracket* bracket = nullptr);

}  // namespace dxca::tracing
