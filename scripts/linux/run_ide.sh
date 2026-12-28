#!/usr/bin/env bash
# Launch NumKit Desktop IDE (`numkit_ide`) from `numkit/bundle`, automatically
# locating (and building if missing) both `numkit_ide` and the matching `numkit`
# engine executable + staged plugins.
#
# Usage:
#   scripts/linux/run_ide.sh [Release|Debug|RelWithDebInfo] [--build] [--build-dir DIR] [IDE args...]
#
# Examples:
#   ./scripts/linux/run_ide.sh
#   ./scripts/linux/run_ide.sh --light
#   ./scripts/linux/run_ide.sh Debug --build

set -euo pipefail

SCRIPT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
BUNDLE_DIR="$(cd -- "${SCRIPT_DIR}/../.." && pwd)"
BUILD_DIR="${NUMKIT_BUILD_DIR:-${BUNDLE_DIR}/build}"
CONFIG="Release"
FORCE_BUILD=0
HAS_EXPLICIT_EXE=0
IDE_ARGS=()

print_usage() {
    cat <<'EOF'
Usage: scripts/linux/run_ide.sh [Release|Debug|RelWithDebInfo] [--build] [--build-dir DIR] [IDE args...]

Options:
  Release|Debug|RelWithDebInfo  Build configuration (default: Release)
  --build                       Build/update numkit_cli, numkit_ide, and plugins before launching
  --build-dir DIR               Override CMake build directory (default: <bundle>/build or $NUMKIT_BUILD_DIR)
  -h, --help                    Show this help message

Any additional arguments (such as --light or --numkit-exe PATH) are forwarded to numkit_ide.
EOF
}

while [[ $# -gt 0 ]]; do
    case "$1" in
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
                echo "[numkit-ide] ERROR: --build-dir requires a path" >&2
                exit 2
            fi
            BUILD_DIR="$2"
            shift 2
            ;;
        --build-dir=*)
            BUILD_DIR="${1#--build-dir=}"
            shift
            ;;
        --numkit-exe)
            HAS_EXPLICIT_EXE=1
            IDE_ARGS+=("$1")
            if [[ $# -ge 2 ]]; then
                IDE_ARGS+=("$2")
                shift 2
            else
                shift
            fi
            ;;
        --numkit-exe=*)
            HAS_EXPLICIT_EXE=1
            IDE_ARGS+=("$1")
            shift
            ;;
        -h|--help)
            print_usage
            exit 0
            ;;
        *)
            IDE_ARGS+=("$1")
            shift
            ;;
    esac
done

resolve_binaries() {
    IDE_BIN=""
    IDE_BIN_DIR=""
    ALL_IDE_BINS_OK=0
    ENGINE_BIN=""

    if [[ -x "${BUILD_DIR}/bin/${CONFIG}/numkit_ide" ]]; then
        IDE_BIN_DIR="${BUILD_DIR}/bin/${CONFIG}"
        IDE_BIN="${IDE_BIN_DIR}/numkit_ide"
    elif [[ -x "${BUILD_DIR}/bin/numkit_ide" ]]; then
        IDE_BIN_DIR="${BUILD_DIR}/bin"
        IDE_BIN="${IDE_BIN_DIR}/numkit_ide"
    fi

    if [[ -n "${IDE_BIN_DIR}" ]]; then
        ALL_IDE_BINS_OK=1
        for bin_name in numkit_ide numkit_filesystem numkit_workspace numkit_figures numkit_terminal; do
            if [[ ! -x "${IDE_BIN_DIR}/${bin_name}" ]]; then
                ALL_IDE_BINS_OK=0
                break
            fi
        done
    fi

    if [[ -x "${BUILD_DIR}/bin/${CONFIG}/numkit" ]]; then
        ENGINE_BIN="${BUILD_DIR}/bin/${CONFIG}/numkit"
    elif [[ -x "${BUILD_DIR}/bin/numkit" ]]; then
        ENGINE_BIN="${BUILD_DIR}/bin/numkit"
    fi
}

resolve_binaries

NEED_BUILD="${FORCE_BUILD}"
if [[ -z "${IDE_BIN}" || "${ALL_IDE_BINS_OK}" -eq 0 ]]; then
    NEED_BUILD=1
fi
if [[ "${HAS_EXPLICIT_EXE}" -eq 0 && -z "${ENGINE_BIN}" ]]; then
    NEED_BUILD=1
fi

if [[ "${NEED_BUILD}" -eq 1 ]]; then
    NEED_CONFIGURE=0
    if [[ ! -f "${BUILD_DIR}/CMakeCache.txt" ]]; then
        NEED_CONFIGURE=1
    else
        grep -qx "NUMKIT_BUILD_IDE:BOOL=ON" "${BUILD_DIR}/CMakeCache.txt" || NEED_CONFIGURE=1
        if [[ "${HAS_EXPLICIT_EXE}" -eq 0 ]]; then
            grep -qx "NUMKIT_BUILD_CLI:BOOL=ON" "${BUILD_DIR}/CMakeCache.txt" || NEED_CONFIGURE=1
        fi
    fi
    if [[ "${NEED_CONFIGURE}" -eq 1 ]]; then
        echo "[numkit-ide] Configuring CMake in ${BUILD_DIR} (${CONFIG})..."
        cmake -S "${BUNDLE_DIR}" -B "${BUILD_DIR}" \
            -DCMAKE_BUILD_TYPE="${CONFIG}" \
            -DNUMKIT_BUILD_CLI=ON \
            -DNUMKIT_BUILD_IDE=ON
    fi
    echo "[numkit-ide] Building numkit_cli, numkit_ide, numkit_filesystem, numkit_workspace, numkit_figures, numkit_terminal, and plugins (${CONFIG})..."
    cmake --build "${BUILD_DIR}" --config "${CONFIG}" \
        --target numkit_cli numkit_ide numkit_filesystem numkit_workspace numkit_figures numkit_terminal numkit_stage_plugins --parallel
    resolve_binaries
fi

if [[ -z "${IDE_BIN}" ]]; then
    echo "[numkit-ide] ERROR: numkit_ide binary not found under ${BUILD_DIR}/bin" >&2
    exit 1
fi

if [[ "${HAS_EXPLICIT_EXE}" -eq 0 ]]; then
    if [[ -z "${ENGINE_BIN}" ]]; then
        echo "[numkit-ide] ERROR: numkit engine binary not found under ${BUILD_DIR}/bin" >&2
        exit 1
    fi
    exec "${IDE_BIN}" --numkit-exe "${ENGINE_BIN}" ${IDE_ARGS[@]+"${IDE_ARGS[@]}"}
else
    exec "${IDE_BIN}" ${IDE_ARGS[@]+"${IDE_ARGS[@]}"}
fi
