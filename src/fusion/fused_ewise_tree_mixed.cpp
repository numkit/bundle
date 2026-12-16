// Mixed-precision (single / double + explicit casts) L1-tiled DAG executor for TreeFusion.

#include "fusion/tree_fusion_tile.hpp"

namespace numkit::tree_fusion_detail {

bool executeTreeMixed(const TreePlan &plan, const Value *operands, Value &out,
                      keel::Allocator *mr, const Value &primaryVal)
{
    const Dims &targetDims = primaryVal.dims();
    const keel::usize nTotal = targetDims.numel();

    MixedBinding binds[kTreeMaxOperands];
    keel::usize bLead = 1u;
    if (!checkSpecialOpsAndBindBroadcast(plan, operands, targetDims, binds, bLead))
        return false;

    const keel::usize nInsts = plan.insts.size();
    Prec instPrec[kTreeMaxInsts];
    for (keel::usize ii = 0u; ii < nInsts; ++ii) {
        const TreeInst &in = plan.insts[ii];
        switch (in.op) {
        case TreeOpKind::ConstLit:
            instPrec[ii] = in.litIsSingle ? Prec::F32 : Prec::F64;
            break;
        case TreeOpKind::LoadOperand:
            instPrec[ii] = binds[keel::as<keel::usize>(in.operandIdx)].prec;
            break;
        case TreeOpKind::CastSingle:
            instPrec[ii] = Prec::F32;
            break;
        case TreeOpKind::CastDouble:
            instPrec[ii] = Prec::F64;
            break;
        default:
            if (in.rhs >= 0) {
                const Prec pl = instPrec[keel::as<keel::usize>(in.lhs)];
                const Prec pr = instPrec[keel::as<keel::usize>(in.rhs)];
                instPrec[ii] = (pl == Prec::F32 || pr == Prec::F32) ? Prec::F32 : Prec::F64;
            } else {
                instPrec[ii] = instPrec[keel::as<keel::usize>(in.lhs)];
            }
            break;
        }
    }

    const Prec rootPrec = instPrec[keel::as<keel::usize>(plan.rootInst)];
    const keel::usize tileSize = (bLead > 1u) ? ((kTreeTileBase / bLead) * bLead) : kTreeTileBase;
    const keel::usize nTiles = (nTotal + tileSize - 1u) / tileSize;

    keel::i32 broadSlots[kTreeMaxOperands];
    keel::usize totalSlots = plan.numSlots;
    for (keel::usize k = 0u; k < plan.nOperands; ++k) {
        if (binds[k].kind == MixedBinding::Kind::Lead1DBroad) {
            broadSlots[k] = keel::as<keel::i32>(totalSlots++);
        } else {
            broadSlots[k] = -1;
        }
    }

    bool aliasesInput = false;
    void *outRawPtr = nullptr;
    if (plan.reduceKind == ReduceOutKind::None) {
        if (rootPrec == Prec::F32) {
            outRawPtr = prepareOutputBuffer<keel::f32>(plan, operands, primaryVal, ValueType::SINGLE, mr, out, aliasesInput);
        } else {
            outRawPtr = prepareOutputBuffer<keel::f64>(plan, operands, primaryVal, ValueType::DOUBLE, mr, out, aliasesInput);
        }
    }
    const keel::i32 effRootSlot = (aliasesInput && plan.reduceKind == ReduceOutKind::None)
        ? keel::as<keel::i32>(totalSlots++)
        : -1;
    const keel::usize convSlotA = totalSlots++;
    const keel::usize convSlotB = totalSlots++;

    keel::ArenaTemp pScratch = keel::get_scratch(mr);
    keel::f64 *tileSums = nullptr;
    if (plan.reduceKind != ReduceOutKind::None) {
        tileSums = pScratch.alloc_slice<keel::f64>(nTiles, keel::kCacheLineSize).data();
    }

    keel::Atomic<bool> domainBail{false};
    const TreeInst *insts = plan.insts.data();
    const keel::i32 rootIdx = plan.rootInst;
    const ReduceOutKind redKind = plan.reduceKind;

    const keel::usize thresh = (nTotal >= 32768u && nTiles >= 2u) ? keel::usize{1} : (nTiles + 1u);
    keel::parallel_for(nTiles, thresh,
        [&](keel::usize t0, keel::usize t1) noexcept {
            keel::ArenaTemp tScratch = keel::get_scratch();
            keel::f64 *__restrict work64 = tScratch.alloc_slice<keel::f64>(totalSlots * tileSize, keel::kCacheLineSize).data();

            auto slotBase = [&](keel::usize slotIdx) noexcept -> keel::f64 * {
                return work64 + slotIdx * tileSize;
            };

            for (keel::usize tile = t0; tile < t1; ++tile) {
                if (domainBail.load()) return;
                const keel::usize s = tile * tileSize;
                const keel::usize len = keel::min(tileSize, nTotal - s);

                for (keel::usize k = 0u; k < plan.nOperands; ++k) {
                    if (broadSlots[k] >= 0) {
                        const keel::usize B = binds[k].broadLen;
                        if (binds[k].prec == Prec::F32) {
                            keel::f32 *__restrict bdst = reinterpret_cast<keel::f32 *>(slotBase(keel::as<keel::usize>(broadSlots[k])));
                            const keel::f32 *__restrict bsrc = binds[k].ptr32;
                            keel::usize pos = 0u;
                            while (pos + B <= len) {
                                keel::copy_n(bsrc, B, bdst + pos);
                                pos += B;
                            }
                            if (pos < len) keel::copy_n(bsrc, len - pos, bdst + pos);
                        } else {
                            keel::f64 *__restrict bdst = slotBase(keel::as<keel::usize>(broadSlots[k]));
                            const keel::f64 *__restrict bsrc = binds[k].ptr64;
                            keel::usize pos = 0u;
                            while (pos + B <= len) {
                                keel::copy_n(bsrc, B, bdst + pos);
                                pos += B;
                            }
                            if (pos < len) keel::copy_n(bsrc, len - pos, bdst + pos);
                        }
                    }
                }

                auto resolveAs = [&]<typename T>(keel::i32 idx, keel::usize convSlot,
                                                 const T *&ptrOut, bool &isScal, T &scalVal) noexcept {
                    const keel::usize u = keel::as<keel::usize>(idx);
                    const TreeInst &ch = insts[u];
                    if (ch.op == TreeOpKind::ConstLit) {
                        ptrOut = nullptr;
                        isScal = true;
                        scalVal = ch.litIsSingle ? keel::as<T>(keel::as<keel::f32>(ch.litVal)) : keel::as<T>(ch.litVal);
                        return;
                    }
                    if (ch.op == TreeOpKind::LoadOperand) {
                        const auto &bd = binds[keel::as<keel::usize>(ch.operandIdx)];
                        if (bd.kind == MixedBinding::Kind::Scalar) {
                            ptrOut = nullptr;
                            isScal = true;
                            if constexpr (keel::IsSame<T, keel::f32>) scalVal = bd.scalar32;
                            else scalVal = bd.scalar64;
                            return;
                        }
                    }
                    const Prec chPrec = instPrec[u];
                    const void *srcRaw = nullptr;
                    if (ch.op == TreeOpKind::LoadOperand) {
                        const auto &bd = binds[keel::as<keel::usize>(ch.operandIdx)];
                        if (bd.kind == MixedBinding::Kind::Lead1DBroad) {
                            srcRaw = slotBase(keel::as<keel::usize>(broadSlots[keel::as<keel::usize>(ch.operandIdx)]));
                        } else {
                            srcRaw = (chPrec == Prec::F32)
                                ? static_cast<const void *>(bd.ptr32 + s)
                                : static_cast<const void *>(bd.ptr64 + s);
                        }
                    } else if (idx == rootIdx && effRootSlot >= 0) {
                        srcRaw = slotBase(keel::as<keel::usize>(effRootSlot));
                    } else if (ch.slot >= 0) {
                        srcRaw = slotBase(keel::as<keel::usize>(ch.slot));
                    } else {
                        srcRaw = (rootPrec == Prec::F32)
                            ? static_cast<const void *>(static_cast<const keel::f32 *>(outRawPtr) + s)
                            : static_cast<const void *>(static_cast<const keel::f64 *>(outRawPtr) + s);
                    }

                    isScal = false;
                    scalVal = T{0};
                    if constexpr (keel::IsSame<T, keel::f32>) {
                        if (chPrec == Prec::F32) {
                            ptrOut = static_cast<const keel::f32 *>(srcRaw);
                        } else {
                            const keel::f64 *__restrict src64 = static_cast<const keel::f64 *>(srcRaw);
                            keel::f32 *__restrict dst32 = reinterpret_cast<keel::f32 *>(slotBase(convSlot));
                            for (keel::usize i = 0u; i < len; ++i) dst32[i] = keel::as<keel::f32>(src64[i]);
                            ptrOut = dst32;
                        }
                    } else {
                        if (chPrec == Prec::F64) {
                            ptrOut = static_cast<const keel::f64 *>(srcRaw);
                        } else {
                            const keel::f32 *__restrict src32 = static_cast<const keel::f32 *>(srcRaw);
                            keel::f64 *__restrict dst64 = slotBase(convSlot);
                            for (keel::usize i = 0u; i < len; ++i) dst64[i] = keel::as<keel::f64>(src32[i]);
                            ptrOut = dst64;
                        }
                    }
                };

                for (keel::usize ii = 0u; ii < nInsts; ++ii) {
                    const TreeInst &in = insts[ii];
                    if (in.op == TreeOpKind::LoadOperand || in.op == TreeOpKind::ConstLit)
                        continue;

                    void *dstRaw = nullptr;
                    if (keel::as<keel::i32>(ii) == rootIdx && effRootSlot >= 0) {
                        dstRaw = slotBase(keel::as<keel::usize>(effRootSlot));
                    } else if (in.slot >= 0) {
                        dstRaw = slotBase(keel::as<keel::usize>(in.slot));
                    } else {
                        dstRaw = (rootPrec == Prec::F32)
                            ? static_cast<void *>(static_cast<keel::f32 *>(outRawPtr) + s)
                            : static_cast<void *>(static_cast<keel::f64 *>(outRawPtr) + s);
                    }

                    if (in.op == TreeOpKind::CastSingle) {
                        const keel::f32 *pa = nullptr;
                        bool sa = false;
                        keel::f32 va = 0.0f;
                        resolveAs(in.lhs, convSlotA, pa, sa, va);
                        keel::f32 *__restrict pd = static_cast<keel::f32 *>(dstRaw);
                        if (sa) {
                            for (keel::usize i = 0u; i < len; ++i) pd[i] = va;
                        } else if (pa != pd) {
                            keel::copy_n(pa, len, pd);
                        }
                        continue;
                    }
                    if (in.op == TreeOpKind::CastDouble) {
                        const keel::f64 *pa = nullptr;
                        bool sa = false;
                        keel::f64 va = 0.0;
                        resolveAs(in.lhs, convSlotA, pa, sa, va);
                        keel::f64 *__restrict pd = static_cast<keel::f64 *>(dstRaw);
                        if (sa) {
                            for (keel::usize i = 0u; i < len; ++i) pd[i] = va;
                        } else if (pa != pd) {
                            keel::copy_n(pa, len, pd);
                        }
                        continue;
                    }

                    if (instPrec[ii] == Prec::F32) {
                        const keel::f32 *pa = nullptr, *pb = nullptr;
                        bool sa = false, sb = false;
                        keel::f32 va = 0.0f, vb = 0.0f;
                        resolveAs(in.lhs, convSlotA, pa, sa, va);
                        if (in.rhs >= 0) resolveAs(in.rhs, convSlotB, pb, sb, vb);
                        if (!evalTileInstruction<keel::f32>(in, pa, sa, va, pb, sb, vb,
                                                            static_cast<keel::f32 *>(dstRaw), len)) {
                            domainBail.store(true);
                            return;
                        }
                    } else {
                        const keel::f64 *pa = nullptr, *pb = nullptr;
                        bool sa = false, sb = false;
                        keel::f64 va = 0.0, vb = 0.0;
                        resolveAs(in.lhs, convSlotA, pa, sa, va);
                        if (in.rhs >= 0) resolveAs(in.rhs, convSlotB, pb, sb, vb);
                        if (!evalTileInstruction<keel::f64>(in, pa, sa, va, pb, sb, vb,
                                                            static_cast<keel::f64 *>(dstRaw), len)) {
                            domainBail.store(true);
                            return;
                        }
                    }
                }

                if (effRootSlot >= 0) {
                    if (rootPrec == Prec::F32) {
                        keel::copy_n(reinterpret_cast<const keel::f32 *>(slotBase(keel::as<keel::usize>(effRootSlot))),
                                     len, static_cast<keel::f32 *>(outRawPtr) + s);
                    } else {
                        keel::copy_n(slotBase(keel::as<keel::usize>(effRootSlot)),
                                     len, static_cast<keel::f64 *>(outRawPtr) + s);
                    }
                }

                if (redKind != ReduceOutKind::None) {
                    if (rootPrec == Prec::F32) {
                        const keel::f32 *proot = nullptr;
                        bool sr = false;
                        keel::f32 vr = 0.0f;
                        resolveAs(rootIdx, convSlotA, proot, sr, vr);
                        tileSums[tile] = sr
                            ? (keel::as<keel::f64>(vr) * keel::as<keel::f64>(len))
                            : keel::vmath::sum_f32_as_f64(proot, len, false);
                    } else {
                        const keel::f64 *proot = nullptr;
                        bool sr = false;
                        keel::f64 vr = 0.0;
                        resolveAs(rootIdx, convSlotA, proot, sr, vr);
                        tileSums[tile] = sr
                            ? (vr * keel::as<keel::f64>(len))
                            : keel::vmath::sum<keel::f64>(proot, len);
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
        else wantSingle = (rootPrec == Prec::F32);

        if (wantSingle) {
            out = Value::matrix(1u, 1u, ValueType::SINGLE, mr);
            out.dataMut<keel::f32>()[0] = keel::as<keel::f32>(val);
        } else {
            out = Value::scalar(val, mr);
        }
    }
    return true;
}

} // namespace numkit::tree_fusion_detail
