#pragma once

#include "wasapi_state.hpp"

namespace dxca::wasapi::detail {

HRESULT createAudioClientInstance(EDataFlow flow, REFIID iid, void** ppv);
void refreshAllRenderClients();

}  // namespace dxca::wasapi::detail
