#include "dsound/dsound_math.hpp"
#include "pbt_harness.hpp"

#include <cmath>
#include <cstdio>
#include <vector>

namespace {

bool check(bool cond, const char* msg) {
  if (!cond) {
    std::fprintf(stderr, "dsound_core_spec failure: %s\n", msg);
    return false;
  }
  return true;
}

bool oracleCircularLock(uint32_t bufBytes,
                        uint32_t offset,
                        uint32_t reqBytes,
                        bool entireBuffer,
                        const std::vector<uint8_t>& src,
                        std::vector<uint8_t>& dst) {
  uint32_t off1 = 0u;
  uint32_t len1 = 0u;
  uint32_t off2 = 0u;
  uint32_t len2 = 0u;
  if (!dxca::dsound::computeCircularLockSlices(bufBytes, offset, reqBytes, entireBuffer, &off1,
                                               &len1, &off2, &len2)) {
    return false;
  }
  const uint32_t expectBytes = entireBuffer ? bufBytes : reqBytes;
  if (len1 + len2 != expectBytes || len1 == 0u || off1 + len1 > bufBytes || off2 + len2 > bufBytes) {
    return false;
  }
  for (uint32_t i = 0u; i < len1; ++i) {
    dst[(off1 + i) % bufBytes] = src[i];
  }
  for (uint32_t i = 0u; i < len2; ++i) {
    dst[(off2 + i) % bufBytes] = src[len1 + i];
  }
  return true;
}

}  // namespace

int main() {
  // 1. Volume / Pan mB curve parity.
  if (!check(std::fabs(dxca::dsound::dsoundVolumeMbToGain(0) - 1.0f) < 1e-6f &&
                 dxca::dsound::dsoundVolumeMbToGain(-10000) == 0.0f &&
                 std::fabs(dxca::dsound::dsoundVolumeMbToGain(-600) - 0.501187f) < 1e-3f &&
                 dxca::dsound::dsoundPanMbToNormalized(0) == 0.0f &&
                 dxca::dsound::dsoundPanMbToNormalized(-10000) == -1.0f &&
                 dxca::dsound::dsoundPanMbToNormalized(10000) == 1.0f &&
                 dxca::dsound::dsoundPanMbToNormalized(-600) < -0.45f &&
                 dxca::dsound::dsoundPanMbToNormalized(600) > 0.45f,
             "volume/pan mB conversion mismatch")) {
    return 1;
  }

  // 2. Wave format mapping.
  if (!check(dxca::dsound::waveFormatToDxcaFormat(1u, 1u, 8u, false) == DXCA_FMT_MONO8 &&
                 dxca::dsound::waveFormatToDxcaFormat(1u, 2u, 16u, false) == DXCA_FMT_STEREO16 &&
                 dxca::dsound::waveFormatToDxcaFormat(1u, 2u, 24u, false) == DXCA_FMT_STEREO24 &&
                 dxca::dsound::waveFormatToDxcaFormat(1u, 2u, 32u, false) == DXCA_FMT_STEREO32 &&
                 dxca::dsound::waveFormatToDxcaFormat(3u, 1u, 32u, false) == DXCA_FMT_MONO_F32 &&
                 dxca::dsound::waveFormatToDxcaFormat(0xFFFEu, 6u, 16u, false) == DXCA_FMT_51CHN16 &&
                 dxca::dsound::waveFormatToDxcaFormat(0xFFFEu, 8u, 32u, true) == DXCA_FMT_71CHN_F32 &&
                 dxca::dsound::waveFormatToDxcaFormat(2u, 2u, 4u, false) == 0u,
             "WAVEFORMATEX mapping mismatch")) {
    return 1;
  }

  // 3. Seeded PBT over circular lock slices and wrap-around offset notifications.
  constexpr uint64_t kSeed = 0xD500112233445566ull;
  dxca::test::SplitMix64 rng(kSeed);
  dxca::test::ScenarioHits hits;
  dxca::test::TraceRecorder rec;

  for (uint32_t c = 0u; c < 512u; ++c) {
    rec.clear();
    const uint32_t bufBytes = 64u + rng.range(0u, 2048u);
    const bool entire = rng.coin(1u, 8u);
    const uint32_t offset = rng.coin(1u, 10u) ? (bufBytes + rng.range(0u, 32u)) : rng.range(0u, bufBytes);
    const uint32_t req = rng.coin(1u, 10u)
                             ? (rng.coin(1u, 2u) ? 0u : bufBytes + 16u)
                             : rng.range(1u, bufBytes + 1u);

    std::vector<uint8_t> payload(bufBytes, 0u);
    for (uint32_t i = 0u; i < bufBytes; ++i) {
      payload[i] = static_cast<uint8_t>((c + i * 17u) & 0xffu);
    }
    std::vector<uint8_t> got(bufBytes, 0u);
    std::vector<uint8_t> ref(bufBytes, 0u);

    uint32_t off1 = 0u;
    uint32_t len1 = 0u;
    uint32_t off2 = 0u;
    uint32_t len2 = 0u;
    const bool ok = dxca::dsound::computeCircularLockSlices(bufBytes, offset, req, entire, &off1,
                                                            &len1, &off2, &len2);
    const bool refOk = oracleCircularLock(bufBytes, offset, req, entire, payload, ref);
    if (ok != refOk) {
      rec.dumpFailure(kSeed, c, 0u, "lock_validity_mismatch");
      return 1;
    }
    if (!ok) {
      hits.hit("invalid_bounds");
    } else {
      if (entire) {
        hits.hit("entire_buffer");
      } else if (len2 > 0u) {
        hits.hit("wrap_split");
      } else {
        hits.hit("non_wrap");
      }
      const uint32_t total = entire ? bufBytes : req;
      for (uint32_t i = 0u; i < len1; ++i) {
        got[off1 + i] = payload[i];
      }
      for (uint32_t i = 0u; i < len2; ++i) {
        got[off2 + i] = payload[len1 + i];
      }
      for (uint32_t i = 0u; i < total; ++i) {
        const uint32_t start = entire ? 0u : offset;
        const uint32_t idx = (start + i) % bufBytes;
        if (got[idx] != payload[i] || got[idx] != ref[idx]) {
          rec.dumpFailure(kSeed, c, i, "circular_copy_mismatch");
          return 1;
        }
      }
    }

    // Notify offset crossing PBT: compare O(1) modular logic against 1-byte step simulation.
    const uint32_t prev = rng.range(0u, bufBytes);
    const uint32_t stepBytes = rng.range(1u, bufBytes);
    const uint32_t cur = (prev + stepBytes) % bufBytes;
    const uint32_t target = rng.range(0u, bufBytes);

    bool simCrossed = false;
    for (uint32_t s = 1u; s <= stepBytes; ++s) {
      if (((prev + s) % bufBytes) == target) {
        simCrossed = true;
        break;
      }
    }
    const bool gotCrossed = dxca::dsound::circularOffsetCrossed(prev, cur, target, bufBytes);
    if (gotCrossed != simCrossed) {
      rec.dumpFailure(kSeed, c, stepBytes, "notify_crossing_mismatch");
      return 1;
    }
    if (prev < cur) {
      hits.hit(gotCrossed ? "linear_hit" : "linear_miss");
    } else if (prev > cur) {
      if (!gotCrossed) {
        hits.hit("wrap_miss");
      } else if (target > prev) {
        hits.hit("wrap_hit_high");
      } else {
        hits.hit("wrap_hit_low");
      }
    }
  }

  if (!check(hits.requireAll({"non_wrap", "wrap_split", "entire_buffer", "invalid_bounds",
                              "linear_hit", "linear_miss", "wrap_hit_high", "wrap_hit_low",
                              "wrap_miss"}),
             "PBT coverage missing")) {
    return 1;
  }

  std::printf("dsound_core_spec ok: non_wrap=%llu wrap_split=%llu entire=%llu wrap_hit=%llu\n",
              static_cast<unsigned long long>(hits.count("non_wrap")),
              static_cast<unsigned long long>(hits.count("wrap_split")),
              static_cast<unsigned long long>(hits.count("entire_buffer")),
              static_cast<unsigned long long>(hits.count("wrap_hit_high") +
                                              hits.count("wrap_hit_low")));
  return 0;
}
