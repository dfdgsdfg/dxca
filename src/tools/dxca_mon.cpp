// SPDX-License-Identifier: LGPL-2.1-or-later
#include "dxca/config/env.hpp"
#include "dxca/live_status.h"

#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <thread>
#include <vector>

namespace {

volatile sig_atomic_t gStopRequested = 0;

void handleSignal(int) noexcept {
  gStopRequested = 1;
}

bool isPidAlive(uint32_t pid) noexcept {
  if (pid == 0u) {
    return false;
  }
  return (::kill(static_cast<pid_t>(pid), 0) == 0) || (errno == EPERM);
}

std::vector<DxcaLiveStatusSnapshot> collectActiveSnapshots(const std::filesystem::path& dir) {
  std::vector<DxcaLiveStatusSnapshot> out;
  std::error_code ec;
  if (!std::filesystem::exists(dir, ec) || !std::filesystem::is_directory(dir, ec)) {
    return out;
  }
  for (const auto& entry : std::filesystem::directory_iterator(dir, ec)) {
    if (ec || !entry.is_regular_file(ec)) {
      continue;
    }
    const std::string name = entry.path().filename().string();
    if (name.rfind("dxca-status-", 0u) != 0u || name.size() < 4u ||
        name.compare(name.size() - 4u, 4u, ".bin") != 0) {
      continue;
    }
    const int fd = ::open(entry.path().c_str(), O_RDONLY);
    if (fd < 0) {
      continue;
    }
    struct stat st {};
    if (::fstat(fd, &st) != 0 ||
        st.st_size < static_cast<off_t>(sizeof(DxcaLiveStatusSnapshot))) {
      ::close(fd);
      continue;
    }
    void* mapped = ::mmap(nullptr, sizeof(DxcaLiveStatusSnapshot), PROT_READ, MAP_SHARED, fd, 0);
    if (mapped == MAP_FAILED) {
      ::close(fd);
      continue;
    }
    DxcaLiveStatusSnapshot snap{};
    const bool ok =
        dxcaLiveStatusRead(static_cast<const DxcaLiveStatusSnapshot*>(mapped), &snap);
    ::munmap(mapped, sizeof(DxcaLiveStatusSnapshot));
    ::close(fd);
    if (ok && isPidAlive(snap.pid)) {
      out.push_back(snap);
    }
  }
  std::sort(out.begin(), out.end(),
            [](const DxcaLiveStatusSnapshot& a, const DxcaLiveStatusSnapshot& b) {
              return a.pid < b.pid;
            });
  return out;
}

void printJsonString(const char* s) {
  std::putchar('"');
  for (const char* p = s ? s : ""; *p != '\0'; ++p) {
    const unsigned char c = static_cast<unsigned char>(*p);
    if (c == '"' || c == '\\') {
      std::printf("\\%c", c);
    } else if (c < 0x20u) {
      std::printf("\\u%04x", c);
    } else {
      std::putchar(c);
    }
  }
  std::putchar('"');
}

void printJson(const std::vector<DxcaLiveStatusSnapshot>& snaps) {
  std::puts("[");
  for (size_t i = 0u; i < snaps.size(); ++i) {
    const auto& s = snaps[i];
    std::printf("  {\"pid\":%u,\"process\":", s.pid);
    printJsonString(s.processName);
    std::printf(
        ",\"sampleRate\":%u,\"periodFrames\":%u,\"activeVoices\":%u,\"maxVoices\":%u,"
        "\"hrtfActive\":%s,\"headphone\":%s,\"bluetooth\":%s,\"headTracking\":%s,"
        "\"headTrackingMode\":%u,\"focusMuted\":%s,\"fallbackClock\":%s,"
        "\"captureActive\":%s,\"btPopGuard\":%s,"
        "\"focusGain\":%.3f,\"rtUnderruns\":%llu,\"renderBlockNsMax\":%llu,"
        "\"completedEpoch\":%llu,\"reconfigures\":%llu,\"droppedPackets\":%llu}%s\n",
        s.sampleRate, s.periodFrames, s.activeVoices, s.maxVoices,
        (s.flags & DXCA_STATUS_FLAG_HRTF_ACTIVE) ? "true" : "false",
        (s.flags & DXCA_STATUS_FLAG_HEADPHONE) ? "true" : "false",
        (s.flags & DXCA_STATUS_FLAG_BLUETOOTH) ? "true" : "false",
        (s.flags & DXCA_STATUS_FLAG_HEAD_TRACKING) ? "true" : "false",
        s.headTrackingMode,
        (s.flags & DXCA_STATUS_FLAG_FOCUS_MUTED) ? "true" : "false",
        (s.flags & DXCA_STATUS_FLAG_FALLBACK_CLK) ? "true" : "false",
        (s.flags & DXCA_STATUS_FLAG_CAPTURE_ACTIVE) ? "true" : "false",
        (s.flags & DXCA_STATUS_FLAG_BT_POP_GUARD) ? "true" : "false",
        1.0 - static_cast<double>(std::min<uint32_t>(s.focusAttenMilli, 1000u)) * 0.001,
        static_cast<unsigned long long>(s.rtUnderruns),
        static_cast<unsigned long long>(s.renderBlockNsMax),
        static_cast<unsigned long long>(s.completedRenderEpoch),
        static_cast<unsigned long long>(s.reconfigureCount),
        static_cast<unsigned long long>(s.droppedPackets), (i + 1u < snaps.size()) ? "," : "");
  }
  std::puts("]");
}

void printTable(const std::filesystem::path& dir,
                const std::vector<DxcaLiveStatusSnapshot>& snaps) {
  std::printf("dxca-mon  dir=%s  active=%zu\n", dir.c_str(), snaps.size());
  std::puts(
      "PID      PROCESS          RATE    BUF   VOICES    DEV    HRTF HTRK  MUTE "
      "URUN MAX_US   EPOCH");
  if (snaps.empty()) {
    std::puts("(no active dxca audio sessions)");
    return;
  }
  for (const auto& s : snaps) {
    const char* devTag = (s.flags & DXCA_STATUS_FLAG_BLUETOOTH)
                             ? "BT"
                             : ((s.flags & DXCA_STATUS_FLAG_HEADPHONE) ? "HP" : "SPK");
    const char* hrtfTag = (s.flags & DXCA_STATUS_FLAG_HRTF_ACTIVE)
                              ? "on"
                              : (s.hrtfConfigMode == 2u ? "auto" : "off");
    const char* htrkTag = (s.flags & DXCA_STATUS_FLAG_HEAD_TRACKING)
                              ? (s.headTrackingMode == 3u ? "ipc" : "on")
                              : "off";
    const char* muteTag = (s.flags & DXCA_STATUS_FLAG_FOCUS_MUTED) ? "bg" : "fg";
    const double maxUs = static_cast<double>(s.renderBlockNsMax) / 1000.0;
    std::printf("%-8u %-16.16s %-7u %-5u %3u/%-5u %-6s %-4s %-5s %-4s %-4llu %-8.1f %llu\n",
                s.pid, s.processName[0] ? s.processName : "dxca", s.sampleRate, s.periodFrames,
                s.activeVoices, s.maxVoices, devTag, hrtfTag, htrkTag, muteTag,
                static_cast<unsigned long long>(s.rtUnderruns), maxUs,
                static_cast<unsigned long long>(s.completedRenderEpoch));
  }
}

void printUsage() {
  std::puts(
      "Usage: dxca-mon [--dir <path>] [--once] [--json] [--interval-ms <50..5000>]\n"
      "Reads active DxcaLiveStatusSnapshot files created by winedxca.so.");
}

}  // namespace

int main(int argc, char** argv) {
  const char* envDir = dxca::config::getenvNonEmpty("DXCA_STATUS_DIR");
  std::filesystem::path dir = envDir ? envDir : "/tmp";
  bool once = false;
  bool jsonOut = false;
  int intervalMs = 250;

  for (int i = 1; i < argc; ++i) {
    const std::string arg = argv[i];
    if (arg == "--once") {
      once = true;
    } else if (arg == "--json") {
      jsonOut = true;
      once = true;
    } else if (arg == "--dir" && i + 1 < argc) {
      dir = argv[++i];
    } else if (arg == "--interval-ms" && i + 1 < argc) {
      intervalMs = std::clamp(std::atoi(argv[++i]), 50, 5000);
    } else if (arg == "-h" || arg == "--help") {
      printUsage();
      return 0;
    } else {
      std::fprintf(stderr, "dxca-mon: unknown option: %s\n", arg.c_str());
      printUsage();
      return 2;
    }
  }

  if (once) {
    const auto snaps = collectActiveSnapshots(dir);
    if (jsonOut) {
      printJson(snaps);
    } else {
      printTable(dir, snaps);
    }
    return 0;
  }

  std::signal(SIGINT, &handleSignal);
  std::signal(SIGTERM, &handleSignal);
  while (!gStopRequested) {
    const auto snaps = collectActiveSnapshots(dir);
    std::fputs("\033[2J\033[H", stdout);
    printTable(dir, snaps);
    std::fflush(stdout);
    std::this_thread::sleep_for(std::chrono::milliseconds(intervalMs));
  }
  return 0;
}
