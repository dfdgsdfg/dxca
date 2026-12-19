// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once

#include <stddef.h>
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
  DxcaLiveStatusSnapshot local = src;
  local.magic = DXCA_LIVE_STATUS_MAGIC;
  local.version = DXCA_LIVE_STATUS_VERSION;
  memset(local.reserved, 0, sizeof(local.reserved));

  const uint32_t cur = __atomic_load_n(&dst->seq, __ATOMIC_RELAXED);
  const uint32_t oddSeq = (cur + 1u) | 1u;
  local.seq = oddSeq;

  __atomic_store_n(&dst->seq, oddSeq, __ATOMIC_RELAXED);
  __atomic_thread_fence(__ATOMIC_RELEASE);

  const uint8_t* srcBytes = reinterpret_cast<const uint8_t*>(&local);
  uint8_t* dstBytes = reinterpret_cast<uint8_t*>(dst);
  const size_t seqOff = offsetof(DxcaLiveStatusSnapshot, seq);
  for (size_t i = 0u; i < sizeof(DxcaLiveStatusSnapshot); ++i) {
    if (i >= seqOff && i < seqOff + sizeof(dst->seq)) {
      continue;
    }
    __atomic_store_n(&dstBytes[i], srcBytes[i], __ATOMIC_RELAXED);
  }

  __atomic_store_n(&dst->seq, oddSeq + 1u, __ATOMIC_RELEASE);
}

inline bool dxcaLiveStatusRead(const DxcaLiveStatusSnapshot* src,
                               DxcaLiveStatusSnapshot* out) noexcept {
  if (!src || !out) {
    return false;
  }
  const uint8_t* srcBytes = reinterpret_cast<const uint8_t*>(src);
  for (int attempt = 0; attempt < 8; ++attempt) {
    const uint32_t s1 = __atomic_load_n(&src->seq, __ATOMIC_ACQUIRE);
    if ((s1 & 1u) != 0u) {
      continue;
    }
    uint8_t raw[sizeof(DxcaLiveStatusSnapshot)];
    for (size_t i = 0u; i < sizeof(DxcaLiveStatusSnapshot); ++i) {
      raw[i] = __atomic_load_n(&srcBytes[i], __ATOMIC_RELAXED);
    }
    __atomic_thread_fence(__ATOMIC_ACQUIRE);
    const uint32_t s2 = __atomic_load_n(&src->seq, __ATOMIC_RELAXED);
    if (s1 == s2 && s2 != 0u) {
      DxcaLiveStatusSnapshot copy{};
      memcpy(&copy, raw, sizeof(copy));
      if (copy.magic == DXCA_LIVE_STATUS_MAGIC && copy.version == DXCA_LIVE_STATUS_VERSION) {
        *out = copy;
        return true;
      }
    }
  }
  return false;
}
#endif
