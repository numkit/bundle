#pragma once
// src/fusion/rules_ast_purity.hpp
//
// Pure AST expression matchers for element-wise fusion rules.

#include <keel/array.h>
#include <keel/core.h>
#include <keel/optional.h>
#include <numkit/m_lang/ast.hpp>
#include <numkit/m_lang/fusion_rule.hpp>
#include <numkit/m_lang/lang.hpp>

namespace numkit::fusion_detail {

using m_lang::ASTNode;
using m_lang::NodeType;
using m_lang::FusionRule;
using m_lang::TreeFusionMatch;
using m_lang::isBuiltinConstant;
using m_lang::isPseudoVar;
using m_lang::isBuiltinName;

// A leaf whose re-evaluation is free and side-effect-free, so that a declined
// kernel can fall back to the normal per-op path without re-running effects.
inline bool isPureLeaf(const ASTNode *n)
{
    switch (n->type) {
    case NodeType::IDENTIFIER:
    case NodeType::NUMBER_LITERAL:
    case NodeType::IMAG_LITERAL:
    case NodeType::BOOL_LITERAL:
        return true;
    case NodeType::MATRIX_LITERAL:
        return n->children.empty();
    case NodeType::FIELD_ACCESS: // s.f / a.b.c over a pure root
        return !n->children.empty() && isPureLeaf(n->children[0].get());
    case NodeType::UNARY_OP: // -leaf (negation is pure + exact)
        return n->strValue == "-" && !n->children.empty() &&
               isPureLeaf(n->children[0].get());
    default:
        return false;
    }
}

// CALL whose callee is a bare identifier -> return that name node, else null.
inline const ASTNode *calleeName(const ASTNode *node)
{
    if (node->type != NodeType::CALL || node->children.empty())
        return nullptr;
    const ASTNode *callee = node->children[0].get();
    return callee->type == NodeType::IDENTIFIER ? callee : nullptr;
}

// Pure scalar/array subexpression safe to pre-evaluate once into a register for FUSE_EWISE
// (leaves, pure arithmetic, x(:), local subscript x(1), and pure math/reduction builtins).
inline bool isPureScalarOrFusableSubexpr(const ASTNode *n, keel::i32 depth = 0)
{
    if (!n || depth > 8)
        return false;
    if (isPureLeaf(n))
        return true;
    if (n->type == NodeType::COLON_EXPR) {
        for (const auto &ch : n->children)
            if (!isPureScalarOrFusableSubexpr(ch.get(), depth + 1))
                return false;
        return true;
    }
    if (n->type == NodeType::UNARY_OP && n->children.size() == 1) {
        const auto &op = n->strValue;
        if (op == "-" || op == "+" || op == "'" || op == ".'")
            return isPureScalarOrFusableSubexpr(n->children[0].get(), depth + 1);
        return false;
    }
    if (n->type == NodeType::BINARY_OP && n->children.size() == 2) {
        const auto &op = n->strValue;
        if (op == "+" || op == "-" || op == "*" || op == ".*" || op == "/" || op == "./")
            return isPureScalarOrFusableSubexpr(n->children[0].get(), depth + 1) &&
                   isPureScalarOrFusableSubexpr(n->children[1].get(), depth + 1);
        return false;
    }
    if (n->type == NodeType::INDEX && !n->children.empty() &&
        n->children[0]->type == NodeType::IDENTIFIER) {
        for (keel::usize k = 1; k < n->children.size(); ++k)
            if (!isPureScalarOrFusableSubexpr(n->children[k].get(), depth + 1))
                return false;
        return true;
    }
    if (n->type == NodeType::CALL && !n->children.empty()) {
        if (n->children.size() == 2 && n->children[1]->type == NodeType::COLON_EXPR &&
            n->children[1]->children.empty())
            return isPureLeaf(n->children[0].get());
        const ASTNode *fn = calleeName(n);
        if (!fn)
            return false;
        const auto &s = fn->strValue;
        if (s == "max" || s == "min" || s == "abs" || s == "sqrt" ||
            s == "floor" || s == "ceil" || s == "fix" || s == "round" ||
            s == "mod" || s == "rem" || s == "log" || s == "tanh" ||
            s == "single" || s == "double" ||
            s == "sum" || s == "mean" || s == "numel" || s == "length" || s == "size" ||
            s == "eps" || s == "reshape" || s == "real" || s == "imag" || s == "conj" ||
            s == "angle" || s == "sin" || s == "cos" || s == "exp") {
            for (keel::usize k = 1; k < n->children.size(); ++k)
                if (!isPureScalarOrFusableSubexpr(n->children[k].get(), depth + 1))
                    return false;
            return true;
        }
        // Also permit `v(idx)` when `v` is a local variable (validated by compiler's isKnownSubtree)
        // and all subscript args are pure leaves/colons.
        bool allIdxLeaf = (n->children.size() >= 2);
        for (keel::usize k = 1; k < n->children.size() && allIdxLeaf; ++k) {
            const ASTNode *ak = n->children[k].get();
            if (!isPureLeaf(ak) && !(ak && ak->type == NodeType::COLON_EXPR && ak->children.empty()))
                allIdxLeaf = false;
        }
        if (allIdxLeaf)
            return true;
    }
    return false;
}

inline bool isPureFusableExpr(const ASTNode *n, keel::i32 depth = 0)
{
    if (!n || depth > 8)
        return false;
    if (isPureLeaf(n))
        return true;
    if (n->type == NodeType::UNARY_OP && n->children.size() == 1) {
        const auto &op = n->strValue;
        if (op == "-" || op == "+" || op == "'" || op == ".'")
            return isPureFusableExpr(n->children[0].get(), depth + 1);
        return false;
    }
    if (n->type == NodeType::BINARY_OP && n->children.size() == 2) {
        const auto &op = n->strValue;
        if (op == "+" || op == "-" || op == "*" || op == ".*" || op == "/" || op == "./")
            return isPureFusableExpr(n->children[0].get(), depth + 1) &&
                   isPureFusableExpr(n->children[1].get(), depth + 1);
        return false;
    }
    if (n->type == NodeType::CALL && !n->children.empty()) {
        if (n->children.size() == 2 && n->children[1]->type == NodeType::COLON_EXPR &&
            n->children[1]->children.empty())
            return isPureLeaf(n->children[0].get());
        const ASTNode *fn = calleeName(n);
        if (!fn)
            return false;
        const auto &s = fn->strValue;
        if (s == "reshape" || s == "real" || s == "imag" || s == "conj") {
            for (keel::usize k = 1; k < n->children.size(); ++k)
                if (!isPureFusableExpr(n->children[k].get(), depth + 1))
                    return false;
            return true;
        }
    }
    return false;
}

// node iff it is a binary operator `op` with two children, else null.
inline const ASTNode *asBinOp(const ASTNode *node, keel::StringRef op)
{
    if (node->type == NodeType::BINARY_OP && node->children.size() == 2 &&
        node->strValue == op)
        return node;
    return nullptr;
}

// node iff it is a product (`.*` or `*`) of two pure leaves, else null.
inline const ASTNode *asPureProduct(const ASTNode *node)
{
    if (node->type != NodeType::BINARY_OP || node->children.size() != 2)
        return nullptr;
    if (node->strValue != ".*" && node->strValue != "*")
        return nullptr;
    if (!isPureLeaf(node->children[0].get()) || !isPureLeaf(node->children[1].get()))
        return nullptr;
    return node;
}


} // namespace numkit::fusion_detail
