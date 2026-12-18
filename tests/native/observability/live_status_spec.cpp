// SPDX-License-Identifier: LGPL-2.1-or-later
#include "dxca/live_status.h"

#include <fcntl.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>

namespace {

bool check(bool cond, const char* msg) {
  if (!cond) {
    std::fprintf(stderr, "live_status_spec failure: %s\n", msg);
    return false;
  }
  return true;
}

bool writeSnapshotFile(const std::filesystem::path& path, const DxcaLiveStatusSnapshot& snap) {
  const int fd = ::open(path.c_str(), O_RDWR | O_CREAT | O_TRUNC, 0644);
  if (fd < 0) {
    return false;
  }
  DxcaLiveStatusSnapshot disk{};
  dxcaLiveStatusWrite(&disk, snap);
  const ssize_t wrote = ::write(fd, &disk, sizeof(disk));
  ::close(fd);
  return wrote == static_cast<ssize_t>(sizeof(disk));
}

bool runCommandCapture(const char* exePath,
                       const char* dirArg,
                       const char* modeFlag,
                       int* outExitCode,
                       std::string* outStdout) {
  int pipefd[2]{-1, -1};
  if (::pipe(pipefd) != 0) {
    return false;
  }
  const pid_t child = ::fork();
  if (child < 0) {
    ::close(pipefd[0]);
    ::close(pipefd[1]);
    return false;
  }
  if (child == 0) {
    ::close(pipefd[0]);
    ::dup2(pipefd[1], STDOUT_FILENO);
    ::close(pipefd[1]);
    const char* argv[] = {exePath, "--dir", dirArg, modeFlag, nullptr};
    ::execv(exePath, const_cast<char* const*>(argv));
    _exit(127);
  }
  ::close(pipefd[1]);
  outStdout->clear();
  char buf[512]{};
  for (;;) {
    const ssize_t n = ::read(pipefd[0], buf, sizeof(buf));
    if (n <= 0) {
      break;
    }
    outStdout->append(buf, static_cast<size_t>(n));
  }
  ::close(pipefd[0]);
  int status = 0;
  if (::waitpid(child, &status, 0) < 0 || !WIFEXITED(status)) {
    return false;
  }
  *outExitCode = WEXITSTATUS(status);
  return true;
}

}  // namespace

int main(int argc, char** argv) {
  static_assert(sizeof(DxcaLiveStatusSnapshot) == 256u, "DxcaLiveStatusSnapshot size mismatch");
  if (argc < 2) {
    std::fprintf(stderr, "usage: dxca-live-status-spec <path-to-dxca-mon>\n");
    return 2;
  }
  const char* monExe = argv[1];

  // 1. Seqlock write/read round-trip.
  {
    DxcaLiveStatusSnapshot shm{};
    DxcaLiveStatusSnapshot in{};
    in.pid = 4242u;
    in.sampleRate = 48000u;
    in.periodFrames = 256u;
    in.activeVoices = 7u;
    in.maxVoices = 128u;
    in.flags =
        DXCA_STATUS_FLAG_HRTF_ACTIVE | DXCA_STATUS_FLAG_BLUETOOTH | DXCA_STATUS_FLAG_HEAD_TRACKING;
    in.headTrackingMode = 3u;
    std::snprintf(in.processName, sizeof(in.processName), "reaper.exe");
    dxcaLiveStatusWrite(&shm, in);

    DxcaLiveStatusSnapshot out{};
    if (!check(dxcaLiveStatusRead(&shm, &out), "seqlock read must succeed") ||
        !check(out.pid == 4242u && out.activeVoices == 7u && out.headTrackingMode == 3u,
               "seqlock read fields must match written snapshot")) {
      return 1;
    }
  }

  // 2. End-to-end dxca-mon discovery, stale PID filtering, --once, and --json.
  {
    const std::filesystem::path tmpDir =
        std::filesystem::temp_directory_path() /
        ("dxca_mon_test_" + std::to_string(static_cast<long>(::getpid())));
    std::filesystem::remove_all(tmpDir);
    std::filesystem::create_directories(tmpDir);

    DxcaLiveStatusSnapshot live{};
    live.pid = static_cast<uint32_t>(::getpid());
    live.sampleRate = 96000u;
    live.periodFrames = 512u;
    live.activeVoices = 12u;
    live.maxVoices = 128u;
    live.flags = DXCA_STATUS_FLAG_HRTF_ACTIVE | DXCA_STATUS_FLAG_HEADPHONE |
                 DXCA_STATUS_FLAG_BT_POP_GUARD;
    live.headTrackingMode = 2u;
    live.completedRenderEpoch = 88u;
    std::snprintf(live.processName, sizeof(live.processName), "dxca_game");

    DxcaLiveStatusSnapshot dead = live;
    dead.pid = 9999999u;
    std::snprintf(dead.processName, sizeof(dead.processName), "stale_dead_proc");

    const std::filesystem::path livePath = tmpDir / "dxca-status-live-0.bin";
    const std::filesystem::path deadPath = tmpDir / "dxca-status-dead-0.bin";
    if (!check(writeSnapshotFile(livePath, live) && writeSnapshotFile(deadPath, dead),
               "writing fixture status files must succeed")) {
      std::filesystem::remove_all(tmpDir);
      return 1;
    }

    int code = -1;
    std::string tableOut;
    if (!check(runCommandCapture(monExe, tmpDir.c_str(), "--once", &code, &tableOut) && code == 0,
               "dxca-mon --once must exit 0") ||
        !check(tableOut.find("dxca_game") != std::string::npos,
               "dxca-mon --once must list live snapshot") ||
        !check(tableOut.find("stale_dead_proc") == std::string::npos,
               "dxca-mon --once must filter stale dead PID")) {
      std::filesystem::remove_all(tmpDir);
      return 1;
    }

    std::string jsonOut;
    if (!check(runCommandCapture(monExe, tmpDir.c_str(), "--json", &code, &jsonOut) && code == 0,
               "dxca-mon --json must exit 0") ||
        !check(jsonOut.find("\"process\":\"dxca_game\"") != std::string::npos &&
                   jsonOut.find("\"sampleRate\":96000") != std::string::npos &&
                   jsonOut.find("stale_dead_proc") == std::string::npos,
               "dxca-mon --json must output only active session fields")) {
      std::filesystem::remove_all(tmpDir);
      return 1;
    }

    std::filesystem::remove_all(tmpDir);
  }

  return 0;
}
