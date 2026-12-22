#pragma once

#include "wasapi_state.hpp"

namespace dxca::wasapi::detail {

HRESULT createAudioSessionManagerInstance(REFIID iid, void** ppv);
HRESULT createAudioEndpointVolumeInstance(EDataFlow flow, REFIID iid, void** ppv);
HRESULT createAudioMeterInformationInstance(EDataFlow flow, REFIID iid, void** ppv);
HRESULT createPolicyConfigInstance(REFIID iid, void** ppv);

}  // namespace dxca::wasapi::detail
