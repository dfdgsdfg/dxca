// SPDX-License-Identifier: LGPL-2.1-or-later
#include "codec_parser_fuzz_target.hpp"
#include "pbt_harness.hpp"
#include "structured_seeds.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace {

constexpr uint64_t kSeed = 0x4458434146555A5Aull;  // "DXCAFUZZ"

void mutateBlob(std::vector<uint8_t>& b, dxca::test::SplitMix64& rng) {
  if (b.size() <= 1u) return;
  const uint32_t kind = rng.range(0u, 5u);
  if (kind == 0u) {
    const size_t newSize = 1u + rng.range(0u, static_cast<uint32_t>(b.size()));
    b.resize(newSize);
  } else if (kind == 1u) {
    const uint32_t flips = rng.range(1u, 5u);
    for (uint32_t i = 0u; i < flips; ++i) {
      const size_t idx = 1u + rng.range(0u, static_cast<uint32_t>(b.size() - 1u));
      b[idx] ^= static_cast<uint8_t>(1u << rng.range(0u, 8u));
    }
  } else if (kind == 2u && b.size() >= 5u) {
    static constexpr std::array<uint32_t, 5u> kEdgeInts = {
        0u, 1u, 0x7FFFFFFFu, 0x7FC00000u /*NaN*/, 0xFFFFFFFFu};
    const size_t off = 1u + rng.range(0u, static_cast<uint32_t>(b.size() - 4u));
    dxca::fuzz::writeU32Le(b, off, kEdgeInts[rng.range(0u, 5u)]);
  } else if (kind == 3u) {
    const size_t n = std::min<size_t>(4u, b.size() - 1u);
    for (size_t i = 0u; i < n; ++i) {
      b[1u + i] ^= 0x5Au;
    }
  } else {
    const uint32_t extra = rng.range(1u, 24u);
    for (uint32_t i = 0u; i < extra; ++i) {
      b.push_back(static_cast<uint8_t>(rng.range(0u, 256u)));
    }
  }
}

int dumpSeedsToDir(const char* dirPath) {
  namespace fs = std::filesystem;
  std::error_code ec;
  fs::create_directories(dirPath, ec);
  if (ec) {
    std::fprintf(stderr, "parser_adversarial_spec: cannot create seed dir %s: %s\n",
                 dirPath, ec.message().c_str());
    return 1;
  }
  const auto seeds = dxca::fuzz::allStructuredSeeds();
  for (size_t i = 0u; i < seeds.size(); ++i) {
    const fs::path p = fs::path(dirPath) / ("seed_" + std::to_string(i) + ".bin");
    std::ofstream out(p, std::ios::binary);
    out.write(reinterpret_cast<const char*>(seeds[i].data()),
              static_cast<std::streamsize>(seeds[i].size()));
    if (!out.good()) {
      std::fprintf(stderr, "parser_adversarial_spec: failed writing %s\n", p.c_str());
      return 1;
    }
  }
  return 0;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc == 3 && std::strcmp(argv[1], "--dump-seeds") == 0) {
    return dumpSeedsToDir(argv[2]);
  }

  dxca::test::SplitMix64 rng(kSeed);
  dxca::fuzz::FuzzCounters c{};

  const auto seeds = dxca::fuzz::allStructuredSeeds();

  // Run unmutated valid seeds first to confirm accept paths are live.
  for (const auto& s : seeds) {
    dxca::fuzz::runCodecParserFuzzInput(s.data(), s.size(), &c);
  }

  // Run 4800 structure-aware mutations across all 16 selectors.
  for (uint32_t i = 0u; i < 4800u; ++i) {
    auto blob = seeds[i % seeds.size()];
    const uint32_t rounds = rng.range(1u, 4u);
    for (uint32_t r = 0u; r < rounds; ++r) {
      mutateBlob(blob, rng);
    }
    dxca::fuzz::runCodecParserFuzzInput(blob.data(), blob.size(), &c);
  }

  // Run 1600 pure random blobs.
  for (uint32_t i = 0u; i < 1600u; ++i) {
    const size_t len = 1u + rng.range(0u, 320u);
    std::vector<uint8_t> blob(len);
    for (auto& byte : blob) {
      byte = static_cast<uint8_t>(rng.range(0u, 256u));
    }
    dxca::fuzz::runCodecParserFuzzInput(blob.data(), blob.size(), &c);
  }

  if (c.wbndOk == 0u || c.wbndReject == 0u || c.sdbkOk == 0u || c.sdbkReject == 0u ||
      c.xgsfOk == 0u || c.xgsfReject == 0u || c.dmusOk == 0u || c.dmusReject == 0u ||
      c.adpcmOk == 0u || c.adpcmReject == 0u || c.xwmaOk == 0u || c.xwmaReject == 0u ||
      c.pcmOk == 0u || c.pcmReject == 0u || c.sapiRuns == 0u || c.configRuns == 0u ||
      c.ringRuns == 0u || c.hrirOk == 0u || c.hrirReject == 0u || c.x3dRuns == 0u ||
      c.avrtRuns == 0u || c.dsoundOalRuns == 0u || c.guardsRuns == 0u || c.mixerRuns == 0u) {
    std::fprintf(stderr,
                 "parser_adversarial_spec: missing coverage "
                 "wbnd=%llu/%llu sdbk=%llu/%llu xgsf=%llu/%llu dmus=%llu/%llu "
                 "adpcm=%llu/%llu xwma=%llu/%llu pcm=%llu/%llu sapi=%llu cfg=%llu ring=%llu "
                 "hrir=%llu/%llu x3d=%llu avrt=%llu ds_oal=%llu guards=%llu mixer=%llu\n",
                 static_cast<unsigned long long>(c.wbndOk),
                 static_cast<unsigned long long>(c.wbndReject),
                 static_cast<unsigned long long>(c.sdbkOk),
                 static_cast<unsigned long long>(c.sdbkReject),
                 static_cast<unsigned long long>(c.xgsfOk),
                 static_cast<unsigned long long>(c.xgsfReject),
                 static_cast<unsigned long long>(c.dmusOk),
                 static_cast<unsigned long long>(c.dmusReject),
                 static_cast<unsigned long long>(c.adpcmOk),
                 static_cast<unsigned long long>(c.adpcmReject),
                 static_cast<unsigned long long>(c.xwmaOk),
                 static_cast<unsigned long long>(c.xwmaReject),
                 static_cast<unsigned long long>(c.pcmOk),
                 static_cast<unsigned long long>(c.pcmReject),
                 static_cast<unsigned long long>(c.sapiRuns),
                 static_cast<unsigned long long>(c.configRuns),
                 static_cast<unsigned long long>(c.ringRuns),
                 static_cast<unsigned long long>(c.hrirOk),
                 static_cast<unsigned long long>(c.hrirReject),
                 static_cast<unsigned long long>(c.x3dRuns),
                 static_cast<unsigned long long>(c.avrtRuns),
                 static_cast<unsigned long long>(c.dsoundOalRuns),
                 static_cast<unsigned long long>(c.guardsRuns),
                 static_cast<unsigned long long>(c.mixerRuns));
    return 1;
  }

  std::printf(
      "parser_adversarial_spec ok: 16/16 targets covered "
      "wbnd=%llu/%llu sdbk=%llu/%llu xgsf=%llu/%llu dmus=%llu/%llu "
      "adpcm=%llu/%llu xwma=%llu/%llu pcm=%llu/%llu sapi=%llu cfg=%llu ring=%llu "
      "hrir=%llu/%llu x3d=%llu avrt=%llu ds_oal=%llu guards=%llu mixer=%llu\n",
      static_cast<unsigned long long>(c.wbndOk), static_cast<unsigned long long>(c.wbndReject),
      static_cast<unsigned long long>(c.sdbkOk), static_cast<unsigned long long>(c.sdbkReject),
      static_cast<unsigned long long>(c.xgsfOk), static_cast<unsigned long long>(c.xgsfReject),
      static_cast<unsigned long long>(c.dmusOk), static_cast<unsigned long long>(c.dmusReject),
      static_cast<unsigned long long>(c.adpcmOk), static_cast<unsigned long long>(c.adpcmReject),
      static_cast<unsigned long long>(c.xwmaOk), static_cast<unsigned long long>(c.xwmaReject),
      static_cast<unsigned long long>(c.pcmOk), static_cast<unsigned long long>(c.pcmReject),
      static_cast<unsigned long long>(c.sapiRuns), static_cast<unsigned long long>(c.configRuns),
      static_cast<unsigned long long>(c.ringRuns), static_cast<unsigned long long>(c.hrirOk),
      static_cast<unsigned long long>(c.hrirReject), static_cast<unsigned long long>(c.x3dRuns),
      static_cast<unsigned long long>(c.avrtRuns),
      static_cast<unsigned long long>(c.dsoundOalRuns),
      static_cast<unsigned long long>(c.guardsRuns),
      static_cast<unsigned long long>(c.mixerRuns));
  return 0;
}
