#include "dxca/version.h"

#include <cstddef>
#include <cstdint>
#include <type_traits>

static_assert(DXCA_ABI_VERSION == 1u);
static_assert(std::is_trivially_copyable_v<DxcaWireHeader>);
static_assert(std::is_standard_layout_v<DxcaWireHeader>);
static_assert(sizeof(DxcaWireHeader) == 16u);
static_assert(alignof(DxcaWireHeader) == 4u);
static_assert(offsetof(DxcaWireHeader, sequenceId) == 12u);

int main() {
  DxcaWireHeader hdr{
      .magic = 0x41435844u,
      .abiVersion = static_cast<uint16_t>(DXCA_ABI_VERSION),
      .opcode = 1u,
      .payloadBytes = 0u,
      .sequenceId = 1u,
  };
  return hdr.abiVersion == DXCA_ABI_VERSION ? 0 : 1;
}
