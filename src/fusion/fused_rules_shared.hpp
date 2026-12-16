#pragma once
// src/fusion/fused_rules_shared.hpp
//
// Concrete element-wise fusion rules (idiom -> ops kernel). This is the ONLY
// place that knows specific idioms; core stays domain-free (it just iterates
// the registered FusionRule list). Adding an idiom = an ops kernel + a rule
// here — core/VM/compiler are never touched.

#include <keel/array.h>
#include <keel/complex.h>
#include <keel/core.h>
#include <keel/math.h>
#include <keel/memory.h>
#include <keel/optional.h>
#include <keel/thread_pool.h>
#include <keel/vmath.h>
#include <keel/vmath_fused.h>
#include <numkit/engine/ast.hpp>
#include <numkit/engine/engine.hpp>
#include <numkit/engine/fusion_rule.hpp>
#include <numkit/value/value.hpp>
#include <numkit/value/vm_fast.hpp>
#include <numkit/value/value_factory.hpp> // numkit::createLikeUninit
#include <numkit/value/coercions.hpp>

#include "fusion/fused_rules_expr.hpp"

namespace numkit {

namespace fusion_detail {

// Below this many elements the per-op path is fine and the dispatch isn't
// worth it — decline (fall back). Correctness is unaffected either way.
inline constexpr keel::usize kFusionMinElems = 1024;

inline bool isRealDoubleScalar(const Value &v) {
    return v.isScalar() && v.type() == ValueType::DOUBLE && !v.isComplex();
}

inline bool asRealSingleScalar(const Value &v, keel::f32 &out) {
    if (!v.isScalar() || v.isComplex()) return false;
    if (v.type() == ValueType::DOUBLE) { out = keel::as<keel::f32>(v.toScalar()); return true; }
    if (v.type() == ValueType::SINGLE) { out = v.data<keel::f32>()[0]; return true; }
    return false;
}

inline bool isFusibleArray(const Value &v) {
    return v.type() == ValueType::DOUBLE && !v.isComplex() && v.numel() >= kFusionMinElems;
}

inline bool isFusibleSingleArray(const Value &v) {
    return v.type() == ValueType::SINGLE && !v.isComplex() && v.numel() >= kFusionMinElems;
}

inline void allocOrStealFused(Value &out, const Value &src, ValueType vt,
                              keel::Allocator *mr, const Value *src2 = nullptr) {
    if (vm::isHeapType(out, vt) && vm::heapRefCount(out) == 1 && out.dims() == src.dims()
        && (!vm::hasHeap(src) || out.rawData() != src.rawData())
        && (!src2 || !vm::hasHeap(*src2) || out.rawData() != src2->rawData())) {
        return;
    }
    out = numkit::createLikeUninit(src, vt, mr);
}

inline bool bindAffineProduct(const Value &c0, const Value &c1, keel::f64 &scale, const Value *&x) {
    auto isArr = [](const Value &v) {
        return v.type() == ValueType::DOUBLE && !v.isComplex() && v.numel() >= kFusionMinElems;
    };
    if (isRealDoubleScalar(c0) && isArr(c1)) { scale = c0.toScalar(); x = &c1; return true; }
    if (isRealDoubleScalar(c1) && isArr(c0)) { scale = c1.toScalar(); x = &c0; return true; }
    return false;
}

inline bool bindAffineProductF32(const Value &c0, const Value &c1, keel::f32 &scale, const Value *&x) {
    keel::f32 s = 0.0f;
    if (isFusibleSingleArray(c1) && asRealSingleScalar(c0, s)) { scale = s; x = &c1; return true; }
    if (isFusibleSingleArray(c0) && asRealSingleScalar(c1, s)) { scale = s; x = &c0; return true; }
    return false;
}

// ---- complex binding -----------------------------------------------------
// Complex fusion is triggered by a COMPLEX array operand; scalar coefficients
// may be real or complex (real -> Complex(v,0)). The complex kernels operate
// on keel complex types, so binding gathers Complex scale/offset + the array.

inline bool isFusibleComplexArray(const Value &v) {
    return v.type() == ValueType::COMPLEX && v.numel() >= kFusionMinElems;
}

inline bool isFusibleComplexSingleArray(const Value &v) {
    return v.type() == ValueType::COMPLEX_SINGLE && v.numel() >= kFusionMinElems;
}

template <typename C>
inline bool isFusibleCxArrayT(const Value &v) {
    if constexpr (keel::IsSame<C, keel::c32>) return isFusibleComplexSingleArray(v);
    else return isFusibleComplexArray(v);
}

inline bool asComplexScalar(const Value &v, keel::c64 &out) {
    if (!v.isScalar()) return false;
    if (v.type() == ValueType::COMPLEX) { out = coerce::toComplex(v); return true; }
    if (v.type() == ValueType::DOUBLE) { out = keel::c64(v.toScalar(), 0.0); return true; }
    return false;
}

inline bool asComplexSingleScalar(const Value &v, keel::c32 &out) {
    if (!v.isScalar()) return false;
    if (v.type() == ValueType::COMPLEX_SINGLE || v.type() == ValueType::COMPLEX) {
        out = coerce::toComplexSingle(v);
        return true;
    }
    if (v.type() == ValueType::SINGLE) { out = keel::c32(v.data<keel::f32>()[0], 0.0f); return true; }
    if (v.type() == ValueType::DOUBLE) { out = keel::c32(keel::as<keel::f32>(v.toScalar()), 0.0f); return true; }
    return false;
}

template <typename C>
inline bool asCxScalarT(const Value &v, C &out) {
    if constexpr (keel::IsSame<C, keel::c32>) return asComplexSingleScalar(v, out);
    else return asComplexScalar(v, out);
}

template <typename C>
inline bool bindAffineProductCxT(const Value &c0, const Value &c1, C &scale, const Value *&x) {
    if (isFusibleCxArrayT<C>(c1) && asCxScalarT<C>(c0, scale)) { x = &c1; return true; }
    if (isFusibleCxArrayT<C>(c0) && asCxScalarT<C>(c1, scale)) { x = &c0; return true; }
    return false;
}

inline bool bindAffineProductCx(const Value &c0, const Value &c1, keel::c64 &scale, const Value *&x) {
    return bindAffineProductCxT(c0, c1, scale, x);
}

// Decode evaluated operands for `kind` into (scale, offset, x).
inline bool bindInner(const Value *ops, keel::usize n, InnerKind kind, keel::f64 &scale,
                      keel::f64 &offset, const Value *&x) {
    switch (kind) {
    case InnerKind::ProductAdd:
    case InnerKind::ProductSub: {
        if (n != 3 || !isRealDoubleScalar(ops[2])) return false;
        if (!bindAffineProduct(ops[0], ops[1], scale, x)) return false;
        offset = (kind == InnerKind::ProductSub ? -1.0 : 1.0) * ops[2].toScalar();
        return true;
    }
    case InnerKind::Product: {
        if (n != 2 || !bindAffineProduct(ops[0], ops[1], scale, x)) return false;
        offset = 0.0;
        return true;
    }
    case InnerKind::ShiftAdd: {
        if (n != 2) return false;
        const Value &u = ops[0], &v = ops[1];
        if (isFusibleArray(u) && isRealDoubleScalar(v)) { x = &u; scale = 1.0; offset = v.toScalar(); return true; }
        if (isFusibleArray(v) && isRealDoubleScalar(u)) { x = &v; scale = 1.0; offset = u.toScalar(); return true; }
        return false;
    }
    case InnerKind::ShiftSub: {
        if (n != 2) return false;
        const Value &u = ops[0], &v = ops[1];
        if (isFusibleArray(u) && isRealDoubleScalar(v)) { x = &u; scale = 1.0;  offset = -v.toScalar(); return true; }
        if (isFusibleArray(v) && isRealDoubleScalar(u)) { x = &v; scale = -1.0; offset = u.toScalar();  return true; }
        return false;
    }
    case InnerKind::NegLeaf: {
        if (n != 1 || !isFusibleArray(ops[0])) return false;
        x = &ops[0]; scale = -1.0; offset = 0.0;
        return true;
    }
    }
    return false;
}

inline bool bindInnerF32(const Value *ops, keel::usize n, InnerKind kind, keel::f32 &scale,
                         keel::f32 &offset, const Value *&x) {
    switch (kind) {
    case InnerKind::ProductAdd:
    case InnerKind::ProductSub: {
        keel::f32 off = 0.0f;
        if (n != 3 || !asRealSingleScalar(ops[2], off)) return false;
        if (!bindAffineProductF32(ops[0], ops[1], scale, x)) return false;
        offset = (kind == InnerKind::ProductSub) ? -off : off;
        return true;
    }
    case InnerKind::Product: {
        if (n != 2 || !bindAffineProductF32(ops[0], ops[1], scale, x)) return false;
        offset = 0.0f;
        return true;
    }
    case InnerKind::ShiftAdd: {
        if (n != 2) return false;
        const Value &u = ops[0], &v = ops[1];
        keel::f32 s = 0.0f;
        if (isFusibleSingleArray(u) && asRealSingleScalar(v, s)) { x = &u; scale = 1.0f; offset = s; return true; }
        if (isFusibleSingleArray(v) && asRealSingleScalar(u, s)) { x = &v; scale = 1.0f; offset = s; return true; }
        return false;
    }
    case InnerKind::ShiftSub: {
        if (n != 2) return false;
        const Value &u = ops[0], &v = ops[1];
        keel::f32 s = 0.0f;
        if (isFusibleSingleArray(u) && asRealSingleScalar(v, s)) { x = &u; scale = 1.0f;  offset = -s; return true; }
        if (isFusibleSingleArray(v) && asRealSingleScalar(u, s)) { x = &v; scale = -1.0f; offset = s;  return true; }
        return false;
    }
    case InnerKind::NegLeaf: {
        if (n != 1 || !isFusibleSingleArray(ops[0])) return false;
        x = &ops[0]; scale = -1.0f; offset = 0.0f;
        return true;
    }
    }
    return false;
}

template <typename C>
inline bool bindInnerCxT(const Value *ops, keel::usize n, InnerKind kind, C &scale,
                         C &offset, bool &affine, const Value *&x) {
    using R = keel::vmath::RealOf<C>;
    switch (kind) {
    case InnerKind::ProductAdd:
    case InnerKind::ProductSub: {
        if (n != 3) return false;
        C off;
        if (!asCxScalarT<C>(ops[2], off)) return false;
        if (!bindAffineProductCxT<C>(ops[0], ops[1], scale, x)) return false;
        offset = (kind == InnerKind::ProductSub) ? -off : off;
        affine = true;
        return true;
    }
    case InnerKind::Product: {
        if (n != 2 || !bindAffineProductCxT<C>(ops[0], ops[1], scale, x)) return false;
        offset = C(R{0}, R{0});
        affine = true;
        return true;
    }
    case InnerKind::ShiftAdd: {
        if (n != 2) return false;
        const Value &u = ops[0], &v = ops[1];
        C c;
        if (isFusibleCxArrayT<C>(u) && asCxScalarT<C>(v, c)) { x = &u; scale = C(R{1}, R{0}); offset = c; affine = false; return true; }
        if (isFusibleCxArrayT<C>(v) && asCxScalarT<C>(u, c)) { x = &v; scale = C(R{1}, R{0}); offset = c; affine = false; return true; }
        return false;
    }
    case InnerKind::ShiftSub: {
        if (n != 2) return false;
        const Value &u = ops[0], &v = ops[1];
        C c;
        if (isFusibleCxArrayT<C>(u) && asCxScalarT<C>(v, c)) { x = &u; scale = C(R{1}, R{0});  offset = -c; affine = false; return true; }
        if (isFusibleCxArrayT<C>(v) && asCxScalarT<C>(u, c)) { x = &v; scale = C(R{-1}, R{0}); offset = c;  affine = false; return true; }
        return false;
    }
    case InnerKind::NegLeaf: {
        if (n != 1 || !isFusibleCxArrayT<C>(ops[0])) return false;
        x = &ops[0]; scale = C(R{-1}, R{0}); offset = C(R{0}, R{0}); affine = false;
        return true;
    }
    }
    return false;
}

inline bool bindInnerCx(const Value *ops, keel::usize n, InnerKind kind, keel::c64 &scale,
                        keel::c64 &offset, bool &affine, const Value *&x) {
    return bindInnerCxT(ops, n, kind, scale, offset, affine, x);
}

inline bool bindDivInner(const Value *ops, keel::usize n, keel::f64 &sub, keel::f64 &div,
                         const Value *&x) {
    if (n == 3) {
        const Value &A = ops[0], &B = ops[1], &d = ops[2];
        if (!isRealDoubleScalar(d)) return false;
        if (isFusibleArray(A) && isRealDoubleScalar(B)) { x = &A; sub = B.toScalar(); div = d.toScalar();  return true; }
        if (isFusibleArray(B) && isRealDoubleScalar(A)) { x = &B; sub = A.toScalar(); div = -d.toScalar(); return true; }
        return false;
    }
    if (n == 2) {
        const Value &X = ops[0], &d = ops[1];
        if (isFusibleArray(X) && isRealDoubleScalar(d)) { x = &X; sub = 0.0; div = d.toScalar(); return true; }
        return false;
    }
    return false;
}

inline bool bindDivInnerF32(const Value *ops, keel::usize n, keel::f32 &sub, keel::f32 &div,
                            const Value *&x) {
    if (n == 3) {
        const Value &A = ops[0], &B = ops[1], &d = ops[2];
        keel::f32 sb = 0.0f, dv = 0.0f;
        if (!asRealSingleScalar(d, dv)) return false;
        if (isFusibleSingleArray(A) && asRealSingleScalar(B, sb)) { x = &A; sub = sb; div = dv;  return true; }
        if (isFusibleSingleArray(B) && asRealSingleScalar(A, sb)) { x = &B; sub = sb; div = -dv; return true; }
        return false;
    }
    if (n == 2) {
        const Value &X = ops[0], &d = ops[1];
        keel::f32 dv = 0.0f;
        if (isFusibleSingleArray(X) && asRealSingleScalar(d, dv)) { x = &X; sub = 0.0f; div = dv; return true; }
        return false;
    }
    return false;
}

template <typename C>
inline bool bindDivInnerCxT(const Value *ops, keel::usize n, C &sub, C &div, const Value *&x) {
    using R = keel::vmath::RealOf<C>;
    if (n == 3) {
        const Value &A = ops[0], &B = ops[1], &d = ops[2];
        C cs, cd;
        if (!asCxScalarT<C>(d, cd)) return false;
        if (isFusibleCxArrayT<C>(A) && asCxScalarT<C>(B, cs)) { x = &A; sub = cs; div = cd;  return true; }
        if (isFusibleCxArrayT<C>(B) && asCxScalarT<C>(A, cs)) { x = &B; sub = cs; div = -cd; return true; }
        return false;
    }
    if (n == 2) {
        const Value &X = ops[0], &d = ops[1];
        C cd;
        if (isFusibleCxArrayT<C>(X) && asCxScalarT<C>(d, cd)) { x = &X; sub = C(R{0}, R{0}); div = cd; return true; }
        return false;
    }
    return false;
}

inline bool bindDivInnerCx(const Value *ops, keel::usize n, keel::c64 &sub, keel::c64 &div,
                           const Value *&x) {
    return bindDivInnerCxT(ops, n, sub, div, x);
}

inline void addNarrowing(Engine &engine, FusionRule rule) {
    auto inner = keel::move(rule.execute);
    rule.execute = [inner = keel::move(inner)](const Value *ops, keel::usize n, Value &out,
                                               keel::Allocator *mr) -> bool {
        if (!inner(ops, n, out, mr)) return false;
        out = numkit::coerce::narrowComplex(keel::move(out), mr);
        return true;
    };
    engine.addFusionRule(keel::move(rule));
}

} // namespace fusion_detail

void registerFusionRulesStage1(Engine &engine);
void registerFusionRulesStage2(Engine &engine);
void registerFusionRulesStage3(Engine &engine);
void registerFusionRules(Engine &engine);

} // namespace numkit
