// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once

#include "openal_state.hpp"

namespace dxca::openal::detail {

void pushSourceParams(ALuint sid, const SourceMeta& s, uint32_t mask);
float angleDegToCos(float deg);
void pushSourceEfxLocked(ALuint sid, const SourceMeta& s, uint32_t updateMask);
void detachSourceAllBuffersLocked(SourceMeta& src);
uint32_t computeProcessedCountLocked(ALuint sid, const SourceMeta& src);
ALenum querySourceStateLocked(ALuint sid, const SourceMeta& src);
uint64_t querySourcePlayBytesLocked(ALuint sid, const SourceMeta& src);
void releaseSourceUnixVoiceLocked(ALuint sid, SourceMeta& s);
ALuint currentSourceBufferIdLocked(const SourceMeta& src);

}  // namespace dxca::openal::detail
