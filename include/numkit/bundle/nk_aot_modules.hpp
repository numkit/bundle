#pragma once
// include/numkit/bundle/nk_aot_modules.hpp
// Registers L3 bundle-provided PureKeel AOT modules ("dsp", "signal") into numkit::nk_codegen.

#include <keel/format.h>
#include <numkit/codegen/aot_config.hpp>
#include <numkit/nk_codegen/aot_module.hpp>

namespace numkit {

namespace detail {

inline keel::String emitKaiserAotCall(
    keel::ArrayRef<keel::String> posArgs,
    const keel::HashMap<keel::String, keel::String> &namedArgs)
{
    const keel::StringRef nExpr = posArgs.empty() ? keel::StringRef("0") : posArgs[0].as_ref();
    keel::StringRef betaExpr = "0.5";
    if (const keel::String *nb = namedArgs.get("beta"); nb && !nb->empty()) {
        betaExpr = nb->as_ref();
    } else if (posArgs.size() >= 2u && !posArgs[1].empty()) {
        betaExpr = posArgs[1].as_ref();
    }
    return keel::format("numkit::nk_aot::dspKaiser(keel::as<keel::i64>({}), {})", nExpr, betaExpr);
}

inline nk_codegen::AotModuleDef makeDspAotModule(keel::StringRef modName)
{
    using nk_codegen::AotFnDef;
    using nk_codegen::AotRetKind;

    nk_codegen::AotModuleDef m;
    m.name = keel::String::from(modName);
    m.includes.push_back(keel::String::from("<numkit/bundle/nk_aot_dsp.hpp>"));
#ifdef NUMKIT_CODEGEN_BUNDLE_INCLUDE_DIR
    m.includeDirs.push_back(keel::String::from(NUMKIT_CODEGEN_BUNDLE_INCLUDE_DIR));
#endif
#ifdef NUMKIT_CODEGEN_KEEL_FFT_INCLUDE_DIR
    m.includeDirs.push_back(keel::String::from(NUMKIT_CODEGEN_KEEL_FFT_INCLUDE_DIR));
    m.wasiSrcDirs.push_back(keel::String::from(NUMKIT_CODEGEN_KEEL_FFT_INCLUDE_DIR));
#endif
#ifdef NUMKIT_CODEGEN_STEM_SIGNAL_INCLUDE_DIR
    m.includeDirs.push_back(keel::String::from(NUMKIT_CODEGEN_STEM_SIGNAL_INCLUDE_DIR));
    m.wasiSrcDirs.push_back(keel::String::from(NUMKIT_CODEGEN_STEM_SIGNAL_INCLUDE_DIR));
#endif
    m.linkLibs.push_back(keel::String::from("stem_signal"));
    m.linkLibs.push_back(keel::String::from("keel_fft"));

    auto addFn = [&](keel::StringRef nm, keel::i32 minA, keel::i32 maxA, bool named,
                     AotRetKind rk, keel::StringRef cpp, bool castI64,
                     nk_codegen::AotCustomEmitFn custom = nullptr) {
        AotFnDef f;
        f.name = keel::String::from(nm);
        f.minArgs = minA;
        f.maxArgs = maxA;
        f.acceptsNamedOpts = named;
        f.retKind = rk;
        f.cppFuncName = keel::String::from(cpp);
        f.castArgsToI64 = castI64;
        f.customEmit = custom;
        m.funcs.push_back(keel::move(f));
    };

    addFn("fft",        1, 3, false, AotRetKind::MatC64, "numkit::nk_aot::dspFft",        false);
    addFn("ifft",       1, 3, false, AotRetKind::MatC64, "numkit::nk_aot::dspIfft",       false);
    addFn("hann",       1, 2, false, AotRetKind::MatF64, "numkit::nk_aot::dspHann",       true);
    addFn("hamming",    1, 2, false, AotRetKind::MatF64, "numkit::nk_aot::dspHamming",    true);
    addFn("blackman",   1, 2, false, AotRetKind::MatF64, "numkit::nk_aot::dspBlackman",   true);
    addFn("bartlett",   1, 1, false, AotRetKind::MatF64, "numkit::nk_aot::dspBartlett",   true);
    addFn("flattopwin", 1, 1, false, AotRetKind::MatF64, "numkit::nk_aot::dspFlattopwin", true);
    addFn("kaiser",     1, 2, true,  AotRetKind::MatF64, "numkit::nk_aot::dspKaiser",     false,
          &emitKaiserAotCall);
    return m;
}

} // namespace detail

inline void registerStandardAotModules()
{
    nk_codegen::registerAotModule(detail::makeDspAotModule("dsp"));
    nk_codegen::registerAotModule(detail::makeDspAotModule("signal"));
}

} // namespace numkit
