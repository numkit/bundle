// apps/numkit/cli_repl.hpp — Interactive REPL, eval/script execution, and CLI engine setup.
#pragma once

#include <keel/core.h>
#include <keel/os_signal.h>
#include <keel/ref.h>
#include <numkit/engine/engine.hpp>

namespace numkit::cli {

class SignalInterruptGuard
{
public:
    explicit SignalInterruptGuard(Engine &engine);

private:
    keel::OsSignalGuard guard_;
};

void reportError(const Engine::EvalResult &r, keel::StringRef prefix);
void maybeAttachCliJit(Engine &engine);
void prepareCliEngine(Engine &engine, bool interactive);
keel::i32 runEval(keel::StringRef code);
keel::i32 runScript(keel::StringRef path);
keel::i32 runRepl();

} // namespace numkit::cli
