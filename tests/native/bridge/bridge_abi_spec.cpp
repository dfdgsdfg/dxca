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
static_assert(DXCA_BRIDGE_OP_COUNT == 12u);

static_assert(std::is_trivially_copyable_v<DxcaSharedControlRingHeader>);
static_assert(std::is_standard_layout_v<DxcaSharedControlRingHeader>);
static_assert(sizeof(DxcaSharedControlRingHeader) == 64u);
static_assert(offsetof(DxcaSharedControlRingHeader, writeOffset) == 16u);
static_assert(offsetof(DxcaSharedControlRingHeader, readOffset) == 24u);
static_assert(offsetof(DxcaSharedControlRingHeader, completedSyncSeq) == 40u);
static_assert(offsetof(DxcaSharedControlRingHeader, focusAttenMilli) == 48u);

static_assert(std::is_trivially_copyable_v<DxcaControlPacketHeader>);
static_assert(std::is_standard_layout_v<DxcaControlPacketHeader>);
static_assert(sizeof(DxcaControlPacketHeader) == 16u);

static_assert(std::is_trivially_copyable_v<DxcaCmdListenerPayload>);
static_assert(sizeof(DxcaCmdListenerPayload) == 56u);

static_assert(std::is_trivially_copyable_v<DxcaCmdBufferDataPayload>);
static_assert(sizeof(DxcaCmdBufferDataPayload) == 24u);

static_assert(std::is_trivially_copyable_v<DxcaCmdBufferDeletePayload>);
static_assert(sizeof(DxcaCmdBufferDeletePayload) == 8u);

static_assert(std::is_trivially_copyable_v<DxcaCmdBufferPatchPayload>);
static_assert(sizeof(DxcaCmdBufferPatchPayload) == 24u);

static_assert(std::is_trivially_copyable_v<DxcaCmdVoiceParamsPayload>);
static_assert(sizeof(DxcaCmdVoiceParamsPayload) == 72u);

static_assert(std::is_trivially_copyable_v<DxcaCmdVoiceBufferPayload>);
static_assert(sizeof(DxcaCmdVoiceBufferPayload) == 8u);

static_assert(std::is_trivially_copyable_v<DxcaCmdFlushSyncPayload>);
static_assert(sizeof(DxcaCmdFlushSyncPayload) == 8u);
static_assert(offsetof(DxcaCmdFlushSyncPayload, syncSeq) == 0u);

static_assert(std::is_trivially_copyable_v<DxcaCmdGlobalModelPayload>);
static_assert(std::is_standard_layout_v<DxcaCmdGlobalModelPayload>);
static_assert(sizeof(DxcaCmdGlobalModelPayload) == 24u);

static_assert(std::is_trivially_copyable_v<DxcaCmdVoiceSeekPayload>);
static_assert(std::is_standard_layout_v<DxcaCmdVoiceSeekPayload>);
static_assert(sizeof(DxcaCmdVoiceSeekPayload) == 16u);
static_assert(offsetof(DxcaCmdVoiceSeekPayload, frameOffset) == 0u);

static_assert(std::is_trivially_copyable_v<DxcaCmdEfxEffectPayload>);
static_assert(std::is_standard_layout_v<DxcaCmdEfxEffectPayload>);
static_assert(sizeof(DxcaCmdEfxEffectPayload) == 64u);

static_assert(std::is_trivially_copyable_v<DxcaCmdEfxFilterPayload>);
static_assert(std::is_standard_layout_v<DxcaCmdEfxFilterPayload>);
static_assert(sizeof(DxcaCmdEfxFilterPayload) == 24u);

static_assert(std::is_trivially_copyable_v<DxcaCmdEfxSlotPayload>);
static_assert(std::is_standard_layout_v<DxcaCmdEfxSlotPayload>);
static_assert(sizeof(DxcaCmdEfxSlotPayload) == 16u);

static_assert(std::is_trivially_copyable_v<DxcaCmdVoiceEfxPayload>);
static_assert(std::is_standard_layout_v<DxcaCmdVoiceEfxPayload>);
static_assert(sizeof(DxcaCmdVoiceEfxPayload) == 80u);

static_assert(std::is_trivially_copyable_v<DxcaCmdCaptureControlPayload>);
static_assert(std::is_standard_layout_v<DxcaCmdCaptureControlPayload>);
static_assert(sizeof(DxcaCmdCaptureControlPayload) == 16u);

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
static_assert(sizeof(DxcaRuntimeConfig) == 112u);

static_assert(std::is_trivially_copyable_v<DxcaHandshakeInfo>);
static_assert(sizeof(DxcaHandshakeInfo) == 24u);

static_assert(std::is_trivially_copyable_v<DxcaSessionCreateDesc>);
static_assert(sizeof(DxcaSessionCreateDesc) == 672u);
static_assert(offsetof(DxcaSessionCreateDesc, controlRingAddr) == 112u);
static_assert(offsetof(DxcaSessionCreateDesc, pcmPoolAddr) == 120u);
static_assert(offsetof(DxcaSessionCreateDesc, cursorTableAddr) == 128u);
static_assert(offsetof(DxcaSessionCreateDesc, captureRingAddr) == 136u);

static_assert(std::is_trivially_copyable_v<DxcaSlabAllocDesc>);
static_assert(sizeof(DxcaSlabAllocDesc) == 32u);

static_assert(std::is_trivially_copyable_v<DxcaBufferUploadDesc>);
static_assert(sizeof(DxcaBufferUploadDesc) == 32u);
static_assert(offsetof(DxcaBufferUploadDesc, peDataAddr) == 8u);

static_assert(std::is_trivially_copyable_v<DxcaSessionMetricsDesc>);
static_assert(sizeof(DxcaSessionMetricsDesc) == 88u);
static_assert(offsetof(DxcaSessionMetricsDesc, counters) == 8u);

static_assert(std::is_trivially_copyable_v<DxcaDeviceInfo>);
static_assert(sizeof(DxcaDeviceInfo) == 152u);

static_assert(std::is_trivially_copyable_v<DxcaMidiCommandDesc>);
static_assert(std::is_standard_layout_v<DxcaMidiCommandDesc>);
static_assert(sizeof(DxcaMidiCommandDesc) == 32u);

static_assert(std::is_trivially_copyable_v<DxcaThreadQosDesc>);
static_assert(std::is_standard_layout_v<DxcaThreadQosDesc>);
static_assert(sizeof(DxcaThreadQosDesc) == 16u);

static_assert(std::is_trivially_copyable_v<DxcaTtsVoiceInfo>);
static_assert(std::is_standard_layout_v<DxcaTtsVoiceInfo>);
static_assert(sizeof(DxcaTtsVoiceInfo) == 200u);

static_assert(std::is_trivially_copyable_v<DxcaTtsCommandDesc>);
static_assert(std::is_standard_layout_v<DxcaTtsCommandDesc>);
static_assert(sizeof(DxcaTtsCommandDesc) == 80u);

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
  if (std::strcmp(dxcaBridgeOpName(DXCA_OP_BUFFER_UPLOAD_SYNC), "dxcac_buffer_upload_sync") != 0) {
    return 1;
  }
  if (std::strcmp(dxcaBridgeOpName(DXCA_OP_SESSION_GET_METRICS), "dxcac_session_get_metrics") != 0) {
    return 1;
  }
  if (std::strcmp(dxcaBridgeOpName(DXCA_OP_MIDI_COMMAND), "dxcac_midi_command") != 0) {
    return 1;
  }
  if (std::strcmp(dxcaBridgeOpName(DXCA_OP_SET_THREAD_QOS), "dxcac_set_thread_qos") != 0) {
    return 1;
  }
  if (std::strcmp(dxcaBridgeOpName(DXCA_OP_TTS_COMMAND), "dxcac_tts_command") != 0) {
    return 1;
  }
  return 0;
}
