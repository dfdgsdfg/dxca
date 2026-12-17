---
description: Rules for RT audio tracing, Chrome/Perfetto trace export, and clock correlation
paths:
  - "src/dxca/tracing/**"
  - "include/dxca/tracing.hpp"
  - "specs/tracing/**"
alwaysApply: false
---

# Audio Tracing & Perfetto Rules

- Keep `src/dxca/tracing/rt_trace_ring.cpp` strictly free of heap allocation, blocking locks, Objective-C, exceptions, and file I/O (`dxca-rt-symbols-audit` checks it).
- Never enable `-Ddxca_perfetto=true` on Windows PE cross-builds; Perfetto remains private to the Unix host provider.
- Store captured traces under ignored `traces/` or `experiments/output/`.
