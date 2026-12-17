#!/usr/bin/env python3
"""Paired, bounded cost-guided temporal schedule search and replay for dxca."""

from __future__ import annotations

import argparse
import hashlib
import json
import random
import sys
from pathlib import Path

SCHEMA = "dxca.temporal.v1"


def canonical_digest(obj: object) -> str:
    raw = json.dumps(obj, sort_keys=True, separators=(",", ":")).encode("utf-8")
    return hashlib.sha256(raw).hexdigest()


def simulate_ring_schedule(schedule: list[str], capacity: int = 8) -> dict[str, int | bool]:
    """Compare eager per-packet doorbell wake vs batched wakeup policy."""
    # Policy A (batched/safe): wake only when ring transitions from sleeping/empty.
    # Policy B (unbatched candidate): wakes on every write burst regardless of consumer state.
    w_a = r_a = wakes_a = packets_a = 0
    sleeping_a = True
    wakes_b = packets_b = 0

    for act in schedule:
        if act == "write":
            if (w_a - r_a) < capacity:
                w_a += 1
                packets_a += 1
                packets_b += 1
                wakes_b += 1  # unbatched wakes every write
                if sleeping_a:
                    sleeping_a = False
                    wakes_a += 1
        elif act == "consume":
            if w_a > r_a:
                r_a += 1
        elif act == "sleep":
            if w_a == r_a:
                sleeping_a = True

    if r_a > w_a or (w_a - r_a) > capacity:
        return {"valid": False, "excess": 0, "wakes_batched": wakes_a, "wakes_eager": wakes_b, "packets": packets_a}
    excess = max(0, wakes_b - wakes_a)
    return {
        "valid": True,
        "excess": excess,
        "wakes_batched": wakes_a,
        "wakes_eager": wakes_b,
        "packets": packets_a,
    }


def simulate_epoch_schedule(schedule: list[str]) -> dict[str, int | bool]:
    """Compare delayed batch reclamation vs immediate waterline reclamation."""
    completed = 0
    published = 1
    in_render = False
    render_epoch = 0
    retired_epochs: list[int] = []
    peak_delayed = 0
    peak_immediate = 0
    delayed_backlog: list[int] = []

    for act in schedule:
        if act == "start_render" and not in_render:
            in_render = True
            render_epoch = max(published, completed + 1)
        elif act == "finish_render" and in_render:
            completed = render_epoch
            published = max(published, completed)
            in_render = False
            retired_epochs = [e for e in retired_epochs if e >= completed]
        elif act == "retire_slab":
            retired_epochs.append(published)
            delayed_backlog.append(published)
            published += 1
        elif act == "reclaim_tick":
            retired_epochs = [e for e in retired_epochs if e >= completed]
            if len(delayed_backlog) >= 4:
                delayed_backlog = [e for e in delayed_backlog if e >= completed]
        peak_immediate = max(peak_immediate, len(retired_epochs))
        peak_delayed = max(peak_delayed, len(delayed_backlog))

    excess = max(0, peak_delayed - peak_immediate)
    return {
        "valid": True,
        "excess": excess,
        "peak_immediate": peak_immediate,
        "peak_delayed": peak_delayed,
    }


def eval_schedule(target: str, schedule: list[str]) -> dict[str, int | bool]:
    if target == "ring-doorbell":
        return simulate_ring_schedule(schedule)
    if target == "epoch-reclaim":
        return simulate_epoch_schedule(schedule)
    raise ValueError(f"unknown target '{target}'")


def reduce_schedule(target: str, schedule: list[str], target_excess: int) -> list[str]:
    current = list(schedule)
    idx = 0
    while idx < len(current) and len(current) > 2:
        candidate = current[:idx] + current[idx + 1 :]
        res = eval_schedule(target, candidate)
        if res["valid"] and res["excess"] >= target_excess:
            current = candidate
        else:
            idx += 1
    return current


def run_search(
    target: str,
    seed: int,
    cases: int,
    profile_path: Path | None,
) -> dict:
    if cases <= 0:
        raise ValueError("cases must be > 0")
    profile_digest = ""
    patterns: list[list[str]] = []
    if profile_path is not None:
        profile_data = json.loads(profile_path.read_text(encoding="utf-8"))
        profile_digest = canonical_digest(profile_data)
        patterns = profile_data.get("patterns", {}).get(target, [])

    rng = random.Random(seed)
    alphabet = (
        ["write", "consume", "sleep"]
        if target == "ring-doorbell"
        else ["start_render", "finish_render", "retire_slab", "reclaim_tick"]
    )

    best_excess = -1
    best_schedule: list[str] = []
    best_metrics: dict[str, int | bool] = {}

    for idx in range(cases):
        if patterns and idx < len(patterns):
            sched = list(patterns[idx])
        else:
            length = rng.randint(8, 24)
            sched = [rng.choice(alphabet) for _ in range(length)]
        res = eval_schedule(target, sched)
        if not res["valid"]:
            raise RuntimeError(f"correctness violation during search case {idx}: {res}")
        if int(res["excess"]) > best_excess:
            best_excess = int(res["excess"])
            best_schedule = sched
            best_metrics = res

    reduced = reduce_schedule(target, best_schedule, best_excess) if best_excess > 0 else best_schedule
    reduced_metrics = eval_schedule(target, reduced)

    return {
        "schema": SCHEMA,
        "target": target,
        "seed": seed,
        "cases": cases,
        "profileDigest": profile_digest,
        "bestRawMetrics": best_metrics,
        "reducedSchedule": reduced,
        "reducedMetrics": reduced_metrics,
    }


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--target", choices=("ring-doorbell", "epoch-reclaim"))
    parser.add_argument("--seed", type=int, default=12345)
    parser.add_argument("--cases", type=int, default=256)
    parser.add_argument("--workload-profile", type=Path)
    parser.add_argument("--out", type=Path)
    parser.add_argument("--replay", type=Path)
    args = parser.parse_args(argv)

    if args.replay is not None:
        report = json.loads(args.replay.read_text(encoding="utf-8"))
        if report.get("schema") != SCHEMA:
            raise SystemExit(f"unexpected report schema: {report.get('schema')}")
        replayed = eval_schedule(report["target"], report["reducedSchedule"])
        if replayed != report["reducedMetrics"]:
            raise SystemExit(f"replay mismatch: {replayed} != {report['reducedMetrics']}")
        print(f"hunt_temporal replay ok: target={report['target']} excess={replayed['excess']}")
        return 0

    if not args.target:
        raise SystemExit("--target is required unless --replay is set")

    report = run_search(args.target, args.seed, args.cases, args.workload_profile)
    if args.out is not None:
        args.out.mkdir(parents=True, exist_ok=True)
        out_file = args.out / "report.json"
        out_file.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print(
        f"hunt_temporal ok: target={args.target} cases={args.cases} "
        f"reduced_len={len(report['reducedSchedule'])} excess={report['reducedMetrics']['excess']}"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
