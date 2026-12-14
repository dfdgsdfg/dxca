#!/usr/bin/env python3
"""Audit compiled RT audio objects/archives for forbidden allocation, lock, ObjC, or I/O symbols."""

from __future__ import annotations

import argparse
import re
import subprocess
import sys
from pathlib import Path

FORBIDDEN_SYMBOLS = {
    "_malloc",
    "_calloc",
    "_realloc",
    "_free",
    "__Znwm",
    "__Znam",
    "__ZdlPv",
    "__ZdaPv",
    "__ZdlPvm",
    "__ZdaPvm",
    "_pthread_mutex_lock",
    "_pthread_mutex_unlock",
    "_os_unfair_lock_lock",
    "_objc_msgSend",
    "_printf",
    "_fprintf",
    "_fwrite",
    "_open",
    "_read",
    "_write",
}

SYMBOL_TOKEN_RE = re.compile(r"([_A-Za-z0-9.$]+)\s*$")


def inspect_target(path: Path) -> list[str]:
    if not path.exists():
        return [f"{path}: target does not exist"]
    proc = subprocess.run(
        ["nm", "-u", str(path)],
        text=True,
        capture_output=True,
        check=False,
    )
    if proc.returncode != 0:
        return [f"{path}: nm -u failed ({proc.stderr.strip()})"]

    violations: list[str] = []
    for line in proc.stdout.splitlines():
        stripped = line.strip()
        if not stripped or stripped.endswith(":"):
            continue
        match = SYMBOL_TOKEN_RE.search(stripped)
        if not match:
            continue
        sym = match.group(1)
        if sym in FORBIDDEN_SYMBOLS or sym.startswith("_objc_msgSend$"):
            violations.append(f"{path.name}: forbidden RT symbol reference '{sym}'")
    return violations


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--target",
        action="append",
        required=True,
        type=Path,
        help="Path to compiled RT static archive, object, or Mach-O binary.",
    )
    args = parser.parse_args(argv)

    errors: list[str] = []
    for target in args.target:
        errors.extend(inspect_target(target))

    if errors:
        for err in errors:
            print(f"RT symbol audit: {err}", file=sys.stderr)
        return 1

    print(f"RT symbol audit ok: {len(args.target)} target(s) clean")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
