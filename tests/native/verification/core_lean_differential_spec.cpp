// SPDX-License-Identifier: LGPL-2.1-or-later
#include "dsound/dsound_math.hpp"
#include "dxca/protocol/control_ring_state.hpp"
#include "dxca/protocol/frontend_protocol_state.hpp"
#include "dxca/protocol/wire_validate.hpp"

#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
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

  // DXHR v2
  for (int i = 0; i < 80; ++i) {
    const uint32_t magic = (i % 5 == 0) ? 0u : dxca::protocol::kDxhrMagic;
    const uint32_t ver = (i % 6 == 0) ? 1u : 2u;
    const uint32_t srChoices[] = {0u, 7999u, 8000u, 48000u, 192000u, 192001u};
    const uint32_t sr = srChoices[rng.range(0u, 5u)];
    const uint32_t az = (i % 7 == 0) ? 361u : rng.range(1u, 72u);
    const uint32_t el = (i % 8 == 0) ? 0u : rng.range(1u, 19u);
    const uint32_t tapsChoices[] = {16u, 32u, 64u, 128u, 256u};
    const uint32_t taps = tapsChoices[rng.range(0u, 4u)];
    const uint64_t need = 48ULL + static_cast<uint64_t>(az) * el * (4ULL + 2ULL * taps * 4ULL);
    const uint64_t fsz = (i % 3 == 0) ? (need > 0 ? need - 1ULL : 0ULL) : need;
    const bool ok = dxca::protocol::validateDxhrV2Header(magic, ver, fsz, sr, az, el, taps);
    std::ostringstream cmd;
    cmd << "val_dxhr_v2 " << magic << ' ' << ver << ' ' << fsz << ' ' << sr << ' ' << az << ' '
        << el << ' ' << taps;
    if (!expectEq("val_dxhr_v2", ok ? "1" : "0", oracle.query(cmd.str()))) return false;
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

  // Send-graph DAG edge check
  for (uint32_t s = 0u; s < 5u; ++s) {
    for (uint32_t d = 0u; d < 5u; ++d) {
      for (uint32_t sa = 0u; sa <= 1u; ++sa) {
        for (uint32_t da = 0u; da <= 1u; ++da) {
          const bool ok = dxca::protocol::sendEdgeAllowed(s, d, sa != 0u, da != 0u);
          std::ostringstream cmd;
          cmd << "dag_edge " << s << ' ' << d << ' ' << sa << ' ' << da;
          if (!expectEq("dag_edge", ok ? "1" : "0", oracle.query(cmd.str()))) return false;
        }
      }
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

}  // namespace

int main(int argc, char** argv) {
  std::string oraclePath;
  if (argc >= 2 && argv[1][0] != '\0') {
    oraclePath = argv[1];
  } else if (const char* env = std::getenv("DXCA_CORE_LEAN_ORACLE"); env && env[0] != '\0') {
    oraclePath = env;
  } else {
    oraclePath = "specs/verification/lean/.lake/build/bin/dxca-core-lean-oracle";
  }

  LeanOracleClient oracle;
  if (!oracle.start(oraclePath)) {
    std::fprintf(stderr,
                 "dxca-core-lean-differential-spec: oracle '%s' unavailable; skipping (exit 77)\n",
                 oraclePath.c_str());
    return 77;
  }

  SplitMix64 rng{};
  if (!checkControlRing(oracle, rng)) return 1;
  if (!checkCircularCursor(oracle, rng)) return 1;
  if (!checkEpochAndCapture(oracle, rng)) return 1;
  if (!checkWireValidate(oracle, rng)) return 1;
  if (!checkVoiceAndSwitch(oracle, rng)) return 1;

  std::printf(
      "dxca-core-lean-differential-spec: PASS (ControlRing, DrainStep, DirectSound Lock/Crossed, "
      "CircularCursor, EpochLifetime, CaptureRing, DXHR/DTTS/DHTR/WBND WireValidate, "
      "XAudio2Graph/DAG, HotSwitch)\n");
  return 0;
}
