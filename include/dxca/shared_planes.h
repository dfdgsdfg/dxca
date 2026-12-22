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

enum DxcaTtsBackend {
  DXCA_TTS_BACKEND_AVSPEECH = 0u,
  DXCA_TTS_BACKEND_SAY = 1u,
  DXCA_TTS_BACKEND_TONE = 2u,
  DXCA_TTS_BACKEND_AUTO = 3u,
  DXCA_TTS_BACKEND_IPC = 4u,
};

enum DxcaHrtfProfile {
  DXCA_HRTF_PROFILE_FAST = 0u,
  DXCA_HRTF_PROFILE_KEMAR = 1u,
  DXCA_HRTF_PROFILE_SOFA = 2u,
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
  DXCA_FMT_MONO24 = 7u,
  DXCA_FMT_STEREO24 = 8u,
  DXCA_FMT_MONO32 = 9u,
  DXCA_FMT_STEREO32 = 10u,
  DXCA_FMT_QUAD8 = 11u,
  DXCA_FMT_QUAD16 = 12u,
  DXCA_FMT_QUAD_F32 = 13u,
  DXCA_FMT_REAR8 = 14u,
  DXCA_FMT_REAR16 = 15u,
  DXCA_FMT_REAR_F32 = 16u,
  DXCA_FMT_51CHN8 = 17u,
  DXCA_FMT_51CHN16 = 18u,
  DXCA_FMT_51CHN_F32 = 19u,
  DXCA_FMT_61CHN8 = 20u,
  DXCA_FMT_61CHN16 = 21u,
  DXCA_FMT_61CHN_F32 = 22u,
  DXCA_FMT_71CHN8 = 23u,
  DXCA_FMT_71CHN16 = 24u,
  DXCA_FMT_71CHN_F32 = 25u,
};

enum DxcaDistanceModel {
  DXCA_DIST_NONE = 0u,
  DXCA_DIST_INVERSE = 1u,
  DXCA_DIST_INVERSE_CLAMPED = 2u,
  DXCA_DIST_LINEAR = 3u,
  DXCA_DIST_LINEAR_CLAMPED = 4u,
  DXCA_DIST_EXPONENT = 5u,
  DXCA_DIST_EXPONENT_CLAMPED = 6u,
};

enum DxcaEfxEffectType {
  DXCA_EFX_EFFECT_NULL = 0u,
  DXCA_EFX_EFFECT_REVERB = 1u,
  DXCA_EFX_EFFECT_EAXREVERB = 2u,
  DXCA_EFX_EFFECT_ECHO = 3u,
  DXCA_EFX_EFFECT_CHORUS = 4u,
  DXCA_EFX_EFFECT_FLANGER = 5u,
  DXCA_EFX_EFFECT_DISTORTION = 6u,
  DXCA_EFX_EFFECT_EQUALIZER = 7u,
  DXCA_EFX_EFFECT_COMPRESSOR = 8u,
  DXCA_EFX_EFFECT_AUTOWAH = 9u,
  DXCA_EFX_EFFECT_RING_MODULATOR = 10u,
  DXCA_EFX_EFFECT_FREQUENCY_SHIFTER = 11u,
  DXCA_EFX_EFFECT_VOCAL_MORPHER = 12u,
  DXCA_EFX_EFFECT_PITCH_SHIFTER = 13u,
  DXCA_EFX_EFFECT_DEDICATED_LFE = 14u,
  DXCA_EFX_EFFECT_DEDICATED_DIALOGUE = 15u,
};

enum DxcaEfxFilterType {
  DXCA_EFX_FILTER_NULL = 0u,
  DXCA_EFX_FILTER_LOWPASS = 1u,
  DXCA_EFX_FILTER_HIGHPASS = 2u,
  DXCA_EFX_FILTER_BANDPASS = 3u,
  DXCA_EFX_FILTER_NOTCH = 4u,
  DXCA_EFX_FILTER_LOWPASS_1P = 5u,
  DXCA_EFX_FILTER_HIGHPASS_1P = 6u,
};

enum DxcaCaptureAction {
  DXCA_CAPTURE_ACT_CONFIGURE = 1u,
  DXCA_CAPTURE_ACT_START = 2u,
  DXCA_CAPTURE_ACT_STOP = 3u,
  DXCA_CAPTURE_ACT_START_LOOPBACK = 4u,
};

enum DxcaVoiceEfxMask {
  DXCA_VEFX_DIRECT_FILTER = 1u << 0,
  DXCA_VEFX_AUX_SEND = 1u << 1,
  DXCA_VEFX_CONE = 1u << 2,
  DXCA_VEFX_DIRECTION = 1u << 3,
  DXCA_VEFX_AIR_ROOM = 1u << 4,
  DXCA_VEFX_INLINE_FILTERS = 1u << 5,
};

#define DXCA_VEFX_INLINE_FLAG_DIRECT (1u << 0)
#define DXCA_VEFX_INLINE_FLAG_INSERT_DRY_MUTE (1u << 5)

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
  DXCA_CMD_SET_GLOBAL_MODEL = 14u,
  DXCA_CMD_VOICE_SEEK = 15u,
  DXCA_CMD_EFX_EFFECT_SET = 16u,
  DXCA_CMD_EFX_FILTER_SET = 17u,
  DXCA_CMD_EFX_SLOT_SET = 18u,
  DXCA_CMD_VOICE_SET_EFX = 19u,
  DXCA_CMD_CAPTURE_CONTROL = 20u,
  DXCA_CMD_BUFFER_PATCH = 21u,
  DXCA_CMD_BATCH_BEGIN = 22u,
  DXCA_CMD_BATCH_END = 23u,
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
  DXCA_VPARAM_PAN = 1u << 11,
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
  uint32_t focusAttenMilli; /* 0 = unity (default), 1000 = muted */
  uint32_t reserved1Lo;
  uint64_t reserved1Hi;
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

typedef struct DxcaCmdBufferPatchPayload {
  uint32_t bufferId;
  uint32_t format;
  uint32_t sampleRate;
  uint32_t poolOffset;
  uint32_t dstByteOffset;
  uint32_t byteLength;
} DxcaCmdBufferPatchPayload;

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
  float pan;
  uint32_t reserved2;
} DxcaCmdVoiceParamsPayload;

#define DXCA_VBUF_FLAG_LOOP_INFINITE (1u << 0)

typedef struct DxcaCmdVoiceBufferPayload {
  uint32_t bufferId;
  uint32_t queueSeq;
  uint32_t loopStartFrame;
  uint32_t loopLengthFrames;
  uint32_t entryFlags;
  uint32_t reserved;
} DxcaCmdVoiceBufferPayload;

typedef struct DxcaCmdFlushSyncPayload {
  uint64_t syncSeq;
} DxcaCmdFlushSyncPayload;

typedef struct DxcaCmdGlobalModelPayload {
  uint32_t distanceModel;
  float dopplerFactor;
  float dopplerVelocity;
  float speedOfSound;
  uint32_t resamplerMode;
  uint32_t eaxEnabled;
} DxcaCmdGlobalModelPayload;

typedef struct DxcaCmdVoiceSeekPayload {
  uint64_t frameOffset;
  uint32_t reserved0;
  uint32_t reserved1;
} DxcaCmdVoiceSeekPayload;

typedef struct DxcaCmdEfxEffectPayload {
  uint32_t effectId;
  uint32_t effectType;
  float density;
  float diffusion;
  float gain;
  float gainHf;
  float gainLf;
  float decayTime;
  float decayHfRatio;
  float reflectionsGain;
  float reflectionsDelay;
  float lateReverbGain;
  float lateReverbDelay;
  float airAbsorptionGainHf;
  float roomRolloffFactor;
  uint32_t decayHfLimit;
} DxcaCmdEfxEffectPayload;

typedef struct DxcaCmdEfxFilterPayload {
  uint32_t filterId;
  uint32_t filterType;
  float gain;
  float gainHf;
  float gainLf;
  uint32_t reserved;
} DxcaCmdEfxFilterPayload;

typedef struct DxcaCmdEfxSlotPayload {
  uint32_t slotId;
  uint32_t effectId;
  float gain;
  uint32_t auxSendAuto;
} DxcaCmdEfxSlotPayload;

typedef struct DxcaCmdVoiceEfxPayload {
  uint32_t directFilterId;
  uint32_t auxSlotId[4];
  uint32_t auxFilterId[4];
  float direction[3];
  float coneInnerCos;
  float coneOuterCos;
  float coneOuterGain;
  float coneOuterGainHf;
  float airAbsorptionFactor;
  float roomRolloffFactor;
  uint32_t updateMask;
  uint32_t
      inlineFilterFlags; /* bit0 = direct inline LPF active, bits 1..4 = aux[0..3] inline LPF active */
  float directInlineGain;
  float directInlineGainHf;
  float auxInlineGain[4];
  float auxInlineGainHf[4];
  uint32_t reserved0;
  uint32_t reserved1;
} DxcaCmdVoiceEfxPayload;

typedef struct DxcaCmdCaptureControlPayload {
  uint32_t action;
  uint32_t sampleRate;
  uint32_t channels;
  uint32_t sampleFormat;
} DxcaCmdCaptureControlPayload;

typedef struct DxcaSharedCursorSlot {
  uint64_t completedRenderEpoch;
  uint64_t playByteOffset;
  uint64_t writeSafeByteOffset;
  uint32_t buffersProcessed;
  uint32_t voiceState;
  uint32_t underrunCount;
  uint32_t notifyEpoch;
  uint64_t reserved[3]; /* reserved[0]: odd/even Boehm seqlock published by MixerRt */
} DxcaSharedCursorSlot;

static inline int dxcaReadCursorSlotConsistent(const DxcaSharedCursorSlot* slot,
                                               DxcaSharedCursorSlot* out) {
  if (!slot || !out) {
    return 0;
  }
  for (int attempt = 0; attempt < 32; ++attempt) {
    const uint64_t s0 = __atomic_load_n(&slot->reserved[0], __ATOMIC_ACQUIRE);
    if ((s0 & 1u) != 0u) {
#if defined(__aarch64__) || defined(_M_ARM64) || defined(__arm64ec__) || defined(_M_ARM64EC)
      __asm__ __volatile__("yield");
#elif defined(__x86_64__) || defined(__i386__)
      __builtin_ia32_pause();
#endif
      continue;
    }
    const uint64_t epoch = __atomic_load_n(&slot->completedRenderEpoch, __ATOMIC_RELAXED);
    const uint64_t playOff = __atomic_load_n(&slot->playByteOffset, __ATOMIC_RELAXED);
    const uint64_t safeOff = __atomic_load_n(&slot->writeSafeByteOffset, __ATOMIC_RELAXED);
    const uint32_t processed = __atomic_load_n(&slot->buffersProcessed, __ATOMIC_RELAXED);
    const uint32_t vState = __atomic_load_n(&slot->voiceState, __ATOMIC_RELAXED);
    const uint32_t underruns = __atomic_load_n(&slot->underrunCount, __ATOMIC_RELAXED);
    const uint32_t nEpoch = __atomic_load_n(&slot->notifyEpoch, __ATOMIC_RELAXED);
    __atomic_thread_fence(__ATOMIC_ACQUIRE);
    const uint64_t s1 = __atomic_load_n(&slot->reserved[0], __ATOMIC_RELAXED);
    if (s0 == s1) {
      out->completedRenderEpoch = epoch;
      out->playByteOffset = playOff;
      out->writeSafeByteOffset = safeOff;
      out->buffersProcessed = processed;
      out->voiceState = vState;
      out->underrunCount = underruns;
      out->notifyEpoch = nEpoch;
      out->reserved[0] = s0;
      return 1;
    }
  }
  out->completedRenderEpoch = __atomic_load_n(&slot->completedRenderEpoch, __ATOMIC_ACQUIRE);
  out->playByteOffset = __atomic_load_n(&slot->playByteOffset, __ATOMIC_RELAXED);
  out->writeSafeByteOffset = __atomic_load_n(&slot->writeSafeByteOffset, __ATOMIC_RELAXED);
  out->buffersProcessed = __atomic_load_n(&slot->buffersProcessed, __ATOMIC_RELAXED);
  out->voiceState = __atomic_load_n(&slot->voiceState, __ATOMIC_RELAXED);
  out->underrunCount = __atomic_load_n(&slot->underrunCount, __ATOMIC_RELAXED);
  out->notifyEpoch = __atomic_load_n(&slot->notifyEpoch, __ATOMIC_ACQUIRE);
  return 0;
}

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
  uint32_t muteOnFocusLost;
  uint32_t bgVolumeMilli;
  int32_t midiGainCentiDb;
  uint32_t soundFontAutoEnabled;
  uint32_t btPopGuardEnabled;
  uint32_t ttsBackend;
  uint32_t coreMidiVirtualPorts;
  int32_t ttsGainCentiDb;
  uint32_t headTrackingMode;
  uint32_t hrtfProfile;
  uint32_t captureVoiceProcessing;
} DxcaRuntimeConfig;

#ifdef __cplusplus
}
#endif
