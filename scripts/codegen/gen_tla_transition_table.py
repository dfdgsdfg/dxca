#!/usr/bin/env python3
"""Compatibility wrapper delegating to formal/generator/gen_control_ring_table.py."""

from __future__ import annotations

import subprocess
import sys
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
CANONICAL = REPO_ROOT / "formal" / "generator" / "gen_control_ring_table.py"


def main(argv: list[str] | None = None) -> int:
    args = list(sys.argv[1:] if argv is None else argv)
    return subprocess.run([sys.executable, str(CANONICAL), *args], cwd=REPO_ROOT, check=False).returncode


if __name__ == "__main__":
    raise SystemExit(main())
