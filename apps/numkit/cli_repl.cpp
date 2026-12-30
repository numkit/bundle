// apps/numkit/cli_repl.cpp — Interactive REPL, eval/script runner, and multi-line input scanner.

#include "cli_repl.hpp"
#include "cli_host.hpp"

#include <keel/array.h>
#include <keel/atomic.h>
#include <keel/format.h>
#include <keel/fs.h>
#include <keel/io.h>
#include <keel/string.h>
#include <keel/utf8.h>
#include <numkit/engine/engine.hpp>
#include <numkit/m_lang/lexer.hpp>
#include <numkit/m_lang/parser.hpp>
#ifdef NUMKIT_CLI_WITH_GRAPHICS
#include <numkit/graphics/library.hpp>
#endif
#ifdef NUMKIT_CLI_WITH_GUIKIT
#include <numkit/nk_ui/guikit_ui_host.hpp>
#include <numkit/nk_ui/ui_host.hpp>
#endif
#include <numkit/sys/env.hpp>
#ifdef NUMKIT_CLI_WITH_JIT
#include <numkit/m_codegen/jit.hpp>
#endif

namespace numkit::cli {
namespace {

keel::Atomic<bool> gSigIntSeen{false};

void onOsInterrupt(keel::OsSignal, void *userData) noexcept
{
    gSigIntSeen.store(true, keel::MemoryOrder::Release);
    if (auto *eng = static_cast<Engine *>(userData))
        eng->requestCancel();
}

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
        m_lang::Lexer lex(src);
        const auto toks = lex.tokenize();
        bool prevWasDot = false;
        for (const auto &t : toks) {
            if (t.type == m_lang::TokenType::COMMENT)
                continue;
            switch (t.type) {
            case m_lang::TokenType::LPAREN:
            case m_lang::TokenType::LBRACKET:
            case m_lang::TokenType::LBRACE:
                ++bracket;
                break;
            case m_lang::TokenType::RPAREN:
            case m_lang::TokenType::RBRACKET:
            case m_lang::TokenType::RBRACE:
                if (bracket > 0)
                    --bracket;
                break;
            case m_lang::TokenType::KW_IF:
            case m_lang::TokenType::KW_FOR:
            case m_lang::TokenType::KW_WHILE:
            case m_lang::TokenType::KW_FUNCTION:
            case m_lang::TokenType::KW_SWITCH:
            case m_lang::TokenType::KW_TRY:
            case m_lang::TokenType::KW_CLASSDEF:
                if (bracket == 0 && !prevWasDot)
                    ++blockOpen;
                break;
            case m_lang::TokenType::KW_END:
                if (bracket == 0 && !prevWasDot && blockOpen > 0)
                    --blockOpen;
                break;
            case m_lang::TokenType::IDENTIFIER:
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
            prevWasDot = (t.type == m_lang::TokenType::DOT);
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

} // namespace

SignalInterruptGuard::SignalInterruptGuard(Engine &engine)
    : guard_(keel::OsSignalGuard::subscribe(keel::OsSignal::Interrupt, &onOsInterrupt, &engine))
{
    gSigIntSeen.store(false, keel::MemoryOrder::Release);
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

void maybeAttachCliJit(Engine &engine)
{
#ifdef NUMKIT_CLI_WITH_JIT
    const keel::String jitEnv = numkit::sys::envGet("NUMKIT_JIT");
    if (jitEnv == "0" || jitEnv == "off" || jitEnv == "false")
        return;
    numkit::m_codegen::jit::JitOptions opts;
    opts.sdkProfile = numkit::cli_host::cliSdkHostProfile();
    if (jitEnv == "eager" || jitEnv == "1") {
        opts.hotThreshold = 1u;
    } else if (jitEnv == "sync") {
        opts.hotThreshold = 2u;
    } else {
        opts.hotThreshold = 8u;
        opts.asyncCompile = true;
    }
    numkit::m_codegen::jit::JitSession session(keel::move(opts));
    session.attachToEngine(engine);
#else
    keel::unused(engine);
#endif
}

void prepareCliEngine(Engine &engine, bool interactive)
{
    numkit::cli_host::installCliModules(engine);
#ifdef NUMKIT_CLI_WITH_GUIKIT
    static numkit::nk_ui::GuiKitUiHost gCliUiHost;
    numkit::nk_ui::install(engine, &gCliUiHost);
#endif
    maybeAttachCliJit(engine);
    installCliOutputHandler(engine, interactive);
}

keel::i32 runEval(keel::StringRef code)
{
    Engine engine;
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
    Engine engine;
    prepareCliEngine(engine, false);
    SignalInterruptGuard sigGuard(engine);
    auto textRes = keel::fs_read_text(path);
    if (!textRes.is_ok()) {
        keel::eprint("numkit: cannot open '{}'\n", path);
        return 1;
    }
    const keel::String &src = *textRes;

    bool pushedOrigin = false;
    {
        auto abs = keel::fs_absolute(path);
        if (abs.is_ok()) {
            const keel::StringRef dirRef = keel::path_dirname(*abs);
            engine.pushScriptOrigin("native", dirRef, *abs);
            pushedOrigin = true;
        }
    }

    keel::String errPrefix = keel::format("{}: ", path);
    auto r = engine.evalFileSourceSafe(src, /*suppressEntryDisplay=*/true);
    if (pushedOrigin)
        engine.popScriptOrigin();
    if (!r.ok) {
        reportError(r, errPrefix);
        return 1;
    }
    return 0;
}

keel::i32 runRepl()
{
    Engine engine;
    prepareCliEngine(engine, true);
    SignalInterruptGuard sigGuard(engine);

    keel::print("NumKit 1.0.0 (interactive REPL)\n"
                "Type 'help' for info, 'quit' or 'exit' to leave.\n\n");

    keel::String accum;
    keel::String line;
    while (true) {
        const keel::StringRef prompt = accum.empty() ? ">> " : "... ";
        keel::stdout_write(prompt);
        keel::stdout_flush();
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

} // namespace numkit::cli
