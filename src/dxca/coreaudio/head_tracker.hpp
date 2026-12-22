// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <mutex>

#if defined(__clang__) && defined(__has_cpp_attribute)
#if __has_cpp_attribute(clang::nonblocking)
#define DXCA_RT_NONBLOCKING [[clang::nonblocking]]
#else
#define DXCA_RT_NONBLOCKING
#endif
#else
#define DXCA_RT_NONBLOCKING
#endif

namespace dxca::coreaudio {

// Non-RT CoreMotion headphone orientation adapter publishing atomic quaternions for MixerRt.
class HeadTracker {
public:
  HeadTracker();
  ~HeadTracker();

  HeadTracker(const HeadTracker&) = delete;
  HeadTracker& operator=(const HeadTracker&) = delete;

  bool start(uint32_t mode, bool isHeadphoneRoute, const char* ipcSocketPath = nullptr);
  void updateRoute(bool isHeadphoneRoute, const char* ipcSocketPath = nullptr);
  void stop();
  void recenter();

  bool active() const noexcept { return active_.load(std::memory_order_acquire); }
  bool ipcActive() const noexcept { return ipcActive_.load(std::memory_order_acquire); }
  bool available() const noexcept;

  // Reads current relative orientation quaternion (w, x, y, z) lock-free.
  // tryGetQuaternion returns false on writer contention so RT callers keep the previous pose.
  bool tryGetQuaternion(float& outW, float& outX, float& outY,
                        float& outZ) const noexcept DXCA_RT_NONBLOCKING;
  void getQuaternion(float& outW, float& outX, float& outY,
                     float& outZ) const noexcept DXCA_RT_NONBLOCKING;

  // Deterministic unit-test helper.
  void setSyntheticQuaternionForTest(float w, float x, float y, float z) noexcept;

private:
  void publishQuaternion(float w, float x, float y, float z) noexcept;

  struct Impl;
  Impl* impl_ = nullptr;
  uint32_t mode_ = 0u;
  std::atomic<bool> active_{false};
  std::atomic<bool> ipcActive_{false};
  std::atomic<uint32_t> seq_{0u};
  std::array<std::atomic<float>, 4> quat_{};  // w, x, y, z
  mutable std::mutex writeMu_{};  // Non-RT writer serializer (SeqLock single-writer invariant)
};

}  // namespace dxca::coreaudio
