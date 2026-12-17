#include "dxca/rt_guard.hpp"
#include "dxca/tracing.hpp"

#include <atomic>
#include <cstdio>

namespace {

std::atomic<uint32_t> rtAllocs{0u};

void onViolation(std::size_t) { rtAllocs.fetch_add(1u, std::memory_order_relaxed); }

}  // namespace

int main() {
  dxca::rt::setViolationHandler(&onViolation);
  rtAllocs.store(0u, std::memory_order_relaxed);

  dxca::tracing::RtTraceRing ring;
  {
    dxca::rt::ScopedRtScope rt;
    for (uint32_t i = 0u; i < dxca::tracing::RtTraceRing::kCapacity + 8u; ++i) {
      dxca::tracing::DxcaTraceEvent ev{};
      ev.timestampNs = static_cast<uint64_t>(i) * 1000u;
      ev.arg0 = i;
      ev.eventId = i;
      ev.threadId = 7u;
      ev.category = static_cast<uint16_t>(dxca::tracing::TraceCategory::AuhalCallback);
      ev.phase = static_cast<uint8_t>(dxca::tracing::TracePhase::Instant);
      ev.arg1 = 1u;
      ring.tryPush(ev);
    }
  }

  if (rtAllocs.load(std::memory_order_acquire) != 0u) {
    std::fprintf(stderr, "trace_sink_spec: RT trace push triggered heap allocation\n");
    return 1;
  }
  if (ring.approxSize() != dxca::tracing::RtTraceRing::kCapacity) {
    std::fprintf(stderr, "trace_sink_spec: unexpected ring size %u\n", ring.approxSize());
    return 1;
  }
  if (ring.droppedCount() != 8u) {
    std::fprintf(stderr, "trace_sink_spec: expected 8 dropped overflow events, got %llu\n",
                 static_cast<unsigned long long>(ring.droppedCount()));
    return 1;
  }

  const std::string json = dxca::tracing::drainToChromeTraceJson(ring);
  if (json.find("\"traceEvents\":[") == std::string::npos ||
      json.find("\"cat\":\"auhal\"") == std::string::npos || ring.approxSize() != 0u) {
    std::fprintf(stderr, "trace_sink_spec: invalid Chrome/Perfetto JSON drain output\n");
    return 1;
  }

  dxca::rt::setViolationHandler(nullptr);
  return 0;
}
