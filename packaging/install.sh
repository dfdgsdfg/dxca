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
    --wine-root)
      if (( $# < 2 )) || [[ -z "${2:-}" || "${2:-}" == -* ]]; then
        echo "install.sh: --wine-root requires a path value" >&2; usage >&2; exit 2
      fi
      WINE_ROOT="$2"; shift 2 ;;
    --prefix)
      if (( $# < 2 )) || [[ -z "${2:-}" || "${2:-}" == -* ]]; then
        echo "install.sh: --prefix requires a path value" >&2; usage >&2; exit 2
      fi
      PREFIX="$2"; shift 2 ;;
    --unix-arch)
      if (( $# < 2 )) || [[ -z "${2:-}" || "${2:-}" == -* ]]; then
        echo "install.sh: --unix-arch requires a value" >&2; usage >&2; exit 2
      fi
      UNIX_ARCH="$2"; shift 2 ;;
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
if [[ -n "$PREFIX" && ! -d "$PREFIX" ]]; then
  echo "install.sh: --prefix directory does not exist: $PREFIX" >&2
  exit 2
fi

TEMP_FILES=()
cleanup_temps() {
  local f
  for f in "${TEMP_FILES[@]:-}"; do
    if [[ -n "$f" ]]; then
      rm -f "$f"
    fi
  done
  return 0
}
trap cleanup_temps EXIT

DMUSIC_DLLS=(dmusic.dll dmime.dll dmloader.dll dmsynth.dll dmband.dll dmstyle.dll dmcompos.dll dmscript.dll)
XACT_DLLS=(xactengine2_0.dll xactengine2_1.dll xactengine2_2.dll xactengine2_3.dll xactengine2_4.dll xactengine2_5.dll xactengine2_6.dll xactengine2_7.dll xactengine2_8.dll xactengine2_9.dll xactengine2_10.dll xactengine3_0.dll xactengine3_1.dll xactengine3_2.dll xactengine3_3.dll xactengine3_4.dll xactengine3_5.dll xactengine3_6.dll xactengine3_7.dll)
ALL_DLLS=(winedxca.dll avrt.dll dxcaasio.dll openal32.dll dsound.dll dsdmo.dll mmdevapi.dll sapi.dll xaudio2_0.dll xaudio2_1.dll xaudio2_2.dll xaudio2_3.dll xaudio2_4.dll xaudio2_5.dll xaudio2_6.dll xaudio2_7.dll xaudio2_8.dll xaudio2_9.dll xaudio2_9redist.dll x3daudio1_0.dll x3daudio1_1.dll x3daudio1_2.dll x3daudio1_3.dll x3daudio1_4.dll x3daudio1_5.dll x3daudio1_6.dll x3daudio1_7.dll xapofx1_0.dll xapofx1_1.dll xapofx1_2.dll xapofx1_3.dll xapofx1_4.dll xapofx1_5.dll "${DMUSIC_DLLS[@]}" "${XACT_DLLS[@]}")

is_dxca_binary() {
  local f="$1"
  [[ -f "$f" && ! -L "$f" ]] || return 1
  LC_ALL=C grep -q -a -E "winedxca\.dll|DXCA_WINEDXCA|dxcac_session_create|DXCA_BINARY_V1" "$f" 2>/dev/null
}

rotate_backup_path() {
  local base="$1"
  local idx=1
  while [[ -e "${base}.${idx}" || -L "${base}.${idx}" ]]; do
    idx=$((idx + 1))
  done
  printf '%s.%d' "$base" "$idx"
}

write_marker_atomic() {
  local marker="$1"
  local value="$2"
  local mtmp="${marker}.tmp.$$"
  TEMP_FILES+=("$mtmp")
  printf '%s\n' "$value" > "$mtmp"
  mv -f "$mtmp" "$marker"
}

file_sha256() {
  local f="$1"
  if command -v shasum >/dev/null 2>&1; then
    shasum -a 256 "$f" | awk '{print $1}'
  elif command -v sha256sum >/dev/null 2>&1; then
    sha256sum "$f" | awk '{print $1}'
  else
    cksum "$f" | awk '{print $1 ":" $2}'
  fi
}

marker_matches_dst() {
  local dst="$1"
  local marker="$2"
  [[ -f "$dst" && ! -L "$dst" && -f "$marker" ]] || return 1
  local recorded
  recorded=$(cat "$marker" 2>/dev/null || true)
  if [[ "$recorded" == "staged" || -z "$recorded" ]]; then
    # Legacy marker without hash: verify dst is still a dxca binary before trusting it.
    is_dxca_binary "$dst"
    return $?
  fi
  local actual
  actual=$(file_sha256 "$dst")
  [[ "$actual" == "$recorded" ]]
}

uninstall_target() {
  local dst="$1"
  local backup="${dst}.dxca_orig"
  local marker="${dst}.dxca_staged"
  if [[ -e "$backup" || -L "$backup" ]]; then
    if [[ -e "$dst" || -L "$dst" ]] && ! is_dxca_binary "$dst"; then
      if [[ ! -f "$marker" ]] || ! marker_matches_dst "$dst" "$marker"; then
        # Wine replaced dst after dxca was installed (or after an interrupted install); preserve Wine's newer DLL.
        local rotated
        rotated=$(rotate_backup_path "$backup")
        mv "$backup" "$rotated"
        rm -f "$marker"
        echo "[dxca-install] kept newer non-dxca $dst (preserved prior backup at $rotated)"
        return 0
      fi
    fi
    rm -f "$dst"
    mv "$backup" "$dst"
    echo "[dxca-install] restored $dst"
  elif [[ -e "$marker" || "$(basename "$dst")" == "winedxca.so" || "$(basename "$dst")" == "winedxca.dll" ]]; then
    if [[ ! -f "$marker" ]] || marker_matches_dst "$dst" "$marker" || is_dxca_binary "$dst" || [[ "$(basename "$dst")" == "winedxca.so" || "$(basename "$dst")" == "winedxca.dll" ]]; then
      rm -f "$dst"
    fi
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

UNIX_ARCHES=()
if [[ "$UNIX_ARCH" == "auto" ]]; then
  for cand in aarch64 x86_64; do
    if [[ -d "$WINE_ROOT/lib/wine/${cand}-unix" && -f "$SCRIPT_DIR/unix/${cand}-unix/winedxca.so" ]]; then
      UNIX_ARCHES+=("$cand")
    fi
  done
  if (( ${#UNIX_ARCHES[@]} == 0 )); then
    echo "install.sh: could not find matching unix/winedxca.so for $WINE_ROOT/lib/wine" >&2
    exit 2
  fi
else
  if [[ ! -d "$WINE_ROOT/lib/wine/${UNIX_ARCH}-unix" ]]; then
    echo "install.sh: Wine root is missing lib/wine/${UNIX_ARCH}-unix" >&2
    exit 2
  fi
  UNIX_ARCHES=("$UNIX_ARCH")
fi
PRIMARY_UNIX_ARCH="${UNIX_ARCHES[0]}"

stage_file() {
  local src="$1"
  local dst="$2"
  local required="${3:-0}"
  local dst_dir
  dst_dir=$(dirname "$dst")
  [[ -d "$dst_dir" ]] || return 0
  if [[ ! -f "$src" ]]; then
    if (( required )); then
      echo "install.sh: missing required staged binary $src" >&2
      exit 2
    fi
    if [[ -f "${dst}.dxca_staged" ]]; then
      uninstall_target "$dst"
    fi
    return 0
  fi
  local backup="${dst}.dxca_orig"
  local marker="${dst}.dxca_staged"
  local tmp="${dst}.dxca_tmp.$$"
  TEMP_FILES+=("$tmp")
  cp -f "$src" "$tmp"
  local staged_hash
  staged_hash=$(file_sha256 "$tmp")
  if [[ ( -e "$dst" || -L "$dst" ) && ! -e "$backup" && ! -L "$backup" && ! -e "$marker" ]]; then
    if ! is_dxca_binary "$dst"; then
      mv "$dst" "$backup"
      echo "[dxca-install] backed up $dst"
    else
      rm -f "$dst"
    fi
  elif [[ ( -e "$dst" || -L "$dst" ) && -f "$marker" ]] && ! marker_matches_dst "$dst" "$marker"; then
    if ! is_dxca_binary "$dst"; then
      # Wine upgraded dst since last dxca install: preserve prior backup by rotating, then back up newer Wine file.
      if [[ -e "$backup" || -L "$backup" ]]; then
        local rotated
        rotated=$(rotate_backup_path "$backup")
        mv "$backup" "$rotated"
        echo "[dxca-install] preserved prior backup at $rotated"
      fi
      mv "$dst" "$backup"
      echo "[dxca-install] updated backup from newer Wine $dst"
    fi
  elif [[ ( -e "$dst" || -L "$dst" ) && ( -e "$backup" || -L "$backup" ) && ! -e "$marker" ]] && ! is_dxca_binary "$dst"; then
    # Interrupted install followed by Wine upgrade: rotate prior backup and back up newer Wine file.
    local rotated
    rotated=$(rotate_backup_path "$backup")
    mv "$backup" "$rotated"
    echo "[dxca-install] preserved prior backup at $rotated"
    mv "$dst" "$backup"
    echo "[dxca-install] updated backup from newer Wine $dst"
  elif [[ -L "$dst" ]]; then
    # Never write through a Wine symlink into $WINE_ROOT.
    rm -f "$dst"
  fi
  mv -f "$tmp" "$dst"
  write_marker_atomic "$marker" "$staged_hash"
  echo "[dxca-install] staged $dst"
}

is_enabled_dll() {
  local needle="$1"
  local item
  for item in "${ENABLED_DLLS[@]}"; do
    if [[ "$item" == "$needle" ]]; then
      return 0
    fi
  done
  return 1
}

prune_disabled_dlls_in_dir() {
  local dir="$1"
  [[ -d "$dir" ]] || return 0
  local dll
  for dll in "${ALL_DLLS[@]}"; do
    if ! is_enabled_dll "$dll" && [[ -f "$dir/$dll.dxca_staged" ]]; then
      uninstall_target "$dir/$dll"
    fi
  done
}

is_required_dll() {
  case "$1" in
    winedxca.dll|openal32.dll|dsound.dll) return 0 ;;
    mmdevapi.dll) (( INCLUDE_MMDEVAPI )) && return 0 ;;
    sapi.dll) (( INCLUDE_SAPI )) && return 0 ;;
    dmusic.dll) (( INCLUDE_DMUSIC )) && return 0 ;;
    xactengine3_7.dll) (( INCLUDE_XACT )) && return 0 ;;
  esac
  return 1
}

stage_dll_if_enabled() {
  local src="$1"
  local dst="$2"
  local dll="$3"
  local req=0
  if is_required_dll "$dll"; then
    req=1
  fi
  stage_file "$src" "$dst" "$req"
}

for uarch in "${UNIX_ARCHES[@]}"; do
  UNIX_SRC="$SCRIPT_DIR/unix/${uarch}-unix/winedxca.so"
  if [[ ! -f "$UNIX_SRC" ]]; then
    echo "install.sh: missing $UNIX_SRC" >&2
    exit 2
  fi
done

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

detect_prefix_sys32_arch() {
  local sys32="$1"
  local probe=""
  for cand in "$sys32/ntdll.dll" "$sys32/kernel32.dll" "$sys32/dsound.dll"; do
    if [[ -f "$cand" ]]; then
      probe="$cand"
      break
    fi
  done
  if [[ -n "$probe" ]] && command -v file >/dev/null 2>&1; then
    local fdesc
    fdesc=$(file -L "$probe" 2>/dev/null || true)
    if [[ "$fdesc" == *"Aarch64"* || "$fdesc" == *"ARM64"* || "$fdesc" == *"aarch64"* ]]; then
      echo "aarch64-windows"
      return 0
    elif [[ "$fdesc" == *"x86-64"* || "$fdesc" == *"x86_64"* ]]; then
      echo "x86_64-windows"
      return 0
    fi
  fi
  if [[ "$PRIMARY_UNIX_ARCH" == "aarch64" && -d "$SCRIPT_DIR/pe/aarch64-windows" ]]; then
    echo "aarch64-windows"
  else
    echo "x86_64-windows"
  fi
}

PREFIX_SYS32_PE_SUB=""
if [[ -n "$PREFIX" ]]; then
  if [[ -d "$PREFIX/drive_c/windows/syswow64" ]]; then
    PREFIX_SYS32_PE_SUB=$(detect_prefix_sys32_arch "$PREFIX/drive_c/windows/system32")
  else
    PREFIX_SYS32_PE_SUB="i386-windows"
  fi
fi

# Pre-flight validation: verify all required PE binaries exist across Wine root AND prefix targets before mutating anything.
PREFLIGHT_PE_SUBS=()
for pe_sub in i386-windows x86_64-windows arm64ec-windows aarch64-windows; do
  if [[ -d "$SCRIPT_DIR/pe/$pe_sub" && -d "$WINE_ROOT/lib/wine/$pe_sub" ]]; then
    PREFLIGHT_PE_SUBS+=("$pe_sub")
  fi
done
if [[ -n "$PREFIX" ]]; then
  if [[ -d "$PREFIX/drive_c/windows/syswow64" && -d "$SCRIPT_DIR/pe/i386-windows" ]]; then
    PREFLIGHT_PE_SUBS+=("i386-windows")
  fi
  if [[ -n "$PREFIX_SYS32_PE_SUB" && -d "$PREFIX/drive_c/windows/system32" && -d "$SCRIPT_DIR/pe/$PREFIX_SYS32_PE_SUB" ]]; then
    PREFLIGHT_PE_SUBS+=("$PREFIX_SYS32_PE_SUB")
  fi
fi
if (( ${#PREFLIGHT_PE_SUBS[@]} == 0 )); then
  echo "install.sh: no matching PE architecture directories found between bundle and Wine root/prefix" >&2
  exit 2
fi
for pe_sub in "${PREFLIGHT_PE_SUBS[@]}"; do
  for dll in "${ENABLED_DLLS[@]}"; do
    if is_required_dll "$dll" && [[ ! -f "$SCRIPT_DIR/pe/$pe_sub/$dll" ]]; then
      echo "install.sh: missing required staged binary $SCRIPT_DIR/pe/$pe_sub/$dll" >&2
      exit 2
    fi
  done
done

for uarch in "${UNIX_ARCHES[@]}"; do
  stage_file "$SCRIPT_DIR/unix/${uarch}-unix/winedxca.so" "$WINE_ROOT/lib/wine/${uarch}-unix/winedxca.so" 1
done

STAGED_PE_DIRS=0
# Stage $PREFIX BEFORE $WINE_ROOT so prefix symlinks into $WINE_ROOT are preserved
# cleanly as .dxca_orig backups without dereferencing newly staged dxca DLLs.
if [[ -n "$PREFIX" ]]; then
  if [[ -d "$PREFIX/drive_c/windows/syswow64" ]]; then
    # 64-bit WoW64 prefix: syswow64 -> i386-windows, system32 -> detected prefix arch.
    if [[ -d "$SCRIPT_DIR/pe/i386-windows" ]]; then
      STAGED_PE_DIRS=$((STAGED_PE_DIRS + 1))
      for dll in "${ENABLED_DLLS[@]}"; do
        stage_dll_if_enabled "$SCRIPT_DIR/pe/i386-windows/$dll" "$PREFIX/drive_c/windows/syswow64/$dll" "$dll"
      done
      prune_disabled_dlls_in_dir "$PREFIX/drive_c/windows/syswow64"
      if (( INCLUDE_SAPI )) && [[ -d "$PREFIX/drive_c/windows/syswow64/Speech/Common" ]]; then
        stage_file "$SCRIPT_DIR/pe/i386-windows/sapi.dll" "$PREFIX/drive_c/windows/syswow64/Speech/Common/sapi.dll" 1
      elif [[ -f "$PREFIX/drive_c/windows/syswow64/Speech/Common/sapi.dll.dxca_staged" ]]; then
        uninstall_target "$PREFIX/drive_c/windows/syswow64/Speech/Common/sapi.dll"
      fi
    fi
  fi
  if [[ -n "$PREFIX_SYS32_PE_SUB" && -d "$SCRIPT_DIR/pe/$PREFIX_SYS32_PE_SUB" && -d "$PREFIX/drive_c/windows/system32" ]]; then
    STAGED_PE_DIRS=$((STAGED_PE_DIRS + 1))
    for dll in "${ENABLED_DLLS[@]}"; do
      stage_dll_if_enabled "$SCRIPT_DIR/pe/$PREFIX_SYS32_PE_SUB/$dll" "$PREFIX/drive_c/windows/system32/$dll" "$dll"
    done
    prune_disabled_dlls_in_dir "$PREFIX/drive_c/windows/system32"
    if (( INCLUDE_SAPI )) && [[ -d "$PREFIX/drive_c/windows/system32/Speech/Common" ]]; then
      stage_file "$SCRIPT_DIR/pe/$PREFIX_SYS32_PE_SUB/sapi.dll" "$PREFIX/drive_c/windows/system32/Speech/Common/sapi.dll" 1
    elif [[ -f "$PREFIX/drive_c/windows/system32/Speech/Common/sapi.dll.dxca_staged" ]]; then
      uninstall_target "$PREFIX/drive_c/windows/system32/Speech/Common/sapi.dll"
    fi
  fi
fi

for pe_sub in i386-windows x86_64-windows arm64ec-windows aarch64-windows; do
  if [[ -d "$SCRIPT_DIR/pe/$pe_sub" && -d "$WINE_ROOT/lib/wine/$pe_sub" ]]; then
    STAGED_PE_DIRS=$((STAGED_PE_DIRS + 1))
    for dll in "${ENABLED_DLLS[@]}"; do
      stage_dll_if_enabled "$SCRIPT_DIR/pe/$pe_sub/$dll" "$WINE_ROOT/lib/wine/$pe_sub/$dll" "$dll"
    done
    prune_disabled_dlls_in_dir "$WINE_ROOT/lib/wine/$pe_sub"
  fi
done
if (( STAGED_PE_DIRS == 0 )); then
  echo "install.sh: staged 0 PE directories" >&2
  exit 2
fi

echo "[dxca-install] install complete (unix=${UNIX_ARCHES[*]} mmdevapi=$INCLUDE_MMDEVAPI xaudio2=$INCLUDE_XAUDIO2 dmusic=$INCLUDE_DMUSIC xact=$INCLUDE_XACT sapi=$INCLUDE_SAPI)"
