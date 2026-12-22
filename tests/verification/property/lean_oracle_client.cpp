// SPDX-License-Identifier: LGPL-2.1-or-later
#include "lean_oracle_client.hpp"

namespace dxca::test::lean_diff {

bool LeanOracleClient::start(const std::string& binPath) {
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

LeanOracleClient::~LeanOracleClient() {
  stop();
}

std::string LeanOracleClient::query(const std::string& cmd) {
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

void LeanOracleClient::stop() {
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
  os << (ok ? "ok" : "err") << ' ' << m.playPos << ' ' << m.lockedStart << ' ' << m.lockedLen << ' '
     << (m.isLocked ? 1u : 0u) << ' ' << m.cursorWraps << ' ' << m.safeLockCommits;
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
  os << (ok ? "ok" : "err") << ' ' << m.writeOffset << ' ' << m.readOffset << ' ' << m.overrunCount
     << ' ' << m.producedBytes;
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
  os << (ok ? "ok" : "err") << ' ' << m.written << ' ' << m.played << ' ' << (m.running ? 1u : 0u)
     << ' ' << (m.eventSignaled ? 1u : 0u) << ' ' << m.eventsSignaled;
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

}  // namespace dxca::test::lean_diff
