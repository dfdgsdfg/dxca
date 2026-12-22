// Layer 0: WASAPI global state, endpoint discovery, and wave/pool helpers.
#include "wasapi_state.hpp"

namespace dxca::wasapi::detail {

bool propKeyEqual(const PROPERTYKEY& a, const PROPERTYKEY& b) noexcept {
  return a.pid == b.pid && IsEqualGUID(a.fmtid, b.fmtid) != 0;
}

LPWSTR dupCoTaskWideString(const wchar_t* src) {
  if (!src) {
    return nullptr;
  }
  const size_t len = std::wcslen(src) + 1u;
  auto* dst = static_cast<wchar_t*>(CoTaskMemAlloc(len * sizeof(wchar_t)));
  if (!dst) {
    return nullptr;
  }
  std::memcpy(dst, src, len * sizeof(wchar_t));
  return dst;
}

void utf8ToWide(const char* src, wchar_t* dst, size_t dstChars) {
  if (!dst || dstChars == 0u) {
    return;
  }
  dst[0] = L'\0';
  if (!src || !*src) {
    return;
  }
  const int written = MultiByteToWideChar(CP_UTF8, 0u, src, -1, dst, static_cast<int>(dstChars));
  if (written <= 0) {
    dst[0] = L'\0';
  }
}

void fillDefaultMixFormat(WAVEFORMATEXTENSIBLE* out) noexcept {
  std::memset(out, 0, sizeof(*out));
  out->Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE;
  out->Format.nChannels = kDefaultMixChannels;
  out->Format.nSamplesPerSec = kDefaultMixRate;
  out->Format.wBitsPerSample = 32u;
  out->Format.nBlockAlign = (kDefaultMixChannels * 32u) / 8u;
  out->Format.nAvgBytesPerSec = kDefaultMixRate * out->Format.nBlockAlign;
  out->Format.cbSize = sizeof(WAVEFORMATEXTENSIBLE) - sizeof(WAVEFORMATEX);
  out->Samples.wValidBitsPerSample = 32u;
  out->dwChannelMask = SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT;
  out->SubFormat = kSubformatIeeeFloat;
}

WAVEFORMATEX* allocMixFormatCoTask() {
  auto* wfx = static_cast<WAVEFORMATEXTENSIBLE*>(CoTaskMemAlloc(sizeof(WAVEFORMATEXTENSIBLE)));
  if (!wfx) {
    return nullptr;
  }
  fillDefaultMixFormat(wfx);
  return &wfx->Format;
}

uint32_t defaultChannelMask(uint16_t channels) noexcept {
  switch (channels) {
    case 1u:
      return SPEAKER_FRONT_CENTER;
    case 2u:
      return SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT;
    case 4u:
      return SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT | SPEAKER_BACK_LEFT | SPEAKER_BACK_RIGHT;
    case 6u:
      return SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT | SPEAKER_FRONT_CENTER |
             SPEAKER_LOW_FREQUENCY | SPEAKER_BACK_LEFT | SPEAKER_BACK_RIGHT;
    case 7u:
      return SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT | SPEAKER_FRONT_CENTER |
             SPEAKER_LOW_FREQUENCY | SPEAKER_BACK_LEFT | SPEAKER_BACK_RIGHT | SPEAKER_BACK_CENTER;
    case 8u:
      return SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT | SPEAKER_FRONT_CENTER |
             SPEAKER_LOW_FREQUENCY | SPEAKER_BACK_LEFT | SPEAKER_BACK_RIGHT |
             SPEAKER_SIDE_LEFT | SPEAKER_SIDE_RIGHT;
    default:
      return 0u;
  }
}

uint32_t mapPcmFormat(uint16_t channels, uint16_t bits, bool isFloat) noexcept {
  return dxca::generated::findPcmFormat(channels, bits, isFloat);
}

bool parseClientWaveFormat(const WAVEFORMATEX* wfx,
                           WAVEFORMATEXTENSIBLE* outExt,
                           uint32_t* outDxcaFmt) noexcept {
  if (!wfx || !outExt || !outDxcaFmt) {
    return false;
  }
  if (!dxca::generated::frontend_math::validateWaveFormatEx(
          wfx->wFormatTag, wfx->nChannels, wfx->nSamplesPerSec, wfx->wBitsPerSample,
          wfx->nBlockAlign, wfx->nAvgBytesPerSec, wfx->cbSize, 8000u, 192000u, 8u)) {
    return false;
  }

  std::memset(outExt, 0, sizeof(*outExt));
  bool isFloat = (wfx->wFormatTag == WAVE_FORMAT_IEEE_FLOAT);
  if (wfx->wFormatTag == WAVE_FORMAT_EXTENSIBLE) {
    const auto* ext = reinterpret_cast<const WAVEFORMATEXTENSIBLE*>(wfx);
    if (ext->Samples.wValidBitsPerSample > wfx->wBitsPerSample) {
      return false;
    }
    if (IsEqualGUID(ext->SubFormat, kSubformatIeeeFloat)) {
      isFloat = true;
    } else if (IsEqualGUID(ext->SubFormat, kSubformatPcm)) {
      isFloat = false;
    } else {
      return false;
    }
    *outExt = *ext;
  } else {
    outExt->Format = *wfx;
    outExt->Format.cbSize = 0u;
    outExt->Samples.wValidBitsPerSample = wfx->wBitsPerSample;
    outExt->dwChannelMask = defaultChannelMask(wfx->nChannels);
    outExt->SubFormat = isFloat ? kSubformatIeeeFloat : kSubformatPcm;
  }

  const uint32_t dxcaFmt = mapPcmFormat(wfx->nChannels, wfx->wBitsPerSample, isFloat);
  if (dxcaFmt == 0u) {
    return false;
  }
  *outDxcaFmt = dxcaFmt;
  return true;
}

uint64_t queryQpcInHns() noexcept {
  LARGE_INTEGER counter{};
  LARGE_INTEGER freq{};
  if (!QueryPerformanceCounter(&counter) || !QueryPerformanceFrequency(&freq) ||
      freq.QuadPart <= 0) {
    return 0u;
  }
  return static_cast<uint64_t>(
      dxca::wasapi::framesToHns(static_cast<uint64_t>(counter.QuadPart),
                                static_cast<uint32_t>(std::min<LONGLONG>(freq.QuadPart, 0xFFFFFFFFLL))));
}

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

WasapiGlobalState gState;

void buildEndpointList(EDataFlow flowFilter, std::vector<EndpointDesc>& out) {
  out.clear();
  auto appendFlow = [&](EDataFlow flow, const wchar_t* prefix, const char* fallbackName) {
    const uint32_t isCapture = (flow == eCapture) ? 1u : 0u;
    uint32_t found = 0u;
    for (uint32_t idx = 0u; idx < kMaxEndpointCount; ++idx) {
      char utf8Name[128]{};
      if (!winedxca_enumerate_device(isCapture, idx, utf8Name, sizeof(utf8Name)) ||
          utf8Name[0] == '\0') {
        break;
      }
      EndpointDesc desc{};
      desc.flow = flow;
      desc.index = idx;
      const size_t idCap = sizeof(desc.id) / sizeof(desc.id[0]);
      _snwprintf(desc.id, idCap - 1u, L"{0.0.%u.00000000}.{%ls-%u}", isCapture, prefix, idx);
      desc.id[idCap - 1u] = L'\0';
      utf8ToWide(utf8Name, desc.friendlyName,
                 sizeof(desc.friendlyName) / sizeof(desc.friendlyName[0]));
      out.push_back(desc);
      ++found;
    }
    if (found == 0u) {
      EndpointDesc desc{};
      desc.flow = flow;
      desc.index = 0u;
      const size_t idCap = sizeof(desc.id) / sizeof(desc.id[0]);
      _snwprintf(desc.id, idCap - 1u, L"{0.0.%u.00000000}.{%ls-0}", isCapture, prefix);
      desc.id[idCap - 1u] = L'\0';
      utf8ToWide(fallbackName, desc.friendlyName,
                 sizeof(desc.friendlyName) / sizeof(desc.friendlyName[0]));
      out.push_back(desc);
    }
  };

  if (flowFilter == eRender || flowFilter == eAll) {
    appendFlow(eRender, L"dxca-render", "dxca CoreAudio Output");
  }
  if (flowFilter == eCapture || flowFilter == eAll) {
    appendFlow(eCapture, L"dxca-capture", "dxca CoreAudio Input");
  }
}


}  // namespace dxca::wasapi::detail
