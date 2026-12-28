#pragma once
// tests/support/test_aot_host.hpp — Test-only AOT host for bundle integration tests (zero apps/ dependency).

#include "test_engine.hpp"

#include <keel/exception.h>
#include <keel/format.h>
#include <keel/fs.h>
#include <numkit/codegen/lang_aot_backend.hpp>
#include <numkit/engine/plugin_loader.hpp>
#ifdef NUMKIT_TEST_WITH_GUIKIT
#include <numkit/nk_ui/aot_host.hpp>
#endif

namespace numkit::test_support {

struct TestAotHost {
    keel::UniquePtr<Engine> engine;

    static void copyAotModules(const Engine &eng, keel::Array<sys::AotModuleDef> &out)
    {
        out.clear();
        const auto mods = eng.aotModules();
        out.reserve(mods.size());
        for (keel::usize i = 0u; i < mods.size(); ++i)
            out.push_back(mods[i].clone());
    }

    static void ensureEngine(TestAotHost &self)
    {
        if (!self.engine) {
            self.engine = makeTestEngine();
#ifdef NUMKIT_TEST_WITH_GUIKIT
            numkit::nk_ui::installAot(*self.engine);
#endif
        }
    }

    static void initModules(keel::ArrayRef<codegen::AotPackageSpec> requestedPkgs,
                            keel::Array<sys::AotModuleDef> &outModules,
                            void *userData)
    {
        auto *self = static_cast<TestAotHost *>(userData);
        ensureEngine(*self);
        for (keel::usize i = 0u; i < requestedPkgs.size(); ++i) {
            const auto &pkg = requestedPkgs[i];
            if (pkg.name.empty()) continue;
            keel::String lib = self->engine->pluginLoader().findPackageLibrary(pkg.name.as_ref());
            if (lib.empty() && keel::fs_is_file(pkg.name.as_ref()))
                lib = pkg.name.clone();
            if (lib.empty()) {
                throw keel::Exception(
                    keel::format("package '{}' not found for AOT build", pkg.name).c_str());
            }
            if (!self->engine->pluginLoader().loadModule(lib.as_ref(), pkg.alias.as_ref())) {
                throw keel::Exception(
                    keel::format("failed to load package '{}' from '{}'", pkg.name, lib).c_str());
            }
        }
        copyAotModules(*self->engine, outModules);
    }

    static bool autoloadFn(keel::StringRef symbolOrModule,
                           bool isModuleName,
                           keel::Array<sys::AotModuleDef> &ioModules,
                           void *userData)
    {
        auto *self = static_cast<TestAotHost *>(userData);
        if (!self || symbolOrModule.empty())
            return false;
        ensureEngine(*self);
        const keel::usize before = self->engine->aotModules().size();
        if (isModuleName) {
            const keel::String lib = self->engine->pluginLoader().findPackageLibrary(symbolOrModule);
            if (!lib.empty()) {
                try {
                    keel::discard(self->engine->pluginLoader().loadModule(lib.as_ref()));
                } catch (...) {
                    return false;
                }
            }
        } else if (self->engine->namespaceMode() != NamespaceMode::Isolated) {
            try {
                keel::discard(self->engine->pluginLoader().tryAutoLoadForFunction(symbolOrModule));
            } catch (...) {
                return false;
            }
        }
        if (self->engine->aotModules().size() != before) {
            copyAotModules(*self->engine, ioModules);
            return true;
        }
        return false;
    }

    static const Engine *getHostEngine(void *userData) noexcept
    {
        const auto *self = static_cast<const TestAotHost *>(userData);
        return self ? self->engine.get() : nullptr;
    }

    [[nodiscard]] codegen::AotCliHost asCliHost() noexcept
    {
        return codegen::AotCliHost{this, &initModules, &autoloadFn, nullptr, &getHostEngine};
    }
};

} // namespace numkit::test_support
