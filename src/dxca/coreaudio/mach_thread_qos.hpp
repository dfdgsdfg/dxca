// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once

#include <cstdint>

namespace dxca::coreaudio {

// Apply Darwin Mach thread time-constraint / standard policy and pthread QoS class.
// No-op on non-Apple platforms.
void applyMachThreadQos(uint32_t qosClass, int32_t relativePriority, uint32_t periodUs) noexcept;

}  // namespace dxca::coreaudio
