#include "dxca/dsp/rt_kernel_stub.hpp"

#include <cstddef>

namespace dxca::dsp {

void mixGainBlock(std::span<const float> input, std::span<float> output, float gain) noexcept {
  const std::size_t count = (input.size() < output.size()) ? input.size() : output.size();
  for (std::size_t i = 0; i < count; ++i) {
    output[i] += input[i] * gain;
  }
}

}  // namespace dxca::dsp
