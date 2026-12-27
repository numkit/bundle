// AST structural-CSE DAG builder and hook installer for TreeFusion.

#include "fusion/tree_fusion_plan.hpp"

namespace numkit::tree_fusion_detail {

TreeRegistry &globalTreeRegistry()
{
    static TreeRegistry reg;
    return reg;
}

namespace {

bool astStructEqual(const ASTNode *a, const ASTNode *b) noexcept
{
    if (a == b) return true;
    if (!a || !b) return false;
    if (a->type != b->type || a->strValue != b->strValue || a->boolValue != b->boolValue
        || a->isIntLiteral != b->isIntLiteral || a->intLiteralType != b->intLiteralType
        || a->intLiteralBits != b->intLiteralBits || a->children.size() != b->children.size())
        return false;
    if (a->type == NodeType::NUMBER_LITERAL && a->numValue != b->numValue)
        return false;
    if (!a->branches.empty() || !b->branches.empty() || a->elseBranch || b->elseBranch)
        return false;
    for (keel::usize i = 0u; i < a->children.size(); ++i) {
        if (!astStructEqual(a->children[i].get(), b->children[i].get()))
            return false;
    }
    return true;
}

bool isStringLitEq(const ASTNode *n, keel::StringRef s)
{
    if (!n) return false;
    if (n->type == NodeType::STRING_LITERAL || n->type == NodeType::DQSTRING_LITERAL) {
        keel::String low = n->strValue.clone();
        low.to_ascii_lower_in_place();
        return low == s;
    }
    return false;
}

const ASTNode *unwrapCastNode(const ASTNode *n, CastMode &outMode)
{
    if (!n || n->type != NodeType::CALL || n->children.size() != 2)
        return n;
    const ASTNode *fn = calleeName(n);
    if (!fn) return n;
    if (fn->strValue == "double") {
        outMode = CastMode::ForceDouble;
        return n->children[1].get();
    }
    if (fn->strValue == "single") {
        outMode = CastMode::ForceSingle;
        return n->children[1].get();
    }
    return n;
}

bool matchAllReduction(const ASTNode *node, const ASTNode *&innerExpr,
                       ReduceOutKind &redKind, CastMode &outCast)
{
    outCast = CastMode::Auto;
    const ASTNode *n = unwrapCastNode(node, outCast);
    if (!n || n->type != NodeType::CALL || n->children.size() < 3 || n->children.size() > 4)
        return false;
    const ASTNode *fn = calleeName(n);
    if (!fn) return false;
    if (fn->strValue == "mean")
        redKind = ReduceOutKind::MeanAll;
    else if (fn->strValue == "sum")
        redKind = ReduceOutKind::SumAll;
    else
        return false;

    if (!isStringLitEq(n->children[2].get(), "all"))
        return false;

    if (n->children.size() == 4) {
        const ASTNode *opt = n->children[3].get();
        if (isStringLitEq(opt, "double")) {
            if (outCast == CastMode::Auto) outCast = CastMode::ForceDouble;
        } else if (isStringLitEq(opt, "default") || isStringLitEq(opt, "native")) {
            // handled by root expression dtype unless outer cast overrides
        } else {
            return false;
        }
    }
    innerExpr = n->children[1].get();
    return innerExpr != nullptr;
}

struct TreeBuilder {
    TreePlan plan;
    keel::Array<const ASTNode *> operands;
    keel::usize computeOps = 0u;
    keel::usize visitedNodes = 0u;
    bool aborted = false;

    keel::i32 addOrReuseInst(const TreeInst &cand, const ASTNode *astNode)
    {
        for (keel::usize i = 0u; i < plan.insts.size(); ++i) {
            const TreeInst &ex = plan.insts[i];
            if (ex.op != cand.op) continue;
            if (cand.op == TreeOpKind::ConstLit) {
                if (ex.litVal == cand.litVal && ex.litIsSingle == cand.litIsSingle)
                    return keel::as<keel::i32>(i);
            } else if (cand.op == TreeOpKind::LoadOperand) {
                if (astStructEqual(ex.ast, astNode)) return keel::as<keel::i32>(i);
            } else {
                if (ex.lhs == cand.lhs && ex.rhs == cand.rhs
                    && ex.reqScalarAny == cand.reqScalarAny
                    && ex.reqScalarRhs == cand.reqScalarRhs) {
                    return keel::as<keel::i32>(i);
                }
            }
        }
        if (plan.insts.size() >= kTreeMaxInsts) {
            aborted = true;
            return -1;
        }
        if (cand.op != TreeOpKind::LoadOperand && cand.op != TreeOpKind::ConstLit)
            ++computeOps;
        plan.insts.push_back(cand);
        return keel::as<keel::i32>(plan.insts.size() - 1u);
    }

    keel::i32 addOperandLeaf(const ASTNode *n)
    {
        for (keel::usize i = 0u; i < plan.insts.size(); ++i) {
            if (plan.insts[i].op == TreeOpKind::LoadOperand && astStructEqual(plan.insts[i].ast, n))
                return keel::as<keel::i32>(i);
        }
        if (!isPureScalarOrFusableSubexpr(n) || operands.size() >= kTreeMaxOperands
            || plan.insts.size() >= kTreeMaxInsts) {
            aborted = true;
            return -1;
        }
        const keel::i32 opIdx = keel::as<keel::i32>(operands.size());
        operands.push_back(n);
        TreeInst inst;
        inst.op = TreeOpKind::LoadOperand;
        inst.operandIdx = opIdx;
        inst.ast = n;
        plan.insts.push_back(inst);
        return keel::as<keel::i32>(plan.insts.size() - 1u);
    }

    static bool tryLiteralVal(const ASTNode *n, keel::f64 &valOut, bool &isSingleOut)
    {
        if (!n) return false;
        if (n->type == NodeType::NUMBER_LITERAL && !n->isIntLiteral) {
            valOut = n->numValue;
            isSingleOut = false;
            return true;
        }
        if (n->type == NodeType::UNARY_OP && n->children.size() == 1
            && (n->strValue == "-" || n->strValue == "+")) {
            keel::f64 sub = 0.0;
            bool subSgl = false;
            if (tryLiteralVal(n->children[0].get(), sub, subSgl)) {
                valOut = (n->strValue == "-") ? -sub : sub;
                isSingleOut = subSgl;
                return true;
            }
        }
        if (n->type == NodeType::CALL && n->children.size() == 2) {
            const ASTNode *fn = calleeName(n);
            if (fn && (fn->strValue == "single" || fn->strValue == "double")) {
                keel::f64 sub = 0.0;
                bool dummy = false;
                if (tryLiteralVal(n->children[1].get(), sub, dummy)) {
                    if (fn->strValue == "single") {
                        valOut = keel::as<keel::f64>(keel::as<keel::f32>(sub));
                        isSingleOut = true;
                    } else {
                        valOut = sub;
                        isSingleOut = false;
                    }
                    return true;
                }
            }
        }
        return false;
    }

    keel::i32 build(const ASTNode *n)
    {
        if (aborted || !n || ++visitedNodes > kTreeMaxAstNodes) {
            aborted = true;
            return -1;
        }

        keel::f64 lit = 0.0;
        bool litSingle = false;
        if (tryLiteralVal(n, lit, litSingle)) {
            if (litSingle) plan.hasExplicitSingle = true;
            TreeInst inst;
            inst.op = TreeOpKind::ConstLit;
            inst.litVal = lit;
            inst.litIsSingle = litSingle;
            inst.isScalarExpr = true;
            return addOrReuseInst(inst, n);
        }

        if (n->type == NodeType::UNARY_OP && n->children.size() == 1) {
            if (n->strValue == "+")
                return build(n->children[0].get());
            if (n->strValue == "-") {
                const keel::i32 c = build(n->children[0].get());
                if (c < 0) return -1;
                TreeInst inst;
                inst.op = TreeOpKind::Neg;
                inst.lhs = c;
                return addOrReuseInst(inst, n);
            }
        }

        if (n->type == NodeType::BINARY_OP && n->children.size() == 2) {
            const auto &op = n->strValue;
            TreeOpKind kind = TreeOpKind::Add;
            bool reqAny = false;
            bool reqRhs = false;
            if (op == "+") kind = TreeOpKind::Add;
            else if (op == "-") kind = TreeOpKind::Sub;
            else if (op == ".*") kind = TreeOpKind::Mul;
            else if (op == "*") { kind = TreeOpKind::Mul; reqAny = true; }
            else if (op == "./") kind = TreeOpKind::Div;
            else if (op == "/") { kind = TreeOpKind::Div; reqRhs = true; }
            else if (op == ".^") kind = TreeOpKind::PowScalar;
            else return addOperandLeaf(n);

            const keel::i32 l = build(n->children[0].get());
            if (l < 0) return -1;
            const keel::i32 r = build(n->children[1].get());
            if (r < 0) return -1;

            if (kind == TreeOpKind::PowScalar) {
                if (plan.insts[r].op == TreeOpKind::ConstLit && !plan.insts[r].litIsSingle) {
                    const keel::f64 e = plan.insts[r].litVal;
                    if (e == 2.0) {
                        TreeInst sq;
                        sq.op = TreeOpKind::Sqr;
                        sq.lhs = l;
                        return addOrReuseInst(sq, n);
                    }
                    if (e == 0.5) {
                        TreeInst sq;
                        sq.op = TreeOpKind::SqrtNonNeg;
                        sq.lhs = l;
                        return addOrReuseInst(sq, n);
                    }
                }
                if (plan.insts[r].op != TreeOpKind::ConstLit
                    && plan.insts[r].op != TreeOpKind::LoadOperand) {
                    aborted = true;
                    return -1;
                }
            }

            TreeInst inst;
            inst.op = kind;
            inst.lhs = l;
            inst.rhs = r;
            inst.reqScalarAny = reqAny;
            inst.reqScalarRhs = reqRhs;
            return addOrReuseInst(inst, n);
        }

        if (n->type == NodeType::CALL && !n->children.empty()) {
            const ASTNode *fn = calleeName(n);
            if (fn) {
                const auto &s = fn->strValue;
                if (n->children.size() == 2) {
                    TreeOpKind uKind = TreeOpKind::LoadOperand;
                    bool matchedUnary = true;
                    if (s == "single") {
                        uKind = TreeOpKind::CastSingle;
                        plan.hasExplicitSingle = true;
                    } else if (s == "double") {
                        uKind = TreeOpKind::CastDouble;
                        plan.hasExplicitDouble = true;
                    } else if (s == "sin") uKind = TreeOpKind::Sin;
                    else if (s == "cos") uKind = TreeOpKind::Cos;
                    else if (s == "exp") uKind = TreeOpKind::Exp;
                    else if (s == "tanh") uKind = TreeOpKind::Tanh;
                    else if (s == "log") uKind = TreeOpKind::LogPos;
                    else if (s == "sqrt") uKind = TreeOpKind::SqrtNonNeg;
                    else if (s == "abs") uKind = TreeOpKind::Abs;
                    else if (s == "floor") uKind = TreeOpKind::Floor;
                    else if (s == "ceil") uKind = TreeOpKind::Ceil;
                    else if (s == "round") uKind = TreeOpKind::Round;
                    else if (s == "fix") uKind = TreeOpKind::Fix;
                    else matchedUnary = false;
                    if (matchedUnary) {
                        const keel::i32 c = build(n->children[1].get());
                        if (c < 0) return -1;
                        TreeInst inst;
                        inst.op = uKind;
                        inst.lhs = c;
                        return addOrReuseInst(inst, n);
                    }
                } else if (n->children.size() == 3) {
                    TreeOpKind bKind = TreeOpKind::Add;
                    bool matchedBin = true;
                    if (s == "max") bKind = TreeOpKind::Max;
                    else if (s == "min") bKind = TreeOpKind::Min;
                    else if (s == "mod") bKind = TreeOpKind::Mod;
                    else if (s == "rem") bKind = TreeOpKind::Rem;
                    else matchedBin = false;
                    if (matchedBin) {
                        const keel::i32 l = build(n->children[1].get());
                        if (l < 0) return -1;
                        const keel::i32 r = build(n->children[2].get());
                        if (r < 0) return -1;
                        TreeInst inst;
                        inst.op = bKind;
                        inst.lhs = l;
                        inst.rhs = r;
                        return addOrReuseInst(inst, n);
                    }
                }
            }
        }

        return addOperandLeaf(n);
    }

    void assignSlots()
    {
        const keel::usize nInst = plan.insts.size();
        keel::Array<keel::usize> uses(nInst, 0u);
        for (keel::usize i = 0u; i < nInst; ++i) {
            const TreeInst &in = plan.insts[i];
            if (in.lhs >= 0) ++uses[keel::as<keel::usize>(in.lhs)];
            if (in.rhs >= 0) ++uses[keel::as<keel::usize>(in.rhs)];
        }
        if (plan.rootInst >= 0) ++uses[keel::as<keel::usize>(plan.rootInst)];

        keel::Array<keel::i32> freeSlots;
        keel::usize nextSlot = 0u;

        auto releaseChild = [&](keel::i32 ci) {
            if (ci < 0) return;
            const keel::usize u = keel::as<keel::usize>(ci);
            if (uses[u] > 0u) --uses[u];
            if (uses[u] == 0u && plan.insts[u].slot >= 0) {
                freeSlots.push_back(plan.insts[u].slot);
            }
        };

        for (keel::usize i = 0u; i < nInst; ++i) {
            TreeInst &in = plan.insts[i];
            if (in.op != TreeOpKind::LoadOperand && in.op != TreeOpKind::ConstLit) {
                const bool writeDirectOut =
                    (keel::as<keel::i32>(i) == plan.rootInst && plan.reduceKind == ReduceOutKind::None);
                if (!writeDirectOut) {
                    if (!freeSlots.empty()) {
                        in.slot = freeSlots.back();
                        freeSlots.pop_back();
                    } else {
                        in.slot = keel::as<keel::i32>(nextSlot++);
                    }
                }
                releaseChild(in.lhs);
                releaseChild(in.rhs);
            }
        }
        plan.numSlots = nextSlot;
    }
};

} // namespace

keel::Optional<TreeFusionMatch> matchTreeExpr(const ASTNode *node)
{
    if (!node) return keel::kNullOpt;
    if (node->type != NodeType::BINARY_OP && node->type != NodeType::CALL
        && !(node->type == NodeType::UNARY_OP && node->strValue == "-"))
        return keel::kNullOpt;

    TreeBuilder b;
    const ASTNode *expr = node;
    if (!matchAllReduction(node, expr, b.plan.reduceKind, b.plan.reduceCast)) {
        b.plan.reduceKind = ReduceOutKind::None;
        b.plan.reduceCast = CastMode::Auto;
        expr = node;
    }

    const keel::i32 root = b.build(expr);
    if (b.aborted || root < 0)
        return keel::kNullOpt;

    const keel::usize minCompute = (b.plan.reduceKind == ReduceOutKind::None) ? 2u : 1u;
    if (b.computeOps < minCompute)
        return keel::kNullOpt;

    if (b.operands.empty() || b.operands.size() > kTreeMaxOperands)
        return keel::kNullOpt;

    b.plan.rootInst = root;
    b.plan.nOperands = b.operands.size();
    b.assignSlots();

    TreeFusionMatch m;
    m.planId = globalTreeRegistry().addPlan(keel::move(b.plan));
    m.operands = keel::move(b.operands);
    return m;
}

} // namespace numkit::tree_fusion_detail

namespace numkit {

void installTreeFusion(Engine &engine)
{
    numkit::m_lang::setTreeFusion(engine, 
        [](const m_lang::ASTNode *node) { return tree_fusion_detail::matchTreeExpr(node); },
        [](keel::usize planId, const Value *operands, keel::usize nOperands,
           Value &out, keel::Allocator *mr) {
            return tree_fusion_detail::execTreePlan(planId, operands, nOperands, out, mr);
        });
}

} // namespace numkit
