#!/usr/bin/env python3
"""Assemble a clean-room NotProton plugin package for dxca (Rosetta + ARM64/FEX).

Layout produced under --out:
  plugins/dxca.conf                 NotProton Steam Compatibility plugin & DXCA_* knobs
  variants/dxca-bridge.conf         Zero-collision runner variant (winedxca.so + winedxca.dll)
  dxca/bridge/{aarch64,x86_64}-unix/winedxca.so
  dxca/bridge/{i386,x86_64,aarch64}-windows/winedxca.dll   (Wine builtin DLL stamped)
  dxca/{core,wasapi,xaudio2,dmusic,xact,sapi}/{i386,x86_64}-windows/*.dll  (unstamped native PE)
  install-notproton.sh, README.txt, LICENSE, THIRD_PARTY_NOTICES.md, SHA256SUMS, manifest.json
"""

from __future__ import annotations

import argparse
import hashlib
import json
import os
import shutil
import subprocess
import sys
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
AUDIT_INSTALL_NAME = REPO_ROOT / "scripts" / "check" / "audit_winedxca_install_names.py"
WINE_BUILTIN_MAGIC = b"Wine builtin DLL"

# Frontend DLL groups matching plugins/dxca.conf stage/stage32 directories.
# Note: winedxca.dll stays exclusively in dxca/bridge/ as a Wine builtin DLL.
FRONTEND_GROUPS: dict[str, tuple[str, ...]] = {
    "core": (
        "avrt.dll",
        "dxcaasio.dll",
        "openal32.dll",
        "dsound.dll",
        "dsdmo.dll",
    ),
    "wasapi": ("mmdevapi.dll",),
    "xaudio2": (
        "xaudio2_0.dll",
        "xaudio2_1.dll",
        "xaudio2_2.dll",
        "xaudio2_3.dll",
        "xaudio2_4.dll",
        "xaudio2_5.dll",
        "xaudio2_6.dll",
        "xaudio2_7.dll",
        "xaudio2_8.dll",
        "xaudio2_9.dll",
        "xaudio2_9redist.dll",
        "x3daudio1_0.dll",
        "x3daudio1_1.dll",
        "x3daudio1_2.dll",
        "x3daudio1_3.dll",
        "x3daudio1_4.dll",
        "x3daudio1_5.dll",
        "x3daudio1_6.dll",
        "x3daudio1_7.dll",
        "xapofx1_0.dll",
        "xapofx1_1.dll",
        "xapofx1_2.dll",
        "xapofx1_3.dll",
        "xapofx1_4.dll",
        "xapofx1_5.dll",
    ),
    "dmusic": (
        "dmusic.dll",
        "dmime.dll",
        "dmloader.dll",
        "dmsynth.dll",
        "dmband.dll",
        "dmstyle.dll",
        "dmcompos.dll",
        "dmscript.dll",
    ),
    "xact": (
        "xactengine2_0.dll",
        "xactengine2_1.dll",
        "xactengine2_2.dll",
        "xactengine2_3.dll",
        "xactengine2_4.dll",
        "xactengine2_5.dll",
        "xactengine2_6.dll",
        "xactengine2_7.dll",
        "xactengine2_8.dll",
        "xactengine2_9.dll",
        "xactengine2_10.dll",
        "xactengine3_0.dll",
        "xactengine3_1.dll",
        "xactengine3_2.dll",
        "xactengine3_3.dll",
        "xactengine3_4.dll",
        "xactengine3_5.dll",
        "xactengine3_6.dll",
        "xactengine3_7.dll",
    ),
    "sapi": ("sapi.dll",),
}

DLL_BUILD_REL_PATHS: dict[str, Path] = {
    "winedxca.dll": Path("src/winedxca/pe/winedxca.dll"),
    "avrt.dll": Path("src/avrt/avrt.dll"),
    "dxcaasio.dll": Path("src/asio/dxcaasio.dll"),
    "openal32.dll": Path("src/openal/openal32.dll"),
    "dsound.dll": Path("src/dsound/dsound.dll"),
    "dsdmo.dll": Path("src/dsound/dsdmo.dll"),
    "mmdevapi.dll": Path("src/wasapi/mmdevapi.dll"),
    "sapi.dll": Path("src/sapi/sapi.dll"),
}
for _dll in FRONTEND_GROUPS["xaudio2"]:
    DLL_BUILD_REL_PATHS[_dll] = Path("src/xaudio2") / _dll
for _dll in FRONTEND_GROUPS["dmusic"]:
    DLL_BUILD_REL_PATHS[_dll] = Path("src/dmusic") / _dll
for _dll in FRONTEND_GROUPS["xact"]:
    DLL_BUILD_REL_PATHS[_dll] = Path("src/xact") / _dll


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        while chunk := f.read(65536):
            h.update(chunk)
    return h.hexdigest()


def strip_wine_builtin_stamp(src: Path, dst: Path) -> None:
    """Copy a PE DLL and clear any 'Wine builtin DLL' DOS stub marker at 0x40..0x60.

    NotProton stages plugin DLLs into prefix system32/syswow64 with WINEDLLOVERRIDES=...=n,b.
    Wine treats builtin-stamped DLLs inside system32/syswow64 as fake stubs and ignores them
    under =n, whereas unstamped frontend PE DLLs load natively and bridge into the builtin-stamped
    winedxca.dll + winedxca.so supplied by variants/dxca-bridge.conf.
    """
    raw = bytearray(src.read_bytes())
    if len(raw) >= 0x60 and raw[0:2] == b"MZ" and raw[0x40:0x50] == WINE_BUILTIN_MAGIC:
        raw[0x40:0x60] = b"\x00" * 32
    dst.parent.mkdir(parents=True, exist_ok=True)
    dst.write_bytes(raw)


def codesign_if_macho(path: Path) -> None:
    if not path.is_file() or shutil.which("codesign") is None:
        return
    head = path.read_bytes()[:4]
    if head in (
        b"\xcf\xfa\xed\xfe",
        b"\xce\xfa\xed\xfe",
        b"\xca\xfe\xba\xbe",
        b"\xbe\xba\xfe\xca",
        b"\xfe\xed\xfa\xcf",
        b"\xfe\xed\xfa\xce",
    ):
        subprocess.run(
            ["codesign", "--force", "--sign", "-", str(path)],
            capture_output=True,
            check=False,
        )


def resolve_dll_source(arch_dir: Path, dll_name: str, flat_layout: bool) -> Path:
    if flat_layout:
        return arch_dir / dll_name
    return arch_dir / DLL_BUILD_REL_PATHS[dll_name]


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", required=True, type=Path, help="Output NotProton plugin bundle directory")
    parser.add_argument(
        "--from-bundle",
        type=Path,
        default=None,
        help="Optional assembled dxca release bundle directory (uses unix/ and pe/ subdirs)",
    )
    parser.add_argument("--unix-arm64", type=Path, default=REPO_ROOT / "build-arm64-builtin")
    parser.add_argument("--unix-x64", type=Path, default=REPO_ROOT / "build-x86_64-builtin")
    parser.add_argument("--pe-x86", type=Path, default=REPO_ROOT / "build-win32-x86-builtin")
    parser.add_argument("--pe-x64", type=Path, default=REPO_ROOT / "build-win32-x64-builtin")
    parser.add_argument("--pe-arm64", type=Path, default=REPO_ROOT / "build-win32-arm64")
    parser.add_argument("--pe-arm64x", type=Path, default=REPO_ROOT / "build-win32-arm64x")
    parser.add_argument("--tarball", action="store_true", help="Also write <out>.tar.gz and .sha256")
    parser.add_argument("--zip", action="store_true", help="Also write <out>.zip and .sha256")
    parser.add_argument("--skip-install-name-audit", action="store_true")
    args = parser.parse_args(argv)

    out_dir = args.out.resolve()
    if out_dir.exists() and any(out_dir.iterdir()) and not (out_dir / "manifest.json").is_file():
        print(
            f"package_notproton.py: refusing to overwrite non-empty directory without manifest.json: {out_dir}",
            file=sys.stderr,
        )
        return 1

    flat_pe = args.from_bundle is not None
    if args.from_bundle is not None:
        b = args.from_bundle.resolve()
        unix_candidates = (
            ("aarch64-unix", b / "unix" / "aarch64-unix" / "winedxca.so"),
            ("x86_64-unix", b / "unix" / "x86_64-unix" / "winedxca.so"),
        )
        pe_candidates = {
            "i386-windows": b / "pe" / "i386-windows",
            "x86_64-windows": b / "pe" / "x86_64-windows",
            "aarch64-windows": b / "pe" / "aarch64-windows",
        }
    else:
        unix_candidates = (
            ("aarch64-unix", args.unix_arm64 / "src" / "winedxca" / "unix" / "winedxca.so"),
            ("x86_64-unix", args.unix_x64 / "src" / "winedxca" / "unix" / "winedxca.so"),
        )
        aarch64_pe_src = args.pe_arm64x if args.pe_arm64x.is_dir() else args.pe_arm64
        pe_candidates = {
            "i386-windows": args.pe_x86,
            "x86_64-windows": args.pe_x64,
            "aarch64-windows": aarch64_pe_src,
        }

    unix_sources: list[tuple[str, Path]] = []
    for arch_label, so_src in unix_candidates:
        if not so_src.is_file():
            continue
        if not args.skip_install_name_audit:
            proc = subprocess.run(
                [sys.executable, str(AUDIT_INSTALL_NAME), "--target", str(so_src)],
                text=True,
                capture_output=True,
                check=False,
            )
            if proc.returncode != 0:
                print(proc.stderr or proc.stdout, file=sys.stderr)
                return 1
        unix_sources.append((arch_label, so_src))

    if not unix_sources:
        print("package_notproton.py: no built winedxca.so found", file=sys.stderr)
        return 1

    bridge_pe_sources: list[tuple[str, Path]] = []
    for arch_label in ("i386-windows", "x86_64-windows", "aarch64-windows"):
        w_src = resolve_dll_source(pe_candidates[arch_label], "winedxca.dll", flat_pe)
        if w_src.is_file():
            bridge_pe_sources.append((arch_label, w_src))

    if not bridge_pe_sources:
        print("package_notproton.py: no built winedxca.dll found", file=sys.stderr)
        return 1

    required_core = ("openal32.dll", "dsound.dll")
    stage_pe_arches: list[tuple[str, Path]] = []
    for arch_label in ("i386-windows", "x86_64-windows"):
        arch_dir = pe_candidates[arch_label]
        if not arch_dir.is_dir():
            continue
        missing_req = [
            dll for dll in required_core if not resolve_dll_source(arch_dir, dll, flat_pe).is_file()
        ]
        if missing_req:
            print(
                f"package_notproton.py: {arch_label} ({arch_dir}) missing required core DLLs: {', '.join(missing_req)}",
                file=sys.stderr,
            )
            return 1
        stage_pe_arches.append((arch_label, arch_dir))

    if not stage_pe_arches:
        print(
            "package_notproton.py: need at least one of i386-windows or x86_64-windows frontend DLLs",
            file=sys.stderr,
        )
        return 1

    np_assets = REPO_ROOT / "packaging" / "notproton"
    for req_asset in ("dxca.conf", "dxca-bridge.conf", "install-notproton.sh", "README.txt"):
        if not (np_assets / req_asset).is_file():
            print(f"package_notproton.py: missing packaging asset {np_assets / req_asset}", file=sys.stderr)
            return 1

    if out_dir.exists():
        shutil.rmtree(out_dir)
    out_dir.mkdir(parents=True, exist_ok=True)

    staged_files: list[Path] = []
    arches_found: dict[str, list[str]] = {
        "unix": [],
        "bridge_pe": [],
        "stage_pe": [],
    }
    groups_found: list[str] = []

    # 1. Stage bridge variant (winedxca.so + builtin-stamped winedxca.dll).
    for arch_label, so_src in unix_sources:
        dst = out_dir / "dxca" / "bridge" / arch_label / "winedxca.so"
        dst.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(so_src, dst)
        codesign_if_macho(dst)
        staged_files.append(dst)
        arches_found["unix"].append(arch_label)

    for arch_label, w_src in bridge_pe_sources:
        dst = out_dir / "dxca" / "bridge" / arch_label / "winedxca.dll"
        dst.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(w_src, dst)
        staged_files.append(dst)
        arches_found["bridge_pe"].append(arch_label)

    # 2. Stage unstamped native PE frontend DLLs by NotProton plugin toggle group.
    for arch_label, _ in stage_pe_arches:
        arches_found["stage_pe"].append(arch_label)

    for group_name, dlls in FRONTEND_GROUPS.items():
        group_has_any = False
        for arch_label, arch_dir in stage_pe_arches:
            for dll_name in dlls:
                src = resolve_dll_source(arch_dir, dll_name, flat_pe)
                if not src.is_file():
                    continue
                dst = out_dir / "dxca" / group_name / arch_label / dll_name
                strip_wine_builtin_stamp(src, dst)
                staged_files.append(dst)
                group_has_any = True
        if group_has_any:
            groups_found.append(group_name)

    # 3. Copy NotProton .conf manifests, installer, README, and legal notices.
    static_copies = (
        (np_assets / "dxca.conf", out_dir / "plugins" / "dxca.conf", False),
        (np_assets / "dxca-bridge.conf", out_dir / "variants" / "dxca-bridge.conf", False),
        (np_assets / "install-notproton.sh", out_dir / "install-notproton.sh", True),
        (np_assets / "README.txt", out_dir / "README.txt", False),
        (REPO_ROOT / "LICENSE", out_dir / "LICENSE", False),
        (REPO_ROOT / "THIRD_PARTY_NOTICES.md", out_dir / "THIRD_PARTY_NOTICES.md", False),
    )
    for src, dst, executable in static_copies:
        if src.is_file():
            dst.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(src, dst)
            if executable:
                os.chmod(dst, 0o755)
            staged_files.append(dst)

    checksums = []
    manifest_files = {}
    for fpath in sorted(staged_files):
        rel = fpath.relative_to(out_dir).as_posix()
        digest = sha256_file(fpath)
        checksums.append(f"{digest}  {rel}")
        manifest_files[rel] = {"sha256": digest, "bytes": fpath.stat().st_size}

    (out_dir / "SHA256SUMS").write_text("\n".join(checksums) + "\n", encoding="utf-8")
    manifest = {
        "schema": 1,
        "kind": "notproton-plugin",
        "name": "dxca",
        "arches": arches_found,
        "groups": groups_found,
        "files": manifest_files,
    }
    (out_dir / "manifest.json").write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")

    if args.tarball:
        archive = Path(
            shutil.make_archive(str(out_dir), "gztar", root_dir=str(out_dir.parent), base_dir=out_dir.name)
        )
        (archive.parent / f"{archive.name}.sha256").write_text(
            f"{sha256_file(archive)}  {archive.name}\n", encoding="utf-8"
        )
        print(f"[package-notproton] wrote tarball {archive}")

    if args.zip:
        archive = Path(
            shutil.make_archive(str(out_dir), "zip", root_dir=str(out_dir.parent), base_dir=out_dir.name)
        )
        (archive.parent / f"{archive.name}.sha256").write_text(
            f"{sha256_file(archive)}  {archive.name}\n", encoding="utf-8"
        )
        print(f"[package-notproton] wrote zip {archive}")

    print(
        f"[package-notproton] assembled {len(manifest_files)} file(s) "
        f"(unix={arches_found['unix']}, bridge_pe={arches_found['bridge_pe']}, "
        f"stage_pe={arches_found['stage_pe']}, groups={groups_found}) -> {out_dir}"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
