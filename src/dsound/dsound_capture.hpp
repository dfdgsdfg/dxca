#pragma once

#include "dsound_state.hpp"

namespace dxca::dsound::detail {

HRESULT createDirectSoundCaptureInstance(bool isDs8, REFIID riid, void** ppv);
HRESULT createDirectSoundCaptureInit(bool isDs8, LPCGUID lpcGuid, void** ppOut);
HRESULT createDirectSoundPrivateInstance(REFIID riid, void** ppv);

}  // namespace dxca::dsound::detail
