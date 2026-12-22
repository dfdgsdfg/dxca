#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <initializer_list>
#include <limits>
#include <string>
#include <unordered_map>
#include <vector>

namespace dxca::test {

class SplitMix64 {
public:
  explicit SplitMix64(uint64_t seed) noexcept : state_(seed) {}

  uint64_t nextU64() noexcept {
    uint64_t z = (state_ += 0x9E3779B97F4A7C15ull);
    z = (z ^ (z >> 30u)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27u)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31u);
  }

  uint32_t range(uint32_t lo, uint32_t hiExclusive) noexcept {
    if (hiExclusive <= lo) {
      return lo;
    }
    return lo + static_cast<uint32_t>(nextU64() % (hiExclusive - lo));
  }

  bool coin(uint32_t num, uint32_t den) noexcept { return (den > 0u) && ((nextU64() % den) < num); }

  float genAdversarialFloat(float lo, float hi) noexcept {
    switch (range(0u, 12u)) {
      case 0u:
        return std::numeric_limits<float>::quiet_NaN();
      case 1u:
        return std::numeric_limits<float>::infinity();
      case 2u:
        return -std::numeric_limits<float>::infinity();
      case 3u:
        return -0.0f;
      case 4u:
        return 1.0e-40f;  // subnormal
      case 5u:
        return -1.0e20f;
      case 6u:
        return 1.0e20f;
      case 7u:
        return lo;
      case 8u:
        return hi;
      default: {
        const float t = static_cast<float>(nextU64() & 0xFFFFu) / 65535.0f;
        return lo + t * (hi - lo);
      }
    }
  }

  uint32_t genAdversarialU32(uint32_t hintMax = 65536u) noexcept {
    static constexpr std::array<uint32_t, 12u> kEdges = {
        0u, 1u, 2u, 7u, 8u, 15u, 16u, 64u, 255u, 256u, 0x7FFFFFFFu, 0xFFFFFFFFu};
    const uint32_t mode = range(0u, 20u);
    if (mode < kEdges.size()) {
      return kEdges[mode];
    }
    if (mode == 12u) {
      return hintMax;
    }
    if (mode == 13u && hintMax > 0u) {
      return hintMax - 1u;
    }
    if (mode == 14u && hintMax < 0xFFFFFFFFu) {
      return hintMax + 1u;
    }
    return (hintMax > 0u) ? range(0u, hintMax) : static_cast<uint32_t>(nextU64());
  }

  uint64_t genAdversarialU64(uint64_t hintMax = 1000000ull) noexcept {
    static constexpr std::array<uint64_t, 9u> kEdges = {0ull,
                                                        1ull,
                                                        7ull,
                                                        8ull,
                                                        0xFFFFFFFFull,
                                                        0x100000000ull,
                                                        0x7FFFFFFFFFFFFFFFull,
                                                        0xFFFFFFFFFFFFFFFEull,
                                                        0xFFFFFFFFFFFFFFFFull};
    const uint32_t mode = range(0u, 16u);
    if (mode < kEdges.size()) {
      return kEdges[mode];
    }
    if (mode == 9u) {
      return hintMax;
    }
    if (mode == 10u && hintMax > 0ull) {
      return hintMax - 1ull;
    }
    return (hintMax > 0ull) ? (nextU64() % hintMax) : nextU64();
  }

  int32_t genAdversarialI32(int32_t lo, int32_t hi) noexcept {
    switch (range(0u, 10u)) {
      case 0u:
        return std::numeric_limits<int32_t>::min();
      case 1u:
        return std::numeric_limits<int32_t>::max();
      case 2u:
        return -1;
      case 3u:
        return 0;
      case 4u:
        return 1;
      case 5u:
        return lo;
      case 6u:
        return hi;
      default: {
        if (hi <= lo) return lo;
        const uint64_t span =
            static_cast<uint64_t>(static_cast<int64_t>(hi) - static_cast<int64_t>(lo)) + 1ull;
        return static_cast<int32_t>(static_cast<int64_t>(lo) +
                                    static_cast<int64_t>(nextU64() % span));
      }
    }
  }

  int64_t genAdversarialI64(int64_t lo, int64_t hi) noexcept {
    switch (range(0u, 10u)) {
      case 0u:
        return std::numeric_limits<int64_t>::min();
      case 1u:
        return std::numeric_limits<int64_t>::max();
      case 2u:
        return -1;
      case 3u:
        return 0;
      case 4u:
        return 1;
      case 5u:
        return lo;
      case 6u:
        return hi;
      default: {
        if (hi <= lo) return lo;
        const uint64_t span = static_cast<uint64_t>(hi - lo);
        return lo + static_cast<int64_t>(span > 0ull ? (nextU64() % span) : 0ull);
      }
    }
  }

  std::vector<uint8_t> genBytes(size_t minLen, size_t maxLen) {
    const size_t len = (maxLen > minLen)
                           ? (minLen + range(0u, static_cast<uint32_t>(maxLen - minLen + 1u)))
                           : minLen;
    std::vector<uint8_t> out(len);
    for (uint8_t& b : out) {
      b = static_cast<uint8_t>(nextU64() & 0xFFu);
    }
    return out;
  }

private:
  uint64_t state_;
};

// Deterministic 2-phase counterexample trace minimizer (prefix bisect + 1-minimal ddmin).
template <typename ActionT, typename PredFn>
inline std::vector<ActionT> shrinkTrace(const std::vector<ActionT>& failingTrace,
                                        PredFn&& reproducesFailure, size_t maxAttempts = 512u) {
  std::vector<ActionT> best = failingTrace;
  if (best.size() <= 1u || !reproducesFailure(best)) {
    return best;
  }
  size_t attempts = 0u;
  // Phase 1: binary search shortest failing prefix.
  size_t lo = 1u;
  size_t hi = best.size();
  while (lo < hi && attempts < maxAttempts) {
    const size_t mid = lo + (hi - lo) / 2u;
    std::vector<ActionT> cand(best.begin(), best.begin() + static_cast<std::ptrdiff_t>(mid));
    ++attempts;
    if (reproducesFailure(cand)) {
      best = std::move(cand);
      hi = mid;
    } else {
      lo = mid + 1u;
    }
  }
  // Phase 2: greedy chunk & single-element deletion down to 1-minimal trace.
  for (size_t chunk = std::max<size_t>(1u, best.size() / 2u); chunk >= 1u && attempts < maxAttempts;
       chunk /= 2u) {
    size_t i = 0u;
    while (i < best.size() && best.size() > 1u && attempts < maxAttempts) {
      const size_t end = std::min(best.size(), i + chunk);
      std::vector<ActionT> cand;
      cand.reserve(best.size() - (end - i));
      cand.insert(cand.end(), best.begin(), best.begin() + static_cast<std::ptrdiff_t>(i));
      cand.insert(cand.end(), best.begin() + static_cast<std::ptrdiff_t>(end), best.end());
      ++attempts;
      if (!cand.empty() && reproducesFailure(cand)) {
        best = std::move(cand);
      } else {
        i += chunk;
      }
    }
    if (chunk == 1u) {
      break;
    }
  }
  return best;
}

class ScenarioHits {
public:
  void hit(const char* scenario) { ++counts_[scenario]; }

  uint64_t count(const char* scenario) const {
    const auto it = counts_.find(scenario);
    return (it == counts_.end()) ? 0u : it->second;
  }

  std::vector<std::string> missing(std::initializer_list<const char*> required) const {
    std::vector<std::string> out;
    for (const char* name : required) {
      if (count(name) == 0u) {
        out.emplace_back(name);
      }
    }
    return out;
  }

  bool requireAll(std::initializer_list<const char*> required) const {
    const auto missed = missing(required);
    if (missed.empty()) {
      return true;
    }
    for (const auto& name : missed) {
      std::fprintf(stderr, "pbt require_hits failed: scenario '%s' had 0 hits\n", name.c_str());
    }
    return false;
  }

private:
  std::unordered_map<std::string, uint64_t> counts_;
};

struct TraceStep {
  uint32_t step = 0u;
  const char* action = "";
  uint32_t arg0 = 0u;
  uint32_t arg1 = 0u;
};

class TraceRecorder {
public:
  void clear() { steps_.clear(); }

  void record(uint32_t step, const char* action, uint32_t arg0 = 0u, uint32_t arg1 = 0u) {
    steps_.push_back(TraceStep{step, action, arg0, arg1});
  }

  void dumpFailure(uint64_t seed, uint32_t caseIndex, uint32_t failStep,
                   const char* firstMismatch) const {
    std::fprintf(stderr, "# dxca-v1 failure seed=%llu case=%u step=%u mismatch=%s\n",
                 static_cast<unsigned long long>(seed), caseIndex, failStep, firstMismatch);
    for (const auto& s : steps_) {
      std::fprintf(stderr, "  step=%u action=%s arg0=%u arg1=%u\n", s.step, s.action, s.arg0,
                   s.arg1);
    }
  }

private:
  std::vector<TraceStep> steps_;
};

}  // namespace dxca::test
