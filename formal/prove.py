#!/usr/bin/env python3
"""Unified formal proof runner for dxca (reads formal/MANIFEST.toml)."""

from __future__ import annotations

import argparse
import subprocess
import sys
import tomllib
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[1]
MANIFEST_PATH = REPO_ROOT / "formal" / "MANIFEST.toml"


def load_manifest() -> dict:
    return tomllib.loads(MANIFEST_PATH.read_text(encoding="utf-8"))


def run_step(label: str, cmd: list[str], allow_skip: bool) -> int:
    print(f"[formal/prove] {label}: {' '.join(cmd)}", flush=True)
    proc = subprocess.run(cmd, cwd=REPO_ROOT, check=False)
    if proc.returncode == 77 and allow_skip:
        print(f"[formal/prove] {label}: SKIP (exit 77)", flush=True)
        return 0
    return proc.returncode


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--lean", action="store_true", help="Run Lean 4 DxcaCore build, axiom audit, and reflection check")
    parser.add_argument("--tla", action="store_true", help="Run TLA+ transition table check and TLC verification")
    parser.add_argument("--tla-inventory", action="store_true", help="Run TLA+ transition table + inventory audit only")
    parser.add_argument("--codegen-check", action="store_true", help="Run Lean->C++23 reflection byte-exact drift check")
    parser.add_argument("--strict", action="store_true", help="Fail instead of skipping when optional toolchains are absent")
    args = parser.parse_args(argv)

    manifest = load_manifest()
    if manifest.get("meta", {}).get("schema") != "dxca.formal-manifest.v1":
        print("formal/prove.py: unexpected formal/MANIFEST.toml schema", file=sys.stderr)
        return 1

    run_all = not (args.lean or args.tla or args.tla_inventory or args.codegen_check)
    allow_skip = not args.strict

    if run_all or args.lean:
        cmd = ["bash", "scripts/check/verify_lean_core.sh"]
        if args.strict:
            cmd.append("--strict")
        rc = run_step("lean", cmd, allow_skip=allow_skip)
        if rc != 0:
            return rc

    if args.codegen_check and not (run_all or args.lean):
        cmd = ["bash", manifest["meta"]["generator_script"], "--check"]
        if args.strict:
            cmd.append("--strict")
        rc = run_step("codegen-check", cmd, allow_skip=allow_skip)
        if rc != 0:
            return rc

    if run_all or args.tla or args.tla_inventory:
        cmd = ["bash", "scripts/check/verify_tla.sh"]
        if args.tla_inventory and not args.strict:
            cmd.append("--inventory-only")
        elif args.strict:
            cmd.append("--strict")
        else:
            cmd.append("--skip-if-missing")
        rc = run_step("tla", cmd, allow_skip=allow_skip)
        if rc != 0:
            return rc

    print("[formal/prove] PASS")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
