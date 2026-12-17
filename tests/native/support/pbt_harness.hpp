#pragma once

#include <cstdint>
#include <cstdio>
#include <initializer_list>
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

  bool coin(uint32_t num, uint32_t den) noexcept {
    return (den > 0u) && ((nextU64() % den) < num);
  }

 private:
  uint64_t state_;
};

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
    std::fprintf(stderr,
                 "# dxca-v1 failure seed=%llu case=%u step=%u mismatch=%s\n",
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
