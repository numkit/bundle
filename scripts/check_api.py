#!/usr/bin/env python3
"""check_api.py — lint public toolbox C++ headers, plugin manifest.json consistency,
and workspace-wide Anti-STL purity (Wave 2 full keelcpp integration).

Checks:
  1. Over every modules/<tb>/include/numkit/**/*.hpp header (plugin + domain modules):
     - No `Engine &` / `Engine *` / `CallContext &` in public compute signatures (except library.hpp)
     - `keel::Allocator` is passed by pointer, never by reference
     - No `const Value *` in public signatures (use `const Value &` or `keel::ArrayRef<Value>`)
     - Canonical parameter order on namespace-scope declarations (excluding detail/internal):
       * Multi-output `keel::MutArrayRef<Value> outs` must return `void`, place `outs` immediately before
         trailing `keel::Allocator *` (`params[-2]`), and have no `nargout` parameter
       * Any signature accepting `keel::Allocator *` must place it strictly LAST
       * No `nargout` parameter in public C++ signatures — use `MutArrayRef<Value> outs.size()`
  2. Over every modules/<tb>/manifest.json:
     - Every function listed in `exports` is actually registered in `modules/<tb>/src/register/**`
  3. Anti-STL purity across all 14 modules/*/{include,src,bridge,apps}/**/*.{h,hpp,cpp}:
     - Zero forbidden STL headers (<vector>, <string>, <string_view>, <map>,
       <unordered_map>, <set>, <unordered_set>, <memory>, <functional>,
       <optional>, <filesystem>, <sstream>, <iostream>, <fstream>)
     - Zero forbidden owning STL container/string/stream/smart-pointer/fs tokens
"""

from __future__ import annotations

import json
import os
import re
import sys
from pathlib import Path

ROOT = Path(os.environ.get("NUMKIT_BUNDLE_DIR", Path(__file__).resolve().parent.parent)).resolve()
MODULES = ROOT / "modules"
PLUGIN_TOOLBOXES = ("signal", "control", "stats", "wavelet", "audio", "comm", "image", "cas")
PUBLIC_API_MODULES = PLUGIN_TOOLBOXES + ("dsp", "ode", "optim", "linalg")

ENGINE_IO_MARKER = "lint: engine-io"
RX_ENGINE = re.compile(r"\b(?:Engine|CallContext)\s*[&*]")
RX_MR_REF = re.compile(r"\bAllocator\s*&")
RX_VALUE_PTR = re.compile(r"const\s+Value\s*\*")
RX_MUT_VALUE_ARRAY = re.compile(r"\bMutArrayRef\s*<\s*(?:numkit::)?Value\s*>")
RX_ALLOC_PTR = re.compile(r"\bAllocator\s*\*")
RX_NARGOUT_PARAM = re.compile(r"\bnargout\b")
RX_REG_CALL = re.compile(r'registerFunction\s*\(\s*"([^"]*)"\s*,\s*"([^"]+)"')
RX_TABLE_ENTRY = re.compile(r'\{\s*"([^"]+)"\s*,\s*&[A-Za-z0-9_:]+(?:\s*<[^;{}]+>)?\s*\}')
RX_ENTRY_HELPER = re.compile(r'\bentry(?:Multi(?:Opts)?(?:Fs|Rng|Ctx)?)?\s*<\s*"([^"]+)"')
RX_REG_CAPTURE_LAMBDA = re.compile(r'registerFunction(?:IfAbsent)?\s*\([^;]*\[[^\]]+\]\s*\(')
RX_COMMENTS_ONLY = re.compile(r"//[^\n]*|/\*[\s\S]*?\*/")

FORBIDDEN_STL_HEADERS = frozenset({
    "array", "vector", "string", "string_view", "map", "unordered_map",
    "set", "unordered_set", "memory", "functional", "optional",
    "filesystem", "sstream", "iostream", "fstream",
    "chrono", "ctime", "cctype", "random",
})
RX_STL_INCLUDE = re.compile(r"^\s*#\s*include\s*<([^>]+)>", re.M)
RX_FORBIDDEN_STD = re.compile(
    r"\bstd::(array|vector|string|string_view|map|unordered_map|multimap|unordered_multimap|"
    r"set|unordered_set|unique_ptr|shared_ptr|weak_ptr|make_unique|make_shared|"
    r"function|optional|nullopt|ostringstream|istringstream|stringstream|"
    r"cout|cerr|cin|endl|ofstream|ifstream|fstream|filesystem|to_string|"
    r"stoi|stol|stoll|stoul|stoull|stod|stof|getline|"
    r"chrono|tolower|toupper|isspace|isdigit|isalpha|isalnum|isxdigit|isupper|islower|"
    r"ispunct|isprint|isgraph|iscntrl|isblank|"
    r"mt19937|mt19937_64|minstd_rand|minstd_rand0|ranlux24|ranlux48|knuth_b|"
    r"default_random_engine|random_device|seed_seq|shuffle|"
    r"uniform_int_distribution|uniform_real_distribution|bernoulli_distribution|"
    r"binomial_distribution|geometric_distribution|negative_binomial_distribution|"
    r"poisson_distribution|exponential_distribution|gamma_distribution|"
    r"weibull_distribution|extreme_value_distribution|normal_distribution|"
    r"lognormal_distribution|chi_squared_distribution|cauchy_distribution|"
    r"fisher_f_distribution|student_t_distribution|discrete_distribution|"
    r"piecewise_constant_distribution|piecewise_linear_distribution)\b"
)
RX_FORBIDDEN_C_TYPES = re.compile(
    r"\b(?:std::)?(?:s?size_t|ptrdiff_t|u?int(?:8|16|32|64)_t)\b"
)
RX_NON_CODE = re.compile(
    r"//[^\n]*"
    r"|/\*[\s\S]*?\*/"
    r'|R"([^()\\\s]{0,16})\([\s\S]*?\)\1"'
    r'|"(?:\\.|[^"\\])*"'
    r"|'(?:\\.|[^'\\])*'"
)


def strip_non_code(text: str) -> str:
    return RX_NON_CODE.sub(lambda m: "\n" * m.group(0).count("\n") + " ", text)


def strip_comments_and_strings(text: str) -> str:
    out = []
    i, n = 0, len(text)
    state = "code"
    while i < n:
        c = text[i]
        nxt = text[i + 1] if i + 1 < n else ""
        if state == "code":
            if c == "/" and nxt == "/":
                state = "line"; out.append("  "); i += 2; continue
            if c == "/" and nxt == "*":
                state = "block"; out.append("  "); i += 2; continue
            if c == '"':
                state = "str"; out.append(" "); i += 1; continue
            if c == "'":
                state = "chr"; out.append(" "); i += 1; continue
            out.append(c); i += 1; continue
        if state == "line":
            if c == "\n":
                state = "code"; out.append("\n")
            else:
                out.append(" ")
            i += 1; continue
        if state == "block":
            if c == "*" and nxt == "/":
                state = "code"; out.append("  "); i += 2; continue
            out.append("\n" if c == "\n" else " "); i += 1; continue
        if c == "\\":
            out.append("  "); i += 2; continue
        if (state == "str" and c == '"') or (state == "chr" and c == "'"):
            state = "code"
        out.append("\n" if c == "\n" else " "); i += 1
    return "".join(out)


def split_top_commas(params_str: str) -> list[str]:
    out, cur, dp, da, db = [], [], 0, 0, 0
    for ch in params_str:
        if ch == "(":
            dp += 1
        elif ch == ")":
            dp = max(0, dp - 1)
        elif ch == "<":
            da += 1
        elif ch == ">":
            da = max(0, da - 1)
        elif ch == "{":
            db += 1
        elif ch == "}":
            db = max(0, db - 1)
        if ch == "," and dp == 0 and da == 0 and db == 0:
            item = "".join(cur).strip()
            if item:
                out.append(item)
            cur = []
        else:
            cur.append(ch)
    tail = "".join(cur).strip()
    if tail:
        out.append(tail)
    return out


def _check_decl_param_order(rel: str, clean_code: str, stmt_start: int, stmt: str,
                            violations: list) -> tuple[int, int]:
    if "(" not in stmt or ")" not in stmt:
        return 0, 0
    if re.match(r"^\s*(?:using|typedef|static_assert|namespace|struct|class|enum)\b", stmt):
        return 0, 0
    end_p = stmt.rfind(")")
    dp = 0
    start_p = -1
    for j in range(end_p, -1, -1):
        if stmt[j] == ")":
            dp += 1
        elif stmt[j] == "(":
            dp -= 1
            if dp == 0:
                start_p = j
                break
    if start_p <= 0:
        return 0, 0
    head = " ".join(stmt[:start_p].split())
    params = split_top_commas(stmt[start_p + 1:end_p])
    if not params:
        return 1, 0
    lineno = clean_code.count("\n", 0, stmt_start + (len(stmt) - len(stmt.lstrip()))) + 1
    if any(RX_NARGOUT_PARAM.search(p) for p in params):
        violations.append((rel, lineno, "param-order",
                           "nargout parameter forbidden in public C++ signature — use MutArrayRef<Value> outs.size()"))
    multi_cnt = 0
    if any(RX_MUT_VALUE_ARRAY.search(p) for p in params):
        multi_cnt = 1
        if not re.search(r"\bvoid\s+[A-Za-z_]\w*$", head):
            violations.append((rel, lineno, "param-order",
                               "multi-output MutArrayRef<Value> function must return void"))
        if len(params) < 2:
            violations.append((rel, lineno, "param-order",
                               "multi-output MutArrayRef<Value> function must place outs before trailing keel::Allocator *"))
        else:
            if not RX_ALLOC_PTR.search(params[-1]):
                violations.append((rel, lineno, "param-order",
                                   "multi-output MutArrayRef<Value> function must end with trailing keel::Allocator *"))
            if not (RX_MUT_VALUE_ARRAY.search(params[-2])
                    and not any(RX_MUT_VALUE_ARRAY.search(p) for p in params[:-2])
                    and not RX_MUT_VALUE_ARRAY.search(params[-1])):
                violations.append((rel, lineno, "param-order",
                                   "MutArrayRef<Value> outs must immediately precede trailing keel::Allocator *"))
    elif any(RX_ALLOC_PTR.search(p) for p in params):
        if not (RX_ALLOC_PTR.search(params[-1])
                and not any(RX_ALLOC_PTR.search(p) for p in params[:-1])):
            violations.append((rel, lineno, "param-order",
                               "keel::Allocator * must be the LAST parameter"))
    return 1, multi_cnt


def check_public_signatures(rel: str, clean_code: str, violations: list) -> tuple[int, int]:
    total_decls, total_multi = 0, 0
    n = len(clean_code)
    i, dp = 0, 0
    brace_stack: list[str] = []
    last_stmt_start = 0
    while i < n:
        ch = clean_code[i]
        if ch == "(":
            dp += 1
        elif ch == ")":
            dp = max(0, dp - 1)
        elif ch == "{" and dp == 0:
            stmt = clean_code[last_stmt_start:i]
            is_ns = bool(re.search(r"\bnamespace(?:\s+[A-Za-z0-9_:]+)?\s*$", stmt.strip()))
            if not is_ns and all(k == "ns" for k in brace_stack):
                d, mc = _check_decl_param_order(rel, clean_code, last_stmt_start, stmt, violations)
                total_decls += d
                total_multi += mc
            brace_stack.append("ns" if is_ns else "other")
            last_stmt_start = i + 1
        elif ch == "}" and dp == 0:
            if brace_stack:
                brace_stack.pop()
            last_stmt_start = i + 1
        elif ch == ";" and dp == 0:
            if all(k == "ns" for k in brace_stack):
                d, mc = _check_decl_param_order(
                    rel, clean_code, last_stmt_start, clean_code[last_stmt_start:i], violations
                )
                total_decls += d
                total_multi += mc
            last_stmt_start = i + 1
        i += 1
    return total_decls, total_multi


def main() -> int:
    if hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(encoding="utf-8")

    violations = []
    headers_scanned = 0
    decls_scanned = 0
    multi_decls_scanned = 0

    for tb in PUBLIC_API_MODULES:
        tb_dir = MODULES / tb
        for path in sorted((tb_dir / "include").rglob("*.hpp")):
            headers_scanned += 1
            rel = path.relative_to(ROOT).as_posix()
            src = path.read_text(encoding="utf-8", errors="replace")
            raw = src.splitlines()
            clean_str = strip_comments_and_strings(src)
            clean = clean_str.splitlines()
            bulk = rel.endswith("library.hpp")
            for lineno, (raw_line, code) in enumerate(zip(raw, clean), 1):
                if RX_ENGINE.search(code):
                    if not bulk and ENGINE_IO_MARKER not in raw_line:
                        violations.append((rel, lineno, "§13",
                            "Engine/CallContext in a public toolbox signature"))
                if RX_MR_REF.search(code):
                    violations.append((rel, lineno, "§7",
                        "keel::Allocator must be a pointer, not a reference"))
                if RX_VALUE_PTR.search(code) and "initialCondition" not in code and "finalCondition" not in code:
                    violations.append((rel, lineno, "§10",
                        "const Value* in a public signature — use const Value&"))
            if "detail" not in path.parts and "internal" not in path.parts and not bulk:
                d_cnt, m_cnt = check_public_signatures(rel, clean_str, violations)
                decls_scanned += d_cnt
                multi_decls_scanned += m_cnt

    for tb in PLUGIN_TOOLBOXES:
        tb_dir = MODULES / tb
        # Check manifest.json vs registered functions
        manifest_path = tb_dir / "manifest.json"
        if manifest_path.exists():
            data = json.loads(manifest_path.read_text(encoding="utf-8"))
            exports = set(data.get("exports") or data.get("functions") or [])
            registered = set()
            reg_dir = tb_dir / "src" / "register"
            is_flat_module = not reg_dir.is_dir() and (tb_dir / "src" / "module.cpp").is_file()
            reg_files = list(reg_dir.rglob("*.cpp")) if reg_dir.is_dir() else [tb_dir / "src" / "module.cpp"]
            for reg_cpp in reg_files:
                if not reg_cpp.is_file():
                    continue
                txt = RX_COMMENTS_ONLY.sub(" ", reg_cpp.read_text(encoding="utf-8", errors="replace"))
                for m in RX_REG_CALL.finditer(txt):
                    ns, fn = m.group(1), m.group(2)
                    if fn in exports or (ns and f"{ns}.{fn}" in exports):
                        registered.add(f"{ns}.{fn}" if (ns and f"{ns}.{fn}" in exports) else fn)
                        continue
                    registered.add(f"{ns}.{fn}" if (ns and ns != tb) else fn)
                if is_flat_module:
                    for m in RX_TABLE_ENTRY.finditer(txt):
                        registered.add(m.group(1))
                    for m in RX_ENTRY_HELPER.finditer(txt):
                        registered.add(m.group(1))
            missing_in_manifest = sorted(registered - exports)
            if missing_in_manifest:
                violations.append((
                    manifest_path.relative_to(ROOT).as_posix(), 1, "manifest",
                    f"registered functions missing from manifest.json exports: {', '.join(missing_in_manifest[:10])}"
                ))
            if is_flat_module:
                extra_in_manifest = sorted(exports - registered)
                if extra_in_manifest:
                    violations.append((
                        manifest_path.relative_to(ROOT).as_posix(), 1, "manifest",
                        f"manifest.json exports missing from module.cpp table: {', '.join(extra_in_manifest[:10])}"
                    ))

    # Check 3: Workspace-wide Anti-STL purity across all modules/*/{include,src,bridge,apps}
    stl_files_scanned = 0
    for mod_dir in sorted(p for p in MODULES.iterdir() if p.is_dir()):
        for sub in ("include", "src", "bridge", "apps"):
            sub_dir = mod_dir / sub
            if not sub_dir.is_dir():
                continue
            for path in sorted(sub_dir.rglob("*")):
                if path.suffix not in (".h", ".hpp", ".cpp") or not path.is_file():
                    continue
                stl_files_scanned += 1
                rel = path.relative_to(ROOT).as_posix()
                src = path.read_text(encoding="utf-8", errors="replace")
                clean = strip_non_code(src)
                for m in RX_STL_INCLUDE.finditer(clean):
                    hdr = m.group(1).strip()
                    if hdr in FORBIDDEN_STL_HEADERS:
                        lineno = clean[: m.start()].count("\n") + 1
                        violations.append((rel, lineno, "keel-purity",
                            f"forbidden STL header <{hdr}> — use keel equivalents"))
                is_c_abi = (path.suffix == ".h" or sub == "bridge" or "c_api" in path.name)
                if path.suffix in (".hpp", ".cpp") and sub in ("include", "src") and not is_c_abi:
                    if RX_REG_CAPTURE_LAMBDA.search(clean):
                        violations.append((rel, 1, "clean-arch",
                            "capturing lambda passed to registerFunction — use BuiltinFn pointer or registerDynamicFunction"))
                for lineno, line in enumerate(clean.splitlines(), 1):
                    for m in RX_FORBIDDEN_STD.finditer(line):
                        violations.append((rel, lineno, "keel-purity",
                            f"forbidden {m.group(0)} — use keel equivalents"))
                    if not is_c_abi:
                        for m in RX_FORBIDDEN_C_TYPES.finditer(line):
                            violations.append((rel, lineno, "keel-types",
                                f"forbidden {m.group(0)} — use keel::usize/isize/i8..i64/u8..u64"))

    for rel, lineno, sec, msg in sorted(violations):
        print(f"{rel}:{lineno}: [{sec}] {msg}")

    status = "FAIL" if violations else "OK"
    print(f"check_api: {status} — {headers_scanned} public headers ({decls_scanned} sigs, {multi_decls_scanned} multi-out) "
          f"+ {len(PLUGIN_TOOLBOXES)} manifests + {stl_files_scanned} files (Anti-STL purity) scanned, {len(violations)} violation(s).")
    return 1 if violations else 0


if __name__ == "__main__":
    sys.exit(main())
