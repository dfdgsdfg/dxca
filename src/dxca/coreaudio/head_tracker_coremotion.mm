// SPDX-License-Identifier: LGPL-2.1-or-later
// @formal-binding: F-BACK-1.5 | lean: DxcaCore.WireValidate, DxcaCore.RtPeripherals
#import <CoreMotion/CoreMotion.h>
#import <Foundation/Foundation.h>

#include "coreaudio/head_tracker.hpp"
#include "protocol/com_lifecycle.hpp"
#include "protocol/wire_validate.hpp"

#include <fcntl.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

#include <cmath>
#include <cstring>
#include <string>
#include <thread>

namespace dxca::coreaudio {

struct HeadTracker::Impl {
#if defined(__MAC_OS_X_VERSION_MAX_ALLOWED) && __MAC_OS_X_VERSION_MAX_ALLOWED >= 140000
  API_AVAILABLE(macos(14.0))
  CMHeadphoneMotionManager* manager = nil;
  NSOperationQueue* queue = nil;
#endif
  bool hasRef = false;
  bool ipcRecenterPending = false;
  bool hasLastIpcRaw = false;
  double refW = 1.0;
  double refX = 0.0;
  double refY = 0.0;
  double refZ = 0.0;
  double lastIpcW = 1.0;
  double lastIpcX = 0.0;
  double lastIpcY = 0.0;
  double lastIpcZ = 0.0;

  int ipcFd = -1;
  std::string ipcPath{};
  dev_t ipcDev = 0;
  ino_t ipcIno = 0;
  bool hasIpcStat = false;
  std::atomic<bool> ipcStop{false};
  std::thread ipcThread{};
};

namespace {

void normalizeQuat(double& w, double& x, double& y, double& z) noexcept {
  if (!std::isfinite(w) || !std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z)) {
    w = 1.0;
    x = 0.0;
    y = 0.0;
    z = 0.0;
    return;
  }
  const double lenSq = w * w + x * x + y * y + z * z;
  const double len = std::sqrt(lenSq);
  if (std::isfinite(len) && len > 1.0e-9) {
    w /= len;
    x /= len;
    y /= len;
    z /= len;
  } else {
    w = 1.0;
    x = 0.0;
    y = 0.0;
    z = 0.0;
  }
}

}  // namespace

HeadTracker::HeadTracker() : impl_(new Impl()) {
  quat_[0].store(1.0f, std::memory_order_relaxed);
  quat_[1].store(0.0f, std::memory_order_relaxed);
  quat_[2].store(0.0f, std::memory_order_relaxed);
  quat_[3].store(0.0f, std::memory_order_relaxed);
}

HeadTracker::~HeadTracker() {
  stop();
  delete impl_;
  impl_ = nullptr;
}

bool HeadTracker::available() const noexcept {
#if defined(__MAC_OS_X_VERSION_MAX_ALLOWED) && __MAC_OS_X_VERSION_MAX_ALLOWED >= 140000
  if (@available(macOS 14.0, *)) {
    @autoreleasepool {
      CMHeadphoneMotionManager* probe = [[CMHeadphoneMotionManager alloc] init];
      return probe.deviceMotionAvailable != NO;
    }
  }
#endif
  return false;
}

void HeadTracker::publishQuaternion(float w, float x, float y, float z) noexcept {
  double dw = w;
  double dx = x;
  double dy = y;
  double dz = z;
  normalizeQuat(dw, dx, dy, dz);
  // Serialize non-RT writers (CoreMotion queue, IPC thread, control thread recenter/stop)
  // to uphold RtPeripherals.lean::SeqLock's single-writer precondition.
  // IOProc reader getQuaternion() remains 100% lock-free.
  protocol::ScopedHierarchicalLock lock(writeMu_, protocol::LockLevel::Xapo);
  const uint32_t s = seq_.load(std::memory_order_relaxed);
  seq_.store(s + 1u, std::memory_order_relaxed);
  std::atomic_thread_fence(std::memory_order_release);
  quat_[0].store(static_cast<float>(dw), std::memory_order_relaxed);
  quat_[1].store(static_cast<float>(dx), std::memory_order_relaxed);
  quat_[2].store(static_cast<float>(dy), std::memory_order_relaxed);
  quat_[3].store(static_cast<float>(dz), std::memory_order_relaxed);
  seq_.store(s + 2u, std::memory_order_release);
}

void HeadTracker::setSyntheticQuaternionForTest(float w, float x, float y, float z) noexcept {
  publishQuaternion(w, x, y, z);
  active_.store(true, std::memory_order_release);
}

void HeadTracker::recenter() {
  protocol::ScopedHierarchicalLock lock(writeMu_, protocol::LockLevel::Xapo);
  if (impl_) {
    if (ipcActive_.load(std::memory_order_acquire)) {
      if (impl_->hasLastIpcRaw) {
        impl_->refW = impl_->lastIpcW;
        impl_->refX = impl_->lastIpcX;
        impl_->refY = impl_->lastIpcY;
        impl_->refZ = impl_->lastIpcZ;
        impl_->hasRef = true;
        impl_->ipcRecenterPending = false;
      } else {
        impl_->hasRef = false;
        impl_->ipcRecenterPending = true;
      }
    } else {
      impl_->hasRef = false;
    }
  }
  const uint32_t s = seq_.load(std::memory_order_relaxed);
  seq_.store(s + 1u, std::memory_order_relaxed);
  std::atomic_thread_fence(std::memory_order_release);
  quat_[0].store(1.0f, std::memory_order_relaxed);
  quat_[1].store(0.0f, std::memory_order_relaxed);
  quat_[2].store(0.0f, std::memory_order_relaxed);
  quat_[3].store(0.0f, std::memory_order_relaxed);
  seq_.store(s + 2u, std::memory_order_release);
}

bool HeadTracker::start(uint32_t mode, bool isHeadphoneRoute, const char* ipcSocketPath) {
  mode_ = mode;
  stop();
  if (mode == 3u) {
    char defaultSockBuf[128]{};
    const char* rawPath = nullptr;
    if (ipcSocketPath != nullptr && ipcSocketPath[0] != '\0') {
      rawPath = ipcSocketPath;
    } else {
      std::snprintf(defaultSockBuf, sizeof(defaultSockBuf), "/tmp/dxca-headtrack-%ld.sock",
                    static_cast<long>(getpid()));
      rawPath = defaultSockBuf;
    }
    struct sockaddr_un addr{};
    if (std::strlen(rawPath) >= sizeof(addr.sun_path)) {
      return false;
    }
    // Check whether an existing entry at rawPath is a non-socket (refuse to unlink regular files)
    // or a live bound socket (fall back to a per-PID socket instead of stealing another process's).
    struct stat existingSt{};
    if (::lstat(rawPath, &existingSt) == 0) {
      if (!S_ISSOCK(existingSt.st_mode)) {
        return false;
      }
      const int probeFd = ::socket(AF_UNIX, SOCK_DGRAM, 0);
      bool canUnlinkStale = false;
      if (probeFd >= 0) {
        (void)::fcntl(probeFd, F_SETFD, FD_CLOEXEC);
        struct sockaddr_un probeAddr{};
        probeAddr.sun_family = AF_UNIX;
        std::snprintf(probeAddr.sun_path, sizeof(probeAddr.sun_path), "%s", rawPath);
        if (::connect(probeFd, reinterpret_cast<const struct sockaddr*>(&probeAddr),
                      sizeof(probeAddr)) != 0) {
          // Only treat as a stale orphan socket when connect fails with ECONNREFUSED and we own it;
          // live sockets (including SOCK_STREAM or other users' sockets) fall back to per-PID path.
          canUnlinkStale = (errno == ECONNREFUSED) && (existingSt.st_uid == ::geteuid());
        }
        ::close(probeFd);
      }
      if (!canUnlinkStale) {
        std::snprintf(defaultSockBuf, sizeof(defaultSockBuf), "/tmp/dxca-headtrack-%ld.sock",
                      static_cast<long>(getpid()));
        rawPath = defaultSockBuf;
        if (::lstat(rawPath, &existingSt) == 0) {
          if (!S_ISSOCK(existingSt.st_mode) || existingSt.st_uid != ::geteuid()) {
            return false;
          }
          ::unlink(rawPath);
        }
      } else {
        ::unlink(rawPath);
      }
    }
    const int fd = ::socket(AF_UNIX, SOCK_DGRAM, 0);
    if (fd < 0) {
      return false;
    }
    (void)::fcntl(fd, F_SETFD, FD_CLOEXEC);
    const int flags = ::fcntl(fd, F_GETFL, 0);
    if (flags >= 0) {
      (void)::fcntl(fd, F_SETFL, flags | O_NONBLOCK);
    }
    addr.sun_family = AF_UNIX;
    std::snprintf(addr.sun_path, sizeof(addr.sun_path), "%s", rawPath);
    if (::bind(fd, reinterpret_cast<const struct sockaddr*>(&addr), sizeof(addr)) != 0) {
      ::close(fd);
      return false;
    }
    (void)::chmod(rawPath, 0600);
    struct stat boundSt{};
    impl_->hasIpcStat = (::lstat(rawPath, &boundSt) == 0);
    impl_->ipcDev = impl_->hasIpcStat ? boundSt.st_dev : 0;
    impl_->ipcIno = impl_->hasIpcStat ? boundSt.st_ino : 0;

    impl_->ipcFd = fd;
    impl_->ipcPath = rawPath;
    impl_->ipcStop.store(false, std::memory_order_release);
    publishQuaternion(1.0f, 0.0f, 0.0f, 0.0f);
    active_.store(true, std::memory_order_release);
    ipcActive_.store(true, std::memory_order_release);
    impl_->ipcThread = std::thread([this, fd]() {
      while (!impl_->ipcStop.load(std::memory_order_acquire)) {
        struct pollfd pfd{};
        pfd.fd = fd;
        pfd.events = POLLIN;
        const int pr = ::poll(&pfd, 1, 25);
        if (pr <= 0) {
          continue;
        }
        uint8_t buf[64]{};
        const ssize_t n = ::recvfrom(fd, buf, sizeof(buf), 0, nullptr, nullptr);
        if (n < 24) {
          continue;
        }
        const uint32_t magic =
            static_cast<uint32_t>(buf[0]) | (static_cast<uint32_t>(buf[1]) << 8u) |
            (static_cast<uint32_t>(buf[2]) << 16u) | (static_cast<uint32_t>(buf[3]) << 24u);
        const uint16_t ver = static_cast<uint16_t>(buf[4]) | (static_cast<uint16_t>(buf[5]) << 8u);
        const uint16_t pktFlags =
            static_cast<uint16_t>(buf[6]) | (static_cast<uint16_t>(buf[7]) << 8u);
        const auto action = dxca::protocol::validateDhtrDatagramHeader(static_cast<uint64_t>(n),
                                                                       magic, ver, pktFlags);
        if (action == dxca::protocol::DhtrAction::Recenter) {
          recenter();
          continue;
        }
        if (action != dxca::protocol::DhtrAction::Orientation) {
          continue;
        }
        float q[4]{};
        std::memcpy(q, buf + 8u, sizeof(q));
        if (!std::isfinite(q[0]) || !std::isfinite(q[1]) || !std::isfinite(q[2]) ||
            !std::isfinite(q[3])) {
          continue;
        }
        const float nsq = q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3];
        if (!std::isfinite(nsq) || nsq < 1.0e-8f) {
          continue;
        }
        double rw = q[0];
        double rx = q[1];
        double ry = q[2];
        double rz = q[3];
        normalizeQuat(rw, rx, ry, rz);
        double relW = rw;
        double relX = rx;
        double relY = ry;
        double relZ = rz;
        {
          protocol::ScopedHierarchicalLock lock(writeMu_, protocol::LockLevel::Xapo);
          impl_->lastIpcW = rw;
          impl_->lastIpcX = rx;
          impl_->lastIpcY = ry;
          impl_->lastIpcZ = rz;
          impl_->hasLastIpcRaw = true;
          if (impl_->ipcRecenterPending) {
            impl_->refW = rw;
            impl_->refX = rx;
            impl_->refY = ry;
            impl_->refZ = rz;
            impl_->hasRef = true;
            impl_->ipcRecenterPending = false;
            relW = 1.0;
            relX = 0.0;
            relY = 0.0;
            relZ = 0.0;
          } else if (impl_->hasRef) {
            // Conjugate(ref) * cur
            const double cw = impl_->refW;
            const double cx = -impl_->refX;
            const double cy = -impl_->refY;
            const double cz = -impl_->refZ;
            relW = cw * rw - cx * rx - cy * ry - cz * rz;
            relX = cw * rx + cx * rw + cy * rz - cz * ry;
            relY = cw * ry - cx * rz + cy * rw + cz * rx;
            relZ = cw * rz + cx * ry - cy * rx + cz * rw;
            normalizeQuat(relW, relX, relY, relZ);
          }
        }
        publishQuaternion(static_cast<float>(relW), static_cast<float>(relX),
                          static_cast<float>(relY), static_cast<float>(relZ));
      }
    });
    return true;
  }

  const bool wantActive = (mode == 1u) || (mode == 2u && isHeadphoneRoute);
  if (!wantActive) {
    publishQuaternion(1.0f, 0.0f, 0.0f, 0.0f);
    return false;
  }

#if defined(__MAC_OS_X_VERSION_MAX_ALLOWED) && __MAC_OS_X_VERSION_MAX_ALLOWED >= 140000
  if (@available(macOS 14.0, *)) {
    @autoreleasepool {
      if (!impl_->manager) {
        impl_->manager = [[CMHeadphoneMotionManager alloc] init];
      }
      if (!impl_->manager.deviceMotionAvailable) {
        return false;
      }
      if (!impl_->queue) {
        impl_->queue = [[NSOperationQueue alloc] init];
        impl_->queue.name = @"dxca.headtracker";
        impl_->queue.maxConcurrentOperationCount = 1;
      }
      impl_->hasRef = false;
      HeadTracker* selfPtr = this;
      [impl_->manager
          startDeviceMotionUpdatesToQueue:impl_->queue
                              withHandler:^(CMDeviceMotion* motion, NSError* error) {
                                if (error || !motion || !selfPtr->impl_) {
                                  return;
                                }
                                const CMQuaternion q = motion.attitude.quaternion;
                                double relW = 1.0, relX = 0.0, relY = 0.0, relZ = 0.0;
                                bool initializedRef = false;
                                {
                                  protocol::ScopedHierarchicalLock lock(selfPtr->writeMu_,
                                                                        protocol::LockLevel::Xapo);
                                  if (!selfPtr->impl_->hasRef) {
                                    selfPtr->impl_->refW = q.w;
                                    selfPtr->impl_->refX = q.x;
                                    selfPtr->impl_->refY = q.y;
                                    selfPtr->impl_->refZ = q.z;
                                    normalizeQuat(selfPtr->impl_->refW, selfPtr->impl_->refX,
                                                  selfPtr->impl_->refY, selfPtr->impl_->refZ);
                                    selfPtr->impl_->hasRef = true;
                                    initializedRef = true;
                                  } else {
                                    // Relative rotation: q_rel = conj(q_ref) * q_cur
                                    const double rw = selfPtr->impl_->refW;
                                    const double rx = -selfPtr->impl_->refX;
                                    const double ry = -selfPtr->impl_->refY;
                                    const double rz = -selfPtr->impl_->refZ;
                                    relW = rw * q.w - rx * q.x - ry * q.y - rz * q.z;
                                    relX = rw * q.x + rx * q.w + ry * q.z - rz * q.y;
                                    relY = rw * q.y - rx * q.z + ry * q.w + rz * q.x;
                                    relZ = rw * q.z + rx * q.y - ry * q.x + rz * q.w;
                                  }
                                }
                                if (initializedRef) {
                                  selfPtr->publishQuaternion(1.0f, 0.0f, 0.0f, 0.0f);
                                  return;
                                }
                                // CoreMotion Z is gravity up, Y is forward; map yaw around OpenAL Y-up axis cleanly.
                                selfPtr->publishQuaternion(
                                    static_cast<float>(relW), static_cast<float>(relX),
                                    static_cast<float>(relZ), static_cast<float>(-relY));
                              }];
      active_.store(true, std::memory_order_release);
      return true;
    }
  }
#endif
  return false;
}

void HeadTracker::updateRoute(bool isHeadphoneRoute, const char* ipcSocketPath) {
  if (mode_ == 0u) {
    stop();
    return;
  }
  if (mode_ == 3u) {
    if (!ipcActive_.load(std::memory_order_acquire)) {
      (void)start(mode_, isHeadphoneRoute, ipcSocketPath);
    }
    return;
  }
  if (mode_ == 2u && !isHeadphoneRoute) {
    stop();
    return;
  }
  if (!active_.load(std::memory_order_acquire)) {
    (void)start(mode_, isHeadphoneRoute, ipcSocketPath);
  } else {
    recenter();
  }
}

void HeadTracker::stop() {
  active_.store(false, std::memory_order_release);
  ipcActive_.store(false, std::memory_order_release);
  if (impl_) {
    impl_->ipcStop.store(true, std::memory_order_release);
    if (impl_->ipcThread.joinable()) {
      impl_->ipcThread.join();
    }
    if (impl_->ipcFd >= 0) {
      ::close(impl_->ipcFd);
      impl_->ipcFd = -1;
    }
    if (!impl_->ipcPath.empty()) {
      struct stat curSt{};
      if (!impl_->hasIpcStat ||
          (::lstat(impl_->ipcPath.c_str(), &curSt) == 0 && S_ISSOCK(curSt.st_mode) &&
           curSt.st_dev == impl_->ipcDev && curSt.st_ino == impl_->ipcIno)) {
        ::unlink(impl_->ipcPath.c_str());
      }
      impl_->ipcPath.clear();
      impl_->hasIpcStat = false;
    }
  }
#if defined(__MAC_OS_X_VERSION_MAX_ALLOWED) && __MAC_OS_X_VERSION_MAX_ALLOWED >= 140000
  if (@available(macOS 14.0, *)) {
    if (impl_ && impl_->manager) {
      @autoreleasepool {
        [impl_->manager stopDeviceMotionUpdates];
        if (impl_->queue) {
          [impl_->queue waitUntilAllOperationsAreFinished];
        }
      }
    }
  }
#endif
  publishQuaternion(1.0f, 0.0f, 0.0f, 0.0f);
}

}  // namespace dxca::coreaudio
