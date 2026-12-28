#pragma once
// apps/numkit/cli_host.hpp
//
// Consumer-owned module wiring for NumKit CLI apps (`numkit`)
// and E2E tests. Zero umbrella `StandardEngine` or `bundle` library.

#include <keel/smart_ptr.h>
#include <numkit/engine/engine.hpp>

#ifdef NUMKIT_CLI_WITH_CODEGEN
#include <numkit/codegen/aot.hpp>
#include <numkit/codegen/lang_aot_backend.hpp>
#endif

namespace numkit::cli_host {

// Installs only the domain toolboxes that IdeSession does not already register.
void installCliDomainModules(Engine &engine);

// Explicitly installs all modules linked into the CLI distribution onto `engine`.
void installCliModules(Engine &engine);

#ifdef NUMKIT_CLI_WITH_CODEGEN
// Builds the CLI's declarative SdkHostProfile from CMake-collected static
// dependency graphs and explicit module install statements.
[[nodiscard]] codegen::SdkHostProfile cliSdkHostProfile();

struct LazyAotCliHostState {
    keel::UniquePtr<Engine> engine;

    LazyAotCliHostState() noexcept = default;
    ~LazyAotCliHostState() noexcept = default;
    LazyAotCliHostState(const LazyAotCliHostState &) = delete;
    LazyAotCliHostState &operator=(const LazyAotCliHostState &) = delete;
    LazyAotCliHostState(LazyAotCliHostState &&) noexcept = default;
    LazyAotCliHostState &operator=(LazyAotCliHostState &&) noexcept = default;

    static void initModules(keel::ArrayRef<codegen::AotPackageSpec> requestedPkgs,
                            keel::Array<sys::AotModuleDef> &outModules,
                            void *userData);

    static bool autoloadFn(keel::StringRef symbolOrModule,
                           bool isModuleName,
                           keel::Array<sys::AotModuleDef> &ioModules,
                           void *userData);

    static void initSdkProfile(codegen::SdkHostProfile &outProfile,
                               void *userData);

    static const Engine *getHostEngine(void *userData) noexcept;

    [[nodiscard]] codegen::AotCliHost asCliHost() noexcept;
};
#endif

} // namespace numkit::cli_host
