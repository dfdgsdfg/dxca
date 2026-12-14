#include "dxca/dsp/rt_kernel_stub.hpp"
#include "dxca/rt_guard.hpp"

#include <array>
#include <atomic>
#include <cstdint>
#include <cstdio>

namespace {

std::atomic<uint32_t> observedViolations{0u};
std::atomic<void*> escapeSink{nullptr};
std::atomic<std::size_t> dynamicAllocBytes{64u};

void onRtViolation(std::size_t) {
  observedViolations.fetch_add(1u, std::memory_order_relaxed);
}

bool check(bool cond, const char* msg) {
  if (!cond) {
    std::fprintf(stderr, "rt_guard_spec failure: %s\n", msg);
    return false;
  }
  return true;
}

}  // namespace

int main() {
  dxca::rt::setViolationHandler(&onRtViolation);
  observedViolations.store(0u, std::memory_order_relaxed);

  std::array<float, 64> in{};
  std::array<float, 64> out{};
  in.fill(0.5f);

  {
    dxca::rt::ScopedRtScope rt;
    if (!check(dxca::rt::isInRtScope(), "expected RT scope active")) {
      return 1;
    }
    dxca::dsp::mixGainBlock(in, out, 0.5f);
  }

  if (!check(!dxca::rt::isInRtScope(), "expected RT scope exited")) {
    return 1;
  }
  if (!check(observedViolations.load(std::memory_order_acquire) == 0u,
             "clean RT DSP kernel triggered allocation guard")) {
    return 1;
  }

  // Verify that an intentional heap allocation inside RT scope is trapped.
  {
    dxca::rt::ScopedRtScope rt;
    auto* buf = new uint8_t[dynamicAllocBytes.load(std::memory_order_relaxed)];
    escapeSink.store(buf, std::memory_order_release);
    delete[] static_cast<uint8_t*>(escapeSink.exchange(nullptr, std::memory_order_acq_rel));
  }

  if (!check(observedViolations.load(std::memory_order_acquire) == 1u,
             "expected allocation inside RT scope to trigger guard once")) {
    return 1;
  }

  dxca::rt::setViolationHandler(nullptr);
  return 0;
}
