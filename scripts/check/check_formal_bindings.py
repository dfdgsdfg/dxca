#!/usr/bin/env python3
"""Audit @formal-binding annotations, orphan files, 0-caller SSOT, and @lean-extracted (R-VERIF-5.2).

Verifies:
1. All required model-bound headers (and manifest-registered generated headers) carry valid `@formal-binding:` annotations.
2. Every referenced `F-<DOMAIN>-<N>.<M>` ID exists in `specs/*/requirements.md`.
3. Every referenced `DxcaCore.<Module>` exists in `formal/lean/DxcaCore/`.
4. Every referenced `<Model>.tla` exists in `formal/tla/`.
5. Every `F-<DOMAIN>-<N>.<M>` declared in `specs/*/requirements.md` is bound by at least one header.
6. Zero orphan `*.generated.hpp` files under `src/` and zero orphan `*.lean` files under `formal/lean/DxcaCore/`.
7. (#5a) Every manifest-registered generated header is `#include`d by at least one non-generated file in `include/` or `src/`.
8. (#5b) Every exported `inline constexpr` function in every manifest-registered generated header has >= 1 caller in non-generated `src/` (or intra-header helper delegation).
9. (#5c) Every `// @lean-extracted: <LeanConst>` stamp resolves to a real `def <shortName>` in `formal/lean/DxcaCore/`, and count > 0.
"""

from __future__ import annotations

import re
import sys
import tomllib
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
SPECS_DIR = REPO_ROOT / "specs"
MANIFEST_PATH = REPO_ROOT / "formal" / "MANIFEST.toml"
LEAN_DIR = REPO_ROOT / "formal" / "lean" / "DxcaCore"
TLA_DIR = REPO_ROOT / "formal" / "tla"

REQUIRED_BOUND_FILES = [
    "include/dxca/id_space.h",
    "include/dxca/tracing.hpp",
    "src/dxca/generated/id_space.generated.hpp",
    "src/dxca/generated/pcm_format.generated.hpp",
    "src/dxca/generated/midi_tables.generated.hpp",
    "src/dxca/generated/wire_validate.generated.hpp",
    "src/dxca/generated/frontend_math.generated.hpp",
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
INCLUDE_RE = re.compile(r'#include\s+"([^"]+)"')
FN_DECL_RE = re.compile(r"inline\s+constexpr\s+[^\(\n]+?\b([A-Za-z_][A-Za-z0-9_]*)\s*\(")
LEAN_EXTRACT_RE = re.compile(r"^//\s*@lean-extracted:\s*([A-Za-z0-9_.]+)\s*$", re.MULTILINE)
SOURCE_EXTS = {".h", ".hpp", ".c", ".cpp", ".mm", ".m"}


def load_manifest() -> dict:
    return tomllib.loads(MANIFEST_PATH.read_text(encoding="utf-8"))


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
    manifest = load_manifest()
    declared_f = collect_declared_f_ids()
    if not declared_f:
        print("check_formal_bindings: no F-<DOMAIN>-* obligations found in specs/*/requirements.md", file=sys.stderr)
        return 1

    errors: list[str] = []
    bound_files: set[str] = set()
    referenced_f: set[str] = set()
    binding_count = 0

    scan_roots = [REPO_ROOT / "include", REPO_ROOT / "src"]
    non_gen_src_chunks: list[str] = []
    included_basenames: set[str] = set()

    for root in scan_roots:
        for path in sorted(root.rglob("*")):
            if not path.is_file() or path.suffix not in SOURCE_EXTS:
                continue
            rel = path.relative_to(REPO_ROOT).as_posix()
            text = path.read_text(encoding="utf-8", errors="ignore")
            is_generated = "generated" in path.parts
            if not is_generated:
                for match in INCLUDE_RE.finditer(text):
                    included_basenames.add(Path(match.group(1)).name)
                if root.name == "src":
                    non_gen_src_chunks.append(text)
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

    # 1. Manifest generated headers + orphan *.generated.hpp check
    registered_gen_headers = set(manifest.get("lean", {}).get("generated_headers", []))
    for rel in sorted(registered_gen_headers):
        if not (REPO_ROOT / rel).is_file():
            errors.append(f"missing manifest generated header: {rel}")

    src_root = REPO_ROOT / "src"
    for gen_path in sorted(src_root.rglob("*.generated.hpp")):
        rel = gen_path.relative_to(REPO_ROOT).as_posix()
        if rel not in registered_gen_headers:
            errors.append(f"unregistered generated header on disk: {rel}")

    # 2. Orphan *.lean check under formal/lean/DxcaCore/
    registered_lean: set[str] = {f"{m}.lean" for m in manifest.get("lean", {}).get("modules", [])}
    registered_lean.update(manifest.get("lean", {}).get("support_files", []))
    if LEAN_DIR.is_dir():
        for lean_path in sorted(LEAN_DIR.rglob("*.lean")):
            if ".lake" in lean_path.parts:
                continue
            rel = lean_path.relative_to(LEAN_DIR).as_posix()
            if rel not in registered_lean:
                errors.append(f"unregistered Lean file on disk: formal/lean/DxcaCore/{rel}")

    # 3. Required @formal-binding files & 100% F-* coverage
    required_files = sorted(set(REQUIRED_BOUND_FILES) | registered_gen_headers)
    for req in required_files:
        if req not in bound_files:
            errors.append(f"{req}: missing required @formal-binding annotation")

    for fid in sorted(set(declared_f.keys()) - referenced_f):
        errors.append(
            f"unreferenced formal obligation {fid} (declared in {declared_f[fid].relative_to(REPO_ROOT)})"
        )

    # 4. (#5a) Every generated header must be #include'd by a non-generated file in include/ or src/.
    for rel in sorted(registered_gen_headers):
        hdr_name = Path(rel).name
        if hdr_name not in included_basenames:
            errors.append(
                f"generated header {rel} is not #include'd by any non-generated file in include/ or src/"
            )

    # 5. (#5b) Every exported inline constexpr function in generated headers must have >= 1 caller.
    non_gen_src_corpus = "\n".join(non_gen_src_chunks)
    for rel in sorted(registered_gen_headers):
        hdr_path = REPO_ROOT / rel
        if not hdr_path.is_file():
            continue
        hdr_text = hdr_path.read_text(encoding="utf-8", errors="ignore")
        for fn_name in FN_DECL_RE.findall(hdr_text):
            call_pat = re.compile(rf"\b{re.escape(fn_name)}\s*(?:<[^>\n]+>)?\s*\(")
            in_src = bool(call_pat.search(non_gen_src_corpus))
            in_hdr_helper = len(call_pat.findall(hdr_text)) > 1
            if not in_src and not in_hdr_helper:
                errors.append(f"generated function {rel}::{fn_name} has 0 callers in src/")

    # 6. (#5c) Audit `// @lean-extracted: <LeanConst>` kernel-compiled functions.
    lean_def_corpus = "\n".join(
        p.read_text(encoding="utf-8", errors="ignore")
        for p in sorted(LEAN_DIR.glob("*.lean"))
    )
    extracted_total = 0
    for rel in sorted(registered_gen_headers):
        hdr_path = REPO_ROOT / rel
        if not hdr_path.is_file():
            continue
        hdr_text = hdr_path.read_text(encoding="utf-8", errors="ignore")
        for full_name in LEAN_EXTRACT_RE.findall(hdr_text):
            extracted_total += 1
            short_name = full_name.rsplit(".", 1)[-1]
            if not re.search(rf"^\s*(?:private\s+)?def\s+{re.escape(short_name)}\b", lean_def_corpus, re.MULTILINE):
                errors.append(
                    f"generated header {rel} cites @lean-extracted '{full_name}' "
                    f"whose def '{short_name}' was not found in formal/lean/DxcaCore/"
                )
    if extracted_total == 0:
        errors.append("no @lean-extracted kernel-compiled functions found across generated headers")

    if errors:
        for e in errors:
            print(f"check_formal_bindings: ERROR: {e}", file=sys.stderr)
        return 1

    print(
        f"check_formal_bindings: ok ({binding_count} @formal-binding directives across "
        f"{len(bound_files)} files, {len(declared_f)}/{len(declared_f)} F-* obligations bound, "
        f"{len(registered_gen_headers)} generated headers, {extracted_total} @lean-extracted functions)"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
