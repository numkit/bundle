#pragma once
// include/numkit/bundle/nk_aot_dsp.hpp
// Zero-Engine PureKeel AOT wrappers over keel::fft and stem::signal for .nk `dsp` / `signal` modules.

#include <keel/fft.h>
#include <stem/signal.h>
#include <numkit/nk_codegen/rt/tensor.hpp>

namespace numkit::nk_aot {

namespace rt = numkit::nk_codegen::rt;

inline rt::Tensor<rt::c128> dspFft(const rt::Tensor<keel::f64> &x) {
    const keel::usize n = x.numel();
    rt::Tensor<rt::c128> out = rt::Tensor<rt::c128>::uninitNd(x.dims.as_ref());
    if (n > 0u) {
        const keel::Error err = keel::fft::fft_1d_real(x.span(), keel::fft::FftNormalization::None, out.spanMut());
        if (err.is_err()) rt::raiseError("dsp:fft_error", "keel::fft::fft_1d_real failed");
    }
    return rt::stampRank(keel::move(out), x.logicalRank());
}

inline rt::Tensor<rt::c128> dspFft(const rt::Tensor<rt::c128> &x) {
    const keel::usize n = x.numel();
    rt::Tensor<rt::c128> out = rt::Tensor<rt::c128>::uninitNd(x.dims.as_ref());
    if (n > 0u) {
        const keel::Error err = keel::fft::fft_1d(x.span(), keel::fft::FftNormalization::None, out.spanMut());
        if (err.is_err()) rt::raiseError("dsp:fft_error", "keel::fft::fft_1d failed");
    }
    return rt::stampRank(keel::move(out), x.logicalRank());
}

inline rt::Tensor<rt::c128> dspIfft(const rt::Tensor<rt::c128> &x) {
    const keel::usize n = x.numel();
    rt::Tensor<rt::c128> out = rt::Tensor<rt::c128>::uninitNd(x.dims.as_ref());
    if (n > 0u) {
        const keel::Error err = keel::fft::ifft_1d(x.span(), keel::fft::FftNormalization::Backward, out.spanMut());
        if (err.is_err()) rt::raiseError("dsp:ifft_error", "keel::fft::ifft_1d failed");
    }
    return rt::stampRank(keel::move(out), x.logicalRank());
}

inline rt::Tensor<keel::f64> dspHann(keel::i64 n) {
    if (n < 0) rt::raiseError("dsp:invalid_len", "Window length must be >= 0");
    const keel::usize sh[2] = {keel::as<keel::usize>(n), 1u};
    rt::Tensor<keel::f64> out = rt::Tensor<keel::f64>::uninitNd(keel::ArrayRef<keel::usize>(sh, 2u));
    if (n > 0) stem::signal::hann(out.spanMut());
    return rt::stampRank(keel::move(out), 2u);
}

inline rt::Tensor<keel::f64> dspHamming(keel::i64 n) {
    if (n < 0) rt::raiseError("dsp:invalid_len", "Window length must be >= 0");
    const keel::usize sh[2] = {keel::as<keel::usize>(n), 1u};
    rt::Tensor<keel::f64> out = rt::Tensor<keel::f64>::uninitNd(keel::ArrayRef<keel::usize>(sh, 2u));
    if (n > 0) stem::signal::hamming(out.spanMut());
    return rt::stampRank(keel::move(out), 2u);
}

inline rt::Tensor<keel::f64> dspBlackman(keel::i64 n) {
    if (n < 0) rt::raiseError("dsp:invalid_len", "Window length must be >= 0");
    const keel::usize sh[2] = {keel::as<keel::usize>(n), 1u};
    rt::Tensor<keel::f64> out = rt::Tensor<keel::f64>::uninitNd(keel::ArrayRef<keel::usize>(sh, 2u));
    if (n > 0) stem::signal::blackman(out.spanMut());
    return rt::stampRank(keel::move(out), 2u);
}

inline rt::Tensor<keel::f64> dspBartlett(keel::i64 n) {
    if (n < 0) rt::raiseError("dsp:invalid_len", "Window length must be >= 0");
    const keel::usize sh[2] = {keel::as<keel::usize>(n), 1u};
    rt::Tensor<keel::f64> out = rt::Tensor<keel::f64>::uninitNd(keel::ArrayRef<keel::usize>(sh, 2u));
    if (n > 0) stem::signal::bartlett(out.spanMut());
    return rt::stampRank(keel::move(out), 2u);
}

inline rt::Tensor<keel::f64> dspKaiser(keel::i64 n, keel::f64 beta = 0.5) {
    if (n < 0) rt::raiseError("dsp:invalid_len", "Window length must be >= 0");
    const keel::usize sh[2] = {keel::as<keel::usize>(n), 1u};
    rt::Tensor<keel::f64> out = rt::Tensor<keel::f64>::uninitNd(keel::ArrayRef<keel::usize>(sh, 2u));
    if (n > 0) {
        const keel::Error err = stem::signal::kaiser(beta, out.spanMut());
        if (err.is_err()) rt::raiseError("dsp:invalid_arg", "stem::signal::kaiser failed");
    }
    return rt::stampRank(keel::move(out), 2u);
}

inline rt::Tensor<keel::f64> dspFlattopwin(keel::i64 n) {
    if (n < 0) rt::raiseError("dsp:invalid_len", "Window length must be >= 0");
    const keel::usize sh[2] = {keel::as<keel::usize>(n), 1u};
    rt::Tensor<keel::f64> out = rt::Tensor<keel::f64>::uninitNd(keel::ArrayRef<keel::usize>(sh, 2u));
    if (n > 0) stem::signal::flattopwin(out.spanMut());
    return rt::stampRank(keel::move(out), 2u);
}

} // namespace numkit::nk_aot
