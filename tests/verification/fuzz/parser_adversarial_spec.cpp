// SPDX-License-Identifier: LGPL-2.1-or-later
#include "codec_parser_fuzz_target.hpp"
#include "pbt_harness.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

namespace {

constexpr uint64_t kSeed = 0x4458434146555A5Aull;  // "DXCAFUZZ"

void writeU16(std::vector<uint8_t>& b, size_t off, uint16_t v) {
  if (off + 2u > b.size()) return;
  b[off] = static_cast<uint8_t>(v & 0xFFu);
  b[off + 1u] = static_cast<uint8_t>((v >> 8u) & 0xFFu);
}

void writeU32(std::vector<uint8_t>& b, size_t off, uint32_t v) {
  if (off + 4u > b.size()) return;
  b[off] = static_cast<uint8_t>(v & 0xFFu);
  b[off + 1u] = static_cast<uint8_t>((v >> 8u) & 0xFFu);
  b[off + 2u] = static_cast<uint8_t>((v >> 16u) & 0xFFu);
  b[off + 3u] = static_cast<uint8_t>((v >> 24u) & 0xFFu);
}

std::vector<uint8_t> withSelector(uint8_t sel, const std::vector<uint8_t>& body) {
  std::vector<uint8_t> out;
  out.reserve(body.size() + 1u);
  out.push_back(sel);
  out.insert(out.end(), body.begin(), body.end());
  return out;
}

std::vector<uint8_t> seedWbnd() {
  std::vector<uint8_t> pcm(32u, 0u);
  const uint32_t bdOff = 52u, bdLen = 88u, mOff = 140u, mLen = 24u, nOff = 164u, nLen = 64u,
                 wOff = 228u, wLen = 32u;
  std::vector<uint8_t> b(wOff + wLen, 0u);
  std::memcpy(b.data(), "WBND", 4u);
  writeU32(b, 4u, 44u);
  writeU32(b, 8u, 44u);
  writeU32(b, 12u, bdOff);
  writeU32(b, 16u, bdLen);
  writeU32(b, 20u, mOff);
  writeU32(b, 24u, mLen);
  writeU32(b, 28u, nOff);
  writeU32(b, 32u, nLen);
  writeU32(b, 44u, wOff);
  writeU32(b, 48u, wLen);
  writeU32(b, bdOff + 4u, 1u);
  std::memcpy(b.data() + bdOff + 8u, "FuzzWB", 6u);
  writeU32(b, bdOff + 72u, 24u);
  writeU32(b, bdOff + 76u, 64u);
  writeU32(b, mOff + 0u, 16u << 4u);
  writeU32(b, mOff + 4u,
           dxca::xact::encodePackedWaveFormat(dxca::xact::CodecTag::Pcm, 1u, 48000u, 2u, true));
  writeU32(b, mOff + 8u, 0u);
  writeU32(b, mOff + 12u, wLen);
  std::memcpy(b.data() + nOff, "Beep", 4u);
  return withSelector(0u, b);
}

std::vector<uint8_t> seedSdbk() {
  std::vector<uint8_t> b(192u, 0u);
  std::memcpy(b.data(), "SDBK", 4u);
  writeU16(b, 6u, 46u);
  writeU16(b, 18u, 1u);
  writeU16(b, 20u, 0u);
  writeU16(b, 22u, 1u);
  b[24u] = 1u;
  writeU32(b, 28u, 128u);
  writeU32(b, 36u, 140u);
  writeU32(b, 40u, 160u);
  std::memcpy(b.data() + 140u, "Cue0", 4u);
  std::memcpy(b.data() + 160u, "FuzzWB", 6u);
  return withSelector(1u, b);
}

std::vector<uint8_t> seedXgsf() {
  std::vector<uint8_t> b(128u, 0u);
  std::memcpy(b.data(), "XGSF", 4u);
  writeU16(b, 6u, 46u);
  writeU16(b, 8u, 1u);
  writeU32(b, 16u, 48u);
  writeU32(b, 28u, 96u);
  b[48u] = 255u;
  return withSelector(2u, b);
}

std::vector<uint8_t> seedSmf() {
  const std::vector<uint8_t> smf = {
      'M', 'T', 'h', 'd', 0, 0, 0, 6, 0, 0, 0, 1, 0, 96,
      'M', 'T', 'r', 'k', 0, 0, 0, 12,
      0x00, 0x90, 60, 100,
      0x40, 0x80, 60, 0,
      0x00, 0xFF, 0x2F, 0x00,
  };
  return withSelector(3u, smf);
}

std::vector<uint8_t> seedAdpcm() {
  std::vector<uint8_t> b(6u + 32u, 0u);
  b[0] = 1u;  // mono
  writeU16(b, 1u, 32u);
  writeU16(b, 3u, 0u);
  b[5] = 0u;  // MS-ADPCM
  b[6] = 0u;
  writeU16(b, 7u, 16u);
  return withSelector(4u, b);
}

std::vector<uint8_t> seedXwma() {
  std::vector<uint8_t> b(16u + 8u, 0u);
  writeU16(b, 0u, dxca::xaudio2::kWaveFormatWmaAudio2);
  writeU16(b, 2u, 2u);
  writeU32(b, 4u, 48000u);
  writeU32(b, 8u, 16000u);
  writeU16(b, 12u, 1024u);
  writeU16(b, 14u, 16u);
  writeU32(b, 16u, 4096u);
  writeU32(b, 20u, 8192u);
  return withSelector(5u, b);
}

std::vector<uint8_t> seedPcm() {
  std::vector<uint8_t> b(1u + 64u, 0u);
  b[0] = DXCA_FMT_STEREO16;
  return withSelector(6u, b);
}

std::vector<uint8_t> seedSapi() {
  const std::string xml = "<rate absspeed=\"2\"><pitch absmiddle=\"-1\">Hello &amp; world</pitch></rate>";
  std::vector<uint8_t> b;
  b.push_back(static_cast<uint8_t>(dxca::sapi::kSpfIsXml));
  b.insert(b.end(), xml.begin(), xml.end());
  return withSelector(7u, b);
}

std::vector<uint8_t> seedConfig() {
  const std::string ini = "[default]\nsample_rate = 48000\n[game.exe]\nhrtf = kemar\n";
  std::vector<uint8_t> b(ini.begin(), ini.end());
  return withSelector(8u, b);
}

std::vector<uint8_t> seedRing() {
  std::vector<uint8_t> b(12u, 0u);
  writeU32(b, 0u, 512u);
  writeU16(b, 4u, 16u);
  writeU16(b, 6u, 64u);
  writeU32(b, 8u, 16u);
  return withSelector(9u, b);
}

void mutateBlob(std::vector<uint8_t>& b, dxca::test::SplitMix64& rng) {
  if (b.size() <= 1u) return;
  const uint32_t kind = rng.range(0u, 5u);
  if (kind == 0u) {
    // Truncate payload.
    const size_t newSize = 1u + rng.range(0u, static_cast<uint32_t>(b.size()));
    b.resize(newSize);
  } else if (kind == 1u) {
    // Bit flips.
    const uint32_t flips = rng.range(1u, 5u);
    for (uint32_t i = 0u; i < flips; ++i) {
      const size_t idx = 1u + rng.range(0u, static_cast<uint32_t>(b.size() - 1u));
      b[idx] ^= static_cast<uint8_t>(1u << rng.range(0u, 8u));
    }
  } else if (kind == 2u && b.size() >= 5u) {
    // Adversarial integer injection (0, 1, 0x7FFFFFFF, 0xFFFFFFFF).
    static constexpr std::array<uint32_t, 4u> kEdgeInts = {0u, 1u, 0x7FFFFFFFu, 0xFFFFFFFFu};
    const size_t off = 1u + rng.range(0u, static_cast<uint32_t>(b.size() - 4u));
    writeU32(b, off, kEdgeInts[rng.range(0u, 4u)]);
  } else if (kind == 3u) {
    // Corrupt magic bytes.
    const size_t n = std::min<size_t>(4u, b.size() - 1u);
    for (size_t i = 0u; i < n; ++i) {
      b[1u + i] ^= 0x5Au;
    }
  } else {
    // Splice / extend with random bytes.
    const uint32_t extra = rng.range(1u, 24u);
    for (uint32_t i = 0u; i < extra; ++i) {
      b.push_back(static_cast<uint8_t>(rng.range(0u, 256u)));
    }
  }
}

}  // namespace

int main() {
  dxca::test::SplitMix64 rng(kSeed);
  dxca::fuzz::FuzzCounters c{};

  const std::vector<std::vector<uint8_t>> seeds = {
      seedWbnd(), seedSdbk(), seedXgsf(), seedSmf(), seedAdpcm(),
      seedXwma(), seedPcm(),  seedSapi(), seedConfig(), seedRing(),
  };

  // Run unmutated valid seeds first to confirm accept paths are live.
  for (const auto& s : seeds) {
    dxca::fuzz::runCodecParserFuzzInput(s.data(), s.size(), &c);
  }

  // Run 3000 structure-aware mutations across all 10 selectors.
  for (uint32_t i = 0u; i < 3000u; ++i) {
    auto blob = seeds[i % seeds.size()];
    const uint32_t rounds = rng.range(1u, 4u);
    for (uint32_t r = 0u; r < rounds; ++r) {
      mutateBlob(blob, rng);
    }
    dxca::fuzz::runCodecParserFuzzInput(blob.data(), blob.size(), &c);
  }

  // Run 1000 pure random blobs.
  for (uint32_t i = 0u; i < 1000u; ++i) {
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
      c.ringRuns == 0u) {
    std::fprintf(stderr,
                 "parser_adversarial_spec: missing coverage "
                 "wbnd=%llu/%llu sdbk=%llu/%llu xgsf=%llu/%llu dmus=%llu/%llu "
                 "adpcm=%llu/%llu xwma=%llu/%llu pcm=%llu/%llu sapi=%llu cfg=%llu ring=%llu\n",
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
                 static_cast<unsigned long long>(c.ringRuns));
    return 1;
  }

  std::printf(
      "parser_adversarial_spec ok: wbnd=%llu/%llu sdbk=%llu/%llu xgsf=%llu/%llu "
      "dmus=%llu/%llu adpcm=%llu/%llu xwma=%llu/%llu pcm=%llu/%llu "
      "sapi=%llu cfg=%llu ring=%llu\n",
      static_cast<unsigned long long>(c.wbndOk), static_cast<unsigned long long>(c.wbndReject),
      static_cast<unsigned long long>(c.sdbkOk), static_cast<unsigned long long>(c.sdbkReject),
      static_cast<unsigned long long>(c.xgsfOk), static_cast<unsigned long long>(c.xgsfReject),
      static_cast<unsigned long long>(c.dmusOk), static_cast<unsigned long long>(c.dmusReject),
      static_cast<unsigned long long>(c.adpcmOk), static_cast<unsigned long long>(c.adpcmReject),
      static_cast<unsigned long long>(c.xwmaOk), static_cast<unsigned long long>(c.xwmaReject),
      static_cast<unsigned long long>(c.pcmOk), static_cast<unsigned long long>(c.pcmReject),
      static_cast<unsigned long long>(c.sapiRuns), static_cast<unsigned long long>(c.configRuns),
      static_cast<unsigned long long>(c.ringRuns));
  return 0;
}
