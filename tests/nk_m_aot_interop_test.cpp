// bundle/tests/nk_m_aot_interop_test.cpp
// Cross-language .nk -> .m single-TU AOT test (requires both m_codegen and nk_codegen).

#include <gtest/gtest.h>

#include <numkit/bundle/nk_aot_modules.hpp>
#include <numkit/bundle/standard_library.hpp>
#include <numkit/codegen/aot.hpp>
#include <numkit/m_codegen/driver.hpp>
#include <numkit/m_codegen/rt_sdk.hpp>
#include <numkit/nk_codegen/aot.hpp>

#include <keel/fs.h>
#include <keel/process.h>
#include <keel/string.h>

namespace {

using namespace numkit::codegen;

TEST(NkMAotInterop, UnifiedNkAndMFileSingleTu)
{
    if (!aot::available()) GTEST_SKIP() << "no external C++ compiler configured";
    numkit::m_codegen::rt::setDefaultSdkEngineFactory(&numkit::makeStandardEngine);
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
    opts.enforceKeelGuidelines = true;
    const numkit::nk_codegen::AotResult em =
        numkit::nk_codegen::transpileFile(nkPath, opts);
    EXPECT_FALSE(em.requiresSdk);
    EXPECT_TRUE(aot::validateGeneratedKeelGuidelines(em.cppSource).empty());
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

TEST(NkMAotInterop, PureKeelDspModuleViaBundleRegistry)
{
    if (!aot::available()) GTEST_SKIP() << "no external C++ compiler configured";
    numkit::registerStandardAotModules();

    auto tmp = keel::fs_create_temp_dir("nk_aot_dsp_reg_");
    ASSERT_TRUE(tmp.is_ok());
    const keel::String nkPath = keel::path_join(*tmp, "spec.nk");
    ASSERT_TRUE(keel::fs_write_text(nkPath,
        "dsp = use(\"dsp\");\n"
        "w = dsp.hann(8);\n"
        "X = dsp.fft(w);\n"
        "print(numel(w), numel(X));\n").is_ok());

    numkit::nk_codegen::AotOptions opts;
    opts.mode = LowerMode::PureKeel;
    opts.emitMain = true;
    opts.enforceKeelGuidelines = true;
    const numkit::nk_codegen::AotResult em = numkit::nk_codegen::transpileFile(nkPath, opts);
    EXPECT_FALSE(em.requiresSdk);
    EXPECT_TRUE(aot::validateGeneratedKeelGuidelines(em.cppSource).empty());
    EXPECT_NE(em.cppSource.find("numkit/bundle/nk_aot_dsp.hpp"), keel::kInvalidIndex);

    const keel::String exePath = keel::path_join(*tmp, keel::format("spec{}", keel::process_exe_extension()));
    const aot::CompileOptions copts = numkit::nk_codegen::defaultCompileOptions(em);
    const aot::CompileResult cr = aot::compileToExecutable(em.cppSource, exePath, copts);
    ASSERT_TRUE(cr.ok()) << cr.log.c_str() << "\ncpp:\n" << em.cppSource.c_str();
    const aot::RunResult rr = aot::runExecutable(exePath);
    EXPECT_EQ(rr.exitCode, 0) << rr.log.c_str();
    EXPECT_NE(rr.log.find("8 8"), keel::kInvalidIndex) << rr.log.c_str();
    keel::discard(keel::fs_remove_all(*tmp));
}

} // namespace
