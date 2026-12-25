# numkit

[![GitHub Release](https://img.shields.io/github/v/release/numkit/bundle?include_prereleases&style=for-the-badge)](https://github.com/numkit/bundle/releases)
[![License: 0BSD](https://img.shields.io/badge/License-0BSD-blue?style=for-the-badge)](LICENSE)
[![PVS-Studio](https://img.shields.io/badge/PVS--Studio-SAST%20Verified-01a8e5?style=for-the-badge)](https://pvs-studio.com/pvs-studio/?utm_source=website&utm_medium=github&utm_campaign=open_source)

**numkit** is an open-source environment for scientific and engineering computing, designed for running `.m` numerical scripts (MATLAB syntax). It combines a fast C++20 bytecode runtime and interactive REPL (`numkit`), a native GPU-accelerated desktop IDE with interactive 2D/3D scientific plotting (`numkit_ide`), an ahead-of-time C++20 transpiler (`numkit_codegen`), SIMD-accelerated math kernels, and domain toolboxes (signal processing, control systems, statistics, wavelets, audio, communications, image processing, and symbolic math).

<p align="center">
  <img src="docs/screenshots/numkit_ide.jpg" alt="NumKit IDE with interactive scientific plotting and workspace inspector" width="100%" />
</p>

## Download & Install

Prebuilt binaries (IDE + CLI + AOT codegen + all 8 official toolboxes) are published on [**GitHub Releases**](https://github.com/numkit/bundle/releases):

- **Windows (x64):**
  - **One-line install (PowerShell, prebuilt binary + SHA-256 verified):**
    ```powershell
    irm https://raw.githubusercontent.com/numkit/install/main/install.ps1 | iex
    ```
  - Or download **`numkit-*-windows-x64-setup.exe`** (native installer, no console window) or portable **`numkit-*-windows-x64.zip`** directly from [Releases](https://github.com/numkit/bundle/releases).
- **Linux (x86_64):**
  - **One-line install (prebuilt binary + SHA-256 verified):**
    ```sh
    curl -fsSL https://raw.githubusercontent.com/numkit/install/main/install.sh | sh
    ```
  - Or download **`numkit-*-linux-x86_64.AppImage`** (single-file portable app) or **`numkit_*_amd64.deb`** (Ubuntu / Debian / WSL) directly from [Releases](https://github.com/numkit/bundle/releases).

## Powered By

**numkit** is built from scratch on a clean, zero-STL, modular C++20 open-source stack:

- [**keelcpp**](https://github.com/keelcpp) — zero-STL C++20 foundation library ([`keel`](https://github.com/keelcpp/keel)), explicit allocators, SIMD-accelerated vector math ([`vmath`](https://github.com/keelcpp/vmath)), BLAS/LAPACK linear algebra ([`linalg`](https://github.com/keelcpp/linalg)), multidimensional Stockham FFT ([`fft`](https://github.com/keelcpp/fft)), sparse solvers, binary IPC, and native file/network I/O.
- [**guikit**](https://github.com/guikit) — lightweight, native GPU-accelerated C++20 UI framework ([`guikit`](https://github.com/guikit/guikit)) and high-throughput 2D/3D scientific plotting engine ([`plot`](https://github.com/guikit/plot)) powering `numkit_ide` on Windows, Linux, macOS, and WebAssembly.
- [**stemcpp**](https://github.com/stemcpp) — modular C++20 domain compute libraries for signal processing, control systems, statistics, wavelets, ODEs, optimization, image/audio processing, and symbolic math.

## SAST Tools

[PVS-Studio](https://pvs-studio.com/pvs-studio/?utm_source=website&utm_medium=github&utm_campaign=open_source) - static code analyzer for Enterprise (C, C++, C#, Go, and Java) and Web (JS and TS) development.

## Repository Layout

```text
numkit/bundle/
├── CMakeLists.txt          # Unified C++20 superbuild (compiles foundation once, stages all plugins)
├── include/                # Bundle public C++ & C-ABI headers (`numkit/bundle/*`)
├── src/                    # Bundle composition (`standard_library.cpp`, `c_api.cpp`, fusion passes)
├── apps/                   # CLI entry point (`numkit`)
├── tests/                  # Bundle integration, C++ API, and C-ABI test suites
├── modules/                # Git submodules for all 27 NumKit repositories
│   ├── value/              # L0: Value, ValueType, Dims, Span, ScratchArena, argcheck
│   ├── sys/                # L0: OS/FS abstractions and C ABI plugin interface (PluginContext)
│   ├── math/               # L1: Builtin scalar/array math, specfun, poly, interp, quad, random
│   ├── linalg/             # L1: BLAS/LAPACK linear algebra, decompositions, sparse solvers
│   ├── ode/                # L1: Ordinary differential equation solvers
│   ├── optim/              # L1: Optimization & root-finding solvers
│   ├── dsp/                # L1: Core FFT, convolution, filtering, and window kernels
│   ├── io/                 # L1: File, CSV, JSON, XLS, MAT, HTTP, and compression I/O
│   ├── hdf5/               # L1: HDF5 dataset and group I/O
│   ├── str/                # L1: String, regex, and text processing
│   ├── time/               # L1: Date, time, duration, and calendar primitives
│   ├── table/              # L1: Tabular data structures and operations
│   ├── crypto/             # L1: Cryptographic hashes, ciphers, and encoding
│   ├── numkit/             # L2: Pure engine (`numkit_engine`: Lexer, Parser, AST, Bytecode VM, reactive)
│   ├── pkg/                # L2: Package manager (`numkit_pkg`)
│   ├── codegen/            # L3: M-language-to-C++20 AOT transpiler and bundler (`numkit_codegen`)
│   ├── graphics/           # L3: Scene graph, figure model, and rendering primitives
│   ├── cas/                # L3 plugin: Symbolic Math & Computer Algebra (`nkcas`)
│   ├── signal/             # L3 plugin: Signal Processing
│   ├── control/            # L3 plugin: Control Systems
│   ├── stats/              # L3 plugin: Statistics & Machine Learning
│   ├── wavelet/            # L3 plugin: Wavelet Transforms & Multiresolution Analysis
│   ├── audio/              # L3 plugin: Audio Processing & Feature Extraction
│   ├── comm/               # L3 plugin: Digital Communications
│   ├── image/              # L3 plugin: Image Processing & Morphology
│   ├── ide_worker/         # L4: NKIP IDE backend worker integrated into `numkit` CLI
│   └── ide/                # L4: Desktop IDE (`numkit_ide`, pure GuiKit + NKIP binary IPC client)
└── scripts/                # Ecosystem build/release utilities & architectural guards
    ├── linux/
    │   ├── build.sh        # Build / clean-rebuild the entire bundle on Linux/macOS
    │   └── run_ide.sh      # Launch `numkit_ide` on Linux/macOS (auto-wires `numkit` engine & builds if missing)
    ├── windows/
    │   ├── build.cmd       # Build / clean-rebuild the entire bundle on Windows
    │   └── run_ide.cmd     # Launch `numkit_ide.exe` on Windows (auto-wires `numkit.exe` & builds if missing)
    ├── check_layering.py   # Enforces strict acyclic dependency DAG across modules/*
    ├── check_api.py        # Verifies public C++ headers & plugin manifest.json consistency
    └── tag_release.py      # Synchronized annotated release tagger across all 27 submodules + bundle
```

External differential QA, specification-driven parity/benchmark suites, real-world corpus testing, and baseline migration audits live in the sibling repositories [`numkit/conformance`](https://github.com/numkit/conformance) and [`numkit/qa`](https://github.com/numkit/qa).

## Quick Start

### 1. Clone with Submodules
```bash
git clone --recurse-submodules git@github.com:numkit/bundle.git
```

### 2. Configure & Build (Core + IDE + All 8 Plugins + All Test Suites)
```bash
# Linux / macOS (supports Release|Debug, --clean, --reconfigure, --no-tests, --test)
./scripts/linux/build.sh

# Windows
scripts\windows\build.cmd
```
Or run CMake directly:
```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DNUMKIT_BUILD_TESTS=ON
cmake --build build --config Release -j
```
All executables and staged plugin shared libraries + `manifest.json` files are placed automatically under `build/bin/` (or `build/bin/Release/` on multi-config generators).

### 3. Launch the Desktop IDE
```bash
# Linux / macOS (auto-detects build/bin/numkit and builds if missing)
./scripts/linux/run_ide.sh

# Windows
scripts\windows\run_ide.cmd
```
Pass `Debug` / `Release`, `--build` (to rebuild first), or IDE flags such as `--light`.

### 4. Run Unit Tests & Architectural Guards
```bash
ctest --test-dir build -C Release --output-on-failure
```

Or run the fast static architecture and API checks directly:
```bash
python3 scripts/check_layering.py
python3 scripts/check_api.py
```

---

*MATLAB® is a registered trademark of The MathWorks, Inc. `numkit` is an independent open-source project and is not affiliated with, endorsed by, or sponsored by The MathWorks, Inc.*
