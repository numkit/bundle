// Homogeneous (f32 / f64) L1-tiled DAG executor and TreeFusion dispatch entry point.

#include "fusion/tree_fusion_tile.hpp"

namespace numkit::tree_fusion_detail {

template <typename T>
bool executeTreeTyped(const TreePlan &plan, const Value *operands, Value &out,
                      keel::Allocator *mr, const Value &primaryVal)
{
    const Dims &targetDims = primaryVal.dims();
    const keel::usize nTotal = targetDims.numel();
    constexpr ValueType vt = keel::IsSame<T, keel::f32> ? ValueType::SINGLE : ValueType::DOUBLE;

    OperandBinding<T> binds[kTreeMaxOperands];
    keel::usize bLead = 1u;
    if (!checkSpecialOpsAndBindBroadcast(plan, operands, targetDims, binds, bLead))
        return false;

    const keel::usize tileSize = (bLead > 1u) ? ((kTreeTileBase / bLead) * bLead) : kTreeTileBase;
    const keel::usize nTiles = (nTotal + tileSize - 1u) / tileSize;

    keel::i32 broadSlots[kTreeMaxOperands];
    keel::usize totalSlots = plan.numSlots;
    for (keel::usize k = 0u; k < plan.nOperands; ++k) {
        if (binds[k].kind == OperandBinding<T>::Kind::Lead1DBroad) {
            broadSlots[k] = keel::as<keel::i32>(totalSlots++);
        } else {
            broadSlots[k] = -1;
        }
    }

    bool aliasesInput = false;
    T *outArrPtr = prepareOutputBuffer<T>(plan, operands, primaryVal, vt, mr, out, aliasesInput);
    const keel::i32 effRootSlot = (aliasesInput && plan.reduceKind == ReduceOutKind::None)
        ? keel::as<keel::i32>(totalSlots++)
        : -1;

    keel::ArenaTemp pScratch = keel::get_scratch(mr);
    keel::f64 *tileSums = nullptr;
    if (plan.reduceKind != ReduceOutKind::None) {
        tileSums = pScratch.alloc_slice<keel::f64>(nTiles, keel::kCacheLineSize).data();
    }

    keel::Atomic<bool> domainBail{false};
    const TreeInst *insts = plan.insts.data();
    const keel::usize nInsts = plan.insts.size();
    const keel::i32 rootIdx = plan.rootInst;
    const ReduceOutKind redKind = plan.reduceKind;

    const keel::usize thresh = (nTotal >= 32768u && nTiles >= 2u) ? keel::usize{1} : (nTiles + 1u);
    keel::parallel_for(nTiles, thresh,
        [&](keel::usize t0, keel::usize t1) noexcept {
            keel::ArenaTemp tScratch = keel::get_scratch();
            const keel::usize bufElems = keel::max<keel::usize>(totalSlots, 1u) * tileSize;
            T *__restrict work = tScratch.alloc_slice<T>(bufElems, keel::kCacheLineSize).data();

            for (keel::usize tile = t0; tile < t1; ++tile) {
                if (domainBail.load()) return;
                const keel::usize s = tile * tileSize;
                const keel::usize len = keel::min(tileSize, nTotal - s);

                for (keel::usize k = 0u; k < plan.nOperands; ++k) {
                    if (broadSlots[k] >= 0) {
                        T *__restrict bdst = work + keel::as<keel::usize>(broadSlots[k]) * tileSize;
                        const T *__restrict bsrc = binds[k].ptr;
                        const keel::usize B = binds[k].broadLen;
                        keel::usize pos = 0u;
                        while (pos + B <= len) {
                            keel::copy_n(bsrc, B, bdst + pos);
                            pos += B;
                        }
                        if (pos < len)
                            keel::copy_n(bsrc, len - pos, bdst + pos);
                    }
                }

                auto resolvePtrScalar = [&](keel::i32 idx, const T *&ptrOut, bool &isScal, T &scalVal) noexcept {
                    const TreeInst &ch = insts[keel::as<keel::usize>(idx)];
                    if (ch.op == TreeOpKind::ConstLit) {
                        ptrOut = nullptr;
                        isScal = true;
                        scalVal = keel::as<T>(ch.litVal);
                        return;
                    }
                    if (ch.op == TreeOpKind::LoadOperand) {
                        const auto &bd = binds[keel::as<keel::usize>(ch.operandIdx)];
                        if (bd.kind == OperandBinding<T>::Kind::Scalar) {
                            ptrOut = nullptr;
                            isScal = true;
                            scalVal = bd.scalarVal;
                        } else if (bd.kind == OperandBinding<T>::Kind::Lead1DBroad) {
                            ptrOut = work + keel::as<keel::usize>(broadSlots[keel::as<keel::usize>(ch.operandIdx)]) * tileSize;
                            isScal = false;
                            scalVal = T{0};
                        } else {
                            ptrOut = bd.ptr + s;
                            isScal = false;
                            scalVal = T{0};
                        }
                        return;
                    }
                    isScal = false;
                    scalVal = T{0};
                    if (idx == rootIdx && effRootSlot >= 0) {
                        ptrOut = work + keel::as<keel::usize>(effRootSlot) * tileSize;
                    } else {
                        ptrOut = (ch.slot >= 0)
                            ? (work + keel::as<keel::usize>(ch.slot) * tileSize)
                            : (outArrPtr + s);
                    }
                };

                for (keel::usize ii = 0u; ii < nInsts; ++ii) {
                    const TreeInst &in = insts[ii];
                    if (in.op == TreeOpKind::LoadOperand || in.op == TreeOpKind::ConstLit)
                        continue;

                    T *__restrict pd = nullptr;
                    if (keel::as<keel::i32>(ii) == rootIdx && effRootSlot >= 0) {
                        pd = work + keel::as<keel::usize>(effRootSlot) * tileSize;
                    } else {
                        pd = (in.slot >= 0)
                            ? (work + keel::as<keel::usize>(in.slot) * tileSize)
                            : (outArrPtr + s);
                    }

                    const T *pa = nullptr;
                    bool sa = false;
                    T va{0};
                    resolvePtrScalar(in.lhs, pa, sa, va);

                    const T *pb = nullptr;
                    bool sb = false;
                    T vb{0};
                    if (in.rhs >= 0)
                        resolvePtrScalar(in.rhs, pb, sb, vb);

                    if (!evalTileInstruction<T>(in, pa, sa, va, pb, sb, vb, pd, len)) {
                        domainBail.store(true);
                        return;
                    }
                }

                if (effRootSlot >= 0) {
                    keel::copy_n(work + keel::as<keel::usize>(effRootSlot) * tileSize, len, outArrPtr + s);
                }

                if (redKind != ReduceOutKind::None) {
                    const T *proot = nullptr;
                    bool sr = false;
                    T vr{0};
                    resolvePtrScalar(rootIdx, proot, sr, vr);
                    if (sr) {
                        tileSums[tile] = keel::as<keel::f64>(vr) * keel::as<keel::f64>(len);
                    } else if constexpr (keel::IsSame<T, keel::f32>) {
                        tileSums[tile] = keel::vmath::sum_f32_as_f64(proot, len, false);
                    } else {
                        tileSums[tile] = keel::vmath::sum<keel::f64>(proot, len);
                    }
                }
            }
        });

    if (domainBail.load())
        return false;

    if (redKind != ReduceOutKind::None) {
        keel::f64 total = 0.0;
        for (keel::usize t = 0u; t < nTiles; ++t) total += tileSums[t];
        const keel::f64 val = (redKind == ReduceOutKind::MeanAll)
            ? (total / keel::as<keel::f64>(nTotal))
            : total;
        bool wantSingle = false;
        if (plan.reduceCast == CastMode::ForceSingle) wantSingle = true;
        else if (plan.reduceCast == CastMode::ForceDouble) wantSingle = false;
        else wantSingle = keel::IsSame<T, keel::f32>;

        if (wantSingle) {
            out = Value::matrix(1u, 1u, ValueType::SINGLE, mr);
            out.dataMut<keel::f32>()[0] = keel::as<keel::f32>(val);
        } else {
            out = Value::scalar(val, mr);
        }
    }
    return true;
}

template bool executeTreeTyped<keel::f32>(const TreePlan &, const Value *, Value &,
                                          keel::Allocator *, const Value &);
template bool executeTreeTyped<keel::f64>(const TreePlan &, const Value *, Value &,
                                          keel::Allocator *, const Value &);

bool execTreePlan(keel::usize planId, const Value *operands, keel::usize nOperands,
                  Value &out, keel::Allocator *mr)
{
    const TreePlan *plan = globalTreeRegistry().getPlan(planId);
    if (!plan || plan->nOperands != nOperands || nOperands == 0u)
        return false;

    const Value *primary = nullptr;
    bool hasSingleOp = false;
    bool hasDoubleArr = false;
    for (keel::usize k = 0u; k < nOperands; ++k) {
        const Value &v = operands[k];
        if (v.isSparse() || v.isComplex() || v.isEmpty())
            return false;
        const ValueType vt = v.type();
        if (vt != ValueType::DOUBLE && vt != ValueType::SINGLE)
            return false;
        if (vt == ValueType::SINGLE) hasSingleOp = true;
        if (!v.isScalar()) {
            if (!primary || v.numel() > primary->numel())
                primary = &v;
            if (vt == ValueType::DOUBLE) hasDoubleArr = true;
        }
    }
    if (!primary || primary->numel() < kTreeMinElems)
        return false;

    const bool hasAnyMixedSig =
        (hasSingleOp && hasDoubleArr) || plan->hasExplicitSingle || plan->hasExplicitDouble;
    if (!hasAnyMixedSig) {
        return hasSingleOp
            ? executeTreeTyped<keel::f32>(*plan, operands, out, mr, *primary)
            : executeTreeTyped<keel::f64>(*plan, operands, out, mr, *primary);
    }
    return executeTreeMixed(*plan, operands, out, mr, *primary);
}

} // namespace numkit::tree_fusion_detail
