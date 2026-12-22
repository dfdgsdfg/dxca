// Layer 1: AudioSession control ring dispatch, slab bind/retire/reap, and HRIR reload.
#include "runtime/audio_session.hpp"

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
#include <utility>

namespace dxca::runtime {

void AudioSession::processPendingSyncUploads() {
  for (;;) {
    std::shared_ptr<PendingSyncUpload> req;
    {
      protocol::ScopedHierarchicalLock lock(syncUploadMu_, protocol::LockLevel::Voice);
      if (syncUploads_.empty()) {
        syncUploadsPending_.store(false, std::memory_order_release);
        break;
      }
      req = std::move(syncUploads_.front());
      syncUploads_.pop();
      if (syncUploads_.empty()) {
        syncUploadsPending_.store(false, std::memory_order_release);
      }
    }
    if (!req) {
      continue;
    }
    const bool bound = bindDecodedSlab(req->bufferId, std::move(req->slab));
    {
      protocol::ScopedHierarchicalLock lock(syncUploadMu_, protocol::LockLevel::Voice);
      req->result = bound;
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
    bool dispatch = false;
    switch (step.action) {
      case protocol::ControlRingDrainAction::Idle:
        break;
      case protocol::ControlRingDrainAction::SkipWrapPad:
        r = step.nextRead;
        __atomic_store_n(&ringHdr_->readOffset, r, __ATOMIC_RELEASE);
        continue;
      case protocol::ControlRingDrainAction::DropAndSkip:
        __atomic_fetch_add(&ringHdr_->droppedPackets, step.dropped, __ATOMIC_RELAXED);
        r = step.nextRead;
        __atomic_store_n(&ringHdr_->readOffset, r, __ATOMIC_RELEASE);
        continue;
      case protocol::ControlRingDrainAction::DispatchPacket:
        dispatch = true;
        break;
    }
    if (!dispatch) {
      break;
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

bool AudioSession::pushRtCommandWithWait(const dsp::RtCommand& cmd, uint64_t* outCmdSeq) {
  auto lastProgress = std::chrono::steady_clock::now();
  uint64_t lastEpoch = mixer_ ? mixer_->completedRenderEpoch() : 0u;
  while (!mixer_->tryPushCommand(cmd, outCmdSeq)) {
    if (steppable_ || stopRequested_.load(std::memory_order_acquire)) {
      return false;
    }
    const uint64_t curEpoch = mixer_->completedRenderEpoch();
    const auto now = std::chrono::steady_clock::now();
    if (curEpoch != lastEpoch) {
      lastEpoch = curEpoch;
      lastProgress = now;
    } else if (now - lastProgress >= std::chrono::milliseconds(500)) {
      // Silent IOProc stall watchdog: trigger reconfigure so a dead AUHAL unit recovers
      // instead of blocking PE flushes or sync uploads indefinitely.
      auhal_.notifyPropertyChanged();
      lastProgress = now;
    }
    // Service pending hardware hot-switch / stall reconfigure so a dead AUHAL unit
    // cannot deadlock the control thread while cmdRing_ is full. Record followup so the
    // main control loop still rebuilds KEMAR/HRTF/head-tracker/declick once ring drains.
    if (auhal_.hasPendingReconfigure() && auhal_.pollReconfigure()) {
      reconfigFollowupPending_ = true;
    }
    std::this_thread::sleep_for(std::chrono::microseconds(100));
  }
  return true;
}

// Compile-time lockstep between shared_planes.h POD payload sizes and Lean DxcaCore.WireValidate.
static_assert(dxca::generated::wire::validateControlPacketPayload(DXCA_CMD_SET_LISTENER,
                                                                  sizeof(DxcaCmdListenerPayload),
                                                                  0u));
static_assert(dxca::generated::wire::validateControlPacketPayload(DXCA_CMD_BUFFER_DATA,
                                                                  sizeof(DxcaCmdBufferDataPayload),
                                                                  0u));
static_assert(dxca::generated::wire::validateControlPacketPayload(
    DXCA_CMD_BUFFER_DELETE, sizeof(DxcaCmdBufferDeletePayload), 0u));
static_assert(dxca::generated::wire::validateControlPacketPayload(DXCA_CMD_VOICE_SET_PARAMS,
                                                                  sizeof(DxcaCmdVoiceParamsPayload),
                                                                  1u));
static_assert(dxca::generated::wire::validateControlPacketPayload(DXCA_CMD_VOICE_SET_BUFFER,
                                                                  sizeof(DxcaCmdVoiceBufferPayload),
                                                                  1u));
static_assert(dxca::generated::wire::validateControlPacketPayload(DXCA_CMD_FLUSH_SYNC,
                                                                  sizeof(DxcaCmdFlushSyncPayload),
                                                                  0u));
static_assert(dxca::generated::wire::validateControlPacketPayload(DXCA_CMD_SET_GLOBAL_MODEL,
                                                                  sizeof(DxcaCmdGlobalModelPayload),
                                                                  0u));
static_assert(dxca::generated::wire::validateControlPacketPayload(DXCA_CMD_VOICE_SEEK,
                                                                  sizeof(DxcaCmdVoiceSeekPayload),
                                                                  1u));
static_assert(dxca::generated::wire::validateControlPacketPayload(DXCA_CMD_EFX_EFFECT_SET,
                                                                  sizeof(DxcaCmdEfxEffectPayload),
                                                                  0u));
static_assert(dxca::generated::wire::validateControlPacketPayload(DXCA_CMD_EFX_FILTER_SET,
                                                                  sizeof(DxcaCmdEfxFilterPayload),
                                                                  0u));
static_assert(dxca::generated::wire::validateControlPacketPayload(DXCA_CMD_EFX_SLOT_SET,
                                                                  sizeof(DxcaCmdEfxSlotPayload),
                                                                  0u));
static_assert(dxca::generated::wire::validateControlPacketPayload(DXCA_CMD_VOICE_SET_EFX,
                                                                  sizeof(DxcaCmdVoiceEfxPayload),
                                                                  1u));
static_assert(dxca::generated::wire::validateControlPacketPayload(
    DXCA_CMD_CAPTURE_CONTROL, sizeof(DxcaCmdCaptureControlPayload), 0u));
static_assert(dxca::generated::wire::validateControlPacketPayload(DXCA_CMD_BUFFER_PATCH,
                                                                  sizeof(DxcaCmdBufferPatchPayload),
                                                                  0u));
static_assert(dxca::generated::wire::validateControlPacketPayload(DXCA_CMD_BATCH_BEGIN, 0u, 0u));
static_assert(dxca::generated::wire::validateControlPacketPayload(DXCA_CMD_BATCH_END, 0u, 0u));

void AudioSession::handleControlPacket(const DxcaControlPacketHeader& pkt, const uint8_t* payload) {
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
        loopbackResampPhase_ = 0.0;
        loopbackPrevL_ = 0.0f;
        loopbackPrevR_ = 0.0f;
        if (capHdr_) {
          __atomic_store_n(&capHdr_->sampleRate, loopbackRate_, __ATOMIC_RELEASE);
          __atomic_store_n(&capHdr_->channels, static_cast<uint16_t>(loopbackChannels_),
                           __ATOMIC_RELEASE);
          __atomic_store_n(&capHdr_->sampleFormat, static_cast<uint16_t>(loopbackFormat_),
                           __ATOMIC_RELEASE);
          const uint64_t curR = __atomic_load_n(&capHdr_->readByteOffset, __ATOMIC_ACQUIRE);
          __atomic_store_n(&capHdr_->writeByteOffset, curR, __ATOMIC_RELEASE);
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
      if (!existing || (existing->format != 0u && existing->format != patch.format) ||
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
      if (pkt.payloadBytes != sizeof(DxcaCmdVoiceParamsPayload) || pkt.voiceId == 0u ||
          pkt.voiceId >= dsp::kMaxVoices) {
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
      if (pkt.payloadBytes != sizeof(DxcaCmdVoiceEfxPayload) || pkt.voiceId == 0u ||
          pkt.voiceId >= dsp::kMaxVoices) {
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
      if (pkt.payloadBytes != sizeof(DxcaCmdVoiceSeekPayload) || pkt.voiceId == 0u ||
          pkt.voiceId >= dsp::kMaxVoices) {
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
      if (pkt.payloadBytes != sizeof(DxcaCmdVoiceBufferPayload) || pkt.voiceId == 0u ||
          pkt.voiceId >= dsp::kMaxVoices) {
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
      cmd.loopStartFrame = bufCmd.loopStartFrame;
      cmd.loopLengthFrames = bufCmd.loopLengthFrames;
      cmd.entryFlags = bufCmd.entryFlags;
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
      const uint64_t cur = __atomic_load_n(&ringHdr_->completedSyncSeq, __ATOMIC_RELAXED);
      if (flush.syncSeq > cur) {
        __atomic_store_n(&ringHdr_->completedSyncSeq, flush.syncSeq, __ATOMIC_RELEASE);
      }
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
  uint64_t pushedCmdSeq = 0u;
  if (!pushRtCommandWithWait(cmd, &pushedCmdSeq)) {
    // Do not retire `previous` if MixerRt never received the BindBuffer replacement.
    activeSlabs_[bufferId] = std::move(previous);
    return false;
  }

  if (previous) {
    std::atomic_thread_fence(std::memory_order_seq_cst);
    previous->retireCmdSeq = pushedCmdSeq;
    previous->retireEpoch =
        dxca::generated::wire::computeRetireWaterline(mixer_->completedRenderEpoch());
    retiredSlabs_.push_back(std::move(previous));
  }
  return true;
}

bool AudioSession::retireBufferSlot(uint32_t bufferId) {
  std::unique_ptr<BufferSlab> previous = std::move(activeSlabs_[bufferId]);
  dsp::RtCommand cmd{};
  cmd.op = dsp::RtOp::UnbindBuffer;
  cmd.argU32 = bufferId;
  uint64_t pushedCmdSeq = 0u;
  if (!pushRtCommandWithWait(cmd, &pushedCmdSeq)) {
    // Keep `previous` alive while MixerRt may still hold a pointer to it.
    activeSlabs_[bufferId] = std::move(previous);
    return false;
  }
  if (previous) {
    std::atomic_thread_fence(std::memory_order_seq_cst);
    previous->retireCmdSeq = pushedCmdSeq;
    previous->retireEpoch =
        dxca::generated::wire::computeRetireWaterline(mixer_->completedRenderEpoch());
    retiredSlabs_.push_back(std::move(previous));
  }
  return true;
}

bool AudioSession::reloadHrirTableFromPath(const char* path) {
  if (!mixer_) {
    return false;
  }
  const uint32_t sr = auhal_.sampleRate() > 0u ? auhal_.sampleRate() : desc_.config.sampleRate;
  auto loaded = tryLoadHrirTableFromFile(path, sr > 0u ? sr : 48000u);
  if (!loaded.has_value()) {
    return false;
  }
  protocol::ScopedHierarchicalLock lock(hrirMu_, protocol::LockLevel::Xapo);
  auto previous = std::move(activeHrirTable_);
  activeHrirTable_ = std::move(*loaded);
  // Publish the new table pointer + seq_cst fence before sampling completedRenderEpoch so
  // ARM64 Store-Load reordering cannot sample an earlier epoch before the store is visible.
  mixer_->setCustomHrirTable(activeHrirTable_.get());
  std::atomic_thread_fence(std::memory_order_seq_cst);
  if (previous) {
    RetiredHrirTable retired{};
    retired.table = std::move(previous);
    retired.retireEpoch =
        dxca::generated::wire::computeRetireWaterline(mixer_->completedRenderEpoch());
    retiredHrirTables_.push_back(std::move(retired));
  }
  return true;
}

void AudioSession::updateDefaultKemarForSampleRate(uint32_t sampleRate) {
  if (!mixer_ || sampleRate == 0u) {
    return;
  }
  protocol::ScopedHierarchicalLock lock(hrirMu_, protocol::LockLevel::Xapo);
  if (activeDefaultKemarSr_ == sampleRate && activeDefaultKemar_ != nullptr) {
    return;
  }
  auto table = std::make_unique<dsp::HrirTable>();
  dsp::buildDefaultKemarTable(sampleRate, *table);
  auto previous = std::move(activeDefaultKemar_);
  activeDefaultKemar_ = std::move(table);
  activeDefaultKemarSr_ = sampleRate;
  mixer_->setDefaultKemarTable(activeDefaultKemar_.get());
  std::atomic_thread_fence(std::memory_order_seq_cst);
  if (previous) {
    RetiredHrirTable retired{};
    retired.table = std::move(previous);
    retired.retireEpoch =
        dxca::generated::wire::computeRetireWaterline(mixer_->completedRenderEpoch());
    retiredHrirTables_.push_back(std::move(retired));
  }
}

void AudioSession::reapRetiredSlabs() noexcept {
  // Direct bidirectional TLA+ epoch-reclamation guard (`AudioEpochLifetime.tla` <-> runtime).
  bool safeStrictGuard = true;
#define DXCA_EPOCH_SLAB_TRANSITION(FROM_STATE, EVENT, NEXT_STATE)
#define DXCA_EPOCH_RECLAIM_GUARD(SAFE_STRICT, UNSAFE_LEAD) safeStrictGuard = (SAFE_STRICT);
#include "generated/epoch_lifetime_transition_table.generated.inc"
#undef DXCA_EPOCH_RECLAIM_GUARD
#undef DXCA_EPOCH_SLAB_TRANSITION
  const uint64_t doneEpoch = mixer_->completedRenderEpoch();
  const uint64_t doneCmdSeq = mixer_->completedCmdSeq();
  uint32_t reclaimedNow = 0u;
  size_t writeIdx = 0u;
  for (size_t i = 0u; i < retiredSlabs_.size(); ++i) {
    if (safeStrictGuard && doneCmdSeq >= retiredSlabs_[i]->retireCmdSeq &&
        dxca::generated::wire::canReclaimAtEpoch(doneEpoch, retiredSlabs_[i]->retireEpoch)) {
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
    protocol::ScopedHierarchicalLock lock(hrirMu_, protocol::LockLevel::Xapo);
    size_t hrirWriteIdx = 0u;
    for (size_t i = 0u; i < retiredHrirTables_.size(); ++i) {
      if (safeStrictGuard &&
          dxca::generated::wire::canReclaimAtEpoch(doneEpoch, retiredHrirTables_[i].retireEpoch)) {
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
    writeTraceEventJson(2u, std::to_underlying(dxca::tracing::TraceCategory::EpochReclaim),
                        std::to_underlying(dxca::tracing::TracePhase::Instant),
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
  if (!dsp::computeDecodedLayout(format, byteLength, &outCh, &outFrames, &outBpf) || outCh == 0u ||
      outFrames == 0u) {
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

}  // namespace dxca::runtime
