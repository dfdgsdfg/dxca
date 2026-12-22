#!/usr/bin/env python3
"""Bidirectional ABI Constants Generator & Windows SDK Cross-Verifier.

SSOT: `formal/specs/abi_constants.toml`
Generates:
  1. `formal/lean/DxcaCore/Generated/AbiConstants.lean`
     Named Lean 4 `abbrev` definitions consumed by `DxcaCore` proof modules so
     external Windows/Khronos ABI flags never appear as hand-typed hex literals.
  2. `src/dxca/generated/abi_constants_check.generated.hpp`
     Domain-gated `static_assert` header included directly by PE DLLs to verify
     every Lean ABI constant against real Windows SDK / PE headers at compile time.

Also invokes `i686-w64-mingw32-clang++ -fsyntax-only` (when available, or mandatory
under `--strict`) to verify every `sdk_headers` and `pe_headers` domain directly
against the real Windows SDK headers during `--write` and `--check`.
"""

from __future__ import annotations

import argparse
import os
import shutil
import subprocess
import sys
import tomllib
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
SPEC_PATH = REPO_ROOT / "formal" / "specs" / "abi_constants.toml"
LEAN_OUT = REPO_ROOT / "formal" / "lean" / "DxcaCore" / "Generated" / "AbiConstants.lean"
CPP_OUT = REPO_ROOT / "src" / "dxca" / "generated" / "abi_constants_check.generated.hpp"


def find_mingw_clangxx() -> str | None:
    cand = shutil.which("i686-w64-mingw32-clang++")
    if cand:
        return cand
    home_cand = Path.home() / "opt" / "llvm-mingw" / "bin" / "i686-w64-mingw32-clang++"
    if home_cand.is_file() and os.access(home_cand, os.X_OK):
        return str(home_cand)
    return None


def fmt_hex(val: int) -> str:
    if val <= 0xFFFF and val >= 16:
        return f"0x{val:04X}"
    if val > 0xFFFF:
        return f"0x{val:X}"
    return str(val)


def render_lean(domains: list[dict]) -> str:
    lines: list[str] = [
        "/-!",
        "# Generated External Windows SDK / Khronos PE ABI Constants (`DxcaCore.Generated.AbiConstants`)",
        "",
        "DO NOT EDIT BY HAND.",
        "Generated from `formal/specs/abi_constants.toml` by `formal/generator/gen_abi_constants.py`.",
        "Every SDK-backed constant is compile-time `static_assert`-verified against real Windows SDK /",
        "PE headers via `src/dxca/generated/abi_constants_check.generated.hpp`.",
        "-/",
        "",
        "namespace DxcaCore.Generated.AbiConstants",
        "",
    ]
    seen: set[str] = set()
    for dom in domains:
        lines.append(f"/-! ## {dom['name']} -/")
        for c in dom["constants"]:
            name = c["name"]
            val = int(c["value"])
            if name in seen:
                raise SystemExit(f"gen_abi_constants: duplicate constant name '{name}'")
            seen.add(name)
            lines.append(f"abbrev {name} : Nat := {fmt_hex(val)}")
        lines.append("")
    lines.append("end DxcaCore.Generated.AbiConstants")
    lines.append("")
    return "\n".join(lines)


def render_cpp(domains: list[dict]) -> str:
    lines: list[str] = [
        "// SPDX-License-Identifier: LGPL-2.1-or-later",
        "// @formal-binding: F-DS-1.1, F-WASAPI-1.1, F-XA2-1.1, F-OAL-1.1, F-ASIO-1.1, F-XACT-1.1 | lean: DxcaCore.DsoundRuntime, DxcaCore.WasapiGuards, DxcaCore.Xa2Guards, DxcaCore.FrontendGuards, DxcaCore.OpenAlGuards, DxcaCore.PeripheralGuards",
        "// DO NOT EDIT BY HAND.",
        "// Generated from formal/specs/abi_constants.toml by formal/generator/gen_abi_constants.py.",
        "// Include after Windows SDK / PE headers with the matching DXCA_ABI_CHECK_<DOMAIN> macro defined.",
        "#pragma once",
        "",
        "#include <cstdint>",
        "",
    ]
    for dom in domains:
        guard = dom["guard_macro"]
        lines.append(f"#ifdef {guard}")
        for c in dom["constants"]:
            name = c["name"]
            val = int(c["value"])
            c_expr = c["c_expr"]
            lines.append(
                f'static_assert(static_cast<std::uint64_t>({c_expr}) == {fmt_hex(val)}ull,'
            )
            lines.append(
                f'              "Lean ABI constant mismatch for {name} (expected {fmt_hex(val)})");'
            )
        lines.append(f"#endif  // {guard}")
        lines.append("")
    return "\n".join(lines)


def verify_against_sdk_headers(domains: list[dict], strict: bool) -> list[str]:
    clangxx = find_mingw_clangxx()
    if not clangxx:
        if strict:
            return ["i686-w64-mingw32-clang++ not found; cannot verify ABI constants against Windows SDK headers"]
        return []

    errors: list[str] = []
    for dom in domains:
        sdk_hdrs = dom.get("sdk_headers", [])
        pe_hdrs = dom.get("pe_headers", [])
        if not sdk_hdrs and not pe_hdrs:
            continue
        src_lines = ["#define WIN32_LEAN_AND_MEAN", "#include <cstdint>"]
        for h in sdk_hdrs:
            src_lines.append(f"#include <{h}>")
        for h in pe_hdrs:
            src_lines.append(f'#include "{h}"')
        for c in dom["constants"]:
            name = c["name"]
            val = int(c["value"])
            c_expr = c["c_expr"]
            src_lines.append(
                f'static_assert(static_cast<std::uint64_t>({c_expr}) == {fmt_hex(val)}ull, '
                f'"SDK header mismatch for {name}");'
            )
        snippet = "\n".join(src_lines) + "\n"
        cmd = [
            clangxx,
            "-std=c++23",
            "-fsyntax-only",
            "-I",
            str(REPO_ROOT),
            "-I",
            str(REPO_ROOT / "include"),
            "-I",
            str(REPO_ROOT / "src" / "dxca"),
            "-x",
            "c++",
            "-",
        ]
        proc = subprocess.run(cmd, input=snippet, text=True, capture_output=True, check=False)
        if proc.returncode != 0:
            errors.append(
                f"domain '{dom['name']}' failed Windows SDK/PE header static_assert check:\n"
                f"{proc.stderr.strip()}"
            )
    return errors


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true", help="Verify generated files match SSOT and SDK headers")
    parser.add_argument("--write", action="store_true", help="Regenerate Lean and C++ ABI files in place")
    parser.add_argument("--strict", action="store_true", help="Require llvm-mingw SDK header verification")
    args = parser.parse_args(argv)

    if args.check and args.write:
        print("gen_abi_constants: pass either --check or --write", file=sys.stderr)
        return 2
    check_mode = args.check or not args.write

    spec = tomllib.loads(SPEC_PATH.read_text(encoding="utf-8"))
    domains = spec.get("domain", [])
    if not domains:
        print("gen_abi_constants: no [[domain]] entries in abi_constants.toml", file=sys.stderr)
        return 1

    sdk_errors = verify_against_sdk_headers(domains, strict=args.strict)
    if sdk_errors:
        for err in sdk_errors:
            print(f"gen_abi_constants: {err}", file=sys.stderr)
        return 1

    lean_text = render_lean(domains)
    cpp_text = render_cpp(domains)
    total_consts = sum(len(d["constants"]) for d in domains)

    outputs = [(LEAN_OUT, lean_text), (CPP_OUT, cpp_text)]
    if check_mode:
        mismatches = []
        for path, expected in outputs:
            if not path.is_file() or path.read_text(encoding="utf-8") != expected:
                mismatches.append(path.relative_to(REPO_ROOT).as_posix())
        if mismatches:
            print(
                f"gen_abi_constants: out-of-sync generated files: {mismatches} "
                f"(run scripts/run_python.sh formal/generator/gen_abi_constants.py --write)",
                file=sys.stderr,
            )
            return 1
        sdk_note = " + Windows SDK headers verified" if find_mingw_clangxx() else ""
        print(
            f"abi_constants check ok: {total_consts} constants across {len(domains)} domains synced"
            f"{sdk_note}"
        )
        return 0

    for path, content in outputs:
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(content, encoding="utf-8")
    sdk_note = " + Windows SDK headers verified" if find_mingw_clangxx() else ""
    print(
        f"abi_constants generated: {total_consts} constants across {len(domains)} domains "
        f"(AbiConstants.lean + abi_constants_check.generated.hpp{sdk_note})"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
