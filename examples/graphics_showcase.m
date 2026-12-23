%% Comprehensive Graphics & Plotting Showcase
% Self-contained demonstration of 2D, statistical, field/image, 3D, polar,
% logarithmic, dual-axis, tiled, and heatmap visualizations using portable
% core `.m` syntax (no external toolboxes required).
%
% Run the entire script (F5) to open all 7 showcase figures, or step through
% individual `%%` sections (Ctrl+Enter) one figure at a time.

clear; clc; close all;
rng(42);

fprintf('Building 7 graphics showcase figures...\n');

%% ========================================================================
%  Figure 1: 2D Line, Discrete, Area, Error, Dual-Axis & Geometric Shapes
%  ========================================================================
fig1 = figure('Name', '1 - 2D Curves, Discrete & Dual-Axis', ...
              'NumberTitle', 'off', ...
              'Position', [60, 80, 1280, 760]);

t = linspace(0, 4 * pi, 160);
env = exp(-0.14 * t);

% 1.1 Multi-series plot with styles, markers, minor grid, subtitle & legend
ax11 = subplot(2, 3, 1);
plot(ax11, t, env .* cos(t), '-', 'LineWidth', 1.8, 'DisplayName', 'Damped cos');
hold(ax11, 'on');
plot(ax11, t, env, '--', 'LineWidth', 1.3, 'DisplayName', '+Envelope');
plot(ax11, t, -env, ':', 'LineWidth', 1.3, 'DisplayName', '-Envelope');
idxMk = 1:14:numel(t);
plot(ax11, t(idxMk), env(idxMk) .* cos(t(idxMk)), 'o', ...
     'MarkerSize', 5, 'MarkerFaceColor', [0.85, 0.33, 0.10], ...
     'DisplayName', 'Samples');
hold(ax11, 'off');
grid(ax11, 'on');
grid(ax11, 'minor');
xlim(ax11, [0, 4 * pi]);
ylim(ax11, [-1.15, 1.15]);
title(ax11, 'Multi-Series Plot & Markers');
subtitle(ax11, 'Underdamped harmonic oscillator');
xlabel(ax11, 'Time (s)');
ylabel(ax11, 'Amplitude');
legend(ax11, 'Location', 'northeast');

% 1.2 Discrete DSP: stairs (ZOH) + stem + xline/yline thresholds
ax12 = subplot(2, 3, 2);
n = 0:18;
hImp = (0.82 .^ n) .* sin(0.45 * pi * n + 0.3);
stairs(ax12, n, hImp, '-', 'LineWidth', 1.4, 'DisplayName', 'ZOH (stairs)');
hold(ax12, 'on');
stem(ax12, n, hImp, 'filled', 'LineWidth', 1.2, 'MarkerSize', 4.5, ...
     'DisplayName', 'Impulse (stem)');
yline(ax12, 0.25, '--', 'Upper', 'HandleVisibility', 'off');
yline(ax12, -0.25, '--', 'Lower', 'HandleVisibility', 'off');
xline(ax12, 6, ':', 't = 6', 'HandleVisibility', 'off');
hold(ax12, 'off');
grid(ax12, 'on');
xlim(ax12, [-0.5, 18.5]);
ylim(ax12, [-0.85, 1.05]);
title(ax12, 'Discrete Stem, Stairs & Reference Lines');
xlabel(ax12, 'Sample n');
ylabel(ax12, 'h[n]');
legend(ax12, 'Location', 'northeast');

% 1.3 Stacked / translucent area chart
ax13 = subplot(2, 3, 3);
xArea = linspace(0, 10, 120)';
A = [0.9 * exp(-0.15 * xArea) .* (1 + 0.3 * sin(1.5 * xArea)), ...
     0.6 * (1 - exp(-0.35 * xArea)) .* (1 + 0.2 * cos(xArea)), ...
     0.35 + 0.2 * sin(0.7 * xArea)];
hArea = area(ax13, xArea, A, 'FaceAlpha', 0.78, 'LineWidth', 1.0);
grid(ax13, 'on');
xlim(ax13, [0, 10]);
title(ax13, 'Stacked Area Decomposition');
xlabel(ax13, 'Time (s)');
ylabel(ax13, 'Power Budget (W)');
legend(ax13, {'Core', 'Memory', 'I/O'}, 'Location', 'northeast');

% 1.4 Errorbar + analytical fit + text annotation
ax14 = subplot(2, 3, 4);
xErr = linspace(0.5, 9.5, 10);
yTrue = 2.4 * log(xErr + 1) + 0.4;
sigma = 0.16 + 0.05 * rand(size(xErr));
yMeas = yTrue + sigma .* randn(size(xErr));
xFine = linspace(0.2, 10, 120);
plot(ax14, xFine, 2.4 * log(xFine + 1) + 0.4, '-', 'LineWidth', 1.6, ...
     'DisplayName', 'Model fit');
hold(ax14, 'on');
errorbar(ax14, xErr, yMeas, sigma, 'o', 'LineWidth', 1.3, ...
         'MarkerSize', 5, 'MarkerFaceColor', [0.0, 0.45, 0.74], ...
         'DisplayName', 'Measured \pm1\sigma');
text(ax14, 0.7, 5.6, 'y = 2.4 ln(x + 1) + 0.4', 'FontSize', 9);
hold(ax14, 'off');
grid(ax14, 'on');
xlim(ax14, [0, 10.2]);
title(ax14, 'Error Bars & Text Callout');
xlabel(ax14, 'Input Level');
ylabel(ax14, 'Response');
legend(ax14, 'Location', 'southeast');

% 1.5 Function plot (fplot) + filled confidence band (fill/patch) + rectangle
ax15 = subplot(2, 3, 5);
xf = linspace(-3, 3, 150);
yf = sin(2 * xf) ./ (1 + 0.4 * xf.^2);
band = 0.18 + 0.04 * cos(xf).^2;
hBand = fill(ax15, [xf, fliplr(xf)], [yf + band, fliplr(yf - band)], ...
             [0.30, 0.65, 0.95], 'FaceAlpha', 0.28, 'EdgeColor', 'none', ...
             'DisplayName', '95% Band');
hold(ax15, 'on');
hFp = fplot(ax15, @(x) sin(2 .* x) ./ (1 + 0.4 .* x.^2), [-3, 3], ...
            'LineWidth', 1.8, 'DisplayName', 'fplot f(x)');
rectangle(ax15, 'Position', [0.35, 0.42, 0.95, 0.56], ...
          'Curvature', [0.25, 0.25], 'LineStyle', '--', 'LineWidth', 1.2);
text(ax15, 0.45, 1.06, 'Peak ROI', 'FontSize', 8.5);
hold(ax15, 'off');
grid(ax15, 'on');
xlim(ax15, [-3, 3]);
ylim(ax15, [-1.25, 1.25]);
title(ax15, 'fplot, Shaded Patch & Rectangle');
xlabel(ax15, 'x');
ylabel(ax15, 'f(x)');
legend(ax15, [hBand, hFp], {'95% Band', 'fplot f(x)'}, 'Location', 'southwest');

% 1.6 Dual Y-axis (yyaxis left / right)
ax16 = subplot(2, 3, 6);
w = linspace(0.2, 5.0, 180);
zeta = 0.18;
H = 1 ./ sqrt((1 - w.^2).^2 + (2 * zeta * w).^2);
magDb = 20 * log10(H);
phiDeg = -atan2(2 * zeta * w, 1 - w.^2) * (180 / pi);
yyaxis(ax16, 'left');
plot(ax16, w, magDb, '-', 'LineWidth', 1.8);
ylabel(ax16, 'Magnitude (dB)');
ylim(ax16, [-30, 18]);
yyaxis(ax16, 'right');
plot(ax16, w, phiDeg, '--', 'LineWidth', 1.6);
ylabel(ax16, 'Phase (deg)');
ylim(ax16, [-190, 10]);
grid(ax16, 'on');
xlim(ax16, [0.2, 5.0]);
title(ax16, 'Dual Y-Axis (yyaxis)');
xlabel(ax16, 'Normalized Frequency \omega / \omega_n');

sgtitle(fig1, 'Showcase 1: 2D Curves, Discrete Signals, Dual-Axis & Shapes');
annotation(fig1, 'textbox', [0.36, 0.005, 0.28, 0.032], ...
           'String', 'Portable Graphics Verification Suite', ...
           'HorizontalAlignment', 'center', ...
           'EdgeColor', 'none', 'FontSize', 9);


%% ========================================================================
%  Figure 2: Logarithmic Axes, Tiled Layout, Custom Ticks & Linked Axes
%  ========================================================================
fig2 = figure('Name', '2 - Log Scales, TiledLayout & Custom Ticks', ...
              'NumberTitle', 'off', ...
              'Position', [100, 100, 1120, 720]);

tl2 = tiledlayout(fig2, 2, 2, 'TileSpacing', 'compact', 'Padding', 'loose');

% 2.1 semilogx: Bode magnitude of cascaded filter stages
ax21 = nexttile(tl2);
freq = logspace(1, 5, 220);
fc1 = 650;
fc2 = 8500;
resp1 = -10 * log10(1 + (freq / fc1).^2);
resp2 = -10 * log10(1 + (freq / fc2).^4);
semilogx(ax21, freq, resp1, '-', 'LineWidth', 1.7, 'DisplayName', '1st-Order (650 Hz)');
hold(ax21, 'on');
semilogx(ax21, freq, resp1 + resp2, '-', 'LineWidth', 1.8, 'DisplayName', 'Cascaded Stage');
yline(ax21, -3, ':', '-3 dB', 'HandleVisibility', 'off');
xline(ax21, fc1, '--', 'f_{c1}', 'HandleVisibility', 'off');
hold(ax21, 'off');
grid(ax21, 'on');
grid(ax21, 'minor');
ylim(ax21, [-65, 5]);
title(ax21, 'Semilog-X Frequency Response');
xlabel(ax21, 'Frequency (Hz)');
ylabel(ax21, 'Gain (dB)');
legend(ax21, 'Location', 'southwest');

% 2.2 semilogy: Multi-rate residual convergence over iterations
ax22 = nexttile(tl2);
iter = 0:60;
resCg = 1.2 * (0.76 .^ iter) + 1e-6;
resGd = 1.2 * (0.91 .^ iter) + 1e-6;
semilogy(ax22, iter, resGd, '--', 'LineWidth', 1.6, 'DisplayName', 'Steepest Descent');
hold(ax22, 'on');
semilogy(ax22, iter, resCg, '-', 'LineWidth', 1.8, 'DisplayName', 'Conjugate Gradient');
yline(ax22, 1e-4, ':', 'Tolerance', 'HandleVisibility', 'off');
hold(ax22, 'off');
grid(ax22, 'on');
xlim(ax22, [0, 60]);
ylim(ax22, [5e-7, 3]);
title(ax22, 'Semilog-Y Solver Convergence');
xlabel(ax22, 'Iteration');
ylabel(ax22, 'Residual ||r_k||_2');
legend(ax22, 'Location', 'northeast');

% 2.3 loglog: Power-law scaling & Kolmogorov -5/3 slope
ax23 = nexttile(tl2);
kWave = logspace(-1, 2.5, 140);
ek = 4.5 * (kWave .^ (-5/3)) .* exp(-kWave / 140) .* (1 + 0.12 * sin(3 * log10(kWave)));
ekRef = 4.5 * (kWave .^ (-5/3));
loglog(ax23, kWave, ek, '-', 'LineWidth', 1.8, 'DisplayName', 'Measured E(k)');
hold(ax23, 'on');
loglog(ax23, kWave, ekRef, '--', 'LineWidth', 1.3, 'DisplayName', 'k^{-5/3} Slope');
hold(ax23, 'off');
grid(ax23, 'on');
grid(ax23, 'minor');
xlim(ax23, [0.1, 320]);
title(ax23, 'Log-Log Power Spectrum');
xlabel(ax23, 'Wavenumber k (rad/m)');
ylabel(ax23, 'Energy Density E(k)');
legend(ax23, 'Location', 'southwest');

% 2.4 Custom ticks, rotated labels & reversed axis option
ax24 = nexttile(tl2);
harmIdx = 1:8;
harmDb = [0.0, -14.2, -9.6, -24.5, -15.8, -31.0, -21.4, -36.8];
stem(ax24, harmIdx, harmDb, 'filled', 'LineWidth', 1.8, 'MarkerSize', 6, ...
     'BaseValue', -45);
grid(ax24, 'on');
box(ax24, 'on');
xlim(ax24, [0.4, 8.6]);
ylim(ax24, [-45, 5]);
xticks(ax24, harmIdx);
xticklabels(ax24, {'f_0', '2f_0', '3f_0', '4f_0', '5f_0', '6f_0', '7f_0', '8f_0'});
xtickangle(ax24, 25);
title(ax24, 'Custom Ticks, Labels & BaseValue');
xlabel(ax24, 'Harmonic Order');
ylabel(ax24, 'Level (dBc)');

title(tl2, 'Showcase 2: TiledLayout, Logarithmic Scales & Custom Ticks', ...
      'FontWeight', 'bold');


%% ========================================================================
%  Figure 3: Statistical, Categorical & Multivariate Distributions
%  ========================================================================
fig3 = figure('Name', '3 - Statistical & Categorical Charts', ...
              'NumberTitle', 'off', ...
              'Position', [140, 110, 1280, 760]);

% 3.1 Overlapping normalized histograms + analytical Gaussian PDF
ax31 = subplot(2, 3, 1);
s1 = -0.8 + 0.9 * randn(1200, 1);
s2 =  1.1 + 1.15 * randn(1200, 1);
histogram(ax31, s1, 26, 'Normalization', 'pdf', 'FaceAlpha', 0.55, ...
          'DisplayName', 'Channel A');
hold(ax31, 'on');
histogram(ax31, s2, 26, 'Normalization', 'pdf', 'FaceAlpha', 0.55, ...
          'DisplayName', 'Channel B');
xg = linspace(-4, 5, 200);
pdfA = exp(-0.5 * ((xg + 0.8) / 0.9).^2) / (0.9 * sqrt(2 * pi));
pdfB = exp(-0.5 * ((xg - 1.1) / 1.15).^2) / (1.15 * sqrt(2 * pi));
plot(ax31, xg, pdfA, '-', 'LineWidth', 1.6, 'DisplayName', 'PDF A');
plot(ax31, xg, pdfB, '--', 'LineWidth', 1.6, 'DisplayName', 'PDF B');
hold(ax31, 'off');
grid(ax31, 'on');
title(ax31, 'Normalized Histograms & PDF');
xlabel(ax31, 'Amplitude (V)');
ylabel(ax31, 'Probability Density');
legend(ax31, 'Location', 'northeast');

% 3.2 Grouped vertical bar chart
ax32 = subplot(2, 3, 2);
quarters = 1:4;
throughput = [42, 55, 61; 48, 62, 70; 53, 68, 79; 60, 75, 88];
bar(ax32, quarters, throughput, 'grouped');
grid(ax32, 'on');
xticks(ax32, quarters);
xticklabels(ax32, {'Q1', 'Q2', 'Q3', 'Q4'});
title(ax32, 'Grouped Bar Chart');
xlabel(ax32, 'Quarter');
ylabel(ax32, 'Throughput (GB/s)');
legend(ax32, {'FP64', 'FP32', 'INT16'}, 'Location', 'northwest');

% 3.3 Horizontal bar chart (barh)
ax33 = subplot(2, 3, 3);
kernels = 1:5;
speedup = [1.0, 2.4, 3.9, 6.2, 8.7];
barh(ax33, kernels, speedup, 0.62, 'FaceColor', [0.20, 0.58, 0.78]);
grid(ax33, 'on');
yticks(ax33, kernels);
yticklabels(ax33, {'Scalar', 'Unrolled', 'SIMD x4', 'SIMD + FMA', 'Tiled Parallel'});
xlim(ax33, [0, 10]);
title(ax33, 'Horizontal Bar Chart (barh)');
xlabel(ax33, 'Relative Speedup (x)');

% 3.4 Multi-group boxchart with outliers
ax34 = subplot(2, 3, 4);
nPerGrp = 140;
grpId = [ones(nPerGrp, 1); 2 * ones(nPerGrp, 1); 3 * ones(nPerGrp, 1); 4 * ones(nPerGrp, 1)];
valsBox = [10.0 + 1.2 * randn(nPerGrp, 1); ...
           12.4 + 1.8 * randn(nPerGrp, 1); ...
           11.1 + 0.8 * randn(nPerGrp, 1); ...
           14.2 + 2.1 * randn(nPerGrp, 1)];
valsBox([5, 148, 430]) = [15.2, 6.1, 21.5]; % deterministic outliers
boxchart(ax34, grpId, valsBox);
grid(ax34, 'on');
xticks(ax34, 1:4);
xticklabels(ax34, {'Batch A', 'Batch B', 'Batch C', 'Batch D'});
title(ax34, 'BoxChart Quartiles & Outliers');
xlabel(ax34, 'Production Batch');
ylabel(ax34, 'Latency (ms)');

% 3.5 Multivariate scatter (position + marker size + color + colorbar)
ax35 = subplot(2, 3, 5);
nPts = 110;
ang = linspace(0, 4.5 * pi, nPts)';
rad = linspace(0.3, 3.2, nPts)' + 0.16 * randn(nPts, 1);
sx = rad .* cos(ang) + 0.12 * randn(nPts, 1);
sy = rad .* sin(ang) + 0.12 * randn(nPts, 1);
sz = 20 + 65 * (rad / max(rad)).^1.4;
scVal = 20 * log10(rad + 0.5);
scatter(ax35, sx, sy, sz, scVal, 'filled', 'MarkerFaceAlpha', 0.82);
colormap(ax35, 'turbo');
cb35 = colorbar(ax35);
cb35.Label.String = 'Gain (dB)';
grid(ax35, 'on');
axis(ax35, 'equal');
title(ax35, 'Multivariate Scatter (Size & Color)');
xlabel(ax35, 'In-Phase I');
ylabel(ax35, 'Quadrature Q');

% 3.6 Bivariate 2D histogram (histogram2)
ax36 = subplot(2, 3, 6);
bx = [randn(900, 1) * 0.85 - 0.9; randn(700, 1) * 0.75 + 1.1];
by = [0.6 * bx(1:900) + randn(900, 1) * 0.75 + 0.6; ...
      -0.4 * bx(901:end) + randn(700, 1) * 0.7 - 0.8];
histogram2(ax36, bx, by, [18, 18], 'DisplayStyle', 'tile');
colormap(ax36, 'parula');
colorbar(ax36);
grid(ax36, 'on');
title(ax36, '2D Joint Histogram (histogram2)');
xlabel(ax36, 'Feature X');
ylabel(ax36, 'Feature Y');

sgtitle(fig3, 'Showcase 3: Statistical, Categorical & Multivariate Charts');


%% ========================================================================
%  Figure 4: 2D Scalar/Vector Fields, Contours & Truecolor Images
%  ========================================================================
fig4 = figure('Name', '4 - 2D Fields, Contours, Quiver & Images', ...
              'NumberTitle', 'off', ...
              'Position', [180, 120, 1140, 760]);

[Xg, Yg] = meshgrid(linspace(-3, 3, 96), linspace(-3, 3, 96));
Zg = 3 * (1 - Xg).^2 .* exp(-(Xg.^2) - (Yg + 1).^2) ...
   - 10 * (Xg / 5 - Xg.^3 - Yg.^5) .* exp(-Xg.^2 - Yg.^2) ...
   - (1 / 3) * exp(-(Xg + 1).^2 - Yg.^2);

% 4.1 imagesc with turbo colormap, caxis & colorbar
ax41 = subplot(2, 2, 1);
xWave = linspace(0, 12, 160);
yWave = linspace(-4, 4, 120);
[Xw, Yw] = meshgrid(xWave, yWave);
R1 = sqrt((Xw - 2.0).^2 + (Yw - 1.3).^2) + 0.25;
R2 = sqrt((Xw - 2.0).^2 + (Yw + 1.3).^2) + 0.25;
Wfield = cos(3.2 * R1) ./ sqrt(R1) + cos(3.2 * R2) ./ sqrt(R2);
imagesc(ax41, xWave, yWave, Wfield);
set(ax41, 'YDir', 'normal');
colormap(ax41, 'turbo');
caxis(ax41, [-1.6, 1.6]);
cb41 = colorbar(ax41);
cb41.Label.String = 'Field Amplitude';
title(ax41, 'Scaled Image (imagesc) + Colorbar');
xlabel(ax41, 'Propagation X (\lambda)');
ylabel(ax41, 'Transverse Y (\lambda)');

% 4.2 Filled contourf + overlaid contour lines
ax42 = subplot(2, 2, 2);
contourf(ax42, Xg, Yg, Zg, 14);
hold(ax42, 'on');
contour(ax42, Xg, Yg, Zg, 14, 'LineColor', [0.15, 0.15, 0.15], 'LineWidth', 0.6);
hold(ax42, 'off');
colormap(ax42, 'parula');
colorbar(ax42);
title(ax42, 'Filled Contours (contourf + contour)');
xlabel(ax42, 'x');
ylabel(ax42, 'y');

% 4.3 pcolor scalar dipole potential + quiver vector gradient overlay
ax43 = subplot(2, 2, 3);
[Xp, Yp] = meshgrid(linspace(-2.5, 2.5, 64), linspace(-2.5, 2.5, 64));
Rpos = sqrt((Xp + 0.9).^2 + Yp.^2 + 0.18);
Rneg = sqrt((Xp - 0.9).^2 + Yp.^2 + 0.18);
Phi = 1 ./ Rpos - 1 ./ Rneg;
hPc = pcolor(ax43, Xp, Yp, Phi);
set(hPc, 'EdgeColor', 'none');
hold(ax43, 'on');
[Xq, Yq] = meshgrid(linspace(-2.3, 2.3, 15), linspace(-2.3, 2.3, 15));
Rp = ((Xq + 0.9).^2 + Yq.^2 + 0.22) .^ 1.5;
Rn = ((Xq - 0.9).^2 + Yq.^2 + 0.22) .^ 1.5;
Ex = (Xq + 0.9) ./ Rp - (Xq - 0.9) ./ Rn;
Ey = Yq ./ Rp - Yq ./ Rn;
Emag = sqrt(Ex.^2 + Ey.^2) + 1e-9;
quiver(ax43, Xq, Yq, Ex ./ Emag, Ey ./ Emag, 0.55, ...
       'Color', [1.0, 1.0, 1.0], 'LineWidth', 1.0);
hold(ax43, 'off');
colormap(ax43, 'cool');
colorbar(ax43);
axis(ax43, 'tight');
title(ax43, 'Pseudocolor (pcolor) + Quiver Field');
xlabel(ax43, 'x (m)');
ylabel(ax43, 'y (m)');

% 4.4 Synthesized truecolor RGB image (complex domain coloring)
ax44 = subplot(2, 2, 4);
u = linspace(-2, 2, 140);
[Ur, Ui] = meshgrid(u, u);
Zcx = (Ur + 1i * Ui).^3 - 1;
hue = (angle(Zcx) + pi) / (2 * pi);
val = 1 - exp(-0.55 * abs(Zcx));
rings = 0.82 + 0.18 * cos(2 * pi * log2(abs(Zcx) + 1e-3));
rgbImg = zeros([size(Ur), 3]);
rgbImg(:, :, 1) = max(0, min(1, val .* rings .* (0.5 + 0.5 * cos(2 * pi * hue))));
rgbImg(:, :, 2) = max(0, min(1, val .* rings .* (0.5 + 0.5 * cos(2 * pi * (hue - 1/3)))));
rgbImg(:, :, 3) = max(0, min(1, val .* rings .* (0.5 + 0.5 * cos(2 * pi * (hue - 2/3)))));
image(ax44, u, u, rgbImg);
set(ax44, 'YDir', 'normal');
axis(ax44, 'image');
title(ax44, 'Truecolor RGB Image (z^3 - 1 Phase)');
xlabel(ax44, 'Re(z)');
ylabel(ax44, 'Im(z)');

sgtitle(fig4, 'Showcase 4: 2D Scalar/Vector Fields, Contours & RGB Images');


%% ========================================================================
%  Figure 5: 3D Surfaces, Meshes, Waterfall, Curves & 3D Vector Fields
%  ========================================================================
fig5 = figure('Name', '5 - 3D Surfaces, Curves & Vector Fields', ...
              'NumberTitle', 'off', ...
              'Position', [220, 90, 1280, 780]);

[Xs, Ys] = meshgrid(linspace(-3, 3, 52), linspace(-3, 3, 52));
Zs = 3 * (1 - Xs).^2 .* exp(-(Xs.^2) - (Ys + 1).^2) ...
   - 10 * (Xs / 5 - Xs.^3 - Ys.^5) .* exp(-Xs.^2 - Ys.^2) ...
   - (1 / 3) * exp(-(Xs + 1).^2 - Ys.^2);

% 5.1 Smooth shaded 3D surface (surf)
ax51 = subplot(2, 3, 1);
hSurf = surf(ax51, Xs, Ys, Zs);
set(hSurf, 'EdgeColor', 'none');
colormap(ax51, 'parula');
colorbar(ax51);
view(ax51, -38, 28);
grid(ax51, 'on');
title(ax51, '3D Shaded Surface (surf)');
xlabel(ax51, 'X');
ylabel(ax51, 'Y');
zlabel(ax51, 'Z');

% 5.2 Surface with base contour projection (surfc)
ax52 = subplot(2, 3, 2);
[Xm, Ym] = meshgrid(linspace(-4, 4, 38), linspace(-4, 4, 38));
Rm = sqrt(Xm.^2 + Ym.^2) + 1e-9;
Zm = sin(2.1 * Rm) ./ (0.55 * Rm + 0.4);
surfc(ax52, Xm, Ym, Zm);
colormap(ax52, 'cool');
view(ax52, 42, 30);
grid(ax52, 'on');
title(ax52, 'Surface + Base Contours (surfc)');
xlabel(ax52, 'X');
ylabel(ax52, 'Y');
zlabel(ax52, 'sinc(r)');

% 5.3 3D spectral waterfall
ax53 = subplot(2, 3, 3);
fWf = linspace(0, 10, 80);
tWf = linspace(0, 6, 18);
[FW, TW] = meshgrid(fWf, tWf);
fcShift = 2.2 + 0.85 * TW;
ZW = exp(-((FW - fcShift) ./ 0.85).^2) .* (1 - 0.08 * TW) ...
   + 0.35 * exp(-((FW - 7.5) ./ 0.55).^2);
waterfall(ax53, FW, TW, ZW);
colormap(ax53, 'turbo');
view(ax53, -32, 34);
grid(ax53, 'on');
title(ax53, '3D Spectral Waterfall');
xlabel(ax53, 'Frequency (kHz)');
ylabel(ax53, 'Time (s)');
zlabel(ax53, 'Magnitude');

% 5.4 3D parametric trajectory (plot3) + colored waypoints (scatter3)
ax54 = subplot(2, 3, 4);
phi3 = linspace(0, 2 * pi, 320);
Rmaj = 2.2;
rMin = 0.75;
x3 = (Rmaj + rMin * cos(3 * phi3)) .* cos(2 * phi3);
y3 = (Rmaj + rMin * cos(3 * phi3)) .* sin(2 * phi3);
z3 = rMin * sin(3 * phi3);
plot3(ax54, x3, y3, z3, '-', 'LineWidth', 1.8, 'DisplayName', 'Trefoil Knot');
hold(ax54, 'on');
wp = 1:16:numel(phi3);
scatter3(ax54, x3(wp), y3(wp), z3(wp), 38, z3(wp), 'filled', ...
         'DisplayName', 'Nodes');
hold(ax54, 'off');
colormap(ax54, 'turbo');
view(ax54, 36, 26);
grid(ax54, 'on');
title(ax54, '3D Curve (plot3 + scatter3)');
xlabel(ax54, 'X');
ylabel(ax54, 'Y');
zlabel(ax54, 'Z');

% 5.5 3D contour lines (contour3) + 3D discrete stems (stem3)
ax55 = subplot(2, 3, 5);
contour3(ax55, Xs, Ys, Zs, 16, 'LineWidth', 1.1);
hold(ax55, 'on');
thSt = linspace(0, 2 * pi, 14);
xSt = 2.1 * cos(thSt);
ySt = 2.1 * sin(thSt);
zSt = 3.5 * cos(2 * thSt);
stem3(ax55, xSt, ySt, zSt, 'filled', 'MarkerSize', 4.5, 'LineWidth', 1.1);
hold(ax55, 'off');
colormap(ax55, 'parula');
view(ax55, -42, 28);
grid(ax55, 'on');
title(ax55, '3D Contours & Stems (contour3 + stem3)');
xlabel(ax55, 'X');
ylabel(ax55, 'Y');
zlabel(ax55, 'Z');

% 5.6 3D vector field (quiver3)
ax56 = subplot(2, 3, 6);
[Xv, Yv, Zv] = meshgrid(linspace(-1.5, 1.5, 5), ...
                        linspace(-1.5, 1.5, 5), ...
                        linspace(0, 2, 4));
Uv = -Yv;
Vv =  Xv;
Wv = 0.65 * ones(size(Zv));
quiver3(ax56, Xv, Yv, Zv, Uv, Vv, Wv, 0.75, 'LineWidth', 1.1);
view(ax56, 35, 24);
grid(ax56, 'on');
title(ax56, '3D Helical Flow (quiver3)');
xlabel(ax56, 'X');
ylabel(ax56, 'Y');
zlabel(ax56, 'Z');

sgtitle(fig5, 'Showcase 5: 3D Surfaces, Meshes, Curves & Vector Fields');


%% ========================================================================
%  Figure 6: Polar Coordinates, Directional Roses & Proportional Pie
%  ========================================================================
fig6 = figure('Name', '6 - Polar, Directional & Pie Charts', ...
              'NumberTitle', 'off', ...
              'Position', [260, 110, 1080, 740]);

% 6.1 Polar radiation pattern (polarplot)
subplot(2, 2, 1);
theta = linspace(0, 2 * pi, 361);
gainMain = abs(cos(theta / 2).^3 .* cos(2 * theta)) + 0.08;
gainCard = 0.55 * (1 + cos(theta));
polarplot(theta, gainMain, '-', 'LineWidth', 1.8, 'DisplayName', 'Array Pattern');
hold on;
polarplot(theta, gainCard, '--', 'LineWidth', 1.5, 'DisplayName', 'Cardioid');
hold off;
rlim([0, 1.15]);
title('Polar Radiation Pattern (polarplot)');
legend('Location', 'northeast');

% 6.2 Polar radar target detections (polarscatter)
subplot(2, 2, 2);
nDet = 42;
azDet = 2 * pi * rand(nDet, 1);
rngDet = 15 + 80 * rand(nDet, 1);
rcsSz = 25 + 75 * rand(nDet, 1);
snrDb = 32 - 0.22 * rngDet + 3 * randn(nDet, 1);
polarscatter(azDet, rngDet, rcsSz, snrDb, 'filled', ...
             'MarkerEdgeColor', [0.15, 0.15, 0.15]);
rlim([0, 105]);
title('Radar Detections (polarscatter)');

% 6.3 Polar wind-rose angular histogram (polarhistogram)
subplot(2, 2, 3);
windAng = [0.65 + 0.38 * randn(550, 1); 3.6 + 0.52 * randn(280, 1)];
polarhistogram(windAng, 20, 'FaceAlpha', 0.72);
title('Directional Rose (polarhistogram)');

% 6.4 Proportional pie chart with exploded slice
ax64 = subplot(2, 2, 4);
shares = [38, 26, 18, 11, 7];
explode = [1, 0, 0, 0, 0];
labelsPie = {'Compute (38%)', 'Graphics (26%)', 'I/O (18%)', 'IPC (11%)', 'Other (7%)'};
pie(ax64, shares, explode, labelsPie);
title(ax64, 'Subsystem Profile (pie)');

sgtitle(fig6, 'Showcase 6: Polar Coordinates, Directional Histograms & Pie');


%% ========================================================================
%  Figure 7: Standalone Annotated Heatmap Chart
%  ========================================================================
fig7 = figure('Name', '7 - Annotated Correlation Heatmap', ...
              'NumberTitle', 'off', ...
              'Position', [300, 130, 760, 620]);

channels = {'Accel-X', 'Accel-Y', 'Accel-Z', 'Gyro-P', 'Gyro-Q', 'Temp', 'Strain'};
rawObs = randn(240, 7);
rawObs(:, 2) = 0.72 * rawObs(:, 1) + 0.69 * rawObs(:, 2);
rawObs(:, 3) = -0.48 * rawObs(:, 1) + 0.88 * rawObs(:, 3);
rawObs(:, 5) = 0.81 * rawObs(:, 4) + 0.59 * rawObs(:, 5);
rawObs(:, 7) = 0.64 * rawObs(:, 6) + 0.45 * rawObs(:, 1) + 0.62 * rawObs(:, 7);
centered = rawObs - mean(rawObs, 1);
covMat = (centered' * centered) / (size(rawObs, 1) - 1);
stdVec = sqrt(diag(covMat));
corrMat = round((covMat ./ (stdVec * stdVec')) * 100) / 100;

hm = heatmap(fig7, channels, channels, corrMat);
hm.Title = 'Showcase 7: Multi-Sensor Correlation Matrix (heatmap)';
hm.XLabel = 'Sensor Channel';
hm.YLabel = 'Sensor Channel';
hm.ColorLimits = [-1, 1];
hm.Colormap = parula(256);

drawnow;
fprintf('Done: all 7 showcase figures created successfully.\n');
