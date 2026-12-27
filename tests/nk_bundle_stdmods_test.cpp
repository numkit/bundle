// tests/nk_bundle_stdmods_test.cpp
// Bundle integration test for .nk scripts calling StandardEngine C++ toolboxes.
#include <gtest/gtest.h>

#include <keel/string.h>
#include <numkit/bundle/standard_engine.hpp>
#include <numkit/nk_lang/runtime.hpp>
#include <numkit/value/fn_handle.hpp>

namespace {

using namespace numkit;

TEST(NkBundleStdModsTest, DspLinalgOdeOptimAndIo)
{
    StandardEngine eng;
    keel::String out;
    auto prev = eng.swapOutputFunc([&out](keel::StringRef s) { out.append(s); });
    const keel::StringRef src = R"(
        dsp = use("dsp");
        linalg = use("linalg");
        ode = use("ode");
        optim = use("optim");
        w = dsp.hann(8);
        A = [2.0, 0.0; 0.0, 4.0];
        d = linalg.det(A);
        t, y = ode.ode45(fn(ti: f64, yi: f64) f64 { return -yi; }, [0.0, 1.0], 1.0);
        xopt = optim.fminsearch(fn(x: f64) f64 { return (x - 3.0) * (x - 3.0); }, 0.0);
        print(numel(w), d, length(t) > 1, abs(xopt - 3.0) < 0.05);
    )";
    auto r = nk_lang::evalSourceSafe(eng, src);
    eng.setOutputFunc(keel::move(prev));
    ASSERT_TRUE(r.ok) << r.errorMessage.c_str();
    EXPECT_EQ(out, "8 8 true true\n");
}

} // namespace
