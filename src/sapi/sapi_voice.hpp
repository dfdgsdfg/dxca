// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once

#include "sapi_state.hpp"

namespace dxca::sapi::com {

HRESULT createSpVoiceInstance(REFIID riid, void** ppv);

}  // namespace dxca::sapi::com
