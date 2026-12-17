// SPDX-License-Identifier: LGPL-2.1-or-later
#include "avrt/avrt_policy.hpp"

#include <cstdio>

namespace {

using namespace dxca::avrt;

bool require(bool cond, const char* msg) {
  if (!cond) {
    std::fprintf(stderr, "[avrt-policy-spec] FAIL: %s\n", msg);
    return false;
  }
  return true;
}

}  // namespace

int main() {
  AvrtTaskProfile pro{};
  if (!require(lookupAvrtTask("Pro Audio", pro) && lookupAvrtTask("pro audio", pro) &&
                   pro.qosClass == DXCA_THREAD_QOS_REALTIME_AUDIO && pro.periodUs > 0u &&
                   pro.isAudioRealtime,
               "Pro Audio maps to REALTIME_AUDIO with case-insensitive match")) {
    return 1;
  }

  AvrtTaskProfile proWide{};
  if (!require(lookupAvrtTaskWide(L"Pro Audio", proWide) &&
                   proWide.qosClass == DXCA_THREAD_QOS_REALTIME_AUDIO,
               "Wide Pro Audio lookup matches ASCII lookup")) {
    return 1;
  }

  AvrtTaskProfile audio{};
  AvrtTaskProfile games{};
  if (!require(lookupAvrtTask("Audio", audio) && lookupAvrtTask("Games", games) &&
                   audio.qosClass == DXCA_THREAD_QOS_USER_INTERACTIVE &&
                   games.qosClass == DXCA_THREAD_QOS_USER_INTERACTIVE,
               "Audio and Games map to USER_INTERACTIVE QoS")) {
    return 1;
  }

  AvrtTaskProfile invalid{};
  if (!require(!lookupAvrtTask("UnknownTask123", invalid) && !lookupAvrtTask("", invalid) &&
                   !lookupAvrtTaskWide(nullptr, invalid),
               "Unknown or empty task names are rejected cleanly")) {
    return 1;
  }

  const AvrtTaskProfile maxProf = combineMaxAvrtTask(games, audio);
  if (!require(maxProf.baseRank == audio.baseRank,
               "combineMaxAvrtTask picks higher priority audio rank")) {
    return 1;
  }

  AvrtTaskProfile low{}, norm{}, high{}, crit{};
  if (!require(resolveAvrtPriority(audio, -2, low) &&
                   resolveAvrtPriority(audio, 0, norm) &&
                   resolveAvrtPriority(audio, 1, high) &&
                   resolveAvrtPriority(audio, 2, crit),
               "All valid AVRT_PRIORITY levels [-2..2] resolve")) {
    return 1;
  }
  if (!require(low.qosClass == DXCA_THREAD_QOS_UTILITY &&
                   norm.qosClass == DXCA_THREAD_QOS_USER_INTERACTIVE &&
                   crit.qosClass == DXCA_THREAD_QOS_REALTIME_AUDIO &&
                   crit.periodUs >= 1000u &&
                   low.winThreadPriority < norm.winThreadPriority &&
                   high.winThreadPriority <= crit.winThreadPriority,
               "Priority progression is monotonic across QoS and Win32 priorities")) {
    return 1;
  }

  if (!require(!resolveAvrtPriority(audio, -3, invalid) && !resolveAvrtPriority(audio, 3, invalid),
               "Out-of-range AVRT_PRIORITY values are rejected")) {
    return 1;
  }

  std::printf("[avrt-policy-spec] PASS (task lookup, wide lookup, max-combine, priority monotonicity)\n");
  return 0;
}
