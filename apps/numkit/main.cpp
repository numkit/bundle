// apps/numkit/main.cpp — NumKit CLI entry point and subcommand dispatch.
//
// Usage:
//   numkit                  interactive REPL with multi-line input support
//   numkit script.m         evaluate file and exit
//   numkit -e "code"        evaluate string and exit
//   numkit -h | --help      display usage help
//   numkit -v | --version   display version info

#include "cli_repl.hpp"

#include <keel/array.h>
#include <keel/core.h>
#include <keel/format.h>
#include <keel/fs.h>
#include <keel/io.h>
#include <keel/os_signal.h>
#include <keel/process.h>
#include <keel/ref.h>
#include <keel/string.h>
#include "cli_host.hpp"
#ifdef NUMKIT_CLI_WITH_IDE_WORKER
#include <numkit/ide/ide_session.hpp>
#endif
#include <numkit/sys/env.hpp>
#ifdef NUMKIT_CLI_WITH_PKG
#include <numkit/pkg.hpp>
#endif
#ifdef NUMKIT_CLI_WITH_JIT
#include <numkit/codegen/lang_aot_backend.hpp>
#include <numkit/m_codegen/driver.hpp>
#include <numkit/nk_codegen/aot.hpp>
#endif

namespace {

void printUsage(keel::StringRef prog)
{
    keel::print("Usage: {} [options] [script.m|script.nk]\n"
                "       {} build <script.m|script.nk> [-o <out>] [--target host|wasm32] [--pure-keel] [--plugin [name]] [--run]\n"
                "       {} codegen <script.m|script.nk> [options]\n"
                "       {} pkg <command> [arguments]\n\n"
                "Options:\n"
                "  -e, --eval <code>    evaluate inline NumKit code and exit\n"
                "  --aot                AOT-compile and run script.m / script.nk in-process\n"
                "  --pure-keel          emit/compile zero-Engine pure-keel C++20\n"
                "  --plugin [name]      build canonical ABI v3 NumKit plugin module\n"
                "  --ops-kernels        compatibility flag (accelerated kernels enabled by default)\n"
                "  --isolated           strict namespace mode (modules require qualified calls or import)\n"
                "  --cwd=<path>         set working directory\n"
                "  --ide-connect=<ep>   connect to an IDE IPC listener endpoint as a worker session\n"
                "  -v, --version        print version information\n"
                "  -h, --help           show this help message\n\n"
                "AOT Compilation & Transpilation:\n"
                "  build <file>         compile a .m or .nk file into a native executable or .wasm\n"
                "  codegen <file>       transpile .m or .nk to C++ (or compile/run native & wasm targets)\n\n"
                "Package Management:\n"
                "  pkg install <pkg...> install packages from registry, .nkpkg, URL, or --from-source\n"
                "  pkg pack [dir]       pack a package directory into a portable .nkpkg archive\n"
                "  pkg update [pkg...]  update installed packages to latest release/commit\n"
                "  pkg avail            list available packages for the active platform\n"
                "  pkg list [--all]     list installed packages and their versions\n"
                "  pkg build [dir]      build a C++ module in the specified directory\n"
                "  pkg remove <pkg...>  remove one or more installed packages\n\n"
                "If no script or --eval is provided, starts an interactive REPL.\n",
                prog, prog, prog, prog);
}

keel::i32 runCodegenSubcommand(keel::StringRef argv0, keel::ArrayRef<keel::String> args,
                               bool defaultBuild = false)
{
#ifdef NUMKIT_CLI_WITH_JIT
    numkit::m_codegen::registerAotBackend();
    numkit::nk_codegen::registerAotBackend();
    keel::Array<keel::StringRef> refs;
    refs.reserve(args.size());
    for (const auto &a : args) refs.push_back(a.as_ref());
    numkit::cli_host::LazyAotCliHostState hostState;
    return numkit::codegen::driver::runCodegenCli(argv0, refs.as_ref(), defaultBuild,
                                                  hostState.asCliHost());
#else
    keel::unused(argv0, args, defaultBuild);
    keel::eprint("numkit: codegen/build is disabled in this build (built without codegen)\n");
    return 1;
#endif
}

#ifdef NUMKIT_CLI_WITH_PKG
void printPkgUsage(keel::StringRef prog)
{
    keel::print("Usage: {} pkg <command> [arguments]\n\n"
                "Commands:\n"
                "  install <target...> [--all] [--head] [--from-source]\n"
                "                     install from registry, local .nkpkg, URL, or C++ source\n"
                "  pack [dir] [-o <out.nkpkg>] [--platform <tag>]\n"
                "                     pack a package directory into a verified .nkpkg archive\n"
                "  update [pkg...] [--head]\n"
                "                     update installed packages (all installed if none specified)\n"
                "  avail              list available packages and installation status\n"
                "  list [--all]       list installed packages, versions, platforms, and paths\n"
                "  build [dir]        build a C++ module from source in dir (default: .)\n"
                "  remove <pkg...>    remove one or more installed packages\n"
                "  help               show this help message\n\n"
                "Examples:\n"
                "  {} pkg avail\n"
                "  {} pkg pack ./my_pkg -o my_pkg-1.0.0-any.nkpkg\n"
                "  {} pkg install ./my_pkg-1.0.0-any.nkpkg\n"
                "  {} pkg install signal wavelet\n",
                prog, prog, prog, prog, prog);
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
        bool forceSource = false;
        keel::Array<keel::String> targets;
        for (keel::i32 i = 3; i < argc; ++i) {
            keel::StringRef arg = argv[i];
            if (arg == "--all" || arg == "-a") {
                installAll = true;
            } else if (arg == "--head") {
                forceHead = true;
            } else if (arg == "--from-source") {
                forceSource = true;
            } else {
                targets.push_back(keel::String::from(arg));
            }
        }
        if (targets.empty() && !installAll) {
            keel::eprint("Error: 'pkg install' requires at least one package target or '--all'.\n"
                         "Example: {} pkg install signal\n", argv[0]);
            return 1;
        }
        return pm.installMany(targets, installAll, /*verbose=*/true, forceHead, forceSource);
    } else if (subcmd == "pack") {
        keel::StringRef srcDir = ".";
        keel::StringRef outPath{};
        keel::StringRef platOverride{};
        bool sawDir = false;
        for (keel::i32 i = 3; i < argc; ++i) {
            keel::StringRef arg = argv[i];
            if ((arg == "-o" || arg == "--output") && i + 1 < argc) {
                outPath = argv[++i];
            } else if (arg == "--platform" && i + 1 < argc) {
                platOverride = argv[++i];
            } else if (!sawDir && !arg.starts_with("-")) {
                srcDir = arg;
                sawDir = true;
            }
        }
        auto packed = pm.pack(srcDir, outPath, platOverride);
        if (packed.is_err()) {
            keel::eprint("Error packing '{}': {}\n", srcDir, keel::error_message(packed.error()));
            return 1;
        }
        keel::print("Packed: {}\n", packed.value());
        return 0;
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
        bool includeAll = false;
        for (keel::i32 i = 3; i < argc; ++i) {
            keel::StringRef arg = argv[i];
            if (arg == "--all" || arg == "-a") includeAll = true;
        }
        return pm.list(includeAll);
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
    keel::discard(keel::os_signal_ignore(keel::OsSignal::Pipe));
    keel::discard(keel::os_crash_install_handler());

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
        for (keel::i32 i = 2; i < argc; ++i) args.push_back(keel::String::from(argv[i]));
        return runCodegenSubcommand(argv[0], args, /*defaultBuild=*/true);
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
        numkit::ide::IdeSession session(&numkit::cli_host::installCliDomainModules);
        numkit::cli::maybeAttachCliJit(session.engine());
        return session.runBlocking(ch.value());
#else
        keel::eprint("numkit: --ide-connect is disabled in this build (built without ide_worker)\n");
        return 1;
#endif
    }

    if (!evalCode.empty())
        return numkit::cli::runEval(evalCode);

    if (target.empty())
        return numkit::cli::runRepl();

    if (aotRun) {
        keel::Array<keel::String> cgArgs;
        cgArgs.push_back(keel::String::from("--run"));
        if (opsKernels) cgArgs.push_back(keel::String::from("--ops-kernels"));
        cgArgs.push_back(keel::move(target));
        return runCodegenSubcommand(argv[0], cgArgs);
    }

    return numkit::cli::runScript(target);
}
