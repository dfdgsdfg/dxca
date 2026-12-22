// SPDX-License-Identifier: LGPL-2.1-or-later
// @formal-binding: F-TRACE-1.1 | lean: DxcaCore.RtRings
#include "dxca/tracing.hpp"

#include "generated/wire_validate.generated.hpp"

namespace dxca::tracing {

bool RtTraceRing::tryPush(const DxcaTraceEvent& ev) noexcept DXCA_RT_NONBLOCKING {
  const uint64_t w = writeIdx_.load(std::memory_order_relaxed);
  const uint64_t r = readIdx_.load(std::memory_order_acquire);
  const auto step = dxca::generated::wire::spscTryPush(kCapacity, w, r);
  if (!step.ok) {
    dropped_.fetch_add(1u, std::memory_order_relaxed);
    return false;
  }
  slots_[step.slotIdx] = ev;
  writeIdx_.store(step.nextIdx, std::memory_order_release);
  return true;
}

bool RtTraceRing::tryPop(DxcaTraceEvent& outEv) noexcept DXCA_RT_NONBLOCKING {
  const uint64_t r = readIdx_.load(std::memory_order_relaxed);
  const uint64_t w = writeIdx_.load(std::memory_order_acquire);
  const auto step = dxca::generated::wire::spscTryPop(kCapacity, w, r);
  if (!step.ok) {
    return false;
  }
  outEv = slots_[step.slotIdx];
  readIdx_.store(step.nextIdx, std::memory_order_release);
  return true;
}

uint64_t RtTraceRing::droppedCount() const noexcept DXCA_RT_NONBLOCKING {
  return dropped_.load(std::memory_order_relaxed);
}

uint32_t RtTraceRing::approxSize() const noexcept DXCA_RT_NONBLOCKING {
  const uint64_t w = writeIdx_.load(std::memory_order_acquire);
  const uint64_t r = readIdx_.load(std::memory_order_acquire);
  return (w >= r) ? static_cast<uint32_t>(w - r) : 0u;
}

}  // namespace dxca::tracing
