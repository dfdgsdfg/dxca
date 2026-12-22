// SPDX-License-Identifier: LGPL-2.1-or-later
// Lean differential suites: frontends, asset codecs, upper state machines, OpenAL/DSP bounds.
#include "lean_oracle_client.hpp"

namespace dxca::test::lean_diff {

bool checkFrontendProtocols(LeanOracleClient& oracle, SplitMix64& rng) {
  // WASAPI hnsToFrames, framesToHns, computeWasapiPaddingFrames
  const uint32_t srs[] = {0u, 8000u, 44100u, 48000u, 96000u, 192000u};
  for (int i = 0; i < 120; ++i) {
    const uint32_t sr = srs[rng.range(0u, 5u)];
    const uint64_t hns = (i % 7 == 0) ? 0ULL : (rng.next() % 5000000000ULL);
    const uint32_t frames = dxca::wasapi::hnsToFrames(static_cast<int64_t>(hns), sr);
    std::ostringstream c1;
    c1 << "wasapi_hns2f " << hns << ' ' << sr;
    if (!expectEq("wasapi_hns2f", std::to_string(frames), oracle.query(c1.str()))) return false;

    const uint64_t fr = (i % 7 == 0) ? 0ULL : (rng.next() % 100000000ULL);
    const int64_t outHns = dxca::wasapi::framesToHns(fr, sr);
    std::ostringstream c2;
    c2 << "wasapi_f2hns " << fr << ' ' << sr;
    if (!expectEq("wasapi_f2hns", std::to_string(outHns), oracle.query(c2.str()))) return false;

    const uint64_t w = rng.range(0u, 4096u);
    const uint64_t p = rng.range(0u, 4096u);
    const uint32_t buf = (i % 9 == 0) ? 0u : rng.range(1u, 1024u);
    const uint32_t pad = dxca::wasapi::computeWasapiPaddingFrames(w, p, buf);
    std::ostringstream c3;
    c3 << "wasapi_pad " << w << ' ' << p << ' ' << buf;
    if (!expectEq("wasapi_pad", std::to_string(pad), oracle.query(c3.str()))) return false;
  }

  // WasapiEventRingModel
  const uint32_t wBufs[] = {2u, 8u, 64u};
  for (uint32_t bf : wBufs) {
    dxca::protocol::WasapiEventRingModel m{};
    m.bufferFrames = bf;
    m.maxTotal = bf * 16u;
    const std::string initCmd =
        "wasapi_init " + std::to_string(bf) + " " + std::to_string(m.maxTotal);
    if (!expectEq("wasapi_init", fmtWasapi(true, m), oracle.query(initCmd))) return false;
    for (int step = 0; step < 100; ++step) {
      const uint32_t op = rng.range(0u, 5u);
      bool ok = false;
      std::string cmd;
      switch (op) {
        case 0u:
          ok = m.startStream();
          cmd = "wasapi_start";
          break;
        case 1u:
          ok = m.stopStream();
          cmd = "wasapi_stop";
          break;
        case 2u:
          ok = m.rewindStream();
          cmd = "wasapi_rewind";
          break;
        case 3u:
          ok = m.writeFrames();
          cmd = "wasapi_write";
          break;
        case 4u:
          ok = m.advancePlay();
          cmd = "wasapi_play";
          break;
        default:
          ok = m.consumeEvent();
          cmd = "wasapi_consume";
          break;
      }
      if (!m.paddingBounded()) return false;
      if (!expectEq(cmd.c_str(), fmtWasapi(ok, m), oracle.query(cmd))) return false;
    }
  }

  // Live production WasapiRingTracker differential check against Lean wasapi_padding
  {
    dxca::wasapi::WasapiRingTracker tracker{};
    constexpr uint32_t kBufFrames = 480u;
    constexpr uint32_t kBlockAlign = 4u;
    tracker.reset(kBufFrames, kBlockAlign, 48000u);
    tracker.onStart(1u);
    uint64_t playFrame = 0u;
    for (int step = 0; step < 80; ++step) {
      if (rng.range(0u, 1u) == 0u) {
        const uint32_t avail = tracker.availableWriteFrames();
        if (avail > 0u) {
          const uint32_t req = rng.range(1u, avail);
          tracker.onReleaseWrite(req);
        }
      } else {
        const uint32_t pad = tracker.currentPaddingFrames();
        if (pad > 0u) {
          playFrame = (playFrame + rng.range(1u, pad)) % kBufFrames;
          tracker.observeCursor(playFrame * kBlockAlign, 1u, true, false);
        }
      }
      const uint32_t livePad = tracker.currentPaddingFrames();
      std::ostringstream cmd;
      cmd << "wasapi_pad " << tracker.writtenFramesTotal << ' ' << tracker.playedFramesTotal << ' '
          << kBufFrames;
      if (!expectEq("live_wasapi_tracker_padding", std::to_string(livePad),
                    oracle.query(cmd.str()))) {
        return false;
      }
    }
  }

  // ASIO split64 & clampBufferFrames
  for (int i = 0; i < 100; ++i) {
    const uint64_t v = (i == 0) ? 0ULL : ((i == 1) ? 0xFFFFFFFFFFFFFFFFULL : rng.next());
    const auto sp = dxca::asio::encodeSplit64(v);
    const uint64_t dec = dxca::asio::decodeSplit64(sp);
    std::ostringstream cpp;
    cpp << sp.hi << ' ' << sp.lo << ' ' << dec;
    if (!expectEq("asio_split64", cpp.str(), oracle.query("asio_split64 " + std::to_string(v)))) {
      return false;
    }
    const uint32_t req = (i < 3) ? i : rng.range(0u, 4096u);
    const long clamped = dxca::asio::clampBufferFrames(static_cast<long>(req));
    if (!expectEq("asio_clamp", std::to_string(clamped),
                  oracle.query("asio_clamp " + std::to_string(req)))) {
      return false;
    }
  }

  // AsioPumpModel
  for (int trial = 0; trial < 2; ++trial) {
    dxca::protocol::AsioPumpModel m{};
    m.maxSwitches = 32u;
    if (!expectEq("asio_init", fmtAsio(true, m), oracle.query("asio_init 32"))) return false;
    for (int step = 0; step < 100; ++step) {
      const uint32_t op = rng.range(0u, 6u);
      bool ok = false;
      std::string cmd;
      switch (op) {
        case 0u:
          ok = m.createBuffers();
          cmd = "asio_create";
          break;
        case 1u:
          ok = m.startPump();
          cmd = "asio_start";
          break;
        case 2u:
          ok = m.beginBufferSwitch();
          cmd = "asio_begin";
          break;
        case 3u:
          ok = m.endBufferSwitch();
          cmd = "asio_end";
          break;
        case 4u:
          ok = m.stopPump();
          cmd = "asio_stop";
          break;
        case 5u:
          ok = m.disposeBuffers();
          cmd = "asio_dispose";
          break;
        default:
          ok = m.finishDispose();
          cmd = "asio_finish";
          break;
      }
      if (!m.noUseDuringDispose() || !m.noBufferSwitchRace()) return false;
      if (!expectEq(cmd.c_str(), fmtAsio(ok, m), oracle.query(cmd))) return false;
    }
  }

  // MidiInFifoModel
  const uint32_t mQueues[] = {2u, 8u, 64u};
  for (uint32_t mq : mQueues) {
    dxca::protocol::MidiInFifoModel m{};
    m.maxQueue = mq;
    m.maxEvents = 128u;
    const std::string initCmd = "midi_init " + std::to_string(mq) + " 128";
    if (!expectEq("midi_init", fmtMidi(true, m), oracle.query(initCmd))) return false;
    for (int step = 0; step < 100; ++step) {
      const uint32_t op = rng.range(0u, 6u);
      bool ok = false;
      std::string cmd;
      switch (op) {
        case 0u:
          ok = m.startMidi();
          cmd = "midi_start";
          break;
        case 1u:
          ok = m.stopMidi();
          cmd = "midi_stop";
          break;
        case 2u:
          ok = m.resetMidi();
          cmd = "midi_reset";
          break;
        case 3u:
          ok = m.ingestShort();
          cmd = "midi_short";
          break;
        case 4u:
          ok = m.ingestSysExStart();
          cmd = "midi_sysex_start";
          break;
        case 5u:
          ok = m.ingestSysExEnd();
          cmd = "midi_sysex_end";
          break;
        default:
          ok = m.pollEvent();
          cmd = "midi_poll";
          break;
      }
      if (!m.queueBounded()) return false;
      if (!expectEq(cmd.c_str(), fmtMidi(ok, m), oracle.query(cmd))) return false;
    }
  }
  return true;
}

bool checkAssetCodecs(LeanOracleClient& oracle, SplitMix64& rng) {
  // Generic 64-bit table entry slices (including 32-bit wrap probes)
  for (int i = 0; i < 80; ++i) {
    const uint64_t fsz = rng.range(0u, 65536u);
    const uint32_t off = (i == 0) ? 0xFFFFFFFCu : rng.range(0u, 2048u);
    const uint32_t idx = (i == 0) ? 1u : rng.range(0u, 64u);
    const uint32_t stride = (i == 1) ? 0u : rng.range(1u, 128u);
    const bool ok = dxca::protocol::validateTableEntrySlice(fsz, off, idx, stride);
    std::ostringstream cmd;
    cmd << "val_table_entry " << fsz << ' ' << off << ' ' << idx << ' ' << stride;
    if (!expectEq("val_table_entry", ok ? "1" : "0", oracle.query(cmd.str()))) return false;
  }

  // SDBK & XGSF headers + decodePackedWaveFormat
  for (int i = 0; i < 80; ++i) {
    const uint32_t sm = (i % 5 == 0) ? 0u : dxca::protocol::kSdbkMagic;
    const uint32_t sv = rng.range(30u, 70u);
    const uint64_t sfsz = rng.range(16u, 512u);
    const uint32_t sc = rng.range(0u, 40000u);
    const uint32_t cc = rng.range(0u, 40000u);
    const bool okS = dxca::protocol::validateSoundBankHeader(sm, sv, sfsz, sc, cc);
    std::ostringstream cs;
    cs << "val_sdbk " << sm << ' ' << sv << ' ' << sfsz << ' ' << sc << ' ' << cc;
    if (!expectEq("val_sdbk", okS ? "1" : "0", oracle.query(cs.str()))) return false;

    const uint32_t xm = (i % 5 == 0) ? 0u : dxca::protocol::kXgsfMagic;
    const uint32_t xv = rng.range(30u, 70u);
    const uint64_t xfsz = rng.range(16u, 512u);
    const uint32_t cats = rng.range(0u, 80u);
    const uint32_t vars = rng.range(0u, 300u);
    const uint32_t rpcs = rng.range(0u, 1200u);
    const bool okX = dxca::protocol::validateGlobalSettingsHeader(xm, xv, xfsz, cats, vars, rpcs);
    std::ostringstream cx;
    cx << "val_xgsf " << xm << ' ' << xv << ' ' << xfsz << ' ' << cats << ' ' << vars << ' '
       << rpcs;
    if (!expectEq("val_xgsf", okX ? "1" : "0", oracle.query(cx.str()))) return false;

    const uint32_t packed = static_cast<uint32_t>(rng.next());
    const auto wf = dxca::xact::decodePackedWaveFormat(packed);
    std::ostringstream cwf;
    cwf << static_cast<uint32_t>(wf.codec) << ' ' << wf.channels << ' ' << wf.sampleRate << ' '
        << wf.bitsPerSample << ' ' << wf.blockAlign;
    if (!expectEq("xact_packed_fmt", cwf.str(),
                  oracle.query("xact_packed_fmt " + std::to_string(packed)))) {
      return false;
    }
  }

  // DMusic SMF header & RIFF chunk stepping
  for (int i = 0; i < 80; ++i) {
    const uint32_t m = (i % 5 == 0) ? 0u : dxca::protocol::kMthdMagic;
    const uint64_t fsz = rng.range(8u, 4096u);
    const uint32_t hlen = (i == 0) ? 0xFFFFFFFCu : rng.range(0u, 64u);
    const uint16_t fmt = static_cast<uint16_t>(rng.range(0u, 3u));
    const uint16_t trk = static_cast<uint16_t>(rng.range(0u, 80u));
    const uint16_t div = (i % 6 == 0) ? 0x8001u : static_cast<uint16_t>(rng.range(0u, 1024u));
    const bool okSmf = dxca::protocol::validateSmfHeader(m, fsz, hlen, fmt, trk, div);
    std::ostringstream csmf;
    csmf << "val_smf " << m << ' ' << fsz << ' ' << hlen << ' ' << fmt << ' ' << trk << ' ' << div;
    if (!expectEq("val_smf", okSmf ? "1" : "0", oracle.query(csmf.str()))) return false;

    const uint64_t total = rng.range(0u, 4096u);
    const uint64_t pos = rng.range(0u, total + 16u);
    const uint32_t csz = (i == 1) ? 0xFFFFFFFFu : rng.range(0u, 512u);
    const auto rs = dxca::protocol::stepRiffChunk(total, pos, csz);
    std::ostringstream crs;
    if (rs.valid) {
      crs << "1 " << rs.bodyStart << ' ' << rs.bodyLen << ' ' << rs.nextPos;
    } else {
      crs << "0 0 0 0";
    }
    std::ostringstream qrs;
    qrs << "riff_step " << total << ' ' << pos << ' ' << csz;
    if (!expectEq("riff_step", crs.str(), oracle.query(qrs.str()))) return false;
  }

  // MS-ADPCM, IMA-ADPCM, xWMA codec framing
  for (int i = 0; i < 80; ++i) {
    const uint16_t ch = static_cast<uint16_t>(rng.range(0u, 3u));
    const uint16_t ba = static_cast<uint16_t>(rng.range(0u, 256u));
    const bool okMs = dxca::protocol::validateMsAdpcmConfig(ch, ba);
    const uint32_t spbMs = dxca::protocol::msAdpcmDefaultSamplesPerBlock(ch, ba);
    if (!expectEq("val_ms_adpcm", std::string(okMs ? "1 " : "0 ") + std::to_string(spbMs),
                  oracle.query("val_ms_adpcm " + std::to_string(ch) + " " + std::to_string(ba)))) {
      return false;
    }
    const bool okIma = dxca::protocol::validateImaAdpcmConfig(ch, ba);
    const uint32_t spbIma = dxca::protocol::imaAdpcmDefaultSamplesPerBlock(ch, ba);
    if (!expectEq("val_ima_adpcm", std::string(okIma ? "1 " : "0 ") + std::to_string(spbIma),
                  oracle.query("val_ima_adpcm " + std::to_string(ch) + " " + std::to_string(ba)))) {
      return false;
    }
    const uint16_t tagChoices[] = {0u, 1u, 0x0161u, 0x0162u, 0xFFFEu};
    const uint16_t tag = tagChoices[rng.range(0u, 4u)];
    const uint16_t wCh = static_cast<uint16_t>(rng.range(0u, 10u));
    const uint32_t wSr = (i % 5 == 0) ? 500u : rng.range(1000u, 220000u);
    const uint16_t wBa = static_cast<uint16_t>(rng.range(0u, 256u));
    const bool okXw = dxca::protocol::validateXwmaFormat(tag, wCh, wSr, wBa);
    std::ostringstream cxw;
    cxw << "val_xwma " << tag << ' ' << wCh << ' ' << wSr << ' ' << wBa;
    if (!expectEq("val_xwma", okXw ? "1" : "0", oracle.query(cxw.str()))) return false;
  }
  return true;
}

bool checkUpperStateMachines(LeanOracleClient& oracle, SplitMix64& rng) {
  // DMusic loop step + UINT64_MAX wrap guard on live DmusTimelinePlayer
  {
    dxca::dmusic::DmusSegmentData seg{};
    seg.durationUs = 0ull;
    dxca::dmusic::DmusMidiEvent ev{};
    ev.timeUs = UINT64_MAX;
    seg.midiEvents.push_back(ev);
    dxca::dmusic::DmusTimelinePlayer player;
    player.load(&seg, dxca::dmusic::kDmusRepeatInfinite);
    uint32_t emitted = 0u;
    player.advanceTo(UINT64_MAX, [&](const dxca::dmusic::DmusMidiEvent&) { ++emitted; });
    if (!player.isFinished() || emitted != 1u) {
      std::fprintf(stderr, "DmusTimelinePlayer failed loopDur==0 termination guard!\n");
      return false;
    }
  }
  // Live production DmusTimelinePlayer multi-tick differential check against Lean dmus_loop_step.
  for (int tc = 0; tc < 20; ++tc) {
    const uint64_t dur = rng.range(50u, 500u);
    const uint32_t rmax = (tc % 4 == 0) ? dxca::dmusic::kDmusRepeatInfinite : rng.range(0u, 3u);
    dxca::dmusic::DmusSegmentData seg{};
    seg.durationUs = dur;
    dxca::dmusic::DmusTimelinePlayer player;
    player.load(&seg, rmax);
    uint64_t total = 0ull;
    uint64_t leanCur = 0ull;
    uint32_t leanComp = 0u;
    bool leanFin = false;
    for (int tick = 0; tick < 12; ++tick) {
      const uint64_t dt = rng.range(1u, static_cast<uint32_t>(dur * 2u));
      total += dt;
      leanCur += dt;
      player.advanceTo(total, [](const dxca::dmusic::DmusMidiEvent&) {});
      while (!leanFin && leanCur >= dur) {
        std::ostringstream cmd;
        cmd << "dmus_loop_step " << dur << ' ' << rmax << ' ' << leanComp << ' ' << leanCur << " 0";
        std::istringstream iss(oracle.query(cmd.str()));
        uint32_t f = 0u;
        iss >> leanComp >> leanCur >> f;
        leanFin = (f != 0u);
      }
      if (player.completedRepeats() != leanComp || player.isFinished() != leanFin) {
        std::fprintf(stderr, "DmusTimelinePlayer live differential mismatch!\n");
        return false;
      }
    }
  }
  for (int i = 0; i < 60; ++i) {
    const uint64_t dur = (i % 6 == 0) ? 0u : rng.range(1u, 1000u);
    const uint32_t rmax = (i % 5 == 0) ? dxca::dmusic::kDmusRepeatInfinite : rng.range(0u, 4u);
    const uint32_t comp = rng.range(0u, 5u);
    const uint64_t cur = rng.range(0u, 2000u);
    const bool fin = (i % 7 == 0);
    // Reference C++ step
    uint32_t comp2 = comp;
    uint64_t cur2 = cur;
    bool fin2 = fin;
    if (!fin2) {
      if (dur == 0u) {
        fin2 = true;
      } else if (cur2 >= dur) {
        if (rmax != dxca::dmusic::kDmusRepeatInfinite && comp2 >= rmax) {
          fin2 = true;
        } else {
          ++comp2;
          cur2 -= dur;
        }
      }
    }
    std::ostringstream cpp;
    cpp << comp2 << ' ' << cur2 << ' ' << (fin2 ? 1u : 0u);
    std::ostringstream cmd;
    cmd << "dmus_loop_step " << dur << ' ' << rmax << ' ' << comp << ' ' << cur << ' '
        << (fin ? 1u : 0u);
    if (!expectEq("dmus_loop_step", cpp.str(), oracle.query(cmd.str()))) return false;
  }

  // Live production SapiQueueState vs Lean UpperStateMachines.SapiState
  {
    dxca::sapi::SapiQueueState sq;
    if (!expectEq("sapi_init", "0 1 0 1 0 0", oracle.query("sapi_init"))) return false;
    for (int step = 0; step < 80; ++step) {
      const uint32_t op = rng.range(0u, 3u);
      if (op == 0u) {
        const bool purge = (rng.range(0u, 3u) == 0u);
        const uint32_t num = sq.enqueue({}, "v", purge);
        const bool running = (sq.runningState() == dxca::sapi::kSprsIsSpeaking);
        const std::string leanOut = oracle.query(std::string("sapi_enq ") + (purge ? "1" : "0"));
        std::istringstream iss(leanOut);
        uint32_t lp = 0u, lnum = 0u, lcur = 0u, lgen = 0u, lsp = 0u, lrun = 0u;
        iss >> lp >> lnum >> lcur >> lgen >> lsp >> lrun;
        if (lp != sq.pendingCount() || lnum != num || lcur != sq.currentStream() ||
            lgen != sq.generation() || (lsp != 0u) != sq.isSpeaking() || (lrun != 0u) != running) {
          std::fprintf(stderr, "SapiQueueState enqueue mismatch with Lean: '%s'\n",
                       leanOut.c_str());
          return false;
        }
      } else if (op == 1u) {
        dxca::sapi::QueuedUtterance item{};
        const bool popped = sq.popNext(item);
        const uint32_t snum = popped ? item.streamNumber : 0u;
        const std::string leanOut = oracle.query("sapi_pop " + std::to_string(snum));
        std::istringstream iss(leanOut);
        uint32_t lok = 0u, lp = 0u, lcur = 0u, lgen = 0u, lsp = 0u, lrun = 0u;
        iss >> lok >> lp >> lcur >> lgen >> lsp >> lrun;
        const bool running = (sq.runningState() == dxca::sapi::kSprsIsSpeaking);
        if ((lok != 0u) != popped || lp != sq.pendingCount() || lcur != sq.currentStream() ||
            lgen != sq.generation() || (lsp != 0u) != sq.isSpeaking() || (lrun != 0u) != running) {
          std::fprintf(stderr, "SapiQueueState pop mismatch with Lean: '%s'\n", leanOut.c_str());
          return false;
        }
      } else if (op == 2u) {
        const uint32_t snum = (rng.range(0u, 1u) == 0u) ? sq.currentStream() : 999u;
        sq.finishCurrent(snum);
        const std::string leanOut = oracle.query("sapi_finish " + std::to_string(snum));
        std::istringstream iss(leanOut);
        uint32_t lp = 0u, lcur = 0u, lgen = 0u, lsp = 0u, lrun = 0u;
        iss >> lp >> lcur >> lgen >> lsp >> lrun;
        const bool running = (sq.runningState() == dxca::sapi::kSprsIsSpeaking);
        if (lp != sq.pendingCount() || lcur != sq.currentStream() || lgen != sq.generation() ||
            (lsp != 0u) != sq.isSpeaking() || (lrun != 0u) != running) {
          std::fprintf(stderr, "SapiQueueState finish mismatch with Lean: '%s'\n", leanOut.c_str());
          return false;
        }
      } else {
        sq.purgeAll();
        const std::string leanOut = oracle.query("sapi_purge");
        std::istringstream iss(leanOut);
        uint32_t lp = 0u, lcur = 0u, lgen = 0u, lsp = 0u, lrun = 0u;
        iss >> lp >> lcur >> lgen >> lsp >> lrun;
        const bool running = (sq.runningState() == dxca::sapi::kSprsIsSpeaking);
        if (lp != sq.pendingCount() || lcur != sq.currentStream() || lgen != sq.generation() ||
            (lsp != 0u) != sq.isSpeaking() || (lrun != 0u) != running) {
          std::fprintf(stderr, "SapiQueueState purge mismatch with Lean: '%s'\n", leanOut.c_str());
          return false;
        }
      }
    }
  }

  // Live production dxca::avrt::resolveAvrtPriority vs Lean UpperStateMachines.resolveAvrtPriority
  const char* taskNames[] = {"Pro Audio", "Audio", "Capture", "Games", "Playback", "Multimedia"};
  for (const char* tname : taskNames) {
    dxca::avrt::AvrtTaskProfile base{};
    if (!dxca::avrt::lookupAvrtTask(tname, base)) return false;
    for (int32_t prio = -3; prio <= 3; ++prio) {
      dxca::avrt::AvrtTaskProfile adj{};
      const bool ok = dxca::avrt::resolveAvrtPriority(base, prio, adj);
      std::ostringstream cpp;
      if (!ok) {
        cpp << "0 0 0";
      } else {
        cpp << "1 " << adj.qosClass << ' ' << adj.winThreadPriority;
      }
      std::ostringstream cmd;
      cmd << "avrt_prio " << base.qosClass << ' ' << base.winThreadPriority << ' '
          << (base.isAudioRealtime ? 1u : 0u) << ' ' << prio;
      if (!expectEq("avrt_prio", cpp.str(), oracle.query(cmd.str()))) return false;
    }
  }
  return true;
}

bool checkOpenAlAndDspBounds(LeanOracleClient& oracle, SplitMix64& rng) {
  static_assert(dxca::dsp::kMaxVoiceQueue == DXCA_ID_MAX_VOICE_QUEUE,
                "MixerRt voice queue capacity must match DXCA_ID_MAX_VOICE_QUEUE");

  // Live production dxca::dsp::computeDecodedLayout across all 25 valid formats + invalid 0/26
  const uint32_t sampleByteLens[] = {0u, 1u, 3u, 7u, 16u, 31u, 1024u, 65535u};
  for (uint32_t fmt = 0u; fmt <= 26u; ++fmt) {
    for (uint32_t blen : sampleByteLens) {
      uint32_t outCh = 0u;
      uint32_t frames = 0u;
      uint32_t bpf = 0u;
      const bool ok = dxca::dsp::computeDecodedLayout(fmt, blen, &outCh, &frames, &bpf);
      std::ostringstream cpp;
      if (!ok) {
        cpp << "0 0 0 0";
      } else {
        cpp << "1 " << outCh << ' ' << frames << ' ' << bpf;
      }
      std::ostringstream cmd;
      cmd << "pcm_layout " << fmt << ' ' << blen;
      if (!expectEq("pcm_layout", cpp.str(), oracle.query(cmd.str()))) return false;
    }
  }

  // Resampler index wrapping/clamping across negative, zero, and out-of-range indices
  for (int i = 0; i < 80; ++i) {
    const uint32_t fc = (i == 0) ? 0u : rng.range(1u, 2048u);
    const int64_t idx = static_cast<int64_t>(rng.range(0u, 8192u)) - 4096;
    const bool wrapLoop = (i % 2 == 0);
    const uint32_t res = dxca::protocol::wrapResampleIndex(idx, fc, wrapLoop);
    std::ostringstream cmd;
    cmd << "wrap_resample " << idx << ' ' << fc << ' ' << (wrapLoop ? 1u : 0u);
    if (!expectEq("wrap_resample", std::to_string(res), oracle.query(cmd.str()))) return false;
  }

  // HRIR circular delay-line index bounds
  for (uint32_t taps : {0u, 32u, 64u}) {
    for (int i = 0; i < 30; ++i) {
      const uint32_t wIdx = rng.range(0u, 256u);
      const uint32_t del = rng.range(0u, 80u);
      const uint32_t tap = rng.range(0u, 80u);
      const uint32_t res = dxca::protocol::hrirHistoryReadIdx(wIdx, del, tap, taps);
      std::ostringstream cmd;
      cmd << "hrir_hist_idx " << wIdx << ' ' << del << ' ' << tap << ' ' << taps;
      if (!expectEq("hrir_hist_idx", std::to_string(res), oracle.query(cmd.str()))) return false;
    }
  }

  // OpenAL Batch 1: object IDs, gen counts, attach/delete, errors, device/capture/loopback/ADPCM.
  const uint32_t chEnums[] = {0x1500u, 0x1501u, 0x1503u, 0x1504u, 0x1505u, 0x1506u, 0x1599u};
  for (int i = 0; i < 64; ++i) {
    const uint32_t bm = rng.range(0u, 15u);
    const uint32_t id = (i < 4) ? static_cast<uint32_t>(i) : rng.range(0u, 70u);
    const int32_t nVal = static_cast<int32_t>(rng.range(0u, 24u)) - 3;
    const uint64_t r = rng.range(0u, 4096u);
    const uint32_t cap = (i == 0) ? 0u : (4u * rng.range(1u, 512u));
    const uint64_t w = (i % 5 == 0) ? r : (r + rng.range(0u, cap * 2u + 32u));
    const uint32_t bpf = std::array<uint32_t, 4>{0u, 2u, 4u, 8u}[i % 4];
    const uint32_t req = (i == 1) ? 100000u : rng.range(0u, 600u);
    const uint32_t chE = chEnums[i % 7];

    const auto dopen = dxca::openal::stepDeviceOpen((bm & 1u) != 0u, (bm & 2u) != 0u);
    const auto crd = dxca::openal::stepCaptureSamples(w, r, cap, bpf, req);
    const auto adp = dxca::openal::validateAdpcmBlockAlign((bm & 8u) != 0u, id % 4u, req);
    std::ostringstream cpp, q;
    cpp << (dxca::openal::validateObjectId(id, 1u, 64u) ? "1" : "0") << ' '
        << dxca::openal::validateGenCount(nVal, 16, (bm & 1u) != 0u) << ' '
        << dxca::openal::stepAttachRef(id, (bm & 2u) != 0u) << ' '
        << dxca::openal::validateDeleteBuffer(id, 1u, 64u, req % 4u, (bm & 1u) != 0u) << ' '
        << dxca::openal::validateDeleteResource(id, 1u, 64u, (bm & 1u) != 0u, (bm & 4u) != 0u)
        << ' ' << dxca::openal::latchError(id % 3u, 0xA001u + (req % 5u)) << ' '
        << (dopen.ok ? "1" : "0") << ' ' << (dopen.callSessionOpen ? "1" : "0") << ' '
        << (dxca::openal::validateCaptureOpen(nVal * 1000, static_cast<int32_t>(req),
                                              (bm & 1u) != 0u, (bm & 2u) != 0u)
                ? "1"
                : "0")
        << ' ' << dxca::openal::computeCaptureAvailableSamples(w, r, cap, bpf) << ' '
        << (crd.ok ? "1" : "0") << ' ' << crd.alignedReadOff << ' ' << crd.firstLen << ' '
        << crd.secondLen << ' ' << crd.nextReadOff << ' '
        << (dxca::openal::validateLoopbackFormat(nVal * 1000, chE, 0x1400u + (id % 9u)) ? "1" : "0")
        << ' ' << (adp.valid ? "1" : "0") << ' ' << adp.samplesPerBlock << ' ' << adp.blockAlign;
    q << "oal_b1_core " << bm << ' ' << id << ' ' << nVal << ' ' << w << ' ' << r << ' ' << cap
      << ' ' << bpf << ' ' << req << ' ' << chE;
    if (!expectEq("oal_b1_core", cpp.str(), oracle.query(q.str()))) return false;
  }

  // OpenAL Batch 2: bufferData, loopPoints, distanceModel, source state/bind/queue/processed/loopback.
  for (int i = 0; i < 64; ++i) {
    const uint32_t bm = rng.range(0u, 31u);
    const uint32_t st = rng.range(0u, 3u);
    const uint32_t op = rng.range(0u, 8u);
    const uint32_t fc = (i == 0) ? 0u : rng.range(1u, 256u);
    const uint32_t qi = rng.range(0u, 140u);
    const uint32_t ds = rng.range(0u, 200u);
    const uint32_t ls = rng.range(0u, 200u);
    const int32_t v1 = static_cast<int32_t>(rng.range(0u, 300u)) - 10;
    const int32_t v2 = static_cast<int32_t>(rng.range(0u, 300u)) - 10;

    const auto dm = dxca::openal::mapDistanceModel(op == 0u ? 0u : (0xD000u + op));
    const auto sp = dxca::openal::resolveLoopbackLoopSpan((bm & 8u) != 0u, qi, ds, fc);
    const auto rp = dxca::openal::stepLoopbackReadIndices(qi, fc);
    const auto lb = dxca::openal::stepLoopback(fc, qi, ds, (bm & 1u) != 0u, op % 6u, ls);
    std::ostringstream cpp, q;
    cpp << dxca::openal::validateBufferDataArgs(v1, v2, (bm & 1u) != 0u, (bm & 2u) != 0u, op % 8u)
        << ' ' << dxca::openal::validateLoopPoints(ds % 3u, v1, v2, fc) << ' '
        << (dm.valid ? "1" : "0") << ' ' << dm.dxcaModel << ' '
        << dxca::openal::stepSourceState(0x1011u + (st % 4u), op % 6u, (bm & 4u) != 0u) << ' '
        << dxca::openal::validateSourceBufferBind(0x1011u + (st % 4u), qi, 1u, 64u, (bm & 1u) != 0u)
        << ' ' << dxca::openal::validateQueueBuffers((bm & 8u) != 0u, ds % 3u, fc, qi, 128u) << ' '
        << dxca::openal::computeProcessedCount((bm & 16u) != 0u, qi, fc, ds, ls, ds + qi,
                                               (bm & 4u) != 0u, ds + 2u, ls)
        << ' '
        << dxca::openal::resolveSourceState((bm & 16u) != 0u, 0x1011u + (st % 4u), ds, ls, op % 5u)
        << ' ' << sp.startPos << ' ' << sp.endPos << ' ' << sp.span << ' ' << rp.idx0 << ' '
        << rp.idx1 << ' ' << lb.fifoCount << ' ' << lb.queueIdx << ' ' << lb.framePos << ' '
        << (lb.seekPending ? "1" : "0");
    q << "oal_b2_state " << bm << ' ' << st << ' ' << op << ' ' << fc << ' ' << qi << ' ' << ds
      << ' ' << ls << ' ' << v1 << ' ' << v2;
    if (!expectEq("oal_b2_state", cpp.str(), oracle.query(q.str()))) return false;
  }

  // OpenAL Batch 3: source/listener scalars, effect types/int params, filter params, aux slot gain.
  const uint32_t effTypes[] = {0x0000u, 0x0001u, 0x0002u, 0x0003u, 0x0004u,
                               0x0005u, 0x0006u, 0x0007u, 0x0008u, 0x0009u,
                               0x000Au, 0x000Bu, 0x000Cu, 0x8000u, 0x000Du};
  for (int i = 0; i < 64; ++i) {
    const uint32_t kind = static_cast<uint32_t>(i % 6);
    const uint32_t effT = effTypes[i % 15];
    const uint32_t param = static_cast<uint32_t>(i % 25);
    const uint32_t fltT = static_cast<uint32_t>(i % 5);
    const int32_t valI = static_cast<int32_t>(rng.range(0u, 140u)) - 70;
    const int64_t valM = static_cast<int64_t>(rng.range(0u, 400000u)) - 5000;

    const auto ei = dxca::openal::validateEffectIntParam(effT, param, valI);
    std::ostringstream cpp, q;
    cpp << (dxca::openal::validateSourceScalarMilli(kind, valM) ? "1" : "0") << ' '
        << (dxca::openal::validateListenerScalarMilli(kind % 3u, valM) ? "1" : "0") << ' '
        << (dxca::openal::validateEffectType(effT) ? "1" : "0") << ' ' << ei.code << ' '
        << ei.clampedVal << ' '
        << dxca::generated::frontend_math::validateOalFilterParam(fltT, param, valM) << ' '
        << (dxca::generated::frontend_math::validateOalAuxSlotGainMilli(valM) ? "1" : "0");
    q << "oal_b3_efx " << kind << ' ' << effT << ' ' << param << ' ' << fltT << ' ' << valI << ' '
      << valM;
    if (!expectEq("oal_b3_efx", cpp.str(), oracle.query(q.str()))) return false;
  }

  // OpenAL Batch 4 (residual P0/P1/P2): EFX float table, filter type, bool int, capture/pause/queue
  // FSMs, O(1) loopback advance, 32-bit render overflow, streaming bind, seek, Q32 latency, EAX slot lock.
  const uint32_t capFmts[] = {0x1100u, 0x1101u, 0x1102u, 0x1103u, 0x10010u, 0x10011u, 0x1234u};
  for (int i = 0; i < 64; ++i) {
    const uint32_t bm = rng.range(0u, 15u);
    const uint32_t effT = effTypes[i % 15];
    const uint32_t param = static_cast<uint32_t>(i % 24);
    const int64_t valMicro = (i % 4 == 0) ? static_cast<int64_t>(rng.range(0u, 50000000u)) - 2000000
                                          : static_cast<int64_t>(rng.range(0u, 2000000u)) - 100000;
    const uint32_t n1 = rng.range(0u, 2000u);
    const uint32_t n2 = (i % 3 == 0) ? capFmts[i % 7] : rng.range(0u, 50000u);
    const uint32_t n3 = (i == 0) ? 20000000u : rng.range(0u, 30000u);
    const uint32_t n4 = rng.range(0u, 10000u);
    const uint32_t op = static_cast<uint32_t>(i % 8);

    const auto cr = dxca::openal::stepCaptureRunState((bm & 1u) != 0u, (bm & 2u) != 0u);
    const auto la = dxca::openal::stepLoopbackAdvance(n1, n2, n3, static_cast<uint64_t>(n3) + n4,
                                                      (bm & 4u) != 0u);
    const auto dp = dxca::openal::stepDevicePause((bm & 1u) != 0u, (bm & 2u) != 0u);
    const auto qs = dxca::openal::stepQueueShadow(op % 7u, n1 % 32u, n2, n3, (bm & 1u) != 0u, n4,
                                                  (bm & 2u) != 0u, n4 % 5u);
    std::ostringstream cpp, q;
    cpp << (dxca::openal::validateFilterType(n1 % 6u) ? "1" : "0") << ' '
        << (dxca::openal::validateBoolInt(static_cast<int32_t>(n1 % 4u) - 1) ? "1" : "0") << ' '
        << dxca::openal::validateEffectFloatParamMicro(effT, param, valMicro) << ' '
        << dxca::openal::sanitizeDedicatedGainMilli(valMicro) << ' ' << (cr.shouldEmit ? "1" : "0")
        << ' ' << (cr.nextRunning ? "1" : "0") << ' ' << dxca::openal::mapCaptureFormat(n2) << ' '
        << (dxca::openal::validateLoopbackRenderArgs(n3, n1 % 10u) ? "1" : "0") << ' '
        << (la.wrapped ? "1" : "0") << ' ' << (la.reachedEnd ? "1" : "0") << ' ' << la.nextPosMilli
        << ' ' << (dp.shouldTransition ? "1" : "0") << ' ' << (dp.nextPaused ? "1" : "0") << ' '
        << (dxca::openal::validateLoopbackContextAttrs((bm & 1u) != 0u, (bm & 2u) != 0u,
                                                       (bm & 4u) != 0u, static_cast<int32_t>(n2),
                                                       0x1500u + (n1 % 8u), 0x1400u + (n1 % 8u))
                ? "1"
                : "0")
        << ' '
        << dxca::openal::validateSourceBufferBindStream(0x1011u + (op % 4u), n1 % 70u, 1u, 64u,
                                                        (bm & 1u) != 0u, (bm & 8u) != 0u, n4 % 4u)
        << ' ' << dxca::openal::validateSeekTarget((bm & 1u) != 0u, n1, n4) << ' '
        << dxca::openal::packSoftLatencyQ32(n1, n2) << ' '
        << dxca::openal::validateMaxVoices(n1, 64u) << ' '
        << (dxca::openal::validateAdpcmDecodedBytes(static_cast<uint64_t>(n3) * 100000ull) ? "1"
                                                                                           : "0")
        << ' ' << qs.fifoCount << ' ' << qs.nextSeq << ' ' << qs.unqueuedTotal << ' '
        << (qs.optimisticStop ? "1" : "0") << ' ' << qs.optimisticStopSeq << ' '
        << (qs.unixQueueCleared ? "1" : "0") << ' '
        << dxca::openal::validateEax45SlotSubOp(op % 6u, (bm & 1u) != 0u, (bm & 2u) != 0u,
                                                static_cast<int32_t>(n1 % 4u) - 1)
        << ' ' << (dxca::openal::shouldForceReattachEaxSlot(n1 % 3u, (bm & 1u) != 0u) ? "1" : "0")
        << ' ' << dxca::openal::computeEaxSendProductMilli(n1, n2) << ' '
        << dxca::openal::resolveEffectGuidKind(n1 % 16u) << ' '
        << (dxca::openal::shouldEmitBatch((bm & 1u) != 0u) ? "1" : "0") << ' '
        << dxca::openal::validateBatchCount(static_cast<int32_t>(n1 % 5u) - 1, (bm & 2u) != 0u);
    q << "oal_b4_residual " << bm << ' ' << effT << ' ' << param << ' ' << valMicro << ' ' << n1
      << ' ' << n2 << ' ' << n3 << ' ' << n4 << ' ' << op;
    if (!expectEq("oal_b4_residual", cpp.str(), oracle.query(q.str()))) return false;
  }
  return true;
}

}  // namespace dxca::test::lean_diff
