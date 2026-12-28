// src/bundle_aot_host.cpp — L3 bundle AOT host adapter & SdkHostProfile builder.

#include <numkit/bundle/aot_cli_host.hpp>
#include <numkit/bundle/standard_library.hpp>
#include <numkit/engine/plugin_loader.hpp>
#include <bundle_sdk_aot_paths.hpp>
#ifdef NUMKIT_BUNDLE_AOT_WITH_NK_UI
#include <numkit/nk_ui/aot_host.hpp>
#endif

#include <keel/exception.h>
#include <keel/format.h>
#include <keel/fs.h>

namespace numkit::bundle {

namespace {

void copyEngineAotModules(const Engine &eng, keel::Array<sys::AotModuleDef> &out)
{
    out.clear();
    const auto mods = eng.aotModules();
    out.reserve(mods.size());
    for (keel::usize i = 0u; i < mods.size(); ++i)
        out.push_back(mods[i].clone());
}

void ensureHostEngine(LazyAotCliHostState &self)
{
    if (!self.engine) {
        self.engine = makeStandardEngine();
#ifdef NUMKIT_BUNDLE_AOT_WITH_NK_UI
        numkit::nk_ui::installAot(*self.engine);
#endif
    }
}

void appendNonEmpty(keel::Array<keel::String> &dst,
                    const keel::StringRef *items,
                    keel::usize count)
{
    for (keel::usize i = 0u; i < count; ++i) {
        if (!items[i].empty())
            dst.push_back(keel::String::from(items[i]));
    }
}

} // namespace

codegen::SdkHostProfile bundleSdkHostProfile()
{
    static constexpr keel::StringRef kBundleSdkIncs[] = {
        NUMKIT_BUNDLE_SDK_INCS_INIT,
        ""
    };
    static constexpr keel::StringRef kBundleSdkLibs[] = {
        NUMKIT_BUNDLE_SDK_LIBS_INIT,
        ""
    };
    static constexpr keel::StringRef kBundleWithGfxIncs[] = {
        NUMKIT_BUNDLE_GFX_INCS_INIT,
        ""
    };
    static constexpr keel::StringRef kBundleWithGfxLibs[] = {
        NUMKIT_BUNDLE_GFX_LIBS_INIT,
        ""
    };
    static constexpr keel::StringRef kGfxProbeIncs[] = {
        NUMKIT_BUNDLE_GFX_OWN_INC,
        ""
    };

    codegen::SdkHostProfile profile;
    profile.probeHeaderRel = keel::String::from("numkit/bundle/standard_library.hpp");
    profile.requiredLib = keel::String::from("numkit");
    profile.headers.push_back(keel::String::from("<numkit/bundle/standard_library.hpp>"));
    profile.engineFactoryExpr = keel::String::from("&numkit::makeStandardEngine");

    const bool withGraphics =
        (NUMKIT_BUNDLE_HAS_GRAPHICS != 0)
        && codegen::aot::canResolveLayeredAddon(
               keel::ArrayRef<keel::StringRef>(kGfxProbeIncs, sizeof(kGfxProbeIncs) / sizeof(kGfxProbeIncs[0])),
               "numkit/graphics/library.hpp",
               "numkit_graphics");

    if (withGraphics) {
        appendNonEmpty(profile.inTreeIncludeDirs, kBundleWithGfxIncs,
                       sizeof(kBundleWithGfxIncs) / sizeof(kBundleWithGfxIncs[0]));
        appendNonEmpty(profile.linkLibs, kBundleWithGfxLibs,
                       sizeof(kBundleWithGfxLibs) / sizeof(kBundleWithGfxLibs[0]));
        profile.mainHeaders.push_back(keel::String::from("<numkit/graphics/library.hpp>"));
        profile.mainInitStmts.push_back(keel::String::from("numkit::GraphicsLibrary::install(sdk.engine());"));
    } else {
        appendNonEmpty(profile.inTreeIncludeDirs, kBundleSdkIncs,
                       sizeof(kBundleSdkIncs) / sizeof(kBundleSdkIncs[0]));
        appendNonEmpty(profile.linkLibs, kBundleSdkLibs,
                       sizeof(kBundleSdkLibs) / sizeof(kBundleSdkLibs[0]));
    }
    return profile;
}

void LazyAotCliHostState::initModules(keel::ArrayRef<codegen::AotPackageSpec> requestedPkgs,
                                      keel::Array<sys::AotModuleDef> &outModules,
                                      void *userData)
{
    auto *self = static_cast<LazyAotCliHostState *>(userData);
    ensureHostEngine(*self);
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
    copyEngineAotModules(*self->engine, outModules);
}

bool LazyAotCliHostState::autoloadFn(keel::StringRef symbolOrModule,
                                     bool isModuleName,
                                     keel::Array<sys::AotModuleDef> &ioModules,
                                     void *userData)
{
    auto *self = static_cast<LazyAotCliHostState *>(userData);
    if (!self || symbolOrModule.empty())
        return false;
    ensureHostEngine(*self);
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
        copyEngineAotModules(*self->engine, ioModules);
        return true;
    }
    return false;
}

void LazyAotCliHostState::initSdkProfile(codegen::SdkHostProfile &outProfile,
                                         void *userData)
{
    keel::unused(userData);
    outProfile = bundleSdkHostProfile();
}

codegen::AotCliHost LazyAotCliHostState::asCliHost() noexcept
{
    return codegen::AotCliHost{this, &initModules, &autoloadFn, &initSdkProfile};
}

} // namespace numkit::bundle
