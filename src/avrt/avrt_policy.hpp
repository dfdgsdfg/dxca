// SPDX-License-Identifier: LGPL-2.1-or-later
// @formal-binding: F-CFG-1.1 | lean: DxcaCore.UpperStateMachines
#pragma once

#include "dxca/audio_c.h"
#include "dxca/generated/frontend_math.generated.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <string_view>

namespace dxca::avrt {

struct AvrtTaskProfile {
  uint32_t qosClass = DXCA_THREAD_QOS_USER_INTERACTIVE;
  int32_t relativePriority = 0;
  uint32_t periodUs = 0u;
  int32_t winThreadPriority = 2;  // THREAD_PRIORITY_HIGHEST
  bool isAudioRealtime = false;
  uint32_t baseRank = 3u;
};

inline bool asciiEqIgnoreCase(std::string_view a, std::string_view b) {
  if (a.size() != b.size()) {
    return false;
  }
  for (size_t i = 0; i < a.size(); ++i) {
    char ca = a[i];
    char cb = b[i];
    if (ca >= 'A' && ca <= 'Z') ca = static_cast<char>(ca + ('a' - 'A'));
    if (cb >= 'A' && cb <= 'Z') cb = static_cast<char>(cb + ('a' - 'A'));
    if (ca != cb) {
      return false;
    }
  }
  return true;
}

inline bool lookupAvrtTask(std::string_view taskName, AvrtTaskProfile& outProfile) {
  if (taskName.empty()) {
    return false;
  }
  struct Entry {
    std::string_view name;
    AvrtTaskProfile profile;
  };
  static constexpr std::array<Entry, 9> kTasks{{
      {"Pro Audio",
       {DXCA_THREAD_QOS_REALTIME_AUDIO, 0, 10000u, 15, true, 6u}},
      {"Audio",
       {DXCA_THREAD_QOS_USER_INTERACTIVE, 0, 0u, 2, true, 5u}},
      {"Capture",
       {DXCA_THREAD_QOS_USER_INTERACTIVE, 0, 0u, 2, true, 5u}},
      {"Games",
       {DXCA_THREAD_QOS_USER_INTERACTIVE, -2, 0u, 2, false, 4u}},
      {"Playback",
       {DXCA_THREAD_QOS_USER_INTERACTIVE, -1, 0u, 1, false, 4u}},
      {"Distribution",
       {DXCA_THREAD_QOS_USER_INTERACTIVE, -2, 0u, 1, false, 3u}},
      {"DisplayPostProcessing",
       {DXCA_THREAD_QOS_USER_INITIATED, -1, 0u, 1, false, 2u}},
      {"Window Manager",
       {DXCA_THREAD_QOS_USER_INITIATED, 0, 0u, 1, false, 2u}},
      {"Multimedia",
       {DXCA_THREAD_QOS_USER_INITIATED, -2, 0u, 1, false, 1u}},
  }};
  for (const auto& entry : kTasks) {
    if (asciiEqIgnoreCase(taskName, entry.name)) {
      outProfile = entry.profile;
      return true;
    }
  }
  return false;
}

inline bool lookupAvrtTaskWide(const wchar_t* wideName, AvrtTaskProfile& outProfile) {
  if (!wideName || wideName[0] == L'\0') {
    return false;
  }
  std::array<char, 64> buf{};
  size_t n = 0u;
  while (wideName[n] != L'\0') {
    if (n + 1u >= buf.size() || static_cast<uint32_t>(wideName[n]) > 0x7Fu) {
      return false;
    }
    buf[n] = static_cast<char>(wideName[n]);
    ++n;
  }
  return lookupAvrtTask(std::string_view(buf.data(), n), outProfile);
}

inline AvrtTaskProfile combineMaxAvrtTask(const AvrtTaskProfile& a, const AvrtTaskProfile& b) {
  if (a.baseRank != b.baseRank) {
    return (a.baseRank > b.baseRank) ? a : b;
  }
  return (a.relativePriority >= b.relativePriority) ? a : b;
}

inline bool resolveAvrtPriority(
    const AvrtTaskProfile& base, int32_t avrtPriority, AvrtTaskProfile& outAdjusted) {
  const auto g = dxca::generated::frontend_math::resolveAvrtPriority(
      base.qosClass, base.winThreadPriority, base.isAudioRealtime, avrtPriority);
  if (!g.valid) {
    return false;
  }
  outAdjusted = base;
  outAdjusted.qosClass = static_cast<uint32_t>(g.qosClass);
  outAdjusted.winThreadPriority = static_cast<int32_t>(g.winPriority);
  if (avrtPriority == 2) {  // AVRT_PRIORITY_CRITICAL
    outAdjusted.relativePriority = 0;
    if (base.isAudioRealtime) {
      outAdjusted.periodUs = (base.periodUs > 0u) ? base.periodUs : 10000u;
    }
  } else if (avrtPriority == 1) {  // AVRT_PRIORITY_HIGH
    outAdjusted.relativePriority = std::clamp(base.relativePriority, -15, 0);
    if (base.qosClass == DXCA_THREAD_QOS_REALTIME_AUDIO) {
      outAdjusted.periodUs = (base.periodUs > 0u) ? base.periodUs : 10000u;
    }
  } else if (avrtPriority == 0) {  // AVRT_PRIORITY_NORMAL
    outAdjusted.relativePriority = std::clamp(base.relativePriority - 1, -15, 0);
    if (base.qosClass == DXCA_THREAD_QOS_REALTIME_AUDIO && !base.isAudioRealtime) {
      outAdjusted.periodUs = 0u;
    }
  } else if (avrtPriority == -1) {  // AVRT_PRIORITY_LOW
    outAdjusted.periodUs = 0u;
    outAdjusted.relativePriority = -4;
  } else {  // AVRT_PRIORITY_VERYLOW
    outAdjusted.periodUs = 0u;
    outAdjusted.relativePriority = -8;
  }
  return true;
}

}  // namespace dxca::avrt
