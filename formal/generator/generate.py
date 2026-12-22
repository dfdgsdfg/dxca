#!/usr/bin/env python3
"""Unified formal generator facade for dxca (mirrors dxmt9 formal/generator/generate.py).

Supports:
  - `--abi`:  formal/specs/abi_constants.toml -> formal/lean/DxcaCore/Generated/AbiConstants.lean + src/dxca/generated/abi_constants_check.generated.hpp (+ Windows SDK header verification)
  - `--tla`:  formal/specs/protocol_tables.toml -> formal/tla/generated/*.tla + src/dxca/generated/*.generated.inc
  - `--lean`: formal/lean/DxcaCore -> src/dxca/generated/*.generated.hpp
  - default:  runs `--abi`, `--tla`, and `--lean`
  - `--check` (verify byte-exact sync) or `--write` (regenerate in place)
"""

from __future__ import annotations

import argparse
import subprocess
import sys
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
ABI_GEN = REPO_ROOT / "formal" / "generator" / "gen_abi_constants.py"
PROTOCOL_GEN = REPO_ROOT / "formal" / "generator" / "gen_protocol_tables.py"
LEAN_GEN = REPO_ROOT / "formal" / "generator" / "gen_lean_tables.sh"


def run_step(cmd: list[str]) -> int:
    proc = subprocess.run(cmd, cwd=REPO_ROOT, check=False)
    return proc.returncode


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true", help="Verify generated artifacts match SSOT")
    parser.add_argument("--write", action="store_true", help="Regenerate artifacts in place")
    parser.add_argument("--abi", action="store_true", help="Run ABI constants generator (AbiConstants.lean + PE static_assert header)")
    parser.add_argument("--tla", action="store_true", help="Run bidirectional protocol table generator (.tla + .generated.inc)")
    parser.add_argument("--lean", action="store_true", help="Run Lean 4 -> C++23 reflection generator (.generated.hpp)")
    parser.add_argument("--strict", action="store_true", help="Fail if Lean or Windows SDK toolchain is unavailable")
    args = parser.parse_args(argv)

    if args.check and args.write:
        print("formal/generator/generate.py: pass either --check or --write", file=sys.stderr)
        return 2
    check_mode = args.check or not args.write
    run_all = not (args.abi or args.tla or args.lean)

    if run_all or args.abi:
        cmd = [sys.executable, str(ABI_GEN), "--check" if check_mode else "--write"]
        if args.strict:
            cmd.append("--strict")
        rc = run_step(cmd)
        if rc != 0:
            return rc

    if run_all or args.tla:
        flag = "--check" if check_mode else "--write"
        rc = run_step([sys.executable, str(PROTOCOL_GEN), flag])
        if rc != 0:
            return rc

    if run_all or args.lean:
        cmd = ["bash", str(LEAN_GEN)]
        if check_mode:
            cmd.append("--check")
        if args.strict:
            cmd.append("--strict")
        rc = run_step(cmd)
        if rc != 0:
            return rc

    return 0


if __name__ == "__main__":
    raise SystemExit(main())
