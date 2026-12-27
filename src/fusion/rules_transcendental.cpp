#include "fusion/rules_bind_complex.hpp"
#include <numkit/value/coercions.hpp>

namespace numkit {
using namespace fusion_detail;
namespace {

// ---- transcendental-affine:  f(<inner>) ---------------------------------
// Always-real f (exp/expm1/sin/cos/tan/tanh/sinh/cosh/atan/asinh) fuse
// unconditionally; complex-promoting f use single-pass try_unary_affine /
// try_unary_shift_div so there is zero scalar pre-scan overhead.

bool transDomainRestricted(keel::vmath::UnaryOp fn) {
    using TF = keel::vmath::UnaryOp;
    switch (fn) {
    case TF::Log:
    case TF::Log2:
    case TF::Log10:
    case TF::Log1p:
    case TF::Acosh:
    case TF::Asin:
    case TF::Acos:
    case TF::Atanh:
        return true;
    default:
        return false;
    }
}

bool execTransAffine(const Value *ops, keel::usize n, Value &out,
                     keel::Allocator *mr, InnerKind kind,
                     keel::vmath::UnaryOp fn) {
    keel::f64 scale = 0.0, offset = 0.0;
    const Value *x = nullptr;
    if (bindInner(ops, n, kind, scale, offset, x)) {
        allocOrStealFused(out, *x, ValueType::DOUBLE, mr);
        if (transDomainRestricted(fn)) {
            if (!keel::vmath::try_unary_affine(fn, x->data<keel::f64>(), scale, offset,
                                               out.dataMut<keel::f64>(), x->numel())) {
                out = Value();
                return false;  // outside real domain -> reference engine complex; per-op handles it
            }
        } else {
            keel::vmath::unary_affine(fn, x->data<keel::f64>(), scale, offset,
                                      out.dataMut<keel::f64>(), x->numel());
        }
        return true;
    }
    {
        keel::f32 fscale = 0.0f, foffset = 0.0f;
        const Value *sx = nullptr;
        if (bindInnerF32(ops, n, kind, fscale, foffset, sx)) {
            allocOrStealFused(out, *sx, ValueType::SINGLE, mr);
            if (transDomainRestricted(fn)) {
                if (!keel::vmath::try_unary_affine(fn, sx->data<keel::f32>(), fscale, foffset,
                                                   out.dataMut<keel::f32>(), sx->numel())) {
                    out = Value();
                    return false;
                }
            } else {
                keel::vmath::unary_affine(fn, sx->data<keel::f32>(), fscale, foffset,
                                          out.dataMut<keel::f32>(), sx->numel());
            }
            return true;
        }
    }
    auto tryCxTransAffine = [&]<class C>(C) -> bool {
        constexpr ValueType cxVt = keel::IsSame<C, keel::c32> ? ValueType::COMPLEX_SINGLE : ValueType::COMPLEX;
        C cscale, coffset;
        bool affine = false;
        const Value *cx = nullptr;
        if (bindInnerCxT<C>(ops, n, kind, cscale, coffset, affine, cx)) {
            allocOrStealFused(out, *cx, cxVt, mr);
            keel::vmath::fused_trans_affine_cx(cx->data<C>(), cscale, coffset, affine, fn,
                                               out.dataMut<C>(), cx->numel());
            return true;
        }
        return false;
    };
    if (tryCxTransAffine(keel::c64{}) || tryCxTransAffine(keel::c32{}))
        return true;

    // Complex coefficient + real array for exp(cscale * x + coffset): Euler sincos.
    if (fn == keel::vmath::UnaryOp::Exp) {
        auto tryExpCxReal = [&]<class R>(R) -> bool {
            using C = keel::vmath::ComplexOf<R>;
            constexpr ValueType reVt = keel::IsSame<R, keel::f32> ? ValueType::SINGLE : ValueType::DOUBLE;
            constexpr ValueType cxVt = keel::IsSame<R, keel::f32> ? ValueType::COMPLEX_SINGLE : ValueType::COMPLEX;
            auto isRealArr = [&](const Value &v) noexcept -> bool {
                return v.type() == reVt && v.numel() >= kFusionMinElems;
            };
            auto isCoeff = [&](const Value &v, C &cs) noexcept -> bool {
                if (!v.isScalar() || !v.isComplex()) return false;
                if constexpr (keel::IsSame<R, keel::f64>) {
                    if (v.type() != ValueType::COMPLEX) return false;
                    cs = coerce::toComplex(v);
                    return true;
                } else {
                    cs = coerce::toComplexSingle(v);
                    return true;
                }
            };
            C cscale{}, coffset{};
            const Value *rx = nullptr;
            auto bindProd = [&](const Value &c0, const Value &c1) noexcept -> bool {
                if (isRealArr(c1) && isCoeff(c0, cscale)) { rx = &c1; return true; }
                if (isRealArr(c0) && isCoeff(c1, cscale)) { rx = &c0; return true; }
                return false;
            };
            bool ok = false;
            if (kind == InnerKind::Product && n == 2 && bindProd(ops[0], ops[1])) {
                coffset = C{};
                ok = true;
            } else if ((kind == InnerKind::ProductAdd || kind == InnerKind::ProductSub) && n == 3) {
                C off{};
                if (asCxScalarT<C>(ops[2], off) && bindProd(ops[0], ops[1])) {
                    coffset = (kind == InnerKind::ProductSub) ? -off : off;
                    ok = true;
                }
            }
            if (!ok) return false;
            allocOrStealFused(out, *rx, cxVt, mr);
            keel::vmath::fused_exp_complex_affine_real<R>(
                rx->data<R>(), cscale, coffset, out.dataMut<C>(), rx->numel());
            return true;
        };
        if (tryExpCxReal(keel::f64{}) || tryExpCxReal(keel::f32{}))
            return true;
    }
    return false;
}

// f((x-sub)/div) for a transcendental f.
bool execTransDiv(const Value *ops, keel::usize n, Value &out,
                  keel::Allocator *mr, keel::vmath::UnaryOp fn) {
    keel::f64 sub = 0.0, div = 0.0;
    const Value *x = nullptr;
    if (bindDivInner(ops, n, sub, div, x)) {
        allocOrStealFused(out, *x, ValueType::DOUBLE, mr);
        if (transDomainRestricted(fn)) {
            if (!keel::vmath::try_unary_shift_div(fn, x->data<keel::f64>(), sub, div,
                                                  out.dataMut<keel::f64>(), x->numel())) {
                out = Value();
                return false;
            }
        } else {
            keel::vmath::unary_shift_div(fn, x->data<keel::f64>(), sub, div, out.dataMut<keel::f64>(),
                                         x->numel());
        }
        return true;
    }
    {
        keel::f32 fsub = 0.0f, fdiv = 0.0f;
        const Value *sx = nullptr;
        if (bindDivInnerF32(ops, n, fsub, fdiv, sx)) {
            allocOrStealFused(out, *sx, ValueType::SINGLE, mr);
            if (transDomainRestricted(fn)) {
                if (!keel::vmath::try_unary_shift_div(fn, sx->data<keel::f32>(), fsub, fdiv,
                                                      out.dataMut<keel::f32>(), sx->numel())) {
                    out = Value();
                    return false;
                }
            } else {
                keel::vmath::unary_shift_div(fn, sx->data<keel::f32>(), fsub, fdiv,
                                             out.dataMut<keel::f32>(), sx->numel());
            }
            return true;
        }
    }
    auto tryCxTransDiv = [&]<class C>(C) -> bool {
        constexpr ValueType cxVt = keel::IsSame<C, keel::c32> ? ValueType::COMPLEX_SINGLE : ValueType::COMPLEX;
        C csub, cdiv;
        const Value *cx = nullptr;
        if (bindDivInnerCxT<C>(ops, n, csub, cdiv, cx)) {
            allocOrStealFused(out, *cx, cxVt, mr);
            keel::vmath::fused_trans_shift_div_cx(cx->data<C>(), csub, cdiv, fn,
                                                  out.dataMut<C>(), cx->numel());
            return true;
        }
        return false;
    };
    return tryCxTransDiv(keel::c64{}) || tryCxTransDiv(keel::c32{});
}

// ---- abs(X).^2 and sum(abs(X).^2, dim) -----------------------------------

keel::Optional<keel::Array<const ASTNode *>> matchAbsSq(const ASTNode *node) {
    const ASTNode *base = asSquare(node);
    if (!base) return keel::kNullOpt;
    const ASTNode *arg = unaryCallArg(base, "abs");
    if (!arg || !isPureFusableExpr(arg)) return keel::kNullOpt;
    return keel::Array<const ASTNode *>{arg};
}

bool execAbsSq(const Value *ops, keel::usize n, Value &out, keel::Allocator *mr) {
    if (n != 1) return false;
    const Value &x = ops[0];
    if (x.isEmpty() || x.isScalar()) return false;
    if (x.type() == ValueType::COMPLEX_SINGLE) {
        allocOrStealFused(out, x, ValueType::SINGLE, mr);
        keel::vmath::fused_abs_sq_cx(x.data<keel::c32>(), out.dataMut<keel::f32>(), x.numel());
        return true;
    }
    if (x.type() == ValueType::COMPLEX) {
        allocOrStealFused(out, x, ValueType::DOUBLE, mr);
        keel::vmath::fused_abs_sq_cx(x.data<keel::c64>(), out.dataMut<keel::f64>(), x.numel());
        return true;
    }
    if (x.type() == ValueType::DOUBLE && x.numel() >= 16) {
        allocOrStealFused(out, x, ValueType::DOUBLE, mr);
        keel::vmath::fused_abs_sq_real(x.data<keel::f64>(), out.dataMut<keel::f64>(), x.numel());
        return true;
    }
    if (x.type() == ValueType::SINGLE && x.numel() >= 16) {
        allocOrStealFused(out, x, ValueType::SINGLE, mr);
        keel::vmath::mag_sqr<keel::f32>(x.data<keel::f32>(), out.dataMut<keel::f32>(), x.numel());
        return true;
    }
    return false;
}

keel::Optional<keel::Array<const ASTNode *>> matchAbsSqSumDim(const ASTNode *node) {
    const ASTNode *sumCallee = calleeName(node);
    if (!sumCallee || sumCallee->strValue != "sum") return keel::kNullOpt;
    if (node->children.size() != 2 && node->children.size() != 3)
        return keel::kNullOpt;
    const ASTNode *base = asSquare(node->children[1].get());
    if (!base) return keel::kNullOpt;
    const ASTNode *arg = unaryCallArg(base, "abs");
    if (!arg || !isPureScalarOrFusableSubexpr(arg)) return keel::kNullOpt;
    if (node->children.size() == 3) {
        const ASTNode *dimNode = node->children[2].get();
        if (!isPureLeaf(dimNode)) return keel::kNullOpt;
        return keel::Array<const ASTNode *>{arg, dimNode};
    }
    return keel::Array<const ASTNode *>{arg};
}

bool execAbsSqSumDim(const Value *ops, keel::usize n, Value &out, keel::Allocator *mr) {
    if (n != 1 && n != 2) return false;
    const Value &x = ops[0];
    if (x.isEmpty() || x.type() == ValueType::COMPLEX_SINGLE || x.dims().is3D() || x.dims().ndim() != 2)
        return false;
    if (!x.isComplex() && x.type() != ValueType::DOUBLE)
        return false;
    if (x.numel() < kFusionMinElems)
        return false;

    const keel::usize R = x.dims().rows();
    const keel::usize C = x.dims().cols();
    keel::i32 dim = 1;
    if (n == 2) {
        if (!isRealDoubleScalar(ops[1])) return false;
        const keel::f64 dv = ops[1].toScalar();
        if (dv == 1.0) dim = 1;
        else if (dv == 2.0) dim = 2;
        else return false;
    } else {
        dim = (R > 1u) ? 1 : ((C > 1u) ? 2 : 1);
    }

    if (x.isComplex()) {
        if (dim == 1) {
            if (C == 1u) {
                keel::f64 s = 0.0;
                keel::vmath::fused_real_dot_conj_dim1(x.data<keel::c64>(), x.data<keel::c64>(), &s, R, 1u);
                out = Value::scalar(s, mr);
            } else {
                out = Value::matrixUninit(1u, C, ValueType::DOUBLE, mr);
                keel::vmath::fused_real_dot_conj_dim1(x.data<keel::c64>(), x.data<keel::c64>(), out.dataMut<keel::f64>(), R, C);
            }
            return true;
        }
        if (R == 1u) {
            keel::f64 s = 0.0;
            keel::vmath::fused_real_dot_conj_dim2(x.data<keel::c64>(), x.data<keel::c64>(), &s, 1u, C);
            out = Value::scalar(s, mr);
        } else {
            out = Value::matrixUninit(R, 1u, ValueType::DOUBLE, mr);
            keel::vmath::fused_real_dot_conj_dim2(x.data<keel::c64>(), x.data<keel::c64>(), out.dataMut<keel::f64>(), R, C);
        }
        return true;
    }

    if (dim == 1) {
        if (C == 1u) {
            keel::f64 s = 0.0;
            keel::vmath::fused_mul_sum_dim1(x.data<keel::f64>(), x.data<keel::f64>(), &s, R, 1u);
            out = Value::scalar(s, mr);
        } else {
            out = Value::matrixUninit(1u, C, ValueType::DOUBLE, mr);
            keel::vmath::fused_mul_sum_dim1(x.data<keel::f64>(), x.data<keel::f64>(), out.dataMut<keel::f64>(), R, C);
        }
        return true;
    }
    if (R == 1u) {
        keel::f64 s = 0.0;
        keel::vmath::fused_mul_sum_dim2(x.data<keel::f64>(), x.data<keel::f64>(), &s, 1u, C);
        out = Value::scalar(s, mr);
    } else {
        out = Value::matrixUninit(R, 1u, ValueType::DOUBLE, mr);
        keel::vmath::fused_mul_sum_dim2(x.data<keel::f64>(), x.data<keel::f64>(), out.dataMut<keel::f64>(), R, C);
    }
    return true;
}

} // namespace

void registerFusionRulesTranscendental(Engine &engine) {
    using TF = keel::vmath::UnaryOp;
    auto addTransAffine = [&engine](keel::StringRef name, keel::StringRef fname, TF fn) {
        for (InnerKind kind : kAllInnerKinds) {
            FusionRule r;
            r.name  = name;
            r.match = [fname, kind](const ASTNode *node)
                      -> keel::Optional<keel::Array<const ASTNode *>> {
                const ASTNode *arg = unaryCallArg(node, fname);
                if (!arg) return keel::kNullOpt;
                return matchInner(arg, kind);
            };
            r.execute = [kind, fn](const Value *ops, keel::usize n, Value &out,
                                   keel::Allocator *mr) {
                return execTransAffine(ops, n, out, mr, kind, fn);
            };
            addNarrowing(engine, keel::move(r));
        }
    };
    addTransAffine("exp_affine",   "exp",   TF::Exp);
    addTransAffine("expm1_affine", "expm1", TF::Expm1);
    addTransAffine("log_affine",   "log",   TF::Log);
    addTransAffine("log2_affine",  "log2",  TF::Log2);
    addTransAffine("log10_affine", "log10", TF::Log10);
    addTransAffine("sin_affine",   "sin",   TF::Sin);
    addTransAffine("cos_affine",   "cos",   TF::Cos);
    addTransAffine("tanh_affine",  "tanh",  TF::Tanh);
    addTransAffine("sinh_affine",  "sinh",  TF::Sinh);
    addTransAffine("atan_affine",  "atan",  TF::Atan);
    addTransAffine("asinh_affine", "asinh", TF::Asinh);
    addTransAffine("asin_affine",  "asin",  TF::Asin);
    addTransAffine("acos_affine",  "acos",  TF::Acos);
    addTransAffine("acosh_affine", "acosh", TF::Acosh);
    addTransAffine("atanh_affine", "atanh", TF::Atanh);
    addTransAffine("log1p_affine", "log1p", TF::Log1p);
    addTransAffine("cosh_affine",  "cosh",  TF::Cosh);
    addTransAffine("tan_affine",   "tan",   TF::Tan);

    auto addTransDiv = [&engine](keel::StringRef name, keel::StringRef fname, TF fn) {
        FusionRule r;
        r.name  = name;
        r.match = [fname](const ASTNode *node)
                  -> keel::Optional<keel::Array<const ASTNode *>> {
            const ASTNode *arg = unaryCallArg(node, fname);
            if (!arg) return keel::kNullOpt;
            return matchDivArg(arg);
        };
        r.execute = [fn](const Value *ops, keel::usize n, Value &out,
                         keel::Allocator *mr) {
            return execTransDiv(ops, n, out, mr, fn);
        };
        addNarrowing(engine, keel::move(r));
    };
    addTransDiv("exp_div",   "exp",   TF::Exp);
    addTransDiv("expm1_div", "expm1", TF::Expm1);
    addTransDiv("log_div",   "log",   TF::Log);
    addTransDiv("log2_div",  "log2",  TF::Log2);
    addTransDiv("log10_div", "log10", TF::Log10);
    addTransDiv("sin_div",   "sin",   TF::Sin);
    addTransDiv("cos_div",   "cos",   TF::Cos);
    addTransDiv("tanh_div",  "tanh",  TF::Tanh);
    addTransDiv("sinh_div",  "sinh",  TF::Sinh);
    addTransDiv("atan_div",  "atan",  TF::Atan);
    addTransDiv("asinh_div", "asinh", TF::Asinh);
    addTransDiv("asin_div",  "asin",  TF::Asin);
    addTransDiv("acos_div",  "acos",  TF::Acos);
    addTransDiv("acosh_div", "acosh", TF::Acosh);
    addTransDiv("atanh_div", "atanh", TF::Atanh);
    addTransDiv("log1p_div", "log1p", TF::Log1p);
    addTransDiv("cosh_div",  "cosh",  TF::Cosh);
    addTransDiv("tan_div",   "tan",   TF::Tan);

    {
        FusionRule absSqSumDim;
        absSqSumDim.name = "abs_sq_sum_dim";
        absSqSumDim.match = matchAbsSqSumDim;
        absSqSumDim.execute = execAbsSqSumDim;
        numkit::m_lang::addFusionRule(engine, keel::move(absSqSumDim));
    }
    {
        FusionRule absSq;
        absSq.name = "abs_sq";
        absSq.match = matchAbsSq;
        absSq.execute = execAbsSq;
        numkit::m_lang::addFusionRule(engine, keel::move(absSq));
    }
}

} // namespace numkit
