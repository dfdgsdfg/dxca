#include "dxca/runtime/audio_session.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>

namespace dxca::runtime {

namespace {

bool isPowerOfTwo(uint32_t value) noexcept {
  return value != 0u && (value & (value - 1u)) == 0u;
}

uint16_t readU16Le(const uint8_t* p) noexcept {
  return static_cast<uint16_t>(p[0]) | (static_cast<uint16_t>(p[1]) << 8u);
}

int16_t readI16Le(const uint8_t* p) noexcept {
  return static_cast<int16_t>(readU16Le(p));
}

float readF32Le(const uint8_t* p) noexcept {
  float value = 0.0f;
  std::memcpy(&value, p, sizeof(float));
  return value;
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
                                                   bool forceFallbackClock) {
  auto session = std::unique_ptr<AudioSession>(new AudioSession());
  if (!session->init(desc, controlRingPtr, pcmPoolPtr, cursorTablePtr, forceFallbackClock)) {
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
                        bool forceFallbackClock) {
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

  if (desc.tapWavPathUtf8[0] != '\0') {
    openWavTap(desc.tapWavPathUtf8);
  }

  forceFallbackClock_ = forceFallbackClock;
  initDone_ = false;
  initOk_ = false;

  __atomic_store_n(&ringHdr_->doorbellState, DXCA_DOORBELL_AWAKE, __ATOMIC_RELEASE);
  stopRequested_.store(false, std::memory_order_release);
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
      closeWavTap();
      return false;
    }
  }
  return true;
}

void AudioSession::shutdown() noexcept {
  stopRequested_.store(true, std::memory_order_release);
  wakeCv_.notify_all();
  if (controlThread_.joinable()) {
    controlThread_.join();
  }
  drainWavTap();
  closeWavTap();
}

void AudioSession::rtRenderTrampoline(void* userData,
                                      float* outStereo,
                                      uint32_t frameCount,
                                      uint32_t sampleRate) noexcept {
  auto* self = static_cast<AudioSession*>(userData);
  self->mixer_->renderBlock(outStereo, frameCount, sampleRate, self->cursorTable_,
                            self->cursorSlotCount_);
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

  PendingSyncUpload req{};
  req.bufferId = bufferId;
  req.slab = std::move(slab);
  {
    std::lock_guard<std::mutex> lock(syncUploadMu_);
    syncUploads_.push(&req);
  }
  wakeCv_.notify_all();

  std::unique_lock<std::mutex> lock(syncUploadMu_);
  syncUploadCv_.wait(lock, [&req, this]() {
    return req.done || stopRequested_.load(std::memory_order_acquire);
  });
  return req.ok;
}

void AudioSession::getMetrics(DxcaMetricsCounters* outCounters) const noexcept {
  if (!outCounters || !mixer_) {
    return;
  }
  outCounters->rt_underruns = mixer_->underrunCount();
  outCounters->epoch_reclaimed_slabs = reclaimedSlabs_.load(std::memory_order_acquire);
}

void AudioSession::controlThreadLoop() {
  const bool started = auhal_.start(desc_.config.sampleRate, desc_.config.periodFrames,
                                    forceFallbackClock_, &AudioSession::rtRenderTrampoline, this);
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
    drainControlRing();
    processPendingSyncUploads();
    reapRetiredSlabs();
    drainWavTap();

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
  auhal_.stop();
}

void AudioSession::processPendingSyncUploads() {
  for (;;) {
    PendingSyncUpload* req = nullptr;
    {
      std::lock_guard<std::mutex> lock(syncUploadMu_);
      if (syncUploads_.empty()) {
        break;
      }
      req = syncUploads_.front();
      syncUploads_.pop();
    }
    bindDecodedSlab(req->bufferId, std::move(req->slab));
    {
      std::lock_guard<std::mutex> lock(syncUploadMu_);
      req->ok = true;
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

    if (contigToEnd < sizeof(DxcaControlPacketHeader)) {
      if (avail < contigToEnd) {
        __atomic_fetch_add(&ringHdr_->droppedPackets, 1u, __ATOMIC_RELAXED);
        r = w;
        __atomic_store_n(&ringHdr_->readOffset, r, __ATOMIC_RELEASE);
        break;
      }
      r += contigToEnd;
      __atomic_store_n(&ringHdr_->readOffset, r, __ATOMIC_RELEASE);
      continue;
    }

    if (avail < sizeof(DxcaControlPacketHeader)) {
      __atomic_fetch_add(&ringHdr_->droppedPackets, 1u, __ATOMIC_RELAXED);
      r = w;
      __atomic_store_n(&ringHdr_->readOffset, r, __ATOMIC_RELEASE);
      break;
    }

    DxcaControlPacketHeader pkt{};
    std::memcpy(&pkt, &ringData_[ringPos], sizeof(pkt));

    constexpr uint32_t kMaxPayloadBytes = 256u;
    const uint64_t totalBytes = sizeof(pkt) + static_cast<uint64_t>(pkt.payloadBytes);
    if (pkt.payloadBytes > kMaxPayloadBytes || (pkt.payloadBytes % 8u) != 0u ||
        totalBytes > avail || totalBytes > contigToEnd) {
      __atomic_fetch_add(&ringHdr_->droppedPackets, 1u, __ATOMIC_RELAXED);
      r = (pkt.payloadBytes == 0u && totalBytes <= contigToEnd && totalBytes <= avail)
              ? (r + sizeof(pkt))
              : (r + contigToEnd);
      if (r > w) {
        r = w;
      }
      __atomic_store_n(&ringHdr_->readOffset, r, __ATOMIC_RELEASE);
      continue;
    }

    alignas(8) uint8_t payloadBuf[256] = {};
    if (pkt.payloadBytes > 0u) {
      std::memcpy(payloadBuf, &ringData_[ringPos + sizeof(pkt)], pkt.payloadBytes);
    }

    handleControlPacket(pkt, payloadBuf);

    r += totalBytes;
    __atomic_store_n(&ringHdr_->readOffset, r, __ATOMIC_RELEASE);
  }
}

bool AudioSession::pushRtCommandWithWait(const dsp::RtCommand& cmd) {
  while (!mixer_->tryPushCommand(cmd)) {
    if (stopRequested_.load(std::memory_order_acquire)) {
      return false;
    }
    std::this_thread::sleep_for(std::chrono::microseconds(100));
  }
  return true;
}

void AudioSession::handleControlPacket(const DxcaControlPacketHeader& pkt, const uint8_t* payload) {
  switch (pkt.opcode) {
    case DXCA_CMD_NOP:
      break;

    case DXCA_CMD_SET_LISTENER: {
      if (pkt.payloadBytes != sizeof(DxcaCmdListenerPayload)) {
        __atomic_fetch_add(&ringHdr_->droppedPackets, 1u, __ATOMIC_RELAXED);
        return;
      }
      dsp::RtCommand cmd{};
      cmd.op = dsp::RtOp::SetListener;
      cmd.sequenceId = pkt.sequenceId;
      std::memcpy(&cmd.listener, payload, sizeof(cmd.listener));
      pushRtCommandWithWait(cmd);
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
          static_cast<uint64_t>(data.poolOffset) + static_cast<uint64_t>(data.byteLength) >
              pcmPoolBytes_ ||
          data.sampleRate == 0u) {
        __atomic_fetch_add(&ringHdr_->droppedPackets, 1u, __ATOMIC_RELAXED);
        return;
      }
      if (data.byteLength == 0u) {
        retireBufferSlot(data.bufferId);
        return;
      }
      auto slab = decodePcmToFloat(pcmPool_ + data.poolOffset, data.byteLength, data.format,
                                   data.sampleRate);
      if (!slab) {
        __atomic_fetch_add(&ringHdr_->droppedPackets, 1u, __ATOMIC_RELAXED);
        return;
      }
      bindDecodedSlab(data.bufferId, std::move(slab));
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
        retireBufferSlot(del.bufferId);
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
      pushRtCommandWithWait(cmd);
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
      pushRtCommandWithWait(cmd);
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
      pushRtCommandWithWait(cmd);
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

void AudioSession::bindDecodedSlab(uint32_t bufferId, std::unique_ptr<BufferSlab> slab) {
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
      slab->channels * 2u,
      1u,
  };
  if (slab->byteSize > 0u && slab->frameCount > 0u) {
    cmd.bufferView.bytesPerFrame = slab->byteSize / slab->frameCount;
  }
  activeSlabs_[bufferId] = std::move(slab);
  pushRtCommandWithWait(cmd);

  if (previous) {
    previous->retireEpoch = mixer_->completedRenderEpoch() + 2u;
    retiredSlabs_.push_back(std::move(previous));
  }
}

void AudioSession::retireBufferSlot(uint32_t bufferId) {
  std::unique_ptr<BufferSlab> previous = std::move(activeSlabs_[bufferId]);
  dsp::RtCommand cmd{};
  cmd.op = dsp::RtOp::UnbindBuffer;
  cmd.argU32 = bufferId;
  pushRtCommandWithWait(cmd);
  if (previous) {
    previous->retireEpoch = mixer_->completedRenderEpoch() + 2u;
    retiredSlabs_.push_back(std::move(previous));
  }
}

void AudioSession::reapRetiredSlabs() noexcept {
  const uint64_t doneEpoch = mixer_->completedRenderEpoch();
  size_t writeIdx = 0u;
  for (size_t i = 0u; i < retiredSlabs_.size(); ++i) {
    if (doneEpoch >= retiredSlabs_[i]->retireEpoch) {
      retiredSlabs_[i].reset();
      reclaimedSlabs_.fetch_add(1u, std::memory_order_release);
    } else {
      if (writeIdx != i) {
        retiredSlabs_[writeIdx] = std::move(retiredSlabs_[i]);
      }
      ++writeIdx;
    }
  }
  retiredSlabs_.resize(writeIdx);
}

std::unique_ptr<AudioSession::BufferSlab> AudioSession::decodePcmToFloat(const void* srcBytes,
                                                                         uint32_t byteLength,
                                                                         uint32_t format,
                                                                         uint32_t sampleRate) {
  if (!srcBytes || byteLength == 0u || sampleRate == 0u) {
    return nullptr;
  }
  const auto* src = static_cast<const uint8_t*>(srcBytes);
  auto slab = std::make_unique<BufferSlab>();
  slab->sampleRate = sampleRate;
  slab->byteSize = byteLength;

  switch (format) {
    case DXCA_FMT_MONO8: {
      slab->channels = 1u;
      slab->frameCount = byteLength;
      slab->samples.resize(slab->frameCount);
      for (uint32_t i = 0u; i < slab->frameCount; ++i) {
        slab->samples[i] = (static_cast<float>(src[i]) - 128.0f) * (1.0f / 128.0f);
      }
      return slab;
    }
    case DXCA_FMT_STEREO8: {
      slab->channels = 2u;
      slab->frameCount = byteLength / 2u;
      slab->samples.resize(slab->frameCount * 2u);
      for (uint32_t i = 0u; i < slab->frameCount * 2u; ++i) {
        slab->samples[i] = (static_cast<float>(src[i]) - 128.0f) * (1.0f / 128.0f);
      }
      return slab;
    }
    case DXCA_FMT_MONO16: {
      slab->channels = 1u;
      slab->frameCount = byteLength / 2u;
      slab->samples.resize(slab->frameCount);
      for (uint32_t i = 0u; i < slab->frameCount; ++i) {
        slab->samples[i] = static_cast<float>(readI16Le(src + i * 2u)) * (1.0f / 32768.0f);
      }
      return slab;
    }
    case DXCA_FMT_STEREO16: {
      slab->channels = 2u;
      slab->frameCount = byteLength / 4u;
      slab->samples.resize(slab->frameCount * 2u);
      for (uint32_t i = 0u; i < slab->frameCount * 2u; ++i) {
        slab->samples[i] = static_cast<float>(readI16Le(src + i * 2u)) * (1.0f / 32768.0f);
      }
      return slab;
    }
    case DXCA_FMT_MONO_F32: {
      slab->channels = 1u;
      slab->frameCount = byteLength / 4u;
      slab->samples.resize(slab->frameCount);
      for (uint32_t i = 0u; i < slab->frameCount; ++i) {
        slab->samples[i] = readF32Le(src + i * 4u);
      }
      return slab;
    }
    case DXCA_FMT_STEREO_F32: {
      slab->channels = 2u;
      slab->frameCount = byteLength / 8u;
      slab->samples.resize(slab->frameCount * 2u);
      for (uint32_t i = 0u; i < slab->frameCount * 2u; ++i) {
        slab->samples[i] = readF32Le(src + i * 4u);
      }
      return slab;
    }
    default:
      return nullptr;
  }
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
  wavTapDataBytes_ = 0u;
  tapFloatScratch_.resize(2048u * 2u);
  tapInt16Scratch_.resize(2048u * 2u);
  mixer_->setTapEnabled(true);
}

void AudioSession::drainWavTap() {
  if (!wavTapFile_ || !mixer_ || !mixer_->tapEnabled()) {
    return;
  }
  for (;;) {
    const uint32_t frames = mixer_->drainTapStereo(tapFloatScratch_.data(), 2048u);
    if (frames == 0u) {
      break;
    }
    const uint32_t sampleCount = frames * 2u;
    for (uint32_t i = 0u; i < sampleCount; ++i) {
      const float clamped = std::clamp(tapFloatScratch_[i], -1.0f, 1.0f);
      const long scaled = std::lround(clamped * 32767.0f);
      tapInt16Scratch_[i] = static_cast<int16_t>(std::clamp<long>(scaled, -32768L, 32767L));
    }
    std::fwrite(tapInt16Scratch_.data(), sizeof(int16_t), sampleCount, wavTapFile_);
    wavTapDataBytes_ += sampleCount * sizeof(int16_t);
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

}  // namespace dxca::runtime
