#!/usr/bin/env python3
"""Thin verification orchestration facade for dxca (reads formal/MANIFEST.toml).

Subcommands:
  matrix     Print the 13-domain formal obligation & proof matrix from formal/MANIFEST.toml.
  impact     Report impacted formal domains, Lean modules, and TLA+ models for changed files.
  prove      Delegate to formal/prove.py (--lean / --tla / --tla-inventory / --codegen-check / --strict).
  sanitizer  Build and run native C++ tests under ASan+UBSan (build-asan/, halt_on_error=1).
  all        Run the complete formal + tri-oracle + binding + differential + hunting verification pipeline.
"""

from __future__ import annotations

import argparse
import json
import os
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


def run_cmd(label: str, cmd: list[str], extra_env: dict[str, str] | None = None) -> int:
    print(f"[verify] {label}: {' '.join(cmd)}", flush=True)
    env = None
    if extra_env:
        env = os.environ.copy()
        env.update(extra_env)
    return subprocess.run(cmd, cwd=REPO_ROOT, env=env, check=False).returncode


def cmd_sanitizer(build_dir: str = "build-asan") -> int:
    san_dir = REPO_ROOT / build_dir
    if not (san_dir / "build.ninja").is_file():
        rc = run_cmd(
            "asan-ubsan-setup",
            [
                "meson",
                "setup",
                build_dir,
                "-Db_sanitize=address,undefined",
                "-Dbuildtype=debugoptimized",
                "-Db_lundef=false",
            ],
        )
        if rc != 0:
            return rc
    else:
        proc = subprocess.run(
            ["meson", "introspect", "--buildoptions", build_dir],
            cwd=REPO_ROOT,
            text=True,
            capture_output=True,
            check=False,
        )
        if proc.returncode != 0:
            print(
                f"[verify] ERROR: meson introspect --buildoptions {build_dir} failed "
                f"(rc={proc.returncode}): {proc.stderr.strip()}",
                file=sys.stderr,
            )
            return 1
        try:
            opts = {o.get("name"): o.get("value") for o in json.loads(proc.stdout)}
        except (json.JSONDecodeError, TypeError, AttributeError) as exc:
            print(f"[verify] ERROR: malformed meson introspect output for {build_dir}: {exc}", file=sys.stderr)
            return 1
        san_val = opts.get("b_sanitize")
        san_set = set(san_val) if isinstance(san_val, list) else set(str(san_val or "").split(","))
        if san_set != {"address", "undefined"}:
            print(
                f"[verify] ERROR: {build_dir} has b_sanitize={san_val!r}, "
                "expected address+undefined",
                file=sys.stderr,
            )
            return 1
    rc = run_cmd("asan-ubsan-compile", ["meson", "compile", "-C", build_dir])
    if rc != 0:
        return rc
    san_env = {
        "ASAN_OPTIONS": "detect_leaks=0:halt_on_error=1:abort_on_error=1",
        "UBSAN_OPTIONS": "print_stacktrace=1:halt_on_error=1",
    }
    rc = run_cmd(
        "asan-ubsan-test",
        ["meson", "test", "-C", build_dir, "--no-suite", "audits", "--print-errorlogs"],
        extra_env=san_env,
    )
    if rc != 0:
        return rc
    return run_cmd(
        "asan-ubsan-runtime-hunt",
        ["meson", "test", "-C", build_dir, "dxca-test-hunt-temporal", "--print-errorlogs"],
        extra_env=san_env,
    )


def cmd_all(
    manifest: dict,
    strict: bool,
    skip_meson: bool,
    live_tla: bool = False,
    asan: bool = False,
) -> int:
    py = str(REPO_ROOT / "scripts" / "run_python.sh")
    if not live_tla:
        print(
            "[verify] NOTE: live TLC model checking skipped (pass --live-tla to run full TLC); "
            "running inventory+table + offline tri-oracle replay",
            flush=True,
        )
    tla_step = (
        (
            "tla-live-tlc",
            ["bash", "scripts/check/verify_tla.sh"] + (["--strict"] if strict else []),
            None,
        )
        if live_tla
        else ("tla-inventory+table", ["bash", "scripts/check/verify_tla.sh", "--inventory-only"], None)
    )
    tri_oracle_args = [py, manifest["verification"]["tri_oracle_script"]]
    if not live_tla:
        tri_oracle_args.append("--offline-traces")
    tri_oracle_args += ["--strict"] if strict else ["--allow-missing-lib", "--allow-missing-lean"]
    steps: list[tuple[str, list[str], dict[str, str] | None]] = [
        (
            "formal/prove (lean+codegen)",
            [py, "formal/prove.py", "--lean"] + (["--strict"] if strict else []),
            None,
        ),
        tla_step,
        ("formal-binding-audit", [py, manifest["verification"]["binding_audit_script"]], None),
        ("tri-oracle-replay", tri_oracle_args, None),
        ("specs-hygiene", [py, "scripts/check/audit_specs_hygiene.py", "--strict-gaps"], None),
    ]
    if not skip_meson:
        if not (REPO_ROOT / "build" / "build.ninja").is_file():
            if strict:
                print(
                    "[verify] ERROR: build/build.ninja missing under --strict (pass --skip-meson to opt out)",
                    file=sys.stderr,
                )
                return 1
        else:
            steps.append(
                (
                    "meson-verification-suite",
                    [
                        "meson",
                        "test",
                        "-C",
                        "build",
                        "dxca-pe-boundary-audit",
                        "dxca-pe-exports-audit",
                        "dxca-rt-symbols-audit",
                        "dxca-static-safety-gates-spec",
                        "dxca-core-lean-differential-spec",
                        "dxca-dsp-differential-spec",
                        "dxca-semantic-lowering-spec",
                        "dxca-domain-stateful-pbt-spec",
                        "dxca-parser-adversarial-spec",
                        "dxca-frontends-prop-spec",
                        "dxca-test-hunt-temporal",
                        "dxca-test-hunt-ephyra",
                        "--print-errorlogs",
                    ],
                    {"DXCA_VERIFY_STRICT": "1"} if strict else None,
                )
            )
    for label, cmd, extra_env in steps:
        rc = run_cmd(label, cmd, extra_env=extra_env)
        if rc != 0:
            return rc
    if asan:
        rc = cmd_sanitizer()
        if rc != 0:
            return rc
    if live_tla:
        print("[verify] ALL PASS (live TLC verified)")
    else:
        print("[verify] PASS (live TLC skipped; pass --live-tla for full model checking)")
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

    p_san = sub.add_parser("sanitizer", help="Build and run native C++ tests under ASan+UBSan")
    p_san.add_argument("--build-dir", default="build-asan", help="Sanitizer build directory (default: build-asan)")

    p_all = sub.add_parser("all", help="Run full formal + tri-oracle + binding + hunt verification")
    p_all.add_argument("--strict", action="store_true")
    p_all.add_argument("--skip-meson", action="store_true")
    p_all.add_argument("--live-tla", action="store_true", help="Run live TLC model checking and counterexample replay")
    p_all.add_argument("--asan", action="store_true", help="Also run native C++ test suite under ASan+UBSan (build-asan/)")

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
    if args.cmd == "sanitizer":
        return cmd_sanitizer(build_dir=args.build_dir)
    if args.cmd == "all":
        return cmd_all(
            manifest,
            strict=args.strict,
            skip_meson=args.skip_meson,
            live_tla=args.live_tla,
            asan=args.asan,
        )
    return 2


if __name__ == "__main__":
    raise SystemExit(main())
