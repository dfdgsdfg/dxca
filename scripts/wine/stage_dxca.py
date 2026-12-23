#!/usr/bin/env python3
"""Stage or remove built dxca runtime binaries inside a target Wine root and optional prefix."""

from __future__ import annotations

import argparse
import hashlib
import shutil
import sys
import tempfile
from pathlib import Path

# Wine normally ships these DLLs. Only an explicitly empty slot is safe to
# remove without a backup, even when the marker has a valid staged hash.
WINE_BUILTINS = {"dsound.dll", "dsdmo.dll", "avrt.dll", "mmdevapi.dll"}
DXCA_TAGS = (
    b"DXCA_BINARY_V1", b"winedxca.dll", b"DXCA_WINEDXCA", b"dxcac_session_create",
    b"DxcaDmoBase",  # Older standalone dsdmo builds have no bridge import.
    b"dxca CoreAudio",  # Signing the Unix provider changes its staged checksum.
)


def sha256_file(path: Path) -> str:
    with path.open("rb") as f:
        return hashlib.file_digest(f, "sha256").hexdigest()


def is_dxca(path: Path, *digests: str) -> bool:
    # Match packaging/install.sh, including frontends built before DXCA_BINARY_V1.
    # A prefix symlink is itself the original, even when its target is staged.
    if path.is_symlink() or not path.is_file():
        return False
    data = path.read_bytes()
    return any(tag in data for tag in DXCA_TAGS) or hashlib.sha256(data).hexdigest() in digests


def read_marker(marker: Path) -> tuple[str, bool]:
    value = marker.read_text().strip() if marker.is_file() else ""
    return value.removeprefix("absent:"), value.startswith("absent:")


def rotate(backup: Path) -> None:
    index = 1
    while True:
        saved = backup.with_name(f"{backup.name}.{index}")
        if not saved.exists() and not saved.is_symlink():
            backup.rename(saved)
            print(f"[stage-dxca] preserved {backup} at {saved}")
            return
        index += 1


def install_copy(src: Path, dst: Path) -> None:
    # Never truncate a Wine root file through a prefix symlink or hard link.
    with tempfile.TemporaryDirectory(dir=dst.parent) as tmp:
        copy = Path(tmp) / dst.name
        shutil.copy2(src, copy)
        copy.replace(dst)


def stage_file(src: Path, dst: Path, wine_dir: Path | None) -> None:
    backup = dst.with_name(dst.name + ".dxca_orig")
    marker = dst.with_name(dst.name + ".dxca_staged")
    digest = sha256_file(src)
    recorded, absent = read_marker(marker)
    if not marker.exists() and not dst.exists() and not dst.is_symlink():
        absent = True
    inherited = is_dxca(dst, digest, recorded)
    poisoned = is_dxca(backup, digest, recorded)
    if poisoned:
        rotate(backup)
    if (dst.exists() or dst.is_symlink()) and not inherited:
        if backup.exists() or backup.is_symlink():
            rotate(backup)
        dst.rename(backup)
        print(f"[stage-dxca] backed up {dst} -> {backup.name}")

    marker_value = digest
    if not (backup.exists() or backup.is_symlink()):
        if absent and not poisoned:
            if dst.name in WINE_BUILTINS:
                marker_value = "absent:" + digest
        elif poisoned or recorded in ("", "staged") or dst.name in WINE_BUILTINS:
            original = wine_original(wine_dir, dst.name, digest, recorded)
            if original:
                install_copy(original, backup)
            elif dst.name in WINE_BUILTINS:
                print(f"[stage-dxca] missing Wine original for {dst}", file=sys.stderr)

    install_copy(src, dst)
    with tempfile.TemporaryDirectory(dir=dst.parent) as tmp:
        new_marker = Path(tmp) / marker.name
        new_marker.write_text(marker_value + "\n", encoding="utf-8")
        new_marker.replace(marker)
    print(f"[stage-dxca] {src} -> {dst} (sha256={digest[:16]}, bytes={dst.stat().st_size})")


def wine_original(wine_dir: Path | None, name: str, *digests: str) -> Path | None:
    if wine_dir:
        for candidate in (wine_dir / name, wine_dir / (name + ".dxca_orig")):
            if candidate.is_file() and not candidate.is_symlink() and not is_dxca(candidate, *digests):
                return candidate
    return None


def unstage_files(targets: list[Path], prefix_dirs: dict[Path, Path], original_root: Path | None) -> int:
    # Plan the entire rollback first. Missing stock DLLs must leave the bridge,
    # Wine root and prefix intact so the user can repair and retry.
    actions = []
    missing = []
    for dst in targets:
        backup = dst.with_name(dst.name + ".dxca_orig")
        marker = dst.with_name(dst.name + ".dxca_staged")
        has_backup = backup.exists() or backup.is_symlink()
        bridge = dst.name in ("winedxca.so", "winedxca.dll")
        if not has_backup and not marker.is_file() and not bridge:
            continue
        recorded, absent = read_marker(marker)
        original = backup if has_backup and not is_dxca(backup, recorded) else None
        keep = (dst.exists() or dst.is_symlink()) and not bridge and not is_dxca(dst, recorded)
        if not keep and not original and (has_backup or (not absent and dst.name in WINE_BUILTINS)):
            original = wine_original(prefix_dirs.get(dst.parent), dst.name, recorded)
            if not original and dst.name in WINE_BUILTINS:
                if original_root:
                    arch = prefix_dirs.get(dst.parent, dst.parent).name
                    original = wine_original(original_root / "lib/wine" / arch, dst.name, recorded)
                if not original:
                    missing.append(backup)
        actions.append((dst, backup, marker, has_backup, keep, original))
    if missing:
        for backup in missing:
            print(f"stage_dxca.py: missing clean Wine original for {backup}. "
                  "Supply --original-wine-root with a clean copy of the same Wine build.", file=sys.stderr)
        return 2

    removed = restored = 0
    for dst, backup, marker, has_backup, keep, original in actions:
        if has_backup and (keep or original != backup):
            rotate(backup)
        if keep:
            print(f"[stage-dxca] kept newer {dst}")
        elif original:
            if original == backup:
                backup.replace(dst)
            else:
                install_copy(original, dst)
            print(f"[stage-dxca] restored {dst} from {original}")
            restored += 1
        elif dst.exists() or dst.is_symlink():
            dst.unlink()
            print(f"[stage-dxca] removed {dst}")
            removed += 1
        marker.unlink(missing_ok=True)
    print(f"[stage-dxca] unstage complete ({removed} file(s) removed, {restored} restored)")
    return 0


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
    parser.add_argument("--original-wine-root", type=Path,
                        help="Recover missing builtin backups during --unstage from a matching clean Wine root")
    args = parser.parse_args()
    if args.original_wine_root and not args.unstage:
        parser.error("--original-wine-root requires --unstage")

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

    prefix_dirs = {}
    if syswow64_dir and system32_dir:
        prefix_dirs[syswow64_dir] = pe_dir
        arch = "x86_64" if args.pe_x64_build_dir else args.unix_arch
        prefix_dirs[system32_dir] = wine_lib / f"{arch}-windows"
    if args.unstage:
        # Prefix recovery can consume a copy of the Wine backup before it moves.
        targets.sort(key=lambda dst: dst.parent not in prefix_dirs)
        return unstage_files(targets, prefix_dirs, args.original_wine_root)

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

    for src, _ in pairs:
        if not src.is_file():
            print(f"stage_dxca.py: missing build artifact {src}", file=sys.stderr)
            return 2
    pairs.sort(key=lambda pair: pair[1].parent not in prefix_dirs)
    for src, dst in pairs:
        stage_file(src, dst, prefix_dirs.get(dst.parent))

    return 0


if __name__ == "__main__":
    raise SystemExit(main())
