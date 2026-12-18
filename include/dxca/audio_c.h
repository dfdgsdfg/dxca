#pragma once

#include "dxca/metrics.h"
#include "dxca/shared_planes.h"
#include "dxca/version.h"

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef int32_t DxcaResult;
typedef uint64_t DxcaSessionHandle;
typedef uint64_t DxcaSlabHandle;

typedef struct DxcaHandshakeInfo {
  uint64_t abiHash;
  uint32_t abiVersion;
  uint32_t hostArch;
  uint32_t capabilities;
  uint32_t reserved;
} DxcaHandshakeInfo;

typedef struct DxcaSessionCreateDesc {
  DxcaRuntimeConfig config;
  uint64_t controlRingAddr;
  uint64_t pcmPoolAddr;
  uint64_t cursorTableAddr;
  uint64_t captureRingAddr;
  uint32_t controlRingBytes;
  uint32_t pcmPoolBytes;
  uint32_t cursorSlotCount;
  uint32_t captureRingBytes;
  char tapWavPathUtf8[256];
  char hrtfSofaPathUtf8[256];
  char headTrackingSocketUtf8[256];
} DxcaSessionCreateDesc;

typedef struct DxcaSlabAllocDesc {
  uint64_t sessionHandle;
  uint32_t byteSize;
  uint32_t alignment;
  uint32_t flags;
  uint32_t poolOffset;
  uint64_t outSlabHandle;
} DxcaSlabAllocDesc;

typedef struct DxcaBufferUploadDesc {
  uint64_t sessionHandle;
  uint64_t peDataAddr;
  uint32_t bufferId;
  uint32_t format;
  uint32_t sampleRate;
  uint32_t byteSize;
} DxcaBufferUploadDesc;

typedef struct DxcaSessionMetricsDesc {
  uint64_t sessionHandle;
  DxcaMetricsCounters counters;
} DxcaSessionMetricsDesc;

typedef struct DxcaDeviceInfo {
  uint32_t deviceIndex;
  uint32_t isDefault;
  uint32_t isCapture;
  uint32_t nominalSampleRate;
  uint32_t channelCount;
  uint32_t reserved;
  char nameUtf8[128];
} DxcaDeviceInfo;

enum DxcaMidiAction {
  DXCA_MIDI_ACT_OPEN = 1u,
  DXCA_MIDI_ACT_CLOSE = 2u,
  DXCA_MIDI_ACT_SHORT_MSG = 3u,
  DXCA_MIDI_ACT_SYSEX = 4u,
  DXCA_MIDI_ACT_RESET = 5u,
  DXCA_MIDI_ACT_SET_VOLUME = 6u,
  DXCA_MIDI_ACT_GET_VOLUME = 7u,
  DXCA_MIDI_ACT_IN_GET_NUM_DEVS = 8u,
  DXCA_MIDI_ACT_IN_GET_NAME = 9u,
  DXCA_MIDI_ACT_IN_OPEN = 10u,
  DXCA_MIDI_ACT_IN_CLOSE = 11u,
  DXCA_MIDI_ACT_IN_START = 12u,
  DXCA_MIDI_ACT_IN_STOP = 13u,
  DXCA_MIDI_ACT_IN_RESET = 14u,
  DXCA_MIDI_ACT_IN_POLL = 15u,
  DXCA_MIDI_ACT_IN_INJECT = 16u,
  DXCA_MIDI_ACT_OUT_GET_NUM_DEVS = 17u,
  DXCA_MIDI_ACT_OUT_GET_NAME = 18u,
  DXCA_MIDI_ACT_OUT_OPEN = 19u,
  DXCA_MIDI_ACT_OUT_CLOSE = 20u,
  DXCA_MIDI_ACT_OUT_SHORT_MSG = 21u,
  DXCA_MIDI_ACT_OUT_SYSEX = 22u,
  DXCA_MIDI_ACT_OUT_RESET = 23u,
  DXCA_MIDI_ACT_LOAD_BANK = 24u,
};

typedef struct DxcaMidiInEvent {
  uint32_t isSysEx;
  uint32_t timestampMs;
  uint32_t shortMsg;
  uint32_t dataBytes;
  uint8_t data[256];
} DxcaMidiInEvent;

typedef struct DxcaMidiCommandDesc {
  uint32_t action;
  uint32_t shortMsg;
  uint64_t peDataAddr;
  uint32_t dataBytes;
  uint32_t outValue;
  int32_t gainCentiDb;
  uint32_t flags;
} DxcaMidiCommandDesc;

enum DxcaThreadQosClass {
  DXCA_THREAD_QOS_DEFAULT = 0u,
  DXCA_THREAD_QOS_UTILITY = 1u,
  DXCA_THREAD_QOS_USER_INITIATED = 2u,
  DXCA_THREAD_QOS_USER_INTERACTIVE = 3u,
  DXCA_THREAD_QOS_REALTIME_AUDIO = 4u,
};

typedef struct DxcaThreadQosDesc {
  uint32_t qosClass;
  int32_t relativePriority;
  uint32_t periodUs;
  uint32_t reserved;
} DxcaThreadQosDesc;

enum DxcaTtsAction {
  DXCA_TTS_ACT_ENUM_VOICES = 0u,
  DXCA_TTS_ACT_GET_VOICE_INFO = 1u,
  DXCA_TTS_ACT_SYNTHESIZE = 2u,
  DXCA_TTS_ACT_SET_IPC_SOCKET = 3u,
};

typedef struct DxcaTtsVoiceInfo {
  char idUtf8[96];
  char nameUtf8[64];
  char langUtf8[32];
  uint32_t gender;
  uint32_t reserved;
} DxcaTtsVoiceInfo;

typedef struct DxcaTtsCommandDesc {
  uint32_t action;
  uint32_t backend;
  uint32_t index;
  int32_t rate;
  int32_t pitch;
  uint32_t volume;
  uint64_t peTextAddr;
  uint32_t textBytes;
  uint32_t flags;
  uint64_t peVoiceAddr;
  uint32_t voiceBytes;
  uint32_t outCapacityBytes;
  uint64_t peOutAddr;
  uint32_t outBytes;
  uint32_t outSampleRate;
  uint32_t outChannels;
  uint32_t outValue;
} DxcaTtsCommandDesc;

DxcaResult dxcac_handshake(const DxcaHandshakeInfo* clientInfo, DxcaHandshakeInfo* outServerInfo);
DxcaResult dxcac_session_create(const DxcaSessionCreateDesc* desc, DxcaSessionHandle* outSession);
DxcaResult dxcac_session_destroy(DxcaSessionHandle session);
DxcaResult dxcac_ring_doorbell(DxcaSessionHandle session, uint32_t wakeReason);
DxcaResult dxcac_slab_alloc(DxcaSlabAllocDesc* inOutAlloc);
DxcaResult dxcac_slab_retire(DxcaSessionHandle session, DxcaSlabHandle slab, uint64_t retireEpoch);
DxcaResult dxcac_device_enumerate(uint32_t isCapture, uint32_t index, DxcaDeviceInfo* outInfo);
DxcaResult dxcac_buffer_upload_sync(const DxcaBufferUploadDesc* desc);
DxcaResult dxcac_session_get_metrics(DxcaSessionMetricsDesc* inOutMetrics);
DxcaResult dxcac_midi_command(DxcaMidiCommandDesc* inOutCmd);
DxcaResult dxcac_set_thread_qos(const DxcaThreadQosDesc* desc);
DxcaResult dxcac_tts_command(DxcaTtsCommandDesc* inOutCmd);

#ifdef __cplusplus
}
#endif
