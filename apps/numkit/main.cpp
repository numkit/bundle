// apps/numkit/main.cpp — NumKit CLI runner (interactive REPL and script interpreter).
//
// Usage:
//   numkit                  interactive REPL with multi-line input support
//   numkit script.m         evaluate file and exit
//   numkit -e "code"        evaluate string and exit
//   numkit -h | --help      display usage help
//   numkit -v | --version   display version info

#include <keel/array.h>
#include <keel/atomic.h>
#include <keel/core.h>
#include <keel/format.h>
#include <keel/fs.h>
#include <keel/io.h>
#include <keel/os_signal.h>
#include <keel/process.h>
#include <keel/ref.h>
#include <keel/string.h>
#include <numkit/bundle/standard_engine.hpp>
#include <numkit/core/engine.hpp>
#include <numkit/core/lexer.hpp>
#include <numkit/core/parser.hpp>
#ifdef NUMKIT_CLI_WITH_GRAPHICS
#include <numkit/graphics/library.hpp>
#endif
#ifdef NUMKIT_CLI_WITH_IDE_WORKER
#include <numkit/ide/ide_session.hpp>
#endif
#include <numkit/sys/env.hpp>
#ifdef NUMKIT_CLI_WITH_PKG
#include <numkit/pkg.hpp>
#endif
#ifdef NUMKIT_CLI_WITH_JIT
#include <numkit/codegen/jit.hpp>
#endif

namespace {

using numkit::Engine;
using numkit::Lexer;
using numkit::StandardEngine;
using numkit::TokenType;

keel::Atomic<bool> gSigIntSeen{false};

void onOsInterrupt(keel::OsSignal, void *userData) noexcept
{
    gSigIntSeen.store(true, keel::MemoryOrder::Release);
    if (auto *eng = static_cast<Engine *>(userData))
        eng->requestCancel();
}

class SignalInterruptGuard
{
public:
    explicit SignalInterruptGuard(Engine &engine)
        : guard_(keel::OsSignalGuard::subscribe(keel::OsSignal::Interrupt, &onOsInterrupt, &engine))
    {
        gSigIntSeen.store(false, keel::MemoryOrder::Release);
    }

private:
    keel::OsSignalGuard guard_;
};

bool lineHasMatlabContinuation(keel::StringRef line) noexcept
{
    bool inDQuote = false;
    bool inSQuote = false;
    for (keel::usize i = 0; i < line.size(); ++i) {
        const char c = line[i];
        if (inDQuote) {
            if (c == '"') {
                if (i + 1 < line.size() && line[i + 1] == '"')
                    ++i;
                else
                    inDQuote = false;
            }
            continue;
        }
        if (inSQuote) {
            if (c == '\'') {
                if (i + 1 < line.size() && line[i + 1] == '\'')
                    ++i;
                else
                    inSQuote = false;
            }
            continue;
        }
        if (c == '%')
            return false;
        if (c == '"') {
            inDQuote = true;
            continue;
        }
        if (c == '\'') {
            const bool isTranspose = (i > 0) &&
                (keel::is_ascii_alnum(line[i - 1]) || line[i - 1] == '_' ||
                 line[i - 1] == ')' || line[i - 1] == ']' || line[i - 1] == '}' || line[i - 1] == '.');
            if (!isTranspose)
                inSQuote = true;
            continue;
        }
        if (c == '.' && i + 2 < line.size() && line[i + 1] == '.' && line[i + 2] == '.')
            return true;
    }
    return false;
}

bool hasUnclosedMatlabBlockComment(keel::StringRef src) noexcept
{
    keel::i32 depth = 0;
    keel::usize start = 0;
    auto checkLine = [&](keel::StringRef line) noexcept {
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ' || line.back() == '\t'))
            line.remove_suffix(1);
        while (!line.empty() && (line.front() == ' ' || line.front() == '\t'))
            line.remove_prefix(1);
        if (line == "%{")
            ++depth;
        else if (line == "%}" && depth > 0)
            --depth;
    };
    for (keel::usize i = 0; i < src.size(); ++i) {
        if (src[i] == '\n') {
            checkLine(src.substr(start, i - start));
            start = i + 1;
        }
    }
    checkLine(src.substr(start));
    return depth > 0;
}

// Decide whether the accumulated buffer is still waiting for more input.
bool isIncompleteInput(keel::StringRef src)
{
    if (hasUnclosedMatlabBlockComment(src))
        return true;

    keel::i32 bracket = 0;
    keel::i32 blockOpen = 0;
    try {
        Lexer lex(src);
        const auto toks = lex.tokenize();
        bool prevWasDot = false;
        for (const auto &t : toks) {
            if (t.type == TokenType::COMMENT)
                continue;
            switch (t.type) {
            case TokenType::LPAREN:
            case TokenType::LBRACKET:
            case TokenType::LBRACE:
                ++bracket;
                break;
            case TokenType::RPAREN:
            case TokenType::RBRACKET:
            case TokenType::RBRACE:
                if (bracket > 0)
                    --bracket;
                break;
            case TokenType::KW_IF:
            case TokenType::KW_FOR:
            case TokenType::KW_WHILE:
            case TokenType::KW_FUNCTION:
            case TokenType::KW_SWITCH:
            case TokenType::KW_TRY:
            case TokenType::KW_CLASSDEF:
                if (bracket == 0 && !prevWasDot)
                    ++blockOpen;
                break;
            case TokenType::KW_END:
                if (bracket == 0 && !prevWasDot && blockOpen > 0)
                    --blockOpen;
                break;
            case TokenType::IDENTIFIER:
                if (bracket == 0 && !prevWasDot) {
                    if (t.value == "spmd") {
                        ++blockOpen;
                    } else if (blockOpen > 0 &&
                               (t.value == "arguments" || t.value == "properties" ||
                                t.value == "methods" || t.value == "events" || t.value == "enumeration")) {
                        ++blockOpen;
                    }
                }
                break;
            default:
                break;
            }
            prevWasDot = (t.type == TokenType::DOT);
        }
    } catch (...) {
        return false;
    }

    if (bracket > 0 || blockOpen > 0)
        return true;

    keel::StringRef trimmed = src;
    while (!trimmed.empty() && (trimmed.back() == '\n' || trimmed.back() == '\r'))
        trimmed.remove_suffix(1);
    const keel::usize lastNl = trimmed.rfind('\n');
    const keel::StringRef lastLine = (lastNl == keel::StringRef::npos) ? trimmed : trimmed.substr(lastNl + 1);
    return lineHasMatlabContinuation(lastLine);
}

void reportError(const Engine::EvalResult &r, keel::StringRef prefix)
{
    const keel::String ownedPrefix = !r.errorFile.empty()
                                         ? keel::format("{}: ", r.errorFile)
                                         : keel::String::from(prefix);
    const keel::StringRef effPrefix = ownedPrefix.as_ref();
    keel::String ctx = r.errorContext.empty() ? keel::String{} : keel::format(" ({})", r.errorContext);
    keel::String id = r.errorId.empty() ? keel::String{} : keel::format(" [{}]", r.errorId);
    if (r.errorLine > 0)
        keel::eprint("{}line {}, column {}: {}{}{}\n",
                     effPrefix, r.errorLine, r.errorCol, r.errorMessage, ctx, id);
    else
        keel::eprint("{}{}{}{}\n", effPrefix, r.errorMessage, ctx, id);
    if (r.errorStack.size() > 1 || (!r.errorStack.empty() && !r.errorStack[0].file.empty())) {
        for (const auto &fr : r.errorStack) {
            if (!fr.file.empty() && fr.line > 0)
                keel::eprint("  in {} ({}:{})\n", fr.name, fr.file, fr.line);
            else if (fr.line > 0)
                keel::eprint("  in {} (line {})\n", fr.name, fr.line);
            else
                keel::eprint("  in {}\n", fr.name);
        }
    }
}

void installCliOutputHandler(Engine &engine, bool interactive)
{
    const bool tty = interactive && keel::is_tty(keel::StdStream::Stdout);
    engine.setOutputFunc([](keel::StringRef text) {
        keel::stdout_write(text);
        keel::stdout_flush();
    });
    engine.setClearScreenFunc([tty]() {
        if (tty) {
            keel::stdout_write("\033[2J\033[H");
            keel::stdout_flush();
        }
    });
}

void maybeAttachCliJit(Engine &engine)
{
#ifdef NUMKIT_CLI_WITH_JIT
    const keel::String jitEnv = numkit::sys::envGet("NUMKIT_JIT");
    if (jitEnv == "0" || jitEnv == "off" || jitEnv == "false")
        return;
    numkit::codegen::jit::JitOptions opts;
    if (jitEnv == "eager" || jitEnv == "1")
        opts.hotThreshold = 1;
    numkit::codegen::jit::JitSession session(keel::move(opts));
    session.attachToEngine(engine);
#else
    (void)engine;
#endif
}

void prepareCliEngine(Engine &engine, bool interactive)
{
#ifdef NUMKIT_CLI_WITH_GRAPHICS
    numkit::GraphicsLibrary::install(engine);
#endif
    maybeAttachCliJit(engine);
    installCliOutputHandler(engine, interactive);
}

keel::i32 runEval(keel::StringRef code)
{
    StandardEngine engine;
    prepareCliEngine(engine, false);
    SignalInterruptGuard sigGuard(engine);
    {
        keel::String dir = engine.cwd().clone();
        if (dir.empty()) {
            auto cwd = keel::fs_current_dir();
            if (cwd.is_ok())
                dir = keel::move(*cwd);
        }
        if (!dir.empty()) {
            engine.pushScriptOrigin("native", dir, "");
        }
    }
    auto r = engine.evalSafe(code);
    engine.popScriptOrigin();
    if (!r.ok) {
        reportError(r, "Error: ");
        return 1;
    }
    return 0;
}

keel::i32 runScript(keel::StringRef path)
{
    StandardEngine engine;
    prepareCliEngine(engine, false);
    SignalInterruptGuard sigGuard(engine);
    auto textRes = keel::fs_read_text(path);
    if (!textRes.is_ok()) {
        keel::eprint("numkit: cannot open '{}'\n", path);
        return 1;
    }
    const keel::String &src = *textRes;

    {
        auto abs = keel::fs_absolute(path);
        if (abs.is_ok()) {
            const keel::StringRef dirRef = keel::path_dirname(*abs);
            engine.pushScriptOrigin("native", dirRef, *abs);
        }
    }

    keel::String errPrefix = keel::format("{}: ", path);
    auto r = engine.evalSafe(src);
    if (!r.ok) {
        engine.popScriptOrigin();
        reportError(r, errPrefix);
        return 1;
    }
    engine.popScriptOrigin();

    keel::String primaryFn;
    if (numkit::primaryFunctionOfFile(src, primaryFn)) {
        keel::String callCode = keel::format("{};", primaryFn);
        auto r2 = engine.evalSafe(callCode);
        if (!r2.ok) {
            reportError(r2, errPrefix);
            return 1;
        }
    }
    return 0;
}

bool readStdinLine(keel::String &line)
{
    line.clear();
    keel::u8 ch = 0;
    bool any = false;
    while (true) {
        auto r = keel::stdin_read(keel::MutArrayRef<keel::u8>(&ch, 1));
        if (!r.is_ok() || r.value() == 0)
            break;
        any = true;
        if (ch == '\n') {
            if (!line.empty() && line.back() == '\r')
                line.pop_back();
            break;
        }
        line.push_back(keel::as<char>(ch));
    }
    return any;
}

keel::i32 runRepl()
{
    StandardEngine engine;
    prepareCliEngine(engine, true);
    SignalInterruptGuard sigGuard(engine);

    keel::print("NumKit 1.0.0 (interactive REPL)\n"
                "Type 'help' for info, 'quit' or 'exit' to leave.\n\n");

    keel::String accum;
    keel::String line;
    while (true) {
        const char *prompt = accum.empty() ? ">> " : "... ";
        (void)keel::stdout_write(prompt);
        (void)keel::stdout_flush();
        if (!readStdinLine(line)) {
            if (gSigIntSeen.exchange(false, keel::MemoryOrder::AcqRel)) {
                engine.clearCancel();
                accum.clear();
                keel::print("\n");
                continue;
            }
            break;
        }
        if (gSigIntSeen.exchange(false, keel::MemoryOrder::AcqRel)) {
            engine.clearCancel();
            accum.clear();
            keel::print("\n");
            continue;
        }

        if (accum.empty()) {
            if (line == "quit" || line == "exit")
                break;
            if (line.empty())
                continue;
        }

        accum.append(line);
        accum.push_back('\n');

        if (isIncompleteInput(accum))
            continue;

        engine.clearCancel();
        auto r = engine.evalSafe(accum);
        gSigIntSeen.store(false, keel::MemoryOrder::Release);
        engine.clearCancel();
        if (!r.ok)
            reportError(r, "Error: ");
        accum.clear();
    }

    keel::print("\nGoodbye!\n");
    return 0;
}

void printUsage(const char *prog)
{
    keel::print("Usage: {} [options] [script.m]\n"
                "       {} build <script.m> [-o <out.exe>] [--ops-kernels] [--run]\n"
                "       {} codegen <script.m> [options]\n"
                "       {} pkg <command> [arguments]\n\n"
                "Options:\n"
                "  -e, --eval <code>    evaluate inline NumKit code and exit\n"
                "  --aot                AOT-compile and run script.m via numkit-codegen\n"
                "  --ops-kernels        use accelerated BLAS/vmath kernels during AOT compilation\n"
                "  --isolated           strict namespace mode (modules require qualified calls or import)\n"
                "  --cwd=<path>         set working directory\n"
                "  --ide-connect=<ep>   connect to an IDE IPC listener endpoint as a worker session\n"
                "  -v, --version        print version information\n"
                "  -h, --help           show this help message\n\n"
                "AOT Compilation & Transpilation:\n"
                "  build <file.m>       compile a .m script/function into a native executable\n"
                "  codegen <file.m>     transpile .m to C++ (or run/build via numkit-codegen)\n\n"
                "Package Management:\n"
                "  pkg install <pkg...> install one or more packages (or --all, --head)\n"
                "  pkg update [pkg...]  update installed packages to latest release/commit\n"
                "  pkg avail            list official NumKit toolboxes and installation status\n"
                "  pkg list             list installed packages and their versions\n"
                "  pkg build [dir]      build a module in the specified directory\n"
                "  pkg remove <pkg...>  remove one or more installed packages\n\n"
                "If no script or --eval is provided, starts an interactive REPL.\n",
                prog, prog, prog, prog);
}

keel::String findCodegenBinary(const char *argv0)
{
    const keel::String binName = keel::format("numkit-codegen{}", keel::process_exe_extension());
    if (auto exeDir = keel::fs_exe_dir(); exeDir.is_ok() && !exeDir->empty()) {
        keel::String sibling = keel::path_join(*exeDir, binName);
        if (keel::fs_exists(sibling)) return sibling;
    } else if (argv0 && argv0[0] != '\0') {
        auto absSelf = keel::fs_absolute(argv0);
        if (absSelf.is_ok() && !absSelf->empty()) {
            const keel::StringRef selfDir = keel::path_dirname(*absSelf);
            if (!selfDir.empty()) {
                keel::String sibling = keel::path_join(selfDir, binName);
                if (keel::fs_exists(sibling)) return sibling;
            }
        }
    }
    if (auto home = keel::fs_home_dir(); home.is_ok() && !home->empty()) {
        keel::String p = keel::path_join(*home, ".numkit", "bin", binName);
        if (keel::fs_exists(p)) return p;
    }
    return keel::String::from(binName);
}

keel::i32 runCodegenSubcommand(const char *argv0, keel::ArrayRef<keel::String> args)
{
    const keel::String cgBin = findCodegenBinary(argv0);
    keel::Array<keel::StringRef> argv;
    argv.reserve(args.size() + 1);
    argv.push_back(cgBin.as_ref());
    for (const auto &a : args) {
        argv.push_back(a.as_ref());
    }
    keel::ProcessOptions opts;
    opts.capture_stdout = false;
    opts.capture_stderr = false;
    auto res = keel::process_run(argv.as_ref(), opts);
    return res.is_ok() ? res->exit_code : 1;
}

#ifdef NUMKIT_CLI_WITH_PKG
void printPkgUsage(const char *prog)
{
    keel::print("Usage: {} pkg <command> [arguments]\n\n"
                "Commands:\n"
                "  install <pkg...> [--all] [--head]\n"
                "                     install one or more packages (e.g. signal, signal@v1.0.0, user/repo, --all)\n"
                "  update [pkg...] [--head]\n"
                "                     update installed packages (all installed if none specified)\n"
                "  avail              list all official NumKit toolboxes and their installation status\n"
                "  list               list installed packages, versions, and library paths\n"
                "  build [dir]        build a module from source in the specified directory (default: .)\n"
                "  remove <pkg...>    remove one or more installed packages\n"
                "  help               show this help message\n\n"
                "Examples:\n"
                "  {} pkg avail\n"
                "  {} pkg install signal wavelet\n"
                "  {} pkg install --all\n"
                "  {} pkg install signal@v1.0.0\n"
                "  {} pkg update\n",
                prog, prog, prog, prog, prog, prog);
}

keel::i32 runPkgCommand(keel::i32 argc, char **argv)
{
    if (argc < 3) {
        printPkgUsage(argv[0]);
        return 1;
    }
    keel::StringRef subcmd = argv[2];
    numkit::pkg::PackageManager pm;

    if (subcmd == "install") {
        bool installAll = false;
        bool forceHead = false;
        keel::Array<keel::String> targets;
        for (keel::i32 i = 3; i < argc; ++i) {
            keel::StringRef arg = argv[i];
            if (arg == "--all" || arg == "-a") {
                installAll = true;
            } else if (arg == "--head") {
                forceHead = true;
            } else {
                targets.push_back(keel::String::from(arg));
            }
        }
        if (targets.empty() && !installAll) {
            keel::eprint("Error: 'pkg install' requires at least one package target or '--all'.\n"
                         "Example: {} pkg install signal\n", argv[0]);
            return 1;
        }
        return pm.installMany(targets, installAll, /*verbose=*/true, forceHead);
    } else if (subcmd == "update" || subcmd == "upgrade") {
        bool forceHead = false;
        keel::Array<keel::String> names;
        for (keel::i32 i = 3; i < argc; ++i) {
            keel::StringRef arg = argv[i];
            if (arg == "--all" || arg == "-a") {
                continue;
            } else if (arg == "--head") {
                forceHead = true;
            } else {
                names.push_back(keel::String::from(arg));
            }
        }
        return pm.update(names, /*verbose=*/true, forceHead);
    } else if (subcmd == "avail" || subcmd == "available" || subcmd == "catalog" || subcmd == "search") {
        return pm.avail();
    } else if (subcmd == "list" || subcmd == "status") {
        return pm.list();
    } else if (subcmd == "build") {
        keel::StringRef dir = (argc >= 4) ? keel::StringRef(argv[3]) : keel::StringRef(".");
        return pm.build(dir);
    } else if (subcmd == "remove" || subcmd == "uninstall") {
        if (argc < 4) {
            keel::eprint("Error: 'pkg remove' requires at least one package name.\n");
            return 1;
        }
        keel::i32 failures = 0;
        for (keel::i32 i = 3; i < argc; ++i) {
            if (pm.remove(argv[i]) != 0) ++failures;
        }
        return failures == 0 ? 0 : 1;
    } else if (subcmd == "-h" || subcmd == "--help" || subcmd == "help") {
        printPkgUsage(argv[0]);
        return 0;
    } else {
        keel::eprint("Unknown pkg command: '{}'. Type '{} pkg help'.\n", subcmd, argv[0]);
        return 1;
    }
}
#else
keel::i32 runPkgCommand(keel::i32 /*argc*/, char ** /*argv*/)
{
    keel::eprint("numkit: pkg is disabled in this build (built without numkit_pkg)\n");
    return 1;
}
#endif

void printVersion()
{
    keel::print("NumKit 1.0.0\n"
                "High-performance numerical computing runtime\n"
                "License: BSD Zero Clause (0BSD)\n");
}

} // namespace

int main(int argc, char **argv)
{
    (void)keel::os_signal_ignore(keel::OsSignal::Pipe);
    (void)keel::os_crash_install_handler();

    if (argc >= 2 && keel::StringRef(argv[1]) == "pkg") {
        return runPkgCommand(argc, argv);
    }
    if (argc >= 2 && keel::StringRef(argv[1]) == "codegen") {
        keel::Array<keel::String> args;
        for (keel::i32 i = 2; i < argc; ++i) args.push_back(keel::String::from(argv[i]));
        return runCodegenSubcommand(argv[0], args);
    }
    if (argc >= 2 && keel::StringRef(argv[1]) == "build") {
        keel::Array<keel::String> args;
        args.push_back(keel::String::from("--build"));
        for (keel::i32 i = 2; i < argc; ++i) args.push_back(keel::String::from(argv[i]));
        return runCodegenSubcommand(argv[0], args);
    }

    keel::String target;
    keel::String evalCode;
    keel::String ideEndpoint;
    bool aotRun = false;
    bool opsKernels = false;

    for (keel::i32 i = 1; i < argc; ++i) {
        keel::StringRef arg = argv[i];
        if (arg == "-h" || arg == "--help") {
            printUsage(argv[0]);
            return 0;
        } else if (arg == "-v" || arg == "--version") {
            printVersion();
            return 0;
        } else if (arg == "--aot") {
            aotRun = true;
        } else if (arg == "--ops-kernels") {
            opsKernels = true;
        } else if (arg == "--isolated") {
            numkit::envSet("NUMKIT_MODE", "isolated");
        } else if (arg == "-e" || arg == "--eval") {
            if (i + 1 < argc) {
                evalCode = keel::String::from(argv[++i]);
            } else {
                keel::eprint("Error: {} requires a code string argument\n", arg);
                return 1;
            }
        } else if (arg.starts_with("--ide-connect=")) {
            ideEndpoint = keel::String::from(arg.substr(14));
        } else if (arg == "--ide-connect") {
            if (i + 1 < argc) {
                ideEndpoint = keel::String::from(argv[++i]);
            } else {
                keel::eprint("Error: {} requires an endpoint argument\n", arg);
                return 1;
            }
        } else if (arg.starts_with("--cwd=")) {
            numkit::envSet("NUMKIT_CWD", arg.substr(6));
        } else if (arg == "--cwd" && i + 1 < argc) {
            numkit::envSet("NUMKIT_CWD", argv[++i]);
        } else if (!arg.empty() && arg[0] != '-') {
            target = keel::String::from(arg);
        }
    }

    if (!ideEndpoint.empty()) {
#ifdef NUMKIT_CLI_WITH_IDE_WORKER
        keel::ipc::ChannelOptions opts{};
        opts.magic = numkit::ide::kIdeMagic;
        opts.connect_timeout_ms = 10000u;
        auto ch = keel::ipc::IpcChannel::connect(ideEndpoint.as_ref(), opts);
        if (ch.is_err()) {
            keel::eprint("numkit: failed to connect to IDE endpoint '{}': {}\n",
                         ideEndpoint, keel::error_message(ch.error()));
            return 1;
        }
        numkit::ide::IdeSession session;
        maybeAttachCliJit(session.engine());
        return session.runBlocking(ch.value());
#else
        keel::eprint("numkit: --ide-connect is disabled in this build (built without ide_worker)\n");
        return 1;
#endif
    }

    if (!evalCode.empty())
        return runEval(evalCode);

    if (target.empty())
        return runRepl();

    if (aotRun) {
        keel::Array<keel::String> cgArgs;
        cgArgs.push_back(keel::String::from("--run"));
        if (opsKernels) cgArgs.push_back(keel::String::from("--ops-kernels"));
        cgArgs.push_back(keel::move(target));
        return runCodegenSubcommand(argv[0], cgArgs);
    }

    return runScript(target);
}
