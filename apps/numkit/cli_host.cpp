// apps/numkit/cli_host.cpp — Consumer-owned CLI module wiring & AOT host adapter.

#include "cli_host.hpp"

#include <keel/exception.h>
#include <keel/format.h>
#include <keel/fs.h>

#include <numkit/crypto.hpp>
#include <numkit/dsp.hpp>
#include <numkit/engine/plugin_loader.hpp>
#include <numkit/hdf5.hpp>
#include <numkit/io.hpp>
#include <numkit/linalg.hpp>
#include <numkit/m_lang/lang.hpp>
#include <numkit/math.hpp>
#include <numkit/nk_lang/lang.hpp>
#include <numkit/ode.hpp>
#include <numkit/optim.hpp>
#include <numkit/pkg.hpp>
#include <numkit/str.hpp>
#include <numkit/table.hpp>
#include <numkit/time.hpp>

#ifdef NUMKIT_CLI_WITH_GRAPHICS
#include <numkit/graphics/library.hpp>
#endif
#ifdef NUMKIT_CLI_WITH_M_UI
#include <numkit/m_ui.hpp>
#endif
#ifdef NUMKIT_CLI_WITH_PLOT_EXPORTER
#include <guikit/plot/figure_exporter.hpp>
#include <keel/arena.h>
#include <keel/math.h>
#include <numkit/ide/ide_session.hpp>
#include <numkit/ide/wire_figure_projector.hpp>
#endif
#ifdef NUMKIT_CLI_WITH_CODEGEN
#include "cli_sdk_aot_paths.hpp"
#endif
#if defined(NUMKIT_CLI_WITH_GUIKIT) || defined(NUMKIT_CLI_WITH_NK_UI_AOT)
#include <numkit/nk_ui/aot_host.hpp>
#endif

namespace numkit::cli_host {

namespace {

void configureExportAppExporter(Engine &engine)
{
#if defined(NUMKIT_CLI_WITH_M_UI) && defined(NUMKIT_CLI_WITH_PLOT_EXPORTER)
    m_ui::setExportAppHook(engine, [](Engine &eng, gfx::NodeId figId, keel::StringRef filePath, keel::i32 dpi) -> bool {
        ide::FigureViewRequest req;
        req.fig_node_id = figId;
        req.viewport_w_px = 1280u;
        req.viewport_h_px = 800u;
        const ide::FigureViewResponse wire = ide::buildFigureViewResponse(eng, req);
        if (!wire.ok)
            return false;

        keel::Arena arena(512u * 1024u);
        const guikit::plot::FigureSceneView sceneView = ide::wire_projector::projectWireFigure(wire, arena);
        const keel::f64 scale = (dpi > 0) ? (keel::as<keel::f64>(dpi) / 96.0) : 1.0;
        const keel::f64 baseW = (sceneView.figWidth > 32.0) ? sceneView.figWidth : 560.0;
        const keel::f64 baseH = (sceneView.figHeight > 32.0) ? sceneView.figHeight : 420.0;
        const keel::u32 wPx = keel::clamp<keel::u32>(keel::as<keel::u32>(keel::round_i64(baseW * scale)), 64u, 8192u);
        const keel::u32 hPx = keel::clamp<keel::u32>(keel::as<keel::u32>(keel::round_i64(baseH * scale)), 64u, 8192u);

        if (filePath.ends_with_ignore_ascii_case(".svg"))
            return guikit::plot::FigureExporter::SaveSvgToFile(sceneView, filePath, wPx, hPx);
        if (filePath.ends_with_ignore_ascii_case(".png"))
            return guikit::plot::FigureExporter::SavePngToFile(sceneView, filePath, wPx, hPx);
        return false;
    });
#else
    keel::unused(engine);
#endif
}

} // namespace

void installCliDomainModules(Engine &engine)
{
    crypto::install(engine);
    str::install(engine);
    time::install(engine);
    table::install(engine);
    math::install(engine);
    linalg::install(engine);
    dsp::install(engine);
    ode::install(engine);
    optim::install(engine);
    pkg::install(engine);
    configureExportAppExporter(engine);
}

void installCliModules(Engine &engine)
{
    m_lang::installLanguageRuntime(engine);
    nk_lang::install(engine);
    installCliDomainModules(engine);
    io::install(engine);
    hdf5::install(engine);
#ifdef NUMKIT_CLI_WITH_GRAPHICS
    if (!engine.findExternal("figure"))
        GraphicsLibrary::install(engine);
#endif
#ifdef NUMKIT_CLI_WITH_M_UI
    if (!engine.findExternal("uifigure"))
        m_ui::install(engine);
#endif
    configureExportAppExporter(engine);
}

#ifdef NUMKIT_CLI_WITH_CODEGEN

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
        self.engine = keel::make_unique<Engine>();
        installCliModules(*self.engine);
#if defined(NUMKIT_CLI_WITH_GUIKIT) || defined(NUMKIT_CLI_WITH_NK_UI_AOT)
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

codegen::SdkHostProfile cliSdkHostProfile()
{
    static constexpr keel::StringRef kSdkIncs[] = {
        NUMKIT_CLI_SDK_INCS_INIT,
        ""
    };
    static constexpr keel::StringRef kSdkLibs[] = {
        NUMKIT_CLI_SDK_LIBS_INIT,
        ""
    };
    static constexpr keel::StringRef kWithGfxIncs[] = {
        NUMKIT_CLI_GFX_INCS_INIT,
        ""
    };
    static constexpr keel::StringRef kWithGfxLibs[] = {
        NUMKIT_CLI_GFX_LIBS_INIT,
        ""
    };
    static constexpr keel::StringRef kGfxProbeIncs[] = {
        NUMKIT_CLI_GFX_OWN_INC,
        ""
    };

    static constexpr keel::StringRef kBaseHeaders[] = {
        "<numkit/nk_lang/lang.hpp>",
        "<numkit/crypto.hpp>",
        "<numkit/str.hpp>",
        "<numkit/time.hpp>",
        "<numkit/table.hpp>",
        "<numkit/math.hpp>",
        "<numkit/linalg.hpp>",
        "<numkit/dsp.hpp>",
        "<numkit/ode.hpp>",
        "<numkit/optim.hpp>",
        "<numkit/io.hpp>",
        "<numkit/hdf5.hpp>",
        "<numkit/pkg.hpp>",
    };
    static constexpr keel::StringRef kBaseInitStmts[] = {
        "numkit::nk_lang::install(eng);",
        "numkit::crypto::install(eng);",
        "numkit::str::install(eng);",
        "numkit::time::install(eng);",
        "numkit::table::install(eng);",
        "numkit::math::install(eng);",
        "numkit::linalg::install(eng);",
        "numkit::dsp::install(eng);",
        "numkit::ode::install(eng);",
        "numkit::optim::install(eng);",
        "numkit::io::install(eng);",
        "numkit::hdf5::install(eng);",
        "numkit::pkg::install(eng);",
    };

    static constexpr keel::StringRef kBaseDefines[] = {
        "NUMKIT_CRYPTO_STATIC=1",
        "NUMKIT_STR_STATIC=1",
        "NUMKIT_TIME_STATIC=1",
        "NUMKIT_TABLE_STATIC=1",
        "NUMKIT_MATH_STATIC=1",
        "NUMKIT_LINALG_STATIC=1",
        "NUMKIT_DSP_STATIC=1",
        "NUMKIT_ODE_STATIC=1",
        "NUMKIT_OPTIM_STATIC=1",
        "NUMKIT_IO_STATIC=1",
        "NUMKIT_HDF5_STATIC=1",
        "NUMKIT_PKG_STATIC=1",
    };

    codegen::SdkHostProfile profile;
    profile.probeHeaderRel = keel::String::from("numkit/math.hpp");
    profile.requiredLib = keel::String::from("numkit_math");
    appendNonEmpty(profile.defines, kBaseDefines, sizeof(kBaseDefines) / sizeof(kBaseDefines[0]));
    appendNonEmpty(profile.headers, kBaseHeaders, sizeof(kBaseHeaders) / sizeof(kBaseHeaders[0]));
    appendNonEmpty(profile.engineInitStmts, kBaseInitStmts, sizeof(kBaseInitStmts) / sizeof(kBaseInitStmts[0]));

    const bool withGraphics =
        (NUMKIT_CLI_HAS_GRAPHICS != 0)
        && codegen::aot::canResolveLayeredAddon(
               keel::ArrayRef<keel::StringRef>(kGfxProbeIncs, sizeof(kGfxProbeIncs) / sizeof(kGfxProbeIncs[0])),
               "numkit/graphics/library.hpp",
               "numkit_graphics");

    if (withGraphics) {
        appendNonEmpty(profile.inTreeIncludeDirs, kWithGfxIncs,
                       sizeof(kWithGfxIncs) / sizeof(kWithGfxIncs[0]));
        appendNonEmpty(profile.linkLibs, kWithGfxLibs,
                       sizeof(kWithGfxLibs) / sizeof(kWithGfxLibs[0]));
        profile.headers.push_back(keel::String::from("<numkit/graphics/library.hpp>"));
        profile.engineInitStmts.push_back(keel::String::from("numkit::GraphicsLibrary::install(eng);"));
    } else {
        appendNonEmpty(profile.inTreeIncludeDirs, kSdkIncs,
                       sizeof(kSdkIncs) / sizeof(kSdkIncs[0]));
        appendNonEmpty(profile.linkLibs, kSdkLibs,
                       sizeof(kSdkLibs) / sizeof(kSdkLibs[0]));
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
    outProfile = cliSdkHostProfile();
}

const Engine *LazyAotCliHostState::getHostEngine(void *userData) noexcept
{
    const auto *self = static_cast<const LazyAotCliHostState *>(userData);
    return self ? self->engine.get() : nullptr;
}

codegen::AotCliHost LazyAotCliHostState::asCliHost() noexcept
{
    return codegen::AotCliHost{this, &initModules, &autoloadFn, &initSdkProfile, &getHostEngine};
}

#endif // NUMKIT_CLI_WITH_CODEGEN

} // namespace numkit::cli_host
