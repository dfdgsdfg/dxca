#!/usr/bin/env bash
set -euo pipefail

STRICT=0
for arg in "$@"; do
  case "$arg" in
    --strict) STRICT=1 ;;
    *)
      echo "usage: $0 [--strict]" >&2
      exit 2
      ;;
  esac
done

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "${SCRIPT_DIR}/../.." && pwd)"

CXX_CANDIDATES=()
if [[ -n "${DXCA_FUZZ_CXX:-}" ]]; then
  CXX_CANDIDATES+=("${DXCA_FUZZ_CXX}")
fi
CXX_CANDIDATES+=(
  "/opt/homebrew/opt/llvm/bin/clang++"
  "/usr/local/opt/llvm/bin/clang++"
)

FUZZ_CXX=""
TMP_DIR="$(mktemp -d "${TMPDIR:-/tmp}/dxca_libfuzzer.XXXXXX")"
trap 'rm -rf "${TMP_DIR}"' EXIT

for cand in "${CXX_CANDIDATES[@]}"; do
  if [[ -x "${cand}" ]]; then
    if "${cand}" -x c++ -std=c++23 -fsanitize=fuzzer,address,undefined - -o "${TMP_DIR}/probe" <<'EOF' >/dev/null 2>&1
#include <cstddef>
#include <cstdint>
extern "C" int LLVMFuzzerTestOneInput(const uint8_t*, size_t) { return 0; }
EOF
    then
      FUZZ_CXX="${cand}"
      break
    fi
  fi
done

if [[ -z "${FUZZ_CXX}" ]]; then
  if [[ "${STRICT}" -eq 1 ]]; then
    echo "libfuzzer smoke: ERROR: no clang++ supporting -fsanitize=fuzzer,address,undefined found" >&2
    exit 1
  fi
  echo "libfuzzer smoke: SKIP (clang++ with libFuzzer+ASan+UBSan unavailable)"
  exit 77
fi

FUZZ_BIN="${TMP_DIR}/dxca_codec_parser_fuzzer"
FUZZ_RUNS="${DXCA_FUZZ_RUNS:-4000}"

"${FUZZ_CXX}" \
  -std=c++23 -O1 -g -fno-omit-frame-pointer \
  -fsanitize=fuzzer,address,undefined \
  -I"${REPO_ROOT}/include" \
  -I"${REPO_ROOT}/src" \
  -I"${REPO_ROOT}/tests/verification/fuzz" \
  "${REPO_ROOT}/tests/verification/fuzz/codec_parser_libfuzzer.cpp" \
  "${REPO_ROOT}/src/dxca/dsp/pcm_decode.cpp" \
  "${REPO_ROOT}/src/dxca/dsp/efx_dsp_rt.cpp" \
  "${REPO_ROOT}/src/dxca/dsp/mixer_rt.cpp" \
  "${REPO_ROOT}/src/dxca/dsp/hrtf_hrir.cpp" \
  "${REPO_ROOT}/src/dxca/protocol/control_ring_state.cpp" \
  -o "${FUZZ_BIN}"

"${FUZZ_BIN}" -seed=1 -runs="${FUZZ_RUNS}" -max_len=2048 -timeout=5
echo "libfuzzer smoke ok: runs=${FUZZ_RUNS} compiler=${FUZZ_CXX}"
