#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define DXCA_VERSION_MAJOR 0u
#define DXCA_VERSION_MINOR 1u
#define DXCA_VERSION_PATCH 0u
#define DXCA_ABI_VERSION 1u

typedef struct DxcaWireHeader {
  uint32_t magic;
  uint16_t abiVersion;
  uint16_t opcode;
  uint32_t payloadBytes;
  uint32_t sequenceId;
} DxcaWireHeader;

#ifdef __cplusplus
}
#endif
