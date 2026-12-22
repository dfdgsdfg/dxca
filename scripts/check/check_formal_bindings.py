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

# Required bound files are sourced from formal/MANIFEST.toml:
#   - [lean].generated_headers
#   - [[domain]].bound_sources
# Thin facade headers whose own inline wrapper definitions must not count as
# terminal runtime callers for #5b unless a real runtime file calls the wrapper.
WRAPPER_FACADE_FILES = {
    "src/dxca/protocol/wire_validate.hpp",
    "src/dxca/protocol/efx_ir.hpp",
    "src/dxca/runtime/hrir_loader.hpp",
    "src/dsound/dsound_math.hpp",
    "src/dsound/dsound_state.hpp",
    "src/openal/openal_math.hpp",
    "src/wasapi/wasapi_math.hpp",
    "src/xaudio2/xaudio2_math.hpp",
    "src/xaudio2/x3daudio_bridge.hpp",
    "src/xaudio2/dxca_xapo.hpp",
    "src/asio/asio_core.hpp",
    "src/dmusic/dmusic_core.hpp",
    "src/xact/xact_core.hpp",
    "src/xact/xact_objects.hpp",
    "src/sapi/sapi_core.hpp",
    "src/avrt/avrt_policy.hpp",
}

# Model-only reference translators used solely by offline TLA+/C++ replay tests.
# A generated `.generated.inc` table included ONLY here does not satisfy direct
# production runtime coupling (#5g).
MODEL_ONLY_FILES = {
    "src/dxca/protocol/control_ring_state.cpp",
}

C_COMMENT_RE = re.compile(r"//[^\n]*|/\*.*?\*/", re.DOTALL)


def strip_c_comments(text: str) -> str:
    return C_COMMENT_RE.sub("", text)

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
    runtime_src_chunks: list[str] = []
    wrapper_src_chunks: list[str] = []
    included_basenames: set[str] = set()
    prod_included_basenames: set[str] = set()

    for root in scan_roots:
        for path in sorted(root.rglob("*")):
            if not path.is_file() or path.suffix not in SOURCE_EXTS:
                continue
            rel = path.relative_to(REPO_ROOT).as_posix()
            text = path.read_text(encoding="utf-8", errors="ignore")
            is_generated = "generated" in path.parts
            if not is_generated:
                for match in INCLUDE_RE.finditer(text):
                    inc_name = Path(match.group(1)).name
                    included_basenames.add(inc_name)
                    if rel not in MODEL_ONLY_FILES:
                        prod_included_basenames.add(inc_name)
                if root.name == "src":
                    cleaned = strip_c_comments(text)
                    if rel in WRAPPER_FACADE_FILES:
                        wrapper_src_chunks.append(cleaned)
                    else:
                        runtime_src_chunks.append(cleaned)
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

    # 3. Required @formal-binding files (SSOT: formal/MANIFEST.toml) & 100% F-* coverage
    manifest_bound_sources: set[str] = set()
    for dom in manifest.get("domain", []):
        for rel in dom.get("bound_sources", []):
            manifest_bound_sources.add(rel)
            if not (REPO_ROOT / rel).is_file():
                errors.append(f"formal/MANIFEST.toml: missing bound_source on disk: {rel}")
    if not manifest_bound_sources:
        errors.append("formal/MANIFEST.toml: no [[domain]].bound_sources entries declared")

    required_files = sorted(manifest_bound_sources | registered_gen_headers)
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

    # 5. (#5b) Every exported inline constexpr function in generated headers must be
    # reachable from real non-wrapper runtime code in src/ (directly, via a transitive
    # call chain through WRAPPER_FACADE_FILES, or as an intra-header helper of a live caller).
    runtime_src_corpus = "\n".join(runtime_src_chunks)

    def extract_braced_fn_bodies(text: str) -> dict[str, str]:
        bodies: dict[str, str] = {}
        sig_re = re.compile(
            r"\b([A-Za-z_][A-Za-z0-9_]*)\s*\([^\{;]*\)(?:\s*(?:const|noexcept|override|final))*\s*\{"
        )
        keywords = {"if", "for", "while", "switch", "catch", "else"}
        for m in sig_re.finditer(text):
            name = m.group(1)
            if name in keywords:
                continue
            depth = 1
            pos = m.end()
            while pos < len(text) and depth > 0:
                ch = text[pos]
                if ch == "{":
                    depth += 1
                elif ch == "}":
                    depth -= 1
                pos += 1
            bodies[name] = bodies.get(name, "") + "\n" + text[m.end() : pos]
        return bodies

    wrapper_bodies: dict[str, str] = {}
    for wchunk in wrapper_src_chunks:
        for nm, bd in extract_braced_fn_bodies(wchunk).items():
            wrapper_bodies[nm] = wrapper_bodies.get(nm, "") + "\n" + bd

    live_wrappers: set[str] = {
        nm
        for nm in wrapper_bodies
        if re.search(rf"\b{re.escape(nm)}\s*(?:<[^>\n]+>)?\s*\(", runtime_src_corpus)
    }
    w_changed = True
    while w_changed:
        w_changed = False
        for nm in wrapper_bodies:
            if nm in live_wrappers:
                continue
            pat = re.compile(rf"\b{re.escape(nm)}\s*(?:<[^>\n]+>)?\s*\(")
            if any(pat.search(wrapper_bodies[caller]) for caller in live_wrappers):
                live_wrappers.add(nm)
                w_changed = True
    live_wrapper_body_corpus = "\n".join(wrapper_bodies[nm] for nm in live_wrappers)

    for rel in sorted(registered_gen_headers):
        hdr_path = REPO_ROOT / rel
        if not hdr_path.is_file():
            continue
        hdr_text = strip_c_comments(hdr_path.read_text(encoding="utf-8", errors="ignore"))
        exported_fns = FN_DECL_RE.findall(hdr_text)
        live_fns: set[str] = set()
        for fn_name in exported_fns:
            call_pat = re.compile(rf"\b{re.escape(fn_name)}\s*(?:<[^>\n]+>)?\s*\(")
            if call_pat.search(runtime_src_corpus) or call_pat.search(live_wrapper_body_corpus):
                live_fns.add(fn_name)
        fn_bodies: dict[str, str] = {}
        matches = list(FN_DECL_RE.finditer(hdr_text))
        for idx, m in enumerate(matches):
            start = m.start()
            end = matches[idx + 1].start() if idx + 1 < len(matches) else len(hdr_text)
            fn_bodies[m.group(1)] = hdr_text[start:end]
        changed = True
        while changed:
            changed = False
            for fn_name in exported_fns:
                if fn_name in live_fns:
                    continue
                call_pat = re.compile(rf"\b{re.escape(fn_name)}\s*(?:<[^>\n]+>)?\s*\(")
                if any(
                    caller != fn_name and call_pat.search(fn_bodies.get(caller, ""))
                    for caller in live_fns
                ):
                    live_fns.add(fn_name)
                    changed = True
        for fn_name in exported_fns:
            if fn_name not in live_fns:
                errors.append(
                    f"generated function {rel}::{fn_name} has 0 reachable callers in runtime src/"
                )

    # 6. (#5c) Audit `// @lean-extracted: <LeanConst>` kernel-compiled functions against
    # their exact target Lean module in formal/lean/DxcaCore/.
    lean_mod_texts: dict[str, str] = {
        p.stem: p.read_text(encoding="utf-8", errors="ignore")
        for p in sorted(LEAN_DIR.glob("*.lean"))
    }
    extracted_total = 0
    extracted_modules: set[str] = set()
    for rel in sorted(registered_gen_headers):
        hdr_path = REPO_ROOT / rel
        if not hdr_path.is_file():
            continue
        hdr_text = hdr_path.read_text(encoding="utf-8", errors="ignore")
        for full_name in LEAN_EXTRACT_RE.findall(hdr_text):
            extracted_total += 1
            parts = full_name.split(".")
            short_name = parts[-1]
            if len(parts) < 3 or parts[0] != "DxcaCore" or parts[1] not in lean_mod_texts:
                errors.append(
                    f"generated header {rel} cites @lean-extracted '{full_name}' "
                    f"with unknown DxcaCore module"
                )
                continue
            extracted_modules.add(parts[1])
            mod_text = lean_mod_texts[parts[1]]
            if not re.search(
                rf"^\s*(?:private\s+|protected\s+)?def\s+{re.escape(short_name)}\b",
                mod_text,
                re.MULTILINE,
            ):
                errors.append(
                    f"generated header {rel} cites @lean-extracted '{full_name}' "
                    f"whose def '{short_name}' was not found in formal/lean/DxcaCore/{parts[1]}.lean"
                )
    if extracted_total == 0:
        errors.append("no @lean-extracted kernel-compiled functions found across generated headers")

    # (#5h) Every Lean module registered in formal/MANIFEST.toml must have >= 1 @lean-extracted
    # C++23 function (prevents "differential-test-only" Lean modules disconnected from runtime).
    manifest_lean_modules = set(manifest.get("lean", {}).get("modules", []))
    for unextracted_mod in sorted(manifest_lean_modules - extracted_modules):
        errors.append(
            f"Lean module DxcaCore.{unextracted_mod} has 0 @lean-extracted C++23 functions in src/dxca/generated/"
        )

    # 7. (#5d) Per-API semantic lowering obligation coverage gate:
    # Every audio-lowering API domain must declare & bind at least one F-<PREFIX>-2.* obligation.
    semantic_required_domains = {
        "backend",
        "dsound",
        "openal",
        "xaudio2",
        "wasapi",
        "xact",
        "winmm",
        "dmusic",
        "sapi",
        "asio",
    }
    for dom in manifest.get("domain", []):
        name = dom.get("name", "")
        prefix = dom.get("prefix", "")
        if name not in semantic_required_domains:
            continue
        sem_ids = [
            fid
            for fid in referenced_f
            if fid.startswith(f"{prefix}-2.")
        ]
        if not sem_ids:
            errors.append(
                f"domain '{name}' ({prefix}) is missing a bound semantic lowering obligation ({prefix}-2.*)"
            )

    # 8. (#5e) Reject shadow/discarded generated Lean calls (`(void)res;` / `static_cast<void>(res);`)
    # in non-generated runtime source files.
    shadow_assign_re = re.compile(
        r"\b([A-Za-z_][A-Za-z0-9_]*)\s*=\s*dxca::generated::[A-Za-z0-9_:]+\s*\([^;]*\);\s*"
        r"(?:\(\s*void\s*\)|static_cast\s*<\s*void\s*>)\s*\(?\s*\1\s*\)?\s*;"
    )
    direct_void_re = re.compile(
        r"(?:\(\s*void\s*\)|static_cast\s*<\s*void\s*>)\s*\(?\s*dxca::generated::[A-Za-z0-9_:]+\s*\("
    )
    for path in sorted(src_root.rglob("*")):
        if not path.is_file() or path.suffix not in SOURCE_EXTS or "generated" in path.parts:
            continue
        rel = path.relative_to(REPO_ROOT).as_posix()
        cleaned = strip_c_comments(path.read_text(encoding="utf-8", errors="ignore"))
        for m in shadow_assign_re.finditer(cleaned):
            errors.append(
                f"{rel}: shadow/discarded dxca::generated:: result assigned to '{m.group(1)}' and cast to void"
            )
        for m in direct_void_re.finditer(cleaned):
            errors.append(f"{rel}: direct void-discard of dxca::generated:: call")

    # 9. (#5f) Audit bidirectional TLA+ <-> C++ generated tables (`formal/tla/generated/*.tla`
    #    and `src/dxca/generated/*.generated.inc`): zero orphans, every `.generated.inc` included
    #    by non-generated C++ `src/`, and every `formal/tla/generated/*.tla` EXTENDS-imported by a
    #    TLA+ model in `formal/tla/`.
    tla_cfg = manifest.get("tla", {})
    reg_tla_tables = set(tla_cfg.get("generated_tables", []))
    reg_tla_incs = set(tla_cfg.get("generated_incs", []))
    tla_gen_dir = REPO_ROOT / tla_cfg.get("generated_dir", "formal/tla/generated")
    actual_tla_tables = (
        {p.relative_to(REPO_ROOT).as_posix() for p in sorted(tla_gen_dir.glob("*.tla"))}
        if tla_gen_dir.is_dir()
        else set()
    )
    actual_tla_incs = {
        p.relative_to(REPO_ROOT).as_posix() for p in sorted(src_root.rglob("*.generated.inc"))
    }
    for orphan in sorted(actual_tla_tables - reg_tla_tables):
        errors.append(f"orphan generated TLA+ table not listed in formal/MANIFEST.toml: {orphan}")
    for missing in sorted(reg_tla_tables - actual_tla_tables):
        errors.append(f"manifest-listed generated TLA+ table missing on disk: {missing}")
    for orphan in sorted(actual_tla_incs - reg_tla_incs):
        errors.append(f"orphan generated .inc table not listed in formal/MANIFEST.toml: {orphan}")
    for missing in sorted(reg_tla_incs - actual_tla_incs):
        errors.append(f"manifest-listed generated .inc table missing on disk: {missing}")

    tla_model_texts: dict[str, str] = {
        p.stem: p.read_text(encoding="utf-8", errors="ignore")
        for p in sorted(TLA_DIR.glob("*.tla"))
    }
    tla_model_corpus = "\n".join(tla_model_texts.values())
    gen_table_stems = {Path(rel_tbl).stem for rel_tbl in reg_tla_tables}
    for rel_tbl in sorted(reg_tla_tables):
        mod_name = Path(rel_tbl).stem
        if not re.search(rf"\bEXTENDS\b[^\n]*\b{re.escape(mod_name)}\b", tla_model_corpus):
            errors.append(
                f"generated TLA+ table {rel_tbl} is not imported via EXTENDS by any model in formal/tla/"
            )
    # (#5f-strict) 100% of TLA+ safety models must EXTENDS at least one generated table.
    safety_models = list(tla_cfg.get("safety_models", []))
    for sm in safety_models:
        sm_text = tla_model_texts.get(sm, "")
        if not any(
            re.search(rf"\bEXTENDS\b[^\n]*\b{re.escape(tbl_mod)}\b", sm_text)
            for tbl_mod in gen_table_stems
        ):
            errors.append(
                f"TLA+ safety model formal/tla/{sm}.tla does not EXTENDS any generated table in formal/tla/generated/"
            )
    # (#5g) Every generated .inc table must be #include'd by a production runtime file
    # (not solely by model-only replay code in MODEL_ONLY_FILES).
    for rel_inc in sorted(reg_tla_incs):
        inc_name = Path(rel_inc).name
        if inc_name not in included_basenames:
            errors.append(
                f"generated .inc table {rel_inc} has 0 #include consumers in include/ or src/"
            )
        elif inc_name not in prod_included_basenames:
            errors.append(
                f"generated .inc table {rel_inc} is only #include'd by model-only files, not production runtime src/"
            )
    # Verify comLifecycleNextState has non-static_assert runtime callers (not dead-table).
    non_static_assert_corpus = re.sub(r"static_assert\s*\([^;]*\);", "", runtime_src_corpus)
    if not re.search(r"\bcomLifecycleNextState\s*\(", non_static_assert_corpus):
        errors.append(
            "comLifecycleNextState (com_lifecycle_transition_table.generated.inc) has 0 non-static_assert runtime callers"
        )

    if errors:
        for e in errors:
            print(f"check_formal_bindings: ERROR: {e}", file=sys.stderr)
        return 1

    print(
        f"check_formal_bindings: ok ({binding_count} @formal-binding directives across "
        f"{len(bound_files)} files, {len(declared_f)}/{len(declared_f)} F-* obligations bound, "
        f"{len(semantic_required_domains)}/{len(semantic_required_domains)} API semantic domains covered, "
        f"{len(registered_gen_headers)} generated headers, {len(extracted_modules)}/{len(manifest_lean_modules)} "
        f"Lean modules extracted ({extracted_total} @lean-extracted functions), "
        f"{len(reg_tla_tables)}/{len(safety_models)} TLA+<->C++ production-coupled tables)"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
