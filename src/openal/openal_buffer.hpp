// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once

#include "openal_state.hpp"

namespace dxca::openal::detail {

void attachBufferRefLocked(ALuint bid);
void detachBufferRefLocked(ALuint bid);
void uploadBufferDataLocked(ALuint buffer,
                            uint32_t dxcaFmt,
                            uint32_t ch,
                            uint32_t bits,
                            uint32_t bpf,
                            const ALvoid* data,
                            ALsizei size,
                            ALsizei freq);

}  // namespace dxca::openal::detail
