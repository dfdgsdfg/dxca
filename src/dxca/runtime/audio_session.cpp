// @formal-binding: F-BACK-1.1, F-BACK-1.3, F-BACK-2.2, F-BRG-1.1, F-BRG-1.2, F-BRG-1.3 | lean: DxcaCore.EpochLifetime, DxcaCore.ControlRing, DxcaCore.PoolAndQueue, DxcaCore.BridgeRoundTrip, DxcaCore.RtPeripherals, DxcaCore.SpatialAndCoreAudio | tla: AudioEpochLifetime.tla, SharedControlRing.tla, SharedCaptureRing.tla
#include "dxca/runtime/audio_session.hpp"

#include "dxca/coreaudio/auhal_ioproc_rt.hpp"
#include "dxca/generated/spatial_ca.generated.hpp"
#include "dxca/protocol/wire_validate.hpp"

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

const char* traceCategoryName(uint16_t cat) noexcept {
  switch (static_cast<dxca::tracing::TraceCategory>(cat)) {
    case dxca::tracing::TraceCategory::AuhalCallback:
      return "auhal";
    case dxca::tracing::TraceCategory::ControlRing:
      return "ring";
    case dxca::tracing::TraceCategory::EpochReclaim:
      return "epoch";
    case dxca::tracing::TraceCategory::DspMix:
      return "dsp";
    case dxca::tracing::TraceCategory::ClockSync:
      return "clock";
    default:
      return "dxca";
  }
}

void writeU16Le(uint8_t* dst, uint16_t v) noexcept {
  dst[0] = static_cast<uint8_t>(v & 0xffu);
  dst[1] = static_cast<uint8_t>((v >> 8u) & 0xffu);
}

void writeU32Le(uint8_t* dst, uint32_t v) noexcept {
  dst[0] = static_cast<uint8_t>(v & 0xffu);
  dst[1] = static_cast<uint8_t>((v >> 8u) & 0xffu);
  dst[2] = static_cast<uint8_t>((v >> 16u) & 0xffu);
  dst[3] = static_cast<uint8_t>((v >> 24u) & 0xffu);
}

}  // namespace

std::unique_ptr<AudioSession> AudioSession::create(const DxcaSessionCreateDesc& desc,
                                                   void* controlRingPtr,
                                                   void* pcmPoolPtr,
                                                   void* cursorTablePtr,
                                                   bool forceFallbackClock,
                                                   void* captureRingPtr) {
  auto session = std::unique_ptr<AudioSession>(new AudioSession());
  if (!session->init(desc, controlRingPtr, pcmPoolPtr, cursorTablePtr, forceFallbackClock,
                     captureRingPtr, false)) {
    return nullptr;
  }
  return session;
}

std::unique_ptr<AudioSession> AudioSession::createSteppable(const DxcaSessionCreateDesc& desc,
                                                            void* controlRingPtr,
                                                            void* pcmPoolPtr,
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

bool AudioSession::init(const DxcaSessionCreateDesc& desc,
                        void* controlRingPtr,
                        void* pcmPoolPtr,
                        void* cursorTablePtr,
                        bool forceFallbackClock,
                        void* captureRingPtr,
                        bool steppable) {
  if (!controlRingPtr || !cursorTablePtr ||
      desc.controlRingBytes <= sizeof(DxcaSharedControlRingHeader) ||
      desc.cursorSlotCount < 2u) {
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
  if (const char* tracePath = std::getenv("DXCA_TRACE_PATH");
      tracePath != nullptr && tracePath[0] != '\0') {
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
    std::unique_lock<std::mutex> lock(initMu_);
    initCv_.wait(lock, [this]() { return initDone_; });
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
  stopRequested_.store(true, std::memory_order_release);
  wakeCv_.notify_all();
  syncUploadCv_.notify_all();
  if (controlThread_.joinable()) {
    controlThread_.join();
  }
  {
    std::lock_guard<std::mutex> lock(syncUploadMu_);
    while (!syncUploads_.empty()) {
      auto req = std::move(syncUploads_.front());
      syncUploads_.pop();
      if (req) {
        req->ok = false;
        req->done = true;
      }
    }
  }
  syncUploadCv_.notify_all();
  headTracker_.stop();
  capture_.stop();
  closeLiveStatusFile();
  drainWavTap();
  loopbackActive_ = false;
  closeWavTap();
  drainTraceRing();
  closeTraceFile();
}

void AudioSession::rtRenderTrampoline(void* userData,
                                      float* outStereo,
                                      uint32_t frameCount,
                                      uint32_t sampleRate) noexcept {
  auto* self = static_cast<AudioSession*>(userData);
  if (!self) {
    return;
  }
  if (self->ringHdr_ && self->mixer_) {
    const uint32_t atten =
        __atomic_load_n(&self->ringHdr_->focusAttenMilli, __ATOMIC_ACQUIRE);
    const uint32_t gainMilli = dxca::generated::spatial_ca::computeFocusGainMilli(atten);
    self->mixer_->setFocusGain(static_cast<float>(gainMilli) * 0.001f);
  }
  if (self->mixer_ &&
      (self->desc_.config.headTrackingMode != 0u || self->headTracker_.active())) {
    float qw = 1.0f;
    float qx = 0.0f;
    float qy = 0.0f;
    float qz = 0.0f;
    self->headTracker_.getQuaternion(qw, qx, qy, qz);
    self->mixer_->setHeadTrackQuaternion(qw, qx, qy, qz);
  }
  coreaudio::rtRenderSessionStep(self->mixer_.get(), outStereo, frameCount, sampleRate,
                                 self->cursorTable_, self->cursorSlotCount_,
                                 &self->renderBlockNsMax_, &self->traceEnabled_, &self->rtTraceRing_);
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
    std::lock_guard<std::mutex> lock(wakeMu_);
    if (ringHdr_) {
      __atomic_store_n(&ringHdr_->doorbellState, DXCA_DOORBELL_AWAKE, __ATOMIC_RELEASE);
    }
  }
  wakeCv_.notify_all();
}

bool AudioSession::uploadBufferSync(uint32_t bufferId,
                                    uint32_t format,
                                    uint32_t sampleRate,
                                    const void* data,
                                    uint32_t byteSize) {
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
    std::lock_guard<std::mutex> lock(syncUploadMu_);
    if (stopRequested_.load(std::memory_order_acquire)) {
      return false;
    }
    syncUploads_.push(req);
  }
  wakeCv_.notify_all();

  std::unique_lock<std::mutex> lock(syncUploadMu_);
  syncUploadCv_.wait(lock, [&req, this]() {
    return req->done || stopRequested_.load(std::memory_order_acquire);
  });
  return req->done && req->ok;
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
  if (r < w) {
    __atomic_store_n(&ringHdr_->doorbellState, DXCA_DOORBELL_AWAKE, __ATOMIC_RELEASE);
    return false;
  }
  __atomic_store_n(&ringHdr_->doorbellState, DXCA_DOORBELL_SLEEPING, __ATOMIC_SEQ_CST);
  if (beforeRecheck) {
    beforeRecheck(hookCtx);
  }
  const uint64_t recheckW = __atomic_load_n(&ringHdr_->writeOffset, __ATOMIC_SEQ_CST);
  if (r < recheckW) {
    __atomic_store_n(&ringHdr_->doorbellState, DXCA_DOORBELL_AWAKE, __ATOMIC_RELEASE);
    return false;
  }
  return true;
}

void AudioSession::wakeControlFromSleep() noexcept {
  if (ringHdr_) {
    __atomic_store_n(&ringHdr_->doorbellState, DXCA_DOORBELL_AWAKE, __ATOMIC_RELEASE);
  }
}

void AudioSession::stepRenderBlock(float* outStereo,
                                   uint32_t frameCount,
                                   uint32_t sampleRate) noexcept {
  rtRenderTrampoline(this, outStereo, frameCount, sampleRate);
}

uint64_t AudioSession::droppedPacketCount() const noexcept {
  return ringHdr_ ? __atomic_load_n(&ringHdr_->droppedPackets, __ATOMIC_ACQUIRE) : 0u;
}

void AudioSession::controlThreadLoop() {
  const bool started = auhal_.start(
      desc_.config.sampleRate, desc_.config.periodFrames, forceFallbackClock_,
      &AudioSession::rtRenderTrampoline, this, &AudioSession::onOutputDeviceChanged, this,
      desc_.config.btPopGuardEnabled != 0u);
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
    std::lock_guard<std::mutex> lock(initMu_);
    initOk_ = started;
    initDone_ = true;
  }
  initCv_.notify_all();

  if (!started) {
    return;
  }

  while (!stopRequested_.load(std::memory_order_acquire)) {
    if (auhal_.pollReconfigure() && mixer_) {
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
    }
    drainControlRing();
    processPendingSyncUploads();
    reapRetiredSlabs();
    drainWavTap();
    drainTraceRing();
    publishLiveStatus(false);

    const uint64_t r = __atomic_load_n(&ringHdr_->readOffset, __ATOMIC_RELAXED);
    const uint64_t w = __atomic_load_n(&ringHdr_->writeOffset, __ATOMIC_ACQUIRE);
    if (r < w) {
      continue;
    }

    __atomic_store_n(&ringHdr_->doorbellState, DXCA_DOORBELL_SLEEPING, __ATOMIC_SEQ_CST);
    const uint64_t recheckW = __atomic_load_n(&ringHdr_->writeOffset, __ATOMIC_SEQ_CST);
    if (r < recheckW) {
      __atomic_store_n(&ringHdr_->doorbellState, DXCA_DOORBELL_AWAKE, __ATOMIC_RELEASE);
      continue;
    }

    std::unique_lock<std::mutex> lock(wakeMu_);
    wakeCv_.wait_for(lock, std::chrono::milliseconds(2), [this]() {
      if (stopRequested_.load(std::memory_order_acquire)) {
        return true;
      }
      const uint64_t curR = __atomic_load_n(&ringHdr_->readOffset, __ATOMIC_RELAXED);
      const uint64_t curW = __atomic_load_n(&ringHdr_->writeOffset, __ATOMIC_ACQUIRE);
      return curR < curW;
    });
    __atomic_store_n(&ringHdr_->doorbellState, DXCA_DOORBELL_AWAKE, __ATOMIC_RELEASE);
  }

  drainControlRing();
  processPendingSyncUploads();
  capture_.stop();
  auhal_.stop();
}

void AudioSession::processPendingSyncUploads() {
  for (;;) {
    std::shared_ptr<PendingSyncUpload> req;
    {
      std::lock_guard<std::mutex> lock(syncUploadMu_);
      if (syncUploads_.empty()) {
        break;
      }
      req = std::move(syncUploads_.front());
      syncUploads_.pop();
    }
    if (!req) {
      continue;
    }
    const bool bound = bindDecodedSlab(req->bufferId, std::move(req->slab));
    {
      std::lock_guard<std::mutex> lock(syncUploadMu_);
      req->ok = bound;
      req->done = true;
    }
    syncUploadCv_.notify_all();
  }
}

void AudioSession::drainControlRing() {
  const uint32_t mask = ringDataCap_ - 1u;
  uint64_t r = __atomic_load_n(&ringHdr_->readOffset, __ATOMIC_RELAXED);
  const uint64_t w = __atomic_load_n(&ringHdr_->writeOffset, __ATOMIC_ACQUIRE);

  while (r < w) {
    const uint64_t avail = w - r;
    const uint32_t ringPos = static_cast<uint32_t>(r & mask);
    const uint32_t contigToEnd = ringDataCap_ - ringPos;

    DxcaControlPacketHeader pkt{};
    uint32_t pktPayload = 0u;
    if (contigToEnd >= sizeof(DxcaControlPacketHeader) &&
        avail >= sizeof(DxcaControlPacketHeader)) {
      std::memcpy(&pkt, &ringData_[ringPos], sizeof(pkt));
      pktPayload = pkt.payloadBytes;
    }

    const auto step = protocol::stepControlRingDrain(ringDataCap_, r, w, pktPayload);
    if (step.action == protocol::ControlRingDrainAction::Idle) {
      break;
    }
    if (step.action == protocol::ControlRingDrainAction::SkipWrapPad) {
      r = step.nextRead;
      __atomic_store_n(&ringHdr_->readOffset, r, __ATOMIC_RELEASE);
      continue;
    }
    if (step.action == protocol::ControlRingDrainAction::DropAndSkip) {
      __atomic_fetch_add(&ringHdr_->droppedPackets, step.dropped, __ATOMIC_RELAXED);
      r = step.nextRead;
      __atomic_store_n(&ringHdr_->readOffset, r, __ATOMIC_RELEASE);
      continue;
    }

    alignas(8) uint8_t payloadBuf[256] = {};
    if (step.payloadBytes > 0u) {
      std::memcpy(payloadBuf, &ringData_[step.ringPos + sizeof(pkt)], step.payloadBytes);
    }

    handleControlPacket(pkt, payloadBuf);

    r = step.nextRead;
    __atomic_store_n(&ringHdr_->readOffset, r, __ATOMIC_RELEASE);
  }
}

bool AudioSession::pushRtCommandWithWait(const dsp::RtCommand& cmd) {
  while (!mixer_->tryPushCommand(cmd)) {
    if (steppable_ || stopRequested_.load(std::memory_order_acquire)) {
      return false;
    }
    std::this_thread::sleep_for(std::chrono::microseconds(100));
  }
  return true;
}

// Compile-time lockstep between shared_planes.h POD payload sizes and Lean DxcaCore.WireValidate.
static_assert(dxca::generated::wire::validateControlPacketPayload(
    DXCA_CMD_SET_LISTENER, sizeof(DxcaCmdListenerPayload), 0u));
static_assert(dxca::generated::wire::validateControlPacketPayload(
    DXCA_CMD_BUFFER_DATA, sizeof(DxcaCmdBufferDataPayload), 0u));
static_assert(dxca::generated::wire::validateControlPacketPayload(
    DXCA_CMD_BUFFER_DELETE, sizeof(DxcaCmdBufferDeletePayload), 0u));
static_assert(dxca::generated::wire::validateControlPacketPayload(
    DXCA_CMD_VOICE_SET_PARAMS, sizeof(DxcaCmdVoiceParamsPayload), 1u));
static_assert(dxca::generated::wire::validateControlPacketPayload(
    DXCA_CMD_VOICE_SET_BUFFER, sizeof(DxcaCmdVoiceBufferPayload), 1u));
static_assert(dxca::generated::wire::validateControlPacketPayload(
    DXCA_CMD_FLUSH_SYNC, sizeof(DxcaCmdFlushSyncPayload), 0u));
static_assert(dxca::generated::wire::validateControlPacketPayload(
    DXCA_CMD_SET_GLOBAL_MODEL, sizeof(DxcaCmdGlobalModelPayload), 0u));
static_assert(dxca::generated::wire::validateControlPacketPayload(
    DXCA_CMD_VOICE_SEEK, sizeof(DxcaCmdVoiceSeekPayload), 1u));
static_assert(dxca::generated::wire::validateControlPacketPayload(
    DXCA_CMD_EFX_EFFECT_SET, sizeof(DxcaCmdEfxEffectPayload), 0u));
static_assert(dxca::generated::wire::validateControlPacketPayload(
    DXCA_CMD_EFX_FILTER_SET, sizeof(DxcaCmdEfxFilterPayload), 0u));
static_assert(dxca::generated::wire::validateControlPacketPayload(
    DXCA_CMD_EFX_SLOT_SET, sizeof(DxcaCmdEfxSlotPayload), 0u));
static_assert(dxca::generated::wire::validateControlPacketPayload(
    DXCA_CMD_VOICE_SET_EFX, sizeof(DxcaCmdVoiceEfxPayload), 1u));
static_assert(dxca::generated::wire::validateControlPacketPayload(
    DXCA_CMD_CAPTURE_CONTROL, sizeof(DxcaCmdCaptureControlPayload), 0u));
static_assert(dxca::generated::wire::validateControlPacketPayload(
    DXCA_CMD_BUFFER_PATCH, sizeof(DxcaCmdBufferPatchPayload), 0u));
static_assert(dxca::generated::wire::validateControlPacketPayload(DXCA_CMD_BATCH_BEGIN, 0u, 0u));
static_assert(dxca::generated::wire::validateControlPacketPayload(DXCA_CMD_BATCH_END, 0u, 0u));

void AudioSession::handleControlPacket(const DxcaControlPacketHeader& pkt,
                                       const uint8_t* payload) {
  if (!protocol::validateControlPacketPayload(pkt.opcode, pkt.payloadBytes, pkt.voiceId)) {
    __atomic_fetch_add(&ringHdr_->droppedPackets, 1u, __ATOMIC_RELAXED);
    return;
  }
  switch (pkt.opcode) {
    case DXCA_CMD_NOP:
      break;

    case DXCA_CMD_BATCH_BEGIN:
    case DXCA_CMD_BATCH_END: {
      dsp::RtCommand cmd{};
      cmd.op = (pkt.opcode == DXCA_CMD_BATCH_BEGIN) ? dsp::RtOp::BatchBegin : dsp::RtOp::BatchEnd;
      cmd.sequenceId = pkt.sequenceId;
      if (!pushRtCommandWithWait(cmd)) {
        __atomic_fetch_add(&ringHdr_->droppedPackets, 1u, __ATOMIC_RELAXED);
      }
      break;
    }

    case DXCA_CMD_SET_LISTENER: {
      if (pkt.payloadBytes != sizeof(DxcaCmdListenerPayload)) {
        __atomic_fetch_add(&ringHdr_->droppedPackets, 1u, __ATOMIC_RELAXED);
        return;
      }
      dsp::RtCommand cmd{};
      cmd.op = dsp::RtOp::SetListener;
      cmd.sequenceId = pkt.sequenceId;
      std::memcpy(&cmd.listener, payload, sizeof(cmd.listener));
      if (!pushRtCommandWithWait(cmd)) {
        __atomic_fetch_add(&ringHdr_->droppedPackets, 1u, __ATOMIC_RELAXED);
      }
      break;
    }

    case DXCA_CMD_SET_GLOBAL_MODEL: {
      if (pkt.payloadBytes != sizeof(DxcaCmdGlobalModelPayload)) {
        __atomic_fetch_add(&ringHdr_->droppedPackets, 1u, __ATOMIC_RELAXED);
        return;
      }
      dsp::RtCommand cmd{};
      cmd.op = dsp::RtOp::SetGlobalModel;
      cmd.sequenceId = pkt.sequenceId;
      std::memcpy(&cmd.globalModel, payload, sizeof(cmd.globalModel));
      if (!pushRtCommandWithWait(cmd)) {
        __atomic_fetch_add(&ringHdr_->droppedPackets, 1u, __ATOMIC_RELAXED);
      }
      break;
    }

    case DXCA_CMD_EFX_EFFECT_SET: {
      if (pkt.payloadBytes != sizeof(DxcaCmdEfxEffectPayload)) {
        __atomic_fetch_add(&ringHdr_->droppedPackets, 1u, __ATOMIC_RELAXED);
        return;
      }
      dsp::RtCommand cmd{};
      cmd.op = dsp::RtOp::SetEfxEffect;
      cmd.sequenceId = pkt.sequenceId;
      std::memcpy(&cmd.efxEffect, payload, sizeof(cmd.efxEffect));
      if (!pushRtCommandWithWait(cmd)) {
        __atomic_fetch_add(&ringHdr_->droppedPackets, 1u, __ATOMIC_RELAXED);
      }
      break;
    }

    case DXCA_CMD_EFX_FILTER_SET: {
      if (pkt.payloadBytes != sizeof(DxcaCmdEfxFilterPayload)) {
        __atomic_fetch_add(&ringHdr_->droppedPackets, 1u, __ATOMIC_RELAXED);
        return;
      }
      dsp::RtCommand cmd{};
      cmd.op = dsp::RtOp::SetEfxFilter;
      cmd.sequenceId = pkt.sequenceId;
      std::memcpy(&cmd.efxFilter, payload, sizeof(cmd.efxFilter));
      if (!pushRtCommandWithWait(cmd)) {
        __atomic_fetch_add(&ringHdr_->droppedPackets, 1u, __ATOMIC_RELAXED);
      }
      break;
    }

    case DXCA_CMD_EFX_SLOT_SET: {
      if (pkt.payloadBytes != sizeof(DxcaCmdEfxSlotPayload)) {
        __atomic_fetch_add(&ringHdr_->droppedPackets, 1u, __ATOMIC_RELAXED);
        return;
      }
      dsp::RtCommand cmd{};
      cmd.op = dsp::RtOp::SetEfxSlot;
      cmd.sequenceId = pkt.sequenceId;
      std::memcpy(&cmd.efxSlot, payload, sizeof(cmd.efxSlot));
      if (!pushRtCommandWithWait(cmd)) {
        __atomic_fetch_add(&ringHdr_->droppedPackets, 1u, __ATOMIC_RELAXED);
      }
      break;
    }

    case DXCA_CMD_CAPTURE_CONTROL: {
      if (pkt.payloadBytes != sizeof(DxcaCmdCaptureControlPayload)) {
        __atomic_fetch_add(&ringHdr_->droppedPackets, 1u, __ATOMIC_RELAXED);
        return;
      }
      DxcaCmdCaptureControlPayload cap{};
      std::memcpy(&cap, payload, sizeof(cap));
      if (cap.action == DXCA_CAPTURE_ACT_CONFIGURE) {
        loopbackRate_ =
            (cap.sampleRate >= 8000u && cap.sampleRate <= 192000u) ? cap.sampleRate : 48000u;
        switch (cap.sampleFormat) {
          case DXCA_FMT_MONO8:
          case DXCA_FMT_MONO16:
          case DXCA_FMT_MONO_F32:
            loopbackFormat_ = cap.sampleFormat;
            loopbackChannels_ = 1u;
            break;
          case DXCA_FMT_STEREO8:
          case DXCA_FMT_STEREO16:
          case DXCA_FMT_STEREO_F32:
            loopbackFormat_ = cap.sampleFormat;
            loopbackChannels_ = 2u;
            break;
          default:
            loopbackFormat_ = (cap.channels == 1u) ? DXCA_FMT_MONO16 : DXCA_FMT_STEREO16;
            loopbackChannels_ = (cap.channels == 1u) ? 1u : 2u;
            break;
        }
        capture_.configure(cap.sampleRate, cap.channels, cap.sampleFormat);
      } else if (cap.action == DXCA_CAPTURE_ACT_START) {
        loopbackActive_ = false;
        if (!wavTapFile_ && mixer_) {
          mixer_->setTapEnabled(false);
        }
        capture_.start();
      } else if (cap.action == DXCA_CAPTURE_ACT_START_LOOPBACK) {
        capture_.stop();
        loopbackActive_ = true;
        if (capHdr_) {
          __atomic_store_n(&capHdr_->sampleRate, loopbackRate_, __ATOMIC_RELEASE);
          __atomic_store_n(&capHdr_->channels, static_cast<uint16_t>(loopbackChannels_),
                           __ATOMIC_RELEASE);
          __atomic_store_n(&capHdr_->sampleFormat, static_cast<uint16_t>(loopbackFormat_),
                           __ATOMIC_RELEASE);
          __atomic_store_n(&capHdr_->writeByteOffset, 0u, __ATOMIC_RELEASE);
          __atomic_store_n(&capHdr_->readByteOffset, 0u, __ATOMIC_RELEASE);
          __atomic_store_n(&capHdr_->overrunCount, 0u, __ATOMIC_RELEASE);
          __atomic_store_n(&capHdr_->magic, DXCA_CAPTURE_RING_MAGIC, __ATOMIC_RELEASE);
        }
        if (mixer_) {
          mixer_->setTapEnabled(true);
        }
      } else if (cap.action == DXCA_CAPTURE_ACT_STOP) {
        capture_.stop();
        loopbackActive_ = false;
        if (!wavTapFile_ && mixer_) {
          mixer_->setTapEnabled(false);
        }
      }
      break;
    }

    case DXCA_CMD_BUFFER_DATA: {
      if (pkt.payloadBytes != sizeof(DxcaCmdBufferDataPayload)) {
        __atomic_fetch_add(&ringHdr_->droppedPackets, 1u, __ATOMIC_RELAXED);
        return;
      }
      DxcaCmdBufferDataPayload data{};
      std::memcpy(&data, payload, sizeof(data));
      if (data.bufferId == 0u || data.bufferId >= dsp::kMaxBuffers || !pcmPool_ ||
          !protocol::validatePcmPoolSlice(pcmPoolBytes_, data.poolOffset, data.byteLength, true) ||
          data.sampleRate == 0u) {
        __atomic_fetch_add(&ringHdr_->droppedPackets, 1u, __ATOMIC_RELAXED);
        return;
      }
      if (data.byteLength == 0u) {
        if (!retireBufferSlot(data.bufferId)) {
          __atomic_fetch_add(&ringHdr_->droppedPackets, 1u, __ATOMIC_RELAXED);
        }
        return;
      }
      auto slab = decodePcmToFloat(pcmPool_ + data.poolOffset, data.byteLength, data.format,
                                   data.sampleRate);
      if (!slab) {
        __atomic_fetch_add(&ringHdr_->droppedPackets, 1u, __ATOMIC_RELAXED);
        return;
      }
      if (!bindDecodedSlab(data.bufferId, std::move(slab))) {
        __atomic_fetch_add(&ringHdr_->droppedPackets, 1u, __ATOMIC_RELAXED);
      }
      break;
    }

    case DXCA_CMD_BUFFER_PATCH: {
      if (pkt.payloadBytes != sizeof(DxcaCmdBufferPatchPayload)) {
        __atomic_fetch_add(&ringHdr_->droppedPackets, 1u, __ATOMIC_RELAXED);
        return;
      }
      DxcaCmdBufferPatchPayload patch{};
      std::memcpy(&patch, payload, sizeof(patch));
      if (patch.bufferId == 0u || patch.bufferId >= dsp::kMaxBuffers || !pcmPool_ ||
          patch.sampleRate == 0u ||
          !protocol::validatePcmPoolSlice(pcmPoolBytes_, patch.poolOffset, patch.byteLength,
                                          false)) {
        __atomic_fetch_add(&ringHdr_->droppedPackets, 1u, __ATOMIC_RELAXED);
        return;
      }
      const auto& existing = activeSlabs_[patch.bufferId];
      if (!existing ||
          (existing->format != 0u && existing->format != patch.format) ||
          !protocol::validatePcmBufferPatch(pcmPoolBytes_, patch.poolOffset, patch.byteLength,
                                             existing->byteSize, patch.dstByteOffset)) {
        __atomic_fetch_add(&ringHdr_->droppedPackets, 1u, __ATOMIC_RELAXED);
        return;
      }
      uint32_t patchCh = 0u;
      uint32_t patchFrames = 0u;
      uint32_t patchBpf = 0u;
      if (!dsp::computeDecodedLayout(patch.format, patch.byteLength, &patchCh, &patchFrames,
                                     &patchBpf) ||
          patchCh != existing->channels || patchBpf != existing->bytesPerFrame ||
          (patch.dstByteOffset % patchBpf) != 0u) {
        __atomic_fetch_add(&ringHdr_->droppedPackets, 1u, __ATOMIC_RELAXED);
        return;
      }

      auto slab = std::make_unique<BufferSlab>();
      slab->format = existing->format;
      slab->channels = existing->channels;
      slab->frameCount = existing->frameCount;
      slab->sampleRate = existing->sampleRate;
      slab->byteSize = existing->byteSize;
      slab->bytesPerFrame = existing->bytesPerFrame;
      slab->samples = existing->samples;
      const size_t dstSampleIdx =
          static_cast<size_t>(patch.dstByteOffset / patchBpf) * slab->channels;
      if (patchFrames == 0u ||
          dstSampleIdx + static_cast<size_t>(patchFrames) * patchCh > slab->samples.size() ||
          !dsp::decodePcmToFloat(pcmPool_ + patch.poolOffset, patch.byteLength, patch.format,
                                 slab->samples.data() + dstSampleIdx, patchFrames * patchCh)) {
        __atomic_fetch_add(&ringHdr_->droppedPackets, 1u, __ATOMIC_RELAXED);
        return;
      }
      if (!bindDecodedSlab(patch.bufferId, std::move(slab))) {
        __atomic_fetch_add(&ringHdr_->droppedPackets, 1u, __ATOMIC_RELAXED);
      }
      break;
    }

    case DXCA_CMD_BUFFER_DELETE: {
      if (pkt.payloadBytes != sizeof(DxcaCmdBufferDeletePayload)) {
        __atomic_fetch_add(&ringHdr_->droppedPackets, 1u, __ATOMIC_RELAXED);
        return;
      }
      DxcaCmdBufferDeletePayload del{};
      std::memcpy(&del, payload, sizeof(del));
      if (del.bufferId > 0u && del.bufferId < dsp::kMaxBuffers) {
        if (!retireBufferSlot(del.bufferId)) {
          __atomic_fetch_add(&ringHdr_->droppedPackets, 1u, __ATOMIC_RELAXED);
        }
      }
      break;
    }

    case DXCA_CMD_VOICE_CREATE:
    case DXCA_CMD_VOICE_DELETE:
    case DXCA_CMD_VOICE_PLAY:
    case DXCA_CMD_VOICE_STOP:
    case DXCA_CMD_VOICE_PAUSE:
    case DXCA_CMD_VOICE_REWIND: {
      if (pkt.voiceId == 0u || pkt.voiceId >= dsp::kMaxVoices) {
        __atomic_fetch_add(&ringHdr_->droppedPackets, 1u, __ATOMIC_RELAXED);
        return;
      }
      dsp::RtCommand cmd{};
      cmd.voiceId = pkt.voiceId;
      cmd.sequenceId = pkt.sequenceId;
      if (pkt.opcode == DXCA_CMD_VOICE_CREATE) {
        cmd.op = dsp::RtOp::VoiceCreate;
      } else if (pkt.opcode == DXCA_CMD_VOICE_DELETE) {
        cmd.op = dsp::RtOp::VoiceDelete;
      } else if (pkt.opcode == DXCA_CMD_VOICE_PLAY) {
        cmd.op = dsp::RtOp::VoicePlay;
      } else if (pkt.opcode == DXCA_CMD_VOICE_STOP) {
        cmd.op = dsp::RtOp::VoiceStop;
      } else if (pkt.opcode == DXCA_CMD_VOICE_PAUSE) {
        cmd.op = dsp::RtOp::VoicePause;
      } else {
        cmd.op = dsp::RtOp::VoiceRewind;
      }
      if (!pushRtCommandWithWait(cmd)) {
        __atomic_fetch_add(&ringHdr_->droppedPackets, 1u, __ATOMIC_RELAXED);
      }
      break;
    }

    case DXCA_CMD_VOICE_SET_PARAMS: {
      if (pkt.payloadBytes != sizeof(DxcaCmdVoiceParamsPayload) ||
          pkt.voiceId == 0u || pkt.voiceId >= dsp::kMaxVoices) {
        __atomic_fetch_add(&ringHdr_->droppedPackets, 1u, __ATOMIC_RELAXED);
        return;
      }
      dsp::RtCommand cmd{};
      cmd.op = dsp::RtOp::VoiceSetParams;
      cmd.voiceId = pkt.voiceId;
      cmd.sequenceId = pkt.sequenceId;
      std::memcpy(&cmd.voiceParams, payload, sizeof(cmd.voiceParams));
      if (!pushRtCommandWithWait(cmd)) {
        __atomic_fetch_add(&ringHdr_->droppedPackets, 1u, __ATOMIC_RELAXED);
      }
      break;
    }

    case DXCA_CMD_VOICE_SET_EFX: {
      if (pkt.payloadBytes != sizeof(DxcaCmdVoiceEfxPayload) ||
          pkt.voiceId == 0u || pkt.voiceId >= dsp::kMaxVoices) {
        __atomic_fetch_add(&ringHdr_->droppedPackets, 1u, __ATOMIC_RELAXED);
        return;
      }
      dsp::RtCommand cmd{};
      cmd.op = dsp::RtOp::VoiceSetEfx;
      cmd.voiceId = pkt.voiceId;
      cmd.sequenceId = pkt.sequenceId;
      std::memcpy(&cmd.voiceEfx, payload, sizeof(cmd.voiceEfx));
      if (!pushRtCommandWithWait(cmd)) {
        __atomic_fetch_add(&ringHdr_->droppedPackets, 1u, __ATOMIC_RELAXED);
      }
      break;
    }

    case DXCA_CMD_VOICE_SEEK: {
      if (pkt.payloadBytes != sizeof(DxcaCmdVoiceSeekPayload) ||
          pkt.voiceId == 0u || pkt.voiceId >= dsp::kMaxVoices) {
        __atomic_fetch_add(&ringHdr_->droppedPackets, 1u, __ATOMIC_RELAXED);
        return;
      }
      DxcaCmdVoiceSeekPayload seek{};
      std::memcpy(&seek, payload, sizeof(seek));
      dsp::RtCommand cmd{};
      cmd.op = dsp::RtOp::VoiceSeek;
      cmd.voiceId = pkt.voiceId;
      cmd.sequenceId = pkt.sequenceId;
      cmd.argU64 = seek.frameOffset;
      if (!pushRtCommandWithWait(cmd)) {
        __atomic_fetch_add(&ringHdr_->droppedPackets, 1u, __ATOMIC_RELAXED);
      }
      break;
    }

    case DXCA_CMD_VOICE_SET_BUFFER:
    case DXCA_CMD_VOICE_QUEUE_BUFFER: {
      if (pkt.payloadBytes != sizeof(DxcaCmdVoiceBufferPayload) ||
          pkt.voiceId == 0u || pkt.voiceId >= dsp::kMaxVoices) {
        __atomic_fetch_add(&ringHdr_->droppedPackets, 1u, __ATOMIC_RELAXED);
        return;
      }
      DxcaCmdVoiceBufferPayload bufCmd{};
      std::memcpy(&bufCmd, payload, sizeof(bufCmd));
      if (bufCmd.bufferId >= dsp::kMaxBuffers) {
        __atomic_fetch_add(&ringHdr_->droppedPackets, 1u, __ATOMIC_RELAXED);
        return;
      }
      dsp::RtCommand cmd{};
      cmd.op = pkt.opcode == DXCA_CMD_VOICE_SET_BUFFER ? dsp::RtOp::VoiceSetStaticBuffer
                                                       : dsp::RtOp::VoiceQueueBuffer;
      cmd.voiceId = pkt.voiceId;
      cmd.sequenceId = pkt.sequenceId;
      cmd.argU32 = bufCmd.bufferId;
      cmd.argSeq = bufCmd.queueSeq;
      if (!pushRtCommandWithWait(cmd)) {
        __atomic_fetch_add(&ringHdr_->droppedPackets, 1u, __ATOMIC_RELAXED);
      }
      break;
    }

    case DXCA_CMD_FLUSH_SYNC: {
      if (pkt.payloadBytes != sizeof(DxcaCmdFlushSyncPayload)) {
        __atomic_fetch_add(&ringHdr_->droppedPackets, 1u, __ATOMIC_RELAXED);
        return;
      }
      DxcaCmdFlushSyncPayload flush{};
      std::memcpy(&flush, payload, sizeof(flush));
      __atomic_store_n(&ringHdr_->completedSyncSeq, flush.syncSeq, __ATOMIC_RELEASE);
      break;
    }

    default:
      __atomic_fetch_add(&ringHdr_->droppedPackets, 1u, __ATOMIC_RELAXED);
      break;
  }
}

bool AudioSession::bindDecodedSlab(uint32_t bufferId, std::unique_ptr<BufferSlab> slab) {
  std::unique_ptr<BufferSlab> previous = std::move(activeSlabs_[bufferId]);
  dsp::RtCommand cmd{};
  cmd.op = dsp::RtOp::BindBuffer;
  cmd.argU32 = bufferId;
  cmd.bufferView = dsp::RtBufferView{
      slab->samples.data(),
      slab->frameCount,
      slab->channels,
      slab->sampleRate,
      slab->byteSize,
      slab->bytesPerFrame,
      1u,
  };
  activeSlabs_[bufferId] = std::move(slab);
  if (!pushRtCommandWithWait(cmd)) {
    // Do not retire `previous` if MixerRt never received the BindBuffer replacement.
    activeSlabs_[bufferId] = std::move(previous);
    return false;
  }

  if (previous) {
    previous->retireEpoch = mixer_->completedRenderEpoch() + 2u;
    retiredSlabs_.push_back(std::move(previous));
  }
  return true;
}

bool AudioSession::retireBufferSlot(uint32_t bufferId) {
  std::unique_ptr<BufferSlab> previous = std::move(activeSlabs_[bufferId]);
  dsp::RtCommand cmd{};
  cmd.op = dsp::RtOp::UnbindBuffer;
  cmd.argU32 = bufferId;
  if (!pushRtCommandWithWait(cmd)) {
    // Keep `previous` alive while MixerRt may still hold a pointer to it.
    activeSlabs_[bufferId] = std::move(previous);
    return false;
  }
  if (previous) {
    previous->retireEpoch = mixer_->completedRenderEpoch() + 2u;
    retiredSlabs_.push_back(std::move(previous));
  }
  return true;
}

bool AudioSession::reloadHrirTableFromPath(const char* path) {
  if (!mixer_) {
    return false;
  }
  const uint32_t sr =
      auhal_.sampleRate() > 0u ? auhal_.sampleRate() : desc_.config.sampleRate;
  auto loaded = loadHrirTableFromFile(path, sr > 0u ? sr : 48000u);
  if (!loaded) {
    return false;
  }
  std::lock_guard<std::mutex> lock(hrirMu_);
  auto previous = std::move(activeHrirTable_);
  activeHrirTable_ = std::move(loaded);
  // Publish the new table pointer before sampling completedRenderEpoch so any
  // in-flight IOProc holding `previous` finishes before the +2u waterline.
  mixer_->setCustomHrirTable(activeHrirTable_.get());
  if (previous) {
    RetiredHrirTable retired{};
    retired.table = std::move(previous);
    retired.retireEpoch = mixer_->completedRenderEpoch() + 2u;
    retiredHrirTables_.push_back(std::move(retired));
  }
  return true;
}

void AudioSession::updateDefaultKemarForSampleRate(uint32_t sampleRate) {
  if (!mixer_ || sampleRate == 0u) {
    return;
  }
  std::lock_guard<std::mutex> lock(hrirMu_);
  if (activeDefaultKemarSr_ == sampleRate && activeDefaultKemar_ != nullptr) {
    return;
  }
  auto table = std::make_unique<dsp::HrirTable>();
  dsp::buildDefaultKemarTable(sampleRate, *table);
  auto previous = std::move(activeDefaultKemar_);
  activeDefaultKemar_ = std::move(table);
  activeDefaultKemarSr_ = sampleRate;
  mixer_->setDefaultKemarTable(activeDefaultKemar_.get());
  if (previous) {
    RetiredHrirTable retired{};
    retired.table = std::move(previous);
    retired.retireEpoch = mixer_->completedRenderEpoch() + 2u;
    retiredHrirTables_.push_back(std::move(retired));
  }
}

void AudioSession::reapRetiredSlabs() noexcept {
  const uint64_t doneEpoch = mixer_->completedRenderEpoch();
  uint32_t reclaimedNow = 0u;
  size_t writeIdx = 0u;
  for (size_t i = 0u; i < retiredSlabs_.size(); ++i) {
    if (doneEpoch >= retiredSlabs_[i]->retireEpoch) {
      retiredSlabs_[i].reset();
      reclaimedSlabs_.fetch_add(1u, std::memory_order_release);
      ++reclaimedNow;
    } else {
      if (writeIdx != i) {
        retiredSlabs_[writeIdx] = std::move(retiredSlabs_[i]);
      }
      ++writeIdx;
    }
  }
  retiredSlabs_.resize(writeIdx);

  {
    std::lock_guard<std::mutex> lock(hrirMu_);
    size_t hrirWriteIdx = 0u;
    for (size_t i = 0u; i < retiredHrirTables_.size(); ++i) {
      if (doneEpoch >= retiredHrirTables_[i].retireEpoch) {
        retiredHrirTables_[i].table.reset();
        reclaimedHrirCount_.fetch_add(1u, std::memory_order_release);
        ++reclaimedNow;
      } else {
        if (hrirWriteIdx != i) {
          retiredHrirTables_[hrirWriteIdx] = std::move(retiredHrirTables_[i]);
        }
        ++hrirWriteIdx;
      }
    }
    retiredHrirTables_.resize(hrirWriteIdx);
  }

  if (reclaimedNow > 0u && traceFile_ != nullptr) {
    writeTraceEventJson(2u, static_cast<uint16_t>(dxca::tracing::TraceCategory::EpochReclaim),
                        static_cast<uint8_t>(dxca::tracing::TracePhase::Instant),
                        clock_gettime_nsec_np(CLOCK_UPTIME_RAW), 2u, reclaimedNow,
                        static_cast<uint32_t>(retiredSlabs_.size()));
  }
}

std::unique_ptr<AudioSession::BufferSlab> AudioSession::decodePcmToFloat(const void* srcBytes,
                                                                         uint32_t byteLength,
                                                                         uint32_t format,
                                                                         uint32_t sampleRate) {
  if (!srcBytes || byteLength == 0u || sampleRate == 0u) {
    return nullptr;
  }
  uint32_t outCh = 0u;
  uint32_t outFrames = 0u;
  uint32_t outBpf = 0u;
  if (!dsp::computeDecodedLayout(format, byteLength, &outCh, &outFrames, &outBpf) ||
      outCh == 0u || outFrames == 0u) {
    return nullptr;
  }

  auto slab = std::make_unique<BufferSlab>();
  slab->format = format;
  slab->channels = outCh;
  slab->frameCount = outFrames;
  slab->sampleRate = sampleRate;
  slab->byteSize = byteLength;
  slab->bytesPerFrame = outBpf;
  slab->samples.resize(static_cast<size_t>(outFrames) * outCh);

  if (!dsp::decodePcmToFloat(srcBytes, byteLength, format, slab->samples.data(),
                             static_cast<uint32_t>(slab->samples.size()))) {
    return nullptr;
  }
  return slab;
}

void AudioSession::openWavTap(const char* path) {
  wavTapFile_ = std::fopen(path, "wb");
  if (!wavTapFile_) {
    return;
  }
  uint8_t header[44] = {};
  std::memcpy(header + 0, "RIFF", 4u);
  std::memcpy(header + 8, "WAVE", 4u);
  std::memcpy(header + 12, "fmt ", 4u);
  writeU32Le(header + 16, 16u);
  writeU16Le(header + 20, 1u);   // PCM16
  writeU16Le(header + 22, 2u);   // Stereo
  const uint32_t rate = desc_.config.sampleRate >= 44100u ? desc_.config.sampleRate : 48000u;
  writeU32Le(header + 24, rate);
  writeU32Le(header + 28, rate * 4u);
  writeU16Le(header + 32, 4u);
  writeU16Le(header + 34, 16u);
  std::memcpy(header + 36, "data", 4u);
  std::fwrite(header, 1u, sizeof(header), wavTapFile_);
  std::fflush(wavTapFile_);
  wavTapDataBytes_ = 0u;
  tapFloatScratch_.resize(2048u * 2u);
  tapInt16Scratch_.resize(2048u * 2u);
  mixer_->setTapEnabled(true);
}

void AudioSession::drainWavTap() {
  if ((!wavTapFile_ && !loopbackActive_) || !mixer_ || !mixer_->tapEnabled()) {
    return;
  }
  if (tapFloatScratch_.size() < 2048u * 2u) {
    tapFloatScratch_.resize(2048u * 2u);
  }
  if (tapInt16Scratch_.size() < 2048u * 2u) {
    tapInt16Scratch_.resize(2048u * 2u);
  }
  if (loopbackBytesScratch_.size() < 2048u * 8u) {
    loopbackBytesScratch_.resize(2048u * 8u);
  }
  for (;;) {
    const uint32_t frames = mixer_->drainTapStereo(tapFloatScratch_.data(), 2048u);
    if (frames == 0u) {
      break;
    }
    if (wavTapFile_) {
      const uint32_t sampleCount = frames * 2u;
      for (uint32_t i = 0u; i < sampleCount; ++i) {
        const float clamped = std::clamp(tapFloatScratch_[i], -1.0f, 1.0f);
        const long scaled = std::lround(clamped * 32767.0f);
        tapInt16Scratch_[i] = static_cast<int16_t>(std::clamp<long>(scaled, -32768L, 32767L));
      }
      std::fwrite(tapInt16Scratch_.data(), sizeof(int16_t), sampleCount, wavTapFile_);
      wavTapDataBytes_ += sampleCount * sizeof(int16_t);
    }
    if (loopbackActive_ && capHdr_ && capData_ && capDataBytes_ > 0u) {
      uint32_t outBytes = 0u;
      auto toS16 = [](float v) noexcept -> int16_t {
        const float c = std::clamp(v, -1.0f, 1.0f);
        const long s = std::lround(c * 32767.0f);
        return static_cast<int16_t>(std::clamp<long>(s, -32768L, 32767L));
      };
      auto toU8 = [](float v) noexcept -> uint8_t {
        const float c = std::clamp(v, -1.0f, 1.0f);
        const long s = std::lround((c + 1.0f) * 127.5f);
        return static_cast<uint8_t>(std::clamp<long>(s, 0L, 255L));
      };
      switch (loopbackFormat_) {
        case DXCA_FMT_MONO8: {
          outBytes = frames;
          for (uint32_t f = 0u; f < frames; ++f) {
            const float m = 0.5f * (tapFloatScratch_[f * 2u] + tapFloatScratch_[f * 2u + 1u]);
            loopbackBytesScratch_[f] = toU8(m);
          }
          break;
        }
        case DXCA_FMT_MONO16: {
          outBytes = frames * 2u;
          auto* dst = reinterpret_cast<int16_t*>(loopbackBytesScratch_.data());
          for (uint32_t f = 0u; f < frames; ++f) {
            const float m = 0.5f * (tapFloatScratch_[f * 2u] + tapFloatScratch_[f * 2u + 1u]);
            dst[f] = toS16(m);
          }
          break;
        }
        case DXCA_FMT_MONO_F32: {
          outBytes = frames * 4u;
          auto* dst = reinterpret_cast<float*>(loopbackBytesScratch_.data());
          for (uint32_t f = 0u; f < frames; ++f) {
            dst[f] = 0.5f * (tapFloatScratch_[f * 2u] + tapFloatScratch_[f * 2u + 1u]);
          }
          break;
        }
        case DXCA_FMT_STEREO8: {
          outBytes = frames * 2u;
          for (uint32_t i = 0u; i < frames * 2u; ++i) {
            loopbackBytesScratch_[i] = toU8(tapFloatScratch_[i]);
          }
          break;
        }
        case DXCA_FMT_STEREO_F32: {
          outBytes = frames * 8u;
          std::memcpy(loopbackBytesScratch_.data(), tapFloatScratch_.data(), outBytes);
          break;
        }
        case DXCA_FMT_STEREO16:
        default: {
          outBytes = frames * 4u;
          auto* dst = reinterpret_cast<int16_t*>(loopbackBytesScratch_.data());
          for (uint32_t i = 0u; i < frames * 2u; ++i) {
            dst[i] = toS16(tapFloatScratch_[i]);
          }
          break;
        }
      }
      if (outBytes > 0u) {
        const uint64_t writeCursor =
            __atomic_load_n(&capHdr_->writeByteOffset, __ATOMIC_RELAXED);
        const uint64_t readCursor =
            __atomic_load_n(&capHdr_->readByteOffset, __ATOMIC_ACQUIRE);
        const auto plan =
            protocol::planCaptureRingPush(writeCursor, readCursor, capDataBytes_, outBytes);
        if (plan.valid) {
          if (plan.overrunDelta > 0u) {
            __atomic_fetch_add(&capHdr_->overrunCount, plan.overrunDelta, __ATOMIC_RELAXED);
          }
          const uint8_t* src = loopbackBytesScratch_.data() + plan.srcSkip;
          std::memcpy(capData_ + plan.pos, src, plan.firstLen);
          if (plan.secondLen > 0u) {
            std::memcpy(capData_, src + plan.firstLen, plan.secondLen);
          }
          __atomic_store_n(&capHdr_->writeByteOffset, plan.nextWriteOff, __ATOMIC_RELEASE);
        }
      }
    }
  }
}

void AudioSession::closeWavTap() noexcept {
  if (!wavTapFile_) {
    return;
  }
  const uint32_t rate = auhal_.sampleRate() >= 44100u ? auhal_.sampleRate() : 48000u;
  const uint32_t dataBytes = static_cast<uint32_t>(
      std::min<uint64_t>(wavTapDataBytes_, 0xffffffffull - 36ull));
  uint8_t patch[8] = {};
  std::fseek(wavTapFile_, 4, SEEK_SET);
  writeU32Le(patch, 36u + dataBytes);
  std::fwrite(patch, 1u, 4u, wavTapFile_);
  std::fseek(wavTapFile_, 24, SEEK_SET);
  writeU32Le(patch, rate);
  writeU32Le(patch + 4, rate * 4u);
  std::fwrite(patch, 1u, 8u, wavTapFile_);
  std::fseek(wavTapFile_, 40, SEEK_SET);
  writeU32Le(patch, dataBytes);
  std::fwrite(patch, 1u, 4u, wavTapFile_);
  std::fclose(wavTapFile_);
  wavTapFile_ = nullptr;
}

bool AudioSession::openTraceFile(const char* path) {
  if (!path || path[0] == '\0' || traceFile_ != nullptr) {
    return traceFile_ != nullptr;
  }
  traceFile_ = std::fopen(path, "wb");
  if (!traceFile_) {
    return false;
  }
  const uint64_t uptimeNs = clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
  const uint64_t monotonicNs = clock_gettime_nsec_np(CLOCK_MONOTONIC_RAW);
  std::fprintf(traceFile_,
               "{\"traceEvents\":[{\"name\":\"dxca_clock_snapshot\",\"cat\":\"clock\",\"ph\":\"i\","
               "\"ts\":%.3f,\"pid\":1,\"tid\":0,\"args\":{\"host_uptime_ns\":%llu,"
               "\"host_continuous_ns\":%llu}}",
               static_cast<double>(uptimeNs) / 1000.0,
               static_cast<unsigned long long>(uptimeNs),
               static_cast<unsigned long long>(monotonicNs));
  traceFirstEvent_ = false;
  traceEnabled_.store(true, std::memory_order_release);
  return true;
}

void AudioSession::writeTraceEventJson(uint32_t eventId,
                                         uint16_t category,
                                         uint8_t phase,
                                         uint64_t tsNs,
                                         uint32_t tid,
                                         uint64_t arg0,
                                         uint32_t arg1) noexcept {
  if (!traceFile_) {
    return;
  }
  const double tsUs = static_cast<double>(tsNs) / 1000.0;
  std::fprintf(traceFile_,
               "%s{\"name\":\"ev_%u\",\"cat\":\"%s\",\"ph\":\"%c\",\"ts\":%.3f,\"pid\":1,\"tid\":%u,"
               "\"args\":{\"arg0\":%llu,\"arg1\":%u}}",
               traceFirstEvent_ ? "" : ",", eventId, traceCategoryName(category),
               static_cast<char>(phase), tsUs, tid, static_cast<unsigned long long>(arg0), arg1);
  traceFirstEvent_ = false;
}

void AudioSession::drainTraceRing() noexcept {
  if (!traceFile_) {
    return;
  }
  dxca::tracing::DxcaTraceEvent ev{};
  while (rtTraceRing_.tryPop(ev)) {
    writeTraceEventJson(ev.eventId, ev.category, ev.phase, ev.timestampNs, ev.threadId, ev.arg0,
                        ev.arg1);
  }
}

void AudioSession::closeTraceFile() noexcept {
  traceEnabled_.store(false, std::memory_order_release);
  if (!traceFile_) {
    return;
  }
  drainTraceRing();
  writeTraceEventJson(99u, static_cast<uint16_t>(dxca::tracing::TraceCategory::ControlRing),
                      static_cast<uint8_t>(dxca::tracing::TracePhase::Instant),
                      clock_gettime_nsec_np(CLOCK_UPTIME_RAW), 2u, rtTraceRing_.droppedCount(),
                      static_cast<uint32_t>(reclaimedSlabs_.load(std::memory_order_relaxed)));
  std::fputs("]}\n", traceFile_);
  std::fclose(traceFile_);
  traceFile_ = nullptr;
}

void AudioSession::openLiveStatusFile() noexcept {
  const char* enableEnv = std::getenv("DXCA_STATUS_ENABLE");
  if (enableEnv && enableEnv[0] == '0' && enableEnv[1] == '\0') {
    return;
  }
  const char* dirEnv = std::getenv("DXCA_STATUS_DIR");
  const std::string dir = (dirEnv && dirEnv[0] != '\0') ? std::string(dirEnv) : std::string("/tmp");

  static std::atomic<uint32_t> sInstanceSeq{0u};
  const uint32_t instId = sInstanceSeq.fetch_add(1u, std::memory_order_relaxed);
  const long pid = static_cast<long>(getpid());
  char pathBuf[512]{};
  std::snprintf(pathBuf, sizeof(pathBuf), "%s/dxca-status-%ld-%u.bin", dir.c_str(), pid, instId);

  const int fd = ::open(pathBuf, O_RDWR | O_CREAT | O_TRUNC, 0644);
  if (fd < 0) {
    return;
  }
  if (::ftruncate(fd, static_cast<off_t>(sizeof(DxcaLiveStatusSnapshot))) != 0) {
    ::close(fd);
    ::unlink(pathBuf);
    return;
  }
  void* mapped = ::mmap(nullptr, sizeof(DxcaLiveStatusSnapshot), PROT_READ | PROT_WRITE, MAP_SHARED,
                        fd, 0);
  if (mapped == MAP_FAILED) {
    ::close(fd);
    ::unlink(pathBuf);
    return;
  }
  std::memset(mapped, 0, sizeof(DxcaLiveStatusSnapshot));
  liveStatusFd_ = fd;
  liveStatusMap_ = static_cast<DxcaLiveStatusSnapshot*>(mapped);
  liveStatusPath_ = pathBuf;
  lastStatusPublish_ = std::chrono::steady_clock::time_point{};
  publishLiveStatus(true);
}

void AudioSession::publishLiveStatus(bool force) noexcept {
  if (!liveStatusMap_) {
    return;
  }
  const auto now = std::chrono::steady_clock::now();
  if (!force && lastStatusPublish_.time_since_epoch().count() != 0 &&
      (now - lastStatusPublish_) < std::chrono::milliseconds(100)) {
    return;
  }
  lastStatusPublish_ = now;

  DxcaLiveStatusSnapshot snap{};
  snap.magic = DXCA_LIVE_STATUS_MAGIC;
  snap.version = DXCA_LIVE_STATUS_VERSION;
  snap.pid = static_cast<uint32_t>(getpid());
  const uint32_t sr = auhal_.sampleRate();
  snap.sampleRate = sr != 0u ? sr : desc_.config.sampleRate;
  snap.periodFrames = steppable_ ? desc_.config.periodFrames : auhal_.effectivePeriodFrames();
  snap.activeVoices = mixer_ ? mixer_->activeVoiceCount() : 0u;
  snap.maxVoices = desc_.config.maxVoices != 0u ? desc_.config.maxVoices : dsp::kMaxVoices;

  const uint32_t atten =
      ringHdr_ ? std::min<uint32_t>(__atomic_load_n(&ringHdr_->focusAttenMilli, __ATOMIC_RELAXED),
                                    1000u)
               : 0u;
  uint32_t flags = 0u;
  if (mixer_ && mixer_->hrtfMode() != 0u) flags |= DXCA_STATUS_FLAG_HRTF_ACTIVE;
  if (auhal_.isHeadphoneOutput()) flags |= DXCA_STATUS_FLAG_HEADPHONE;
  if (auhal_.isBluetoothOutput()) flags |= DXCA_STATUS_FLAG_BLUETOOTH;
  if (headTracker_.active()) flags |= DXCA_STATUS_FLAG_HEAD_TRACKING;
  if (atten > 0u) flags |= DXCA_STATUS_FLAG_FOCUS_MUTED;
  if (auhal_.usingFallbackClock()) flags |= DXCA_STATUS_FLAG_FALLBACK_CLK;
  if (capture_.active() || loopbackActive_) flags |= DXCA_STATUS_FLAG_CAPTURE_ACTIVE;
  if (desc_.config.btPopGuardEnabled != 0u) flags |= DXCA_STATUS_FLAG_BT_POP_GUARD;

  snap.flags = flags;
  snap.headTrackingMode = desc_.config.headTrackingMode;
  snap.focusAttenMilli = atten;
  snap.hrtfConfigMode = desc_.config.hrtfMode;
  snap.completedRenderEpoch = completedRenderEpoch();
  snap.rtUnderruns = mixer_ ? mixer_->underrunCount() : 0u;
  snap.renderBlockNsMax = renderBlockNsMax_.load(std::memory_order_relaxed);
  snap.reconfigureCount = auhal_.reconfigureCount();
  snap.droppedPackets = droppedPacketCount();
  snap.updatedAtMs = static_cast<uint64_t>(
      std::chrono::duration_cast<std::chrono::milliseconds>(
          std::chrono::system_clock::now().time_since_epoch())
          .count());

#if defined(__APPLE__)
  const char* pname = getprogname();
#else
  const char* pname = "dxca";
#endif
  std::snprintf(snap.processName, sizeof(snap.processName), "%s", pname ? pname : "dxca");

  dxcaLiveStatusWrite(liveStatusMap_, snap);
}

void AudioSession::closeLiveStatusFile() noexcept {
  if (liveStatusMap_) {
    ::munmap(liveStatusMap_, sizeof(DxcaLiveStatusSnapshot));
    liveStatusMap_ = nullptr;
  }
  if (liveStatusFd_ >= 0) {
    ::close(liveStatusFd_);
    liveStatusFd_ = -1;
  }
  if (!liveStatusPath_.empty()) {
    ::unlink(liveStatusPath_.c_str());
    liveStatusPath_.clear();
  }
}

}  // namespace dxca::runtime
