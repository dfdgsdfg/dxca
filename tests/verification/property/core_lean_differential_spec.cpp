// SPDX-License-Identifier: LGPL-2.1-or-later
#include "asio/asio_core.hpp"
#include "avrt/avrt_policy.hpp"
#include "dmusic/dmusic_core.hpp"
#include "dsound/dsound_math.hpp"
#include "dxca/coreaudio/auhal_capture_ioproc_rt.hpp"
#include "dxca/dsp/mixer_rt.hpp"
#include "dxca/id_space.h"
#include "dxca/protocol/control_ring_state.hpp"
#include "dxca/protocol/frontend_protocol_state.hpp"
#include "dxca/protocol/wire_validate.hpp"
#include "dxca/tracing.hpp"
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
#include <memory>
#include <sstream>
#include <string>
#include <vector>

namespace {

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
  bool start(const std::string& binPath) {
    struct stat st{};
    if (::stat(binPath.c_str(), &st) != 0 || (st.st_mode & S_IXUSR) == 0) {
      return false;
    }
    int toChild[2]{-1, -1};
    int fromChild[2]{-1, -1};
    if (::pipe(toChild) != 0) {
      return false;
    }
    if (::pipe(fromChild) != 0) {
      ::close(toChild[0]);
      ::close(toChild[1]);
      return false;
    }
    const pid_t pid = ::fork();
    if (pid < 0) {
      ::close(toChild[0]);
      ::close(toChild[1]);
      ::close(fromChild[0]);
      ::close(fromChild[1]);
      return false;
    }
    if (pid == 0) {
      ::dup2(toChild[0], STDIN_FILENO);
      ::dup2(fromChild[1], STDOUT_FILENO);
      ::close(toChild[0]);
      ::close(toChild[1]);
      ::close(fromChild[0]);
      ::close(fromChild[1]);
      ::execl(binPath.c_str(), binPath.c_str(), static_cast<char*>(nullptr));
      _exit(127);
    }
    ::close(toChild[0]);
    ::close(fromChild[1]);
    pid_ = pid;
    in_ = ::fdopen(toChild[1], "w");
    out_ = ::fdopen(fromChild[0], "r");
    if (!in_ || !out_) {
      stop();
      return false;
    }
    return query("ping") == "pong";
  }

  ~LeanOracleClient() { stop(); }

  std::string query(const std::string& cmd) {
    if (!in_ || !out_) return {};
    std::fprintf(in_, "%s\n", cmd.c_str());
    std::fflush(in_);
    char buf[1024]{};
    if (!std::fgets(buf, sizeof(buf), out_)) {
      return {};
    }
    std::string line(buf);
    while (!line.empty() && (line.back() == '\n' || line.back() == '\r')) {
      line.pop_back();
    }
    return line;
  }

  void stop() {
    if (in_) {
      std::fprintf(in_, "quit\n");
      std::fflush(in_);
      std::fclose(in_);
      in_ = nullptr;
    }
    if (out_) {
      std::fclose(out_);
      out_ = nullptr;
    }
    if (pid_ > 0) {
      int status = 0;
      ::waitpid(pid_, &status, 0);
      pid_ = -1;
    }
  }

 private:
  pid_t pid_ = -1;
  std::FILE* in_ = nullptr;
  std::FILE* out_ = nullptr;
};

bool expectEq(const char* tag, const std::string& cppOut, const std::string& leanOut) {
  if (cppOut != leanOut) {
    std::fprintf(stderr, "MISMATCH [%s]:\n  C++ : '%s'\n  Lean: '%s'\n", tag, cppOut.c_str(),
                 leanOut.c_str());
    return false;
  }
  return true;
}

std::string fmtCtrl(bool ok, const dxca::protocol::ControlRingModel& m) {
  std::ostringstream os;
  os << (ok ? "ok" : "err") << ' ' << m.writePos << ' ' << m.readPos << ' '
     << static_cast<uint32_t>(m.doorbell) << ' ' << static_cast<uint32_t>(m.prodPc) << ' '
     << static_cast<uint32_t>(m.consPc) << ' ' << m.doorbellWakes << ' ' << m.packetsSent;
  return os.str();
}

std::string fmtCur(bool ok, const dxca::protocol::CircularCursorModel& m) {
  std::ostringstream os;
  os << (ok ? "ok" : "err") << ' ' << m.playPos << ' ' << m.lockedStart << ' ' << m.lockedLen
     << ' ' << (m.isLocked ? 1u : 0u) << ' ' << m.cursorWraps << ' ' << m.safeLockCommits;
  return os.str();
}

std::string fmtEp(bool ok, const dxca::protocol::EpochLifetimeModel& m) {
  std::ostringstream os;
  os << (ok ? "ok" : "err") << ' ' << m.publishedEpoch << ' ' << m.completedEpoch << ' '
     << static_cast<uint32_t>(m.ioState) << ' ' << m.ioEpoch << ' '
     << static_cast<uint32_t>(m.slabState) << ' ' << m.retiredAtEpoch;
  return os.str();
}

std::string fmtCap(bool ok, const dxca::protocol::CaptureRingModel& m) {
  std::ostringstream os;
  os << (ok ? "ok" : "err") << ' ' << m.writeOffset << ' ' << m.readOffset << ' '
     << m.overrunCount << ' ' << m.producedBytes;
  return os.str();
}

std::string fmtXa2(bool ok, const dxca::protocol::XAudio2GraphModel& m) {
  std::ostringstream os;
  os << (ok ? "ok" : "err") << ' ' << static_cast<uint32_t>(m.sourceState) << ' '
     << static_cast<uint32_t>(m.submixState) << ' ' << (m.routesToSubmix ? 1u : 0u) << ' '
     << m.queued << ' ' << m.processedCount;
  return os.str();
}

std::string fmtHs(bool ok, const dxca::protocol::HotSwitchModel& m) {
  std::ostringstream os;
  os << (ok ? "ok" : "err") << ' ' << (m.unitRunning ? 1u : 0u) << ' ' << m.configuredRate << ' '
     << m.pendingRate << ' ' << m.reconfigCount << ' ' << m.lastMixedRate << ' '
     << (m.inCallback ? 1u : 0u);
  return os.str();
}

std::string fmtWasapi(bool ok, const dxca::protocol::WasapiEventRingModel& m) {
  std::ostringstream os;
  os << (ok ? "ok" : "err") << ' ' << m.written << ' ' << m.played << ' '
     << (m.running ? 1u : 0u) << ' ' << (m.eventSignaled ? 1u : 0u) << ' ' << m.eventsSignaled;
  return os.str();
}

std::string fmtAsio(bool ok, const dxca::protocol::AsioPumpModel& m) {
  std::ostringstream os;
  os << (ok ? "ok" : "err") << ' ' << static_cast<uint32_t>(m.pumpState) << ' ' << m.activeBuf
     << ' ' << (m.hostInCallback ? 1u : 0u) << ' ' << m.hostBuf << ' ' << m.switchesCompleted;
  return os.str();
}

std::string fmtMidi(bool ok, const dxca::protocol::MidiInFifoModel& m) {
  std::ostringstream os;
  os << (ok ? "ok" : "err") << ' ' << (m.started ? 1u : 0u) << ' ' << m.queueLen << ' '
     << (m.inSysEx ? 1u : 0u) << ' ' << m.droppedCount << ' ' << m.totalIngested;
  return os.str();
}

bool checkControlRing(LeanOracleClient& oracle, SplitMix64& rng) {
  const uint32_t caps[] = {1u, 2u, 4u, 17u, 128u};
  for (uint32_t cap : caps) {
    dxca::protocol::ControlRingModel m{};
    m.capacity = cap;
    const std::string initLean = oracle.query("ctrl_init " + std::to_string(cap));
    if (!expectEq("ctrl_init", fmtCtrl(true, m), initLean)) return false;

    for (int step = 0; step < 120; ++step) {
      const uint32_t op = rng.range(0u, 6u);
      bool ok = false;
      std::string cmd;
      switch (op) {
        case 0u:
          ok = m.prodWrite();
          cmd = "ctrl_prod_write";
          break;
        case 1u:
          ok = m.prodCheckDoorbell();
          cmd = "ctrl_prod_check";
          break;
        case 2u:
          ok = m.consConsume();
          cmd = "ctrl_cons_consume";
          break;
        case 3u:
          ok = m.consTrySleep();
          cmd = "ctrl_cons_trysleep";
          break;
        case 4u:
          ok = m.consSetSleep();
          cmd = "ctrl_cons_setsleep";
          break;
        case 5u:
          ok = m.consRecheck();
          cmd = "ctrl_cons_recheck";
          break;
        default:
          ok = m.consWake();
          cmd = "ctrl_cons_wake";
          break;
      }
      if (!m.headTailBounded() || !m.noLostWakeup()) {
        std::fprintf(stderr, "ControlRingModel invariant broken!\n");
        return false;
      }
      if (!expectEq(cmd.c_str(), fmtCtrl(ok, m), oracle.query(cmd))) return false;
    }
  }

  // Byte-ring drain step checks (including > 2^32 offsets and wrap padding boundaries).
  const uint32_t ringCaps[] = {0u, 32u, 64u, 256u, 4096u, 65536u};
  for (int i = 0; i < 300; ++i) {
    const uint32_t cap = ringCaps[rng.range(0u, 5u)];
    const uint64_t base = (i % 3 == 0) ? (1ULL << 33u) : 0ULL;
    const uint64_t r = base + rng.range(0u, 8192u);
    const uint64_t delta = (i % 7 == 0) ? 0ULL : static_cast<uint64_t>(rng.range(1u, 1024u));
    const uint64_t w = r + delta;
    const uint32_t payloadChoices[] = {0u, 8u, 16u, 24u, 64u, 256u, 264u, 12u, 512u};
    const uint32_t payload = payloadChoices[rng.range(0u, 8u)];

    const auto st = dxca::protocol::stepControlRingDrain(cap, r, w, payload);
    std::ostringstream cpp;
    switch (st.action) {
      case dxca::protocol::ControlRingDrainAction::Idle:
        cpp << "idle " << st.nextRead << " 0 0";
        break;
      case dxca::protocol::ControlRingDrainAction::SkipWrapPad:
        cpp << "wrap " << st.nextRead << " 0 0";
        break;
      case dxca::protocol::ControlRingDrainAction::DispatchPacket:
        cpp << "dispatch " << st.nextRead << ' ' << st.ringPos << ' ' << st.payloadBytes;
        break;
      case dxca::protocol::ControlRingDrainAction::DropAndSkip:
        cpp << "drop " << st.nextRead << ' ' << st.dropped << " 0";
        break;
    }
    std::ostringstream cmd;
    cmd << "ctrl_drain_step " << cap << ' ' << r << ' ' << w << ' ' << payload;
    if (!expectEq("ctrl_drain_step", cpp.str(), oracle.query(cmd.str()))) return false;
  }
  return true;
}

bool checkCircularCursor(LeanOracleClient& oracle, SplitMix64& rng) {
  // DirectSound computeCircularLockSlices
  for (int i = 0; i < 250; ++i) {
    const uint32_t buf = (i < 5) ? 0u : rng.range(1u, 65536u);
    const uint32_t off = rng.range(0u, buf + 16u);
    const uint32_t req = (i % 9 == 0) ? 0u : rng.range(1u, buf + 32u);
    const bool entire = (i % 5 == 0);
    uint32_t o1 = 0u, l1 = 0u, o2 = 0u, l2 = 0u;
    const bool ok =
        dxca::dsound::computeCircularLockSlices(buf, off, req, entire, &o1, &l1, &o2, &l2);
    std::ostringstream cpp;
    if (ok) {
      cpp << "1 " << o1 << ' ' << l1 << ' ' << o2 << ' ' << l2;
    } else {
      cpp << "0 0 0 0 0";
    }
    std::ostringstream cmd;
    cmd << "ds_lock " << buf << ' ' << off << ' ' << req << ' ' << (entire ? 1u : 0u);
    if (!expectEq("ds_lock", cpp.str(), oracle.query(cmd.str()))) return false;
  }

  // DirectSound circularOffsetCrossed
  for (int i = 0; i < 250; ++i) {
    const uint32_t buf = (i < 4) ? 0u : rng.range(1u, 1024u);
    const uint32_t prev = rng.range(0u, 4096u);
    const uint32_t cur = (i % 6 == 0) ? prev : rng.range(0u, 4096u);
    const uint32_t target = rng.range(0u, buf + 8u);
    const bool crossed = dxca::dsound::circularOffsetCrossed(prev, cur, target, buf);
    std::ostringstream cmd;
    cmd << "ds_crossed " << prev << ' ' << cur << ' ' << target << ' ' << buf;
    if (!expectEq("ds_crossed", crossed ? "1" : "0", oracle.query(cmd.str()))) return false;
  }

  // Unbounded CircularCursorModel
  const uint32_t bufs[] = {4u, 16u, 256u};
  const uint32_t leads[] = {1u, 3u, 32u};
  for (size_t k = 0; k < 3; ++k) {
    dxca::protocol::CircularCursorModel m{};
    m.bufferBytes = bufs[k];
    m.leadBytes = leads[k];
    const std::string initCmd =
        "cur_init " + std::to_string(m.bufferBytes) + " " + std::to_string(m.leadBytes);
    if (!expectEq("cur_init", fmtCur(true, m), oracle.query(initCmd))) return false;
    for (int step = 0; step < 100; ++step) {
      const uint32_t op = rng.range(0u, 3u);
      bool ok = false;
      std::string cmd;
      if (op == 0u || op == 1u) {
        ok = m.advancePlay();
        cmd = "cur_advance";
      } else if (op == 2u) {
        const uint32_t len = rng.range(0u, m.bufferBytes);
        const bool force = (rng.range(0u, 5u) == 0u);
        ok = m.beginLockWrite(len, force);
        cmd = "cur_lock " + std::to_string(len) + " " + (force ? "1" : "0");
      } else {
        ok = m.endLockWrite();
        cmd = "cur_unlock";
      }
      if (!m.noReadWhileWriteOverlap()) {
        std::fprintf(stderr, "CircularCursorModel invariant broken!\n");
        return false;
      }
      if (!expectEq(cmd.c_str(), fmtCur(ok, m), oracle.query(cmd))) return false;
    }
  }
  return true;
}

bool checkEpochAndCapture(LeanOracleClient& oracle, SplitMix64& rng) {
  const uint32_t maxEps[] = {4u, 64u, 1000u};
  for (uint32_t maxEp : maxEps) {
    dxca::protocol::EpochLifetimeModel m{};
    m.maxEpoch = maxEp;
    if (!expectEq("ep_init", fmtEp(true, m), oracle.query("ep_init " + std::to_string(maxEp)))) {
      return false;
    }
    for (int step = 0; step < 100; ++step) {
      const uint32_t op = rng.range(0u, 3u);
      bool ok = false;
      std::string cmd;
      switch (op) {
        case 0u:
          ok = m.startRender();
          cmd = "ep_start";
          break;
        case 1u:
          ok = m.finishRender();
          cmd = "ep_finish";
          break;
        case 2u:
          ok = m.retireSlab();
          cmd = "ep_retire";
          break;
        default:
          ok = m.reclaimSlab();
          cmd = "ep_reclaim";
          break;
      }
      if (!m.noUseAfterFree()) {
        std::fprintf(stderr, "EpochLifetimeModel invariant broken!\n");
        return false;
      }
      if (!expectEq(cmd.c_str(), fmtEp(ok, m), oracle.query(cmd))) return false;
    }
  }

  const uint32_t capSizes[] = {4u, 32u, 256u};
  for (uint32_t cap : capSizes) {
    dxca::protocol::CaptureRingModel m{};
    m.capacity = cap;
    m.maxWrite = cap * 32u;
    const std::string initCmd =
        "cap_init " + std::to_string(cap) + " " + std::to_string(m.maxWrite);
    if (!expectEq("cap_init", fmtCap(true, m), oracle.query(initCmd))) return false;
    for (int step = 0; step < 100; ++step) {
      const uint32_t n = rng.range(0u, cap + 4u);
      bool ok = false;
      std::string cmd;
      if (rng.range(0u, 2u) != 0u) {
        ok = m.produceChunk(n);
        cmd = "cap_prod " + std::to_string(n);
      } else {
        ok = m.consumeChunk(n);
        cmd = "cap_cons " + std::to_string(n);
      }
      if (!m.readerNotAheadOfWriter() || !m.noCaptureRingOverflow()) {
        std::fprintf(stderr, "CaptureRingModel invariant broken!\n");
        return false;
      }
      if (!expectEq(cmd.c_str(), fmtCap(ok, m), oracle.query(cmd))) return false;
    }
  }
  return true;
}

bool checkWireValidate(LeanOracleClient& oracle, SplitMix64& rng) {
  // DXHR v1
  for (int i = 0; i < 80; ++i) {
    const uint32_t magic = (i % 4 == 0) ? 0x12345678u : dxca::protocol::kDxhrMagic;
    const uint64_t fszChoices[] = {0u, 19u, 20u, 30979u, 30980u, 65536u, 4u * 1024u * 1024u,
                                   4u * 1024u * 1024u + 1u};
    const uint64_t fsz = fszChoices[rng.range(0u, 7u)];
    const uint32_t az = (i % 5 == 0) ? rng.range(0u, 40u) : 24u;
    const uint32_t el = (i % 6 == 0) ? rng.range(0u, 10u) : 5u;
    const uint32_t taps = (i % 7 == 0) ? 64u : 32u;
    const bool ok = dxca::protocol::validateDxhrV1Header(magic, fsz, az, el, taps);
    std::ostringstream cmd;
    cmd << "val_dxhr_v1 " << magic << ' ' << fsz << ' ' << az << ' ' << el << ' ' << taps;
    if (!expectEq("val_dxhr_v1", ok ? "1" : "0", oracle.query(cmd.str()))) return false;
  }

  // DTTS v1
  for (int i = 0; i < 60; ++i) {
    const uint32_t magic = (i % 4 == 0) ? 0u : dxca::protocol::kDttsMagic;
    const uint16_t ver = (i % 5 == 0) ? 2u : 1u;
    const uint32_t status = (i % 6 == 0) ? 1u : 0u;
    const uint32_t payloadChoices[] = {0u, 1024u, 32u * 1024u * 1024u, 32u * 1024u * 1024u + 1u,
                                       0xFFFFFFFFu};
    const uint32_t payload = payloadChoices[rng.range(0u, 4u)];
    const bool ok = dxca::protocol::validateDttsResponseHeader(magic, ver, status, payload);
    std::ostringstream cmd;
    cmd << "val_dtts " << magic << ' ' << ver << ' ' << status << ' ' << payload;
    if (!expectEq("val_dtts", ok ? "1" : "0", oracle.query(cmd.str()))) return false;
  }

  // DHTR v1
  for (int i = 0; i < 60; ++i) {
    const uint64_t lenChoices[] = {0u, 8u, 23u, 24u, 64u};
    const uint64_t len = lenChoices[rng.range(0u, 4u)];
    const uint32_t magic = (i % 4 == 0) ? 0x11111111u : dxca::protocol::kDhtrMagic;
    const uint16_t ver = (i % 5 == 0) ? 2u : 1u;
    const uint16_t flags = static_cast<uint16_t>(rng.range(0u, 3u));
    const auto act = dxca::protocol::validateDhtrDatagramHeader(len, magic, ver, flags);
    std::ostringstream cmd;
    cmd << "val_dhtr " << len << ' ' << magic << ' ' << ver << ' ' << flags;
    if (!expectEq("val_dhtr", std::to_string(static_cast<uint32_t>(act)),
                  oracle.query(cmd.str()))) {
      return false;
    }
  }

  // XACT WBND header + slice + name slice (including 32-bit overflow adversarial inputs)
  for (int i = 0; i < 80; ++i) {
    const uint32_t magic = (i % 5 == 0) ? 0u : dxca::protocol::kWbndMagic;
    const uint32_t verChoices[] = {39u, 40u, 42u, 46u, 64u, 65u};
    const uint32_t ver = verChoices[rng.range(0u, 5u)];
    const uint64_t fsz = rng.range(40u, 16384u);
    const uint32_t bOff = rng.range(0u, 128u);
    const uint32_t bLen = rng.range(64u, 256u);
    const uint32_t mOff = rng.range(0u, 512u);
    const uint32_t mLen = rng.range(0u, 4096u);
    const uint32_t wOff = rng.range(0u, 2048u);
    const uint32_t wLen = rng.range(0u, 8192u);
    const uint32_t cnt = (i % 9 == 0) ? 65537u : rng.range(0u, 64u);
    const uint32_t elemSz = rng.range(0u, 48u);
    const bool compact = (i % 2 == 0);
    const bool ok = dxca::protocol::validateWaveBankHeader(magic, ver, fsz, bOff, bLen, mOff, mLen,
                                                           wOff, wLen, cnt, elemSz, compact);
    std::ostringstream cmd;
    cmd << "val_wbnd " << magic << ' ' << ver << ' ' << fsz << ' ' << bOff << ' ' << bLen << ' '
        << mOff << ' ' << mLen << ' ' << wOff << ' ' << wLen << ' ' << cnt << ' ' << elemSz << ' '
        << (compact ? 1u : 0u);
    if (!expectEq("val_wbnd", ok ? "1" : "0", oracle.query(cmd.str()))) return false;
  }

  // Wave slice & name slice with 32-bit multiplication wrap probes
  for (int i = 0; i < 60; ++i) {
    const uint64_t fsz = rng.range(0u, 65536u);
    const uint32_t base = (i == 0) ? 0xFFFFFF00u : rng.range(0u, 4096u);
    const uint32_t off = (i == 0) ? 0x200u : rng.range(0u, 4096u);
    const uint32_t len = (i == 1) ? 0u : rng.range(1u, 4096u);
    const bool okSlice = dxca::protocol::validateWaveEntrySlice(fsz, base, off, len);
    std::ostringstream cmdS;
    cmdS << "val_wbnd_slice " << fsz << ' ' << base << ' ' << off << ' ' << len;
    if (!expectEq("val_wbnd_slice", okSlice ? "1" : "0", oracle.query(cmdS.str()))) return false;

    const uint32_t nOff = rng.range(0u, 256u);
    const uint32_t nLen = rng.range(0u, 4096u);
    const uint32_t elemSz = (i == 2) ? 0x80000000u : rng.range(0u, 128u);
    const uint32_t idx = (i == 2) ? 1u : rng.range(0u, 32u);
    const bool okName = dxca::protocol::validateWaveEntryNameSlice(fsz, nOff, nLen, elemSz, idx);
    std::ostringstream cmdN;
    cmdN << "val_wbnd_name " << fsz << ' ' << nOff << ' ' << nLen << ' ' << elemSz << ' ' << idx;
    if (!expectEq("val_wbnd_name", okName ? "1" : "0", oracle.query(cmdN.str()))) return false;
  }

  return true;
}

bool checkVoiceAndSwitch(LeanOracleClient& oracle, SplitMix64& rng) {
  // XAudio2GraphModel
  const uint32_t queues[] = {2u, 4u, 32u};
  for (uint32_t mq : queues) {
    dxca::protocol::XAudio2GraphModel m{};
    m.maxQueue = mq;
    m.maxProcessed = 128u;
    const std::string initCmd = "xa2_init " + std::to_string(mq) + " 128";
    if (!expectEq("xa2_init", fmtXa2(true, m), oracle.query(initCmd))) return false;
    for (int step = 0; step < 100; ++step) {
      const uint32_t op = rng.range(0u, 6u);
      bool ok = false;
      std::string cmd;
      switch (op) {
        case 0u:
          ok = m.submitBuffer();
          cmd = "xa2_submit";
          break;
        case 1u:
          ok = m.flushBuffers();
          cmd = "xa2_flush";
          break;
        case 2u:
          ok = m.routeToSubmix();
          cmd = "xa2_to_submix";
          break;
        case 3u:
          ok = m.routeToMaster();
          cmd = "xa2_to_master";
          break;
        case 4u:
          ok = m.processTick();
          cmd = "xa2_tick";
          break;
        case 5u:
          ok = m.destroySubmix();
          cmd = "xa2_destroy_submix";
          break;
        default:
          ok = m.destroySource();
          cmd = "xa2_destroy_source";
          break;
      }
      if (!m.noDanglingSendTarget() || !m.queueDepthBounded()) {
        std::fprintf(stderr, "XAudio2GraphModel invariant broken!\n");
        return false;
      }
      if (!expectEq(cmd.c_str(), fmtXa2(ok, m), oracle.query(cmd))) return false;
    }
  }

  // HotSwitchModel
  const uint32_t rates[] = {0u, 44100u, 48000u, 96000u, 192000u};
  for (int trial = 0; trial < 3; ++trial) {
    dxca::protocol::HotSwitchModel m{};
    m.maxSwitches = 32u;
    m.configuredRate = 48000u;
    m.pendingRate = 48000u;
    m.lastMixedRate = 48000u;
    if (!expectEq("hs_init", fmtHs(true, m), oracle.query("hs_init 32 48000"))) return false;
    for (int step = 0; step < 100; ++step) {
      const uint32_t op = rng.range(0u, 4u);
      bool ok = false;
      std::string cmd;
      switch (op) {
        case 0u:
          ok = m.enterCallback();
          cmd = "hs_enter";
          break;
        case 1u:
          ok = m.exitCallback();
          cmd = "hs_exit";
          break;
        case 2u: {
          const uint32_t r = rates[rng.range(0u, 4u)];
          ok = m.requestSwitch(r);
          cmd = "hs_req " + std::to_string(r);
          break;
        }
        case 3u:
          ok = m.pauseForSwitch();
          cmd = "hs_pause";
          break;
        default:
          ok = m.completeSwitchBarrier();
          cmd = "hs_complete";
          break;
      }
      if (!m.noStaleRateMix()) {
        std::fprintf(stderr, "HotSwitchModel invariant broken!\n");
        return false;
      }
      if (!expectEq(cmd.c_str(), fmtHs(ok, m), oracle.query(cmd))) return false;
    }
  }
  return true;
}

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
    const std::string initCmd = "wasapi_init " + std::to_string(bf) + " " + std::to_string(m.maxTotal);
    if (!expectEq("wasapi_init", fmtWasapi(true, m), oracle.query(initCmd))) return false;
    for (int step = 0; step < 100; ++step) {
      const uint32_t op = rng.range(0u, 5u);
      bool ok = false;
      std::string cmd;
      switch (op) {
        case 0u: ok = m.startStream(); cmd = "wasapi_start"; break;
        case 1u: ok = m.stopStream(); cmd = "wasapi_stop"; break;
        case 2u: ok = m.rewindStream(); cmd = "wasapi_rewind"; break;
        case 3u: ok = m.writeFrames(); cmd = "wasapi_write"; break;
        case 4u: ok = m.advancePlay(); cmd = "wasapi_play"; break;
        default: ok = m.consumeEvent(); cmd = "wasapi_consume"; break;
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
      cmd << "wasapi_pad " << tracker.writtenFramesTotal << ' ' << tracker.playedFramesTotal
          << ' ' << kBufFrames;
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
        case 0u: ok = m.createBuffers(); cmd = "asio_create"; break;
        case 1u: ok = m.startPump(); cmd = "asio_start"; break;
        case 2u: ok = m.beginBufferSwitch(); cmd = "asio_begin"; break;
        case 3u: ok = m.endBufferSwitch(); cmd = "asio_end"; break;
        case 4u: ok = m.stopPump(); cmd = "asio_stop"; break;
        case 5u: ok = m.disposeBuffers(); cmd = "asio_dispose"; break;
        default: ok = m.finishDispose(); cmd = "asio_finish"; break;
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
        case 0u: ok = m.startMidi(); cmd = "midi_start"; break;
        case 1u: ok = m.stopMidi(); cmd = "midi_stop"; break;
        case 2u: ok = m.resetMidi(); cmd = "midi_reset"; break;
        case 3u: ok = m.ingestShort(); cmd = "midi_short"; break;
        case 4u: ok = m.ingestSysExStart(); cmd = "midi_sysex_start"; break;
        case 5u: ok = m.ingestSysExEnd(); cmd = "midi_sysex_end"; break;
        default: ok = m.pollEvent(); cmd = "midi_poll"; break;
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

bool checkPoolAndQueue(LeanOracleClient& oracle, SplitMix64& rng) {
  // SharedPcmPool upload & patch bounds
  for (int i = 0; i < 80; ++i) {
    const uint64_t poolSz = rng.range(0u, 65536u);
    const uint32_t off = (i == 0) ? 0xFFFFFF00u : rng.range(0u, 65536u);
    const uint32_t len = (i == 0) ? 0x200u : rng.range(0u, 16384u);
    const bool allowEmpty = (i % 2 == 0);
    const bool okP = dxca::protocol::validatePcmPoolSlice(poolSz, off, len, allowEmpty);
    std::ostringstream cp;
    cp << "val_pcm_pool " << poolSz << ' ' << off << ' ' << len << ' ' << (allowEmpty ? 1u : 0u);
    if (!expectEq("val_pcm_pool", okP ? "1" : "0", oracle.query(cp.str()))) return false;

    const uint64_t dstSz = rng.range(0u, 65536u);
    const uint32_t dstOff = rng.range(0u, 65536u);
    const bool okPatch = dxca::protocol::validatePcmBufferPatch(poolSz, off, len, dstSz, dstOff);
    std::ostringstream cpa;
    cpa << "val_pcm_patch " << poolSz << ' ' << off << ' ' << len << ' ' << dstSz << ' ' << dstOff;
    if (!expectEq("val_pcm_patch", okPatch ? "1" : "0", oracle.query(cpa.str()))) return false;
  }

  // Live production XAudio2QueueShadow vs Lean PoolAndQueue (including repeated idempotent polls!)
  for (int trial = 0; trial < 3; ++trial) {
    dxca::xaudio2::XAudio2QueueShadow q;
    q.reset();
    q.setBytesPerFrame(4u);
    std::vector<dxca::xaudio2::XaCallbackEvent> events;
    uint32_t totalEnq = 0u;
    uint32_t totalComp = 0u;
    uint32_t totalFlushed = 0u;
    uint32_t rawProcessed = 0u;

    if (!expectEq("xa2q_init", "0 0 0 0 0 0", oracle.query("xa2q_init"))) return false;

    for (int step = 0; step < 80; ++step) {
      const uint32_t op = rng.range(0u, 5u);
      if (op == 0u || op == 1u) {
        q.enqueue({.context = static_cast<uintptr_t>(0x100u + totalEnq),
                   .decodedFrames = 256u,
                   .decodedBytes = 1024u,
                   .effectiveFrames = 256u,
                   .endOfStream = false,
                   .loopCount = 0u});
        ++totalEnq;
        std::ostringstream cpp;
        cpp << q.buffersQueued() << ' ' << q.processedWatermark() << ' ' << totalEnq << ' '
            << totalComp << ' ' << totalFlushed << " 0";
        if (!expectEq("xa2q_enq", cpp.str(), oracle.query("xa2q_enq"))) return false;
      } else if (op == 2u || op == 3u) {
        // Deliberately repeat the same rawProcessed half the time to stress idempotence!
        if (op == 2u) {
          rawProcessed += rng.range(0u, 3u);
        }
        q.advanceCursor(0u, rawProcessed, events);
        uint32_t ended = 0u;
        for (const auto& ev : events) {
          if (ev.kind == dxca::xaudio2::XaCallbackEvent::Kind::BufferEnd) {
            ++ended;
          }
        }
        totalComp += ended;
        std::ostringstream cpp;
        cpp << q.buffersQueued() << ' ' << q.processedWatermark() << ' ' << totalEnq << ' '
            << totalComp << ' ' << totalFlushed << ' ' << ended;
        if (!expectEq("xa2q_adv", cpp.str(),
                      oracle.query("xa2q_adv " + std::to_string(rawProcessed)))) {
          return false;
        }
      } else if (op == 4u) {
        const uint32_t fl = q.flush(events);
        totalFlushed += fl;
        std::ostringstream cpp;
        cpp << q.buffersQueued() << ' ' << q.processedWatermark() << ' ' << totalEnq << ' '
            << totalComp << ' ' << totalFlushed << ' ' << fl;
        if (!expectEq("xa2q_flush", cpp.str(), oracle.query("xa2q_flush"))) return false;
      } else {
        const uint32_t syncTarget = rawProcessed + rng.range(0u, 3u);
        q.syncProcessedWatermark(syncTarget);
        rawProcessed = syncTarget;
        std::ostringstream cpp;
        cpp << q.buffersQueued() << ' ' << q.processedWatermark() << ' ' << totalEnq << ' '
            << totalComp << ' ' << totalFlushed << " 0";
        if (!expectEq("xa2q_sync", cpp.str(),
                      oracle.query("xa2q_sync " + std::to_string(syncTarget)))) {
          return false;
        }
      }
    }
  }
  return true;
}

bool checkRtRings(LeanOracleClient& oracle, SplitMix64& rng) {
  // Live production RtTraceRing (kCapacity = 4096) vs Lean MonotoneSpscRing
  {
    dxca::tracing::RtTraceRing ring{};
    const uint32_t cap = dxca::tracing::RtTraceRing::kCapacity;
    if (!expectEq("spsc_init", "ok 0 0 0", oracle.query("spsc_init " + std::to_string(cap)))) {
      return false;
    }
    uint64_t wModel = 0u;
    uint64_t rModel = 0u;
    // Fill slightly past capacity to exercise overflow drops, then drain & interleave.
    for (uint32_t i = 0u; i < cap + 16u; ++i) {
      dxca::tracing::DxcaTraceEvent ev{};
      const bool ok = ring.tryPush(ev);
      if (ok) ++wModel;
      std::ostringstream cpp;
      cpp << (ok ? "ok" : "err") << ' ' << wModel << ' ' << rModel << ' ' << ring.droppedCount();
      if (!expectEq("spsc_push", cpp.str(), oracle.query("spsc_push"))) return false;
    }
    for (int step = 0; step < 200; ++step) {
      if (rng.range(0u, 1u) == 0u) {
        dxca::tracing::DxcaTraceEvent ev{};
        const bool ok = ring.tryPush(ev);
        if (ok) ++wModel;
        std::ostringstream cpp;
        cpp << (ok ? "ok" : "err") << ' ' << wModel << ' ' << rModel << ' ' << ring.droppedCount();
        if (!expectEq("spsc_push", cpp.str(), oracle.query("spsc_push"))) return false;
      } else {
        dxca::tracing::DxcaTraceEvent out{};
        const bool ok = ring.tryPop(out);
        if (ok) ++rModel;
        std::ostringstream cpp;
        cpp << (ok ? "ok" : "err") << ' ' << wModel << ' ' << rModel << ' ' << ring.droppedCount();
        if (!expectEq("spsc_pop", cpp.str(), oracle.query("spsc_pop"))) return false;
      }
    }
  }

  // One-empty-slot RtCmdRing & Per-Voice circular queue
  for (uint32_t cap : {2u, 8u, 64u}) {
    uint32_t w = 0u, r = 0u;
    if (!expectEq("rtcmd_init", "ok 0 0 0", oracle.query("rtcmd_init " + std::to_string(cap)))) {
      return false;
    }
    for (int step = 0; step < 80; ++step) {
      bool ok = false;
      std::string cmd;
      if (rng.range(0u, 1u) == 0u) {
        const uint32_t next = (w + 1u) % cap;
        if (next != r) {
          w = next;
          ok = true;
        }
        cmd = "rtcmd_push";
      } else {
        if (r != w) {
          r = (r + 1u) % cap;
          ok = true;
        }
        cmd = "rtcmd_pop";
      }
      const uint32_t used = (w >= r) ? (w - r) : (cap - r + w);
      std::ostringstream cpp;
      cpp << (ok ? "ok" : "err") << ' ' << w << ' ' << r << ' ' << used;
      if (!expectEq(cmd.c_str(), cpp.str(), oracle.query(cmd))) return false;
    }
  }

  {
    const uint32_t cap = 16u;
    uint32_t head = 0u, count = 0u, processed = 0u;
    if (!expectEq("vq_init", "ok 0 0 0 0", oracle.query("vq_init 16"))) return false;
    for (int step = 0; step < 80; ++step) {
      const uint32_t op = rng.range(0u, 4u);
      bool ok = false;
      uint32_t tail = 0u;
      std::string cmd;
      if (op <= 1u) {
        if (count < cap) {
          tail = (head + count) % cap;
          ++count;
          ok = true;
        }
        cmd = "vq_enq";
      } else if (op <= 3u) {
        if (count > 0u) {
          head = (head + 1u) % cap;
          --count;
          ++processed;
          ok = true;
        }
        cmd = "vq_consume";
      } else {
        head = 0u;
        count = 0u;
        ok = true;
        cmd = "vq_reset";
      }
      std::ostringstream cpp;
      cpp << (ok ? "ok" : "err") << ' ' << head << ' ' << count << ' ' << processed << ' ' << tail;
      if (!expectEq(cmd.c_str(), cpp.str(), oracle.query(cmd))) return false;
    }
  }

  // Live production MixerRt RT command ring saturation & drain check against Lean RtCmdRing.
  {
    auto mixer = std::make_unique<dxca::dsp::MixerRt>();
    mixer->reset();
    const uint32_t cap = dxca::dsp::kRtCmdCapacity;
    if (!expectEq("live_rtcmd_init", "ok 0 0 0", oracle.query("rtcmd_init " + std::to_string(cap)))) {
      return false;
    }
    dxca::dsp::RtCommand nopCmd{};
    nopCmd.op = dxca::dsp::RtOp::SetGlobalModel;
    uint32_t pushed = 0u;
    for (uint32_t i = 0u; i < cap + 4u; ++i) {
      const bool ok = mixer->tryPushCommand(nopCmd);
      const std::string leanOut = oracle.query("rtcmd_push");
      const bool leanOk = leanOut.rfind("ok ", 0) == 0;
      if (ok != leanOk) {
        std::fprintf(stderr, "live MixerRt::tryPushCommand mismatch at i=%u (cpp=%d lean=%s)\n",
                     i, ok ? 1 : 0, leanOut.c_str());
        return false;
      }
      if (ok) ++pushed;
    }
    if (pushed != cap - 1u) {
      std::fprintf(stderr, "live MixerRt::tryPushCommand cap-1 mismatch: %u != %u\n", pushed, cap - 1u);
      return false;
    }
    std::array<float, 64u * 2u> outStereo{};
    mixer->renderBlock(outStereo.data(), 64u, 48000u, nullptr, 0u);
    for (uint32_t i = 0u; i < pushed; ++i) {
      const std::string leanOut = oracle.query("rtcmd_pop");
      if (leanOut.rfind("ok ", 0) != 0) {
        std::fprintf(stderr, "live MixerRt drain mismatch at pop=%u (%s)\n", i, leanOut.c_str());
        return false;
      }
    }
    if (!mixer->tryPushCommand(nopCmd)) {
      std::fprintf(stderr, "live MixerRt::tryPushCommand failed after full renderBlock drain\n");
      return false;
    }
  }
  return true;
}

bool checkBridgeRoundTrip(LeanOracleClient& oracle, SplitMix64& rng) {
  // PE Writer Plan + end-to-end C++ drainStep round-trip vs Lean BridgeRoundTrip
  const uint32_t caps[] = {256u, 512u, 4096u, 262144u};
  const uint32_t pbs[] = {0u, 8u, 16u, 32u, 64u, 256u, 264u, 12u};
  for (int i = 0; i < 200; ++i) {
    const uint32_t cap = caps[rng.range(0u, 3u)];
    const uint64_t r = static_cast<uint64_t>(rng.range(0u, 4096u)) * 8u;
    const uint64_t w = r + static_cast<uint64_t>(rng.range(0u, cap / 8u + 4u)) * 8u;
    const uint32_t pb = pbs[rng.range(0u, 7u)];
    const auto plan = dxca::protocol::planPeControlWrite(cap, r, w, pb);
    std::ostringstream cpp;
    if (!plan.ok) {
      cpp << "0 0 0 0 0";
    } else {
      cpp << "1 " << static_cast<uint32_t>(plan.mode) << ' ' << plan.nopPayloadBytes << ' '
          << plan.pktRingPos << ' ' << plan.nextWrite;
    }
    std::ostringstream cmd;
    cmd << "pe_write_plan " << cap << ' ' << r << ' ' << w << ' ' << pb;
    if (!expectEq("pe_write_plan", cpp.str(), oracle.query(cmd.str()))) return false;

    // Also verify end-to-end C++ round-trip: planPeControlWrite -> stepControlRingDrain!
    if (plan.ok) {
      if (plan.mode == dxca::protocol::PeWriteMode::Direct) {
        const auto d = dxca::protocol::stepControlRingDrain(cap, w, plan.nextWrite, pb);
        if (d.action != dxca::protocol::ControlRingDrainAction::DispatchPacket ||
            d.ringPos != plan.pktRingPos || d.payloadBytes != pb ||
            d.nextRead != plan.nextWrite) {
          std::fprintf(stderr, "PE->Unix direct round-trip mismatch!\n");
          return false;
        }
      } else if (plan.mode == dxca::protocol::PeWriteMode::WrapPad) {
        const auto d1 = dxca::protocol::stepControlRingDrain(cap, w, plan.nextWrite, 0u);
        const auto d2 = dxca::protocol::stepControlRingDrain(cap, d1.nextRead, plan.nextWrite, pb);
        if (d1.action != dxca::protocol::ControlRingDrainAction::SkipWrapPad ||
            d2.action != dxca::protocol::ControlRingDrainAction::DispatchPacket ||
            d2.ringPos != 0u || d2.payloadBytes != pb || d2.nextRead != plan.nextWrite) {
          std::fprintf(stderr, "PE->Unix wrapPad round-trip mismatch!\n");
          return false;
        }
      } else if (plan.mode == dxca::protocol::PeWriteMode::WrapNop) {
        const auto d1 =
            dxca::protocol::stepControlRingDrain(cap, w, plan.nextWrite, plan.nopPayloadBytes);
        const auto d2 = dxca::protocol::stepControlRingDrain(cap, d1.nextRead, plan.nextWrite, pb);
        if (d1.action != dxca::protocol::ControlRingDrainAction::DispatchPacket ||
            d1.payloadBytes != plan.nopPayloadBytes ||
            d2.action != dxca::protocol::ControlRingDrainAction::DispatchPacket ||
            d2.ringPos != 0u || d2.payloadBytes != pb || d2.nextRead != plan.nextWrite) {
          std::fprintf(stderr, "PE->Unix wrapNop round-trip mismatch!\n");
          return false;
        }
      }
    }
  }

  // PE SharedPcmPool Allocator (including non-pow2 alignments like 24 and wrap-flush)
  const uint32_t aligns[] = {0u, 8u, 16u, 24u, 32u, 64u, 256u};
  for (int i = 0; i < 120; ++i) {
    const uint32_t poolSz = (i < 3) ? i : rng.range(256u, 65536u);
    const uint32_t cur = rng.range(0u, poolSz + 64u);
    const uint32_t sz = (i % 7 == 0) ? 0u : rng.range(1u, poolSz);
    const uint32_t align = aligns[rng.range(0u, 6u)];
    const auto p = dxca::protocol::planPcmPoolAlloc(poolSz, cur, sz, align);
    std::ostringstream cpp;
    if (!p.ok) {
      cpp << "0 0 0 0";
    } else {
      cpp << "1 " << p.offset << ' ' << p.nextCursor << ' ' << (p.needsFlush ? 1u : 0u);
    }
    std::ostringstream cmd;
    cmd << "pcm_alloc_plan " << poolSz << ' ' << cur << ' ' << sz << ' ' << align;
    if (!expectEq("pcm_alloc_plan", cpp.str(), oracle.query(cmd.str()))) return false;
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
            lgen != sq.generation() || (lsp != 0u) != sq.isSpeaking() ||
            (lrun != 0u) != running) {
          std::fprintf(stderr, "SapiQueueState enqueue mismatch with Lean: '%s'\n", leanOut.c_str());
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
            lgen != sq.generation() || (lsp != 0u) != sq.isSpeaking() ||
            (lrun != 0u) != running) {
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

bool checkIdSpace(LeanOracleClient& oracle) {
  struct RangeDef {
    const char* name;
    uint32_t base;
    uint32_t count;
  };
  auto checkTable = [&](const char* label, const std::vector<RangeDef>& ranges,
                        uint32_t cap) -> bool {
    for (size_t i = 0; i < ranges.size(); ++i) {
      std::ostringstream cw;
      cw << "id_within " << ranges[i].base << ' ' << ranges[i].count << ' ' << cap;
      if (!expectEq(label, "1", oracle.query(cw.str()))) return false;
      for (size_t j = i + 1; j < ranges.size(); ++j) {
        std::ostringstream cd;
        cd << "id_disjoint " << ranges[i].base << ' ' << ranges[i].count << ' '
           << ranges[j].base << ' ' << ranges[j].count;
        if (!expectEq(label, "1", oracle.query(cd.str()))) return false;
      }
    }
    return true;
  };

  if (!checkTable("id_voices",
                  {{"openal", DXCA_OPENAL_VOICE_BASE, DXCA_OPENAL_VOICE_COUNT},
                   {"dsound", DXCA_DSOUND_VOICE_BASE, DXCA_DSOUND_VOICE_COUNT},
                   {"xaudio2", DXCA_XAUDIO2_VOICE_BASE, DXCA_XAUDIO2_VOICE_COUNT},
                   {"xact", DXCA_XACT_VOICE_BASE, DXCA_XACT_VOICE_COUNT},
                   {"wasapi", DXCA_WASAPI_VOICE_BASE, DXCA_WASAPI_VOICE_COUNT},
                   {"sapi", DXCA_SAPI_VOICE_BASE, DXCA_SAPI_VOICE_COUNT},
                   {"asio", DXCA_ASIO_VOICE_BASE, DXCA_ASIO_VOICE_COUNT},
                   {"dmusic", DXCA_DMUS_VOICE_BASE, DXCA_DMUS_VOICE_COUNT}},
                  DXCA_ID_MAX_VOICES)) {
    return false;
  }
  if (!checkTable("id_buffers",
                  {{"openal", DXCA_OPENAL_BUFFER_BASE, DXCA_OPENAL_BUFFER_COUNT},
                   {"dsound", DXCA_DSOUND_BUFFER_BASE, DXCA_DSOUND_BUFFER_COUNT},
                   {"xaudio2", DXCA_XAUDIO2_BUFFER_BASE, DXCA_XAUDIO2_BUFFER_COUNT},
                   {"xact", DXCA_XACT_BUFFER_BASE, DXCA_XACT_BUFFER_COUNT},
                   {"dmusic", DXCA_DMUS_BUFFER_BASE, DXCA_DMUS_BUFFER_COUNT},
                   {"asio", DXCA_ASIO_BUFFER_BASE, DXCA_ASIO_BUFFER_COUNT},
                   {"wasapi", DXCA_WASAPI_BUFFER_BASE, DXCA_WASAPI_BUFFER_COUNT},
                   {"sapi", DXCA_SAPI_BUFFER_BASE, DXCA_SAPI_BUFFER_COUNT}},
                  DXCA_ID_MAX_BUFFERS)) {
    return false;
  }
  if (!checkTable("id_effects",
                  {{"openal", DXCA_OPENAL_EFFECT_BASE, DXCA_OPENAL_EFFECT_COUNT},
                   {"dsound_fx", DXCA_DSOUND_FX_EFFECT_BASE, DXCA_DSOUND_FX_EFFECT_COUNT},
                   {"dsound_eax", DXCA_DSOUND_EAX_EFFECT_BASE, DXCA_DSOUND_EAX_EFFECT_COUNT},
                   {"openal_eax20", DXCA_OPENAL_EAX20_EFFECT_ID, 1u},
                   {"xaudio2_fx", DXCA_XAUDIO2_FX_EFFECT_ID, 1u},
                   {"xaudio2_reverb", DXCA_XAUDIO2_REVERB_EFFECT_ID, 1u}},
                  DXCA_ID_MAX_EFX_EFFECTS)) {
    return false;
  }
  if (!checkTable("id_filters",
                  {{"openal", DXCA_OPENAL_FILTER_BASE, DXCA_OPENAL_FILTER_COUNT},
                   {"xaudio2", DXCA_XAUDIO2_FILTER_BASE, DXCA_XAUDIO2_FILTER_COUNT}},
                  DXCA_ID_MAX_EFX_FILTERS)) {
    return false;
  }
  return true;
}

bool checkRtPeripherals(LeanOracleClient& oracle, SplitMix64& rng) {
  // Capture ring split-copy planner vs Lean RtPeripherals.planCaptureRingPush
  for (int i = 0; i < 80; ++i) {
    const uint32_t cap = (i == 0) ? 0u : rng.range(16u, 4096u);
    const uint64_t r = rng.range(0u, 8192u);
    const uint64_t w = (i % 7 == 0 && r > 16u) ? (r - 16u) : (r + rng.range(0u, cap + 64u));
    const uint32_t sz = (i == 1) ? 0u : rng.range(1u, cap * 2u + 32u);
    const auto p = dxca::protocol::planCaptureRingPush(w, r, cap, sz);
    std::ostringstream cpp;
    if (!p.valid) {
      cpp << "0 0 0 0 0 0 0 0";
    } else {
      cpp << "1 " << p.srcSkip << ' ' << p.writeLen << ' ' << p.pos << ' ' << p.firstLen << ' '
          << p.secondLen << ' ' << p.overrunDelta << ' ' << p.nextWriteOff;
    }
    std::ostringstream cmd;
    cmd << "cap_push_plan " << w << ' ' << r << ' ' << cap << ' ' << sz;
    if (!expectEq("cap_push_plan", cpp.str(), oracle.query(cmd.str()))) return false;
  }

  // Live production rtPushCapturedPcm against Lean planCaptureRingPush
  {
    constexpr uint32_t kCap = 128u;
    DxcaSharedCaptureRingHeader hdr{};
    hdr.magic = DXCA_CAPTURE_RING_MAGIC;
    hdr.capacityBytes = kCap;
    std::array<uint8_t, kCap> ringBuf{};
    std::array<uint8_t, 256u> payload{};
    for (size_t i = 0u; i < payload.size(); ++i) {
      payload[i] = static_cast<uint8_t>(i & 0xFFu);
    }
    uint64_t expectedOverruns = 0u;
    for (int step = 0; step < 60; ++step) {
      const uint32_t sz = rng.range(1u, 192u);
      const uint64_t wBefore = hdr.writeByteOffset;
      const uint64_t rBefore = hdr.readByteOffset;
      const auto plan = dxca::protocol::planCaptureRingPush(wBefore, rBefore, kCap, sz);
      dxca::coreaudio::rtPushCapturedPcm(&hdr, ringBuf.data(), kCap, payload.data(), sz);
      expectedOverruns += plan.overrunDelta;
      if (hdr.writeByteOffset != plan.nextWriteOff || hdr.overrunCount != expectedOverruns) {
        std::fprintf(stderr, "live rtPushCapturedPcm mismatch at step %d\n", step);
        return false;
      }
      if (rng.range(0u, 1u) == 0u && hdr.writeByteOffset > hdr.readByteOffset) {
        const uint64_t avail = std::min<uint64_t>(hdr.writeByteOffset - hdr.readByteOffset, kCap);
        hdr.readByteOffset += rng.range(1u, static_cast<uint32_t>(avail));
      }
    }
  }

  // Exhaustive MIDI 1.0 short message status length check across all 256 byte values
  for (uint32_t st = 0u; st < 256u; ++st) {
    const uint32_t len = dxca::protocol::encodeMidiShortMsgLen(static_cast<uint8_t>(st));
    std::ostringstream cmd;
    cmd << "midi_short_len " << st;
    if (!expectEq("midi_short_len", std::to_string(len), oracle.query(cmd.str()))) return false;
  }

  // MIDI SysEx framing state transitions (data, real-time interleaved, EOX, status abort, cap=256)
  const uint32_t testAccum[] = {0u, 1u, 128u, 255u, 256u};
  const uint8_t testBytes[] = {0x00u, 0x40u, 0x7Fu, 0x80u, 0x90u, 0xF0u, 0xF7u, 0xF8u, 0xFEu, 0xFFu};
  for (uint32_t acc : testAccum) {
    for (uint8_t b : testBytes) {
      const auto r = dxca::protocol::stepMidiInSysEx(acc, b);
      std::ostringstream cpp;
      cpp << (r.nextInSysEx ? 1u : 0u) << ' ' << (r.appendByte ? 1u : 0u) << ' '
          << (r.emitEvent ? 1u : 0u) << ' ' << r.nextAccumLen;
      std::ostringstream cmd;
      cmd << "midi_sysex_step " << acc << ' ' << static_cast<uint32_t>(b);
      if (!expectEq("midi_sysex_step", cpp.str(), oracle.query(cmd.str()))) return false;
    }
  }
  return true;
}

bool checkGraphAndHrir(LeanOracleClient& oracle, SplitMix64& rng) {
  // XAudio2 send-graph DAG edge guard across all kind & stage pairs
  for (uint32_t sk = 0u; sk <= 3u; ++sk) {
    for (uint32_t dk = 0u; dk <= 3u; ++dk) {
      for (uint32_t ss : {0u, 1u, 2u}) {
        for (uint32_t ds : {0u, 1u, 2u}) {
          const bool ok = dxca::protocol::xaudio2SendEdgeAllowed(sk, ss, dk, ds);
          std::ostringstream cmd;
          cmd << "xa2_dag_edge " << sk << ' ' << ss << ' ' << dk << ' ' << ds;
          if (!expectEq("xa2_dag_edge", ok ? "1" : "0", oracle.query(cmd.str()))) return false;
        }
      }
    }
  }

  // DXHR v2 ("DXH2") binary header validator vs Lean GraphAndHrir.validateDxhrV2Spec
  static_assert(dxca::protocol::kDxhrV2Magic != dxca::protocol::kDxhrMagic,
                "DXHR v1 and v2 magics must be strictly disjoint");
  for (int i = 0; i < 60; ++i) {
    const uint32_t magic =
        (i % 5 == 0) ? dxca::protocol::kDxhrMagic : dxca::protocol::kDxhrV2Magic;
    const uint16_t ver = (i % 7 == 0) ? 1u : 2u;
    const uint16_t flags = static_cast<uint16_t>(rng.range(0u, 5u));
    const uint32_t sr = (i % 6 == 0) ? 4000u : rng.range(8000u, 192000u);
    const uint32_t az = rng.range(0u, 76u);
    const uint32_t el = rng.range(0u, 15u);
    const uint32_t tapsArr[] = {16u, 32u, 64u, 128u};
    const uint32_t taps = tapsArr[rng.range(0u, 3u)];
    const uint64_t exact =
        (24ULL + 4ULL * el) + static_cast<uint64_t>(az) * el * (8ULL + 8ULL * taps);
    const uint64_t fileBytes = (i % 3 == 0 && exact > 0u) ? (exact - 1u)
                             : (i % 4 == 0)               ? (5ULL * 1024ULL * 1024ULL)
                                                          : exact;
    const bool ok =
        dxca::protocol::validateDxhrV2Header(magic, ver, flags, fileBytes, sr, az, el, taps);
    std::ostringstream cmd;
    cmd << "val_dxhr_v2_spec " << magic << ' ' << ver << ' ' << flags << ' ' << fileBytes << ' '
        << sr << ' ' << az << ' ' << el << ' ' << taps;
    if (!expectEq("val_dxhr_v2_spec", ok ? "1" : "0", oracle.query(cmd.str()))) return false;
  }

  // Bilinear HRIR LUT 4-corner index planner vs Lean GraphAndHrir.planHrirBilinearLookup
  for (int i = 0; i < 60; ++i) {
    const uint32_t azB = (i == 0) ? 0u : rng.range(1u, 72u);
    const uint32_t elB = (i == 1) ? 0u : rng.range(1u, 13u);
    const uint32_t azI = rng.range(0u, azB + 2u);
    const uint32_t elI = rng.range(0u, elB + 2u);
    const auto r = dxca::protocol::planHrirBilinearLookup(azB, elB, azI, elI);
    std::ostringstream cpp;
    if (!r.valid) {
      cpp << "0 0 0 0 0";
    } else {
      cpp << "1 " << r.i00 << ' ' << r.i10 << ' ' << r.i01 << ' ' << r.i11;
    }
    std::ostringstream cmd;
    cmd << "hrir_bilinear " << azB << ' ' << elB << ' ' << azI << ' ' << elI;
    if (!expectEq("hrir_bilinear", cpp.str(), oracle.query(cmd.str()))) return false;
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
  return true;
}

}  // namespace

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

  std::printf(
      "dxca-core-lean-differential-spec: PASS (15 modules: ControlRing, DrainStep, DirectSound "
      "Lock/Crossed, CircularCursor, EpochLifetime, CaptureRing, WireValidate, XAudio2Graph/DAG/"
      "QueueShadow, HotSwitch, WASAPI, ASIO, MidiInFifo, AssetCodecs, SharedPcmPool, RtRings, "
      "BridgeRoundTrip, UpperStateMachines, IdSpace, RtPeripherals, GraphAndHrir, "
      "OpenAlAndDspBounds)\n");
  return 0;
}
