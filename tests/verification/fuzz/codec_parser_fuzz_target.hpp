// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once

#include "dmusic/dmusic_core.hpp"
#include "dxca/config/config_parser.hpp"
#include "dxca/dsp/mixer_rt.hpp"
#include "dxca/protocol/wire_validate.hpp"
#include "sapi/sapi_core.hpp"
#include "xact/xact_core.hpp"
#include "xaudio2/xaudio2_math.hpp"
#include "xaudio2/xwma_decoder.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace dxca::fuzz {

struct FuzzCounters {
  uint64_t wbndOk = 0u;
  uint64_t wbndReject = 0u;
  uint64_t sdbkOk = 0u;
  uint64_t sdbkReject = 0u;
  uint64_t xgsfOk = 0u;
  uint64_t xgsfReject = 0u;
  uint64_t dmusOk = 0u;
  uint64_t dmusReject = 0u;
  uint64_t adpcmOk = 0u;
  uint64_t adpcmReject = 0u;
  uint64_t xwmaOk = 0u;
  uint64_t xwmaReject = 0u;
  uint64_t pcmOk = 0u;
  uint64_t pcmReject = 0u;
  uint64_t sapiRuns = 0u;
  uint64_t configRuns = 0u;
  uint64_t ringRuns = 0u;
};

inline uint16_t readU16Le(const uint8_t* p) noexcept {
  return static_cast<uint16_t>(p[0]) | (static_cast<uint16_t>(p[1]) << 8u);
}

inline uint32_t readU32Le(const uint8_t* p) noexcept {
  return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8u) |
         (static_cast<uint32_t>(p[2]) << 16u) | (static_cast<uint32_t>(p[3]) << 24u);
}

inline bool runCodecParserFuzzInput(const uint8_t* data,
                                    size_t size,
                                    FuzzCounters* counters = nullptr) {
  if (!data || size == 0u) {
    return true;
  }
  const uint8_t selector = data[0] % 10u;
  const std::span<const uint8_t> payload(data + 1u, size - 1u);

  switch (selector) {
    case 0u: {  // XACT WaveBank + bounded decode of up to 2 entries
      dxca::xact::ParsedWaveBank bank{};
      if (dxca::xact::parseWaveBank(payload, bank)) {
        if (counters) ++counters->wbndOk;
        const size_t limit = std::min<size_t>(bank.entries.size(), 2u);
        std::vector<int16_t> pcm;
        for (size_t i = 0u; i < limit; ++i) {
          if (bank.entries[i].playLength <= 65536u) {
            (void)dxca::xact::decodeWaveEntryPcm16(payload, bank, static_cast<uint32_t>(i), pcm);
          }
        }
      } else {
        if (counters) ++counters->wbndReject;
      }
      return true;
    }

    case 1u: {  // XACT SoundBank
      dxca::xact::ParsedSoundBank sdbk{};
      if (dxca::xact::parseSoundBank(payload, sdbk)) {
        if (counters) ++counters->sdbkOk;
      } else {
        if (counters) ++counters->sdbkReject;
      }
      return true;
    }

    case 2u: {  // XACT GlobalSettings (XGSF)
      dxca::xact::ParsedGlobalSettings xgs{};
      if (dxca::xact::parseGlobalSettings(payload, xgs)) {
        if (counters) ++counters->xgsfOk;
      } else {
        if (counters) ++counters->xgsfReject;
      }
      return true;
    }

    case 3u: {  // DirectMusic SMF / RIFF DMSG / WAVE / DLS + bounded timeline advance
      dxca::dmusic::DmusSegmentData seg{};
      if (dxca::dmusic::parseSegmentContent(payload, seg)) {
        if (counters) ++counters->dmusOk;
        dxca::dmusic::DmusTimelinePlayer player;
        player.load(&seg, 2u);
        uint64_t emitted = 0u;
        for (uint64_t t = 0u; t < 16u; ++t) {
          player.advanceTo(t * 10000ull, [&](const dxca::dmusic::DmusMidiEvent&) { ++emitted; });
        }
        (void)emitted;
      } else {
        if (counters) ++counters->dmusReject;
      }
      return true;
    }

    case 4u: {  // XAudio2 MS-ADPCM & IMA-ADPCM
      if (payload.size() < 6u) {
        if (counters) ++counters->adpcmReject;
        return true;
      }
      const uint16_t ch = static_cast<uint16_t>(payload[0] % 4u);
      const uint16_t blockAlign = readU16Le(payload.data() + 1u);
      const uint16_t spb = std::min<uint16_t>(readU16Le(payload.data() + 3u), 2048u);
      const bool useIma = (payload[5] & 1u) != 0u;
      const auto stream = payload.subspan(6u);
      std::vector<int16_t> out;
      bool ok = false;
      if (useIma) {
        dxca::xaudio2::ImaAdpcmConfig cfg{};
        cfg.channels = ch;
        cfg.blockAlign = std::min<uint16_t>(blockAlign, 512u);
        cfg.samplesPerBlock = spb;
        ok = dxca::xaudio2::decodeImaAdpcmToS16(stream, cfg, out);
      } else {
        dxca::xaudio2::MsAdpcmConfig cfg{};
        cfg.channels = ch;
        cfg.blockAlign = std::min<uint16_t>(blockAlign, 512u);
        cfg.samplesPerBlock = spb;
        ok = dxca::xaudio2::decodeMsAdpcmToS16(stream, cfg, out);
      }
      if (counters) {
        if (ok) ++counters->adpcmOk;
        else ++counters->adpcmReject;
      }
      return true;
    }

    case 5u: {  // XAudio2 xWMA WAVEFORMATEX + buffer validator
      if (payload.size() < 16u) {
        if (counters) ++counters->xwmaReject;
        return true;
      }
      const uint16_t tag = readU16Le(payload.data() + 0u);
      const uint16_t ch = readU16Le(payload.data() + 2u);
      const uint32_t sr = readU32Le(payload.data() + 4u);
      const uint32_t avgBps = readU32Le(payload.data() + 8u);
      const uint16_t blk = readU16Le(payload.data() + 12u);
      const uint16_t bps = readU16Le(payload.data() + 14u);
      const auto extra = payload.subspan(16u);
      dxca::xaudio2::XwmaFormatConfig cfg{};
      if (dxca::xaudio2::parseXwmaWaveFormatRaw(tag, ch, sr, avgBps, blk, bps, extra, cfg)) {
        if (counters) ++counters->xwmaOk;
        std::array<uint32_t, 8u> cum{};
        const uint32_t pktCount = std::min<uint32_t>(static_cast<uint32_t>(extra.size() / 4u), 8u);
        for (uint32_t i = 0u; i < pktCount; ++i) {
          cum[i] = readU32Le(extra.data() + i * 4u);
        }
        dxca::xaudio2::XwmaBufferMeta meta{};
        meta.decodedPacketCumulativeBytes = pktCount > 0u ? cum.data() : nullptr;
        meta.packetCount = pktCount;
        uint32_t expectedBytes = 0u;
        (void)dxca::xaudio2::validateXwmaBuffer(
            &meta, static_cast<uint32_t>(extra.size()), cfg.blockAlign, &expectedBytes);
      } else {
        if (counters) ++counters->xwmaReject;
      }
      return true;
    }

    case 6u: {  // MixerRt decodePcmToFloat (must never emit NaN/Inf)
      if (payload.size() < 2u) {
        if (counters) ++counters->pcmReject;
        return true;
      }
      const uint32_t fmt = payload[0] % 30u;  // Includes invalid formats 0 and 26..29.
      const auto pcm = payload.subspan(1u);
      uint32_t outCh = 0u, outFrames = 0u, outBpf = 0u;
      if (dxca::dsp::computeDecodedLayout(fmt, static_cast<uint32_t>(pcm.size()), &outCh,
                                          &outFrames, &outBpf)) {
        const uint64_t needFloats = static_cast<uint64_t>(outFrames) * outCh;
        if (needFloats <= 65536u) {
          std::vector<float> out(static_cast<size_t>(std::max<uint64_t>(needFloats, 1u)), 0.0f);
          if (dxca::dsp::decodePcmToFloat(pcm.data(), static_cast<uint32_t>(pcm.size()), fmt,
                                          out.data(), static_cast<uint32_t>(out.size()))) {
            if (counters) ++counters->pcmOk;
            for (size_t i = 0u; i < needFloats; ++i) {
              if (!std::isfinite(out[i])) {
                std::fprintf(stderr, "codec_parser_fuzz_target: non-finite PCM fmt=%u idx=%zu\n",
                             fmt, i);
                std::abort();
              }
            }
          } else {
            if (counters) ++counters->pcmReject;
          }
        }
      } else {
        if (counters) ++counters->pcmReject;
      }
      return true;
    }

    case 7u: {  // SAPI XML markup + UTF-8/UTF-16 round-trip
      const uint32_t flags = payload.size() >= 1u ? static_cast<uint32_t>(payload[0]) : 0u;
      const auto textBytes = payload.size() >= 1u ? payload.subspan(1u) : payload;
      const std::string_view sv(reinterpret_cast<const char*>(textBytes.data()), textBytes.size());
      dxca::sapi::SapiParseContext ctx{};
      (void)dxca::sapi::parseSapiMarkup(sv, flags, ctx);
      const std::u16string u16 = dxca::sapi::utf8ToUtf16(sv);
      (void)dxca::sapi::utf16ToUtf8(u16);
      if (counters) ++counters->sapiRuns;
      return true;
    }

    case 8u: {  // dxca.conf INI parser
      const std::string_view sv(reinterpret_cast<const char*>(payload.data()), payload.size());
      dxca::config::ResolvedConfig cfg{};
      dxca::config::parseIniString(sv, "game.exe", cfg);
      if (counters) ++counters->configRuns;
      return true;
    }

    default: {  // ControlRing planner / drain state machine
      if (payload.size() < 12u) {
        if (counters) ++counters->ringRuns;
        return true;
      }
      const uint32_t cap = readU32Le(payload.data() + 0u) & 0x0FFFu;
      const uint64_t rOff = readU16Le(payload.data() + 4u);
      const uint64_t wOff = rOff + readU16Le(payload.data() + 6u);
      const uint32_t pktLen = readU32Le(payload.data() + 8u) & 0x0FFFu;
      const auto wr = dxca::protocol::planPeControlWrite(cap, rOff, wOff, pktLen);
      const auto dr = dxca::protocol::stepControlRingDrain(cap, rOff, wOff, pktLen);
      if (wr.ok && wr.nextWrite < wOff) {
        std::abort();
      }
      if (dr.nextRead < rOff || dr.nextRead > wOff) {
        std::abort();
      }
      if (counters) ++counters->ringRuns;
      return true;
    }
  }
}

}  // namespace dxca::fuzz
