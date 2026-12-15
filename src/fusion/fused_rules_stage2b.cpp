#include "fusion/fused_rules_shared.hpp"
#include <numkit/value/coercions.hpp>

namespace numkit {
using namespace fusion_detail;
void registerFusionRulesStage2a(Engine &engine);
namespace {

// ---- Euler exp(A * B) / exp(A .* B) & mul_conj (A .* conj(B)) -------------

keel::Optional<keel::Array<const ASTNode *>> matchEulerExpProd(const ASTNode *node, bool isStar) {
    const ASTNode *arg = unaryCallArg(node, "exp");
    if (!arg || asPureProduct(arg) != nullptr)
        return keel::kNullOpt;
    const ASTNode *prod = asBinOp(arg, isStar ? "*" : ".*");
    if (!prod) return keel::kNullOpt;
    const ASTNode *lhs = prod->children[0].get();
    const ASTNode *rhs = prod->children[1].get();
    if (!isPureScalarOrFusableSubexpr(lhs) || !isPureScalarOrFusableSubexpr(rhs))
        return keel::kNullOpt;
    return keel::Array<const ASTNode *>{lhs, rhs};
}

bool execEulerExpProd(const Value *ops, keel::usize n, Value &out,
                      keel::Allocator *mr, bool isStar) {
    if (n != 2) return false;
    const Value &A = ops[0], &B = ops[1];
    if (A.isEmpty() || B.isEmpty())
        return false;

    auto runScalarTimesArray = [&](const Value &sc, const Value &arr) -> bool {
        if (arr.numel() < kFusionMinElems) return false;
        if (arr.type() == ValueType::DOUBLE) {
            if (sc.type() != ValueType::COMPLEX) return false;
            allocOrStealFused(out, arr, ValueType::COMPLEX, mr);
            keel::vmath::fused_exp_complex_affine_real<keel::f64>(
                arr.data<keel::f64>(), coerce::toComplex(sc), keel::c64{}, out.dataMut<keel::c64>(), arr.numel());
            return true;
        }
        if (arr.type() == ValueType::SINGLE) {
            if (!sc.isComplex()) return false;
            allocOrStealFused(out, arr, ValueType::COMPLEX_SINGLE, mr);
            keel::vmath::fused_exp_complex_affine_real<keel::f32>(
                arr.data<keel::f32>(), coerce::toComplexSingle(sc), keel::c32{}, out.dataMut<keel::c32>(), arr.numel());
            return true;
        }
        if (arr.type() == ValueType::COMPLEX) {
            keel::c64 csc{};
            if (!asComplexScalar(sc, csc)) return false;
            allocOrStealFused(out, arr, ValueType::COMPLEX, mr);
            keel::vmath::fused_trans_affine_cx(
                arr.data<keel::c64>(), csc, keel::c64{}, /*affine=*/true,
                keel::vmath::UnaryOp::Exp, out.dataMut<keel::c64>(), arr.numel());
            return true;
        }
        if (arr.type() == ValueType::COMPLEX_SINGLE) {
            keel::c32 csc{};
            if (!asComplexSingleScalar(sc, csc)) return false;
            allocOrStealFused(out, arr, ValueType::COMPLEX_SINGLE, mr);
            keel::vmath::fused_trans_affine_cx(
                arr.data<keel::c32>(), csc, keel::c32{}, /*affine=*/true,
                keel::vmath::UnaryOp::Exp, out.dataMut<keel::c32>(), arr.numel());
            return true;
        }
        return false;
    };

    if (A.isScalar() && (A.isComplex() || A.type() == ValueType::DOUBLE || A.type() == ValueType::SINGLE)
        && (B.isComplex() || A.isComplex()))
        if (runScalarTimesArray(A, B)) return true;
    if (B.isScalar() && (B.isComplex() || B.type() == ValueType::DOUBLE || B.type() == ValueType::SINGLE)
        && (A.isComplex() || B.isComplex()))
        if (runScalarTimesArray(B, A)) return true;

    // Outer product `[M x 1]` * `[1 x N]`
    if (A.dims().ndim() <= 2 && B.dims().ndim() <= 2
        && A.dims().rows() > 1u && A.dims().cols() == 1u
        && B.dims().rows() == 1u && B.dims().cols() > 1u
        && (A.isComplex() || B.isComplex())) {
        const keel::usize M = A.dims().rows();
        const keel::usize N = B.dims().cols();
        if (M * N < kFusionMinElems) return false;

        auto runOuter = [&]<class C>(C) -> bool {
            using R = keel::vmath::RealOf<C>;
            constexpr ValueType cxVt = keel::IsSame<C, keel::c32> ? ValueType::COMPLEX_SINGLE : ValueType::COMPLEX;
            constexpr ValueType reVt = keel::IsSame<C, keel::c32> ? ValueType::SINGLE : ValueType::DOUBLE;
            const bool aOk = (A.type() == cxVt || A.type() == reVt);
            const bool bOk = (B.type() == cxVt || B.type() == reVt);
            if (!aOk || !bOk) return false;
            if (A.type() != cxVt && B.type() != cxVt) return false;

            if (vm::isHeapType(out, cxVt)
                && vm::heapRefCount(out) == 1 && out.dims().ndim() == 2
                && out.dims().rows() == M && out.dims().cols() == N
                && out.rawData() != A.rawData() && out.rawData() != B.rawData()) {
                // reuse out
            } else {
                out = Value::matrixUninit(M, N, cxVt, mr);
            }
            const C *ac = (A.type() == cxVt) ? A.data<C>() : nullptr;
            const R *ar = (A.type() == reVt) ? A.data<R>() : nullptr;
            const C *bc = (B.type() == cxVt) ? B.data<C>() : nullptr;
            const R *br = (B.type() == reVt) ? B.data<R>() : nullptr;
            keel::vmath::fused_exp_outer_prod_2d<C>(ac, ar, bc, br, out.dataMut<C>(), M, N);
            return true;
        };

        if (runOuter(keel::c64{}) || runOuter(keel::c32{}))
            return true;
    }

    keel::unused(isStar);
    return false;
}

// Match `A .* conj(B)` (`conjRhs = true`) or `conj(A) .* B` (`conjRhs = false`).
keel::Optional<keel::Array<const ASTNode *>> matchMulConj(const ASTNode *node, bool conjRhs) {
    const ASTNode *prod = asBinOp(node, ".*");
    if (!prod) return keel::kNullOpt;
    const ASTNode *lhs = prod->children[0].get();
    const ASTNode *rhs = prod->children[1].get();
    if (conjRhs) {
        const ASTNode *cb = unaryCallArg(rhs, "conj");
        if (!cb || !isPureScalarOrFusableSubexpr(lhs) || !isPureScalarOrFusableSubexpr(cb))
            return keel::kNullOpt;
        return keel::Array<const ASTNode *>{lhs, cb};
    }
    if (unaryCallArg(rhs, "conj") != nullptr)
        return keel::kNullOpt;
    const ASTNode *ca = unaryCallArg(lhs, "conj");
    if (!ca || !isPureScalarOrFusableSubexpr(ca) || !isPureScalarOrFusableSubexpr(rhs))
        return keel::kNullOpt;
    return keel::Array<const ASTNode *>{rhs, ca};
}

// `ops = [U, V]` computing `U .* conj(V)` without allocating `conj(V)`.
bool execMulConj(const Value *ops, keel::usize n, Value &out, keel::Allocator *mr) {
    if (n != 2) return false;
    const Value &U = ops[0], &V = ops[1];
    if (!V.isComplex() || U.isEmpty() || V.isEmpty())
        return false;

    auto runMulConj = [&]<class C>(C) -> bool {
        using R = keel::vmath::RealOf<C>;
        constexpr ValueType cxVt = keel::IsSame<C, keel::c32> ? ValueType::COMPLEX_SINGLE : ValueType::COMPLEX;
        constexpr ValueType reVt = keel::IsSame<C, keel::c32> ? ValueType::SINGLE : ValueType::DOUBLE;
        if (V.type() != cxVt) return false;

        if (U.type() == cxVt && U.dims() == V.dims() && U.numel() >= kFusionMinElems) {
            const C *pu = U.data<C>();
            const C *pv = V.data<C>();
            const keel::usize len = U.numel();
            if (pu == pv) {
                allocOrStealFused(out, U, reVt, mr);
                keel::vmath::fused_abs_sq_cx(pu, out.dataMut<R>(), len);
                return true;
            }
            allocOrStealFused(out, U, cxVt, mr, &V);
            keel::vmath::fused_mul_conj_2d<C>(
                pu, nullptr, len, 1u, pv, len, 1u, false, out.dataMut<C>(), len, 1u);
            return true;
        }

        const keel::usize M = V.dims().rows();
        if (M >= 16u && V.dims().ndim() <= 2 && V.dims().cols() == 1u
            && U.dims().dim(0) == M && U.numel() >= kFusionMinElems
            && (U.type() == cxVt || U.type() == reVt)) {
            const keel::usize numCols = U.numel() / M;
            allocOrStealFused(out, U, cxVt, mr, &V);
            const C *uCx = (U.type() == cxVt) ? U.data<C>() : nullptr;
            const R *uRe = (U.type() == reVt) ? U.data<R>() : nullptr;
            keel::vmath::fused_mul_conj_2d<C>(
                uCx, uRe, M, numCols, V.data<C>(), M, 1u, false, out.dataMut<C>(), M, numCols);
            return true;
        }
        return false;
    };

    return runMulConj(keel::c64{}) || runMulConj(keel::c32{});
}

// Match real(sum(conj(A) .* B, dim)) or real(sum(A .* conj(B), dim)) (optional dim).
keel::Optional<keel::Array<const ASTNode *>> matchRealSumConjMul(const ASTNode *node) {
    const ASTNode *sumNode = unaryCallArg(node, "real");
    if (!sumNode) return keel::kNullOpt;
    const ASTNode *sumCallee = calleeName(sumNode);
    if (!sumCallee || sumCallee->strValue != "sum") return keel::kNullOpt;
    if (sumNode->children.size() != 2 && sumNode->children.size() != 3)
        return keel::kNullOpt;
    const ASTNode *prod = asBinOp(sumNode->children[1].get(), ".*");
    if (!prod) return keel::kNullOpt;
    const ASTNode *lhs = prod->children[0].get();
    const ASTNode *rhs = prod->children[1].get();
    const ASTNode *aNode = nullptr;
    const ASTNode *bNode = nullptr;
    if (const ASTNode *ca = unaryCallArg(lhs, "conj")) {
        aNode = ca;
        bNode = rhs;
    } else if (const ASTNode *cb = unaryCallArg(rhs, "conj")) {
        aNode = lhs;
        bNode = cb;
    } else {
        return keel::kNullOpt;
    }
    if (!isPureFusableExpr(aNode) || !isPureFusableExpr(bNode))
        return keel::kNullOpt;
    if (sumNode->children.size() == 3) {
        const ASTNode *dimNode = sumNode->children[2].get();
        if (!isPureLeaf(dimNode)) return keel::kNullOpt;
        return keel::Array<const ASTNode *>{aNode, bNode, dimNode};
    }
    return keel::Array<const ASTNode *>{aNode, bNode};
}

bool execRealSumConjMul(const Value *ops, keel::usize n, Value &out, keel::Allocator *mr) {
    if (n != 2 && n != 3) return false;
    const Value &a = ops[0];
    const Value &b = ops[1];
    if (a.isEmpty() || b.isEmpty() || a.dims() != b.dims()) return false;
    if (a.dims().is3D() || a.dims().ndim() != 2) return false;
    if (a.type() == ValueType::COMPLEX_SINGLE || b.type() == ValueType::COMPLEX_SINGLE) return false;

    const keel::usize R = a.dims().rows();
    const keel::usize C = a.dims().cols();
    keel::i32 dim = 1;
    if (n == 3) {
        if (!isRealDoubleScalar(ops[2])) return false;
        const keel::f64 dv = ops[2].toScalar();
        if (dv == 1.0) dim = 1;
        else if (dv == 2.0) dim = 2;
        else return false;
    } else {
        dim = (R > 1) ? 1 : ((C > 1) ? 2 : 1);
    }

    if (a.isComplex() && b.isComplex()) {
        if (dim == 1) {
            if (C == 1) {
                keel::f64 s = 0.0;
                keel::vmath::fused_real_dot_conj_dim1(a.data<keel::c64>(), b.data<keel::c64>(), &s, R, 1);
                out = Value::scalar(s, mr);
            } else {
                out = Value::matrixUninit(1, C, ValueType::DOUBLE, mr);
                keel::vmath::fused_real_dot_conj_dim1(a.data<keel::c64>(), b.data<keel::c64>(), out.dataMut<keel::f64>(), R, C);
            }
            return true;
        }
        if (R == 1) {
            keel::f64 s = 0.0;
            keel::vmath::fused_real_dot_conj_dim2(a.data<keel::c64>(), b.data<keel::c64>(), &s, 1, C);
            out = Value::scalar(s, mr);
        } else {
            out = Value::matrixUninit(R, 1, ValueType::DOUBLE, mr);
            keel::vmath::fused_real_dot_conj_dim2(a.data<keel::c64>(), b.data<keel::c64>(), out.dataMut<keel::f64>(), R, C);
        }
        return true;
    }

    if (a.type() == ValueType::DOUBLE && b.type() == ValueType::DOUBLE && dim == 1) {
        if (C == 1) {
            keel::f64 s = 0.0;
            keel::vmath::fused_real_dot_dim1(a.data<keel::f64>(), b.data<keel::f64>(), &s, R, 1);
            out = Value::scalar(s, mr);
        } else {
            out = Value::matrixUninit(1, C, ValueType::DOUBLE, mr);
            keel::vmath::fused_real_dot_dim1(a.data<keel::f64>(), b.data<keel::f64>(), out.dataMut<keel::f64>(), R, C);
        }
        return true;
    }
    return false;
}

} // namespace

void registerFusionRulesStage2(Engine &engine) {
    registerFusionRulesStage2a(engine);

    {
        FusionRule complexZeros;
        complexZeros.name = "complex_zeros";
        complexZeros.match = [](const ASTNode *node) -> keel::Optional<keel::Array<const ASTNode *>> {
            const ASTNode *zArg = unaryCallArg(node, "complex");
            if (!zArg) return keel::kNullOpt;
            const ASTNode *zFn = calleeName(zArg);
            if (!zFn || zFn->strValue != "zeros" || zArg->children.size() < 2)
                return keel::kNullOpt;
            keel::Array<const ASTNode *> ops;
            for (keel::usize k = 1u; k < zArg->children.size(); ++k) {
                const ASTNode *ak = zArg->children[k].get();
                if (!isPureScalarOrFusableSubexpr(ak))
                    return keel::kNullOpt;
                ops.push_back(ak);
            }
            return ops;
        };
        complexZeros.execute = [](const Value *ops, keel::usize n, Value &out, keel::Allocator *mr) -> bool {
            if (n == 0u || n > Dims::kMaxRank) return false;
            keel::usize dimBuf[Dims::kMaxRank]{};
            keel::i32 nd = 0;
            auto parseDim = [](keel::f64 dv, keel::usize &dOut) noexcept -> bool {
                if (!keel::is_finite(dv) || dv != keel::floor(dv)) return false;
                dOut = (dv <= 0.0) ? 0u : keel::as<keel::usize>(dv);
                return true;
            };
            if (n == 1u) {
                const Value &a0 = ops[0];
                if (a0.isText()) return false;
                if (a0.isScalar() && a0.type() == ValueType::DOUBLE && !a0.isComplex()) {
                    keel::usize d = 0u;
                    if (!parseDim(a0.toScalar(), d)) return false;
                    dimBuf[0] = d; dimBuf[1] = d; nd = 2;
                } else if (a0.type() == ValueType::DOUBLE && !a0.isComplex()
                           && a0.dims().isVector() && a0.numel() >= 2u && a0.numel() <= Dims::kMaxRank) {
                    nd = keel::as<keel::i32>(a0.numel());
                    const keel::f64 *dp = a0.data<keel::f64>();
                    for (keel::i32 i = 0; i < nd; ++i)
                        if (!parseDim(dp[i], dimBuf[i])) return false;
                } else {
                    return false;
                }
            } else {
                nd = keel::as<keel::i32>(n);
                for (keel::i32 i = 0; i < nd; ++i) {
                    if (!isRealDoubleScalar(ops[i])) return false;
                    if (!parseDim(ops[i].toScalar(), dimBuf[i])) return false;
                }
            }
            const Dims targetD(dimBuf, nd);
            if (targetD.numel() == 1u && targetD.ndim() <= 2) {
                out = Value::complexScalar(0.0, 0.0, mr);
                return true;
            }
            if (vm::isHeapType(out, ValueType::COMPLEX)
                && vm::heapRefCount(out) == 1 && out.dims() == targetD) {
                keel::mem_zero(out.dataMut<keel::c64>(), targetD.numel() * sizeof(keel::c64));
                return true;
            }
            out = numkit::createForDimsUninit(targetD, ValueType::COMPLEX, mr);
            if (targetD.numel() > 0u)
                keel::mem_zero(out.dataMut<keel::c64>(), targetD.numel() * sizeof(keel::c64));
            return true;
        };
        engine.addFusionRule(keel::move(complexZeros));
    }
    for (bool isSub : {false, true}) {
        FusionRule ewiseBlend;
        ewiseBlend.name = isSub ? "ewise_blend_sub" : "ewise_blend_add";
        ewiseBlend.match = [isSub](const ASTNode *node) -> keel::Optional<keel::Array<const ASTNode *>> {
            const ASTNode *root = asBinOp(node, isSub ? "-" : "+");
            if (!root) return keel::kNullOpt;
            const ASTNode *p1 = asBinOp(root->children[0].get(), ".*");
            const ASTNode *p2 = asBinOp(root->children[1].get(), ".*");
            if (!p1 || !p2) return keel::kNullOpt;
            if (asPureProduct(p1) && asPureProduct(p2))
                return keel::kNullOpt;
            const ASTNode *x1 = p1->children[0].get(), *y1 = p1->children[1].get();
            const ASTNode *x2 = p2->children[0].get(), *y2 = p2->children[1].get();
            if (!isPureScalarOrFusableSubexpr(x1) || !isPureScalarOrFusableSubexpr(y1)
                || !isPureScalarOrFusableSubexpr(x2) || !isPureScalarOrFusableSubexpr(y2))
                return keel::kNullOpt;
            return keel::Array<const ASTNode *>{x1, y1, x2, y2};
        };
        ewiseBlend.execute = [isSub](const Value *ops, keel::usize n, Value &out, keel::Allocator *mr) -> bool {
            if (n != 4u) return false;
            const Value &a0 = ops[0], &b0 = ops[1], &a1 = ops[2], &b1 = ops[3];
            for (keel::usize k = 0u; k < 4u; ++k) {
                if (ops[k].isEmpty()) return false;
                const ValueType vt = ops[k].type();
                if (vt != ValueType::DOUBLE && vt != ValueType::SINGLE
                    && vt != ValueType::COMPLEX && vt != ValueType::COMPLEX_SINGLE)
                    return false;
            }
            const Dims *shape = nullptr;
            for (keel::usize k = 0u; k < 4u; ++k) {
                if (!ops[k].isScalar()) {
                    if (shape && *shape != ops[k].dims()) return false;
                    shape = &ops[k].dims();
                }
            }
            if (!shape || shape->numel() < kFusionMinElems) return false;
            const keel::usize len = shape->numel();
            const bool anyCx = a0.isComplex() || b0.isComplex() || a1.isComplex() || b1.isComplex();
            const bool anySgl = (a0.type() == ValueType::SINGLE || a0.type() == ValueType::COMPLEX_SINGLE)
                             || (b0.type() == ValueType::SINGLE || b0.type() == ValueType::COMPLEX_SINGLE)
                             || (a1.type() == ValueType::SINGLE || a1.type() == ValueType::COMPLEX_SINGLE)
                             || (b1.type() == ValueType::SINGLE || b1.type() == ValueType::COMPLEX_SINGLE);

            if (!anyCx) {
                auto runReal = [&]<class R>(R) -> bool {
                    constexpr ValueType reVt = keel::IsSame<R, keel::f32> ? ValueType::SINGLE : ValueType::DOUBLE;
                    for (keel::usize k = 0u; k < 4u; ++k) {
                        if (!ops[k].isScalar() && ops[k].type() != reVt) return false;
                    }
                    auto readReSc = [](const Value &v) noexcept -> R {
                        return (v.type() == ValueType::SINGLE) ? keel::as<R>(v.data<keel::f32>()[0])
                                                               : keel::as<R>(v.toScalar());
                    };
                    const R s0 = a0.isScalar() ? readReSc(a0) : R{0};
                    const R t0 = b0.isScalar() ? readReSc(b0) : R{0};
                    const R s1 = a1.isScalar() ? readReSc(a1) : R{0};
                    const R t1 = b1.isScalar() ? readReSc(b1) : R{0};
                    const R *pa0 = a0.isScalar() ? nullptr : a0.data<R>();
                    const R *pb0 = b0.isScalar() ? nullptr : b0.data<R>();
                    const R *pa1 = a1.isScalar() ? nullptr : a1.data<R>();
                    const R *pb1 = b1.isScalar() ? nullptr : b1.data<R>();
                    if (!vm::isHeapType(out, reVt) || vm::heapRefCount(out) != 1 || out.dims() != *shape
                        || out.rawData() == pa0 || out.rawData() == pb0
                        || out.rawData() == pa1 || out.rawData() == pb1) {
                        out = numkit::createForDimsUninit(*shape, reVt, mr);
                    }
                    keel::vmath::fused_dot2_real<R>(
                        pa0, s0, pb0, t0, pa1, s1, pb1, t1, isSub, out.dataMut<R>(), len);
                    return true;
                };
                return anySgl ? runReal(keel::f32{}) : runReal(keel::f64{});
            }

            auto runCx = [&]<class C>(C) -> bool {
                using R = keel::vmath::RealOf<C>;
                constexpr ValueType cxVt = keel::IsSame<C, keel::c32> ? ValueType::COMPLEX_SINGLE : ValueType::COMPLEX;
                constexpr ValueType reVt = keel::IsSame<C, keel::c32> ? ValueType::SINGLE : ValueType::DOUBLE;
                for (keel::usize k = 0u; k < 4u; ++k) {
                    if (!ops[k].isScalar() && ops[k].type() != cxVt && ops[k].type() != reVt)
                        return false;
                }
                auto readCx = [](const Value &v) noexcept -> C {
                    if constexpr (keel::IsSame<C, keel::c32>) {
                        if (v.isComplex()) return coerce::toComplexSingle(v);
                        if (v.type() == ValueType::SINGLE) return C(v.data<keel::f32>()[0], 0.0f);
                        return C(keel::as<keel::f32>(v.toScalar()), 0.0f);
                    } else {
                        return v.isComplex() ? coerce::toComplex(v) : C(v.toScalar(), 0.0);
                    }
                };
                const C sc0 = a0.isScalar() ? readCx(a0) : C{};
                const C tc0 = b0.isScalar() ? readCx(b0) : C{};
                const C sc1 = a1.isScalar() ? readCx(a1) : C{};
                const C tc1 = b1.isScalar() ? readCx(b1) : C{};
                const C *ca0 = (!a0.isScalar() && a0.type() == cxVt) ? a0.data<C>() : nullptr;
                const R *ra0 = (!a0.isScalar() && a0.type() == reVt) ? a0.data<R>() : nullptr;
                const C *cb0 = (!b0.isScalar() && b0.type() == cxVt) ? b0.data<C>() : nullptr;
                const R *rb0 = (!b0.isScalar() && b0.type() == reVt) ? b0.data<R>() : nullptr;
                const C *ca1 = (!a1.isScalar() && a1.type() == cxVt) ? a1.data<C>() : nullptr;
                const R *ra1 = (!a1.isScalar() && a1.type() == reVt) ? a1.data<R>() : nullptr;
                const C *cb1 = (!b1.isScalar() && b1.type() == cxVt) ? b1.data<C>() : nullptr;
                const R *rb1 = (!b1.isScalar() && b1.type() == reVt) ? b1.data<R>() : nullptr;

                if (!vm::isHeapType(out, cxVt)
                    || vm::heapRefCount(out) != 1 || out.dims() != *shape
                    || out.rawData() == a0.rawData() || out.rawData() == b0.rawData()
                    || out.rawData() == a1.rawData() || out.rawData() == b1.rawData()) {
                    out = numkit::createForDimsUninit(*shape, cxVt, mr);
                }
                keel::discard(keel::vmath::fused_dot2_mixed_cx<C>(
                    ca0, ra0, sc0, cb0, rb0, tc0,
                    ca1, ra1, sc1, cb1, rb1, tc1,
                    isSub, out.dataMut<C>(), len));
                return true;
            };
            return anySgl ? runCx(keel::c32{}) : runCx(keel::c64{});
        };
        addNarrowing(engine, keel::move(ewiseBlend));
    }
    for (bool isStar : {true, false}) {
        FusionRule eulerExp;
        eulerExp.name = isStar ? "euler_exp_mtimes" : "euler_exp_times";
        eulerExp.match = [isStar](const ASTNode *node) {
            return matchEulerExpProd(node, isStar);
        };
        eulerExp.execute = [isStar](const Value *ops, keel::usize n, Value &out, keel::Allocator *mr) {
            return execEulerExpProd(ops, n, out, mr, isStar);
        };
        addNarrowing(engine, keel::move(eulerExp));
    }
    for (bool conjRhs : {true, false}) {
        FusionRule mulConj;
        mulConj.name = conjRhs ? "mul_conj_rhs" : "mul_conj_lhs";
        mulConj.match = [conjRhs](const ASTNode *node) {
            return matchMulConj(node, conjRhs);
        };
        mulConj.execute = execMulConj;
        addNarrowing(engine, keel::move(mulConj));
    }
    {
        FusionRule realSumConjMul;
        realSumConjMul.name = "real_sum_conj_mul";
        realSumConjMul.match = matchRealSumConjMul;
        realSumConjMul.execute = execRealSumConjMul;
        engine.addFusionRule(keel::move(realSumConjMul));
    }
}

} // namespace numkit
