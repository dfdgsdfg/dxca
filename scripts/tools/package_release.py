#!/usr/bin/env python3
"""Assemble a clean-room multi-arch dxca release bundle with install_name verification and SHA256SUMS."""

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
STAMP_WINE_BUILTIN = REPO_ROOT / "scripts" / "tools" / "stamp_wine_builtin.py"

DLL_REL_PATHS = {
    "winedxca.dll": Path("src/winedxca/pe/winedxca.dll"),
    "avrt.dll": Path("src/avrt/avrt.dll"),
    "dxcaasio.dll": Path("src/asio/dxcaasio.dll"),
    "openal32.dll": Path("src/openal/openal32.dll"),
    "dsound.dll": Path("src/dsound/dsound.dll"),
    "dsdmo.dll": Path("src/dsound/dsdmo.dll"),
    "mmdevapi.dll": Path("src/wasapi/mmdevapi.dll"),
    "sapi.dll": Path("src/sapi/sapi.dll"),
    "xaudio2_0.dll": Path("src/xaudio2/xaudio2_0.dll"),
    "xaudio2_1.dll": Path("src/xaudio2/xaudio2_1.dll"),
    "xaudio2_2.dll": Path("src/xaudio2/xaudio2_2.dll"),
    "xaudio2_3.dll": Path("src/xaudio2/xaudio2_3.dll"),
    "xaudio2_4.dll": Path("src/xaudio2/xaudio2_4.dll"),
    "xaudio2_5.dll": Path("src/xaudio2/xaudio2_5.dll"),
    "xaudio2_6.dll": Path("src/xaudio2/xaudio2_6.dll"),
    "xaudio2_7.dll": Path("src/xaudio2/xaudio2_7.dll"),
    "xaudio2_8.dll": Path("src/xaudio2/xaudio2_8.dll"),
    "xaudio2_9.dll": Path("src/xaudio2/xaudio2_9.dll"),
    "xaudio2_9redist.dll": Path("src/xaudio2/xaudio2_9redist.dll"),
    "x3daudio1_0.dll": Path("src/xaudio2/x3daudio1_0.dll"),
    "x3daudio1_1.dll": Path("src/xaudio2/x3daudio1_1.dll"),
    "x3daudio1_2.dll": Path("src/xaudio2/x3daudio1_2.dll"),
    "x3daudio1_3.dll": Path("src/xaudio2/x3daudio1_3.dll"),
    "x3daudio1_4.dll": Path("src/xaudio2/x3daudio1_4.dll"),
    "x3daudio1_5.dll": Path("src/xaudio2/x3daudio1_5.dll"),
    "x3daudio1_6.dll": Path("src/xaudio2/x3daudio1_6.dll"),
    "x3daudio1_7.dll": Path("src/xaudio2/x3daudio1_7.dll"),
    "xapofx1_0.dll": Path("src/xaudio2/xapofx1_0.dll"),
    "xapofx1_1.dll": Path("src/xaudio2/xapofx1_1.dll"),
    "xapofx1_2.dll": Path("src/xaudio2/xapofx1_2.dll"),
    "xapofx1_3.dll": Path("src/xaudio2/xapofx1_3.dll"),
    "xapofx1_4.dll": Path("src/xaudio2/xapofx1_4.dll"),
    "xapofx1_5.dll": Path("src/xaudio2/xapofx1_5.dll"),
    "dmusic.dll": Path("src/dmusic/dmusic.dll"),
    "dmime.dll": Path("src/dmusic/dmime.dll"),
    "dmloader.dll": Path("src/dmusic/dmloader.dll"),
    "dmsynth.dll": Path("src/dmusic/dmsynth.dll"),
    "dmband.dll": Path("src/dmusic/dmband.dll"),
    "dmstyle.dll": Path("src/dmusic/dmstyle.dll"),
    "dmcompos.dll": Path("src/dmusic/dmcompos.dll"),
    "dmscript.dll": Path("src/dmusic/dmscript.dll"),
    "xactengine2_0.dll": Path("src/xact/xactengine2_0.dll"),
    "xactengine2_1.dll": Path("src/xact/xactengine2_1.dll"),
    "xactengine2_2.dll": Path("src/xact/xactengine2_2.dll"),
    "xactengine2_3.dll": Path("src/xact/xactengine2_3.dll"),
    "xactengine2_4.dll": Path("src/xact/xactengine2_4.dll"),
    "xactengine2_5.dll": Path("src/xact/xactengine2_5.dll"),
    "xactengine2_6.dll": Path("src/xact/xactengine2_6.dll"),
    "xactengine2_7.dll": Path("src/xact/xactengine2_7.dll"),
    "xactengine2_8.dll": Path("src/xact/xactengine2_8.dll"),
    "xactengine2_9.dll": Path("src/xact/xactengine2_9.dll"),
    "xactengine2_10.dll": Path("src/xact/xactengine2_10.dll"),
    "xactengine3_0.dll": Path("src/xact/xactengine3_0.dll"),
    "xactengine3_1.dll": Path("src/xact/xactengine3_1.dll"),
    "xactengine3_2.dll": Path("src/xact/xactengine3_2.dll"),
    "xactengine3_3.dll": Path("src/xact/xactengine3_3.dll"),
    "xactengine3_4.dll": Path("src/xact/xactengine3_4.dll"),
    "xactengine3_5.dll": Path("src/xact/xactengine3_5.dll"),
    "xactengine3_6.dll": Path("src/xact/xactengine3_6.dll"),
    "xactengine3_7.dll": Path("src/xact/xactengine3_7.dll"),
}


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        while chunk := f.read(65536):
            h.update(chunk)
    return h.hexdigest()


def copy_if_present(src: Path, dst: Path) -> bool:
    if not src.is_file():
        return False
    dst.parent.mkdir(parents=True, exist_ok=True)
    shutil.copy2(src, dst)
    return True


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", required=True, type=Path, help="Output bundle directory")
    parser.add_argument("--unix-arm64", type=Path, default=REPO_ROOT / "build-arm64-builtin")
    parser.add_argument("--unix-x64", type=Path, default=REPO_ROOT / "build-x86_64-builtin")
    parser.add_argument("--pe-x86", type=Path, default=REPO_ROOT / "build-win32-x86-builtin")
    parser.add_argument("--pe-x64", type=Path, default=REPO_ROOT / "build-win32-x64-builtin")
    parser.add_argument("--pe-arm64ec", type=Path, default=REPO_ROOT / "build-win32-arm64ec")
    parser.add_argument("--pe-arm64", type=Path, default=REPO_ROOT / "build-win32-arm64")
    parser.add_argument("--pe-arm64x", type=Path, default=REPO_ROOT / "build-win32-arm64x")
    parser.add_argument("--tarball", action="store_true", help="Also write <out>.tar.gz")
    parser.add_argument("--skip-install-name-audit", action="store_true")
    parser.add_argument("--skip-builtin-audit", action="store_true")
    args = parser.parse_args(argv)

    out_dir = args.out.resolve()
    if out_dir.exists() and any(out_dir.iterdir()) and not (out_dir / "manifest.json").is_file():
        print(
            f"package_release.py: refusing to overwrite non-empty directory without manifest.json: {out_dir}",
            file=sys.stderr,
        )
        return 1

    unix_sources: list[tuple[str, Path]] = []
    for arch_label, build_dir in (("aarch64-unix", args.unix_arm64), ("x86_64-unix", args.unix_x64)):
        so_src = build_dir / "src" / "winedxca" / "unix" / "winedxca.so"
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
        print("package_release.py: no built winedxca.so found in unix build dirs", file=sys.stderr)
        return 1

    aarch64_pe_src = args.pe_arm64x if args.pe_arm64x.is_dir() else args.pe_arm64
    pe_sources = (
        ("i386-windows", args.pe_x86),
        ("x86_64-windows", args.pe_x64),
        ("arm64ec-windows", args.pe_arm64ec),
        ("aarch64-windows", aarch64_pe_src),
    )
    required_pe_dlls = ("winedxca.dll", "openal32.dll", "dsound.dll")
    validated_pe: list[tuple[str, Path]] = []
    for arch_label, build_dir in pe_sources:
        present = [dll for dll, rel in DLL_REL_PATHS.items() if (build_dir / rel).is_file()]
        if not present:
            continue
        missing_req = [dll for dll in required_pe_dlls if dll not in present]
        if missing_req:
            print(
                f"package_release.py: {arch_label} ({build_dir}) missing required DLLs: {', '.join(missing_req)}",
                file=sys.stderr,
            )
            return 1
        validated_pe.append((arch_label, build_dir))

    if not validated_pe:
        print("package_release.py: no built PE DLLs found in pe build dirs", file=sys.stderr)
        return 1

    if out_dir.exists():
        shutil.rmtree(out_dir)
    out_dir.mkdir(parents=True, exist_ok=True)

    staged_files: list[Path] = []
    arches_found: dict[str, list[str]] = {"unix": [], "pe": []}

    for arch_label, so_src in unix_sources:
        dst = out_dir / "unix" / arch_label / "winedxca.so"
        if copy_if_present(so_src, dst):
            staged_files.append(dst)
            arches_found["unix"].append(arch_label)

    copied_pe_dlls: list[Path] = []
    for arch_label, build_dir in validated_pe:
        for dll_name, rel_path in DLL_REL_PATHS.items():
            src = build_dir / rel_path
            dst = out_dir / "pe" / arch_label / dll_name
            if copy_if_present(src, dst):
                staged_files.append(dst)
                copied_pe_dlls.append(dst)
        arches_found["pe"].append(arch_label)

    if copied_pe_dlls and not args.skip_builtin_audit and not args.skip_install_name_audit:
        proc = subprocess.run(
            [sys.executable, str(STAMP_WINE_BUILTIN), "--check", *(str(p) for p in copied_pe_dlls)],
            text=True,
            capture_output=True,
            check=False,
        )
        if proc.returncode != 0:
            print(proc.stderr or proc.stdout, file=sys.stderr)
            return 1

    packaging_dir = REPO_ROOT / "packaging"
    for fname in ("dxca.conf", "README.txt", "install.sh"):
        src = packaging_dir / fname
        if src.is_file():
            dst = out_dir / fname
            shutil.copy2(src, dst)
            if fname == "install.sh":
                os.chmod(dst, 0o755)
            staged_files.append(dst)

    np_dir = packaging_dir / "notproton"
    for fname in ("dxca.conf", "dxca-bridge.conf"):
        src = np_dir / fname
        if src.is_file():
            dst = out_dir / "notproton" / fname
            dst.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(src, dst)
            staged_files.append(dst)

    for root_doc in ("LICENSE", "THIRD_PARTY_NOTICES.md"):
        doc_src = REPO_ROOT / root_doc
        if doc_src.is_file():
            doc_dst = out_dir / root_doc
            shutil.copy2(doc_src, doc_dst)
            staged_files.append(doc_dst)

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
        "name": "dxca",
        "arches": arches_found,
        "files": manifest_files,
    }
    (out_dir / "manifest.json").write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")

    if args.tarball:
        archive = shutil.make_archive(str(out_dir), "gztar", root_dir=str(out_dir.parent), base_dir=out_dir.name)
        print(f"[package-release] wrote tarball {archive}")

    print(
        f"[package-release] assembled {len(manifest_files)} file(s) "
        f"(unix={arches_found['unix']}, pe={arches_found['pe']}) -> {out_dir}"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
