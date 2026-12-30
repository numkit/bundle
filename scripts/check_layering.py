#!/usr/bin/env python3
"""Architectural layering & file-size guard for numkit/bundle.

Enforces the strict acyclic dependency DAG across `modules/*`:

    value      (L0)   -> value
    sys        (L0)   -> value, sys
    math       (L1)   -> value, sys, math
    linalg     (L1)   -> value, sys, linalg
    ode        (L1)   -> value, sys, ode
    optim      (L1)   -> value, sys, optim
    dsp        (L1)   -> value, sys, dsp
    io         (L1)   -> value, sys, io
    numkit_engine (L1)-> value, sys, engine (NEVER m_lang, nk_lang, codegen, domain, graphics, ide, plugins)
    codegen       (L1)-> value, sys, codegen (NEVER m_lang, nk_lang, engine, bundle, graphics, ide, plugins)
    m_lang        (L2)-> value, sys, engine, codegen, m_lang (NEVER nk_lang, domain, bundle, graphics, ide, plugins)
    nk_lang       (L2)-> value, sys, engine, codegen, nk_lang (NEVER m_lang, domain, bundle, graphics, ide, plugins)
    numkit        (L3)-> value, sys, math, linalg, ode, optim, dsp, io, engine, m_lang, nk_lang, pkg
                         NEVER graphics, ide, or plugin toolboxes
    graphics      (L3)-> numkit + graphics (NEVER ide or plugin toolboxes)
    ide_worker    (L4)-> numkit + graphics + ide (NEVER plugin toolboxes)
    plugins       (L3)-> compute/plugin TUs must NEVER include <numkit/engine/...>, <numkit/m_lang/...>, <numkit/nk_lang/...>, <numkit/codegen/...>, <numkit/graphics/...>, or <numkit/ide/...>
    ide           (L4)-> pure GuiKit + NKIP client: ONLY <numkit/ide/...>, NEVER engine/value/sys or toolboxes

Also enforces `.cpp` line-count ceilings on refactored modules so monoliths cannot regress.
"""

from __future__ import annotations

import argparse
import json
import os
import re
import sys
from collections import defaultdict
from pathlib import Path

ROOT = Path(os.environ.get("NUMKIT_BUNDLE_DIR", Path(__file__).resolve().parent.parent)).resolve()
MODULES = ROOT / "modules"

INCLUDE_RE = re.compile(r'#\s*include\s*<numkit/([a-zA-Z0-9_]+)(?:/|\.hpp\s*>)')
RX_COMMENTS = re.compile(r"//[^\n]*|/\*[\s\S]*?\*/")
RX_C_LEXEME = re.compile(
    r'//[^\n]*|/\*[\s\S]*?\*/|R"([A-Za-z0-9_]*)\([\s\S]*?\)\1"|"(?:\\.|[^"\\])*"|\'(?:\\.|[^\'\\])*\'')
SRC_SUFFIXES = {".cpp", ".hpp", ".h", ".cc", ".cxx", ".ipp"}


def strip_comments_and_strings(text: str) -> str:
    return RX_C_LEXEME.sub(
        lambda m: "\n" * m.group(0).count("\n") if "\n" in m.group(0) else " ",
        text,
    )


def count_code_lines(text: str) -> int:
    no_comments = RX_COMMENTS.sub("", text)
    return sum(1 for line in no_comments.splitlines() if line.strip())

DOMAIN_BASE_PREFIXES = {
    "crypto": {"value", "sys", "crypto"},
    "math": {"value", "sys", "math"},
    "linalg": {"value", "sys", "math", "linalg"},
    "ode": {"value", "sys", "ode"},
    "optim": {"value", "sys", "optim"},
    "dsp": {"value", "sys", "dsp"},
    "os": {"value", "sys", "os"},
    "io": {"value", "sys", "os", "io"},
    "hdf5": {"value", "sys", "hdf5"},
    "str": {"value", "sys", "str"},
    "time": {"value", "sys", "time"},
    "table": {"value", "sys", "table"},
}
CORE_ALLOWED_PREFIXES = {
    "value", "sys", "crypto", "math", "linalg", "ode", "optim", "dsp", "os", "io", "hdf5",
    "str", "time", "table", "engine", "m_lang", "m_codegen", "nk_lang", "nk_codegen", "nk_ui", "pkg", "codegen",
}
ENGINE_ALLOWED_PREFIXES = {"value", "sys", "engine"}
CODEGEN_CORE_ALLOWED_PREFIXES = {"value", "sys", "codegen"}
M_LANG_ALLOWED_PREFIXES = {"value", "sys", "engine", "m_lang"}
M_CODEGEN_ALLOWED_PREFIXES = {"value", "sys", "engine", "codegen", "m_lang", "m_codegen"}
NK_LANG_ALLOWED_PREFIXES = {"value", "sys", "engine", "nk_lang"}
NK_CODEGEN_ALLOWED_PREFIXES = {"value", "sys", "engine", "codegen", "nk_lang", "nk_codegen"}
NK_UI_ALLOWED_PREFIXES = {"value", "sys", "engine", "nk_lang", "nk_ui"}
NK_UI_AOT_ALLOWED_PREFIXES = NK_UI_ALLOWED_PREFIXES | {"codegen", "nk_codegen"}
NK_UI_AOT_FILES = frozenset({"aot_host.hpp", "aot_host.cpp", "rt_aot.hpp", "ui_aot_codegen.cpp"})
NUMKIT_ENGINE_CANONICAL_SRC_DIRS = frozenset({
    "common", "engine", "debug", "reactive",
})
M_LANG_CANONICAL_SRC_DIRS = frozenset({
    "common", "frontend", "compiler", "fusion", "vm", "lang", "runtime",
})
NK_LANG_CANONICAL_SRC_DIRS = frozenset({
    "frontend", "compiler", "vm",
})
NUMKIT_RETIRED_INC_DIRS = frozenset({
    "core", "builtin", "io", "linalg", "math", "ode", "optim", "pkg", "runtime", "str", "table", "time", "bundle",
})
RX_ENGINE_FORBIDDEN_KEEL = re.compile(
    r'#\s*include\s*<keel/(?:hdf5|matfile|compress|http|crypto|json|csv|xls|linalg|random)\b'
)
RX_IO_FORBIDDEN_KEEL = re.compile(r'#\s*include\s*<keel/(?:hdf5|crypto)\b')
SYS_ALLOWED_PUBLIC_HEADERS = frozenset({
    "aot_module.hpp", "bind.hpp", "env.hpp", "fs_context.hpp", "host_hooks.hpp", "lite_context.hpp",
    "plugin.hpp", "process.hpp", "rng_context.hpp", "system_provider.hpp", "toolchain.hpp", "vfs.hpp",
})
RX_SYS_FORBIDDEN_KEEL = re.compile(
    r'#\s*include\s*<keel/(?:vmath|compress|crypto|linalg|hdf5|matfile|csv|xls|http|json)\b'
)
RX_IO_RAW_CODEC = re.compile(r'\b(?:parseXlsBiff8Grid|parseXlsxGrid|buildXlsxBytes|parseCsvGrid)\b')
RX_STL_REGEX_INCLUDE = re.compile(r'#\s*include\s*<\s*regex\s*>')
GRAPHICS_ALLOWED_PREFIXES = CORE_ALLOWED_PREFIXES | {"graphics"}
M_UI_ALLOWED_PREFIXES = GRAPHICS_ALLOWED_PREFIXES | {"m_ui"}
IDE_WORKER_ALLOWED_PREFIXES = M_UI_ALLOWED_PREFIXES | {"ide"}
PLUGIN_TOOLBOXES = ("signal", "control", "stats", "wavelet", "audio", "comm", "image", "cas")
CLEAN_FLAT_MODULES = ("audio", "cas", "comm", "control", "crypto", "dsp", "image", "linalg", "math", "ode", "optim", "signal", "stats", "wavelet")
CLEAN_DATA_MODULES = ("hdf5", "io", "os", "pkg", "str", "table", "time")
AUDIT_TARGET_MODULES = CLEAN_FLAT_MODULES + CLEAN_DATA_MODULES + tuple(m for m in PLUGIN_TOOLBOXES if m not in CLEAN_FLAT_MODULES)
RX_LEGACY_REG_OR_ARGCHECK = re.compile(r'\b[A-Za-z0-9_]+(?:_reg|_argcheck)\b')
RX_RAW_STEP2 = re.compile(r'\+=\s*2u?\b')
RX_RAW_SLOT_ARRAY = re.compile(r'\bconst\s+Value\s*\*(?:\s*const)?\s+\w+\s*\[')
RX_LOOP_KEYWORD = re.compile(r'\b(?:for|while)\s*\(')
RX_ELEM_AS = re.compile(r'\.\s*elemAs(?:Double|Complex)\s*\(')
RX_LOCAL_ARGCHECK_DUP = re.compile(
    r'(?<!argcheck::)\b(?:throwInputType|require\w*Float\w*|require\w*Numeric\w*|require\w*Vector\w*|'
    r'requireFilterInputType|scalarToComplex|parseScalarComplex\w*|'
    r'resolveDefaultDim|isVectorValue|isVecShape|isVectorShape|pickIntType|checkOutputs|checkPluginFn|'
    r'fromRealVecRow|makeRowVec|makeColVec|rowFromRef|vecCol|boolScalar|narrowIf|'
    r'allocComplexLike|allocDoubleLike|realMatrixFromVec|complexMatrixFromVec|rowFromRealVec|'
    r'packRow|nextPow2|shapeOf)\s*\('
)
RX_MANUAL_IS_TEXT = re.compile(
    r'\b([A-Za-z_]\w*(?:\[[^\]]+\])?)\s*\.\s*isChar\s*\(\s*\)\s*(?:\|\||&&\s*!?\s*\1\s*\.\s*isString|(?:\|\|\s*\1\s*\.\s*isString))\b'
    r'|!?\s*\b([A-Za-z_]\w*(?:\[[^\]]+\])?)\s*\.\s*isChar\s*\(\s*\)\s*(?:&&\s*!\s*\2|\|\|\s*\2)\s*\.\s*isString\s*\(\s*\)'
)
RX_RAW_BUFFER_SCRAPE = re.compile(r'(?:\.\s*rawData(?:Mut)?\s*\(|\belementSize\s*\()')
RX_INT_TYPE_LADDER = re.compile(r'\bcase\s+ValueType::(?:INT16|UINT16)\s*:')
RX_EMBEDDED_M_SOURCE = re.compile(r'\bregisterBuiltin(?:M|Class)Source\s*\(')

# Maximum allowed lines per `.cpp` file on refactored modules
CPP_LINE_BUDGETS = {
    "value": 800,
    "sys": 350,
    "crypto": 450,
    "math": 550,
    "linalg": 750,
    "ode": 600,
    "optim": 260,
    "dsp": 400,
    "os": 500,
    "io": 700,
    "hdf5": 700,
    "str": 600,
    "time": 600,
    "table": 650,
    "pkg": 600,
    "signal": 520,
    "control": 650,
    "stats": 1100,
    "wavelet": 620,
    "audio": 600,
    "comm": 520,
    "cas": 800,
    "image": 1950,
    "engine": 700,
    "codegen": 700,
    "m_lang": 700,
    "m_codegen": 700,
    "nk_lang": 700,
    "nk_codegen": 700,
    "nk_ui": 700,
    "graphics": 860,
    "m_ui": 700,
    "ide_worker": 1050,
}

# Tighter ceiling specifically on non-register compute `.cpp` files
COMPUTE_CPP_LINE_BUDGETS = {
    "comm": 520,
    "stats": 880,
}

# Maximum allowed code lines per `.hpp` file (public flat headers vs internal headers)
PUBLIC_HPP_LINE_BUDGETS = {
    "sys": 350,
    "crypto": 300,
    "math": 1600,
    "linalg": 900,
    "ode": 600,
    "optim": 260,
    "dsp": 300,
    "os": 350,
    "io": 350,
    "hdf5": 250,
    "str": 300,
    "time": 250,
    "table": 360,
    "pkg": 150,
    "signal": 560,
    "control": 300,
    "wavelet": 350,
    "audio": 250,
    "comm": 300,
    "cas": 800,
    "stats": 1300,
    "image": 1200,
    "engine": 190,
    "codegen": 300,
    "m_lang": 300,
    "m_codegen": 300,
    "nk_lang": 300,
    "nk_codegen": 300,
    "nk_ui": 300,
    "graphics": 190,
    "m_ui": 190,
    "ide_worker": 190,
}
SRC_HPP_LINE_BUDGETS = {
    "sys": 350,
    "crypto": 250,
    "math": 400,
    "linalg": 300,
    "ode": 600,
    "optim": 260,
    "dsp": 300,
    "os": 250,
    "io": 250,
    "hdf5": 600,
    "str": 250,
    "time": 350,
    "table": 150,
    "pkg": 300,
    "signal": 560,
    "control": 300,
    "wavelet": 350,
    "audio": 250,
    "comm": 300,
    "cas": 800,
    "stats": 1300,
    "image": 1200,
    "engine": 300,
    "codegen": 150,
    "m_lang": 300,
    "m_codegen": 300,
    "nk_lang": 300,
    "nk_codegen": 300,
    "nk_ui": 300,
    "graphics": 300,
    "m_ui": 300,
    "ide_worker": 300,
}


def iter_source_files(root: Path):
    for d in ("include", "src"):
        sub = root / d
        if not sub.exists():
            continue
        for p in sorted(sub.rglob("*")):
            if p.is_file() and p.suffix in SRC_SUFFIXES:
                yield p


def _check_flat_domain_hygiene(
    mod_name: str,
    violations: list[str],
    *,
    allowed_prefixes: set[str] | None = None,
    forbid_stl_regex: bool = False,
) -> int:
    """Enforce flat public header, module installer, cpp_api_test, and hygiene rules."""
    mod_root = MODULES / mod_name
    if not mod_root.is_dir():
        return 0
    tag = f"{mod_name}-clean"
    if not (mod_root / "include" / "numkit" / f"{mod_name}.hpp").is_file():
        violations.append(f"modules/{mod_name}/include/numkit/{mod_name}.hpp: [{tag}] missing flat public header")
    if not (mod_root / "src" / "module.cpp").is_file():
        violations.append(f"modules/{mod_name}/src/module.cpp: [{tag}] missing module installer")
    if not (mod_root / "tests" / "cpp_api_test.cpp").is_file():
        violations.append(f"modules/{mod_name}/tests/cpp_api_test.cpp: [{tag}] missing direct C++ API test")
    inc_base = mod_root / "include" / "numkit"
    if inc_base.is_dir():
        for p in sorted(inc_base.rglob("*")):
            if p.is_file() and p.relative_to(inc_base).as_posix() != f"{mod_name}.hpp":
                violations.append(
                    f"{p.relative_to(ROOT).as_posix()}: [{tag}] unexpected public header under include/numkit/"
                )
    scanned_count = 0
    for f in iter_source_files(mod_root):
        scanned_count += 1
        rel = f.relative_to(ROOT).as_posix()
        txt = f.read_text(encoding="utf-8", errors="replace")
        if allowed_prefixes is not None:
            for lineno, line in enumerate(txt.splitlines(), 1):
                m = INCLUDE_RE.search(line)
                if m and m.group(1) not in allowed_prefixes:
                    violations.append(f"{rel}:{lineno}: [{mod_name}] forbidden include <numkit/{m.group(1)}/...>")
        if RX_LEGACY_REG_OR_ARGCHECK.search(txt):
            violations.append(f"{rel}: [{tag}] legacy *_reg or *_argcheck symbol forbidden")
        if mod_name == "io" and RX_IO_FORBIDDEN_KEEL.search(txt):
            violations.append(f"{rel}: [io-purity] modules/io must not include <keel/hdf5> or <keel/crypto>")
        code_only = strip_comments_and_strings(txt)
        if mod_name == "io":
            for m_codec in RX_IO_RAW_CODEC.finditer(code_only):
                lineno = code_only.count("\n", 0, m_codec.start()) + 1
                violations.append(
                    f"{rel}:{lineno}: [io-purity] raw format codec '{m_codec.group(0)}' belongs in keel::csv / keel::xls"
                )
        if forbid_stl_regex:
            for m_rx in RX_STL_REGEX_INCLUDE.finditer(code_only):
                lineno = code_only.count("\n", 0, m_rx.start()) + 1
                violations.append(
                    f"{rel}:{lineno}: [{tag}] forbidden #include <regex> — use <keel/regex.h>"
                )
        for m_ea in RX_ELEM_AS.finditer(code_only):
            lineno = code_only.count("\n", 0, m_ea.start()) + 1
            violations.append(f"{rel}:{lineno}: [{tag}] elementwise '{m_ea.group(0).strip()}' forbidden")
        for m_txt in RX_MANUAL_IS_TEXT.finditer(code_only):
            lineno = code_only.count("\n", 0, m_txt.start()) + 1
            violations.append(f"{rel}:{lineno}: [{tag}] manual isChar/isString pair forbidden — use Value::isText()")
    return scanned_count


def _check_flat_module(mod_name: str, violations: list[str], *, check_loops: bool = True) -> list[tuple[str, str]]:
    """Run Check 9 clean-flat rules on `mod_name`, returning `(category, message)` hits."""
    hits: list[tuple[str, str]] = []
    mod_root = MODULES / mod_name
    inc_base = mod_root / "include" / "numkit"
    if not (inc_base / f"{mod_name}.hpp").is_file():
        hits.append(("flat-layout", f"modules/{mod_name}/include/numkit/{mod_name}.hpp: [clean-flat] missing flat C++ library header"))
    if inc_base.is_dir():
        for p in sorted(inc_base.rglob("*")):
            if not p.is_file():
                continue
            rel = p.relative_to(ROOT).as_posix()
            rel_inc = p.relative_to(inc_base).as_posix()
            if rel_inc not in {f"{mod_name}.hpp", f"{mod_name}/c_api.h"}:
                hits.append((
                    "flat-layout",
                    f"{rel}: [clean-flat] unexpected public header "
                    f"(only <numkit/{mod_name}.hpp> and <numkit/{mod_name}/c_api.h> allowed)",
                ))
    if not (mod_root / "tests" / "cpp_api_test.cpp").is_file():
        hits.append(("cpp-api-test", f"modules/{mod_name}/tests/cpp_api_test.cpp: [clean-flat] missing direct C++ API test"))

    src_mod = mod_root / "src"
    if (mod_root / "src").is_dir():
        for p in sorted(src_mod.iterdir()):
            rel = p.relative_to(ROOT).as_posix()
            if p.is_dir():
                hits.append(("subdir/reg", f"{rel}: [clean-flat] subdirectories are forbidden in flat src/"))
            elif p.name.endswith("_reg.cpp"):
                hits.append(("subdir/reg", f"{rel}: [clean-flat] legacy *_reg.cpp file forbidden"))
        for f in iter_source_files(mod_root):
            rel = f.relative_to(ROOT).as_posix()
            txt = f.read_text(encoding="utf-8", errors="replace")
            if RX_LEGACY_REG_OR_ARGCHECK.search(txt):
                hits.append(("subdir/reg", f"{rel}: [clean-flat] legacy *_reg or *_argcheck symbol forbidden in migrated module"))
            code_only = strip_comments_and_strings(txt)
            for m_ea in RX_ELEM_AS.finditer(code_only):
                lineno = code_only.count("\n", 0, m_ea.start()) + 1
                hits.append((
                    "elemAs",
                    f"{rel}:{lineno}: [clean-flat] elementwise '{m_ea.group(0).strip()}' forbidden in "
                    f"{mod_name} — use toScalar()/viewDouble()/copyAs*/fromBuffer()",
                ))
            if f.is_relative_to(src_mod) and "register" not in f.parts and not f.name.endswith("_reg.cpp"):
                if RX_EMBEDDED_M_SOURCE.search(code_only):
                    hits.append((
                        "embedded-m",
                        f"{rel}: [embedded-m] registerBuiltinMSource/registerBuiltinClassSource forbidden in "
                        f"{mod_name}/src — implement in C++",
                    ))
                for m_dup in RX_LOCAL_ARGCHECK_DUP.finditer(code_only):
                    lineno = code_only.count("\n", 0, m_dup.start()) + 1
                    hits.append((
                        "argcheck-dup",
                        f"{rel}:{lineno}: [clean-flat] local wheel/argcheck helper '{m_dup.group(0).strip()}' "
                        f"forbidden in {mod_name}/src — use Value / sys / keel:: / argcheck primitives",
                    ))
                for m_txt in RX_MANUAL_IS_TEXT.finditer(code_only):
                    lineno = code_only.count("\n", 0, m_txt.start()) + 1
                    hits.append((
                        "argcheck-dup",
                        f"{rel}:{lineno}: [clean-flat] manual isChar/isString pair forbidden in "
                        f"{mod_name}/src — use Value::isText()",
                    ))
            if f.is_relative_to(src_mod) and f.suffix == ".cpp" and "register" not in f.parts and not f.name.endswith("_reg.cpp"):
                if RX_RAW_STEP2.search(code_only):
                    hits.append(("raw-parse", f"{rel}: [clean-flat] raw += 2 option loop forbidden — use argcheck::ArgParser"))
                if RX_RAW_SLOT_ARRAY.search(code_only):
                    hits.append(("raw-parse", f"{rel}: [clean-flat] raw const Value* slot array forbidden — use argcheck::SlotParser"))
                if check_loops:
                    for m_loop in RX_LOOP_KEYWORD.finditer(code_only):
                        lineno = code_only.count("\n", 0, m_loop.start()) + 1
                        hits.append((
                            "loops",
                            f"{rel}:{lineno}: [clean-flat] loop '{m_loop.group(0).strip()}' forbidden in "
                            f"{mod_name}/src — delegate to keel::/stem:: or helper in value/sys",
                        ))
                for m_raw in RX_RAW_BUFFER_SCRAPE.finditer(code_only):
                    lineno = code_only.count("\n", 0, m_raw.start()) + 1
                    hits.append((
                        "raw-buf/switch",
                        f"{rel}:{lineno}: [clean-flat] raw buffer scrape '{m_raw.group(0).strip()}' "
                        f"forbidden in {mod_name}/src — use Value::transformByElemWidth / typed Value transforms",
                    ))
                for m_ladder in RX_INT_TYPE_LADDER.finditer(code_only):
                    lineno = code_only.count("\n", 0, m_ladder.start()) + 1
                    hits.append((
                        "raw-buf/switch",
                        f"{rel}:{lineno}: [clean-flat] manual integer ValueType switch ladder forbidden in "
                        f"{mod_name}/src — use Value::tryTransformSameRealNumeric / Value buffer transforms",
                    ))
    for _cat, msg in hits:
        violations.append(msg)
    return hits


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Validate numkit architectural layering and clean-flat invariants.")
    parser.add_argument("--audit-all", action="store_true",
                        help="Print clean-flat breakdown across all target modules without failing on unmigrated modules.")
    args = parser.parse_args(argv)

    violations: list[str] = []
    scanned = 0

    # 1. value (L0)
    value_root = MODULES / "value"
    value_hpp = value_root / "include" / "numkit" / "value" / "value.hpp"
    if value_hpp.is_file():
        vh_lines = value_hpp.read_text(encoding="utf-8", errors="replace").splitlines()
        if len(vh_lines) > 330:
            violations.append(
                f"modules/value/include/numkit/value/value.hpp: [value-header-budget] "
                f"{len(vh_lines)} physical lines exceeds limit of 330"
            )
        vh_allowed = {
            "numkit/value/dims.hpp",
            "numkit/value/value_type.hpp",
            "keel/complex.h",
            "keel/md_ref.h",
            "keel/memory.h",
            "keel/ref.h",
            "keel/string.h",
            "initializer_list",
        }
        rx_inc_any = re.compile(r'^\s*#\s*include\s*[<"]([^>"]+)[>"]')
        for lineno, line in enumerate(vh_lines, 1):
            mi = rx_inc_any.match(line)
            if mi and mi.group(1) not in vh_allowed:
                violations.append(
                    f"modules/value/include/numkit/value/value.hpp:{lineno}: "
                    f"[value-header-budget] forbidden include '{mi.group(1)}'"
                )

    argcheck_hpp = value_root / "include" / "numkit" / "value" / "argcheck.hpp"
    if argcheck_hpp.is_file():
        ac_lines = argcheck_hpp.read_text(encoding="utf-8", errors="replace").splitlines()
        if len(ac_lines) > 350:
            violations.append(
                f"modules/value/include/numkit/value/argcheck.hpp: [value-arg-header-budget] "
                f"{len(ac_lines)} physical lines exceeds limit of 350"
            )
        ac_forbid = {"keel/format.h", "numkit/value/coercions.hpp"}
        rx_inc_any = re.compile(r'^\s*#\s*include\s*[<"]([^>"]+)[>"]')
        for lineno, line in enumerate(ac_lines, 1):
            mi = rx_inc_any.match(line)
            if mi and mi.group(1) in ac_forbid:
                violations.append(
                    f"modules/value/include/numkit/value/argcheck.hpp:{lineno}: "
                    f"[value-arg-header-budget] forbidden include '{mi.group(1)}'"
                )

    arg_parser_hpp = value_root / "include" / "numkit" / "value" / "arg_parser.hpp"
    if arg_parser_hpp.is_file():
        ap_lines = arg_parser_hpp.read_text(encoding="utf-8", errors="replace").splitlines()
        if len(ap_lines) > 650:
            violations.append(
                f"modules/value/include/numkit/value/arg_parser.hpp: [value-arg-header-budget] "
                f"{len(ap_lines)} physical lines exceeds limit of 650"
            )
        ap_forbid = {"keel/format.h", "numkit/value/subscripts.hpp", "numkit/value/struct_ops.hpp"}
        rx_inc_any = re.compile(r'^\s*#\s*include\s*[<"]([^>"]+)[>"]')
        for lineno, line in enumerate(ap_lines, 1):
            mi = rx_inc_any.match(line)
            if mi and mi.group(1) in ap_forbid:
                violations.append(
                    f"modules/value/include/numkit/value/arg_parser.hpp:{lineno}: "
                    f"[value-arg-header-budget] forbidden include '{mi.group(1)}'"
                )

    for f in iter_source_files(value_root):
        scanned += 1
        rel = f.relative_to(ROOT).as_posix()
        for lineno, line in enumerate(f.read_text(encoding="utf-8", errors="replace").splitlines(), 1):
            m = INCLUDE_RE.search(line)
            if m and m.group(1) != "value":
                violations.append(f"{rel}:{lineno}: [value] forbidden include <numkit/{m.group(1)}/...>")

    # 1b. Value internal isolation ([value-detail-isolation], [value-vm-fast-isolation])
    rx_detail_inc = re.compile(r'^\s*#\s*include\s*[<"]numkit/value/detail/[^>"]+[>"]')
    rx_vm_fast_inc = re.compile(r'^\s*#\s*include\s*[<"]numkit/value/vm_fast\.hpp[>"]')
    iso_roots = [ROOT / "apps"]
    for mod_dir in sorted(MODULES.glob("*")):
        if mod_dir.is_dir():
            for sub in ("include", "src", "tests"):
                if (mod_dir / sub).is_dir():
                    iso_roots.append(mod_dir / sub)
    for iso_dir in iso_roots:
        if not iso_dir.is_dir():
            continue
        for f in sorted(iso_dir.rglob("*")):
            if not f.is_file() or f.suffix not in SRC_SUFFIXES:
                continue
            rel = f.relative_to(ROOT).as_posix()
            for lineno, line in enumerate(f.read_text(encoding="utf-8", errors="replace").splitlines(), 1):
                if rx_detail_inc.match(line):
                    if not (
                        rel.startswith(("modules/value/src/", "modules/value/tests/", "modules/value/include/numkit/value/detail/"))
                        or rel == "modules/value/include/numkit/value/vm_fast.hpp"
                    ):
                        violations.append(f"{rel}:{lineno}: [value-detail-isolation] forbidden include of numkit/value/detail/")
                if rx_vm_fast_inc.match(line):
                    if not rel.startswith((
                        "modules/value/src/",
                        "modules/value/tests/",
                        "modules/m_lang/src/vm/",
                        "modules/m_lang/src/compiler/",
                        "modules/nk_lang/src/vm/",
                        "modules/m_lang/src/fusion/",
                    )):
                        violations.append(f"{rel}:{lineno}: [value-vm-fast-isolation] forbidden include of numkit/value/vm_fast.hpp")

    # 2. sys (L0)
    sys_inc_dir = MODULES / "sys" / "include" / "numkit" / "sys"
    if sys_inc_dir.is_dir():
        for p in sorted(sys_inc_dir.rglob("*")):
            if p.is_file() and p.relative_to(sys_inc_dir).as_posix() not in SYS_ALLOWED_PUBLIC_HEADERS:
                violations.append(
                    f"{p.relative_to(ROOT).as_posix()}: [sys-purity] forbidden non-system public header in modules/sys"
                )
    for f in iter_source_files(MODULES / "sys"):
        scanned += 1
        rel = f.relative_to(ROOT).as_posix()
        txt = f.read_text(encoding="utf-8", errors="replace")
        for lineno, line in enumerate(txt.splitlines(), 1):
            m = INCLUDE_RE.search(line)
            if m and m.group(1) not in {"value", "sys"}:
                violations.append(f"{rel}:{lineno}: [sys] forbidden include <numkit/{m.group(1)}/...>")
            if RX_SYS_FORBIDDEN_KEEL.search(line):
                violations.append(
                    f"{rel}:{lineno}: [sys-purity] modules/sys must not include domain/math/crypto/compress keel headers"
                )

    # 3. Base domain math modules (L1.5: math, linalg, ode, optim, dsp) — zero Engine / plugin dependencies
    for mod_name, allowed in DOMAIN_BASE_PREFIXES.items():
        for f in iter_source_files(MODULES / mod_name):
            scanned += 1
            rel = f.relative_to(ROOT).as_posix()
            for lineno, line in enumerate(f.read_text(encoding="utf-8", errors="replace").splitlines(), 1):
                m = INCLUDE_RE.search(line)
                if m and m.group(1) not in allowed:
                    violations.append(f"{rel}:{lineno}: [{mod_name}] forbidden include <numkit/{m.group(1)}/...>")

    # 4. numkit_engine (L2), bundle composition (L3), & codegen (L3)
    nk_root = MODULES / "engine"
    if not (nk_root / "include" / "numkit" / "engine" / "engine.hpp").is_file():
        violations.append("modules/engine/include/numkit/engine/engine.hpp: [numkit-engine-purity] missing engine/engine.hpp")
    for obsolete_hdr in ("include/numkit/numkit.hpp", "include/numkit/engine.hpp",
                         "include/numkit/core/engine.hpp",
                         "include/numkit/core/standard_engine.hpp",
                         "include/numkit/core/standard_library.hpp",
                         "include/numkit/core/c_api.h",
                         "include/numkit/engine/standard_engine.hpp",
                         "include/numkit/engine/standard_library.hpp"):
        if (nk_root / obsolete_hdr).exists():
            violations.append(f"modules/engine/{obsolete_hdr}: [numkit-engine-purity] bundle/retired header must not live inside modules/engine")
    if not (nk_root / "tests" / "cpp_api_test.cpp").is_file():
        violations.append("modules/engine/tests/cpp_api_test.cpp: [numkit-clean] missing direct C++ API test")
    nk_src_dir = nk_root / "src"
    if nk_src_dir.is_dir():
        for p in sorted(nk_src_dir.iterdir()):
            if p.is_dir() and p.name not in NUMKIT_ENGINE_CANONICAL_SRC_DIRS:
                violations.append(
                    f"{p.relative_to(ROOT).as_posix()}: [numkit-structure] non-canonical directory under src/ "
                    f"(allowed: {sorted(NUMKIT_ENGINE_CANONICAL_SRC_DIRS)})"
                )
    m_lang_root = MODULES / "m_lang"
    m_lang_src_dir = m_lang_root / "src"
    if m_lang_src_dir.is_dir():
        for p in sorted(m_lang_src_dir.iterdir()):
            if p.is_dir() and p.name not in M_LANG_CANONICAL_SRC_DIRS:
                violations.append(
                    f"{p.relative_to(ROOT).as_posix()}: [m_lang-structure] non-canonical directory under src/ "
                    f"(allowed: {sorted(M_LANG_CANONICAL_SRC_DIRS)})"
                )
    nk_lang_root = MODULES / "nk_lang"
    nk_lang_src_dir = nk_lang_root / "src"
    if nk_lang_src_dir.is_dir():
        for p in sorted(nk_lang_src_dir.iterdir()):
            if p.is_dir() and p.name not in NK_LANG_CANONICAL_SRC_DIRS:
                violations.append(
                    f"{p.relative_to(ROOT).as_posix()}: [nk_lang-structure] non-canonical directory under src/ "
                    f"(allowed: {sorted(NK_LANG_CANONICAL_SRC_DIRS)})"
                )
    nk_inc_dir = nk_root / "include" / "numkit"
    if nk_inc_dir.is_dir():
        for p in sorted(nk_inc_dir.iterdir()):
            if p.is_dir() and p.name in NUMKIT_RETIRED_INC_DIRS:
                violations.append(
                    f"{p.relative_to(ROOT).as_posix()}: [numkit-structure] retired header directory forbidden"
                )
    nk_cmake = nk_root / "CMakeLists.txt"
    if nk_cmake.is_file():
        cmake_txt = nk_cmake.read_text(encoding="utf-8", errors="replace")
        for forbidden_dep in ("keel::linalg", "keel::crypto", "keel::compress", "keel::hdf5", "keel::matfile"):
            if forbidden_dep in cmake_txt:
                violations.append(f"modules/engine/CMakeLists.txt: [numkit-engine-purity] forbidden dependency '{forbidden_dep}'")
        for m_num in re.finditer(r"\bnumkit_([a-z0-9_]+)\b", cmake_txt):
            tok = m_num.group(1)
            if tok not in {"value", "value_c", "sys", "engine", "engine_c", "engine_test", "engine_keel_guidelines"}:
                violations.append(
                    f"modules/engine/CMakeLists.txt: [numkit-engine-purity] forbidden target reference 'numkit_{tok}'"
                )

    # 4b. M-VM architectural isolation & hygiene gates (modules/m_lang)
    ml_vm_dir = m_lang_src_dir / "vm"
    if ml_vm_dir.is_dir():
        rx_inc_line = re.compile(r'^\s*#\s*include\b')
        rx_quoted_inc = re.compile(r'^\s*#\s*include\s*"')
        rx_vm_op_decl = re.compile(r'\b(?:exec|try)[A-Z]\w*\s*\(')
        rx_compiler_vm_inc = re.compile(r'^\s*#\s*include\s*["<]vm/')
        rx_compiler_vm_ref = re.compile(r'\bclass\s+VM\b|\bVM\s*[&*]')
        rx_vm_eng_internal = re.compile(r'^\s*#\s*include\s*["<]engine/engine_internal\.hpp')
        rx_vm_eng_public = re.compile(r'^\s*#\s*include\s*[<"]numkit/engine/engine\.hpp[>"]')
        rx_vm_tier1_forbid = re.compile(r'^\s*#\s*include\s*["<]vm/(?:vm|vm_impl|fiber|env_bridge|exec_ops)\.hpp')
        rx_vm_hdr_inc = re.compile(r'^\s*#\s*include\s*["<]vm/([A-Za-z0-9_]+\.hpp)[>"]')
        rx_friend_vm = re.compile(r'\bfriend\s+class\s+VM\s*;')
        vm_tier1_files = frozenset({
            "kernels.hpp", "tiled_internal.hpp", "inplace_ops.cpp",
            "kernels_arith.cpp", "cat_slice_ops.cpp", "indirect_index.cpp",
            "tiled_loop.cpp", "tiled_analyze.cpp",
        })

        vm_hpp = ml_vm_dir / "vm.hpp"
        if not vm_hpp.is_file():
            violations.append("modules/m_lang/src/vm/vm.hpp: [vm-header-budget] missing vm.hpp")
        else:
            vm_hpp_lines = vm_hpp.read_text(encoding="utf-8", errors="replace").splitlines()
            if len(vm_hpp_lines) > 135:
                violations.append(
                    f"modules/m_lang/src/vm/vm.hpp: [vm-header-budget] {len(vm_hpp_lines)} lines exceeds limit of 135"
                )
            inc_cnt = sum(1 for ln in vm_hpp_lines if rx_inc_line.match(ln))
            if inc_cnt > 8:
                violations.append(
                    f"modules/m_lang/src/vm/vm.hpp: [vm-header-budget] {inc_cnt} #include directives exceeds limit of 8"
                )
            for idx_ln, ln in enumerate(vm_hpp_lines, 1):
                if rx_quoted_inc.match(ln):
                    violations.append(
                        f"modules/m_lang/src/vm/vm.hpp:{idx_ln}: [vm-header-budget] internal quoted #include forbidden in opaque facade"
                    )

        vm_impl_hpp = ml_vm_dir / "vm_impl.hpp"
        if not vm_impl_hpp.is_file():
            violations.append("modules/m_lang/src/vm/vm_impl.hpp: [vm-impl-budget] missing vm_impl.hpp")
        else:
            impl_txt = vm_impl_hpp.read_text(encoding="utf-8", errors="replace")
            impl_lines = impl_txt.splitlines()
            if len(impl_lines) > 145:
                violations.append(
                    f"modules/m_lang/src/vm/vm_impl.hpp: [vm-impl-budget] {len(impl_lines)} lines exceeds limit of 145"
                )
            stripped_impl = strip_comments_and_strings(impl_txt)
            for idx_ln, ln in enumerate(stripped_impl.splitlines(), 1):
                if rx_vm_op_decl.search(ln):
                    violations.append(
                        f"modules/m_lang/src/vm/vm_impl.hpp:{idx_ln}: [vm-impl-budget] opcode executor declaration forbidden in vm_impl.hpp"
                    )

        for f in sorted(ml_vm_dir.iterdir()):
            if not f.is_file() or f.suffix not in SRC_SUFFIXES:
                continue
            rel = f.relative_to(ROOT).as_posix()
            if f.suffix == ".cpp":
                nlines = len(f.read_text(encoding="utf-8", errors="replace").splitlines())
                if nlines > 650:
                    violations.append(
                        f"{rel}: [vm-impl-budget] {nlines} lines exceeds limit of 650"
                    )
            if f.name.lower().startswith("vm") and f.name not in {"vm.hpp", "vm.cpp", "vm_impl.hpp", "vm_host.hpp"}:
                violations.append(
                    f"{rel}: [vm-clean-naming] redundant 'vm' prefix forbidden in src/vm/ filename"
                )
            vm_txt = f.read_text(encoding="utf-8", errors="replace")
            for idx_ln, ln in enumerate(vm_txt.splitlines(), 1):
                if rx_vm_eng_internal.match(ln):
                    violations.append(
                        f"{rel}:{idx_ln}: [vm-engine-isolation] forbidden include of engine/engine_internal.hpp in src/vm/"
                    )
                if rx_vm_eng_public.match(ln):
                    violations.append(
                        f"{rel}:{idx_ln}: [vm-engine-isolation] forbidden include of numkit/engine/engine.hpp in src/vm/"
                    )
                if f.name in vm_tier1_files and rx_vm_tier1_forbid.match(ln):
                    violations.append(
                        f"{rel}:{idx_ln}: [vm-tier1-isolation] Tier 1 kernel file must not include {ln.strip()}"
                    )

        ml_compiler_dir = m_lang_src_dir / "compiler"
        if ml_compiler_dir.is_dir():
            for f in sorted(ml_compiler_dir.rglob("*")):
                if not f.is_file() or f.suffix not in SRC_SUFFIXES:
                    continue
                rel = f.relative_to(ROOT).as_posix()
                raw_txt = f.read_text(encoding="utf-8", errors="replace")
                for idx_ln, ln in enumerate(raw_txt.splitlines(), 1):
                    if rx_compiler_vm_inc.match(ln):
                        violations.append(
                            f"{rel}:{idx_ln}: [vm-compiler-isolation] compiler must not include vm/ headers"
                        )
                stripped_comp = strip_comments_and_strings(raw_txt)
                for idx_ln, ln in enumerate(stripped_comp.splitlines(), 1):
                    if rx_compiler_vm_ref.search(ln):
                        violations.append(
                            f"{rel}:{idx_ln}: [vm-compiler-isolation] compiler must not reference VM"
                        )

        for scan_dir in (nk_root / "include", nk_src_dir, m_lang_root / "include", m_lang_src_dir):
            if not scan_dir.is_dir():
                continue
            for f in sorted(scan_dir.rglob("*")):
                if not f.is_file() or f.suffix not in SRC_SUFFIXES:
                    continue
                rel = f.relative_to(ROOT).as_posix()
                stripped = strip_comments_and_strings(f.read_text(encoding="utf-8", errors="replace"))
                for idx_ln, ln in enumerate(stripped.splitlines(), 1):
                    if rx_friend_vm.search(ln):
                        violations.append(
                            f"{rel}:{idx_ln}: [vm-engine-isolation] 'friend class VM;' forbidden outside VmHost contract"
                        )

        for f in sorted(m_lang_src_dir.rglob("*")):
            if not f.is_file() or f.suffix not in SRC_SUFFIXES:
                continue
            rel = f.relative_to(ROOT).as_posix()
            if rel.startswith("modules/m_lang/src/vm/"):
                continue
            for idx_ln, ln in enumerate(f.read_text(encoding="utf-8", errors="replace").splitlines(), 1):
                m_vm_hdr = rx_vm_hdr_inc.match(ln)
                if not m_vm_hdr:
                    continue
                hdr_name = m_vm_hdr.group(1)
                if hdr_name == "vm.hpp":
                    continue
                if hdr_name == "vm_host.hpp" and rel == "modules/m_lang/src/runtime/vm_host.cpp":
                    continue
                violations.append(
                    f"{rel}:{idx_ln}: [vm-private-headers] forbidden include of private VM header vm/{hdr_name}"
                )

    # 4c. Engine / Language facade & internal DAG isolation gates
    nk_pub_inc = nk_root / "include" / "numkit" / "engine"
    if nk_pub_inc.is_dir():
        rx_pub_internal_inc = re.compile(
            r'^\s*#\s*include\s*["<](?:common|frontend|compiler|vm|engine|lang|debug|reactive|runtime)/'
        )
        rx_friend = re.compile(r'\bfriend\b')
        rx_engine_ref_member = re.compile(r'\bEngine\s*&\s*engine_\s*;')
        rx_heavy_pub_inc = re.compile(r'^\s*#\s*include\s*[<"]numkit/(?:engine/debug_session|(?:m_lang|nk_lang)/[^>"]+)\.hpp[>"]')
        rx_hash_inc = re.compile(r'^\s*#\s*include\s*[<"]keel/hash_(?:map|set)\.h[>"]')
        for hpp in sorted(nk_pub_inc.glob("*.hpp")):
            rel = hpp.relative_to(ROOT).as_posix()
            raw = hpp.read_text(encoding="utf-8", errors="replace")
            raw_lines = raw.splitlines()
            stripped = strip_comments_and_strings(raw)
            for idx_ln, ln in enumerate(raw_lines, 1):
                if rx_pub_internal_inc.match(ln):
                    violations.append(
                        f"{rel}:{idx_ln}: [engine-public-opaque] public header must not include internal header {ln.strip()}"
                    )
                if hpp.name in {"engine.hpp", "reactive_session.hpp"} and rx_heavy_pub_inc.match(ln):
                    violations.append(
                        f"{rel}:{idx_ln}: [engine-public-opaque] public header must not include {ln.strip()}"
                    )
                if hpp.name == "plugin_loader.hpp" and rx_hash_inc.match(ln):
                    violations.append(
                        f"{rel}:{idx_ln}: [engine-public-opaque] sealed plugin_loader.hpp must not include {ln.strip()}"
                    )
            for idx_ln, ln in enumerate(stripped.splitlines(), 1):
                if rx_friend.search(ln):
                    violations.append(
                        f"{rel}:{idx_ln}: [engine-public-opaque] 'friend' declaration forbidden in public header"
                    )
                if hpp.name in {"debug_session.hpp", "reactive_session.hpp", "plugin_loader.hpp"} and rx_engine_ref_member.search(ln):
                    violations.append(
                        f"{rel}:{idx_ln}: [engine-public-opaque] unsealed Engine& engine_ member forbidden in facade"
                    )

    rx_parser_cursor = re.compile(r'\b(?:pos_|nestingDepth_|stmtOrdinal_)\b')
    rx_lexer_cursor = re.compile(r'\b(?:pos_|line_|col_|bracketStack_)\b')
    rx_only_fwd = re.compile(r'^\s*(?:(?:class|struct)\s+[A-Za-z_]\w*\s*;)?\s*$')
    for lang_mod, lang_root_dir in (("m_lang", m_lang_root), ("nk_lang", nk_lang_root)):
        lang_src = lang_root_dir / "src"
        if lang_src.is_dir():
            for sf in sorted(lang_src.rglob("*")):
                if sf.is_file() and sf.name.startswith(("m_", "nk_", "rt_nk_")):
                    violations.append(
                        f"{sf.relative_to(ROOT).as_posix()}: [lang-namespace-hygiene] redundant language prefix in src filename '{sf.name}'"
                    )
        lang_pub_dir = lang_root_dir / "include" / "numkit" / lang_mod
        if not lang_pub_dir.is_dir():
            continue
        for hpp in sorted(lang_pub_dir.rglob("*.hpp")):
            rel = hpp.relative_to(ROOT).as_posix()
            raw = hpp.read_text(encoding="utf-8", errors="replace")
            raw_lines = raw.splitlines()
            stripped = strip_comments_and_strings(raw)
            if hpp.name.startswith(("m_", "nk_", "rt_nk_")):
                violations.append(
                    f"{rel}: [lang-namespace-hygiene] redundant language prefix in header filename '{hpp.name}'"
                )
            if lang_mod == "m_lang" and hpp.name == "parser.hpp" and len(raw_lines) > 45:
                violations.append(
                    f"{rel}: [lang-public-opaque] sealed parser.hpp {len(raw_lines)} lines exceeds limit of 45"
                )
            in_root_numkit_ns = False
            for idx_ln, ln in enumerate(stripped.splitlines(), 1):
                if hpp.name == "parser.hpp" and rx_parser_cursor.search(ln):
                    violations.append(
                        f"{rel}:{idx_ln}: [lang-public-opaque] parser cursor field forbidden in public {hpp.name}"
                    )
                if hpp.name == "lexer.hpp" and rx_lexer_cursor.search(ln):
                    violations.append(
                        f"{rel}:{idx_ln}: [lang-public-opaque] scanner cursor field forbidden in public {hpp.name}"
                    )
                if re.search(r"\bnamespace\s+numkit::codegen\b", ln):
                    violations.append(
                        f"{rel}:{idx_ln}: [lang-namespace-hygiene] L2 {lang_mod} header must not open L1 namespace numkit::codegen"
                    )
                if lang_mod == "nk_lang" and re.search(r"\b(?:Nk[A-Z]\w*|kNk[A-Z]\w*)\b", ln):
                    violations.append(
                        f"{rel}:{idx_ln}: [lang-namespace-hygiene] redundant Nk/kNk prefix forbidden inside namespace numkit::nk_lang"
                    )
                if re.match(r"^\s*namespace\s+numkit\s*\{\s*$", ln):
                    in_root_numkit_ns = True
                elif in_root_numkit_ns:
                    if re.match(r"^\s*\}\s*$", ln):
                        in_root_numkit_ns = False
                    elif not rx_only_fwd.match(ln):
                        violations.append(
                            f"{rel}:{idx_ln}: [lang-namespace-hygiene] root namespace numkit in {lang_mod} public header may only contain L0/L1 forward declarations"
                        )

    rx_l01_lang_leak = re.compile(r"\b(?:UserFunction|nkMatrix|nkMatrixUninit|isNkMatrix|isNkScalar|stampNkMatrix|nkRank|Nk[A-Z]\w*|kNk[A-Z]\w*)\b")
    for l01_mod in ("value", "sys", "engine", "codegen"):
        l01_inc = MODULES / l01_mod / "include"
        if not l01_inc.is_dir():
            continue
        for hpp in sorted(l01_inc.rglob("*.hpp")):
            rel = hpp.relative_to(ROOT).as_posix()
            stripped = strip_comments_and_strings(hpp.read_text(encoding="utf-8", errors="replace"))
            for idx_ln, ln in enumerate(stripped.splitlines(), 1):
                m_leak = rx_l01_lang_leak.search(ln)
                if m_leak:
                    violations.append(
                        f"{rel}:{idx_ln}: [l0-l1-lang-agnostic] language-specific symbol '{m_leak.group(0)}' forbidden in L0/L1 public header"
                    )

    if nk_src_dir.is_dir():
        dag_allowed = {
            "common": set(),
            "engine": {"common"},
            "debug": {"common", "engine"},
            "reactive": {"common", "engine"},
        }
        rx_internal_layer_inc = re.compile(r'^\s*#\s*include\s*"([a-zA-Z0-9_]+)/')
        for f in sorted(nk_src_dir.rglob("*")):
            if not f.is_file() or f.suffix not in SRC_SUFFIXES:
                continue
            parts = f.relative_to(nk_src_dir).parts
            if len(parts) < 2:
                continue
            layer = parts[0]
            if layer not in dag_allowed:
                continue
            rel = f.relative_to(ROOT).as_posix()
            if f.name == "engine_internal.hpp":
                violations.append(f"{rel}: [engine-clean-naming] retired engine_internal.hpp forbidden")
            if layer == "common" and f.name in {"debugger.hpp", "debugger.cpp"}:
                violations.append(
                    f"{rel}: [engine-internal-dag] concrete debugger belongs in src/debug/, not src/common/"
                )
            if layer == "engine" and f.suffix == ".cpp":
                nlines = len(f.read_text(encoding="utf-8", errors="replace").splitlines())
                if nlines > 700:
                    violations.append(
                        f"{rel}: [engine-clean-naming] {nlines} lines exceeds limit of 700"
                    )
            for idx_ln, ln in enumerate(f.read_text(encoding="utf-8", errors="replace").splitlines(), 1):
                m_dag = rx_internal_layer_inc.match(ln)
                if m_dag:
                    tgt = m_dag.group(1)
                    if tgt in dag_allowed and tgt != layer and tgt not in dag_allowed[layer]:
                        violations.append(
                            f"{rel}:{idx_ln}: [engine-internal-dag] forbidden cross-layer include {layer} -> {tgt}"
                        )

    for dag_root, dag_tag, dag_map in (
        (m_lang_src_dir, "m_lang-internal-dag", {
            "common": set(),
            "frontend": {"common"},
            "compiler": {"common", "frontend"},
            "vm": {"common"},
            "runtime": {"common", "frontend", "compiler", "vm"},
            "lang": {"common", "frontend", "runtime"},
        }),
        (nk_lang_src_dir, "nk_lang-internal-dag", {
            "frontend": set(),
            "compiler": {"frontend", "vm"},
            "vm": {"frontend", "compiler"},
        }),
    ):
        if not dag_root.is_dir():
            continue
        rx_internal_layer_inc = re.compile(r'^\s*#\s*include\s*"([a-zA-Z0-9_]+)/')
        for f in sorted(dag_root.rglob("*")):
            if not f.is_file() or f.suffix not in SRC_SUFFIXES:
                continue
            parts = f.relative_to(dag_root).parts
            if len(parts) < 2 or parts[0] not in dag_map:
                continue
            layer = parts[0]
            rel = f.relative_to(ROOT).as_posix()
            for idx_ln, ln in enumerate(f.read_text(encoding="utf-8", errors="replace").splitlines(), 1):
                m_dag = rx_internal_layer_inc.match(ln)
                if m_dag:
                    tgt = m_dag.group(1)
                    if tgt in dag_map and tgt != layer and tgt not in dag_map[layer]:
                        violations.append(
                            f"{rel}:{idx_ln}: [{dag_tag}] forbidden cross-layer include {layer} -> {tgt}"
                        )

        ml_comp_hpp = m_lang_src_dir / "compiler" / "compiler.hpp"
        if ml_comp_hpp.is_file():
            comp_raw = ml_comp_hpp.read_text(encoding="utf-8", errors="replace")
            comp_lines = comp_raw.splitlines()
            if len(comp_lines) > 110:
                violations.append(
                    f"modules/m_lang/src/compiler/compiler.hpp: [compiler-header-budget] {len(comp_lines)} lines exceeds limit of 110"
                )
            in_compiler_priv = False
            for idx_ln, ln in enumerate(strip_comments_and_strings(comp_raw).splitlines(), 1):
                if re.match(r'\s*class\s+Compiler\b', ln):
                    in_compiler_priv = True
                elif in_compiler_priv and re.match(r'\s*\};', ln):
                    in_compiler_priv = False
                elif in_compiler_priv and re.search(r'\b(?:chunk|currentOrigin|inLoop|loopDepth|upvalue)[A-Za-z0-9_]*_', ln):
                    violations.append(
                        f"modules/m_lang/src/compiler/compiler.hpp:{idx_ln}: [compiler-header-budget] mutable AST-walk cursor field forbidden on stateless Compiler"
                    )
        ml_comp_dir = m_lang_src_dir / "compiler"
        if ml_comp_dir.is_dir():
            for f in sorted(ml_comp_dir.iterdir()):
                if f.is_file() and f.suffix in SRC_SUFFIXES and f.name.lower().startswith("compiler_"):
                    violations.append(
                        f"{f.relative_to(ROOT).as_posix()}: [compiler-clean-naming] redundant 'compiler_' prefix forbidden"
                    )
        nk_eng_sub = nk_src_dir / "engine"
        if nk_eng_sub.is_dir():
            for f in sorted(nk_eng_sub.iterdir()):
                if f.is_file() and f.suffix in SRC_SUFFIXES and f.name.lower().startswith("engine_") and f.name != "engine_impl.hpp":
                    violations.append(
                        f"{f.relative_to(ROOT).as_posix()}: [engine-clean-naming] redundant 'engine_' prefix forbidden (except engine_impl.hpp)"
                    )

    # Domain flat-layout & hygiene gates (crypto, io, os, hdf5, str, time, table, pkg)
    for mod_name in ("crypto", "io", "os", "hdf5", "str", "time", "table"):
        _check_flat_domain_hygiene(mod_name, violations, forbid_stl_regex=(mod_name in {"str", "os"}))
    scanned += _check_flat_domain_hygiene(
        "pkg", violations, allowed_prefixes={"value", "sys", "engine", "pkg"},
    )

    # 4d. Pure Superbuild Purity Gate (zero root library dirs, zero StandardEngine)
    for forbidden_root_dir in ("include", "aot_include", "src", "apps/common", "apps/numkit_codegen"):
        if (ROOT / forbidden_root_dir).exists():
            violations.append(
                f"{forbidden_root_dir}/: [superbuild-purity] bundle must not contain '{forbidden_root_dir}/'"
            )
    rx_forbidden_bundle = re.compile(
        r'#\s*include\s*[<"]numkit/bundle/|\b(?:StandardEngine|StandardLibrary|makeStandardEngine|installStandardLibrary)\b'
    )
    rx_mod_app_inc = re.compile(r'#\s*include\s*[<"](?:[^>"]*apps/|cli_host\.hpp|cli_repl\.hpp|test_aot_host\.hpp)[>"]')
    rx_test_app_inc = re.compile(r'#\s*include\s*[<"](?:[^>"]*apps/|cli_host\.hpp|cli_repl\.hpp)[>"]')
    for scan_sub in (MODULES, ROOT / "apps", ROOT / "tests"):
        if not scan_sub.is_dir():
            continue
        for f in sorted(scan_sub.rglob("*")):
            if not f.is_file() or f.suffix not in SRC_SUFFIXES:
                continue
            rel = f.relative_to(ROOT).as_posix()
            txt = f.read_text(encoding="utf-8", errors="replace")
            code_only = strip_comments_and_strings(txt)
            for lineno, line in enumerate(txt.splitlines(), 1):
                if "#include" in line and "numkit/bundle/" in line:
                    violations.append(f"{rel}:{lineno}: [superbuild-purity] forbidden include of numkit/bundle/")
                if scan_sub == MODULES and rx_mod_app_inc.search(line):
                    violations.append(f"{rel}:{lineno}: [superbuild-purity] module must not include app/bundle host header")
                if scan_sub == ROOT / "tests" and rx_test_app_inc.search(line):
                    violations.append(f"{rel}:{lineno}: [superbuild-purity] tests/ must not include apps/ header")
            for lineno, line in enumerate(code_only.splitlines(), 1):
                if rx_forbidden_bundle.search(line):
                    violations.append(f"{rel}:{lineno}: [superbuild-purity] forbidden StandardEngine/StandardLibrary symbol")
    apps_dir = ROOT / "apps"
    if apps_dir.is_dir():
        for f in sorted(apps_dir.rglob("*")):
            if f.is_file() and f.suffix in SRC_SUFFIXES:
                scanned += 1
                rel = f.relative_to(ROOT).as_posix()
                nlines = len(f.read_text(encoding="utf-8", errors="replace").splitlines())
                if nlines > 650:
                    violations.append(f"{rel}: [bundle-size-budget] {nlines} lines exceeds limit of 650 lines")

    # 4e. Permanent UI decoupling gate: nk_lang & nk_codegen must remain 100% UI-free
    rx_nk_ui_inc = re.compile(r'(?:ui_host\.hpp|<\s*numkit/nk_ui/)')
    rx_nk_ui_sym = re.compile(
        r'\b(?:UiHost|UiCanvas|UiRect|UiBorder|UiBoxOpts|UiRunOpts|requiresUi|hasUiRun|setUiHost|getUiHost)\b'
    )
    rx_nk_ui_str = re.compile(r'"ui(?:\.[A-Za-z0-9_]+)?"')
    for ui_free_mod in ("nk_lang", "nk_codegen"):
        for sub_name in ("include", "src", "tests"):
            sub_dir = MODULES / ui_free_mod / sub_name
            if not sub_dir.is_dir():
                continue
            for f in sorted(sub_dir.rglob("*")):
                if not f.is_file() or f.suffix not in SRC_SUFFIXES:
                    continue
                rel = f.relative_to(ROOT).as_posix()
                txt = f.read_text(encoding="utf-8", errors="replace")
                for lineno, line in enumerate(txt.splitlines(), 1):
                    if rx_nk_ui_inc.search(line):
                        violations.append(f"{rel}:{lineno}: [nk-ui-decoupling] forbidden UI header reference")
                code_only = strip_comments_and_strings(txt)
                for lineno, line in enumerate(code_only.splitlines(), 1):
                    m_ui = rx_nk_ui_sym.search(line)
                    if m_ui:
                        violations.append(
                            f"{rel}:{lineno}: [nk-ui-decoupling] forbidden UI symbol '{m_ui.group(0)}'"
                        )
                if sub_name in ("include", "src"):
                    no_comments = RX_COMMENTS.sub("", txt)
                    for lineno, line in enumerate(no_comments.splitlines(), 1):
                        m_str = rx_nk_ui_str.search(line)
                        if m_str:
                            violations.append(
                                f"{rel}:{lineno}: [nk-ui-decoupling] forbidden UI module literal {m_str.group(0)}"
                            )

    for mod_name in ("engine", "codegen", "m_lang", "m_codegen", "nk_lang", "nk_codegen", "nk_ui"):
        for f in iter_source_files(MODULES / mod_name):
            scanned += 1
            rel = f.relative_to(ROOT).as_posix()
            txt = f.read_text(encoding="utf-8", errors="replace")
            scan_txt = strip_comments_and_strings(txt)
            for lineno, line in enumerate(scan_txt.splitlines(), 1):
                m = INCLUDE_RE.search(line)
                if m:
                    prefix = m.group(1)
                    if mod_name == "engine":
                        if prefix not in ENGINE_ALLOWED_PREFIXES:
                            violations.append(
                                f"{rel}:{lineno}: [numkit-engine-purity] numkit_engine file must not include <numkit/{prefix}/...>"
                            )
                    elif mod_name == "codegen":
                        if prefix not in CODEGEN_CORE_ALLOWED_PREFIXES:
                            violations.append(
                                f"{rel}:{lineno}: [codegen-core-purity] numkit_codegen_core file must not include <numkit/{prefix}/...>"
                            )
                    elif mod_name == "m_lang":
                        if prefix not in M_LANG_ALLOWED_PREFIXES:
                            violations.append(
                                f"{rel}:{lineno}: [lang-isolation] m_lang file must not include <numkit/{prefix}/...>"
                            )
                    elif mod_name == "m_codegen":
                        if prefix not in M_CODEGEN_ALLOWED_PREFIXES:
                            violations.append(
                                f"{rel}:{lineno}: [lang-isolation] m_codegen file must not include <numkit/{prefix}/...>"
                            )
                    elif mod_name == "nk_lang":
                        if prefix not in NK_LANG_ALLOWED_PREFIXES:
                            violations.append(
                                f"{rel}:{lineno}: [lang-isolation] nk_lang file must not include <numkit/{prefix}/...>"
                            )
                    elif mod_name == "nk_codegen":
                        if prefix not in NK_CODEGEN_ALLOWED_PREFIXES:
                            violations.append(
                                f"{rel}:{lineno}: [lang-isolation] nk_codegen file must not include <numkit/{prefix}/...>"
                            )
                    elif mod_name == "nk_ui":
                        allowed_ui = NK_UI_AOT_ALLOWED_PREFIXES if f.name in NK_UI_AOT_FILES else NK_UI_ALLOWED_PREFIXES
                        if prefix not in allowed_ui:
                            violations.append(
                                f"{rel}:{lineno}: [lang-isolation] nk_ui file must not include <numkit/{prefix}/...>"
                            )
                if mod_name == "engine" and RX_ENGINE_FORBIDDEN_KEEL.search(line):
                    violations.append(
                        f"{rel}:{lineno}: [numkit-engine-purity] forbidden heavy keel IO/linalg/crypto/random include in numkit_engine"
                    )
            if mod_name in {"engine", "m_lang", "nk_lang"} and f.is_relative_to(MODULES / mod_name / "src"):
                if f.name.endswith("_reg.cpp"):
                    violations.append(f"{rel}: [numkit-clean] legacy *_reg.cpp file forbidden")
                if RX_LEGACY_REG_OR_ARGCHECK.search(txt):
                    violations.append(f"{rel}: [numkit-clean] legacy *_reg or *_argcheck symbol forbidden")
                code_only = strip_comments_and_strings(txt)
                for m_ea in RX_ELEM_AS.finditer(code_only):
                    lineno = code_only.count("\n", 0, m_ea.start()) + 1
                    violations.append(f"{rel}:{lineno}: [numkit-clean] elementwise '{m_ea.group(0).strip()}' forbidden")
                for m_txt in RX_MANUAL_IS_TEXT.finditer(code_only):
                    lineno = code_only.count("\n", 0, m_txt.start()) + 1
                    violations.append(f"{rel}:{lineno}: [numkit-clean] manual isChar/isString pair forbidden — use Value::isText()")

    # 4b. graphics (L3) — NEVER ide or plugins
    gfx_root = MODULES / "graphics"
    if not (gfx_root / "include" / "numkit" / "graphics.hpp").is_file():
        violations.append("modules/graphics/include/numkit/graphics.hpp: [graphics-clean] missing umbrella header")
    if not (gfx_root / "tests" / "cpp_api_test.cpp").is_file():
        violations.append("modules/graphics/tests/cpp_api_test.cpp: [graphics-clean] missing direct C++ API test")
    gfx_src = gfx_root / "src"
    gfx_allowed_dirs = {"common", "schema", "scene", "bridge", "render", "register"}
    if gfx_src.is_dir():
        for entry in sorted(gfx_src.iterdir()):
            rel_e = entry.relative_to(ROOT).as_posix()
            if entry.is_file() and entry.name != "c_api_gfx.cpp":
                violations.append(f"{rel_e}: [graphics-layout] loose file forbidden in modules/graphics/src/ root")
            elif entry.is_dir() and entry.name not in gfx_allowed_dirs:
                violations.append(f"{rel_e}: [graphics-layout] non-canonical directory (allowed: {sorted(gfx_allowed_dirs)})")
    for f in iter_source_files(gfx_root):
        scanned += 1
        rel = f.relative_to(ROOT).as_posix()
        txt = f.read_text(encoding="utf-8", errors="replace")
        for lineno, line in enumerate(txt.splitlines(), 1):
            m = INCLUDE_RE.search(line)
            if m and m.group(1) not in GRAPHICS_ALLOWED_PREFIXES:
                violations.append(f"{rel}:{lineno}: [graphics] forbidden include <numkit/{m.group(1)}/...>")
        if f.name.endswith("_reg.cpp"):
            violations.append(f"{rel}: [graphics-clean] legacy *_reg.cpp file forbidden")
        if RX_LEGACY_REG_OR_ARGCHECK.search(txt):
            violations.append(f"{rel}: [graphics-clean] legacy *_reg or *_argcheck symbol forbidden")
        code_only = strip_comments_and_strings(txt)
        for m_txt in RX_MANUAL_IS_TEXT.finditer(code_only):
            lineno = code_only.count("\n", 0, m_txt.start()) + 1
            violations.append(
                f"{rel}:{lineno}: [graphics-clean] manual isChar/isString pair forbidden — use Value::isText()"
            )
        for m_ea in RX_ELEM_AS.finditer(code_only):
            lineno = code_only.count("\n", 0, m_ea.start()) + 1
            violations.append(
                f"{rel}:{lineno}: [graphics-clean] elementwise '{m_ea.group(0).strip()}' forbidden — use toScalar()/viewDouble()/copyAsDouble()"
            )

    # 4b2. m_ui (L3) — NEVER ide or plugins
    mui_root = MODULES / "m_ui"
    if mui_root.is_dir():
        if not (mui_root / "include" / "numkit" / "m_ui.hpp").is_file():
            violations.append("modules/m_ui/include/numkit/m_ui.hpp: [m_ui-clean] missing public header")
        if not (mui_root / "tests" / "cpp_api_test.cpp").is_file():
            violations.append("modules/m_ui/tests/cpp_api_test.cpp: [m_ui-clean] missing direct C++ API test")
        for f in iter_source_files(mui_root):
            scanned += 1
            rel = f.relative_to(ROOT).as_posix()
            txt = f.read_text(encoding="utf-8", errors="replace")
            for lineno, line in enumerate(txt.splitlines(), 1):
                m = INCLUDE_RE.search(line)
                if m and m.group(1) not in M_UI_ALLOWED_PREFIXES:
                    violations.append(f"{rel}:{lineno}: [m_ui] forbidden include <numkit/{m.group(1)}/...>")
            code_only = strip_comments_and_strings(txt)
            for m_ea in RX_ELEM_AS.finditer(code_only):
                lineno = code_only.count("\n", 0, m_ea.start()) + 1
                violations.append(f"{rel}:{lineno}: [m_ui-clean] elementwise '{m_ea.group(0).strip()}' forbidden")
            for m_txt in RX_MANUAL_IS_TEXT.finditer(code_only):
                lineno = code_only.count("\n", 0, m_txt.start()) + 1
                violations.append(f"{rel}:{lineno}: [m_ui-clean] manual isChar/isString pair forbidden — use Value::isText()")

    # 4c. ide_worker (L4) — NEVER plugins
    worker_root = MODULES / "ide_worker"
    if not (worker_root / "tests" / "cpp_api_test.cpp").is_file():
        violations.append("modules/ide_worker/tests/cpp_api_test.cpp: [ide_worker-clean] missing direct C++ API test")
    worker_src = worker_root / "src"
    worker_allowed_dirs = {"session", "format", "workspace", "figure"}
    if worker_src.is_dir():
        for entry in sorted(worker_src.iterdir()):
            rel_e = entry.relative_to(ROOT).as_posix()
            if entry.is_file():
                violations.append(f"{rel_e}: [ide_worker-layout] loose file forbidden in modules/ide_worker/src/ root")
            elif entry.is_dir() and entry.name not in worker_allowed_dirs:
                violations.append(f"{rel_e}: [ide_worker-layout] non-canonical directory (allowed: {sorted(worker_allowed_dirs)})")
    for f in iter_source_files(worker_root):
        scanned += 1
        rel = f.relative_to(ROOT).as_posix()
        txt = f.read_text(encoding="utf-8", errors="replace")
        for lineno, line in enumerate(txt.splitlines(), 1):
            m = INCLUDE_RE.search(line)
            if m and m.group(1) not in IDE_WORKER_ALLOWED_PREFIXES:
                violations.append(f"{rel}:{lineno}: [ide_worker] forbidden include <numkit/{m.group(1)}/...>")
        if RX_LEGACY_REG_OR_ARGCHECK.search(txt):
            violations.append(f"{rel}: [ide_worker-clean] legacy *_reg or *_argcheck symbol forbidden")
        code_only = strip_comments_and_strings(txt)
        for m_ea in RX_ELEM_AS.finditer(code_only):
            lineno = code_only.count("\n", 0, m_ea.start()) + 1
            violations.append(f"{rel}:{lineno}: [ide_worker-clean] elementwise '{m_ea.group(0).strip()}' forbidden")
        for m_txt in RX_MANUAL_IS_TEXT.finditer(code_only):
            lineno = code_only.count("\n", 0, m_txt.start()) + 1
            violations.append(f"{rel}:{lineno}: [ide_worker-clean] manual isChar/isString pair forbidden — use Value::isText()")

    # 5. Plugin toolboxes (L3): must NEVER include core, graphics, or ide
    for tb in PLUGIN_TOOLBOXES:
        tb_dir = MODULES / tb
        manifest = tb_dir / "manifest.json"
        if not manifest.exists():
            violations.append(f"modules/{tb}/manifest.json: missing plugin manifest")
        else:
            try:
                data = json.loads(manifest.read_text(encoding="utf-8"))
                if not data.get("exports") and not data.get("functions"):
                    violations.append(f"modules/{tb}/manifest.json: empty exports list")
            except Exception as e:
                violations.append(f"modules/{tb}/manifest.json: invalid JSON ({e})")

        for f in iter_source_files(tb_dir):
            scanned += 1
            rel = f.relative_to(ROOT).as_posix()
            for lineno, line in enumerate(f.read_text(encoding="utf-8", errors="replace").splitlines(), 1):
                m = INCLUDE_RE.search(line)
                if m and m.group(1) in {"engine", "m_lang", "m_codegen", "nk_lang", "nk_codegen", "nk_ui", "codegen", "core", "graphics", "ide"}:
                    violations.append(f"{rel}:{lineno}: [{tb}] plugin must not include <numkit/{m.group(1)}/...>")

    # 5b. Domain/plugin AOT wrapper headers (`modules/<mod>/aot/numkit/<mod>/*.hpp`)
    for mod_dir in sorted(MODULES.glob("*")):
        aot_dir = mod_dir / "aot"
        if not aot_dir.is_dir():
            continue
        mod_name = mod_dir.name
        allowed_aot_prefixes = {"codegen", mod_name}
        if mod_name == "signal":
            allowed_aot_prefixes.add("dsp")
        for p in sorted(aot_dir.rglob("*")):
            if not p.is_file():
                continue
            scanned += 1
            rel = p.relative_to(ROOT).as_posix()
            rel_aot = p.relative_to(aot_dir).as_posix()
            if p.suffix != ".hpp" or not rel_aot.startswith(f"numkit/{mod_name}/"):
                violations.append(
                    f"{rel}: [aot-layout] expected canonical path modules/{mod_name}/aot/numkit/{mod_name}/*.hpp"
                )
                continue
            txt = p.read_text(encoding="utf-8", errors="replace")
            code_only = strip_comments_and_strings(txt)
            for lineno, line in enumerate(code_only.splitlines(), 1):
                m = INCLUDE_RE.search(line)
                if m and m.group(1) not in allowed_aot_prefixes:
                    violations.append(f"{rel}:{lineno}: [aot-layering] forbidden include <numkit/{m.group(1)}/...>")
            if re.search(r"\bnamespace\s*\{", code_only):
                violations.append(f"{rel}: [header-hygiene] anonymous namespace {{ forbidden inside AOT header")
            if re.search(r"\[\[maybe_unused\]\]\s*(?:(?:inline|static|constexpr)\s+)*(?:Value|void|bool|char|keel::|int|double|float)", code_only):
                violations.append(f"{rel}: [header-hygiene] [[maybe_unused]] free function forbidden inside AOT header")
            nlines = count_code_lines(txt)
            if nlines > 300:
                violations.append(f"{rel}: [aot-hpp-size-budget] {nlines} code lines exceeds limit of 300 code lines")

    # 6. ide (L4): pure GuiKit + NKIP client — only <numkit/ide/...>, zero engine headers
    ide_dir = MODULES / "ide"
    if ide_dir.exists():
        for d in ("include", "src", "apps"):
            sub = ide_dir / d
            if not sub.exists():
                continue
            for f in sorted(sub.rglob("*")):
                if not f.is_file() or f.suffix not in SRC_SUFFIXES:
                    continue
                scanned += 1
                rel = f.relative_to(ROOT).as_posix()
                for lineno, line in enumerate(f.read_text(encoding="utf-8", errors="replace").splitlines(), 1):
                    m = INCLUDE_RE.search(line)
                    if m and m.group(1) != "ide":
                        violations.append(f"{rel}:{lineno}: [ide] forbidden engine include <numkit/{m.group(1)}/...>")

    # 7. File-size budget gates on refactored modules (.cpp, compute .cpp, and .hpp)
    for mod_name, max_lines in CPP_LINE_BUDGETS.items():
        src_dir = MODULES / mod_name / "src"
        if not src_dir.is_dir():
            continue
        compute_max = COMPUTE_CPP_LINE_BUDGETS.get(mod_name)
        for cpp in sorted(src_dir.rglob("*.cpp")):
            nlines = len(cpp.read_text(encoding="utf-8", errors="replace").splitlines())
            rel = cpp.relative_to(ROOT).as_posix()
            if nlines > max_lines:
                violations.append(f"{rel}: [{mod_name}-size-budget] {nlines} lines exceeds limit of {max_lines} lines")
            if compute_max is not None and "/register/" not in rel and nlines > compute_max:
                violations.append(
                    f"{rel}: [{mod_name}-compute-size-budget] {nlines} lines exceeds compute limit of {compute_max} lines"
                )

    for mod_name, max_pub_lines in PUBLIC_HPP_LINE_BUDGETS.items():
        inc_dir = MODULES / mod_name / "include"
        if inc_dir.is_dir():
            for hpp in sorted(inc_dir.rglob("*.hpp")):
                rel = hpp.relative_to(ROOT).as_posix()
                limit = max_pub_lines
                if mod_name == "engine" and "/include/numkit/engine/spi/" in rel:
                    limit = SRC_HPP_LINE_BUDGETS.get(mod_name, max_pub_lines)
                nlines = count_code_lines(hpp.read_text(encoding="utf-8", errors="replace"))
                if nlines > limit:
                    violations.append(
                        f"{rel}: [{mod_name}-hpp-size-budget] {nlines} code lines exceeds public header limit of {limit} code lines"
                    )
    for mod_name, max_src_lines in SRC_HPP_LINE_BUDGETS.items():
        src_dir = MODULES / mod_name / "src"
        if src_dir.is_dir():
            for hpp in sorted(src_dir.rglob("*.hpp")):
                nlines = count_code_lines(hpp.read_text(encoding="utf-8", errors="replace"))
                if nlines > max_src_lines:
                    rel = hpp.relative_to(ROOT).as_posix()
                    violations.append(
                        f"{rel}: [{mod_name}-src-hpp-size-budget] {nlines} code lines exceeds src header limit of {max_src_lines} code lines"
                    )

    # 8. Anti-duplication & loop hygiene gates
    forbidden_header_suffixes = (
        "fft_radix2.hpp",
        "fft_one_sided.hpp",
        "dsp_helpers.hpp",
        "reduce_vecdim.hpp",
        "detail/strfun/scan_core.hpp",
        "detail/specfun/discrete_detail.hpp",
        "detail/datafun/discrete_detail.hpp",
        "regress/glm_detail.hpp",
        "regress/lasso_detail.hpp",
        "control/internal/numerics.hpp",
        "detail/strfun/regex_detail.hpp",
        "detail/strfun/strings_detail.hpp",
        "ops/poly_helpers.hpp",
        "ops/io_helpers.hpp",
        "ops/rows_helpers.hpp",
        "ops/kernels.hpp",
        "ops/blas.hpp",
        "ops/blas1.hpp",
        "ops/blas2.hpp",
        "ops/blas3.hpp",
        "detail/ops/binary_ops_detail.hpp",
        "detail/ops/unary_ops_detail.hpp",
        "ops/la_solve.hpp",
        "ops/nan_reductions.hpp",
        "ops/compiler.hpp",
        "ops/binary_ops.hpp",
        "ops/fused/fused_kernels.hpp",
        "detail/ops/transpose_kernels.hpp",
        "detail/datafun/cumsum.hpp",
        "detail/datafun/var_reduction.hpp",
        "detail/polyfun/polynomials_detail.hpp",
        "detail/polyfun/integration_detail.hpp",
        "detail/polyfun/interp_detail.hpp",
        "ops/matlab_mt19937.hpp",
        "ops/include/numkit/builtin/detail/datatypes/types_detail.hpp",
        "ops/include/numkit/builtin/detail/elfun/_unary_hint.hpp",
        "ops/include/numkit/builtin/detail/elmat/manip_detail.hpp",
        "ops/include/numkit/builtin/detail/elmat/matrix_detail.hpp",
    )
    allowed_stats_dist_details = {
        "fisher_f_detail.hpp",
        "students_t_detail.hpp",
        "multivariate_detail.hpp",
    }
    elem_as_double_total = 0
    elem_as_double_budget = 25

    rx_retired_ops = re.compile(r"(?i)\bnumkit_ops\b|\bnumkit::ops\b|<\s*numkit/ops/|\bnumkit/ops(?:\.git)?\b")
    for cm in [ROOT / "CMakeLists.txt", *sorted(MODULES.glob("*/CMakeLists.txt"))]:
        if cm.is_file() and rx_retired_ops.search(cm.read_text(encoding="utf-8", errors="replace")):
            rel_cm = cm.relative_to(ROOT).as_posix()
            violations.append(f"{rel_cm}: [retired-ops] reference to removed numkit/ops target/repo is forbidden")
    for root_sub in (ROOT / "apps",):
        if root_sub.is_dir():
            for p in sorted(root_sub.rglob("*")):
                if p.is_file() and p.suffix in SRC_SUFFIXES:
                    if rx_retired_ops.search(p.read_text(encoding="utf-8", errors="replace")):
                        violations.append(f"{p.relative_to(ROOT).as_posix()}: [retired-ops] reference to removed numkit/ops is forbidden")

    for mod_dir in sorted(MODULES.glob("*")):
        if not mod_dir.is_dir():
            continue
        for f in iter_source_files(mod_dir):
            rel = f.relative_to(ROOT).as_posix()
            if any(rel.endswith(suf) for suf in forbidden_header_suffixes):
                violations.append(f"{rel}: [anti-dedup] deleted duplicate header must not be reintroduced")
            if rel.startswith("modules/stats/src/distributions/") and rel.endswith("_detail.hpp"):
                if f.name not in allowed_stats_dist_details:
                    violations.append(f"{rel}: [anti-dedup] distribution math belongs in stem::stats + dist_helpers.hpp")

            txt = f.read_text(encoding="utf-8", errors="replace")
            if rx_retired_ops.search(txt):
                violations.append(f"{rel}: [retired-ops] reference to removed numkit/ops is forbidden")
            elem_as_double_total += txt.count(".elemAsDouble(")
            code_only = strip_comments_and_strings(txt)

            if f.suffix in {".hpp", ".h"}:
                if re.search(r"\bnamespace\s*\{", code_only):
                    violations.append(f"{rel}: [header-hygiene] anonymous namespace {{ forbidden inside header file")
                if re.search(r"-Wunused-(?:function|const-variable)", txt):
                    violations.append(f"{rel}: [header-hygiene] -Wunused suppression pragma forbidden inside header file")
                if re.search(r"\[\[maybe_unused\]\]\s*(?:(?:inline|static|constexpr)\s+)*(?:Value|void|bool|char|keel::|int|double|float)", code_only):
                    violations.append(f"{rel}: [header-hygiene] [[maybe_unused]] free function forbidden inside header file")

            if re.search(r"\b(?:qnan|pinf)\s*\(\s*\)\s*(?:noexcept\b)?", code_only):
                violations.append(f"{rel}: [anti-wheel] local qnan()/pinf() helper forbidden — use keel::kNaN / keel::kInf")
            if re.search(r"\bconstexpr\s+(?:keel::)?f(?:32|64)\s+k(?:Pi|Sqrt2|Sqrt2Pi|EulerGamma)\s*=\s*-?[0-9]", code_only):
                violations.append(f"{rel}: [anti-wheel] hardcoded math constant forbidden — use <keel/math.h> (keel::kPi / kSqrt2 / kSqrt2Pi / kEulerGamma)")
            if re.search(r"(?i)\b0x(?:ff51afd7ed558ccd|c4ceb9fe1a85ec53|cbf29ce484222325|bf58476d1ce4e5b9|94d049bb133111eb)(?:u|ul|ull)?\b|\b(?:14695981039346656037|1099511628211)(?:u|ul|ull)?\b", code_only):
                violations.append(f"{rel}: [anti-wheel] hardcoded hash/mixer magic constant forbidden — use <keel/hash.h>")
            if re.search(r"\bstruct\s+\w*Hash\w*\b", code_only):
                violations.append(f"{rel}: [anti-wheel] custom Hash functor struct forbidden — implement friend keel_hash(H&, const T&) and use default keel::Hash<T>")
            if (not rel.endswith("include/numkit/value/coercions.hpp")
                    and re.search(r"\b(?:orientUniqueVec|narrowUniqueClass|logicalizeCumResult|charizeSortResult|doubleToIntegerExact|(?<!coerce::)toDoubleValue|setopPromote|setopNarrowable|setopNarrowClass)\b", code_only)):
                violations.append(f"{rel}: [anti-wheel] legacy orient/coerce/narrow helper forbidden — use Value::orientVector / coerce::narrowDoubleToType / coerce::toDoubleValue / coerce::widenToFloat64")
            if re.search(r"\b(?:saturateAdd|saturateSub|saturateMul|saturateDiv|saturateNeg|absSignedIntSaturate|broadcastDims3D|broadcastOffset3D|rowLexCmp|rowLexCmpByCols|collectRowsByIndex|matmulDoubleLoop|matmulDoubleLoopSerial)\b", code_only):
                violations.append(f"{rel}: [anti-wheel] extracted saturating/row/broadcast/matmul helper forbidden — use keel::sat_* / keel::vmath::* / keel::linalg::blas::* directly")

            if "element_to_unit(" in txt and rel != "modules/image/src/type_convert/type_convert.cpp":
                violations.append(f"{rel}: [anti-dedup] duplicate element_to_unit() — use im2double() / keel::vmath::*_to_unit_f64")
            if re.search(r"\bbool\s+extractSceneHandle\s*\(", txt) and not rel.endswith("scene_helpers.hpp"):
                violations.append(f"{rel}: [anti-dedup] duplicate extractSceneHandle() — include scene_helpers.hpp")
            if "normInvApprox(" in txt:
                violations.append(f"{rel}: [anti-dedup] duplicate rational normal inverse — use builtin::erfcinv / stem::stats")
            if rel.endswith("type_gates.hpp") and 'format_into(s, "x{}"' in txt:
                violations.append(f"{rel}: [anti-dedup] manual shape formatting loop — use Value::shapeString()")
            if rel != "modules/value/src/value_access.cpp" and re.search(r"c64\s*[({][^;]*elemAsDouble", txt):
                violations.append(f"{rel}: [loop-hygiene] manual c64(elemAsDouble) — use Value::elemAsComplex / viewComplex / copyAsComplex")
            if re.search(r"#\s*include\s*<hwy/", code_only):
                violations.append(f"{rel}: [layering] Highway SIMD belongs in keelcpp/stemcpp, never in numkit modules")
            if re.search(r"\b(?:isSingleComplex|setSingleComplex|real_to_f32|next_pow2_exp_c64_to_f32)\b", code_only):
                violations.append(
                    f"{rel}: [clean-c32] legacy single-complex sidecar / bridge helper forbidden — "
                    f"use ValueType::COMPLEX_SINGLE and keel::c32 natively"
                )
            if re.search(r"\b(?:forEachIndex|forEachRange|whileLoop|loopUntilBreak)\b", code_only):
                violations.append(
                    f"{rel}: [anti-crutch] fake loop wrapper (forEachIndex/forEachRange/whileLoop/loopUntilBreak) forbidden — "
                    f"use keel::for_each/transform/enumerate or a direct loop"
                )
            if (rel.startswith(("modules/m_lang/src/vm/",
                                "modules/m_lang/src/lang/"))
                    and rel != "modules/m_lang/src/vm/tiled_loop.cpp"):
                if re.search(r"(?:\bparallel_for\b|<\s*numkit/sys/parallel_for\.hpp\s*>)", code_only):
                    violations.append(
                        f"{rel}: [numkit-no-raw-pfor] raw parallel_for forbidden in numkit VM/lang ops — "
                        f"delegate to keel/linalg/vmath kernels"
                    )

    if elem_as_double_total > elem_as_double_budget:
        violations.append(
            f"modules/*: [loop-hygiene] total .elemAsDouble( count {elem_as_double_total} exceeds ceiling "
            f"{elem_as_double_budget} — use Value::viewDouble(scratch) / copyAsDouble()"
        )

    # 9. Clean-architecture flat-module gates (Stage 1+)
    audit_summary: dict[str, dict[str, int]] = {}
    targets = AUDIT_TARGET_MODULES if args.audit_all else (CLEAN_FLAT_MODULES + CLEAN_DATA_MODULES)
    for mod_name in targets:
        enforced = mod_name in CLEAN_FLAT_MODULES or mod_name in CLEAN_DATA_MODULES
        sink = violations if enforced else []
        hits = _check_flat_module(mod_name, sink, check_loops=(mod_name in CLEAN_FLAT_MODULES))
        cats: dict[str, int] = defaultdict(int)
        for cat, _msg in hits:
            cats[cat] += 1
        audit_summary[mod_name] = cats

    # 10. Declarative builtin registration gate (Wave 2)
    reg_dir = MODULES / "engine" / "src" / "builtin" / "register"
    if reg_dir.is_dir():
        pure_entry_tables = {
            "ops_builtins.cpp", "elfun_builtins.cpp", "matfun_builtins.cpp",
            "datafun_builtins.cpp", "datatypes_builtins.cpp", "strfun_builtins.cpp",
        }
        rx_callctx_fn = re.compile(r'\bvoid\s+[A-Za-z0-9_]+\s*\([^)]*\bCallContext\s*&')
        for p in sorted(reg_dir.iterdir()):
            if not p.is_file():
                continue
            rel = p.relative_to(ROOT).as_posix()
            name = p.name
            if ((name.startswith("lang_") and name != "lang_builtins.cpp")
                    or name.startswith("math_")):
                violations.append(
                    f"{rel}: [wave2-register] legacy split-brain register file forbidden — flatten onto numkit::builtin + sys::bind"
                )
            if p.suffix != ".cpp":
                continue
            code_only = strip_comments_and_strings(p.read_text(encoding="utf-8", errors="replace"))
            hits_ctx = rx_callctx_fn.findall(code_only)
            if name in pure_entry_tables and hits_ctx:
                violations.append(
                    f"{rel}: [wave2-register] pure BuiltinEntry table must have 0 CallContext adapters (found {len(hits_ctx)})"
                )
            elif name == "elmat_builtins.cpp" and len(hits_ctx) > 4:
                violations.append(
                    f"{rel}: [wave2-register] elmat_builtins.cpp may only keep <= 4 classdef operator dispatchers (found {len(hits_ctx)})"
                )

    for v in violations:
        print(f"  VIOLATION: {v}")

    if args.audit_all:
        cols = ("flat-layout", "cpp-api-test", "subdir/reg", "loops", "elemAs", "raw-parse", "argcheck-dup", "raw-buf/switch", "embedded-m")
        print("\n=== check_layering --audit-all summary ===")
        hdr = f"{'module':10s} {'total':6s} " + " ".join(f"{c:>14s}" for c in cols)
        print(hdr)
        print("-" * len(hdr))
        for m in AUDIT_TARGET_MODULES:
            cats = audit_summary[m]
            tot = sum(cats.values())
            print(f"{m:10s} {tot:6d} " + " ".join(f"{cats[c]:14d}" for c in cols))

    status = "FAIL" if violations else "OK"
    mod_count = sum(1 for d in MODULES.iterdir() if d.is_dir())
    print(f"check_layering: {status} — {scanned} source/header files scanned across {mod_count} modules + size & dedup gates "
          f"(elemAsDouble={elem_as_double_total}/{elem_as_double_budget}), {len(violations)} violation(s).")
    return 1 if violations else 0


if __name__ == "__main__":
    sys.exit(main())
