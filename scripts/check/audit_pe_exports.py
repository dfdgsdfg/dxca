#!/usr/bin/env python3
"""Audit all Windows PE .def / .def.in export ABI files against pe_exports_manifest.toml.

Verifies:
1. Every *.def and *.def.in under src/ is registered in pe_exports_manifest.toml (no orphans).
2. Every manifest entry exists on disk and declares the expected LIBRARY name.
3. No duplicate exported symbol names or duplicate ordinals within any .def file.
4. Exact symbol+ordinal parity for `exact_exports`, and required symbol + min count parity for
   large export tables (`required_exports` / `min_exports`).
"""

from __future__ import annotations

import os
import re
import shutil
import subprocess
import sys
import tomllib
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
SRC_DIR = REPO_ROOT / "src"
MANIFEST_PATH = Path(__file__).resolve().parent / "pe_exports_manifest.toml"

ORDINAL_RE = re.compile(r"^@(\d+)$")
FORBIDDEN_NTDLL_IMPORTS = {"swprintf", "vswprintf"}


def find_llvm_objdump() -> str | None:
    cand = shutil.which("llvm-objdump")
    if cand:
        return cand
    home_cand = Path.home() / "opt" / "llvm-mingw" / "bin" / "llvm-objdump"
    if home_cand.is_file() and os.access(home_cand, os.X_OK):
        return str(home_cand)
    return None


def audit_built_pe_imports() -> tuple[int, list[str]]:
    objdump = find_llvm_objdump()
    if not objdump:
        return 0, []
    errors: list[str] = []
    scanned = 0
    for bdir in sorted(REPO_ROOT.glob("build-win32-*")):
        if not bdir.is_dir():
            continue
        for dll in sorted(bdir.rglob("*.dll")):
            scanned += 1
            proc = subprocess.run(
                [objdump, "-p", str(dll)], text=True, capture_output=True, check=False
            )
            if proc.returncode != 0:
                continue
            cur_dll = ""
            for line in proc.stdout.splitlines():
                m_dll = re.search(r"DLL Name:\s*(\S+)", line)
                if m_dll:
                    cur_dll = m_dll.group(1).lower()
                    continue
                if cur_dll == "ntdll.dll":
                    parts = line.strip().split()
                    if len(parts) >= 2 and parts[-1] in FORBIDDEN_NTDLL_IMPORTS:
                        rel = dll.relative_to(REPO_ROOT).as_posix()
                        errors.append(
                            f"{rel}: forbidden legacy ntdll.dll import '{parts[-1]}' "
                            f"(2-arg signature crashes on C99 count argument)"
                        )
    return scanned, errors


def parse_export_entry(raw: str) -> tuple[str, int | None]:
    """Extract (exported_name, ordinal_or_none) from a .def EXPORTS line or manifest spec."""
    s = raw.strip()
    if s.startswith('"'):
        end_quote = s.find('"', 1)
        if end_quote == -1:
            return s, None
        name = s[: end_quote + 1]
        rest = s[end_quote + 1 :].strip()
    else:
        parts = s.split(None, 1)
        name = parts[0]
        rest = parts[1].strip() if len(parts) > 1 else ""

    # Strip optional `= internal_symbol` alias before scanning ordinal/attributes.
    if rest.startswith("="):
        after_eq = rest[1:].strip()
        eq_parts = after_eq.split(None, 1)
        rest = eq_parts[1].strip() if len(eq_parts) > 1 else ""

    ordinal: int | None = None
    for tok in rest.split():
        m = ORDINAL_RE.match(tok)
        if m:
            ordinal = int(m.group(1))
            break
    return name, ordinal


def parse_def_file(path: Path) -> tuple[str | None, list[tuple[str, int | None]], list[str]]:
    library: str | None = None
    exports: list[tuple[str, int | None]] = []
    errors: list[str] = []
    in_exports = False

    for lineno, raw_line in enumerate(path.read_text(encoding="utf-8").splitlines(), 1):
        line = raw_line.split(";", 1)[0].strip()
        if not line:
            continue
        upper = line.upper()
        if upper.startswith("LIBRARY "):
            library = line.split(None, 1)[1].strip().strip('"')
            in_exports = False
            continue
        if upper == "EXPORTS":
            in_exports = True
            continue
        if not in_exports:
            errors.append(f"{path.relative_to(REPO_ROOT)}:{lineno}: unexpected directive outside EXPORTS: {line}")
            continue
        name, ordinal = parse_export_entry(line)
        if not name:
            errors.append(f"{path.relative_to(REPO_ROOT)}:{lineno}: empty export entry")
            continue
        exports.append((name, ordinal))

    return library, exports, errors


def fmt_spec(entry: tuple[str, int | None]) -> str:
    return f"{entry[0]} @{entry[1]}" if entry[1] is not None else entry[0]


def main() -> int:
    manifest = tomllib.loads(MANIFEST_PATH.read_text(encoding="utf-8"))
    dlls = manifest.get("dll", [])
    errors: list[str] = []

    manifest_paths: dict[str, dict] = {}
    for entry in dlls:
        rel = entry["def"]
        if rel in manifest_paths:
            errors.append(f"duplicate manifest entry for {rel}")
        manifest_paths[rel] = entry

    disk_defs = {
        p.relative_to(REPO_ROOT).as_posix()
        for p in sorted(list(SRC_DIR.rglob("*.def")) + list(SRC_DIR.rglob("*.def.in")))
    }

    for extra in sorted(disk_defs - set(manifest_paths.keys())):
        errors.append(f"unregistered PE export file on disk: {extra}")

    total_exports = 0
    for rel, spec in sorted(manifest_paths.items()):
        path = REPO_ROOT / rel
        if not path.is_file():
            errors.append(f"missing PE export file referenced in manifest: {rel}")
            continue

        library, exports, parse_errs = parse_def_file(path)
        errors.extend(parse_errs)
        total_exports += len(exports)

        expected_lib = spec.get("library")
        if expected_lib and library != expected_lib:
            errors.append(f"{rel}: LIBRARY mismatch (expected {expected_lib!r}, got {library!r})")

        seen_names: set[str] = set()
        seen_ordinals: set[int] = set()
        for name, ordinal in exports:
            if name in seen_names:
                errors.append(f"{rel}: duplicate export name '{name}'")
            seen_names.add(name)
            if ordinal is not None:
                if ordinal in seen_ordinals:
                    errors.append(f"{rel}: duplicate export ordinal @{ordinal}")
                seen_ordinals.add(ordinal)

        if "exact_exports" in spec:
            expected_set = {parse_export_entry(item) for item in spec["exact_exports"]}
            actual_set = set(exports)
            for missing in sorted(expected_set - actual_set):
                errors.append(f"{rel}: missing expected export '{fmt_spec(missing)}'")
            for unexpected in sorted(actual_set - expected_set):
                errors.append(f"{rel}: undocumented export '{fmt_spec(unexpected)}'")

        if "min_exports" in spec and len(exports) < int(spec["min_exports"]):
            errors.append(f"{rel}: export count {len(exports)} < min_exports {spec['min_exports']}")

        if "required_exports" in spec:
            actual_map = {name: ordinal for name, ordinal in exports}
            for item in spec["required_exports"]:
                req_name, req_ord = parse_export_entry(item)
                if req_name not in actual_map:
                    errors.append(f"{rel}: missing required export '{item}'")
                elif req_ord is not None and actual_map[req_name] != req_ord:
                    errors.append(
                        f"{rel}: export '{req_name}' ordinal mismatch "
                        f"(expected @{req_ord}, got @{actual_map[req_name]})"
                    )

    pe_dlls_scanned, import_errs = audit_built_pe_imports()
    errors.extend(import_errs)

    if errors:
        for err in errors:
            print(f"audit_pe_exports: {err}", file=sys.stderr)
        return 1

    print(
        f"audit_pe_exports: ok ({len(manifest_paths)} .def/.def.in files, {total_exports} exports, "
        f"{pe_dlls_scanned} built PE DLL import tables audited)"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
