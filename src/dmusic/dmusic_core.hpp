// SPDX-License-Identifier: LGPL-2.1-or-later
// @formal-binding: F-DMUS-1.1, F-DMUS-2.1 | lean: DxcaCore.AssetCodecs, DxcaCore.UpperStateMachines, DxcaCore.PeripheralSemantics
#pragma once

#include "generated/frontend_math.generated.hpp"
#include "generated/peripheral_sem.generated.hpp"
#include "protocol/wire_validate.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <span>
#include <string>
#include <vector>

namespace dxca::dmusic {

inline constexpr int64_t kDmusPpq = 768;  // DirectMusic fixed 768 parts per quarter note.
inline constexpr uint32_t kDmusRepeatInfinite = 0xFFFFFFFFu;
inline constexpr uint32_t kMaxSmfTracks = dxca::protocol::kMaxSmfTracks;
inline constexpr uint32_t kMaxSegmentEvents = 262144u;

enum class SegmentKind : uint8_t {
  Unknown = 0u,
  Smf = 1u,
  RiffDmsg = 2u,
  RiffWave = 3u,
  RiffDls = 4u,
};

struct DmusMidiEvent {
  uint64_t timeUs = 0ull;
  int64_t musicTime = 0;
  uint32_t shortMsg = 0u;  // status | (d1 << 8) | (d2 << 16) when sysEx.empty()
  std::vector<uint8_t> sysEx{};
};

struct DmusSegmentData {
  SegmentKind kind = SegmentKind::Unknown;
  uint64_t durationUs = 0ull;
  int64_t lengthMusicTime = 0;
  uint32_t repeats = 0u;
  double defaultTempoBpm = 120.0;
  std::vector<DmusMidiEvent> midiEvents{};
  // Wave payload when kind == RiffWave
  uint16_t waveChannels = 0u;
  uint32_t waveSampleRate = 0u;
  uint16_t waveBitsPerSample = 0u;
  std::vector<uint8_t> wavePcmBytes{};
  // DLS payload when kind == RiffDls
  uint32_t dlsInstruments = 0u;
  std::vector<uint8_t> dlsBytes{};
};

inline uint16_t readU16Be(std::span<const uint8_t> s, size_t off) noexcept {
  if (off + 2u > s.size()) return 0u;
  return (static_cast<uint16_t>(s[off]) << 8u) | static_cast<uint16_t>(s[off + 1u]);
}

inline uint32_t readU32Be(std::span<const uint8_t> s, size_t off) noexcept {
  if (off + 4u > s.size()) return 0u;
  return (static_cast<uint32_t>(s[off]) << 24u) | (static_cast<uint32_t>(s[off + 1u]) << 16u) |
         (static_cast<uint32_t>(s[off + 2u]) << 8u) | static_cast<uint32_t>(s[off + 3u]);
}

inline uint16_t readU16Le(std::span<const uint8_t> s, size_t off) noexcept {
  if (off + 2u > s.size()) return 0u;
  return static_cast<uint16_t>(s[off]) | (static_cast<uint16_t>(s[off + 1u]) << 8u);
}

inline uint32_t readU32Le(std::span<const uint8_t> s, size_t off) noexcept {
  if (off + 4u > s.size()) return 0u;
  return static_cast<uint32_t>(s[off]) | (static_cast<uint32_t>(s[off + 1u]) << 8u) |
         (static_cast<uint32_t>(s[off + 2u]) << 16u) | (static_cast<uint32_t>(s[off + 3u]) << 24u);
}

inline int32_t readI32Le(std::span<const uint8_t> s, size_t off) noexcept {
  return static_cast<int32_t>(readU32Le(s, off));
}

inline uint64_t musicTimeToMicros(int64_t musicTime, double bpm) noexcept {
  if (musicTime <= 0) return 0ull;
  const double safeBpm = std::clamp(std::isfinite(bpm) ? bpm : 120.0, 10.0, 1000.0);
  const uint64_t bpmMilli = static_cast<uint64_t>(std::llround(safeBpm * 1000.0));
  return dxca::generated::peripheral_sem::dmusMusicTimeToMicros(static_cast<uint64_t>(musicTime),
                                                                bpmMilli);
}

inline int64_t microsToMusicTime(int64_t micros, double bpm) noexcept {
  if (micros <= 0) return 0;
  const double safeBpm = std::clamp(std::isfinite(bpm) ? bpm : 120.0, 10.0, 1000.0);
  const uint64_t bpmMilli = static_cast<uint64_t>(std::llround(safeBpm * 1000.0));
  return static_cast<int64_t>(dxca::generated::peripheral_sem::dmusMicrosToMusicTime(
      static_cast<uint64_t>(micros), bpmMilli));
}

inline float dmusAttenuationMbToLinear(int32_t millibels) noexcept {
  // Windows DirectMusic uses 1/100 dB (millibels) where 0 = 0 dB, -9600 = -96 dB.
  if (millibels <= -9600) return 0.0f;
  return static_cast<float>(dxca::generated::efx_schema::mbToGainMicro(millibels, 4000000u)) *
         1.0e-6f;
}

inline uint32_t dmusAttenuationMbToWinmmVol(int32_t millibels) noexcept {
  return dxca::generated::peripheral_sem::dmusAttenMbToWinmmVol(millibels);
}

inline bool readVlq(std::span<const uint8_t> s, size_t& cursor, uint32_t& outVal) noexcept {
  outVal = 0u;
  for (int i = 0; i < 4; ++i) {
    if (cursor >= s.size()) return false;
    const uint8_t b = s[cursor++];
    outVal = (outVal << 7u) | (b & 0x7Fu);
    if ((b & 0x80u) == 0u) return true;
  }
  return false;
}

inline bool parseSmfEvents(std::span<const uint8_t> data, DmusSegmentData& out) {
  out = DmusSegmentData{};
  if (data.size() < 14u) {
    return false;
  }
  const uint32_t magic = readU32Le(data, 0u);
  const uint32_t hdrLen = readU32Be(data, 4u);
  const uint16_t format = readU16Be(data, 8u);
  const uint16_t numTracks = readU16Be(data, 10u);
  const uint16_t division = readU16Be(data, 12u);
  if (!dxca::protocol::validateSmfHeader(magic, data.size(), hdrLen, format, numTracks, division)) {
    return false;
  }

  struct RawTickEvent {
    uint64_t tick = 0ull;
    uint32_t order = 0u;
    bool isTempo = false;
    uint32_t usPerQuarter = 500000u;
    uint32_t shortMsg = 0u;
    std::vector<uint8_t> sysEx{};
  };

  std::vector<RawTickEvent> rawEvents;
  uint32_t seqOrder = 0u;
  uint64_t maxTick = 0ull;
  size_t pos = 8u + hdrLen;

  for (uint16_t tr = 0u; tr < numTracks && pos + 8u <= data.size(); ++tr) {
    if (std::memcmp(data.data() + pos, "MTrk", 4u) != 0) {
      break;
    }
    const uint32_t trLen = readU32Be(data, pos + 4u);
    pos += 8u;
    if (trLen > data.size() - pos) {
      break;
    }
    const auto track = data.subspan(pos, trLen);
    pos += trLen;

    size_t c = 0u;
    uint64_t tick = 0ull;
    uint8_t runningStatus = 0u;

    while (c < track.size() && rawEvents.size() < kMaxSegmentEvents) {
      uint32_t delta = 0u;
      if (!readVlq(track, c, delta)) break;
      tick += delta;
      maxTick = std::max(maxTick, tick);
      if (c >= track.size()) break;

      uint8_t status = track[c];
      if ((status & 0x80u) == 0u) {
        if (runningStatus == 0u) break;
        status = runningStatus;
      } else {
        ++c;
        if (status < 0xF0u) {
          runningStatus = status;
        }
      }

      if (status == 0xFFu) {
        if (c >= track.size()) break;
        const uint8_t metaType = track[c++];
        uint32_t metaLen = 0u;
        if (!readVlq(track, c, metaLen) || metaLen > track.size() - c) break;
        if (metaType == 0x51u && metaLen == 3u) {
          const uint32_t uspq = (static_cast<uint32_t>(track[c]) << 16u) |
                                (static_cast<uint32_t>(track[c + 1u]) << 8u) |
                                static_cast<uint32_t>(track[c + 2u]);
          if (uspq > 0u) {
            rawEvents.push_back({tick, seqOrder++, true, uspq, 0u, {}});
          }
        }
        c += metaLen;
      } else if (status == 0xF0u || status == 0xF7u) {
        uint32_t sysLen = 0u;
        if (!readVlq(track, c, sysLen) || sysLen > track.size() - c) break;
        if (status == 0xF0u && sysLen > 0u) {
          std::vector<uint8_t> sx;
          sx.reserve(sysLen + 1u);
          sx.push_back(0xF0u);
          sx.insert(sx.end(), track.data() + c, track.data() + c + sysLen);
          rawEvents.push_back({tick, seqOrder++, false, 0u, 0u, std::move(sx)});
        }
        c += sysLen;
      } else if (status >= 0xF1u) {
        const uint32_t msgLen = dxca::protocol::encodeMidiShortMsgLen(status);
        if (msgLen == 0u) {
          break;
        }
        const uint32_t need = msgLen - 1u;
        if (c + need > track.size()) break;
        c += need;
      } else {
        const uint8_t hi = status & 0xF0u;
        const uint8_t need = (hi == 0xC0u || hi == 0xD0u) ? 1u : 2u;
        if (c + need > track.size()) break;
        const uint8_t d1 = track[c++];
        const uint8_t d2 = (need == 2u) ? track[c++] : 0u;
        const uint32_t packed = static_cast<uint32_t>(status) | (static_cast<uint32_t>(d1) << 8u) |
                                (static_cast<uint32_t>(d2) << 16u);
        rawEvents.push_back({tick, seqOrder++, false, 0u, packed, {}});
      }
    }
  }

  std::sort(rawEvents.begin(), rawEvents.end(), [](const RawTickEvent& a, const RawTickEvent& b) {
    return (a.tick != b.tick) ? (a.tick < b.tick) : (a.order < b.order);
  });

  auto ticksToMusicTime = [division](uint64_t ticks) noexcept -> int64_t {
    const uint64_t q = ticks / division;
    const uint64_t r = ticks % division;
    const uint64_t hi = (q > (static_cast<uint64_t>(INT64_MAX) / static_cast<uint64_t>(kDmusPpq)))
                            ? static_cast<uint64_t>(INT64_MAX)
                            : (q * static_cast<uint64_t>(kDmusPpq));
    const uint64_t lo = (r * static_cast<uint64_t>(kDmusPpq)) / division;
    return (hi > static_cast<uint64_t>(INT64_MAX) - lo) ? INT64_MAX : static_cast<int64_t>(hi + lo);
  };

  out.kind = SegmentKind::Smf;
  out.lengthMusicTime = ticksToMusicTime(maxTick);

  uint64_t lastTick = 0ull;
  double curUs = 0.0;
  uint32_t curUspq = 500000u;  // 120 BPM
  for (const auto& ev : rawEvents) {
    const uint64_t dt = ev.tick - lastTick;
    curUs +=
        (static_cast<double>(dt) * static_cast<double>(curUspq)) / static_cast<double>(division);
    lastTick = ev.tick;
    if (ev.isTempo) {
      curUspq = ev.usPerQuarter;
      if (ev.tick == 0ull) {
        out.defaultTempoBpm = 60000000.0 / static_cast<double>(curUspq);
      }
      continue;
    }
    DmusMidiEvent outEv{};
    outEv.timeUs = static_cast<uint64_t>(std::llround(curUs));
    outEv.musicTime = ticksToMusicTime(ev.tick);
    outEv.shortMsg = ev.shortMsg;
    outEv.sysEx = ev.sysEx;
    out.midiEvents.push_back(std::move(outEv));
  }

  curUs += (static_cast<double>(maxTick - lastTick) * static_cast<double>(curUspq)) /
           static_cast<double>(division);
  out.durationUs = static_cast<uint64_t>(std::llround(curUs));
  return true;
}

inline void scanDmsgChunks(std::span<const uint8_t> span, DmusSegmentData& out,
                           uint32_t depth = 0u) {
  if (depth >= 16u) {
    return;
  }
  size_t pos = 0u;
  while (pos + 8u <= span.size()) {
    // Embedded Standard MIDI ("MThd") uses big-endian header length (6), not RIFF LE chunkSize.
    if (std::memcmp(span.data() + pos, "MThd", 4u) == 0) {
      DmusSegmentData smf{};
      if (parseSmfEvents(span.subspan(pos), smf)) {
        out.midiEvents = std::move(smf.midiEvents);
        if (out.lengthMusicTime == 0) out.lengthMusicTime = smf.lengthMusicTime;
        out.durationUs = smf.durationUs;
      }
      break;
    }
    const uint32_t chunkSize = readU32Le(span, pos + 4u);
    const auto step = dxca::protocol::stepRiffChunk(span.size(), pos, chunkSize);
    if (!step.valid) {
      break;
    }
    const auto body =
        span.subspan(static_cast<size_t>(step.bodyStart), static_cast<size_t>(step.bodyLen));
    if ((std::memcmp(span.data() + pos, "LIST", 4u) == 0 ||
         std::memcmp(span.data() + pos, "RIFF", 4u) == 0) &&
        body.size() >= 4u) {
      scanDmsgChunks(body.subspan(4u), out, depth + 1u);
    } else if (std::memcmp(span.data() + pos, "segh", 4u) == 0 && body.size() >= 16u) {
      out.repeats = readU32Le(body, 0u);
      const int32_t mtLen = readI32Le(body, 4u);
      if (mtLen > 0) {
        out.lengthMusicTime = mtLen;
      }
    } else if (std::memcmp(span.data() + pos, "tetr", 4u) == 0 && body.size() >= 16u) {
      const uint32_t itemSize = readU32Le(body, 0u);
      if (itemSize >= 16u && itemSize <= body.size() - 4u) {
        double bpm = 120.0;
        std::memcpy(&bpm, body.data() + 12u, sizeof(bpm));
        if (std::isfinite(bpm) && bpm >= 10.0 && bpm <= 1000.0) {
          out.defaultTempoBpm = bpm;
        }
      }
    } else if ((std::memcmp(span.data() + pos, "seqt", 4u) == 0 ||
                std::memcmp(span.data() + pos, "evtl", 4u) == 0) &&
               body.size() >= 4u) {
      // Real DirectMusic .sgt sequence track stores an 'evtl' subchunk inside 'seqt' (or directly
      // under LIST 'seqt') with 20-byte DMUS_IO_SEQ_ITEM entries:
      //   mtTime(0,i32), mtDuration(4,i32), dwPChannel(8,u32), nOffset(12,i16),
      //   bStatus(14,u8), bByte1(15,u8), bByte2(16,u8).
      // Also support compact 12/16-byte sequence lists.
      if (std::memcmp(span.data() + pos, "seqt", 4u) == 0 && body.size() >= 12u &&
          (std::memcmp(body.data(), "evtl", 4u) == 0 ||
           std::memcmp(body.data(), "LIST", 4u) == 0)) {
        scanDmsgChunks(body, out, depth + 1u);
      } else {
        const uint32_t itemSize = readU32Le(body, 0u);
        if (itemSize >= 17u && itemSize <= 64u) {
          for (size_t off = 4u;
               off + itemSize <= body.size() && out.midiEvents.size() < kMaxSegmentEvents;
               off += itemSize) {
            const int32_t mt = readI32Le(body, off + 0u);
            const int32_t dur = readI32Le(body, off + 4u);
            const uint32_t pCh = readU32Le(body, off + 8u);
            uint8_t status = body[off + 14u];
            const uint8_t d1 = body[off + 15u];
            const uint8_t d2 = body[off + 16u];
            if ((status & 0x80u) != 0u) {
              if (status < 0xF0u) {
                status = static_cast<uint8_t>((status & 0xF0u) | (pCh & 0x0Fu));
              }
              const int32_t mtClamped = std::max<int32_t>(0, mt);
              DmusMidiEvent ev{};
              ev.musicTime = mtClamped;
              ev.timeUs = musicTimeToMicros(mtClamped, out.defaultTempoBpm);
              ev.shortMsg = static_cast<uint32_t>(status) | (static_cast<uint32_t>(d1) << 8u) |
                            (static_cast<uint32_t>(d2) << 16u);
              out.midiEvents.push_back(std::move(ev));
              if ((status & 0xF0u) == 0x90u && d2 > 0u && dur > 0 &&
                  out.midiEvents.size() < kMaxSegmentEvents) {
                const int64_t offMt64 = static_cast<int64_t>(mtClamped) + static_cast<int64_t>(dur);
                const int32_t offMt = static_cast<int32_t>(std::min<int64_t>(
                    offMt64, static_cast<int64_t>(std::numeric_limits<int32_t>::max())));
                DmusMidiEvent noteOff{};
                noteOff.musicTime = offMt;
                noteOff.timeUs = musicTimeToMicros(offMt, out.defaultTempoBpm);
                noteOff.shortMsg = static_cast<uint32_t>(0x80u | (status & 0x0Fu)) |
                                   (static_cast<uint32_t>(d1) << 8u);
                out.midiEvents.push_back(std::move(noteOff));
              }
            }
          }
        } else if (itemSize == 12u || itemSize == 16u) {
          for (size_t off = 4u;
               off + itemSize <= body.size() && out.midiEvents.size() < kMaxSegmentEvents;
               off += itemSize) {
            const int32_t mt = readI32Le(body, off + 0u);
            const size_t msgOff = off + (itemSize - 4u);
            const uint8_t status = body[msgOff + 0u];
            const uint8_t d1 = body[msgOff + 1u];
            const uint8_t d2 = body[msgOff + 2u];
            if ((status & 0x80u) != 0u) {
              DmusMidiEvent ev{};
              ev.musicTime = std::max<int32_t>(0, mt);
              ev.timeUs = musicTimeToMicros(ev.musicTime, out.defaultTempoBpm);
              ev.shortMsg = static_cast<uint32_t>(status) | (static_cast<uint32_t>(d1) << 8u) |
                            (static_cast<uint32_t>(d2) << 16u);
              out.midiEvents.push_back(std::move(ev));
            }
          }
        }
      }
    }
    pos = static_cast<size_t>(step.nextPos);
  }
}

inline bool parseRiffContent(std::span<const uint8_t> data, DmusSegmentData& out) {
  out = DmusSegmentData{};
  if (data.size() < 12u || std::memcmp(data.data(), "RIFF", 4u) != 0) {
    return false;
  }
  const uint32_t riffSize = readU32Le(data, 4u);
  const uint64_t total64 = std::min<uint64_t>(data.size(), static_cast<uint64_t>(riffSize) + 8u);
  if (total64 < 12u) return false;
  const size_t total = static_cast<size_t>(total64);
  const auto form = data.subspan(8u, 4u);

  if (std::memcmp(form.data(), "WAVE", 4u) == 0) {
    out.kind = SegmentKind::RiffWave;
    size_t pos = 12u;
    bool gotFmt = false;
    while (pos + 8u <= total) {
      const uint32_t cSize = readU32Le(data, pos + 4u);
      const auto step = dxca::protocol::stepRiffChunk(total, pos, cSize);
      if (!step.valid) break;
      const auto body =
          data.subspan(static_cast<size_t>(step.bodyStart), static_cast<size_t>(step.bodyLen));
      if (std::memcmp(data.data() + pos, "fmt ", 4u) == 0 && body.size() >= 16u) {
        const uint16_t tag = readU16Le(body, 0u);
        if (tag == 1u) {
          out.waveChannels = readU16Le(body, 2u);
          out.waveSampleRate = readU32Le(body, 4u);
          out.waveBitsPerSample = readU16Le(body, 14u);
          gotFmt = (out.waveChannels > 0u && out.waveSampleRate > 0u);
        }
      } else if (std::memcmp(data.data() + pos, "data", 4u) == 0) {
        out.wavePcmBytes.assign(body.begin(), body.end());
      }
      pos = static_cast<size_t>(step.nextPos);
    }
    if (gotFmt && !out.wavePcmBytes.empty()) {
      const uint32_t bpf = std::max<uint32_t>(1u, out.waveChannels * (out.waveBitsPerSample / 8u));
      const uint64_t frames = out.wavePcmBytes.size() / bpf;
      out.durationUs = (frames * 1000000ull) / std::max<uint32_t>(1u, out.waveSampleRate);
      return true;
    }
    return false;
  }

  if (std::memcmp(form.data(), "DLS ", 4u) == 0) {
    out.kind = SegmentKind::RiffDls;
    out.dlsBytes.assign(data.data(), data.data() + total);
    if (total >= 24u && std::memcmp(data.data() + 12u, "colh", 4u) == 0) {
      out.dlsInstruments = readU32Le(data, 20u);
    }
    return true;
  }

  if (std::memcmp(form.data(), "DMSG", 4u) == 0) {
    out.kind = SegmentKind::RiffDmsg;
    scanDmsgChunks(data.subspan(12u, total - 12u), out);
    auto isNoteOff = [](const DmusMidiEvent& e) noexcept -> bool {
      const uint8_t st = static_cast<uint8_t>(e.shortMsg & 0xFFu);
      const uint8_t d2 = static_cast<uint8_t>((e.shortMsg >> 16u) & 0xFFu);
      return (st & 0xF0u) == 0x80u || ((st & 0xF0u) == 0x90u && d2 == 0u);
    };
    std::stable_sort(out.midiEvents.begin(), out.midiEvents.end(),
                     [&](const DmusMidiEvent& a, const DmusMidiEvent& b) {
                       if (a.timeUs != b.timeUs) return a.timeUs < b.timeUs;
                       return isNoteOff(a) && !isNoteOff(b);
                     });
    if (out.durationUs == 0ull && out.lengthMusicTime > 0) {
      out.durationUs = musicTimeToMicros(out.lengthMusicTime, out.defaultTempoBpm);
    } else if (out.durationUs == 0ull && !out.midiEvents.empty()) {
      out.durationUs = out.midiEvents.back().timeUs + 100000ull;
    }
    return true;
  }

  return false;
}

inline bool parseSegmentContent(std::span<const uint8_t> data, DmusSegmentData& out) {
  if (data.size() >= 4u && std::memcmp(data.data(), "MThd", 4u) == 0) {
    return parseSmfEvents(data, out);
  }
  return parseRiffContent(data, out);
}

class DmusTimelinePlayer {
public:
  void load(const DmusSegmentData* seg, uint32_t repeatOverride) {
    seg_ = seg;
    repeatsMax_ = repeatOverride;
    completedRepeats_ = 0u;
    nextEventIdx_ = 0u;
    cursorUs_ = 0ull;
    totalElapsedUs_ = 0ull;
    finished_ = (!seg_ || (seg_->midiEvents.empty() && seg_->durationUs == 0ull));
  }

  bool isFinished() const noexcept { return finished_; }
  uint32_t completedRepeats() const noexcept { return completedRepeats_; }

  template <typename EmitFn>
  void advanceTo(uint64_t newTotalUs, EmitFn&& emit) {
    if (!seg_ || finished_ || newTotalUs < totalElapsedUs_) {
      return;
    }
    const uint64_t deltaUs = newTotalUs - totalElapsedUs_;
    totalElapsedUs_ = newTotalUs;
    cursorUs_ = (UINT64_MAX - cursorUs_ < deltaUs) ? UINT64_MAX : (cursorUs_ + deltaUs);
    while (!finished_) {
      while (nextEventIdx_ < seg_->midiEvents.size()) {
        const auto& ev = seg_->midiEvents[nextEventIdx_];
        if (ev.timeUs > cursorUs_) {
          return;
        }
        emit(ev);
        ++nextEventIdx_;
      }
      const uint64_t loopDur =
          (seg_->durationUs > 0ull)
              ? seg_->durationUs
              : (seg_->midiEvents.empty() ? 0ull
                                          : (seg_->midiEvents.back().timeUs < UINT64_MAX
                                                 ? seg_->midiEvents.back().timeUs + 1ull
                                                 : 0ull));
      if (loopDur > 0ull && repeatsMax_ == kDmusRepeatInfinite && (cursorUs_ / loopDur) >= 8ull) {
        // Bound infinite-repeat catch-up on extreme delta jumps without 64-bit multiplication wrap.
        const uint64_t skipLoops = (cursorUs_ / loopDur) - 1ull;
        completedRepeats_ += static_cast<uint32_t>(std::min<uint64_t>(skipLoops, UINT32_MAX));
        cursorUs_ -= skipLoops * loopDur;
      }
      const auto step = dxca::generated::frontend_math::dmusStepLoop(
          loopDur, repeatsMax_, completedRepeats_, cursorUs_, finished_);
      completedRepeats_ = static_cast<uint32_t>(step.completedRepeats);
      cursorUs_ = step.cursorUs;
      finished_ = step.finished;
      if (!step.advanced) {
        return;
      }
      nextEventIdx_ = 0u;
    }
  }

private:
  const DmusSegmentData* seg_ = nullptr;
  uint32_t repeatsMax_ = 0u;
  uint32_t completedRepeats_ = 0u;
  size_t nextEventIdx_ = 0u;
  uint64_t cursorUs_ = 0ull;
  uint64_t totalElapsedUs_ = 0ull;
  bool finished_ = true;
};

}  // namespace dxca::dmusic
