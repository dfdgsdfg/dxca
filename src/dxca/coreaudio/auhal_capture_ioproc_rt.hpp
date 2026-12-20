// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once

#include "dxca/audio_c.h"

#include <AudioToolbox/AudioToolbox.h>

#include <atomic>
#include <cstdint>

namespace dxca::coreaudio {

struct AuhalCaptureRtBridge {
  std::atomic<void*>* audioUnit = nullptr;
  std::atomic<bool>* started = nullptr;
  DxcaSharedCaptureRingHeader* hdr = nullptr;
  uint8_t* ringData = nullptr;
  uint32_t capBytes = 0u;
  uint32_t channels = 1u;
  uint32_t sampleFormat = DXCA_FMT_MONO16;
  uint32_t hwChannels = 1u;
  float* ioFloatScratch = nullptr;
  uint32_t ioFloatScratchFrames = 0u;
  uint8_t* ioEncodedScratch = nullptr;
  uint32_t ioEncodedScratchBytes = 0u;
};

/**
 * Hard real-time capture ring writer (lock-free, allocation-free, Lean-verified split copy).
 */
void rtPushCapturedPcm(DxcaSharedCaptureRingHeader* hdr,
                       uint8_t* ringData,
                       uint32_t capBytes,
                       const uint8_t* bytes,
                       uint32_t byteSize) noexcept;

/**
 * Hard real-time float-to-PCM encoder and capture ring publisher.
 */
void rtEncodeAndPushFloat(const AuhalCaptureRtBridge* bridge,
                          const float* inFloat,
                          uint32_t frames,
                          uint32_t srcCh) noexcept;

}  // namespace dxca::coreaudio

extern "C" OSStatus dxcaAudioHalInputCallback(void* inRefCon,
                                              AudioUnitRenderActionFlags* ioActionFlags,
                                              const AudioTimeStamp* inTimeStamp,
                                              UInt32 inBusNumber,
                                              UInt32 inNumberFrames,
                                              AudioBufferList* ioData) noexcept;
