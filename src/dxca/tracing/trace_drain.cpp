#include "dxca/tracing.hpp"

#include <cstdio>

namespace dxca::tracing {

namespace {

const char* categoryName(uint16_t cat) {
  switch (static_cast<TraceCategory>(cat)) {
    case TraceCategory::AuhalCallback:
      return "auhal";
    case TraceCategory::ControlRing:
      return "ring";
    case TraceCategory::EpochReclaim:
      return "epoch";
    case TraceCategory::DspMix:
      return "dsp";
    default:
      return "dxca";
  }
}

}  // namespace

std::string drainToChromeTraceJson(RtTraceRing& ring) {
  std::string out = "{\"traceEvents\":[";
  DxcaTraceEvent ev{};
  bool first = true;
  char buf[256];
  while (ring.tryPop(ev)) {
    if (!first) {
      out += ',';
    }
    first = false;
    const double tsUs = static_cast<double>(ev.timestampNs) / 1000.0;
    const int n = std::snprintf(
        buf, sizeof(buf),
        "{\"name\":\"ev_%u\",\"cat\":\"%s\",\"ph\":\"%c\",\"ts\":%.3f,\"pid\":1,\"tid\":%u,"
        "\"args\":{\"arg0\":%llu,\"arg1\":%u}}",
        ev.eventId, categoryName(ev.category), static_cast<char>(ev.phase), tsUs, ev.threadId,
        static_cast<unsigned long long>(ev.arg0), ev.arg1);
    if (n > 0) {
      out.append(buf, static_cast<std::size_t>(n));
    }
  }
  out += "]}";
  return out;
}

}  // namespace dxca::tracing
