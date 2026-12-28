#!/usr/bin/env bash
# Launch NumKit CLI (`numkit`) from `numkit/bundle`, automatically locating
# (and building if missing or with --build) `numkit_cli` and staged plugins.
#
# Usage:
#   scripts/linux/run_cli.sh [Release|Debug|RelWithDebInfo|MinSizeRel] [--build] [--build-dir DIR] [--] [numkit args...]
#
# Examples:
#   ./scripts/linux/run_cli.sh
#   ./scripts/linux/run_cli.sh -e 'disp(2 + 2)'
#   ./scripts/linux/run_cli.sh --build build path/to/app.nk --run
#   ./scripts/linux/run_cli.sh -- --help

set -euo pipefail

SCRIPT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
BUNDLE_DIR="$(cd -- "${SCRIPT_DIR}/../.." && pwd)"
BUILD_DIR="${NUMKIT_BUILD_DIR:-${BUNDLE_DIR}/build}"
CONFIG="Release"
FORCE_BUILD=0
CLI_ARGS=()

print_usage() {
    cat <<'EOF'
Usage: scripts/linux/run_cli.sh [Release|Debug|RelWithDebInfo|MinSizeRel] [--build] [--build-dir DIR] [--] [numkit args...]

Options:
  Release|Debug|RelWithDebInfo|MinSizeRel  Build configuration (default: Release)
  --build                                  Build/update numkit_cli and staged plugins before launching
  --build-dir DIR                          Override CMake build directory (default: <bundle>/build or $NUMKIT_BUILD_DIR)
  --                                       Stop runner option parsing and forward all remaining arguments to numkit
  -h, --help                               Show this help message

Use -- --help to pass --help to numkit.
Examples:
  ./scripts/linux/run_cli.sh -e 'disp(2 + 2)'
  ./scripts/linux/run_cli.sh build app.nk --run
  ./scripts/linux/run_cli.sh codegen app.nk
EOF
}

while [[ $# -gt 0 ]]; do
    case "$1" in
        --)
            shift
            CLI_ARGS=("$@")
            break
            ;;
        Release|Debug|RelWithDebInfo|MinSizeRel)
            CONFIG="$1"
            shift
            ;;
        --build)
            FORCE_BUILD=1
            shift
            ;;
        --build-dir)
            if [[ $# -lt 2 ]]; then
                echo "[numkit-cli] ERROR: --build-dir requires a path" >&2
                exit 2
            fi
            BUILD_DIR="$2"
            shift 2
            ;;
        --build-dir=*)
            BUILD_DIR="${1#*=}"
            shift
            ;;
        -h|--help)
            print_usage
            exit 0
            ;;
        *)
            CLI_ARGS=("$@")
            break
            ;;
    esac
done

resolve_cli() {
    CLI_BIN=""
    if [[ -x "${BUILD_DIR}/bin/${CONFIG}/numkit" ]]; then
        CLI_BIN="${BUILD_DIR}/bin/${CONFIG}/numkit"
    elif [[ -x "${BUILD_DIR}/bin/numkit" ]]; then
        CLI_BIN="${BUILD_DIR}/bin/numkit"
    fi
}

resolve_cli

NEED_BUILD="${FORCE_BUILD}"
if [[ -z "${CLI_BIN}" ]]; then
    NEED_BUILD=1
fi

if [[ "${NEED_BUILD}" -eq 1 ]]; then
    NEED_CONFIGURE=0
    if [[ ! -f "${BUILD_DIR}/CMakeCache.txt" ]]; then
        NEED_CONFIGURE=1
    else
        grep -qx "NUMKIT_BUILD_CLI:BOOL=ON" "${BUILD_DIR}/CMakeCache.txt" || NEED_CONFIGURE=1
    fi
    if [[ "${NEED_CONFIGURE}" -eq 1 ]]; then
        echo "[numkit-cli] Configuring CMake in ${BUILD_DIR} (${CONFIG})..."
        cmake -S "${BUNDLE_DIR}" -B "${BUILD_DIR}" \
            -DCMAKE_BUILD_TYPE="${CONFIG}" \
            -DNUMKIT_BUILD_CLI=ON
    fi
    echo "[numkit-cli] Building numkit_cli and plugins (${CONFIG})..."
    cmake --build "${BUILD_DIR}" --config "${CONFIG}" \
        --target numkit_cli numkit_stage_plugins --parallel
    resolve_cli
fi

if [[ -z "${CLI_BIN}" ]]; then
    echo "[numkit-cli] ERROR: numkit binary not found under ${BUILD_DIR}/bin" >&2
    exit 1
fi

exec "${CLI_BIN}" ${CLI_ARGS[@]+"${CLI_ARGS[@]}"}
