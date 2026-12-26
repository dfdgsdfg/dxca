// Layer 1: DirectSound 8 buffer lifecycle, PCM slab upload/lock, cursor telemetry, and notifications.
#include "dsound_objects.hpp"

namespace dxca::dsound::detail {

DWORD WINAPI notifyWatcherProc(LPVOID param) {
  auto* ds = static_cast<DxcaDirectSound*>(param);
  ds->notifyThreadId_.store(GetCurrentThreadId(), std::memory_order_release);
  HANDLE stopEv = ds->notifyStopEvent_;
  while (WaitForSingleObject(stopEv, 2u) == WAIT_TIMEOUT) {
    std::vector<DxcaDirectSoundBuffer*> snapshot;
    {
      dxca::protocol::ScopedHierarchicalCs devLock(&ds->cs_, dxca::protocol::LockLevel::Lifecycle);
      snapshot.reserve(ds->buffers_.size());
      for (auto* b : ds->buffers_) {
        if (b && b->tryAddRefInternal()) {
          snapshot.push_back(b);
        }
      }
    }

    for (auto* b : snapshot) {
      b->pollNotifyTick();
      b->releaseInternal();
    }
    if (ds->refCount_.load() <= 0) {
      break;
    }
  }
  return 0u;
}

DxcaDirectSoundBuffer::DxcaDirectSoundBuffer(DxcaDirectSound* device, bool isPrimary, DWORD flags,
                                             DsBufferSlab* slab, uint32_t voiceId)
    : device_(device), isPrimary_(isPrimary), flags_(flags), slab_(slab), voiceId_(voiceId) {
  InitializeCriticalSection(&refCs_);
  InitializeCriticalSection(&cs_);
  gState.addObjCount();
  if (device_) {
    device_->AddRef();
  }
  if (slab_) {
    frequency_ = slab_->fmt.Format.nSamplesPerSec;
  }
  primaryFmt_.Format.wFormatTag = WAVE_FORMAT_PCM;
  primaryFmt_.Format.nChannels = 2u;
  primaryFmt_.Format.nSamplesPerSec = 44100u;
  primaryFmt_.Format.wBitsPerSample = 16u;
  primaryFmt_.Format.nBlockAlign = 4u;
  primaryFmt_.Format.nAvgBytesPerSec = 44100u * 4u;

  ds3dCommitted_.dwSize = sizeof(DS3DBUFFER);
  ds3dCommitted_.dwInsideConeAngle = DS3D_DEFAULTCONEANGLE;
  ds3dCommitted_.dwOutsideConeAngle = DS3D_DEFAULTCONEANGLE;
  ds3dCommitted_.vConeOrientation = {0.0f, 0.0f, 1.0f};
  ds3dCommitted_.lConeOutsideVolume = DS3D_DEFAULTCONEOUTSIDEVOLUME;
  ds3dCommitted_.flMinDistance = DS3D_DEFAULTMINDISTANCE;
  ds3dCommitted_.flMaxDistance = DS3D_DEFAULTMAXDISTANCE;
  ds3dCommitted_.dwMode = (flags_ & DSBCAPS_CTRL3D) ? DS3DMODE_NORMAL : DS3DMODE_DISABLE;
  ds3dDeferred_ = ds3dCommitted_;
}

DxcaDirectSoundBuffer::~DxcaDirectSoundBuffer() {
  clearFxChain();
  if (device_) {
    device_->unregisterBuffer(this);
  }
  {
    dxca::protocol::ScopedHierarchicalCs bufLock(&cs_, dxca::protocol::LockLevel::Voice);
    releaseVoiceLeaseLocked();
  }
  if (slab_) {
    slab_->release();
    slab_ = nullptr;
  }
  DeleteCriticalSection(&cs_);
  DeleteCriticalSection(&refCs_);
  if (device_) {
    device_->Release();
    device_ = nullptr;
  }
  gState.decObjCount();
}

HRESULT WINAPI DxcaDirectSoundBuffer::QueryInterface(REFIID riid, void** ppv) {
  if (!ppv) {
    return E_POINTER;
  }
  const bool isDs8 = device_ ? device_->isDs8_ : true;
  if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IDirectSoundBuffer)) {
    *ppv = static_cast<IDirectSoundBuffer8*>(this);
    addRefInterface(refBuf_);
    return S_OK;
  }
  if (IsEqualGUID(riid, IID_IDirectSoundBuffer8) &&
      dxca::dsound::resolveDsBufferQi(isDs8, isPrimary_, flags_, 1u)) {
    *ppv = static_cast<IDirectSoundBuffer8*>(this);
    addRefInterface(refBuf_);
    return S_OK;
  }
  if (IsEqualGUID(riid, IID_IDirectSound3DListener) &&
      dxca::dsound::resolveDsBufferQi(isDs8, isPrimary_, flags_, 2u)) {
    *ppv = &listenerTearoff_;
    addRefInterface(refListener_);
    return S_OK;
  }
  if (IsEqualGUID(riid, IID_IDirectSound3DBuffer) &&
      dxca::dsound::resolveDsBufferQi(isDs8, isPrimary_, flags_, 3u)) {
    *ppv = &buffer3dTearoff_;
    addRefInterface(ref3d_);
    return S_OK;
  }
  if (IsEqualGUID(riid, IID_IDirectSoundNotify) &&
      dxca::dsound::resolveDsBufferQi(isDs8, isPrimary_, flags_, 4u)) {
    *ppv = &notifyTearoff_;
    addRefInterface(refNotify_);
    return S_OK;
  }
  if (IsEqualGUID(riid, IID_IKsPropertySet) &&
      dxca::dsound::resolveDsBufferQi(isDs8, isPrimary_, flags_, 5u)) {
    *ppv = &ksTearoff_;
    addRefInterface(refKs_);
    return S_OK;
  }
  *ppv = nullptr;
  return E_NOINTERFACE;
}

ULONG DxcaDirectSoundBuffer::addRefInterface(uint32_t& ifaceRef) noexcept {
  dxca::protocol::ScopedHierarchicalCs refLock(&refCs_, dxca::protocol::LockLevel::Xapo);
  ++ifaceRef;
  ++refTotal_;
  return static_cast<ULONG>(ifaceRef);
}

ULONG DxcaDirectSoundBuffer::releaseInterface(uint32_t& ifaceRef) {
  ULONG res = 0u;
  bool destroy = false;
  {
    dxca::protocol::ScopedHierarchicalCs refLock(&refCs_, dxca::protocol::LockLevel::Xapo);
    const auto step = dxca::dsound::stepDsoundIfaceRelease(ifaceRef, refTotal_);
    ifaceRef = static_cast<uint32_t>(step.nextIfaceRef);
    refTotal_ = static_cast<uint32_t>(step.nextTotalRef);
    res = static_cast<ULONG>(step.nextIfaceRef);
    destroy = step.shouldDestroy;
  }
  if (destroy) {
    if (device_) {
      device_->unregisterBuffer(this);
    }
    delete this;
  }
  return res;
}

ULONG WINAPI DxcaDirectSoundBuffer::AddRef() {
  return addRefInterface(refBuf_);
}

ULONG WINAPI DxcaDirectSoundBuffer::Release() {
  return releaseInterface(refBuf_);
}

bool DxcaDirectSoundBuffer::tryAddRefInternal() noexcept {
  dxca::protocol::ScopedHierarchicalCs refLock(&refCs_, dxca::protocol::LockLevel::Xapo);
  const auto st = dxca::dsound::stepDsoundTryAddRef(refBuf_, refTotal_, false);
  refBuf_ = static_cast<uint32_t>(st.nextIfaceRef);
  refTotal_ = static_cast<uint32_t>(st.nextTotalRef);
  return st.ok;
}

bool DxcaDirectSoundBuffer::tryAddRefPrimaryExternal() noexcept {
  dxca::protocol::ScopedHierarchicalCs refLock(&refCs_, dxca::protocol::LockLevel::Xapo);
  const auto st = dxca::dsound::stepDsoundTryAddRef(refBuf_, refTotal_, true);
  refBuf_ = static_cast<uint32_t>(st.nextIfaceRef);
  refTotal_ = static_cast<uint32_t>(st.nextTotalRef);
  return st.ok;
}

void DxcaDirectSoundBuffer::releaseInternal() {
  bool destroy = false;
  {
    dxca::protocol::ScopedHierarchicalCs refLock(&refCs_, dxca::protocol::LockLevel::Xapo);
    const auto st = dxca::dsound::stepDsoundInternalRelease(refTotal_);
    refTotal_ = static_cast<uint32_t>(st.nextTotalRef);
    destroy = st.shouldDestroy;
  }
  if (destroy) {
    if (device_) {
      device_->unregisterBuffer(this);
    }
    delete this;
  }
}

bool DxcaDirectSoundBuffer::uploadFullSlabLocked() {
  if (!slab_) {
    return false;
  }
  if (slab_->byteSize <= kMaxInlinePoolUpload) {
    uint32_t poolOff = 0u;
    if (stagePoolSlice(slab_->pcmBytes.data(), slab_->byteSize, &poolOff)) {
      DxcaCmdBufferDataPayload p{};
      p.bufferId = slab_->bufferId;
      p.format = slab_->dxcaFormat;
      p.sampleRate = slab_->fmt.Format.nSamplesPerSec;
      p.poolOffset = poolOff;
      p.byteLength = slab_->byteSize;
      if (winedxca_submit_packet(DXCA_CMD_BUFFER_DATA, 0u, &p, sizeof(p), 1, nullptr)) {
        slab_->uploadedOnce = true;
        return true;
      }
    }
  }
  if (winedxca_upload_buffer_sync(slab_->bufferId, slab_->dxcaFormat,
                                  slab_->fmt.Format.nSamplesPerSec, slab_->pcmBytes.data(),
                                  slab_->byteSize)) {
    slab_->uploadedOnce = true;
    return true;
  }
  return false;
}

bool DxcaDirectSoundBuffer::patchSlabSliceLocked(uint32_t dstOff, uint32_t bytes) {
  if (!slab_) {
    return false;
  }
  const uint32_t mode = dxca::dsound::planSlabUpload(slab_->uploadedOnce, dstOff, bytes,
                                                     slab_->byteSize, kMaxInlinePoolUpload);
  if (mode == 0u) {
    return false;
  }
  if (mode == 2u) {
    return uploadFullSlabLocked();
  }
  uint32_t poolOff = 0u;
  if (!stagePoolSlice(slab_->pcmBytes.data() + dstOff, bytes, &poolOff)) {
    return uploadFullSlabLocked();
  }
  DxcaCmdBufferPatchPayload patch{};
  patch.bufferId = slab_->bufferId;
  patch.format = slab_->dxcaFormat;
  patch.sampleRate = slab_->fmt.Format.nSamplesPerSec;
  patch.poolOffset = poolOff;
  patch.dstByteOffset = dstOff;
  patch.byteLength = bytes;
  return winedxca_submit_packet(DXCA_CMD_BUFFER_PATCH, 0u, &patch, sizeof(patch), 1, nullptr) != 0;
}

void DxcaDirectSoundBuffer::bindSlabToVoice() {
  if (!slab_ || voiceId_ == 0u) {
    return;
  }
  DxcaCmdVoiceBufferPayload vb{slab_->bufferId, 0u, 0u, 0u, 0u, 0u};
  winedxca_submit_packet(DXCA_CMD_VOICE_SET_BUFFER, voiceId_, &vb, sizeof(vb), 1,
                         &lastLifecycleSeq_);
}

void DxcaDirectSoundBuffer::copyPlayStateFrom(const DxcaDirectSoundBuffer& src) {
  volumeMb_ = src.volumeMb_;
  panMb_ = src.panMb_;
  frequency_ = src.frequency_;
  ds3dCommitted_ = src.ds3dCommitted_;
  ds3dDeferred_ = src.ds3dCommitted_;
  ds3dDirty_ = false;
  eaxBufCommitted_ = src.eaxBufCommitted_;
  eaxBufDeferred_ = src.eaxBufCommitted_;
  eaxBufDirty_ = false;
  eax30BufCommitted_ = src.eax30BufCommitted_;
  eax30BufDeferred_ = src.eax30BufCommitted_;
  eax30BufDirty_ = false;
  eax45Source_ = src.eax45Source_;
  eax45SourceDeferred_ = src.eax45Source_;
  eax45SourceDirty_ = false;
  activeEaxVersion_ = src.activeEaxVersion_;
  eax10ReverbMix_ = src.eax10ReverbMix_;
  voiceManagerMode_ = src.voiceManagerMode_;
  voiceManagerPriority_ = src.voiceManagerPriority_;
}

bool DxcaDirectSoundBuffer::pushVoiceParams() {
  if (isPrimary_ || !slab_) {
    return false;
  }
  // Lock hierarchy (LockHierarchy.tla): acquire device_->cs_ (Lifecycle) before buf->cs_ (Voice).
  LONG primaryPanMb = 0;
  D3DVECTOR listenerPos{0.0f, 0.0f, 0.0f};
  float listenerRolloff = 1.0f;
  float listenerDoppler = 1.0f;
  uint32_t eax45MaxSends = 4u;
  uint32_t primaryFxSlotIdx = 0u;
  if (device_) {
    dxca::protocol::ScopedHierarchicalCs devLock(&device_->cs_,
                                                 dxca::protocol::LockLevel::Lifecycle);
    if (device_->primaryBuffer_) {
      dxca::protocol::ScopedHierarchicalCs priLock(&device_->primaryBuffer_->cs_,
                                                   dxca::protocol::LockLevel::Voice);
      primaryPanMb = device_->primaryBuffer_->panMb_;
    }
    listenerPos = device_->listenerCommitted_.vPosition;
    listenerRolloff = device_->listenerCommitted_.flRolloffFactor;
    listenerDoppler = device_->listenerCommitted_.flDopplerFactor;
    eax45MaxSends = dxca::dsound::clampEax45MaxSends(device_->eax45Context_.ulMaxActiveSends);
    primaryFxSlotIdx = resolvePrimaryFxSlotIdx(device_->eax45Context_.guidPrimaryFXSlotID);
  }
  dxca::protocol::ScopedHierarchicalCs voiceLock(&cs_, dxca::protocol::LockLevel::Voice);
  if (voiceId_ == 0u) {
    return false;
  }
  DxcaCmdVoiceParamsPayload vp{};
  const auto eaxSrcMb = dxca::efx_ir::selectActiveEaxSourceMb(
      activeEaxVersion_, eaxBufCommitted_.lDirect, eaxBufCommitted_.lOcclusion,
      eaxBufCommitted_.lObstruction, eax30BufCommitted_.lDirect, eax30BufCommitted_.lOcclusion,
      eax30BufCommitted_.lObstruction, eax45Source_.base.lDirect, eax45Source_.base.lOcclusion,
      eax45Source_.base.lObstruction);
  int32_t srcDirectHf = 0;
  int32_t srcRoom = 0;
  int32_t srcRoomHf = 0;
  int32_t srcExclusion = 0;
  int64_t srcObsLfRatio = 0;
  int64_t srcOccLfRatio = 250;
  int64_t srcExclLfRatio = 1000;
  int64_t srcOccDirRatio = 1000;
  int64_t srcOccRoomRatio = 1500;
  int32_t srcOutsideVolHf = 0;
  int64_t srcAirAbs = 1000;
  int64_t srcRoomRolloff = 0;
  int64_t srcRolloff = 0;
  int64_t srcDoppler = 0;
  if (activeEaxVersion_ == 4u) {
    srcDirectHf = eax45Source_.base.lDirectHF;
    srcRoom = eax45Source_.base.lRoom;
    srcRoomHf = eax45Source_.base.lRoomHF;
    srcExclusion = eax45Source_.base.lExclusion;
    srcObsLfRatio =
        dxca::efx_ir::quantizeFiniteI64(eax45Source_.base.flObstructionLFRatio, 1000.0, 0);
    srcOccLfRatio =
        dxca::efx_ir::quantizeFiniteI64(eax45Source_.base.flOcclusionLFRatio, 1000.0, 250);
    srcExclLfRatio =
        dxca::efx_ir::quantizeFiniteI64(eax45Source_.base.flExclusionLFRatio, 1000.0, 1000);
    srcOccDirRatio =
        dxca::efx_ir::quantizeFiniteI64(eax45Source_.base.flOcclusionDirectRatio, 1000.0, 1000);
    srcOccRoomRatio =
        dxca::efx_ir::quantizeFiniteI64(eax45Source_.base.flOcclusionRoomRatio, 1000.0, 1500);
    srcOutsideVolHf = eax45Source_.base.lOutsideVolumeHF;
    srcAirAbs =
        dxca::efx_ir::quantizeFiniteI64(eax45Source_.base.flAirAbsorptionFactor, 1000.0, 1000);
    srcRoomRolloff =
        dxca::efx_ir::quantizeFiniteI64(eax45Source_.base.flRoomRolloffFactor, 1000.0, 0);
    srcRolloff = dxca::efx_ir::quantizeFiniteI64(eax45Source_.base.flRolloffFactor, 1000.0, 0);
    srcDoppler = dxca::efx_ir::quantizeFiniteI64(eax45Source_.base.flDopplerFactor, 1000.0, 0);
  } else if (activeEaxVersion_ == 3u) {
    srcDirectHf = eax30BufCommitted_.lDirectHF;
    srcRoom = eax30BufCommitted_.lRoom;
    srcRoomHf = eax30BufCommitted_.lRoomHF;
    srcExclusion = eax30BufCommitted_.lExclusion;
    srcObsLfRatio =
        dxca::efx_ir::quantizeFiniteI64(eax30BufCommitted_.flObstructionLFRatio, 1000.0, 0);
    srcOccLfRatio =
        dxca::efx_ir::quantizeFiniteI64(eax30BufCommitted_.flOcclusionLFRatio, 1000.0, 250);
    srcExclLfRatio =
        dxca::efx_ir::quantizeFiniteI64(eax30BufCommitted_.flExclusionLFRatio, 1000.0, 1000);
    srcOccDirRatio =
        dxca::efx_ir::quantizeFiniteI64(eax30BufCommitted_.flOcclusionDirectRatio, 1000.0, 1000);
    srcOccRoomRatio =
        dxca::efx_ir::quantizeFiniteI64(eax30BufCommitted_.flOcclusionRoomRatio, 1000.0, 1500);
    srcOutsideVolHf = eax30BufCommitted_.lOutsideVolumeHF;
    srcAirAbs =
        dxca::efx_ir::quantizeFiniteI64(eax30BufCommitted_.flAirAbsorptionFactor, 1000.0, 1000);
    srcRoomRolloff =
        dxca::efx_ir::quantizeFiniteI64(eax30BufCommitted_.flRoomRolloffFactor, 1000.0, 0);
    srcRolloff = dxca::efx_ir::quantizeFiniteI64(eax30BufCommitted_.flRolloffFactor, 1000.0, 0);
    srcDoppler = dxca::efx_ir::quantizeFiniteI64(eax30BufCommitted_.flDopplerFactor, 1000.0, 0);
  } else if (activeEaxVersion_ == 2u) {
    srcDirectHf = eaxBufCommitted_.lDirectHF;
    srcRoom = eaxBufCommitted_.lRoom;
    srcRoomHf = eaxBufCommitted_.lRoomHF;
    srcObsLfRatio =
        dxca::efx_ir::quantizeFiniteI64(eaxBufCommitted_.flObstructionLFRatio, 1000.0, 0);
    srcOccLfRatio =
        dxca::efx_ir::quantizeFiniteI64(eaxBufCommitted_.flOcclusionLFRatio, 1000.0, 250);
    srcOccRoomRatio =
        dxca::efx_ir::quantizeFiniteI64(eaxBufCommitted_.flOcclusionRoomRatio, 1000.0, 1500);
    srcOutsideVolHf = eaxBufCommitted_.lOutsideVolumeHF;
    srcAirAbs =
        dxca::efx_ir::quantizeFiniteI64(eaxBufCommitted_.flAirAbsorptionFactor, 1000.0, 1000);
    srcRoomRolloff =
        dxca::efx_ir::quantizeFiniteI64(eaxBufCommitted_.flRoomRolloffFactor, 1000.0, 0);
  }
  const auto eaxLowered = dxca::efx_ir::lowerEaxSourceParams(
      static_cast<int32_t>(eaxSrcMb.directMb), srcDirectHf, srcRoom, srcRoomHf,
      static_cast<int32_t>(eaxSrcMb.obstructionMb), static_cast<int32_t>(eaxSrcMb.occlusionMb),
      srcExclusion, srcOccDirRatio, srcOccRoomRatio, srcOutsideVolHf, srcAirAbs, srcRoomRolloff);
  const auto eaxFlt = dxca::efx_ir::computeEaxSourceFilterParams(
      srcDirectHf, srcRoomHf, static_cast<int32_t>(eaxSrcMb.obstructionMb), srcObsLfRatio,
      static_cast<int32_t>(eaxSrcMb.occlusionMb), srcOccLfRatio, srcExclusion, srcExclLfRatio);
  const auto eax3dFactors = dxca::efx_ir::computeEaxSource3dFactors(
      dxca::efx_ir::quantizeFiniteI64(listenerRolloff, 1000.0, 1000), srcRolloff,
      dxca::efx_ir::quantizeFiniteI64(listenerDoppler, 1000.0, 1000), srcDoppler,
      activeEaxVersion_);
  const uint32_t eax10MixMilli = dxca::efx_ir::lowerEax10BufferMixMilli(
      dxca::efx_ir::quantizeFiniteI64(eax10ReverbMix_, 1000.0, 0));
  const float eaxScale = static_cast<float>(eaxLowered.directGainMicro) * 1.0e-6f;
  const auto panMix = dxca::dsound::combineDsPanGainMilli(panMb_, primaryPanMb);
  vp.gain = dxca::dsound::dsoundVolumeMbToGain(volumeMb_) * eaxScale *
            (static_cast<float>(panMix.gainMilli) * 0.001f);
  const uint32_t baseRate = slab_->fmt.Format.nSamplesPerSec;
  vp.pitch =
      static_cast<float>(dxca::dsound::computeDsPitchRatioMicro(frequency_, baseRate)) * 1.0e-6f;
  vp.looping = looping_ ? 1u : 0u;
  vp.pan = static_cast<float>(panMix.panMilli) * 0.001f;
  const bool use3D = (flags_ & DSBCAPS_CTRL3D) && (ds3dCommitted_.dwMode != DS3DMODE_DISABLE);
  if (!use3D && activeEaxVersion_ == 4u && eax45Source_.hasCustomSpeakerLevels) {
    const auto spMix = dxca::efx_ir::computeEax50SpeakerGainPanMilli(
        eax45Source_.speakerLevels[0], eax45Source_.speakerLevels[1], eax45Source_.speakerLevels[2],
        eax45Source_.speakerLevels[3], eax45Source_.speakerLevels[4], eax45Source_.speakerLevels[5],
        eax45Source_.speakerLevels[6], eax45Source_.speakerLevels[7]);
    vp.gain *= static_cast<float>(spMix.gainMilli) * 0.001f;
    vp.pan = std::clamp(vp.pan + static_cast<float>(spMix.panMilli) * 0.001f, -1.0f, 1.0f);
  }
  vp.minGain = 0.0f;
  vp.maxGain = std::clamp(std::max(1.0f, vp.gain), 1.0f, 32.0f);

  uint32_t mask = DXCA_VPARAM_GAIN | DXCA_VPARAM_PITCH | DXCA_VPARAM_LOOPING | DXCA_VPARAM_PAN |
                  DXCA_VPARAM_MIN_GAIN | DXCA_VPARAM_MAX_GAIN;

  if (use3D) {
    vp.refDist = std::max(0.01f, ds3dCommitted_.flMinDistance);
    vp.maxDist = std::max(vp.refDist, ds3dCommitted_.flMaxDistance);
    vp.rolloff = static_cast<float>(eax3dFactors.effectiveRolloffMilli) * 0.001f;
    vp.pos[0] = ds3dCommitted_.vPosition.x;
    vp.pos[1] = ds3dCommitted_.vPosition.y;
    vp.pos[2] = flipZFloat(ds3dCommitted_.vPosition.z);
    const float doppRatio =
        (activeEaxVersion_ >= 3u && listenerDoppler > 1.0e-4f)
            ? ((static_cast<float>(eax3dFactors.effectiveDopplerMilli) * 0.001f) / listenerDoppler)
            : 1.0f;
    vp.vel[0] = ds3dCommitted_.vVelocity.x * doppRatio;
    vp.vel[1] = ds3dCommitted_.vVelocity.y * doppRatio;
    vp.vel[2] = flipZFloat(ds3dCommitted_.vVelocity.z) * doppRatio;
    vp.sourceRelative = (ds3dCommitted_.dwMode == DS3DMODE_HEADRELATIVE) ? 1u : 0u;
    if ((flags_ & DSBCAPS_MUTE3DATMAXDISTANCE) != 0u) {
      const float dx = ds3dCommitted_.vPosition.x - (vp.sourceRelative ? 0.0f : listenerPos.x);
      const float dy = ds3dCommitted_.vPosition.y - (vp.sourceRelative ? 0.0f : listenerPos.y);
      const float dz = ds3dCommitted_.vPosition.z - (vp.sourceRelative ? 0.0f : listenerPos.z);
      const double distSq = static_cast<double>(dx) * dx + static_cast<double>(dy) * dy +
                            static_cast<double>(dz) * dz;
      const double maxDistSq = static_cast<double>(vp.maxDist) * vp.maxDist;
      if (std::isfinite(distSq) && std::isfinite(maxDistSq)) {
        const uint64_t dMicro = static_cast<uint64_t>(
            std::clamp(std::llround(distSq * 1.0e6), 0ll, 9000000000000000000ll));
        const uint64_t mMicro = static_cast<uint64_t>(
            std::clamp(std::llround(maxDistSq * 1.0e6), 0ll, 9000000000000000000ll));
        if (dxca::dsound::shouldMuteDs3dAtMaxDist(true, dMicro, mMicro)) {
          vp.gain = 0.0f;
        }
      }
    }
  } else {
    vp.refDist = 1.0f;
    vp.maxDist = 1.0e6f;
    vp.rolloff = 0.0f;
    vp.sourceRelative = 1u;
  }
  mask |= DXCA_VPARAM_REF_DIST | DXCA_VPARAM_MAX_DIST | DXCA_VPARAM_ROLLOFF | DXCA_VPARAM_POSITION |
          DXCA_VPARAM_VELOCITY | DXCA_VPARAM_SOURCE_REL;
  vp.paramMask = mask;
  DxcaBatchGuard batch;
  winedxca_submit_packet(DXCA_CMD_VOICE_SET_PARAMS, voiceId_, &vp, sizeof(vp), 0, nullptr);

  // Per-voice non-aliasing inline Direct & Aux LPF filters (proved disjoint in DxcaCore.IdSpace).
  auto populateEaxSendsAndFilters = [&](DxcaCmdVoiceEfxPayload& vefx) {
    vefx.directFilterId = 0u;
    vefx.directInlineGain = 1.0f;
    vefx.directInlineGainHf = 1.0f;
    vefx.inlineFilterFlags = 0u;
    for (uint32_t i = 0u; i < 4u; ++i) {
      vefx.auxInlineGain[i] = 1.0f;
      vefx.auxInlineGainHf[i] = 1.0f;
    }
    if (activeEaxVersion_ >= 2u && eaxFlt.directLpGainHfMilli < 1000u) {
      vefx.inlineFilterFlags |= 1u;
      vefx.directInlineGain = 1.0f;
      vefx.directInlineGainHf = static_cast<float>(eaxFlt.directLpGainHfMilli) * 0.001f;
    }
    uint32_t sendIdx = 0u;
    for (DxcaFxNode* node : fxChain_) {
      if (node && node->auxSlot() >= 1u && node->auxSlot() <= 4u && sendIdx < 4u) {
        vefx.auxSlotId[sendIdx++] = kFxAuxSlotBase + (node->auxSlot() - 1u);
      }
    }
    const uint32_t fxSendCount = sendIdx;
    if (fxSendCount > 0u) {
      // DirectSound SetFX effects (ParamEq, Compressor, Distortion, Gargle) are insert effects;
      // mute parallel dry so unity-gain EQ does not add +6 dB.
      vefx.inlineFilterFlags |= DXCA_VEFX_INLINE_FLAG_INSERT_DRY_MUTE;
    }
    if (activeEaxVersion_ == 4u) {
      const uint32_t maxSlotIdx = std::min<uint32_t>(4u, fxSendCount + eax45MaxSends);
      for (uint32_t s = 0u; s < 4u && sendIdx < maxSlotIdx; ++s) {
        const uint32_t matched = matchEax45SlotGuid(eax45Source_.activeSlots[s], primaryFxSlotIdx);
        if (matched < 4u) {
          const uint32_t sendGainM = dxca::efx_ir::computeEax45SendGainMilli(
              eax45Source_.sendGain[matched], eax45Source_.sendOcclusion[matched],
              eax45Source_.sendExclusion[matched]);
          const uint32_t sendHfM = dxca::efx_ir::mbToGainMilli(eax45Source_.sendHf[matched], 1000u);
          const uint32_t combHfM = static_cast<uint32_t>(
              (static_cast<uint64_t>(eaxFlt.roomLpGainHfMilli) * sendHfM) / 1000u);
          const auto sp =
              dxca::dsound::planVoiceAuxSendSlot(sendIdx, maxSlotIdx, sendGainM, combHfM);
          if (sp.emit) {
            vefx.auxSlotId[sendIdx] = kEaxAuxSlotId + matched;
            vefx.auxFilterId[sendIdx] = 0u;
            if (sp.inlineFlagBit != 0u) {
              vefx.inlineFilterFlags |= static_cast<uint32_t>(sp.inlineFlagBit);
              vefx.auxInlineGain[sendIdx] = static_cast<float>(sendGainM) * 0.001f;
              vefx.auxInlineGainHf[sendIdx] = static_cast<float>(combHfM) * 0.001f;
            }
            sendIdx = static_cast<uint32_t>(sp.nextSendIdx);
          }
        }
      }
    }
    if (sendIdx == fxSendCount) {
      const uint8_t devEaxVer =
          device_ ? device_->activeListenerEaxVersion_.load(std::memory_order_acquire) : 0u;
      uint32_t sendGainM = 0u;
      if (activeEaxVersion_ >= 2u) {
        sendGainM = static_cast<uint32_t>(eaxLowered.roomSendGainMilli);
      } else if (activeEaxVersion_ == 1u) {
        sendGainM = eax10MixMilli;
      } else if (use3D && devEaxVer != 0u) {
        sendGainM =
            (devEaxVer >= 2u) ? static_cast<uint32_t>(eaxLowered.roomSendGainMilli) : eax10MixMilli;
      }
      const auto sp =
          dxca::dsound::planVoiceAuxSendSlot(sendIdx, 4u, sendGainM, eaxFlt.roomLpGainHfMilli);
      if (sp.emit) {
        vefx.auxSlotId[sendIdx] = kEaxAuxSlotId;
        vefx.auxFilterId[sendIdx] = 0u;
        if (sp.inlineFlagBit != 0u) {
          vefx.inlineFilterFlags |= static_cast<uint32_t>(sp.inlineFlagBit);
          vefx.auxInlineGain[sendIdx] = static_cast<float>(sendGainM) * 0.001f;
          vefx.auxInlineGainHf[sendIdx] = static_cast<float>(eaxFlt.roomLpGainHfMilli) * 0.001f;
        }
        sendIdx = static_cast<uint32_t>(sp.nextSendIdx);
      }
    }
  };

  if (use3D) {
    DxcaCmdVoiceEfxPayload vefx{};
    vefx.direction[0] = ds3dCommitted_.vConeOrientation.x;
    vefx.direction[1] = ds3dCommitted_.vConeOrientation.y;
    vefx.direction[2] = flipZFloat(ds3dCommitted_.vConeOrientation.z);
    constexpr float kDegToRad = 3.14159265358979f / 180.0f;
    vefx.coneInnerCos =
        std::cos(static_cast<float>(ds3dCommitted_.dwInsideConeAngle) * 0.5f * kDegToRad);
    vefx.coneOuterCos =
        std::cos(static_cast<float>(ds3dCommitted_.dwOutsideConeAngle) * 0.5f * kDegToRad);
    vefx.coneOuterGain = dxca::dsound::dsoundVolumeMbToGain(ds3dCommitted_.lConeOutsideVolume);
    vefx.coneOuterGainHf = static_cast<float>(eaxLowered.coneOuterGainHfMilli) * 0.001f;
    populateEaxSendsAndFilters(vefx);
    vefx.airAbsorptionFactor = static_cast<float>(eaxLowered.airAbsMilli) * 0.001f;
    vefx.roomRolloffFactor = static_cast<float>(eaxLowered.roomRolloffMilli) * 0.001f;
    vefx.updateMask = DXCA_VEFX_DIRECT_FILTER | DXCA_VEFX_DIRECTION | DXCA_VEFX_CONE |
                      DXCA_VEFX_AUX_SEND | DXCA_VEFX_AIR_ROOM | DXCA_VEFX_INLINE_FILTERS;
    winedxca_submit_packet(DXCA_CMD_VOICE_SET_EFX, voiceId_, &vefx, sizeof(vefx), 0, nullptr);
  } else {
    DxcaCmdVoiceEfxPayload vefx{};
    populateEaxSendsAndFilters(vefx);
    vefx.updateMask = DXCA_VEFX_DIRECT_FILTER | DXCA_VEFX_AUX_SEND | DXCA_VEFX_INLINE_FILTERS;
    winedxca_submit_packet(DXCA_CMD_VOICE_SET_EFX, voiceId_, &vefx, sizeof(vefx), 0, nullptr);
  }
  return true;
}

namespace {

uint64_t monotonicTimeMs() noexcept {
  LARGE_INTEGER freq{};
  LARGE_INTEGER now{};
  if (QueryPerformanceFrequency(&freq) && freq.QuadPart > 0 && QueryPerformanceCounter(&now) &&
      now.QuadPart >= 0) {
    const uint64_t f = static_cast<uint64_t>(freq.QuadPart);
    const uint64_t c = static_cast<uint64_t>(now.QuadPart);
    return (c / f) * 1000ull + ((c % f) * 1000ull) / f;
  }
  return static_cast<uint64_t>(GetTickCount());
}

}  // namespace

HRESULT WINAPI DxcaDirectSoundBuffer::GetCaps(LPDSBCAPS lpDSBufferCaps) {
  if (!lpDSBufferCaps || !dxca::dsound::validateDsStructSize(
                             lpDSBufferCaps->dwSize, static_cast<uint32_t>(sizeof(DSBCAPS)))) {
    return DSERR_INVALIDPARAM;
  }
  lpDSBufferCaps->dwFlags = flags_;
  if (isPrimary_) {
    const uint32_t ba = primaryFmt_.Format.nBlockAlign > 0u ? primaryFmt_.Format.nBlockAlign : 4u;
    lpDSBufferCaps->dwBufferBytes = (dxca::dsound::kPrimaryVirtualRingBytes / ba) * ba;
  } else {
    lpDSBufferCaps->dwBufferBytes = slab_ ? slab_->byteSize : 0u;
  }
  lpDSBufferCaps->dwUnlockTransferRate = 0u;
  lpDSBufferCaps->dwPlayCpuOverhead = 0u;
  return DS_OK;
}

void DxcaDirectSoundBuffer::releaseVoiceLeaseLocked() {
  if (voiceId_ == 0u) {
    return;
  }
  const uint32_t vid = voiceId_;
  voiceId_ = 0u;
  playPending_ = false;
  // Submit VOICE_DELETE before returning the slot ID to gState so FIFO ordering in
  // SharedControlRing guarantees deletion precedes any subsequent VOICE_CREATE reuse.
  winedxca_submit_packet(DXCA_CMD_VOICE_DELETE, vid, nullptr, 0u, 1, &lastLifecycleSeq_);
  gState.freeVoice(vid);
}

void DxcaDirectSoundBuffer::readCursorAndStateLocked(DWORD& outPlay, DWORD& outWrite,
                                                     bool& outPlaying) noexcept {
  outPlay = trackedPlayByte_;
  outWrite = trackedPlayByte_;
  outPlaying = playing_;
  if (!slab_ || slab_->byteSize == 0u) {
    return;
  }
  if (playPending_) {
    outWrite = dxca::dsound::computeFallbackWriteLead(outPlay, slab_->byteSize,
                                                      slab_->bytesPerFrame, outPlaying);
    return;
  }
  if (voiceId_ == 0u) {
    outPlaying = false;
    playing_ = false;
    outWrite = dxca::dsound::computeFallbackWriteLead(outPlay, slab_->byteSize,
                                                      slab_->bytesPerFrame, false);
    return;
  }
  const DxcaSharedCursorSlot* slot = winedxca_get_cursor_slot(voiceId_);
  if (slot != nullptr) {
    DxcaSharedCursorSlot snap{};
    (void)dxcaReadCursorSlotConsistent(slot, &snap);
    if (dxca::dsound::shouldAcceptCursorSlotState(snap.notifyEpoch, lastLifecycleSeq_)) {
      outPlay = static_cast<DWORD>(snap.playByteOffset % slab_->byteSize);
      outWrite = static_cast<DWORD>(snap.writeSafeByteOffset % slab_->byteSize);
      outPlaying = (snap.voiceState == DXCA_VOICE_PLAYING);
      trackedPlayByte_ = outPlay;
      playing_ = outPlaying;
      if (!outPlaying) {
        releaseVoiceLeaseLocked();
      }
    } else {
      outWrite = dxca::dsound::computeFallbackWriteLead(outPlay, slab_->byteSize,
                                                        slab_->bytesPerFrame, outPlaying);
    }
  } else {
    outWrite = dxca::dsound::computeFallbackWriteLead(outPlay, slab_->byteSize,
                                                      slab_->bytesPerFrame, outPlaying);
  }
}

HRESULT WINAPI DxcaDirectSoundBuffer::GetCurrentPosition(LPDWORD lpdwCurrentPlayCursor,
                                                         LPDWORD lpdwCurrentWriteCursor) {
  if (isPrimary_) {
    DWORD pCur = 0u;
    DWORD wCur = 0u;
    {
      dxca::protocol::ScopedHierarchicalCs bufLock(&cs_, dxca::protocol::LockLevel::Voice);
      const uint64_t elapsedMs = dxca::dsound::stepPrimaryClockAccum(
          primaryAccumMs_, primaryStartMs_, monotonicTimeMs(), playing_);
      const uint32_t avgBps = primaryFmt_.Format.nAvgBytesPerSec > 0u
                                  ? primaryFmt_.Format.nAvgBytesPerSec
                                  : (44100u * 4u);
      const uint32_t ba = primaryFmt_.Format.nBlockAlign > 0u ? primaryFmt_.Format.nBlockAlign : 4u;
      const uint32_t lead = playing_ ? (ba * 256u) : 0u;
      const auto cur = dxca::dsound::computePrimaryCursor(
          elapsedMs, avgBps, ba, dxca::dsound::kPrimaryVirtualRingBytes, lead);
      pCur = static_cast<DWORD>(cur.playCursor);
      wCur = static_cast<DWORD>(cur.writeCursor);
    }
    if (lpdwCurrentPlayCursor) {
      *lpdwCurrentPlayCursor = pCur;
    }
    if (lpdwCurrentWriteCursor) {
      *lpdwCurrentWriteCursor = wCur;
    }
    return DS_OK;
  }
  if (!slab_) {
    if (lpdwCurrentPlayCursor) {
      *lpdwCurrentPlayCursor = 0u;
    }
    if (lpdwCurrentWriteCursor) {
      *lpdwCurrentWriteCursor = 0u;
    }
    return DS_OK;
  }

  winedxca_inc_cursor_poll();
  DWORD playPos = 0u;
  DWORD writePos = 0u;
  bool curPlaying = false;
  {
    dxca::protocol::ScopedHierarchicalCs bufLock(&cs_, dxca::protocol::LockLevel::Voice);
    readCursorAndStateLocked(playPos, writePos, curPlaying);
  }

  if (lpdwCurrentPlayCursor) {
    *lpdwCurrentPlayCursor = playPos;
  }
  if (lpdwCurrentWriteCursor) {
    *lpdwCurrentWriteCursor = writePos;
  }
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSoundBuffer::GetFormat(LPWAVEFORMATEX lpwfxFormat, DWORD dwSizeAllocated,
                                                LPDWORD lpdwSizeWritten) {
  WAVEFORMATEXTENSIBLE fmtSnap{};
  {
    dxca::protocol::ScopedHierarchicalCs bufLock(&cs_, dxca::protocol::LockLevel::Voice);
    fmtSnap = isPrimary_ ? primaryFmt_ : slab_->fmt;
  }
  const bool isExt = (fmtSnap.Format.wFormatTag == WAVE_FORMAT_EXTENSIBLE);
  const auto plan = dxca::dsound::planDsGetFormat(isExt, lpwfxFormat != nullptr, dwSizeAllocated,
                                                  lpdwSizeWritten != nullptr);
  if (!plan.ok) {
    if (lpdwSizeWritten) {
      *lpdwSizeWritten = 0u;
    }
    return DSERR_INVALIDPARAM;
  }
  if (lpwfxFormat && plan.copyBytes > 0u) {
    std::memcpy(lpwfxFormat, &fmtSnap, static_cast<size_t>(plan.copyBytes));
  }
  if (lpdwSizeWritten) {
    *lpdwSizeWritten = static_cast<DWORD>(plan.writtenBytes);
  }
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSoundBuffer::SetFormat(LPCWAVEFORMATEX lpcfxFormat) {
  if (!isPrimary_) {
    return DSERR_INVALIDCALL;
  }
  const uint32_t pv = dxca::dsound::validateDsPriorityOp(
      device_ != nullptr && device_->initialized_, device_ != nullptr && device_->coopSet_,
      device_ ? device_->coopLevel_ : 0u);
  if (pv != 0u) {
    return DSERR_PRIOLEVELNEEDED;
  }
  if (!lpcfxFormat) {
    return DSERR_INVALIDPARAM;
  }
  WAVEFORMATEXTENSIBLE ext{};
  uint32_t fmt = 0u;
  if (!isValidWaveFormat(lpcfxFormat, &ext, &fmt)) {
    return DSERR_BADFORMAT;
  }
  {
    dxca::protocol::ScopedHierarchicalCs bufLock(&cs_, dxca::protocol::LockLevel::Voice);
    if (playing_) {
      // Rebase virtual clock so changing nAvgBytesPerSec does not retroactively jump cursor.
      primaryAccumMs_ = 0u;
      primaryStartMs_ = monotonicTimeMs();
    } else {
      primaryAccumMs_ = 0u;
    }
    primaryFmt_ = ext;
  }
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSoundBuffer::GetVolume(LPLONG lplVolume) {
  if ((flags_ & DSBCAPS_CTRLVOLUME) == 0u) {
    return DSERR_CONTROLUNAVAIL;
  }
  if (!lplVolume) {
    return DSERR_INVALIDPARAM;
  }
  dxca::protocol::ScopedHierarchicalCs bufLock(&cs_, dxca::protocol::LockLevel::Voice);
  *lplVolume = volumeMb_;
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSoundBuffer::SetVolume(LONG lVolume) {
  const uint32_t vv = dxca::dsound::validateDsVolume((flags_ & DSBCAPS_CTRLVOLUME) != 0u, lVolume);
  if (vv == 1u) return DSERR_CONTROLUNAVAIL;
  if (vv == 2u) return DSERR_INVALIDPARAM;
  {
    dxca::protocol::ScopedHierarchicalCs bufLock(&cs_, dxca::protocol::LockLevel::Voice);
    volumeMb_ = lVolume;
  }
  if (isPrimary_) {
    if (device_) device_->pushListenerToUnix();
  } else {
    pushVoiceParams();
  }
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSoundBuffer::GetPan(LPLONG lplpan) {
  if ((flags_ & DSBCAPS_CTRLPAN) == 0u) {
    return DSERR_CONTROLUNAVAIL;
  }
  if (!lplpan) {
    return DSERR_INVALIDPARAM;
  }
  dxca::protocol::ScopedHierarchicalCs bufLock(&cs_, dxca::protocol::LockLevel::Voice);
  *lplpan = panMb_;
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSoundBuffer::SetPan(LONG lPan) {
  const uint32_t pv = dxca::dsound::validateDsPan((flags_ & DSBCAPS_CTRLPAN) != 0u, lPan);
  if (pv == 1u) return DSERR_CONTROLUNAVAIL;
  if (pv == 2u) return DSERR_INVALIDPARAM;
  {
    dxca::protocol::ScopedHierarchicalCs bufLock(&cs_, dxca::protocol::LockLevel::Voice);
    panMb_ = lPan;
  }
  if (isPrimary_) {
    if (device_) {
      std::vector<DxcaDirectSoundBuffer*> snap;
      {
        dxca::protocol::ScopedHierarchicalCs devLock(&device_->cs_,
                                                     dxca::protocol::LockLevel::Lifecycle);
        snap.reserve(device_->buffers_.size());
        for (DxcaDirectSoundBuffer* b : device_->buffers_) {
          if (b && !b->isPrimary_ && b->tryAddRefInternal()) {
            snap.push_back(b);
          }
        }
      }
      for (DxcaDirectSoundBuffer* b : snap) {
        b->pushVoiceParams();
        b->releaseInternal();
      }
    }
  } else {
    pushVoiceParams();
  }
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSoundBuffer::GetFrequency(LPDWORD lpdwFrequency) {
  if (isPrimary_ || !slab_ || !(flags_ & DSBCAPS_CTRLFREQUENCY)) {
    return DSERR_CONTROLUNAVAIL;
  }
  if (!lpdwFrequency) {
    return DSERR_INVALIDPARAM;
  }
  dxca::protocol::ScopedHierarchicalCs bufLock(&cs_, dxca::protocol::LockLevel::Voice);
  *lpdwFrequency = frequency_;
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSoundBuffer::SetFrequency(DWORD dwFrequency) {
  const auto fr = dxca::dsound::resolveDsFrequency(
      isPrimary_, slab_ != nullptr, (flags_ & DSBCAPS_CTRLFREQUENCY) != 0u, dwFrequency,
      slab_ ? slab_->fmt.Format.nSamplesPerSec : 0u);
  if (fr.status == 1u) return DSERR_CONTROLUNAVAIL;
  if (fr.status == 2u) return DSERR_INVALIDPARAM;
  {
    dxca::protocol::ScopedHierarchicalCs bufLock(&cs_, dxca::protocol::LockLevel::Voice);
    frequency_ = static_cast<DWORD>(fr.nextFreq);
  }
  pushVoiceParams();
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSoundBuffer::GetStatus(LPDWORD lpdwStatus) {
  if (!lpdwStatus) {
    return DSERR_INVALIDPARAM;
  }
  dxca::protocol::ScopedHierarchicalCs bufLock(&cs_, dxca::protocol::LockLevel::Voice);
  if (isPrimary_) {
    *lpdwStatus = dxca::dsound::composeDsStatusFlags(true, playing_, looping_);
    return DS_OK;
  }
  DWORD tmpPlay = 0u;
  DWORD tmpWrite = 0u;
  bool curPlaying = false;
  readCursorAndStateLocked(tmpPlay, tmpWrite, curPlaying);
  *lpdwStatus = dxca::dsound::composeDsStatusFlags(false, curPlaying, looping_);
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSoundBuffer::Initialize(LPDIRECTSOUND, LPCDSBUFFERDESC) {
  return DSERR_ALREADYINITIALIZED;
}

HRESULT WINAPI DxcaDirectSoundBuffer::Lock(DWORD dwOffset, DWORD dwBytes, LPVOID* ppvAudioPtr1,
                                           LPDWORD pdwAudioBytes1, LPVOID* ppvAudioPtr2,
                                           LPDWORD pdwAudioBytes2, DWORD dwFlags) {
  const uint32_t lv = dxca::dsound::validateDsLockArgs(
      isPrimary_, slab_ != nullptr, dwFlags, ppvAudioPtr1 != nullptr, pdwAudioBytes1 != nullptr,
      ppvAudioPtr2 != nullptr, pdwAudioBytes2 != nullptr);
  if (lv == 1u) return DSERR_INVALIDCALL;
  if (lv == 2u) return DSERR_INVALIDPARAM;
  const bool entire = (dwFlags & DSBLOCK_ENTIREBUFFER) != 0u;
  const bool fromWrite = (dwFlags & DSBLOCK_FROMWRITECURSOR) != 0u;
  DWORD startOff = dwOffset;
  if (fromWrite) {
    GetCurrentPosition(nullptr, &startOff);
  }

  uint32_t off1 = 0u;
  uint32_t len1 = 0u;
  uint32_t off2 = 0u;
  uint32_t len2 = 0u;
  if (!dxca::dsound::computeCircularLockSlices(slab_->byteSize, startOff, dwBytes, entire, &off1,
                                               &len1, &off2, &len2)) {
    return DSERR_INVALIDPARAM;
  }
  if (len2 > 0u && (!ppvAudioPtr2 || !pdwAudioBytes2)) {
    return DSERR_INVALIDPARAM;
  }

  {
    dxca::protocol::ScopedHierarchicalCs slabLock(&slab_->cs, dxca::protocol::LockLevel::Xapo);
    const uint32_t totalLen = len1 + len2;
    bool overlapsExisting = false;
    for (const auto& existing : slab_->activeLocks) {
      if (dxca::dsound::locksOverlapCircular(slab_->byteSize, off1, totalLen, existing.off1,
                                             existing.len1 + existing.len2)) {
        overlapsExisting = true;
        break;
      }
    }
    if (!dxca::dsound::stepCircularCursorLock(false, "BeginSafeLock", overlapsExisting)) {
      return DSERR_INVALIDPARAM;
    }
    uint8_t* base = slab_->pcmBytes.data();
    ActiveLock al{};
    al.off1 = off1;
    al.len1 = len1;
    al.off2 = off2;
    al.len2 = len2;
    al.p1 = base + off1;
    al.p2 = len2 > 0u ? (base + off2) : nullptr;
    slab_->activeLocks.push_back(al);
    *ppvAudioPtr1 = al.p1;
    *pdwAudioBytes1 = al.len1;
    if (ppvAudioPtr2) {
      *ppvAudioPtr2 = al.p2;
    }
    if (pdwAudioBytes2) {
      *pdwAudioBytes2 = al.len2;
    }
  }
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSoundBuffer::Unlock(LPVOID pvAudioPtr1, DWORD dwAudioBytes1,
                                             LPVOID pvAudioPtr2, DWORD dwAudioBytes2) {
  if (isPrimary_ || !slab_) {
    return DSERR_INVALIDCALL;
  }
  std::vector<DxcaFxNode*> fxSnapshot;
  {
    dxca::protocol::ScopedHierarchicalCs voiceLock(&cs_, dxca::protocol::LockLevel::Voice);
    for (DxcaFxNode* node : fxChain_) {
      if (node) {
        node->AddRefFx();
        fxSnapshot.push_back(node);
      }
    }
  }

  dxca::protocol::ScopedHierarchicalCs slabLock(&slab_->cs, dxca::protocol::LockLevel::Xapo);
  ActiveLock matched{};
  bool found = false;
  for (auto it = slab_->activeLocks.begin(); it != slab_->activeLocks.end(); ++it) {
    if (dxca::dsound::validateDsUnlockMatch(it->p1 == pvAudioPtr1, dwAudioBytes1, it->len1,
                                            pvAudioPtr2 == nullptr, dwAudioBytes2,
                                            it->p2 == pvAudioPtr2, it->len2)) {
      matched = *it;
      slab_->activeLocks.erase(it);
      found = true;
      break;
    }
  }
  if (!found) {
    slabLock.unlock();
    for (DxcaFxNode* n : fxSnapshot) {
      n->ReleaseFx();
    }
    return DSERR_INVALIDPARAM;
  }

  bool hasCustomDmo = false;
  for (DxcaFxNode* n : fxSnapshot) {
    if (n && n->isCustomDmo()) {
      hasCustomDmo = true;
      break;
    }
  }

  if (dwAudioBytes1 > 0u || dwAudioBytes2 > 0u) {
    if (hasCustomDmo) {
      // Keep slab_->pcmBytes untouched (clean) so SetFX(0) or switching to standard FX can
      // restore original unprocessed PCM; process into a temporary upload copy instead.
      std::vector<uint8_t> processed = slab_->pcmBytes;
      const uint32_t totalBytes = static_cast<uint32_t>(processed.size());
      for (DxcaFxNode* n : fxSnapshot) {
        if (n && n->isCustomDmo()) {
          n->processInPlace(processed.data(), totalBytes, 0u);
        }
      }
      uint32_t poolOff = 0u;
      if (totalBytes <= kMaxInlinePoolUpload &&
          stagePoolSlice(processed.data(), totalBytes, &poolOff)) {
        DxcaCmdBufferDataPayload bp{
            slab_->bufferId, slab_->dxcaFormat, slab_->fmt.Format.nSamplesPerSec,
            poolOff,         totalBytes,        0u};
        winedxca_submit_packet(DXCA_CMD_BUFFER_DATA, 0u, &bp, sizeof(bp), 1, nullptr);
      } else {
        winedxca_upload_buffer_sync(slab_->bufferId, slab_->dxcaFormat,
                                    slab_->fmt.Format.nSamplesPerSec, processed.data(), totalBytes);
      }
      slab_->uploadedOnce = true;
    } else if (!slab_->uploadedOnce && dwAudioBytes1 > 0u && dwAudioBytes2 > 0u) {
      uploadFullSlabLocked();
    } else if (dwAudioBytes1 > 0u && dwAudioBytes2 > 0u) {
      DxcaBatchGuard batch;
      patchSlabSliceLocked(matched.off1, dwAudioBytes1);
      patchSlabSliceLocked(matched.off2, dwAudioBytes2);
    } else {
      if (dwAudioBytes1 > 0u) {
        patchSlabSliceLocked(matched.off1, dwAudioBytes1);
      }
      if (dwAudioBytes2 > 0u) {
        patchSlabSliceLocked(matched.off2, dwAudioBytes2);
      }
    }
  }
  for (DxcaFxNode* n : fxSnapshot) {
    if (n) n->ReleaseFx();
  }
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSoundBuffer::Play(DWORD dwReserved1, DWORD dwReserved2, DWORD dwFlags) {
  if (!dxca::dsound::validateDsPlayFlags(isPrimary_, flags_, dwReserved1, dwReserved2, dwFlags)) {
    return DSERR_INVALIDPARAM;
  }
  bool needVoice = false;
  bool alreadyPlaying = false;
  {
    dxca::protocol::ScopedHierarchicalCs bufLock(&cs_, dxca::protocol::LockLevel::Voice);
    if (isPrimary_) {
      const auto clk = dxca::dsound::resolvePrimaryClockOnPlay(primaryAccumMs_, primaryStartMs_,
                                                               monotonicTimeMs(), playing_);
      primaryAccumMs_ = clk.nextAccumMs;
      primaryStartMs_ = clk.nextStartMs;
      playing_ = true;
      return DS_OK;
    }
    DWORD curPlay = 0u;
    DWORD curWrite = 0u;
    readCursorAndStateLocked(curPlay, curWrite, alreadyPlaying);
    if ((flags_ & DSBCAPS_LOCDEFER) != 0u) {
      voiceManagerPriority_ = dwReserved2;
    }
    const bool wantLoop = (dwFlags & DSBPLAY_LOOPING) != 0u;
    const dxca::dsound::DsNotifyState prevNotifyState =
        alreadyPlaying ? (looping_ ? dxca::dsound::DsNotifyState::PlayingLoop
                                   : dxca::dsound::DsNotifyState::PlayingOneShot)
                       : dxca::dsound::DsNotifyState::Stopped;
    const auto tr = dxca::dsound::stepDsNotifyProtocol(
        prevNotifyState, wantLoop ? dxca::dsound::DsNotifyEvent::PlayLoop
                                  : dxca::dsound::DsNotifyEvent::PlayOneShot);
    looping_ = (tr.nextState == "PlayingLoop");
    playing_ = (tr.nextState != "Stopped");
    notifyWasPlaying_ = playing_;
    if (alreadyPlaying && voiceId_ != 0u) {
      bufLock.unlock();
      pushVoiceParams();
      return DS_OK;
    }
    needVoice = (voiceId_ == 0u && playing_);
    if (!needVoice && playing_) {
      playPending_ = true;
      playSerial_ = gState.nextPlaySerial();
    }
  }

  for (int attempt = 0; attempt < 2; ++attempt) {
    uint32_t leasedVid = 0u;
    if (needVoice) {
      leasedVid = device_ ? device_->acquireVoiceForPlay(this) : gState.allocVoice();
      if (leasedVid == 0u) {
        dxca::protocol::ScopedHierarchicalCs bufLock(&cs_, dxca::protocol::LockLevel::Voice);
        playing_ = false;
        notifyWasPlaying_ = false;
        playPending_ = false;
        return DSERR_OUTOFMEMORY;
      }
    }

    bool retryLease = false;
    {
      dxca::protocol::ScopedHierarchicalCs bufLock(&cs_, dxca::protocol::LockLevel::Voice);
      bool freshlyLeased = false;
      if (leasedVid != 0u) {
        if (voiceId_ == 0u && playing_) {
          voiceId_ = leasedVid;
          freshlyLeased = true;
        } else {
          gState.freeVoice(leasedVid);
        }
      }
      if (playing_ && voiceId_ == 0u) {
        retryLease = true;
      } else if (playing_) {
        playPending_ = true;
        playSerial_ = gState.nextPlaySerial();
        if (freshlyLeased) {
          winedxca_submit_packet(DXCA_CMD_VOICE_CREATE, voiceId_, nullptr, 0u, 1,
                                 &lastLifecycleSeq_);
          bindSlabToVoice();
          if (trackedPlayByte_ != 0u && slab_ && slab_->bytesPerFrame > 0u) {
            DxcaCmdVoiceSeekPayload seek{};
            seek.frameOffset = trackedPlayByte_ / slab_->bytesPerFrame;
            winedxca_submit_packet(DXCA_CMD_VOICE_SEEK, voiceId_, &seek, sizeof(seek), 1,
                                   &lastLifecycleSeq_);
          }
        }
      }
    }
    if (!retryLease) {
      break;
    }
    needVoice = true;
  }

  // Strict lock hierarchy: call pushVoiceParams() without holding cs_.
  pushVoiceParams();

  {
    dxca::protocol::ScopedHierarchicalCs bufLock(&cs_, dxca::protocol::LockLevel::Voice);
    if (playing_ && voiceId_ != 0u) {
      winedxca_submit_packet(DXCA_CMD_VOICE_PLAY, voiceId_, nullptr, 0u, 1, &lastLifecycleSeq_);
    }
    playPending_ = false;
  }
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSoundBuffer::Stop() {
  std::vector<HANDLE> toSignal;
  {
    dxca::protocol::ScopedHierarchicalCs bufLock(&cs_, dxca::protocol::LockLevel::Voice);
    if (isPrimary_) {
      primaryAccumMs_ = dxca::dsound::stepPrimaryClockAccum(primaryAccumMs_, primaryStartMs_,
                                                            monotonicTimeMs(), playing_);
      playing_ = false;
      return DS_OK;
    }
    DWORD tmpPlay = 0u;
    DWORD tmpWrite = 0u;
    bool curPlaying = false;
    readCursorAndStateLocked(tmpPlay, tmpWrite, curPlaying);
    const uint32_t prevPos = lastNotifyPos_;
    const bool hadPlaying = notifyWasPlaying_ || curPlaying;
    const std::string_view prevNotifyState =
        hadPlaying ? (looping_ ? "PlayingLoop" : "PlayingOneShot") : "Stopped";
    const auto tr = dxca::dsound::stepDsNotifyProtocol(prevNotifyState, "StopCall");
    trackedPlayByte_ = static_cast<uint32_t>(tmpPlay);
    lastNotifyPos_ = static_cast<uint32_t>(tmpPlay);
    playing_ = false;
    notifyWasPlaying_ = false;
    releaseVoiceLeaseLocked();

    if (hadPlaying && slab_) {
      for (const auto& n : notifies_) {
        if (!n.hEventNotify) continue;
        if (n.dwOffset == static_cast<DWORD>(DSBPN_OFFSETSTOP)) {
          if (tr.firesOffsetStop) {
            toSignal.push_back(n.hEventNotify);
          }
        } else if (tmpPlay != prevPos && dxca::dsound::notifyOffsetCrossedSafe(
                                             prevPos, tmpPlay, n.dwOffset, slab_->byteSize,
                                             !tr.suppressZeroCross, false)) {
          toSignal.push_back(n.hEventNotify);
        }
      }
    }
  }

  for (HANDLE ev : toSignal) {
    SetEvent(ev);
  }
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSoundBuffer::SetCurrentPosition(DWORD dwNewPosition) {
  const auto sp = dxca::dsound::validateDsSeekPos(isPrimary_, slab_ != nullptr, dwNewPosition,
                                                  slab_ ? slab_->byteSize : 0u,
                                                  slab_ ? slab_->bytesPerFrame : 0u);
  if (sp.status == 1u) return DSERR_INVALIDCALL;
  if (sp.status == 2u) return DSERR_INVALIDPARAM;
  dxca::protocol::ScopedHierarchicalCs bufLock(&cs_, dxca::protocol::LockLevel::Voice);
  trackedPlayByte_ = dwNewPosition;
  lastNotifyPos_ = dwNewPosition;
  if (voiceId_ != 0u) {
    DxcaCmdVoiceSeekPayload seek{};
    seek.frameOffset = static_cast<uint32_t>(sp.frameOffset);
    winedxca_submit_packet(DXCA_CMD_VOICE_SEEK, voiceId_, &seek, sizeof(seek), 1,
                           &lastLifecycleSeq_);
  }
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSoundBuffer::Restore() {
  return DS_OK;
}

void DxcaDirectSoundBuffer::pollNotifyTick() {
  std::vector<HANDLE> toSignal;
  {
    dxca::protocol::ScopedHierarchicalCs bufLock(&cs_, dxca::protocol::LockLevel::Voice);
    if (notifies_.empty() || !slab_ || isPrimary_) {
      return;
    }
    const uint32_t prevPos = lastNotifyPos_;
    const bool wasPlaying = notifyWasPlaying_;

    DWORD curPos = prevPos;
    DWORD curWrite = prevPos;
    bool curPlaying = false;
    readCursorAndStateLocked(curPos, curWrite, curPlaying);

    const std::string_view prevState =
        wasPlaying ? (looping_ ? "PlayingLoop" : "PlayingOneShot") : "Stopped";
    const std::string_view evtName =
        (wasPlaying && !curPlaying) ? (looping_ ? "StopCall" : "OneShotEob") : "Advance";
    const auto tr = dxca::dsound::stepDsNotifyProtocol(prevState, evtName);

    if (wasPlaying || curPlaying) {
      for (const auto& n : notifies_) {
        if (!n.hEventNotify) {
          continue;
        }
        if (n.dwOffset == static_cast<DWORD>(DSBPN_OFFSETSTOP)) {
          if (tr.firesOffsetStop) {
            toSignal.push_back(n.hEventNotify);
          }
        } else if (curPos != prevPos && dxca::dsound::notifyOffsetCrossedSafe(
                                            prevPos, curPos, n.dwOffset, slab_->byteSize,
                                            !tr.suppressZeroCross, curPlaying)) {
          toSignal.push_back(n.hEventNotify);
        }
      }
    }

    lastNotifyPos_ = curPos;
    notifyWasPlaying_ = curPlaying;
  }

  for (HANDLE ev : toSignal) {
    SetEvent(ev);
  }
}

HRESULT WINAPI DxcaDirectSoundBuffer::NotifyTearoff::QueryInterface(REFIID riid, void** ppv) {
  return owner_->QueryInterface(riid, ppv);
}
ULONG WINAPI DxcaDirectSoundBuffer::NotifyTearoff::AddRef() {
  return owner_->addRefInterface(owner_->refNotify_);
}
ULONG WINAPI DxcaDirectSoundBuffer::NotifyTearoff::Release() {
  return owner_->releaseInterface(owner_->refNotify_);
}

HRESULT WINAPI DxcaDirectSoundBuffer::NotifyTearoff::SetNotificationPositions(
    DWORD cPositionNotifies, LPCDSBPOSITIONNOTIFY lpcPositionNotifies) {
  if (!owner_->slab_) {
    return DSERR_INVALIDCALL;
  }
  if ((cPositionNotifies > 0u && !lpcPositionNotifies) ||
      (cPositionNotifies == 0u && lpcPositionNotifies != nullptr)) {
    return DSERR_INVALIDPARAM;
  }
  for (DWORD i = 0u; i < cPositionNotifies; ++i) {
    const DWORD prevOff = (i > 0u) ? lpcPositionNotifies[i - 1u].dwOffset : 0u;
    if (!dxca::dsound::validateDsNotifyOffsetStep(i, lpcPositionNotifies[i].hEventNotify != nullptr,
                                                  lpcPositionNotifies[i].dwOffset, prevOff,
                                                  owner_->slab_->byteSize)) {
      return DSERR_INVALIDPARAM;
    }
  }
  {
    dxca::protocol::ScopedHierarchicalCs bufLock(&owner_->cs_, dxca::protocol::LockLevel::Voice);
    DWORD curPlay = 0u;
    DWORD curWrite = 0u;
    bool curPlaying = false;
    owner_->readCursorAndStateLocked(curPlay, curWrite, curPlaying);
    const std::string_view curState =
        curPlaying ? (owner_->looping_ ? "PlayingLoop" : "PlayingOneShot") : "Stopped";
    if (!dxca::dsound::stepDsNotifyProtocol(curState, "SetNotifies").allowsSetNotifies) {
      return DSERR_INVALIDCALL;
    }
    if (cPositionNotifies > 0u) {
      owner_->notifies_.assign(lpcPositionNotifies, lpcPositionNotifies + cPositionNotifies);
    } else {
      owner_->notifies_.clear();
    }
    owner_->lastNotifyPos_ = owner_->trackedPlayByte_;
    owner_->notifyWasPlaying_ = false;
  }
  if (cPositionNotifies > 0u && owner_->device_) {
    owner_->device_->ensureNotifyThread();
  }
  return DS_OK;
}

// --- IKsPropertySet (EAX 2.0 Listener & Buffer) ---

void DxcaDirectSoundBuffer::clearFxChain() {
  for (DxcaFxNode* node : fxChain_) {
    if (node) {
      // Detach owner and clear auxSlot BEFORE releasing the slot back to gState so concurrent
      // SetAllParameters() calls on a retained IDirectSoundFX* cannot clobber a recycled slot.
      const uint32_t slot = node->auxSlot();
      node->detachOwner();
      node->setAuxSlot(0u);
      if (slot >= 1u && slot <= 4u) {
        DxcaCmdEfxSlotPayload clearSlot{kFxAuxSlotBase + (slot - 1u), 0u, 0.0f, 0u};
        winedxca_submit_packet(DXCA_CMD_EFX_SLOT_SET, 0u, &clearSlot, sizeof(clearSlot), 0,
                               nullptr);
        gState.freeFxSlot(slot);
      }
      node->ReleaseFx();
    }
  }
  fxChain_.clear();
}

void DxcaDirectSound::registerBuffer(DxcaDirectSoundBuffer* buf) {
  dxca::protocol::ScopedHierarchicalCs devLock(&cs_, dxca::protocol::LockLevel::Lifecycle);
  buffers_.push_back(buf);
  if (buf->isPrimary_) {
    primaryBuffer_ = buf;
  }
}

void DxcaDirectSound::unregisterBuffer(DxcaDirectSoundBuffer* buf) {
  dxca::protocol::ScopedHierarchicalCs devLock(&cs_, dxca::protocol::LockLevel::Lifecycle);
  buffers_.erase(std::remove(buffers_.begin(), buffers_.end(), buf), buffers_.end());
  if (primaryBuffer_ == buf) {
    primaryBuffer_ = nullptr;
  }
}

uint32_t DxcaDirectSound::acquireVoiceForPlay(DxcaDirectSoundBuffer* requester) {
  if (uint32_t vid = gState.allocVoice(); vid != 0u) {
    return vid;
  }
  std::vector<DxcaDirectSoundBuffer*> snapshot;
  {
    dxca::protocol::ScopedHierarchicalCs devLock(&cs_, dxca::protocol::LockLevel::Lifecycle);
    snapshot.reserve(buffers_.size());
    for (DxcaDirectSoundBuffer* b : buffers_) {
      if (b && !b->isPrimary_ && b != requester && b->tryAddRefInternal()) {
        snapshot.push_back(b);
      }
    }
  }

  uint32_t vid = 0u;
  // Pass 1: reclaim voices whose one-shot playback has already stopped naturally.
  for (DxcaDirectSoundBuffer* b : snapshot) {
    bool released = false;
    {
      dxca::protocol::ScopedHierarchicalCs bufLock(&b->cs_, dxca::protocol::LockLevel::Voice);
      if (b->voiceId_ != 0u && !b->playPending_) {
        DWORD tmpPlay = 0u;
        DWORD tmpWrite = 0u;
        bool curPlaying = false;
        b->readCursorAndStateLocked(tmpPlay, tmpWrite, curPlaying);
        released = (b->voiceId_ == 0u);
      }
    }
    if (released) {
      vid = gState.allocVoice();
      if (vid != 0u) {
        break;
      }
    }
  }

  // Pass 2: evict the lowest-priority, non-looping, oldest leased voice.
  if (vid == 0u) {
    bool hasBest = false;
    size_t bestIdx = 0u;
    uint32_t bestPrio = 0u;
    bool bestLoop = false;
    uint64_t bestSerial = 0u;
    for (size_t i = 0u; i < snapshot.size(); ++i) {
      DxcaDirectSoundBuffer* b = snapshot[i];
      dxca::protocol::ScopedHierarchicalCs bufLock(&b->cs_, dxca::protocol::LockLevel::Voice);
      if (dxca::dsound::dsShouldPreferVoiceVictim(
              b->voiceId_ != 0u, b->playPending_, b->voiceManagerPriority_, b->looping_,
              b->playSerial_, hasBest, bestPrio, bestLoop, bestSerial)) {
        hasBest = true;
        bestIdx = i;
        bestPrio = b->voiceManagerPriority_;
        bestLoop = b->looping_;
        bestSerial = b->playSerial_;
      }
    }
    if (hasBest) {
      DxcaDirectSoundBuffer* victim = snapshot[bestIdx];
      {
        dxca::protocol::ScopedHierarchicalCs bufLock(&victim->cs_,
                                                     dxca::protocol::LockLevel::Voice);
        if (victim->voiceId_ != 0u && !victim->playPending_) {
          DWORD tmpPlay = 0u;
          DWORD tmpWrite = 0u;
          bool curPlaying = false;
          victim->readCursorAndStateLocked(tmpPlay, tmpWrite, curPlaying);
          victim->playing_ = false;
          victim->notifyWasPlaying_ = false;
          victim->releaseVoiceLeaseLocked();
        }
      }
      vid = gState.allocVoice();
    }
  }

  for (DxcaDirectSoundBuffer* b : snapshot) {
    b->releaseInternal();
  }
  return vid;
}

void DxcaDirectSound::ensureNotifyThread() {
  dxca::protocol::ScopedHierarchicalCs devLock(&cs_, dxca::protocol::LockLevel::Lifecycle);
  if (!notifyThread_) {
    notifyStopEvent_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (notifyStopEvent_) {
      notifyThread_ = CreateThread(nullptr, 0u, notifyWatcherProc, this, 0u, nullptr);
    }
  }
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

}  // namespace dxca::dsound::detail
