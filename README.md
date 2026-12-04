# NumKit Bundle (`numkit/bundle`)

Unified C++20 CMake superbuild for the NumKit scientific computing runtime, AOT compiler, and domain plugin toolboxes.

## SAST Tools

[![PVS-Studio](https://img.shields.io/badge/PVS--Studio-SAST%20Verified-01a8e5?style=for-the-badge)](https://pvs-studio.com/pvs-studio/?utm_source=website&utm_medium=github&utm_campaign=open_source)

[PVS-Studio](https://pvs-studio.com/pvs-studio/?utm_source=website&utm_medium=github&utm_campaign=open_source) - static code analyzer for Enterprise (C, C++, C#, Go, and Java) and Web (JS and TS) development.

## Repository Layout

```text
numkit/bundle/
├── CMakeLists.txt          # Unified C++20 superbuild (compiles foundation once, stages all plugins)
├── modules/                # Git submodules for all 14 NumKit repositories
│   ├── value/              # L0: Value, ValueType, Dims, Span, ScratchArena, argcheck
│   ├── sys/                # L0: OS/FS abstractions and C ABI plugin interface (PluginContext)
│   ├── ops/                # L1: Highway SIMD kernels, BLAS, FFT/conv/filter, linalg, ode, optim, builtin math
│   ├── numkit/             # L2: Core runtime (Lexer, Parser, AST, TreeWalker, Bytecode VM, CLI, NKIP IDE server)
│   ├── codegen/            # L2: M-language-to-C++20 AOT transpiler and bundler (`numkit-codegen`)
│   ├── ide/                # L4: Desktop IDE (`numkit_ide`, pure GuiKit + NKIP binary IPC client)
│   ├── cas/                # L3 plugin: Symbolic Math & Computer Algebra (`nkcas`)
│   ├── signal/             # L3 plugin: Signal Processing
│   ├── control/            # L3 plugin: Control Systems
│   ├── stats/              # L3 plugin: Statistics & Machine Learning
│   ├── wavelet/            # L3 plugin: Wavelet Transforms & Multiresolution Analysis
│   ├── audio/              # L3 plugin: Audio Processing & Feature Extraction
│   ├── comm/               # L3 plugin: Digital Communications
│   └── image/              # L3 plugin: Image Processing & Morphology
└── scripts/                # Ecosystem build/release utilities & architectural guards
    ├── linux/
    │   ├── build.sh        # Build / clean-rebuild the entire bundle on Linux/macOS
    │   └── run_ide.sh      # Launch `numkit_ide` on Linux/macOS (auto-wires `numkit` engine & builds if missing)
    ├── windows/
    │   ├── build.cmd       # Build / clean-rebuild the entire bundle on Windows
    │   └── run_ide.cmd     # Launch `numkit_ide.exe` on Windows (auto-wires `numkit.exe` & builds if missing)
    ├── check_layering.py   # Enforces strict acyclic dependency DAG across modules/*
    ├── check_api.py        # Verifies public C++ headers & plugin manifest.json consistency
    └── tag_release.py      # Synchronized annotated release tagger across all 14 submodules + bundle
```

External differential QA, specification-driven parity/benchmark suites, real-world corpus testing, and baseline migration audits live in the sibling repository [`numkit/qa`](https://github.com/numkit/qa).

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
