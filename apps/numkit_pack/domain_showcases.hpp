// SPDX-License-Identifier: 0BSD
// apps/numkit_pack/domain_showcases.hpp — Concise showcase scripts embedded into official toolbox `.nkpkg` archives.
#pragma once

#include <keel/string.h>

namespace numkit_pack_detail {

[[nodiscard]] inline keel::String domainShowcaseScript(keel::StringRef tb, keel::String &outFilename)
{
    if (tb == "control") {
        outFilename = keel::String::from("lti_step_bode_demo.m");
        return keel::String::from(
            "%% Control Systems — Second-Order LTI Step & Frequency Response\n"
            "wn = 8.0; zeta = 0.28;\n"
            "sys = tf([wn^2], [1, 2*zeta*wn, wn^2]);\n"
            "[y, t] = step(sys, linspace(0, 2.5, 300));\n"
            "figure('Name', 'Control — Underdamped Step Response', 'NumberTitle', 'off');\n"
            "plot(t, y, 'LineWidth', 1.8);\n"
            "grid on; xlabel('Time (s)'); ylabel('Amplitude');\n"
            "title('Second-Order Plant Step Response (\\omega_n = 8 rad/s, \\zeta = 0.28)');\n"
        );
    }
    if (tb == "stats") {
        outFilename = keel::String::from("distributions_pca_demo.m");
        return keel::String::from(
            "%% Statistics — Normal PDF/CDF & Principal Component Analysis\n"
            "x = linspace(-4, 4, 240);\n"
            "figure('Name', 'Statistics — Gaussian PDF & CDF', 'NumberTitle', 'off');\n"
            "plot(x, normpdf(x, 0, 1), 'LineWidth', 1.8, 'DisplayName', 'PDF N(0,1)');\n"
            "hold on;\n"
            "plot(x, normcdf(x, 0, 1), '--', 'LineWidth', 1.5, 'DisplayName', 'CDF N(0,1)');\n"
            "grid on; xlabel('x'); ylabel('Density / Probability');\n"
            "title('Standard Normal PDF & CDF'); legend('show');\n"
        );
    }
    if (tb == "wavelet") {
        outFilename = keel::String::from("wavelet_denoise_demo.m");
        return keel::String::from(
            "%% Wavelets — Multiresolution DWT Signal Decomposition\n"
            "rng(7);\n"
            "t = linspace(0, 1, 512);\n"
            "clean = sin(2*pi*5*t) + 0.5*sin(2*pi*19*t);\n"
            "noisy = clean + 0.22*randn(size(t));\n"
            "[cA, cD] = dwt(noisy, 'db4');\n"
            "rec = idwt(cA, zeros(size(cD)), 'db4');\n"
            "figure('Name', 'Wavelets — db4 Approximation Reconstruction', 'NumberTitle', 'off');\n"
            "plot(t, noisy, 'Color', [0.45 0.5 0.6], 'DisplayName', 'Noisy'); hold on;\n"
            "plot(t, rec(1:numel(t)), 'LineWidth', 1.8, 'DisplayName', 'db4 Approximation');\n"
            "grid on; title('Wavelet Denoising Preview'); legend('show');\n"
        );
    }
    if (tb == "comm") {
        outFilename = keel::String::from("qam16_awgn_constellation.m");
        return keel::String::from(
            "%% Communications — 16-QAM Constellation over AWGN Channel\n"
            "rng(42);\n"
            "M = 16;\n"
            "syms = randi([0, M - 1], 600, 1);\n"
            "tx = qammod(syms, M, 'UnitAveragePower', true);\n"
            "rx = awgn(tx, 18, 'measured');\n"
            "figure('Name', 'Communications — 16-QAM Constellation (18 dB SNR)', 'NumberTitle', 'off');\n"
            "scatter(real(rx), imag(rx), 18, 'filled');\n"
            "grid on; axis equal; xlabel('In-Phase (I)'); ylabel('Quadrature (Q)');\n"
            "title('16-QAM Received Constellation (SNR = 18 dB)');\n"
        );
    }
    if (tb == "image") {
        outFilename = keel::String::from("image_filtering_edges_demo.m");
        return keel::String::from(
            "%% Image Processing — Synthetic Target Gaussian Blur & Sobel Gradient\n"
            "[X, Y] = meshgrid(linspace(-1, 1, 128), linspace(-1, 1, 128));\n"
            "img = double((X.^2 + Y.^2) < 0.42^2) + 0.5 * double(abs(X) < 0.15 & abs(Y) < 0.7);\n"
            "blurred = imgaussfilt(img, 2.0);\n"
            "edges = edge(blurred, 'sobel');\n"
            "figure('Name', 'Image Processing — Gaussian Smooth & Sobel Edges', 'NumberTitle', 'off');\n"
            "subplot(1, 2, 1); imagesc(blurred); axis image; title('Gaussian Filtered');\n"
            "subplot(1, 2, 2); imagesc(double(edges)); axis image; title('Sobel Edge Map');\n"
        );
    }
    if (tb == "cas") {
        outFilename = keel::String::from("symbolic_calculus_demo.m");
        return keel::String::from(
            "%% Symbolic Math (CAS) — Exact Differentiation & Simplification\n"
            "x = sym('x');\n"
            "f = sin(x)^2 * exp(-x);\n"
            "df = simplify(diff(f, x));\n"
            "fprintf('f(x)  = %s\\n', char(f));\n"
            "fprintf('df/dx = %s\\n', char(df));\n"
        );
    }
    outFilename.clear();
    return {};
}

} // namespace numkit_pack_detail
