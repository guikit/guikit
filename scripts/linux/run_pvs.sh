#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "${SCRIPT_DIR}/../.." && pwd)"
REPO_NAME="$(basename "${REPO_ROOT}")"
BUILD_DIR="${REPO_ROOT}/build-pvs"
REPORT_DIR="${BUILD_DIR}/report"

ANALYZER="GA:1,2"
INCLUDE_TESTS=0
GEN_HTML=0
CLEAN=0

while [[ $# -gt 0 ]]; do
    case "$1" in
        -a|--analyzer)      ANALYZER="$2"; shift 2 ;;
        --include-tests)    INCLUDE_TESTS=1; shift ;;
        --html)             GEN_HTML=1; shift ;;
        --clean)            CLEAN=1; shift ;;
        *) echo "Unknown argument: $1" >&2; exit 1 ;;
    esac
done

if ! command -v pvs-studio-analyzer >/dev/null 2>&1 || ! command -v plog-converter >/dev/null 2>&1; then
    echo "PVS-Studio CLI (pvs-studio-analyzer / plog-converter) not found in PATH." >&2
    exit 1
fi

[[ "${CLEAN}" -eq 1 ]] && rm -rf "${BUILD_DIR}"
mkdir -p "${BUILD_DIR}" "${REPORT_DIR}"
JOBS="$(getconf _NPROCESSORS_ONLN 2>/dev/null || echo 4)"

echo "==> [${REPO_NAME}] Configuring & building with compile_commands.json..."
cmake -S "${REPO_ROOT}" -B "${BUILD_DIR}" \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_EXPORT_COMPILE_COMMANDS=ON
cmake --build "${BUILD_DIR}" -j "${JOBS}"

RAW_LOG="${REPORT_DIR}/pvs-raw.log"
rm -f "${RAW_LOG}"

PVS_ARGS=(
    analyze
    -f "${BUILD_DIR}/compile_commands.json"
    -o "${RAW_LOG}"
    -j "${JOBS}"
    -e "${BUILD_DIR}/_deps"
)
if [[ -f "${REPO_ROOT}/.pvsconfig" ]]; then
    PVS_ARGS+=(--cfg "${REPO_ROOT}/.pvsconfig")
fi

echo "==> [${REPO_NAME}] Running PVS-Studio (${ANALYZER})..."
pvs-studio-analyzer "${PVS_ARGS[@]}"

CONV_ARGS=(
    -a "${ANALYZER}"
    -r "${REPO_ROOT}"
    -t errorfile,totals
    -o "${REPORT_DIR}/pvs-summary.txt"
    -e "${BUILD_DIR}/_deps"
)
if [[ "${INCLUDE_TESTS}" -eq 0 && -d "${REPO_ROOT}/tests" ]]; then
    CONV_ARGS+=(-e "${REPO_ROOT}/tests")
fi

set +e
plog-converter -w "${CONV_ARGS[@]}" "${RAW_LOG}"
CONV_EXIT=$?
set -e

if [[ "${GEN_HTML}" -eq 1 ]]; then
    rm -rf "${REPORT_DIR}/fullhtml"
    plog-converter -a "${ANALYZER}" -t fullhtml -o "${REPORT_DIR}/fullhtml" "${RAW_LOG}" >/dev/null
fi

cat "${REPORT_DIR}/pvs-summary.txt"

if [[ "${CONV_EXIT}" -eq 2 ]]; then
    echo "==> [${REPO_NAME}] PVS-Studio found warnings (${ANALYZER}). See ${REPORT_DIR}" >&2
    exit 2
elif [[ "${CONV_EXIT}" -ne 0 ]]; then
    echo "==> [${REPO_NAME}] plog-converter failed with exit code ${CONV_EXIT}" >&2
    exit "${CONV_EXIT}"
fi

echo "==> [${REPO_NAME}] PVS-Studio PASSED (0 warnings for ${ANALYZER})"
