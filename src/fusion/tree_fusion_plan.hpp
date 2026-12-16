// Shared DAG plan structures, operand bindings, and output buffer preparation
// for the L1-tiled TreeFusion elementwise/all-reduce evaluator.
#pragma once

#include "fusion/fused_rules_shared.hpp"

#include <keel/arena.h>
#include <keel/array.h>
#include <keel/atomic.h>
#include <keel/thread_pool.h>
#include <keel/vmath/tensor_ops.h>

namespace numkit::tree_fusion_detail {

using namespace fusion_detail;

inline constexpr keel::usize kTreeTileBase    = 2048u;
inline constexpr keel::usize kTreeMinElems    = 4096u;
inline constexpr keel::usize kTreeMaxOperands = 32u;
inline constexpr keel::usize kTreeMaxInsts    = 160u;
inline constexpr keel::usize kTreeMaxAstNodes = 320u;

enum class TreeOpKind : keel::u8 {
    LoadOperand = 0, // direct array or scalar or small leading-1D broadcast
    ConstLit,        // numeric literal scalar (double or single(...))
    CastSingle,      // single(a)
    CastDouble,      // double(a)
    Neg,             // -a
    Sin,             // sin(a)
    Cos,             // cos(a)
    Exp,             // exp(a)
    Tanh,            // tanh(a)
    LogPos,          // log(a) with a > 0 guard
    SqrtNonNeg,      // sqrt(a) with a >= 0 guard
    Abs,             // abs(a)
    Floor,           // floor(a)
    Ceil,            // ceil(a)
    Round,           // round(a)
    Fix,             // fix(a)
    Sqr,             // a .* a
    PowScalar,       // a .^ scalar_const_or_op
    Add,             // a + b
    Sub,             // a - b
    Mul,             // a .* b (or * with scalar side)
    Div,             // a ./ b (or / with scalar rhs)
    Mod,             // mod(a, b)
    Rem,             // rem(a, b)
    Max,             // max(a, b)
    Min              // min(a, b)
};

enum class ReduceOutKind : keel::u8 {
    None = 0,
    SumAll,
    MeanAll
};

enum class CastMode : keel::u8 {
    Auto = 0,
    ForceDouble,
    ForceSingle
};

enum class Prec : keel::u8 {
    F64 = 0,
    F32 = 1
};

struct TreeInst {
    TreeOpKind op = TreeOpKind::LoadOperand;
    keel::i32 lhs = -1;
    keel::i32 rhs = -1;
    keel::i32 slot = -1;
    keel::i32 operandIdx = -1;
    keel::f64 litVal = 0.0;
    bool litIsSingle = false;
    bool reqScalarAny = false; // for `*`
    bool reqScalarRhs = false; // for `/`
    bool isScalarExpr = false;
    const ASTNode *ast = nullptr;
};

struct TreePlan {
    keel::Array<TreeInst> insts;
    keel::i32 rootInst = -1;
    keel::usize nOperands = 0u;
    keel::usize numSlots = 0u;
    ReduceOutKind reduceKind = ReduceOutKind::None;
    CastMode reduceCast = CastMode::Auto;
    bool hasExplicitSingle = false;
    bool hasExplicitDouble = false;
};

class TreeRegistry {
public:
    keel::i32 addPlan(TreePlan plan)
    {
        while (lock_.exchange(true)) {}
        const keel::i32 id = keel::as<keel::i32>(plans_.size());
        plans_.push_back(keel::move(plan));
        lock_.store(false);
        return id;
    }

    const TreePlan *getPlan(keel::usize id) const noexcept
    {
        while (lock_.exchange(true)) {}
        const TreePlan *p = (id < plans_.size()) ? &plans_[id] : nullptr;
        lock_.store(false);
        return p;
    }

private:
    mutable keel::Atomic<bool> lock_{false};
    keel::Array<TreePlan> plans_;
};

TreeRegistry &globalTreeRegistry();

struct MixedBinding {
    enum class Kind : keel::u8 { Contig = 0, Scalar, Lead1DBroad };
    Kind kind = Kind::Contig;
    Prec prec = Prec::F64;
    const keel::f64 *ptr64 = nullptr;
    const keel::f32 *ptr32 = nullptr;
    keel::f64 scalar64 = 0.0;
    keel::f32 scalar32 = 0.0f;
    keel::usize broadLen = 0u;
};

template <typename T>
struct OperandBinding {
    enum class Kind : keel::u8 { Contig = 0, Scalar, Lead1DBroad };
    Kind kind = Kind::Contig;
    const T *ptr = nullptr;
    T scalarVal = T{0};
    keel::usize broadLen = 0u;
};

template <typename BindT>
inline bool checkSpecialOpsAndBindBroadcast(const TreePlan &plan, const Value *operands,
                                            const Dims &targetDims, BindT *binds,
                                            keel::usize &bLead)
{
    const keel::usize leadDim = targetDims.dim(0);
    for (keel::usize k = 0u; k < plan.nOperands; ++k) {
        const Value &v = operands[k];
        if constexpr (keel::IsSame<BindT, MixedBinding>) {
            const bool isSgl = (v.type() == ValueType::SINGLE);
            binds[k].prec = isSgl ? Prec::F32 : Prec::F64;
            if (v.isScalar()) {
                binds[k].kind = MixedBinding::Kind::Scalar;
                if (isSgl) {
                    binds[k].scalar32 = v.data<keel::f32>()[0];
                    binds[k].scalar64 = keel::as<keel::f64>(binds[k].scalar32);
                } else {
                    binds[k].scalar64 = v.toScalar();
                    binds[k].scalar32 = keel::as<keel::f32>(binds[k].scalar64);
                }
                continue;
            }
            if (v.dims() == targetDims) {
                binds[k].kind = MixedBinding::Kind::Contig;
                if (isSgl) binds[k].ptr32 = v.data<keel::f32>();
                else binds[k].ptr64 = v.data<keel::f64>();
                continue;
            }
            bool allRestOnes = true;
            for (keel::i32 d = 1; d < v.dims().ndim(); ++d) {
                if (v.dims().dim(d) != 1u) { allRestOnes = false; break; }
            }
            if (allRestOnes && leadDim >= 2u && leadDim <= 256u && v.dims().dim(0) == leadDim) {
                binds[k].kind = MixedBinding::Kind::Lead1DBroad;
                binds[k].broadLen = leadDim;
                if (isSgl) binds[k].ptr32 = v.data<keel::f32>();
                else binds[k].ptr64 = v.data<keel::f64>();
                bLead = leadDim;
                continue;
            }
            return false;
        } else {
            using T = keel::RemoveConst<keel::RemovePointer<decltype(binds[0].ptr)>>;
            if (v.isScalar()) {
                binds[k].kind = BindT::Kind::Scalar;
                binds[k].scalarVal = keel::as<T>(v.toScalar());
                continue;
            }
            if (v.dims() == targetDims) {
                binds[k].kind = BindT::Kind::Contig;
                if constexpr (keel::IsSame<T, keel::f32>) binds[k].ptr = v.data<keel::f32>();
                else binds[k].ptr = v.data<keel::f64>();
                continue;
            }
            bool allRestOnes = true;
            for (keel::i32 d = 1; d < v.dims().ndim(); ++d) {
                if (v.dims().dim(d) != 1u) { allRestOnes = false; break; }
            }
            if (allRestOnes && leadDim >= 2u && leadDim <= 256u && v.dims().dim(0) == leadDim) {
                binds[k].kind = BindT::Kind::Lead1DBroad;
                binds[k].broadLen = leadDim;
                if constexpr (keel::IsSame<T, keel::f32>) binds[k].ptr = v.data<keel::f32>();
                else binds[k].ptr = v.data<keel::f64>();
                bLead = leadDim;
                continue;
            }
            return false;
        }
    }

    for (const TreeInst &in : plan.insts) {
        auto isOpScalar = [&](keel::i32 idx) noexcept -> bool {
            if (idx < 0) return false;
            const TreeInst &ch = plan.insts[keel::as<keel::usize>(idx)];
            if (ch.op == TreeOpKind::ConstLit) return true;
            if (ch.op == TreeOpKind::LoadOperand)
                return binds[keel::as<keel::usize>(ch.operandIdx)].kind == BindT::Kind::Scalar;
            return false;
        };
        if (in.reqScalarAny && !isOpScalar(in.lhs) && !isOpScalar(in.rhs))
            return false;
        if (in.reqScalarRhs && !isOpScalar(in.rhs))
            return false;
        if (in.op == TreeOpKind::PowScalar && !isOpScalar(in.rhs))
            return false;
    }
    return true;
}

template <typename T>
inline T *prepareOutputBuffer(const TreePlan &plan, const Value *operands, const Value &primaryVal,
                              ValueType vt, keel::Allocator *mr, Value &out, bool &aliasesInput)
{
    aliasesInput = false;
    if (plan.reduceKind != ReduceOutKind::None)
        return nullptr;

    const Dims &targetDims = primaryVal.dims();
    if (!(vm::isHeapType(out, vt) && vm::heapRefCount(out) == 1 && out.dims() == targetDims)) {
        out = numkit::createLikeUninit(primaryVal, vt, mr);
    } else {
        for (keel::usize k = 0u; k < plan.nOperands; ++k) {
            if (vm::hasHeap(operands[k]) && operands[k].rawData() == out.rawData()) {
                aliasesInput = true;
                break;
            }
        }
    }
    return out.dataMut<T>();
}

keel::Optional<Engine::TreeFusionMatch> matchTreeExpr(const ASTNode *node);

template <typename T>
bool executeTreeTyped(const TreePlan &plan, const Value *operands, Value &out,
                      keel::Allocator *mr, const Value &primaryVal);

bool executeTreeMixed(const TreePlan &plan, const Value *operands, Value &out,
                      keel::Allocator *mr, const Value &primaryVal);

bool execTreePlan(keel::usize planId, const Value *operands, keel::usize nOperands,
                  Value &out, keel::Allocator *mr);

} // namespace numkit::tree_fusion_detail
