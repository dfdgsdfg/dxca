#include "dxca/audio_c.h"
#include "dxca/shared_planes.h"
#include "dxca_bridge_ops.generated.h"
#include "dxca_bridge_table.generated.h"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <type_traits>

static_assert(DXCA_WINEDXCA_CALL_ABI_HASH != 0u);
static_assert(DXCA_WINEDXCA_CALL_ABI_HASH == DXCA_BRIDGE_TABLE_ABI_HASH);
static_assert(DXCA_BRIDGE_OP_COUNT == 7u);

static_assert(std::is_trivially_copyable_v<DxcaSharedControlRingHeader>);
static_assert(std::is_standard_layout_v<DxcaSharedControlRingHeader>);
static_assert(sizeof(DxcaSharedControlRingHeader) == 64u);
static_assert(offsetof(DxcaSharedControlRingHeader, writeOffset) == 16u);
static_assert(offsetof(DxcaSharedControlRingHeader, readOffset) == 24u);

static_assert(std::is_trivially_copyable_v<DxcaControlPacketHeader>);
static_assert(std::is_standard_layout_v<DxcaControlPacketHeader>);
static_assert(sizeof(DxcaControlPacketHeader) == 16u);

static_assert(std::is_trivially_copyable_v<DxcaSharedCursorSlot>);
static_assert(std::is_standard_layout_v<DxcaSharedCursorSlot>);
static_assert(sizeof(DxcaSharedCursorSlot) == 64u);
static_assert(offsetof(DxcaSharedCursorSlot, completedRenderEpoch) == 0u);
static_assert(offsetof(DxcaSharedCursorSlot, playByteOffset) == 8u);
static_assert(offsetof(DxcaSharedCursorSlot, writeSafeByteOffset) == 16u);

static_assert(std::is_trivially_copyable_v<DxcaSharedCaptureRingHeader>);
static_assert(std::is_standard_layout_v<DxcaSharedCaptureRingHeader>);
static_assert(sizeof(DxcaSharedCaptureRingHeader) == 64u);
static_assert(offsetof(DxcaSharedCaptureRingHeader, writeByteOffset) == 8u);
static_assert(offsetof(DxcaSharedCaptureRingHeader, readByteOffset) == 16u);

static_assert(std::is_trivially_copyable_v<DxcaRuntimeConfig>);
static_assert(std::is_standard_layout_v<DxcaRuntimeConfig>);
static_assert(sizeof(DxcaRuntimeConfig) == 48u);

static_assert(std::is_trivially_copyable_v<DxcaHandshakeInfo>);
static_assert(sizeof(DxcaHandshakeInfo) == 24u);

static_assert(std::is_trivially_copyable_v<DxcaSessionCreateDesc>);
static_assert(sizeof(DxcaSessionCreateDesc) == 64u);

static_assert(std::is_trivially_copyable_v<DxcaSlabAllocDesc>);
static_assert(sizeof(DxcaSlabAllocDesc) == 32u);

static_assert(std::is_trivially_copyable_v<DxcaDeviceInfo>);
static_assert(sizeof(DxcaDeviceInfo) == 152u);

int main() {
  uint32_t opCount = 0u;
#define COUNT_OP(ENUM_NAME, FUNC_NAME) ++opCount;
  DXCA_BRIDGE_OP_LIST(COUNT_OP)
#undef COUNT_OP

  if (opCount != DXCA_BRIDGE_OP_COUNT) {
    return 1;
  }
  if (std::strcmp(dxcaBridgeOpName(DXCA_OP_HANDSHAKE), "dxcac_handshake") != 0) {
    return 1;
  }
  if (std::strcmp(dxcaBridgeOpName(DXCA_OP_SLAB_RETIRE), "dxcac_slab_retire") != 0) {
    return 1;
  }
  return 0;
}
