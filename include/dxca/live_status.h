// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once

#include <stdint.h>
#include <string.h>

#ifdef __cplusplus
extern "C" {
#endif

#define DXCA_LIVE_STATUS_MAGIC 0x44585354u /* 'DXST' */
#define DXCA_LIVE_STATUS_VERSION 1u

enum DxcaLiveStatusFlags {
  DXCA_STATUS_FLAG_HRTF_ACTIVE = 1u << 0,
  DXCA_STATUS_FLAG_HEADPHONE = 1u << 1,
  DXCA_STATUS_FLAG_BLUETOOTH = 1u << 2,
  DXCA_STATUS_FLAG_HEAD_TRACKING = 1u << 3,
  DXCA_STATUS_FLAG_FOCUS_MUTED = 1u << 4,
  DXCA_STATUS_FLAG_FALLBACK_CLK = 1u << 5,
  DXCA_STATUS_FLAG_CAPTURE_ACTIVE = 1u << 6,
  DXCA_STATUS_FLAG_BT_POP_GUARD = 1u << 7,
};

typedef struct DxcaLiveStatusSnapshot {
  uint32_t magic;
  uint32_t version;
  uint32_t seq;  /* Even when consistent; odd while writer updates fields. */
  uint32_t pid;
  uint32_t sampleRate;
  uint32_t periodFrames;
  uint32_t activeVoices;
  uint32_t maxVoices;
  uint32_t flags;
  uint32_t headTrackingMode;
  uint32_t focusAttenMilli;
  uint32_t hrtfConfigMode;
  uint64_t completedRenderEpoch;
  uint64_t rtUnderruns;
  uint64_t renderBlockNsMax;
  uint64_t reconfigureCount;
  uint64_t droppedPackets;
  uint64_t updatedAtMs;
  char processName[64];
  uint8_t reserved[96];
} DxcaLiveStatusSnapshot;

#ifdef __cplusplus
}

static_assert(sizeof(DxcaLiveStatusSnapshot) == 256u, "DxcaLiveStatusSnapshot must be 256 bytes");

inline void dxcaLiveStatusWrite(DxcaLiveStatusSnapshot* dst,
                                const DxcaLiveStatusSnapshot& src) noexcept {
  if (!dst) {
    return;
  }
  const uint32_t cur = __atomic_load_n(&dst->seq, __ATOMIC_RELAXED);
  const uint32_t oddSeq = (cur + 1u) | 1u;
  __atomic_store_n(&dst->seq, oddSeq, __ATOMIC_RELEASE);

  dst->magic = DXCA_LIVE_STATUS_MAGIC;
  dst->version = DXCA_LIVE_STATUS_VERSION;
  dst->pid = src.pid;
  dst->sampleRate = src.sampleRate;
  dst->periodFrames = src.periodFrames;
  dst->activeVoices = src.activeVoices;
  dst->maxVoices = src.maxVoices;
  dst->flags = src.flags;
  dst->headTrackingMode = src.headTrackingMode;
  dst->focusAttenMilli = src.focusAttenMilli;
  dst->hrtfConfigMode = src.hrtfConfigMode;
  dst->completedRenderEpoch = src.completedRenderEpoch;
  dst->rtUnderruns = src.rtUnderruns;
  dst->renderBlockNsMax = src.renderBlockNsMax;
  dst->reconfigureCount = src.reconfigureCount;
  dst->droppedPackets = src.droppedPackets;
  dst->updatedAtMs = src.updatedAtMs;
  memcpy(dst->processName, src.processName, sizeof(dst->processName));
  memset(dst->reserved, 0, sizeof(dst->reserved));

  __atomic_store_n(&dst->seq, oddSeq + 1u, __ATOMIC_RELEASE);
}

inline bool dxcaLiveStatusRead(const DxcaLiveStatusSnapshot* src,
                               DxcaLiveStatusSnapshot* out) noexcept {
  if (!src || !out) {
    return false;
  }
  for (int attempt = 0; attempt < 8; ++attempt) {
    const uint32_t s1 = __atomic_load_n(&src->seq, __ATOMIC_ACQUIRE);
    if ((s1 & 1u) != 0u) {
      continue;
    }
    DxcaLiveStatusSnapshot copy{};
    memcpy(&copy, src, sizeof(copy));
    const uint32_t s2 = __atomic_load_n(&src->seq, __ATOMIC_ACQUIRE);
    if (s1 == s2 && s2 != 0u && copy.magic == DXCA_LIVE_STATUS_MAGIC &&
        copy.version == DXCA_LIVE_STATUS_VERSION) {
      *out = copy;
      return true;
    }
  }
  return false;
}
#endif
