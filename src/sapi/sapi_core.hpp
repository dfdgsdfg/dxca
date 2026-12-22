// SPDX-License-Identifier: LGPL-2.1-or-later
// @formal-binding: F-SAPI-1.1, F-SAPI-2.1 | lean: DxcaCore.WireValidate, DxcaCore.UpperStateMachines, DxcaCore.PeripheralSemantics
#pragma once

#include "generated/frontend_math.generated.hpp"
#include "generated/peripheral_sem.generated.hpp"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <deque>
#include <string>
#include <string_view>
#include <vector>

namespace dxca::sapi {

// Standard SAPI 5 SpeakFlags bitmask.
inline constexpr uint32_t kSpfDefault = 0u;
inline constexpr uint32_t kSpfAsync = 1u << 0;
inline constexpr uint32_t kSpfPurgeBeforeSpeak = 1u << 1;
inline constexpr uint32_t kSpfIsFilename = 1u << 2;
inline constexpr uint32_t kSpfIsXml = 1u << 3;
inline constexpr uint32_t kSpfIsNotXml = 1u << 4;
inline constexpr uint32_t kSpfPersistXml = 1u << 5;
inline constexpr uint32_t kSpfNlpSpeakPunc = 1u << 6;

// Standard SAPI 5 SPRUNSTATE bitmask.
inline constexpr uint32_t kSprsDone = 1u << 0;
inline constexpr uint32_t kSprsIsSpeaking = 1u << 1;

// Standard SAPI 5 SPEVENTENUM IDs.
inline constexpr uint16_t kSpeiStartInputStream = 1u;
inline constexpr uint16_t kSpeiEndInputStream = 2u;

struct SapiSegment {
  bool isSilence = false;
  uint32_t silenceMs = 0u;
  int32_t rate = 0;        // -10 .. +10
  int32_t pitch = 0;       // -10 .. +10
  uint32_t volume = 100u;  // 0 .. 100
  std::string textUtf8;
};

struct SapiParseContext {
  int32_t baseRate = 0;
  int32_t basePitch = 0;
  uint32_t baseVolume = 100u;
};

inline std::string utf16ToUtf8(std::u16string_view u16) {
  std::string out;
  out.reserve(u16.size());
  for (size_t i = 0u; i < u16.size(); ++i) {
    uint32_t cp = u16[i];
    if (cp >= 0xD800u && cp <= 0xDBFFu && (i + 1u) < u16.size()) {
      const uint32_t lo = u16[i + 1u];
      if (lo >= 0xDC00u && lo <= 0xDFFFu) {
        cp = 0x10000u + (((cp - 0xD800u) << 10u) | (lo - 0xDC00u));
        ++i;
      }
    }
    if (cp <= 0x7Fu) {
      out.push_back(static_cast<char>(cp));
    } else if (cp <= 0x7FFu) {
      out.push_back(static_cast<char>(0xC0u | (cp >> 6u)));
      out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    } else if (cp <= 0xFFFFu) {
      out.push_back(static_cast<char>(0xE0u | (cp >> 12u)));
      out.push_back(static_cast<char>(0x80u | ((cp >> 6u) & 0x3Fu)));
      out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    } else {
      out.push_back(static_cast<char>(0xF0u | (cp >> 18u)));
      out.push_back(static_cast<char>(0x80u | ((cp >> 12u) & 0x3Fu)));
      out.push_back(static_cast<char>(0x80u | ((cp >> 6u) & 0x3Fu)));
      out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    }
  }
  return out;
}

inline std::u16string utf8ToUtf16(std::string_view utf8) {
  std::u16string out;
  out.reserve(utf8.size());
  size_t i = 0u;
  while (i < utf8.size()) {
    const uint8_t b0 = static_cast<uint8_t>(utf8[i]);
    uint32_t cp = 0xFFFDu;
    if (b0 < 0x80u) {
      cp = b0;
      ++i;
    } else if ((b0 & 0xE0u) == 0xC0u && (i + 1u) < utf8.size()) {
      cp = ((b0 & 0x1Fu) << 6u) | (static_cast<uint8_t>(utf8[i + 1u]) & 0x3Fu);
      i += 2u;
    } else if ((b0 & 0xF0u) == 0xE0u && (i + 2u) < utf8.size()) {
      cp = ((b0 & 0x0Fu) << 12u) | ((static_cast<uint8_t>(utf8[i + 1u]) & 0x3Fu) << 6u) |
           (static_cast<uint8_t>(utf8[i + 2u]) & 0x3Fu);
      i += 3u;
    } else if ((b0 & 0xF8u) == 0xF0u && (i + 3u) < utf8.size()) {
      cp = ((b0 & 0x07u) << 18u) | ((static_cast<uint8_t>(utf8[i + 1u]) & 0x3Fu) << 12u) |
           ((static_cast<uint8_t>(utf8[i + 2u]) & 0x3Fu) << 6u) |
           (static_cast<uint8_t>(utf8[i + 3u]) & 0x3Fu);
      i += 4u;
    } else {
      ++i;
    }
    if (cp > 0x10FFFFu) {
      cp = 0xFFFDu;
    }
    if (cp <= 0xFFFFu) {
      out.push_back(static_cast<char16_t>(cp));
    } else {
      cp -= 0x10000u;
      out.push_back(static_cast<char16_t>(0xD800u + (cp >> 10u)));
      out.push_back(static_cast<char16_t>(0xDC00u + (cp & 0x3FFu)));
    }
  }
  return out;
}

namespace detail {

inline std::string toLowerAscii(std::string_view sv) {
  std::string out(sv);
  for (char& ch : out) {
    ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
  }
  return out;
}

inline std::string unescapeXmlEntities(std::string_view sv) {
  std::string out;
  out.reserve(sv.size());
  for (size_t i = 0u; i < sv.size(); ++i) {
    if (sv[i] == '&') {
      const std::string_view rem = sv.substr(i);
      if (rem.rfind("&lt;", 0u) == 0u) {
        out.push_back('<');
        i += 3u;
        continue;
      }
      if (rem.rfind("&gt;", 0u) == 0u) {
        out.push_back('>');
        i += 3u;
        continue;
      }
      if (rem.rfind("&amp;", 0u) == 0u) {
        out.push_back('&');
        i += 4u;
        continue;
      }
      if (rem.rfind("&quot;", 0u) == 0u) {
        out.push_back('"');
        i += 5u;
        continue;
      }
      if (rem.rfind("&apos;", 0u) == 0u) {
        out.push_back('\'');
        i += 5u;
        continue;
      }
    }
    out.push_back(sv[i]);
  }
  return out;
}

inline bool findXmlAttrInt(std::string_view attrs, std::string_view attrName, int32_t& outVal) {
  const std::string lowAttrs = toLowerAscii(attrs);
  const std::string lowName = toLowerAscii(attrName);
  size_t pos = 0u;
  while (pos < lowAttrs.size()) {
    const size_t hit = lowAttrs.find(lowName, pos);
    if (hit == std::string::npos) {
      return false;
    }
    if (hit > 0u && !std::isspace(static_cast<unsigned char>(lowAttrs[hit - 1u]))) {
      pos = hit + 1u;
      continue;
    }
    size_t p = hit + lowName.size();
    while (p < lowAttrs.size() && std::isspace(static_cast<unsigned char>(lowAttrs[p]))) {
      ++p;
    }
    if (p >= lowAttrs.size() || lowAttrs[p] != '=') {
      pos = hit + 1u;
      continue;
    }
    ++p;
    while (p < lowAttrs.size() && std::isspace(static_cast<unsigned char>(lowAttrs[p]))) {
      ++p;
    }
    char quote = '\0';
    if (p < lowAttrs.size() && (lowAttrs[p] == '"' || lowAttrs[p] == '\'')) {
      quote = lowAttrs[p];
      ++p;
    }
    size_t end = p;
    while (end < attrs.size()) {
      const char c = attrs[end];
      if (quote != '\0' ? (c == quote) : std::isspace(static_cast<unsigned char>(c))) {
        break;
      }
      ++end;
    }
    const std::string numStr(attrs.substr(p, end - p));
    char* parseEnd = nullptr;
    const long long v = std::strtoll(numStr.c_str(), &parseEnd, 10);
    if (parseEnd != numStr.c_str()) {
      outVal = static_cast<int32_t>(std::clamp<long long>(v, INT32_MIN, INT32_MAX));
      return true;
    }
    return false;
  }
  return false;
}

inline std::string trimWs(std::string_view sv) {
  size_t b = 0u;
  while (b < sv.size() && std::isspace(static_cast<unsigned char>(sv[b]))) {
    ++b;
  }
  size_t e = sv.size();
  while (e > b && std::isspace(static_cast<unsigned char>(sv[e - 1u]))) {
    --e;
  }
  return std::string(sv.substr(b, e - b));
}

}  // namespace detail

inline bool shouldParseXml(std::string_view utf8, uint32_t speakFlags) {
  if ((speakFlags & kSpfIsNotXml) != 0u) {
    return false;
  }
  if ((speakFlags & kSpfIsXml) != 0u) {
    return true;
  }
  for (char c : utf8) {
    if (std::isspace(static_cast<unsigned char>(c))) {
      continue;
    }
    return c == '<';
  }
  return false;
}

inline std::vector<SapiSegment> parseSapiMarkup(std::string_view utf8, uint32_t speakFlags,
                                                const SapiParseContext& ctx) {
  std::vector<SapiSegment> out;
  const auto initParams = dxca::generated::peripheral_sem::sanitizeSapiVoiceParams(
      ctx.baseRate, ctx.basePitch, ctx.baseVolume);
  const int32_t initRate = static_cast<int32_t>(initParams.rate);
  const int32_t initPitch = static_cast<int32_t>(initParams.pitch);
  const uint32_t initVol = static_cast<uint32_t>(initParams.volume);

  if (!shouldParseXml(utf8, speakFlags)) {
    std::string trimmed = detail::trimWs(utf8);
    if (!trimmed.empty()) {
      SapiSegment seg{};
      seg.rate = initRate;
      seg.pitch = initPitch;
      seg.volume = initVol;
      seg.textUtf8 = std::move(trimmed);
      out.push_back(std::move(seg));
    }
    return out;
  }

  struct StyleFrame {
    std::string tag;
    int32_t rate;
    int32_t pitch;
    uint32_t volume;
  };
  std::vector<StyleFrame> stack;
  stack.push_back({"", initRate, initPitch, initVol});

  auto flushText = [&](std::string_view raw) {
    std::string text = detail::trimWs(detail::unescapeXmlEntities(raw));
    if (text.empty()) {
      return;
    }
    const auto& cur = stack.back();
    if (!out.empty() && !out.back().isSilence && out.back().rate == cur.rate &&
        out.back().pitch == cur.pitch && out.back().volume == cur.volume) {
      out.back().textUtf8.push_back(' ');
      out.back().textUtf8.append(text);
    } else {
      SapiSegment seg{};
      seg.rate = cur.rate;
      seg.pitch = cur.pitch;
      seg.volume = cur.volume;
      seg.textUtf8 = std::move(text);
      out.push_back(std::move(seg));
    }
  };

  size_t pos = 0u;
  while (pos < utf8.size()) {
    const size_t lt = utf8.find('<', pos);
    if (lt == std::string_view::npos) {
      flushText(utf8.substr(pos));
      break;
    }
    if (lt > pos) {
      flushText(utf8.substr(pos, lt - pos));
    }
    const size_t gt = utf8.find('>', lt + 1u);
    if (gt == std::string_view::npos) {
      flushText(utf8.substr(lt));
      break;
    }
    std::string_view tagBody = utf8.substr(lt + 1u, gt - lt - 1u);
    pos = gt + 1u;

    const std::string bodyTrim = detail::trimWs(tagBody);
    if (bodyTrim.empty() || bodyTrim[0] == '!' || bodyTrim[0] == '?') {
      continue;
    }

    const bool closing = (bodyTrim[0] == '/');
    const bool selfClosing = (!closing && bodyTrim.back() == '/');
    size_t nameStart = closing ? 1u : 0u;
    size_t nameEnd = nameStart;
    while (nameEnd < bodyTrim.size() &&
           !std::isspace(static_cast<unsigned char>(bodyTrim[nameEnd])) &&
           bodyTrim[nameEnd] != '/') {
      ++nameEnd;
    }
    const std::string tagName =
        detail::toLowerAscii(std::string_view(bodyTrim).substr(nameStart, nameEnd - nameStart));
    const std::string_view attrs =
        (nameEnd < bodyTrim.size())
            ? std::string_view(bodyTrim).substr(nameEnd,
                                                bodyTrim.size() - nameEnd - (selfClosing ? 1u : 0u))
            : std::string_view{};

    if (closing) {
      for (size_t i = stack.size(); i > 1u; --i) {
        if (stack[i - 1u].tag == tagName) {
          stack.resize(i - 1u);
          break;
        }
      }
      continue;
    }

    if (tagName == "silence") {
      int32_t msec = 0;
      if (detail::findXmlAttrInt(attrs, "msec", msec) && msec > 0) {
        SapiSegment seg{};
        seg.isSilence = true;
        seg.silenceMs = static_cast<uint32_t>(std::min(msec, 30000));
        out.push_back(std::move(seg));
      }
      continue;
    }

    if (selfClosing) {
      // e.g. <rate absspeed="2"/> sets persistent state in current scope.
      auto& cur = stack.back();
      if (tagName == "rate") {
        int32_t v = 0;
        if (detail::findXmlAttrInt(attrs, "absspeed", v)) {
          cur.rate = std::clamp(v, -10, 10);
        } else if (detail::findXmlAttrInt(attrs, "speed", v)) {
          cur.rate = dxca::generated::peripheral_sem::applySapiXmlDelta(cur.rate, v, -10, 10);
        }
      } else if (tagName == "volume") {
        int32_t v = 0;
        if (detail::findXmlAttrInt(attrs, "level", v)) {
          cur.volume = static_cast<uint32_t>(std::clamp(v, 0, 100));
        }
      } else if (tagName == "pitch") {
        int32_t v = 0;
        if (detail::findXmlAttrInt(attrs, "absmiddle", v)) {
          cur.pitch = std::clamp(v, -10, 10);
        } else if (detail::findXmlAttrInt(attrs, "middle", v)) {
          cur.pitch = dxca::generated::peripheral_sem::applySapiXmlDelta(cur.pitch, v, -10, 10);
        }
      }
      continue;
    }

    StyleFrame next = stack.back();
    next.tag = tagName;
    if (tagName == "rate") {
      int32_t v = 0;
      if (detail::findXmlAttrInt(attrs, "absspeed", v)) {
        next.rate = std::clamp(v, -10, 10);
      } else if (detail::findXmlAttrInt(attrs, "speed", v)) {
        next.rate = dxca::generated::peripheral_sem::applySapiXmlDelta(next.rate, v, -10, 10);
      }
    } else if (tagName == "volume") {
      int32_t v = 0;
      if (detail::findXmlAttrInt(attrs, "level", v)) {
        next.volume = static_cast<uint32_t>(std::clamp(v, 0, 100));
      }
    } else if (tagName == "pitch") {
      int32_t v = 0;
      if (detail::findXmlAttrInt(attrs, "absmiddle", v)) {
        next.pitch = std::clamp(v, -10, 10);
      } else if (detail::findXmlAttrInt(attrs, "middle", v)) {
        next.pitch = dxca::generated::peripheral_sem::applySapiXmlDelta(next.pitch, v, -10, 10);
      }
    } else if (tagName == "emph") {
      next.pitch = dxca::generated::peripheral_sem::applySapiXmlDelta(next.pitch, 2, -10, 10);
    }
    stack.push_back(std::move(next));
  }
  return out;
}

struct QueuedUtterance {
  uint32_t streamNumber = 0u;
  uint32_t generation = 0u;
  std::string voiceNameOrId;
  std::vector<SapiSegment> segments;
  bool isRawWav = false;
  uint32_t rawWavDxcaFmt = 0u;
  uint32_t rawWavSampleRate = 22050u;
  uint32_t rawWavBpf = 2u;
  std::vector<uint8_t> rawWavBytes;
};

class SapiQueueState {
public:
  uint32_t enqueue(std::vector<SapiSegment> segments, std::string voiceNameOrId,
                   bool purgeBeforeSpeak) {
    if (purgeBeforeSpeak) {
      queue_.clear();
    }
    const auto g = dxca::generated::frontend_math::sapiEnqueue(nextStreamNumber_, generation_,
                                                               purgeBeforeSpeak);
    nextStreamNumber_ = static_cast<uint32_t>(g.nextStreamNumber);
    generation_ = static_cast<uint32_t>(g.nextGeneration);
    const uint32_t streamNo = static_cast<uint32_t>(g.streamNo);
    QueuedUtterance item{};
    item.streamNumber = streamNo;
    item.generation = generation_;
    item.voiceNameOrId = std::move(voiceNameOrId);
    item.segments = std::move(segments);
    queue_.push_back(std::move(item));
    lastStreamQueued_ = streamNo;
    return streamNo;
  }

  bool popNext(QueuedUtterance& outItem) {
    if (queue_.empty()) {
      return false;
    }
    outItem = std::move(queue_.front());
    queue_.pop_front();
    currentStream_ = outItem.streamNumber;
    speaking_ = true;
    return true;
  }

  void finishCurrent(uint32_t streamNo) {
    speaking_ = dxca::generated::frontend_math::sapiFinishCurrentSpeaking(currentStream_, streamNo,
                                                                          speaking_);
  }

  void purgeAll() {
    queue_.clear();
    generation_ = dxca::generated::frontend_math::sapiPurgeNextGen(generation_);
    speaking_ = false;
  }

  uint32_t generation() const noexcept { return generation_; }
  bool isSpeaking() const noexcept { return speaking_; }
  bool isIdle() const noexcept {
    return !dxca::generated::frontend_math::sapiIsRunning(speaking_, queue_.size());
  }
  uint32_t runningState() const noexcept {
    return dxca::generated::frontend_math::sapiIsRunning(speaking_, queue_.size()) ? kSprsIsSpeaking
                                                                                   : kSprsDone;
  }
  uint32_t currentStream() const noexcept { return currentStream_; }
  uint32_t lastStreamQueued() const noexcept { return lastStreamQueued_; }
  size_t pendingCount() const noexcept { return queue_.size(); }

private:
  std::deque<QueuedUtterance> queue_;
  uint32_t nextStreamNumber_ = 1u;
  uint32_t currentStream_ = 0u;
  uint32_t lastStreamQueued_ = 0u;
  uint32_t generation_ = 1u;
  bool speaking_ = false;
};

}  // namespace dxca::sapi
