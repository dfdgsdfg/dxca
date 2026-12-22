#pragma once

#include "wasapi_state.hpp"

namespace dxca::wasapi::detail {

HRESULT createSpatialAudioClientInstance(REFIID iid, void** ppv);
HRESULT createSpatialAudioMetadataClientInstance(REFIID iid, void** ppv);

}  // namespace dxca::wasapi::detail
