// SPDX-License-Identifier: LGPL-2.1-or-later
#include "asio_core.hpp"
#include "avrt_policy.hpp"
#include "coreaudio/coremidi_input.hpp"
#include "protocol/frontend_protocol_state.hpp"
#include "pbt_harness.hpp"
#include "wasapi_math.hpp"
#include "xaudio2_math.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <deque>
#include <limits>
#include <vector>

namespace {

bool checkWasapiProps(dxca::test::SplitMix64& rng, dxca::test::ScenarioHits& hits) {
  for (uint32_t c = 0u; c < 512u; ++c) {
    dxca::wasapi::WasapiRingTracker tracker;
    const uint32_t bufFrames = 64u * (1u + rng.range(0u, 16u));
    const uint32_t blockAlign = 4u * (1u + rng.range(0u, 2u));
    const uint32_t sampleRate = 48000u;
    tracker.reset(bufFrames, blockAlign, sampleRate);

    uint64_t rawByteOffset = 0u;
    uint32_t epoch = 0u;
    bool running = false;
    uint64_t prevClockPos = 0u;

    for (uint32_t step = 0u; step < 32u; ++step) {
      const uint32_t op = rng.range(0u, 6u);
      switch (op) {
        case 0u:
          if (!running) {
            running = true;
            ++epoch;
            tracker.onStart(epoch);
            hits.hit("wasapi_start");
          }
          break;
        case 1u:
          if (running) {
            running = false;
            tracker.onStop();
            hits.hit("wasapi_stop");
          }
          break;
        case 2u:
          if (!running) {
            tracker.rewind();
            rawByteOffset = 0u;
            prevClockPos = 0u;
            hits.hit("wasapi_rewind");
          }
          break;
        case 3u: {
          const uint32_t avail = tracker.availableWriteFrames();
          if (avail > 0u) {
            const uint32_t wr = rng.range(1u, avail + 1u);
            tracker.onReleaseWrite(wr);
            hits.hit("wasapi_write");
          }
          break;
        }
        case 4u: {
          const uint32_t advFrames = rng.range(1u, bufFrames / 2u + 1u);
          rawByteOffset += static_cast<uint64_t>(advFrames) * blockAlign;
          const uint32_t obsEpoch = (epoch > 0u && rng.coin(1u, 5u)) ? (epoch - 1u) : epoch;
          if (obsEpoch < epoch) {
            hits.hit("wasapi_stale_epoch");
          }
          tracker.observeCursor(rawByteOffset, obsEpoch, running);
          if (advFrames >= bufFrames / 4u) {
            hits.hit("wasapi_cursor_wrap");
          }
          break;
        }
        default: {
          const uint32_t stepCount = 65u;
          const float scalar = static_cast<float>(rng.range(0u, 101u)) / 100.0f;
          const float db = dxca::wasapi::scalarToDb(scalar);
          const float rt = dxca::wasapi::dbToScalar(db);
          if (!std::isfinite(db) || !std::isfinite(rt) || rt < -1e-5f || rt > 1.0001f) {
            std::fprintf(stderr, "WASAPI dB/scalar bounds failed\n");
            return false;
          }
          const uint32_t vstep = dxca::wasapi::scalarToVolumeStep(scalar, stepCount);
          const float vback = dxca::wasapi::volumeStepToScalar(vstep, stepCount);
          if (vstep >= stepCount || !std::isfinite(vback) || vback < 0.0f || vback > 1.0f) {
            std::fprintf(stderr, "WASAPI volume step bounds failed\n");
            return false;
          }
          const int64_t hns = dxca::wasapi::framesToHns(rng.range(0u, 48000u), sampleRate);
          const uint32_t frames = dxca::wasapi::hnsToFrames(hns, sampleRate);
          if (hns < 0 || frames > 48001u) {
            std::fprintf(stderr, "WASAPI hns/frames bounds failed\n");
            return false;
          }
          std::array<float, 2> chv{scalar, 1.0f - scalar};
          float g = 0.0f;
          float p = 0.0f;
          dxca::wasapi::computeStereoGainPan(chv.data(), 2u, scalar, rng.coin(1u, 3u), g, p);
          if (!std::isfinite(g) || !std::isfinite(p) || g < 0.0f || g > 1.0f || p < -1.0f ||
              p > 1.0f) {
            std::fprintf(stderr, "WASAPI stereo gain/pan bounds failed\n");
            return false;
          }
          const float pitch = dxca::wasapi::computeSampleRatePitchRatio(
              static_cast<float>(22050u + rng.range(0u, 74000u)), sampleRate);
          if (!std::isfinite(pitch) || pitch < 0.0625f || pitch > 16.0f) {
            std::fprintf(stderr, "WASAPI pitch bounds failed\n");
            return false;
          }
          float sx = 0.0f, sy = 0.0f, sz = 0.0f;
          dxca::wasapi::spatialObjectTypeToPosition(1u << rng.range(1u, 14u), sx, sy, sz);
          if (!std::isfinite(sx) || !std::isfinite(sy) || !std::isfinite(sz)) {
            std::fprintf(stderr, "WASAPI spatial position non-finite\n");
            return false;
          }
          break;
        }
      }

      const uint32_t padding = tracker.currentPaddingFrames();
      const uint32_t avail = tracker.availableWriteFrames();
      if (padding > bufFrames || padding + avail != bufFrames) {
        std::fprintf(stderr, "WASAPI padding invariant failed: pad=%u avail=%u buf=%u\n", padding,
                     avail, bufFrames);
        return false;
      }
      const uint64_t clockPos = tracker.clockPositionBytes();
      if (clockPos < prevClockPos) {
        std::fprintf(stderr, "WASAPI clock position regressed: %llu < %llu\n",
                     static_cast<unsigned long long>(clockPos),
                     static_cast<unsigned long long>(prevClockPos));
        return false;
      }
      prevClockPos = clockPos;
    }
  }
  return true;
}

bool checkXAudio2Props(dxca::test::SplitMix64& rng, dxca::test::ScenarioHits& hits) {
  for (uint32_t c = 0u; c < 512u; ++c) {
    // 1. Randomized MS-ADPCM / IMA-ADPCM decoding safety.
    const uint16_t ch = rng.coin(1u, 16u) ? 0u : (rng.coin(1u, 2u) ? 1u : 2u);
    const uint16_t ba =
        rng.coin(1u, 16u)
            ? 2u
            : static_cast<uint16_t>(std::max<uint16_t>(1u, ch) * 7u + rng.range(0u, 128u));
    const uint32_t byteLen = rng.range(0u, 320u);
    std::vector<uint8_t> raw(byteLen);
    for (uint8_t& b : raw) {
      b = static_cast<uint8_t>(rng.nextU64() & 0xFFu);
    }
    dxca::xaudio2::MsAdpcmConfig msCfg{ch, ba, 0u, {}};
    std::vector<int16_t> outMs;
    const bool msOk = dxca::xaudio2::decodeMsAdpcmToS16(raw, msCfg, outMs);
    if (msOk) {
      hits.hit("xa2_ms_adpcm");
    } else {
      hits.hit("xa2_ms_adpcm_reject");
    }

    dxca::xaudio2::ImaAdpcmConfig imaCfg{ch, ba, 0u};
    std::vector<int16_t> outIma;
    const bool imaOk = dxca::xaudio2::decodeImaAdpcmToS16(raw, imaCfg, outIma);
    if (imaOk) {
      hits.hit("xa2_ima_adpcm");
    } else {
      hits.hit("xa2_ima_adpcm_reject");
    }

    // 2. X3DAudio + EFX/XAPOFX parameter lowering finiteness under arbitrary values.
    dxca::xaudio2::X3dHandleState x3d{};
    dxca::xaudio2::x3dAudioInit(0x3u, 343.5f, x3d);
    dxca::xaudio2::X3dListenerDesc lst{};
    dxca::xaudio2::X3dEmitterDesc em{};
    em.position = {
        static_cast<float>(static_cast<int32_t>(rng.range(0u, 200u)) - 100) * 0.25f,
        static_cast<float>(static_cast<int32_t>(rng.range(0u, 200u)) - 100) * 0.25f,
        static_cast<float>(static_cast<int32_t>(rng.range(0u, 200u)) - 100) * 0.25f,
    };
    const uint16_t x3dCh = (ch == 0u) ? 1u : ch;
    em.channelCount = x3dCh;
    std::array<float, 2> azimuths{0.0f, 3.1415926f};
    em.channelAzimuths = azimuths.data();
    std::array<float, 4> mtx{};
    std::array<float, 4> dly{};
    dxca::xaudio2::X3dSettingsOut x3dOut{};
    x3dOut.matrixCoefficients = mtx.data();
    x3dOut.delayTimes = dly.data();
    x3dOut.srcChannelCount = x3dCh;
    x3dOut.dstChannelCount = 2u;
    dxca::xaudio2::x3dAudioCalculate(
        x3d, lst, em,
        dxca::xaudio2::kX3dCalculateMatrix | dxca::xaudio2::kX3dCalculateLpfDirect |
            dxca::xaudio2::kX3dCalculateReverb | dxca::xaudio2::kX3dCalculateDoppler,
        x3dOut);
    for (size_t i = 0u; i < ch * 2u; ++i) {
      if (!std::isfinite(mtx[i]) || mtx[i] < 0.0f) {
        std::fprintf(stderr, "X3DAudio matrix non-finite or negative\n");
        return false;
      }
    }
    if (!std::isfinite(x3dOut.lpfDirectCoefficient) || !std::isfinite(x3dOut.dopplerFactor)) {
      std::fprintf(stderr, "X3DAudio scalar coeff non-finite\n");
      return false;
    }
    hits.hit("xa2_x3d");

    dxca::xaudio2::DxcaXAudio2FxReverbParams rev{};
    rev.decayTime = rng.coin(1u, 10u) ? 500.0f : static_cast<float>(rng.range(1u, 200u)) * 0.1f;
    rev.density = static_cast<float>(rng.range(0u, 150u));
    rev.wetDryMix = static_cast<float>(rng.range(0u, 150u));
    rev.roomFilterMain = rng.coin(1u, 8u) ? std::numeric_limits<float>::quiet_NaN() : -6.0f;
    const auto rEfx = dxca::xaudio2::reverbParamsToEfx(rev);
    if (!std::isfinite(rEfx.density) || !std::isfinite(rEfx.gain) || rEfx.decayTime < 0.1f ||
        rEfx.decayTime > 20.0f) {
      std::fprintf(stderr, "XAudio2 reverb lowering violated bounds\n");
      return false;
    }

    const auto fEfx = dxca::xaudio2::filterParamsToEfx(
        static_cast<dxca::xaudio2::XaFilterType>(rng.range(0u, 6u)),
        static_cast<float>(rng.range(0u, 200u)) * 0.01f,
        static_cast<float>(rng.range(0u, 200u)) * 0.02f);
    if (!std::isfinite(fEfx.gainHf) || !std::isfinite(fEfx.gainLf)) {
      std::fprintf(stderr, "XAudio2 filter lowering non-finite\n");
      return false;
    }

    dxca::xaudio2::DxcaFxEqParams eq{};
    eq.gain0 = rng.coin(1u, 5u) ? std::numeric_limits<float>::infinity() : 1.5f;
    dxca::xaudio2::DxcaFxEchoParams echo{};
    echo.delay = static_cast<float>(rng.range(0u, 4000u));
    dxca::xaudio2::DxcaFxLimiterParams lim{};
    lim.release = rng.range(0u, 100u);
    lim.loudness = rng.range(0u, 3000u);
    dxca::xaudio2::DxcaFxReverbSimpleParams rsimple{};
    rsimple.diffusion = static_cast<float>(rng.range(0u, 200u)) * 0.01f;
    rsimple.roomSize = static_cast<float>(rng.range(0u, 200u)) * 0.01f;

    const auto eqMap = dxca::xaudio2::fxEqParamsToEfx(eq);
    const auto echoMap = dxca::xaudio2::fxEchoParamsToEfx(echo);
    const auto limMap = dxca::xaudio2::fxLimiterParamsToEfx(lim);
    const auto simpMap = dxca::xaudio2::fxReverbSimpleToEfx(rsimple);
    if (!std::isfinite(eqMap.effect.gainLf) || !std::isfinite(echoMap.wetGain) ||
        !std::isfinite(limMap.effect.gain) || !std::isfinite(simpMap.effect.decayTime)) {
      std::fprintf(stderr, "XAPOFX lowering non-finite\n");
      return false;
    }
    hits.hit("xa2_fx_lower");
  }
  return true;
}

bool checkAsioAvrtProps(dxca::test::SplitMix64& rng, dxca::test::ScenarioHits& hits) {
  static constexpr std::array<double, 6> kRates{44100.0, 48000.0, 88200.0,
                                                96000.0, 22050.0, 192000.0};
  static constexpr std::array<const char*, 5> kTasks{"Pro Audio", "pro audio", "Audio", "Games",
                                                     "UnknownTask"};

  for (uint32_t c = 0u; c < 512u; ++c) {
    const uint64_t val64 = rng.nextU64();
    const auto sp = dxca::asio::encodeSplit64(val64);
    if (dxca::asio::decodeSplit64(sp) != val64) {
      std::fprintf(stderr, "ASIO Split64 round-trip failed\n");
      return false;
    }

    const long rawReq = static_cast<long>(static_cast<int32_t>(rng.range(0u, 4096u)) - 256);
    const long clamped = dxca::asio::clampBufferFrames(rawReq);
    if (clamped < dxca::asio::kMinBufferFrames || clamped > dxca::asio::kMaxBufferFrames ||
        (clamped % dxca::asio::kBufferGranularity) != 0) {
      std::fprintf(stderr, "ASIO clampBufferFrames out of bounds: %ld\n", clamped);
      return false;
    }
    long inLat = 0;
    long outLat = 0;
    dxca::asio::computeLatencies(clamped, &inLat, &outLat);
    if (inLat != clamped || outLat != clamped * 2) {
      std::fprintf(stderr, "ASIO computeLatencies mismatch\n");
      return false;
    }

    const double rate = kRates[rng.range(0u, static_cast<uint32_t>(kRates.size()))];
    const bool sup = dxca::asio::isSupportedSampleRate(rate);
    if (sup != (rate == 44100.0 || rate == 48000.0 || rate == 88200.0 || rate == 96000.0)) {
      std::fprintf(stderr, "ASIO rate support mismatch for %.1f\n", rate);
      return false;
    }

    constexpr uint32_t kFrames = 64u;
    std::array<int32_t, kFrames> ch0{};
    std::array<int32_t, kFrames> ch1{};
    std::array<float, kFrames * 2u> inter{};
    std::array<int32_t, kFrames> dec0{};
    std::array<int32_t, kFrames> dec1{};
    for (uint32_t i = 0u; i < kFrames; ++i) {
      ch0[i] = static_cast<int32_t>((rng.nextU64() & 0x7FFFFFFFu)) - 0x40000000;
      ch1[i] = static_cast<int32_t>((rng.nextU64() & 0x7FFFFFFFu)) - 0x40000000;
    }
    dxca::asio::interleaveOutputPlanarInt32ToFloat32(
        ch0.data(), rng.coin(1u, 10u) ? nullptr : ch1.data(), inter.data(), kFrames);
    dxca::asio::deinterleaveFloat32ToPlanarInt32(inter.data(), dec0.data(), dec1.data(), kFrames);
    for (uint32_t i = 0u; i < kFrames; ++i) {
      if (std::abs(static_cast<int64_t>(dec0[i]) - static_cast<int64_t>(ch0[i])) > 512) {
        std::fprintf(stderr, "ASIO Int32LSB<->float32 error too high at %u\n", i);
        return false;
      }
    }
    hits.hit("asio_roundtrip");

    // AVRT policy invariants
    dxca::avrt::AvrtTaskProfile prof{};
    const char* taskName = kTasks[rng.range(0u, static_cast<uint32_t>(kTasks.size()))];
    const bool found = dxca::avrt::lookupAvrtTask(taskName, prof);
    if (!found) {
      hits.hit("avrt_unknown_reject");
    } else {
      dxca::avrt::AvrtTaskProfile adjLow{};
      dxca::avrt::AvrtTaskProfile adjCrit{};
      if (!dxca::avrt::resolveAvrtPriority(prof, -2, adjLow) ||
          !dxca::avrt::resolveAvrtPriority(prof, 2, adjCrit)) {
        std::fprintf(stderr, "AVRT resolve valid priority failed\n");
        return false;
      }
      if (adjCrit.winThreadPriority < adjLow.winThreadPriority) {
        std::fprintf(stderr, "AVRT priority monotonicity failed\n");
        return false;
      }
      dxca::avrt::AvrtTaskProfile invalid{};
      if (dxca::avrt::resolveAvrtPriority(prof, 3, invalid) ||
          dxca::avrt::resolveAvrtPriority(prof, -3, invalid)) {
        std::fprintf(stderr, "AVRT accepted out-of-range priority\n");
        return false;
      }
      hits.hit("avrt_valid_task");
    }
  }
  return true;
}

bool checkCoreMidiInProps(dxca::test::SplitMix64& rng, dxca::test::ScenarioHits& hits) {
  for (uint32_t c = 0u; c < 64u; ++c) {
    dxca::coreaudio::CoreMidiInput midi;
    if (!midi.open(0u, true)) {
      std::fprintf(stderr, "CoreMidiInput virtual fallback open failed\n");
      return false;
    }
    bool started = false;
    std::deque<uint32_t> modelQueue;  // tracks shortMsg or sentinel 0xFFFFFFFFu for SysEx
    uint32_t nextNote = 0x903C7Fu;

    for (uint32_t step = 0u; step < 160u; ++step) {
      const uint32_t op = rng.range(0u, 6u);
      if (op == 0u) {
        midi.start();
        started = true;
      } else if (op == 1u) {
        midi.stop();
        started = false;
      } else if (op == 2u) {
        midi.reset();
        started = false;
        modelQueue.clear();
        hits.hit("coremidi_reset");
      } else if (op == 3u) {
        const uint32_t burst = rng.coin(1u, 3u) ? 600u : 8u;
        for (uint32_t b = 0u; b < burst; ++b) {
          const bool useSysEx = rng.coin(1u, 6u);
          const std::array<uint8_t, 5> sysex{0xF0u, 0x7Eu, 0x7Fu, 0x06u, 0xF7u};
          const uint32_t msg = nextNote++;
          const bool ok = useSysEx ? midi.injectTestEvent(0u, sysex.data(), 5u)
                                   : midi.injectTestEvent(msg, nullptr, 0u);
          if (ok != started) {
            std::fprintf(stderr, "CoreMidiInput inject started mismatch\n");
            return false;
          }
          if (started) {
            if (modelQueue.size() >= 1024u) {
              modelQueue.pop_front();
              hits.hit("coremidi_drop_oldest");
            }
            modelQueue.push_back(useSysEx ? 0xFFFFFFFFu : msg);
          } else {
            hits.hit("coremidi_reject_stopped");
          }
        }
      } else {
        DxcaMidiInEvent ev{};
        const bool ok = midi.pollEvent(&ev);
        const bool exp = started && !modelQueue.empty();
        if (ok != exp) {
          std::fprintf(stderr, "CoreMidiInput poll availability mismatch\n");
          return false;
        }
        if (ok) {
          const uint32_t expected = modelQueue.front();
          modelQueue.pop_front();
          if (expected == 0xFFFFFFFFu) {
            if (ev.isSysEx != 1u || ev.dataBytes != 5u) {
              std::fprintf(stderr, "CoreMidiInput SysEx FIFO mismatch\n");
              return false;
            }
          } else if (ev.isSysEx != 0u || ev.shortMsg != expected) {
            std::fprintf(stderr, "CoreMidiInput short FIFO mismatch\n");
            return false;
          }
          hits.hit("coremidi_poll");
        }
      }
    }
    midi.close();
  }
  return true;
}

bool checkProtocolModels(dxca::test::SplitMix64& rng, dxca::test::ScenarioHits& hits) {
  for (uint32_t c = 0u; c < 512u; ++c) {
    dxca::protocol::CaptureRingModel cap;
    cap.capacity = 4u;
    cap.maxWrite = 256u;

    dxca::protocol::HotSwitchModel hs;
    hs.maxSwitches = 64u;

    dxca::protocol::WasapiEventRingModel wasapi;
    wasapi.bufferFrames = 2u;
    wasapi.maxTotal = 64u;

    dxca::protocol::AsioPumpModel asio;
    asio.maxSwitches = 64u;

    dxca::protocol::MidiInFifoModel midi;
    midi.maxQueue = 2u;
    midi.maxEvents = 64u;

    dxca::protocol::XAudio2GraphModel xa2;
    xa2.maxQueue = 4u;
    xa2.maxProcessed = 64u;

    for (uint32_t s = 0u; s < 48u; ++s) {
      if (rng.coin(1u, 2u)) {
        cap.produceChunk(rng.range(1u, 5u));
      } else {
        cap.consumeChunk(rng.range(1u, 4u));
      }
      if (!cap.readerNotAheadOfWriter() || !cap.noCaptureRingOverflow()) {
        std::fprintf(stderr, "CaptureRingModel invariant failed\n");
        return false;
      }
      if (cap.overrunCount > 0u) hits.hit("proto_capture_overrun");

      switch (rng.range(0u, 7u)) {
        case 0u:
          hs.enterCallback();
          break;
        case 1u:
          hs.exitCallback();
          break;
        case 2u:
          hs.requestSwitch(44100u);
          break;
        case 3u:
          hs.requestSwitch(96000u);
          break;
        case 4u:
          hs.requestSwitch(48000u);
          break;
        case 5u:
          hs.pauseForSwitch();
          break;
        default:
          hs.completeSwitchBarrier();
          break;
      }
      if (!hs.noStaleRateMix()) {
        std::fprintf(stderr, "HotSwitchModel invariant failed\n");
        return false;
      }
      if (hs.reconfigCount > 0u) hits.hit("proto_hotswitch_barrier");

      switch (rng.range(0u, 6u)) {
        case 0u:
          wasapi.startStream();
          break;
        case 1u:
          wasapi.stopStream();
          break;
        case 2u:
          wasapi.rewindStream();
          break;
        case 3u:
          wasapi.writeFrames();
          break;
        case 4u:
          wasapi.advancePlay();
          break;
        default:
          wasapi.consumeEvent();
          break;
      }
      if (!wasapi.paddingBounded()) {
        std::fprintf(stderr, "WasapiEventRingModel invariant failed\n");
        return false;
      }
      if (wasapi.written >= wasapi.played &&
          (wasapi.written - wasapi.played) == wasapi.bufferFrames) {
        hits.hit("proto_wasapi_full");
      }

      switch (rng.range(0u, 7u)) {
        case 0u:
          asio.createBuffers();
          break;
        case 1u:
          asio.startPump();
          break;
        case 2u:
          asio.beginBufferSwitch();
          break;
        case 3u:
          asio.endBufferSwitch();
          break;
        case 4u:
          asio.stopPump();
          break;
        case 5u:
          asio.disposeBuffers();
          break;
        default:
          asio.finishDispose();
          break;
      }
      if (!asio.noUseDuringDispose() || !asio.noBufferSwitchRace()) {
        std::fprintf(stderr, "AsioPumpModel invariant failed\n");
        return false;
      }
      if (asio.switchesCompleted > 0u) hits.hit("proto_asio_switch");

      switch (rng.range(0u, 7u)) {
        case 0u:
          midi.startMidi();
          break;
        case 1u:
          midi.stopMidi();
          break;
        case 2u:
          midi.resetMidi();
          break;
        case 3u:
          midi.ingestShort();
          break;
        case 4u:
          midi.ingestSysExStart();
          break;
        case 5u:
          midi.ingestSysExEnd();
          break;
        default:
          midi.pollEvent();
          break;
      }
      if (!midi.queueBounded()) {
        std::fprintf(stderr, "MidiInFifoModel invariant failed\n");
        return false;
      }
      if (midi.droppedCount > 0u) hits.hit("proto_midi_drop");

      switch (rng.range(0u, 7u)) {
        case 0u:
          xa2.submitBuffer();
          break;
        case 1u:
          xa2.flushBuffers();
          break;
        case 2u:
          xa2.routeToSubmix();
          break;
        case 3u:
          xa2.routeToMaster();
          break;
        case 4u:
          xa2.processTick();
          break;
        case 5u:
          if (!xa2.destroySubmix() && xa2.submixState == dxca::protocol::Xa2VoiceState::Active) {
            hits.hit("proto_xa2_reject_submix");
          }
          break;
        default:
          xa2.destroySource();
          break;
      }
      if (!xa2.noDanglingSendTarget() || !xa2.queueDepthBounded()) {
        std::fprintf(stderr, "XAudio2GraphModel invariant failed\n");
        return false;
      }
    }
  }
  return true;
}

}  // namespace

int main() {
  dxca::test::SplitMix64 rng(0x46524F4E54323032ull);
  dxca::test::ScenarioHits hits;

  if (!checkWasapiProps(rng, hits) || !checkXAudio2Props(rng, hits) ||
      !checkAsioAvrtProps(rng, hits) || !checkCoreMidiInProps(rng, hits) ||
      !checkProtocolModels(rng, hits)) {
    return 1;
  }

  if (!hits.requireAll({
          "wasapi_start",
          "wasapi_stop",
          "wasapi_rewind",
          "wasapi_write",
          "wasapi_stale_epoch",
          "wasapi_cursor_wrap",
          "xa2_ms_adpcm",
          "xa2_ms_adpcm_reject",
          "xa2_ima_adpcm",
          "xa2_ima_adpcm_reject",
          "xa2_x3d",
          "xa2_fx_lower",
          "asio_roundtrip",
          "avrt_valid_task",
          "avrt_unknown_reject",
          "coremidi_reset",
          "coremidi_drop_oldest",
          "coremidi_reject_stopped",
          "coremidi_poll",
          "proto_capture_overrun",
          "proto_hotswitch_barrier",
          "proto_wasapi_full",
          "proto_asio_switch",
          "proto_midi_drop",
          "proto_xa2_reject_submix",
      })) {
    return 1;
  }

  std::printf("frontends_prop_spec ok (all 25 required scenarios hit)\n");
  return 0;
}
