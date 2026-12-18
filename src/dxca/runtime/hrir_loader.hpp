// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once

#include "dxca/dsp/hrtf_hrir.hpp"

#include <cstdio>
#include <cstring>
#include <memory>
#include <vector>

namespace dxca::runtime {

// Cold non-RT HRIR dataset loader supporting prebaked DXHR binary HRIR tables.
inline std::unique_ptr<dsp::HrirTable> loadHrirTableFromFile(const char* path,
                                                             uint32_t targetSampleRate) {
  if (!path || path[0] == '\0') {
    return nullptr;
  }
  std::FILE* fp = std::fopen(path, "rb");
  if (!fp) {
    return nullptr;
  }
  std::fseek(fp, 0, SEEK_END);
  const long sz = std::ftell(fp);
  std::fseek(fp, 0, SEEK_SET);
  if (sz < 20 || sz > 4L * 1024L * 1024L) {
    std::fclose(fp);
    return nullptr;
  }
  std::vector<uint8_t> raw(static_cast<size_t>(sz));
  const size_t got = std::fread(raw.data(), 1u, raw.size(), fp);
  std::fclose(fp);
  if (got < 20u || std::memcmp(raw.data(), "DXHR", 4u) != 0) {
    return nullptr;
  }

  auto readU32 = [&](size_t off) -> uint32_t {
    return static_cast<uint32_t>(raw[off]) | (static_cast<uint32_t>(raw[off + 1u]) << 8u) |
           (static_cast<uint32_t>(raw[off + 2u]) << 16u) |
           (static_cast<uint32_t>(raw[off + 3u]) << 24u);
  };
  const uint32_t sr = readU32(4u);
  const uint32_t azBins = readU32(8u);
  const uint32_t elBins = readU32(12u);
  const uint32_t taps = readU32(16u);
  if (azBins != dsp::kHrirAzBins || elBins != dsp::kHrirElBins || taps != dsp::kHrirTaps) {
    return nullptr;
  }
  const size_t entryCount = static_cast<size_t>(azBins) * elBins;
  const size_t needBytes = 20u + entryCount * (2u + 2u * taps * sizeof(float));
  if (got < needBytes) {
    return nullptr;
  }

  auto table = std::make_unique<dsp::HrirTable>();
  table->sampleRate = (sr >= 8000u && sr <= 192000u) ? sr : targetSampleRate;
  table->azBins = azBins;
  table->elBins = elBins;
  table->taps = taps;
  size_t off = 20u;
  for (size_t i = 0u; i < entryCount; ++i) {
    auto& e = table->entries[i];
    e.delayL = raw[off++];
    e.delayR = raw[off++];
    std::memcpy(e.left.data(), raw.data() + off, taps * sizeof(float));
    off += taps * sizeof(float);
    std::memcpy(e.right.data(), raw.data() + off, taps * sizeof(float));
    off += taps * sizeof(float);
  }
  return table;
}

}  // namespace dxca::runtime
