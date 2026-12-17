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

enum DxcaVoiceState {
  DXCA_VOICE_INITIAL = 0u,
  DXCA_VOICE_PLAYING = 1u,
  DXCA_VOICE_PAUSED = 2u,
  DXCA_VOICE_STOPPED = 3u,
};

enum DxcaPcmFormat {
  DXCA_FMT_MONO8 = 1u,
  DXCA_FMT_MONO16 = 2u,
  DXCA_FMT_STEREO8 = 3u,
  DXCA_FMT_STEREO16 = 4u,
  DXCA_FMT_MONO_F32 = 5u,
  DXCA_FMT_STEREO_F32 = 6u,
};

enum DxcaControlOpcode {
  DXCA_CMD_NOP = 0u,
  DXCA_CMD_SET_LISTENER = 1u,
  DXCA_CMD_BUFFER_DATA = 2u,
  DXCA_CMD_BUFFER_DELETE = 3u,
  DXCA_CMD_VOICE_CREATE = 4u,
  DXCA_CMD_VOICE_DELETE = 5u,
  DXCA_CMD_VOICE_SET_PARAMS = 6u,
  DXCA_CMD_VOICE_SET_BUFFER = 7u,
  DXCA_CMD_VOICE_QUEUE_BUFFER = 8u,
  DXCA_CMD_VOICE_PLAY = 9u,
  DXCA_CMD_VOICE_STOP = 10u,
  DXCA_CMD_VOICE_PAUSE = 11u,
  DXCA_CMD_VOICE_REWIND = 12u,
  DXCA_CMD_FLUSH_SYNC = 13u,
};

enum DxcaVoiceParamMask {
  DXCA_VPARAM_GAIN = 1u << 0,
  DXCA_VPARAM_PITCH = 1u << 1,
  DXCA_VPARAM_MIN_GAIN = 1u << 2,
  DXCA_VPARAM_MAX_GAIN = 1u << 3,
  DXCA_VPARAM_REF_DIST = 1u << 4,
  DXCA_VPARAM_MAX_DIST = 1u << 5,
  DXCA_VPARAM_ROLLOFF = 1u << 6,
  DXCA_VPARAM_POSITION = 1u << 7,
  DXCA_VPARAM_VELOCITY = 1u << 8,
  DXCA_VPARAM_LOOPING = 1u << 9,
  DXCA_VPARAM_SOURCE_REL = 1u << 10,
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
  uint64_t completedSyncSeq;
  uint64_t reserved1[2];
} DxcaSharedControlRingHeader;

typedef struct DxcaControlPacketHeader {
  uint16_t opcode;
  uint16_t flags;
  uint32_t payloadBytes;
  uint32_t voiceId;
  uint32_t sequenceId;
} DxcaControlPacketHeader;

typedef struct DxcaCmdListenerPayload {
  float pos[3];
  float vel[3];
  float at[3];
  float up[3];
  float gain;
  uint32_t reserved;
} DxcaCmdListenerPayload;

typedef struct DxcaCmdBufferDataPayload {
  uint32_t bufferId;
  uint32_t format;
  uint32_t sampleRate;
  uint32_t poolOffset;
  uint32_t byteLength;
  uint32_t reserved;
} DxcaCmdBufferDataPayload;

typedef struct DxcaCmdBufferDeletePayload {
  uint32_t bufferId;
  uint32_t reserved;
} DxcaCmdBufferDeletePayload;

typedef struct DxcaCmdVoiceParamsPayload {
  float gain;
  float pitch;
  float minGain;
  float maxGain;
  float refDist;
  float maxDist;
  float rolloff;
  float pos[3];
  float vel[3];
  uint32_t looping;
  uint32_t sourceRelative;
  uint32_t paramMask;
  uint32_t reserved;
  uint32_t reserved2;
} DxcaCmdVoiceParamsPayload;

typedef struct DxcaCmdVoiceBufferPayload {
  uint32_t bufferId;
  uint32_t queueSeq;
} DxcaCmdVoiceBufferPayload;

typedef struct DxcaCmdFlushSyncPayload {
  uint64_t syncSeq;
} DxcaCmdFlushSyncPayload;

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
  uint32_t asyncSubmitEnabled;
  uint32_t reserved0;
} DxcaRuntimeConfig;

#ifdef __cplusplus
}
#endif
