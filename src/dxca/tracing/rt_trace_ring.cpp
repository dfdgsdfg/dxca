#include "dxca/tracing.hpp"

namespace dxca::tracing {

bool RtTraceRing::tryPush(const DxcaTraceEvent& ev) noexcept {
  const uint64_t w = writeIdx_.load(std::memory_order_relaxed);
  const uint64_t r = readIdx_.load(std::memory_order_acquire);
  if ((w - r) >= kCapacity) {
    dropped_.fetch_add(1u, std::memory_order_relaxed);
    return false;
  }
  slots_[w & (kCapacity - 1u)] = ev;
  writeIdx_.store(w + 1u, std::memory_order_release);
  return true;
}

bool RtTraceRing::tryPop(DxcaTraceEvent& outEv) noexcept {
  const uint64_t r = readIdx_.load(std::memory_order_relaxed);
  const uint64_t w = writeIdx_.load(std::memory_order_acquire);
  if (r >= w) {
    return false;
  }
  outEv = slots_[r & (kCapacity - 1u)];
  readIdx_.store(r + 1u, std::memory_order_release);
  return true;
}

uint64_t RtTraceRing::droppedCount() const noexcept {
  return dropped_.load(std::memory_order_relaxed);
}

uint32_t RtTraceRing::approxSize() const noexcept {
  const uint64_t w = writeIdx_.load(std::memory_order_acquire);
  const uint64_t r = readIdx_.load(std::memory_order_acquire);
  return (w >= r) ? static_cast<uint32_t>(w - r) : 0u;
}

}  // namespace dxca::tracing
