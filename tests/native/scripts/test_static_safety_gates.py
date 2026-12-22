#!/usr/bin/env python3
"""Negative & positive compile-time verification for -Wthread-safety and [[clang::nonblocking]].

Proves that Clang Thread Safety Analysis (DXCA_GUARDED_BY / DXCA_REQUIRES /
DXCA_ACQUIRED_BEFORE) and Clang real-time function-effects (DXCA_RT_NONBLOCKING)
genuinely reject unsafe lock accesses, lock-order inversions, RT mutex locks, and
RT heap allocations under -Werror, while accepting valid usages.
"""

from __future__ import annotations

import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[3]
INC_PUBLIC = REPO_ROOT / "include"
INC_INTERNAL = REPO_ROOT / "src" / "dxca"


def compile_snippet(src: str) -> subprocess.CompletedProcess[str]:
    cxx = shutil.which("clang++") or shutil.which("c++")
    if not cxx:
        raise RuntimeError("clang++ not found on PATH")
    with tempfile.TemporaryDirectory(prefix="dxca_static_gate_") as tmp:
        cpp = Path(tmp) / "probe.cpp"
        cpp.write_text(src, encoding="utf-8")
        return subprocess.run(
            [
                cxx,
                "-std=c++23",
                "-Wall",
                "-Wextra",
                "-Werror",
                "-Wthread-safety",
                "-Wthread-safety-beta",
                "-Wfunction-effects",
                "-fno-exceptions",
                "-fno-rtti",
                f"-I{INC_PUBLIC}",
                f"-I{INC_INTERNAL}",
                "-fsyntax-only",
                str(cpp),
            ],
            text=True,
            capture_output=True,
            check=False,
        )


PREAMBLE = """
#include "dxca/rt_annotations.hpp"
#include "protocol/com_lifecycle.hpp"
#include <atomic>
#include <mutex>
"""


class TestStaticSafetyGates(unittest.TestCase):
    def test_positive_control_tsa_and_nonblocking(self) -> None:
        src = PREAMBLE + """
struct SafeBox {
  dxca::protocol::Mutex outerMu DXCA_ACQUIRED_BEFORE(innerMu);
  dxca::protocol::Mutex innerMu;
  int value DXCA_GUARDED_BY(innerMu) = 0;

  void incLocked() DXCA_REQUIRES(innerMu) { ++value; }

  void updateOrdered() {
    dxca::protocol::ScopedHierarchicalLock lkOuter(outerMu, dxca::protocol::LockLevel::Lifecycle);
    dxca::protocol::ScopedHierarchicalLock lkInner(innerMu, dxca::protocol::LockLevel::Voice);
    incLocked();
  }
};

int rtCompute(std::atomic<int>& counter) noexcept DXCA_RT_NONBLOCKING {
  return counter.fetch_add(1, std::memory_order_relaxed);
}
"""
        proc = compile_snippet(src)
        self.assertEqual(proc.returncode, 0, msg=proc.stderr)

    def test_negative_unguarded_field_read_rejected(self) -> None:
        src = PREAMBLE + """
struct BadBox {
  dxca::protocol::Mutex mu;
  int secret DXCA_GUARDED_BY(mu) = 42;
  int leak() const { return secret; }
};
"""
        proc = compile_snippet(src)
        self.assertNotEqual(proc.returncode, 0, msg="unguarded field read must fail -Wthread-safety")
        self.assertIn("requires holding mutex", proc.stderr)

    def test_negative_missing_requires_rejected(self) -> None:
        src = PREAMBLE + """
struct BadCall {
  dxca::protocol::Mutex mu;
  int v DXCA_GUARDED_BY(mu) = 0;
  void bumpLocked() DXCA_REQUIRES(mu) { ++v; }
  void badCaller() { bumpLocked(); }
};
"""
        proc = compile_snippet(src)
        self.assertNotEqual(proc.returncode, 0, msg="missing DXCA_REQUIRES lock must fail")
        self.assertIn("requires holding mutex", proc.stderr)

    def test_negative_excludes_self_deadlock_rejected(self) -> None:
        src = PREAMBLE + """
struct BadSelfDeadlock {
  dxca::protocol::Mutex mu;
  void refresh() DXCA_EXCLUDES(mu) {
    dxca::protocol::ScopedHierarchicalLock lk(mu, dxca::protocol::LockLevel::Voice);
  }
  void reenter() {
    dxca::protocol::ScopedHierarchicalLock lk(mu, dxca::protocol::LockLevel::Voice);
    refresh();
  }
};
"""
        proc = compile_snippet(src)
        self.assertNotEqual(proc.returncode, 0, msg="violated DXCA_EXCLUDES must fail")
        self.assertIn("while mutex", proc.stderr)

    def test_negative_double_lock_rejected(self) -> None:
        src = PREAMBLE + """
struct BadDoubleLock {
  dxca::protocol::Mutex mu;
  void twice() {
    dxca::protocol::ScopedHierarchicalLock lk1(mu, dxca::protocol::LockLevel::Voice);
    dxca::protocol::ScopedHierarchicalLock lk2(mu, dxca::protocol::LockLevel::Voice);
  }
};
"""
        proc = compile_snippet(src)
        self.assertNotEqual(proc.returncode, 0, msg="double locking non-recursive Mutex must fail")
        self.assertIn("already held", proc.stderr)

    def test_negative_acquired_before_inversion_rejected(self) -> None:
        src = PREAMBLE + """
struct BadLockOrder {
  dxca::protocol::Mutex outerMu DXCA_ACQUIRED_BEFORE(innerMu);
  dxca::protocol::Mutex innerMu;
  void inverted() {
    dxca::protocol::ScopedHierarchicalLock lkInner(innerMu, dxca::protocol::LockLevel::Voice);
    dxca::protocol::ScopedHierarchicalLock lkOuter(outerMu, dxca::protocol::LockLevel::Lifecycle);
  }
};
"""
        proc = compile_snippet(src)
        self.assertNotEqual(proc.returncode, 0, msg="lock-order inversion must fail -Wthread-safety-beta")
        self.assertIn("must be acquired before", proc.stderr)

    def test_negative_rt_mutex_lock_rejected(self) -> None:
        src = PREAMBLE + """
void badRtLock(std::mutex& m) noexcept DXCA_RT_NONBLOCKING {
  m.lock();
  m.unlock();
}
"""
        proc = compile_snippet(src)
        self.assertNotEqual(proc.returncode, 0, msg="mutex lock in DXCA_RT_NONBLOCKING must fail")
        self.assertIn("nonblocking", proc.stderr)

    def test_negative_rt_heap_alloc_rejected(self) -> None:
        src = PREAMBLE + """
int* badRtAlloc() noexcept DXCA_RT_NONBLOCKING {
  return new int(7);
}
"""
        proc = compile_snippet(src)
        self.assertNotEqual(proc.returncode, 0, msg="operator new in DXCA_RT_NONBLOCKING must fail")
        self.assertIn("nonblocking", proc.stderr)


if __name__ == "__main__":
    unittest.main()
