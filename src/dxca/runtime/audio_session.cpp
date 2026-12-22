// @formal-binding: F-BACK-1.1, F-BACK-1.3, F-BACK-2.2, F-BRG-1.1, F-BRG-1.2, F-BRG-1.3 | lean: DxcaCore.EpochLifetime, DxcaCore.ControlRing, DxcaCore.PoolAndQueue, DxcaCore.BridgeRoundTrip, DxcaCore.RtPeripherals, DxcaCore.SpatialAndCoreAudio | tla: AudioEpochLifetime.tla, SharedControlRing.tla, SharedCaptureRing.tla
#include "runtime/audio_session.hpp"

#include "config/env.hpp"
#include "coreaudio/auhal_ioproc_rt.hpp"
#include "generated/spatial_ca.generated.hpp"
#include "protocol/wire_validate.hpp"

#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>

namespace dxca::runtime {

namespace {

bool isPowerOfTwo(uint32_t value) noexcept {
  return value != 0u && (value & (value - 1u)) == 0u;
}

enum class DoorbellPc : uint8_t { Running = 0u, SetSleep = 1u, Recheck = 2u, Asleep = 3u };

constexpr bool doorbellStrEq(const char* a, const char* b) noexcept {
  while (*a != '\0' && *b != '\0') {
    if (*a != *b) return false;
    ++a;
    ++b;
  }
  return *a == *b;
}

constexpr DoorbellPc parseDoorbellPc(const char* s) noexcept {
  if (doorbellStrEq(s, "Running")) return DoorbellPc::Running;
  if (doorbellStrEq(s, "SetSleep")) return DoorbellPc::SetSleep;
  if (doorbellStrEq(s, "Recheck")) return DoorbellPc::Recheck;
  return DoorbellPc::Asleep;
}

// Direct bidirectional TLA+ table consumer (`SharedControlRing.tla` <-> `audio_session.cpp`).
constexpr DoorbellPc stepDoorbellPc(const char* fromPc, const char* event) noexcept {
#define DXCA_DOORBELL_TRANSITION(FROM_PC, EVENT, SAFE_NEXT, UNSAFE_NEXT) \
  if (doorbellStrEq(FROM_PC, fromPc) && doorbellStrEq(EVENT, event)) {   \
    return parseDoorbellPc(SAFE_NEXT);                                   \
  }
#include "generated/control_ring_transition_table.generated.inc"
#undef DXCA_DOORBELL_TRANSITION
  return parseDoorbellPc(fromPc);
}

}  // namespace

std::unique_ptr<AudioSession> AudioSession::create(const DxcaSessionCreateDesc& desc,
                                                   void* controlRingPtr, void* pcmPoolPtr,
                                                   void* cursorTablePtr, bool forceFallbackClock,
                                                   void* captureRingPtr) {
  auto session = std::unique_ptr<AudioSession>(new AudioSession());
  if (!session->init(desc, controlRingPtr, pcmPoolPtr, cursorTablePtr, forceFallbackClock,
                     captureRingPtr, false)) {
    return nullptr;
  }
  return session;
}

std::unique_ptr<AudioSession> AudioSession::createSteppable(const DxcaSessionCreateDesc& desc,
                                                            void* controlRingPtr, void* pcmPoolPtr,
                                                            void* cursorTablePtr,
                                                            void* captureRingPtr) {
  auto session = std::unique_ptr<AudioSession>(new AudioSession());
  if (!session->init(desc, controlRingPtr, pcmPoolPtr, cursorTablePtr, true, captureRingPtr,
                     true)) {
    return nullptr;
  }
  return session;
}

AudioSession::~AudioSession() {
  shutdown();
}

bool AudioSession::init(const DxcaSessionCreateDesc& desc, void* controlRingPtr, void* pcmPoolPtr,
                        void* cursorTablePtr, bool forceFallbackClock, void* captureRingPtr,
                        bool steppable) {
  if (!controlRingPtr || !cursorTablePtr ||
      desc.controlRingBytes <= sizeof(DxcaSharedControlRingHeader) || desc.cursorSlotCount < 2u) {
    return false;
  }

  auto* hdr = static_cast<DxcaSharedControlRingHeader*>(controlRingPtr);
  if (hdr->magic != DXCA_CONTROL_RING_MAGIC || hdr->abiVersion != DXCA_ABI_VERSION ||
      !isPowerOfTwo(hdr->capacityBytes) ||
      sizeof(DxcaSharedControlRingHeader) + hdr->capacityBytes > desc.controlRingBytes) {
    return false;
  }

  desc_ = desc;
  ringHdr_ = hdr;
  ringData_ = reinterpret_cast<uint8_t*>(hdr + 1);
  ringDataCap_ = hdr->capacityBytes;
  pcmPool_ = static_cast<const uint8_t*>(pcmPoolPtr);
  pcmPoolBytes_ = desc.pcmPoolBytes;
  cursorTable_ = static_cast<DxcaSharedCursorSlot*>(cursorTablePtr);
  cursorSlotCount_ = desc.cursorSlotCount;

  mixer_ = std::make_unique<dsp::MixerRt>();
  mixer_->reset();
  mixer_->setHrtfMode(desc.config.hrtfMode == 1u ? 1u : 0u);
  mixer_->setHrtfProfile(desc.config.hrtfProfile);
  updateDefaultKemarForSampleRate(desc.config.sampleRate > 0u ? desc.config.sampleRate : 48000u);
  if (desc.config.hrtfProfile == DXCA_HRTF_PROFILE_SOFA && desc.hrtfSofaPathUtf8[0] != '\0') {
    (void)reloadHrirTableFromPath(desc.hrtfSofaPathUtf8);
  }

  // Apply initial runtime global model defaults from cold POD session config.
  {
    dsp::RtCommand initGlobal{};
    initGlobal.op = dsp::RtOp::SetGlobalModel;
    initGlobal.globalModel.distanceModel = DXCA_DIST_INVERSE_CLAMPED;
    initGlobal.globalModel.dopplerFactor = 1.0f;
    initGlobal.globalModel.dopplerVelocity = 1.0f;
    initGlobal.globalModel.speedOfSound = 343.3f;
    initGlobal.globalModel.resamplerMode = desc.config.resamplerMode;
    initGlobal.globalModel.eaxEnabled = desc.config.eaxEnabled;
    mixer_->tryPushCommand(initGlobal);
  }

  capture_.setVoiceProcessing(desc.config.captureVoiceProcessing != 0u);
  if (captureRingPtr && desc.captureRingBytes > sizeof(DxcaSharedCaptureRingHeader)) {
    auto* capHdr = static_cast<DxcaSharedCaptureRingHeader*>(captureRingPtr);
    uint8_t* capData = reinterpret_cast<uint8_t*>(capHdr + 1);
    const uint32_t capDataBytes =
        desc.captureRingBytes - static_cast<uint32_t>(sizeof(DxcaSharedCaptureRingHeader));
    capHdr_ = capHdr;
    capData_ = capData;
    capDataBytes_ = capDataBytes;
    capture_.attachRing(capHdr, capData, capDataBytes, desc.config.captureMode, forceFallbackClock);
  }
  tapFloatScratch_.resize(2048u * 2u);
  tapInt16Scratch_.resize(2048u * 2u);
  loopbackBytesScratch_.resize(2048u * 8u);

  if (desc.tapWavPathUtf8[0] != '\0') {
    openWavTap(desc.tapWavPathUtf8);
  }
  if (const char* tracePath = dxca::config::getenvNonEmpty("DXCA_TRACE_PATH")) {
    openTraceFile(tracePath);
  }
  openLiveStatusFile();

  forceFallbackClock_ = forceFallbackClock;
  steppable_ = steppable;
  initDone_ = false;
  initOk_ = false;

  __atomic_store_n(&ringHdr_->doorbellState, DXCA_DOORBELL_AWAKE, __ATOMIC_RELEASE);
  stopRequested_.store(false, std::memory_order_release);
  if (steppable_) {
    initOk_ = true;
    initDone_ = true;
    publishLiveStatus(true);
    return true;
  }
  controlThread_ = std::thread(&AudioSession::controlThreadLoop, this);

  {
    protocol::ScopedHierarchicalLock lock(initMu_, protocol::LockLevel::Voice);
    initCv_.wait(lock.underlying(), [this]() { return initDone_; });
    if (!initOk_) {
      lock.unlock();
      stopRequested_.store(true, std::memory_order_release);
      wakeCv_.notify_all();
      if (controlThread_.joinable()) {
        controlThread_.join();
      }
      capture_.stop();
      closeLiveStatusFile();
      closeWavTap();
      drainTraceRing();
      closeTraceFile();
      return false;
    }
  }
  return true;
}

void AudioSession::shutdown() noexcept {
  protocol::ScopedHierarchicalLock shutLock(shutdownMu_, protocol::LockLevel::Lifecycle);
  if (shutdownDone_) {
    return;
  }
  {
    protocol::ScopedHierarchicalLock wakeLock(wakeMu_, protocol::LockLevel::Xapo);
    stopRequested_.store(true, std::memory_order_release);
  }
  wakeCv_.notify_all();
  syncUploadCv_.notify_all();
  if (controlThread_.joinable()) {
    controlThread_.join();
  }
  {
    protocol::ScopedHierarchicalLock lock(syncUploadMu_, protocol::LockLevel::Voice);
    while (!syncUploads_.empty()) {
      auto req = std::move(syncUploads_.front());
      syncUploads_.pop();
      if (req) {
        req->result = false;
      }
    }
    syncUploadsPending_.store(false, std::memory_order_release);
  }
  syncUploadCv_.notify_all();
  headTracker_.stop();
  capture_.stop();
  auhal_.stop();
  closeLiveStatusFile();
  drainWavTap();
  loopbackActive_ = false;
  closeWavTap();
  drainTraceRing();
  closeTraceFile();
  shutdownDone_ = true;
}

void AudioSession::rtRenderTrampoline(void* userData, float* outStereo, uint32_t frameCount,
                                      uint32_t sampleRate) noexcept {
  auto* self = static_cast<AudioSession*>(userData);
  if (!self) {
    return;
  }
  if (self->ringHdr_ && self->mixer_) {
    const uint32_t atten = __atomic_load_n(&self->ringHdr_->focusAttenMilli, __ATOMIC_ACQUIRE);
    const uint32_t gainMilli = dxca::generated::spatial_ca::computeFocusGainMilli(atten);
    self->mixer_->setFocusGain(static_cast<float>(gainMilli) * 0.001f);
  }
  if (self->mixer_ && (self->desc_.config.headTrackingMode != 0u || self->headTracker_.active())) {
    float qw = 1.0f;
    float qx = 0.0f;
    float qy = 0.0f;
    float qz = 0.0f;
    self->headTracker_.getQuaternion(qw, qx, qy, qz);
    self->mixer_->setHeadTrackQuaternion(qw, qx, qy, qz);
  }
  coreaudio::rtRenderSessionStep(
      self->mixer_.get(), outStereo, frameCount, sampleRate, self->cursorTable_,
      self->cursorSlotCount_, &self->renderBlockNsMax_, &self->traceEnabled_, &self->rtTraceRing_);
}

void AudioSession::onOutputDeviceChanged(void* userData) noexcept {
  auto* self = static_cast<AudioSession*>(userData);
  if (self) {
    self->ringDoorbell(4u);
  }
}

void AudioSession::simulateHotSwitch(uint32_t newSampleRate) noexcept {
  auhal_.simulateHotSwitch(newSampleRate);
}

void AudioSession::ringDoorbell(uint32_t wakeReason) noexcept {
  (void)wakeReason;
  {
    protocol::ScopedHierarchicalLock lock(wakeMu_, protocol::LockLevel::Xapo);
    if (ringHdr_) {
      __atomic_store_n(&ringHdr_->doorbellState, DXCA_DOORBELL_AWAKE, __ATOMIC_RELEASE);
    }
  }
  wakeCv_.notify_all();
}

bool AudioSession::uploadBufferSync(uint32_t bufferId, uint32_t format, uint32_t sampleRate,
                                    const void* data, uint32_t byteSize) {
  if (bufferId == 0u || bufferId >= dsp::kMaxBuffers || !data || byteSize == 0u ||
      sampleRate == 0u) {
    return false;
  }
  auto slab = decodePcmToFloat(data, byteSize, format, sampleRate);
  if (!slab) {
    return false;
  }

  auto req = std::make_shared<PendingSyncUpload>();
  req->bufferId = bufferId;
  req->slab = std::move(slab);
  {
    protocol::ScopedHierarchicalLock lock(syncUploadMu_, protocol::LockLevel::Voice);
    if (stopRequested_.load(std::memory_order_acquire)) {
      return false;
    }
    syncUploads_.push(req);
    syncUploadsPending_.store(true, std::memory_order_release);
  }
  {
    protocol::ScopedHierarchicalLock wakeLock(wakeMu_, protocol::LockLevel::Xapo);
  }
  wakeCv_.notify_all();

  protocol::ScopedHierarchicalLock lock(syncUploadMu_, protocol::LockLevel::Voice);
  (void)syncUploadCv_.wait_for(lock.underlying(), std::chrono::seconds(10), [&req, this]() {
    return req->result.has_value() || stopRequested_.load(std::memory_order_acquire);
  });
  return req->result.has_value() && *req->result;
}

void AudioSession::getMetrics(DxcaMetricsCounters* outCounters) const noexcept {
  if (!outCounters || !mixer_) {
    return;
  }
  outCounters->rt_underruns = mixer_->underrunCount();
  outCounters->epoch_reclaimed_slabs = reclaimedSlabs_.load(std::memory_order_acquire);
  outCounters->capture_overruns = capture_.overrunCount();
  outCounters->render_block_ns_max = renderBlockNsMax_.load(std::memory_order_acquire);
}

void AudioSession::stepControlOnce() {
  drainControlRing();
  processPendingSyncUploads();
  reapRetiredSlabs();
  drainWavTap();
  drainTraceRing();
  publishLiveStatus(true);
}

bool AudioSession::tryEnterControlSleep(void (*beforeRecheck)(void*), void* hookCtx) noexcept {
  if (!ringHdr_) {
    return false;
  }
  const uint64_t r = __atomic_load_n(&ringHdr_->readOffset, __ATOMIC_RELAXED);
  const uint64_t w = __atomic_load_n(&ringHdr_->writeOffset, __ATOMIC_ACQUIRE);
  if (r < w || syncUploadsPending_.load(std::memory_order_acquire) ||
      auhal_.hasPendingReconfigure()) {
    __atomic_store_n(&ringHdr_->doorbellState, DXCA_DOORBELL_AWAKE, __ATOMIC_RELEASE);
    return false;
  }
  const DoorbellPc pcSetSleep = stepDoorbellPc("Running", "TrySleep");
  if (pcSetSleep == DoorbellPc::SetSleep) {
    __atomic_store_n(&ringHdr_->doorbellState, DXCA_DOORBELL_SLEEPING, __ATOMIC_SEQ_CST);
  }
  if (beforeRecheck) {
    beforeRecheck(hookCtx);
  }
  if (stepDoorbellPc("SetSleep", "CommitSleep") == DoorbellPc::Recheck) {
    const uint64_t recheckW = __atomic_load_n(&ringHdr_->writeOffset, __ATOMIC_SEQ_CST);
    const DoorbellPc afterRecheck =
        stepDoorbellPc("Recheck", (r < recheckW) ? "QueueNonEmpty" : "QueueEmpty");
    if (afterRecheck == DoorbellPc::Running) {
      __atomic_store_n(&ringHdr_->doorbellState, DXCA_DOORBELL_AWAKE, __ATOMIC_RELEASE);
      return false;
    }
  }
  return true;
}

void AudioSession::wakeControlFromSleep() noexcept {
  if (ringHdr_) {
    __atomic_store_n(&ringHdr_->doorbellState, DXCA_DOORBELL_AWAKE, __ATOMIC_RELEASE);
  }
}

void AudioSession::stepRenderBlock(float* outStereo, uint32_t frameCount,
                                   uint32_t sampleRate) noexcept {
  rtRenderTrampoline(this, outStereo, frameCount, sampleRate);
}

uint64_t AudioSession::droppedPacketCount() const noexcept {
  return ringHdr_ ? __atomic_load_n(&ringHdr_->droppedPackets, __ATOMIC_ACQUIRE) : 0u;
}

void AudioSession::applyReconfigureFollowup() {
  if (!mixer_) {
    return;
  }
  updateDefaultKemarForSampleRate(auhal_.sampleRate() > 0u ? auhal_.sampleRate() : 48000u);
  const bool isHeadphone = auhal_.isHeadphoneOutput();
  if (desc_.config.hrtfMode == 2u) {
    mixer_->setHrtfMode(isHeadphone ? 1u : 0u);
  }
  if (desc_.config.headTrackingMode != 0u) {
    headTracker_.updateRoute(isHeadphone, desc_.headTrackingSocketUtf8);
  }
  if (desc_.config.btPopGuardEnabled != 0u) {
    mixer_->triggerDeclickFadeIn(std::max<uint32_t>(auhal_.sampleRate() / 100u, 64u));
  }
  loopbackResampPhase_ = 0.0;
}

void AudioSession::controlThreadLoop() {
  const bool started =
      auhal_.start(desc_.config.sampleRate, desc_.config.periodFrames, forceFallbackClock_,
                   &AudioSession::rtRenderTrampoline, this, &AudioSession::onOutputDeviceChanged,
                   this, desc_.config.btPopGuardEnabled != 0u);
  if (started && mixer_) {
    updateDefaultKemarForSampleRate(auhal_.sampleRate() > 0u ? auhal_.sampleRate() : 48000u);
    const bool isHeadphone = auhal_.isHeadphoneOutput();
    if (desc_.config.hrtfMode == 2u) {
      mixer_->setHrtfMode(isHeadphone ? 1u : 0u);
    }
    if (desc_.config.headTrackingMode != 0u) {
      (void)headTracker_.start(desc_.config.headTrackingMode, isHeadphone,
                               desc_.headTrackingSocketUtf8);
    }
    if (desc_.config.btPopGuardEnabled != 0u) {
      mixer_->triggerDeclickFadeIn(std::max<uint32_t>(auhal_.sampleRate() / 100u, 64u));
    }
    publishLiveStatus(true);
  }
  {
    protocol::ScopedHierarchicalLock lock(initMu_, protocol::LockLevel::Voice);
    initOk_ = started;
    initDone_ = true;
  }
  initCv_.notify_all();

  if (!started) {
    return;
  }

  while (!stopRequested_.load(std::memory_order_acquire)) {
    const bool reconfigured = auhal_.pollReconfigure();
    if ((reconfigured || reconfigFollowupPending_) && mixer_) {
      reconfigFollowupPending_ = false;
      applyReconfigureFollowup();
    }
    drainControlRing();
    processPendingSyncUploads();
    reapRetiredSlabs();
    drainWavTap();
    drainTraceRing();
    publishLiveStatus(false);

    if (!tryEnterControlSleep(nullptr, nullptr)) {
      continue;
    }

    protocol::ScopedHierarchicalLock lock(wakeMu_, protocol::LockLevel::Xapo);
    wakeCv_.wait_for(lock.underlying(), std::chrono::milliseconds(2), [this]() {
      if (stopRequested_.load(std::memory_order_acquire) ||
          syncUploadsPending_.load(std::memory_order_acquire) || auhal_.hasPendingReconfigure()) {
        return true;
      }
      const uint64_t curR = __atomic_load_n(&ringHdr_->readOffset, __ATOMIC_RELAXED);
      const uint64_t curW = __atomic_load_n(&ringHdr_->writeOffset, __ATOMIC_ACQUIRE);
      return curR < curW;
    });
    if (stepDoorbellPc("Asleep", "ProdWake") == DoorbellPc::Running) {
      __atomic_store_n(&ringHdr_->doorbellState, DXCA_DOORBELL_AWAKE, __ATOMIC_RELEASE);
    }
  }

  drainControlRing();
  processPendingSyncUploads();
  capture_.stop();
  auhal_.stop();
}

}  // namespace dxca::runtime
