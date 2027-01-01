#!/usr/bin/env bash
# SPDX-License-Identifier: 0BSD
# Builds NumKit Web IDE (WebGL2 frontend + Dedicated Web Worker + PWA assets + .nkpkg bundles) for WebAssembly.

set -euo pipefail

BUILD_TYPE="Release"
INSTALL_EMSDK=0
CLEAN=0
RECONFIGURE=0
SERVE=0
PORT=8080
WASM_LTO="OFF"
TOOLBOXES="signal;control;stats;wavelet;audio;comm;image;cas"

while [[ $# -gt 0 ]]; do
    case "$1" in
        --build-type)
            BUILD_TYPE="$2"
            shift 2
            ;;
        --install-emsdk)
            INSTALL_EMSDK=1
            shift
            ;;
        --clean)
            CLEAN=1
            shift
            ;;
        --reconfigure)
            RECONFIGURE=1
            shift
            ;;
        --lto)
            WASM_LTO="ON"
            shift
            ;;
        --serve)
            SERVE=1
            shift
            ;;
        --port)
            PORT="$2"
            shift 2
            ;;
        --toolboxes)
            TOOLBOXES="$2"
            shift 2
            ;;
        *)
            echo "Unknown argument: $1" >&2
            exit 1
            ;;
    esac
done

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "${SCRIPT_DIR}/../.." && pwd)"
BUILD_DIR="${REPO_ROOT}/build_wasm"
OUT_DIR="${REPO_ROOT}/dist/web"

activate_emsdk() {
    if command -v emcmake >/dev/null 2>&1; then
        return 0
    fi
    local candidates=(
        "${EMSDK:-}"
        "${REPO_ROOT}/.emsdk"
        "${REPO_ROOT}/../../guikit/bundle/.emsdk"
        "${REPO_ROOT}/../../guikit/.emsdk"
        "${HOME}/emsdk"
    )
    for cand in "${candidates[@]}"; do
        if [[ -n "${cand}" && -f "${cand}/emsdk_env.sh" ]]; then
            echo "[WASM] Activating Emscripten SDK from ${cand} ..."
            # shellcheck disable=SC1091
            source "${cand}/emsdk_env.sh" >/dev/null
            if command -v emcmake >/dev/null 2>&1; then
                return 0
            fi
        fi
    done

    if [[ "${INSTALL_EMSDK}" -eq 1 ]]; then
        local target_emsdk="${REPO_ROOT}/.emsdk"
        if [[ ! -d "${target_emsdk}" ]]; then
            git clone --depth 1 https://github.com/emscripten-core/emsdk.git "${target_emsdk}"
        fi
        pushd "${target_emsdk}" >/dev/null
        ./emsdk install latest
        ./emsdk activate latest
        # shellcheck disable=SC1091
        source ./emsdk_env.sh >/dev/null
        popd >/dev/null
        command -v emcmake >/dev/null 2>&1 && return 0
    fi

    echo "Error: Emscripten ('emcmake') not found in PATH. Pass --install-emsdk or source emsdk_env.sh." >&2
    exit 1
}

if [[ "${CLEAN}" -eq 1 ]]; then
    rm -rf "${BUILD_DIR}" "${OUT_DIR}"
fi

activate_emsdk

NEED_CONFIGURE="${RECONFIGURE}"
if [[ ! -f "${BUILD_DIR}/CMakeCache.txt" ]]; then
    NEED_CONFIGURE=1
elif ! grep -q "^NUMKIT_WASM_LTO:BOOL=${WASM_LTO}$" "${BUILD_DIR}/CMakeCache.txt"; then
    NEED_CONFIGURE=1
fi

if [[ "${NEED_CONFIGURE}" -eq 1 ]]; then
    echo "[WASM] Configuring CMake (${BUILD_TYPE}, SIMD=ON, LTO=${WASM_LTO}) ..."
    emcmake cmake -G Ninja -S "${REPO_ROOT}" -B "${BUILD_DIR}" \
        -DCMAKE_BUILD_TYPE="${BUILD_TYPE}" \
        -DCMAKE_CXX_SCAN_FOR_MODULES=OFF \
        -DNUMKIT_WITH_SIMD=ON \
        -DNUMKIT_WASM_LTO="${WASM_LTO}" \
        -DNUMKIT_WITH_THREADS=OFF \
        -DNUMKIT_TOOLBOXES="${TOOLBOXES}" \
        -DNUMKIT_BUILD_CLI=OFF \
        -DNUMKIT_BUILD_CODEGEN=OFF \
        -DNUMKIT_BUILD_IDE=ON \
        -DNUMKIT_BUILD_TESTS=OFF
fi

echo "[WASM] Building numkit_ide and numkit_worker ..."
cmake --build "${BUILD_DIR}" --target numkit_ide numkit_worker --parallel

mkdir -p "${OUT_DIR}"
for artifact in numkit_ide.js numkit_ide.wasm numkit_ide.data numkit_worker.js numkit_worker.wasm numkit_worker.data; do
    if [[ -f "${BUILD_DIR}/${artifact}" ]]; then
        cp -f "${BUILD_DIR}/${artifact}" "${OUT_DIR}/${artifact}"
    fi
done

if [[ -d "${BUILD_DIR}/web_packages" ]]; then
    rm -rf "${OUT_DIR}/packages"
    cp -Rf "${BUILD_DIR}/web_packages" "${OUT_DIR}/packages"
fi

GIT_REV="$(git -C "${REPO_ROOT}" rev-parse --short=8 HEAD 2>/dev/null || echo "nogit")"
hash_short() {
    if command -v sha256sum >/dev/null 2>&1; then
        sha256sum "$1" | awk '{print substr($1, 1, 8)}'
    else
        shasum -a 256 "$1" | awk '{print substr($1, 1, 8)}'
    fi
}
IDE_HASH="$(hash_short "${OUT_DIR}/numkit_ide.wasm")"
WORKER_HASH="$(hash_short "${OUT_DIR}/numkit_worker.wasm")"
BUILD_ID="${GIT_REV}-${IDE_HASH}${WORKER_HASH}"

IDE_WEB_DIR="${REPO_ROOT}/modules/ide/web"
if [[ ! -d "${IDE_WEB_DIR}" ]]; then
    IDE_WEB_DIR="${REPO_ROOT}/../ide/web"
fi

sed "s/__NUMKIT_BUILD_ID__/${BUILD_ID}/g" "${BUILD_DIR}/numkit_ide.html" > "${OUT_DIR}/index.html"
if [[ -f "${IDE_WEB_DIR}/sw.js" ]]; then
    sed "s/__NUMKIT_BUILD_ID__/${BUILD_ID}/g" "${IDE_WEB_DIR}/sw.js" > "${OUT_DIR}/sw.js"
fi
if [[ -f "${IDE_WEB_DIR}/manifest.webmanifest" ]]; then
    cp -f "${IDE_WEB_DIR}/manifest.webmanifest" "${OUT_DIR}/manifest.webmanifest"
fi
if [[ -d "${IDE_WEB_DIR}/icons" ]]; then
    mkdir -p "${OUT_DIR}/icons"
    cp -f "${IDE_WEB_DIR}/icons/"*.png "${OUT_DIR}/icons/"
fi
: > "${OUT_DIR}/.nojekyll"

echo "[WASM] WebAssembly PWA bundle ready in: ${OUT_DIR} (BUILD_ID=${BUILD_ID})"
ls -lh "${OUT_DIR}"

if [[ "${SERVE}" -eq 1 ]]; then
    PYTHON_BIN="${EMSDK_PYTHON:-python3}"
    echo "[WASM] Serving http://localhost:${PORT}/index.html ..."
    "${PYTHON_BIN}" -c '
import contextlib, http.server, socket, sys
port, root = int(sys.argv[1]), sys.argv[2]
class Handler(http.server.SimpleHTTPRequestHandler):
    extensions_map = {**http.server.SimpleHTTPRequestHandler.extensions_map, ".wasm": "application/wasm"}
    def end_headers(self):
        self.send_header("Cross-Origin-Opener-Policy", "same-origin")
        self.send_header("Cross-Origin-Embedder-Policy", "require-corp")
        self.send_header("Cross-Origin-Resource-Policy", "same-origin")
        super().end_headers()
class Server(http.server.ThreadingHTTPServer):
    def server_bind(self):
        with contextlib.suppress(Exception):
            self.socket.setsockopt(socket.IPPROTO_IPV6, socket.IPV6_V6ONLY, 0)
        return super().server_bind()
    def finish_request(self, request, client_address):
        self.RequestHandlerClass(request, client_address, self, directory=root)
    def handle_error(self, request, client_address):
        if isinstance(sys.exc_info()[1], (ConnectionAbortedError, ConnectionResetError, BrokenPipeError)):
            return
        super().handle_error(request, client_address)
http.server.test(HandlerClass=Handler, ServerClass=Server, port=port)
' "${PORT}" "${OUT_DIR}"
fi
