#pragma once
// src/fusion/rules_bind_real.hpp
//
// Concrete element-wise fusion rules (idiom -> keel::vmath kernel). This is the ONLY
// place that knows specific idioms; engine stays domain-free (it just iterates
// the registered FusionRule list). Adding an idiom = a SIMD kernel + a rule
// here — engine/VM/compiler are never touched.

#include <keel/array.h>
#include <keel/complex.h>
#include <keel/core.h>
#include <keel/math.h>
#include <keel/memory.h>
#include <keel/optional.h>
#include <keel/thread_pool.h>
#include <keel/vmath.h>
#include <keel/vmath_fused.h>
#include <numkit/m_lang/m_ast.hpp>
#include <numkit/engine/engine.hpp>
#include <numkit/m_lang/m_lang.hpp>
#include <numkit/m_lang/fusion_rule.hpp>
#include <numkit/value/value.hpp>
#include <numkit/value/vm_fast.hpp>
#include <numkit/value/value_factory.hpp> // numkit::createLikeUninit
#include <numkit/value/coercions.hpp>

#include "fusion/rules_ast_match.hpp"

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


inline void addNarrowing(Engine &engine, FusionRule rule) {
    auto inner = keel::move(rule.execute);
    rule.execute = [inner = keel::move(inner)](const Value *ops, keel::usize n, Value &out,
                                               keel::Allocator *mr) -> bool {
        if (!inner(ops, n, out, mr)) return false;
        out = numkit::coerce::narrowComplex(keel::move(out), mr);
        return true;
    };
    numkit::m_lang::addFusionRule(engine, keel::move(rule));
}

} // namespace fusion_detail

void registerFusionRulesAffineClamp(Engine &engine);
void registerFusionRulesUnarySqThresh(Engine &engine);
void registerFusionRulesTranscendental(Engine &engine);
void registerFusionRulesComplexEuler(Engine &engine);
void registerFusionRulesDimQuant(Engine &engine);
void registerFusionRules(Engine &engine);

} // namespace numkit
