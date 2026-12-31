#!/usr/bin/env bash
set -euo pipefail

usage() {
  cat <<'EOF'
Usage:
  install-notproton.sh [options]

Options:
  --notproton-dir <path>  NotProton support directory
                          (default: ~/Library/Application Support/notproton)
  --uninstall             Remove dxca NotProton plugin, variant, and staged binaries
  -h, --help              Show this help
EOF
}

SCRIPT_DIR=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
NP_DIR="${HOME:-/tmp}/Library/Application Support/notproton"
UNINSTALL=0

while (( $# > 0 )); do
  case "$1" in
    --notproton-dir)
      if (( $# < 2 )) || [[ -z "${2:-}" || "${2:-}" == -* ]]; then
        echo "install-notproton.sh: --notproton-dir requires a path value" >&2; usage >&2; exit 2
      fi
      NP_DIR="$2"; shift 2 ;;
    --uninstall) UNINSTALL=1; shift ;;
    -h|--help) usage; exit 0 ;;
    *) echo "install-notproton.sh: unknown option: $1" >&2; usage >&2; exit 2 ;;
  esac
done

codesign_if_macho() {
  local target="$1"
  [[ -f "$target" ]] || return 0
  command -v codesign >/dev/null 2>&1 || return 0
  local magic
  magic=$(dd if="$target" bs=1 count=4 2>/dev/null | od -An -tx1 | tr -d ' \n' || true)
  case "$magic" in
    cffaedfe|cefaedfe|cafebabe|bebafeca|fedcfaed|fedccefa)
      codesign --force --sign - "$target" >/dev/null 2>&1 || \
        echo "[dxca-notproton] warning: ad-hoc codesign failed for $target" >&2
      ;;
  esac
}

DST_DXCA="$NP_DIR/dxca"
DST_MARKER="$DST_DXCA/.dxca-notproton"
DST_PLUGIN="$NP_DIR/plugins/dxca.conf"
DST_VARIANT="$NP_DIR/variants/dxca-bridge.conf"

if (( UNINSTALL )); then
  if [[ -e "$DST_DXCA" && ! -f "$DST_MARKER" ]]; then
    echo "install-notproton.sh: refusing to remove unmarked directory $DST_DXCA" >&2
    exit 1
  fi
  rm -f -- "$DST_PLUGIN" "$DST_VARIANT"
  if [[ -d "$DST_DXCA" ]]; then
    rm -rf -- "$DST_DXCA"
  fi
  echo "[dxca-notproton] uninstalled dxca plugin from $NP_DIR"
  exit 0
fi

for req in "$SCRIPT_DIR/plugins/dxca.conf" "$SCRIPT_DIR/variants/dxca-bridge.conf" "$SCRIPT_DIR/dxca/bridge"; do
  if [[ ! -e "$req" ]]; then
    echo "install-notproton.sh: missing required bundle asset: $req" >&2
    exit 2
  fi
done

if [[ -e "$DST_DXCA" && ! -f "$DST_MARKER" ]]; then
  echo "install-notproton.sh: refusing to overwrite unmarked directory $DST_DXCA" >&2
  exit 1
fi

mkdir -p "$NP_DIR/plugins" "$NP_DIR/variants"
rm -rf -- "$DST_DXCA"
cp -R -- "$SCRIPT_DIR/dxca" "$DST_DXCA"

for so in "$DST_DXCA"/bridge/*-unix/winedxca.so; do
  [[ -f "$so" ]] || continue
  codesign_if_macho "$so"
done

printf 'installed_from=%s\n' "$SCRIPT_DIR" > "$DST_MARKER"
cp -f -- "$SCRIPT_DIR/plugins/dxca.conf" "$DST_PLUGIN"
cp -f -- "$SCRIPT_DIR/variants/dxca-bridge.conf" "$DST_VARIANT"

echo "[dxca-notproton] installed dxca plugin into $NP_DIR"
echo "[dxca-notproton] restart Steam, then enable 'dxca Audio' under Game -> Properties -> Compatibility."
