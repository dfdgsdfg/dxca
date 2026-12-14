#pragma once

#include <span>

namespace dxca::dsp {

// Lock-free pure RT audio block mixer kernel (zero alloc, zero lock, zero exceptions).
void mixGainBlock(std::span<const float> input, std::span<float> output, float gain) noexcept;

}  // namespace dxca::dsp
