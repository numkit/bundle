// tests/nk_bundle_stdmods_test.cpp
// Bundle integration test for .nk scripts calling numkit::test_support::TestEngine C++ toolboxes.
#include <gtest/gtest.h>

#include <keel/string.h>
#include "test_engine.hpp"
#include <numkit/nk_lang/runtime.hpp>
#include <numkit/value/fn_handle.hpp>

namespace {

using namespace numkit;

TEST(NkBundleStdModsTest, DspLinalgOdeOptimAndIo)
{
    numkit::test_support::TestEngine eng;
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

TEST(NkBundleStdModsTest, DspMetricsDynamicNamespacesAndPluginAutoLoad)
{
    numkit::test_support::TestEngine eng;
    keel::String out;
    auto prev = eng.swapOutputFunc([&out](keel::StringRef s) { out.append(s); });
    const keel::StringRef src = R"(
        dsp = use("dsp");
        linalg = use("linalg");
        math = use("math");
        sig = use("signal");
        x = [1.0, 0.0, 0.0, 0.0];
        X = dsp.fft(x);
        xr = dsp.ifft(X);
        hw = dsp.window("hamming", 8);
        r = dsp.rms([3.0, 4.0]);
        db = dsp.mag2db(10.0);
        lin = dsp.db2mag(db);
        A = [2.0, 0.0; 0.0, 4.0];
        E = linalg.expm(A);
        sol = linalg.solve(A, [2.0; 8.0]);
        u, s, v = linalg.svd(A);
        j0 = math.besselj(0, 1.0);
        b, a = sig.butter(2, 0.25);
        print(
            numel(X),
            abs(xr[1] - 1.0) < 1e-12,
            numel(hw),
            abs(r - sqrt(12.5)) < 1e-12,
            abs(lin - 10.0) < 1e-12,
            abs(E[1, 1] - exp(2.0)) < 1e-9,
            abs(sol[2] - 2.0) < 1e-12,
            numel(s),
            numel(u) == 4 && numel(v) == 4,
            abs(j0 - 0.7651976865) < 1e-6,
            length(b) == 3 && length(a) == 3
        );
    )";
    auto r = nk_lang::evalSourceSafe(eng, src);
    eng.setOutputFunc(keel::move(prev));
    ASSERT_TRUE(r.ok) << r.errorMessage.c_str();
    EXPECT_EQ(out, "4 true 8 true true true true 4 true true true\n");
}

} // namespace
