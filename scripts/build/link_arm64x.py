#!/usr/bin/env python3
# SPDX-License-Identifier: LGPL-2.1-or-later
"""Links matching ARM64 and ARM64EC PE DLL builds into hybrid ARM64X (0xA64E) DLLs."""

from __future__ import annotations

import argparse
from concurrent.futures import ThreadPoolExecutor
import os
from pathlib import Path
import re
import shlex
import shutil
import struct
import subprocess
import sys

REPO_ROOT = Path(__file__).resolve().parents[2]
BUILTIN_SIG = b"Wine builtin DLL\x00" + b"\x00" * 15  # 32 bytes at DOS stub offset 0x40
DEFAULT_WINEBUILD = Path(
    os.environ.get(
        "WINEBUILD",
        str(Path.home() / "workspaces" / "wine-build-wow64" / "tools" / "winebuild" / "winebuild"),
    )
)

LINK_LINE_RE = re.compile(r"^build (src/[^\s:]+\.dll):\s+(?:c|cpp)_LINKER\s+(.+)$")


def parse_ninja_dlls(ninja_path: Path) -> dict[str, dict[str, object]]:
    """Extracts DLL link rules (objects, .def, internal .dll.a, and -l libs) from build.ninja."""
    lines = ninja_path.read_text(encoding="utf-8", errors="replace").splitlines()
    targets: dict[str, dict[str, object]] = {}
    i = 0
    while i < len(lines):
        m = LINK_LINE_RE.match(lines[i])
        if not m:
            i += 1
            continue
        rel_dll = m.group(1)
        rhs = m.group(2)
        inputs_part = rhs.split("|", 1)[0].strip()
        objs = [tok for tok in shlex.split(inputs_part) if tok.endswith(".obj") or tok.endswith(".o")]

        link_args: list[str] = []
        j = i + 1
        while j < len(lines) and (lines[j].startswith("  ") or lines[j].startswith(" ")):
            stripped = lines[j].strip()
            if stripped.startswith("LINK_ARGS ="):
                link_args = shlex.split(stripped.split("=", 1)[1].strip())
                break
            j += 1

        def_file: str | None = None
        internal_libs: list[str] = []
        sys_libs: list[str] = []
        subsystem = "console"
        for tok in link_args:
            if tok.startswith("-Wl,--out-implib="):
                continue
            if tok.startswith("-Wl,--subsystem,"):
                subsystem = tok.split(",", 2)[-1]
                continue
            if tok.endswith(".def"):
                def_file = tok
            elif tok.endswith(".a") and not tok.startswith("-"):
                internal_libs.append(tok)
            elif tok.startswith("-l"):
                sys_libs.append(tok[2:])

        targets[rel_dll] = {
            "objs": objs,
            "def_file": def_file,
            "internal_libs": internal_libs,
            "sys_libs": sys_libs,
            "subsystem": subsystem,
        }
        i = j + 1
    return targets


def detect_llvm_mingw(explicit: Path | None) -> Path:
    if explicit is not None:
        return explicit.resolve()
    env_dir = os.environ.get("LLVM_MINGW_DIR")
    if env_dir:
        return Path(env_dir).resolve()
    candidates = [
        Path.home() / "opt" / "llvm-mingw",
        Path("/opt/llvm-mingw"),
    ]
    for cand in candidates:
        if (cand / "bin" / "lld-link").is_file():
            return cand.resolve()
    which = shutil.which("lld-link")
    if which:
        return Path(which).resolve().parents[1]
    raise FileNotFoundError("Could not locate llvm-mingw toolchain with bin/lld-link")


def find_clang_rt_builtins(llvm_mingw: Path) -> Path:
    matches = sorted((llvm_mingw / "lib" / "clang").glob("*/lib/windows/libclang_rt.builtins-aarch64.a"))
    if not matches:
        raise FileNotFoundError(f"Could not find libclang_rt.builtins-aarch64.a under {llvm_mingw}")
    return matches[-1]


def stamp_wine_builtin(dll_path: Path, winebuild: Path | None) -> None:
    if winebuild is not None and winebuild.is_file():
        res = subprocess.run([str(winebuild), "--builtin", str(dll_path)], capture_output=True)
        if res.returncode == 0:
            data = dll_path.read_bytes()
            if len(data) >= 0x64 and data[0x40:0x60] == BUILTIN_SIG:
                return

    buf = bytearray(dll_path.read_bytes())
    if len(buf) < 0x80 or buf[:2] != b"MZ":
        raise RuntimeError(f"{dll_path}: invalid PE DOS header")
    e_lfanew = struct.unpack_from("<I", buf, 0x3C)[0]
    if e_lfanew < 0x60 or e_lfanew > len(buf) - 4:
        raise RuntimeError(f"{dll_path}: e_lfanew={hex(e_lfanew)} too small for Wine builtin stub")
    if buf[e_lfanew : e_lfanew + 4] != b"PE\x00\x00":
        raise RuntimeError(f"{dll_path}: missing PE signature at {hex(e_lfanew)}")
    buf[0x40:0x60] = BUILTIN_SIG
    dll_path.write_bytes(bytes(buf))


def verify_arm64x_dll(dll_path: Path, llvm_mingw: Path, expect_builtin: bool) -> None:
    data = dll_path.read_bytes()
    e_lfanew = struct.unpack_from("<I", data, 0x3C)[0]
    if data[e_lfanew : e_lfanew + 4] != b"PE\x00\x00":
        raise RuntimeError(f"{dll_path}: missing PE signature")
    raw_machine = struct.unpack_from("<H", data, e_lfanew + 4)[0]
    if raw_machine not in (0xAA64, 0xA64E):
        raise RuntimeError(f"{dll_path}: unexpected PE machine {hex(raw_machine)}")
    if expect_builtin and (len(data) < 0x64 or data[0x40:0x60] != BUILTIN_SIG):
        raise RuntimeError(f"{dll_path}: missing exact 32-byte 'Wine builtin DLL' signature at 0x40..0x60")
    readobj = llvm_mingw / "bin" / "llvm-readobj"
    if not readobj.is_file():
        raise RuntimeError(f"{dll_path}: required verification tool not found: {readobj}")
    hdr = subprocess.run([str(readobj), "--file-headers", str(dll_path)], capture_output=True, text=True)
    if hdr.returncode != 0 or "IMAGE_FILE_MACHINE_ARM64X" not in hdr.stdout or "IMAGE_FILE_MACHINE_ARM64EC" not in hdr.stdout:
        raise RuntimeError(f"{dll_path}: missing hybrid ARM64X/ARM64EC header view:\n{hdr.stdout}\n{hdr.stderr}")


def link_one(
    rel_dll: str,
    spec_arm64: dict[str, object],
    spec_ec: dict[str, object],
    arm64_dir: Path,
    arm64ec_dir: Path,
    out_dir: Path,
    llvm_mingw: Path,
    builtins_a: Path,
    winebuild: Path | None,
    apply_builtin: bool,
) -> str:
    lld_link = llvm_mingw / "bin" / "lld-link"
    a64_lib = llvm_mingw / "aarch64-w64-mingw32" / "lib"
    ec_lib = llvm_mingw / "arm64ec-w64-mingw32" / "lib"

    out_dll = out_dir / rel_dll
    out_dll.parent.mkdir(parents=True, exist_ok=True)
    stem = out_dll.with_suffix("")
    tmp_lib = stem.with_suffix(".arm64x_tmp.lib")
    tmp_exp = stem.with_suffix(".arm64x_tmp.exp")

    cmd: list[str] = [
        str(lld_link),
        "/machine:arm64x",
        "/dll",
        f"/subsystem:{spec_arm64['subsystem']}",
        "/lldmingw",
        "/noimplib",
        f"/out:{out_dll}",
    ]

    def_rel = spec_arm64["def_file"]
    if def_rel:
        def_path = (arm64_dir / str(def_rel)).resolve()
        ec_def_rel = spec_ec.get("def_file") or def_rel
        ec_def_path = (arm64ec_dir / str(ec_def_rel)).resolve()
        cmd.append(f"/def:{ec_def_path}")
        cmd.append(f"/defarm64native:{def_path}")

    def append_arch_inputs(base_dir: Path, lib_dir: Path, spec: dict[str, object]) -> None:
        cmd.extend([str(lib_dir / "dllcrt2.o"), str(lib_dir / "crtbegin.o")])
        for obj in spec["objs"]:  # type: ignore[attr-defined]
            cmd.append(str((base_dir / obj).resolve()))
        for int_lib in spec["internal_libs"]:  # type: ignore[attr-defined]
            cmd.append(str((base_dir / int_lib).resolve()))
        cmd.extend([
            str(lib_dir / "libc++.a"),
            str(lib_dir / "libmingw32.a"),
            str(builtins_a),
            str(lib_dir / "libunwind.a"),
            str(lib_dir / "libmoldname.a"),
            str(lib_dir / "libmingwex.a"),
            str(lib_dir / "libmsvcrt.a"),
        ])
        seen_sys = {"msvcrt", "mingw32", "mingwex", "moldname", "unwind", "c++"}
        for s in list(spec["sys_libs"]) + ["advapi32", "shell32", "user32", "kernel32", "ole32", "ntdll"]:  # type: ignore[arg-type]
            if s in seen_sys:
                continue
            seen_sys.add(s)
            cand = lib_dir / f"lib{s}.a"
            if cand.is_file():
                cmd.append(str(cand))
        cmd.append(str(lib_dir / "crtend.o"))

    append_arch_inputs(arm64_dir, a64_lib, spec_arm64)
    append_arch_inputs(arm64ec_dir, ec_lib, spec_ec)

    res = subprocess.run(cmd, capture_output=True, text=True)
    for stray in (out_dll.with_suffix(".lib"), out_dll.with_suffix(".exp"), tmp_lib, tmp_exp):
        if stray.exists():
            stray.unlink()
    if res.returncode != 0:
        raise RuntimeError(f"lld-link failed for {rel_dll}:\n{res.stdout}\n{res.stderr}")

    if apply_builtin:
        stamp_wine_builtin(out_dll, winebuild)
    verify_arm64x_dll(out_dll, llvm_mingw=llvm_mingw, expect_builtin=apply_builtin)
    return rel_dll


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--arm64-dir", type=Path, default=REPO_ROOT / "build-win32-arm64")
    parser.add_argument("--arm64ec-dir", type=Path, default=REPO_ROOT / "build-win32-arm64ec")
    parser.add_argument("--out-dir", type=Path, default=REPO_ROOT / "build-win32-arm64x")
    parser.add_argument("--llvm-mingw", type=Path)
    parser.add_argument("--winebuild", type=Path)
    parser.add_argument("--no-builtin", action="store_true", help="Skip Wine builtin DOS stub stamp")
    parser.add_argument("--only", action="append", default=[], help="Link only matching DLL basename(s)")
    parser.add_argument("--jobs", type=int, default=min(8, os.cpu_count() or 4))
    args = parser.parse_args(argv)

    arm64_dir = args.arm64_dir.resolve()
    arm64ec_dir = args.arm64ec_dir.resolve()
    out_dir = args.out_dir.resolve()
    llvm_mingw = detect_llvm_mingw(args.llvm_mingw)
    builtins_a = find_clang_rt_builtins(llvm_mingw)

    wb: Path | None = None
    if args.winebuild is not None:
        wb = args.winebuild.resolve()
    elif DEFAULT_WINEBUILD.is_file():
        wb = DEFAULT_WINEBUILD

    arm64_targets = parse_ninja_dlls(arm64_dir / "build.ninja")
    ec_targets = parse_ninja_dlls(arm64ec_dir / "build.ninja")
    arm64_only = sorted(set(arm64_targets) - set(ec_targets))
    ec_only = sorted(set(ec_targets) - set(arm64_targets))
    if not args.only and (arm64_only or ec_only):
        print(
            f"link_arm64x.py: target set mismatch (arm64-only={arm64_only}, arm64ec-only={ec_only})",
            file=sys.stderr,
        )
        return 1
    common = sorted(set(arm64_targets) & set(ec_targets))
    if args.only:
        only_set = {x.lower() for x in args.only}
        common = [r for r in common if Path(r).name.lower() in only_set or r.lower() in only_set]
    if not common:
        print("link_arm64x.py: no matching ARM64/ARM64EC DLL targets found", file=sys.stderr)
        return 1

    out_dir.mkdir(parents=True, exist_ok=True)
    with ThreadPoolExecutor(max_workers=max(1, args.jobs)) as pool:
        futs = [
            pool.submit(
                link_one,
                rel,
                arm64_targets[rel],
                ec_targets[rel],
                arm64_dir,
                arm64ec_dir,
                out_dir,
                llvm_mingw,
                builtins_a,
                wb,
                not args.no_builtin,
            )
            for rel in common
        ]
        linked = [f.result() for f in futs]

    print(f"[link-arm64x] linked {len(linked)} ARM64X DLL(s) -> {out_dir}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
