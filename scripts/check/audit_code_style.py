#!/usr/bin/env python3
"""Audit source/header hygiene, #pragma once, formatting basics, and clean-room license policy."""

from __future__ import annotations

import re
import sys
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
SCAN_ROOTS = (REPO_ROOT / "include", REPO_ROOT / "src", REPO_ROOT / "tests")
SOURCE_SUFFIXES = {".h", ".hpp", ".c", ".cpp", ".mm"}
HEADER_SUFFIXES = {".h", ".hpp"}

RESERVED_GUARD_RE = re.compile(r"^\s*#\s*(ifndef|define)\s+_DXCA_[A-Z0-9_]*_H_?\b")
FORBIDDEN_LICENSE_RE = re.compile(
    r"(GNU Lesser General Public License|GNU General Public License|Free Software Foundation|WineHQ)",
    re.IGNORECASE,
)


def audit_file(path: Path) -> list[str]:
    errors: list[str] = []
    rel = path.relative_to(REPO_ROOT).as_posix()
    raw = path.read_bytes()
    if b"\r\n" in raw:
        errors.append(f"{rel}: contains CRLF line endings")
    text = raw.decode("utf-8", errors="replace")
    if text and not text.endswith("\n"):
        errors.append(f"{rel}: missing final newline")

    lines = text.splitlines()
    for lineno, line in enumerate(lines, 1):
        if "\t" in line:
            errors.append(f"{rel}:{lineno}: contains tab character")
        if line.endswith((" ", "\t")):
            errors.append(f"{rel}:{lineno}: trailing whitespace")
        if RESERVED_GUARD_RE.match(line):
            errors.append(f"{rel}:{lineno}: reserved _DXCA_* include guard; use #pragma once")
        if FORBIDDEN_LICENSE_RE.search(line):
            errors.append(f"{rel}:{lineno}: potential LGPL/GPL/WineHQ provenance string")

    if path.suffix in HEADER_SUFFIXES and not any(
        re.match(r"^\s*#\s*pragma\s+once\b", line) for line in lines[:20]
    ):
        errors.append(f"{rel}: header missing #pragma once")

    return errors


def main() -> int:
    errors: list[str] = []
    scanned = 0

    for root in SCAN_ROOTS:
        if not root.exists():
            continue
        for path in sorted(root.rglob("*")):
            if not path.is_file():
                continue
            if path.suffix in SOURCE_SUFFIXES or path.name == "meson.build":
                scanned += 1
                errors.extend(audit_file(path))

    root_meson = REPO_ROOT / "meson.build"
    if root_meson.is_file():
        scanned += 1
        errors.extend(audit_file(root_meson))

    if errors:
        for err in errors:
            print(f"code style audit: {err}", file=sys.stderr)
        return 1

    print(f"code style audit ok: {scanned} files checked")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
