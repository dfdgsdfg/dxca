#include "pbt_harness.hpp"
#include "wasapi_math.hpp"

#include <cmath>
#include <cstdio>
#include <vector>

namespace {

bool check(bool cond, const char* msg) {
  if (!cond) {
    std::fprintf(stderr, "wasapi_core_spec failure: %s\n", msg);
    return false;
  }
  return true;
}

}  // namespace

int main() {
  // 1. REFERENCE_TIME <-> frame conversions across common sample rates.
  if (!check(dxca::wasapi::hnsToFrames(0, 48000u) == 0u &&
                 dxca::wasapi::hnsToFrames(-1000, 48000u) == 0u &&
                 dxca::wasapi::hnsToFrames(100000, 0u) == 0u &&
                 dxca::wasapi::hnsToFrames(100000, 48000u) == 480u &&
                 dxca::wasapi::hnsToFrames(100000, 44100u) == 441u &&
                 dxca::wasapi::hnsToFrames(10000000LL, 96000u) == 96000u &&
                 dxca::wasapi::hnsToFrames(10000000LL, 192000u) == 192000u &&
                 dxca::wasapi::hnsToFrames(1, 44100u) == 1u,
             "hnsToFrames conversion mismatch")) {
    return 1;
  }

  if (!check(dxca::wasapi::framesToHns(0u, 48000u) == 0 &&
                 dxca::wasapi::framesToHns(480u, 0u) == 0 &&
                 dxca::wasapi::framesToHns(480u, 48000u) == 100000 &&
                 dxca::wasapi::framesToHns(441u, 44100u) == 100000 &&
                 dxca::wasapi::framesToHns(96000u, 96000u) == 10000000LL &&
                 dxca::wasapi::framesToHns(192000u, 192000u) == 10000000LL,
             "framesToHns conversion mismatch")) {
    return 1;
  }

  // 2. Stereo gain & pan mapping from WASAPI ISimpleAudioVolume + IAudioStreamVolume.
  // 2b. Lean-extracted WinMM caps write bounds, XAPO out-copy clamping, and WAVEFORMATEX check.
  {
    const auto wPlan = dxca::generated::frontend_math::selectWinmmCapsWrite(4096u, 52u, 84u);
    const auto aPlan = dxca::generated::frontend_math::selectWinmmCapsWrite(64u, 52u, 84u);
    const auto badPlan = dxca::generated::frontend_math::selectWinmmCapsWrite(16u, 52u, 84u);
    if (!check(wPlan.mode == 2u && wPlan.writeBytes == 84u && aPlan.mode == 1u &&
                   aPlan.writeBytes == 52u && badPlan.mode == 0u && badPlan.writeBytes == 0u &&
                   dxca::generated::frontend_math::boundedOutCopyBytes(1024u, 24u) == 24u &&
                   dxca::generated::frontend_math::boundedOutCopyBytes(8u, 24u) == 8u &&
                   dxca::generated::frontend_math::validateWaveFormatEx(
                       1u, 2u, 48000u, 16u, 4u, 192000u, 0u, 8000u, 192000u, 8u) &&
                   dxca::generated::frontend_math::validateWaveFormatEx(
                       0xFFFEu, 6u, 48000u, 16u, 12u, 576000u, 22u, 100u, 200000u, 8u) &&
                   !dxca::generated::frontend_math::validateWaveFormatEx(
                       0xFFFEu, 6u, 48000u, 16u, 12u, 576000u, 8u, 100u, 200000u, 8u) &&
                   !dxca::generated::frontend_math::validateWaveFormatEx(
                       1u, 2u, 48000u, 16u, 8u, 384000u, 0u, 8000u, 192000u, 8u),
               "WinMM/XAPO/WAVEFORMATEX Lean-extracted validation mismatch")) {
      return 1;
    }
  }
  {
    float gain = 0.0f;
    float pan = 0.0f;
    const float equalCh[2] = {0.5f, 0.5f};
    dxca::wasapi::computeStereoGainPan(equalCh, 2u, 0.8f, true, gain, pan);
    if (!check(gain == 0.0f && pan == 0.0f, "muted gain/pan mismatch")) {
      return 1;
    }

    const float leftOnly[2] = {1.0f, 0.0f};
    dxca::wasapi::computeStereoGainPan(leftOnly, 2u, 0.75f, false, gain, pan);
    if (!check(std::fabs(gain - 0.75f) < 1e-6f && std::fabs(pan + 1.0f) < 1e-6f,
               "left-only gain/pan mismatch")) {
      return 1;
    }

    const float rightOnly[2] = {0.0f, 0.6f};
    dxca::wasapi::computeStereoGainPan(rightOnly, 2u, 1.0f, false, gain, pan);
    if (!check(std::fabs(gain - 0.6f) < 1e-6f && std::fabs(pan - 1.0f) < 1e-6f,
               "right-only gain/pan mismatch")) {
      return 1;
    }

    dxca::wasapi::computeStereoGainPan(equalCh, 2u, 1.0f, false, gain, pan);
    if (!check(std::fabs(gain - 0.5f) < 1e-6f && std::fabs(pan) < 1e-6f,
               "equal channel gain/pan mismatch")) {
      return 1;
    }
  }

  // 3. Deterministic pre-roll and drain sequence check.
  {
    dxca::wasapi::WasapiRingTracker tr{};
    tr.reset(1024u, 4u, 48000u);
    tr.onReleaseWrite(512u);
    if (!check(tr.currentPaddingFrames() == 512u && tr.availableWriteFrames() == 512u &&
                   tr.writeFramePos == 512u && tr.clockFrequencyBytesPerSec() == 192000ULL,
               "pre-roll padding mismatch")) {
      return 1;
    }
    tr.onStart(10u);
    // Stale cursor sample before startLifecycleSeq must be ignored.
    tr.observeCursor(768u * 4u, 9u, true);
    if (!check(tr.clockPositionBytes() == 0u && tr.currentPaddingFrames() == 512u,
               "stale lifecycle epoch was not ignored")) {
      return 1;
    }
    tr.observeCursor(256u * 4u, 10u, true);
    if (!check(tr.currentPaddingFrames() == 256u && tr.clockPositionBytes() == 256u * 4u,
               "drain padding mismatch")) {
      return 1;
    }
    // Underrun clamp test: cursor moves past written frames -> padding 0, full write capacity.
    tr.observeCursor(768u * 4u, 11u, true);
    if (!check(tr.currentPaddingFrames() == 0u && tr.availableWriteFrames() == 1024u &&
                   tr.writeFramePos == 768u && tr.clockPositionBytes() == 768u * 4u,
               "underrun clamp mismatch")) {
      return 1;
    }
    // Underrun-while-locked regression: writeFramePos must remain anchored to active GetBuffer lock.
    tr.onReleaseWrite(256u);  // writtenFramesTotal = 1024, writeFramePos = 0
    tr.observeCursor(256u * 4u, 12u, true, /*writeLocked=*/true);
    if (!check(tr.writeFramePos == 0u && tr.currentPaddingFrames() == 0u &&
                   tr.availableWriteFrames() == 1024u,
               "write-locked underrun shifted writeFramePos")) {
      return 1;
    }
    tr.onReleaseWrite(128u);
    if (!check(tr.writeFramePos == 384u && tr.writeFramePos == (tr.writtenFramesTotal % 1024u) &&
                   tr.currentPaddingFrames() == 128u,
               "write-locked release after underrun desynced ring")) {
      return 1;
    }
  }

  // 4. Seeded PBT over WasapiRingTracker invariants.
  constexpr uint64_t kSeed = 0x5741534150490001ULL;
  dxca::test::SplitMix64 rng(kSeed);
  dxca::test::ScenarioHits hits;
  dxca::test::TraceRecorder rec;

  for (uint32_t c = 0u; c < 400u; ++c) {
    rec.clear();
    const uint32_t bufFrames = 256u + rng.range(0u, 2048u);
    const uint32_t blockAlign = rng.coin(1u, 2u) ? 4u : 8u;
    const uint32_t sampleRate = rng.coin(1u, 2u) ? 44100u : 48000u;

    dxca::wasapi::WasapiRingTracker tracker{};
    tracker.reset(bufFrames, blockAlign, sampleRate);

    bool running = false;
    uint32_t seqCounter = 1u;
    uint32_t simPlayFrame = 0u;
    uint64_t prevClockPos = 0u;

    for (uint32_t step = 0u; step < 80u; ++step) {
      const uint32_t op = rng.range(0u, 5u);
      if (op == 0u) {
        if (!running) {
          running = true;
          ++seqCounter;
          tracker.onStart(seqCounter);
          hits.hit("start");
          rec.record(step, "start", seqCounter, 0u);
        } else {
          running = false;
          tracker.onStop();
          hits.hit("stop");
          rec.record(step, "stop", 0u, 0u);
        }
      } else if (op == 1u || op == 2u) {
        const uint32_t avail = tracker.availableWriteFrames();
        if (avail > 0u) {
          const uint32_t req = 1u + rng.range(0u, avail);
          if (tracker.writeFramePos + req > bufFrames) {
            hits.hit("write_wrap");
          } else {
            hits.hit("write_linear");
          }
          tracker.onReleaseWrite(req);
          rec.record(step, "write", req, tracker.currentPaddingFrames());
        }
      } else {
        const uint32_t adv = rng.range(0u, bufFrames / 2u);
        if (running) {
          if (simPlayFrame + adv >= bufFrames) {
            hits.hit("cursor_wrap");
          }
          const bool staleEpoch = rng.coin(1u, 10u);
          if (staleEpoch) {
            const uint32_t fakeFrame = (simPlayFrame + 33u) % bufFrames;
            tracker.observeCursor(static_cast<uint64_t>(fakeFrame) * blockAlign, seqCounter - 1u,
                                  true);
            hits.hit("stale_epoch_ignored");
          } else {
            const bool underrunExpected =
                (static_cast<uint64_t>(adv) > tracker.currentPaddingFrames());
            simPlayFrame = (simPlayFrame + adv) % bufFrames;
            tracker.observeCursor(static_cast<uint64_t>(simPlayFrame) * blockAlign, seqCounter,
                                  true);
            if (underrunExpected) {
              hits.hit("underrun_clamp");
            } else {
              hits.hit("cursor_drain");
            }
          }
        } else {
          tracker.observeCursor(static_cast<uint64_t>(simPlayFrame) * blockAlign, seqCounter,
                                false);
        }
        rec.record(step, "cursor", simPlayFrame, tracker.currentPaddingFrames());
      }

      const uint32_t padding = tracker.currentPaddingFrames();
      const uint32_t avail = tracker.availableWriteFrames();
      const uint64_t clockPos = tracker.clockPositionBytes();
      if (padding > bufFrames || padding + avail != bufFrames) {
        rec.dumpFailure(kSeed, c, step, "padding bounds invariant violated");
        return 1;
      }
      if (clockPos < prevClockPos) {
        rec.dumpFailure(kSeed, c, step, "IAudioClock position moved backwards");
        return 1;
      }
      prevClockPos = clockPos;
    }
  }

  if (!hits.requireAll({"start", "stop", "write_linear", "write_wrap", "cursor_drain",
                        "cursor_wrap", "stale_epoch_ignored", "underrun_clamp"})) {
    return 1;
  }

  // 3. Endpoint volume math & loopback endpoint-flow validation.
  {
    if (!check(
            std::fabs(dxca::wasapi::scalarToDb(0.0f) - dxca::wasapi::kEndpointMinDb) < 1e-4f &&
                std::fabs(dxca::wasapi::scalarToDb(1.0f) - dxca::wasapi::kEndpointMaxDb) < 1e-4f &&
                std::fabs(dxca::wasapi::dbToScalar(dxca::wasapi::kEndpointMinDb)) < 1e-5f &&
                std::fabs(dxca::wasapi::dbToScalar(0.0f) - 1.0f) < 1e-5f,
            "endpoint volume boundary dB/scalar mismatch")) {
      return 1;
    }
    for (float s : {0.0f, 0.05f, 0.25f, 0.5f, 0.75f, 0.9f, 1.0f}) {
      const float db = dxca::wasapi::scalarToDb(s);
      const float back = dxca::wasapi::dbToScalar(db);
      if (!check(db >= dxca::wasapi::kEndpointMinDb && db <= dxca::wasapi::kEndpointMaxDb &&
                     std::fabs(back - s) < 1e-4f,
                 "scalar<->dB round-trip mismatch")) {
        return 1;
      }
    }
    const uint32_t s0 = dxca::wasapi::scalarToVolumeStep(0.0f, dxca::wasapi::kEndpointStepCount);
    const uint32_t smax = dxca::wasapi::scalarToVolumeStep(1.0f, dxca::wasapi::kEndpointStepCount);
    const uint32_t shalf = dxca::wasapi::scalarToVolumeStep(0.5f, dxca::wasapi::kEndpointStepCount);
    if (!check(
            s0 == 0u && smax == dxca::wasapi::kEndpointStepCount - 1u &&
                shalf == (dxca::wasapi::kEndpointStepCount - 1u) / 2u &&
                std::fabs(dxca::wasapi::volumeStepToScalar(smax, dxca::wasapi::kEndpointStepCount) -
                          1.0f) < 1e-5f,
            "volume step conversion mismatch")) {
      return 1;
    }
    if (!check(
            dxca::wasapi::isValidLoopbackRequest(true, dxca::wasapi::kAudClntStreamFlagsLoopback) &&
                !dxca::wasapi::isValidLoopbackRequest(false,
                                                      dxca::wasapi::kAudClntStreamFlagsLoopback) &&
                !dxca::wasapi::isValidLoopbackRequest(true, 0u),
            "loopback flow validation mismatch")) {
      return 1;
    }
    float sx = 0.0f, sy = 0.0f, sz = 0.0f;
    dxca::wasapi::spatialObjectTypeToPosition(0x2u, sx, sy, sz);
    const float pitchOk = dxca::wasapi::computeSampleRatePitchRatio(96000.0f, 48000u);
    const float pitchBad = dxca::wasapi::computeSampleRatePitchRatio(0.0f, 48000u);
    if (!check(sx < -0.5f && sz < -0.5f && std::fabs(pitchOk - 2.0f) < 1e-5f && pitchBad == 0.0f,
               "spatial position or clock adjustment pitch mismatch")) {
      return 1;
    }
  }

  std::printf(
      "dxca-wasapi-core-spec passed (400 PBT traces, clock & wrap & endpoint invariants "
      "verified)\n");
  return 0;
}
