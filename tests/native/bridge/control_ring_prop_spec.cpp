#include "dxca/protocol/control_ring_state.hpp"
#include "pbt_harness.hpp"

#include <cstdio>
#include <queue>

namespace {

constexpr uint64_t kSeed = 0x4458434120261217ull;
constexpr uint32_t kCases = 2048u;
constexpr uint32_t kStepsPerCase = 40u;

}  // namespace

int main() {
  dxca::test::SplitMix64 rng(kSeed);
  dxca::test::ScenarioHits hits;
  dxca::test::TraceRecorder trace;

  for (uint32_t c = 0u; c < kCases; ++c) {
    trace.clear();

    // 1. ControlRingModel vs independent serial reference FIFO.
    dxca::protocol::ControlRingModel ring;
    ring.capacity = 4u;
    std::queue<uint32_t> refQueue;
    uint32_t nextToken = 1u;

    // 2. EpochLifetimeModel.
    dxca::protocol::EpochLifetimeModel epoch;
    epoch.maxEpoch = 16u;

    // 3. CircularCursorModel (matches AudioCircularCursor.tla small domain for wrap coverage).
    dxca::protocol::CircularCursorModel cursor;
    cursor.bufferBytes = 4u;
    cursor.leadBytes = 1u;

    for (uint32_t step = 0u; step < kStepsPerCase; ++step) {
      const uint32_t op = rng.range(0u, 11u);
      switch (op) {
        case 0u: {
          const bool ok = ring.prodWrite();
          trace.record(step, "prodWrite", ok ? 1u : 0u);
          if (ok) {
            refQueue.push(nextToken++);
          } else if (ring.prodPc == dxca::protocol::ProdPc::Ready &&
                     (ring.writePos - ring.readPos) >= ring.capacity) {
            hits.hit("ring_full");
          }
          break;
        }
        case 1u:
          if (ring.prodCheckDoorbell()) {
            trace.record(step, "prodCheckDoorbell");
          }
          break;
        case 2u: {
          const bool ok = ring.consConsume();
          trace.record(step, "consConsume", ok ? 1u : 0u);
          if (ok) {
            if (refQueue.empty()) {
              trace.dumpFailure(kSeed, c, step, "consumed from empty reference queue");
              return 1;
            }
            refQueue.pop();
          }
          break;
        }
        case 3u:
          if (ring.consTrySleep()) {
            trace.record(step, "consTrySleep");
          }
          break;
        case 4u:
          if (ring.consSetSleep()) {
            trace.record(step, "consSetSleep");
          }
          break;
        case 5u:
          if (ring.consRecheck()) {
            trace.record(step, "consRecheck",
                         ring.consPc == dxca::protocol::ConsPc::Running ? 1u : 0u);
            if (ring.consPc == dxca::protocol::ConsPc::Running) {
              hits.hit("sleep_recheck_abort");
            }
          }
          break;
        case 6u:
          if (ring.consWake()) {
            trace.record(step, "consWake");
            hits.hit("sleep_wake");
          }
          break;
        case 7u:
          if (epoch.startRender()) {
            trace.record(step, "startRender", epoch.ioEpoch);
          } else if (epoch.finishRender()) {
            trace.record(step, "finishRender", epoch.completedEpoch);
          }
          break;
        case 8u:
          if (epoch.retireSlab()) {
            trace.record(step, "retireSlab", epoch.retiredAtEpoch);
          } else if (epoch.slabState == dxca::protocol::SlabState::Retired) {
            if (epoch.reclaimSlab()) {
              trace.record(step, "reclaimSlab", epoch.completedEpoch);
              hits.hit("reclaim_completed");
            } else {
              hits.hit("reclaim_deferred");
            }
          }
          break;
        case 9u: {
          const uint32_t prevPlay = cursor.playPos;
          if (cursor.advancePlay()) {
            trace.record(step, "advancePlay", cursor.playPos);
            if (cursor.playPos < prevPlay) {
              hits.hit("cursor_wrap");
            }
          } else if (cursor.isLocked) {
            hits.hit("play_blocked_by_lock");
          }
          break;
        }
        case 10u: {
          if (!cursor.isLocked) {
            const uint32_t len = rng.range(1u, cursor.bufferBytes - cursor.leadBytes + 1u);
            if (cursor.beginLockWrite(len, true)) {
              trace.dumpFailure(kSeed, c, step, "safe mode allowed overlap lock");
              return 1;
            }
            hits.hit("lock_rejected_overlap");
            cursor.beginLockWrite(len, false);
            trace.record(step, "beginLockWrite", cursor.lockedStart, len);
          } else {
            cursor.endLockWrite();
            trace.record(step, "endLockWrite");
          }
          break;
        }
        default:
          break;
      }

      if (!ring.headTailBounded() || !ring.noLostWakeup()) {
        trace.dumpFailure(kSeed, c, step, "ControlRingModel safety invariant violated");
        return 1;
      }
      if ((ring.writePos - ring.readPos) != static_cast<uint32_t>(refQueue.size())) {
        trace.dumpFailure(kSeed, c, step, "ControlRingModel depth diverged from serial queue");
        return 1;
      }
      if (!epoch.noUseAfterFree()) {
        trace.dumpFailure(kSeed, c, step, "EpochLifetimeModel NoUseAfterFree violated");
        return 1;
      }
      if (!cursor.noReadWhileWriteOverlap()) {
        trace.dumpFailure(kSeed, c, step, "CircularCursorModel NoReadWhileWriteOverlap violated");
        return 1;
      }
    }
  }

  const bool allHit = hits.requireAll({
      "ring_full",
      "sleep_recheck_abort",
      "sleep_wake",
      "reclaim_deferred",
      "reclaim_completed",
      "cursor_wrap",
      "lock_rejected_overlap",
  });
  if (!allHit) {
    return 1;
  }

  std::printf("dxca-control-ring-prop-spec ok: %u cases x %u steps verified\n", kCases,
              kStepsPerCase);
  return 0;
}
