#!/usr/bin/env python3
"""Verify scripts/run_suites/hunt_temporal.py search and deterministic replay."""

from __future__ import annotations

import pathlib
import subprocess
import sys
import tempfile

REPO_ROOT = pathlib.Path(__file__).resolve().parents[3]
HUNT_SCRIPT = REPO_ROOT / "scripts" / "run_suites" / "hunt_temporal.py"
COP_PROFILE = REPO_ROOT / "agents" / "skills" / "workload-hunt" / "assets" / "cop-openal.json"


def main() -> int:
    with tempfile.TemporaryDirectory(prefix="dxca-hunt-test-") as tmp:
        tmp_dir = pathlib.Path(tmp)
        for target in ("ring-doorbell", "epoch-reclaim"):
            out_dir = tmp_dir / target
            subprocess.run(
                [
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
                ],
                check=True,
            )
            subprocess.run(
                [
                    sys.executable,
                    str(HUNT_SCRIPT),
                    "--replay",
                    str(out_dir / "report.json"),
                ],
                check=True,
            )
    print("hunt_temporal script test ok")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
