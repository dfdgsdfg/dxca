#!/usr/bin/env python3
"""Stage or remove built dxca runtime binaries inside a target Wine root and optional prefix."""

from __future__ import annotations

import argparse
import hashlib
import shutil
import sys
from pathlib import Path


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        while chunk := f.read(65536):
            h.update(chunk)
    return h.hexdigest()[:16]


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--wine-root", required=True, type=Path)
    parser.add_argument("--prefix", type=Path, help="Optional Wine prefix for syswow64 builtin DLL staging")
    parser.add_argument("--unix-build-dir", type=Path)
    parser.add_argument("--wow64-pe-build-dir", type=Path)
    parser.add_argument("--unix-arch", choices=("aarch64", "x86_64"), default="aarch64")
    parser.add_argument("--include-mmdevapi", action="store_true", help="Also stage opt-in mmdevapi.dll override")
    parser.add_argument(
        "--include-xaudio2",
        action="store_true",
        help="Also stage opt-in xaudio2_7.dll, xaudio2_9.dll, and x3daudio1_7.dll overrides",
    )
    parser.add_argument("--unstage", action="store_true")
    args = parser.parse_args()

    wine_lib = args.wine_root / "lib" / "wine"
    unix_dir = wine_lib / f"{args.unix_arch}-unix"
    pe_dir = wine_lib / "i386-windows"
    targets = [
        unix_dir / "winedxca.so",
        pe_dir / "winedxca.dll",
        pe_dir / "openal32.dll",
        pe_dir / "dsound.dll",
        pe_dir / "mmdevapi.dll",
        pe_dir / "xaudio2_7.dll",
        pe_dir / "xaudio2_9.dll",
        pe_dir / "x3daudio1_7.dll",
    ]
    syswow64_dir = (args.prefix / "drive_c" / "windows" / "syswow64") if args.prefix else None
    if syswow64_dir is not None:
        targets.extend([
            syswow64_dir / "winedxca.dll",
            syswow64_dir / "openal32.dll",
            syswow64_dir / "dsound.dll",
            syswow64_dir / "mmdevapi.dll",
            syswow64_dir / "xaudio2_7.dll",
            syswow64_dir / "xaudio2_9.dll",
            syswow64_dir / "x3daudio1_7.dll",
        ])

    if args.unstage:
        removed = 0
        restored = 0
        for dst in targets:
            backup = dst.with_name(dst.name + ".dxca_orig")
            marker = dst.with_name(dst.name + ".dxca_staged")
            if backup.exists() or backup.is_symlink():
                if dst.exists() or dst.is_symlink():
                    dst.unlink()
                shutil.move(str(backup), str(dst))
                print(f"[stage-dxca] restored {dst} from {backup.name}")
                restored += 1
            elif marker.exists() or dst.name in ("winedxca.so", "winedxca.dll"):
                if dst.exists() or dst.is_symlink():
                    dst.unlink()
                    print(f"[stage-dxca] removed {dst}")
                    removed += 1
            if marker.exists() or marker.is_symlink():
                marker.unlink()
        print(f"[stage-dxca] unstage complete ({removed} file(s) removed, {restored} restored)")
        return 0

    if not args.unix_build_dir or not args.wow64_pe_build_dir:
        print("stage_dxca.py: --unix-build-dir and --wow64-pe-build-dir required", file=sys.stderr)
        return 2
    if not unix_dir.is_dir() or not pe_dir.is_dir():
        print(f"stage_dxca.py: missing Wine dirs under {wine_lib}", file=sys.stderr)
        return 2

    pairs = [
        (args.unix_build_dir / "src" / "winedxca" / "unix" / "winedxca.so", unix_dir / "winedxca.so"),
        (args.wow64_pe_build_dir / "src" / "winedxca" / "pe" / "winedxca.dll", pe_dir / "winedxca.dll"),
        (args.wow64_pe_build_dir / "src" / "openal" / "openal32.dll", pe_dir / "openal32.dll"),
    ]
    dsound_src = args.wow64_pe_build_dir / "src" / "dsound" / "dsound.dll"
    if dsound_src.is_file():
        pairs.append((dsound_src, pe_dir / "dsound.dll"))
    mmdevapi_src = args.wow64_pe_build_dir / "src" / "wasapi" / "mmdevapi.dll"
    if args.include_mmdevapi:
        pairs.append((mmdevapi_src, pe_dir / "mmdevapi.dll"))
    xaudio2_dlls = ("xaudio2_7.dll", "xaudio2_9.dll", "x3daudio1_7.dll")
    if args.include_xaudio2:
        for dll in xaudio2_dlls:
            pairs.append((args.wow64_pe_build_dir / "src" / "xaudio2" / dll, pe_dir / dll))
    if syswow64_dir is not None:
        if not syswow64_dir.is_dir():
            print(f"stage_dxca.py: missing prefix syswow64 {syswow64_dir}", file=sys.stderr)
            return 2
        pairs.extend([
            (args.wow64_pe_build_dir / "src" / "winedxca" / "pe" / "winedxca.dll", syswow64_dir / "winedxca.dll"),
            (args.wow64_pe_build_dir / "src" / "openal" / "openal32.dll", syswow64_dir / "openal32.dll"),
        ])
        if dsound_src.is_file():
            pairs.append((dsound_src, syswow64_dir / "dsound.dll"))
        if args.include_mmdevapi:
            pairs.append((mmdevapi_src, syswow64_dir / "mmdevapi.dll"))
        if args.include_xaudio2:
            for dll in xaudio2_dlls:
                pairs.append((args.wow64_pe_build_dir / "src" / "xaudio2" / dll, syswow64_dir / dll))

    for src, dst in pairs:
        if not src.is_file():
            print(f"stage_dxca.py: missing build artifact {src}", file=sys.stderr)
            return 2
        backup = dst.with_name(dst.name + ".dxca_orig")
        marker = dst.with_name(dst.name + ".dxca_staged")
        if (dst.exists() or dst.is_symlink()) and not (backup.exists() or backup.is_symlink()) and not marker.exists():
            shutil.copy2(dst, backup)
            print(f"[stage-dxca] backed up {dst} -> {backup.name}")
        shutil.copy2(src, dst)
        marker.write_text("staged\n", encoding="utf-8")
        print(f"[stage-dxca] {src} -> {dst} (sha256={sha256_file(dst)}, bytes={dst.stat().st_size})")

    return 0


if __name__ == "__main__":
    raise SystemExit(main())
