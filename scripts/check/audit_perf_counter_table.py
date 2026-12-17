#!/usr/bin/env python3
"""Verify every DxcaMetricsCounters field is registered in kDxcaCounterTable."""

from __future__ import annotations

import re
import sys
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
HEADER_PATH = REPO_ROOT / "include" / "dxca" / "metrics.h"
TABLE_PATH = REPO_ROOT / "src" / "dxca" / "perf" / "metrics_table.cpp"

STRUCT_RE = re.compile(r"typedef\s+struct\s+DxcaMetricsCounters\s*\{(.*?)\}\s*DxcaMetricsCounters\s*;", re.S)
FIELD_RE = re.compile(r"^\s*uint64_t\s+([a-z0-9_]+)\s*;\s*$")
ENTRY_RE = re.compile(r"DXCA_COUNTER_ENTRY\(\s*([a-z0-9_]+)\s*\)")


def main() -> int:
    header_text = HEADER_PATH.read_text(encoding="utf-8")
    table_text = TABLE_PATH.read_text(encoding="utf-8")

    match = STRUCT_RE.search(header_text)
    if not match:
        print(f"perf counter audit: DxcaMetricsCounters not found in {HEADER_PATH}", file=sys.stderr)
        return 1

    struct_fields: list[str] = []
    for raw_line in match.group(1).splitlines():
        fmatch = FIELD_RE.match(raw_line)
        if fmatch:
            struct_fields.append(fmatch.group(1))

    table_fields = ENTRY_RE.findall(table_text)
    if not struct_fields:
        print("perf counter audit: no uint64_t fields found in DxcaMetricsCounters", file=sys.stderr)
        return 1

    missing = sorted(set(struct_fields) - set(table_fields))
    extra = sorted(set(table_fields) - set(struct_fields))
    dups = sorted({name for name in table_fields if table_fields.count(name) > 1})

    errors: list[str] = []
    if missing:
        errors.append(f"unregistered counter fields: {missing}")
    if extra:
        errors.append(f"unknown counter table entries: {extra}")
    if dups:
        errors.append(f"duplicate counter table entries: {dups}")

    if errors:
        for err in errors:
            print(f"perf counter audit: {err}", file=sys.stderr)
        return 1

    print(f"perf counter audit ok: {len(struct_fields)} fields matched in kDxcaCounterTable")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
