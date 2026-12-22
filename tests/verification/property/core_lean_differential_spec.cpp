// SPDX-License-Identifier: LGPL-2.1-or-later
#include "lean_oracle_client.hpp"

using namespace dxca::test::lean_diff;

int main(int argc, char** argv) {
  bool strict = false;
  if (const char* envStrict = std::getenv("DXCA_VERIFY_STRICT");
      envStrict && envStrict[0] != '\0' && std::strcmp(envStrict, "0") != 0) {
    strict = true;
  }
  std::string oraclePath;
  for (int i = 1; i < argc; ++i) {
    if (std::strcmp(argv[i], "--strict") == 0) {
      strict = true;
    } else if (oraclePath.empty() && argv[i][0] != '\0') {
      oraclePath = argv[i];
    }
  }
  if (oraclePath.empty()) {
    if (const char* env = std::getenv("DXCA_CORE_LEAN_ORACLE"); env && env[0] != '\0') {
      oraclePath = env;
    } else {
      oraclePath = "formal/lean/.lake/build/bin/dxca-core-lean-oracle";
    }
  }

  LeanOracleClient oracle;
  if (!oracle.start(oraclePath)) {
    std::fprintf(stderr,
                 "dxca-core-lean-differential-spec: oracle '%s' unavailable (%s)\n",
                 oraclePath.c_str(), strict ? "FAIL under --strict" : "skipping, exit 77");
    return strict ? 1 : 77;
  }

  SplitMix64 rng{};
  if (!checkControlRing(oracle, rng)) return 1;
  if (!checkCircularCursor(oracle, rng)) return 1;
  if (!checkEpochAndCapture(oracle, rng)) return 1;
  if (!checkWireValidate(oracle, rng)) return 1;
  if (!checkVoiceAndSwitch(oracle, rng)) return 1;
  if (!checkFrontendProtocols(oracle, rng)) return 1;
  if (!checkAssetCodecs(oracle, rng)) return 1;
  if (!checkPoolAndQueue(oracle, rng)) return 1;
  if (!checkRtRings(oracle, rng)) return 1;
  if (!checkBridgeRoundTrip(oracle, rng)) return 1;
  if (!checkUpperStateMachines(oracle, rng)) return 1;
  if (!checkIdSpace(oracle)) return 1;
  if (!checkRtPeripherals(oracle, rng)) return 1;
  if (!checkGraphAndHrir(oracle, rng)) return 1;
  if (!checkOpenAlAndDspBounds(oracle, rng)) return 1;
  if (!checkProductionBinaryMutations(oracle, rng)) return 1;
  if (!checkSemanticLoweringOracle(oracle, rng)) return 1;
  if (!checkX3dAudio(oracle, rng)) return 1;

  std::printf(
      "dxca-core-lean-differential-spec: PASS (18 suites, %llu Lean oracle queries: ControlRing, "
      "DrainStep, DirectSound Lock/Crossed, CircularCursor, EpochLifetime, CaptureRing, "
      "WireValidate, XAudio2Graph/DAG/QueueShadow, HotSwitch, WASAPI, ASIO, MidiInFifo, "
      "AssetCodecs, SharedPcmPool, RtRings/LiveMixerQueue, BridgeRoundTrip/LiveByteRing, "
      "UpperStateMachines, IdSpace, RtPeripherals, GraphAndHrir, OpenAlAndDspBounds, "
      "BinaryParserMutations[WBND/SDBK/XGSF/SMF/DXHRv1/DXH2v2], "
      "SemanticLowering[EfxSchema/EaxLowering/SpatialAndCoreAudio/PeripheralSemantics], "
      "X3DAudio[Defaults/Curves/Cones/Doppler/ITD/SpeakerRoles/InnerRadius/SlotGain/Guards])\n",
      static_cast<unsigned long long>(oracle.queryCount()));
  return 0;
}
