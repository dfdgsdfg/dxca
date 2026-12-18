// SPDX-License-Identifier: LGPL-2.1-or-later
#import <CoreMotion/CoreMotion.h>
#import <Foundation/Foundation.h>

#include "dxca/coreaudio/head_tracker.hpp"

#include <cmath>

namespace dxca::coreaudio {

struct HeadTracker::Impl {
#if defined(__MAC_OS_X_VERSION_MAX_ALLOWED) && __MAC_OS_X_VERSION_MAX_ALLOWED >= 140000
  API_AVAILABLE(macos(14.0))
  CMHeadphoneMotionManager* manager = nil;
  NSOperationQueue* queue = nil;
#endif
  bool hasRef = false;
  double refW = 1.0;
  double refX = 0.0;
  double refY = 0.0;
  double refZ = 0.0;
};

namespace {

void normalizeQuat(double& w, double& x, double& y, double& z) noexcept {
  const double len = std::sqrt(w * w + x * x + y * y + z * z);
  if (len > 1.0e-9) {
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
  const uint32_t s = seq_.load(std::memory_order_relaxed);
  seq_.store(s + 1u, std::memory_order_release);
  quat_[0].store(static_cast<float>(dw), std::memory_order_relaxed);
  quat_[1].store(static_cast<float>(dx), std::memory_order_relaxed);
  quat_[2].store(static_cast<float>(dy), std::memory_order_relaxed);
  quat_[3].store(static_cast<float>(dz), std::memory_order_relaxed);
  seq_.store(s + 2u, std::memory_order_release);
}

void HeadTracker::getQuaternion(float& outW, float& outX, float& outY, float& outZ) const noexcept {
  for (int attempt = 0; attempt < 16; ++attempt) {
    const uint32_t s0 = seq_.load(std::memory_order_acquire);
    if ((s0 & 1u) != 0u) {
      continue;
    }
    const float w = quat_[0].load(std::memory_order_relaxed);
    const float x = quat_[1].load(std::memory_order_relaxed);
    const float y = quat_[2].load(std::memory_order_relaxed);
    const float z = quat_[3].load(std::memory_order_relaxed);
    const uint32_t s1 = seq_.load(std::memory_order_acquire);
    if (s0 == s1) {
      outW = w;
      outX = x;
      outY = y;
      outZ = z;
      return;
    }
  }
  outW = 1.0f;
  outX = 0.0f;
  outY = 0.0f;
  outZ = 0.0f;
}

void HeadTracker::setSyntheticQuaternionForTest(float w, float x, float y, float z) noexcept {
  publishQuaternion(w, x, y, z);
  active_.store(true, std::memory_order_release);
}

void HeadTracker::recenter() {
  if (impl_) {
    impl_->hasRef = false;
  }
  publishQuaternion(1.0f, 0.0f, 0.0f, 0.0f);
}

bool HeadTracker::start(uint32_t mode, bool isHeadphoneRoute) {
  mode_ = mode;
  stop();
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
      [impl_->manager startDeviceMotionUpdatesToQueue:impl_->queue
                                          withHandler:^(CMDeviceMotion* motion, NSError* error) {
        if (error || !motion || !selfPtr->impl_) {
          return;
        }
        const CMQuaternion q = motion.attitude.quaternion;
        if (!selfPtr->impl_->hasRef) {
          selfPtr->impl_->refW = q.w;
          selfPtr->impl_->refX = q.x;
          selfPtr->impl_->refY = q.y;
          selfPtr->impl_->refZ = q.z;
          normalizeQuat(selfPtr->impl_->refW, selfPtr->impl_->refX,
                        selfPtr->impl_->refY, selfPtr->impl_->refZ);
          selfPtr->impl_->hasRef = true;
          selfPtr->publishQuaternion(1.0f, 0.0f, 0.0f, 0.0f);
          return;
        }
        // Relative rotation: q_rel = conj(q_ref) * q_cur
        const double rw = selfPtr->impl_->refW;
        const double rx = -selfPtr->impl_->refX;
        const double ry = -selfPtr->impl_->refY;
        const double rz = -selfPtr->impl_->refZ;
        const double relW = rw * q.w - rx * q.x - ry * q.y - rz * q.z;
        const double relX = rw * q.x + rx * q.w + ry * q.z - rz * q.y;
        const double relY = rw * q.y - rx * q.z + ry * q.w + rz * q.x;
        const double relZ = rw * q.z + rx * q.y - ry * q.x + rz * q.w;
        // CoreMotion Z is gravity up, Y is forward; map yaw around OpenAL Y-up axis cleanly.
        selfPtr->publishQuaternion(static_cast<float>(relW), static_cast<float>(relX),
                                   static_cast<float>(relZ), static_cast<float>(-relY));
      }];
      active_.store(true, std::memory_order_release);
      return true;
    }
  }
#endif
  return false;
}

void HeadTracker::updateRoute(bool isHeadphoneRoute) {
  if (mode_ == 0u) {
    stop();
    return;
  }
  if (mode_ == 2u && !isHeadphoneRoute) {
    stop();
    return;
  }
  if (!active_.load(std::memory_order_acquire)) {
    (void)start(mode_, isHeadphoneRoute);
  } else {
    recenter();
  }
}

void HeadTracker::stop() {
  active_.store(false, std::memory_order_release);
#if defined(__MAC_OS_X_VERSION_MAX_ALLOWED) && __MAC_OS_X_VERSION_MAX_ALLOWED >= 140000
  if (@available(macOS 14.0, *)) {
    if (impl_ && impl_->manager) {
      @autoreleasepool {
        [impl_->manager stopDeviceMotionUpdates];
      }
    }
  }
#endif
  publishQuaternion(1.0f, 0.0f, 0.0f, 0.0f);
}

}  // namespace dxca::coreaudio
