// SPDX-License-Identifier: LGPL-2.1-or-later
// OpenAL buffer lifecycle, upload, and loopback PCM decoding.
#include "openal_internal.hpp"

namespace dxca::openal::detail {

bool mapAlFormat(ALenum alFmt,
                 uint32_t* outDxcaFmt,
                 uint32_t* outChannels,
                 uint32_t* outBits,
                 uint32_t* outBytesPerFrame) {
  struct Entry {
    ALenum al;
    uint32_t dxca;
  };
  static const Entry kTable[] = {
      {AL_FORMAT_MONO8, DXCA_FMT_MONO8},
      {AL_FORMAT_MONO16, DXCA_FMT_MONO16},
      {AL_FORMAT_STEREO8, DXCA_FMT_STEREO8},
      {AL_FORMAT_STEREO16, DXCA_FMT_STEREO16},
      {AL_FORMAT_MONO_FLOAT32, DXCA_FMT_MONO_F32},
      {AL_FORMAT_STEREO_FLOAT32, DXCA_FMT_STEREO_F32},
      {AL_FORMAT_QUAD8, DXCA_FMT_QUAD8},
      {AL_FORMAT_QUAD16, DXCA_FMT_QUAD16},
      {AL_FORMAT_QUAD32, DXCA_FMT_QUAD_F32},
      {AL_FORMAT_REAR8, DXCA_FMT_REAR8},
      {AL_FORMAT_REAR16, DXCA_FMT_REAR16},
      {AL_FORMAT_REAR32, DXCA_FMT_REAR_F32},
      {AL_FORMAT_51CHN8, DXCA_FMT_51CHN8},
      {AL_FORMAT_51CHN16, DXCA_FMT_51CHN16},
      {AL_FORMAT_51CHN32, DXCA_FMT_51CHN_F32},
      {AL_FORMAT_61CHN8, DXCA_FMT_61CHN8},
      {AL_FORMAT_61CHN16, DXCA_FMT_61CHN16},
      {AL_FORMAT_61CHN32, DXCA_FMT_61CHN_F32},
      {AL_FORMAT_71CHN8, DXCA_FMT_71CHN8},
      {AL_FORMAT_71CHN16, DXCA_FMT_71CHN16},
      {AL_FORMAT_71CHN32, DXCA_FMT_71CHN_F32},
  };
  for (const auto& e : kTable) {
    if (e.al == alFmt) {
      const auto spec = dxca::generated::lookupPcmFormat(e.dxca);
      if (!spec.valid) {
        return false;
      }
      if (outDxcaFmt) *outDxcaFmt = e.dxca;
      if (outChannels) *outChannels = spec.inChannels;
      if (outBits) *outBits = spec.sampleBits;
      if (outBytesPerFrame) *outBytesPerFrame = spec.inChannels * (spec.sampleBits / 8u);
      return true;
    }
  }
  return false;
}

void attachBufferRefLocked(ALuint bid) {
  if (dxca::openal::validateObjectId(bid, kOpenAlBufferBase, DXCA_OPENAL_BUFFER_COUNT) &&
      gBuffers[bid].allocated) {
    gBuffers[bid].attachedCount = dxca::openal::stepAttachRef(gBuffers[bid].attachedCount, true);
  }
}

void detachBufferRefLocked(ALuint bid) {
  if (dxca::openal::validateObjectId(bid, kOpenAlBufferBase, DXCA_OPENAL_BUFFER_COUNT) &&
      gBuffers[bid].allocated) {
    gBuffers[bid].attachedCount = dxca::openal::stepAttachRef(gBuffers[bid].attachedCount, false);
  }
}

void uploadBufferDataLocked(ALuint buffer,
                            uint32_t dxcaFmt,
                            uint32_t ch,
                            uint32_t bits,
                            uint32_t bpf,
                            const ALvoid* data,
                            ALsizei size,
                            ALsizei freq) {
  gBuffers[buffer].format = dxcaFmt;
  gBuffers[buffer].sampleRate = static_cast<uint32_t>(freq);
  gBuffers[buffer].byteSize = static_cast<uint32_t>(size);
  gBuffers[buffer].channels = ch;
  gBuffers[buffer].bits = bits;
  gBuffers[buffer].bytesPerFrame = bpf;
  gBuffers[buffer].frameCount = (bpf > 0u) ? (static_cast<uint32_t>(size) / bpf) : 0u;
  gBuffers[buffer].loopStart = 0;
  gBuffers[buffer].loopEnd = 0;

  if (gLoopbackDevice.open) {
    const uint32_t frames = gBuffers[buffer].frameCount;
    const uint32_t dstCh = std::min<uint32_t>(std::max<uint32_t>(ch, 1u), 2u);
    gBuffers[buffer].loopbackPcm.assign(static_cast<size_t>(frames) * dstCh, 0.0f);
    if (data && size > 0 && frames > 0u) {
      const auto* raw = static_cast<const uint8_t*>(data);
      for (uint32_t f = 0u; f < frames; ++f) {
        const uint8_t* framePtr = raw + static_cast<size_t>(f) * bpf;
        for (uint32_t c = 0u; c < dstCh; ++c) {
          const uint32_t sc = std::min(c, std::max<uint32_t>(1u, ch) - 1u);
          float v = 0.0f;
          if (dxca::generated::lookupPcmFormat(dxcaFmt).isFloat) {
            std::memcpy(&v, framePtr + static_cast<size_t>(sc) * sizeof(float), sizeof(float));
          } else if (bits == 8u) {
            v = (static_cast<float>(framePtr[sc]) - 128.0f) / 128.0f;
          } else if (bits == 16u) {
            int16_t s16 = 0;
            std::memcpy(&s16, framePtr + static_cast<size_t>(sc) * sizeof(int16_t), sizeof(int16_t));
            v = static_cast<float>(s16) / 32768.0f;
          }
          gBuffers[buffer].loopbackPcm[static_cast<size_t>(f) * dstCh + c] = v;
        }
      }
    }
  } else {
    gBuffers[buffer].loopbackPcm.clear();
  }

  if (isCurrentContextLoopback()) {
    return;
  }

  if (size == 0) {
    DxcaCmdBufferDataPayload p{buffer, dxcaFmt, static_cast<uint32_t>(freq), 0u, 0u, 0u};
    winedxca_submit_packet(DXCA_CMD_BUFFER_DATA, 0u, &p, sizeof(p), 1, nullptr);
    return;
  }

  uint32_t poolOffset = 0u;
  uint8_t* poolBase = winedxca_pcm_pool_base();
  if (poolBase &&
      winedxca_alloc_pcm_slice(static_cast<uint32_t>(size), 16u, &poolOffset) != 0) {
    std::memcpy(poolBase + poolOffset, data, static_cast<size_t>(size));
    DxcaCmdBufferDataPayload p{buffer,
                               dxcaFmt,
                               static_cast<uint32_t>(freq),
                               poolOffset,
                               static_cast<uint32_t>(size),
                               0u};
    winedxca_submit_packet(DXCA_CMD_BUFFER_DATA, 0u, &p, sizeof(p), 1, nullptr);
  } else {
    winedxca_upload_buffer_sync(buffer, dxcaFmt, static_cast<uint32_t>(freq), data,
                                static_cast<uint32_t>(size));
  }
}

}  // namespace dxca::openal::detail

using namespace dxca::openal::detail;

extern "C" {

void __cdecl alGenBuffers(ALsizei n, ALuint* buffers) {
  OalScopedLock oalLock;
  ALsizei avail = 0;
  for (uint32_t i = kOpenAlBufferBase; i < kOpenAlBufferEnd && avail < n; ++i) {
    if (!gBuffers[i].allocated) ++avail;
  }
  const uint32_t gv = dxca::openal::validateGenCount(n, avail, buffers != nullptr);
  if (gv == 1u) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  if (gv == 2u) {
    setAlError(AL_OUT_OF_MEMORY);
    return;
  }
  ALsizei found = 0;
  for (uint32_t i = kOpenAlBufferBase; i < kOpenAlBufferEnd && found < n; ++i) {
    if (!gBuffers[i].allocated) {
      gBuffers[i] = BufferMeta{};
      gBuffers[i].allocated = true;
      buffers[found++] = i;
    }
  }
}

void __cdecl alDeleteBuffers(ALsizei n, const ALuint* buffers) {
  const uint32_t bv = dxca::openal::validateBatchCount(n, buffers != nullptr);
  if (bv == 2u) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  if (bv == 1u) {
    return;
  }
  OalScopedLock oalLock;
  for (ALsizei i = 0; i < n; ++i) {
    const ALuint bid = buffers[i];
    const bool inRange = dxca::openal::validateObjectId(bid, kOpenAlBufferBase, DXCA_OPENAL_BUFFER_COUNT);
    const uint32_t dv = dxca::openal::validateDeleteBuffer(
        bid, kOpenAlBufferBase, DXCA_OPENAL_BUFFER_COUNT,
        inRange ? gBuffers[bid].attachedCount : 0u,
        inRange ? gBuffers[bid].allocated : false);
    if (dv == 2u) {
      setAlError(AL_INVALID_NAME);
      return;
    }
    if (dv == 3u) {
      setAlError(AL_INVALID_OPERATION);
      return;
    }
    if (bid != 0u) {
      for (ALsizei j = 0; j < i; ++j) {
        if (buffers[j] == bid) {
          setAlError(AL_INVALID_NAME);
          return;
        }
      }
    }
  }
  for (ALsizei i = 0; i < n; ++i) {
    const ALuint bid = buffers[i];
    if (bid == 0u || !gBuffers[bid].allocated) {
      continue;
    }
    gBuffers[bid] = BufferMeta{};
    if (!isCurrentContextLoopback()) {
      DxcaCmdBufferDeletePayload del{bid, 0u};
      winedxca_submit_packet(DXCA_CMD_BUFFER_DELETE, 0u, &del, sizeof(del), 1, nullptr);
    }
  }
}

ALboolean __cdecl alIsBuffer(ALuint buffer) {
  OalScopedLock oalLock;
  return (dxca::openal::validateObjectId(buffer, kOpenAlBufferBase, DXCA_OPENAL_BUFFER_COUNT) &&
          gBuffers[buffer].allocated)
             ? AL_TRUE
             : AL_FALSE;
}

void __cdecl alBufferData(ALuint buffer,
                          ALenum format,
                          const ALvoid* data,
                          ALsizei size,
                          ALsizei freq) {
  ALint unpackAlign = 0;
  {
    OalScopedLock oalLock;
    const bool inRange =
        dxca::openal::validateObjectId(buffer, kOpenAlBufferBase, DXCA_OPENAL_BUFFER_COUNT);
    const uint32_t dv = dxca::openal::validateDeleteBuffer(
        buffer, kOpenAlBufferBase, DXCA_OPENAL_BUFFER_COUNT,
        inRange ? gBuffers[buffer].attachedCount : 0u,
        inRange ? gBuffers[buffer].allocated : false);
    if (dv == 1u || dv == 2u) {
      setAlError(AL_INVALID_NAME);
      return;
    }
    if (dv == 3u) {
      setAlError(AL_INVALID_OPERATION);
      return;
    }
    unpackAlign = gBuffers[buffer].unpackBlockAlign;
  }
  if (dxca::openal::validateBufferDataArgs(size, freq, data != nullptr, true, 0u) == 1u) {
    setAlError(AL_INVALID_VALUE);
    return;
  }

  uint32_t dxcaFmt = 0u;
  uint32_t ch = 0u;
  uint32_t bits = 0u;
  uint32_t bpf = 0u;
  std::vector<int16_t> adpcmPcm;
  const ALvoid* uploadPtr = data;
  ALsizei uploadSize = size;

  if (format == AL_FORMAT_MONO_IMA4 || format == AL_FORMAT_STEREO_IMA4) {
    ch = (format == AL_FORMAT_STEREO_IMA4) ? 2u : 1u;
    const auto af = dxca::openal::validateAdpcmBlockAlign(
        false, ch, static_cast<uint32_t>(std::max<ALint>(0, unpackAlign)));
    if (!af.valid) {
      setAlError(AL_INVALID_VALUE);
      return;
    }
    dxca::xaudio2::ImaAdpcmConfig cfg{static_cast<uint16_t>(ch),
                                      static_cast<uint16_t>(af.blockAlign),
                                      static_cast<uint16_t>(af.samplesPerBlock)};
    if (size > 0 && !dxca::xaudio2::decodeImaAdpcmToS16(
                         std::span<const uint8_t>(static_cast<const uint8_t*>(data), static_cast<size_t>(size)),
                         cfg, adpcmPcm)) {
      setAlError(AL_INVALID_VALUE);
      return;
    }
    if (!dxca::openal::validateAdpcmDecodedBytes(adpcmPcm.size())) {
      setAlError(AL_OUT_OF_MEMORY);
      return;
    }
    dxcaFmt = (ch == 2u) ? DXCA_FMT_STEREO16 : DXCA_FMT_MONO16;
    bits = 16u;
    bpf = ch * 2u;
    uploadPtr = adpcmPcm.data();
    uploadSize = static_cast<ALsizei>(adpcmPcm.size() * sizeof(int16_t));
  } else if (format == AL_FORMAT_MONO_MSADPCM_SOFT || format == AL_FORMAT_STEREO_MSADPCM_SOFT) {
    ch = (format == AL_FORMAT_STEREO_MSADPCM_SOFT) ? 2u : 1u;
    const auto af = dxca::openal::validateAdpcmBlockAlign(
        true, ch, static_cast<uint32_t>(std::max<ALint>(0, unpackAlign)));
    if (!af.valid) {
      setAlError(AL_INVALID_VALUE);
      return;
    }
    dxca::xaudio2::MsAdpcmConfig cfg{static_cast<uint16_t>(ch),
                                     static_cast<uint16_t>(af.blockAlign),
                                     static_cast<uint16_t>(af.samplesPerBlock), {}};
    if (size > 0 && !dxca::xaudio2::decodeMsAdpcmToS16(
                         std::span<const uint8_t>(static_cast<const uint8_t*>(data), static_cast<size_t>(size)),
                         cfg, adpcmPcm)) {
      setAlError(AL_INVALID_VALUE);
      return;
    }
    if (!dxca::openal::validateAdpcmDecodedBytes(adpcmPcm.size())) {
      setAlError(AL_OUT_OF_MEMORY);
      return;
    }
    dxcaFmt = (ch == 2u) ? DXCA_FMT_STEREO16 : DXCA_FMT_MONO16;
    bits = 16u;
    bpf = ch * 2u;
    uploadPtr = adpcmPcm.data();
    uploadSize = static_cast<ALsizei>(adpcmPcm.size() * sizeof(int16_t));
  } else {
    const bool fmtOk = mapAlFormat(format, &dxcaFmt, &ch, &bits, &bpf);
    const uint32_t av =
        dxca::openal::validateBufferDataArgs(size, freq, data != nullptr, fmtOk, bpf);
    if (av == 2u) {
      setAlError(AL_INVALID_ENUM);
      return;
    }
    if (av == 1u) {
      setAlError(AL_INVALID_VALUE);
      return;
    }
  }

  OalScopedLock oalLock;
  if (!gBuffers[buffer].allocated) {
    setAlError(AL_INVALID_NAME);
    return;
  }
  if (gBuffers[buffer].attachedCount > 0u) {
    setAlError(AL_INVALID_OPERATION);
    return;
  }
  uploadBufferDataLocked(buffer, dxcaFmt, ch, bits, bpf, uploadPtr, uploadSize, freq);
}

void __cdecl alBufferDataStatic(ALuint buffer,
                                ALenum format,
                                ALvoid* data,
                                ALsizei len,
                                ALsizei freq) {
  alBufferData(buffer, format, data, len, freq);
}

void __cdecl alGetBufferi(ALuint buffer, ALenum param, ALint* value) {
  if (!value) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  OalScopedLock oalLock;
  if (!dxca::openal::validateObjectId(buffer, kOpenAlBufferBase, DXCA_OPENAL_BUFFER_COUNT) ||
      !gBuffers[buffer].allocated) {
    setAlError(AL_INVALID_NAME);
    return;
  }
  const BufferMeta& meta = gBuffers[buffer];
  switch (param) {
    case AL_FREQUENCY:
      *value = static_cast<ALint>(meta.sampleRate);
      break;
    case AL_BITS:
      *value = static_cast<ALint>(meta.bits);
      break;
    case AL_CHANNELS:
      *value = static_cast<ALint>(meta.channels);
      break;
    case AL_SIZE:
      *value = static_cast<ALint>(meta.byteSize);
      break;
    case AL_UNPACK_BLOCK_ALIGNMENT_SOFT:
      *value = meta.unpackBlockAlign;
      break;
    case AL_PACK_BLOCK_ALIGNMENT_SOFT:
      *value = meta.packBlockAlign;
      break;
    default:
      setAlError(AL_INVALID_ENUM);
      return;
  }
}

void __cdecl alBufferf(ALuint buffer, ALenum param, ALfloat value) {
  (void)value;
  OalScopedLock oalLock;
  if (!dxca::openal::validateObjectId(buffer, kOpenAlBufferBase, DXCA_OPENAL_BUFFER_COUNT) ||
      !gBuffers[buffer].allocated) {
    setAlError(AL_INVALID_NAME);
    return;
  }
  (void)param;
  setAlError(AL_INVALID_ENUM);
}
void __cdecl alBuffer3f(ALuint buffer, ALenum param, ALfloat v1, ALfloat v2, ALfloat v3) {
  (void)v1;
  (void)v2;
  (void)v3;
  alBufferf(buffer, param, 0.0f);
}
void __cdecl alBufferfv(ALuint buffer, ALenum param, const ALfloat* values) {
  if (!values) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  alBufferf(buffer, param, values[0]);
}

void __cdecl alBufferi(ALuint buffer, ALenum param, ALint value) {
  OalScopedLock oalLock;
  if (!dxca::openal::validateObjectId(buffer, kOpenAlBufferBase, DXCA_OPENAL_BUFFER_COUNT) ||
      !gBuffers[buffer].allocated) {
    setAlError(AL_INVALID_NAME);
    return;
  }
  BufferMeta& meta = gBuffers[buffer];
  if (param == AL_UNPACK_BLOCK_ALIGNMENT_SOFT) {
    if (value < 0) setAlError(AL_INVALID_VALUE);
    else meta.unpackBlockAlign = value;
  } else if (param == AL_PACK_BLOCK_ALIGNMENT_SOFT) {
    if (value < 0) setAlError(AL_INVALID_VALUE);
    else meta.packBlockAlign = value;
  } else {
    setAlError(AL_INVALID_ENUM);
  }
}

void __cdecl alBuffer3i(ALuint buffer, ALenum param, ALint v1, ALint v2, ALint v3) {
  (void)v1;
  (void)v2;
  (void)v3;
  OalScopedLock oalLock;
  if (!dxca::openal::validateObjectId(buffer, kOpenAlBufferBase, DXCA_OPENAL_BUFFER_COUNT) ||
      !gBuffers[buffer].allocated) {
    setAlError(AL_INVALID_NAME);
    return;
  }
  (void)param;
  setAlError(AL_INVALID_ENUM);
}

void __cdecl alBufferiv(ALuint buffer, ALenum param, const ALint* values) {
  if (!values) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  OalScopedLock oalLock;
  if (!dxca::openal::validateObjectId(buffer, kOpenAlBufferBase, DXCA_OPENAL_BUFFER_COUNT) ||
      !gBuffers[buffer].allocated) {
    setAlError(AL_INVALID_NAME);
    return;
  }
  BufferMeta& meta = gBuffers[buffer];
  if (param == AL_LOOP_POINTS_SOFT) {
    const uint32_t lv = dxca::openal::validateLoopPoints(meta.attachedCount, values[0], values[1],
                                                         meta.frameCount);
    if (lv == 1u) {
      setAlError(AL_INVALID_OPERATION);
    } else if (lv == 2u) {
      setAlError(AL_INVALID_VALUE);
    } else {
      meta.loopStart = values[0];
      meta.loopEnd = values[1];
    }
  } else {
    oalLock.unlock();
    alBufferi(buffer, param, values[0]);
    return;
  }
}

void __cdecl alGetBufferf(ALuint buffer, ALenum param, ALfloat* value) {
  (void)param;
  if (!value) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  OalScopedLock oalLock;
  if (!dxca::openal::validateObjectId(buffer, kOpenAlBufferBase, DXCA_OPENAL_BUFFER_COUNT) ||
      !gBuffers[buffer].allocated) {
    setAlError(AL_INVALID_NAME);
    return;
  }
  setAlError(AL_INVALID_ENUM);
}
void __cdecl alGetBuffer3f(ALuint buffer, ALenum param, ALfloat* v1, ALfloat* v2, ALfloat* v3) {
  (void)param;
  if (!v1 || !v2 || !v3) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  OalScopedLock oalLock;
  if (!dxca::openal::validateObjectId(buffer, kOpenAlBufferBase, DXCA_OPENAL_BUFFER_COUNT) ||
      !gBuffers[buffer].allocated) {
    setAlError(AL_INVALID_NAME);
    return;
  }
  setAlError(AL_INVALID_ENUM);
}
void __cdecl alGetBufferfv(ALuint buffer, ALenum param, ALfloat* values) {
  if (!values) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  alGetBufferf(buffer, param, values);
}
void __cdecl alGetBuffer3i(ALuint buffer, ALenum param, ALint* v1, ALint* v2, ALint* v3) {
  (void)param;
  if (!v1 || !v2 || !v3) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  OalScopedLock oalLock;
  if (!dxca::openal::validateObjectId(buffer, kOpenAlBufferBase, DXCA_OPENAL_BUFFER_COUNT) ||
      !gBuffers[buffer].allocated) {
    setAlError(AL_INVALID_NAME);
    return;
  }
  setAlError(AL_INVALID_ENUM);
}
void __cdecl alGetBufferiv(ALuint buffer, ALenum param, ALint* values) {
  if (!values) {
    setAlError(AL_INVALID_VALUE);
    return;
  }
  if (param == AL_LOOP_POINTS_SOFT) {
    OalScopedLock oalLock;
    if (!dxca::openal::validateObjectId(buffer, kOpenAlBufferBase, DXCA_OPENAL_BUFFER_COUNT) ||
        !gBuffers[buffer].allocated) {
      setAlError(AL_INVALID_NAME);
      return;
    }
    const BufferMeta& meta = gBuffers[buffer];
    values[0] = meta.loopStart;
    values[1] = (meta.loopEnd > 0) ? meta.loopEnd : static_cast<ALint>(meta.frameCount);
    return;
  }
  alGetBufferi(buffer, param, values);
}

}  // extern "C"
