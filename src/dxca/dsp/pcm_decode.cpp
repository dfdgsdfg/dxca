// Layer 0: RT-safe PCM layout query and decode-to-float conversion.
#include "dxca/dsp/mixer_rt.hpp"
#include "dsp_math_internal.hpp"
#include "dxca/generated/pcm_format.generated.hpp"
#include "dxca/generated/spatial_ca.generated.hpp"
#include "dxca/protocol/wire_validate.hpp"

namespace dxca::dsp {

using namespace detail;

namespace {
using FormatSpec = dxca::generated::PcmFormatEntry;

FormatSpec inspectFormat(uint32_t format) noexcept {
  return dxca::generated::lookupPcmFormat(format);
}
}  // namespace

bool computeDecodedLayout(uint32_t format,
                          uint32_t byteLength,
                          uint32_t* outChannels,
                          uint32_t* outFrames,
                          uint32_t* outBytesPerFrame) noexcept {
  const FormatSpec spec = inspectFormat(format);
  const auto layout = dxca::generated::wire::computeDecodedLayout(
      spec.valid, spec.inChannels, spec.outChannels, spec.sampleBits, byteLength);
  if (!layout.valid) {
    return false;
  }
  if (outChannels) {
    *outChannels = static_cast<uint32_t>(layout.outChannels);
  }
  if (outFrames) {
    *outFrames = static_cast<uint32_t>(layout.frames);
  }
  if (outBytesPerFrame) {
    *outBytesPerFrame = static_cast<uint32_t>(layout.inBytesPerFrame);
  }
  return true;
}

bool decodePcmToFloat(const void* srcBytes,
                      uint32_t byteLength,
                      uint32_t format,
                      float* outFloat,
                      uint32_t outFloatCap) noexcept {
  if (!srcBytes || !outFloat || byteLength == 0u) {
    return false;
  }
  const FormatSpec spec = inspectFormat(format);
  if (!spec.valid) {
    return false;
  }
  const uint32_t bps = spec.sampleBits / 8u;
  const uint32_t inBpf = spec.inChannels * bps;
  const uint32_t frames = byteLength / inBpf;
  if (outFloatCap < frames * spec.outChannels) {
    return false;
  }
  const auto* src = static_cast<const uint8_t*>(srcBytes);

  if (spec.inChannels == 1u) {
    for (uint32_t f = 0u; f < frames; ++f) {
      outFloat[f] = decodeSample(src + f * inBpf, spec.sampleBits, spec.isFloat);
    }
    return true;
  }

  if (spec.inChannels == 2u) {
    const bool isRear = (format == DXCA_FMT_REAR8 || format == DXCA_FMT_REAR16 ||
                         format == DXCA_FMT_REAR_F32);
    const float scale = isRear ? kInvSqrt2 : 1.0f;
    for (uint32_t f = 0u; f < frames; ++f) {
      const uint8_t* p = src + f * inBpf;
      outFloat[f * 2u] = decodeSample(p, spec.sampleBits, spec.isFloat) * scale;
      outFloat[f * 2u + 1u] = decodeSample(p + bps, spec.sampleBits, spec.isFloat) * scale;
    }
    return true;
  }

  // ITU-R BS.775 multichannel downmix using Lean-proven peak-safe weights (sum <= 1e9 nano).
  const auto dw = dxca::generated::spatial_ca::lookupDownmixWeights(spec.inChannels);
  const float wFront = static_cast<float>(dw.frontNano) * 1.0e-9f;
  const float wCenter = static_cast<float>(dw.centerNano) * 1.0e-9f;
  const float wLfe = static_cast<float>(dw.lfeNano) * 1.0e-9f;
  const float wRear = static_cast<float>(dw.rearNano) * 1.0e-9f;
  const float wSide = static_cast<float>(dw.sideNano) * 1.0e-9f;
  const float wBackCenter = static_cast<float>(dw.backCenterNano) * 1.0e-9f;
  for (uint32_t f = 0u; f < frames; ++f) {
    const uint8_t* p = src + f * inBpf;
    float ch[8] = {};
    for (uint32_t c = 0u; c < spec.inChannels; ++c) {
      ch[c] = decodeSample(p + c * bps, spec.sampleBits, spec.isFloat);
    }
    float outL = 0.0f;
    float outR = 0.0f;
    if (spec.inChannels == 4u) {
      // Quad: FL, FR, RL, RR
      outL = wFront * ch[0] + wRear * ch[2];
      outR = wFront * ch[1] + wRear * ch[3];
    } else if (spec.inChannels == 6u) {
      // 5.1: FL, FR, C, LFE, RL, RR
      const float shared = wCenter * ch[2] + wLfe * ch[3];
      outL = wFront * ch[0] + shared + wRear * ch[4];
      outR = wFront * ch[1] + shared + wRear * ch[5];
    } else if (spec.inChannels == 7u) {
      // 6.1: FL, FR, C, LFE, BC, SL, SR
      const float shared = wCenter * ch[2] + wLfe * ch[3] + wBackCenter * ch[4];
      outL = wFront * ch[0] + shared + wSide * ch[5];
      outR = wFront * ch[1] + shared + wSide * ch[6];
    } else {
      // 7.1: FL, FR, C, LFE, RL, RR, SL, SR
      const float shared = wCenter * ch[2] + wLfe * ch[3];
      outL = wFront * ch[0] + shared + wRear * ch[4] + wSide * ch[6];
      outR = wFront * ch[1] + shared + wRear * ch[5] + wSide * ch[7];
    }
    outFloat[f * 2u] = clampFloat(outL, -1.0f, 1.0f);
    outFloat[f * 2u + 1u] = clampFloat(outR, -1.0f, 1.0f);
  }
  return true;
}

}  // namespace dxca::dsp
