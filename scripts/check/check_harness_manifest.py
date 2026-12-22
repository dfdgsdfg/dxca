#!/usr/bin/env python3
"""Audit tests/HARNESS_MANIFEST.toml schema, paths, Meson target sync, and tests/native drift."""

from __future__ import annotations

import re
import sys
import tomllib
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
MANIFEST_PATH = REPO_ROOT / "tests" / "HARNESS_MANIFEST.toml"
MESON_FILES = (
    REPO_ROOT / "meson.build",
    REPO_ROOT / "tests" / "meson.build",
    REPO_ROOT / "tests" / "native" / "meson.build",
    REPO_ROOT / "tests" / "native" / "scripts" / "meson.build",
    REPO_ROOT / "tests" / "verification" / "meson.build",
    REPO_ROOT / "tests" / "verification" / "fuzz" / "meson.build",
    REPO_ROOT / "tests" / "integration" / "meson.build",
    REPO_ROOT / "tests" / "conformance" / "dsound" / "meson.build",
)

VALID_KINDS = {
    "native-unit",
    "benchmark",
    "script-audit",
    "ephyra-pbt",
    "wine-pe-integration",
    "wine-pe-conformance",
    "experiment",
    "formal-verification",
}
VALID_STATUSES = {"implemented", "partial", "planned"}
VALID_COST_CLASSES = {
    "compile-time-test-only",
    "opt-in-offline-build",
    "opt-in-wine-build",
    "opt-in-wild-run",
}
VALID_RELEASE_DEFAULTS = {"not-linked", "disabled"}
REQUIRED_KEYS = {
    "id",
    "name",
    "path",
    "kind",
    "status",
    "cost_class",
    "release_default",
    "requirements",
    "meson_targets",
    "evidence",
    "next",
}
MESON_SYMBOL_RE = re.compile(r"\b(?:test|executable|benchmark)\(\s*'([^']+)'", re.MULTILINE)


def collect_meson_targets() -> set[str]:
    targets: set[str] = set()
    for path in MESON_FILES:
        if not path.is_file():
            continue
        text = path.read_text(encoding="utf-8")
        targets.update(MESON_SYMBOL_RE.findall(text))
    return targets


def main() -> int:
    if not MANIFEST_PATH.is_file():
        print(f"harness manifest check: missing {MANIFEST_PATH}", file=sys.stderr)
        return 1

    data = tomllib.loads(MANIFEST_PATH.read_text(encoding="utf-8"))
    errors: list[str] = []
    if data.get("schema") != 1:
        errors.append(f"schema must be 1, got {data.get('schema')!r}")

    entries = data.get("harness", [])
    if not isinstance(entries, list) or not entries:
        errors.append("no [[harness]] entries defined")

    meson_targets = collect_meson_targets()
    seen_ids: set[str] = set()
    declared_paths: set[str] = set()

    for idx, entry in enumerate(entries, 1):
        hid = entry.get("id", f"<harness#{idx}>")
        missing = sorted(REQUIRED_KEYS - entry.keys())
        if missing:
            errors.append(f"{hid}: missing keys {missing}")
            continue
        if hid in seen_ids:
            errors.append(f"duplicate harness id '{hid}'")
        seen_ids.add(hid)

        if entry["kind"] not in VALID_KINDS:
            errors.append(f"{hid}: invalid kind {entry['kind']!r}")
        if entry["status"] not in VALID_STATUSES:
            errors.append(f"{hid}: invalid status {entry['status']!r}")
        if entry["cost_class"] not in VALID_COST_CLASSES:
            errors.append(f"{hid}: invalid cost_class {entry['cost_class']!r}")
        if entry["release_default"] not in VALID_RELEASE_DEFAULTS:
            errors.append(f"{hid}: invalid release_default {entry['release_default']!r}")

        path_rel = str(entry["path"])
        declared_paths.add(path_rel)
        if not (REPO_ROOT / path_rel).exists():
            errors.append(f"{hid}: path does not exist '{path_rel}'")

        for field in ("requirements", "evidence", "next"):
            if not isinstance(entry[field], list) or not entry[field]:
                errors.append(f"{hid}: '{field}' must be non-empty list")

        for ev in entry["evidence"]:
            if not (REPO_ROOT / ev).is_file():
                errors.append(f"{hid}: missing evidence file '{ev}'")

        for target in entry["meson_targets"]:
            if target not in meson_targets:
                errors.append(f"{hid}: meson target '{target}' not declared in Meson files")

    native_root = REPO_ROOT / "tests" / "native"
    if native_root.is_dir():
        for child in sorted(native_root.iterdir()):
            if not child.is_dir() or child.name in ("support", "__pycache__"):
                continue
            rel = child.relative_to(REPO_ROOT).as_posix()
            if rel not in declared_paths:
                errors.append(f"tests/native subdir '{rel}' is missing from tests/HARNESS_MANIFEST.toml")

    if errors:
        for err in errors:
            print(f"harness manifest check: {err}", file=sys.stderr)
        return 1

    print(f"harness manifest ok: {len(entries)} harness group(s) verified")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
