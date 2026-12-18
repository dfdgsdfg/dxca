#!/usr/bin/env python3
"""Audit winedxca.so Mach-O install_names against allowed Wine and CoreAudio dylibs."""

from __future__ import annotations

import argparse
import re
import subprocess
import sys
from pathlib import Path

ALLOWED_PREFIXES = (
    "@rpath/",
    "@loader_path/",
    "/usr/lib/",
    "/System/Library/Frameworks/CoreAudio.framework/",
    "/System/Library/Frameworks/AudioToolbox.framework/",
    "/System/Library/Frameworks/CoreFoundation.framework/",
    "/System/Library/Frameworks/CoreMIDI.framework/",
    "/System/Library/Frameworks/AVFAudio.framework/",
    "/System/Library/Frameworks/Foundation.framework/",
    "/System/Library/Frameworks/CoreMotion.framework/",
)
OTOOL_DEP_RE = re.compile(r"^\s+(.+?)\s+\(compatibility version ")


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--target", required=True, type=Path)
    parser.add_argument("--allow-missing", action="store_true")
    args = parser.parse_args(argv)

    if not args.target.exists():
        if args.allow_missing:
            print(f"winedxca install_name audit skipped: {args.target} not built yet")
            return 0
        print(f"winedxca install_name audit: missing {args.target}", file=sys.stderr)
        return 1

    proc = subprocess.run(
        ["otool", "-L", str(args.target)],
        text=True,
        capture_output=True,
        check=False,
    )
    if proc.returncode != 0:
        print(f"otool -L failed: {proc.stderr.strip()}", file=sys.stderr)
        return 1

    errors: list[str] = []
    for line in proc.stdout.splitlines()[1:]:
        match = OTOOL_DEP_RE.match(line)
        if not match:
            continue
        dep = match.group(1)
        if not dep.startswith(ALLOWED_PREFIXES):
            errors.append(f"{args.target.name}: disallowed dylib dependency '{dep}'")

    if errors:
        for err in errors:
            print(f"winedxca install_name audit: {err}", file=sys.stderr)
        return 1

    print(f"winedxca install_name audit ok: {args.target}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
