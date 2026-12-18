#pragma once

#include "dxca/audio_c.h"

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct DxcaArgsHandshake {
  DxcaHandshakeInfo clientInfo;
  DxcaHandshakeInfo serverInfo;
  DxcaResult result;
  uint32_t reserved;
} DxcaArgsHandshake;

typedef struct DxcaArgsSessionCreate {
  DxcaSessionCreateDesc desc;
  uint64_t outSession;
  DxcaResult result;
  uint32_t reserved;
} DxcaArgsSessionCreate;

typedef struct DxcaArgsSessionDestroy {
  uint64_t session;
  DxcaResult result;
  uint32_t reserved;
} DxcaArgsSessionDestroy;

typedef struct DxcaArgsRingDoorbell {
  uint64_t session;
  uint32_t wakeReason;
  DxcaResult result;
} DxcaArgsRingDoorbell;

typedef struct DxcaArgsSlabAlloc {
  DxcaSlabAllocDesc inOutAlloc;
  DxcaResult result;
  uint32_t reserved;
} DxcaArgsSlabAlloc;

typedef struct DxcaArgsSlabRetire {
  uint64_t session;
  uint64_t slab;
  uint64_t retireEpoch;
  DxcaResult result;
  uint32_t reserved;
} DxcaArgsSlabRetire;

typedef struct DxcaArgsDeviceEnumerate {
  uint32_t isCapture;
  uint32_t index;
  DxcaDeviceInfo outInfo;
  DxcaResult result;
  uint32_t reserved;
} DxcaArgsDeviceEnumerate;

typedef struct DxcaArgsBufferUploadSync {
  DxcaBufferUploadDesc desc;
  DxcaResult result;
  uint32_t reserved;
} DxcaArgsBufferUploadSync;

typedef struct DxcaArgsSessionGetMetrics {
  DxcaSessionMetricsDesc inOutMetrics;
  DxcaResult result;
  uint32_t reserved;
} DxcaArgsSessionGetMetrics;

typedef struct DxcaArgsMidiCommand {
  DxcaMidiCommandDesc cmd;
  DxcaResult result;
  uint32_t reserved;
} DxcaArgsMidiCommand;

typedef struct DxcaArgsSetThreadQos {
  DxcaThreadQosDesc desc;
  DxcaResult result;
  uint32_t reserved;
} DxcaArgsSetThreadQos;

typedef struct DxcaArgsTtsCommand {
  DxcaTtsCommandDesc cmd;
  DxcaResult result;
  uint32_t reserved;
} DxcaArgsTtsCommand;

#ifdef __cplusplus
}
#endif
