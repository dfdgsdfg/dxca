#include "dxca/dsp/mixer_rt.hpp"

#include <cmath>

namespace dxca::dsp {

namespace {

float clampFloat(float v, float lo, float hi) noexcept {
  if (v < lo) {
    return lo;
  }
  if (v > hi) {
    return hi;
  }
  return v;
}

float softClip(float x) noexcept {
  if (x <= 1.0f && x >= -1.0f) {
    return x;
  }
  return clampFloat(x, -1.0f, 1.0f);
}

void computeListenerRight(const float* at, const float* up, float* outRight) noexcept {
  // right = normalize(cross(at, up))
  const float cx = at[1] * up[2] - at[2] * up[1];
  const float cy = at[2] * up[0] - at[0] * up[2];
  const float cz = at[0] * up[1] - at[1] * up[0];
  const float lenSq = cx * cx + cy * cy + cz * cz;
  if (lenSq > 1.0e-12f) {
    const float invLen = 1.0f / std::sqrt(lenSq);
    outRight[0] = cx * invLen;
    outRight[1] = cy * invLen;
    outRight[2] = cz * invLen;
    return;
  }
  outRight[0] = 1.0f;
  outRight[1] = 0.0f;
  outRight[2] = 0.0f;
}

void atomicPublishCursor(DxcaSharedCursorSlot* slot,
                         uint64_t epoch,
                         uint64_t playBytes,
                         uint32_t processed,
                         uint32_t voiceState,
                         uint32_t lifecycleSeq,
                         uint32_t underruns) noexcept {
  __atomic_store_n(&slot->playByteOffset, playBytes, __ATOMIC_RELAXED);
  __atomic_store_n(&slot->buffersProcessed, processed, __ATOMIC_RELAXED);
  __atomic_store_n(&slot->voiceState, voiceState, __ATOMIC_RELAXED);
  __atomic_store_n(&slot->notifyEpoch, lifecycleSeq, __ATOMIC_RELAXED);
  __atomic_store_n(&slot->underrunCount, underruns, __ATOMIC_RELAXED);
  __atomic_store_n(&slot->completedRenderEpoch, epoch, __ATOMIC_RELEASE);
}

}  // namespace

void MixerRt::reset() noexcept {
  listener_ = ListenerState{};
  for (auto& buf : buffers_) {
    buf = RtBufferView{};
  }
  for (auto& voice : voices_) {
    voice = VoiceSlot{};
  }
  cmdWriteIdx_.store(0u, std::memory_order_relaxed);
  cmdReadIdx_.store(0u, std::memory_order_relaxed);
  completedRenderEpoch_.store(0u, std::memory_order_relaxed);
  underrunCount_.store(0u, std::memory_order_relaxed);
  tapWriteFrame_.store(0u, std::memory_order_relaxed);
  tapReadFrame_.store(0u, std::memory_order_relaxed);
}

bool MixerRt::tryPushCommand(const RtCommand& cmd) noexcept {
  const uint32_t w = cmdWriteIdx_.load(std::memory_order_relaxed);
  const uint32_t r = cmdReadIdx_.load(std::memory_order_acquire);
  const uint32_t next = (w + 1u) & (kRtCmdCapacity - 1u);
  if (next == r) {
    return false;
  }
  cmdRing_[w] = cmd;
  cmdWriteIdx_.store(next, std::memory_order_release);
  return true;
}

uint64_t MixerRt::completedRenderEpoch() const noexcept {
  return completedRenderEpoch_.load(std::memory_order_acquire);
}

uint64_t MixerRt::underrunCount() const noexcept {
  return underrunCount_.load(std::memory_order_relaxed);
}

void MixerRt::recordUnderrun() noexcept {
  underrunCount_.fetch_add(1u, std::memory_order_relaxed);
}

void MixerRt::setTapEnabled(bool enabled) noexcept {
  tapEnabled_.store(enabled, std::memory_order_release);
}

bool MixerRt::tapEnabled() const noexcept {
  return tapEnabled_.load(std::memory_order_acquire);
}

uint32_t MixerRt::drainTapStereo(float* outStereo, uint32_t maxFrames) noexcept {
  if (!outStereo || maxFrames == 0u) {
    return 0u;
  }
  const uint32_t w = tapWriteFrame_.load(std::memory_order_acquire);
  const uint32_t r = tapReadFrame_.load(std::memory_order_relaxed);
  const uint32_t avail = w - r;
  const uint32_t toCopy = avail < maxFrames ? avail : maxFrames;
  const uint32_t mask = kTapRingCapacityFrames - 1u;
  for (uint32_t i = 0u; i < toCopy; ++i) {
    const uint32_t idx = ((r + i) & mask) * 2u;
    outStereo[i * 2u] = tapSamples_[idx];
    outStereo[i * 2u + 1u] = tapSamples_[idx + 1u];
  }
  tapReadFrame_.store(r + toCopy, std::memory_order_release);
  return toCopy;
}

void MixerRt::writeTapStereo(const float* stereo, uint32_t frameCount) noexcept {
  if (!tapEnabled_.load(std::memory_order_relaxed) || !stereo || frameCount == 0u) {
    return;
  }
  const uint32_t w = tapWriteFrame_.load(std::memory_order_relaxed);
  const uint32_t r = tapReadFrame_.load(std::memory_order_acquire);
  const uint32_t used = w - r;
  const uint32_t freeFrames = used < kTapRingCapacityFrames ? (kTapRingCapacityFrames - used) : 0u;
  const uint32_t toWrite = frameCount < freeFrames ? frameCount : freeFrames;
  const uint32_t mask = kTapRingCapacityFrames - 1u;
  for (uint32_t i = 0u; i < toWrite; ++i) {
    const uint32_t idx = ((w + i) & mask) * 2u;
    tapSamples_[idx] = stereo[i * 2u];
    tapSamples_[idx + 1u] = stereo[i * 2u + 1u];
  }
  tapWriteFrame_.store(w + toWrite, std::memory_order_release);
}

void MixerRt::applyCommand(const RtCommand& cmd) noexcept {
  if (cmd.op == RtOp::SetListener) {
    for (uint32_t i = 0u; i < 3u; ++i) {
      listener_.pos[i] = cmd.listener.pos[i];
      listener_.vel[i] = cmd.listener.vel[i];
      listener_.at[i] = cmd.listener.at[i];
      listener_.up[i] = cmd.listener.up[i];
    }
    listener_.gain = cmd.listener.gain >= 0.0f ? cmd.listener.gain : 0.0f;
    return;
  }

  if (cmd.op == RtOp::BindBuffer) {
    if (cmd.argU32 < kMaxBuffers) {
      buffers_[cmd.argU32] = cmd.bufferView;
    }
    return;
  }

  if (cmd.op == RtOp::UnbindBuffer) {
    if (cmd.argU32 < kMaxBuffers) {
      buffers_[cmd.argU32] = RtBufferView{};
    }
    return;
  }

  if (cmd.voiceId >= kMaxVoices) {
    return;
  }

  VoiceSlot& voice = voices_[cmd.voiceId];
  switch (cmd.op) {
    case RtOp::VoiceCreate: {
      voice = VoiceSlot{};
      voice.allocated = true;
      voice.state = DXCA_VOICE_INITIAL;
      voice.lastLifecycleSeq = cmd.sequenceId;
      break;
    }
    case RtOp::VoiceDelete: {
      voice = VoiceSlot{};
      break;
    }
    case RtOp::VoiceSetParams: {
      const auto& p = cmd.voiceParams;
      if ((p.paramMask & DXCA_VPARAM_GAIN) != 0u) {
        voice.gain = p.gain >= 0.0f ? p.gain : 0.0f;
      }
      if ((p.paramMask & DXCA_VPARAM_PITCH) != 0u && p.pitch > 0.0f) {
        voice.pitch = p.pitch;
      }
      if ((p.paramMask & DXCA_VPARAM_MIN_GAIN) != 0u) {
        voice.minGain = p.minGain;
      }
      if ((p.paramMask & DXCA_VPARAM_MAX_GAIN) != 0u) {
        voice.maxGain = p.maxGain;
      }
      if ((p.paramMask & DXCA_VPARAM_REF_DIST) != 0u && p.refDist >= 0.0f) {
        voice.refDist = p.refDist;
      }
      if ((p.paramMask & DXCA_VPARAM_MAX_DIST) != 0u && p.maxDist >= 0.0f) {
        voice.maxDist = p.maxDist;
      }
      if ((p.paramMask & DXCA_VPARAM_ROLLOFF) != 0u && p.rolloff >= 0.0f) {
        voice.rolloff = p.rolloff;
      }
      if ((p.paramMask & DXCA_VPARAM_POSITION) != 0u) {
        for (uint32_t i = 0u; i < 3u; ++i) {
          voice.pos[i] = p.pos[i];
        }
      }
      if ((p.paramMask & DXCA_VPARAM_VELOCITY) != 0u) {
        for (uint32_t i = 0u; i < 3u; ++i) {
          voice.vel[i] = p.vel[i];
        }
      }
      if ((p.paramMask & DXCA_VPARAM_LOOPING) != 0u) {
        voice.looping = p.looping;
      }
      if ((p.paramMask & DXCA_VPARAM_SOURCE_REL) != 0u) {
        voice.sourceRelative = p.sourceRelative;
      }
      break;
    }
    case RtOp::VoiceSetStaticBuffer: {
      voice.queueMode = false;
      voice.staticBufferId = cmd.argU32;
      voice.queueHead = 0u;
      voice.queueCount = 0u;
      voice.frameCursor = 0.0;
      voice.lastLifecycleSeq = cmd.sequenceId;
      break;
    }
    case RtOp::VoiceQueueBuffer: {
      voice.queueMode = true;
      voice.staticBufferId = 0u;
      if (voice.queueCount < kMaxVoiceQueue) {
        const uint32_t tail = (voice.queueHead + voice.queueCount) % kMaxVoiceQueue;
        voice.queue[tail] = QueueEntry{cmd.argU32, cmd.argSeq};
        ++voice.queueCount;
      }
      break;
    }
    case RtOp::VoicePlay: {
      voice.allocated = true;
      voice.lastLifecycleSeq = cmd.sequenceId;
      if (voice.state == DXCA_VOICE_STOPPED) {
        voice.frameCursor = 0.0;
      }
      if (voice.queueMode) {
        if (voice.queueCount > 0u) {
          voice.state = DXCA_VOICE_PLAYING;
        } else {
          voice.state = DXCA_VOICE_STOPPED;
        }
      } else if (voice.staticBufferId > 0u && voice.staticBufferId < kMaxBuffers &&
                 buffers_[voice.staticBufferId].valid != 0u &&
                 buffers_[voice.staticBufferId].frameCount > 0u) {
        voice.state = DXCA_VOICE_PLAYING;
      } else {
        voice.state = DXCA_VOICE_STOPPED;
      }
      break;
    }
    case RtOp::VoiceStop: {
      voice.lastLifecycleSeq = cmd.sequenceId;
      voice.frameCursor = 0.0;
      voice.state = DXCA_VOICE_STOPPED;
      if (voice.queueMode && voice.queueCount > 0u) {
        const uint32_t lastIdx = (voice.queueHead + voice.queueCount - 1u) % kMaxVoiceQueue;
        if (voice.queue[lastIdx].queueSeq > voice.buffersProcessed) {
          voice.buffersProcessed = voice.queue[lastIdx].queueSeq;
        }
        voice.queueHead = 0u;
        voice.queueCount = 0u;
      }
      break;
    }
    case RtOp::VoicePause: {
      voice.lastLifecycleSeq = cmd.sequenceId;
      if (voice.state == DXCA_VOICE_PLAYING) {
        voice.state = DXCA_VOICE_PAUSED;
      }
      break;
    }
    case RtOp::VoiceRewind: {
      voice.lastLifecycleSeq = cmd.sequenceId;
      voice.frameCursor = 0.0;
      voice.state = DXCA_VOICE_INITIAL;
      break;
    }
    case RtOp::SetListener:
    case RtOp::BindBuffer:
    case RtOp::UnbindBuffer:
      break;
  }
}

void MixerRt::mixVoice(VoiceSlot& voice,
                       uint32_t frameCount,
                       uint32_t outputSampleRate,
                       const float* listenerRight,
                       float* outStereo) noexcept {
  if (!voice.allocated || voice.state != DXCA_VOICE_PLAYING || outputSampleRate == 0u) {
    return;
  }

  float dx = voice.pos[0] - (voice.sourceRelative != 0u ? 0.0f : listener_.pos[0]);
  float dy = voice.pos[1] - (voice.sourceRelative != 0u ? 0.0f : listener_.pos[1]);
  float dz = voice.pos[2] - (voice.sourceRelative != 0u ? 0.0f : listener_.pos[2]);
  const float dist = std::sqrt(dx * dx + dy * dy + dz * dz);

  // OpenAL 1.1 Inverse Distance Clamped attenuation.
  float atten = 1.0f;
  if (voice.rolloff > 0.0f && voice.refDist > 0.0f) {
    const float clampedDist = clampFloat(dist, voice.refDist, voice.maxDist >= voice.refDist ? voice.maxDist : voice.refDist);
    const float denom = voice.refDist + voice.rolloff * (clampedDist - voice.refDist);
    if (denom > 1.0e-6f) {
      atten = voice.refDist / denom;
    }
  }
  const float totalGain = clampFloat(voice.gain * atten, voice.minGain, voice.maxGain >= voice.minGain ? voice.maxGain : voice.minGain);

  float pan = 0.0f;
  if (dist > 1.0e-5f) {
    const float invDist = 1.0f / dist;
    pan = clampFloat((dx * listenerRight[0] + dy * listenerRight[1] + dz * listenerRight[2]) * invDist, -1.0f, 1.0f);
  }
  const float gainL = totalGain * (pan <= 0.0f ? 1.0f : (1.0f - 0.7f * pan));
  const float gainR = totalGain * (pan >= 0.0f ? 1.0f : (1.0f + 0.7f * pan));

  for (uint32_t outIdx = 0u; outIdx < frameCount; ++outIdx) {
    uint32_t activeBufId = voice.queueMode ? (voice.queueCount > 0u ? voice.queue[voice.queueHead].bufferId : 0u)
                                           : voice.staticBufferId;
    if (activeBufId == 0u || activeBufId >= kMaxBuffers) {
      voice.state = DXCA_VOICE_STOPPED;
      break;
    }
    const RtBufferView* buf = &buffers_[activeBufId];
    if (buf->valid == 0u || buf->interleavedSamples == nullptr || buf->frameCount == 0u ||
        (buf->channels != 1u && buf->channels != 2u)) {
      voice.state = DXCA_VOICE_STOPPED;
      break;
    }

    if (voice.frameCursor >= static_cast<double>(buf->frameCount)) {
      if (voice.queueMode) {
        const QueueEntry finished = voice.queue[voice.queueHead];
        if (finished.queueSeq > voice.buffersProcessed) {
          voice.buffersProcessed = finished.queueSeq;
        }
        voice.frameCursor -= static_cast<double>(buf->frameCount);
        voice.queueHead = (voice.queueHead + 1u) % kMaxVoiceQueue;
        --voice.queueCount;
        if (voice.queueCount == 0u) {
          voice.frameCursor = 0.0;
          voice.state = DXCA_VOICE_STOPPED;
          break;
        }
        activeBufId = voice.queue[voice.queueHead].bufferId;
        if (activeBufId == 0u || activeBufId >= kMaxBuffers) {
          voice.state = DXCA_VOICE_STOPPED;
          break;
        }
        buf = &buffers_[activeBufId];
        if (buf->valid == 0u || buf->interleavedSamples == nullptr || buf->frameCount == 0u) {
          voice.state = DXCA_VOICE_STOPPED;
          break;
        }
      } else if (voice.looping != 0u) {
        voice.frameCursor = std::fmod(voice.frameCursor, static_cast<double>(buf->frameCount));
      } else {
        voice.frameCursor = 0.0;
        voice.state = DXCA_VOICE_STOPPED;
        break;
      }
    }

    const uint32_t i0 = static_cast<uint32_t>(voice.frameCursor);
    const float frac = static_cast<float>(voice.frameCursor - static_cast<double>(i0));
    uint32_t i1 = i0 + 1u;
    if (i1 >= buf->frameCount) {
      i1 = (!voice.queueMode && voice.looping != 0u) ? 0u : (buf->frameCount - 1u);
    }

    float sampleL = 0.0f;
    float sampleR = 0.0f;
    if (buf->channels == 1u) {
      const float s0 = buf->interleavedSamples[i0];
      const float s1 = buf->interleavedSamples[i1];
      const float mono = s0 + (s1 - s0) * frac;
      sampleL = mono * gainL;
      sampleR = mono * gainR;
    } else {
      const float s0L = buf->interleavedSamples[i0 * 2u];
      const float s0R = buf->interleavedSamples[i0 * 2u + 1u];
      const float s1L = buf->interleavedSamples[i1 * 2u];
      const float s1R = buf->interleavedSamples[i1 * 2u + 1u];
      sampleL = (s0L + (s1L - s0L) * frac) * totalGain;
      sampleR = (s0R + (s1R - s0R) * frac) * totalGain;
    }

    outStereo[outIdx * 2u] += sampleL;
    outStereo[outIdx * 2u + 1u] += sampleR;

    const double step = (static_cast<double>(buf->sampleRate) * static_cast<double>(voice.pitch)) /
                        static_cast<double>(outputSampleRate);
    voice.frameCursor += step;
  }
}

void MixerRt::renderBlock(float* outStereo,
                          uint32_t frameCount,
                          uint32_t outputSampleRate,
                          DxcaSharedCursorSlot* cursorTable,
                          uint32_t cursorSlotCount) noexcept {
  if (!outStereo || frameCount == 0u) {
    return;
  }

  for (uint32_t i = 0u; i < frameCount * 2u; ++i) {
    outStereo[i] = 0.0f;
  }

  uint32_t r = cmdReadIdx_.load(std::memory_order_relaxed);
  const uint32_t w = cmdWriteIdx_.load(std::memory_order_acquire);
  while (r != w) {
    applyCommand(cmdRing_[r]);
    r = (r + 1u) & (kRtCmdCapacity - 1u);
  }
  cmdReadIdx_.store(r, std::memory_order_release);

  float listenerRight[3] = {1.0f, 0.0f, 0.0f};
  computeListenerRight(listener_.at, listener_.up, listenerRight);

  for (uint32_t v = 1u; v < kMaxVoices; ++v) {
    if (voices_[v].allocated && voices_[v].state == DXCA_VOICE_PLAYING) {
      mixVoice(voices_[v], frameCount, outputSampleRate, listenerRight, outStereo);
    }
  }

  const float masterGain = listener_.gain;
  for (uint32_t i = 0u; i < frameCount * 2u; ++i) {
    outStereo[i] = softClip(outStereo[i] * masterGain);
  }

  writeTapStereo(outStereo, frameCount);

  const uint64_t nextEpoch = completedRenderEpoch_.load(std::memory_order_relaxed) + 1u;
  completedRenderEpoch_.store(nextEpoch, std::memory_order_release);

  const uint32_t underruns = static_cast<uint32_t>(underrunCount_.load(std::memory_order_relaxed));
  if (cursorTable && cursorSlotCount > 0u) {
    atomicPublishCursor(&cursorTable[0], nextEpoch, 0u, 0u, DXCA_VOICE_INITIAL, 0u, underruns);
    const uint32_t limit = cursorSlotCount < kMaxVoices ? cursorSlotCount : kMaxVoices;
    for (uint32_t v = 1u; v < limit; ++v) {
      const VoiceSlot& voice = voices_[v];
      if (!voice.allocated) {
        continue;
      }
      uint64_t playBytes = 0u;
      const uint32_t activeBuf = voice.queueMode
                                     ? (voice.queueCount > 0u ? voice.queue[voice.queueHead].bufferId : 0u)
                                     : voice.staticBufferId;
      if (activeBuf > 0u && activeBuf < kMaxBuffers && buffers_[activeBuf].valid != 0u) {
        const auto curFrame = static_cast<uint64_t>(voice.frameCursor);
        playBytes = curFrame * buffers_[activeBuf].bytesPerFrame;
        if (playBytes > buffers_[activeBuf].byteSize) {
          playBytes = buffers_[activeBuf].byteSize;
        }
      }
      atomicPublishCursor(&cursorTable[v], nextEpoch, playBytes, voice.buffersProcessed, voice.state,
                          voice.lastLifecycleSeq, underruns);
    }
  }
}

}  // namespace dxca::dsp
