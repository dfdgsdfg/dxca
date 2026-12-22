// DirectSound 3D listener and buffer tearoffs and deferred commit lowering.
#include "dsound_internal.hpp"

namespace dxca::dsound::detail {

float flipZFloat(float z) noexcept {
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

void DxcaDirectSound::pushListenerToUnix() {
  DS3DLISTENER lisSnap{};
  LONG primaryVolMb = 0;
  {
    dxca::protocol::ScopedHierarchicalCs devLock(&cs_, dxca::protocol::LockLevel::Lifecycle);
    lisSnap = listenerCommitted_;
    if (primaryBuffer_) {
      dxca::protocol::ScopedHierarchicalCs priLock(&primaryBuffer_->cs_,
                                                   dxca::protocol::LockLevel::Voice);
      primaryVolMb = primaryBuffer_->volumeMb_;
    }
  }

  DxcaCmdListenerPayload lp{};
  lp.pos[0] = lisSnap.vPosition.x;
  lp.pos[1] = lisSnap.vPosition.y;
  lp.pos[2] = flipZFloat(lisSnap.vPosition.z);
  lp.vel[0] = lisSnap.vVelocity.x;
  lp.vel[1] = lisSnap.vVelocity.y;
  lp.vel[2] = flipZFloat(lisSnap.vVelocity.z);
  lp.at[0] = lisSnap.vOrientFront.x;
  lp.at[1] = lisSnap.vOrientFront.y;
  lp.at[2] = flipZFloat(lisSnap.vOrientFront.z);
  lp.up[0] = lisSnap.vOrientTop.x;
  lp.up[1] = lisSnap.vOrientTop.y;
  lp.up[2] = flipZFloat(lisSnap.vOrientTop.z);
  lp.gain = dxca::dsound::dsoundVolumeMbToGain(primaryVolMb);
  winedxca_submit_packet(DXCA_CMD_SET_LISTENER, 0u, &lp, sizeof(lp), 0, nullptr);

  const DxcaRuntimeConfig* cfg = winedxca_get_config();
  DxcaCmdGlobalModelPayload gm{};
  gm.distanceModel = DXCA_DIST_INVERSE_CLAMPED;
  gm.dopplerFactor = lisSnap.flDopplerFactor;
  gm.dopplerVelocity = 1.0f;
  const uint64_t dfMicro =
      (std::isfinite(lisSnap.flDistanceFactor) && lisSnap.flDistanceFactor > 0.0f)
          ? static_cast<uint64_t>(std::max<int64_t>(
                1, dxca::efx_ir::quantizeFiniteI64(lisSnap.flDistanceFactor, 1.0e6, 1000000)))
          : 0u;
  gm.speedOfSound = static_cast<float>(dxca::dsound::computeDsSpeedOfSoundMm(dfMicro)) * 0.001f;
  gm.resamplerMode = cfg ? cfg->resamplerMode : DXCA_RESAMPLER_LINEAR;
  gm.eaxEnabled = cfg ? cfg->eaxEnabled : 1u;
  winedxca_submit_packet(DXCA_CMD_SET_GLOBAL_MODEL, 0u, &gm, sizeof(gm), 0, nullptr);
}

void DxcaDirectSound::commitAllDeferred3D() {
  DxcaBatchGuard batch;
  bool pubEax10 = false;
  bool pubEax20 = false;
  bool pubEax30 = false;
  bool pubEax45Slot[4] = {false, false, false, false};

  std::vector<DxcaDirectSoundBuffer*> snapshot;
  {
    dxca::protocol::ScopedHierarchicalCs devLock(&cs_, dxca::protocol::LockLevel::Lifecycle);
    if (const auto tr = dxca::efx_ir::stepEaxDeferred(listenerDirty_, "Commit"); tr.publishesLive) {
      listenerCommitted_ = listenerDeferred_;
      listenerDirty_ = tr.nextDirty;
    }
    if (const auto tr = dxca::efx_ir::stepEaxDeferred(eax10Dirty_, "Commit"); tr.publishesLive) {
      eax10Committed_ = eax10Deferred_;
      eax10Dirty_ = tr.nextDirty;
      pubEax10 = true;
    }
    if (const auto tr = dxca::efx_ir::stepEaxDeferred(eax20Dirty_, "Commit"); tr.publishesLive) {
      eaxCommitted_ = eaxDeferred_;
      eax20Dirty_ = tr.nextDirty;
      pubEax20 = true;
    }
    if (const auto tr = dxca::efx_ir::stepEaxDeferred(eax30Dirty_, "Commit"); tr.publishesLive) {
      eax30Committed_ = eax30Deferred_;
      eax30Dirty_ = tr.nextDirty;
      pubEax30 = true;
    }
    if (const auto tr = dxca::efx_ir::stepEaxDeferred(eax45ContextDirty_, "Commit");
        tr.publishesLive) {
      eax45Context_ = eax45ContextDeferred_;
      eax45ContextDirty_ = tr.nextDirty;
    }
    for (uint32_t s = 0u; s < 4u; ++s) {
      if (const auto tr = dxca::efx_ir::stepEaxDeferred(eax45SlotDirty_[s], "Commit");
          tr.publishesLive) {
        eax45Slots_[s] = eax45SlotsDeferred_[s];
        eax45SlotDirty_[s] = tr.nextDirty;
        pubEax45Slot[s] = true;
      }
    }
    snapshot.reserve(buffers_.size());
    for (auto* b : buffers_) {
      if (b && b->tryAddRefInternal()) {
        snapshot.push_back(b);
      }
    }
  }

  pushListenerToUnix();
  if (pubEax10) commitEax10ToUnix();
  if (pubEax20) commitEaxListenerToUnix();
  if (pubEax30) commitEax30ToUnix();
  for (uint32_t s = 0u; s < 4u; ++s) {
    if (pubEax45Slot[s]) commitEax45SlotToUnix(s);
  }

  for (auto* b : snapshot) {
    b->flushDeferred3D();
    b->releaseInternal();
  }
}

void DxcaDirectSound::refresh3DBuffers() {
  std::vector<DxcaDirectSoundBuffer*> snapshot;
  {
    dxca::protocol::ScopedHierarchicalCs devLock(&cs_, dxca::protocol::LockLevel::Lifecycle);
    snapshot.reserve(buffers_.size());
    for (auto* b : buffers_) {
      if (b && !b->isPrimary_ && (b->flags_ & DSBCAPS_CTRL3D) != 0u && b->tryAddRefInternal()) {
        snapshot.push_back(b);
      }
    }
  }

  // Strict lock hierarchy: pushVoiceParams() acquires device_->cs_ (Lifecycle) then b->cs_ (Voice).
  for (auto* b : snapshot) {
    b->pushVoiceParams();
    b->releaseInternal();
  }
}

void DxcaDirectSoundBuffer::flushDeferred3D() {
  bool needPush = false;
  {
    dxca::protocol::ScopedHierarchicalCs voiceLock(&cs_, dxca::protocol::LockLevel::Voice);
    needPush = !isPrimary_ && (flags_ & DSBCAPS_CTRL3D);
    if (const auto tr = dxca::efx_ir::stepEaxDeferred(ds3dDirty_, "Commit"); tr.publishesLive) {
      ds3dCommitted_ = ds3dDeferred_;
      ds3dDirty_ = tr.nextDirty;
      needPush = true;
    }
    if (const auto tr = dxca::efx_ir::stepEaxDeferred(eaxBufDirty_, "Commit"); tr.publishesLive) {
      eaxBufCommitted_ = eaxBufDeferred_;
      eaxBufDirty_ = tr.nextDirty;
      if (activeEaxVersion_ < 2u) {
        activeEaxVersion_ = 2u;
      }
      needPush = true;
    }
    if (const auto tr = dxca::efx_ir::stepEaxDeferred(eax30BufDirty_, "Commit"); tr.publishesLive) {
      eax30BufCommitted_ = eax30BufDeferred_;
      eax30BufDirty_ = tr.nextDirty;
      if (activeEaxVersion_ < 3u) {
        activeEaxVersion_ = 3u;
      }
      needPush = true;
    }
    if (const auto tr = dxca::efx_ir::stepEaxDeferred(eax45SourceDirty_, "Commit");
        tr.publishesLive) {
      eax45Source_ = eax45SourceDeferred_;
      eax45SourceDirty_ = tr.nextDirty;
      activeEaxVersion_ = 4u;
      needPush = true;
    }
  }
  if (needPush) {
    pushVoiceParams();
  }
}

HRESULT WINAPI DxcaDirectSoundBuffer::ListenerTearoff::QueryInterface(REFIID riid, void** ppv) {
  return owner_->QueryInterface(riid, ppv);
}
ULONG WINAPI DxcaDirectSoundBuffer::ListenerTearoff::AddRef() {
  return owner_->addRefInterface(owner_->refListener_);
}
ULONG WINAPI DxcaDirectSoundBuffer::ListenerTearoff::Release() {
  return owner_->releaseInterface(owner_->refListener_);
}

HRESULT WINAPI DxcaDirectSoundBuffer::ListenerTearoff::GetAllParameters(LPDS3DLISTENER lp) {
  if (!lp ||
      !dxca::dsound::validateDsStructSize(lp->dwSize,
                                          static_cast<uint32_t>(sizeof(DS3DLISTENER)))) {
    return DSERR_INVALIDPARAM;
  }
  auto* ds = owner_->device_;
  dxca::protocol::ScopedHierarchicalCs devLock(&ds->cs_, dxca::protocol::LockLevel::Lifecycle);
  *lp = ds->listenerCommitted_;
  return DS_OK;
}
HRESULT WINAPI DxcaDirectSoundBuffer::ListenerTearoff::GetDistanceFactor(LPD3DVALUE v) {
  if (!v) return DSERR_INVALIDPARAM;
  auto* ds = owner_->device_;
  dxca::protocol::ScopedHierarchicalCs devLock(&ds->cs_, dxca::protocol::LockLevel::Lifecycle);
  *v = ds->listenerCommitted_.flDistanceFactor;
  return DS_OK;
}
HRESULT WINAPI DxcaDirectSoundBuffer::ListenerTearoff::GetDopplerFactor(LPD3DVALUE v) {
  if (!v) return DSERR_INVALIDPARAM;
  auto* ds = owner_->device_;
  dxca::protocol::ScopedHierarchicalCs devLock(&ds->cs_, dxca::protocol::LockLevel::Lifecycle);
  *v = ds->listenerCommitted_.flDopplerFactor;
  return DS_OK;
}
HRESULT WINAPI DxcaDirectSoundBuffer::ListenerTearoff::GetOrientation(LPD3DVECTOR f,
                                                                      LPD3DVECTOR t) {
  auto* ds = owner_->device_;
  dxca::protocol::ScopedHierarchicalCs devLock(&ds->cs_, dxca::protocol::LockLevel::Lifecycle);
  if (f) *f = ds->listenerCommitted_.vOrientFront;
  if (t) *t = ds->listenerCommitted_.vOrientTop;
  return DS_OK;
}
HRESULT WINAPI DxcaDirectSoundBuffer::ListenerTearoff::GetPosition(LPD3DVECTOR p) {
  if (!p) return DSERR_INVALIDPARAM;
  auto* ds = owner_->device_;
  dxca::protocol::ScopedHierarchicalCs devLock(&ds->cs_, dxca::protocol::LockLevel::Lifecycle);
  *p = ds->listenerCommitted_.vPosition;
  return DS_OK;
}
HRESULT WINAPI DxcaDirectSoundBuffer::ListenerTearoff::GetRolloffFactor(LPD3DVALUE v) {
  if (!v) return DSERR_INVALIDPARAM;
  auto* ds = owner_->device_;
  dxca::protocol::ScopedHierarchicalCs devLock(&ds->cs_, dxca::protocol::LockLevel::Lifecycle);
  *v = ds->listenerCommitted_.flRolloffFactor;
  return DS_OK;
}
HRESULT WINAPI DxcaDirectSoundBuffer::ListenerTearoff::GetVelocity(LPD3DVECTOR v) {
  if (!v) return DSERR_INVALIDPARAM;
  auto* ds = owner_->device_;
  dxca::protocol::ScopedHierarchicalCs devLock(&ds->cs_, dxca::protocol::LockLevel::Lifecycle);
  *v = ds->listenerCommitted_.vVelocity;
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSoundBuffer::ListenerTearoff::SetAllParameters(LPCDS3DLISTENER lp,
                                                                        DWORD dwApply) {
  if (!lp || !dxca::dsound::validateDs3dApply(dwApply) ||
      !dxca::dsound::validateDsStructSize(lp->dwSize,
                                          static_cast<uint32_t>(sizeof(DS3DLISTENER))) ||
      !isValidDs3dVec3(lp->vPosition) || !isValidDs3dVec3(lp->vVelocity) ||
      !areValidOrientationVecs(lp->vOrientFront, lp->vOrientTop) ||
      !std::isfinite(lp->flDistanceFactor) || !std::isfinite(lp->flDopplerFactor) ||
      !std::isfinite(lp->flRolloffFactor)) {
    return DSERR_INVALIDPARAM;
  }
  const int64_t dfMicro =
      (lp->flDistanceFactor > 0.0f)
          ? std::max<int64_t>(1, dxca::efx_ir::quantizeFiniteI64(lp->flDistanceFactor, 1.0e6, 1))
          : 0;
  if (!dxca::dsound::validateDs3dListenerScalars(
          dfMicro, dxca::efx_ir::quantizeFiniteI64(lp->flDopplerFactor, 1000.0, -1),
          dxca::efx_ir::quantizeFiniteI64(lp->flRolloffFactor, 1000.0, -1))) {
    return DSERR_INVALIDPARAM;
  }
  auto* ds = owner_->device_;
  bool needPush = false;
  bool refresh3d = false;
  {
    dxca::protocol::ScopedHierarchicalCs devLock(&ds->cs_, dxca::protocol::LockLevel::Lifecycle);
    ds->listenerDeferred_ = *lp;
    const auto tr = dxca::efx_ir::stepEaxDeferred(
        ds->listenerDirty_, (dwApply == DS3D_DEFERRED) ? "SetDeferred" : "SetImmediate");
    ds->listenerDirty_ = tr.nextDirty;
    if (tr.publishesLive) {
      refresh3d = (ds->listenerCommitted_.flRolloffFactor != lp->flRolloffFactor) ||
                  (ds->listenerCommitted_.vPosition.x != lp->vPosition.x) ||
                  (ds->listenerCommitted_.vPosition.y != lp->vPosition.y) ||
                  (ds->listenerCommitted_.vPosition.z != lp->vPosition.z);
      ds->listenerCommitted_ = *lp;
      needPush = true;
    }
  }
  if (needPush) {
    ds->pushListenerToUnix();
    if (refresh3d) {
      ds->refresh3DBuffers();
    }
  }
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSoundBuffer::ListenerTearoff::SetDistanceFactor(D3DVALUE v,
                                                                         DWORD dwApply) {
  if (!dxca::dsound::validateDs3dApply(dwApply) || !std::isfinite(v)) {
    return DSERR_INVALIDPARAM;
  }
  const int64_t dfMicro =
      (v > 0.0f) ? std::max<int64_t>(1, dxca::efx_ir::quantizeFiniteI64(v, 1.0e6, 1)) : 0;
  if (!dxca::dsound::validateDs3dListenerScalars(dfMicro, 0, 0)) {
    return DSERR_INVALIDPARAM;
  }
  auto* ds = owner_->device_;
  bool needPush = false;
  {
    dxca::protocol::ScopedHierarchicalCs devLock(&ds->cs_, dxca::protocol::LockLevel::Lifecycle);
    ds->listenerDeferred_.flDistanceFactor = v;
    if (dwApply == DS3D_DEFERRED) {
      ds->listenerDirty_ = dxca::efx_ir::stepEaxDeferred(ds->listenerDirty_, "SetDeferred").nextDirty;
    } else {
      ds->listenerCommitted_.flDistanceFactor = v;
      needPush = true;
    }
  }
  if (needPush) ds->pushListenerToUnix();
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSoundBuffer::ListenerTearoff::SetDopplerFactor(D3DVALUE v, DWORD dwApply) {
  if (!dxca::dsound::validateDs3dApply(dwApply) || !std::isfinite(v) ||
      !dxca::dsound::validateDs3dListenerScalars(
          1, dxca::efx_ir::quantizeFiniteI64(v, 1000.0, -1), 0)) {
    return DSERR_INVALIDPARAM;
  }
  auto* ds = owner_->device_;
  bool needPush = false;
  {
    dxca::protocol::ScopedHierarchicalCs devLock(&ds->cs_, dxca::protocol::LockLevel::Lifecycle);
    ds->listenerDeferred_.flDopplerFactor = v;
    if (dwApply == DS3D_DEFERRED) {
      ds->listenerDirty_ = dxca::efx_ir::stepEaxDeferred(ds->listenerDirty_, "SetDeferred").nextDirty;
    } else {
      ds->listenerCommitted_.flDopplerFactor = v;
      needPush = true;
    }
  }
  if (needPush) ds->pushListenerToUnix();
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSoundBuffer::ListenerTearoff::SetOrientation(
    D3DVALUE xf, D3DVALUE yf, D3DVALUE zf, D3DVALUE xt, D3DVALUE yt, D3DVALUE zt, DWORD dwApply) {
  if (!dxca::dsound::validateDs3dApply(dwApply) ||
      !areValidOrientationVecs({xf, yf, zf}, {xt, yt, zt})) {
    return DSERR_INVALIDPARAM;
  }
  auto* ds = owner_->device_;
  bool needPush = false;
  {
    dxca::protocol::ScopedHierarchicalCs devLock(&ds->cs_, dxca::protocol::LockLevel::Lifecycle);
    ds->listenerDeferred_.vOrientFront = {xf, yf, zf};
    ds->listenerDeferred_.vOrientTop = {xt, yt, zt};
    if (dwApply == DS3D_DEFERRED) {
      ds->listenerDirty_ = dxca::efx_ir::stepEaxDeferred(ds->listenerDirty_, "SetDeferred").nextDirty;
    } else {
      ds->listenerCommitted_.vOrientFront = {xf, yf, zf};
      ds->listenerCommitted_.vOrientTop = {xt, yt, zt};
      needPush = true;
    }
  }
  if (needPush) ds->pushListenerToUnix();
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSoundBuffer::ListenerTearoff::SetPosition(D3DVALUE x,
                                                                   D3DVALUE y,
                                                                   D3DVALUE z,
                                                                   DWORD dwApply) {
  if (!dxca::dsound::validateDs3dApply(dwApply) || !std::isfinite(x) || !std::isfinite(y) ||
      !std::isfinite(z)) {
    return DSERR_INVALIDPARAM;
  }
  auto* ds = owner_->device_;
  bool needPush = false;
  {
    dxca::protocol::ScopedHierarchicalCs devLock(&ds->cs_, dxca::protocol::LockLevel::Lifecycle);
    ds->listenerDeferred_.vPosition = {x, y, z};
    if (dwApply == DS3D_DEFERRED) {
      ds->listenerDirty_ = dxca::efx_ir::stepEaxDeferred(ds->listenerDirty_, "SetDeferred").nextDirty;
    } else {
      ds->listenerCommitted_.vPosition = {x, y, z};
      needPush = true;
    }
  }
  if (needPush) {
    ds->pushListenerToUnix();
    ds->refresh3DBuffers();
  }
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSoundBuffer::ListenerTearoff::SetRolloffFactor(D3DVALUE v, DWORD dwApply) {
  if (!dxca::dsound::validateDs3dApply(dwApply) || !std::isfinite(v) ||
      !dxca::dsound::validateDs3dListenerScalars(
          1, 0, dxca::efx_ir::quantizeFiniteI64(v, 1000.0, -1))) {
    return DSERR_INVALIDPARAM;
  }
  auto* ds = owner_->device_;
  bool needPush = false;
  {
    dxca::protocol::ScopedHierarchicalCs devLock(&ds->cs_, dxca::protocol::LockLevel::Lifecycle);
    ds->listenerDeferred_.flRolloffFactor = v;
    if (dwApply == DS3D_DEFERRED) {
      ds->listenerDirty_ = dxca::efx_ir::stepEaxDeferred(ds->listenerDirty_, "SetDeferred").nextDirty;
    } else {
      ds->listenerCommitted_.flRolloffFactor = v;
      needPush = true;
    }
  }
  if (needPush) {
    ds->pushListenerToUnix();
    ds->refresh3DBuffers();
  }
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSoundBuffer::ListenerTearoff::SetVelocity(D3DVALUE x,
                                                                   D3DVALUE y,
                                                                   D3DVALUE z,
                                                                   DWORD dwApply) {
  if (!dxca::dsound::validateDs3dApply(dwApply) || !std::isfinite(x) || !std::isfinite(y) ||
      !std::isfinite(z)) {
    return DSERR_INVALIDPARAM;
  }
  auto* ds = owner_->device_;
  bool needPush = false;
  {
    dxca::protocol::ScopedHierarchicalCs devLock(&ds->cs_, dxca::protocol::LockLevel::Lifecycle);
    ds->listenerDeferred_.vVelocity = {x, y, z};
    if (dwApply == DS3D_DEFERRED) {
      ds->listenerDirty_ = dxca::efx_ir::stepEaxDeferred(ds->listenerDirty_, "SetDeferred").nextDirty;
    } else {
      ds->listenerCommitted_.vVelocity = {x, y, z};
      needPush = true;
    }
  }
  if (needPush) ds->pushListenerToUnix();
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSoundBuffer::ListenerTearoff::CommitDeferredSettings() {
  owner_->device_->commitAllDeferred3D();
  return DS_OK;
}

// --- IDirectSound3DBuffer ---

HRESULT WINAPI DxcaDirectSoundBuffer::Buffer3DTearoff::QueryInterface(REFIID riid, void** ppv) {
  return owner_->QueryInterface(riid, ppv);
}
ULONG WINAPI DxcaDirectSoundBuffer::Buffer3DTearoff::AddRef() {
  return owner_->addRefInterface(owner_->ref3d_);
}
ULONG WINAPI DxcaDirectSoundBuffer::Buffer3DTearoff::Release() {
  return owner_->releaseInterface(owner_->ref3d_);
}

HRESULT WINAPI DxcaDirectSoundBuffer::Buffer3DTearoff::GetAllParameters(LPDS3DBUFFER lp) {
  if (!lp ||
      !dxca::dsound::validateDsStructSize(lp->dwSize, static_cast<uint32_t>(sizeof(DS3DBUFFER)))) {
    return DSERR_INVALIDPARAM;
  }
  dxca::protocol::ScopedHierarchicalCs bufLock(&owner_->cs_, dxca::protocol::LockLevel::Voice);
  *lp = owner_->ds3dCommitted_;
  return DS_OK;
}
HRESULT WINAPI DxcaDirectSoundBuffer::Buffer3DTearoff::GetConeAngles(LPDWORD i, LPDWORD o) {
  dxca::protocol::ScopedHierarchicalCs bufLock(&owner_->cs_, dxca::protocol::LockLevel::Voice);
  if (i) *i = owner_->ds3dCommitted_.dwInsideConeAngle;
  if (o) *o = owner_->ds3dCommitted_.dwOutsideConeAngle;
  return DS_OK;
}
HRESULT WINAPI DxcaDirectSoundBuffer::Buffer3DTearoff::GetConeOrientation(LPD3DVECTOR v) {
  if (!v) return DSERR_INVALIDPARAM;
  dxca::protocol::ScopedHierarchicalCs bufLock(&owner_->cs_, dxca::protocol::LockLevel::Voice);
  *v = owner_->ds3dCommitted_.vConeOrientation;
  return DS_OK;
}
HRESULT WINAPI DxcaDirectSoundBuffer::Buffer3DTearoff::GetConeOutsideVolume(LPLONG v) {
  if (!v) return DSERR_INVALIDPARAM;
  dxca::protocol::ScopedHierarchicalCs bufLock(&owner_->cs_, dxca::protocol::LockLevel::Voice);
  *v = owner_->ds3dCommitted_.lConeOutsideVolume;
  return DS_OK;
}
HRESULT WINAPI DxcaDirectSoundBuffer::Buffer3DTearoff::GetMaxDistance(LPD3DVALUE v) {
  if (!v) return DSERR_INVALIDPARAM;
  dxca::protocol::ScopedHierarchicalCs bufLock(&owner_->cs_, dxca::protocol::LockLevel::Voice);
  *v = owner_->ds3dCommitted_.flMaxDistance;
  return DS_OK;
}
HRESULT WINAPI DxcaDirectSoundBuffer::Buffer3DTearoff::GetMinDistance(LPD3DVALUE v) {
  if (!v) return DSERR_INVALIDPARAM;
  dxca::protocol::ScopedHierarchicalCs bufLock(&owner_->cs_, dxca::protocol::LockLevel::Voice);
  *v = owner_->ds3dCommitted_.flMinDistance;
  return DS_OK;
}
HRESULT WINAPI DxcaDirectSoundBuffer::Buffer3DTearoff::GetMode(LPDWORD v) {
  if (!v) return DSERR_INVALIDPARAM;
  dxca::protocol::ScopedHierarchicalCs bufLock(&owner_->cs_, dxca::protocol::LockLevel::Voice);
  *v = owner_->ds3dCommitted_.dwMode;
  return DS_OK;
}
HRESULT WINAPI DxcaDirectSoundBuffer::Buffer3DTearoff::GetPosition(LPD3DVECTOR v) {
  if (!v) return DSERR_INVALIDPARAM;
  dxca::protocol::ScopedHierarchicalCs bufLock(&owner_->cs_, dxca::protocol::LockLevel::Voice);
  *v = owner_->ds3dCommitted_.vPosition;
  return DS_OK;
}
HRESULT WINAPI DxcaDirectSoundBuffer::Buffer3DTearoff::GetVelocity(LPD3DVECTOR v) {
  if (!v) return DSERR_INVALIDPARAM;
  dxca::protocol::ScopedHierarchicalCs bufLock(&owner_->cs_, dxca::protocol::LockLevel::Voice);
  *v = owner_->ds3dCommitted_.vVelocity;
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSoundBuffer::Buffer3DTearoff::SetAllParameters(LPCDS3DBUFFER lp,
                                                                        DWORD dwApply) {
  if (!lp || !dxca::dsound::validateDs3dApply(dwApply) ||
      !dxca::dsound::validateDsStructSize(lp->dwSize, static_cast<uint32_t>(sizeof(DS3DBUFFER))) ||
      !isValidDs3dVec3(lp->vPosition) || !isValidDs3dVec3(lp->vVelocity) ||
      !isNonZeroDs3dVec3(lp->vConeOrientation) || !std::isfinite(lp->flMinDistance) ||
      !std::isfinite(lp->flMaxDistance)) {
    return DSERR_INVALIDPARAM;
  }
  const int64_t mnMicro =
      (lp->flMinDistance > 0.0f)
          ? std::max<int64_t>(1, dxca::efx_ir::quantizeFiniteI64(lp->flMinDistance, 1.0e6, 1))
          : 0;
  const int64_t mxMicro =
      (lp->flMaxDistance > 0.0f)
          ? std::max<int64_t>(1, dxca::efx_ir::quantizeFiniteI64(lp->flMaxDistance, 1.0e6, 1))
          : 0;
  if (lp->flMinDistance > lp->flMaxDistance ||
      !dxca::dsound::validateDs3dBufferScalars(lp->dwInsideConeAngle, lp->dwOutsideConeAngle,
                                               lp->dwMode, mnMicro, mxMicro,
                                               lp->lConeOutsideVolume)) {
    return DSERR_INVALIDPARAM;
  }
  bool needPush = false;
  {
    dxca::protocol::ScopedHierarchicalCs bufLock(&owner_->cs_, dxca::protocol::LockLevel::Voice);
    owner_->ds3dDeferred_ = *lp;
    const auto tr = dxca::efx_ir::stepEaxDeferred(
        owner_->ds3dDirty_, (dwApply == DS3D_DEFERRED) ? "SetDeferred" : "SetImmediate");
    owner_->ds3dDirty_ = tr.nextDirty;
    if (tr.publishesLive) {
      owner_->ds3dCommitted_ = *lp;
      needPush = true;
    }
  }
  if (needPush) owner_->pushVoiceParams();
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSoundBuffer::Buffer3DTearoff::SetConeAngles(DWORD inDeg,
                                                                     DWORD outDeg,
                                                                     DWORD dwApply) {
  if (!dxca::dsound::validateDs3dApply(dwApply) ||
      !dxca::dsound::validateDs3dBufferScalars(inDeg, outDeg, 0u, 1, 1, 0)) {
    return DSERR_INVALIDPARAM;
  }
  bool needPush = false;
  {
    dxca::protocol::ScopedHierarchicalCs bufLock(&owner_->cs_, dxca::protocol::LockLevel::Voice);
    owner_->ds3dDeferred_.dwInsideConeAngle = inDeg;
    owner_->ds3dDeferred_.dwOutsideConeAngle = outDeg;
    if (dwApply == DS3D_DEFERRED) {
      owner_->ds3dDirty_ =
          dxca::efx_ir::stepEaxDeferred(owner_->ds3dDirty_, "SetDeferred").nextDirty;
    } else {
      owner_->ds3dCommitted_.dwInsideConeAngle = inDeg;
      owner_->ds3dCommitted_.dwOutsideConeAngle = outDeg;
      needPush = true;
    }
  }
  if (needPush) owner_->pushVoiceParams();
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSoundBuffer::Buffer3DTearoff::SetConeOrientation(D3DVALUE x,
                                                                          D3DVALUE y,
                                                                          D3DVALUE z,
                                                                          DWORD dwApply) {
  if (!dxca::dsound::validateDs3dApply(dwApply) || !isNonZeroDs3dVec3({x, y, z})) {
    return DSERR_INVALIDPARAM;
  }
  bool needPush = false;
  {
    dxca::protocol::ScopedHierarchicalCs bufLock(&owner_->cs_, dxca::protocol::LockLevel::Voice);
    owner_->ds3dDeferred_.vConeOrientation = {x, y, z};
    if (dwApply == DS3D_DEFERRED) {
      owner_->ds3dDirty_ =
          dxca::efx_ir::stepEaxDeferred(owner_->ds3dDirty_, "SetDeferred").nextDirty;
    } else {
      owner_->ds3dCommitted_.vConeOrientation = {x, y, z};
      needPush = true;
    }
  }
  if (needPush) owner_->pushVoiceParams();
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSoundBuffer::Buffer3DTearoff::SetConeOutsideVolume(LONG v, DWORD dwApply) {
  if (!dxca::dsound::validateDs3dApply(dwApply) ||
      !dxca::dsound::validateDs3dBufferScalars(0u, 0u, 0u, 1, 1, v)) {
    return DSERR_INVALIDPARAM;
  }
  bool needPush = false;
  {
    dxca::protocol::ScopedHierarchicalCs bufLock(&owner_->cs_, dxca::protocol::LockLevel::Voice);
    owner_->ds3dDeferred_.lConeOutsideVolume = v;
    if (dwApply == DS3D_DEFERRED) {
      owner_->ds3dDirty_ =
          dxca::efx_ir::stepEaxDeferred(owner_->ds3dDirty_, "SetDeferred").nextDirty;
    } else {
      owner_->ds3dCommitted_.lConeOutsideVolume = v;
      needPush = true;
    }
  }
  if (needPush) owner_->pushVoiceParams();
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSoundBuffer::Buffer3DTearoff::SetMaxDistance(D3DVALUE v, DWORD dwApply) {
  if (!dxca::dsound::validateDs3dApply(dwApply) || !std::isfinite(v)) {
    return DSERR_INVALIDPARAM;
  }
  const int64_t mxMicro =
      (v > 0.0f) ? std::max<int64_t>(1, dxca::efx_ir::quantizeFiniteI64(v, 1.0e6, 1)) : 0;
  bool needPush = false;
  {
    dxca::protocol::ScopedHierarchicalCs bufLock(&owner_->cs_, dxca::protocol::LockLevel::Voice);
    const float refMin = (dwApply == DS3D_DEFERRED) ? owner_->ds3dDeferred_.flMinDistance
                                                    : owner_->ds3dCommitted_.flMinDistance;
    const int64_t mnMicro =
        (refMin > 0.0f) ? std::max<int64_t>(1, dxca::efx_ir::quantizeFiniteI64(refMin, 1.0e6, 1))
                        : 0;
    if (v < refMin || !dxca::dsound::validateDs3dBufferScalars(0u, 0u, 0u, mnMicro, mxMicro, 0)) {
      return DSERR_INVALIDPARAM;
    }
    owner_->ds3dDeferred_.flMaxDistance = v;
    if (dwApply == DS3D_DEFERRED) {
      owner_->ds3dDirty_ =
          dxca::efx_ir::stepEaxDeferred(owner_->ds3dDirty_, "SetDeferred").nextDirty;
    } else {
      owner_->ds3dCommitted_.flMaxDistance = v;
      needPush = true;
    }
  }
  if (needPush) owner_->pushVoiceParams();
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSoundBuffer::Buffer3DTearoff::SetMinDistance(D3DVALUE v, DWORD dwApply) {
  if (!dxca::dsound::validateDs3dApply(dwApply) || !std::isfinite(v)) {
    return DSERR_INVALIDPARAM;
  }
  const int64_t mnMicro =
      (v > 0.0f) ? std::max<int64_t>(1, dxca::efx_ir::quantizeFiniteI64(v, 1.0e6, 1)) : 0;
  bool needPush = false;
  {
    dxca::protocol::ScopedHierarchicalCs bufLock(&owner_->cs_, dxca::protocol::LockLevel::Voice);
    const float refMax = (dwApply == DS3D_DEFERRED) ? owner_->ds3dDeferred_.flMaxDistance
                                                    : owner_->ds3dCommitted_.flMaxDistance;
    const int64_t mxMicro =
        (refMax > 0.0f) ? std::max<int64_t>(1, dxca::efx_ir::quantizeFiniteI64(refMax, 1.0e6, 1))
                        : 0;
    if (v > refMax || !dxca::dsound::validateDs3dBufferScalars(0u, 0u, 0u, mnMicro, mxMicro, 0)) {
      return DSERR_INVALIDPARAM;
    }
    owner_->ds3dDeferred_.flMinDistance = v;
    if (dwApply == DS3D_DEFERRED) {
      owner_->ds3dDirty_ =
          dxca::efx_ir::stepEaxDeferred(owner_->ds3dDirty_, "SetDeferred").nextDirty;
    } else {
      owner_->ds3dCommitted_.flMinDistance = v;
      needPush = true;
    }
  }
  if (needPush) owner_->pushVoiceParams();
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSoundBuffer::Buffer3DTearoff::SetMode(DWORD m, DWORD dwApply) {
  if (!dxca::dsound::validateDs3dApply(dwApply) ||
      !dxca::dsound::validateDs3dBufferScalars(0u, 0u, m, 1, 1, 0)) {
    return DSERR_INVALIDPARAM;
  }
  bool needPush = false;
  {
    dxca::protocol::ScopedHierarchicalCs bufLock(&owner_->cs_, dxca::protocol::LockLevel::Voice);
    owner_->ds3dDeferred_.dwMode = m;
    if (dwApply == DS3D_DEFERRED) {
      owner_->ds3dDirty_ =
          dxca::efx_ir::stepEaxDeferred(owner_->ds3dDirty_, "SetDeferred").nextDirty;
    } else {
      owner_->ds3dCommitted_.dwMode = m;
      needPush = true;
    }
  }
  if (needPush) owner_->pushVoiceParams();
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSoundBuffer::Buffer3DTearoff::SetPosition(D3DVALUE x,
                                                                   D3DVALUE y,
                                                                   D3DVALUE z,
                                                                   DWORD dwApply) {
  if (!dxca::dsound::validateDs3dApply(dwApply) || !std::isfinite(x) || !std::isfinite(y) ||
      !std::isfinite(z)) {
    return DSERR_INVALIDPARAM;
  }
  bool needPush = false;
  {
    dxca::protocol::ScopedHierarchicalCs bufLock(&owner_->cs_, dxca::protocol::LockLevel::Voice);
    owner_->ds3dDeferred_.vPosition = {x, y, z};
    if (dwApply == DS3D_DEFERRED) {
      owner_->ds3dDirty_ =
          dxca::efx_ir::stepEaxDeferred(owner_->ds3dDirty_, "SetDeferred").nextDirty;
    } else {
      owner_->ds3dCommitted_.vPosition = {x, y, z};
      needPush = true;
    }
  }
  if (needPush) owner_->pushVoiceParams();
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSoundBuffer::Buffer3DTearoff::SetVelocity(D3DVALUE x,
                                                                   D3DVALUE y,
                                                                   D3DVALUE z,
                                                                   DWORD dwApply) {
  if (!dxca::dsound::validateDs3dApply(dwApply) || !std::isfinite(x) || !std::isfinite(y) ||
      !std::isfinite(z)) {
    return DSERR_INVALIDPARAM;
  }
  bool needPush = false;
  {
    dxca::protocol::ScopedHierarchicalCs bufLock(&owner_->cs_, dxca::protocol::LockLevel::Voice);
    owner_->ds3dDeferred_.vVelocity = {x, y, z};
    if (dwApply == DS3D_DEFERRED) {
      owner_->ds3dDirty_ =
          dxca::efx_ir::stepEaxDeferred(owner_->ds3dDirty_, "SetDeferred").nextDirty;
    } else {
      owner_->ds3dCommitted_.vVelocity = {x, y, z};
      needPush = true;
    }
  }
  if (needPush) owner_->pushVoiceParams();
  return DS_OK;
}

// --- IDirectSoundNotify ---

}  // namespace dxca::dsound::detail
