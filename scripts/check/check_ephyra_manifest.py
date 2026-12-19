#!/usr/bin/env python3
"""Audit tests/verification/fuzz/MANIFEST.toml provenance, TLA bindings, and file hygiene."""

from __future__ import annotations

import subprocess
import sys
import tomllib
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
MANIFEST_PATH = REPO_ROOT / "tests" / "verification" / "fuzz" / "MANIFEST.toml"
TLA_DIR = REPO_ROOT / "formal" / "tla"


def main() -> int:
    if not MANIFEST_PATH.is_file():
        print(f"ephyra manifest audit: missing {MANIFEST_PATH}", file=sys.stderr)
        return 1

    data = tomllib.loads(MANIFEST_PATH.read_text(encoding="utf-8"))
    errors: list[str] = []

    upstream = data.get("upstream", {})
    for key in ("name", "upstream_url", "upstream_commit", "license", "license_scope"):
        if not upstream.get(key):
            errors.append(f"upstream.{key} missing or empty")

    targets = data.get("target", [])
    if not targets:
        errors.append("no [[target]] entries declared")

    seen_ids: set[str] = set()
    for target in targets:
        tid = target.get("id", "<unnamed>")
        if tid in seen_ids:
            errors.append(f"duplicate target id '{tid}'")
        seen_ids.add(tid)

        for path_key in ("abi_header", "abi_source", "rust_bin"):
            rel = target.get(path_key, "")
            if not rel or not (REPO_ROOT / rel).is_file():
                errors.append(f"{tid}: missing {path_key} '{rel}'")

        for model in target.get("tla_models", []):
            if not (TLA_DIR / f"{model}.tla").is_file() or not (TLA_DIR / f"{model}.cfg").is_file():
                errors.append(f"{tid}: missing TLA model/cfg pair '{model}'")

        if not target.get("exclusions"):
            errors.append(f"{tid}: missing exclusions list")

    if (REPO_ROOT / ".git").exists():
        tracked = subprocess.run(
            ["git", "ls-files", "tests/verification/fuzz/out", "tests/verification/fuzz/target"],
            cwd=REPO_ROOT,
            text=True,
            capture_output=True,
            check=False,
        )
        for line in tracked.stdout.splitlines():
            if line.strip():
                errors.append(f"ephyra build/campaign artifact must not be tracked: {line.strip()}")

    if errors:
        for err in errors:
            print(f"ephyra manifest audit: {err}", file=sys.stderr)
        return 1

    print(f"ephyra manifest audit ok: {len(targets)} target(s) verified")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
