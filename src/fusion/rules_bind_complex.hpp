#pragma once
// Complex operand predicates and affine/divisor binders for element-wise fusion.

#include "fusion/rules_bind_real.hpp"

namespace numkit::fusion_detail {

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


} // namespace numkit::fusion_detail
