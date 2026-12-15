#include "fusion/fused_rules_shared.hpp"

#include <keel/atomic.h>
#include <keel/thread_pool.h>
#include <keel/vmath/tensor_ops.h>

namespace numkit {
namespace {

using namespace fusion_detail;

inline constexpr keel::usize kTreeTileBase     = 2048u;
inline constexpr keel::usize kTreeMinElems     = 4096u;
inline constexpr keel::usize kTreeMaxOperands  = 32u;
inline constexpr keel::usize kTreeMaxInsts     = 128u;
inline constexpr keel::usize kTreeMaxAstNodes  = 160u;

enum class TreeOpKind : keel::u8 {
    LoadOperand = 0, // direct array or scalar or small leading-1D broadcast
    ConstLit,        // numeric literal scalar
    Neg,             // -a
    Sin,             // sin(a)
    Cos,             // cos(a)
    Exp,             // exp(a)
    Tanh,            // tanh(a)
    LogPos,          // log(a) with a > 0 guard
    SqrtNonNeg,      // sqrt(a) with a >= 0 guard
    Abs,             // abs(a)
    Sqr,             // a .* a
    PowScalar,       // a .^ scalar_const_or_op
    Add,             // a + b
    Sub,             // a - b
    Mul,             // a .* b (or * with scalar side)
    Div,             // a ./ b (or / with scalar rhs)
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

struct TreeInst {
    TreeOpKind op = TreeOpKind::LoadOperand;
    keel::i32 lhs = -1;       // child inst index
    keel::i32 rhs = -1;       // child inst index (for binary / PowScalar)
    keel::i32 slot = -1;      // allocated tile slot (<0 when inline / direct operand / scalar)
    keel::i32 operandIdx = -1;
    keel::f64 litVal = 0.0;
    bool reqScalarAny = false; // for `*`
    bool reqScalarRhs = false; // for `/`
    bool isScalarExpr = false; // known scalar at compile/runtime if LoadOperand/ConstLit
    const ASTNode *ast = nullptr;
};

struct TreePlan {
    keel::Array<TreeInst> insts;
    keel::i32 rootInst = -1;
    keel::usize nOperands = 0u;
    keel::usize numSlots = 0u;
    ReduceOutKind reduceKind = ReduceOutKind::None;
    CastMode reduceCast = CastMode::Auto;
    bool hasInnerSingleCast = false;
    bool hasInnerDoubleCast = false;
};

class TreeRegistry {
public:
    keel::i32 addPlan(TreePlan plan)
    {
        // Guard concurrent compiles cleanly with a lightweight atomic spinlock.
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

TreeRegistry &globalTreeRegistry()
{
    static TreeRegistry reg;
    return reg;
}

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
            // handled by expression dtype unless outer cast overrides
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
                if (ex.litVal == cand.litVal) return keel::as<keel::i32>(i);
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

    static bool tryLiteralVal(const ASTNode *n, keel::f64 &valOut)
    {
        if (!n) return false;
        if (n->type == NodeType::NUMBER_LITERAL && !n->isIntLiteral) {
            valOut = n->numValue;
            return true;
        }
        if (n->type == NodeType::UNARY_OP && n->children.size() == 1
            && (n->strValue == "-" || n->strValue == "+")) {
            keel::f64 sub = 0.0;
            if (tryLiteralVal(n->children[0].get(), sub)) {
                valOut = (n->strValue == "-") ? -sub : sub;
                return true;
            }
        }
        if (n->type == NodeType::CALL && n->children.size() == 2) {
            const ASTNode *fn = calleeName(n);
            if (fn && (fn->strValue == "single" || fn->strValue == "double")) {
                keel::f64 sub = 0.0;
                if (tryLiteralVal(n->children[1].get(), sub)) {
                    valOut = (fn->strValue == "single")
                        ? keel::as<keel::f64>(keel::as<keel::f32>(sub))
                        : sub;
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
        if (tryLiteralVal(n, lit)) {
            TreeInst inst;
            inst.op = TreeOpKind::ConstLit;
            inst.litVal = lit;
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
                if (plan.insts[r].op == TreeOpKind::ConstLit) {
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
                    if (s == "single" || s == "double") {
                        // Track explicit cast on non-literal subexpressions,
                        // and keep lowering inner tree if it contains array math.
                        const ASTNode *arg = n->children[1].get();
                        const keel::usize opsBefore = computeOps;
                        const keel::i32 inner = build(arg);
                        if (inner < 0) return -1;
                        if (computeOps > opsBefore && s == "single")
                            plan.hasInnerSingleCast = true;
                        else if (s == "double")
                            plan.hasInnerDoubleCast = true;
                        return inner;
                    }
                    TreeOpKind uKind = TreeOpKind::LoadOperand;
                    bool matchedUnary = true;
                    if (s == "sin") uKind = TreeOpKind::Sin;
                    else if (s == "cos") uKind = TreeOpKind::Cos;
                    else if (s == "exp") uKind = TreeOpKind::Exp;
                    else if (s == "tanh") uKind = TreeOpKind::Tanh;
                    else if (s == "log") uKind = TreeOpKind::LogPos;
                    else if (s == "sqrt") uKind = TreeOpKind::SqrtNonNeg;
                    else if (s == "abs") uKind = TreeOpKind::Abs;
                    else matchedUnary = false;
                    if (matchedUnary) {
                        const keel::i32 c = build(n->children[1].get());
                        if (c < 0) return -1;
                        TreeInst inst;
                        inst.op = uKind;
                        inst.lhs = c;
                        return addOrReuseInst(inst, n);
                    }
                } else if (n->children.size() == 3 && (s == "max" || s == "min")) {
                    const keel::i32 l = build(n->children[1].get());
                    if (l < 0) return -1;
                    const keel::i32 r = build(n->children[2].get());
                    if (r < 0) return -1;
                    TreeInst inst;
                    inst.op = (s == "max") ? TreeOpKind::Max : TreeOpKind::Min;
                    inst.lhs = l;
                    inst.rhs = r;
                    return addOrReuseInst(inst, n);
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

        // Root computes directly into out buffer when not reducing.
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

keel::Optional<Engine::TreeFusionMatch> matchTreeExpr(const ASTNode *node)
{
    if (!node) return keel::kNullOpt;
    // Fast structural filter: must be CALL or BINARY_OP or UNARY_OP `-`.
    if (node->type != NodeType::BINARY_OP && node->type != NodeType::CALL
        && !(node->type == NodeType::UNARY_OP && node->strValue == "-"))
        return keel::kNullOpt;

    TreeBuilder b;
    const ASTNode *expr = node;
    if (matchAllReduction(node, expr, b.plan.reduceKind, b.plan.reduceCast)) {
        // reduction outer matched
    } else {
        b.plan.reduceKind = ReduceOutKind::None;
        b.plan.reduceCast = CastMode::Auto;
        // Skip trivial top-level single/double wrap with no inner ops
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

    Engine::TreeFusionMatch m;
    m.planId = globalTreeRegistry().addPlan(keel::move(b.plan));
    m.operands = keel::move(b.operands);
    return m;
}

template <typename T>
struct OperandBinding {
    enum class Kind : keel::u8 { Contig = 0, Scalar, Lead1DBroad };
    Kind kind = Kind::Contig;
    const T *ptr = nullptr;
    T scalarVal = T{0};
    keel::usize broadLen = 0u;
};

template <typename T>
inline void evalArithTile(TreeOpKind op,
                          const T *__restrict pa, bool aScalar, T sa,
                          const T *__restrict pb, bool bScalar, T sb,
                          T *__restrict pd, keel::usize len) noexcept
{
    auto evalLoop = [&](auto fn) noexcept {
        if (!aScalar && !bScalar) {
            for (keel::usize i = 0u; i < len; ++i) pd[i] = fn(pa[i], pb[i]);
        } else if (!aScalar && bScalar) {
            for (keel::usize i = 0u; i < len; ++i) pd[i] = fn(pa[i], sb);
        } else if (aScalar && !bScalar) {
            for (keel::usize i = 0u; i < len; ++i) pd[i] = fn(sa, pb[i]);
        } else {
            const T c = fn(sa, sb);
            for (keel::usize i = 0u; i < len; ++i) pd[i] = c;
        }
    };

    switch (op) {
    case TreeOpKind::Add: evalLoop([](T x, T y) noexcept { return x + y; }); break;
    case TreeOpKind::Sub: evalLoop([](T x, T y) noexcept { return x - y; }); break;
    case TreeOpKind::Mul: evalLoop([](T x, T y) noexcept { return x * y; }); break;
    case TreeOpKind::Div: evalLoop([](T x, T y) noexcept { return x / y; }); break;
    case TreeOpKind::Max:
        evalLoop([](T x, T y) noexcept {
            if (keel::is_nan(x)) return y;
            if (keel::is_nan(y)) return x;
            return (x > y) ? x : y;
        });
        break;
    case TreeOpKind::Min:
        evalLoop([](T x, T y) noexcept {
            if (keel::is_nan(x)) return y;
            if (keel::is_nan(y)) return x;
            return (x < y) ? x : y;
        });
        break;
    default:
        break;
    }
}

template <typename T>
bool executeTreeTyped(const TreePlan &plan, const Value *operands, Value &out,
                      keel::Allocator *mr, const Value &primaryVal)
{
    const Dims &targetDims = primaryVal.dims();
    const keel::usize nTotal = targetDims.numel();
    constexpr ValueType vt = keel::IsSame<T, keel::f32> ? ValueType::SINGLE : ValueType::DOUBLE;

    OperandBinding<T> binds[kTreeMaxOperands];
    keel::usize bLead = 1u;
    const keel::usize leadDim = targetDims.dim(0);

    for (keel::usize k = 0u; k < plan.nOperands; ++k) {
        const Value &v = operands[k];
        if (v.isScalar()) {
            binds[k].kind = OperandBinding<T>::Kind::Scalar;
            binds[k].scalarVal = keel::as<T>(v.toScalar());
            continue;
        }
        if (v.dims() == targetDims) {
            binds[k].kind = OperandBinding<T>::Kind::Contig;
            if constexpr (keel::IsSame<T, keel::f32>)
                binds[k].ptr = v.singleData();
            else
                binds[k].ptr = v.doubleData();
            continue;
        }
        // Check leading-1D broadcast `[B, 1, 1, ...]` against `[B, H, W, ...]`
        bool allRestOnes = true;
        for (keel::i32 d = 1; d < v.dims().ndim(); ++d) {
            if (v.dims().dim(d) != 1u) { allRestOnes = false; break; }
        }
        if (allRestOnes && leadDim >= 2u && leadDim <= 256u && v.dims().dim(0) == leadDim) {
            binds[k].kind = OperandBinding<T>::Kind::Lead1DBroad;
            binds[k].broadLen = leadDim;
            if constexpr (keel::IsSame<T, keel::f32>)
                binds[k].ptr = v.singleData();
            else
                binds[k].ptr = v.doubleData();
            bLead = leadDim;
            continue;
        }
        return false;
    }

    // Verify special constraints on matrix `*`, `/`, and `.^ scalar`
    for (const TreeInst &in : plan.insts) {
        auto isOpScalar = [&](keel::i32 idx) noexcept -> bool {
            if (idx < 0) return false;
            const TreeInst &ch = plan.insts[keel::as<keel::usize>(idx)];
            if (ch.op == TreeOpKind::ConstLit) return true;
            if (ch.op == TreeOpKind::LoadOperand)
                return binds[keel::as<keel::usize>(ch.operandIdx)].kind == OperandBinding<T>::Kind::Scalar;
            return false;
        };
        if (in.reqScalarAny && !isOpScalar(in.lhs) && !isOpScalar(in.rhs))
            return false;
        if (in.reqScalarRhs && !isOpScalar(in.rhs))
            return false;
        if (in.op == TreeOpKind::PowScalar && !isOpScalar(in.rhs))
            return false;
    }

    const keel::usize tileSize = (bLead > 1u) ? ((kTreeTileBase / bLead) * bLead) : kTreeTileBase;
    const keel::usize nTiles = (nTotal + tileSize - 1u) / tileSize;

    // Count extra staging slots needed for Lead1DBroad operands (at most small count <= nOperands)
    keel::i32 broadSlots[kTreeMaxOperands];
    keel::usize totalSlots = plan.numSlots;
    for (keel::usize k = 0u; k < plan.nOperands; ++k) {
        if (binds[k].kind == OperandBinding<T>::Kind::Lead1DBroad) {
            broadSlots[k] = keel::as<keel::i32>(totalSlots++);
        } else {
            broadSlots[k] = -1;
        }
    }

    T *outArrPtr = nullptr;
    if (plan.reduceKind == ReduceOutKind::None) {
        if (!(out.isHeapType(vt) && out.heapRefCount() == 1 && out.dims() == targetDims)) {
            out = numkit::createLikeUninit(primaryVal, vt, mr);
        } else {
            bool aliasesInput = false;
            for (keel::usize k = 0u; k < plan.nOperands; ++k) {
                if (operands[k].hasHeap() && operands[k].rawData() == out.rawData()) {
                    aliasesInput = true;
                    break;
                }
            }
            if (aliasesInput)
                out = numkit::createLikeUninit(primaryVal, vt, mr);
        }
        outArrPtr = out.dataMut<T>();
    }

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

                // Populate any leading-1D broadcast staging buffers in L1 once per tile
                for (keel::usize k = 0u; k < plan.nOperands; ++k) {
                    if (broadSlots[k] >= 0) {
                        T *__restrict bdst = work + keel::as<keel::usize>(broadSlots[k]) * tileSize;
                        const T *__restrict bsrc = binds[k].ptr;
                        const keel::usize B = binds[k].broadLen;
                        // Since tileSize is a multiple of B, offset s is also a multiple of B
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
                    ptrOut = (ch.slot >= 0)
                        ? (work + keel::as<keel::usize>(ch.slot) * tileSize)
                        : (outArrPtr + s);
                };

                for (keel::usize ii = 0u; ii < nInsts; ++ii) {
                    const TreeInst &in = insts[ii];
                    if (in.op == TreeOpKind::LoadOperand || in.op == TreeOpKind::ConstLit)
                        continue;

                    T *__restrict pd = (in.slot >= 0)
                        ? (work + keel::as<keel::usize>(in.slot) * tileSize)
                        : (outArrPtr + s);

                    const T *pa = nullptr;
                    bool sa = false;
                    T va{0};
                    resolvePtrScalar(in.lhs, pa, sa, va);

                    switch (in.op) {
                    case TreeOpKind::Neg: {
                        if (sa) {
                            const T nv = -va;
                            for (keel::usize i = 0u; i < len; ++i) pd[i] = nv;
                        } else {
                            for (keel::usize i = 0u; i < len; ++i) pd[i] = -pa[i];
                        }
                        break;
                    }
                    case TreeOpKind::Sqr: {
                        if (sa) {
                            const T v2 = va * va;
                            for (keel::usize i = 0u; i < len; ++i) pd[i] = v2;
                        } else {
                            for (keel::usize i = 0u; i < len; ++i) { const T v = pa[i]; pd[i] = v * v; }
                        }
                        break;
                    }
                    case TreeOpKind::Sin:
                    case TreeOpKind::Cos:
                    case TreeOpKind::Exp:
                    case TreeOpKind::Tanh:
                    case TreeOpKind::Abs: {
                        const T *pin = pa;
                        if (sa) {
                            for (keel::usize i = 0u; i < len; ++i) pd[i] = va;
                            pin = pd;
                        }
                        if (in.op == TreeOpKind::Sin) keel::vmath::sin(pin, pd, len);
                        else if (in.op == TreeOpKind::Cos) keel::vmath::cos(pin, pd, len);
                        else if (in.op == TreeOpKind::Exp) keel::vmath::exp(pin, pd, len);
                        else if (in.op == TreeOpKind::Tanh) keel::vmath::tanh(pin, pd, len);
                        else keel::vmath::abs(pin, pd, len);
                        break;
                    }
                    case TreeOpKind::SqrtNonNeg: {
                        const T *pin = pa;
                        if (sa) {
                            if (va < T{0}) { domainBail.store(true); return; }
                            for (keel::usize i = 0u; i < len; ++i) pd[i] = va;
                            pin = pd;
                        } else {
                            for (keel::usize i = 0u; i < len; ++i) {
                                if (pin[i] < T{0}) { domainBail.store(true); return; }
                            }
                        }
                        keel::vmath::sqrt(pin, pd, len);
                        break;
                    }
                    case TreeOpKind::LogPos: {
                        const T *pin = pa;
                        if (sa) {
                            if (va < T{0}) { domainBail.store(true); return; }
                            for (keel::usize i = 0u; i < len; ++i) pd[i] = va;
                            pin = pd;
                        } else {
                            for (keel::usize i = 0u; i < len; ++i) {
                                if (pin[i] < T{0}) { domainBail.store(true); return; }
                            }
                        }
                        keel::vmath::log(pin, pd, len);
                        break;
                    }
                    case TreeOpKind::PowScalar: {
                        const T *pb = nullptr;
                        bool sb = false;
                        T vb{0};
                        resolvePtrScalar(in.rhs, pb, sb, vb);
                        keel::unused(pb);
                        if (!sb) { domainBail.store(true); return; }
                        const keel::f64 ed = keel::as<keel::f64>(vb);
                        const bool isInt = (ed == keel::floor(ed));
                        const T *pin = pa;
                        if (sa) {
                            if (!isInt && va < T{0}) { domainBail.store(true); return; }
                            for (keel::usize i = 0u; i < len; ++i) pd[i] = va;
                            pin = pd;
                        } else if (!isInt) {
                            for (keel::usize i = 0u; i < len; ++i) {
                                if (pin[i] < T{0}) { domainBail.store(true); return; }
                            }
                        }
                        keel::vmath::pow_scalar<T>(pin, vb, pd, len);
                        break;
                    }
                    case TreeOpKind::Add:
                    case TreeOpKind::Sub:
                    case TreeOpKind::Mul:
                    case TreeOpKind::Div:
                    case TreeOpKind::Max:
                    case TreeOpKind::Min: {
                        const T *pb = nullptr;
                        bool sb = false;
                        T vb{0};
                        resolvePtrScalar(in.rhs, pb, sb, vb);
                        evalArithTile<T>(in.op, pa, sa, va, pb, sb, vb, pd, len);
                        break;
                    }
                    default:
                        break;
                    }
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
            out.singleDataMut()[0] = keel::as<keel::f32>(val);
        } else {
            out = Value::scalar(val, mr);
        }
    }
    return true;
}

bool execTreePlan(keel::usize planId, const Value *operands, keel::usize nOperands,
                  Value &out, keel::Allocator *mr)
{
    const TreePlan *plan = globalTreeRegistry().getPlan(planId);
    if (!plan || plan->nOperands != nOperands || nOperands == 0u)
        return false;

    const Value *primary = nullptr;
    bool hasSingleArr = false;
    bool hasDoubleArr = false;
    for (keel::usize k = 0u; k < nOperands; ++k) {
        const Value &v = operands[k];
        if (v.isSparse() || v.isComplex() || v.isEmpty())
            return false;
        const ValueType vt = v.type();
        if (vt != ValueType::DOUBLE && vt != ValueType::SINGLE)
            return false;
        if (!v.isScalar()) {
            if (!primary || v.numel() > primary->numel())
                primary = &v;
            if (vt == ValueType::SINGLE) hasSingleArr = true;
            else hasDoubleArr = true;
        }
    }
    if (!primary || primary->numel() < kTreeMinElems)
        return false;
    if (hasSingleArr && hasDoubleArr)
        return false; // mixed-precision array fallback for exact coercion

    if (hasSingleArr) {
        if (plan->hasInnerDoubleCast)
            return false;
        return executeTreeTyped<keel::f32>(*plan, operands, out, mr, *primary);
    }
    if (plan->hasInnerSingleCast)
        return false;
    // Also check if any non-array scalar operand is SINGLE with DOUBLE arrays
    for (keel::usize k = 0u; k < nOperands; ++k) {
        if (operands[k].isScalar() && operands[k].type() == ValueType::SINGLE)
            return false;
    }
    return executeTreeTyped<keel::f64>(*plan, operands, out, mr, *primary);
}

} // namespace

void installTreeFusion(Engine &engine)
{
    engine.setTreeFusion(
        [](const ASTNode *node) { return matchTreeExpr(node); },
        [](keel::usize planId, const Value *operands, keel::usize nOperands,
           Value &out, keel::Allocator *mr) {
            return execTreePlan(planId, operands, nOperands, out, mr);
        });
}

} // namespace numkit
