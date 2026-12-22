// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <span>
#include <vector>

#include "dxca/protocol/wire_validate.hpp"

namespace dxca::protocol {

inline constexpr std::array<std::array<int32_t, 2>, 7> kDefaultMsAdpcmCoefs{{
    {256, 0},
    {512, -256},
    {0, 0},
    {192, 64},
    {240, 0},
    {460, -208},
    {392, -232},
}};

inline constexpr std::array<int32_t, 16> kMsAdpcmAdaptationTable = {
    230, 230, 230, 230, 307, 409, 512, 614, 768, 614, 512, 409, 307, 230, 230, 230,
};

inline constexpr std::array<int32_t, 16> kImaIndexTable = {
    -1, -1, -1, -1, 2, 4, 6, 8, -1, -1, -1, -1, 2, 4, 6, 8,
};

inline constexpr std::array<int32_t, 89> kImaStepTable = {
    7,     8,     9,     10,    11,    12,    13,    14,    16,    17,    19,    21,    23,
    25,    28,    31,    34,    37,    41,    45,    50,    55,    60,    66,    73,    80,
    88,    97,    107,   118,   130,   143,   157,   173,   190,   209,   230,   253,   279,
    307,   337,   371,   408,   449,   494,   544,   598,   658,   724,   796,   876,   963,
    1060,  1166,  1282,  1411,  1552,  1707,  1878,  2066,  2272,  2499,  2749,  3024,  3327,
    3660,  4026,  4428,  4871,  5358,  5894,  6484,  7132,  7845,  8630,  9493,  10442, 11487,
    12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767,
};

inline int16_t readLeI16(const uint8_t* p) {
  const uint16_t v = static_cast<uint16_t>(p[0]) | (static_cast<uint16_t>(p[1]) << 8);
  return static_cast<int16_t>(v);
}

inline int16_t clampS16(int32_t v) {
  return static_cast<int16_t>(std::clamp(v, -32768, 32767));
}

struct MsAdpcmConfig {
  uint16_t channels = 1;
  uint16_t blockAlign = 256;
  uint16_t samplesPerBlock = 500;
  std::span<const std::array<int32_t, 2>> coefs{};
};

inline bool decodeMsAdpcmToS16(std::span<const uint8_t> src, const MsAdpcmConfig& cfg,
                               std::vector<int16_t>& outSamples) {
  outSamples.clear();
  if (!dxca::protocol::validateMsAdpcmConfig(cfg.channels, cfg.blockAlign)) {
    return false;
  }
  const auto coefs =
      cfg.coefs.empty() ? std::span<const std::array<int32_t, 2>>(kDefaultMsAdpcmCoefs) : cfg.coefs;
  if (coefs.empty()) {
    return false;
  }
  if (src.empty()) {
    return true;
  }

  constexpr size_t kMaxAdpcmDecodedSamples = 32u * 1024u * 1024u;
  const size_t headerBytes = static_cast<size_t>(cfg.channels) * 7u;
  const size_t totalBlocks = (src.size() + cfg.blockAlign - 1u) / cfg.blockAlign;
  const uint32_t physicalMaxSpb =
      dxca::protocol::msAdpcmDefaultSamplesPerBlock(cfg.channels, cfg.blockAlign);
  const uint32_t maxSamplesPerBlock = (cfg.samplesPerBlock > 0u)
                                          ? std::min<uint32_t>(cfg.samplesPerBlock, physicalMaxSpb)
                                          : physicalMaxSpb;
  const uint64_t estimatedSamples = static_cast<uint64_t>(totalBlocks) *
                                    static_cast<uint64_t>(maxSamplesPerBlock) *
                                    static_cast<uint64_t>(cfg.channels);
  if (maxSamplesPerBlock == 0u || estimatedSamples > kMaxAdpcmDecodedSamples) {
    return false;
  }
  outSamples.reserve(static_cast<size_t>(estimatedSamples));

  size_t offset = 0;
  while (offset < src.size()) {
    const size_t blockBytes = std::min(static_cast<size_t>(cfg.blockAlign), src.size() - offset);
    if (blockBytes < headerBytes) {
      break;
    }
    const uint8_t* blk = src.data() + offset;
    offset += blockBytes;

    std::array<int32_t, 2> coef1{};
    std::array<int32_t, 2> coef2{};
    std::array<int32_t, 2> delta{};
    std::array<int32_t, 2> samp1{};
    std::array<int32_t, 2> samp2{};

    size_t pos = 0;
    for (uint16_t ch = 0; ch < cfg.channels; ++ch) {
      const uint8_t pred = blk[pos++];
      const size_t idx = pred < coefs.size() ? pred : 0u;
      coef1[ch] = coefs[idx][0];
      coef2[ch] = coefs[idx][1];
    }
    for (uint16_t ch = 0; ch < cfg.channels; ++ch) {
      delta[ch] = readLeI16(blk + pos);
      pos += 2;
      if (delta[ch] < 16) {
        delta[ch] = 16;
      }
    }
    for (uint16_t ch = 0; ch < cfg.channels; ++ch) {
      samp1[ch] = readLeI16(blk + pos);
      pos += 2;
    }
    for (uint16_t ch = 0; ch < cfg.channels; ++ch) {
      samp2[ch] = readLeI16(blk + pos);
      pos += 2;
    }

    uint32_t emittedFrames = 0;
    for (uint16_t ch = 0; ch < cfg.channels; ++ch) {
      outSamples.push_back(clampS16(samp2[ch]));
    }
    ++emittedFrames;
    if (emittedFrames < maxSamplesPerBlock) {
      for (uint16_t ch = 0; ch < cfg.channels; ++ch) {
        outSamples.push_back(clampS16(samp1[ch]));
      }
      ++emittedFrames;
    }

    auto stepChannel = [&](uint16_t ch, uint8_t nibble) -> int16_t {
      const int64_t signedNibble =
          (nibble & 0x08u) ? (static_cast<int64_t>(nibble) - 16) : static_cast<int64_t>(nibble);
      const int64_t pred = ((static_cast<int64_t>(samp1[ch]) * coef1[ch]) +
                            (static_cast<int64_t>(samp2[ch]) * coef2[ch])) /
                           256;
      const int32_t sample =
          static_cast<int32_t>(std::clamp<int64_t>(pred + signedNibble * delta[ch], -32768, 32767));
      samp2[ch] = samp1[ch];
      samp1[ch] = sample;
      const int64_t nextDelta =
          (static_cast<int64_t>(delta[ch]) * kMsAdpcmAdaptationTable[nibble & 0x0Fu]) >> 8;
      delta[ch] = static_cast<int32_t>(std::clamp<int64_t>(nextDelta, 16, 0x7FFFFF));
      return static_cast<int16_t>(sample);
    };

    if (cfg.channels == 1) {
      while (pos < blockBytes && emittedFrames < maxSamplesPerBlock) {
        const uint8_t b = blk[pos++];
        outSamples.push_back(stepChannel(0, static_cast<uint8_t>((b >> 4) & 0x0Fu)));
        ++emittedFrames;
        if (emittedFrames < maxSamplesPerBlock) {
          outSamples.push_back(stepChannel(0, static_cast<uint8_t>(b & 0x0Fu)));
          ++emittedFrames;
        }
      }
    } else {
      while (pos < blockBytes && emittedFrames < maxSamplesPerBlock) {
        const uint8_t b = blk[pos++];
        outSamples.push_back(stepChannel(0, static_cast<uint8_t>((b >> 4) & 0x0Fu)));
        outSamples.push_back(stepChannel(1, static_cast<uint8_t>(b & 0x0Fu)));
        ++emittedFrames;
      }
    }
  }
  return true;
}

struct ImaAdpcmConfig {
  uint16_t channels = 1;
  uint16_t blockAlign = 256;
  uint16_t samplesPerBlock = 0;
};

inline bool decodeImaAdpcmToS16(std::span<const uint8_t> src, const ImaAdpcmConfig& cfg,
                                std::vector<int16_t>& outSamples) {
  outSamples.clear();
  if (!dxca::protocol::validateImaAdpcmConfig(cfg.channels, cfg.blockAlign)) {
    return false;
  }
  if (src.empty()) {
    return true;
  }

  constexpr size_t kMaxAdpcmDecodedSamples = 32u * 1024u * 1024u;
  const size_t headerBytes = static_cast<size_t>(cfg.channels) * 4u;
  const size_t totalBlocks = (src.size() + cfg.blockAlign - 1u) / cfg.blockAlign;
  const uint32_t physicalMaxSpb =
      dxca::protocol::imaAdpcmDefaultSamplesPerBlock(cfg.channels, cfg.blockAlign);
  const uint32_t maxSamplesPerBlock = (cfg.samplesPerBlock > 0u)
                                          ? std::min<uint32_t>(cfg.samplesPerBlock, physicalMaxSpb)
                                          : physicalMaxSpb;
  const uint64_t estimatedSamples = static_cast<uint64_t>(totalBlocks) *
                                    static_cast<uint64_t>(maxSamplesPerBlock) *
                                    static_cast<uint64_t>(cfg.channels);
  if (maxSamplesPerBlock == 0u || estimatedSamples > kMaxAdpcmDecodedSamples) {
    return false;
  }
  outSamples.reserve(static_cast<size_t>(estimatedSamples));

  size_t offset = 0;
  while (offset < src.size()) {
    const size_t blockBytes = std::min(static_cast<size_t>(cfg.blockAlign), src.size() - offset);
    if (blockBytes < headerBytes) {
      break;
    }
    const uint8_t* blk = src.data() + offset;
    offset += blockBytes;

    std::array<int32_t, 2> predictor{};
    std::array<int32_t, 2> stepIndex{};
    for (uint16_t ch = 0; ch < cfg.channels; ++ch) {
      const uint8_t* hdr = blk + ch * 4u;
      predictor[ch] = readLeI16(hdr);
      stepIndex[ch] = std::clamp(static_cast<int32_t>(hdr[2]), 0, 88);
    }

    for (uint16_t ch = 0; ch < cfg.channels; ++ch) {
      outSamples.push_back(clampS16(predictor[ch]));
    }
    uint32_t emittedFrames = 1;

    auto stepChannel = [&](uint16_t ch, uint8_t nibble) -> int16_t {
      const int32_t step = kImaStepTable[static_cast<size_t>(stepIndex[ch])];
      int32_t diff = step >> 3;
      if ((nibble & 4u) != 0u) {
        diff += step;
      }
      if ((nibble & 2u) != 0u) {
        diff += step >> 1;
      }
      if ((nibble & 1u) != 0u) {
        diff += step >> 2;
      }
      if ((nibble & 8u) != 0u) {
        predictor[ch] -= diff;
      } else {
        predictor[ch] += diff;
      }
      predictor[ch] = std::clamp(predictor[ch], -32768, 32767);
      stepIndex[ch] = std::clamp(stepIndex[ch] + kImaIndexTable[nibble & 0x0Fu], 0, 88);
      return static_cast<int16_t>(predictor[ch]);
    };

    size_t pos = headerBytes;
    if (cfg.channels == 1) {
      while (pos < blockBytes && emittedFrames < maxSamplesPerBlock) {
        const uint8_t b = blk[pos++];
        outSamples.push_back(stepChannel(0, static_cast<uint8_t>(b & 0x0Fu)));
        ++emittedFrames;
        if (emittedFrames < maxSamplesPerBlock) {
          outSamples.push_back(stepChannel(0, static_cast<uint8_t>((b >> 4) & 0x0Fu)));
          ++emittedFrames;
        }
      }
    } else {
      while (pos + 8u <= blockBytes && emittedFrames < maxSamplesPerBlock) {
        std::array<int16_t, 8> leftChunk{};
        std::array<int16_t, 8> rightChunk{};
        for (size_t i = 0; i < 4; ++i) {
          const uint8_t bl = blk[pos + i];
          const uint8_t br = blk[pos + 4u + i];
          leftChunk[i * 2u] = stepChannel(0, static_cast<uint8_t>(bl & 0x0Fu));
          leftChunk[i * 2u + 1u] = stepChannel(0, static_cast<uint8_t>((bl >> 4) & 0x0Fu));
          rightChunk[i * 2u] = stepChannel(1, static_cast<uint8_t>(br & 0x0Fu));
          rightChunk[i * 2u + 1u] = stepChannel(1, static_cast<uint8_t>((br >> 4) & 0x0Fu));
        }
        pos += 8u;
        for (size_t k = 0; k < 8u && emittedFrames < maxSamplesPerBlock; ++k) {
          outSamples.push_back(leftChunk[k]);
          outSamples.push_back(rightChunk[k]);
          ++emittedFrames;
        }
      }
    }
  }
  return true;
}

}  // namespace dxca::protocol
