// L1-tile scalar/vector instruction evaluation helpers for TreeFusion.
#pragma once

#include "fusion/tree_fusion_plan.hpp"

namespace numkit::tree_fusion_detail {

template <typename T>
inline T scalarMod(T a, T b) noexcept
{
    if (b == T{0}) return a;
    T r = a - keel::floor(a / b) * b;
    return r;
}

template <typename T>
inline T scalarRem(T a, T b) noexcept
{
    if (b == T{0}) return keel::Limits<T>::quiet_nan();
    return keel::fmod(a, b);
}

template <typename T>
inline void evalBinaryTile(TreeOpKind op,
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
    case TreeOpKind::Mod:
        if (!aScalar && !bScalar) keel::vmath::mod<T>(pa, pb, pd, len);
        else if (!aScalar && bScalar) keel::vmath::mod_scalar<T>(pa, sb, pd, len);
        else if (aScalar && !bScalar) keel::vmath::scalar_mod<T>(sa, pb, pd, len);
        else {
            const T c = scalarMod(sa, sb);
            for (keel::usize i = 0u; i < len; ++i) pd[i] = c;
        }
        break;
    case TreeOpKind::Rem:
        if (!aScalar && !bScalar) keel::vmath::rem<T>(pa, pb, pd, len);
        else if (!aScalar && bScalar) keel::vmath::rem_scalar<T>(pa, sb, pd, len);
        else if (aScalar && !bScalar) keel::vmath::scalar_rem<T>(sa, pb, pd, len);
        else {
            const T c = scalarRem(sa, sb);
            for (keel::usize i = 0u; i < len; ++i) pd[i] = c;
        }
        break;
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
inline bool evalTileInstruction(const TreeInst &in, const T *pa, bool sa, T va,
                                const T *pb, bool sb, T vb,
                                T *__restrict pd, keel::usize len) noexcept
{
    switch (in.op) {
    case TreeOpKind::Neg:
        if (sa) {
            const T nv = -va;
            for (keel::usize i = 0u; i < len; ++i) pd[i] = nv;
        } else {
            for (keel::usize i = 0u; i < len; ++i) pd[i] = -pa[i];
        }
        return true;
    case TreeOpKind::Sqr:
        if (sa) {
            const T v2 = va * va;
            for (keel::usize i = 0u; i < len; ++i) pd[i] = v2;
        } else {
            for (keel::usize i = 0u; i < len; ++i) { const T v = pa[i]; pd[i] = v * v; }
        }
        return true;
    case TreeOpKind::Sin:
    case TreeOpKind::Cos:
    case TreeOpKind::Exp:
    case TreeOpKind::Tanh:
    case TreeOpKind::Abs:
    case TreeOpKind::Floor:
    case TreeOpKind::Ceil:
    case TreeOpKind::Round:
    case TreeOpKind::Fix: {
        const T *pin = pa;
        if (sa) {
            for (keel::usize i = 0u; i < len; ++i) pd[i] = va;
            pin = pd;
        }
        if (in.op == TreeOpKind::Sin) keel::vmath::sin(pin, pd, len);
        else if (in.op == TreeOpKind::Cos) keel::vmath::cos(pin, pd, len);
        else if (in.op == TreeOpKind::Exp) keel::vmath::exp(pin, pd, len);
        else if (in.op == TreeOpKind::Tanh) keel::vmath::tanh(pin, pd, len);
        else if (in.op == TreeOpKind::Abs) keel::vmath::abs(pin, pd, len);
        else if (in.op == TreeOpKind::Floor) keel::vmath::floor(pin, pd, len);
        else if (in.op == TreeOpKind::Ceil) keel::vmath::ceil(pin, pd, len);
        else if (in.op == TreeOpKind::Round) keel::vmath::round(pin, pd, len);
        else keel::vmath::trunc(pin, pd, len);
        return true;
    }
    case TreeOpKind::SqrtNonNeg: {
        const T *pin = pa;
        if (sa) {
            if (va < T{0}) return false;
            for (keel::usize i = 0u; i < len; ++i) pd[i] = va;
            pin = pd;
        } else {
            for (keel::usize i = 0u; i < len; ++i) {
                if (pin[i] < T{0}) return false;
            }
        }
        keel::vmath::sqrt(pin, pd, len);
        return true;
    }
    case TreeOpKind::LogPos: {
        const T *pin = pa;
        if (sa) {
            if (va < T{0}) return false;
            for (keel::usize i = 0u; i < len; ++i) pd[i] = va;
            pin = pd;
        } else {
            for (keel::usize i = 0u; i < len; ++i) {
                if (pin[i] < T{0}) return false;
            }
        }
        keel::vmath::log(pin, pd, len);
        return true;
    }
    case TreeOpKind::PowScalar: {
        if (!sb) return false;
        const keel::f64 ed = keel::as<keel::f64>(vb);
        const bool isInt = (ed == keel::floor(ed));
        const T *pin = pa;
        if (sa) {
            if (!isInt && va < T{0}) return false;
            for (keel::usize i = 0u; i < len; ++i) pd[i] = va;
            pin = pd;
        } else if (!isInt) {
            for (keel::usize i = 0u; i < len; ++i) {
                if (pin[i] < T{0}) return false;
            }
        }
        keel::vmath::pow_scalar<T>(pin, vb, pd, len);
        return true;
    }
    case TreeOpKind::Add:
    case TreeOpKind::Sub:
    case TreeOpKind::Mul:
    case TreeOpKind::Div:
    case TreeOpKind::Mod:
    case TreeOpKind::Rem:
    case TreeOpKind::Max:
    case TreeOpKind::Min:
        evalBinaryTile<T>(in.op, pa, sa, va, pb, sb, vb, pd, len);
        return true;
    default:
        return true;
    }
}

} // namespace numkit::tree_fusion_detail
