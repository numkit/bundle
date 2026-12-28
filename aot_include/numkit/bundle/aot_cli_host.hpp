#pragma once
// aot_include/numkit/bundle/aot_cli_host.hpp
//
// L3 bundle AOT host adapter for numkit::codegen::driver::runCodegenCli and
// declarative SdkHostProfile builder for hybrid SDK compilation/emission.

#include <keel/array.h>
#include <keel/ref.h>
#include <keel/smart_ptr.h>
#include <numkit/codegen/aot.hpp>
#include <numkit/codegen/lang_aot_backend.hpp>
#include <numkit/engine/engine.hpp>

namespace numkit::bundle {

// Builds the L3 StandardEngine (+ optional graphics) SdkHostProfile from
// CMake-collected static library/include dependency graphs.
[[nodiscard]] codegen::SdkHostProfile bundleSdkHostProfile();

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

    [[nodiscard]] codegen::AotCliHost asCliHost() noexcept;
};

} // namespace numkit::bundle
