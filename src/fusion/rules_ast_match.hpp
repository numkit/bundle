// AST idiom pattern matchers for element-wise fusion rules.
#pragma once

#include "fusion/rules_ast_purity.hpp"

namespace numkit::fusion_detail {

// Peel a clamp shape -> (lo, hi, inner).
struct ClampShape {
    const ASTNode *lo;
    const ASTNode *hi;
    const ASTNode *inner;
};

inline keel::Optional<ClampShape> peelClamp(const ASTNode *node, bool minOuter)
{
    const keel::StringRef outerFn = minOuter ? "min" : "max";
    const keel::StringRef innerFn = minOuter ? "max" : "min";
    const ASTNode *o = calleeName(node);
    if (!o || o->strValue != outerFn || node->children.size() != 3)
        return keel::kNullOpt;
    const ASTNode *o1 = node->children[1].get();
    const ASTNode *o2 = node->children[2].get();
    const ASTNode *ic2 = calleeName(o2);
    const ASTNode *ic1 = calleeName(o1);
    const ASTNode *innerCall = nullptr;
    const ASTNode *boundO = nullptr;
    if (ic2 && ic2->strValue == innerFn && o2->children.size() == 3) {
        innerCall = o2;
        boundO = o1;
    } else if (ic1 && ic1->strValue == innerFn && o1->children.size() == 3) {
        innerCall = o1;
        boundO = o2;
    } else {
        return keel::kNullOpt;
    }
    const ASTNode *i1 = innerCall->children[1].get();
    const ASTNode *i2 = innerCall->children[2].get();
    const ASTNode *boundI = i1;
    const ASTNode *x = i2;
    if (!isPureLeaf(i1) && isPureScalarOrFusableSubexpr(i2)) {
        x = i1;
        boundI = i2;
    } else if (isPureLeaf(i1) && isPureLeaf(i2) &&
               i1->type == NodeType::IDENTIFIER && i2->type != NodeType::IDENTIFIER) {
        x = i1;
        boundI = i2;
    }
    return ClampShape{minOuter ? boundI : boundO, minOuter ? boundO : boundI, x};
}

inline keel::Optional<keel::Array<const ASTNode *>> matchAffineAdd(const ASTNode *node)
{
    const ASTNode *add = asBinOp(node, "+");
    if (!add)
        return keel::kNullOpt;
    const ASTNode *l = add->children[0].get(), *r = add->children[1].get();
    const ASTNode *prod = asPureProduct(l);
    const ASTNode *b = r;
    if (!prod) {
        prod = asPureProduct(r);
        b = l;
    }
    if (!prod || !isPureLeaf(b))
        return keel::kNullOpt;
    return keel::Array<const ASTNode *>{prod->children[0].get(), prod->children[1].get(), b};
}

inline keel::Optional<keel::Array<const ASTNode *>> matchAffineSub(const ASTNode *node)
{
    const ASTNode *sub = asBinOp(node, "-");
    if (!sub)
        return keel::kNullOpt;
    const ASTNode *prod = asPureProduct(sub->children[0].get());
    const ASTNode *b = sub->children[1].get();
    if (!prod || !isPureLeaf(b))
        return keel::kNullOpt;
    return keel::Array<const ASTNode *>{prod->children[0].get(), prod->children[1].get(), b};
}

inline const ASTNode *asPureSub(const ASTNode *node)
{
    if (node->type != NodeType::BINARY_OP || node->children.size() != 2)
        return nullptr;
    if (node->strValue != "-")
        return nullptr;
    if (!isPureLeaf(node->children[0].get()) || !isPureLeaf(node->children[1].get()))
        return nullptr;
    return node;
}

inline const ASTNode *unaryCallArg(const ASTNode *node, keel::StringRef fname)
{
    const ASTNode *fn = calleeName(node);
    if (!fn || fn->strValue != fname || node->children.size() != 2)
        return nullptr;
    return node->children[1].get();
}

inline const ASTNode *asSquare(const ASTNode *node)
{
    if (node->type != NodeType::BINARY_OP || node->strValue != ".^" ||
        node->children.size() != 2)
        return nullptr;
    const ASTNode *e = node->children[1].get();
    if (e->type != NodeType::NUMBER_LITERAL || e->numValue != 2.0)
        return nullptr;
    return node->children[0].get();
}

inline keel::Optional<keel::Array<const ASTNode *>> matchClamp(const ASTNode *node, bool minOuter)
{
    auto cs = peelClamp(node, minOuter);
    if (!cs)
        return keel::kNullOpt;
    if (!isPureScalarOrFusableSubexpr(cs->lo) || !isPureScalarOrFusableSubexpr(cs->hi) ||
        !isPureLeaf(cs->inner))
        return keel::kNullOpt;
    return keel::Array<const ASTNode *>{cs->inner, cs->lo, cs->hi};
}

inline keel::Optional<keel::Array<const ASTNode *>> matchShiftScaleMul(const ASTNode *node)
{
    const ASTNode *mul = asBinOp(node, ".*");
    if (!mul)
        mul = asBinOp(node, "*");
    if (!mul)
        return keel::kNullOpt;
    const ASTNode *sub = asPureSub(mul->children[0].get());
    const ASTNode *s = mul->children[1].get();
    if (!sub) {
        sub = asPureSub(mul->children[1].get());
        s = mul->children[0].get();
    }
    if (!sub || !isPureLeaf(s))
        return keel::kNullOpt;
    return keel::Array<const ASTNode *>{sub->children[0].get(), sub->children[1].get(), s};
}

inline const ASTNode *absArg(const ASTNode *node)
{
    const ASTNode *fn = calleeName(node);
    if (!fn || fn->strValue != "abs" || node->children.size() != 2)
        return nullptr;
    return node->children[1].get();
}

// ---- shared inner-affine: the argument of f(<inner>) reduced to scale*x+offset
enum class InnerKind { ProductAdd, ProductSub, Product, ShiftAdd, ShiftSub, NegLeaf };

inline keel::Optional<keel::Array<const ASTNode *>> matchInner(const ASTNode *node, InnerKind kind)
{
    switch (kind) {
    case InnerKind::ProductAdd:
        return matchAffineAdd(node);
    case InnerKind::ProductSub:
        return matchAffineSub(node);
    case InnerKind::Product: {
        const ASTNode *p = asPureProduct(node);
        if (!p)
            return keel::kNullOpt;
        return keel::Array<const ASTNode *>{p->children[0].get(), p->children[1].get()};
    }
    case InnerKind::ShiftAdd: {
        const ASTNode *a = asBinOp(node, "+");
        if (!a || !isPureLeaf(a->children[0].get()) || !isPureLeaf(a->children[1].get()))
            return keel::kNullOpt;
        return keel::Array<const ASTNode *>{a->children[0].get(), a->children[1].get()};
    }
    case InnerKind::ShiftSub: {
        const ASTNode *s = asPureSub(node);
        if (!s)
            return keel::kNullOpt;
        return keel::Array<const ASTNode *>{s->children[0].get(), s->children[1].get()};
    }
    case InnerKind::NegLeaf: {
        if (node->type != NodeType::UNARY_OP || node->strValue != "-" ||
            node->children.size() != 1 || !isPureLeaf(node->children[0].get()))
            return keel::kNullOpt;
        return keel::Array<const ASTNode *>{node->children[0].get()};
    }
    }
    return keel::kNullOpt;
}

inline constexpr InnerKind kAllInnerKinds[] = {
    InnerKind::ProductAdd, InnerKind::ProductSub, InnerKind::Product,
    InnerKind::ShiftAdd,   InnerKind::ShiftSub,   InnerKind::NegLeaf};

inline constexpr InnerKind kInnerKindsNoShiftSub[] = {
    InnerKind::ProductAdd, InnerKind::ProductSub, InnerKind::Product,
    InnerKind::ShiftAdd,   InnerKind::NegLeaf};

// `(A-B)./d` -> [A,B,d]; `x./d` -> [x,d]. `/` accepted (scalar d == `./`).
inline keel::Optional<keel::Array<const ASTNode *>> matchDivArg(const ASTNode *node)
{
    const ASTNode *div = asBinOp(node, "./");
    if (!div)
        div = asBinOp(node, "/");
    if (!div)
        return keel::kNullOpt;
    const ASTNode *dd = div->children[1].get();
    if (!isPureScalarOrFusableSubexpr(dd))
        return keel::kNullOpt;
    const ASTNode *left = div->children[0].get();
    if (const ASTNode *s = asPureSub(left))
        return keel::Array<const ASTNode *>{s->children[0].get(), s->children[1].get(), dd};
    if (isPureLeaf(left))
        return keel::Array<const ASTNode *>{left, dd};
    return keel::kNullOpt;
}

} // namespace numkit::fusion_detail
