// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once

#include "dmusic_state.hpp"

namespace dxca::dmusic::com {

HRESULT createDmusSynthObject(IUnknown** out);
HRESULT createDmusBandObject(IUnknown** out);
HRESULT createDmusStyleObject(IUnknown** out);
HRESULT createDmusChordMapObject(IUnknown** out);
HRESULT createDmusScriptObject(IUnknown** out);

}  // namespace dxca::dmusic::com
