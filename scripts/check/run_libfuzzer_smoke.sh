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
SEED_DUMP_BIN="${TMP_DIR}/dxca_seed_dumper"
CORPUS_DIR="${TMP_DIR}/corpus"
FUZZ_RUNS="${DXCA_FUZZ_RUNS:-4000}"

"${FUZZ_CXX}" \
  -std=c++23 -O1 -g -fno-omit-frame-pointer \
  -fsanitize=fuzzer,address,undefined \
  -I"${REPO_ROOT}/include" \
  -I"${REPO_ROOT}/src/dxca" \
  -I"${REPO_ROOT}/src/avrt" \
  -I"${REPO_ROOT}/src/dmusic" \
  -I"${REPO_ROOT}/src/dsound" \
  -I"${REPO_ROOT}/src/openal" \
  -I"${REPO_ROOT}/src/sapi" \
  -I"${REPO_ROOT}/src/wasapi" \
  -I"${REPO_ROOT}/src/xact" \
  -I"${REPO_ROOT}/src/xaudio2" \
  -I"${REPO_ROOT}/tests/verification/fuzz" \
  "${REPO_ROOT}/tests/verification/fuzz/codec_parser_libfuzzer.cpp" \
  "${REPO_ROOT}/src/dxca/dsp/pcm_decode.cpp" \
  "${REPO_ROOT}/src/dxca/dsp/efx_dsp_rt.cpp" \
  "${REPO_ROOT}/src/dxca/dsp/mixer_rt.cpp" \
  "${REPO_ROOT}/src/dxca/dsp/hrtf_hrir.cpp" \
  "${REPO_ROOT}/src/dxca/protocol/control_ring_state.cpp" \
  -o "${FUZZ_BIN}"

# Seed libFuzzer with structure-aware minimal valid seeds across all 16 domains.
mkdir -p "${CORPUS_DIR}"
if [[ -x "${REPO_ROOT}/build/tests/verification/dxca-parser-adversarial-spec" ]]; then
  "${REPO_ROOT}/build/tests/verification/dxca-parser-adversarial-spec" --dump-seeds "${CORPUS_DIR}"
else
  "${FUZZ_CXX}" -std=c++23 -O1 \
    -I"${REPO_ROOT}/include" \
    -I"${REPO_ROOT}/src/dxca" \
    -I"${REPO_ROOT}/src/avrt" \
    -I"${REPO_ROOT}/src/dmusic" \
    -I"${REPO_ROOT}/src/dsound" \
    -I"${REPO_ROOT}/src/openal" \
    -I"${REPO_ROOT}/src/sapi" \
    -I"${REPO_ROOT}/src/wasapi" \
    -I"${REPO_ROOT}/src/xact" \
    -I"${REPO_ROOT}/src/xaudio2" \
    -I"${REPO_ROOT}/tests/native/support" -I"${REPO_ROOT}/tests/verification/fuzz" \
    "${REPO_ROOT}/tests/verification/fuzz/parser_adversarial_spec.cpp" \
    "${REPO_ROOT}/src/dxca/dsp/pcm_decode.cpp" \
    "${REPO_ROOT}/src/dxca/dsp/efx_dsp_rt.cpp" \
    "${REPO_ROOT}/src/dxca/dsp/mixer_rt.cpp" \
    "${REPO_ROOT}/src/dxca/dsp/hrtf_hrir.cpp" \
    "${REPO_ROOT}/src/dxca/protocol/control_ring_state.cpp" \
    -o "${SEED_DUMP_BIN}"
  "${SEED_DUMP_BIN}" --dump-seeds "${CORPUS_DIR}"
fi

set +e
ASAN_OPTIONS="${ASAN_OPTIONS:-halt_on_error=1:abort_on_error=1:print_summary=1:detect_leaks=0}" \
UBSAN_OPTIONS="${UBSAN_OPTIONS:-halt_on_error=1:abort_on_error=1:print_summary=1:print_stacktrace=1}" \
"${FUZZ_BIN}" "${CORPUS_DIR}" -artifact_prefix="${TMP_DIR}/" -seed=1 -runs="${FUZZ_RUNS}" -max_len=2048 -timeout=5
rc=$?
set -e
if [[ "${rc}" -ne 0 ]]; then
  echo "libfuzzer smoke FAILED: fuzzer exited with status ${rc} (mapped to 1 so Meson never treats exit 77 as SKIP)" >&2
  exit 1
fi
echo "libfuzzer smoke ok: runs=${FUZZ_RUNS} compiler=${FUZZ_CXX}"
