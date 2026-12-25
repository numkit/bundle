#!/usr/bin/env bash
# Configure and build (or clean-rebuild) the entire NumKit Bundle:
# core runtime (`numkit`), AOT compiler (`numkit_codegen`), Desktop IDE (`numkit_ide`,
# `numkit_filesystem`, `numkit_workspace`, `numkit_figures`, `numkit_terminal`),
# all 8 domain plugins, and test suites.
#
# Usage:
#   scripts/linux/build.sh [Release|Debug|RelWithDebInfo] [options]
#
# Examples:
#   ./scripts/linux/build.sh                    # Incremental Release build
#   ./scripts/linux/build.sh --clean            # Full clean Release rebuild
#   ./scripts/linux/build.sh Debug --no-tests   # Fast Debug build without test targets
#   ./scripts/linux/build.sh --test             # Build + run CTest suite

set -euo pipefail

# If launched from a Linux GUI file manager without a terminal, re-open in a terminal window
if [[ ! -t 0 && ! -t 1 && "${TERM:-dumb}" == "dumb" && -n "${DISPLAY:-}${WAYLAND_DISPLAY:-}" && -z "${NUMKIT_IN_TERM:-}" ]]; then
    export NUMKIT_IN_TERM=1
    for term in x-terminal-emulator gnome-terminal konsole xfce4-terminal mate-terminal kitty alacritty xterm; do
        if command -v "$term" >/dev/null 2>&1; then
            if [[ "$term" == "gnome-terminal" ]]; then
                exec "$term" -- bash -c '"$0" "$@"; echo ""; read -rp "Press Enter to close..."' "$0" "$@"
            else
                exec "$term" -e bash -c '"$0" "$@"; echo ""; read -rp "Press Enter to close..."' "$0" "$@"
            fi
        fi
    done
fi

SCRIPT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
BUNDLE_DIR="$(cd -- "${SCRIPT_DIR}/../.." && pwd)"
BUILD_DIR="${NUMKIT_BUILD_DIR:-${BUNDLE_DIR}/build}"

CONFIG="Release"
CLEAN_BUILD=0
FORCE_CONFIGURE=0
BUILD_CLI="ON"
BUILD_CODEGEN="ON"
BUILD_IDE="ON"
BUILD_TESTS="ON"
WITH_SIMD="ON"
RUN_CTEST=0
JOBS=""
TARGETS=()

print_usage() {
    cat <<'EOF'
Usage: scripts/linux/build.sh [Release|Debug|RelWithDebInfo|MinSizeRel] [options]

Options:
  Release|Debug|RelWithDebInfo  Build configuration (default: Release)
  -c, --clean                   Delete build directory before configuring (full clean rebuild)
  -r, --reconfigure             Force CMake re-configuration without deleting object files
  --test, --ctest               Run CTest suite after building
  --tests / --no-tests          Enable or disable building GoogleTest & IDE tests (default: ON)
  --no-ide                      Skip building Desktop IDE (numkit_ide, numkit_filesystem, numkit_workspace, numkit_figures, numkit_terminal)
  --no-codegen                  Skip building numkit_codegen AOT transpiler
  --no-simd                     Disable Highway SIMD acceleration
  --build-dir DIR               Override CMake build directory (default: <bundle>/build or $NUMKIT_BUILD_DIR)
  -t, --target NAME             Build specific CMake target(s) (repeatable; default: all)
  -j, --jobs N                  Parallel build jobs (default: all CPU cores)
  -h, --help                    Show this help message
EOF
}

while [[ $# -gt 0 ]]; do
    case "${1,,}" in
        release)
            CONFIG="Release"
            shift
            ;;
        debug)
            CONFIG="Debug"
            shift
            ;;
        relwithdebinfo)
            CONFIG="RelWithDebInfo"
            shift
            ;;
        minsizerel)
            CONFIG="MinSizeRel"
            shift
            ;;
        -c|--clean)
            CLEAN_BUILD=1
            shift
            ;;
        -r|--reconfigure)
            FORCE_CONFIGURE=1
            shift
            ;;
        --test|--ctest)
            BUILD_TESTS="ON"
            RUN_CTEST=1
            shift
            ;;
        --tests)
            BUILD_TESTS="ON"
            shift
            ;;
        --no-tests)
            BUILD_TESTS="OFF"
            shift
            ;;
        --no-ide)
            BUILD_IDE="OFF"
            shift
            ;;
        --no-codegen)
            BUILD_CODEGEN="OFF"
            shift
            ;;
        --no-simd)
            WITH_SIMD="OFF"
            shift
            ;;
        --build-dir)
            [[ $# -ge 2 ]] || { echo "[numkit-build] ERROR: --build-dir requires a path" >&2; exit 2; }
            BUILD_DIR="$2"
            shift 2
            ;;
        --build-dir=*)
            BUILD_DIR="${1#*=}"
            shift
            ;;
        -t|--target)
            [[ $# -ge 2 ]] || { echo "[numkit-build] ERROR: --target requires a target name" >&2; exit 2; }
            TARGETS+=("$2")
            shift 2
            ;;
        --target=*)
            TARGETS+=("${1#*=}")
            shift
            ;;
        -j|--jobs)
            [[ $# -ge 2 ]] || { echo "[numkit-build] ERROR: --jobs requires a number" >&2; exit 2; }
            JOBS="$2"
            shift 2
            ;;
        -j*)
            JOBS="${1#-j}"
            shift
            ;;
        -h|--help)
            print_usage
            exit 0
            ;;
        *)
            echo "[numkit-build] ERROR: Unknown argument '$1' (use --help for usage)" >&2
            exit 2
            ;;
    esac
done

echo "============================================================"
echo " NumKit Bundle Build (${CONFIG})"
echo " Source : ${BUNDLE_DIR}"
echo " Build  : ${BUILD_DIR}"
echo " Flags  : IDE=${BUILD_IDE} CODEGEN=${BUILD_CODEGEN} TESTS=${BUILD_TESTS} SIMD=${WITH_SIMD}"
echo "============================================================"

if [[ "${CLEAN_BUILD}" -eq 1 && -d "${BUILD_DIR}" ]]; then
    echo "[numkit-build] Removing existing build directory: ${BUILD_DIR}"
    rm -rf "${BUILD_DIR}"
fi

NEEDS_CONFIGURE="${FORCE_CONFIGURE}"
if [[ ! -f "${BUILD_DIR}/Makefile" && ! -f "${BUILD_DIR}/build.ninja" ]]; then
    NEEDS_CONFIGURE=1
elif [[ -f "${BUILD_DIR}/CMakeCache.txt" ]]; then
    CACHED_TYPE="$(grep -E '^CMAKE_BUILD_TYPE:STRING=' "${BUILD_DIR}/CMakeCache.txt" | cut -d= -f2- || true)"
    if [[ -n "${CACHED_TYPE}" && "${CACHED_TYPE}" != "${CONFIG}" ]]; then
        NEEDS_CONFIGURE=1
    fi
fi

if [[ "${NEEDS_CONFIGURE}" -eq 1 ]]; then
    echo "[numkit-build] Configuring CMake (${CONFIG})..."
    cmake -S "${BUNDLE_DIR}" -B "${BUILD_DIR}" \
        -DCMAKE_BUILD_TYPE="${CONFIG}" \
        -DNUMKIT_WITH_SIMD="${WITH_SIMD}" \
        -DNUMKIT_BUILD_CLI="${BUILD_CLI}" \
        -DNUMKIT_BUILD_CODEGEN="${BUILD_CODEGEN}" \
        -DNUMKIT_BUILD_IDE="${BUILD_IDE}" \
        -DNUMKIT_BUILD_TESTS="${BUILD_TESTS}"
fi

BUILD_CMD=(cmake --build "${BUILD_DIR}" --config "${CONFIG}")
if [[ ${#TARGETS[@]} -gt 0 ]]; then
    BUILD_CMD+=(--target "${TARGETS[@]}")
fi
if [[ -n "${JOBS}" ]]; then
    BUILD_CMD+=(--parallel "${JOBS}")
else
    BUILD_CMD+=(--parallel)
fi

echo "[numkit-build] Compiling targets..."
"${BUILD_CMD[@]}"

if [[ "${RUN_CTEST}" -eq 1 ]]; then
    echo "[numkit-build] Running CTest suite (${CONFIG})..."
    ctest --test-dir "${BUILD_DIR}" -C "${CONFIG}" --output-on-failure
fi

echo ""
echo "============================================================"
echo " NumKit Bundle build succeeded (${CONFIG})!"
echo " Binaries : ${BUILD_DIR}/bin"
echo "============================================================"
