#pragma once

#include "dxca/audio_c.h"
#include "dxca/metrics.h"
#include "dxca/shared_planes.h"

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

int32_t winedxca_session_open(void);
void winedxca_session_close(void);

int32_t winedxca_submit_packet(uint16_t opcode,
                               uint32_t voiceId,
                               const void* payload,
                               uint32_t payloadBytes,
                               int32_t structural,
                               uint32_t* outSequenceId);

int32_t winedxca_alloc_pcm_slice(uint32_t byteSize, uint32_t alignment, uint32_t* outPoolOffset);
uint8_t* winedxca_pcm_pool_base(void);

int32_t winedxca_upload_buffer_sync(uint32_t bufferId,
                                    uint32_t format,
                                    uint32_t sampleRate,
                                    const void* data,
                                    uint32_t byteSize);

void winedxca_flush_sync(void);

const DxcaSharedCursorSlot* winedxca_get_cursor_slot(uint32_t voiceId);
const DxcaRuntimeConfig* winedxca_get_config(void);

void winedxca_inc_cursor_poll(void);
void winedxca_inc_coalesced(void);
void winedxca_report_metrics(void);

int32_t winedxca_enumerate_device(uint32_t isCapture, uint32_t index, char* outName, uint32_t cap);

DxcaSharedCaptureRingHeader* winedxca_get_capture_ring_hdr(void);
const uint8_t* winedxca_get_capture_ring_data(void);
uint64_t winedxca_get_pe_unix_call_count(void);
int32_t winedxca_midi_command(uint32_t action,
                              uint32_t shortMsg,
                              const void* data,
                              uint32_t dataBytes,
                              uint32_t* outValue);
int32_t winedxca_set_thread_qos(uint32_t qosClass, int32_t relativePriority, uint32_t periodUs);
int32_t winedxca_tts_command(DxcaTtsCommandDesc* inOutCmd);
int32_t winedxca_get_tts_voice(char* outUtf8, uint32_t cap);

#ifdef __cplusplus
}
#endif
