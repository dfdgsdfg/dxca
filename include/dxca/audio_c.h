#pragma once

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
  uint32_t controlRingBytes;
  uint32_t pcmPoolBytes;
  uint32_t cursorSlotCount;
  uint32_t captureRingBytes;
} DxcaSessionCreateDesc;

typedef struct DxcaSlabAllocDesc {
  uint64_t sessionHandle;
  uint32_t byteSize;
  uint32_t alignment;
  uint32_t flags;
  uint32_t poolOffset;
  uint64_t outSlabHandle;
} DxcaSlabAllocDesc;

typedef struct DxcaDeviceInfo {
  uint32_t deviceIndex;
  uint32_t isDefault;
  uint32_t isCapture;
  uint32_t nominalSampleRate;
  uint32_t channelCount;
  uint32_t reserved;
  char nameUtf8[128];
} DxcaDeviceInfo;

DxcaResult dxcac_handshake(const DxcaHandshakeInfo* clientInfo, DxcaHandshakeInfo* outServerInfo);
DxcaResult dxcac_session_create(const DxcaSessionCreateDesc* desc, DxcaSessionHandle* outSession);
DxcaResult dxcac_session_destroy(DxcaSessionHandle session);
DxcaResult dxcac_ring_doorbell(DxcaSessionHandle session, uint32_t wakeReason);
DxcaResult dxcac_slab_alloc(DxcaSlabAllocDesc* inOutAlloc);
DxcaResult dxcac_slab_retire(DxcaSessionHandle session, DxcaSlabHandle slab, uint64_t retireEpoch);
DxcaResult dxcac_device_enumerate(uint32_t isCapture, uint32_t index, DxcaDeviceInfo* outInfo);

#ifdef __cplusplus
}
#endif
