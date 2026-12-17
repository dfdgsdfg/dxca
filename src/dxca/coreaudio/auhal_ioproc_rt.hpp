#pragma once

#include <AudioToolbox/AudioToolbox.h>

#include <atomic>
#include <cstdint>

struct DxcaSharedCursorSlot;

namespace dxca::dsp {
struct MixerRt;
}

namespace dxca::tracing {
class RtTraceRing;
}

namespace dxca::coreaudio {

using RenderCallbackFn = void (*)(void* userData,
                                  float* outStereo,
                                  uint32_t frameCount,
                                  uint32_t sampleRate) noexcept;

struct AuhalCallbackBridge {
  RenderCallbackFn fn = nullptr;
  void* userData = nullptr;
  uint32_t sampleRate = 48000u;
};

/**
 * Executes one hard real-time render quantum for AudioSession, recording
 * bounded trace spans and max callback duration without locks or allocations.
 */
void rtRenderSessionStep(dsp::MixerRt* mixer,
                         float* outStereo,
                         uint32_t frameCount,
                         uint32_t sampleRate,
                         DxcaSharedCursorSlot* cursorTable,
                         uint32_t cursorSlotCount,
                         std::atomic<uint64_t>* renderBlockNsMax,
                         std::atomic<bool>* traceEnabled,
                         tracing::RtTraceRing* rtTraceRing) noexcept;

}  // namespace dxca::coreaudio

extern "C" OSStatus dxcaAudioHalRenderCallback(void* inRefCon,
                                               AudioUnitRenderActionFlags* ioActionFlags,
                                               const AudioTimeStamp* inTimeStamp,
                                               UInt32 inBusNumber,
                                               UInt32 inNumberFrames,
                                               AudioBufferList* ioData) noexcept;
