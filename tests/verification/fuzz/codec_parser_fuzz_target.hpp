// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once

#include "avrt_policy.hpp"
#include "dmusic_core.hpp"
#include "dsound_math.hpp"
#include "config/config_parser.hpp"
#include "dsp/hrtf_hrir.hpp"
#include "dsp/mixer_rt.hpp"
#include "generated/peripheral_guards.generated.hpp"
#include "generated/system_guards.generated.hpp"
#include "generated/wasapi_guards.generated.hpp"
#include "generated/xa2_guards.generated.hpp"
#include "protocol/wire_validate.hpp"
#include "runtime/hrir_loader.hpp"
#include "openal_math.hpp"
#include "sapi_core.hpp"
#include "wasapi_math.hpp"
#include "xact_core.hpp"
#include "xaudio2_math.hpp"
#include "xwma_decoder.hpp"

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
  uint64_t hrirOk = 0u;
  uint64_t hrirReject = 0u;
  uint64_t x3dRuns = 0u;
  uint64_t avrtRuns = 0u;
  uint64_t dsoundOalRuns = 0u;
  uint64_t guardsRuns = 0u;
  uint64_t mixerRuns = 0u;
};

inline uint16_t readU16Le(const uint8_t* p) noexcept {
  return static_cast<uint16_t>(p[0]) | (static_cast<uint16_t>(p[1]) << 8u);
}

inline uint32_t readU32Le(const uint8_t* p) noexcept {
  return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8u) |
         (static_cast<uint32_t>(p[2]) << 16u) | (static_cast<uint32_t>(p[3]) << 24u);
}

inline float readF32Le(const uint8_t* p) noexcept {
  const uint32_t u = readU32Le(p);
  float f = 0.0f;
  std::memcpy(&f, &u, sizeof(f));
  return f;
}

inline void fuzzAbort(const char* tag) {
  std::fprintf(stderr, "codec_parser_fuzz_target FAIL: %s\n", tag);
  std::abort();
}

inline bool runCodecParserFuzzInput(const uint8_t* data, size_t size,
                                    FuzzCounters* counters = nullptr) {
  if (!data || size == 0u) {
    return true;
  }
  const uint8_t selector = data[0] % 16u;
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
        if (ok)
          ++counters->adpcmOk;
        else
          ++counters->adpcmReject;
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
        if (dxca::xaudio2::validateXwmaBuffer(&meta, static_cast<uint32_t>(extra.size()),
                                              cfg.blockAlign, &expectedBytes)) {
          if (expectedBytes > dxca::xaudio2::kMaxXwmaDecodedBytes) {
            fuzzAbort("xwma expectedBytes > kMaxXwmaDecodedBytes");
          }
        }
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
      const uint32_t fmt = payload[0] % 30u;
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

    case 9u: {  // ControlRing planner / drain state machine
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
        fuzzAbort("control_ring nextWrite < wOff");
      }
      if (dr.nextRead < rOff || dr.nextRead > wOff) {
        fuzzAbort("control_ring nextRead out of range");
      }
      if (counters) ++counters->ringRuns;
      return true;
    }

    case 10u: {  // DXHR v1/v2 HRIR binary loader + sampleHrirPair adversarial angles
      if (payload.size() < 8u) {
        if (counters) ++counters->hrirReject;
        return true;
      }
      const float azDeg = readF32Le(payload.data() + 0u);
      const float elDeg = readF32Le(payload.data() + 4u);
      const auto tableBytes = payload.subspan(8u);
      auto tbl = dxca::runtime::loadHrirTableFromSpan(tableBytes, 48000u);
      if (tbl) {
        if (counters) ++counters->hrirOk;
        dxca::dsp::HrirEntry interp{};
        dxca::dsp::sampleHrirPair(*tbl, azDeg, elDeg, interp);
        if (tbl->taps > 0u && (interp.delayL >= tbl->taps || interp.delayR >= tbl->taps)) {
          std::fprintf(stderr, "hrir_fuzz: delay out of bounds L=%u R=%u taps=%u\n", interp.delayL,
                       interp.delayR, tbl->taps);
          std::abort();
        }
        for (uint32_t k = 0u; k < tbl->taps; ++k) {
          if (!std::isfinite(interp.left[k]) || !std::isfinite(interp.right[k])) {
            std::fprintf(stderr, "hrir_fuzz: non-finite interpolated tap k=%u\n", k);
            std::abort();
          }
        }
      } else {
        if (counters) ++counters->hrirReject;
      }
      return true;
    }

    case 11u: {  // X3DAudio + XAudio2 DSP lowering with raw fuzz floats (NaN/Inf/extreme)
      if (payload.size() < 46u) {
        if (counters) ++counters->x3dRuns;
        return true;
      }
      const float sos = readF32Le(payload.data() + 0u);
      dxca::xaudio2::X3dHandleState st{};
      if (dxca::xaudio2::x3dAudioInit(0x3u, std::isfinite(sos) && sos > 0.0f ? sos : 343.5f, st)) {
        dxca::xaudio2::X3dListenerDesc l{};
        l.orientFront = {0.0f, 0.0f, 1.0f};
        l.orientTop = {0.0f, 1.0f, 0.0f};
        dxca::xaudio2::X3dEmitterDesc e{};
        e.position = {readF32Le(payload.data() + 4u), readF32Le(payload.data() + 8u),
                      readF32Le(payload.data() + 12u)};
        e.velocity = {readF32Le(payload.data() + 16u), readF32Le(payload.data() + 20u),
                      readF32Le(payload.data() + 24u)};
        e.orientFront = {0.0f, 0.0f, 1.0f};
        e.orientTop = {0.0f, 1.0f, 0.0f};
        e.channelCount = 1u;
        e.curveDistanceScaler = readF32Le(payload.data() + 28u);
        e.dopplerScaler = readF32Le(payload.data() + 32u);
        std::array<float, 8u> mat{};
        dxca::xaudio2::X3dSettingsOut out{};
        out.matrixCoefficients = mat.data();
        out.srcChannelCount = 1u;
        out.dstChannelCount = std::clamp<uint32_t>(payload[44u] % 8u, 1u, 8u);
        dxca::xaudio2::x3dAudioCalculate(st, l, e, payload[45u], out);
        if (!std::isfinite(out.dopplerFactor) || !std::isfinite(out.reverbLevel) ||
            !std::isfinite(out.lpfDirectCoefficient) || !std::isfinite(out.lpfReverbCoefficient)) {
          std::fprintf(stderr, "x3d_fuzz: non-finite X3DAudio output\n");
          std::abort();
        }
        for (uint32_t i = 0u; i < out.dstChannelCount; ++i) {
          if (!std::isfinite(mat[i])) {
            std::fprintf(stderr, "x3d_fuzz: non-finite matrix[%u]\n", i);
            std::abort();
          }
        }
      }
      // Also exercise XAudio2 FX reverb lowering with raw fuzz floats.
      const float f0 = readF32Le(payload.data() + 36u);
      const float f1 = readF32Le(payload.data() + 40u);
      dxca::xaudio2::DxcaFxReverbSimpleParams fxRev{};
      fxRev.diffusion = f0;
      fxRev.roomSize = f1;
      const auto efxMap = dxca::xaudio2::fxReverbSimpleToEfx(fxRev);
      if (!std::isfinite(efxMap.effect.gain) || !std::isfinite(efxMap.effect.decayTime) ||
          !std::isfinite(efxMap.effect.diffusion) || !std::isfinite(efxMap.wetGain)) {
        fuzzAbort("xa2 fxReverbSimpleToEfx non-finite");
      }
      if (counters) ++counters->x3dRuns;
      return true;
    }

    case 12u: {  // AVRT policy + SystemGuards Mach RT / Bridge invariants
      if (payload.size() < 20u) {
        if (counters) ++counters->avrtRuns;
        return true;
      }
      static constexpr std::array<const char*, 9u> kTaskNames = {"Pro Audio",
                                                                 "Audio",
                                                                 "Capture",
                                                                 "Games",
                                                                 "Playback",
                                                                 "Distribution",
                                                                 "DisplayPostProcessing",
                                                                 "Window Manager",
                                                                 "Multimedia"};
      dxca::avrt::AvrtTaskProfile pA{}, pB{}, adj{};
      (void)dxca::avrt::lookupAvrtTask(kTaskNames[payload[0] % kTaskNames.size()], pA);
      (void)dxca::avrt::lookupAvrtTask(kTaskNames[payload[1] % kTaskNames.size()], pB);
      const auto combined = dxca::avrt::combineMaxAvrtTask(pA, pB);
      const int32_t prio = static_cast<int32_t>(static_cast<int8_t>(payload[2])) % 4;
      if (dxca::avrt::resolveAvrtPriority(combined, prio, adj)) {
        if (adj.relativePriority < -15 || adj.relativePriority > 0) {
          fuzzAbort("avrt relPrio out of [-15,0]");
        }
      }
      const uint32_t pHns = readU32Le(payload.data() + 4u);
      const uint32_t qFreq = readU32Le(payload.data() + 8u);
      const uint64_t ticks = dxca::generated::system_guards::computeAvrtPeriodTicks(pHns, qFreq);
      if (ticks < 1ull) {
        fuzzAbort("avrt periodTicks < 1");
      }
      const auto mach = dxca::generated::system_guards::planMachRtPolicy(
          (payload[3] & 1u) != 0u, static_cast<int32_t>(static_cast<int8_t>(payload[2])),
          readU32Le(payload.data() + 12u), readU32Le(payload.data() + 16u), qFreq);
      if (mach.clampedRelPrio < -15 || mach.clampedRelPrio > 0) {
        fuzzAbort("mach clampedRelPrio out of [-15,0]");
      }
      if (mach.useRt && !(1ull <= mach.compTicks && mach.compTicks <= mach.constraintTicks &&
                          mach.constraintTicks <= mach.periodTicks)) {
        fuzzAbort("mach RT kernel invariant violated");
      }
      if (counters) ++counters->avrtRuns;
      return true;
    }

    case 13u: {  // DirectSound & OpenAL math / circular cursor / state machine
      if (payload.size() < 40u) {
        if (counters) ++counters->dsoundOalRuns;
        return true;
      }
      const uint32_t bufBytes = readU32Le(payload.data() + 0u);
      const uint32_t lockOff = readU32Le(payload.data() + 4u);
      const uint32_t lockBytes = readU32Le(payload.data() + 8u);
      uint32_t off1 = 0u, b1 = 0u, off2 = 0u, b2 = 0u;
      const bool entire = (payload[0] & 1u) != 0u;
      if (dxca::dsound::computeCircularLockSlices(bufBytes, lockOff, lockBytes, entire, &off1, &b1,
                                                  &off2, &b2)) {
        const uint32_t expectedBytes = entire ? bufBytes : lockBytes;
        if (b1 + b2 != expectedBytes || off1 >= bufBytes || (b2 > 0u && off2 != 0u)) {
          fuzzAbort("dsound lock slices mismatch");
        }
      }
      const uint32_t prevP = readU32Le(payload.data() + 12u);
      const uint32_t curP = readU32Le(payload.data() + 16u);
      const uint32_t tgt = readU32Le(payload.data() + 20u);
      (void)dxca::dsound::circularOffsetCrossed(prevP, curP, tgt, bufBytes);
      const float g = dxca::dsound::dsoundVolumeMbToGain(static_cast<int32_t>(lockOff));
      const float pan = dxca::dsound::dsoundPanMbToNormalized(static_cast<int32_t>(lockBytes));
      if (!std::isfinite(g) || g < 0.0f || !std::isfinite(pan) || pan < -1.0f || pan > 1.0f) {
        fuzzAbort("dsound gain/pan out of range");
      }
      const uint32_t nextSt = dxca::openal::stepSourceState(
          0x1011u + (payload[0] % 4u), payload[1] % 5u, (payload[2] & 1u) != 0u);
      if (nextSt < 0x1011u || nextSt > 0x1014u) {
        fuzzAbort("openal stepSourceState out of 0x1011..0x1014");
      }
      (void)dxca::openal::validateBufferDataArgs(
          static_cast<int32_t>(lockOff), static_cast<int32_t>(lockBytes), (payload[3] & 1u) != 0u,
          (payload[4] & 1u) != 0u, std::max<uint32_t>(1u, payload[5] % 8u));
      (void)dxca::openal::validateLoopPoints(payload[6] % 4u, static_cast<int32_t>(prevP),
                                             static_cast<int32_t>(curP), tgt);
      if (counters) ++counters->dsoundOalRuns;
      return true;
    }

    case 14u: {  // WasapiGuards / Xa2Guards / PeripheralGuards / SystemGuards + WasapiRingTracker
      dxca::wasapi::WasapiRingTracker tracker;
      const uint32_t bufFrames = payload.size() >= 2u ? (64u * (1u + (payload[0] % 8u))) : 256u;
      tracker.reset(bufFrames, 4u, 48000u);
      uint64_t rawPos = 0ull;
      uint32_t epoch = 1u;
      bool running = false;
      for (size_t i = 1u; i < payload.size(); ++i) {
        const uint8_t b = payload[i];
        switch (b % 5u) {
          case 0u:
            if (!running) {
              running = true;
              ++epoch;
              tracker.onStart(epoch);
            }
            break;
          case 1u:
            if (running) {
              running = false;
              tracker.onStop();
            }
            break;
          case 2u: {
            const uint32_t avail = tracker.availableWriteFrames();
            if (avail > 0u) {
              tracker.onReleaseWrite(1u + (b % avail));
            }
            break;
          }
          case 3u:
            rawPos += static_cast<uint64_t>(b) * 4ull;
            tracker.observeCursor(rawPos, epoch, running);
            break;
          default:
            if (!running) {
              tracker.rewind();
              rawPos = 0ull;
            }
            break;
        }
        const uint32_t pad = tracker.currentPaddingFrames();
        const uint32_t av = tracker.availableWriteFrames();
        if (pad > bufFrames || pad + av != bufFrames) {
          fuzzAbort("wasapi padding + avail != bufFrames");
        }
      }
      if (payload.size() >= 16u) {
        const uint32_t srcC = readU32Le(payload.data());
        const uint32_t dstC = readU32Le(payload.data() + 4u);
        const uint32_t maxC = readU32Le(payload.data() + 8u);
        const bool ow = (payload[12u] & 1u) != 0u;
        const auto mCopy =
            dxca::generated::wasapi_guards::computeWasapiMetadataCopyCount(srcC, dstC, maxC, ow);
        const uint32_t baseDst = ow ? 0u : dstC;
        if (maxC > 0u && baseDst <= maxC && static_cast<uint64_t>(baseDst) + mCopy > maxC) {
          fuzzAbort("wasapi metadata copy overflow");
        }
        const auto cDrop = dxca::generated::peripheral_guards::planAsioCaptureDrop(
            srcC, dstC, maxC, std::max<uint32_t>(1u, payload[12u]),
            readU32Le(payload.data() + 12u) & 0x3FFu);
        if (cDrop.gotFrames > (readU32Le(payload.data() + 12u) & 0x3FFu)) {
          fuzzAbort("asio capture drop gotFrames > reqFrames");
        }
      }
      if (counters) ++counters->guardsRuns;
      return true;
    }

    default: {  // Live MixerRt + EfxDspRt + HrirTable stateful command-stream fuzzing
      // Heap-allocate MixerRt once per thread so libFuzzer stays fast with zero stack overflow.
      thread_local std::unique_ptr<dxca::dsp::MixerRt> sMixer;
      thread_local std::array<DxcaSharedCursorSlot, 16u> sCursors{};
      thread_local std::array<float, 128u * 2u> sPcmBuf{};
      thread_local std::array<float, 64u * 2u> sOutStereo{};
      if (!sMixer) {
        sMixer = std::make_unique<dxca::dsp::MixerRt>();
        for (size_t i = 0u; i < 128u; ++i) {
          const float v = std::sin(0.05f * static_cast<float>(i)) * 0.25f;
          sPcmBuf[i * 2u] = v;
          sPcmBuf[i * 2u + 1u] = v;
        }
      }
      sCursors.fill(DxcaSharedCursorSlot{});
      sMixer->reset();
      dxca::dsp::RtBufferView bv{};
      bv.interleavedSamples = sPcmBuf.data();
      bv.frameCount = 128u;
      bv.channels = 2u;
      bv.sampleRate = 48000u;
      bv.byteSize = static_cast<uint32_t>(sPcmBuf.size() * sizeof(float));
      bv.bytesPerFrame = 8u;
      bv.valid = 1u;
      {
        dxca::dsp::RtCommand bind{};
        bind.op = dxca::dsp::RtOp::BindBuffer;
        bind.argU32 = 1u;
        bind.bufferView = bv;
        (void)sMixer->tryPushCommand(bind);
      }

      const size_t nCmds = std::min<size_t>(payload.size() / 8u, 24u);
      bool didRender = false;
      for (size_t c = 0u; c < nCmds; ++c) {
        const uint8_t* p = payload.data() + c * 8u;
        const uint32_t vid = 1u + (p[2] % 4u);
        dxca::dsp::RtCommand cmd{};
        cmd.voiceId = vid;
        switch (p[0] % 8u) {
          case 0u:
            cmd.op = dxca::dsp::RtOp::VoiceCreate;
            (void)sMixer->tryPushCommand(cmd);
            break;
          case 1u:
            cmd.op = (p[1] & 1u) ? dxca::dsp::RtOp::VoiceQueueBuffer
                                 : dxca::dsp::RtOp::VoiceSetStaticBuffer;
            cmd.argU32 = 1u;
            (void)sMixer->tryPushCommand(cmd);
            break;
          case 2u:
            cmd.op = (p[1] % 3u == 0u) ? dxca::dsp::RtOp::VoicePlay
                                       : ((p[1] % 3u == 1u) ? dxca::dsp::RtOp::VoicePause
                                                            : dxca::dsp::RtOp::VoiceStop);
            (void)sMixer->tryPushCommand(cmd);
            break;
          case 3u:
            cmd.op = dxca::dsp::RtOp::VoiceSetParams;
            cmd.voiceParams.gain = static_cast<float>(p[4]) * 0.02f;
            cmd.voiceParams.pitch = static_cast<float>(p[5]) * 0.04f;
            cmd.voiceParams.pan = (static_cast<float>(p[6]) - 128.0f) * 0.01f;
            cmd.voiceParams.looping = p[7] & 1u;
            cmd.voiceParams.paramMask =
                DXCA_VPARAM_GAIN | DXCA_VPARAM_PITCH | DXCA_VPARAM_PAN | DXCA_VPARAM_LOOPING;
            (void)sMixer->tryPushCommand(cmd);
            break;
          case 4u:
            cmd.op = dxca::dsp::RtOp::SetEfxEffect;
            cmd.efxEffect.effectId = 1u + (p[3] % 2u);
            cmd.efxEffect.effectType = p[1] % 13u;
            cmd.efxEffect.density = static_cast<float>(p[4]) * 0.01f;
            cmd.efxEffect.diffusion = static_cast<float>(p[5]) * 0.01f;
            cmd.efxEffect.gain = static_cast<float>(p[6]) * 0.01f;
            cmd.efxEffect.decayTime = static_cast<float>(p[7]) * 0.1f;
            cmd.efxEffect.gainHf = 0.8f;
            cmd.efxEffect.gainLf = 0.8f;
            cmd.efxEffect.decayHfRatio = 0.83f;
            cmd.efxEffect.reflectionsGain = 0.05f;
            cmd.efxEffect.reflectionsDelay = 0.007f;
            cmd.efxEffect.lateReverbGain = 1.26f;
            cmd.efxEffect.lateReverbDelay = 0.011f;
            cmd.efxEffect.airAbsorptionGainHf = 0.994f;
            (void)sMixer->tryPushCommand(cmd);
            break;
          case 5u:
            cmd.op = dxca::dsp::RtOp::SetEfxSlot;
            cmd.efxSlot.slotId = 1u;
            cmd.efxSlot.effectId = 1u + (p[3] % 2u);
            cmd.efxSlot.gain = static_cast<float>(p[4]) * 0.01f;
            (void)sMixer->tryPushCommand(cmd);
            cmd.op = dxca::dsp::RtOp::VoiceSetEfx;
            cmd.voiceEfx.auxSlotId[0] = 1u;
            cmd.voiceEfx.updateMask = 0x2u;
            (void)sMixer->tryPushCommand(cmd);
            break;
          case 6u:
            sMixer->renderBlock(sOutStereo.data(), 64u, 48000u, sCursors.data(),
                                static_cast<uint32_t>(sCursors.size()));
            didRender = true;
            for (float s : sOutStereo) {
              if (!std::isfinite(s)) {
                std::fprintf(stderr, "mixer_fuzz: non-finite stereo sample\n");
                std::abort();
              }
            }
            break;
          default:
            cmd.op = dxca::dsp::RtOp::VoiceDelete;
            (void)sMixer->tryPushCommand(cmd);
            break;
        }
      }
      if (!didRender) {
        sMixer->renderBlock(sOutStereo.data(), 64u, 48000u, sCursors.data(),
                            static_cast<uint32_t>(sCursors.size()));
        for (float s : sOutStereo) {
          if (!std::isfinite(s)) {
            std::fprintf(stderr, "mixer_fuzz: non-finite stereo sample (final)\n");
            std::abort();
          }
        }
      }
      if (counters) ++counters->mixerRuns;
      return true;
    }
  }
}

}  // namespace dxca::fuzz
