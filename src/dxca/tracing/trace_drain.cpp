#include "dxca/tracing.hpp"

#include <algorithm>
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
    case TraceCategory::ClockSync:
      return "clock";
    default:
      return "dxca";
  }
}

}  // namespace

bool isValidClockBracket(const ClockBracket& bracket) noexcept {
  return bracket.peQpcFreqHz > 0u && bracket.peQpcAfter >= bracket.peQpcBefore;
}

uint64_t bracketUncertaintyNs(const ClockBracket& bracket) noexcept {
  if (!isValidClockBracket(bracket)) {
    return 0u;
  }
  const __uint128_t spanTicks = static_cast<__uint128_t>(bracket.peQpcAfter - bracket.peQpcBefore);
  const __uint128_t ns = (spanTicks * 1000000000ull) / bracket.peQpcFreqHz;
  return (ns > UINT64_MAX) ? UINT64_MAX : static_cast<uint64_t>(ns);
}

uint64_t peQpcToHostNs(uint64_t peQpc, const ClockBracket& bracket) noexcept {
  if (!isValidClockBracket(bracket)) {
    return 0u;
  }
  const __int128 twoQpc = static_cast<__int128>(bracket.peQpcBefore) + bracket.peQpcAfter;
  const __int128 diffTwice = static_cast<__int128>(peQpc) * 2 - twoQpc;
  const __int128 denom = static_cast<__int128>(bracket.peQpcFreqHz) * 2;
  const __int128 deltaNs = (diffTwice * 1000000000ll) / denom;
  const __int128 mapped = static_cast<__int128>(bracket.hostMachNs) + deltaNs;
  if (mapped <= 0) {
    return 0u;
  }
  if (mapped >= static_cast<__int128>(UINT64_MAX)) {
    return UINT64_MAX;
  }
  return static_cast<uint64_t>(mapped);
}

std::string formatClockBracketJson(const ClockBracket& bracket) {
  if (!isValidClockBracket(bracket)) {
    return {};
  }
  char buf[512];
  const double tsUs = static_cast<double>(bracket.hostMachNs) / 1000.0;
  const unsigned long long uncertaintyNs = bracketUncertaintyNs(bracket);
  const int n = std::snprintf(
      buf, sizeof(buf),
      "{\"name\":\"dxca_clock_bracket\",\"cat\":\"clock\",\"ph\":\"i\",\"ts\":%.3f,\"pid\":1,"
      "\"tid\":0,\"args\":{\"pe_qpc_before\":%llu,\"pe_qpc_after\":%llu,\"pe_qpc_freq_hz\":%llu,"
      "\"host_mach_ns\":%llu,\"uncertainty_ns\":%llu}}",
      tsUs, static_cast<unsigned long long>(bracket.peQpcBefore),
      static_cast<unsigned long long>(bracket.peQpcAfter),
      static_cast<unsigned long long>(bracket.peQpcFreqHz),
      static_cast<unsigned long long>(bracket.hostMachNs), uncertaintyNs);
  if (n <= 0) {
    return {};
  }
  const std::size_t len = std::min<std::size_t>(static_cast<std::size_t>(n), sizeof(buf) - 1u);
  return std::string(buf, len);
}

std::string drainToChromeTraceJson(RtTraceRing& ring, const ClockBracket* bracket) {
  std::string out = "{\"traceEvents\":[";
  bool first = true;
  if (bracket != nullptr) {
    const std::string bracketJson = formatClockBracketJson(*bracket);
    if (!bracketJson.empty()) {
      out += bracketJson;
      first = false;
    }
  }
  DxcaTraceEvent ev{};
  char buf[512];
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
      const std::size_t len = std::min<std::size_t>(static_cast<std::size_t>(n), sizeof(buf) - 1u);
      out.append(buf, len);
    }
  }
  out += "]}";
  return out;
}

}  // namespace dxca::tracing
