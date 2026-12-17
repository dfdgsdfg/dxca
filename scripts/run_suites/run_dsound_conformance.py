#!/usr/bin/env python3
"""Validate tests/conformance/dsound/MANIFEST.toml and run PE conformance suites."""

from __future__ import annotations

import argparse
import json
import os
import re
import subprocess
import sys
import tempfile
import tomllib
from pathlib import Path
from typing import Any

REPO_ROOT = Path(__file__).resolve().parents[2]
MANIFEST_PATH = REPO_ROOT / "tests" / "conformance" / "dsound" / "MANIFEST.toml"
CONF_CPP_PATH = REPO_ROOT / "tests" / "conformance" / "dsound" / "dsound_conformance_x86.cpp"
STAGE_SCRIPT = REPO_ROOT / "scripts" / "wine" / "stage_dxca.py"

SUITE_LINE_RE = re.compile(r"^\[dsound-conf\]\s+([A-Za-z0-9_]+):\s+(PASS|FAIL)\s+\((\d+)\s+checks\)")
SUMMARY_RE = re.compile(r"^\[dsound-conf\]\s+SUMMARY\s+passed=(\d+)/(\d+)")


def validate_manifest() -> tuple[list[str], list[dict[str, Any]]]:
    errors: list[str] = []
    if not MANIFEST_PATH.is_file():
        return [f"missing manifest {MANIFEST_PATH}"], []
    if not CONF_CPP_PATH.is_file():
        return [f"missing conformance source {CONF_CPP_PATH}"], []

    data = tomllib.loads(MANIFEST_PATH.read_text(encoding="utf-8"))
    if data.get("schema") != 1:
        errors.append(f"schema must be 1, got {data.get('schema')!r}")
    oracle = data.get("oracle", {})
    if oracle.get("role") != "behavioral-oracle-only" or oracle.get("license_scope") != "external-not-vendored":
        errors.append("[oracle] must declare role='behavioral-oracle-only' and license_scope='external-not-vendored'")

    suites = data.get("suite", [])
    if not isinstance(suites, list) or not suites:
        errors.append("no [[suite]] entries declared")
        return errors, []

    cpp_text = CONF_CPP_PATH.read_text(encoding="utf-8")
    seen: set[str] = set()
    for s in suites:
        sid = s.get("id", "<unnamed>")
        if sid in seen:
            errors.append(f"duplicate suite id '{sid}'")
        seen.add(sid)
        for req_key in ("oracle_file", "requirements", "status", "summary"):
            if not s.get(req_key):
                errors.append(f"{sid}: missing '{req_key}'")
        if f'"{sid}"' not in cpp_text:
            errors.append(f"{sid}: suite id not registered in {CONF_CPP_PATH.name}")

    return errors, suites


def resolve_default_wine_root() -> Path:
    env_root = os.environ.get("DXCA_WINE_ROOT")
    if env_root:
        return Path(env_root).resolve()
    return (REPO_ROOT.parent.parent / "dxmt9" / "experiments" / "wine" / "hadron-0.4.1" / "dist").resolve()


def run_conformance(args: argparse.Namespace, suites: list[dict[str, Any]]) -> int:
    wine_root = (args.wine_root or resolve_default_wine_root()).resolve()
    wine_bin = wine_root / "bin" / "wine"
    exe_path = (args.wine_test_exe or (REPO_ROOT / "build-win32-x86-builtin" / "tests" / "conformance" / "dsound" / "dsound_conformance_x86.exe")).resolve()
    if not wine_bin.is_file():
        print(f"run_dsound_conformance: missing wine binary {wine_bin}", file=sys.stderr)
        return 2
    if not exe_path.is_file():
        print(f"run_dsound_conformance: missing PE executable {exe_path}", file=sys.stderr)
        return 2

    unix_dir = (REPO_ROOT / "build-arm64-builtin").resolve()
    pe_dir = (REPO_ROOT / "build-win32-x86-builtin").resolve()

    def stage_cmd(unstage: bool) -> list[str]:
        cmd = [
            str(REPO_ROOT / "scripts" / "run_python.sh"),
            str(STAGE_SCRIPT),
            "--wine-root",
            str(wine_root),
            "--unix-arch",
            "aarch64",
        ]
        if unstage:
            cmd.append("--unstage")
        else:
            cmd.extend(["--unix-build-dir", str(unix_dir), "--wow64-pe-build-dir", str(pe_dir)])
        return cmd

    cmd = [str(wine_bin), str(exe_path)]
    if args.suite and not args.wine_test_exe:
        cmd.extend(["--suite", args.suite])

    with tempfile.TemporaryDirectory(prefix="dxca-dsound-conf-") as tmp_pfx:
        env = os.environ.copy()
        env.setdefault("WINEDEBUG", "-all")
        env["WINEPREFIX"] = tmp_pfx
        env["WINEDLLOVERRIDES"] = "openal32,dsound,winedxca=b"
        env["DXCA_METRICS"] = "1"

        subprocess.run(stage_cmd(False), check=True, capture_output=True, text=True)
        try:
            proc = subprocess.run(cmd, env=env, text=True, capture_output=True, timeout=90, check=False)
        finally:
            subprocess.run(stage_cmd(True), check=False, capture_output=True, text=True)

    print(proc.stdout, end="")
    if proc.stderr.strip():
        print(proc.stderr, file=sys.stderr, end="")

    results: dict[str, dict[str, Any]] = {}
    summary: dict[str, int] | None = None
    for line in proc.stdout.splitlines():
        m = SUITE_LINE_RE.match(line.strip())
        if m:
            results[m.group(1)] = {"status": m.group(2), "checks": int(m.group(3))}
        sm = SUMMARY_RE.match(line.strip())
        if sm:
            summary = {"passed": int(sm.group(1)), "total": int(sm.group(2))}

    if args.out:
        args.out.parent.mkdir(parents=True, exist_ok=True)
        args.out.write_text(
            json.dumps({"exit_code": proc.returncode, "suites": results, "summary": summary}, indent=2) + "\n",
            encoding="utf-8",
        )

    if args.wine_test_exe:
        return proc.returncode

    expected_ids = [args.suite] if args.suite else [s["id"] for s in suites]
    missing_or_fail = [
        sid for sid in expected_ids if results.get(sid, {}).get("status") != "PASS"
    ]
    if proc.returncode != 0 or missing_or_fail:
        print(f"run_dsound_conformance FAIL: rc={proc.returncode} bad_suites={missing_or_fail}", file=sys.stderr)
        return 1
    return 0


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check-manifest", action="store_true")
    parser.add_argument("--run", action="store_true")
    parser.add_argument("--suite", help="Run a single suite id")
    parser.add_argument("--wine-root", type=Path)
    parser.add_argument("--wine-test-exe", type=Path, help="Optional external Wine dsound_test.exe oracle")
    parser.add_argument("--out", type=Path)
    args = parser.parse_args(argv)

    errors, suites = validate_manifest()
    if errors:
        for err in errors:
            print(f"dsound conformance manifest error: {err}", file=sys.stderr)
        return 1
    if args.check_manifest and not args.run:
        print(f"dsound conformance manifest ok: {len(suites)} suite(s) verified")
        return 0
    if args.run:
        return run_conformance(args, suites)

    parser.error("specify --check-manifest or --run")
    return 2


if __name__ == "__main__":
    raise SystemExit(main())
