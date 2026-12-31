#!/usr/bin/env bash
set -euo pipefail

usage() {
  cat <<'EOF'
Usage:
  install.sh --prefix <path> [options]
  install.sh --wine-root <path> [--prefix <path>] [options]
  install.sh --crossover <bottle> [options]
  install.sh --notproton [options]

Options:
  --prefix <path>        Standalone per-prefix install (leaves Wine root untouched; creates
                         <prefix>/.dxca/{lib/wine,env.sh,dxca-wine} + stages prefix DLLs).
                         When combined with --wine-root, also updates prefix DLLs in place.
  --wine-root <path>     Wine distribution root containing lib/wine/ (stages into Wine root)
  --unix-arch <arch>     auto | aarch64 | x86_64 (default: auto)
  --crossover <bottle>   Install/uninstall a non-destructive CX_ROOT overlay for a CrossOver bottle name or path
  --crossover-app <path> Path to CrossOver.app (or Contents/SharedSupport/CrossOver)
  --overlay-root <dir>   Base directory for per-bottle CrossOver overlays
                         (default: ~/Library/Application Support/dxca/CrossOverBottles)
  --notproton            Install/uninstall dxca as a NotProton per-game Steam plugin + bridge variant
  --notproton-dir <dir>  NotProton support directory
                         (default: ~/Library/Application Support/notproton)
  --include-mmdevapi     Also stage opt-in mmdevapi.dll
  --include-xaudio2      Also stage opt-in xaudio2_*, x3daudio1_*, xapofx1_*
  --include-dmusic       Also stage opt-in DirectMusic DLLs (dmusic/dmime/dmloader/dmsynth/...)
  --include-xact         Also stage opt-in xactengine2_0..3_7.dll
  --include-sapi         Also stage opt-in SAPI 5 TTS DLL (sapi.dll)
  --uninstall            Restore backups and remove staged dxca files / overlay
  -h, --help             Show this help
EOF
}

SCRIPT_DIR=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
WINE_ROOT=""
PREFIX=""
UNIX_ARCH="auto"
CROSSOVER_BOTTLE=""
CROSSOVER_APP=""
OVERLAY_ROOT=""
NOTPROTON_MODE=0
NOTPROTON_DIR=""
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
    --crossover)
      if (( $# < 2 )) || [[ -z "${2:-}" || "${2:-}" == -* ]]; then
        echo "install.sh: --crossover requires a bottle name or path" >&2; usage >&2; exit 2
      fi
      CROSSOVER_BOTTLE="$2"; shift 2 ;;
    --crossover-app)
      if (( $# < 2 )) || [[ -z "${2:-}" || "${2:-}" == -* ]]; then
        echo "install.sh: --crossover-app requires a path value" >&2; usage >&2; exit 2
      fi
      CROSSOVER_APP="$2"; shift 2 ;;
    --overlay-root)
      if (( $# < 2 )) || [[ -z "${2:-}" || "${2:-}" == -* ]]; then
        echo "install.sh: --overlay-root requires a path value" >&2; usage >&2; exit 2
      fi
      OVERLAY_ROOT="$2"; shift 2 ;;
    --notproton) NOTPROTON_MODE=1; shift ;;
    --notproton-dir)
      if (( $# < 2 )) || [[ -z "${2:-}" || "${2:-}" == -* ]]; then
        echo "install.sh: --notproton-dir requires a path value" >&2; usage >&2; exit 2
      fi
      NOTPROTON_DIR="$2"; shift 2 ;;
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

if (( NOTPROTON_MODE )) && [[ -n "$CROSSOVER_BOTTLE" || -n "$WINE_ROOT" || -n "$PREFIX" ]]; then
  echo "install.sh: --notproton cannot be combined with --crossover, --wine-root, or --prefix" >&2
  exit 2
fi
if [[ -n "$CROSSOVER_BOTTLE" && ( -n "$WINE_ROOT" || -n "$PREFIX" ) ]]; then
  echo "install.sh: --crossover cannot be combined with --wine-root or --prefix" >&2
  exit 2
fi
if (( ! NOTPROTON_MODE )) && [[ -z "$CROSSOVER_BOTTLE" ]]; then
  if [[ -z "$WINE_ROOT" && -z "$PREFIX" ]]; then
    echo "install.sh: one of --prefix <path>, --wine-root <path>, --crossover <bottle>, or --notproton is required" >&2
    exit 2
  fi
  if [[ -n "$WINE_ROOT" && ! -d "$WINE_ROOT/lib/wine" ]]; then
    echo "install.sh: valid --wine-root containing lib/wine/ is required" >&2
    exit 2
  fi
  if [[ -n "$PREFIX" && ! -d "$PREFIX" ]]; then
    echo "install.sh: --prefix directory does not exist: $PREFIX" >&2
    exit 2
  fi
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

codesign_if_macho() {
  local target="$1"
  [[ -f "$target" ]] || return 0
  command -v codesign >/dev/null 2>&1 || return 0
  local magic
  magic=$(dd if="$target" bs=1 count=4 2>/dev/null | od -An -tx1 | tr -d ' \n' || true)
  case "$magic" in
    cffaedfe|cefaedfe|cafebabe|bebafeca|fedcfaed|fedccefa)
      codesign --force --sign - "$target" >/dev/null 2>&1 || \
        echo "[dxca-install] warning: ad-hoc codesign failed for $target" >&2
      ;;
  esac
}

canonicalize_path() {
  local raw="$1"
  if [[ -d "$raw" ]]; then
    (cd -- "$raw" && pwd -P)
    return 0
  fi
  local parent base canon_parent
  parent=$(dirname -- "$raw")
  base=$(basename -- "$raw")
  if [[ "$parent" == "$raw" ]]; then
    printf '%s\n' "$raw"
    return 0
  fi
  canon_parent=$(canonicalize_path "$parent")
  case "$canon_parent" in
    /) printf '/%s\n' "$base" ;;
    *) printf '%s/%s\n' "$canon_parent" "$base" ;;
  esac
}

resolve_crossover_bottle() {
  local spec="$1"
  local bottle_dir
  case "$spec" in
    */*)
      bottle_dir="$spec"
      ;;
    *)
      if [[ -d "$spec" && -f "$spec/cxbottle.conf" ]]; then
        bottle_dir="$spec"
      else
        bottle_dir="${HOME:-/tmp}/Library/Application Support/CrossOver/Bottles/$spec"
      fi
      ;;
  esac
  if [[ ! -d "$bottle_dir" || ! -f "$bottle_dir/cxbottle.conf" ]]; then
    echo "install.sh: CrossOver bottle not found or missing cxbottle.conf: $bottle_dir" >&2
    return 1
  fi
  (cd -- "$bottle_dir" && pwd -P)
}

resolve_crossover_root() {
  local explicit="$1"
  if [[ -n "$explicit" ]]; then
    if [[ -d "$explicit/Contents/SharedSupport/CrossOver" ]]; then
      (cd -- "$explicit/Contents/SharedSupport/CrossOver" && pwd -P)
      return 0
    fi
    if [[ -d "$explicit/lib/wine" ]]; then
      (cd -- "$explicit" && pwd -P)
      return 0
    fi
    echo "install.sh: invalid --crossover-app path: $explicit" >&2
    return 1
  fi
  local cand
  for cand in \
    "/Applications/CrossOver.app/Contents/SharedSupport/CrossOver" \
    "${HOME:-/tmp}/Applications/CrossOver.app/Contents/SharedSupport/CrossOver" \
    "/Applications/CrossOver Preview.app/Contents/SharedSupport/CrossOver" \
    "${HOME:-/tmp}/Applications/CrossOver Preview.app/Contents/SharedSupport/CrossOver"; do
    if [[ -d "$cand/lib/wine" ]]; then
      (cd -- "$cand" && pwd -P)
      return 0
    fi
  done
  echo "install.sh: could not locate CrossOver.app; pass --crossover-app <path>" >&2
  return 1
}

read_cxbottle_wine_arch() {
  local conf="$1"
  [[ -f "$conf" ]] || { printf 'win64\n'; return 0; }
  local val
  val=$(awk '
    /^[[:space:]]*\[/ {
      sec = tolower($0)
      sub(/^[[:space:]]*\[/, "", sec)
      sub(/\].*$/, "", sec)
      gsub(/^[[:space:]]+|[[:space:]]+|\r$/, "", sec)
      in_bottle = (sec == "bottle")
      next
    }
    in_bottle && $0 ~ /^[[:space:]]*"WineArch"[[:space:]]*=/ {
      v = $0
      sub(/^[^=]*=/, "", v)
      gsub(/^[[:space:]"]+|[[:space:]"\r]+$/, "", v)
      print tolower(v)
      found = 1
      exit
    }
    END { if (!found) print "win64" }
  ' "$conf" || true)
  printf '%s\n' "${val:-win64}"
}

read_cxbottle_cx_root_line() {
  local conf="$1"
  [[ -f "$conf" ]] || return 0
  awk '
    /^[[:space:]]*\[/ {
      sec = tolower($0)
      sub(/^[[:space:]]*\[/, "", sec)
      sub(/\].*$/, "", sec)
      gsub(/^[[:space:]]+|[[:space:]]+|\r$/, "", sec)
      in_env = (sec == "environmentvariables")
      next
    }
    in_env && $0 ~ /^[[:space:]]*"CX_ROOT"[[:space:]]*=/ {
      print
      exit
    }
  ' "$conf" || true
}

extract_cxbottle_value() {
  local line="$1"
  [[ -n "$line" ]] || return 0
  printf '%s\n' "$line" | sed 's/^[^=]*=[[:space:]]*//; s/^"//; s/"[[:space:]\r]*$//'
}

crossover_overlay_dir() {
  local bottle_dir="$1"
  local root_override="$2"
  local base_root="${root_override:-${HOME:-/tmp}/Library/Application Support/dxca/CrossOverBottles}"
  base_root=$(canonicalize_path "$base_root")
  local leaf hash
  leaf=$(basename -- "$bottle_dir" | tr -cs 'A-Za-z0-9._-' '_' | sed 's/^_*//;s/_*$//')
  [[ -n "$leaf" ]] || leaf="bottle"
  hash=$(printf '%s' "$bottle_dir" | cksum | awk '{print $1}')
  printf '%s/%s-%s\n' "$base_root" "$leaf" "$hash"
}

marker_value() {
  local marker="$1"
  local key="$2"
  [[ -f "$marker" ]] || return 0
  awk -v k="$key" '
    index($0, k "=") == 1 {
      print substr($0, length(k) + 2)
      exit
    }
  ' "$marker" || true
}

update_cxbottle_cx_root() {
  local conf="$1"
  local new_root="$2"
  local tmp="${conf}.dxca-tmp.$$"
  TEMP_FILES+=("$tmp")
  awk -v val="$new_root" '
    BEGIN {
      in_env = 0
      saw_env = 0
      replaced = 0
    }
    /^[[:space:]]*\[/ {
      if (in_env && !replaced) {
        print "\"CX_ROOT\" = \"" val "\""
        replaced = 1
      }
      sec = tolower($0)
      sub(/^[[:space:]]*\[/, "", sec)
      sub(/\].*$/, "", sec)
      gsub(/^[[:space:]]+|[[:space:]]+|\r$/, "", sec)
      in_env = (sec == "environmentvariables")
      if (in_env) saw_env = 1
      print
      next
    }
    in_env && $0 ~ /^[[:space:]]*"CX_ROOT"[[:space:]]*=/ {
      if (!replaced) {
        print "\"CX_ROOT\" = \"" val "\""
        replaced = 1
      }
      next
    }
    { print }
    END {
      if (in_env && !replaced) {
        print "\"CX_ROOT\" = \"" val "\""
      } else if (!saw_env) {
        print ""
        print "[EnvironmentVariables]"
        print "\"CX_ROOT\" = \"" val "\""
      }
    }
  ' "$conf" > "$tmp"
  mv -f -- "$tmp" "$conf"
}

restore_cxbottle_cx_root() {
  local conf="$1"
  local prev_line="$2"
  local tmp="${conf}.dxca-tmp.$$"
  TEMP_FILES+=("$tmp")
  awk -v prev="$prev_line" '
    BEGIN { in_env = 0; restored = 0 }
    /^[[:space:]]*\[/ {
      if (in_env && !restored && prev != "") {
        print prev
        restored = 1
      }
      sec = tolower($0)
      sub(/^[[:space:]]*\[/, "", sec)
      sub(/\].*$/, "", sec)
      gsub(/^[[:space:]]+|[[:space:]]+|\r$/, "", sec)
      in_env = (sec == "environmentvariables")
      print
      next
    }
    in_env && $0 ~ /^[[:space:]]*"CX_ROOT"[[:space:]]*=/ {
      if (prev != "" && !restored) {
        print prev
        restored = 1
      }
      next
    }
    { print }
    END {
      if (in_env && !restored && prev != "") {
        print prev
      }
    }
  ' "$conf" > "$tmp"
  mv -f -- "$tmp" "$conf"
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
  codesign_if_macho "$tmp"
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

shell_quote() {
  local s="$1"
  printf "'%s'" "${s//\'/\'\\\'\'}"
}

copy_pe_unstamped() {
  local src="$1"
  local dst="$2"
  mkdir -p "$(dirname "$dst")"
  cp -f -- "$src" "$dst"
  local mz sig
  mz=$(dd if="$dst" bs=1 count=2 2>/dev/null | od -An -tx1 | tr -d ' \n' || true)
  sig=$(dd if="$dst" bs=1 skip=64 count=16 2>/dev/null || true)
  if [[ "$mz" == "4d5a" && "$sig" == "Wine builtin DLL" ]]; then
    dd if=/dev/zero of="$dst" bs=1 seek=64 count=32 conv=notrunc 2>/dev/null
  fi
}

if (( NOTPROTON_MODE )); then
  NP_BASE="${NOTPROTON_DIR:-${HOME:-/tmp}/Library/Application Support/notproton}"
  NP_DXCA="$NP_BASE/dxca"
  NP_MARKER="$NP_DXCA/.dxca-notproton"
  NP_PLUGIN="$NP_BASE/plugins/dxca.conf"
  NP_VARIANT="$NP_BASE/variants/dxca-bridge.conf"

  if (( UNINSTALL )); then
    if [[ -e "$NP_DXCA" && ! -f "$NP_MARKER" ]]; then
      echo "install.sh: refusing to remove unmarked directory $NP_DXCA" >&2
      exit 1
    fi
    rm -f -- "$NP_PLUGIN" "$NP_VARIANT"
    if [[ -d "$NP_DXCA" ]]; then
      rm -rf -- "$NP_DXCA"
    fi
    echo "[dxca-install] uninstalled NotProton plugin from $NP_BASE"
    exit 0
  fi

  if [[ -e "$NP_DXCA" && ! -f "$NP_MARKER" ]]; then
    echo "install.sh: refusing to overwrite unmarked directory $NP_DXCA" >&2
    exit 1
  fi

  NP_CONF_SRC="$SCRIPT_DIR/notproton/dxca.conf"
  NP_VAR_SRC="$SCRIPT_DIR/notproton/dxca-bridge.conf"
  if [[ ! -f "$NP_CONF_SRC" || ! -f "$NP_VAR_SRC" ]]; then
    echo "install.sh: missing NotProton manifests under $SCRIPT_DIR/notproton/" >&2
    exit 2
  fi

  NP_UNIX_ARCHES=()
  if [[ "$UNIX_ARCH" == "auto" ]]; then
    for cand in aarch64 x86_64; do
      if [[ -f "$SCRIPT_DIR/unix/${cand}-unix/winedxca.so" ]]; then
        NP_UNIX_ARCHES+=("$cand")
      fi
    done
  else
    if [[ ! -f "$SCRIPT_DIR/unix/${UNIX_ARCH}-unix/winedxca.so" ]]; then
      echo "install.sh: missing $SCRIPT_DIR/unix/${UNIX_ARCH}-unix/winedxca.so" >&2
      exit 2
    fi
    NP_UNIX_ARCHES=("$UNIX_ARCH")
  fi
  if (( ${#NP_UNIX_ARCHES[@]} == 0 )); then
    echo "install.sh: no unix/*/winedxca.so found in bundle $SCRIPT_DIR" >&2
    exit 2
  fi

  NP_STAGE_ARCHES=()
  for pe_sub in i386-windows x86_64-windows; do
    if [[ -d "$SCRIPT_DIR/pe/$pe_sub" ]]; then
      for req in winedxca.dll openal32.dll dsound.dll; do
        if [[ ! -f "$SCRIPT_DIR/pe/$pe_sub/$req" ]]; then
          echo "install.sh: missing required binary $SCRIPT_DIR/pe/$pe_sub/$req" >&2
          exit 2
        fi
      done
      NP_STAGE_ARCHES+=("$pe_sub")
    fi
  done
  if (( ${#NP_STAGE_ARCHES[@]} == 0 )); then
    echo "install.sh: need at least one of pe/i386-windows or pe/x86_64-windows for NotProton plugin" >&2
    exit 2
  fi

  mkdir -p "$NP_BASE/plugins" "$NP_BASE/variants"
  rm -rf -- "$NP_DXCA"
  mkdir -p "$NP_DXCA/bridge"

  for uarch in "${NP_UNIX_ARCHES[@]}"; do
    udst="$NP_DXCA/bridge/${uarch}-unix"
    mkdir -p "$udst"
    so_tmp="$udst/winedxca.so.dxca_tmp.$$"
    TEMP_FILES+=("$so_tmp")
    cp -f -- "$SCRIPT_DIR/unix/${uarch}-unix/winedxca.so" "$so_tmp"
    codesign_if_macho "$so_tmp"
    mv -f -- "$so_tmp" "$udst/winedxca.so"
  done

  for barch in i386-windows x86_64-windows aarch64-windows; do
    if [[ -f "$SCRIPT_DIR/pe/$barch/winedxca.dll" ]]; then
      mkdir -p "$NP_DXCA/bridge/$barch"
      cp -f -- "$SCRIPT_DIR/pe/$barch/winedxca.dll" "$NP_DXCA/bridge/$barch/winedxca.dll"
    fi
  done

  NP_CORE_DLLS=(avrt.dll dxcaasio.dll openal32.dll dsound.dll dsdmo.dll)
  NP_WASAPI_DLLS=(mmdevapi.dll)
  NP_XA2_DLLS=(xaudio2_0.dll xaudio2_1.dll xaudio2_2.dll xaudio2_3.dll xaudio2_4.dll xaudio2_5.dll xaudio2_6.dll xaudio2_7.dll xaudio2_8.dll xaudio2_9.dll xaudio2_9redist.dll x3daudio1_0.dll x3daudio1_1.dll x3daudio1_2.dll x3daudio1_3.dll x3daudio1_4.dll x3daudio1_5.dll x3daudio1_6.dll x3daudio1_7.dll xapofx1_0.dll xapofx1_1.dll xapofx1_2.dll xapofx1_3.dll xapofx1_4.dll xapofx1_5.dll)
  NP_SAPI_DLLS=(sapi.dll)

  stage_notproton_group() {
    local grp="$1"; shift
    local pe_sub dll
    for pe_sub in "${NP_STAGE_ARCHES[@]}"; do
      for dll in "$@"; do
        if [[ -f "$SCRIPT_DIR/pe/$pe_sub/$dll" ]]; then
          copy_pe_unstamped "$SCRIPT_DIR/pe/$pe_sub/$dll" "$NP_DXCA/$grp/$pe_sub/$dll"
        fi
      done
    done
  }

  stage_notproton_group core "${NP_CORE_DLLS[@]}"
  stage_notproton_group wasapi "${NP_WASAPI_DLLS[@]}"
  stage_notproton_group xaudio2 "${NP_XA2_DLLS[@]}"
  stage_notproton_group dmusic "${DMUSIC_DLLS[@]}"
  stage_notproton_group xact "${XACT_DLLS[@]}"
  stage_notproton_group sapi "${NP_SAPI_DLLS[@]}"

  printf 'installed_from=%s\nunix_arches=%s\n' "$SCRIPT_DIR" "${NP_UNIX_ARCHES[*]}" > "$NP_MARKER"
  cp -f -- "$NP_CONF_SRC" "$NP_PLUGIN"
  cp -f -- "$NP_VAR_SRC" "$NP_VARIANT"
  echo "[dxca-install] installed NotProton plugin into $NP_BASE (unix=${NP_UNIX_ARCHES[*]} stage=${NP_STAGE_ARCHES[*]})"
  echo "[dxca-install] restart Steam, then enable 'dxca Audio' under Game -> Properties -> Compatibility."
  exit 0
fi

detect_prefix_sys32_arch() {
  local sys32="$1"
  local default_unix="${2:-}"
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
  if [[ "$default_unix" == "aarch64" && -d "$SCRIPT_DIR/pe/aarch64-windows" ]]; then
    echo "aarch64-windows"
  elif [[ -d "$SCRIPT_DIR/pe/x86_64-windows" ]]; then
    echo "x86_64-windows"
  elif [[ -d "$SCRIPT_DIR/pe/aarch64-windows" ]]; then
    echo "aarch64-windows"
  else
    echo "i386-windows"
  fi
}

if [[ -n "$CROSSOVER_BOTTLE" ]]; then

  bottle_dir=$(resolve_crossover_bottle "$CROSSOVER_BOTTLE")
  overlay_dir=$(crossover_overlay_dir "$bottle_dir" "$OVERLAY_ROOT")
  marker="$overlay_dir/.dxca-overlay"
  conf="$bottle_dir/cxbottle.conf"

  if (( UNINSTALL )); then
    if [[ ! -f "$marker" ]]; then
      echo "install.sh: refusing to uninstall; missing overlay marker $marker" >&2
      exit 1
    fi
    prev_cx_root=$(marker_value "$marker" "prev_cx_root")
    restore_cxbottle_cx_root "$conf" "$prev_cx_root"
    for win_sub in drive_c/windows/syswow64 drive_c/windows/system32; do
      if [[ -d "$bottle_dir/$win_sub" ]]; then
        for dll in "${ALL_DLLS[@]}"; do
          uninstall_target "$bottle_dir/$win_sub/$dll"
        done
      fi
      if [[ -d "$bottle_dir/$win_sub/Speech/Common" ]]; then
        uninstall_target "$bottle_dir/$win_sub/Speech/Common/sapi.dll"
      fi
    done
    rm -rf -- "$overlay_dir"
    echo "[dxca-install] uninstalled CrossOver overlay for bottle $bottle_dir"
    exit 0
  fi

  prev_cx_root=""
  cx_root=""
  if [[ -f "$marker" ]]; then
    prev_cx_root=$(marker_value "$marker" "prev_cx_root")
    base_cx_root=$(marker_value "$marker" "cx_root")
    if [[ -n "$CROSSOVER_APP" ]]; then
      cx_root=$(resolve_crossover_root "$CROSSOVER_APP")
    elif [[ -n "$base_cx_root" && -d "$base_cx_root/lib/wine" && "$base_cx_root" != "$overlay_dir" ]]; then
      cx_root=$(canonicalize_path "$base_cx_root")
    else
      cx_root=$(resolve_crossover_root "")
    fi
  else
    prev_cx_root=$(read_cxbottle_cx_root_line "$conf")
    if [[ -n "$CROSSOVER_APP" ]]; then
      cx_root=$(resolve_crossover_root "$CROSSOVER_APP")
    else
      existing_cx_val=$(extract_cxbottle_value "$prev_cx_root")
      if [[ -n "$existing_cx_val" && -d "$existing_cx_val/lib/wine" ]]; then
        existing_cx_canon=$(canonicalize_path "$existing_cx_val")
        if [[ "$existing_cx_canon" != "$overlay_dir" ]]; then
          cx_root="$existing_cx_canon"
          echo "[dxca-install] chaining CrossOver overlay onto existing CX_ROOT: $cx_root"
        fi
      fi
      if [[ -z "$cx_root" ]]; then
        cx_root=$(resolve_crossover_root "")
      fi
    fi
  fi

  case "$overlay_dir/" in
    "$cx_root"/*)
      echo "install.sh: refusing to place overlay inside CrossOver root ($overlay_dir)" >&2
      exit 1
      ;;
  esac
  if [[ -e "$overlay_dir" && ! -f "$marker" ]]; then
    echo "install.sh: overlay directory exists without .dxca-overlay marker: $overlay_dir" >&2
    exit 1
  fi

  # Match CrossOver Preview bin/wine host selection (win64 uses x86_64 when lib/x86_64 exists).
  bottle_wine_arch=$(read_cxbottle_wine_arch "$conf")
  if [[ -e "$cx_root/lib/wine/aarch64-unix/ntdll.so" ]]; then
    if [[ "$bottle_wine_arch" == "win64" && -e "$cx_root/lib/wine/x86_64-unix/ntdll.so" && -d "$cx_root/lib/x86_64" ]]; then
      cx_host_unix="x86_64-unix"
      cx_active_pe="x86_64-windows"
    else
      cx_host_unix="aarch64-unix"
      cx_active_pe="aarch64-windows"
    fi
  elif [[ -e "$cx_root/lib/wine/x86_64-unix/ntdll.so" ]]; then
    cx_host_unix="x86_64-unix"
    cx_active_pe="x86_64-windows"
  else
    echo "install.sh: could not detect host unix directory under $cx_root/lib/wine" >&2
    exit 1
  fi

  if [[ ! -f "$SCRIPT_DIR/unix/$cx_host_unix/winedxca.so" ]]; then
    echo "install.sh: missing required unix provider $SCRIPT_DIR/unix/$cx_host_unix/winedxca.so" >&2
    exit 2
  fi
  # Pre-flight validate required PE binaries before mutating overlay or bottle.
  for pe_req in "$cx_active_pe" i386-windows; do
    if [[ "$pe_req" == "i386-windows" && ! -d "$cx_root/lib/wine/i386-windows" ]]; then
      continue
    fi
    if [[ ! -d "$SCRIPT_DIR/pe/$pe_req" ]]; then
      echo "install.sh: missing required PE directory $SCRIPT_DIR/pe/$pe_req" >&2
      exit 2
    fi
    for dll in "${ENABLED_DLLS[@]}"; do
      if is_required_dll "$dll" && [[ ! -f "$SCRIPT_DIR/pe/$pe_req/$dll" ]]; then
        echo "install.sh: missing required staged binary $SCRIPT_DIR/pe/$pe_req/$dll" >&2
        exit 2
      fi
    done
  done

  if [[ -e "$overlay_dir" ]]; then
    rm -rf -- "$overlay_dir"
  fi
  mkdir -p "$overlay_dir/lib/wine"

  bin_target=""
  if [[ -L "$cx_root/bin" ]]; then
    raw_bin_target=$(readlink "$cx_root/bin")
    case "$raw_bin_target" in
      /*|*/*|"") bin_target="" ;;
      *) bin_target="$raw_bin_target" ;;
    esac
  fi

  for item in "$cx_root"/*; do
    [[ -e "$item" || -L "$item" ]] || continue
    name=$(basename -- "$item")
    case "$name" in
      bin|lib) continue ;;
    esac
    if [[ -n "$bin_target" && "$name" == "$bin_target" ]]; then
      continue
    fi
    ln -s "$item" "$overlay_dir/$name"
  done

  # Anchor wineloader inside a real bin dir (preserving symlinked bin -> CrossOver-Hosted Application).
  if [[ -n "$bin_target" ]]; then
    bin_real_src="$cx_root/$bin_target"
    bin_real_dst="$overlay_dir/$bin_target"
    mkdir -p "$bin_real_dst"
    ln -s "$bin_target" "$overlay_dir/bin"
  else
    bin_real_src="$cx_root/bin"
    bin_real_dst="$overlay_dir/bin"
    mkdir -p "$bin_real_dst"
  fi
  for item in "$bin_real_src"/*; do
    [[ -e "$item" || -L "$item" ]] || continue
    name=$(basename -- "$item")
    if [[ "$name" == "wineloader" ]]; then
      cp -p -- "$item" "$bin_real_dst/$name"
    else
      ln -s "$item" "$bin_real_dst/$name"
    fi
  done

  for item in "$cx_root/lib"/*; do
    [[ -e "$item" || -L "$item" ]] || continue
    name=$(basename -- "$item")
    [[ "$name" == "wine" ]] && continue
    ln -s "$item" "$overlay_dir/lib/$name"
  done

  for item in "$cx_root/lib/wine"/*; do
    [[ -e "$item" || -L "$item" ]] || continue
    name=$(basename -- "$item")
    case "$name" in
      aarch64-unix|x86_64-unix)
        so_cand="$SCRIPT_DIR/unix/$name/winedxca.so"
        if [[ "$name" == "$cx_host_unix" || -f "$so_cand" ]]; then
          [[ -f "$so_cand" ]] || { echo "install.sh: missing unix provider $so_cand" >&2; exit 2; }
          mkdir -p "$overlay_dir/lib/wine/$name"
          # Anchor ntdll.so and wine / wine.app as real copies so Wine init_paths()
          # sets dll_paths[0] to this overlay; skip winedxca.so to prevent write-through.
          for uitem in "$item"/*; do
            [[ -e "$uitem" || -L "$uitem" ]] || continue
            uname=$(basename -- "$uitem")
            case "$uname" in
              winedxca.so) continue ;;
              ntdll.so|wine)
                if [[ -d "$uitem" && ! -L "$uitem" ]]; then
                  cp -Rp -- "$uitem" "$overlay_dir/lib/wine/$name/$uname"
                else
                  cp -p -- "$uitem" "$overlay_dir/lib/wine/$name/$uname"
                fi
                ;;
              wine.app)
                cp -Rp -- "$uitem" "$overlay_dir/lib/wine/$name/$uname"
                ;;
              *)
                ln -s "$uitem" "$overlay_dir/lib/wine/$name/$uname"
                ;;
            esac
          done
          so_dst="$overlay_dir/lib/wine/$name/winedxca.so"
          so_tmp="${so_dst}.dxca_tmp.$$"
          TEMP_FILES+=("$so_tmp")
          cp -f -- "$so_cand" "$so_tmp"
          codesign_if_macho "$so_tmp"
          mv -f -- "$so_tmp" "$so_dst"
        else
          ln -s "$item" "$overlay_dir/lib/wine/$name"
        fi
        ;;
      aarch64-windows|x86_64-windows|arm64ec-windows|i386-windows)
        bdir="$SCRIPT_DIR/pe/$name"
        if [[ -d "$bdir" ]]; then
          mkdir -p "$overlay_dir/lib/wine/$name"
          for pitem in "$item"/*; do
            [[ -e "$pitem" || -L "$pitem" ]] || continue
            pname=$(basename -- "$pitem")
            if is_enabled_dll "$pname"; then
              continue
            fi
            ln -s "$pitem" "$overlay_dir/lib/wine/$name/$pname"
          done
          for dll in "${ENABLED_DLLS[@]}"; do
            if [[ -f "$bdir/$dll" ]]; then
              cp -f -- "$bdir/$dll" "$overlay_dir/lib/wine/$name/$dll"
            fi
          done
        else
          ln -s "$item" "$overlay_dir/lib/wine/$name"
        fi
        ;;
      *)
        ln -s "$item" "$overlay_dir/lib/wine/$name"
        ;;
    esac
  done

  if [[ -d "$bottle_dir/drive_c/windows/syswow64" && -d "$SCRIPT_DIR/pe/i386-windows" ]]; then
    for dll in "${ENABLED_DLLS[@]}"; do
      stage_dll_if_enabled "$SCRIPT_DIR/pe/i386-windows/$dll" "$bottle_dir/drive_c/windows/syswow64/$dll" "$dll"
    done
    prune_disabled_dlls_in_dir "$bottle_dir/drive_c/windows/syswow64"
    if (( INCLUDE_SAPI )) && [[ -d "$bottle_dir/drive_c/windows/syswow64/Speech/Common" ]]; then
      stage_file "$SCRIPT_DIR/pe/i386-windows/sapi.dll" "$bottle_dir/drive_c/windows/syswow64/Speech/Common/sapi.dll" 1
    elif [[ -f "$bottle_dir/drive_c/windows/syswow64/Speech/Common/sapi.dll.dxca_staged" ]]; then
      uninstall_target "$bottle_dir/drive_c/windows/syswow64/Speech/Common/sapi.dll"
    fi
  fi
  if [[ -d "$bottle_dir/drive_c/windows/system32" && -d "$SCRIPT_DIR/pe/$cx_active_pe" ]]; then
    for dll in "${ENABLED_DLLS[@]}"; do
      stage_dll_if_enabled "$SCRIPT_DIR/pe/$cx_active_pe/$dll" "$bottle_dir/drive_c/windows/system32/$dll" "$dll"
    done
    prune_disabled_dlls_in_dir "$bottle_dir/drive_c/windows/system32"
    if (( INCLUDE_SAPI )) && [[ -d "$bottle_dir/drive_c/windows/system32/Speech/Common" ]]; then
      stage_file "$SCRIPT_DIR/pe/$cx_active_pe/sapi.dll" "$bottle_dir/drive_c/windows/system32/Speech/Common/sapi.dll" 1
    elif [[ -f "$bottle_dir/drive_c/windows/system32/Speech/Common/sapi.dll.dxca_staged" ]]; then
      uninstall_target "$bottle_dir/drive_c/windows/system32/Speech/Common/sapi.dll"
    fi
  fi

  {
    printf 'bottle=%s\n' "$bottle_dir"
    printf 'cx_root=%s\n' "$cx_root"
    printf 'prev_cx_root=%s\n' "$prev_cx_root"
    printf 'cx_host_unix=%s\n' "$cx_host_unix"
  } > "$marker"

  if [[ ! -e "$conf.dxca_orig" ]]; then
    cp -p -- "$conf" "$conf.dxca_orig"
  fi
  update_cxbottle_cx_root "$conf" "$overlay_dir"
  echo "[dxca-install] installed CrossOver overlay ($cx_host_unix) into $overlay_dir for bottle $bottle_dir (mmdevapi=$INCLUDE_MMDEVAPI xaudio2=$INCLUDE_XAUDIO2 dmusic=$INCLUDE_DMUSIC xact=$INCLUDE_XACT sapi=$INCLUDE_SAPI)"
  exit 0
fi

# Standalone per-prefix isolated installation (leaves Wine root completely untouched).
if [[ -z "$WINE_ROOT" && -n "$PREFIX" ]]; then
  PREFIX_DIR=$(canonicalize_path "$PREFIX")
  PFX_OVERLAY="$PREFIX_DIR/.dxca"
  PFX_MARKER="$PFX_OVERLAY/.dxca-prefix-overlay"
  PFX_DLLPATH="$PFX_OVERLAY/lib/wine"

  if (( UNINSTALL )); then
    if [[ -e "$PFX_OVERLAY" && ! -f "$PFX_MARKER" ]]; then
      echo "install.sh: refusing to remove unmarked directory $PFX_OVERLAY" >&2
      exit 1
    fi
    for win_sub in drive_c/windows/syswow64 drive_c/windows/system32; do
      if [[ -d "$PREFIX_DIR/$win_sub" ]]; then
        for dll in "${ALL_DLLS[@]}"; do
          uninstall_target "$PREFIX_DIR/$win_sub/$dll"
        done
      fi
      if [[ -d "$PREFIX_DIR/$win_sub/Speech/Common" ]]; then
        uninstall_target "$PREFIX_DIR/$win_sub/Speech/Common/sapi.dll"
      fi
    done
    if [[ -d "$PFX_OVERLAY" ]]; then
      rm -rf -- "$PFX_OVERLAY"
    fi
    echo "[dxca-install] uninstalled per-prefix dxca overlay from $PREFIX_DIR"
    exit 0
  fi

  if [[ -e "$PFX_OVERLAY" && ! -f "$PFX_MARKER" ]]; then
    echo "install.sh: prefix overlay directory exists without .dxca-prefix-overlay marker: $PFX_OVERLAY" >&2
    exit 1
  fi

  PFX_UNIX_ARCHES=()
  if [[ "$UNIX_ARCH" == "auto" ]]; then
    for cand in aarch64 x86_64; do
      if [[ -f "$SCRIPT_DIR/unix/${cand}-unix/winedxca.so" ]]; then
        PFX_UNIX_ARCHES+=("$cand")
      fi
    done
  else
    if [[ ! -f "$SCRIPT_DIR/unix/${UNIX_ARCH}-unix/winedxca.so" ]]; then
      echo "install.sh: missing $SCRIPT_DIR/unix/${UNIX_ARCH}-unix/winedxca.so" >&2
      exit 2
    fi
    PFX_UNIX_ARCHES=("$UNIX_ARCH")
  fi
  if (( ${#PFX_UNIX_ARCHES[@]} == 0 )); then
    echo "install.sh: no unix/*/winedxca.so found in bundle $SCRIPT_DIR" >&2
    exit 2
  fi
  PFX_PRIMARY_UNIX="${PFX_UNIX_ARCHES[0]}"

  PFX_PE_ARCHES=()
  for pe_sub in i386-windows x86_64-windows arm64ec-windows aarch64-windows; do
    if [[ -d "$SCRIPT_DIR/pe/$pe_sub" ]]; then
      PFX_PE_ARCHES+=("$pe_sub")
    fi
  done
  if (( ${#PFX_PE_ARCHES[@]} == 0 )); then
    echo "install.sh: no pe/* directories found in bundle $SCRIPT_DIR" >&2
    exit 2
  fi

  # Pre-flight validation before mutating prefix or .dxca overlay.
  for pe_sub in "${PFX_PE_ARCHES[@]}"; do
    for dll in "${ENABLED_DLLS[@]}"; do
      if is_required_dll "$dll" && [[ ! -f "$SCRIPT_DIR/pe/$pe_sub/$dll" ]]; then
        echo "install.sh: missing required staged binary $SCRIPT_DIR/pe/$pe_sub/$dll" >&2
        exit 2
      fi
    done
  done

  if [[ -d "$PFX_OVERLAY" ]]; then
    rm -rf -- "$PFX_OVERLAY"
  fi
  mkdir -p "$PFX_DLLPATH"

  for uarch in "${PFX_UNIX_ARCHES[@]}"; do
    udst="$PFX_DLLPATH/${uarch}-unix"
    mkdir -p "$udst"
    so_tmp="$udst/winedxca.so.dxca_tmp.$$"
    TEMP_FILES+=("$so_tmp")
    cp -f -- "$SCRIPT_DIR/unix/${uarch}-unix/winedxca.so" "$so_tmp"
    codesign_if_macho "$so_tmp"
    mv -f -- "$so_tmp" "$udst/winedxca.so"
  done

  for pe_sub in "${PFX_PE_ARCHES[@]}"; do
    pdst="$PFX_DLLPATH/$pe_sub"
    mkdir -p "$pdst"
    for dll in "${ENABLED_DLLS[@]}"; do
      if [[ -f "$SCRIPT_DIR/pe/$pe_sub/$dll" ]]; then
        cp -f -- "$SCRIPT_DIR/pe/$pe_sub/$dll" "$pdst/$dll"
      fi
    done
  done

  # Also stage enabled DLLs into drive_c/windows/{syswow64,system32} when initialized,
  # so pre-existing Wine builtin stubs in the prefix resolve to dxca without WINEDLLOVERRIDES.
  if [[ -d "$PREFIX_DIR/drive_c/windows/syswow64" ]]; then
    if [[ -d "$SCRIPT_DIR/pe/i386-windows" ]]; then
      for dll in "${ENABLED_DLLS[@]}"; do
        stage_dll_if_enabled "$SCRIPT_DIR/pe/i386-windows/$dll" "$PREFIX_DIR/drive_c/windows/syswow64/$dll" "$dll"
      done
      prune_disabled_dlls_in_dir "$PREFIX_DIR/drive_c/windows/syswow64"
      if (( INCLUDE_SAPI )) && [[ -d "$PREFIX_DIR/drive_c/windows/syswow64/Speech/Common" ]]; then
        stage_file "$SCRIPT_DIR/pe/i386-windows/sapi.dll" "$PREFIX_DIR/drive_c/windows/syswow64/Speech/Common/sapi.dll" 1
      elif [[ -f "$PREFIX_DIR/drive_c/windows/syswow64/Speech/Common/sapi.dll.dxca_staged" ]]; then
        uninstall_target "$PREFIX_DIR/drive_c/windows/syswow64/Speech/Common/sapi.dll"
      fi
    fi
    PFX_SYS32_PE_SUB=$(detect_prefix_sys32_arch "$PREFIX_DIR/drive_c/windows/system32" "$PFX_PRIMARY_UNIX")
  else
    PFX_SYS32_PE_SUB="i386-windows"
  fi
  if [[ -d "$PREFIX_DIR/drive_c/windows/system32" && -d "$SCRIPT_DIR/pe/$PFX_SYS32_PE_SUB" ]]; then
    for dll in "${ENABLED_DLLS[@]}"; do
      stage_dll_if_enabled "$SCRIPT_DIR/pe/$PFX_SYS32_PE_SUB/$dll" "$PREFIX_DIR/drive_c/windows/system32/$dll" "$dll"
    done
    prune_disabled_dlls_in_dir "$PREFIX_DIR/drive_c/windows/system32"
    if (( INCLUDE_SAPI )) && [[ -d "$PREFIX_DIR/drive_c/windows/system32/Speech/Common" ]]; then
      stage_file "$SCRIPT_DIR/pe/$PFX_SYS32_PE_SUB/sapi.dll" "$PREFIX_DIR/drive_c/windows/system32/Speech/Common/sapi.dll" 1
    elif [[ -f "$PREFIX_DIR/drive_c/windows/system32/Speech/Common/sapi.dll.dxca_staged" ]]; then
      uninstall_target "$PREFIX_DIR/drive_c/windows/system32/Speech/Common/sapi.dll"
    fi
  fi

  q_pfx=$(shell_quote "$PREFIX_DIR")
  q_dll=$(shell_quote "$PFX_DLLPATH")
  cat > "$PFX_OVERLAY/env.sh" <<EOF
# Source this file to run Wine against this prefix with dxca isolated via WINEDLLPATH.
export WINEPREFIX=${q_pfx}
_dxca_dllpath=${q_dll}
case ":\${WINEDLLPATH:-}:" in
  *":\${_dxca_dllpath}:"*) ;;
  *) export WINEDLLPATH="\${_dxca_dllpath}\${WINEDLLPATH:+:\${WINEDLLPATH}}" ;;
esac
unset _dxca_dllpath
EOF

  cat > "$PFX_OVERLAY/dxca-wine" <<EOF
#!/usr/bin/env sh
set -eu
export WINEPREFIX=${q_pfx}
_dxca_dllpath=${q_dll}
case ":\${WINEDLLPATH:-}:" in
  *":\${_dxca_dllpath}:"*) ;;
  *) export WINEDLLPATH="\${_dxca_dllpath}\${WINEDLLPATH:+:\${WINEDLLPATH}}" ;;
esac
unset _dxca_dllpath
if [ "\$#" -eq 0 ]; then
  echo "Usage: \$0 <wine-binary> [args...]" >&2
  exit 2
fi
exec "\$@"
EOF
  chmod 755 "$PFX_OVERLAY/dxca-wine"

  {
    printf 'prefix=%s\n' "$PREFIX_DIR"
    printf 'unix_arches=%s\n' "${PFX_UNIX_ARCHES[*]}"
    printf 'pe_arches=%s\n' "${PFX_PE_ARCHES[*]}"
  } > "$PFX_MARKER"

  echo "[dxca-install] installed isolated per-prefix overlay into $PFX_OVERLAY (unix=${PFX_UNIX_ARCHES[*]} pe=${PFX_PE_ARCHES[*]} mmdevapi=$INCLUDE_MMDEVAPI xaudio2=$INCLUDE_XAUDIO2 dmusic=$INCLUDE_DMUSIC xact=$INCLUDE_XACT sapi=$INCLUDE_SAPI)"
  echo "[dxca-install] launch with: \"$PFX_OVERLAY/dxca-wine\" wine <app.exe>  (or: source \"$PFX_OVERLAY/env.sh\")"
  exit 0
fi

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

for uarch in "${UNIX_ARCHES[@]}"; do
  UNIX_SRC="$SCRIPT_DIR/unix/${uarch}-unix/winedxca.so"
  if [[ ! -f "$UNIX_SRC" ]]; then
    echo "install.sh: missing $UNIX_SRC" >&2
    exit 2
  fi
done

PREFIX_SYS32_PE_SUB=""
if [[ -n "$PREFIX" ]]; then
  if [[ -d "$PREFIX/drive_c/windows/syswow64" ]]; then
    PREFIX_SYS32_PE_SUB=$(detect_prefix_sys32_arch "$PREFIX/drive_c/windows/system32" "$PRIMARY_UNIX_ARCH")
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
