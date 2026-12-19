#!/usr/bin/env python3
"""Audit @formal-binding annotations across include/ and src/ (R-VERIF-5.2).

Verifies:
1. All required model-bound headers carry valid `@formal-binding:` annotations.
2. Every referenced `F-<DOMAIN>-<N>.<M>` ID exists in `specs/*/requirements.md`.
3. Every referenced `DxcaCore.<Module>` exists in `specs/verification/lean/DxcaCore/`.
4. Every referenced `<Model>.tla` exists in `specs/verification/tla/`.
5. Every `F-<DOMAIN>-<N>.<M>` declared in `specs/*/requirements.md` is bound by at least one header.
"""

from __future__ import annotations

import re
import sys
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
SPECS_DIR = REPO_ROOT / "specs"
LEAN_DIR = SPECS_DIR / "verification" / "lean" / "DxcaCore"
TLA_DIR = SPECS_DIR / "verification" / "tla"

REQUIRED_BOUND_FILES = [
    "include/dxca/id_space.h",
    "include/dxca/tracing.hpp",
    "src/dxca/generated/id_space.generated.hpp",
    "src/dxca/generated/pcm_format.generated.hpp",
    "src/dxca/generated/midi_tables.generated.hpp",
    "src/dxca/protocol/wire_validate.hpp",
    "src/dxca/protocol/control_ring_state.hpp",
    "src/dxca/protocol/frontend_protocol_state.hpp",
    "src/dsound/dsound_math.hpp",
    "src/wasapi/wasapi_math.hpp",
    "src/xaudio2/xaudio2_math.hpp",
    "src/asio/asio_core.hpp",
    "src/avrt/avrt_policy.hpp",
    "src/dxca/config/config_parser.hpp",
    "src/dmusic/dmusic_core.hpp",
    "src/xact/xact_core.hpp",
    "src/sapi/sapi_core.hpp",
]

F_DECL_RE = re.compile(r"^\*\*(F-[A-Z0-9]+-\d+\.\d+)\*\*")
F_ID_RE = re.compile(r"^F-[A-Z0-9]+-\d+\.\d+$")
BINDING_RE = re.compile(r"//\s*@formal-binding:\s*(.+)$")


def collect_declared_f_ids() -> dict[str, Path]:
    declared: dict[str, Path] = {}
    for req_file in sorted(SPECS_DIR.glob("*/requirements.md")):
        for line in req_file.read_text(encoding="utf-8").splitlines():
            m = F_DECL_RE.match(line.strip())
            if m:
                fid = m.group(1)
                if fid in declared:
                    raise SystemExit(
                        f"check_formal_bindings: duplicate formal ID {fid} in {req_file} and {declared[fid]}"
                    )
                declared[fid] = req_file
    return declared


def parse_binding_line(rel: str, lineno: int, body: str) -> tuple[list[str], list[str], list[str], list[str]]:
    errors: list[str] = []
    f_ids: list[str] = []
    lean_mods: list[str] = []
    tla_models: list[str] = []

    parts = [p.strip() for p in body.split("|") if p.strip()]
    if not parts:
        errors.append(f"{rel}:{lineno}: empty @formal-binding directive")
        return f_ids, lean_mods, tla_models, errors

    for tok in [t.strip() for t in parts[0].split(",") if t.strip()]:
        if not F_ID_RE.match(tok):
            errors.append(f"{rel}:{lineno}: invalid F-<DOMAIN>-* ID '{tok}'")
        else:
            f_ids.append(tok)

    for section in parts[1:]:
        if section.startswith("lean:"):
            for mod in [t.strip() for t in section[5:].split(",") if t.strip()]:
                if not mod.startswith("DxcaCore."):
                    errors.append(f"{rel}:{lineno}: Lean ref must start with 'DxcaCore.': '{mod}'")
                else:
                    lean_mods.append(mod)
        elif section.startswith("tla:"):
            for mdl in [t.strip() for t in section[4:].split(",") if t.strip()]:
                if not mdl.endswith(".tla"):
                    errors.append(f"{rel}:{lineno}: TLA ref must end with '.tla': '{mdl}'")
                else:
                    tla_models.append(mdl)
        else:
            errors.append(f"{rel}:{lineno}: unknown @formal-binding clause '{section}'")

    if not f_ids:
        errors.append(f"{rel}:{lineno}: @formal-binding must list at least one F-<DOMAIN>-* ID")
    if not lean_mods and not tla_models:
        errors.append(f"{rel}:{lineno}: @formal-binding must list at least one lean: or tla: target")
    return f_ids, lean_mods, tla_models, errors


def main() -> int:
    declared_f = collect_declared_f_ids()
    if not declared_f:
        print("check_formal_bindings: no F-<DOMAIN>-* obligations found in specs/*/requirements.md", file=sys.stderr)
        return 1

    errors: list[str] = []
    bound_files: set[str] = set()
    referenced_f: set[str] = set()
    binding_count = 0

    scan_roots = [REPO_ROOT / "include", REPO_ROOT / "src"]
    for root in scan_roots:
        for path in sorted(root.rglob("*")):
            if not path.is_file() or path.suffix not in {".h", ".hpp", ".c", ".cpp", ".mm"}:
                continue
            rel = path.relative_to(REPO_ROOT).as_posix()
            text = path.read_text(encoding="utf-8", errors="ignore")
            for lineno, line in enumerate(text.splitlines(), 1):
                m = BINDING_RE.search(line)
                if not m:
                    continue
                binding_count += 1
                bound_files.add(rel)
                f_ids, lean_mods, tla_models, parse_errs = parse_binding_line(rel, lineno, m.group(1))
                errors.extend(parse_errs)
                for fid in f_ids:
                    if fid not in declared_f:
                        errors.append(f"{rel}:{lineno}: unknown formal obligation '{fid}'")
                    else:
                        referenced_f.add(fid)
                for mod in lean_mods:
                    stem = mod.split(".", 1)[1]
                    if not (LEAN_DIR / f"{stem}.lean").is_file():
                        errors.append(f"{rel}:{lineno}: missing Lean module {LEAN_DIR / (stem + '.lean')}")
                for mdl in tla_models:
                    if not (TLA_DIR / mdl).is_file():
                        errors.append(f"{rel}:{lineno}: missing TLA+ model {TLA_DIR / mdl}")

    for req in REQUIRED_BOUND_FILES:
        if req not in bound_files:
            errors.append(f"{req}: missing required @formal-binding annotation")

    # Check that every declared F-* ID in specs/ is referenced by at least one @formal-binding.
    # (F-TRACE-1.1 lives in include/dxca/tracing.hpp.)
    unbound = sorted(set(declared_f.keys()) - referenced_f)
    for fid in unbound:
        errors.append(
            f"unreferenced formal obligation {fid} (declared in {declared_f[fid].relative_to(REPO_ROOT)})"
        )

    if errors:
        for e in errors:
            print(f"check_formal_bindings: ERROR: {e}", file=sys.stderr)
        return 1

    print(
        f"check_formal_bindings: ok ({binding_count} @formal-binding directives across "
        f"{len(bound_files)} files, {len(declared_f)}/{len(declared_f)} F-* obligations bound)"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
