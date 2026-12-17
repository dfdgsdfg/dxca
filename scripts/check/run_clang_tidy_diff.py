#!/usr/bin/env python3
"""Run clang-tidy on changed or explicitly named C, C++, and Objective-C++ files."""

from __future__ import annotations

import argparse
import json
import os
import shutil
import subprocess
import sys
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
TIDY_EXTS = {".c", ".cpp", ".mm"}


def is_pe_only(rel: str) -> bool:
    prefixes = ("src/openal/", "src/dsound/", "src/wasapi/", "src/xaudio2/", "src/winedxca/pe/")
    return rel.startswith(prefixes) and Path(rel).suffix in {".c", ".cpp"}


def find_darwin_clang_tidy() -> str | None:
    env_tool = os.environ.get("DXCA_CLANG_TIDY")
    if env_tool and os.access(env_tool, os.X_OK):
        return env_tool
    for candidate in (
        "/opt/homebrew/opt/llvm/bin/clang-tidy",
        "/opt/homebrew/opt/llvm@23/bin/clang-tidy",
    ):
        if os.access(candidate, os.X_OK):
            return candidate
    return shutil.which("clang-tidy")


def find_mingw_clang_tidy() -> str | None:
    env_tool = os.environ.get("DXCA_MINGW_CLANG_TIDY")
    if env_tool and os.access(env_tool, os.X_OK):
        return env_tool
    for root in (Path.home() / "llvm-mingw", Path.home() / "opt" / "llvm-mingw", Path("/opt/llvm-mingw")):
        candidate = root / "bin" / "clang-tidy"
        if os.access(candidate, os.X_OK):
            return str(candidate)
    return None


def load_compile_db_files(build_dir: Path) -> set[Path]:
    db_path = build_dir / "compile_commands.json"
    if not db_path.is_file():
        return set()
    entries = json.loads(db_path.read_text(encoding="utf-8"))
    out: set[Path] = set()
    for entry in entries:
        raw_file = entry.get("file")
        raw_dir = entry.get("directory")
        if not raw_file:
            continue
        p = Path(raw_file)
        if not p.is_absolute() and raw_dir:
            p = Path(raw_dir) / p
        out.add(p.resolve())
    return out


def collect_changed_files(base: str) -> list[str]:
    proc = subprocess.run(
        ["git", "diff", "--name-only", "--diff-filter=ACMR", base, "--"],
        cwd=REPO_ROOT,
        text=True,
        capture_output=True,
        check=True,
    )
    files = [line.strip() for line in proc.stdout.splitlines() if line.strip()]
    if base == "HEAD":
        untracked = subprocess.run(
            ["git", "ls-files", "--others", "--exclude-standard"],
            cwd=REPO_ROOT,
            text=True,
            capture_output=True,
            check=True,
        )
        files.extend(line.strip() for line in untracked.stdout.splitlines() if line.strip())
    return sorted(set(files))


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--base", default="HEAD")
    parser.add_argument("--files", nargs="*")
    parser.add_argument("--build-dir", type=Path, default=REPO_ROOT / "build")
    parser.add_argument("--pe-build-dir", type=Path, default=REPO_ROOT / "build-win32-x64-builtin")
    args = parser.parse_args(argv)

    candidates = args.files if args.files is not None else collect_changed_files(args.base)
    targets = [f for f in candidates if Path(f).suffix in TIDY_EXTS and (REPO_ROOT / f).is_file()]
    if not targets:
        print("clang-tidy diff ok: no changed C/C++/ObjC++ files")
        return 0

    darwin_tidy = find_darwin_clang_tidy()
    mingw_tidy = find_mingw_clang_tidy()
    darwin_db = load_compile_db_files(args.build_dir)
    pe_db = load_compile_db_files(args.pe_build_dir)

    ran = 0
    for rel in targets:
        abs_path = (REPO_ROOT / rel).resolve()
        if is_pe_only(rel):
            if not mingw_tidy or abs_path not in pe_db:
                continue
            tool = mingw_tidy
            db_dir = args.pe_build_dir
        else:
            if not darwin_tidy or abs_path not in darwin_db:
                continue
            tool = darwin_tidy
            db_dir = args.build_dir

        ran += 1
        cmd = [tool, "-p", str(db_dir), "--quiet", str(abs_path)]
        proc = subprocess.run(cmd, cwd=REPO_ROOT, check=False)
        if proc.returncode != 0:
            return proc.returncode

    print(f"clang-tidy diff ok: {ran} file(s) checked")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
