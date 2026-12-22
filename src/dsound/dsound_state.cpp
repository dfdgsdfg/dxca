// Layer 0: DirectSound global pool/session state and wire/format helpers.
#include "dsound_state.hpp"

namespace dxca::dsound::detail {

DsGlobalState gState;

bool stagePoolSlice(const void* srcBytes, uint32_t byteLength, uint32_t* outPoolOffset) {
  uint32_t poolOff = 0u;
  if (!winedxca_alloc_pcm_slice(byteLength, 16u, &poolOff)) {
    return false;
  }
  uint8_t* poolBase = winedxca_pcm_pool_base();
  if (!poolBase) {
    return false;
  }
  std::memcpy(poolBase + poolOff, srcBytes, byteLength);
  *outPoolOffset = poolOff;
  return true;
}

bool isValidWaveFormat(const WAVEFORMATEX* wfx,
                       WAVEFORMATEXTENSIBLE* outExt,
                       uint32_t* outDxcaFmt) {
  if (!wfx || !outExt || !outDxcaFmt) {
    return false;
  }
  if (!dxca::generated::frontend_math::validateWaveFormatEx(
          wfx->wFormatTag, wfx->nChannels, wfx->nSamplesPerSec, wfx->wBitsPerSample,
          wfx->nBlockAlign, wfx->nAvgBytesPerSec, wfx->cbSize, 100u, 200000u, 8u)) {
    return false;
  }

  std::memset(outExt, 0, sizeof(*outExt));
  bool isFloat = (wfx->wFormatTag == WAVE_FORMAT_IEEE_FLOAT);
  if (wfx->wFormatTag == WAVE_FORMAT_EXTENSIBLE) {
    std::memcpy(outExt, wfx, sizeof(WAVEFORMATEXTENSIBLE));
    if (IsEqualGUID(outExt->SubFormat, kSubformatIeeeFloat)) {
      isFloat = true;
    } else if (!IsEqualGUID(outExt->SubFormat, kSubformatPcm)) {
      return false;
    }
  } else {
    std::memcpy(&outExt->Format, wfx, sizeof(WAVEFORMATEX));
    outExt->Format.cbSize = 0u;
  }

  const uint32_t fmt = dxca::dsound::waveFormatToDxcaFormat(wfx->wFormatTag, wfx->nChannels,
                                                            wfx->wBitsPerSample, isFloat);
  if (fmt == 0u) {
    return false;
  }
  *outDxcaFmt = fmt;
  return true;
}

}  // namespace dxca::dsound::detail
