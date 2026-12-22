// SPDX-License-Identifier: LGPL-2.1-or-later
// @formal-binding: F-XACT-1.1, F-XACT-2.1 | lean: DxcaCore.WireValidate, DxcaCore.AssetCodecs, DxcaCore.UpperStateMachines, DxcaCore.SpatialAndCoreAudio
#pragma once

#include "generated/frontend_math.generated.hpp"
#include "generated/spatial_ca.generated.hpp"
#include "protocol/adpcm_decode.hpp"
#include "protocol/wire_validate.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <span>
#include <string>
#include <vector>

namespace dxca::xact {

inline constexpr uint32_t kMaxCategories = 64u;
inline constexpr uint32_t kMaxVariables = 256u;

enum class CodecTag : uint8_t {
  Pcm = 0u,
  Xma = 1u,
  Adpcm = 2u,
  Wma = 3u,
};

enum class StealPolicy : uint8_t {
  FailToPlay = 0u,
  Queue = 1u,
  ReplaceOldest = 2u,
  ReplaceQuietest = 3u,
  ReplaceLowestPriority = 4u,
};

enum class RpcCurveType : uint8_t {
  Linear = 0u,
  Fast = 1u,
  Slow = 2u,
  SinCos = 3u,
};

struct WaveFormatInfo {
  CodecTag codec = CodecTag::Pcm;
  uint16_t channels = 1u;
  uint32_t sampleRate = 48000u;
  uint16_t bitsPerSample = 16u;
  uint16_t blockAlign = 2u;
  uint32_t durationSamples = 0u;
};

struct WaveEntry {
  std::string name{};
  WaveFormatInfo format{};
  uint32_t playOffset = 0u;
  uint32_t playLength = 0u;
  uint32_t loopStart = 0u;
  uint32_t loopLength = 0u;
};

struct ParsedWaveBank {
  uint32_t version = 0u;
  bool isStreaming = false;
  bool compactFormat = false;
  std::string name{};
  uint32_t waveDataBaseOffset = 0u;
  uint32_t waveDataLength = 0u;
  std::vector<WaveEntry> entries{};
};

struct SoundVariation {
  uint16_t waveIndex = 0u;
  uint8_t waveBankIndex = 0u;
  uint8_t weightMin = 0u;
  uint8_t weightMax = 255u;
};

struct ParsedSound {
  uint8_t flags = 0u;
  uint16_t category = 0u;
  float volumeDb = 0.0f;
  float pitchCents = 0.0f;
  std::vector<SoundVariation> variations{};
};

struct ParsedCue {
  std::string name{};
  bool isComplex = false;
  uint16_t category = 0u;
  uint8_t maxInstances = 255u;
  int32_t soundIndex = -1;
  float volumeDb = 0.0f;
  float pitchCents = 0.0f;
  std::vector<SoundVariation> variations{};
};

struct ParsedSoundBank {
  uint32_t version = 0u;
  std::string name{};
  std::vector<std::string> waveBankNames{};
  std::vector<ParsedSound> sounds{};
  std::vector<ParsedCue> cues{};
};

struct XgsCategory {
  std::string name{};
  uint8_t maxInstances = 255u;
  uint16_t fadeInMs = 0u;
  uint16_t fadeOutMs = 0u;
  StealPolicy stealPolicy = StealPolicy::ReplaceOldest;
  float volumeDb = 0.0f;
};

struct XgsVariable {
  std::string name{};
  uint8_t flags = 0u;
  float initValue = 0.0f;
  float minValue = 0.0f;
  float maxValue = 1.0f;
};

struct RpcPoint {
  float x = 0.0f;
  float y = 0.0f;
  RpcCurveType type = RpcCurveType::Linear;
};

struct RpcCurve {
  uint16_t variableIndex = 0u;
  uint8_t property = 0u;  // 0=Volume(dB), 1=Pitch(cents), 2=ReverbSend(dB), 3=FilterFreq(Hz)
  std::vector<RpcPoint> points{};
};

struct ParsedGlobalSettings {
  uint32_t version = 0u;
  bool isRealPacked = false;
  std::vector<XgsCategory> categories{};
  std::vector<XgsVariable> variables{};
  std::vector<RpcCurve> rpcCurves{};
};

inline uint16_t readU16Le(std::span<const uint8_t> s, size_t off) noexcept {
  if (off + 2u > s.size()) return 0u;
  return static_cast<uint16_t>(s[off]) | (static_cast<uint16_t>(s[off + 1u]) << 8u);
}

inline int16_t readI16Le(std::span<const uint8_t> s, size_t off) noexcept {
  return static_cast<int16_t>(readU16Le(s, off));
}

inline uint32_t readU32Le(std::span<const uint8_t> s, size_t off) noexcept {
  if (off + 4u > s.size()) return 0u;
  return static_cast<uint32_t>(s[off]) | (static_cast<uint32_t>(s[off + 1u]) << 8u) |
         (static_cast<uint32_t>(s[off + 2u]) << 16u) | (static_cast<uint32_t>(s[off + 3u]) << 24u);
}

inline float readF32Le(std::span<const uint8_t> s, size_t off) noexcept {
  if (off + 4u > s.size()) return 0.0f;
  const float out = std::bit_cast<float>(readU32Le(s, off));
  return std::isfinite(out) ? out : 0.0f;
}

inline std::string readFixedAscii(std::span<const uint8_t> s, size_t off, size_t maxLen) {
  if (off >= s.size() || maxLen == 0u) return {};
  const size_t avail = std::min(maxLen, s.size() - off);
  size_t len = 0u;
  while (len < avail && s[off + len] != 0u) {
    ++len;
  }
  return std::string(reinterpret_cast<const char*>(s.data() + off), len);
}

inline std::string readNullTerminatedAscii(std::span<const uint8_t> s, size_t off,
                                           size_t cap = 128u) {
  if (off >= s.size()) return {};
  return readFixedAscii(s, off, std::min(cap, s.size() - off));
}

inline float xactDbToLinear(float db) noexcept {
  if (std::isnan(db) || db <= -96.0f) return 0.0f;
  if (db >= 12.0f) return std::pow(10.0f, 12.0f / 20.0f);
  return std::pow(10.0f, db / 20.0f);
}

inline float xactPitchCentsToRatio(float cents) noexcept {
  if (!std::isfinite(cents)) return 1.0f;
  const int32_t clamped = dxca::generated::spatial_ca::clampXactPitchCents(
      static_cast<int32_t>(std::lround(std::clamp(cents, -100000.0f, 100000.0f))));
  return std::pow(2.0f, static_cast<float>(clamped) / 1200.0f);
}

inline float clampXactLinearGain(float gain) noexcept {
  if (!std::isfinite(gain) || gain <= 0.0f) return 0.0f;
  const uint32_t milli = dxca::generated::spatial_ca::clampXactGainMilli(
      static_cast<uint32_t>(std::lround(std::clamp(gain, 0.0f, 1000.0f) * 1000.0f)));
  return static_cast<float>(milli) * 0.001f;
}

inline WaveFormatInfo decodePackedWaveFormat(uint32_t packed,
                                             uint32_t durationSamples = 0u) noexcept {
  const auto g = dxca::generated::wire::decodePackedWaveFormat(packed);
  WaveFormatInfo f{};
  f.codec = static_cast<CodecTag>(g.codec);
  f.channels = static_cast<uint16_t>(g.channels);
  f.sampleRate = static_cast<uint32_t>(g.sampleRate);
  f.bitsPerSample = static_cast<uint16_t>(g.bitsPerSample);
  f.blockAlign = static_cast<uint16_t>(g.blockAlign);
  f.durationSamples = durationSamples;
  return f;
}

inline uint32_t encodePackedWaveFormat(CodecTag codec, uint16_t channels, uint32_t sampleRate,
                                       uint16_t blockAlign, bool is16Bit) noexcept {
  return dxca::generated::wire::encodePackedWaveFormat(static_cast<uint32_t>(codec), channels,
                                                       sampleRate, blockAlign, is16Bit);
}

inline bool parseWaveBank(std::span<const uint8_t> data, ParsedWaveBank& out) {
  out = ParsedWaveBank{};
  if (data.size() < 52u || std::memcmp(data.data(), "WBND", 4u) != 0) {
    return false;
  }
  out.version = readU32Le(data, 4u);
  if (out.version < 40u || out.version > 64u) {
    return false;
  }
  // XACT3 (v42+) inserts headerVersion at offset 8 before 5 segments (each offset+length = 8B).
  const size_t segBase = (out.version >= 42u) ? 12u : 8u;
  if (segBase + 5u * 8u > data.size()) {
    return false;
  }

  const uint32_t bankDataOff = readU32Le(data, segBase + 0u);
  const uint32_t bankDataLen = readU32Le(data, segBase + 4u);
  const uint32_t entryMetaOff = readU32Le(data, segBase + 8u);
  const uint32_t entryMetaLen = readU32Le(data, segBase + 12u);
  // Real XACT WBND layout: segment 2 (+16/+20) is seek tables, segment 3 (+24/+28) is entry names.
  // Fall back to +16/+20 only when segment 3 is empty (legacy compact synthetic fixtures).
  uint32_t entryNamesOff = readU32Le(data, segBase + 24u);
  uint32_t entryNamesLen = readU32Le(data, segBase + 28u);
  if (entryNamesLen == 0u) {
    entryNamesOff = readU32Le(data, segBase + 16u);
    entryNamesLen = readU32Le(data, segBase + 20u);
  }
  const uint32_t waveDataOff = readU32Le(data, segBase + 32u);
  const uint32_t waveDataLen = readU32Le(data, segBase + 36u);

  if (bankDataLen < 80u || static_cast<uint64_t>(bankDataOff) + bankDataLen > data.size() ||
      static_cast<uint64_t>(waveDataOff) + waveDataLen > data.size()) {
    return false;
  }

  const uint32_t bankFlags = readU32Le(data, bankDataOff + 0u);
  const uint32_t entryCount = readU32Le(data, bankDataOff + 4u);
  if (entryCount > dxca::protocol::kWbndMaxEntries) {
    return false;
  }
  out.isStreaming = (bankFlags & 0x00000001u) != 0u;
  out.compactFormat = (bankFlags & 0x00020000u) != 0u;
  out.name = readFixedAscii(data, bankDataOff + 8u, 64u);
  const uint32_t elemMetaSize = readU32Le(data, bankDataOff + 72u);
  const uint32_t elemNameSize = readU32Le(data, bankDataOff + 76u);
  const uint32_t compactFmt = (bankDataLen >= 88u) ? readU32Le(data, bankDataOff + 84u) : 0u;
  const uint32_t wbndMagic = readU32Le(data, 0u);
  if (!dxca::protocol::validateWaveBankHeader(
          wbndMagic, out.version, data.size(), bankDataOff, bankDataLen, entryMetaOff, entryMetaLen,
          waveDataOff, waveDataLen, entryCount, elemMetaSize, out.compactFormat)) {
    return false;
  }

  out.waveDataBaseOffset = waveDataOff;
  out.waveDataLength = waveDataLen;
  out.entries.reserve(entryCount);

  if (out.compactFormat) {
    const WaveFormatInfo fmt = decodePackedWaveFormat(compactFmt);
    for (uint32_t i = 0u; i < entryCount; ++i) {
      const uint32_t packedEntry = readU32Le(data, entryMetaOff + i * 4u);
      const uint32_t relOffset = (packedEntry & 0x001FFFFFu) * 2048u;
      uint32_t nextRelOffset = waveDataLen;
      if (i + 1u < entryCount) {
        const uint32_t nextPacked = readU32Le(data, entryMetaOff + (i + 1u) * 4u);
        nextRelOffset = (nextPacked & 0x001FFFFFu) * 2048u;
      }
      WaveEntry entry{};
      entry.format = fmt;
      entry.playOffset = relOffset;
      entry.playLength = (nextRelOffset > relOffset) ? (nextRelOffset - relOffset) : 0u;
      if (dxca::protocol::validateWaveEntryNameSlice(data.size(), entryNamesOff, entryNamesLen,
                                                     elemNameSize, i)) {
        entry.name = readFixedAscii(
            data, static_cast<size_t>(entryNamesOff) + static_cast<size_t>(i) * elemNameSize,
            elemNameSize);
      }
      out.entries.push_back(std::move(entry));
    }
    return true;
  }

  const uint32_t stride = (elemMetaSize >= 24u) ? elemMetaSize : 24u;

  for (uint32_t i = 0u; i < entryCount; ++i) {
    const size_t eOff = entryMetaOff + static_cast<size_t>(i) * stride;
    const uint32_t flagsAndDur = readU32Le(data, eOff + 0u);
    const uint32_t packedFmt = readU32Le(data, eOff + 4u);
    const uint32_t playOff = readU32Le(data, eOff + 8u);
    const uint32_t playLen = readU32Le(data, eOff + 12u);
    const uint32_t loopOff = readU32Le(data, eOff + 16u);
    const uint32_t loopLen = readU32Le(data, eOff + 20u);

    WaveEntry entry{};
    entry.format = decodePackedWaveFormat(packedFmt, flagsAndDur >> 4u);
    entry.playOffset = playOff;
    entry.playLength = playLen;
    entry.loopStart = loopOff;
    entry.loopLength = loopLen;
    if (dxca::protocol::validateWaveEntryNameSlice(data.size(), entryNamesOff, entryNamesLen,
                                                   elemNameSize, i)) {
      entry.name = readFixedAscii(
          data, static_cast<size_t>(entryNamesOff) + static_cast<size_t>(i) * elemNameSize,
          elemNameSize);
    }
    out.entries.push_back(std::move(entry));
  }
  return true;
}

inline bool decodeWaveEntryPcm16(std::span<const uint8_t> bankBytes, const ParsedWaveBank& bank,
                                 uint32_t entryIdx, std::vector<int16_t>& outPcm16) {
  outPcm16.clear();
  if (entryIdx >= bank.entries.size()) {
    return false;
  }
  const WaveEntry& e = bank.entries[entryIdx];
  if (!dxca::protocol::validateWaveEntrySlice(bankBytes.size(), bank.waveDataBaseOffset,
                                              e.playOffset, e.playLength)) {
    return false;
  }
  const uint64_t absOff = static_cast<uint64_t>(bank.waveDataBaseOffset) + e.playOffset;
  const auto payload = bankBytes.subspan(static_cast<size_t>(absOff), e.playLength);

  if (e.format.codec == CodecTag::Pcm) {
    if (e.format.bitsPerSample == 8u) {
      outPcm16.resize(payload.size());
      for (size_t i = 0u; i < payload.size(); ++i) {
        outPcm16[i] = static_cast<int16_t>((static_cast<int32_t>(payload[i]) - 128) << 8);
      }
      return true;
    }
    const size_t sampleCount = payload.size() / sizeof(int16_t);
    outPcm16.resize(sampleCount);
    for (size_t i = 0u; i < sampleCount; ++i) {
      outPcm16[i] = readI16Le(payload, i * 2u);
    }
    return true;
  }

  if (e.format.codec == CodecTag::Adpcm) {
    dxca::protocol::MsAdpcmConfig cfg{};
    cfg.channels = e.format.channels;
    cfg.blockAlign = e.format.blockAlign;
    if (!dxca::protocol::validateMsAdpcmConfig(cfg.channels, cfg.blockAlign)) {
      return false;
    }
    cfg.samplesPerBlock = static_cast<uint16_t>(
        dxca::protocol::msAdpcmDefaultSamplesPerBlock(cfg.channels, cfg.blockAlign));
    return dxca::protocol::decodeMsAdpcmToS16(payload, cfg, outPcm16);
  }

  return false;
}

inline float xactPackedVolByteToDb(uint8_t v) noexcept {
  if (v == 0u) {
    return -96.0f;
  }
  if (v >= 180u) {
    return 6.0f * (static_cast<float>(v - 180u) / 75.0f);
  }
  const double ratio = static_cast<double>(v) / 180.0;
  return static_cast<float>(std::max(-96.0, 40.0 * std::log10(ratio)));
}

inline bool parseSoundBank(std::span<const uint8_t> data, ParsedSoundBank& out) {
  out = ParsedSoundBank{};
  if (data.size() < 48u) {
    return false;
  }
  const uint32_t magic = readU32Le(data, 0u);
  out.version = readU16Le(data, 6u);
  // Real Microsoft XACT3 packed SDBK header (version >= 43, >= 74 bytes):
  //   simpleCount@19(u16), complexCount@21(u16), wbCount@27(u8), soundCount@28(u16),
  //   simpleCuesOff@34(u32), complexCuesOff@38(u32), cueNamesOff@42(u32),
  //   wbNamesOff@58(u32), soundsOff@62(u32), name@74(64B).
  if (magic == dxca::protocol::kSdbkMagic && out.version >= 43u && data.size() >= 78u) {
    const uint16_t rSimple = readU16Le(data, 19u);
    const uint16_t rComplex = readU16Le(data, 21u);
    const uint8_t rWbCount = data[27u];
    const uint32_t rSimpleOff = readU32Le(data, 34u);
    const uint32_t rComplexOff = readU32Le(data, 38u);
    const uint32_t rCueNamesOff = readU32Le(data, 42u);
    const uint32_t rWbNamesOff = readU32Le(data, 58u);
    const bool looksRealPacked =
        (rSimple > 0u || rComplex > 0u || rWbCount > 0u) &&
        dxca::protocol::validateSoundBankHeader(magic, out.version, data.size(), rSimple,
                                                rComplex) &&
        (rSimple == 0u || (rSimpleOff >= 74u && dxca::protocol::validateTableEntrySlice(
                                                    data.size(), rSimpleOff, rSimple - 1u, 5u))) &&
        (rComplex == 0u ||
         (rComplexOff >= 74u &&
          dxca::protocol::validateTableEntrySlice(data.size(), rComplexOff, rComplex - 1u, 15u))) &&
        (rWbCount == 0u ||
         (rWbNamesOff >= 74u &&
          dxca::protocol::validateTableEntrySlice(data.size(), rWbNamesOff, rWbCount - 1u, 64u)));
    if (looksRealPacked) {
      out.name = readFixedAscii(data, 74u, std::min<size_t>(64u, data.size() - 74u));
      for (uint32_t i = 0u; i < rWbCount; ++i) {
        if (!dxca::protocol::validateTableEntrySlice(data.size(), rWbNamesOff, i, 64u)) break;
        const size_t off = static_cast<size_t>(rWbNamesOff) + static_cast<size_t>(i) * 64u;
        out.waveBankNames.push_back(readFixedAscii(data, off, 64u));
      }
      auto parseRealSoundEntry = [&](uint32_t soundOff, ParsedCue& cue, uint8_t wMin,
                                     uint8_t wMax) {
        if (static_cast<uint64_t>(soundOff) + 9u > data.size()) {
          return;
        }
        const uint8_t sFlags = data[soundOff + 0u];
        cue.category = readU16Le(data, soundOff + 1u);
        cue.volumeDb = xactPackedVolByteToDb(data[soundOff + 3u]);
        cue.pitchCents = static_cast<float>(readI16Le(data, soundOff + 4u));
        if ((sFlags & 0x01u) == 0u) {
          if (static_cast<uint64_t>(soundOff) + 12u <= data.size()) {
            SoundVariation var{};
            var.waveIndex = readU16Le(data, soundOff + 9u);
            var.waveBankIndex = data[soundOff + 11u];
            var.weightMin = wMin;
            var.weightMax = wMax;
            cue.variations.push_back(var);
          }
          return;
        }
        // Complex sound: u8 numClips at +9, optional RPC/DSP sub-blocks, then 9-byte clip entries.
        if (static_cast<uint64_t>(soundOff) + 10u > data.size()) {
          return;
        }
        const uint8_t numClips = data[soundOff + 9u];
        size_t cur = static_cast<size_t>(soundOff) + 10u;
        if ((sFlags & 0x0Eu) != 0u) {
          if (cur + 2u > data.size()) return;
          const uint16_t rpcBlockLen = readU16Le(data, cur);
          cur += std::max<size_t>(2u, rpcBlockLen);
        }
        if ((sFlags & 0x10u) != 0u) {
          if (cur + 2u > data.size()) return;
          const uint16_t dspBlockLen = readU16Le(data, cur);
          cur += std::max<size_t>(2u, dspBlockLen);
        }
        for (uint8_t c = 0u; c < numClips && cur + 9u <= data.size(); ++c) {
          const uint32_t eventsOff = readU32Le(data, cur + 1u);
          cur += 9u;
          if (static_cast<uint64_t>(eventsOff) + 1u > data.size()) continue;
          const uint8_t numEvents = data[eventsOff];
          size_t evCur = static_cast<size_t>(eventsOff) + 1u;
          for (uint8_t e = 0u; e < numEvents && evCur + 6u <= data.size(); ++e) {
            const uint32_t evInfo = readU32Le(data, evCur);
            const uint8_t evType = static_cast<uint8_t>(evInfo & 0x1Fu);
            evCur += 6u;  // u32 eventInfo + u16 randomOffset
            if (evType == 1u) {
              // PlayWave: u8 flags, u16 waveIndex, u8 waveBankIndex, u8 loopCount, u16 pos, u16 angle
              if (evCur + 9u > data.size()) break;
              SoundVariation var{};
              var.waveIndex = readU16Le(data, evCur + 1u);
              var.waveBankIndex = data[evCur + 3u];
              var.weightMin = wMin;
              var.weightMax = wMax;
              cue.variations.push_back(var);
              evCur += 9u;
            } else if (evType == 4u || evType == 6u) {
              // PlayWaveVariation: u8 flags, u8 loopCount, u16 pos, u16 angle, u16 numVars, u16 varFlags, entries...
              if (evCur + 10u > data.size()) break;
              const uint16_t nVars = readU16Le(data, evCur + 6u);
              const uint16_t vFlags = readU16Le(data, evCur + 8u);
              const uint8_t vType = static_cast<uint8_t>((vFlags >> 3u) & 0x07u);
              evCur += 10u;
              const size_t stride = (vType == 2u) ? 3u : 5u;
              for (uint16_t vi = 0u; vi < nVars && vi < 256u && evCur + stride <= data.size();
                   ++vi) {
                SoundVariation var{};
                var.waveIndex = readU16Le(data, evCur + 0u);
                var.waveBankIndex = data[evCur + 2u];
                if (stride >= 5u) {
                  var.weightMin = data[evCur + 3u];
                  var.weightMax = data[evCur + 4u];
                }
                cue.variations.push_back(var);
                evCur += stride;
              }
            } else {
              break;
            }
          }
        }
      };
      auto parseRealVariationTable = [&](uint32_t varOff, ParsedCue& cue) {
        if (static_cast<uint64_t>(varOff) + 8u > data.size()) {
          return;
        }
        const uint16_t nEntries = readU16Le(data, varOff + 0u);
        const uint16_t vFlags = readU16Le(data, varOff + 2u);
        const uint8_t tableType = static_cast<uint8_t>((vFlags >> 3u) & 0x07u);
        size_t cur = static_cast<size_t>(varOff) + 8u;
        for (uint16_t vi = 0u; vi < nEntries && vi < 256u; ++vi) {
          if (tableType == 0u) {
            if (cur + 5u > data.size()) break;
            SoundVariation var{};
            var.waveIndex = readU16Le(data, cur + 0u);
            var.waveBankIndex = data[cur + 2u];
            var.weightMin = data[cur + 3u];
            var.weightMax = data[cur + 4u];
            cue.variations.push_back(var);
            cur += 5u;
          } else if (tableType == 1u) {
            if (cur + 6u > data.size()) break;
            const uint32_t sndOff = readU32Le(data, cur + 0u);
            parseRealSoundEntry(sndOff, cue, data[cur + 4u], data[cur + 5u]);
            cur += 6u;
          } else if (tableType == 2u) {
            if (cur + 3u > data.size()) break;
            SoundVariation var{};
            var.waveIndex = readU16Le(data, cur + 0u);
            var.waveBankIndex = data[cur + 2u];
            cue.variations.push_back(var);
            cur += 3u;
          } else if (tableType == 3u) {
            if (cur + 12u > data.size()) break;
            const uint32_t sndOff = readU32Le(data, cur + 0u);
            parseRealSoundEntry(sndOff, cue, 0u, 255u);
            cur += 12u;
          } else if (tableType == 4u) {
            if (cur + 4u > data.size()) break;
            const uint32_t sndOff = readU32Le(data, cur + 0u);
            parseRealSoundEntry(sndOff, cue, 0u, 255u);
            cur += 4u;
          } else {
            break;
          }
        }
      };
      for (uint16_t i = 0u; i < rSimple; ++i) {
        if (!dxca::protocol::validateTableEntrySlice(data.size(), rSimpleOff, i, 5u)) break;
        const size_t off = static_cast<size_t>(rSimpleOff) + static_cast<size_t>(i) * 5u;
        const uint32_t soundOff = readU32Le(data, off + 1u);
        ParsedCue cue{};
        cue.isComplex = false;
        parseRealSoundEntry(soundOff, cue, 0u, 255u);
        out.cues.push_back(std::move(cue));
      }
      for (uint16_t i = 0u; i < rComplex; ++i) {
        if (!dxca::protocol::validateTableEntrySlice(data.size(), rComplexOff, i, 15u)) break;
        const size_t off = static_cast<size_t>(rComplexOff) + static_cast<size_t>(i) * 15u;
        const uint8_t cFlags = data[off + 0u];
        const uint32_t targetOff = readU32Le(data, off + 1u);
        ParsedCue cue{};
        cue.isComplex = true;
        cue.maxInstances = data[off + 9u];
        if ((cFlags & 0x04u) != 0u) {
          parseRealSoundEntry(targetOff, cue, 0u, 255u);
        } else {
          parseRealVariationTable(targetOff, cue);
        }
        out.cues.push_back(std::move(cue));
      }
      size_t nameCursor = rCueNamesOff;
      for (size_t i = 0u; i < out.cues.size() && nameCursor < data.size(); ++i) {
        out.cues[i].name = readNullTerminatedAscii(data, nameCursor, 64u);
        while (nameCursor < data.size() && data[nameCursor] != 0u)
          ++nameCursor;
        if (nameCursor < data.size()) ++nameCursor;
      }
      return true;
    }
  }

  const uint16_t simpleCount = readU16Le(data, 18u);
  const uint16_t complexCount = readU16Le(data, 20u);
  const uint8_t wbCount = data[24u];
  const uint16_t soundCount = readU16Le(data, 26u);
  if (!dxca::protocol::validateSoundBankHeader(magic, out.version, data.size(), simpleCount,
                                               complexCount)) {
    return false;
  }

  const uint32_t simpleCuesOff = readU32Le(data, 28u);
  const uint32_t complexCuesOff = readU32Le(data, 32u);
  const uint32_t cueNamesOff = readU32Le(data, 36u);
  const uint32_t wbNamesOff = readU32Le(data, 40u);
  out.name = readFixedAscii(data, 44u, std::min<size_t>(64u, data.size() - 44u));

  // Parse wavebank name entries (64 bytes each).
  for (uint32_t i = 0u; i < wbCount; ++i) {
    if (!dxca::protocol::validateTableEntrySlice(data.size(), wbNamesOff, i, 64u)) break;
    const size_t off = static_cast<size_t>(wbNamesOff) + static_cast<size_t>(i) * 64u;
    out.waveBankNames.push_back(readFixedAscii(data, off, 64u));
  }

  // Parse simple cues (12 bytes: u32 soundOrWavePacked: u16 waveIdx, u8 wbIdx, u8 flags, u16 cat, i16 volCentiDb, i16 pitchCents, u8 maxInst, u8 pad).
  for (uint16_t i = 0u; i < simpleCount; ++i) {
    if (!dxca::protocol::validateTableEntrySlice(data.size(), simpleCuesOff, i, 12u)) break;
    const size_t off = static_cast<size_t>(simpleCuesOff) + static_cast<size_t>(i) * 12u;
    ParsedCue cue{};
    cue.isComplex = false;
    SoundVariation var{};
    var.waveIndex = readU16Le(data, off + 0u);
    var.waveBankIndex = data[off + 2u];
    cue.category = readU16Le(data, off + 4u);
    cue.volumeDb = static_cast<float>(readI16Le(data, off + 6u)) * 0.01f;
    cue.pitchCents = static_cast<float>(readI16Le(data, off + 8u));
    cue.maxInstances = data[off + 10u];
    cue.variations.push_back(var);
    out.cues.push_back(std::move(cue));
  }

  // Parse complex cues (16 bytes header + inline variation table offset).
  for (uint16_t i = 0u; i < complexCount; ++i) {
    if (!dxca::protocol::validateTableEntrySlice(data.size(), complexCuesOff, i, 16u)) break;
    const size_t off = static_cast<size_t>(complexCuesOff) + static_cast<size_t>(i) * 16u;
    ParsedCue cue{};
    cue.isComplex = true;
    const uint16_t varCount = readU16Le(data, off + 0u);
    cue.category = readU16Le(data, off + 2u);
    cue.volumeDb = static_cast<float>(readI16Le(data, off + 4u)) * 0.01f;
    cue.pitchCents = static_cast<float>(readI16Le(data, off + 6u));
    cue.maxInstances = data[off + 8u];
    const uint32_t varOff = readU32Le(data, off + 12u);
    for (uint16_t v = 0u; v < varCount && v < 256u; ++v) {
      if (!dxca::protocol::validateTableEntrySlice(data.size(), varOff, v, 6u)) break;
      const size_t vOff = static_cast<size_t>(varOff) + static_cast<size_t>(v) * 6u;
      SoundVariation var{};
      var.waveIndex = readU16Le(data, vOff + 0u);
      var.waveBankIndex = data[vOff + 2u];
      var.weightMin = data[vOff + 4u];
      var.weightMax = data[vOff + 5u];
      cue.variations.push_back(var);
    }
    out.cues.push_back(std::move(cue));
  }

  // Bind cue names from packed zero-terminated table when present.
  size_t nameCursor = cueNamesOff;
  for (size_t i = 0u; i < out.cues.size() && nameCursor < data.size(); ++i) {
    out.cues[i].name = readNullTerminatedAscii(data, nameCursor, 64u);
    while (nameCursor < data.size() && data[nameCursor] != 0u) {
      ++nameCursor;
    }
    if (nameCursor < data.size()) {
      ++nameCursor;
    }
  }
  (void)soundCount;
  return true;
}

inline bool parseGlobalSettings(std::span<const uint8_t> data, ParsedGlobalSettings& out) {
  out = ParsedGlobalSettings{};
  if (data.size() < 32u) {
    return false;
  }
  const uint32_t magic = readU32Le(data, 0u);
  out.version = readU16Le(data, 6u);
  // Real Microsoft XACT3 packed XGSF header (tool version >= 42, >= 69 bytes):
  //   crc@8(u16), lastModified@10(u64), platform@18(u8), catCount@19(u16), varCount@21(u16),
  //   rpcCount@27(u16), catsOff@33(u32), varsOff@37(u32), catNamesOff@57(u32),
  //   varNamesOff@61(u32), rpcsOff@65(u32). Category entry stride = 10B, steal = flags >> 3.
  if (magic == dxca::protocol::kXgsfMagic && out.version >= 42u && data.size() >= 69u) {
    const uint16_t rCats = readU16Le(data, 19u);
    const uint16_t rVars = readU16Le(data, 21u);
    const uint16_t rRpcs = readU16Le(data, 27u);
    const uint32_t rCatsOff = readU32Le(data, 33u);
    const uint32_t rVarsOff = readU32Le(data, 37u);
    const uint32_t rCatNamesOff = readU32Le(data, 57u);
    const uint32_t rVarNamesOff = readU32Le(data, 61u);
    const uint32_t rRpcsOff = readU32Le(data, 65u);
    const bool looksRealPacked =
        (rCats > 0u || rVars > 0u) &&
        dxca::protocol::validateGlobalSettingsHeader(magic, out.version, data.size(), rCats, rVars,
                                                     rRpcs) &&
        (rCats == 0u || (rCatsOff >= 69u && dxca::protocol::validateTableEntrySlice(
                                                data.size(), rCatsOff, rCats - 1u, 10u))) &&
        (rVars == 0u || (rVarsOff >= 69u && dxca::protocol::validateTableEntrySlice(
                                                data.size(), rVarsOff, rVars - 1u, 13u)));
    if (looksRealPacked) {
      out.isRealPacked = true;
      for (uint16_t i = 0u; i < rCats; ++i) {
        if (!dxca::protocol::validateTableEntrySlice(data.size(), rCatsOff, i, 10u)) break;
        const size_t off = static_cast<size_t>(rCatsOff) + static_cast<size_t>(i) * 10u;
        XgsCategory c{};
        c.maxInstances = data[off + 0u];
        c.fadeInMs = readU16Le(data, off + 1u);
        c.fadeOutMs = readU16Le(data, off + 3u);
        c.stealPolicy =
            static_cast<StealPolicy>(std::min<uint8_t>((data[off + 5u] >> 3u) & 0x07u, 4u));
        c.volumeDb = xactPackedVolByteToDb(data[off + 8u]);
        out.categories.push_back(std::move(c));
      }
      for (uint16_t i = 0u; i < rVars; ++i) {
        if (!dxca::protocol::validateTableEntrySlice(data.size(), rVarsOff, i, 13u)) break;
        const size_t off = static_cast<size_t>(rVarsOff) + static_cast<size_t>(i) * 13u;
        XgsVariable v{};
        v.flags = data[off + 0u];
        v.initValue = readF32Le(data, off + 1u);
        v.minValue = readF32Le(data, off + 5u);
        v.maxValue = readF32Le(data, off + 9u);
        out.variables.push_back(std::move(v));
      }
      if (rRpcs > 0u && rRpcsOff >= 69u && rRpcsOff < data.size()) {
        size_t rpcCur = rRpcsOff;
        for (uint16_t i = 0u; i < rRpcs && rpcCur + 5u <= data.size(); ++i) {
          RpcCurve curve{};
          curve.variableIndex = readU16Le(data, rpcCur + 0u);
          const uint8_t ptCount = data[rpcCur + 2u];
          curve.property =
              static_cast<uint8_t>(std::min<uint16_t>(readU16Le(data, rpcCur + 3u), 3u));
          rpcCur += 5u;
          for (uint8_t p = 0u; p < ptCount && rpcCur + 9u <= data.size(); ++p) {
            RpcPoint pt{};
            pt.x = readF32Le(data, rpcCur + 0u);
            pt.y = readF32Le(data, rpcCur + 4u);
            pt.type = static_cast<RpcCurveType>(std::min<uint8_t>(data[rpcCur + 8u], 3u));
            curve.points.push_back(pt);
            rpcCur += 9u;
          }
          out.rpcCurves.push_back(std::move(curve));
        }
      }
      size_t cnCur = rCatNamesOff;
      for (auto& c : out.categories) {
        if (cnCur >= data.size()) break;
        c.name = readNullTerminatedAscii(data, cnCur, 64u);
        while (cnCur < data.size() && data[cnCur] != 0u)
          ++cnCur;
        if (cnCur < data.size()) ++cnCur;
      }
      size_t vnCur = rVarNamesOff;
      for (auto& v : out.variables) {
        if (vnCur >= data.size()) break;
        v.name = readNullTerminatedAscii(data, vnCur, 64u);
        while (vnCur < data.size() && data[vnCur] != 0u)
          ++vnCur;
        if (vnCur < data.size()) ++vnCur;
      }
      return true;
    }
  }

  const uint16_t catCount = readU16Le(data, 8u);
  const uint16_t varCount = readU16Le(data, 10u);
  const uint16_t rpcCount = readU16Le(data, 12u);
  if (!dxca::protocol::validateGlobalSettingsHeader(magic, out.version, data.size(), catCount,
                                                    varCount, rpcCount)) {
    return false;
  }
  const uint32_t catsOff = readU32Le(data, 16u);
  const uint32_t varsOff = readU32Le(data, 20u);
  const uint32_t rpcsOff = readU32Le(data, 24u);
  const uint32_t namesOff = readU32Le(data, 28u);

  for (uint16_t i = 0u; i < catCount; ++i) {
    if (!dxca::protocol::validateTableEntrySlice(data.size(), catsOff, i, 12u)) break;
    const size_t off = static_cast<size_t>(catsOff) + static_cast<size_t>(i) * 12u;
    XgsCategory c{};
    c.maxInstances = data[off + 0u];
    c.stealPolicy = static_cast<StealPolicy>(std::min<uint8_t>(data[off + 1u], 4u));
    c.fadeInMs = readU16Le(data, off + 2u);
    c.fadeOutMs = readU16Le(data, off + 4u);
    c.volumeDb = static_cast<float>(readI16Le(data, off + 6u)) * 0.01f;
    out.categories.push_back(std::move(c));
  }

  for (uint16_t i = 0u; i < varCount; ++i) {
    if (!dxca::protocol::validateTableEntrySlice(data.size(), varsOff, i, 16u)) break;
    const size_t off = static_cast<size_t>(varsOff) + static_cast<size_t>(i) * 16u;
    XgsVariable v{};
    v.flags = data[off + 0u];
    v.initValue = readF32Le(data, off + 4u);
    v.minValue = readF32Le(data, off + 8u);
    v.maxValue = readF32Le(data, off + 12u);
    out.variables.push_back(std::move(v));
  }

  for (uint16_t i = 0u; i < rpcCount; ++i) {
    if (!dxca::protocol::validateTableEntrySlice(data.size(), rpcsOff, i, 8u)) break;
    const size_t off = static_cast<size_t>(rpcsOff) + static_cast<size_t>(i) * 8u;
    RpcCurve r{};
    r.variableIndex = readU16Le(data, off + 0u);
    r.property = data[off + 2u];
    const uint8_t ptCount = data[off + 3u];
    const uint32_t ptsOff = readU32Le(data, off + 4u);
    for (uint8_t p = 0u; p < ptCount && p < 64u; ++p) {
      if (!dxca::protocol::validateTableEntrySlice(data.size(), ptsOff, p, 12u)) break;
      const size_t pOff = static_cast<size_t>(ptsOff) + static_cast<size_t>(p) * 12u;
      RpcPoint pt{};
      pt.x = readF32Le(data, pOff + 0u);
      pt.y = readF32Le(data, pOff + 4u);
      pt.type = static_cast<RpcCurveType>(std::min<uint8_t>(data[pOff + 8u], 3u));
      r.points.push_back(pt);
    }
    out.rpcCurves.push_back(std::move(r));
  }

  size_t nameCursor = namesOff;
  auto advancePastNul = [&](size_t& cur) {
    while (cur < data.size() && data[cur] != 0u) {
      ++cur;
    }
    if (cur < data.size()) {
      ++cur;
    }
  };
  for (auto& c : out.categories) {
    if (nameCursor >= data.size()) break;
    c.name = readNullTerminatedAscii(data, nameCursor, 64u);
    advancePastNul(nameCursor);
  }
  for (auto& v : out.variables) {
    if (nameCursor >= data.size()) break;
    v.name = readNullTerminatedAscii(data, nameCursor, 64u);
    advancePastNul(nameCursor);
  }
  return true;
}

inline float evaluateRpcCurve(const RpcCurve& curve, float varValue) noexcept {
  if (curve.points.empty()) {
    return 0.0f;
  }
  if (varValue <= curve.points.front().x) {
    return curve.points.front().y;
  }
  for (size_t i = 1u; i < curve.points.size(); ++i) {
    const RpcPoint& a = curve.points[i - 1u];
    const RpcPoint& b = curve.points[i];
    if (varValue <= b.x || i + 1u == curve.points.size()) {
      const float dx = b.x - a.x;
      if (std::fabs(dx) < 1.0e-6f) {
        return b.y;
      }
      float t = std::clamp((varValue - a.x) / dx, 0.0f, 1.0f);
      if (a.type == RpcCurveType::Fast) {
        t = std::sqrt(t);
      } else if (a.type == RpcCurveType::Slow) {
        t = t * t;
      } else if (a.type == RpcCurveType::SinCos) {
        t = 0.5f - 0.5f * std::cos(t * 3.14159265f);
      }
      return a.y + (b.y - a.y) * t;
    }
  }
  return curve.points.back().y;
}

struct CategorySlotState {
  uint32_t cueInstanceId = 0u;
  float gainLinear = 1.0f;
  uint64_t startSeq = 0u;
};

struct CategoryAcquireResult {
  bool allowed = true;
  uint32_t stolenCueId = 0u;
};

inline CategoryAcquireResult acquireCategorySlot(std::vector<CategorySlotState>& active,
                                                 uint8_t maxInstances, StealPolicy policy,
                                                 uint32_t newCueId, float newGainLinear,
                                                 uint64_t startSeq) {
  const bool canSteal = (policy != StealPolicy::FailToPlay && policy != StealPolicy::Queue);
  const auto plan = dxca::generated::frontend_math::acquireCategoryCount(
      static_cast<uint32_t>(active.size()), maxInstances, canSteal);
  if (!plan.allowed) {
    return {false, 0u};
  }
  if (!plan.shouldSteal) {
    active.push_back({newCueId, newGainLinear, startSeq});
    return {true, 0u};
  }
  size_t victimIdx = 0u;
  if (policy == StealPolicy::ReplaceQuietest) {
    for (size_t i = 1u; i < active.size(); ++i) {
      if (active[i].gainLinear < active[victimIdx].gainLinear) {
        victimIdx = i;
      }
    }
  } else {
    for (size_t i = 1u; i < active.size(); ++i) {
      if (active[i].startSeq < active[victimIdx].startSeq) {
        victimIdx = i;
      }
    }
  }
  const uint32_t victimId = active[victimIdx].cueInstanceId;
  active[victimIdx] = {newCueId, newGainLinear, startSeq};
  return {true, victimId};
}

}  // namespace dxca::xact
