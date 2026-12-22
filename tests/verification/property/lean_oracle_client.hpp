// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once

#include "asio/asio_core.hpp"
#include "avrt/avrt_policy.hpp"
#include "dmusic/dmusic_core.hpp"
#include "dsound/dsound_math.hpp"
#include "dxca/coreaudio/auhal_capture_ioproc_rt.hpp"
#include "dxca/dsp/mixer_rt.hpp"
#include "dxca/id_space.h"
#include "dxca/protocol/control_ring_state.hpp"
#include "dxca/protocol/efx_ir.hpp"
#include "dxca/protocol/frontend_protocol_state.hpp"
#include "dxca/protocol/wire_validate.hpp"
#include "dxca/generated/peripheral_sem.generated.hpp"
#include "dxca/generated/spatial_ca.generated.hpp"
#include "dxca/runtime/hrir_loader.hpp"
#include "dxca/tracing.hpp"
#include "openal/openal_math.hpp"
#include "sapi/sapi_core.hpp"
#include "wasapi/wasapi_math.hpp"
#include "xact/xact_core.hpp"
#include "xaudio2/xaudio2_math.hpp"

#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <memory>
#include <sstream>
#include <string>
#include <vector>


namespace dxca::test::lean_diff {

struct SplitMix64 {
  uint64_t state = 0x9E3779B97F4A7C15ULL;
  uint64_t next() noexcept {
    uint64_t z = (state += 0x9E3779B97F4A7C15ULL);
    z = (z ^ (z >> 30u)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27u)) * 0x94D049BB133111EBULL;
    return z ^ (z >> 31u);
  }
  uint32_t range(uint32_t lo, uint32_t hi) noexcept {
    if (hi <= lo) return lo;
    return lo + static_cast<uint32_t>(next() % (static_cast<uint64_t>(hi - lo) + 1ULL));
  }
};

class LeanOracleClient {
 public:
  bool start(const std::string& binPath);
  ~LeanOracleClient();

  std::string query(const std::string& cmd);
  uint64_t queryCount() const noexcept { return queryCount_; }
  void stop();

 private:
  pid_t pid_ = -1;
  std::FILE* in_ = nullptr;
  std::FILE* out_ = nullptr;
  uint64_t queryCount_ = 0u;
};

bool expectEq(const char* tag, const std::string& cppOut, const std::string& leanOut);

std::string fmtCtrl(bool ok, const dxca::protocol::ControlRingModel& m);
std::string fmtCur(bool ok, const dxca::protocol::CircularCursorModel& m);
std::string fmtEp(bool ok, const dxca::protocol::EpochLifetimeModel& m);
std::string fmtCap(bool ok, const dxca::protocol::CaptureRingModel& m);
std::string fmtXa2(bool ok, const dxca::protocol::XAudio2GraphModel& m);
std::string fmtHs(bool ok, const dxca::protocol::HotSwitchModel& m);
std::string fmtWasapi(bool ok, const dxca::protocol::WasapiEventRingModel& m);
std::string fmtAsio(bool ok, const dxca::protocol::AsioPumpModel& m);
std::string fmtMidi(bool ok, const dxca::protocol::MidiInFifoModel& m);

// Layer 1 suites (core runtime & bridge)
bool checkControlRing(LeanOracleClient& oracle, SplitMix64& rng);
bool checkCircularCursor(LeanOracleClient& oracle, SplitMix64& rng);
bool checkEpochAndCapture(LeanOracleClient& oracle, SplitMix64& rng);
bool checkWireValidate(LeanOracleClient& oracle, SplitMix64& rng);
bool checkVoiceAndSwitch(LeanOracleClient& oracle, SplitMix64& rng);
bool checkPoolAndQueue(LeanOracleClient& oracle, SplitMix64& rng);
bool checkRtRings(LeanOracleClient& oracle, SplitMix64& rng);
bool checkBridgeRoundTrip(LeanOracleClient& oracle, SplitMix64& rng);
bool checkIdSpace(LeanOracleClient& oracle);
bool checkRtPeripherals(LeanOracleClient& oracle, SplitMix64& rng);
bool checkGraphAndHrir(LeanOracleClient& oracle, SplitMix64& rng);

// Layer 1 suites (frontends & codecs)
bool checkFrontendProtocols(LeanOracleClient& oracle, SplitMix64& rng);
bool checkAssetCodecs(LeanOracleClient& oracle, SplitMix64& rng);
bool checkUpperStateMachines(LeanOracleClient& oracle, SplitMix64& rng);
bool checkOpenAlAndDspBounds(LeanOracleClient& oracle, SplitMix64& rng);

// Layer 1 suite (binary parser mutations)
bool checkProductionBinaryMutations(LeanOracleClient& oracle, SplitMix64& rng);

// Layer 1 suites (semantic lowering & X3DAudio)
bool checkSemanticLoweringOracle(LeanOracleClient& oracle, SplitMix64& rng);
bool checkX3dAudio(LeanOracleClient& oracle, SplitMix64& rng);

}  // namespace dxca::test::lean_diff
