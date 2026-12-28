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
  3. Anti-STL purity across all 27 modules/*/{include,src,bridge,apps}/**/*.{h,hpp,cpp}:
     - Zero forbidden STL headers (<vector>, <string>, <string_view>, <map>,
       <unordered_map>, <set>, <unordered_set>, <memory>, <functional>,
       <optional>, <filesystem>, <sstream>, <iostream>, <fstream>)
     - Zero forbidden owning STL container/string/stream/smart-pointer/fs tokens
     - Zero non-C-ABI `const char *` / `char const *` (use `keel::StringRef`, or `keel::ByteRef` / `keel::ArrayRef<char>` for bounded buffers)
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
PLUGIN_TOOLBOXES = ("signal", "control", "stats", "wavelet", "audio", "comm", "image", "cas")
PUBLIC_API_MODULES = PLUGIN_TOOLBOXES + ("dsp", "ode", "optim", "linalg", "math", "io", "hdf5", "str", "time", "table", "crypto")
CLEAN_FLAT_MODULES = ("audio", "cas", "comm", "control", "crypto", "dsp", "hdf5", "image", "io", "linalg", "math", "ode", "optim", "signal", "stats", "str", "table", "time", "wavelet")

ENGINE_IO_MARKER = "lint: engine-io"
RX_ENGINE = re.compile(r"\b(?:Engine|CallContext)\s*[&*]")
RX_MR_REF = re.compile(r"\bAllocator\s*&")
RX_VALUE_PTR = re.compile(r"const\s+Value\s*\*")
RX_MUT_VALUE_ARRAY = re.compile(r"\bMutArrayRef\s*<\s*(?:numkit::)?Value\s*>")
RX_VALUE_ARRAY_REF = re.compile(r"(?<!Mut)\bArrayRef\s*<\s*(?:const\s+)?(?:numkit::)?Value\s*>")
RX_CTX_PTR = re.compile(
    r"\b(?:(?:const\s+)?(?:numkit::)?(?:sys::)?FsContext|"
    r"(?:numkit::)?(?:sys::)?RngContext|"
    r"(?:numkit::)?PluginContext)\s*\*"
)
RX_ALLOC_PTR = re.compile(r"\bAllocator\s*\*")
RX_NARGOUT_PARAM = re.compile(r"\bnargout\b")
RX_NODISCARD = re.compile(r"\[\[\s*nodiscard\b")
RX_REF_ENGINE_NAME = re.compile(r"\bmatlab\b(?!\.lang\b)", re.IGNORECASE)
RX_REG_CALL = re.compile(r'registerFunction\s*\(\s*"([^"]*)"\s*,\s*"([^"]+)"')
RX_TABLE_ENTRY = re.compile(r'\{\s*"([^"]+)"\s*,\s*&[A-Za-z0-9_:]+(?:\s*<[^;{}]+>)?\s*\}')
RX_ENTRY_HELPER = re.compile(r'\bentry(?:Hint|(?:N|Multi(?:Opts)?|Opts)?(?:Fs|Rng|Ctx)?)\s*<\s*"([^"]+)"')
RX_REG_CAPTURE_LAMBDA = re.compile(r'registerFunction(?:IfAbsent)?\s*\([^;]*\[[^\]]+\]\s*\(')
RX_COMMENTS_ONLY = re.compile(r"//[^\n]*|/\*[\s\S]*?\*/")

FORBIDDEN_STL_HEADERS = frozenset({
    "array", "vector", "string", "string_view", "map", "unordered_map",
    "set", "unordered_set", "memory", "functional", "optional",
    "filesystem", "sstream", "iostream", "fstream",
    "chrono", "ctime", "cctype", "random", "regex",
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
    r"regex|wregex|cregex_iterator|wcregex_iterator|sregex_iterator|wsregex_iterator|"
    r"cmatch|wcmatch|smatch|wsmatch|csub_match|regex_match|regex_search|regex_replace|"
    r"regex_error|regex_constants|"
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
RX_FORBIDDEN_CONST_CHAR_PTR = re.compile(r"\b(?:const\s+char|char\s+const)\s*\*")
RX_WHAT_OVERRIDE = re.compile(r"\bconst\s+char\s*\*\s*what\s*\(\s*\)\s*const\s+noexcept\s+override\b")
RX_BOUNDED_BYTE_STRREF = re.compile(r"\bStringRef\s*\(\s*reinterpret_cast<\s*const\s+char\s*\*\s*>")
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


def _extract_param_names(params: list[str]) -> list[str]:
    names: list[str] = []
    for p in params:
        p_no_def = p.split("=")[0].strip()
        m = re.search(r"([A-Za-z_]\w*)\s*$", p_no_def)
        names.append(m.group(1) if m else "")
    return names


def _collect_doxy_block(raw_lines: list[str], decl_lineno: int) -> list[str]:
    idx = decl_lineno - 2
    lines_rev: list[str] = []
    while idx >= 0:
        s = raw_lines[idx].strip()
        if not s.startswith("///"):
            break
        if s not in ("/// @{", "/// @}"):
            lines_rev.append(s)
        idx -= 1
    lines_rev.reverse()
    return lines_rev


def _has_top_level_assign(text: str) -> bool:
    dp, da, db = 0, 0, 0
    for i, ch in enumerate(text):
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
        elif ch == "=" and dp == 0 and da == 0 and db == 0:
            nxt = text[i + 1] if i + 1 < len(text) else ""
            if nxt != "=":
                return True
    return False


def _check_decl_signature(
    rel: str,
    raw_lines: list[str],
    clean_code: str,
    stmt_start: int,
    stmt: str,
    violations: list,
    *,
    strict_flat: bool,
    multi_fns: set[str],
    value_fns: set[str],
    value_out_fns: set[str],
    value_out_default_fns: set[str],
) -> tuple[int, int]:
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
    if start_p <= 0 or _has_top_level_assign(stmt[:start_p]):
        return 0, 0
    head = " ".join(stmt[:start_p].split())
    fn_m = re.search(r"([A-Za-z_]\w*)\s*$", head)
    if not fn_m:
        return 0, 0
    fn_name = fn_m.group(1)
    params = split_top_commas(stmt[start_p + 1:end_p])
    if not params:
        return 1, 0
    lineno = clean_code.count("\n", 0, stmt_start + (len(stmt) - len(stmt.lstrip()))) + 1

    if any(RX_NARGOUT_PARAM.search(p) for p in params):
        violations.append((rel, lineno, "param-order",
                           "nargout parameter forbidden in public C++ signature — use MutArrayRef<Value> outs.size()"))

    has_multi_out = any(RX_MUT_VALUE_ARRAY.search(p) for p in params)
    multi_cnt = 1 if has_multi_out else 0
    if has_multi_out:
        multi_fns.add(fn_name)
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

    if not strict_flat:
        return 1, multi_cnt

    if fn_name == "install":
        doxy = _collect_doxy_block(raw_lines, lineno)
        if not doxy or not any("@brief" in line or "@overload" in line for line in doxy):
            violations.append((rel, lineno, "doxygen",
                               f"{fn_name}: missing Doxygen /// block with @brief"))
        return 1, multi_cnt

    # 1. Strict canonical parameter-slot grammar:
    #    (positional..., [ArrayRef<Value> opts], [Ctx *ctx], [MutArrayRef<Value> outs], Allocator *mr)
    if not RX_ALLOC_PTR.search(params[-1]):
        violations.append((rel, lineno, "param-order",
                           f"{fn_name}: public API function must end with trailing keel::Allocator *"))

    prefix = params[:-2] if has_multi_out else params[:-1]
    ctx_count = sum(1 for p in params if RX_CTX_PTR.search(p))
    if ctx_count > 1:
        violations.append((rel, lineno, "param-order",
                           f"{fn_name}: at most one context pointer parameter allowed"))
    has_ctx = bool(prefix and RX_CTX_PTR.search(prefix[-1]))
    if ctx_count == 1 and not has_ctx:
        violations.append((rel, lineno, "param-order",
                           f"{fn_name}: context pointer must immediately precede [outs,] keel::Allocator *"))
    prefix2 = prefix[:-1] if has_ctx else prefix

    opts_count = sum(1 for p in params if RX_VALUE_ARRAY_REF.search(p))
    if opts_count > 1:
        violations.append((rel, lineno, "param-order",
                           f"{fn_name}: at most one ArrayRef<Value> opts parameter allowed"))
    has_opts = bool(prefix2 and RX_VALUE_ARRAY_REF.search(prefix2[-1]))
    if opts_count == 1 and not has_opts:
        violations.append((rel, lineno, "param-order",
                           f"{fn_name}: ArrayRef<Value> opts must immediately precede [Ctx*,] [outs,] keel::Allocator *"))
    positional = prefix2[:-1] if has_opts else prefix2
    if has_multi_out and len(positional) < 1:
        violations.append((rel, lineno, "param-order",
                           f"{fn_name}: multi-output MutArrayRef<Value> function requires explicit positional parameters before opts/ctx/outs/mr"))

    # 2. [[nodiscard]] on every Value / ValueOut<...> return + companion overload tracking
    is_value_ret = bool(re.search(r"(?:^|\s)(?:numkit::)?Value\s+[A-Za-z_]\w*$", head))
    is_vout_ret = bool(re.search(r"(?:^|\s)(?:numkit::)?ValueOut\s*<[^>]+>\s+[A-Za-z_]\w*$", head))
    if is_value_ret:
        value_fns.add(fn_name)
    if is_vout_ret:
        value_out_fns.add(fn_name)
        if re.search(r"\btemplate\s*<[^>]*(?:=|typename\s+[^,>]*=)[^>]*>", head) or (
            "<" in head and "=" in head.split("requires", 1)[0].split("ValueOut", 1)[0]
        ):
            value_out_default_fns.add(fn_name)
    if (is_value_ret or is_vout_ret) and not RX_NODISCARD.search(head):
        violations.append((rel, lineno, "nodiscard",
                           f"{fn_name}: Value/ValueOut return must carry [[nodiscard]]"))

    # 3. Doxygen block & @param order parity
    doxy = _collect_doxy_block(raw_lines, lineno)
    if not doxy or not any("@brief" in line or "@overload" in line for line in doxy):
        violations.append((rel, lineno, "doxygen",
                           f"{fn_name}: missing Doxygen /// block with @brief or @overload"))
    else:
        doxy_params: list[str] = []
        for line in doxy:
            pm = re.match(r"///\s*@param(?:\s*\[\s*[A-Za-z,]+\s*\])?\s+([A-Za-z_]\w*)", line)
            if pm:
                doxy_params.append(pm.group(1))
        act_params = _extract_param_names(params)
        if not doxy_params:
            violations.append((rel, lineno, "doxygen",
                               f"{fn_name}: missing @param tags in Doxygen block"))
        elif doxy_params != act_params:
            violations.append((rel, lineno, "doxygen",
                               f"{fn_name}: Doxygen @param list {doxy_params} does not match C++ signature {act_params}"))

    return 1, multi_cnt


def audit_header_signatures(
    rel: str,
    raw_src: str,
    violations: list,
    *,
    strict_flat: bool = False,
    check_file_tags: bool | None = None,
) -> tuple[int, int]:
    clean_code = strip_comments_and_strings(raw_src)
    raw_lines = raw_src.splitlines()
    if check_file_tags is None:
        check_file_tags = strict_flat
    if check_file_tags:
        has_file = "@file" in raw_src
        has_group = "@defgroup" in raw_src or "@addtogroup" in raw_src
        if not has_file or not has_group:
            violations.append((rel, 1, "doxygen",
                               "flat public header must contain @file and @defgroup/@addtogroup Doxygen tags"))

    total_decls, total_multi = 0, 0
    multi_fns: set[str] = set()
    value_fns: set[str] = set()
    value_out_fns: set[str] = set()
    value_out_default_fns: set[str] = set()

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
                d, mc = _check_decl_signature(
                    rel, raw_lines, clean_code, last_stmt_start, stmt, violations,
                    strict_flat=strict_flat,
                    multi_fns=multi_fns,
                    value_fns=value_fns,
                    value_out_fns=value_out_fns,
                    value_out_default_fns=value_out_default_fns,
                )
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
                d, mc = _check_decl_signature(
                    rel, raw_lines, clean_code, last_stmt_start, clean_code[last_stmt_start:i], violations,
                    strict_flat=strict_flat,
                    multi_fns=multi_fns,
                    value_fns=value_fns,
                    value_out_fns=value_out_fns,
                    value_out_default_fns=value_out_default_fns,
                )
                total_decls += d
                total_multi += mc
            last_stmt_start = i + 1
        i += 1

    if strict_flat:
        for fn in sorted(multi_fns - value_out_fns):
            violations.append((rel, 1, "multi-companion",
                               f"{fn}: MutArrayRef<Value> overload is missing typed ValueOut<N> structured-binding companion"))
        for fn in sorted(multi_fns - value_fns - value_out_default_fns):
            violations.append((rel, 1, "multi-companion",
                               f"{fn}: MutArrayRef<Value> overload is missing 1-output [[nodiscard]] Value companion"))

    return total_decls, total_multi


def check_clean_module_extra(
    tb: str,
    tb_dir: Path,
    violations: list,
) -> None:
    flat_rel = f"modules/{tb}/include/numkit/{tb}.hpp"
    flat_hpp = tb_dir / "include" / "numkit" / f"{tb}.hpp"
    if not flat_hpp.is_file():
        violations.append((flat_rel, 1, "flat-header",
                           f"missing flat public header include/numkit/{tb}.hpp"))

    for sub in ("include", "src"):
        sub_dir = tb_dir / sub
        if not sub_dir.is_dir():
            continue
        for p in sorted(sub_dir.rglob("*")):
            if not p.is_file() or p.suffix not in (".h", ".hpp", ".cpp"):
                continue
            src = p.read_text(encoding="utf-8", errors="replace")
            rel = p.relative_to(ROOT).as_posix()
            for lineno, line in enumerate(src.splitlines(), 1):
                if RX_REF_ENGINE_NAME.search(line):
                    violations.append((rel, lineno, "ref-name",
                                       "reference engine name forbidden in clean module include/src"))

    mod_cpp = tb_dir / "src" / "module.cpp"
    mod_rel = f"modules/{tb}/src/module.cpp"
    if not mod_cpp.is_file():
        violations.append((mod_rel, 1, "module-table",
                           "missing src/module.cpp registration table"))
    else:
        txt = RX_COMMENTS_ONLY.sub(" ", mod_cpp.read_text(encoding="utf-8", errors="replace"))
        if not (re.search(r"\bentry(?:Multi(?:Opts)?(?:Fs|Rng|Ctx)?)?\s*<", txt)
                and "registerFunctions" in txt):
            violations.append((mod_rel, 1, "module-table",
                               "src/module.cpp must register via sys::entry* table and ctx.registerFunctions"))
        if RX_TABLE_ENTRY.search(txt):
            violations.append((mod_rel, 1, "module-table",
                               'raw {"name", &fn} table entries forbidden — use sys::entry*<"name", &fn>()'))
        if re.search(r"\bregisterFunction\s*\(", txt):
            violations.append((mod_rel, 1, "module-table",
                               "direct ctx.registerFunction() calls forbidden in module.cpp — use ctx.registerFunctions(table)"))


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Validate numkit C++ public APIs and Anti-STL purity.")
    parser.add_argument("--audit-all", action="store_true",
                        help="Audit all PUBLIC_API_MODULES against strict clean-flat API rules without gating unmigrated modules.")
    args = parser.parse_args(argv)

    if hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(encoding="utf-8")

    violations = []
    audit_violations: list[tuple[str, int, str, str]] = []
    headers_scanned = 0
    decls_scanned = 0
    multi_decls_scanned = 0

    for tb in PUBLIC_API_MODULES:
        tb_dir = MODULES / tb
        is_clean = tb in CLEAN_FLAT_MODULES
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
                is_flat_header = (rel == f"modules/{tb}/include/numkit/{tb}.hpp")
                if is_clean:
                    d_cnt, m_cnt = audit_header_signatures(
                        rel, src, violations, strict_flat=True, check_file_tags=True
                    )
                elif args.audit_all:
                    d_cnt, m_cnt = audit_header_signatures(
                        rel, src, audit_violations, strict_flat=True, check_file_tags=is_flat_header
                    )
                else:
                    d_cnt, m_cnt = audit_header_signatures(rel, src, violations, strict_flat=False)
                decls_scanned += d_cnt
                multi_decls_scanned += m_cnt

        if is_clean:
            check_clean_module_extra(tb, tb_dir, violations)
        elif args.audit_all:
            mod_audit: list[tuple[str, int, str, str]] = []
            check_clean_module_extra(tb, tb_dir, mod_audit)
            audit_violations.extend(mod_audit)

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
                    def _add_flat_name(name: str) -> None:
                        if name in exports:
                            registered.add(name)
                            return
                        matches = [e for e in exports if e.endswith(f".{name}")]
                        registered.add(matches[0] if len(matches) == 1 else name)
                    for m in RX_TABLE_ENTRY.finditer(txt):
                        _add_flat_name(m.group(1))
                    for m in RX_ENTRY_HELPER.finditer(txt):
                        _add_flat_name(m.group(1))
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

    # Check 2c: L3 modules/graphics public headers & prose ref-name gate
    gfx_dir = MODULES / "graphics"
    gfx_umbrella = gfx_dir / "include" / "numkit" / "graphics.hpp"
    if not gfx_umbrella.is_file():
        violations.append(("modules/graphics/include/numkit/graphics.hpp", 1, "flat-header", "missing umbrella header"))
    else:
        headers_scanned += 1
        u_src = gfx_umbrella.read_text(encoding="utf-8", errors="replace")
        if "@file" not in u_src or "@defgroup group_graphics" not in u_src:
            violations.append(("modules/graphics/include/numkit/graphics.hpp", 1, "flat-header",
                               "graphics.hpp must contain @file and @defgroup group_graphics"))
    for path in sorted((gfx_dir / "include" / "numkit" / "graphics").glob("*.hpp")):
        headers_scanned += 1
        rel = path.relative_to(ROOT).as_posix()
        src = path.read_text(encoding="utf-8", errors="replace")
        if "@file" not in src or ("@ingroup group_graphics" not in src and "@addtogroup group_graphics" not in src):
            violations.append((rel, 1, "flat-header",
                               "graphics header must contain @file and @ingroup/@addtogroup group_graphics"))
        prev_nodiscard = False
        for lineno, line in enumerate(src.splitlines(), 1):
            st = line.strip()
            if st.startswith("//") or st.startswith("/*") or st.startswith("*"):
                continue
            if re.match(r"^(?:static\s+)?Value\s+[A-Za-z_]\w*\s*\(", st) and "[[nodiscard]]" not in st and not prev_nodiscard:
                violations.append((rel, lineno, "nodiscard", "Value-returning graphics API must carry [[nodiscard]]"))
            prev_nodiscard = ("[[nodiscard]]" in st and "(" not in st)
    rx_prose_ref = re.compile(r"\bmatlab\b(?!\.)", re.IGNORECASE)
    for sub in ("include", "src"):
        sub_dir = gfx_dir / sub
        if not sub_dir.is_dir():
            continue
        for path in sorted(sub_dir.rglob("*")):
            if not path.is_file() or path.suffix not in (".h", ".hpp", ".cpp"):
                continue
            rel = path.relative_to(ROOT).as_posix()
            txt = path.read_text(encoding="utf-8", errors="replace")
            for lineno, line in enumerate(txt.splitlines(), 1):
                if rx_prose_ref.search(line):
                    violations.append((rel, lineno, "ref-name",
                        "prose reference product name in graphics source/header — keep comments engine-neutral"))

    # Check 3: Workspace-wide Anti-STL purity across modules/* and bundle root/{include,src,apps}
    stl_files_scanned = 0
    stl_roots: list[tuple[Path, str]] = []
    for mod_dir in sorted(p for p in MODULES.iterdir() if p.is_dir()):
        for sub in ("include", "src", "aot", "bridge", "apps"):
            sub_dir = mod_dir / sub
            if sub_dir.is_dir():
                stl_roots.append((sub_dir, sub))
    for sub in ("include", "aot_include", "src", "apps"):
        sub_dir = ROOT / sub
        if sub_dir.is_dir():
            stl_roots.append((sub_dir, sub))

    for sub_dir, sub in stl_roots:
        for path in sorted(sub_dir.rglob("*")):
            if path.suffix not in (".h", ".hpp", ".cpp") or not path.is_file():
                continue
            stl_files_scanned += 1
            rel = path.relative_to(ROOT).as_posix()
            src = path.read_text(encoding="utf-8", errors="replace")
            clean = strip_non_code(src)
            is_numkit_engine = rel.startswith((
                "modules/engine/", "modules/m_lang/", "modules/m_codegen/",
                "modules/nk_lang/", "modules/nk_codegen/", "modules/nk_ui/",
            ))
            for m in RX_STL_INCLUDE.finditer(clean):
                hdr = m.group(1).strip()
                if hdr in FORBIDDEN_STL_HEADERS or (is_numkit_engine and hdr in {"exception", "initializer_list"}):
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
                if is_numkit_engine and re.search(r"\bstd::", line):
                    violations.append((rel, lineno, "engine-purity",
                        "std:: token forbidden in pure numkit_engine"))
                if not is_c_abi:
                    for m in RX_FORBIDDEN_C_TYPES.finditer(line):
                        violations.append((rel, lineno, "keel-types",
                            f"forbidden {m.group(0)} — use keel::usize/isize/i8..i64/u8..u64"))
                    str_check_line = RX_WHAT_OVERRIDE.sub(" ", RX_BOUNDED_BYTE_STRREF.sub(" ", line))
                    if RX_FORBIDDEN_CONST_CHAR_PTR.search(str_check_line):
                        violations.append((rel, lineno, "keel-strings",
                            "forbidden const char* — use keel::StringRef (or keel::ByteRef / keel::ArrayRef<char> for bounded buffers)"))
            if is_numkit_engine:
                for lineno, raw_line in enumerate(src.splitlines(), 1):
                    if re.search(r"\b(?:TreeWalker|TW)\b", raw_line):
                        violations.append((rel, lineno, "engine-purity",
                            "stale TreeWalker reference forbidden in modules/engine"))
                    if re.search(r"\bmatlab\b(?!\.graphics\.GraphicsPlaceholder|:(?:nargchk:(?:notEnoughInputs|tooManyInputs)|(?:addpath|rmpath|path):InvalidInput|mpath:nameNonexistentOrNotADirectory|rmpath:DirNotFound))", raw_line, re.IGNORECASE):
                        violations.append((rel, lineno, "ref-name",
                            "reference product name forbidden in modules/engine — use 'the reference engine' or neutral wording"))

    for rel, lineno, sec, msg in sorted(violations):
        print(f"{rel}:{lineno}: [{sec}] {msg}")

    if args.audit_all:
        by_mod: dict[str, dict[str, int]] = {m: defaultdict(int) for m in PUBLIC_API_MODULES}
        for rel, _lineno, sec, _msg in violations + audit_violations:
            parts = rel.split("/")
            if len(parts) >= 2 and parts[0] == "modules" and parts[1] in by_mod:
                by_mod[parts[1]][sec] += 1
        cats = ("param-order", "nodiscard", "multi-companion", "doxygen", "ref-name", "flat-header", "module-table")
        print("\n=== check_api --audit-all summary ===")
        hdr = f"{'module':10s} {'total':6s} " + " ".join(f"{c:>15s}" for c in cats)
        print(hdr)
        print("-" * len(hdr))
        for m in PUBLIC_API_MODULES:
            counts = by_mod[m]
            tot = sum(counts.values())
            row = f"{m:10s} {tot:6d} " + " ".join(f"{counts[c]:15d}" for c in cats)
            print(row)

    status = "FAIL" if violations else "OK"
    print(f"check_api: {status} — {headers_scanned} public headers ({decls_scanned} sigs, {multi_decls_scanned} multi-out) "
          f"+ {len(PLUGIN_TOOLBOXES)} manifests + {stl_files_scanned} files (Anti-STL purity) scanned, {len(violations)} violation(s).")
    return 1 if violations else 0


if __name__ == "__main__":
    sys.exit(main())
