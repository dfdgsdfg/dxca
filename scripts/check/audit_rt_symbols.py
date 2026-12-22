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
    "_posix_memalign",
    "_aligned_alloc",
    "__Znwm",
    "__Znam",
    "__ZdlPv",
    "__ZdaPv",
    "__ZdlPvm",
    "__ZdaPvm",
    "_pthread_mutex_lock",
    "_pthread_mutex_unlock",
    "_pthread_cond_wait",
    "_pthread_cond_timedwait",
    "_pthread_rwlock_rdlock",
    "_pthread_rwlock_wrlock",
    "_pthread_rwlock_unlock",
    "_pthread_join",
    "_os_unfair_lock_lock",
    "_dispatch_semaphore_wait",
    "_dispatch_sync",
    "_dispatch_sync_f",
    "_semaphore_wait",
    "_mach_msg",
    "_mach_msg_trap",
    "_mmap",
    "_sched_yield",
    "___cxa_guard_acquire",
    "___cxa_guard_release",
    "___cxa_throw",
    "___cxa_allocate_exception",
    "__cxa_guard_acquire",
    "__cxa_guard_release",
    "__cxa_throw",
    "__cxa_allocate_exception",
    "_AudioUnitGetProperty",
    "_AudioUnitSetProperty",
    "_AudioObjectGetPropertyData",
    "_AudioObjectSetPropertyData",
    "_usleep",
    "_nanosleep",
    "_objc_msgSend",
    "_objc_alloc",
    "_objc_alloc_init",
    "_objc_autoreleasePoolPush",
    "_objc_autoreleasePoolPop",
    "_printf",
    "_fprintf",
    "_snprintf",
    "_puts",
    "_strdup",
    "_syslog",
    "_fwrite",
    "_open",
    "_read",
    "_write",
}

FORBIDDEN_PREFIXES = (
    "_objc_msgSend$",
    "_os_log",
    "__os_log",
    "_syslog",
    "__Znw",
    "__Zna",
    "__Zdl",
    "__Zda",
    "__ZNSt3__15mutex",
    "__ZNSt3__111__call_once",
    "__ZNSt3__115recursive_mutex",
    "__ZNSt3__112shared_mutex",
    "__ZNSt3__119__shared_mutex_base",
    "__ZNSt3__118condition_variable",
)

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
        if sym in FORBIDDEN_SYMBOLS or sym.startswith(FORBIDDEN_PREFIXES):
            violations.append(f"{path.name}: forbidden RT symbol reference '{sym}'")
    return violations


def collect_defined_symbols(path: Path) -> tuple[set[str], str | None]:
    if not path.exists():
        return set(), f"{path}: target does not exist"
    proc = subprocess.run(
        ["nm", "-g", "-U", str(path)],
        text=True,
        capture_output=True,
        check=False,
    )
    if proc.returncode != 0:
        return set(), f"{path}: nm -g -U failed ({proc.stderr.strip()})"

    syms: set[str] = set()
    for line in proc.stdout.splitlines():
        stripped = line.strip()
        if not stripped or stripped.endswith(":"):
            continue
        match = SYMBOL_TOKEN_RE.search(stripped)
        if match:
            syms.add(match.group(1))
    return syms, None


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--target",
        action="append",
        required=True,
        type=Path,
        help="Path to compiled RT static archive, object, or Mach-O binary.",
    )
    parser.add_argument(
        "--require-symbol",
        action="append",
        default=[],
        help="Defined global symbol that must appear in at least one audited target.",
    )
    args = parser.parse_args(argv)

    errors: list[str] = []
    defined_symbols: set[str] = set()
    for target in args.target:
        errors.extend(inspect_target(target))
        if args.require_symbol:
            syms, err = collect_defined_symbols(target)
            if err:
                errors.append(err)
            else:
                defined_symbols.update(syms)

    for required in args.require_symbol:
        if required not in defined_symbols:
            errors.append(f"required RT entry symbol '{required}' missing from audited targets")

    if errors:
        for err in errors:
            print(f"RT symbol audit: {err}", file=sys.stderr)
        return 1

    print(
        f"RT symbol audit ok: {len(args.target)} target(s) clean"
        + (f", {len(args.require_symbol)} required symbol(s) verified" if args.require_symbol else "")
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
