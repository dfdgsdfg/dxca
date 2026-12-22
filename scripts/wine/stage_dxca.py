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
    xact_dlls = tuple(
        f"xactengine{major}_{minor}.dll"
        for major, count in ((2, 11), (3, 8))
        for minor in range(count)
    )
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--wine-root", required=True, type=Path)
    parser.add_argument("--prefix", type=Path, help="Optional Wine prefix for syswow64 builtin DLL staging")
    parser.add_argument("--unix-build-dir", type=Path)
    parser.add_argument("--wow64-pe-build-dir", type=Path)
    parser.add_argument("--pe-x64-build-dir", type=Path, help="Optional x86_64 PE build dir")
    parser.add_argument("--pe-arm64ec-build-dir", type=Path, help="Optional arm64ec/aarch64 PE build dir")
    parser.add_argument("--pe-arm64x-build-dir", type=Path, help="Optional hybrid ARM64X PE build dir")
    parser.add_argument("--unix-arch", choices=("aarch64", "x86_64"), default="aarch64")
    parser.add_argument("--include-mmdevapi", action="store_true", help="Also stage opt-in mmdevapi.dll override")
    parser.add_argument(
        "--include-xaudio2",
        action="store_true",
        help="Also stage available XAudio2, X3DAudio, and XAPOFX DLLs",
    )
    parser.add_argument(
        "--include-dmusic",
        action="store_true",
        help="Also stage opt-in DirectMusic DLL overrides (dmusic/dmime/dmloader/dmsynth/...)",
    )
    parser.add_argument(
        "--include-xact",
        nargs="?",
        const="all",
        choices=("all", *xact_dlls),
        metavar="DLL",
        help="Stage all available XACT engines or one named DLL (e.g. xactengine2_9.dll)",
    )
    parser.add_argument(
        "--include-sapi",
        action="store_true",
        help="Also stage opt-in SAPI 5 TTS DLL override (sapi.dll)",
    )
    parser.add_argument("--unstage", action="store_true")
    args = parser.parse_args()

    wine_lib = args.wine_root / "lib" / "wine"
    unix_dir = wine_lib / f"{args.unix_arch}-unix"
    pe_dir = wine_lib / "i386-windows"
    xaudio2_dlls = (
        "xaudio2_0.dll", "xaudio2_1.dll", "xaudio2_2.dll", "xaudio2_3.dll",
        "xaudio2_4.dll", "xaudio2_5.dll", "xaudio2_6.dll", "xaudio2_7.dll",
        "xaudio2_8.dll", "xaudio2_9.dll", "xaudio2_9redist.dll",
        "x3daudio1_0.dll", "x3daudio1_1.dll", "x3daudio1_2.dll", "x3daudio1_3.dll",
        "x3daudio1_4.dll", "x3daudio1_5.dll", "x3daudio1_6.dll", "x3daudio1_7.dll",
        "xapofx1_0.dll", "xapofx1_1.dll", "xapofx1_2.dll", "xapofx1_3.dll",
        "xapofx1_4.dll", "xapofx1_5.dll",
    )
    dmusic_dlls = (
        "dmusic.dll", "dmime.dll", "dmloader.dll", "dmsynth.dll",
        "dmband.dll", "dmstyle.dll", "dmcompos.dll", "dmscript.dll",
    )
    targets = [
        unix_dir / "winedxca.so",
        pe_dir / "winedxca.dll",
        pe_dir / "avrt.dll",
        pe_dir / "dxcaasio.dll",
        pe_dir / "openal32.dll",
        pe_dir / "dsound.dll",
        pe_dir / "dsdmo.dll",
        pe_dir / "mmdevapi.dll",
        pe_dir / "sapi.dll",
        *(pe_dir / d for d in xaudio2_dlls),
        *(pe_dir / d for d in dmusic_dlls),
        *(pe_dir / d for d in xact_dlls),
    ]
    syswow64_dir = (args.prefix / "drive_c" / "windows" / "syswow64") if args.prefix else None
    system32_dir = (args.prefix / "drive_c" / "windows" / "system32") if args.prefix else None
    speech32_dir = (syswow64_dir / "Speech" / "Common") if syswow64_dir else None
    speech64_dir = (system32_dir / "Speech" / "Common") if system32_dir else None
    for extra_pe in (wine_lib / "x86_64-windows", wine_lib / "aarch64-windows", syswow64_dir, system32_dir):
        if extra_pe is not None and extra_pe.is_dir():
            targets.extend([
                extra_pe / "winedxca.dll",
                extra_pe / "avrt.dll",
                extra_pe / "dxcaasio.dll",
                extra_pe / "openal32.dll",
                extra_pe / "dsound.dll",
                extra_pe / "dsdmo.dll",
                extra_pe / "mmdevapi.dll",
                extra_pe / "sapi.dll",
                *(extra_pe / d for d in xaudio2_dlls),
                *(extra_pe / d for d in dmusic_dlls),
                *(extra_pe / d for d in xact_dlls),
            ])
    for sp_dir in (speech32_dir, speech64_dir):
        if sp_dir is not None and sp_dir.is_dir():
            targets.append(sp_dir / "sapi.dll")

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

    if args.include_xact and args.include_xact != "all":
        xact_dlls = (args.include_xact,)
        for build in (args.wow64_pe_build_dir, args.pe_x64_build_dir,
                      args.pe_arm64x_build_dir or args.pe_arm64ec_build_dir):
            if build is not None and not (build / "src" / "xact" / args.include_xact).is_file():
                parser.error(f"missing {args.include_xact} in {build / 'src' / 'xact'}")

    pairs = [
        (args.unix_build_dir / "src" / "winedxca" / "unix" / "winedxca.so", unix_dir / "winedxca.so"),
        (args.wow64_pe_build_dir / "src" / "winedxca" / "pe" / "winedxca.dll", pe_dir / "winedxca.dll"),
        (args.wow64_pe_build_dir / "src" / "openal" / "openal32.dll", pe_dir / "openal32.dll"),
    ]
    dsound_src = args.wow64_pe_build_dir / "src" / "dsound" / "dsound.dll"
    if dsound_src.is_file():
        pairs.append((dsound_src, pe_dir / "dsound.dll"))
    dsdmo_src = args.wow64_pe_build_dir / "src" / "dsound" / "dsdmo.dll"
    if dsdmo_src.is_file():
        pairs.append((dsdmo_src, pe_dir / "dsdmo.dll"))
    avrt_src = args.wow64_pe_build_dir / "src" / "avrt" / "avrt.dll"
    if avrt_src.is_file():
        pairs.append((avrt_src, pe_dir / "avrt.dll"))
    asio_src = args.wow64_pe_build_dir / "src" / "asio" / "dxcaasio.dll"
    if asio_src.is_file():
        pairs.append((asio_src, pe_dir / "dxcaasio.dll"))
    mmdevapi_src = args.wow64_pe_build_dir / "src" / "wasapi" / "mmdevapi.dll"
    if args.include_mmdevapi:
        pairs.append((mmdevapi_src, pe_dir / "mmdevapi.dll"))
    if args.include_xaudio2:
        for dll in xaudio2_dlls:
            src_xa = args.wow64_pe_build_dir / "src" / "xaudio2" / dll
            if src_xa.is_file():
                pairs.append((src_xa, pe_dir / dll))
    if args.include_dmusic:
        for dll in dmusic_dlls:
            src_dm = args.wow64_pe_build_dir / "src" / "dmusic" / dll
            if src_dm.is_file():
                pairs.append((src_dm, pe_dir / dll))
    if args.include_xact:
        for dll in xact_dlls:
            src_xact = args.wow64_pe_build_dir / "src" / "xact" / dll
            if src_xact.is_file():
                pairs.append((src_xact, pe_dir / dll))
    sapi_src = args.wow64_pe_build_dir / "src" / "sapi" / "sapi.dll"
    if args.include_sapi and sapi_src.is_file():
        pairs.append((sapi_src, pe_dir / "sapi.dll"))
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
        if dsdmo_src.is_file():
            pairs.append((dsdmo_src, syswow64_dir / "dsdmo.dll"))
        if avrt_src.is_file():
            pairs.append((avrt_src, syswow64_dir / "avrt.dll"))
        if asio_src.is_file():
            pairs.append((asio_src, syswow64_dir / "dxcaasio.dll"))
        if args.include_mmdevapi:
            pairs.append((mmdevapi_src, syswow64_dir / "mmdevapi.dll"))
        if args.include_xaudio2:
            for dll in xaudio2_dlls:
                src_xa = args.wow64_pe_build_dir / "src" / "xaudio2" / dll
                if src_xa.is_file():
                    pairs.append((src_xa, syswow64_dir / dll))
        if args.include_dmusic:
            for dll in dmusic_dlls:
                src_dm = args.wow64_pe_build_dir / "src" / "dmusic" / dll
                if src_dm.is_file():
                    pairs.append((src_dm, syswow64_dir / dll))
        if args.include_xact:
            for dll in xact_dlls:
                src_xact = args.wow64_pe_build_dir / "src" / "xact" / dll
                if src_xact.is_file():
                    pairs.append((src_xact, syswow64_dir / dll))
        if args.include_sapi and sapi_src.is_file():
            pairs.append((sapi_src, syswow64_dir / "sapi.dll"))
            if speech32_dir is not None and speech32_dir.is_dir():
                pairs.append((sapi_src, speech32_dir / "sapi.dll"))

    def append_pe_set(src_build: Path | None, dst_dir: Path | None) -> None:
        if src_build is None or dst_dir is None or not dst_dir.is_dir():
            return
        pairs.append((src_build / "src" / "winedxca" / "pe" / "winedxca.dll", dst_dir / "winedxca.dll"))
        pairs.append((src_build / "src" / "openal" / "openal32.dll", dst_dir / "openal32.dll"))
        ds = src_build / "src" / "dsound" / "dsound.dll"
        if ds.is_file():
            pairs.append((ds, dst_dir / "dsound.dll"))
        dmo = src_build / "src" / "dsound" / "dsdmo.dll"
        if dmo.is_file():
            pairs.append((dmo, dst_dir / "dsdmo.dll"))
        avrt = src_build / "src" / "avrt" / "avrt.dll"
        if avrt.is_file():
            pairs.append((avrt, dst_dir / "avrt.dll"))
        asio = src_build / "src" / "asio" / "dxcaasio.dll"
        if asio.is_file():
            pairs.append((asio, dst_dir / "dxcaasio.dll"))
        mm = src_build / "src" / "wasapi" / "mmdevapi.dll"
        if args.include_mmdevapi and mm.is_file():
            pairs.append((mm, dst_dir / "mmdevapi.dll"))
        if args.include_xaudio2:
            for dll in xaudio2_dlls:
                xa = src_build / "src" / "xaudio2" / dll
                if xa.is_file():
                    pairs.append((xa, dst_dir / dll))
        if args.include_dmusic:
            for dll in dmusic_dlls:
                dm = src_build / "src" / "dmusic" / dll
                if dm.is_file():
                    pairs.append((dm, dst_dir / dll))
        if args.include_xact:
            for dll in xact_dlls:
                xact = src_build / "src" / "xact" / dll
                if xact.is_file():
                    pairs.append((xact, dst_dir / dll))
        sp = src_build / "src" / "sapi" / "sapi.dll"
        if args.include_sapi and sp.is_file():
            pairs.append((sp, dst_dir / "sapi.dll"))
            if dst_dir == system32_dir and speech64_dir is not None and speech64_dir.is_dir():
                pairs.append((sp, speech64_dir / "sapi.dll"))

    append_pe_set(args.pe_x64_build_dir, wine_lib / "x86_64-windows")
    append_pe_set(args.pe_x64_build_dir, system32_dir)
    arm64_pe_dir = args.pe_arm64x_build_dir or args.pe_arm64ec_build_dir
    append_pe_set(arm64_pe_dir, wine_lib / "aarch64-windows")
    if args.unix_arch == "aarch64" and args.pe_x64_build_dir is None:
        append_pe_set(arm64_pe_dir, system32_dir)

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
