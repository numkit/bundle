#include <keel/fs.h>
#include <keel/ref.h>
#include <keel/math.h>
#include <gtest/gtest.h>
#include "test_engine.hpp"
#include <numkit/engine/engine.hpp>
#include <numkit/value/subscripts.hpp>

using namespace numkit;

class LangIntegrationTest : public ::testing::Test {
protected:
    void SetUp() override {
        engine = numkit::test_support::makeTestEngine();
    }

    keel::UniquePtr<Engine> engine;
};

TEST_F(LangIntegrationTest, DualEngineEmptyTransposeAndLogicalFalseAssign) {
    {
        auto eng = numkit::test_support::makeTestEngine();
        // 1. = []' parser regression
        Value v = eng->eval("x = []'; size(x, 1) + size(x, 2)");
        EXPECT_DOUBLE_EQ(v.toScalar(), 0.0);

        // 2. s(false) = a(false) 0xC0000005 underflow regression
        Value s = eng->eval("a = [10, 20]; s = [1, 2]; idx = (1 > 2); s(idx) = a(idx); s");
        EXPECT_EQ(s.dims().rows(), 1u);
        EXPECT_EQ(s.dims().cols(), 2u);
        EXPECT_DOUBLE_EQ(elemAsDouble(s, 0), 1.0);
        EXPECT_DOUBLE_EQ(elemAsDouble(s, 1), 2.0);

        // 3. Empty-target 2D colon assignment with scalar and 3D (1x1xN) RHS
        Value uySz = eng->eval("clear uy; for m = 1:4, uy(m, :) = m + 1i; end; size(uy)");
        EXPECT_DOUBLE_EQ(elemAsDouble(uySz, 0), 4.0);
        EXPECT_DOUBLE_EQ(elemAsDouble(uySz, 1), 1.0);

        Value mseSz = eng->eval(
            "clear mse_ol; e_ol = reshape(1:60, 4, 3, 5); "
            "for m = 1:4, mse_ol(m, :) = mean(e_ol(m, :, :), 2); end; size(mse_ol)");
        EXPECT_DOUBLE_EQ(elemAsDouble(mseSz, 0), 4.0);
        EXPECT_DOUBLE_EQ(elemAsDouble(mseSz, 1), 5.0);

        // 4. 1D linear indexing of matrix/scalar by row/column vector
        Value rSz = eng->eval("A = reshape(1:12, 3, 4); size(A(1:3))");
        EXPECT_DOUBLE_EQ(elemAsDouble(rSz, 0), 1.0);
        EXPECT_DOUBLE_EQ(elemAsDouble(rSz, 1), 3.0);

        Value cSz = eng->eval("A = reshape(1:12, 3, 4); size(A([1; 2; 3]))");
        EXPECT_DOUBLE_EQ(elemAsDouble(cSz, 0), 3.0);
        EXPECT_DOUBLE_EQ(elemAsDouble(cSz, 1), 1.0);

        Value scSz = eng->eval("s = 7; size(s([1; 1; 1; 1]))");
        EXPECT_DOUBLE_EQ(elemAsDouble(scSz, 0), 4.0);
        EXPECT_DOUBLE_EQ(elemAsDouble(scSz, 1), 1.0);
    }
}

TEST_F(LangIntegrationTest, TextbookBatch2Builtins) {
    // 1. 2-arg polygamma psi(k, X)
    EXPECT_NEAR(engine->eval("psi(0, 1)").toScalar(), -0.57721566490153286, 1e-10);
    EXPECT_NEAR(engine->eval("psi(1, 1)").toScalar(), 1.6449340668482264, 1e-12);
    EXPECT_NEAR(engine->eval("psi(2, 2)").toScalar(), -0.40411380631918857, 1e-12);

    // 2. spdiags (4-arg and 2-arg)
    Value spd = engine->eval("B = [10 20; 30 40; 50 60]; A = spdiags(B, [-1 1], 3, 3); A");
    EXPECT_DOUBLE_EQ(elemAsDouble(spd, 1 + 0 * 3), 10.0); // (2,1)
    EXPECT_DOUBLE_EQ(elemAsDouble(spd, 2 + 1 * 3), 30.0); // (3,2)
    EXPECT_DOUBLE_EQ(elemAsDouble(spd, 0 + 1 * 3), 40.0); // (1,2)
    EXPECT_DOUBLE_EQ(elemAsDouble(spd, 1 + 2 * 3), 60.0); // (2,3)

    // 3. Generalized eig(A, B) and eigs(A, B, k, 'sm')
    Value geigErr = engine->eval(
        "K = [4 -1 0; -1 4 -1; 0 -1 4]; M = [2 0 0; 0 3 0; 0 0 4]; "
        "[V, D] = eig(K, M); norm(K * V - M * V * D)");
    EXPECT_LT(geigErr.toScalar(), 1e-12);

    Value geigsD = engine->eval(
        "K = [4 -1 0; -1 4 -1; 0 -1 4]; M = [2 0 0; 0 3 0; 0 0 4]; "
        "d1 = sort(eig(K, M)); d2 = sort(eigs(K, M, 2, 'sm')); max(abs(d1(1:2) - d2))");
    EXPECT_LT(geigsD.toScalar(), 1e-12);

    // 4. setdiff orientation preservation
    Value sdCol = engine->eval("size(setdiff([1; 2; 3; 4], [2; 4]))");
    EXPECT_DOUBLE_EQ(elemAsDouble(sdCol, 0), 2.0);
    EXPECT_DOUBLE_EQ(elemAsDouble(sdCol, 1), 1.0);
    Value sdRow = engine->eval("size(setdiff([1 2 3 4], [2; 4]))");
    EXPECT_DOUBLE_EQ(elemAsDouble(sdRow, 0), 1.0);
    EXPECT_DOUBLE_EQ(elemAsDouble(sdRow, 1), 2.0);

    // 5. dist and latc2tf
    Value dVal = engine->eval("W = [1 2 3; 4 5 6]; P = [1 0; 2 1; 3 2]; dist(W, P)");
    EXPECT_NEAR(elemAsDouble(dVal, 0), 0.0, 1e-12);
    EXPECT_NEAR(elemAsDouble(dVal, 1), keel::sqrt(27.0), 1e-12);
    EXPECT_NEAR(elemAsDouble(dVal, 2), keel::sqrt(3.0), 1e-12);
    EXPECT_NEAR(elemAsDouble(dVal, 3), keel::sqrt(48.0), 1e-12);

    Value lVal = engine->eval("[n, d] = latc2tf([0.1; 0.2; 0.3], [1; 2; 3; 4]); [n, d]");
    EXPECT_NEAR(elemAsDouble(lVal, 0), 3.0, 1e-12);
    EXPECT_NEAR(elemAsDouble(lVal, 1), 3.304, 1e-12);
    EXPECT_NEAR(elemAsDouble(lVal, 2), 3.72, 1e-12);
    EXPECT_NEAR(elemAsDouble(lVal, 3), 4.0, 1e-12);
    EXPECT_NEAR(elemAsDouble(lVal, 4), 1.0, 1e-12);
    EXPECT_NEAR(elemAsDouble(lVal, 5), 0.18, 1e-12);
    EXPECT_NEAR(elemAsDouble(lVal, 6), 0.236, 1e-12);
    EXPECT_NEAR(elemAsDouble(lVal, 7), 0.3, 1e-12);

    // 6. Complex multi-RHS mldivide (nrhs >= 4 fastpath backward substitution)
    Value cSolveRes = engine->eval(
        "R = toeplitz([1, 0.7+0.3i, 0.4+0.5i, 0.1+0.6i]); "
        "A = 10*R + eye(4); X = A \\ R; norm(A * X - R, 'fro')");
    EXPECT_LT(cSolveRes.toScalar(), 1e-12);

    // 7. Complex Hermitian eig returns real ascending eigenvalues and unitary eigenvectors
    Value hEigVals = engine->eval(
        "R = toeplitz([1, 0.7+0.3i, 0.4+0.5i, 0.1+0.6i]); e = eig(R); e");
    EXPECT_FALSE(hEigVals.isComplex());
    EXPECT_LE(elemAsDouble(hEigVals, 0), elemAsDouble(hEigVals, 1));
    EXPECT_LE(elemAsDouble(hEigVals, 1), elemAsDouble(hEigVals, 2));
    EXPECT_LE(elemAsDouble(hEigVals, 2), elemAsDouble(hEigVals, 3));
    Value hEigVD = engine->eval(
        "R = toeplitz([1, 0.7+0.3i, 0.4+0.5i, 0.1+0.6i]); [V, D] = eig(R); "
        "max(norm(R * V - V * D, 'fro'), norm(V' * V - eye(4), 'fro'))");
    EXPECT_LT(hEigVD.toScalar(), 1e-12);
}

TEST_F(LangIntegrationTest, TextbookBatch3Builtins) {
    {
        auto eng = numkit::test_support::makeTestEngine();
        // 1. Line-end comment inside matrix literal preserves row separator
        Value matCmt = eng->eval("M = [[1 2] % row 1\n [3 4]]; size(M)");
        EXPECT_DOUBLE_EQ(elemAsDouble(matCmt, 0), 2.0);
        EXPECT_DOUBLE_EQ(elemAsDouble(matCmt, 1), 2.0);

        // 2. Consecutive statement separators ;,
        Value sepVal = eng->eval("a = 10;, b = 20;, a + b");
        EXPECT_DOUBLE_EQ(sepVal.toScalar(), 30.0);

        // 3. Top-level & in if/while condition short-circuits like &&
        Value scVal = eng->eval(
            "arr = [10]; k = 1; r = 0; "
            "if k > 1 & arr(k - 1) > 0, r = 1; else, r = 2; end; r");
        EXPECT_DOUBLE_EQ(scVal.toScalar(), 2.0);

        // 4. Ignored parameter ~ in anonymous function and function definition
        Value tildeAnon = eng->eval("f = @(~, y) y * 3; f(999, 7)");
        EXPECT_DOUBLE_EQ(tildeAnon.toScalar(), 21.0);

        // 5. Non-scalar and empty operands to colon operator
        EXPECT_THROW(eng->eval("v = 1:[4 2];"), Error);
        Value colEmpty = eng->eval("v = 1:[]; isempty(v)");
        EXPECT_TRUE(colEmpty.toBool());

        // 6. 3D slice assignment S(:,:,1) = 0.2 on unset variable
        Value slice3d = eng->eval("clear S3; S3(:,:,1) = [0.2]; S3(:,:,2) = [0.5]; S3(1,1,2)");
        EXPECT_DOUBLE_EQ(slice3d.toScalar(), 0.5);

        // 7. Scoped eval inside function indexes caller register variables
        Value evalFn = eng->eval(
            "function y = test_eval_idx(c1, idx)\n"
            "  eval('y = sum(c1(idx, :));');\n"
            "end\n"
            "test_eval_idx([1 2 3; 4 5 6], 2)");
        EXPECT_DOUBLE_EQ(evalFn.toScalar(), 15.0);
    }

    // 7. Matrix power mpower: negative integer, fractional (-0.5), and complex
    Value mpNeg = engine->eval("A = [2 1; 1 1]; norm(A^(-2) - inv(A*A), 'fro')");
    EXPECT_LT(mpNeg.toScalar(), 1e-12);
    Value mpHalf = engine->eval("A = [4 1; 1 3]; B = A^(-0.5); norm(B * B * A - eye(2), 'fro')");
    EXPECT_LT(mpHalf.toScalar(), 1e-12);

    // 8. inv on singular matrix returns Inf
    Value singInv = engine->eval("B = inv([1 2; 2 4]); all(isinf(B(:)))");
    EXPECT_TRUE(singInv.toBool());

    // 9. repmat on struct
    Value repSt = engine->eval("s.x = 5; r = repmat(s, 2, 3); numel(r)");
    EXPECT_DOUBLE_EQ(repSt.toScalar(), 6.0);

    // 10. gradient with vector coordinates and heaviside
    Value gradVec = engine->eval("x = [0 0.5 1.5 3.0]; f = 2 * x; max(abs(gradient(f, x) - 2))");
    EXPECT_LT(gradVec.toScalar(), 1e-12);
    Value hvVal = engine->eval("heaviside([-2 0 3])");
    EXPECT_DOUBLE_EQ(elemAsDouble(hvVal, 0), 0.0);
    EXPECT_DOUBLE_EQ(elemAsDouble(hvVal, 1), 0.5);
    EXPECT_DOUBLE_EQ(elemAsDouble(hvVal, 2), 1.0);
}

TEST_F(LangIntegrationTest, FmcCompatibilityFixes) {
    {
        auto eng = numkit::test_support::makeTestEngine();

        // 1. Elementwise CHAR == CHAR comparison (e.g. dec2bin(0:3, 2) == '1') + switch char match
        Value charCmp = eng->eval("B = dec2bin(0:3, 2) == '1'; [size(B), sum(B(:))]");
        EXPECT_DOUBLE_EQ(elemAsDouble(charCmp, 0), 4.0);
        EXPECT_DOUBLE_EQ(elemAsDouble(charCmp, 1), 2.0);
        EXPECT_DOUBLE_EQ(elemAsDouble(charCmp, 2), 4.0);

        Value swRes = eng->eval(
            "mode_str = 'linear'; "
            "switch mode_str "
            "  case 'nearest', out = 1; "
            "  case {'linear', 'cubic'}, out = 2; "
            "  otherwise, out = 3; "
            "end; out");
        EXPECT_DOUBLE_EQ(swRes.toScalar(), 2.0);

        // 2. Logical indexing orientation: Kx1 for matrices/3D, 1xK for row vectors; empty in-place op
        Value matMask = eng->eval("A = [1 5; 2 6; 7 3]; v = A(A > 4); size(v)");
        EXPECT_DOUBLE_EQ(elemAsDouble(matMask, 0), 3.0);
        EXPECT_DOUBLE_EQ(elemAsDouble(matMask, 1), 1.0);

        Value rowMask = eng->eval("r = [1 5 2 6 7]; vr = r(r > 4); size(vr)");
        EXPECT_DOUBLE_EQ(elemAsDouble(rowMask, 0), 1.0);
        EXPECT_DOUBLE_EQ(elemAsDouble(rowMask, 1), 3.0);

        Value emptyInPlace = eng->eval(
            "A = [1 2; 3 4]; m = A > 10; v = A(m); w = A(m); v = v + w .* 2; size(v)");
        EXPECT_DOUBLE_EQ(elemAsDouble(emptyInPlace, 0), 0.0);
        EXPECT_DOUBLE_EQ(elemAsDouble(emptyInPlace, 1), 1.0);
    }
}

TEST_F(LangIntegrationTest, SystemRespectsSessionCdAndDualEngineIsolation) {
    auto hostBefore = keel::fs_current_dir();
    ASSERT_TRUE(hostBefore.is_ok());

    auto tmpRes = keel::fs_create_temp_dir("nk_sys_iso_");
    ASSERT_TRUE(tmpRes.is_ok());
    const keel::String root = keel::path_normalize(tmpRes.value().as_ref());
    const keel::String dirA = keel::path_normalize(keel::path_join(root.as_ref(), "dirA").as_ref());
    const keel::String dirB = keel::path_normalize(keel::path_join(root.as_ref(), "dirB").as_ref());
    ASSERT_TRUE(keel::fs_create_dirs(dirA.as_ref()).is_ok());
    ASSERT_TRUE(keel::fs_create_dirs(dirB.as_ref()).is_ok());

#ifdef _WIN32
    const keel::String helperA = keel::path_join(dirA.as_ref(), "nk_probe.cmd");
    const keel::String helperB = keel::path_join(dirB.as_ref(), "nk_probe.cmd");
    ASSERT_TRUE(keel::fs_write_text(helperA.as_ref(), "@echo off\r\necho A_%NK_ISO_TAG%\r\n").is_ok());
    ASSERT_TRUE(keel::fs_write_text(helperB.as_ref(), "@echo off\r\necho B_%NK_ISO_TAG%\r\n").is_ok());
    const char *runProbe = "nk_probe.cmd";
#else
    const keel::String helperA = keel::path_join(dirA.as_ref(), "nk_probe.sh");
    const keel::String helperB = keel::path_join(dirB.as_ref(), "nk_probe.sh");
    ASSERT_TRUE(keel::fs_write_text(helperA.as_ref(), "#!/bin/sh\necho \"A_$NK_ISO_TAG\"\n").is_ok());
    ASSERT_TRUE(keel::fs_write_text(helperB.as_ref(), "#!/bin/sh\necho \"B_$NK_ISO_TAG\"\n").is_ok());
    const char *runProbe = "sh nk_probe.sh";
#endif

    auto engA = numkit::test_support::makeTestEngine();
    auto engB = numkit::test_support::makeTestEngine();
    engA->eval(keel::format("cd('{}'); setenv('NK_ISO_TAG', 'ONE');", dirA));
    engB->eval(keel::format("cd('{}'); setenv('NK_ISO_TAG', 'TWO');", dirB));

    engA->eval(keel::format("[st, out] = system('{}');", runProbe));
    EXPECT_DOUBLE_EQ(engA->getVariable("st")->toScalar(), 0.0);
    EXPECT_TRUE(engA->getVariable("out")->toString().contains("A_ONE"))
        << engA->getVariable("out")->toString().c_str();

    engB->eval(keel::format("[st, out] = system('{}');", runProbe));
    EXPECT_DOUBLE_EQ(engB->getVariable("st")->toScalar(), 0.0);
    EXPECT_TRUE(engB->getVariable("out")->toString().contains("B_TWO"))
        << engB->getVariable("out")->toString().c_str();

    auto hostAfter = keel::fs_current_dir();
    ASSERT_TRUE(hostAfter.is_ok());
    EXPECT_EQ(keel::path_normalize(hostAfter.value().as_ref()),
              keel::path_normalize(hostBefore.value().as_ref()));

    keel::discard(keel::fs_remove_all(root.as_ref()));
}

TEST_F(LangIntegrationTest, NestedScriptEarlyReturnDoesNotStopCallerScript) {
    auto tmpRes = keel::fs_create_temp_dir("nk_nested_ret_");
    ASSERT_TRUE(tmpRes.is_ok());
    const keel::String root = keel::path_normalize(tmpRes.value().as_ref());
    const keel::String innerCatch = keel::path_join(root.as_ref(), "inner_catch.m");
    const keel::String innerTop = keel::path_join(root.as_ref(), "inner_top.m");
    const keel::String outer = keel::path_join(root.as_ref(), "outer.m");

    ASSERT_TRUE(keel::fs_write_text(
        innerCatch.as_ref(),
        "inner_c = 1;\n"
        "try\n"
        "    error('stop_inner');\n"
        "catch ME\n"
        "    inner_c = 2;\n"
        "    return;\n"
        "end\n"
        "inner_c = 99;\n").is_ok());
    ASSERT_TRUE(keel::fs_write_text(
        innerTop.as_ref(),
        "inner_t = 10;\n"
        "return;\n"
        "inner_t = 99;\n").is_ok());
    ASSERT_TRUE(keel::fs_write_text(
        outer.as_ref(),
        "outer_step = 1;\n"
        "inner_catch;\n"
        "outer_step = 2;\n"
        "run('inner_top.m');\n"
        "outer_step = 3;\n").is_ok());

    auto eng = numkit::test_support::makeTestEngine();
    eng->eval(keel::format("addpath('{}'); run('{}');", root, outer));
    EXPECT_DOUBLE_EQ(eng->getVariable("inner_c")->toScalar(), 2.0);
    EXPECT_DOUBLE_EQ(eng->getVariable("inner_t")->toScalar(), 10.0);
    EXPECT_DOUBLE_EQ(eng->getVariable("outer_step")->toScalar(), 3.0);

    keel::discard(keel::fs_remove_all(root.as_ref()));
}



