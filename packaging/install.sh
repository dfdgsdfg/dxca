#!/usr/bin/env bash
set -euo pipefail

usage() {
  cat <<'EOF'
Usage: install.sh --wine-root <path> [options]

Options:
  --wine-root <path>     Wine distribution root containing lib/wine/ (required)
  --prefix <path>        Optional Wine prefix (also updates drive_c/windows/{syswow64,system32})
  --unix-arch <arch>     auto | aarch64 | x86_64 (default: auto)
  --include-mmdevapi     Also stage opt-in mmdevapi.dll
  --include-xaudio2      Also stage opt-in xaudio2_*, x3daudio1_*, xapofx1_*
  --include-dmusic       Also stage opt-in DirectMusic DLLs (dmusic/dmime/dmloader/dmsynth/...)
  --include-xact         Also stage opt-in xactengine2_0..3_7.dll
  --include-sapi         Also stage opt-in SAPI 5 TTS DLL (sapi.dll)
  --uninstall            Restore .dxca_orig backups and remove staged dxca files
  -h, --help             Show this help
EOF
}

SCRIPT_DIR=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
WINE_ROOT=""
PREFIX=""
UNIX_ARCH="auto"
INCLUDE_MMDEVAPI=0
INCLUDE_XAUDIO2=0
INCLUDE_DMUSIC=0
INCLUDE_XACT=0
INCLUDE_SAPI=0
UNINSTALL=0

while (( $# > 0 )); do
  case "$1" in
    --wine-root) WINE_ROOT="${2:-}"; shift 2 ;;
    --prefix) PREFIX="${2:-}"; shift 2 ;;
    --unix-arch) UNIX_ARCH="${2:-}"; shift 2 ;;
    --include-mmdevapi) INCLUDE_MMDEVAPI=1; shift ;;
    --include-xaudio2) INCLUDE_XAUDIO2=1; shift ;;
    --include-dmusic) INCLUDE_DMUSIC=1; shift ;;
    --include-xact) INCLUDE_XACT=1; shift ;;
    --include-sapi) INCLUDE_SAPI=1; shift ;;
    --uninstall) UNINSTALL=1; shift ;;
    -h|--help) usage; exit 0 ;;
    *) echo "install.sh: unknown option: $1" >&2; usage >&2; exit 2 ;;
  esac
done

if [[ -z "$WINE_ROOT" || ! -d "$WINE_ROOT/lib/wine" ]]; then
  echo "install.sh: valid --wine-root containing lib/wine/ is required" >&2
  exit 2
fi

if [[ "$UNIX_ARCH" == "auto" ]]; then
  if [[ -d "$WINE_ROOT/lib/wine/aarch64-unix" ]]; then
    UNIX_ARCH="aarch64"
  elif [[ -d "$WINE_ROOT/lib/wine/x86_64-unix" ]]; then
    UNIX_ARCH="x86_64"
  else
    echo "install.sh: could not detect aarch64-unix or x86_64-unix under $WINE_ROOT/lib/wine" >&2
    exit 2
  fi
fi

DMUSIC_DLLS=(dmusic.dll dmime.dll dmloader.dll dmsynth.dll dmband.dll dmstyle.dll dmcompos.dll dmscript.dll)
XACT_DLLS=(xactengine2_0.dll xactengine2_1.dll xactengine2_2.dll xactengine2_3.dll xactengine2_4.dll xactengine2_5.dll xactengine2_6.dll xactengine2_7.dll xactengine2_8.dll xactengine2_9.dll xactengine2_10.dll xactengine3_0.dll xactengine3_1.dll xactengine3_2.dll xactengine3_3.dll xactengine3_4.dll xactengine3_5.dll xactengine3_6.dll xactengine3_7.dll)
ALL_DLLS=(winedxca.dll avrt.dll dxcaasio.dll openal32.dll dsound.dll dsdmo.dll mmdevapi.dll sapi.dll xaudio2_0.dll xaudio2_1.dll xaudio2_2.dll xaudio2_3.dll xaudio2_4.dll xaudio2_5.dll xaudio2_6.dll xaudio2_7.dll xaudio2_8.dll xaudio2_9.dll xaudio2_9redist.dll x3daudio1_0.dll x3daudio1_1.dll x3daudio1_2.dll x3daudio1_3.dll x3daudio1_4.dll x3daudio1_5.dll x3daudio1_6.dll x3daudio1_7.dll xapofx1_0.dll xapofx1_1.dll xapofx1_2.dll xapofx1_3.dll xapofx1_4.dll xapofx1_5.dll "${DMUSIC_DLLS[@]}" "${XACT_DLLS[@]}")

uninstall_target() {
  local dst="$1"
  local backup="${dst}.dxca_orig"
  local marker="${dst}.dxca_staged"
  if [[ -e "$backup" || -L "$backup" ]]; then
    rm -f "$dst"
    mv "$backup" "$dst"
    echo "[dxca-install] restored $dst"
  elif [[ -e "$marker" || "$(basename "$dst")" == "winedxca.so" || "$(basename "$dst")" == "winedxca.dll" ]]; then
    rm -f "$dst"
  fi
  rm -f "$marker"
}

if (( UNINSTALL )); then
  for arch in aarch64-unix x86_64-unix; do
    if [[ -d "$WINE_ROOT/lib/wine/$arch" ]]; then
      uninstall_target "$WINE_ROOT/lib/wine/$arch/winedxca.so"
    fi
  done
  for pe_sub in i386-windows x86_64-windows arm64ec-windows aarch64-windows; do
    if [[ -d "$WINE_ROOT/lib/wine/$pe_sub" ]]; then
      for dll in "${ALL_DLLS[@]}"; do
        uninstall_target "$WINE_ROOT/lib/wine/$pe_sub/$dll"
      done
    fi
  done
  if [[ -n "$PREFIX" ]]; then
    for win_sub in drive_c/windows/syswow64 drive_c/windows/system32; do
      if [[ -d "$PREFIX/$win_sub" ]]; then
        for dll in "${ALL_DLLS[@]}"; do
          uninstall_target "$PREFIX/$win_sub/$dll"
        done
      fi
      if [[ -d "$PREFIX/$win_sub/Speech/Common" ]]; then
        uninstall_target "$PREFIX/$win_sub/Speech/Common/sapi.dll"
      fi
    done
  fi
  echo "[dxca-install] uninstall complete"
  exit 0
fi

stage_file() {
  local src="$1"
  local dst="$2"
  [[ -f "$src" ]] || return 0
  local dst_dir
  dst_dir=$(dirname "$dst")
  [[ -d "$dst_dir" ]] || return 0
  local backup="${dst}.dxca_orig"
  local marker="${dst}.dxca_staged"
  if [[ ( -e "$dst" || -L "$dst" ) && ! -e "$backup" && ! -L "$backup" && ! -e "$marker" ]]; then
    mv "$dst" "$backup"
    echo "[dxca-install] backed up $dst"
  elif [[ -L "$dst" ]]; then
    # Never write through a Wine symlink into $WINE_ROOT.
    rm -f "$dst"
  fi
  cp -f "$src" "$dst"
  printf 'staged\n' > "$marker"
  echo "[dxca-install] staged $dst"
}

UNIX_SRC="$SCRIPT_DIR/unix/${UNIX_ARCH}-unix/winedxca.so"
if [[ ! -f "$UNIX_SRC" ]]; then
  echo "install.sh: missing $UNIX_SRC" >&2
  exit 2
fi
stage_file "$UNIX_SRC" "$WINE_ROOT/lib/wine/${UNIX_ARCH}-unix/winedxca.so"

ENABLED_DLLS=(winedxca.dll avrt.dll dxcaasio.dll openal32.dll dsound.dll dsdmo.dll)
if (( INCLUDE_MMDEVAPI )); then
  ENABLED_DLLS+=(mmdevapi.dll)
fi
if (( INCLUDE_XAUDIO2 )); then
  ENABLED_DLLS+=(xaudio2_0.dll xaudio2_1.dll xaudio2_2.dll xaudio2_3.dll xaudio2_4.dll xaudio2_5.dll xaudio2_6.dll xaudio2_7.dll xaudio2_8.dll xaudio2_9.dll xaudio2_9redist.dll x3daudio1_0.dll x3daudio1_1.dll x3daudio1_2.dll x3daudio1_3.dll x3daudio1_4.dll x3daudio1_5.dll x3daudio1_6.dll x3daudio1_7.dll xapofx1_0.dll xapofx1_1.dll xapofx1_2.dll xapofx1_3.dll xapofx1_4.dll xapofx1_5.dll)
fi
if (( INCLUDE_DMUSIC )); then
  ENABLED_DLLS+=("${DMUSIC_DLLS[@]}")
fi
if (( INCLUDE_XACT )); then
  ENABLED_DLLS+=("${XACT_DLLS[@]}")
fi
if (( INCLUDE_SAPI )); then
  ENABLED_DLLS+=(sapi.dll)
fi

# Stage $PREFIX BEFORE $WINE_ROOT so prefix symlinks into $WINE_ROOT are preserved
# cleanly as .dxca_orig backups without dereferencing newly staged dxca DLLs.
if [[ -n "$PREFIX" ]]; then
  if [[ -d "$PREFIX/drive_c/windows/syswow64" ]]; then
    # 64-bit WoW64 prefix: syswow64 -> i386-windows, system32 -> x86_64 or aarch64.
    if [[ -d "$SCRIPT_DIR/pe/i386-windows" ]]; then
      for dll in "${ENABLED_DLLS[@]}"; do
        stage_file "$SCRIPT_DIR/pe/i386-windows/$dll" "$PREFIX/drive_c/windows/syswow64/$dll"
      done
      if (( INCLUDE_SAPI )) && [[ -d "$PREFIX/drive_c/windows/syswow64/Speech/Common" ]]; then
        stage_file "$SCRIPT_DIR/pe/i386-windows/sapi.dll" "$PREFIX/drive_c/windows/syswow64/Speech/Common/sapi.dll"
      fi
    fi
    SYS32_PE_SUB="x86_64-windows"
    if [[ "$UNIX_ARCH" == "aarch64" && -d "$SCRIPT_DIR/pe/aarch64-windows" ]]; then
      SYS32_PE_SUB="aarch64-windows"
    fi
  else
    # 32-bit WINEARCH=win32 prefix: system32 expects i386-windows.
    SYS32_PE_SUB="i386-windows"
  fi
  if [[ -d "$SCRIPT_DIR/pe/$SYS32_PE_SUB" && -d "$PREFIX/drive_c/windows/system32" ]]; then
    for dll in "${ENABLED_DLLS[@]}"; do
      stage_file "$SCRIPT_DIR/pe/$SYS32_PE_SUB/$dll" "$PREFIX/drive_c/windows/system32/$dll"
    done
    if (( INCLUDE_SAPI )) && [[ -d "$PREFIX/drive_c/windows/system32/Speech/Common" ]]; then
      stage_file "$SCRIPT_DIR/pe/$SYS32_PE_SUB/sapi.dll" "$PREFIX/drive_c/windows/system32/Speech/Common/sapi.dll"
    fi
  fi
fi

for pe_sub in i386-windows x86_64-windows arm64ec-windows aarch64-windows; do
  if [[ -d "$SCRIPT_DIR/pe/$pe_sub" && -d "$WINE_ROOT/lib/wine/$pe_sub" ]]; then
    for dll in "${ENABLED_DLLS[@]}"; do
      stage_file "$SCRIPT_DIR/pe/$pe_sub/$dll" "$WINE_ROOT/lib/wine/$pe_sub/$dll"
    done
  fi
done

echo "[dxca-install] install complete (unix=$UNIX_ARCH mmdevapi=$INCLUDE_MMDEVAPI xaudio2=$INCLUDE_XAUDIO2 dmusic=$INCLUDE_DMUSIC xact=$INCLUDE_XACT sapi=$INCLUDE_SAPI)"
