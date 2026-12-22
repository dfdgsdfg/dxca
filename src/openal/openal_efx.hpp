// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once

#include "openal_state.hpp"

namespace dxca::openal::detail {

void pushEffectPacketLocked(ALuint eid, const EffectMeta& e);
void pushFilterPacketLocked(ALuint fid, const FilterMeta& f);
void pushSlotPacketLocked(ALuint slotId, const AuxSlotMeta& slot);

}  // namespace dxca::openal::detail
