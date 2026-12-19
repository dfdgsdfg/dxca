#!/usr/bin/env python3
"""Verify scripts/run_suites/hunt_temporal.py search and deterministic replay."""

from __future__ import annotations

import json
import pathlib
import subprocess
import sys
import tempfile

REPO_ROOT = pathlib.Path(__file__).resolve().parents[3]
HUNT_SCRIPT = REPO_ROOT / "scripts" / "run_suites" / "hunt_temporal.py"
COP_PROFILE = REPO_ROOT / "agents" / "skills" / "workload-hunt" / "assets" / "cop-openal.json"
DEFAULT_LEAN_ORACLE = (
    REPO_ROOT / "specs" / "verification" / "lean" / ".lake" / "build" / "bin" / "dxca-core-lean-oracle"
)


def main() -> int:
    runtime_bin = sys.argv[1] if len(sys.argv) > 1 else None
    targets = ["ring-doorbell", "epoch-reclaim"]
    if runtime_bin:
        targets.extend(["runtime-ring-wrap", "runtime-epoch-efx", "runtime-asio-pump", "runtime-wasapi-xaudio2"])

    expect_lean = DEFAULT_LEAN_ORACLE.is_file()
    with tempfile.TemporaryDirectory(prefix="dxca-hunt-test-") as tmp:
        tmp_dir = pathlib.Path(tmp)
        for target in targets:
            out_dir = tmp_dir / target
            cmd = [
                sys.executable,
                str(HUNT_SCRIPT),
                "--target",
                target,
                "--seed",
                "12345",
                "--cases",
                "128",
                "--workload-profile",
                str(COP_PROFILE),
                "--out",
                str(out_dir),
            ]
            replay_cmd = [
                sys.executable,
                str(HUNT_SCRIPT),
                "--replay",
                str(out_dir / "report.json"),
            ]
            if runtime_bin and target.startswith("runtime-"):
                cmd.extend(["--runtime-bin", runtime_bin])
                replay_cmd.extend(["--runtime-bin", runtime_bin])
            subprocess.run(cmd, check=True)
            subprocess.run(replay_cmd, check=True)
            if expect_lean and target in ("ring-doorbell", "epoch-reclaim"):
                rep = json.loads((out_dir / "report.json").read_text(encoding="utf-8"))
                if not rep.get("reducedMetrics", {}).get("leanVerified", False):
                    raise SystemExit(f"expected leanVerified=True for {target}, got {rep}")
    print("hunt_temporal script test ok")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
