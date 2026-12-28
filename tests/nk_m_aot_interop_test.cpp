// bundle/tests/nk_m_aot_interop_test.cpp
// Unified PureKeel AOT tests for Engine::aotModules(), .nk, .m, cross-language
// .nk -> .m single-TU builds, Tiered JIT, and dynamic `signal` plugin isolation.

#include <gtest/gtest.h>

#include "test_aot_host.hpp"
#include "test_engine.hpp"
#include <numkit/codegen/aot.hpp>
#include <keel_guidelines_test_helper.hpp>
#include <numkit/engine/engine.hpp>
#include <numkit/engine/plugin_loader.hpp>
#include <numkit/m_codegen/driver.hpp>
#include <numkit/m_codegen/jit.hpp>
#include <numkit/nk_codegen/aot.hpp>
#include <numkit/nk_codegen/module_codegen.hpp>

#include <keel/env.h>
#include <keel/fs.h>
#include <keel/process.h>
#include <keel/string.h>

namespace {

using namespace numkit::codegen;

keel::Array<numkit::sys::AotModuleDef> cloneEngineAotModules(const numkit::Engine &eng)
{
    keel::Array<numkit::sys::AotModuleDef> out;
    const auto mods = eng.aotModules();
    out.reserve(mods.size());
    for (keel::usize i = 0u; i < mods.size(); ++i)
        out.push_back(mods[i].clone());
    return out;
}

keel::String locateSignalPlugin(numkit::Engine &eng)
{
    const keel::String found = eng.pluginLoader().findPackageLibrary("signal");
    if (!found.empty() && keel::fs_is_file(found))
        return found.clone();
#ifdef _WIN32
    const keel::StringRef cands[] = {
        "build/bin/Release/modules/signal/numkit_signal.dll",
        "build/bin/Release/numkit_signal.dll",
        "modules/signal/Release/numkit_signal.dll",
        "build/modules/signal/Release/numkit_signal.dll",
    };
#elif defined(__APPLE__)
    const keel::StringRef cands[] = {
        "build/bin/modules/signal/libnumkit_signal.dylib",
        "modules/signal/libnumkit_signal.dylib",
        "build/modules/signal/libnumkit_signal.dylib",
    };
#else
    const keel::StringRef cands[] = {
        "build/bin/modules/signal/libnumkit_signal.so",
        "modules/signal/libnumkit_signal.so",
        "build/modules/signal/libnumkit_signal.so",
    };
#endif
    for (keel::StringRef c : cands) {
        if (keel::fs_is_file(c)) return keel::String::from(c);
    }
    return {};
}

TEST(NkMAotInterop, UnifiedNkAndMFileSingleTu)
{
    if (!aot::available()) GTEST_SKIP() << "no external C++ compiler configured";
    numkit::m_codegen::registerAotBackend();
    numkit::nk_codegen::registerAotBackend();

    auto tmp = keel::fs_create_temp_dir("nk_aot_minterop_");
    ASSERT_TRUE(tmp.is_ok());
    const keel::String mPath = keel::path_join(*tmp, "add_bias.m");
    const keel::String nkPath = keel::path_join(*tmp, "main.nk");
    ASSERT_TRUE(keel::fs_write_text(mPath,
        "function y = add_bias(x)\n"
        "  y = x + 3.5;\n"
        "end\n").is_ok());
    ASSERT_TRUE(keel::fs_write_text(nkPath,
        "add_bias = use(\"./add_bias.m\");\n"
        "print(add_bias(6.5));\n").is_ok());

    numkit::nk_codegen::AotOptions opts;
    opts.mode = LowerMode::PureKeel;
    opts.emitMain = true;
    const numkit::nk_codegen::AotResult em =
        numkit::nk_codegen::transpileFile(nkPath, opts);
    EXPECT_FALSE(em.requiresSdk);
    EXPECT_TRUE(numkit::codegen::test::checkKeelGuidelines(em.cppSource).empty());
    EXPECT_NE(em.cppSource.find("namespace nk_m_"), keel::kInvalidIndex) << em.cppSource.c_str();

    const keel::String exePath = keel::path_join(*tmp, keel::format("main{}", keel::process_exe_extension()));
    const aot::CompileOptions copts = numkit::nk_codegen::defaultCompileOptions(em);
    const aot::CompileResult cr = aot::compileToExecutable(em.cppSource, exePath, copts);
    ASSERT_TRUE(cr.ok()) << cr.log.c_str() << "\ncpp:\n" << em.cppSource.c_str();
    const aot::RunResult rr = aot::runExecutable(exePath);
    EXPECT_EQ(rr.exitCode, 0) << rr.log.c_str();
    EXPECT_NE(rr.log.find("10"), keel::kInvalidIndex) << rr.log.c_str();
    keel::discard(keel::fs_remove_all(*tmp));
}

TEST(NkMAotInterop, PureKeelDspModuleFromEngine)
{
    if (!aot::available()) GTEST_SKIP() << "no external C++ compiler configured";
    auto eng = numkit::test_support::makeTestEngine();

    auto tmp = keel::fs_create_temp_dir("nk_aot_dsp_eng_");
    ASSERT_TRUE(tmp.is_ok());
    const keel::String nkPath = keel::path_join(*tmp, "spec.nk");
    ASSERT_TRUE(keel::fs_write_text(nkPath,
        "dsp = use(\"dsp\");\n"
        "w = dsp.hann(8);\n"
        "X = dsp.fft(w);\n"
        "xr = dsp.ifft(X);\n"
        "print(numel(w), numel(X), numel(xr));\n").is_ok());

    numkit::nk_codegen::AotOptions opts;
    opts.mode = LowerMode::PureKeel;
    opts.emitMain = true;
    opts.aotModules = cloneEngineAotModules(*eng);
    const numkit::nk_codegen::AotResult em = numkit::nk_codegen::transpileFile(nkPath, opts);
    EXPECT_FALSE(em.requiresSdk);
    EXPECT_TRUE(numkit::codegen::test::checkKeelGuidelines(em.cppSource).empty());
    EXPECT_NE(em.cppSource.find("<numkit/dsp/aot.hpp>"), keel::kInvalidIndex);

    const keel::String exePath = keel::path_join(*tmp, keel::format("spec{}", keel::process_exe_extension()));
    const aot::CompileOptions copts = numkit::nk_codegen::defaultCompileOptions(em);
    const aot::CompileResult cr = aot::compileToExecutable(em.cppSource, exePath, copts);
    ASSERT_TRUE(cr.ok()) << cr.log.c_str() << "\ncpp:\n" << em.cppSource.c_str();
    const aot::RunResult rr = aot::runExecutable(exePath);
    EXPECT_EQ(rr.exitCode, 0) << rr.log.c_str();
    EXPECT_NE(rr.log.find("8 8 8"), keel::kInvalidIndex) << rr.log.c_str();
    keel::discard(keel::fs_remove_all(*tmp));
}

TEST(NkMAotInterop, MCodegenPureKeelDspAndCrossLanguageSingleTu)
{
    if (!aot::available()) GTEST_SKIP() << "no external C++ compiler configured";
    auto eng = numkit::test_support::makeTestEngine();
    numkit::m_codegen::registerAotBackend();
    numkit::nk_codegen::registerAotBackend();

    auto tmp = keel::fs_create_temp_dir("m_aot_dsp_eng_");
    ASSERT_TRUE(tmp.is_ok());
    const keel::String mPath = keel::path_join(*tmp, "m_dsp.m");
    ASSERT_TRUE(keel::fs_write_text(mPath,
        "x = [1, 2, 3, 4];\n"
        "X = fft(x);\n"
        "y = real(ifft(X));\n"
        "w = dsp.hann(8);\n"
        "disp(numel(w));\n"
        "disp(round(y(1) * 100));\n").is_ok());

    numkit::m_codegen::driver::BuildOptions mopts;
    mopts.mode = LowerMode::PureKeel;
    mopts.emitMain = true;
    mopts.aotModules = cloneEngineAotModules(*eng);
    const numkit::m_codegen::KeelEmitResult mem =
        numkit::m_codegen::driver::transpileFile(mPath, mopts);
    EXPECT_FALSE(mem.requiresSdk) << mem.cppSource.c_str();
    EXPECT_NE(mem.cppSource.find("<numkit/dsp/aot.hpp>"), keel::kInvalidIndex);

    const keel::String mExe = keel::path_join(*tmp, keel::format("m_dsp{}", keel::process_exe_extension()));
    const aot::CompileResult mcr = numkit::m_codegen::driver::compileFileToExecutable(mPath, mExe, mopts);
    ASSERT_TRUE(mcr.ok()) << mcr.log.c_str() << "\ncpp:\n" << mem.cppSource.c_str();
    const aot::RunResult mrr = aot::runExecutable(mExe);
    EXPECT_EQ(mrr.exitCode, 0) << mrr.log.c_str();
    EXPECT_NE(mrr.log.find("8"), keel::kInvalidIndex) << mrr.log.c_str();
    EXPECT_NE(mrr.log.find("100"), keel::kInvalidIndex) << mrr.log.c_str();

    // Bare hann(8) without `signal` loaded must remain SdkExecutable (matching VM semantics).
    numkit::m_codegen::driver::BuildOptions bareOpts;
    bareOpts.mode = LowerMode::SdkExecutable;
    bareOpts.aotModules = cloneEngineAotModules(*eng);
    EXPECT_TRUE(numkit::m_codegen::driver::transpileSource("w = hann(8);\n", bareOpts).requiresSdk);

    // Cross-language .nk -> .m calling fft(x) stays single-TU PureKeel.
    const keel::String helperM = keel::path_join(*tmp, "fft_len.m");
    const keel::String mainNk = keel::path_join(*tmp, "cross_fft.nk");
    ASSERT_TRUE(keel::fs_write_text(helperM,
        "function n = fft_len(x)\n"
        "  X = fft(x);\n"
        "  n = numel(X);\n"
        "end\n").is_ok());
    ASSERT_TRUE(keel::fs_write_text(mainNk,
        "fft_len = use(\"./fft_len.m\");\n"
        "v = mat(1.0, 2.0, 3.0, 4.0);\n"
        "print(fft_len(v));\n").is_ok());

    numkit::nk_codegen::AotOptions nkOpts;
    nkOpts.mode = LowerMode::PureKeel;
    nkOpts.emitMain = true;
    nkOpts.aotModules = cloneEngineAotModules(*eng);
    const numkit::nk_codegen::AotResult nkem = numkit::nk_codegen::transpileFile(mainNk, nkOpts);
    EXPECT_FALSE(nkem.requiresSdk) << nkem.cppSource.c_str();
    EXPECT_NE(nkem.cppSource.find("<numkit/dsp/aot.hpp>"), keel::kInvalidIndex);
    const keel::String nkExe = keel::path_join(*tmp, keel::format("cross_fft{}", keel::process_exe_extension()));
    const aot::CompileResult nkcr = aot::compileToExecutable(
        nkem.cppSource, nkExe, numkit::nk_codegen::defaultCompileOptions(nkem));
    ASSERT_TRUE(nkcr.ok()) << nkcr.log.c_str() << "\ncpp:\n" << nkem.cppSource.c_str();
    const aot::RunResult nkrr = aot::runExecutable(nkExe);
    EXPECT_EQ(nkrr.exitCode, 0) << nkrr.log.c_str();
    EXPECT_NE(nkrr.log.find("4"), keel::kInvalidIndex) << nkrr.log.c_str();

    keel::discard(keel::fs_remove_all(*tmp));
}

TEST(NkMAotInterop, TieredJitCompilesHotFftPureKeel)
{
    if (!aot::available()) GTEST_SKIP() << "no external C++ compiler configured";
    auto eng = numkit::test_support::makeTestEngine();
    auto tmp = keel::fs_create_temp_dir("m_jit_fft_");
    ASSERT_TRUE(tmp.is_ok());

    numkit::m_codegen::jit::JitOptions jopts;
    jopts.cacheDir = tmp->clone();
    jopts.enableBridge = false;
    jopts.hotThreshold = 1u;
    numkit::m_codegen::jit::JitSession jit(keel::move(jopts));
    jit.attachToEngine(*eng);

    const numkit::Engine::EvalResult r = eng->evalSafe(
        "function y = hot_fft(x)\n"
        "  X = fft(x);\n"
        "  y = real(ifft(X));\n"
        "end\n"
        "out = hot_fft([1, 2, 3, 4]);\n");
    ASSERT_TRUE(r.ok) << r.errorMessage.c_str();
    const auto st = jit.stats();
    EXPECT_GE(st.nativeCalls, 1u);
    EXPECT_EQ(st.compileFailures, 0u);
    const numkit::Value *outVal = eng->getVariable("out");
    ASSERT_NE(outVal, nullptr);
    ASSERT_EQ(outVal->numel(), 4u);
    const keel::ArrayRef<keel::f64> outSpan = outVal->span<keel::f64>();
    ASSERT_EQ(outSpan.size(), 4u);
    EXPECT_NEAR(outSpan[0u], 1.0, 1e-9);
    EXPECT_NEAR(outSpan[3u], 4.0, 1e-9);
    keel::discard(keel::fs_remove_all(*tmp));
}

TEST(NkMAotInterop, SignalPluginAotAndAliasIsolation)
{
    if (!aot::available()) GTEST_SKIP() << "no external C++ compiler configured";
    auto eng = numkit::test_support::makeTestEngine();
    const keel::String sigLib = locateSignalPlugin(*eng);
    if (sigLib.empty()) GTEST_SKIP() << "numkit_signal plugin library not installed/built";
    ASSERT_TRUE(eng->pluginLoader().loadModule(sigLib.as_ref()));

    auto tmp = keel::fs_create_temp_dir("nk_m_aot_sig_");
    ASSERT_TRUE(tmp.is_ok());

    // .nk with signal.kaiser(8, beta: 4.0) and signal.bartlett(8)
    const keel::String nkPath = keel::path_join(*tmp, "sig.nk");
    ASSERT_TRUE(keel::fs_write_text(nkPath,
        "signal = use(\"signal\");\n"
        "k = signal.kaiser(8, .beta = 4.0);\n"
        "b = signal.bartlett(8);\n"
        "print(numel(k), numel(b));\n").is_ok());
    numkit::nk_codegen::AotOptions nkOpts;
    nkOpts.mode = LowerMode::PureKeel;
    nkOpts.aotModules = cloneEngineAotModules(*eng);
    const numkit::nk_codegen::AotResult nkem = numkit::nk_codegen::transpileFile(nkPath, nkOpts);
    EXPECT_FALSE(nkem.requiresSdk) << nkem.cppSource.c_str();
    EXPECT_NE(nkem.cppSource.find("<numkit/signal/aot.hpp>"), keel::kInvalidIndex);
    const keel::String nkExe = keel::path_join(*tmp, keel::format("sig{}", keel::process_exe_extension()));
    const aot::CompileResult nkcr = aot::compileToExecutable(
        nkem.cppSource, nkExe, numkit::nk_codegen::defaultCompileOptions(nkem));
    ASSERT_TRUE(nkcr.ok()) << nkcr.log.c_str() << "\ncpp:\n" << nkem.cppSource.c_str();
    const aot::RunResult nkrr = aot::runExecutable(nkExe);
    EXPECT_EQ(nkrr.exitCode, 0) << nkrr.log.c_str();
    EXPECT_NE(nkrr.log.find("8 8"), keel::kInvalidIndex) << nkrr.log.c_str();

    // Isolated alias `loadModule(sigLib, "sig")`: sig.kaiser is PureKeel, bare kaiser stays SDK.
    auto isoEng = numkit::test_support::makeTestEngine();
    ASSERT_TRUE(isoEng->pluginLoader().loadModule(sigLib.as_ref(), "sig"));
    numkit::m_codegen::driver::BuildOptions isoOpts;
    isoOpts.mode = LowerMode::PureKeel;
    isoOpts.aotModules = cloneEngineAotModules(*isoEng);
    EXPECT_FALSE(numkit::m_codegen::driver::transpileSource("k = sig.kaiser(8, 4.0);\n", isoOpts).requiresSdk);
    isoOpts.mode = LowerMode::SdkExecutable;
    EXPECT_TRUE(numkit::m_codegen::driver::transpileSource("k = kaiser(8, 4.0);\n", isoOpts).requiresSdk);

    keel::discard(keel::fs_remove_all(*tmp));
}

TEST(NkMAotInterop, TieredJitInvalidatesOnPluginLoadAndNamespaceModeSwitch)
{
    if (!aot::available()) GTEST_SKIP() << "no external C++ compiler configured";
    auto probeEng = numkit::test_support::makeTestEngine();
    const keel::String sigLib = locateSignalPlugin(*probeEng);
    if (sigLib.empty()) GTEST_SKIP() << "numkit_signal plugin library not installed/built";

    auto tmp = keel::fs_create_temp_dir("m_jit_inv_");
    ASSERT_TRUE(tmp.is_ok());

    // Part 1: uncompilable slot before loadModule -> native after loadModule(sigLib, "sig").
    {
        auto eng = numkit::test_support::makeTestEngine();
        numkit::m_codegen::jit::JitOptions jopts;
        jopts.cacheDir = keel::path_join(*tmp, "p1");
        jopts.enableBridge = false;
        jopts.hotThreshold = 1u;
        numkit::m_codegen::jit::JitSession jit(keel::move(jopts));
        jit.attachToEngine(*eng);

        const numkit::Engine::EvalResult r1 = eng->evalSafe(
            "function y = hot_sig(n)\n"
            "  y = sig.kaiser(n, 4.0);\n"
            "end\n"
            "try\n"
            "  out = hot_sig(8);\n"
            "catch\n"
            "  out = -1;\n"
            "end\n");
        ASSERT_TRUE(r1.ok) << r1.errorMessage.c_str();
        const auto stBefore = jit.stats();
        EXPECT_EQ(stBefore.nativeCalls, 0u);
        EXPECT_GE(stBefore.vmFallbackCalls, 1u);

        ASSERT_TRUE(eng->pluginLoader().loadModule(sigLib.as_ref(), "sig"));
        const numkit::Engine::EvalResult r2 = eng->evalSafe("out = hot_sig(8);\n");
        ASSERT_TRUE(r2.ok) << r2.errorMessage.c_str();
        EXPECT_GE(jit.stats().nativeCalls, 1u);
        const numkit::Value *outVal = eng->getVariable("out");
        ASSERT_NE(outVal, nullptr);
        EXPECT_EQ(outVal->numel(), 8u);
    }

    // Part 2: native slot invalidated after setNamespaceMode(NamespaceMode::Isolated).
    {
        auto eng = numkit::test_support::makeTestEngine();
        ASSERT_TRUE(eng->pluginLoader().loadModule(sigLib.as_ref()));
        numkit::m_codegen::jit::JitOptions jopts;
        jopts.cacheDir = keel::path_join(*tmp, "p2");
        jopts.enableBridge = false;
        jopts.hotThreshold = 1u;
        numkit::m_codegen::jit::JitSession jit(keel::move(jopts));
        jit.attachToEngine(*eng);

        const numkit::Engine::EvalResult r1 = eng->evalSafe(
            "function y = hot_bare(n)\n"
            "  y = kaiser(n, 4.0);\n"
            "end\n"
            "out = hot_bare(8);\n");
        ASSERT_TRUE(r1.ok) << r1.errorMessage.c_str();
        EXPECT_EQ(jit.stats().nativeCalls, 1u);
        const numkit::Value *outVal = eng->getVariable("out");
        ASSERT_NE(outVal, nullptr);
        EXPECT_EQ(outVal->numel(), 8u);

        eng->setNamespaceMode(numkit::NamespaceMode::Isolated);
        const numkit::Engine::EvalResult r2 = eng->evalSafe(
            "caught = 0;\n"
            "try\n"
            "  out2 = hot_bare(8);\n"
            "catch\n"
            "  caught = 1;\n"
            "end\n");
        ASSERT_TRUE(r2.ok) << r2.errorMessage.c_str();
        const numkit::Value *caughtVal = eng->getVariable("caught");
        ASSERT_NE(caughtVal, nullptr);
        const keel::ArrayRef<keel::f64> cs = caughtVal->span<keel::f64>();
        ASSERT_EQ(cs.size(), 1u);
        EXPECT_EQ(cs[0u], 1.0);
        EXPECT_EQ(jit.stats().nativeCalls, 1u);
    }

    keel::discard(keel::fs_remove_all(*tmp));
}

TEST(NkMAotInterop, LazyCliHostAutoloadsSignalAndSkipsBuiltinDspScan)
{
    if (!aot::available()) GTEST_SKIP() << "no external C++ compiler configured";
    {
        auto probeEng = numkit::test_support::makeTestEngine();
        if (probeEng->pluginLoader().findPackageLibrary("signal").empty())
            GTEST_SKIP() << "signal manifest not staged in plugin search path";
    }

    auto tmp = keel::fs_create_temp_dir("nk_m_lazy_host_");
    ASSERT_TRUE(tmp.is_ok());

    struct CountingAutoloadCtx {
        numkit::test_support::TestAotHost *state = nullptr;
        keel::usize calls = 0u;
    };
    auto countingAutoload = [](keel::StringRef sym, bool isMod,
                               keel::Array<numkit::sys::AotModuleDef> &mods,
                               void *ud) -> bool {
        auto *c = static_cast<CountingAutoloadCtx *>(ud);
        ++c->calls;
        return numkit::test_support::TestAotHost::autoloadFn(sym, isMod, mods, c->state);
    };

    // 1. Built-in dsp::fft must NOT invoke autoloadFn.
    {
        numkit::test_support::TestAotHost host;
        keel::Array<numkit::sys::AotModuleDef> mods;
        host.asCliHost().initModules({}, mods, &host);
        CountingAutoloadCtx ctx{&host, 0u};

        numkit::m_codegen::driver::BuildOptions opts;
        opts.mode = LowerMode::PureKeel;
        opts.aotModules = keel::move(mods);
        opts.autoloadFn = countingAutoload;
        opts.autoloadCtx = &ctx;
        const auto em = numkit::m_codegen::driver::transpileSource("y = fft([1, 2, 3, 4]);\n", opts);
        EXPECT_FALSE(em.requiresSdk) << em.cppSource.c_str();
        EXPECT_EQ(ctx.calls, 0u);
    }

    // 2. .nk use("signal") autoloads with zero --pkg flags.
    {
        numkit::test_support::TestAotHost host;
        keel::Array<numkit::sys::AotModuleDef> mods;
        host.asCliHost().initModules({}, mods, &host);
        const keel::String nkPath = keel::path_join(*tmp, "lazy_sig.nk");
        ASSERT_TRUE(keel::fs_write_text(nkPath,
            "signal = use(\"signal\");\n"
            "k = signal.kaiser(8, .beta = 4.0);\n"
            "print(numel(k));\n").is_ok());

        numkit::nk_codegen::AotOptions opts;
        opts.mode = LowerMode::PureKeel;
        opts.aotModules = keel::move(mods);
        opts.autoloadFn = numkit::test_support::TestAotHost::autoloadFn;
        opts.autoloadCtx = &host;
        const numkit::nk_codegen::AotResult em = numkit::nk_codegen::transpileFile(nkPath, opts);
        EXPECT_FALSE(em.requiresSdk) << em.cppSource.c_str();
        const keel::String exe = keel::path_join(*tmp, keel::format("lazy_nk{}", keel::process_exe_extension()));
        const aot::CompileResult cr = aot::compileToExecutable(
            em.cppSource, exe, numkit::nk_codegen::defaultCompileOptions(em));
        ASSERT_TRUE(cr.ok()) << cr.log.c_str() << "\ncpp:\n" << em.cppSource.c_str();
        const aot::RunResult rr = aot::runExecutable(exe);
        EXPECT_EQ(rr.exitCode, 0) << rr.log.c_str();
        EXPECT_NE(rr.log.find("8"), keel::kInvalidIndex) << rr.log.c_str();
    }

    // 3. .m bare kaiser(8, 4.0) autoloads with zero --pkg flags.
    {
        numkit::test_support::TestAotHost host;
        keel::Array<numkit::sys::AotModuleDef> mods;
        host.asCliHost().initModules({}, mods, &host);

        numkit::m_codegen::driver::BuildOptions opts;
        opts.mode = LowerMode::PureKeel;
        opts.aotModules = keel::move(mods);
        opts.autoloadFn = numkit::test_support::TestAotHost::autoloadFn;
        opts.autoloadCtx = &host;
        const auto em = numkit::m_codegen::driver::transpileSource(
            "k = kaiser(8, 4.0);\n"
            "disp(numel(k));\n", opts);
        EXPECT_FALSE(em.requiresSdk) << em.cppSource.c_str();
        const keel::String exe = keel::path_join(*tmp, keel::format("lazy_m{}", keel::process_exe_extension()));
        aot::CompileOptions copts = aot::defaultKeelCompileOptions();
        aot::appendExtraAotDeps(copts, em.extraIncludeDirs.as_ref(), em.extraLinkLibs.as_ref());
        const aot::CompileResult cr = aot::compileToExecutable(em.cppSource, exe, copts);
        ASSERT_TRUE(cr.ok()) << cr.log.c_str() << "\ncpp:\n" << em.cppSource.c_str();
        const aot::RunResult rr = aot::runExecutable(exe);
        EXPECT_EQ(rr.exitCode, 0) << rr.log.c_str();
        EXPECT_NE(rr.log.find("8"), keel::kInvalidIndex) << rr.log.c_str();
    }

    keel::discard(keel::fs_remove_all(*tmp));
}

#ifdef NUMKIT_TEST_WITH_GUIKIT
TEST(NkMAotInterop, StandalonePureKeelUiAndDspExecutableRunsHeadless)
{
    if (!aot::available()) GTEST_SKIP() << "no external C++ compiler configured";
    auto tmp = keel::fs_create_temp_dir("nk_aot_ui_dsp_");
    ASSERT_TRUE(tmp.is_ok());

    numkit::test_support::TestAotHost host;
    keel::Array<numkit::sys::AotModuleDef> mods;
    host.asCliHost().initModules({}, mods, &host);

    const keel::String nkPath = keel::path_join(*tmp, "ui_dsp.nk");
    ASSERT_TRUE(keel::fs_write_text(nkPath,
        "dsp = use(\"dsp\");\n"
        "u = use(\"ui\");\n"
        "frames = box(0);\n"
        "gain = box(1.0);\n"
        "u.run(fn() {\n"
        "    *frames = *frames + 1;\n"
        "    u.TabBar() {\n"
        "        u.Tab(\"Spec\") {\n"
        "            u.Slider(&(*gain), 0.0, 2.0, .format = \"{:.1f}\");\n"
        "            keel_dummy = u.Button(\"Go\");\n"
        "            u.CanvasWidget(.height = 120.0, .draw = fn(cv, rc) {\n"
        "                spec = abs(dsp.fft(dsp.hann(16))) * (*gain);\n"
        "                cv.strokePolyline(rc, spec);\n"
        "            });\n"
        "        }\n"
        "    }\n"
        "}, .title = \"UI DSP\", .width = 640, .height = 480, .maxFrames = 2);\n"
        "print(\"UI_DSP_AOT_OK\", *frames);\n").is_ok());

    numkit::nk_codegen::AotOptions opts;
    opts.mode = LowerMode::PureKeel;
    opts.emitMain = true;
    numkit::nk_codegen::bindEngineAotOptions(*host.engine, opts);
    opts.aotModules = keel::move(mods);
    const numkit::nk_codegen::AotResult em = numkit::nk_codegen::transpileFile(nkPath, opts);
    EXPECT_TRUE(em.usesModuleContext);
    EXPECT_FALSE(em.requiresSdk);
    EXPECT_NE(em.cppSource.find("<numkit/nk_ui/aot.hpp>"), keel::kInvalidIndex) << em.cppSource.c_str();
    EXPECT_NE(em.cppSource.find("<numkit/dsp/aot.hpp>"), keel::kInvalidIndex) << em.cppSource.c_str();

    const keel::String exe = keel::path_join(*tmp, keel::format("ui_dsp{}", keel::process_exe_extension()));
    const aot::CompileResult cr = aot::compileToExecutable(
        em.cppSource, exe, numkit::nk_codegen::defaultCompileOptions(em));
    ASSERT_TRUE(cr.ok()) << cr.log.c_str() << "\ncpp:\n" << em.cppSource.c_str();

    keel::discard(keel::env_set("NUMKIT_UI_HEADLESS", "1"));
    const aot::RunResult rr = aot::runExecutable(exe);
    keel::discard(keel::env_unset("NUMKIT_UI_HEADLESS"));
    EXPECT_EQ(rr.exitCode, 0) << rr.log.c_str();
    EXPECT_NE(rr.log.find("UI_DSP_AOT_OK"), keel::kInvalidIndex) << rr.log.c_str();

    keel::discard(keel::fs_remove_all(*tmp));
}
#endif

} // namespace
