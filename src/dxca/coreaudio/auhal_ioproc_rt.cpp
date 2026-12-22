#include "coreaudio/auhal_ioproc_rt.hpp"

#include "dsp/mixer_rt.hpp"
#include "dxca/tracing.hpp"

#include <time.h>

#include <utility>

namespace dxca::coreaudio {

namespace {
// macOS CLOCK_UPTIME_RAW reads the userspace commpage timebase register without syscalls or locks,
// but the macOS SDK <_time.h> header does not carry [[clang::nonblocking]].
inline uint64_t rtNowUptimeNs() noexcept DXCA_RT_NONBLOCKING {
#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wfunction-effects"
#endif
  return clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
#if defined(__clang__)
#pragma clang diagnostic pop
#endif
}
}  // namespace

void rtRenderSessionStep(dsp::MixerRt* mixer, float* outStereo, uint32_t frameCount,
                         uint32_t sampleRate, DxcaSharedCursorSlot* cursorTable,
                         uint32_t cursorSlotCount, std::atomic<uint64_t>* renderBlockNsMax,
                         std::atomic<bool>* traceEnabled,
                         tracing::RtTraceRing* rtTraceRing) noexcept DXCA_RT_NONBLOCKING {
  if (!mixer || !outStereo || frameCount == 0u) {
    return;
  }

  const uint64_t t0 = rtNowUptimeNs();
  mixer->renderBlock(outStereo, frameCount, sampleRate, cursorTable, cursorSlotCount);
  const uint64_t elapsed = rtNowUptimeNs() - t0;

  if (sampleRate > 0u) {
    const uint64_t periodBudgetNs =
        (static_cast<uint64_t>(frameCount) * 1000000000ull) / static_cast<uint64_t>(sampleRate);
    if (elapsed > periodBudgetNs) {
      mixer->recordUnderrun();
    }
  }

  if (renderBlockNsMax != nullptr) {
    uint64_t prev = renderBlockNsMax->load(std::memory_order_relaxed);
    while (elapsed > prev &&
           !renderBlockNsMax->compare_exchange_weak(prev, elapsed, std::memory_order_relaxed)) {
    }
  }

  if (traceEnabled != nullptr && rtTraceRing != nullptr &&
      traceEnabled->load(std::memory_order_relaxed)) {
    const uint32_t elapsedClamped =
        static_cast<uint32_t>((elapsed < 0xffffffffull) ? elapsed : 0xffffffffull);
    const uint16_t cat = std::to_underlying(dxca::tracing::TraceCategory::AuhalCallback);
    dxca::tracing::DxcaTraceEvent beginEv{};
    beginEv.timestampNs = t0;
    beginEv.arg0 = frameCount;
    beginEv.eventId = 1u;
    beginEv.threadId = 1u;
    beginEv.category = cat;
    beginEv.phase = std::to_underlying(dxca::tracing::TracePhase::Begin);
    beginEv.arg1 = elapsedClamped;
    (void)rtTraceRing->tryPush(beginEv);

    dxca::tracing::DxcaTraceEvent endEv = beginEv;
    endEv.timestampNs = t0 + elapsed;
    endEv.phase = std::to_underlying(dxca::tracing::TracePhase::End);
    (void)rtTraceRing->tryPush(endEv);
  }
}

}  // namespace dxca::coreaudio

extern "C" OSStatus dxcaAudioHalRenderCallback(
    void* inRefCon, AudioUnitRenderActionFlags* ioActionFlags, const AudioTimeStamp* inTimeStamp,
    UInt32 inBusNumber, UInt32 inNumberFrames,
    AudioBufferList* ioData) noexcept DXCA_RT_NONBLOCKING {
  (void)ioActionFlags;
  (void)inTimeStamp;
  (void)inBusNumber;

  auto* bridge = static_cast<dxca::coreaudio::AuhalCallbackBridge*>(inRefCon);
  if (!bridge || !bridge->fn || !ioData || ioData->mNumberBuffers == 0u) {
    return noErr;
  }

  AudioBuffer& buf = ioData->mBuffers[0];
  if (!buf.mData || buf.mNumberChannels != 2u) {
    return noErr;
  }
  const uint32_t maxFrames = buf.mDataByteSize / (2u * sizeof(float));
  const uint32_t frames = inNumberFrames < maxFrames ? inNumberFrames : maxFrames;
  if (frames > 0u) {
    if (bridge->activeCallbacks != nullptr) {
      bridge->activeCallbacks->fetch_add(1u, std::memory_order_acq_rel);
    }
    bridge->fn(bridge->userData, static_cast<float*>(buf.mData), frames, bridge->sampleRate);
    if (bridge->activeCallbacks != nullptr) {
      bridge->activeCallbacks->fetch_sub(1u, std::memory_order_release);
    }
  }
  return noErr;
}
