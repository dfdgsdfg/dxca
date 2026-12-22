#!/usr/bin/env python3
"""Audit C, C++, and Objective-C++ files against the repository .clang-format."""

from __future__ import annotations

import argparse
import re
import shutil
import subprocess
import sys
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
BASELINE_STYLE_ROOTS = ("include", "src", "tests")
SOURCE_EXTS = {".c", ".h", ".cpp", ".hpp", ".m", ".mm"}
BATCH_SIZE = 200
DRIFT_RE = re.compile(r"^([^\s:]+):\d+:\d+: error: code should be clang-formatted", re.M)


def _is_eligible(rel: str) -> bool:
    p = Path(rel)
    if p.suffix not in SOURCE_EXTS:
        return False
    if ".generated." in p.name:
        return False
    if not rel.startswith(("include/", "src/", "tests/")):
        return False
    if "/target/" in f"/{rel}/" or "/out/" in f"/{rel}/":
        return False
    return True


def collect_all_files(repo_root: Path) -> list[str]:
    files: list[str] = []
    for root in BASELINE_STYLE_ROOTS:
        root_dir = repo_root / root
        if not root_dir.exists():
            continue
        for candidate in sorted(root_dir.rglob("*")):
            if not candidate.is_file():
                continue
            rel = candidate.relative_to(repo_root).as_posix()
            if _is_eligible(rel):
                files.append(rel)
    return files


def collect_diff_files(repo_root: Path, base: str) -> list[str]:
    candidates: set[str] = set()
    tracked = subprocess.run(
        ["git", "diff", "--name-only", "--diff-filter=ACMR", base, "--", *BASELINE_STYLE_ROOTS],
        cwd=repo_root,
        capture_output=True,
        text=True,
        check=False,
    )
    if tracked.returncode != 0:
        print(tracked.stderr, file=sys.stderr)
        raise SystemExit(tracked.returncode)
    for line in tracked.stdout.splitlines():
        rel = line.strip()
        if rel and _is_eligible(rel) and (repo_root / rel).is_file():
            candidates.add(rel)

    untracked = subprocess.run(
        ["git", "ls-files", "--others", "--exclude-standard", "--", *BASELINE_STYLE_ROOTS],
        cwd=repo_root,
        capture_output=True,
        text=True,
        check=False,
    )
    if untracked.returncode != 0:
        print(untracked.stderr, file=sys.stderr)
        raise SystemExit(untracked.returncode)
    for line in untracked.stdout.splitlines():
        rel = line.strip()
        if rel and _is_eligible(rel) and (repo_root / rel).is_file():
            candidates.add(rel)

    return sorted(candidates)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--all", action="store_true", help="Check all non-generated C/C++/ObjC++ files")
    mode.add_argument(
        "--diff",
        nargs="?",
        const="HEAD",
        metavar="BASE",
        help="Check changed/untracked files against BASE (default: HEAD)",
    )
    parser.add_argument("--clang-format", default=shutil.which("clang-format") or "clang-format")
    args = parser.parse_args()

    clang_format = shutil.which(args.clang_format) or args.clang_format
    if not clang_format or not Path(clang_format).exists():
        print(
            f"clang-format audit: clang-format binary not found: {args.clang_format}",
            file=sys.stderr,
        )
        return 1

    if args.all:
        files = collect_all_files(REPO_ROOT)
    else:
        base = args.diff if args.diff is not None else "HEAD"
        files = collect_diff_files(REPO_ROOT, base)

    if not files:
        print("clang-format audit ok: 0 files checked")
        return 0

    drifted: list[str] = []
    for i in range(0, len(files), BATCH_SIZE):
        batch = files[i : i + BATCH_SIZE]
        res = subprocess.run(
            [clang_format, "--dry-run", "--Werror", *batch],
            cwd=REPO_ROOT,
            capture_output=True,
            text=True,
            check=False,
        )
        if res.returncode != 0:
            found = sorted(set(DRIFT_RE.findall(res.stderr)))
            if found:
                drifted.extend(found)
            else:
                print(res.stderr, file=sys.stderr)
                return res.returncode

    if drifted:
        for rel in sorted(set(drifted)):
            print(f"clang-format audit: {rel}: code should be clang-formatted", file=sys.stderr)
        return 1

    print(f"clang-format audit ok: {len(files)} files checked")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
