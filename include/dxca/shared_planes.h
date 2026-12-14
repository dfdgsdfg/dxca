#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define DXCA_CONTROL_RING_MAGIC 0x47524344u /* "DCRG" */
#define DXCA_CAPTURE_RING_MAGIC 0x50435844u /* "DXCP" */

enum DxcaDoorbellState {
  DXCA_DOORBELL_IDLE = 0u,
  DXCA_DOORBELL_AWAKE = 1u,
  DXCA_DOORBELL_SLEEPING = 2u,
};

enum DxcaResamplerMode {
  DXCA_RESAMPLER_LINEAR = 0u,
  DXCA_RESAMPLER_CUBIC = 1u,
  DXCA_RESAMPLER_SINC = 2u,
};

enum DxcaCaptureMode {
  DXCA_CAPTURE_OFF = 0u,
  DXCA_CAPTURE_SILENCE = 1u,
  DXCA_CAPTURE_AUTO = 2u,
};

typedef struct DxcaSharedControlRingHeader {
  uint32_t magic;
  uint32_t abiVersion;
  uint32_t capacityBytes;
  uint32_t reserved0;
  uint64_t writeOffset;
  uint64_t readOffset;
  uint32_t doorbellState;
  uint32_t droppedPackets;
  uint64_t reserved1[3];
} DxcaSharedControlRingHeader;

typedef struct DxcaControlPacketHeader {
  uint16_t opcode;
  uint16_t flags;
  uint32_t payloadBytes;
  uint32_t voiceId;
  uint32_t sequenceId;
} DxcaControlPacketHeader;

typedef struct DxcaSharedCursorSlot {
  uint64_t completedRenderEpoch;
  uint64_t playByteOffset;
  uint64_t writeSafeByteOffset;
  uint32_t buffersProcessed;
  uint32_t voiceState;
  uint32_t underrunCount;
  uint32_t notifyEpoch;
  uint64_t reserved[3];
} DxcaSharedCursorSlot;

typedef struct DxcaSharedCaptureRingHeader {
  uint32_t magic;
  uint32_t capacityBytes;
  uint64_t writeByteOffset;
  uint64_t readByteOffset;
  uint32_t overrunCount;
  uint32_t sampleRate;
  uint16_t channels;
  uint16_t sampleFormat;
  uint32_t reserved0;
  uint64_t reserved1[3];
} DxcaSharedCaptureRingHeader;

typedef struct DxcaRuntimeConfig {
  uint32_t abiVersion;
  uint32_t periodFrames;
  uint32_t sampleRate;
  uint32_t resamplerMode;
  uint32_t hrtfMode;
  uint32_t maxVoices;
  uint32_t eaxEnabled;
  uint32_t forceStereo;
  uint32_t captureMode;
  uint32_t midiSynthEnabled;
  uint32_t logLevel;
  uint32_t metricsEnabled;
} DxcaRuntimeConfig;

#ifdef __cplusplus
}
#endif
