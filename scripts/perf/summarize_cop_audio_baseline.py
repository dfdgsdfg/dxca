#!/usr/bin/env python3
"""Summarize CoP benchmark .result frame-time tails for audio baseline comparison."""

from __future__ import annotations

import argparse
import configparser
import json
import math
from pathlib import Path
from typing import Any


def _percentile_ms(sorted_ms: list[float], fraction: float) -> float:
    index = min(len(sorted_ms) - 1, max(0, math.ceil(len(sorted_ms) * fraction) - 1))
    return sorted_ms[index]


def _tail_low_fps(sorted_ms: list[float], tail_fraction: float) -> float:
    tail_count = min(len(sorted_ms), max(1, math.ceil(len(sorted_ms) * tail_fraction)))
    mean_ms = math.fsum(sorted_ms[-tail_count:]) / tail_count
    return 1000.0 / mean_ms


def summarize_result(path: Path, window_seconds: float = 10.0) -> dict[str, Any]:
    """Parse one CoP .result INI file and compute FPS, tail latencies, and windows."""
    if not math.isfinite(window_seconds) or window_seconds <= 0.0:
        raise ValueError("window_seconds must be finite and positive")

    config = configparser.ConfigParser()
    config.read_string(path.read_text(encoding="utf-8-sig"))
    rows = sorted(
        (int(key), float(value))
        for key, value in config["per_frame_stats"].items()
    )
    if not rows or [key for key, _ in rows] != list(range(len(rows))):
        raise ValueError(f"{path}: frame IDs must be nonempty, unique, and contiguous from 0")
    if any(not math.isfinite(fps) or fps <= 0.0 for _, fps in rows):
        raise ValueError(f"{path}: per-frame FPS values must be finite and positive")

    durations_s = [1.0 / fps for _, fps in rows]
    durations_ms = [dur * 1000.0 for dur in durations_s]
    total_s = math.fsum(durations_s)
    reported_avg = float(config["general"]["average"])
    derived_avg = len(rows) / total_s
    if not math.isfinite(reported_avg) or not math.isclose(reported_avg, derived_avg, rel_tol=1e-4):
        raise ValueError(f"{path}: general.average ({reported_avg}) disagrees with derived ({derived_avg})")

    window_count = math.ceil(total_s / window_seconds)
    if window_count > 10000:
        raise ValueError(f"{path}: too many windows ({window_count} > 10000)")

    buckets: list[list[float]] = [[] for _ in range(window_count)]
    elapsed_s = 0.0
    for dur_s, dur_ms in zip(durations_s, durations_ms):
        elapsed_s += dur_s
        idx = min(window_count - 1, max(0, math.ceil(elapsed_s / window_seconds) - 1))
        buckets[idx].append(dur_ms)

    windows: list[dict[str, Any]] = []
    for idx, values in enumerate(buckets):
        start_s = idx * window_seconds
        end_s = min(total_s, start_s + window_seconds)
        ordered = sorted(values)
        windows.append(
            {
                "start_s": start_s,
                "end_s": end_s,
                "frames": len(values),
                "fps": len(values) / (end_s - start_s),
                "p95_ms": _percentile_ms(ordered, 0.95) if ordered else None,
                "max_ms": ordered[-1] if ordered else None,
                "frames_over_50ms": sum(ms > 50.0 for ms in values),
                "frames_over_100ms": sum(ms > 100.0 for ms in values),
                "frames_over_250ms": sum(ms > 250.0 for ms in values),
            }
        )

    sorted_ms = sorted(durations_ms)
    return {
        "source": str(path),
        "frames": len(rows),
        "duration_s": total_s,
        "reported_avg_fps": reported_avg,
        "avg_fps": derived_avg,
        "low_1pct_fps": _tail_low_fps(sorted_ms, 0.01),
        "low_01pct_fps": _tail_low_fps(sorted_ms, 0.001),
        "p50_ms": _percentile_ms(sorted_ms, 0.50),
        "p95_ms": _percentile_ms(sorted_ms, 0.95),
        "p99_ms": _percentile_ms(sorted_ms, 0.99),
        "p999_ms": _percentile_ms(sorted_ms, 0.999),
        "max_ms": sorted_ms[-1],
        "frames_over_33ms": sum(ms > 33.333 for ms in durations_ms),
        "frames_over_50ms": sum(ms > 50.0 for ms in durations_ms),
        "frames_over_100ms": sum(ms > 100.0 for ms in durations_ms),
        "frames_over_250ms": sum(ms > 250.0 for ms in durations_ms),
        "windows": windows,
    }


def _print_human(reports: list[dict[str, Any]]) -> None:
    print(
        "label | frames | dur_s | avg_fps | 1%_low | 0.1%_low | "
        "p50_ms | p95_ms | p99_ms | p99.9_ms | max_ms | >33ms | >50ms | >100ms | >250ms"
    )
    for report in reports:
        label = Path(report["source"]).parent.name or report["source"]
        print(
            f"{label} | {report['frames']} | {report['duration_s']:.2f} | "
            f"{report['avg_fps']:.2f} | {report['low_1pct_fps']:.2f} | {report['low_01pct_fps']:.2f} | "
            f"{report['p50_ms']:.2f} | {report['p95_ms']:.2f} | {report['p99_ms']:.2f} | "
            f"{report['p999_ms']:.2f} | {report['max_ms']:.2f} | "
            f"{report['frames_over_33ms']} | {report['frames_over_50ms']} | "
            f"{report['frames_over_100ms']} | {report['frames_over_250ms']}"
        )

    for report in reports:
        print(f"\n[{report['source']}]")
        print("window_s      fps    p95_ms   max_ms  >50ms >100ms >250ms")
        for row in report["windows"]:
            p95 = f"{row['p95_ms']:.1f}" if row["p95_ms"] is not None else "n/a"
            max_ms = f"{row['max_ms']:.1f}" if row["max_ms"] is not None else "n/a"
            print(
                f"{row['start_s']:5.0f}-{row['end_s']:5.1f}  {row['fps']:6.2f}  "
                f"{p95:>7}  {max_ms:>7}  {row['frames_over_50ms']:5}  "
                f"{row['frames_over_100ms']:6}  {row['frames_over_250ms']:6}"
            )


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("results", type=Path, nargs="+")
    parser.add_argument("--window-seconds", type=float, default=10.0)
    parser.add_argument("--json", action="store_true")
    args = parser.parse_args()
    try:
        reports = [summarize_result(path, args.window_seconds) for path in args.results]
    except (OSError, ValueError, KeyError, configparser.Error) as err:
        parser.error(str(err))
        return 2

    if args.json:
        print(json.dumps(reports, indent=2, allow_nan=False))
    else:
        _print_human(reports)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
