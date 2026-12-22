// Layer 0: AudioSession WAV tap, RT trace JSON drain, and Live Status mmap snapshot.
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
#include <utility>

namespace dxca::runtime {

namespace {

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
  writeU16Le(header + 20, 1u);  // PCM16
  writeU16Le(header + 22, 2u);  // Stereo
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
      const uint32_t srcRate = auhal_.sampleRate() > 0u ? auhal_.sampleRate() : 48000u;
      const uint32_t dstRate = loopbackRate_ > 0u ? loopbackRate_ : srcRate;
      const float* lbSrc = tapFloatScratch_.data();
      uint32_t lbFrames = frames;
      if (srcRate != dstRate && frames > 0u) {
        const double step = static_cast<double>(srcRate) / static_cast<double>(dstRate);
        const uint32_t estMax = static_cast<uint32_t>(
            std::ceil(static_cast<double>(frames) / std::max(step, 0.01)) + 8.0);
        if (loopbackResampScratch_.size() < static_cast<size_t>(estMax) * 2u) {
          loopbackResampScratch_.resize(static_cast<size_t>(estMax) * 2u);
        }
        uint32_t outF = 0u;
        double pos = loopbackResampPhase_;
        const double limit = static_cast<double>(frames) - 1.0;
        while (pos < limit && outF < estMax) {
          float sL = 0.0f;
          float sR = 0.0f;
          if (pos < 0.0) {
            const float frac = static_cast<float>(pos + 1.0);
            sL = loopbackPrevL_ + (tapFloatScratch_[0] - loopbackPrevL_) * frac;
            sR = loopbackPrevR_ + (tapFloatScratch_[1] - loopbackPrevR_) * frac;
          } else {
            const uint32_t i0 = static_cast<uint32_t>(pos);
            const uint32_t i1 = std::min<uint32_t>(i0 + 1u, frames - 1u);
            const float frac = static_cast<float>(pos - static_cast<double>(i0));
            sL = tapFloatScratch_[i0 * 2u] +
                 (tapFloatScratch_[i1 * 2u] - tapFloatScratch_[i0 * 2u]) * frac;
            sR = tapFloatScratch_[i0 * 2u + 1u] +
                 (tapFloatScratch_[i1 * 2u + 1u] - tapFloatScratch_[i0 * 2u + 1u]) * frac;
          }
          loopbackResampScratch_[outF * 2u] = sL;
          loopbackResampScratch_[outF * 2u + 1u] = sR;
          ++outF;
          pos += step;
        }
        loopbackPrevL_ = tapFloatScratch_[(frames - 1u) * 2u];
        loopbackPrevR_ = tapFloatScratch_[(frames - 1u) * 2u + 1u];
        loopbackResampPhase_ = pos - static_cast<double>(frames);
        lbSrc = loopbackResampScratch_.data();
        lbFrames = outF;
      } else {
        loopbackResampPhase_ = 0.0;
      }
      if (loopbackBytesScratch_.size() < static_cast<size_t>(lbFrames) * 8u) {
        loopbackBytesScratch_.resize(static_cast<size_t>(lbFrames) * 8u);
      }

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
          outBytes = lbFrames;
          for (uint32_t f = 0u; f < lbFrames; ++f) {
            const float m = 0.5f * (lbSrc[f * 2u] + lbSrc[f * 2u + 1u]);
            loopbackBytesScratch_[f] = toU8(m);
          }
          break;
        }
        case DXCA_FMT_MONO16: {
          outBytes = lbFrames * 2u;
          auto* dst = reinterpret_cast<int16_t*>(loopbackBytesScratch_.data());
          for (uint32_t f = 0u; f < lbFrames; ++f) {
            const float m = 0.5f * (lbSrc[f * 2u] + lbSrc[f * 2u + 1u]);
            dst[f] = toS16(m);
          }
          break;
        }
        case DXCA_FMT_MONO_F32: {
          outBytes = lbFrames * 4u;
          auto* dst = reinterpret_cast<float*>(loopbackBytesScratch_.data());
          for (uint32_t f = 0u; f < lbFrames; ++f) {
            dst[f] = 0.5f * (lbSrc[f * 2u] + lbSrc[f * 2u + 1u]);
          }
          break;
        }
        case DXCA_FMT_STEREO8: {
          outBytes = lbFrames * 2u;
          for (uint32_t i = 0u; i < lbFrames * 2u; ++i) {
            loopbackBytesScratch_[i] = toU8(lbSrc[i]);
          }
          break;
        }
        case DXCA_FMT_STEREO_F32: {
          outBytes = lbFrames * 8u;
          std::memcpy(loopbackBytesScratch_.data(), lbSrc, outBytes);
          break;
        }
        case DXCA_FMT_STEREO16:
        default: {
          outBytes = lbFrames * 4u;
          auto* dst = reinterpret_cast<int16_t*>(loopbackBytesScratch_.data());
          for (uint32_t i = 0u; i < lbFrames * 2u; ++i) {
            dst[i] = toS16(lbSrc[i]);
          }
          break;
        }
      }
      if (outBytes > 0u && capDataBytes_ > 0u) {
        // Push in frame-aligned slices <= 1/4 ring capacity so high upsample ratios (e.g. 44.1 ->
        // 192 kHz stereo F32) never exceed capDataBytes_ and trigger spurious drop-newest overruns.
        const uint32_t lbBpf = (lbFrames > 0u) ? (outBytes / lbFrames) : 4u;
        const uint32_t rawSliceCap = std::max<uint32_t>(lbBpf, capDataBytes_ / 4u);
        const uint32_t maxSliceBytes = (lbBpf > 0u) ? ((rawSliceCap / lbBpf) * lbBpf) : rawSliceCap;
        uint32_t off = 0u;
        while (off < outBytes) {
          const uint32_t chunk = std::min<uint32_t>(outBytes - off, maxSliceBytes);
          const uint64_t writeCursor = __atomic_load_n(&capHdr_->writeByteOffset, __ATOMIC_RELAXED);
          const uint64_t readCursor = __atomic_load_n(&capHdr_->readByteOffset, __ATOMIC_ACQUIRE);
          const auto plan =
              protocol::planCaptureRingPush(writeCursor, readCursor, capDataBytes_, chunk);
          if (!plan.valid) {
            break;
          }
          if (plan.overrunDelta > 0u) {
            __atomic_fetch_add(&capHdr_->overrunCount, plan.overrunDelta, __ATOMIC_RELAXED);
            break;
          }
          const uint8_t* src = loopbackBytesScratch_.data() + off + plan.srcSkip;
          std::memcpy(capData_ + plan.pos, src, plan.firstLen);
          if (plan.secondLen > 0u) {
            std::memcpy(capData_, src + plan.firstLen, plan.secondLen);
          }
          __atomic_store_n(&capHdr_->writeByteOffset, plan.nextWriteOff, __ATOMIC_RELEASE);
          off += chunk;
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
  const uint32_t dataBytes =
      static_cast<uint32_t>(std::min<uint64_t>(wavTapDataBytes_, 0xffffffffull - 36ull));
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
               static_cast<double>(uptimeNs) / 1000.0, static_cast<unsigned long long>(uptimeNs),
               static_cast<unsigned long long>(monotonicNs));
  traceFirstEvent_ = false;
  traceEnabled_.store(true, std::memory_order_release);
  return true;
}

void AudioSession::writeTraceEventJson(uint32_t eventId, uint16_t category, uint8_t phase,
                                       uint64_t tsNs, uint32_t tid, uint64_t arg0,
                                       uint32_t arg1) noexcept {
  if (!traceFile_) {
    return;
  }
  const double tsUs = static_cast<double>(tsNs) / 1000.0;
  std::fprintf(
      traceFile_,
      "%s{\"name\":\"ev_%u\",\"cat\":\"%s\",\"ph\":\"%c\",\"ts\":%.3f,\"pid\":1,\"tid\":%u,"
      "\"args\":{\"arg0\":%llu,\"arg1\":%u}}",
      traceFirstEvent_ ? "" : ",", eventId, traceCategoryName(category), static_cast<char>(phase),
      tsUs, tid, static_cast<unsigned long long>(arg0), arg1);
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
  writeTraceEventJson(99u, std::to_underlying(dxca::tracing::TraceCategory::ControlRing),
                      std::to_underlying(dxca::tracing::TracePhase::Instant),
                      clock_gettime_nsec_np(CLOCK_UPTIME_RAW), 2u, rtTraceRing_.droppedCount(),
                      static_cast<uint32_t>(reclaimedSlabs_.load(std::memory_order_relaxed)));
  std::fputs("]}\n", traceFile_);
  std::fclose(traceFile_);
  traceFile_ = nullptr;
}

void AudioSession::openLiveStatusFile() noexcept {
  const char* enableEnv = dxca::config::getenvNonEmpty("DXCA_STATUS_ENABLE");
  if (enableEnv && enableEnv[0] == '0' && enableEnv[1] == '\0') {
    return;
  }
  const char* dirEnv = dxca::config::getenvNonEmpty("DXCA_STATUS_DIR");
  const std::string dir = dirEnv ? std::string(dirEnv) : std::string("/tmp");

  static std::atomic<uint32_t> sInstanceSeq{0u};
  const uint32_t instId = sInstanceSeq.fetch_add(1u, std::memory_order_relaxed);
  const long pid = static_cast<long>(getpid());
  char pathBuf[512]{};
  std::snprintf(pathBuf, sizeof(pathBuf), "%s/dxca-status-%ld-%u.bin", dir.c_str(), pid, instId);

  const int fd = ::open(pathBuf, O_RDWR | O_CREAT | O_EXCL | O_NOFOLLOW, 0600);
  if (fd < 0) {
    return;
  }
  if (::ftruncate(fd, static_cast<off_t>(sizeof(DxcaLiveStatusSnapshot))) != 0) {
    ::close(fd);
    ::unlink(pathBuf);
    return;
  }
  void* mapped =
      ::mmap(nullptr, sizeof(DxcaLiveStatusSnapshot), PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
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
      ringHdr_
          ? std::min<uint32_t>(__atomic_load_n(&ringHdr_->focusAttenMilli, __ATOMIC_RELAXED), 1000u)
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
  snap.updatedAtMs = static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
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
