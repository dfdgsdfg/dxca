// SPDX-License-Identifier: LGPL-2.1-or-later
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
    if (cmd != "ping") {
      ++queryCount_;
    }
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

  uint64_t queryCount() const noexcept { return queryCount_; }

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
  uint64_t queryCount_ = 0u;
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

  // Live production MixerRt per-voice circular queue replay (saturation + incremental consume + stop flush)
  // cross-checked against Lean RtRings.VoiceQueueState (`vq_*`).
  {
    auto mixer = std::make_unique<dxca::dsp::MixerRt>();
    mixer->reset();
    constexpr uint32_t kBufFrames = 16u;
    std::array<float, kBufFrames> monoBuf{};
    monoBuf.fill(0.25f);

    dxca::dsp::RtCommand bindCmd{};
    bindCmd.op = dxca::dsp::RtOp::BindBuffer;
    bindCmd.argU32 = 1u;
    bindCmd.bufferView.interleavedSamples = monoBuf.data();
    bindCmd.bufferView.frameCount = kBufFrames;
    bindCmd.bufferView.channels = 1u;
    bindCmd.bufferView.sampleRate = 48000u;
    bindCmd.bufferView.byteSize = kBufFrames * 2u;
    bindCmd.bufferView.bytesPerFrame = 2u;
    bindCmd.bufferView.valid = 1u;
    if (!mixer->tryPushCommand(bindCmd)) return false;

    dxca::dsp::RtCommand createCmd{};
    createCmd.op = dxca::dsp::RtOp::VoiceCreate;
    createCmd.voiceId = 1u;
    createCmd.sequenceId = 1u;
    if (!mixer->tryPushCommand(createCmd)) return false;

    dxca::dsp::RtCommand paramCmd{};
    paramCmd.op = dxca::dsp::RtOp::VoiceSetParams;
    paramCmd.voiceId = 1u;
    paramCmd.voiceParams.gain = 1.0f;
    paramCmd.voiceParams.pitch = 1.0f;
    paramCmd.voiceParams.sourceRelative = 1u;
    paramCmd.voiceParams.paramMask =
        DXCA_VPARAM_GAIN | DXCA_VPARAM_PITCH | DXCA_VPARAM_SOURCE_REL;
    if (!mixer->tryPushCommand(paramCmd)) return false;

    std::array<DxcaSharedCursorSlot, 2u> cursors{};
    std::array<float, 64u * 2u> renderScratch{};
    const uint32_t cap = dxca::dsp::kMaxVoiceQueue;
    if (!expectEq("live_vq_init", "ok 0 0 0 0", oracle.query("vq_init " + std::to_string(cap)))) {
      return false;
    }

    uint32_t seqCounter = 0u;
    uint32_t queuedCount = 0u;
    uint32_t curFramePos = 0u;
    uint32_t expectedProcessed = 0u;

    // Part A: Randomized enqueue / exact-1-buffer consume / VoiceStop flush replay
    for (int step = 0; step < 48; ++step) {
      const uint32_t op = rng.range(0u, 4u);
      if (op <= 1u) {
        // Enqueue one buffer
        ++seqCounter;
        dxca::dsp::RtCommand qCmd{};
        qCmd.op = dxca::dsp::RtOp::VoiceQueueBuffer;
        qCmd.voiceId = 1u;
        qCmd.argU32 = 1u;
        qCmd.argSeq = seqCounter;
        if (!mixer->tryPushCommand(qCmd)) return false;
        const std::string leanOut = oracle.query("vq_enq");
        const bool leanOk = leanOut.rfind("ok ", 0) == 0;
        if (leanOk != (queuedCount < cap)) {
          std::fprintf(stderr, "live MixerRt vq_enq saturation mismatch at step %d\n", step);
          return false;
        }
        if (leanOk) {
          ++queuedCount;
        }
      } else if (op <= 3u) {
        // Play + render exact frames to consume 1 buffer (if non-empty)
        dxca::dsp::RtCommand playCmd{};
        playCmd.op = dxca::dsp::RtOp::VoicePlay;
        playCmd.voiceId = 1u;
        playCmd.sequenceId = static_cast<uint32_t>(step + 10);
        if (!mixer->tryPushCommand(playCmd)) return false;
        const uint32_t framesToRender = (queuedCount > 0u) ? (kBufFrames - curFramePos + 1u) : 8u;
        mixer->renderBlock(renderScratch.data(), framesToRender, 48000u, cursors.data(), 2u);
        const std::string leanOut = oracle.query("vq_consume");
        const bool leanOk = leanOut.rfind("ok ", 0) == 0;
        if (leanOk != (queuedCount > 0u)) {
          std::fprintf(stderr, "live MixerRt vq_consume mismatch at step %d\n", step);
          return false;
        }
        if (leanOk) {
          --queuedCount;
          ++expectedProcessed;
          curFramePos = (queuedCount > 0u) ? 1u : 0u;
        }
        if (cursors[1].buffersProcessed != expectedProcessed) {
          std::fprintf(stderr,
                       "live MixerRt buffersProcessed mismatch at step %d: live=%u expected=%u\n",
                       step, cursors[1].buffersProcessed, expectedProcessed);
          return false;
        }
      } else {
        // VoiceStop flushes remaining queued entries and advances buffersProcessed to last seq
        dxca::dsp::RtCommand stopCmd{};
        stopCmd.op = dxca::dsp::RtOp::VoiceStop;
        stopCmd.voiceId = 1u;
        stopCmd.sequenceId = static_cast<uint32_t>(step + 100);
        if (!mixer->tryPushCommand(stopCmd)) return false;
        mixer->renderBlock(renderScratch.data(), 4u, 48000u, cursors.data(), 2u);
        while (queuedCount > 0u) {
          if (oracle.query("vq_consume").rfind("ok ", 0) != 0) return false;
          --queuedCount;
          ++expectedProcessed;
        }
        if (oracle.query("vq_reset").rfind("ok ", 0) != 0) return false;
        curFramePos = 0u;
        if (cursors[1].buffersProcessed != expectedProcessed ||
            cursors[1].voiceState != DXCA_VOICE_STOPPED) {
          std::fprintf(stderr, "live MixerRt VoiceStop flush mismatch at step %d\n", step);
          return false;
        }
      }
    }

    // Part B: Saturate past kMaxVoiceQueue (128) and verify overflow entries are dropped cleanly
    dxca::dsp::RtCommand flushCmd{};
    flushCmd.op = dxca::dsp::RtOp::VoiceStop;
    flushCmd.voiceId = 1u;
    flushCmd.sequenceId = 999u;
    if (!mixer->tryPushCommand(flushCmd)) return false;
    mixer->renderBlock(renderScratch.data(), 4u, 48000u, cursors.data(), 2u);
    if (!expectEq("live_vq_sat_init", "ok 0 0 0 0", oracle.query("vq_init " + std::to_string(cap)))) {
      return false;
    }
    const uint32_t baseSeq = cursors[1].buffersProcessed;
    for (uint32_t i = 1u; i <= cap + 3u; ++i) {
      dxca::dsp::RtCommand qCmd{};
      qCmd.op = dxca::dsp::RtOp::VoiceQueueBuffer;
      qCmd.voiceId = 1u;
      qCmd.argU32 = 1u;
      qCmd.argSeq = baseSeq + i;
      if (!mixer->tryPushCommand(qCmd)) return false;
      const bool leanOk = oracle.query("vq_enq").rfind("ok ", 0) == 0;
      if (leanOk != (i <= cap)) {
        std::fprintf(stderr, "live MixerRt saturation lean mismatch at i=%u\n", i);
        return false;
      }
    }
    dxca::dsp::RtCommand playAll{};
    playAll.op = dxca::dsp::RtOp::VoicePlay;
    playAll.voiceId = 1u;
    playAll.sequenceId = 1000u;
    if (!mixer->tryPushCommand(playAll)) return false;
    std::vector<float> bigOut((cap * kBufFrames + 4u) * 2u, 0.0f);
    mixer->renderBlock(bigOut.data(), cap * kBufFrames + 4u, 48000u, cursors.data(), 2u);
    if (cursors[1].buffersProcessed != baseSeq + cap ||
        cursors[1].voiceState != DXCA_VOICE_STOPPED) {
      std::fprintf(stderr, "live MixerRt saturation drain mismatch: got=%u expected=%u state=%u\n",
                   cursors[1].buffersProcessed, baseSeq + cap, cursors[1].voiceState);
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

  // Real byte-buffer SharedControlRing write -> drain packet round-trip across wrap boundaries
  {
    constexpr uint32_t kRingCap = 512u;
    std::array<uint8_t, kRingCap> ringBytes{};
    uint64_t r = 0u;
    uint64_t w = 0u;
    uint32_t nextSeq = 1u;
    struct ExpectedPkt {
      uint16_t opcode = 0u;
      uint32_t voiceId = 0u;
      uint32_t seq = 0u;
      std::vector<uint8_t> payload{};
    };
    std::vector<ExpectedPkt> inflight;
    const uint32_t payloadChoices[] = {0u, 8u, 16u, 24u, 32u, 48u, 64u};

    auto drainOne = [&]() -> bool {
      if (r >= w) return true;
      const uint32_t rPos = static_cast<uint32_t>(r % kRingCap);
      uint32_t hdrPayload = 0u;
      if (kRingCap - rPos >= sizeof(DxcaControlPacketHeader)) {
        DxcaControlPacketHeader hdr{};
        std::memcpy(&hdr, ringBytes.data() + rPos, sizeof(hdr));
        hdrPayload = hdr.payloadBytes;
      }
      const auto d = dxca::protocol::stepControlRingDrain(kRingCap, r, w, hdrPayload);
      std::ostringstream q;
      q << "ctrl_drain_step " << kRingCap << ' ' << r << ' ' << w << ' ' << hdrPayload;
      std::ostringstream cpp;
      switch (d.action) {
        case dxca::protocol::ControlRingDrainAction::Idle:
          cpp << "idle " << d.nextRead << " 0 0";
          break;
        case dxca::protocol::ControlRingDrainAction::SkipWrapPad:
          cpp << "wrap " << d.nextRead << " 0 0";
          break;
        case dxca::protocol::ControlRingDrainAction::DispatchPacket:
          cpp << "dispatch " << d.nextRead << ' ' << d.ringPos << ' ' << d.payloadBytes;
          break;
        case dxca::protocol::ControlRingDrainAction::DropAndSkip:
          cpp << "drop " << d.nextRead << ' ' << d.dropped << " 0";
          break;
      }
      if (!expectEq("live_ring_drain", cpp.str(), oracle.query(q.str()))) return false;
      if (d.action == dxca::protocol::ControlRingDrainAction::DropAndSkip) {
        std::fprintf(stderr, "live SharedControlRing unexpected DropAndSkip!\n");
        return false;
      }
      if (d.action == dxca::protocol::ControlRingDrainAction::DispatchPacket) {
        DxcaControlPacketHeader hdr{};
        std::memcpy(&hdr, ringBytes.data() + d.ringPos, sizeof(hdr));
        if (hdr.opcode != DXCA_CMD_NOP) {
          if (inflight.empty()) {
            std::fprintf(stderr, "live SharedControlRing drained unexpected packet!\n");
            return false;
          }
          const ExpectedPkt exp = inflight.front();
          inflight.erase(inflight.begin());
          if (hdr.opcode != exp.opcode || hdr.voiceId != exp.voiceId ||
              hdr.sequenceId != exp.seq || hdr.payloadBytes != exp.payload.size()) {
            std::fprintf(stderr, "live SharedControlRing header mismatch!\n");
            return false;
          }
          if (!exp.payload.empty() &&
              std::memcmp(ringBytes.data() + d.ringPos + sizeof(DxcaControlPacketHeader),
                          exp.payload.data(), exp.payload.size()) != 0) {
            std::fprintf(stderr, "live SharedControlRing payload mismatch!\n");
            return false;
          }
        }
      }
      r = d.nextRead;
      return true;
    };

    for (int step = 0; step < 90; ++step) {
      if (rng.range(0u, 2u) <= 1u) {
        const uint32_t pb = payloadChoices[rng.range(0u, 6u)];
        const auto plan = dxca::protocol::planPeControlWrite(kRingCap, r, w, pb);
        std::ostringstream q;
        q << "pe_write_plan " << kRingCap << ' ' << r << ' ' << w << ' ' << pb;
        std::ostringstream cpp;
        if (!plan.ok) {
          cpp << "0 0 0 0 0";
        } else {
          cpp << "1 " << static_cast<uint32_t>(plan.mode) << ' ' << plan.nopPayloadBytes << ' '
              << plan.pktRingPos << ' ' << plan.nextWrite;
        }
        if (!expectEq("live_ring_write", cpp.str(), oracle.query(q.str()))) return false;
        if (plan.ok) {
          if (plan.mode == dxca::protocol::PeWriteMode::WrapNop) {
            DxcaControlPacketHeader nop{};
            nop.opcode = DXCA_CMD_NOP;
            nop.payloadBytes = plan.nopPayloadBytes;
            std::memcpy(ringBytes.data() + (w % kRingCap), &nop, sizeof(nop));
          }
          ExpectedPkt exp{};
          exp.opcode = static_cast<uint16_t>(DXCA_CMD_VOICE_SET_PARAMS);
          exp.voiceId = static_cast<uint32_t>(step + 1);
          exp.seq = nextSeq++;
          exp.payload.resize(pb);
          for (uint32_t b = 0u; b < pb; ++b) {
            exp.payload[b] = static_cast<uint8_t>((exp.seq * 31u + b * 7u) & 0xFFu);
          }
          DxcaControlPacketHeader hdr{};
          hdr.opcode = exp.opcode;
          hdr.payloadBytes = pb;
          hdr.voiceId = exp.voiceId;
          hdr.sequenceId = exp.seq;
          std::memcpy(ringBytes.data() + plan.pktRingPos, &hdr, sizeof(hdr));
          if (pb > 0u) {
            std::memcpy(ringBytes.data() + plan.pktRingPos + sizeof(hdr), exp.payload.data(), pb);
          }
          w = plan.nextWrite;
          inflight.push_back(std::move(exp));
        }
      } else {
        if (!drainOne()) return false;
      }
    }
    while (r < w) {
      if (!drainOne()) return false;
    }
    if (!inflight.empty() || r != w) {
      std::fprintf(stderr, "live SharedControlRing left %zu undrained packets!\n", inflight.size());
      return false;
    }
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
                   {"openal_eax", DXCA_OPENAL_EAX_EFFECT_BASE, DXCA_OPENAL_EAX_EFFECT_COUNT},
                   {"xaudio2_fx", DXCA_XAUDIO2_FX_EFFECT_ID, 1u},
                   {"xaudio2_reverb", DXCA_XAUDIO2_REVERB_EFFECT_ID, 1u}},
                  DXCA_ID_MAX_EFX_EFFECTS)) {
    return false;
  }
  if (!checkTable("id_filters",
                  {{"openal", DXCA_OPENAL_FILTER_BASE, DXCA_OPENAL_FILTER_COUNT},
                   {"openal_eax", DXCA_OPENAL_EAX_FILTER_BASE, DXCA_OPENAL_EAX_FILTER_COUNT},
                   {"dsound_eax", DXCA_DSOUND_EAX_FILTER_BASE, DXCA_DSOUND_EAX_FILTER_COUNT},
                   {"xaudio2", DXCA_XAUDIO2_FILTER_BASE, DXCA_XAUDIO2_FILTER_COUNT}},
                  DXCA_ID_MAX_EFX_FILTERS)) {
    return false;
  }
  if (!checkTable("id_aux_slots",
                  {{"openal", DXCA_OPENAL_AUX_SLOT_BASE, DXCA_OPENAL_AUX_SLOT_COUNT},
                   {"openal_eax", DXCA_OPENAL_EAX_AUX_SLOT_BASE, DXCA_OPENAL_EAX_AUX_SLOT_COUNT},
                   {"dsound_eax", DXCA_DSOUND_EAX_AUX_SLOT_BASE, DXCA_DSOUND_EAX_AUX_SLOT_COUNT},
                   {"dsound_fx", DXCA_DSOUND_FX_AUX_SLOT_BASE, DXCA_DSOUND_FX_AUX_SLOT_COUNT},
                   {"xaudio2", DXCA_XAUDIO2_AUX_SLOT_BASE, DXCA_XAUDIO2_AUX_SLOT_COUNT}},
                  DXCA_ID_MAX_AUX_SLOTS + 1u)) {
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
  const uint32_t effTypes[] = {0x0000u, 0x0001u, 0x0002u, 0x0003u, 0x0004u, 0x0005u, 0x0006u,
                               0x0007u, 0x0008u, 0x0009u, 0x000Au, 0x000Bu, 0x000Cu, 0x8000u,
                               0x000Du};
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
    const int64_t valMicro = (i % 4 == 0)
                                 ? static_cast<int64_t>(rng.range(0u, 50000000u)) - 2000000
                                 : static_cast<int64_t>(rng.range(0u, 2000000u)) - 100000;
    const uint32_t n1 = rng.range(0u, 2000u);
    const uint32_t n2 = (i % 3 == 0) ? capFmts[i % 7] : rng.range(0u, 50000u);
    const uint32_t n3 = (i == 0) ? 20000000u : rng.range(0u, 30000u);
    const uint32_t n4 = rng.range(0u, 10000u);
    const uint32_t op = static_cast<uint32_t>(i % 8);

    const auto cr = dxca::openal::stepCaptureRunState((bm & 1u) != 0u, (bm & 2u) != 0u);
    const auto la =
        dxca::openal::stepLoopbackAdvance(n1, n2, n3, static_cast<uint64_t>(n3) + n4, (bm & 4u) != 0u);
    const auto dp = dxca::openal::stepDevicePause((bm & 1u) != 0u, (bm & 2u) != 0u);
    const auto qs = dxca::openal::stepQueueShadow(
        op % 7u, n1 % 32u, n2, n3, (bm & 1u) != 0u, n4, (bm & 2u) != 0u, n4 % 5u);
    std::ostringstream cpp, q;
    cpp << (dxca::openal::validateFilterType(n1 % 6u) ? "1" : "0") << ' '
        << (dxca::openal::validateBoolInt(static_cast<int32_t>(n1 % 4u) - 1) ? "1" : "0") << ' '
        << dxca::openal::validateEffectFloatParamMicro(effT, param, valMicro) << ' '
        << dxca::openal::sanitizeDedicatedGainMilli(valMicro) << ' '
        << (cr.shouldEmit ? "1" : "0") << ' ' << (cr.nextRunning ? "1" : "0") << ' '
        << dxca::openal::mapCaptureFormat(n2) << ' '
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
        << ' '
        << (dxca::openal::shouldForceReattachEaxSlot(n1 % 3u, (bm & 1u) != 0u) ? "1" : "0") << ' '
        << dxca::openal::computeEaxSendProductMilli(n1, n2) << ' '
        << dxca::openal::resolveEffectGuidKind(n1 % 16u) << ' '
        << (dxca::openal::shouldEmitBatch((bm & 1u) != 0u) ? "1" : "0") << ' '
        << dxca::openal::validateBatchCount(static_cast<int32_t>(n1 % 5u) - 1, (bm & 2u) != 0u);
    q << "oal_b4_residual " << bm << ' ' << effT << ' ' << param << ' ' << valMicro << ' ' << n1
      << ' ' << n2 << ' ' << n3 << ' ' << n4 << ' ' << op;
    if (!expectEq("oal_b4_residual", cpp.str(), oracle.query(q.str()))) return false;
  }
  return true;
}

bool checkProductionBinaryMutations(LeanOracleClient& oracle, SplitMix64& rng) {
  auto putU16Le = [](std::vector<uint8_t>& b, size_t off, uint16_t v) {
    b[off + 0u] = static_cast<uint8_t>(v & 0xFFu);
    b[off + 1u] = static_cast<uint8_t>((v >> 8u) & 0xFFu);
  };
  auto putU32Le = [](std::vector<uint8_t>& b, size_t off, uint32_t v) {
    b[off + 0u] = static_cast<uint8_t>(v & 0xFFu);
    b[off + 1u] = static_cast<uint8_t>((v >> 8u) & 0xFFu);
    b[off + 2u] = static_cast<uint8_t>((v >> 16u) & 0xFFu);
    b[off + 3u] = static_cast<uint8_t>((v >> 24u) & 0xFFu);
  };
  auto putU16Be = [](std::vector<uint8_t>& b, size_t off, uint16_t v) {
    b[off + 0u] = static_cast<uint8_t>((v >> 8u) & 0xFFu);
    b[off + 1u] = static_cast<uint8_t>(v & 0xFFu);
  };
  auto putU32Be = [](std::vector<uint8_t>& b, size_t off, uint32_t v) {
    b[off + 0u] = static_cast<uint8_t>((v >> 24u) & 0xFFu);
    b[off + 1u] = static_cast<uint8_t>((v >> 16u) & 0xFFu);
    b[off + 2u] = static_cast<uint8_t>((v >> 8u) & 0xFFu);
    b[off + 3u] = static_cast<uint8_t>(v & 0xFFu);
  };
  auto putF32Le = [](std::vector<uint8_t>& b, size_t off, float v) {
    std::memcpy(b.data() + off, &v, sizeof(float));
  };

  // 1. Real XACT WaveBank ("WBND") parser mutation checks against Lean val_wbnd / val_wbnd_slice
  {
    std::vector<uint8_t> canonical(384u, 0u);
    std::memcpy(canonical.data(), "WBND", 4u);
    putU32Le(canonical, 4u, 46u);   // version
    putU32Le(canonical, 8u, 44u);   // headerVersion
    // 5 segments starting at offset 12: BankData(52,80), EntryMeta(132,48), EntryNames(180,128), Extra(0,0), WaveData(320,64)
    putU32Le(canonical, 12u, 52u);  putU32Le(canonical, 16u, 80u);
    putU32Le(canonical, 20u, 132u); putU32Le(canonical, 24u, 48u);
    putU32Le(canonical, 28u, 180u); putU32Le(canonical, 32u, 128u);
    putU32Le(canonical, 44u, 320u); putU32Le(canonical, 48u, 64u);
    // BankData @ 52
    putU32Le(canonical, 52u, 0u);   // flags (non-compact)
    putU32Le(canonical, 56u, 2u);   // entryCount
    std::memcpy(canonical.data() + 60u, "DIFF_WB", 7u);
    putU32Le(canonical, 124u, 24u); // elemMetaSize
    putU32Le(canonical, 128u, 64u); // elemNameSize
    // EntryMeta @ 132 (2 * 24B)
    const uint32_t pcmFmt = dxca::xact::encodePackedWaveFormat(dxca::xact::CodecTag::Pcm, 1u, 48000u, 2u, true);
    for (uint32_t e = 0u; e < 2u; ++e) {
      const size_t eo = 132u + e * 24u;
      putU32Le(canonical, eo + 0u, 16u << 4u);
      putU32Le(canonical, eo + 4u, pcmFmt);
      putU32Le(canonical, eo + 8u, e * 32u);
      putU32Le(canonical, eo + 12u, 32u);
    }
    std::memcpy(canonical.data() + 180u, "w0", 2u);
    std::memcpy(canonical.data() + 244u, "w1", 2u);

    dxca::xact::ParsedWaveBank wb{};
    std::vector<int16_t> pcm;
    if (!dxca::xact::parseWaveBank(canonical, wb) || wb.entries.size() != 2u ||
        !dxca::xact::decodeWaveEntryPcm16(canonical, wb, 0u, pcm) ||
        !dxca::xact::decodeWaveEntryPcm16(canonical, wb, 1u, pcm)) {
      std::fprintf(stderr, "Canonical WBND parse/decode failed!\n");
      return false;
    }

    for (int i = 0; i < 80; ++i) {
      std::vector<uint8_t> mut = canonical;
      const uint32_t kind = rng.range(0u, 9u);
      switch (kind) {
        case 0u: mut[0] = 'X'; break;                                  // bad magic
        case 1u: putU32Le(mut, 4u, rng.range(0u, 90u)); break;         // version
        case 2u: putU32Le(mut, 12u, rng.range(0u, 512u)); break;       // bankDataOff
        case 3u: putU32Le(mut, 16u, rng.range(0u, 128u)); break;       // bankDataLen
        case 4u: putU32Le(mut, 20u, rng.range(0u, 512u)); break;       // entryMetaOff
        case 5u: putU32Le(mut, 24u, rng.range(0u, 96u)); break;        // entryMetaLen
        case 6u: putU32Le(mut, 44u, rng.range(0u, 512u)); break;       // waveDataOff
        case 7u: putU32Le(mut, 56u, rng.range(0u, 200000u)); break;    // entryCount
        case 8u: putU32Le(mut, 140u, rng.range(0u, 512u));             // entry0 playOff
                 putU32Le(mut, 144u, rng.range(0u, 512u)); break;      // entry0 playLen
        default: mut.resize(rng.range(0u, 380u)); break;               // file truncation
      }
      dxca::xact::ParsedWaveBank parsed{};
      const bool cppOk = dxca::xact::parseWaveBank(mut, parsed);
      if (mut.size() >= 52u) {
        const uint32_t magic = dxca::xact::readU32Le(mut, 0u);
        const uint32_t ver = dxca::xact::readU32Le(mut, 4u);
        const size_t segBase = (ver >= 42u) ? 12u : 8u;
        const uint32_t bOff = dxca::xact::readU32Le(mut, segBase + 0u);
        const uint32_t bLen = dxca::xact::readU32Le(mut, segBase + 4u);
        const uint32_t mOff = dxca::xact::readU32Le(mut, segBase + 8u);
        const uint32_t mLen = dxca::xact::readU32Le(mut, segBase + 12u);
        const uint32_t wOff = dxca::xact::readU32Le(mut, segBase + 32u);
        const uint32_t wLen = dxca::xact::readU32Le(mut, segBase + 36u);
        if (bLen >= 80u && static_cast<uint64_t>(bOff) + bLen <= mut.size()) {
          const uint32_t flags = dxca::xact::readU32Le(mut, bOff);
          const uint32_t cnt = dxca::xact::readU32Le(mut, bOff + 4u);
          const uint32_t elemMeta = dxca::xact::readU32Le(mut, bOff + 72u);
          const uint32_t cmp = ((flags & 0x00020000u) != 0u) ? 1u : 0u;
          std::ostringstream q;
          q << "val_wbnd " << magic << ' ' << ver << ' ' << mut.size() << ' ' << bOff << ' ' << bLen
            << ' ' << mOff << ' ' << mLen << ' ' << wOff << ' ' << wLen << ' ' << cnt << ' '
            << elemMeta << ' ' << cmp;
          const std::string leanRes = oracle.query(q.str());
          if (!expectEq("mut_wbnd_parser", cppOk ? "1" : "0", leanRes)) return false;
        } else if (cppOk) {
          std::fprintf(stderr, "WBND parser accepted out-of-bounds bankData segment!\n");
          return false;
        }
      } else if (cppOk) {
        std::fprintf(stderr, "WBND parser accepted <52B truncated blob!\n");
        return false;
      }
      if (cppOk && !parsed.entries.empty()) {
        std::vector<int16_t> dec;
        const bool decOk = dxca::xact::decodeWaveEntryPcm16(mut, parsed, 0u, dec);
        std::ostringstream qs;
        qs << "val_wbnd_slice " << mut.size() << ' ' << parsed.waveDataBaseOffset << ' '
           << parsed.entries[0].playOffset << ' ' << parsed.entries[0].playLength;
        const std::string leanSlice = oracle.query(qs.str());
        if (leanSlice == "0" && decOk) {
          std::fprintf(stderr, "WBND decodeWaveEntryPcm16 bypassed Lean val_wbnd_slice reject!\n");
          return false;
        }
      }
    }
  }

  // 2. Real XACT SoundBank ("SDBK") parser mutation checks against Lean val_sdbk
  {
    std::vector<uint8_t> canonical(160u, 0u);
    std::memcpy(canonical.data(), "SDBK", 4u);
    putU16Le(canonical, 6u, 46u);   // version
    putU16Le(canonical, 18u, 1u);   // simpleCount
    putU16Le(canonical, 20u, 0u);   // complexCount
    canonical[24u] = 1u;            // wbCount
    putU32Le(canonical, 28u, 112u); // simpleCuesOff
    putU32Le(canonical, 36u, 128u); // cueNamesOff
    putU32Le(canonical, 40u, 44u);  // wbNamesOff
    std::memcpy(canonical.data() + 44u, "WB0", 3u);
    std::memcpy(canonical.data() + 128u, "cue0", 4u);

    dxca::xact::ParsedSoundBank sb{};
    if (!dxca::xact::parseSoundBank(canonical, sb)) {
      std::fprintf(stderr, "Canonical SDBK parse failed!\n");
      return false;
    }
    for (int i = 0; i < 60; ++i) {
      std::vector<uint8_t> mut = canonical;
      const uint32_t kind = rng.range(0u, 4u);
      switch (kind) {
        case 0u: mut[0] = 'Z'; break;
        case 1u: putU16Le(mut, 6u, static_cast<uint16_t>(rng.range(0u, 90u))); break;
        case 2u: putU16Le(mut, 18u, static_cast<uint16_t>(rng.range(0u, 45000u))); break;
        case 3u: putU16Le(mut, 20u, static_cast<uint16_t>(rng.range(0u, 45000u))); break;
        default: mut.resize(rng.range(0u, 64u)); break;
      }
      dxca::xact::ParsedSoundBank parsed{};
      const bool cppOk = dxca::xact::parseSoundBank(mut, parsed);
      const uint32_t magic = dxca::xact::readU32Le(mut, 0u);
      const uint32_t ver = dxca::xact::readU16Le(mut, 6u);
      const uint32_t sc = dxca::xact::readU16Le(mut, 18u);
      const uint32_t cc = dxca::xact::readU16Le(mut, 20u);
      std::ostringstream q;
      q << "val_sdbk " << magic << ' ' << ver << ' ' << mut.size() << ' ' << sc << ' ' << cc;
      if (!expectEq("mut_sdbk_parser", cppOk ? "1" : "0", oracle.query(q.str()))) return false;
    }
  }

  // 3. Real XACT GlobalSettings ("XGSF") parser mutation checks against Lean val_xgsf
  {
    std::vector<uint8_t> canonical(96u, 0u);
    std::memcpy(canonical.data(), "XGSF", 4u);
    putU16Le(canonical, 6u, 46u);  // version
    putU16Le(canonical, 8u, 1u);   // catCount
    putU16Le(canonical, 10u, 1u);  // varCount
    putU16Le(canonical, 12u, 0u);  // rpcCount
    putU32Le(canonical, 16u, 32u); // catsOff
    putU32Le(canonical, 20u, 44u); // varsOff
    putU32Le(canonical, 28u, 64u); // namesOff
    std::memcpy(canonical.data() + 64u, "Global\0Var0\0", 12u);

    dxca::xact::ParsedGlobalSettings gs{};
    if (!dxca::xact::parseGlobalSettings(canonical, gs)) {
      std::fprintf(stderr, "Canonical XGSF parse failed!\n");
      return false;
    }
    for (int i = 0; i < 60; ++i) {
      std::vector<uint8_t> mut = canonical;
      const uint32_t kind = rng.range(0u, 5u);
      switch (kind) {
        case 0u: mut[0] = 'Q'; break;
        case 1u: putU16Le(mut, 6u, static_cast<uint16_t>(rng.range(0u, 90u))); break;
        case 2u: putU16Le(mut, 8u, static_cast<uint16_t>(rng.range(0u, 120u))); break;
        case 3u: putU16Le(mut, 10u, static_cast<uint16_t>(rng.range(0u, 400u))); break;
        case 4u: putU16Le(mut, 12u, static_cast<uint16_t>(rng.range(0u, 1500u))); break;
        default: mut.resize(rng.range(0u, 48u)); break;
      }
      dxca::xact::ParsedGlobalSettings parsed{};
      const bool cppOk = dxca::xact::parseGlobalSettings(mut, parsed);
      const uint32_t magic = dxca::xact::readU32Le(mut, 0u);
      const uint32_t ver = dxca::xact::readU16Le(mut, 6u);
      const uint32_t cats = dxca::xact::readU16Le(mut, 8u);
      const uint32_t vars = dxca::xact::readU16Le(mut, 10u);
      const uint32_t rpcs = dxca::xact::readU16Le(mut, 12u);
      std::ostringstream q;
      q << "val_xgsf " << magic << ' ' << ver << ' ' << mut.size() << ' ' << cats << ' ' << vars
        << ' ' << rpcs;
      if (!expectEq("mut_xgsf_parser", cppOk ? "1" : "0", oracle.query(q.str()))) return false;
    }
  }

  // 4. Real DirectMusic SMF ("MThd") parser mutation checks against Lean val_smf
  {
    std::vector<uint8_t> canonical = {
        'M', 'T', 'h', 'd', 0x00u, 0x00u, 0x00u, 0x06u, 0x00u, 0x00u, 0x00u, 0x01u, 0x01u, 0xE0u,
        'M', 'T', 'r', 'k', 0x00u, 0x00u, 0x00u, 0x08u, 0x00u, 0x90u, 0x3Cu, 0x64u, 0x00u, 0xFFu,
        0x2Fu, 0x00u};
    dxca::dmusic::DmusSegmentData seg{};
    if (!dxca::dmusic::parseSmfEvents(canonical, seg) || seg.midiEvents.empty()) {
      std::fprintf(stderr, "Canonical SMF parse failed!\n");
      return false;
    }
    for (int i = 0; i < 60; ++i) {
      std::vector<uint8_t> mut = canonical;
      const uint32_t kind = rng.range(0u, 5u);
      switch (kind) {
        case 0u: mut[0] = 'X'; break;
        case 1u: putU32Be(mut, 4u, rng.range(0u, 48u)); break;
        case 2u: putU16Be(mut, 8u, static_cast<uint16_t>(rng.range(0u, 4u))); break;
        case 3u: putU16Be(mut, 10u, static_cast<uint16_t>(rng.range(0u, 90u))); break;
        case 4u: putU16Be(mut, 12u, (i % 3 == 0) ? 0x8001u : static_cast<uint16_t>(rng.range(0u, 960u))); break;
        default: mut.resize(rng.range(0u, 20u)); break;
      }
      dxca::dmusic::DmusSegmentData parsed{};
      const bool cppOk = dxca::dmusic::parseSmfEvents(mut, parsed);
      const uint32_t magic = dxca::dmusic::readU32Le(mut, 0u);
      const uint32_t hlen = dxca::dmusic::readU32Be(mut, 4u);
      const uint16_t fmt = dxca::dmusic::readU16Be(mut, 8u);
      const uint16_t trk = dxca::dmusic::readU16Be(mut, 10u);
      const uint16_t div = dxca::dmusic::readU16Be(mut, 12u);
      std::ostringstream q;
      q << "val_smf " << magic << ' ' << mut.size() << ' ' << hlen << ' ' << fmt << ' ' << trk
        << ' ' << div;
      if (!expectEq("mut_smf_parser", cppOk ? "1" : "0", oracle.query(q.str()))) return false;
    }
  }

  // 5. Real DXHR v1 ("DXHR") & v2 ("DXH2") file-loader mutation checks against Lean validators
  {
    struct TempFileGuard {
      std::string path;
      ~TempFileGuard() {
        if (!path.empty()) std::remove(path.c_str());
      }
      bool write(const std::vector<uint8_t>& bytes) const {
        std::FILE* fp = std::fopen(path.c_str(), "wb");
        if (!fp) return false;
        const size_t nw = bytes.empty() ? 0u : std::fwrite(bytes.data(), 1u, bytes.size(), fp);
        std::fclose(fp);
        return nw == bytes.size();
      }
    };
    TempFileGuard tmp{"/tmp/dxca_diff_hrir_" + std::to_string(::getpid()) + ".dxhr"};

    // DXHR v1 canonical blob: 20 + 24 * 5 * (2 + 2 * 32 * 4) = 30980 bytes
    constexpr uint32_t kV1Entries = dxca::protocol::kDxhrV1AzBins * dxca::protocol::kDxhrV1ElBins;
    constexpr size_t kV1Size = dxca::protocol::kDxhrV1HeaderBytes +
                               kV1Entries * (2u + 2u * dxca::protocol::kDxhrV1Taps * sizeof(float));
    std::vector<uint8_t> canonV1(kV1Size, 0u);
    putU32Le(canonV1, 0u, dxca::protocol::kDxhrMagic);
    putU32Le(canonV1, 4u, 48000u);
    putU32Le(canonV1, 8u, dxca::protocol::kDxhrV1AzBins);
    putU32Le(canonV1, 12u, dxca::protocol::kDxhrV1ElBins);
    putU32Le(canonV1, 16u, dxca::protocol::kDxhrV1Taps);
    if (!tmp.write(canonV1) || !dxca::runtime::loadHrirTableFromFile(tmp.path.c_str(), 48000u)) {
      std::fprintf(stderr, "Canonical DXHR v1 loadHrirTableFromFile failed!\n");
      return false;
    }
    for (int i = 0; i < 40; ++i) {
      std::vector<uint8_t> mut = canonV1;
      const uint32_t kind = rng.range(0u, 5u);
      switch (kind) {
        case 0u: mut[0] = 'B'; break;
        case 1u: putU32Le(mut, 8u, rng.range(0u, 32u)); break;
        case 2u: putU32Le(mut, 12u, rng.range(0u, 10u)); break;
        case 3u: putU32Le(mut, 16u, rng.range(0u, 64u)); break;
        case 4u: mut.resize(rng.range(0u, static_cast<uint32_t>(kV1Size - 1u))); break;
        default: putF32Le(mut, 22u, std::numeric_limits<float>::quiet_NaN()); break;
      }
      if (!tmp.write(mut)) return false;
      const bool cppOk = (dxca::runtime::loadHrirTableFromFile(tmp.path.c_str(), 48000u) != nullptr);
      const uint32_t magic = (mut.size() >= 4u) ? dxca::xact::readU32Le(mut, 0u) : 0u;
      const uint32_t az = (mut.size() >= 12u) ? dxca::xact::readU32Le(mut, 8u) : 0u;
      const uint32_t el = (mut.size() >= 16u) ? dxca::xact::readU32Le(mut, 12u) : 0u;
      const uint32_t taps = (mut.size() >= 20u) ? dxca::xact::readU32Le(mut, 16u) : 0u;
      std::ostringstream q;
      q << "val_dxhr_v1 " << magic << ' ' << mut.size() << ' ' << az << ' ' << el << ' ' << taps;
      const std::string leanRes = oracle.query(q.str());
      if (leanRes == "0" && cppOk) {
        std::fprintf(stderr, "loadHrirTableFromFile(v1) bypassed Lean val_dxhr_v1 reject!\n");
        return false;
      }
      if (kind == 5u && cppOk) {
        std::fprintf(stderr, "loadHrirTableFromFile(v1) accepted NaN IR coefficient!\n");
        return false;
      }
    }

    // DXHR v2 ("DXH2") canonical blob: az=4, el=2, taps=32 -> 24 + 4*2 + 4*2*(8 + 8*32) = 2144 bytes
    constexpr uint32_t kAz = 4u, kEl = 2u, kTaps = 32u;
    constexpr size_t kV2Size = 24u + 4u * kEl + kAz * kEl * (8u + 8u * kTaps);
    std::vector<uint8_t> canonV2(kV2Size, 0u);
    putU32Le(canonV2, 0u, dxca::protocol::kDxhrV2Magic);
    putU16Le(canonV2, 4u, 2u);
    putU16Le(canonV2, 6u, 0u);
    putU32Le(canonV2, 8u, 48000u);
    putU32Le(canonV2, 12u, kAz);
    putU32Le(canonV2, 16u, kEl);
    putU32Le(canonV2, 20u, kTaps);
    if (!tmp.write(canonV2) || !dxca::runtime::loadHrirTableFromFile(tmp.path.c_str(), 48000u)) {
      std::fprintf(stderr, "Canonical DXHR v2 loadHrirTableFromFile failed!\n");
      return false;
    }
    for (int i = 0; i < 40; ++i) {
      std::vector<uint8_t> mut = canonV2;
      const uint32_t kind = rng.range(0u, 7u);
      switch (kind) {
        case 0u: mut[3] = '9'; break;
        case 1u: putU16Le(mut, 4u, static_cast<uint16_t>(rng.range(0u, 4u))); break;
        case 2u: putU16Le(mut, 6u, static_cast<uint16_t>(rng.range(0u, 5u))); break;
        case 3u: putU32Le(mut, 8u, rng.range(1000u, 250000u)); break;
        case 4u: putU32Le(mut, 12u, rng.range(0u, 80u)); break;
        case 5u: putU32Le(mut, 20u, rng.range(0u, 140u)); break;
        case 6u: mut.resize(rng.range(0u, static_cast<uint32_t>(kV2Size - 1u))); break;
        default: putF32Le(mut, 24u + 4u * kEl, std::numeric_limits<float>::infinity()); break;
      }
      if (!tmp.write(mut)) return false;
      const bool cppOk = (dxca::runtime::loadHrirTableFromFile(tmp.path.c_str(), 48000u) != nullptr);
      const uint32_t magic = (mut.size() >= 4u) ? dxca::xact::readU32Le(mut, 0u) : 0u;
      const uint16_t ver = (mut.size() >= 6u) ? dxca::xact::readU16Le(mut, 4u) : 0u;
      const uint16_t flg = (mut.size() >= 8u) ? dxca::xact::readU16Le(mut, 6u) : 0u;
      const uint32_t sr = (mut.size() >= 12u) ? dxca::xact::readU32Le(mut, 8u) : 0u;
      const uint32_t az = (mut.size() >= 16u) ? dxca::xact::readU32Le(mut, 12u) : 0u;
      const uint32_t el = (mut.size() >= 20u) ? dxca::xact::readU32Le(mut, 16u) : 0u;
      const uint32_t taps = (mut.size() >= 24u) ? dxca::xact::readU32Le(mut, 20u) : 0u;
      std::ostringstream q;
      q << "val_dxhr_v2_spec " << magic << ' ' << ver << ' ' << flg << ' ' << mut.size() << ' '
        << sr << ' ' << az << ' ' << el << ' ' << taps;
      const std::string leanRes = oracle.query(q.str());
      if (leanRes == "0" && cppOk) {
        std::fprintf(stderr, "loadHrirTableFromFile(v2) bypassed Lean val_dxhr_v2_spec reject!\n");
        return false;
      }
      if (kind == 7u && cppOk) {
        std::fprintf(stderr, "loadHrirTableFromFile(v2) accepted Inf delay!\n");
        return false;
      }
    }
  }
  return true;
}

bool checkSemanticLoweringOracle(LeanOracleClient& oracle, SplitMix64& rng) {
  namespace efx = dxca::generated::efx_schema;
  namespace sp = dxca::generated::spatial_ca;
  namespace ps = dxca::generated::peripheral_sem;

  // 1. EfxSchema & EaxLowering differential checks (randomized + extreme boundaries).
  const int32_t mbCases[] = {std::numeric_limits<int32_t>::min(), -10000, -9600, -6000, -2000,
                             -600, -100, 0, 600, 2000, 10000, std::numeric_limits<int32_t>::max()};
  for (int32_t mb : mbCases) {
    const uint32_t g = efx::mbToGainMilli(mb, 10000u);
    std::ostringstream q;
    q << "eax_mb_gain " << mb << " 10000";
    if (!expectEq("eax_mb_gain", std::to_string(g), oracle.query(q.str()))) return false;
    const uint32_t gm = efx::mbToGainMicro(mb, 10000000u);
    std::ostringstream qm;
    qm << "eax_mb_gain_micro " << mb << " 10000000";
    if (!expectEq("eax_mb_gain_micro", std::to_string(gm), oracle.query(qm.str()))) return false;
  }
  for (int i = 0; i < 40; ++i) {
    const int64_t d = static_cast<int64_t>(rng.range(0u, 2000u)) - 200;
    const int64_t df = static_cast<int64_t>(rng.range(0u, 2000u)) - 200;
    const int64_t g = static_cast<int64_t>(rng.range(0u, 2000u)) - 200;
    const int64_t dt = static_cast<int64_t>(rng.range(0u, 30000u)) - 500;
    const int64_t rd = static_cast<int64_t>(rng.range(0u, 500000u)) - 5000;
    const int64_t ld = static_cast<int64_t>(rng.range(0u, 200000u)) - 5000;
    const auto ir = efx::sanitizeReverbIr(d, df, g, 890, 1000, dt, 830, 50, rd, 1260, ld, 994, 0, i & 3u);
    std::ostringstream cpp, q;
    cpp << ir.densityMilli << ' ' << ir.diffusionMilli << ' ' << ir.gainMilli << ' '
        << ir.gainHfMilli << ' ' << ir.gainLfMilli << ' ' << ir.decayTimeMs << ' '
        << ir.decayHfRatioMilli << ' ' << ir.reflGainMilli << ' ' << ir.reflDelayUs << ' '
        << ir.lateGainMilli << ' ' << ir.lateDelayUs << ' ' << ir.airAbsMilli << ' '
        << ir.roomRolloffMilli << ' ' << ir.decayHfLimit;
    q << "efx_sanitize_reverb " << d << ' ' << df << ' ' << g << " 890 1000 " << dt
      << " 830 50 " << rd << " 1260 " << ld << " 994 0 " << (i & 3u);
    if (!expectEq("efx_sanitize_reverb", cpp.str(), oracle.query(q.str()))) return false;

    const auto ec = efx::sanitizeEchoIr(rd, ld, df, g, d - 1000, g);
    std::ostringstream ecCpp, ecQ;
    ecCpp << ec.delayUs << ' ' << ec.lrDelayUs << ' ' << ec.dampingMilli << ' ' << ec.feedbackMilli
          << ' ' << ec.spreadMilli << ' ' << ec.gainMilli;
    ecQ << "efx_sanitize_echo " << rd << ' ' << ld << ' ' << df << ' ' << g << ' ' << (d - 1000) << ' ' << g;
    if (!expectEq("efx_sanitize_echo", ecCpp.str(), oracle.query(ecQ.str()))) return false;

    const auto md = efx::sanitizeModIr((i & 1) != 0, i & 3u, d - 500, dt, df, g - 1000, rd, g);
    std::ostringstream mdCpp, mdQ;
    mdCpp << md.triangleWave << ' ' << md.phaseDeg << ' ' << md.rateMilliHz << ' '
          << md.depthMilli << ' ' << md.feedbackMilli << ' ' << md.delayUs << ' ' << md.gainMilli;
    mdQ << "efx_sanitize_mod " << (i & 1) << ' ' << (i & 3u) << ' ' << (d - 500) << ' ' << dt
        << ' ' << df << ' ' << (g - 1000) << ' ' << rd << ' ' << g;
    if (!expectEq("efx_sanitize_mod", mdCpp.str(), oracle.query(mdQ.str()))) return false;

    const int64_t rawThr = -static_cast<int64_t>(rng.range(0u, 8000u));
    const int64_t rawRat = static_cast<int64_t>(rng.range(0u, 4000u));
    const auto cp2 = efx::sanitizeCompressorIr(i & 3u, rd, ld, rawThr, rawRat, g);
    std::ostringstream cpCpp, cpQ;
    cpCpp << cp2.onOff << ' ' << cp2.attackUs << ' ' << cp2.releaseUs << ' '
          << cp2.threshCentiDb << ' ' << cp2.ratioCenti << ' ' << cp2.makeupMilli;
    cpQ << "efx_sanitize_comp " << (i & 3u) << ' ' << rd << ' ' << ld << ' ' << rawThr
        << ' ' << rawRat << ' ' << g;
    if (!expectEq("efx_sanitize_comp", cpCpp.str(), oracle.query(cpQ.str()))) return false;

    const int32_t lRoom = -static_cast<int32_t>(rng.range(0u, 11000u));
    const auto er = efx::lowerEaxReverbIr(lRoom, -400, 0, -1000, -200, -5, 5000, 850, 2000, 800, 7000, 11000, 0, 0x20u, (i & 1) != 0, 900);
    std::ostringstream erCpp, erQ;
    erCpp << er.densityMilli << ' ' << er.diffusionMilli << ' ' << er.gainMilli << ' '
          << er.gainHfMilli << ' ' << er.gainLfMilli << ' ' << er.decayTimeMs << ' '
          << er.decayHfRatioMilli << ' ' << er.reflGainMilli << ' ' << er.reflDelayUs << ' '
          << er.lateGainMilli << ' ' << er.lateDelayUs << ' ' << er.airAbsMilli << ' '
          << er.roomRolloffMilli << ' ' << er.decayHfLimit;
    erQ << "eax_lower_reverb " << lRoom << " -400 0 -1000 -200 -5 5000 850 2000 800 7000 11000 0 32 "
        << (i & 1) << " 900";
    if (!expectEq("eax_lower_reverb", erCpp.str(), oracle.query(erQ.str()))) return false;

    const int64_t wdRaw = static_cast<int64_t>(rng.range(0u, 120000u));
    const auto xr2 = efx::lowerXa2ReverbIr(wdRaw, 80000, 10, 8, lRoom, -300, -500, 0, 10, 20, 2000, 5000, (i & 1) != 0);
    std::ostringstream xrCpp, xrQ;
    xrCpp << xr2.reverb.densityMilli << ' ' << xr2.reverb.diffusionMilli << ' '
          << xr2.reverb.gainMilli << ' ' << xr2.reverb.gainHfMilli << ' ' << xr2.reverb.decayTimeMs << ' '
          << xr2.reverb.decayHfRatioMilli << ' ' << xr2.reverb.reflGainMilli << ' '
          << xr2.reverb.reflDelayUs << ' ' << xr2.reverb.lateGainMilli << ' '
          << xr2.reverb.lateDelayUs << ' ' << xr2.hfRefHz << ' ' << xr2.wetGainMilli;
    xrQ << "xa2_reverb " << wdRaw << " 80000 10 8 " << lRoom << " -300 -500 0 10 20 2000 5000 " << (i & 1);
    if (!expectEq("xa2_reverb", xrCpp.str(), oracle.query(xrQ.str()))) return false;
  }

  // 2. SpatialAndCoreAudio differential checks (including UINT64_MAX / INT64_MIN overflow edges).
  for (uint32_t bits : {0u, 0x3F800000u, 0xBF800000u, 0x7F7FFFFFu, 0xFFFFFFFFu}) {
    if (!expectEq("sp_flip_z_bits", std::to_string(sp::flipZFloat32Bits(bits)),
                  oracle.query("sp_flip_z_bits " + std::to_string(bits)))) {
      return false;
    }
  }
  const uint64_t extremeDists[] = {0u, 500u, 1000u, 5000u, 1000000u, std::numeric_limits<uint64_t>::max()};
  for (uint32_t m = 0u; m <= 6u; ++m) {
    for (uint64_t d : extremeDists) {
      const uint64_t r = (d == std::numeric_limits<uint64_t>::max()) ? std::numeric_limits<uint64_t>::max() : 1000000u;
      const uint32_t g = sp::computeDistanceGainMicro(m, d, 1000u, 10000u, r);
      std::ostringstream q;
      q << "sp_dist_gain " << m << ' ' << d << " 1000 10000 " << r;
      if (!expectEq("sp_dist_gain", std::to_string(g), oracle.query(q.str()))) return false;
    }
  }
  const int64_t dopplerVels[] = {std::numeric_limits<int64_t>::min() + 1, -50000000, -5000000, 0, 5000000, 50000000, std::numeric_limits<int64_t>::max()};
  for (int64_t vl : dopplerVels) {
    const int64_t vs = (vl == std::numeric_limits<int64_t>::max()) ? -50000000 : -vl;
    const uint64_t p = sp::computeDopplerPitchNano(34330000, 1000000, vl, vs);
    std::ostringstream q;
    q << "sp_doppler 34330000 1000000 " << vl << ' ' << vs;
    if (!expectEq("sp_doppler", std::to_string(p), oracle.query(q.str()))) return false;
  }
  for (uint32_t ch : {1u, 2u, 4u, 6u, 7u, 8u}) {
    const auto w = sp::lookupDownmixWeights(ch);
    std::ostringstream cpp;
    cpp << w.frontNano << ' ' << w.centerNano << ' ' << w.lfeNano << ' '
        << w.rearNano << ' ' << w.sideNano << ' ' << w.backCenterNano;
    if (!expectEq("sp_downmix", cpp.str(), oracle.query("sp_downmix " + std::to_string(ch)))) return false;
  }
  for (int i = 0; i < 30; ++i) {
    const uint32_t m = rng.range(0u, 1500u);
    const uint32_t p = rng.range(0u, 1500u);
    const uint32_t l = rng.range(0u, 1500u);
    const uint32_t r = rng.range(0u, 1500u);
    const auto gp = sp::computeWasapiGainPanMilli(m, p, l, r, (i & 1) != 0, (i & 2) != 0, (i & 4) != 0);
    std::ostringstream cpp, q;
    cpp << gp.gainMilli << ' ' << gp.panMilli;
    q << "sp_wasapi_gp " << m << ' ' << p << ' ' << l << ' ' << r << ' '
      << ((i & 1) != 0 ? 1 : 0) << ' ' << ((i & 2) != 0 ? 1 : 0) << ' ' << ((i & 4) != 0 ? 1 : 0);
    if (!expectEq("sp_wasapi_gp", cpp.str(), oracle.query(q.str()))) return false;
  }
  for (uint64_t l : {0ull, 200ull, 1000ull, 2500ull, 200000000ull}) {
    for (uint64_t r : {0ull, 800ull, 1000ull, 4000ull}) {
      const auto gp = sp::computeMatrixGainPanMilli(l, r, 4000u);
      std::ostringstream cpp, q;
      cpp << gp.gainMilli << ' ' << gp.panMilli;
      q << "sp_mat_gp " << l << ' ' << r << " 4000";
      if (!expectEq("sp_mat_gp", cpp.str(), oracle.query(q.str()))) return false;
    }
  }
  for (uint64_t tr : {0ull, 99999ull, 100000ull, 48000000ull, 96000000ull, 200000001ull}) {
    const uint32_t pr = sp::computeWasapiPitchRatioMicro(tr, 48000u);
    std::ostringstream q;
    q << "sp_wasapi_pitch " << tr << " 48000";
    if (!expectEq("sp_wasapi_pitch", std::to_string(pr), oracle.query(q.str()))) return false;
  }

  // 3. PeripheralSemantics differential checks (including INT32_MIN/MAX & UINT64_MAX overflow edges).
  const int32_t dlsEdges[] = {std::numeric_limits<int32_t>::min(), -12000, -1000, 0, 1200, std::numeric_limits<int32_t>::max()};
  for (int32_t w : dlsEdges) {
    for (int32_t g : dlsEdges) {
      const int32_t v = ps::clampDlsSynthVolumeCenti(w, g);
      std::ostringstream q;
      q << "periph_dls_vol " << w << ' ' << g;
      if (!expectEq("periph_dls_vol", std::to_string(v), oracle.query(q.str()))) return false;
    }
  }
  const uint64_t mtEdges[] = {0u, 768u, 1000000u, 200000000000ull, std::numeric_limits<uint64_t>::max()};
  for (uint64_t mt : mtEdges) {
    const uint64_t us = ps::dmusMusicTimeToMicros(mt, 120000u);
    std::ostringstream q;
    q << "periph_dmus_time " << mt << " 120000";
    if (!expectEq("periph_dmus_time", std::to_string(us), oracle.query(q.str()))) return false;
    const uint32_t back = ps::dmusMicrosToMusicTime(us, 120000u);
    std::ostringstream qb;
    qb << "periph_dmus_inv_time " << us << " 120000";
    if (!expectEq("periph_dmus_inv_time", std::to_string(back), oracle.query(qb.str()))) return false;
  }
  for (int32_t base : {std::numeric_limits<int32_t>::min(), -10, 0, 10, std::numeric_limits<int32_t>::max()}) {
    for (int32_t delta : {std::numeric_limits<int32_t>::min(), -5, 5, std::numeric_limits<int32_t>::max()}) {
      const int32_t res = ps::applySapiXmlDelta(base, delta, -10, 10);
      std::ostringstream q;
      q << "periph_sapi_delta " << base << ' ' << delta << " -10 10";
      if (!expectEq("periph_sapi_delta", std::to_string(res), oracle.query(q.str()))) return false;
    }
  }
  for (int32_t mb : {-12000, -9600, -6000, -2000, -600, 0, 1000}) {
    const uint32_t vw = ps::dmusAttenMbToWinmmVol(mb);
    if (!expectEq("periph_dmus_atten", std::to_string(vw), oracle.query("periph_dmus_atten " + std::to_string(mb)))) {
      return false;
    }
  }
  for (int32_t r : {-100, -10, 0, 5, 10, 100}) {
    if (!expectEq("periph_sapi_wpm", std::to_string(ps::sapiRateToSayWpm(r)),
                  oracle.query("periph_sapi_wpm " + std::to_string(r)))) {
      return false;
    }
  }
  const int64_t asioEdges[] = {std::numeric_limits<int64_t>::min() + 1, -2000000000ll, -1000000000ll,
                               -500000000ll, 0ll, 500000000ll, 1000000000ll, 2000000000ll,
                               std::numeric_limits<int64_t>::max()};
  for (int64_t s : asioEdges) {
    if (!expectEq("periph_asio_sample", std::to_string(ps::asioScaleSampleNanoToInt32(s)),
                  oracle.query("periph_asio_sample " + std::to_string(s)))) {
      return false;
    }
  }

  // 4. Complete EAX 1.0-5.0 & I3DL2 differential checks against Lean oracle.
  for (uint32_t env = 0u; env <= 32u; ++env) {
    const auto p = efx::lookupEaxEnvPreset(env);
    std::ostringstream cpp;
    cpp << p.roomMb << ' ' << p.roomHfMb << ' ' << p.envSizeMilli << ' ' << p.diffusionMilli << ' '
        << p.decayTimeMs << ' ' << p.decayHfRatioMilli << ' ' << p.reflMb << ' ' << p.reflDelayUs
        << ' ' << p.reverbMb << ' ' << p.reverbDelayUs << ' ' << p.airAbsMb << ' ' << p.densityMilli;
    if (!expectEq("eax_env_preset", cpp.str(),
                  oracle.query("eax_env_preset " + std::to_string(env)))) {
      return false;
    }
  }
  for (int64_t mix : {-2000ll, -1000ll, -1ll, 0ll, 250ll, 500ll, 1000ll, 2500ll}) {
    if (!expectEq("eax10_buf_mix", std::to_string(efx::lowerEax10BufferMixMilli(mix)),
                  oracle.query("eax10_buf_mix " + std::to_string(mix)))) {
      return false;
    }
  }
  for (int i = 0; i < 40; ++i) {
    const int32_t ld = (i == 0) ? 0 : (i == 1 ? -10000 : static_cast<int32_t>(rng.range(0u, 14000u)) - 12000);
    const int32_t ldh = static_cast<int32_t>(rng.range(0u, 12000u)) - 11000;
    const int32_t lr = (i == 2) ? -10000 : static_cast<int32_t>(rng.range(0u, 14000u)) - 12000;
    const int32_t lrh = static_cast<int32_t>(rng.range(0u, 12000u)) - 11000;
    const int32_t lob = static_cast<int32_t>(rng.range(0u, 12000u)) - 11000;
    const int32_t loc = static_cast<int32_t>(rng.range(0u, 12000u)) - 11000;
    const int32_t lex = static_cast<int32_t>(rng.range(0u, 12000u)) - 11000;
    const int64_t odr = static_cast<int64_t>(rng.range(0u, 12000u)) - 500;
    const int64_t orr = static_cast<int64_t>(rng.range(0u, 12000u)) - 500;
    const int32_t ovh = static_cast<int32_t>(rng.range(0u, 12000u)) - 11000;
    const int64_t aa = static_cast<int64_t>(rng.range(0u, 12000u)) - 500;
    const int64_t rr = static_cast<int64_t>(rng.range(0u, 12000u)) - 500;
    const auto r = efx::lowerEaxSourceParams(ld, ldh, lr, lrh, lob, loc, lex, odr, orr, ovh, aa, rr);
    std::ostringstream cpp, q;
    cpp << r.directGainMicro << ' ' << r.roomSendGainMilli << ' ' << r.directHfGainMilli << ' '
        << r.roomHfGainMilli << ' ' << r.coneOuterGainHfMilli << ' ' << r.airAbsMilli << ' '
        << r.roomRolloffMilli;
    q << "eax_source_lower " << ld << ' ' << ldh << ' ' << lr << ' ' << lrh << ' ' << lob << ' '
      << loc << ' ' << lex << ' ' << odr << ' ' << orr << ' ' << ovh << ' ' << aa << ' ' << rr;
    if (!expectEq("eax_source_lower", cpp.str(), oracle.query(q.str()))) return false;
  }
  for (int64_t v : {0ll, 3ll, 4ll, 5ll, 6ll}) {
    for (int64_t ms : {-1ll, 0ll, 1ll, 2ll, 3ll, 4ll, 8ll}) {
      const auto s = efx::sanitizeEax45Session(v, ms, ms * 300ll);
      std::ostringstream cpp, q;
      cpp << (s.valid ? 1 : 0) << ' ' << s.version << ' ' << s.maxActiveSends << ' ' << s.macroFxMilli;
      q << "eax45_session " << v << ' ' << ms << ' ' << (ms * 300ll);
      if (!expectEq("eax45_session", cpp.str(), oracle.query(q.str()))) return false;
    }
  }
  for (int32_t lv : {-12000, -10000, -3000, -600, 0, 500}) {
    for (int32_t lo : {-12000, -10000, -1200, 0, 200}) {
      std::ostringstream q;
      q << "eax45_slot_gain " << lv << ' ' << lo;
      if (!expectEq("eax45_slot_gain", std::to_string(efx::computeEax45SlotGainMilli(lv, lo)),
                    oracle.query(q.str()))) {
        return false;
      }
      for (int32_t le : {-10000, -600, 0}) {
        std::ostringstream qs;
        qs << "eax45_send_gain " << lv << ' ' << lo << ' ' << le;
        if (!expectEq("eax45_send_gain",
                      std::to_string(efx::computeEax45SendGainMilli(lv, lo, le)),
                      oracle.query(qs.str()))) {
          return false;
        }
      }
    }
  }
  for (int i = 0; i < 20; ++i) {
    const int32_t lg = static_cast<int32_t>(rng.range(0u, 5000u)) - 2500;
    const int64_t lc = static_cast<int64_t>(rng.range(0u, 1000u));
    const int32_t m1g = static_cast<int32_t>(rng.range(0u, 5000u)) - 2500;
    const int64_t m1c = static_cast<int64_t>(rng.range(0u, 4000u));
    const int64_t m1w = static_cast<int64_t>(rng.range(0u, 1500u));
    const int32_t m2g = static_cast<int32_t>(rng.range(0u, 5000u)) - 2500;
    const int64_t m2c = static_cast<int64_t>(rng.range(0u, 10000u));
    const int64_t m2w = static_cast<int64_t>(rng.range(0u, 1500u));
    const int32_t hg = static_cast<int32_t>(rng.range(0u, 5000u)) - 2500;
    const int64_t hc = static_cast<int64_t>(rng.range(0u, 20000u));
    const auto r = efx::lowerEaxEqualizerIr(lg, lc, m1g, m1c, m1w, m2g, m2c, m2w, hg, hc);
    std::ostringstream cpp, q;
    cpp << r.lowGainMilli << ' ' << r.lowCutHz << ' ' << r.mid1GainMilli << ' ' << r.mid1CenterHz
        << ' ' << r.mid1WidthMilli << ' ' << r.mid2GainMilli << ' ' << r.mid2CenterHz << ' '
        << r.mid2WidthMilli << ' ' << r.highGainMilli << ' ' << r.highCutHz;
    q << "eax_lower_eq " << lg << ' ' << lc << ' ' << m1g << ' ' << m1c << ' ' << m1w << ' '
      << m2g << ' ' << m2c << ' ' << m2w << ' ' << hg << ' ' << hc;
    if (!expectEq("eax_lower_eq", cpp.str(), oracle.query(q.str()))) return false;
  }
  for (int32_t res : {-500, 200, 600, 1999, 2000, 3500, 4000, 5999, 6000, 9000}) {
    for (int32_t pk : {-10000, -9000, -1200, 0, 1000, 2000, 3010, 6000}) {
      const auto w = efx::lowerEaxAutoWahIr(60000, 60000, res, pk);
      std::ostringstream cpp, q;
      cpp << w.attackUs << ' ' << w.releaseUs << ' ' << w.resonanceCenti << ' ' << w.peakGainMicro;
      q << "eax_lower_autowah 60000 60000 " << res << ' ' << pk;
      if (!expectEq("eax_lower_autowah", cpp.str(), oracle.query(q.str()))) return false;
    }
  }
  for (uint32_t wv = 0u; wv <= 4u; ++wv) {
    const auto rm = efx::lowerEaxRingModIr(440000ll * static_cast<int64_t>(wv + 1u), 800ll, wv);
    std::ostringstream cpp, q;
    cpp << rm.freqMilliHz << ' ' << rm.hpCutHz << ' ' << rm.waveform << ' ' << rm.unipolarAm;
    q << "eax_lower_ringmod " << (440000ll * static_cast<int64_t>(wv + 1u)) << " 800 " << wv;
    if (!expectEq("eax_lower_ringmod", cpp.str(), oracle.query(q.str()))) return false;

    const auto fs = efx::lowerEaxFreqShifterIr(100000ll * static_cast<int64_t>(wv), wv, 4u - wv);
    std::ostringstream cppF, qF;
    cppF << fs.freqMilliHz << ' ' << fs.packedDirs;
    qF << "eax_lower_fshift " << (100000ll * static_cast<int64_t>(wv)) << ' ' << wv << ' ' << (4u - wv);
    if (!expectEq("eax_lower_fshift", cppF.str(), oracle.query(qF.str()))) return false;
  }

  // 5. EAX environment-size scaling, EAX 3.0 extended reverb, HF LPF filters, slot lock, 3D factors, 5.0 speakers.
  for (int i = 0; i < 32; ++i) {
    const int64_t oldSz = (i == 0) ? 7500ll : static_cast<int64_t>(rng.range(500u, 110000u));
    const int64_t newSz = (i == 0) ? 7500ll : static_cast<int64_t>(rng.range(500u, 110000u));
    const int64_t dm = static_cast<int64_t>(rng.range(50u, 25000u));
    const int64_t rd = static_cast<int64_t>(rng.range(0u, 350000u));
    const int64_t vd = static_cast<int64_t>(rng.range(0u, 120000u));
    const int32_t rm = static_cast<int32_t>(rng.range(0u, 12000u)) - 10500;
    const int32_t vm = static_cast<int32_t>(rng.range(0u, 13000u)) - 10500;
    const uint32_t fl = rng.range(0u, 63u);
    const auto sc = efx::scaleEaxReverbByEnvSize(oldSz, newSz, dm, rd, vd, rm, vm, fl);
    std::ostringstream cpp, q;
    cpp << sc.decayTimeMs << ' ' << sc.reflDelayUs << ' ' << sc.reverbDelayUs << ' '
        << sc.reflMb << ' ' << sc.reverbMb;
    q << "eax_env_scale " << oldSz << ' ' << newSz << ' ' << dm << ' ' << rd << ' ' << vd << ' '
      << rm << ' ' << vm << ' ' << fl;
    if (!expectEq("eax_env_scale", cpp.str(), oracle.query(q.str()))) return false;
  }
  for (int i = 0; i < 24; ++i) {
    const int32_t lr = (i == 0) ? -10000 : static_cast<int32_t>(rng.range(0u, 11000u)) - 10500;
    const int32_t lrh = static_cast<int32_t>(rng.range(0u, 11000u)) - 10500;
    const int32_t lrl = static_cast<int32_t>(rng.range(0u, 11000u)) - 10500;
    const int32_t lrf = static_cast<int32_t>(rng.range(0u, 12000u)) - 10500;
    const int32_t lrv = static_cast<int32_t>(rng.range(0u, 13000u)) - 10500;
    const int32_t aa = static_cast<int32_t>(rng.range(0u, 200u)) - 150;
    const int64_t es = static_cast<int64_t>(rng.range(500u, 110000u));
    const int64_t df = static_cast<int64_t>(rng.range(0u, 1200u));
    const int64_t dt = static_cast<int64_t>(rng.range(50u, 25000u));
    const int64_t dhf = static_cast<int64_t>(rng.range(50u, 2500u));
    const int64_t dlf = static_cast<int64_t>(rng.range(50u, 2500u));
    const int64_t rd = static_cast<int64_t>(rng.range(0u, 320000u));
    const int64_t ld = static_cast<int64_t>(rng.range(0u, 120000u));
    const int64_t ed = static_cast<int64_t>(rng.range(0u, 1200u));
    const int64_t md = static_cast<int64_t>(rng.range(0u, 1200u));
    const int64_t rr = static_cast<int64_t>(rng.range(0u, 12000u));
    const uint32_t fl = rng.range(0u, 63u);
    const auto r = efx::lowerEax30ReverbIr(lr, lrh, lrl, lrf, lrv, aa, es, df, dt, dhf, dlf,
                                           rd, ld, ed, md, rr, fl);
    std::ostringstream cpp, q;
    cpp << r.densityMilli << ' ' << r.diffusionMilli << ' ' << r.gainMilli << ' ' << r.gainHfMilli
        << ' ' << r.gainLfMilli << ' ' << r.decayTimeMs << ' ' << r.decayHfRatioMilli << ' '
        << r.reflGainMilli << ' ' << r.reflDelayUs << ' ' << r.lateGainMilli << ' '
        << r.lateDelayUs << ' ' << r.airAbsMilli << ' ' << r.roomRolloffMilli << ' '
        << r.decayHfLimit;
    q << "eax30_lower_reverb " << lr << ' ' << lrh << ' ' << lrl << ' ' << lrf << ' ' << lrv << ' '
      << aa << ' ' << es << ' ' << df << ' ' << dt << ' ' << dhf << ' ' << dlf << ' ' << rd << ' '
      << ld << ' ' << ed << ' ' << md << ' ' << rr << ' ' << fl;
    if (!expectEq("eax30_lower_reverb", cpp.str(), oracle.query(q.str()))) return false;
  }
  for (int i = 0; i < 32; ++i) {
    const int32_t dhf = static_cast<int32_t>(rng.range(0u, 11000u)) - 10500;
    const int32_t rhf = static_cast<int32_t>(rng.range(0u, 11000u)) - 10500;
    const int32_t lob = static_cast<int32_t>(rng.range(0u, 11000u)) - 10500;
    const int64_t obl = static_cast<int64_t>(rng.range(0u, 1200u)) - 100;
    const int32_t loc = static_cast<int32_t>(rng.range(0u, 11000u)) - 10500;
    const int64_t ocl = static_cast<int64_t>(rng.range(0u, 1200u)) - 100;
    const int32_t lex = static_cast<int32_t>(rng.range(0u, 11000u)) - 10500;
    const int64_t exl = static_cast<int64_t>(rng.range(0u, 1200u)) - 100;
    const auto f = efx::computeEaxSourceFilterParams(dhf, rhf, lob, obl, loc, ocl, lex, exl);
    std::ostringstream cpp, q;
    cpp << f.directLpGainHfMilli << ' ' << f.roomLpGainHfMilli;
    q << "eax_src_filter " << dhf << ' ' << rhf << ' ' << lob << ' ' << obl << ' '
      << loc << ' ' << ocl << ' ' << lex << ' ' << exl;
    if (!expectEq("eax_src_filter", cpp.str(), oracle.query(q.str()))) return false;
  }
  for (uint32_t lk = 0u; lk <= 1u; ++lk) {
    for (uint32_t isL = 0u; isL <= 1u; ++isL) {
      const bool ok = efx::eax45SlotWriteAllowed(lk != 0u, isL != 0u);
      std::ostringstream q;
      q << "eax45_slot_lock " << lk << ' ' << isL;
      if (!expectEq("eax45_slot_lock", ok ? "1" : "0", oracle.query(q.str()))) return false;
    }
  }
  for (uint32_t ver : {0u, 2u, 3u, 4u}) {
    for (int i = 0; i < 8; ++i) {
      const int64_t lr = static_cast<int64_t>(rng.range(0u, 12000u)) - 500;
      const int64_t sr = (i == 0) ? 0ll : static_cast<int64_t>(rng.range(0u, 12000u)) - 500;
      const int64_t ld = static_cast<int64_t>(rng.range(0u, 12000u)) - 500;
      const int64_t sd = (i == 1) ? 0ll : static_cast<int64_t>(rng.range(0u, 12000u)) - 500;
      const auto f = efx::computeEaxSource3dFactors(lr, sr, ld, sd, ver);
      std::ostringstream cpp, q;
      cpp << f.effectiveRolloffMilli << ' ' << f.effectiveDopplerMilli;
      q << "eax_src_3d_factors " << lr << ' ' << sr << ' ' << ld << ' ' << sd << ' ' << ver;
      if (!expectEq("eax_src_3d_factors", cpp.str(), oracle.query(q.str()))) return false;
    }
  }
  for (int i = 0; i < 24; ++i) {
    int32_t sp[8]{};
    for (int k = 0; k < 8; ++k) {
      sp[k] = (i == 0) ? -10000 : ((i == 1) ? 0 : static_cast<int32_t>(rng.range(0u, 11000u)) - 10500);
    }
    const auto m = efx::computeEax50SpeakerGainPanMilli(
        sp[0], sp[1], sp[2], sp[3], sp[4], sp[5], sp[6], sp[7]);
    std::ostringstream cpp, q;
    cpp << m.gainMilli << ' ' << m.panMilli;
    q << "eax50_speaker_mix";
    for (int k = 0; k < 8; ++k) q << ' ' << sp[k];
    if (!expectEq("eax50_speaker_mix", cpp.str(), oracle.query(q.str()))) return false;
  }

  // 6. Control-ring packet framing, EFX ID bounds & atomic batch drain cutoff vs Lean WireValidate.
  for (uint32_t op = 0u; op <= 25u; ++op) {
    for (uint32_t pb : {0u, 8u, 16u, 24u, 56u, 64u, 72u, 128u, 256u, 264u}) {
      for (uint32_t vid : {0u, 1u, 255u, 256u}) {
        const bool ok = dxca::protocol::validateControlPacketPayload(op, pb, vid);
        std::ostringstream q;
        q << "val_ctrl_pkt " << op << ' ' << pb << ' ' << vid;
        if (!expectEq("val_ctrl_pkt", ok ? "1" : "0", oracle.query(q.str()))) return false;
      }
    }
  }
  for (uint32_t op : {15u, 16u, 17u, 18u, 19u}) {
    for (uint32_t i1 : {0u, 1u, 18u, 19u, 63u, 64u}) {
      for (uint32_t i2 : {0u, 1u, 63u, 64u}) {
        const bool ok = dxca::protocol::validateEfxCommandIds(op, i1, i2);
        std::ostringstream q;
        q << "val_efx_ids " << op << ' ' << i1 << ' ' << i2;
        if (!expectEq("val_efx_ids", ok ? "1" : "0", oracle.query(q.str()))) return false;
      }
    }
  }
  for (int i = 0; i < 24; ++i) {
    const uint32_t df = (i % 5 == 0) ? 64u : rng.range(0u, 63u);
    uint32_t ss[4]{};
    uint32_t ff[4]{};
    for (int k = 0; k < 4; ++k) {
      ss[k] = (i % 7 == k) ? 19u : rng.range(0u, 18u);
      ff[k] = (i % 9 == k) ? 64u : rng.range(0u, 63u);
    }
    const bool ok = dxca::protocol::validateVoiceEfxSlots(df, ss, ff);
    std::ostringstream q;
    q << "val_voice_efx_slots " << df << ' ' << ss[0] << ' ' << ss[1] << ' ' << ss[2] << ' '
      << ss[3] << ' ' << ff[0] << ' ' << ff[1] << ' ' << ff[2] << ' ' << ff[3];
    if (!expectEq("val_voice_efx_slots", ok ? "1" : "0", oracle.query(q.str()))) return false;
  }
  for (uint32_t cap : {64u, 4096u}) {
    for (uint32_t depth : {0u, 1u, 2u}) {
      for (uint32_t pending : {0u, 1u, 10u, cap / 2u - 1u, cap / 2u, cap - 1u}) {
        const uint32_t ls = (pending >= 3u) ? (pending - 3u) : 0u;
        const uint32_t got = dxca::protocol::planBatchSafeDrainCount(pending, ls, depth, cap);
        std::ostringstream q;
        q << "plan_batch_drain " << pending << ' ' << ls << ' ' << depth << ' ' << cap;
        if (!expectEq("plan_batch_drain", std::to_string(got), oracle.query(q.str()))) return false;
      }
    }
  }
  return true;
}

bool checkX3dAudio(LeanOracleClient& oracle, SplitMix64& rng) {
  namespace sp = dxca::generated::spatial_ca;
  namespace xa2 = dxca::xaudio2;

  // 1. Default X3DAudio distance curves (Volume, LFE, LPFDirect, LPFReverb, Reverb).
  for (uint64_t nd : {0ull, 1ull, 250ull, 500ull, 999ull, 1000ull, 1001ull, 2000ull, 10000ull, 1000000ull}) {
    std::ostringstream cpp, q;
    cpp << sp::x3dDefaultVolumeGainMilli(nd) << ' ' << sp::x3dDefaultLfeGainMilli(nd) << ' '
        << sp::x3dDefaultLpfDirectMilli(nd) << ' ' << sp::x3dDefaultLpfReverbMilli(nd) << ' '
        << sp::x3dDefaultReverbGainMilli(nd);
    q << "x3d_defaults " << nd;
    if (!expectEq("x3d_defaults", cpp.str(), oracle.query(q.str()))) return false;
  }
  for (int i = 0; i < 24; ++i) {
    const uint64_t nd = rng.range(0u, 50000u);
    std::ostringstream cpp, q;
    cpp << sp::x3dDefaultVolumeGainMilli(nd) << ' ' << sp::x3dDefaultLfeGainMilli(nd) << ' '
        << sp::x3dDefaultLpfDirectMilli(nd) << ' ' << sp::x3dDefaultLpfReverbMilli(nd) << ' '
        << sp::x3dDefaultReverbGainMilli(nd);
    q << "x3d_defaults " << nd;
    if (!expectEq("x3d_defaults_rnd", cpp.str(), oracle.query(q.str()))) return false;
  }

  // 2. Custom distance curve segment interpolation + live evalCurve parity.
  for (int i = 0; i < 40; ++i) {
    const uint64_t d0 = (i == 0) ? 500ull : rng.range(0u, 2000u);
    const uint64_t d1 = (i == 0) ? 500ull : ((i == 1) ? 200ull : rng.range(0u, 3000u));
    const uint64_t v0 = rng.range(0u, 2500u);
    const uint64_t v1 = rng.range(0u, 2500u);
    const uint64_t nd = rng.range(0u, 3500u);
    const uint64_t mv = (i % 2 == 0) ? 2000ull : 1000ull;
    const uint32_t got = sp::x3dLerpCurveSegmentMilli(d0, v0, d1, v1, nd, mv);
    std::ostringstream q;
    q << "x3d_lerp_seg " << d0 << ' ' << v0 << ' ' << d1 << ' ' << v1 << ' ' << nd << ' ' << mv;
    if (!expectEq("x3d_lerp_seg", std::to_string(got), oracle.query(q.str()))) return false;
  }
  {
    const xa2::X3dDistancePoint pts[2] = {{0.2f, 1.0f}, {0.8f, 0.25f}};
    const float live = xa2::evalCurve(pts, 2u, 0.5f, 0.0f, 2000u);
    const uint32_t expected = static_cast<uint32_t>(std::stoul(oracle.query("x3d_lerp_seg 200 1000 800 250 500 2000")));
    if (std::llround(static_cast<double>(live) * 1000.0) != static_cast<long long>(expected)) {
      std::fprintf(stderr, "x3d_evalCurve live mismatch: got=%f expectedMilli=%u\n", live, expected);
      return false;
    }
  }

  // 3. Cone LPF combination & multiplicative gain combination.
  for (uint64_t c : {0ull, 100ull, 500ull, 900ull, 1000ull, 2000ull}) {
    std::ostringstream q;
    q << "x3d_cone_lpf " << c;
    if (!expectEq("x3d_cone_lpf", std::to_string(sp::x3dCombineConeLpfMilli(c)), oracle.query(q.str()))) {
      return false;
    }
  }
  for (int i = 0; i < 24; ++i) {
    const uint64_t b = rng.range(0u, 2500u);
    const uint64_t f = rng.range(0u, 2500u);
    const uint64_t m = (i % 2 == 0) ? 2000ull : 1000ull;
    std::ostringstream q;
    q << "x3d_combine_gain " << b << ' ' << f << ' ' << m;
    if (!expectEq("x3d_combine_gain", std::to_string(sp::x3dCombineGainMilli(b, f, m)), oracle.query(q.str()))) {
      return false;
    }
  }

  // 4. Cone evaluator.
  for (int i = 0; i < 32; ++i) {
    const uint64_t a = rng.range(0u, 6500u);
    const uint64_t inA = (i == 0) ? 0ull : rng.range(0u, 3200u);
    const uint64_t outA = (i == 0) ? 0ull : rng.range(0u, 6500u);
    const uint64_t iv = rng.range(0u, 2200u);
    const uint64_t ov = rng.range(0u, 2200u);
    const uint64_t mv = (i % 2 == 0) ? 2000ull : 1000ull;
    std::ostringstream q;
    q << "x3d_eval_cone " << a << ' ' << inA << ' ' << outA << ' ' << iv << ' ' << ov << ' ' << mv;
    if (!expectEq("x3d_eval_cone", std::to_string(sp::x3dEvalConeMilli(a, inA, outA, iv, ov, mv)), oracle.query(q.str()))) {
      return false;
    }
  }

  // 5. Doppler factor & ITD relative delay.
  for (int i = 0; i < 32; ++i) {
    const int64_t c = (i == 0) ? 0ll : ((i == 1) ? -343500ll : static_cast<int64_t>(rng.range(1000u, 1000000u)));
    const int64_t ds = (i == 2) ? 0ll : static_cast<int64_t>(rng.range(0u, 5000u)) - 500;
    const int64_t vl = static_cast<int64_t>(rng.range(0u, 400000u)) - 200000;
    const int64_t ve = static_cast<int64_t>(rng.range(0u, 400000u)) - 200000;
    std::ostringstream q;
    q << "x3d_doppler " << c << ' ' << ds << ' ' << vl << ' ' << ve;
    if (!expectEq("x3d_doppler", std::to_string(sp::x3dComputeDopplerMilli(c, ds, vl, ve)), oracle.query(q.str()))) {
      return false;
    }
  }
  for (int64_t pan : {-1500ll, -1000ll, -333ll, 0ll, 333ll, 1000ll, 1500ll}) {
    for (uint32_t isL = 0u; isL <= 1u; ++isL) {
      for (uint32_t isR = 0u; isR <= 1u; ++isR) {
        std::ostringstream q;
        q << "x3d_delay " << pan << ' ' << isL << ' ' << isR;
        if (!expectEq("x3d_delay",
                      std::to_string(sp::x3dComputeRelativeDelayMicro(pan, isL != 0u, isR != 0u)),
                      oracle.query(q.str()))) {
          return false;
        }
      }
    }
  }

  // 6. Speaker role decoder across all standard Windows speaker masks.
  for (uint32_t mask : {0x0u, 0x4u, 0x3u, 0xBu, 0x33u, 0x3Bu, 0x37u, 0x3Fu, 0x13Fu, 0x60Fu, 0x63Fu}) {
    for (uint32_t dstCh : {1u, 2u, 3u, 5u, 6u, 8u}) {
      for (uint32_t slot = 0u; slot < dstCh; ++slot) {
        std::ostringstream q;
        q << "x3d_role " << mask << ' ' << slot << ' ' << dstCh;
        if (!expectEq("x3d_role",
                      std::to_string(sp::x3dSpeakerRoleForSlot(mask, slot, dstCh)),
                      oracle.query(q.str()))) {
          return false;
        }
      }
    }
  }

  // 7. InnerRadius spread, dedicated LFE azimuth, and multichannel channelRadius weight.
  for (int i = 0; i < 24; ++i) {
    const uint64_t d = (i == 0) ? 0ull : rng.range(0u, 10000u);
    const uint64_t ir = (i == 1) ? 0ull : rng.range(0u, 10000u);
    const uint64_t ia = rng.range(0u, 6500u);
    std::ostringstream q;
    q << "x3d_inner_spread " << d << ' ' << ir << ' ' << ia;
    if (!expectEq("x3d_inner_spread",
                  std::to_string(sp::x3dComputeInnerSpreadMilli(d, ir, ia)),
                  oracle.query(q.str()))) {
      return false;
    }
  }
  for (uint64_t az : {0ull, 1571ull, 3142ull, 6279ull, 6280ull, 6283ull, 9000ull}) {
    std::ostringstream q;
    q << "x3d_lfe_az " << az;
    if (!expectEq("x3d_lfe_az",
                  sp::x3dIsDedicatedLfeAzimuth(az) ? "1" : "0",
                  oracle.query(q.str()))) {
      return false;
    }
  }
  for (int i = 0; i < 20; ++i) {
    const uint64_t d = (i == 0) ? 0ull : rng.range(0u, 10000u);
    const uint64_t r = (i == 1) ? 0ull : rng.range(0u, 5000u);
    std::ostringstream q;
    q << "x3d_ch_rad_w " << d << ' ' << r;
    if (!expectEq("x3d_ch_rad_w",
                  std::to_string(sp::x3dComputeChannelRadiusWeightMilli(d, r)),
                  oracle.query(q.str()))) {
      return false;
    }
  }

  // 8. Speaker-slot gain matrix synthesis (ZeroCenter, RedirectToLfe, explicit LFE, surround).
  for (uint32_t role = 0u; role <= 10u; ++role) {
    for (int i = 0; i < 8; ++i) {
      const uint32_t fl = ((i & 1) ? 0x10000u : 0u) | ((i & 2) ? 0x20000u : 0u);
      const bool hLfe = (i & 4) != 0;
      const bool hSur = (i % 2) == 0;
      const uint64_t dg = rng.range(0u, 2200u);
      const uint64_t lb = rng.range(0u, 2200u);
      const uint64_t rb = rng.range(0u, 2200u);
      const uint64_t lfe = rng.range(0u, 2200u);
      const int64_t pan = static_cast<int64_t>(rng.range(0u, 2400u)) - 1200;
      const int64_t fdot = static_cast<int64_t>(rng.range(0u, 2400u)) - 1200;
      const uint32_t got = sp::x3dComputeSpeakerSlotGainMilli(
          role, fl, hLfe, hSur, dg, lb, rb, lfe, pan, fdot);
      std::ostringstream q;
      q << "x3d_slot_gain " << role << ' ' << fl << ' ' << (hLfe ? 1 : 0) << ' ' << (hSur ? 1 : 0)
        << ' ' << dg << ' ' << lb << ' ' << rb << ' ' << lfe << ' ' << pan << ' ' << fdot;
      if (!expectEq("x3d_slot_gain", std::to_string(got), oracle.query(q.str()))) return false;
    }
  }

  // 9. Handle init validation & 0-channel / conditional output write guards + live x3dAudioInit check.
  for (uint32_t mask : {0u, 0x3u, 0x3Fu, 0x63Fu}) {
    for (int64_t spd : {-343500ll, 0ll, 1ll, 343500ll}) {
      const uint32_t got = sp::x3dResolveInitMask(mask, spd);
      std::ostringstream q;
      q << "x3d_init_mask " << mask << ' ' << spd;
      if (!expectEq("x3d_init_mask", std::to_string(got), oracle.query(q.str()))) return false;

      xa2::X3dHandleState st{};
      const bool ok = xa2::x3dAudioInit(mask, static_cast<float>(spd) * 0.001f, st);
      if (ok != (got != 0u) || (ok && st.speakerChannelMask != got)) {
        std::fprintf(stderr, "x3d_init live mismatch: mask=%u spd=%lld ok=%d got=%u st=%u\n",
                     mask, static_cast<long long>(spd), ok ? 1 : 0, got, st.speakerChannelMask);
        return false;
      }
    }
  }
  for (uint32_t fl : {0u, 0x1u, 0x2u, 0x40u, 0x43u}) {
    for (uint32_t sc : {0u, 1u, 6u}) {
      for (uint32_t dc : {0u, 2u, 6u}) {
        for (uint32_t hc : {0u, 1u}) {
          std::ostringstream cpp, q;
          cpp << (sp::x3dShouldWriteMatrix(fl, sc, dc) ? "1" : "0") << ' '
              << (sp::x3dShouldWriteDelay(fl, dc) ? "1" : "0") << ' '
              << (sp::x3dShouldWriteEmitterAngle(fl, hc != 0u) ? "1" : "0");
          q << "x3d_write_guards " << fl << ' ' << sc << ' ' << dc << ' ' << hc;
          if (!expectEq("x3d_write_guards", cpp.str(), oracle.query(q.str()))) return false;
        }
      }
    }
  }

  // 10. Remaining X3DAudio glue helpers (surround mask, ITD L/R roles, dedicated LFE slot,
  //     flagged scalar outputs, curve segment matching, speed sanitization, init/calc pointer guards).
  for (int i = 0; i < 64; ++i) {
    const uint32_t mask = (i < 8) ? std::array<uint32_t, 8>{0u, 0x3u, 0xBu, 0x33u, 0x3Fu, 0x13Fu, 0x60Fu, 0x63Fu}[i]
                                  : rng.range(0u, 0x7FFu);
    const uint32_t role = static_cast<uint32_t>(i % 12);
    const uint64_t lfeM = (i == 0) ? 0ull : rng.range(0u, 2500u);
    const uint32_t fl = rng.range(0u, 0x7Fu);
    const uint32_t kind = static_cast<uint32_t>(i % 5);
    const uint64_t nd = rng.range(0u, 2500u);
    const int64_t spd = (i % 4 == 0) ? 0ll : ((i % 4 == 1) ? -343500ll : static_cast<int64_t>(rng.range(1u, 500000u)));
    const uint32_t ptrBits = static_cast<uint32_t>(i % 16);
    std::ostringstream cpp, q;
    cpp << (sp::x3dHasSurroundSpeakers(mask) ? "1" : "0") << ' '
        << (sp::x3dRoleIsLeft(role) ? "1" : "0") << ' '
        << (sp::x3dRoleIsRight(role) ? "1" : "0") << ' '
        << sp::x3dComputeDedicatedLfeSlotGainMilli(role, lfeM) << ' '
        << (sp::x3dShouldWriteFlaggedOutput(fl, kind) ? "1" : "0") << ' '
        << (sp::x3dCurveSegmentMatches(nd, lfeM) ? "1" : "0") << ' '
        << sp::x3dSanitizeSpeedOfSoundMm(spd) << ' '
        << sp::x3dValidateInitArgs((ptrBits & 1u) != 0u, mask, spd) << ' '
        << (sp::x3dValidateCalcArgs((ptrBits & 1u) != 0u, (ptrBits & 2u) != 0u,
                                    (ptrBits & 4u) != 0u, (ptrBits & 8u) != 0u)
                ? "1"
                : "0");
    q << "x3d_glue " << mask << ' ' << role << ' ' << lfeM << ' ' << fl << ' ' << kind << ' '
      << nd << ' ' << spd << ' ' << ptrBits;
    if (!expectEq("x3d_glue", cpp.str(), oracle.query(q.str()))) return false;
  }

  // 11. DirectSound Phase D1: circular lock overlap, one-shot safe notify, capture cursors, pan combine.
  for (int i = 0; i < 40; ++i) {
    const uint32_t buf = (i == 0) ? 0u : (6u * (10u + rng.range(0u, 400u)));
    const uint32_t oa = rng.range(0u, buf + 16u);
    const uint32_t la = rng.range(0u, buf + 16u);
    const uint32_t ob = rng.range(0u, buf + 16u);
    const uint32_t lb = rng.range(0u, buf + 16u);
    std::ostringstream q;
    q << "ds_lock_overlap " << buf << ' ' << oa << ' ' << la << ' ' << ob << ' ' << lb;
    if (!expectEq("ds_lock_overlap",
                  dxca::dsound::locksOverlapCircular(buf, oa, la, ob, lb) ? "1" : "0",
                  oracle.query(q.str()))) {
      return false;
    }
  }
  for (int i = 0; i < 32; ++i) {
    const uint32_t buf = 4096u;
    const uint32_t prev = (i < 4) ? 3000u : rng.range(0u, buf);
    const uint32_t cur = (i < 4) ? 0u : rng.range(0u, buf);
    const uint32_t tgt = (i < 4) ? 0u : rng.range(0u, buf + 8u);
    const bool lp = (i & 1) != 0;
    const bool pl = (i & 2) != 0;
    std::ostringstream q;
    q << "ds_notify_safe " << prev << ' ' << cur << ' ' << tgt << ' ' << buf << ' '
      << (lp ? 1 : 0) << ' ' << (pl ? 1 : 0);
    if (!expectEq("ds_notify_safe",
                  dxca::dsound::notifyOffsetCrossedSafe(prev, cur, tgt, buf, lp, pl) ? "1" : "0",
                  oracle.query(q.str()))) {
      return false;
    }
  }
  for (int i = 0; i < 24; ++i) {
    const uint32_t ba = (i == 0) ? 0u : std::array<uint32_t, 5>{1u, 2u, 4u, 6u, 12u}[i % 5];
    const uint32_t buf = (i == 1) ? 0u : (ba * (16u + rng.range(0u, 400u)));
    const uint32_t rc = rng.range(0u, buf + 32u);
    const bool cap = (i & 1) != 0;
    const auto c = dxca::dsound::computeCaptureCursors(rc, ba, buf, cap);
    std::ostringstream cpp, q;
    cpp << c.capturePos << ' ' << c.readPos;
    q << "ds_cap_cursors " << rc << ' ' << ba << ' ' << buf << ' ' << (cap ? 1 : 0);
    if (!expectEq("ds_cap_cursors", cpp.str(), oracle.query(q.str()))) return false;
  }
  for (int32_t sp : {-12000, -10000, -3000, -600, 0, 600, 3000, 10000, 12000}) {
    for (int32_t pp : {-10000, -600, 0, 600, 10000}) {
      const auto m = dxca::dsound::combineDsPanGainMilli(sp, pp);
      std::ostringstream cpp, q;
      cpp << m.gainMilli << ' ' << m.panMilli;
      q << "ds_combine_pan " << sp << ' ' << pp;
      if (!expectEq("ds_combine_pan", cpp.str(), oracle.query(q.str()))) return false;
    }
  }

  // 12. DirectSound Phase D2 P1 validators (buffer flags, QI, Play, GetFormat, DS3D, SetFX, Acquire, Capture).
  for (int i = 0; i < 40; ++i) {
    const bool d8 = (i & 1) != 0;
    const bool pr = (i % 5 == 0);
    const uint32_t fl = rng.range(0u, 0xFFFFFu);
    const uint32_t bb = (i % 4 == 0) ? 4096u : (4u * rng.range(0u, 20000u));
    const uint32_t ba = (i == 0) ? 0u : 4u;
    const uint32_t bps = 192000u;
    std::ostringstream q;
    q << "ds_p1_buf_flags " << (d8 ? 1 : 0) << ' ' << (pr ? 1 : 0) << ' ' << fl << ' ' << bb
      << ' ' << ba << ' ' << bps;
    if (!expectEq("ds_p1_buf_flags",
                  std::to_string(dxca::dsound::validateDsBufferDescFlags(d8, pr, fl, bb, ba, bps)),
                  oracle.query(q.str()))) {
      return false;
    }
  }
  for (int i = 0; i < 32; ++i) {
    const bool d8 = (i & 1) != 0;
    const bool pr = (i & 2) != 0;
    const uint32_t bf = rng.range(0u, 0x7FFFFu);
    const uint32_t rk = static_cast<uint32_t>(i % 7);
    const uint32_t r1 = (i % 6 == 0) ? 1u : 0u;
    const uint32_t r2 = (i % 5 == 0) ? 2u : 0u;
    const uint32_t pf = rng.range(0u, 0x7Fu);
    const bool ext = (i & 4) != 0;
    const uint32_t alloc = std::array<uint32_t, 5>{0u, 15u, 16u, 18u, 40u}[i % 5];
    const auto gf = dxca::dsound::planDsGetFormat(ext, r1 == 0u, alloc, r2 == 0u);
    std::ostringstream cpp, q;
    cpp << (dxca::dsound::resolveDsBufferQi(d8, pr, bf, rk) ? "1" : "0") << ' '
        << (dxca::dsound::validateDsPlayFlags(pr, bf, r1, r2, pf) ? "1" : "0") << ' '
        << (gf.ok ? "1" : "0") << ' ' << gf.copyBytes << ' ' << gf.writtenBytes;
    q << "ds_p1_qi_play_fmt " << (d8 ? 1 : 0) << ' ' << (pr ? 1 : 0) << ' ' << bf << ' ' << rk
      << ' ' << r1 << ' ' << r2 << ' ' << pf << ' ' << (ext ? 1 : 0) << ' ' << alloc;
    if (!expectEq("ds_p1_qi_play_fmt", cpp.str(), oracle.query(q.str()))) return false;
  }
  for (int i = 0; i < 32; ++i) {
    const uint32_t ap = static_cast<uint32_t>(i % 4);
    const uint32_t ic = rng.range(0u, 400u);
    const uint32_t oc = rng.range(0u, 400u);
    const uint32_t md = static_cast<uint32_t>(i % 4);
    const int64_t mn = static_cast<int64_t>(rng.range(0u, 20000u)) - 1000;
    const int64_t mx = static_cast<int64_t>(rng.range(0u, 20000u)) - 1000;
    const int32_t cv = static_cast<int32_t>(rng.range(0u, 12000u)) - 11000;
    const int64_t df = static_cast<int64_t>(rng.range(0u, 10000u)) - 1000;
    const int64_t dp = static_cast<int64_t>(rng.range(0u, 12000u)) - 1000;
    const int64_t ro = static_cast<int64_t>(rng.range(0u, 12000u)) - 1000;
    std::ostringstream cpp, q;
    cpp << (dxca::dsound::validateDs3dApply(ap) ? "1" : "0") << ' '
        << (dxca::dsound::validateDs3dBufferScalars(ic, oc, md, mn, mx, cv) ? "1" : "0") << ' '
        << (dxca::dsound::validateDs3dListenerScalars(df, dp, ro) ? "1" : "0");
    q << "ds_p1_3d " << ap << ' ' << ic << ' ' << oc << ' ' << md << ' ' << mn << ' ' << mx
      << ' ' << cv << ' ' << df << ' ' << dp << ' ' << ro;
    if (!expectEq("ds_p1_3d", cpp.str(), oracle.query(q.str()))) return false;
  }
  for (int i = 0; i < 40; ++i) {
    const uint32_t bm = rng.range(0u, 127u);
    const uint32_t ec = static_cast<uint32_t>(i % 6);
    const uint32_t cl = static_cast<uint32_t>((i + 1) % 6);
    const uint32_t sz = (i % 3 == 0) ? 36u : 20u;
    const uint32_t fl = (i % 2 == 0) ? 0x80000000u : rng.range(0u, 0x4Fu);
    const uint32_t r1 = (i % 7 == 0) ? 1u : 0u;
    const uint32_t bb = 4u * rng.range(0u, 4096u);
    const uint32_t ba = (i == 0) ? 0u : 4u;
    const uint32_t fxc = static_cast<uint32_t>(i % 3);
    const bool kd = (i % 2) == 0;
    std::ostringstream cpp, q;
    cpp << dxca::dsound::validateSetFxPreconditions(
               (bm & 1u) != 0u, (bm & 2u) != 0u, (bm & 4u) != 0u, (bm & 8u) != 0u,
               ec, (bm & 16u) != 0u, (bm & 32u) != 0u)
        << ' ' << dxca::dsound::classifyDsEffectDesc(sz, 36u, fl, r1, 0u, kd) << ' '
        << dxca::dsound::validateAcquireResources(
               (bm & 1u) != 0u, (bm & 2u) != 0u, (bm & 64u) != 0u, fl, ec, cl, (bm & 32u) != 0u)
        << ' ' << dxca::dsound::validateDsCaptureCreate(fl, bb, ba, fxc, (bm & 16u) != 0u);
    q << "ds_p1_fx_cap " << bm << ' ' << ec << ' ' << cl << ' ' << sz << ' ' << fl << ' ' << r1
      << ' ' << bb << ' ' << ba << ' ' << fxc << ' ' << (kd ? 1 : 0);
    if (!expectEq("ds_p1_fx_cap", cpp.str(), oracle.query(q.str()))) return false;
  }

  // Phase D3: I3DL2 environment presets (0..31), all 9 DSFX validators, and DSFX lowerers.
  for (uint32_t pr = 0u; pr <= 31u; ++pr) {
    const auto p = dxca::dsound::lookupI3dl2EnvPreset(pr);
    std::ostringstream cpp, q;
    cpp << p.roomMb << ' ' << p.roomHfMb << ' ' << p.decayTimeMs << ' ' << p.decayHfRatioMilli
        << ' ' << p.reflMb << ' ' << p.reflDelayUs << ' ' << p.reverbMb << ' ' << p.reverbDelayUs
        << ' ' << p.diffusionMilli << ' ' << p.densityMilli;
    q << "dsfx_i3dl2_preset " << pr;
    if (!expectEq("dsfx_i3dl2_preset", cpp.str(), oracle.query(q.str()))) return false;
  }
  for (int i = 0; i < 48; ++i) {
    const uint32_t gr = (i == 0) ? 0u : ((i == 1) ? 1001u : rng.range(1u, 1000u));
    const uint32_t gw = static_cast<uint32_t>(i % 3);
    const int64_t wd = static_cast<int64_t>(rng.range(0u, 120000u)) - 5000;
    const int64_t dp = static_cast<int64_t>(rng.range(0u, 120000u)) - 5000;
    const int64_t fb = static_cast<int64_t>(rng.range(0u, 220000u)) - 110000;
    const int64_t fr = static_cast<int64_t>(rng.range(0u, 12000u)) - 500;
    const int64_t dl = static_cast<int64_t>(rng.range(0u, 2200000u)) - 1000;
    const int64_t ph = static_cast<int64_t>(i % 7) - 1;
    const int64_t gDb = static_cast<int64_t>(rng.range(0u, 16000u)) - 10000;
    const int64_t hz = static_cast<int64_t>(rng.range(0u, 18000u)) - 50;
    std::ostringstream cpp, q;
    cpp << (dxca::efx_ir::validateDsfxGargleParams(gr, gw) ? "1" : "0") << ' '
        << (dxca::efx_ir::validateDsfxChorusParams(wd, dp, fb, fr, gw, dl, ph) ? "1" : "0") << ' '
        << (dxca::efx_ir::validateDsfxFlangerParams(wd, dp, fb, fr, gw, dl, ph) ? "1" : "0") << ' '
        << (dxca::efx_ir::validateDsfxEchoParams(wd, fb, dl, dl, ph) ? "1" : "0") << ' '
        << (dxca::efx_ir::validateDsfxDistortionParams(gDb, wd, hz, hz, hz) ? "1" : "0") << ' '
        << (dxca::efx_ir::validateDsfxCompressorParams(gDb, dl, 200000, gDb, 300, 4000) ? "1" : "0")
        << ' ' << (dxca::efx_ir::validateDsfxParamEqParams(hz, 1200, gDb) ? "1" : "0") << ' '
        << (dxca::efx_ir::validateDsfxWavesReverbParams(gDb, gDb, 1000000, 500) ? "1" : "0");
    q << "dsfx_validate_core " << gr << ' ' << gw << ' ' << wd << ' ' << dp << ' ' << fb << ' '
      << fr << ' ' << dl << ' ' << ph << ' ' << gDb << ' ' << hz;
    if (!expectEq("dsfx_validate_core", cpp.str(), oracle.query(q.str()))) return false;
  }
  for (int i = 0; i < 32; ++i) {
    const int64_t rm = (i == 0) ? -1000 : static_cast<int64_t>(rng.range(0u, 11000u)) - 10500;
    const int64_t rhf = (i == 0) ? -100 : static_cast<int64_t>(rng.range(0u, 11000u)) - 10500;
    const int64_t rr = (i == 0) ? 0 : static_cast<int64_t>(rng.range(0u, 11000u)) - 500;
    const int64_t dt = (i == 0) ? 1490 : static_cast<int64_t>(rng.range(0u, 22000u));
    const int64_t dhf = (i == 0) ? 830 : static_cast<int64_t>(rng.range(0u, 2200u));
    const int64_t rf = (i == 0) ? -2602 : static_cast<int64_t>(rng.range(0u, 12000u)) - 10500;
    const int64_t rfd = (i == 0) ? 7000 : static_cast<int64_t>(rng.range(0u, 320000u)) - 1000;
    const int64_t rv = (i == 0) ? 200 : static_cast<int64_t>(rng.range(0u, 13000u)) - 10500;
    const int64_t rvd = (i == 0) ? 11000 : static_cast<int64_t>(rng.range(0u, 110000u)) - 1000;
    const int64_t df = (i == 0) ? 100000 : static_cast<int64_t>(rng.range(0u, 110000u)) - 5000;
    const int64_t dn = (i == 0) ? 100000 : static_cast<int64_t>(rng.range(0u, 110000u)) - 5000;
    const int64_t hfr = (i == 0) ? 5000 : static_cast<int64_t>(rng.range(0u, 22000u));
    const bool ok = dxca::efx_ir::validateDsfxI3dl2ReverbParams(rm, rhf, rr, dt, dhf, rf, rfd, rv,
                                                                rvd, df, dn, hfr);
    std::ostringstream q;
    q << "dsfx_validate_i3dl2 " << rm << ' ' << rhf << ' ' << rr << ' ' << dt << ' ' << dhf << ' '
      << rf << ' ' << rfd << ' ' << rv << ' ' << rvd << ' ' << df << ' ' << dn << ' ' << hfr;
    if (!expectEq("dsfx_validate_i3dl2", ok ? "1" : "0", oracle.query(q.str()))) return false;
  }
  for (int i = 0; i < 48; ++i) {
    const int64_t lUs = static_cast<int64_t>(rng.range(0u, 2200000u)) - 5000;
    const int64_t rUs = static_cast<int64_t>(rng.range(0u, 2200000u)) - 5000;
    const int64_t fb = static_cast<int64_t>(rng.range(0u, 1100u)) - 50;
    const int32_t pan = (i % 2 == 0) ? 0 : 1;
    const int64_t wd = static_cast<int64_t>(rng.range(0u, 1100u)) - 50;
    const uint32_t gr = rng.range(0u, 1200u);
    const uint32_t gw = static_cast<uint32_t>(i % 3);
    const int64_t wIn = static_cast<int64_t>(rng.range(0u, 10000u)) - 9800;
    const int64_t wMix = static_cast<int64_t>(rng.range(0u, 10000u)) - 9800;
    const int64_t peBw = static_cast<int64_t>(rng.range(50u, 3800u));
    const auto ec = dxca::efx_ir::lowerDsfxEchoIr(lUs, rUs, fb, pan, wd);
    const auto ga = dxca::efx_ir::lowerDsfxGargleIr(gr, gw);
    const auto wr = dxca::efx_ir::lowerDsfxWavesReverbIr(wIn, wMix, 1500, 500);
    const auto pe = dxca::efx_ir::lowerDsfxParamEqIr(1000, peBw, wIn);
    std::ostringstream cpp, q;
    cpp << ec.delayUs << ' ' << ec.lrDelayUs << ' ' << ec.spreadMilli << ' ' << ga.rateHz << ' '
        << ga.waveform << ' ' << wr.gainMilli << ' ' << wr.lateGainMilli << ' '
        << pe.mid1WidthMilli << ' ' << pe.mid1GainMilli;
    q << "dsfx_lower_new " << lUs << ' ' << rUs << ' ' << fb << ' ' << pan << ' ' << wd << ' '
      << gr << ' ' << gw << ' ' << wIn << ' ' << wMix << ' ' << peBw;
    if (!expectEq("dsfx_lower_new", cpp.str(), oracle.query(q.str()))) return false;
  }

  // DirectSound + DMO Batches 1-3 residual formalization differential queries.
  for (int i = 0; i < 48; ++i) {
    const uint32_t bm = rng.range(0u, 63u);
    const uint32_t spk = (i == 0) ? 0u : ((i == 1) ? 0x00140004u : rng.range(0u, 0x00B50010u));
    const int32_t vMb = static_cast<int32_t>(rng.range(0u, 22000u)) - 11000;
    const uint32_t freq = (i % 5 == 0) ? 0u : rng.range(0u, 210000u);
    const uint32_t sz = (i == 0) ? 0u : (4u * rng.range(1u, 4096u));
    const uint32_t playP = rng.range(0u, sz + 64u);
    const uint32_t fl = static_cast<uint32_t>(i % 8);
    const uint32_t pKind = static_cast<uint32_t>(i % 11);
    const uint32_t pId = (i % 4 == 0) ? (0x10000u + static_cast<uint32_t>(i % 10))
                                      : static_cast<uint32_t>(i % 35);
    const auto ta = dxca::dsound::stepDsoundTryAddRef(1u, spk, (bm & 1u) != 0u);
    const auto ir = dxca::dsound::stepDsoundInternalRelease(spk);
    const auto dv = dxca::dsound::validateDsVolume((bm & 2u) != 0u, vMb);
    const auto dp = dxca::dsound::validateDsPan((bm & 2u) != 0u, vMb);
    const auto fr = dxca::dsound::resolveDsFrequency((bm & 4u) != 0u, (bm & 8u) != 0u,
                                                     (bm & 2u) != 0u, freq, 44100u);
    const auto wl = dxca::dsound::computeFallbackWriteLead(playP, sz, 4u, (bm & 16u) != 0u);
    const auto st = dxca::dsound::composeDsStatusFlags((bm & 4u) != 0u, (bm & 16u) != 0u,
                                                       (bm & 32u) != 0u);
    const auto lk = dxca::dsound::validateDsLockArgs((bm & 4u) != 0u, (bm & 8u) != 0u, fl, true,
                                                     true, (bm & 1u) != 0u, (bm & 2u) != 0u);
    const auto sk = dxca::dsound::validateDsSeekPos((bm & 4u) != 0u, (bm & 8u) != 0u, playP, sz, 4u);
    const auto qs = dxca::dsound::queryEaxPropSupport(pKind, pId);
    const auto ax = dxca::dsound::planVoiceAuxSendSlot(pKind % 5u, 4u, freq % 1500u, sz % 1500u);
    std::ostringstream cpp, q;
    cpp << (ta.ok ? "1" : "0") << ' ' << ta.nextTotalRef << ' ' << ir.nextTotalRef << ' '
        << (ir.shouldDestroy ? "1" : "0") << ' '
        << (dxca::dsound::validateDsSpeakerConfig(spk) ? "1" : "0") << ' ' << dv << ' ' << dp
        << ' ' << fr.status << ' ' << fr.nextFreq << ' ' << wl << ' ' << st << ' ' << lk << ' '
        << sk.status << ' ' << sk.frameOffset << ' ' << qs << ' ' << (ax.emit ? "1" : "0") << ' '
        << ax.nextSendIdx << ' ' << ax.inlineFlagBit;
    q << "ds_b123_ctrl " << bm << ' ' << spk << ' ' << vMb << ' ' << freq << ' ' << playP << ' '
      << sz << ' ' << fl << ' ' << pKind << ' ' << pId;
    if (!expectEq("ds_b123_ctrl", cpp.str(), oracle.query(q.str()))) return false;
  }
  for (int i = 0; i < 48; ++i) {
    const uint64_t r = rng.range(0u, 8192u);
    const uint64_t w = (i % 5 == 0) ? r : (r + rng.range(0u, 4096u));
    const uint32_t cap = (i == 0) ? 0u : (64u * rng.range(1u, 32u));
    const uint32_t bpf = std::array<uint32_t, 4>{0u, 2u, 4u, 8u}[i % 4];
    const uint32_t bm = rng.range(0u, 63u);
    const uint32_t sIdx = (i % 7 == 0) ? 1u : 0u;
    const uint32_t fl = static_cast<uint32_t>(i % 4);
    const uint32_t stg = rng.range(0u, 256u);
    const uint32_t maxO = rng.range(0u, 256u);
    const auto cc = dxca::dsound::stepCaptureRingConsume(w, r, cap, bpf);
    const auto dt = dxca::dsound::stepDmoSetType((bm & 1u) != 0u, (bm & 2u) != 0u, (bm & 4u) != 0u,
                                                 sIdx, fl, (bm & 8u) != 0u, (bm & 16u) != 0u);
    const auto ds = dxca::dsound::stepDmoStreamOutput((bm & 2u) != 0u, (bm & 4u) != 0u, stg, maxO,
                                                      bpf, (bm & 32u) != 0u, fl);
    const auto di = dxca::dsound::planDmoInPlaceProcess((bm & 32u) != 0u, stg, fl, (bm & 2u) != 0u,
                                                        (bm & 4u) != 0u, bpf);
    const bool dw = dxca::dsound::validateDmoWaveFormat(
        (bm & 1u) != 0u ? 3u : 1u, (bm & 2u) != 0u ? 2u : 1u, 48000u,
        (bm & 1u) != 0u ? 32u : 16u, bpf, 48000u * bpf, false, (bm & 1u) != 0u);
    std::ostringstream cpp, q;
    cpp << (cc.valid ? "1" : "0") << ' ' << cc.alignedReadOff << ' ' << cc.toReadBytes << ' '
        << dt.code << ' ' << (dt.commitFormat ? "1" : "0") << ' ' << ds.code << ' '
        << ds.copyBytes << ' ' << ds.nextStagedBytes << ' ' << ds.outStatus << ' '
        << (ds.discardInPlace ? "1" : "0") << ' ' << di.code << ' ' << di.frames << ' '
        << (dw ? "1" : "0");
    q << "ds_b123_cap_dmo " << w << ' ' << r << ' ' << cap << ' ' << bpf << ' ' << bm << ' '
      << sIdx << ' ' << fl << ' ' << stg << ' ' << maxO;
    if (!expectEq("ds_b123_cap_dmo", cpp.str(), oracle.query(q.str()))) return false;
  }

  // DirectSound + DMO Batch 4 residual formalization differential queries (all 20 functions).
  for (int i = 0; i < 64; ++i) {
    const uint32_t bm = rng.range(0u, 31u);
    const uint32_t fl = (i == 0) ? 0u : ((i == 1) ? 1u : ((i == 2) ? 2u : rng.range(0u, 20u)));
    const uint32_t dfMicro =
        (i == 0) ? 0u : ((i == 1) ? 1000000u : rng.range(0u, 5000000u));
    const uint32_t freq = (i == 0) ? 0u : rng.range(1u, 4000000u);
    const int32_t spkId = static_cast<int32_t>(rng.range(0u, 14u)) - 3;
    const uint32_t prop = static_cast<uint32_t>(i % 18);
    const uint32_t sIdx = (i % 5 == 0) ? 1u : 0u;
    const int32_t pdUs = static_cast<int32_t>(rng.range(0u, 6000u)) - 1200;
    const uint32_t dUs = (i == 0) ? 0u : rng.range(1u, 3000000u);
    const uint32_t maxD = (i == 0) ? 0u : rng.range(1u, 70000u);
    const auto sz = dxca::dsound::computeDmoSizeInfo(sIdx, (bm & 1u) != 0u, (bm & 2u) != 0u,
                                                     (bm & 4u) != 0u, fl);
    const auto ist = dxca::dsound::computeDmoInputStatus(sIdx, (bm & 1u) != 0u, (bm & 8u) != 0u);
    std::ostringstream cpp, q;
    cpp << (dxca::dsound::validateDsCaptureLockArgs(fl, (bm & 1u) != 0u, (bm & 2u) != 0u,
                                                    (bm & 4u) != 0u, (bm & 8u) != 0u)
                ? "1"
                : "0")
        << ' ' << dxca::dsound::composeDsCaptureStatusFlags((bm & 1u) != 0u, (bm & 2u) != 0u)
        << ' ' << (dxca::dsound::validateDsCaptureFxAecMode(fl) ? "1" : "0") << ' '
        << dxca::dsound::resolveDsCaptureFxAecStatus((bm & 1u) != 0u) << ' '
        << (dxca::dsound::validateDsEnumeratedGuidSlot(fl, 16u) ? "1" : "0") << ' '
        << dxca::dsound::computeDsSpeedOfSoundMm(dfMicro) << ' '
        << dxca::dsound::computeDsPitchRatioMicro(freq, 48000u) << ' '
        << (dxca::dsound::shouldMuteDs3dAtMaxDist((bm & 4u) != 0u, dfMicro, freq) ? "1" : "0")
        << ' ' << (dxca::dsound::validateDs3dOrientationNonCollinear(dfMicro) ? "1" : "0") << ' '
        << (dxca::dsound::validateEax45SpeakerId(spkId) ? "1" : "0") << ' '
        << dxca::dsound::clampEax45SpeakerIdx(spkId) << ' '
        << dxca::dsound::resolveEax45PrimarySlot(fl) << ' '
        << (dxca::dsound::validateEax45FxPropIndex(prop) ? "1" : "0") << ' '
        << dxca::dsound::clampEax45MaxSends(fl) << ' '
        << dxca::dsound::stepDmoProcessInput(sIdx, (bm & 1u) != 0u, (bm & 2u) != 0u,
                                             (bm & 4u) != 0u, (bm & 8u) != 0u)
        << ' ' << sz.code << ' ' << sz.minSize << ' ' << sz.align << ' ' << ist.code << ' '
        << ist.flags << ' ' << dxca::dsound::computeDmoCompressorLatencyHns(pdUs) << ' '
        << dxca::dsound::computeDmoRingDelayFrames(dUs, 48000u, maxD, 65536u) << ' '
        << dxca::dsound::clampDmoFeedbackMilli(pdUs, (bm & 16u) != 0u);
    q << "ds_b4_residual " << bm << ' ' << fl << ' ' << dfMicro << ' ' << freq << ' ' << spkId
      << ' ' << prop << ' ' << sIdx << ' ' << pdUs << ' ' << dUs << ' ' << maxD;
    if (!expectEq("ds_b4_residual", cpp.str(), oracle.query(q.str()))) return false;
  }

  // DirectSound + DMO Batch 5 final residual formalization differential queries (all 12 functions).
  for (int i = 0; i < 64; ++i) {
    const uint32_t bm = rng.range(0u, 15u);
    const uint32_t refs = (i < 4) ? static_cast<uint32_t>(i) : rng.range(0u, 8u);
    const uint32_t ep = rng.range(0u, 20u);
    const uint32_t seq = rng.range(0u, 20u);
    const uint64_t acc = rng.range(0u, 10000u);
    const uint64_t st = rng.range(0u, 5000u);
    const uint64_t now = (i % 4 == 0) ? rng.range(0u, 128u) : rng.range(0u, 10000u);
    const uint32_t pKind = static_cast<uint32_t>(i % 11);
    const uint32_t pId = (i % 5 == 0) ? (0x10000u + static_cast<uint32_t>(i % 10))
                                      : static_cast<uint32_t>(i % 34);
    const auto acq = dxca::dsound::stepDsSessionAcquire(refs, (bm & 1u) != 0u);
    const auto rel = dxca::dsound::stepDsSessionRelease(refs);
    const auto pp = dxca::dsound::resolvePrimaryClockOnPlay(acc, st, now, (bm & 4u) != 0u);
    const auto lk = dxca::dsound::stepDmoLock((bm & 8u) != 0u, refs);
    std::ostringstream cpp, q;
    cpp << (acq.ok ? "1" : "0") << ' ' << acq.nextRefs << ' ' << (acq.resetPools ? "1" : "0")
        << ' ' << rel.nextRefs << ' ' << (rel.callClose ? "1" : "0") << ' '
        << (dxca::dsound::validateDsPoolTransition((bm & 1u) != 0u, (bm & 2u) != 0u) ? "1" : "0")
        << ' ' << (dxca::dsound::shouldAcceptCursorSlotState(ep, seq) ? "1" : "0") << ' '
        << dxca::dsound::stepPrimaryClockAccum(acc, st, now, (bm & 4u) != 0u) << ' '
        << pp.nextAccumMs << ' ' << pp.nextStartMs << ' '
        << (dxca::dsound::validateDmoStreamIndex(refs % 3u) ? "1" : "0") << ' '
        << dxca::dsound::validateDmoSupportedTypeIndex(refs % 3u, ep % 4u) << ' '
        << dxca::dsound::validateDmoCurrentTypeQuery(refs % 3u, (bm & 1u) != 0u, (bm & 2u) != 0u)
        << ' ' << (lk.shouldEnter ? "1" : "0") << ' ' << (lk.shouldLeave ? "1" : "0") << ' '
        << lk.nextDepth << ' ' << dxca::dsound::eaxPropMinPayloadBytes(pKind, pId) << ' '
        << (dxca::dsound::validateEaxPropPayloadSize(pKind, pId, static_cast<uint32_t>(now))
                ? "1"
                : "0");
    q << "ds_b5_final " << bm << ' ' << refs << ' ' << ep << ' ' << seq << ' ' << acc << ' ' << st
      << ' ' << now << ' ' << pKind << ' ' << pId;
    if (!expectEq("ds_b5_final", cpp.str(), oracle.query(q.str()))) return false;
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
