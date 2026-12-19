#!/usr/bin/env python3
"""Thin verification orchestration facade for dxca (reads formal/MANIFEST.toml).

Subcommands:
  matrix   Print the 13-domain formal obligation & proof matrix from formal/MANIFEST.toml.
  impact   Report impacted formal domains, Lean modules, and TLA+ models for changed files.
  prove    Delegate to formal/prove.py (--lean / --tla / --tla-inventory / --codegen-check / --strict).
  all      Run the complete formal + tri-oracle + binding + differential + hunting verification pipeline.
"""

from __future__ import annotations

import argparse
import subprocess
import sys
import tomllib
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
MANIFEST_PATH = REPO_ROOT / "formal" / "MANIFEST.toml"


def load_manifest() -> dict:
    return tomllib.loads(MANIFEST_PATH.read_text(encoding="utf-8"))


def cmd_matrix(manifest: dict) -> int:
    print(f"{'Domain':<15} {'Prefix':<10} {'Lean Modules':<52} {'TLA+ Models'}")
    print("-" * 105)
    for dom in manifest.get("domain", []):
        lean = ", ".join(dom.get("lean_modules", [])) or "-"
        tla = ", ".join(dom.get("tla_models", [])) or "-"
        print(f"{dom['name']:<15} {dom['prefix']:<10} {lean:<52} {tla}")
    print(
        f"\nTotals: {len(manifest['lean']['modules'])} Lean modules, "
        f"{len(manifest['lean']['generated_headers'])} generated headers, "
        f"{len(manifest['tla']['safety_models'])} TLA+ safety models / "
        f"{len(manifest['tla']['safety_models']) + len(manifest['tla']['progress_configs']) + manifest['tla']['counterexample_count']} configs"
    )
    return 0


def git_changed_files(base_ref: str) -> list[str]:
    proc = subprocess.run(
        ["git", "diff", "--name-only", base_ref],
        cwd=REPO_ROOT,
        text=True,
        capture_output=True,
        check=False,
    )
    files = [ln.strip() for ln in proc.stdout.splitlines() if ln.strip()]
    proc_u = subprocess.run(
        ["git", "ls-files", "--others", "--exclude-standard"],
        cwd=REPO_ROOT,
        text=True,
        capture_output=True,
        check=False,
    )
    files.extend(ln.strip() for ln in proc_u.stdout.splitlines() if ln.strip())
    return sorted(set(files))


def cmd_impact(manifest: dict, files: list[str]) -> int:
    impacted: list[dict] = []
    for dom in manifest.get("domain", []):
        prefixes = dom.get("paths", []) + [dom["spec"]]
        if any(any(f == p or f.startswith(p) for p in prefixes) for f in files):
            impacted.append(dom)
    if not impacted:
        print("verify/impact: no formal domains directly impacted")
        return 0
    lean_mods = sorted({m for d in impacted for m in d.get("lean_modules", [])})
    tla_mdls = sorted({m for d in impacted for m in d.get("tla_models", [])})
    print("Impacted domains:", ", ".join(d["name"] for d in impacted))
    print("Lean modules:    ", ", ".join(lean_mods) or "-")
    print("TLA+ models:     ", ", ".join(tla_mdls) or "-")
    return 0


def run_cmd(label: str, cmd: list[str]) -> int:
    print(f"[verify] {label}: {' '.join(cmd)}", flush=True)
    return subprocess.run(cmd, cwd=REPO_ROOT, check=False).returncode


def cmd_all(manifest: dict, strict: bool, skip_meson: bool) -> int:
    py = str(REPO_ROOT / "scripts" / "run_python.sh")
    steps: list[tuple[str, list[str]]] = [
        ("formal/prove (lean+codegen)", [py, "formal/prove.py", "--lean"] + (["--strict"] if strict else [])),
        ("tla-inventory+table", ["bash", "scripts/check/verify_tla.sh", "--inventory-only"]),
        ("formal-binding-audit", [py, manifest["verification"]["binding_audit_script"]]),
        (
            "tri-oracle-replay",
            [py, manifest["verification"]["tri_oracle_script"], "--offline-traces"]
            + (["--strict"] if strict else ["--allow-missing-lib", "--allow-missing-lean"]),
        ),
        ("specs-hygiene", [py, "scripts/check/audit_specs_hygiene.py", "--strict-gaps"]),
    ]
    if not skip_meson and (REPO_ROOT / "build" / "build.ninja").is_file():
        steps.append(
            (
                "meson-verification-suite",
                [
                    "meson",
                    "test",
                    "-C",
                    "build",
                    "dxca-core-lean-differential-spec",
                    "dxca-test-hunt-temporal",
                    "dxca-test-hunt-ephyra",
                    "--print-errorlogs",
                ],
            )
        )
    for label, cmd in steps:
        rc = run_cmd(label, cmd)
        if rc != 0:
            return rc
    print("[verify] ALL PASS")
    return 0


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest="cmd", required=True)

    sub.add_parser("matrix", help="Print formal obligation and proof matrix")

    p_imp = sub.add_parser("impact", help="Show formal domains impacted by changed files")
    p_imp.add_argument("--base", default="HEAD", help="Git ref to diff against (default: HEAD)")
    p_imp.add_argument("files", nargs="*", help="Explicit repo-relative file paths")

    p_prove = sub.add_parser("prove", help="Delegate to formal/prove.py")
    p_prove.add_argument("--lean", action="store_true")
    p_prove.add_argument("--tla", action="store_true")
    p_prove.add_argument("--tla-inventory", action="store_true")
    p_prove.add_argument("--codegen-check", action="store_true")
    p_prove.add_argument("--strict", action="store_true")

    p_all = sub.add_parser("all", help="Run full formal + tri-oracle + binding + hunt verification")
    p_all.add_argument("--strict", action="store_true")
    p_all.add_argument("--skip-meson", action="store_true")

    args = parser.parse_args(argv)
    manifest = load_manifest()

    if args.cmd == "matrix":
        return cmd_matrix(manifest)
    if args.cmd == "impact":
        files = args.files if args.files else git_changed_files(args.base)
        return cmd_impact(manifest, files)
    if args.cmd == "prove":
        py = str(REPO_ROOT / "scripts" / "run_python.sh")
        cmd = [py, "formal/prove.py"]
        for flag in ("lean", "tla", "tla_inventory", "codegen_check", "strict"):
            if getattr(args, flag):
                cmd.append("--" + flag.replace("_", "-"))
        return run_cmd("prove", cmd)
    if args.cmd == "all":
        return cmd_all(manifest, strict=args.strict, skip_meson=args.skip_meson)
    return 2


if __name__ == "__main__":
    raise SystemExit(main())
