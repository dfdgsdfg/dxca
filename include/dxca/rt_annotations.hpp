// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once

// Portable Clang real-time function-effect and thread-safety annotations.
// Active on Apple Clang (macOS host/unixlib) and llvm-mingw Clang (Windows PE).

#if defined(__clang__) && defined(__has_cpp_attribute)
#if __has_cpp_attribute(clang::nonblocking)
#define DXCA_RT_NONBLOCKING [[clang::nonblocking]]
#else
#define DXCA_RT_NONBLOCKING
#endif
#if __has_cpp_attribute(clang::nonallocating)
#define DXCA_RT_NONALLOCATING [[clang::nonallocating]]
#else
#define DXCA_RT_NONALLOCATING
#endif
#else
#define DXCA_RT_NONBLOCKING
#define DXCA_RT_NONALLOCATING
#endif

#if defined(__clang__) && (!defined(SWIG))
#define DXCA_TSA_ATTR(x) __attribute__((x))
#else
#define DXCA_TSA_ATTR(x)
#endif

#define DXCA_CAPABILITY(x) DXCA_TSA_ATTR(capability(x))
#define DXCA_SCOPED_CAPABILITY DXCA_TSA_ATTR(scoped_lockable)
#define DXCA_GUARDED_BY(x) DXCA_TSA_ATTR(guarded_by(x))
#define DXCA_PT_GUARDED_BY(x) DXCA_TSA_ATTR(pt_guarded_by(x))
#define DXCA_ACQUIRED_BEFORE(...) DXCA_TSA_ATTR(acquired_before(__VA_ARGS__))
#define DXCA_ACQUIRED_AFTER(...) DXCA_TSA_ATTR(acquired_after(__VA_ARGS__))
#define DXCA_REQUIRES(...) DXCA_TSA_ATTR(requires_capability(__VA_ARGS__))
#define DXCA_REQUIRES_SHARED(...) DXCA_TSA_ATTR(requires_shared_capability(__VA_ARGS__))
#define DXCA_ACQUIRE(...) DXCA_TSA_ATTR(acquire_capability(__VA_ARGS__))
#define DXCA_ACQUIRE_SHARED(...) DXCA_TSA_ATTR(acquire_shared_capability(__VA_ARGS__))
#define DXCA_RELEASE(...) DXCA_TSA_ATTR(release_capability(__VA_ARGS__))
#define DXCA_RELEASE_SHARED(...) DXCA_TSA_ATTR(release_shared_capability(__VA_ARGS__))
#define DXCA_RELEASE_GENERIC(...) DXCA_TSA_ATTR(release_generic_capability(__VA_ARGS__))
#define DXCA_TRY_ACQUIRE(...) DXCA_TSA_ATTR(try_acquire_capability(__VA_ARGS__))
#define DXCA_TRY_ACQUIRE_SHARED(...) DXCA_TSA_ATTR(try_acquire_shared_capability(__VA_ARGS__))
#define DXCA_EXCLUDES(...) DXCA_TSA_ATTR(locks_excluded(__VA_ARGS__))
#define DXCA_ASSERT_CAPABILITY(x) DXCA_TSA_ATTR(assert_capability(x))
#define DXCA_ASSERT_SHARED_CAPABILITY(x) DXCA_TSA_ATTR(assert_shared_capability(x))
#define DXCA_RETURN_CAPABILITY(x) DXCA_TSA_ATTR(lock_returned(x))
#define DXCA_NO_THREAD_SAFETY_ANALYSIS DXCA_TSA_ATTR(no_thread_safety_analysis)
