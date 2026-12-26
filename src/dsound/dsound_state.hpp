#pragma once

#define WIN32_LEAN_AND_MEAN

#include <windows.h>
#include <objbase.h>
#include <mmsystem.h>
#include <mmreg.h>
#include <ksmedia.h>
#include <mediaobj.h>
#include <dsound.h>

#include "dsound_math.hpp"
#include "generated/frontend_math.generated.hpp"
#include "generated/spatial_ca.generated.hpp"
#include "dxca/id_space.h"
#include "protocol/com_lifecycle.hpp"
#include "winedxca_pe.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <new>
#include <vector>

namespace dxca::dsound::detail {

inline constexpr uint32_t kMaxVoices = DXCA_ID_MAX_VOICES;
inline constexpr uint32_t kMaxBuffers = DXCA_ID_MAX_BUFFERS;
inline constexpr uint32_t kDsVoiceBase = DXCA_DSOUND_VOICE_BASE;
inline constexpr uint32_t kDsVoiceEnd = DXCA_DSOUND_VOICE_BASE + DXCA_DSOUND_VOICE_COUNT;
inline constexpr uint32_t kDsBufferBase = DXCA_DSOUND_BUFFER_BASE;
inline constexpr uint32_t kDsBufferEnd = DXCA_DSOUND_BUFFER_BASE + DXCA_DSOUND_BUFFER_COUNT;
inline constexpr uint32_t kEaxEffectId = DXCA_DSOUND_EAX_EFFECT_BASE;
inline constexpr uint32_t kEaxAuxSlotId = DXCA_DSOUND_EAX_AUX_SLOT_BASE;
inline constexpr uint32_t kFxEffectBaseId = DXCA_DSOUND_FX_EFFECT_BASE;
inline constexpr uint32_t kFxAuxSlotBase = DXCA_DSOUND_FX_AUX_SLOT_BASE;

class DxcaBatchGuard {
public:
  DxcaBatchGuard() { winedxca_submit_packet(DXCA_CMD_BATCH_BEGIN, 0u, nullptr, 0u, 1, nullptr); }
  ~DxcaBatchGuard() { winedxca_submit_packet(DXCA_CMD_BATCH_END, 0u, nullptr, 0u, 1, nullptr); }
  DxcaBatchGuard(const DxcaBatchGuard&) = delete;
  DxcaBatchGuard& operator=(const DxcaBatchGuard&) = delete;
};
inline constexpr uint32_t kMaxInlinePoolUpload = 4u * 1024u * 1024u;

inline constexpr GUID kSubformatPcm = {
    0x00000001u, 0x0000u, 0x0010u, {0x80u, 0x00u, 0x00u, 0xaau, 0x00u, 0x38u, 0x9bu, 0x71u}};
inline constexpr GUID kSubformatIeeeFloat = {
    0x00000003u, 0x0000u, 0x0010u, {0x80u, 0x00u, 0x00u, 0xaau, 0x00u, 0x38u, 0x9bu, 0x71u}};

inline constexpr GUID kDefaultPlaybackGuid = {
    0xDEF00000u, 0x9C6Du, 0x47EDu, {0xAAu, 0xF1u, 0x4Du, 0xDAu, 0x8Fu, 0x2Bu, 0x5Cu, 0x03u}};
inline constexpr GUID kDefaultCaptureGuid = {
    0xDEF00001u, 0x9C6Du, 0x47EDu, {0xAAu, 0xF1u, 0x4Du, 0xDAu, 0x8Fu, 0x2Bu, 0x5Cu, 0x03u}};

inline constexpr GUID kClsidDirectSoundPrivate = {
    0x11ab3ec0u, 0x25ecu, 0x11d1u, {0xa4u, 0xd8u, 0x00u, 0xc0u, 0x4fu, 0xc2u, 0x8au, 0xcau}};

class DsGlobalState {
public:
  void ensureInit() {
    if (__atomic_load_n(&csInitState_, __ATOMIC_ACQUIRE) == 2) {
      return;
    }
    if (InterlockedCompareExchange(&csInitState_, 1, 0) == 0) {
      InitializeCriticalSection(&cs_);
      __atomic_store_n(&csInitState_, 2, __ATOMIC_RELEASE);
    } else {
      while (__atomic_load_n(&csInitState_, __ATOMIC_ACQUIRE) != 2) {
        Sleep(0);
      }
    }
  }

  bool acquireSession() {
    ensureInit();
    dxca::protocol::ScopedHierarchicalCs lock(&cs_, dxca::protocol::LockLevel::Xapo);
    const bool openOk = (sessionRefs_ == 0u) ? (winedxca_session_open() != 0) : true;
    const auto st = dxca::dsound::stepDsSessionAcquire(sessionRefs_, openOk);
    if (!st.ok) {
      return false;
    }
    if (st.resetPools) {
      voicesUsed_.fill(false);
      buffersUsed_.fill(false);
      fxSlotsUsed_.fill(false);
      voicesUsed_[0] = true;
      buffersUsed_[0] = true;
      __atomic_store_n(&playSerial_, 0ull, __ATOMIC_RELAXED);
    }
    sessionRefs_ = static_cast<uint32_t>(st.nextRefs);
    return true;
  }

  void releaseSession() {
    if (__atomic_load_n(&csInitState_, __ATOMIC_ACQUIRE) != 2) {
      return;
    }
    dxca::protocol::ScopedHierarchicalCs lock(&cs_, dxca::protocol::LockLevel::Xapo);
    const auto st = dxca::dsound::stepDsSessionRelease(sessionRefs_);
    sessionRefs_ = static_cast<uint32_t>(st.nextRefs);
    if (st.callClose) {
      winedxca_session_close();
    }
  }

  uint32_t allocVoice() {
    ensureInit();
    dxca::protocol::ScopedHierarchicalCs lock(&cs_, dxca::protocol::LockLevel::Xapo);
    uint32_t found = 0u;
    for (uint32_t i = kDsVoiceBase; i < kDsVoiceEnd; ++i) {
      if (dxca::dsound::validateDsPoolTransition(true, voicesUsed_[i])) {
        voicesUsed_[i] = true;
        found = i;
        break;
      }
    }
    return found;
  }

  void freeVoice(uint32_t id) {
    if (__atomic_load_n(&csInitState_, __ATOMIC_ACQUIRE) != 2 ||
        !dxca::dsound::validateDsSlotId(id, kDsVoiceBase, kDsVoiceEnd - kDsVoiceBase)) {
      return;
    }
    dxca::protocol::ScopedHierarchicalCs lock(&cs_, dxca::protocol::LockLevel::Xapo);
    if (dxca::dsound::validateDsPoolTransition(false, voicesUsed_[id])) {
      voicesUsed_[id] = false;
    }
  }

  uint32_t allocBuffer() {
    ensureInit();
    dxca::protocol::ScopedHierarchicalCs lock(&cs_, dxca::protocol::LockLevel::Xapo);
    uint32_t found = 0u;
    for (uint32_t i = kDsBufferBase; i < kDsBufferEnd; ++i) {
      if (dxca::dsound::validateDsPoolTransition(true, buffersUsed_[i])) {
        buffersUsed_[i] = true;
        found = i;
        break;
      }
    }
    return found;
  }

  void freeBuffer(uint32_t id) {
    if (__atomic_load_n(&csInitState_, __ATOMIC_ACQUIRE) != 2 ||
        !dxca::dsound::validateDsSlotId(id, kDsBufferBase, kDsBufferEnd - kDsBufferBase)) {
      return;
    }
    dxca::protocol::ScopedHierarchicalCs lock(&cs_, dxca::protocol::LockLevel::Xapo);
    if (dxca::dsound::validateDsPoolTransition(false, buffersUsed_[id])) {
      buffersUsed_[id] = false;
    }
  }

  uint32_t allocFxSlot() {
    ensureInit();
    dxca::protocol::ScopedHierarchicalCs lock(&cs_, dxca::protocol::LockLevel::Xapo);
    uint32_t out = 0u;
    for (uint32_t i = 0u; i < fxSlotsUsed_.size(); ++i) {
      if (dxca::dsound::validateDsPoolTransition(true, fxSlotsUsed_[i])) {
        fxSlotsUsed_[i] = true;
        out = i + 1u;
        break;
      }
    }
    return out;
  }

  void freeFxSlot(uint32_t slot) {
    if (__atomic_load_n(&csInitState_, __ATOMIC_ACQUIRE) != 2 ||
        !dxca::dsound::validateDsSlotId(slot, 1u, static_cast<uint32_t>(fxSlotsUsed_.size()))) {
      return;
    }
    dxca::protocol::ScopedHierarchicalCs lock(&cs_, dxca::protocol::LockLevel::Xapo);
    if (dxca::dsound::validateDsPoolTransition(false, fxSlotsUsed_[slot - 1u])) {
      fxSlotsUsed_[slot - 1u] = false;
    }
  }

  uint64_t nextPlaySerial() noexcept {
    return __atomic_fetch_add(&playSerial_, 1ull, __ATOMIC_RELAXED) + 1ull;
  }

  LONG addObjCount() noexcept { return InterlockedIncrement(&activeObjects_); }
  LONG decObjCount() noexcept { return InterlockedDecrement(&activeObjects_); }
  LONG objCount() const noexcept { return activeObjects_; }

  CRITICAL_SECTION cs_{};
  LONG csInitState_ = 0;
  uint32_t sessionRefs_ = 0u;
  LONG activeObjects_ = 0;
  uint64_t playSerial_ = 0u;
  std::array<bool, kMaxVoices> voicesUsed_{};
  std::array<bool, kMaxBuffers> buffersUsed_{};
  std::array<bool, 4> fxSlotsUsed_{};
};

extern DsGlobalState gState;

struct ActiveLock {
  void* p1 = nullptr;
  DWORD len1 = 0u;
  void* p2 = nullptr;
  DWORD len2 = 0u;
  uint32_t off1 = 0u;
  uint32_t off2 = 0u;
};

struct DsBufferSlab {
  dxca::protocol::TryAddRefCounter refCount{1};
  uint32_t bufferId = 0u;
  WAVEFORMATEXTENSIBLE fmt{};
  uint32_t dxcaFormat = 0u;
  uint32_t byteSize = 0u;
  uint32_t bytesPerFrame = 0u;
  bool uploadedOnce = false;
  std::vector<uint8_t> pcmBytes{};
  std::vector<ActiveLock> activeLocks{};
  CRITICAL_SECTION cs{};

  DsBufferSlab() { InitializeCriticalSection(&cs); }
  ~DsBufferSlab() { DeleteCriticalSection(&cs); }

  void addRef() noexcept { (void)refCount.addRef(); }
  void release() {
    if (refCount.release() == 0) {
      if (bufferId != 0u) {
        DxcaCmdBufferDeletePayload del{bufferId, 0u};
        winedxca_submit_packet(DXCA_CMD_BUFFER_DELETE, 0u, &del, sizeof(del), 1, nullptr);
        gState.freeBuffer(bufferId);
      }
      delete this;
    }
  }
};

class DxcaDirectSound;

inline bool isEnumeratedGuid(const GUID& g, const GUID& base) noexcept {
  for (uint32_t i = 0u; dxca::dsound::validateDsEnumeratedGuidSlot(i, 16u); ++i) {
    GUID candidate = base;
    candidate.Data4[7] = static_cast<BYTE>(candidate.Data4[7] + i);
    if (IsEqualGUID(g, candidate)) {
      return true;
    }
  }
  return false;
}

inline bool isValidDs3dVec3(const D3DVECTOR& v) noexcept {
  return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

inline bool isNonZeroDs3dVec3(const D3DVECTOR& v) noexcept {
  if (!isValidDs3dVec3(v)) return false;
  const float lenSq = v.x * v.x + v.y * v.y + v.z * v.z;
  return std::isfinite(lenSq) && lenSq > 1e-12f;
}

inline bool areValidOrientationVecs(const D3DVECTOR& f, const D3DVECTOR& t) noexcept {
  if (!isNonZeroDs3dVec3(f) || !isNonZeroDs3dVec3(t)) return false;
  const float cx = f.y * t.z - f.z * t.y;
  const float cy = f.z * t.x - f.x * t.z;
  const float cz = f.x * t.y - f.y * t.x;
  const float crossSq = cx * cx + cy * cy + cz * cz;
  if (!std::isfinite(crossSq)) return false;
  const uint64_t crossSqMicro =
      (crossSq > 1e-12f)
          ? std::max<uint64_t>(1u, static_cast<uint64_t>(std::min<double>(
                                       static_cast<double>(crossSq) * 1.0e6, 1.0e15)))
          : 0u;
  return dxca::dsound::validateDs3dOrientationNonCollinear(crossSqMicro);
}

inline float flipZFloat(float z) noexcept {
  if (!std::isfinite(z) || z == 0.0f) {
    return 0.0f;
  }
  uint32_t bits = 0u;
  std::memcpy(&bits, &z, sizeof(bits));
  const uint32_t flipped = dxca::generated::spatial_ca::flipZFloat32Bits(bits);
  float out = 0.0f;
  std::memcpy(&out, &flipped, sizeof(out));
  return out;
}

bool stagePoolSlice(const void* srcBytes, uint32_t byteLength, uint32_t* outPoolOffset);
bool isValidWaveFormat(const WAVEFORMATEX* wfx, WAVEFORMATEXTENSIBLE* outExt, uint32_t* outDxcaFmt);

}  // namespace dxca::dsound::detail
