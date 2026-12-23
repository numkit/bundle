%% High-Volume Graphics Stress & Fidelity Benchmark (1,000,000+ points)
% Portable vectorized script for NumKit and standard .m environments
% (no external toolboxes required).
%
% What this script exercises across 5 figures (~8.61M raw elements):
%   Figure 1: 1M chirp + 12 deterministic 1-sample needle spikes (verifies M4
%             min/max preservation) + 4 x 250k linked telemetry channels.
%   Figure 2: 1M CData-colored scatter cloud + 1M histogram + 1M histogram2.
%   Figure 3: 1000x1000 imagesc (1M px) + 600x600 pcolor (360k cells).
%   Figure 4: 700x700 surf (490k vertices) + 350k plot3 + 160k scatter3
%             with explicit cube clipping limits.
%   Figure 5: 1M linear-bin semilogx spectrum with narrowband spurs (verifies
%             log-frequency decimation) + 150k polarplot + 100k polarscatter.
%
% Interactive checks to try after running:
%   - Fig 1: Wheel-zoom directly into one of the +/-4.6 needle spikes and
%            inspect with Data Tip; pan subplots 2-3 to test linkaxes.
%   - Fig 2: Box-zoom into the spiral core to confirm scatter refinement.
%   - Fig 4: Drag to orbit 3D axes and wheel-zoom inside the clipped cube.
%   - Fig 5: Inspect the 50 Hz, 120 Hz, 4096 Hz, and 345678 Hz 1-bin spurs.

close all;
rng(42);

% Configurable base scale (1e6 = 1,000,000 points per primary signal)
N = 1e6;
t_total = tic;

fig_names  = { ...
    '1 - 1D Spikes & Linked Telemetry', ...
    '2 - 1M Scatter & Binning', ...
    '3 - Dense 2D Matrices', ...
    '4 - Heavy 3D Scene (1M elems)', ...
    '5 - 1M Log Spectrum & Polar' };
fig_counts = zeros(1, 5);
fig_times  = zeros(1, 5);

%% ========================================================================
%  Figure 1: 1D Signals, Single-Sample Spikes & Linked Axes (2,000,000 pts)
%  ========================================================================
t_fig = tic;
figure('Name', fig_names{1}, 'Position', [40 40 1200 780]);

t1 = linspace(0, 10, N);
env = 0.65 + 0.35 * sin(2 * pi * 0.4 * t1);
y1 = env .* sin(2 * pi * (12 * t1 + 4.5 * t1.^2)) + 0.25 * randn(1, N);

% Inject 12 deterministic 1-sample-wide needle spikes (+/-4.6)
spike_idx = round(linspace(0.06 * N, 0.94 * N, 12));
spike_sgn = ones(1, 12);
spike_sgn(2:2:12) = -1;
y1(spike_idx) = 4.6 * spike_sgn;

subplot(3, 1, 1);
plot(t1, y1, 'LineWidth', 1.0);
hold on;
yline(3.5, '--r', 'Spike +Thr');
yline(-3.5, '--r', 'Spike -Thr');
hold off;
grid on;
ylim([-5.5 5.5]);
title(sprintf('1M Chirp + Noise with 12 Single-Sample Spikes (N = %d)', N));
ylabel('Amplitude');

% 4 x 250,000 = 1,000,000 pts across two linked telemetry subplots
N_ch = round(N / 4);
t_ch = linspace(0, 20, N_ch);
ph_ch = 2 * pi * (0.3 * t_ch + 0.08 * t_ch.^2);
ch1 = sin(ph_ch) + 0.12 * randn(1, N_ch);
ch2 = 0.85 * cos(ph_ch * 1.5 + 0.4) + 0.12 * randn(1, N_ch);
ch3 = 0.65 * sin(2 * pi * 3.1 * t_ch) .* exp(-0.08 * t_ch) + 0.08 * randn(1, N_ch);
ch4 = 0.50 * cos(2 * pi * 5.7 * t_ch) + 0.08 * randn(1, N_ch);

ax12 = subplot(3, 1, 2);
plot(t_ch, ch1, 'LineWidth', 0.9);
hold on;
plot(t_ch, ch2, 'LineWidth', 0.9);
hold off;
grid on;
title(sprintf('Linked Telemetry A (2 x %d pts)', N_ch));
ylabel('Ch 1 / 2');
legend('Ch1', 'Ch2');

ax13 = subplot(3, 1, 3);
plot(t_ch, ch3, 'LineWidth', 0.9);
hold on;
plot(t_ch, ch4, 'LineWidth', 0.9);
hold off;
grid on;
title(sprintf('Linked Telemetry B (2 x %d pts)', N_ch));
xlabel('Time (s)');
ylabel('Ch 3 / 4');
legend('Ch3', 'Ch4');

linkaxes([ax12, ax13], 'x');
sgtitle('Stress 1: 1D M4 Spike Preservation & Linked Multi-Channel Signals (2.00M pts)');
drawnow;
fig_counts(1) = N + 4 * N_ch;
fig_times(1) = toc(t_fig);

%% ========================================================================
%  Figure 2: 1M Scatter Cloud & 1M Statistical Binning (3,000,000 samples)
%  ========================================================================
t_fig = tic;
figure('Name', fig_names{2}, 'Position', [80 60 1280 480]);

% 3-arm spiral galaxy cloud (N = 1,000,000)
rad_s = sqrt(rand(1, N)) * 4.0;
arm_s = mod(1:N, 3) * (2 * pi / 3);
ang_s = arm_s + 1.35 * rad_s + 0.35 * randn(1, N);
xs = rad_s .* cos(ang_s);
ys = rad_s .* sin(ang_s);
cs = rad_s;

subplot(1, 3, 1);
scatter(xs, ys, 6, cs, 'filled');
colorbar;
grid on;
axis equal;
xlim([-4.8 4.8]);
ylim([-4.8 4.8]);
title(sprintf('Spiral Scatter (N = %d)', N));
xlabel('X');
ylabel('Y');

subplot(1, 3, 2);
histogram(xs, 120, 'Normalization', 'pdf');
grid on;
title(sprintf('Histogram PDF (N = %d)', N));
xlabel('X');
ylabel('Density');

% Correlated bivariate normal + ring sample (N = 1,000,000)
g1 = randn(1, N);
g2 = randn(1, N);
hx = g1;
hy = 0.65 * g1 + 0.76 * g2;

subplot(1, 3, 3);
histogram2(hx, hy, [80, 80], 'DisplayStyle', 'tile');
colorbar;
grid on;
title(sprintf('Histogram2 80x80 (N = %d)', N));
xlabel('HX');
ylabel('HY');

sgtitle('Stress 2: 1M Scatter Spatial Decimation & 1M Binning (3.00M samples)');
drawnow;
fig_counts(2) = 3 * N;
fig_times(2) = toc(t_fig);

%% ========================================================================
%  Figure 3: High-Density 2D Matrices (1,360,000 cells)
%  ========================================================================
t_fig = tic;
figure('Name', fig_names{3}, 'Position', [100 80 1240 520]);

n_img = 1000;
xi = linspace(-4, 4, n_img);
yi = linspace(-4, 4, n_img);
[Xi, Yi] = meshgrid(xi, yi);
Ri = sqrt(Xi.^2 + Yi.^2);
Img = cos(2.2 * Ri.^2) .* exp(-0.08 * Ri.^2) + 0.35 * sin(5.0 * Xi) .* cos(5.0 * Yi);

subplot(1, 2, 1);
imagesc(xi, yi, Img);
colorbar;
title(sprintf('imagesc Zone Plate (%dx%d = %d px)', n_img, n_img, n_img * n_img));
xlabel('X');
ylabel('Y');

n_pc = 600;
xp = linspace(-3, 3, n_pc);
yp = linspace(-3, 3, n_pc);
[Xp, Yp] = meshgrid(xp, yp);
Rp = sqrt(Xp.^2 + Yp.^2) + eps;
Zp = sin(3.5 * Rp) ./ Rp + 0.25 * cos(3.0 * Xp - 2.0 * Yp);

subplot(1, 2, 2);
h_pc = pcolor(Xp, Yp, Zp);
set(h_pc, 'EdgeColor', 'none');
colorbar;
title(sprintf('pcolor Field (%dx%d = %d cells)', n_pc, n_pc, n_pc * n_pc));
xlabel('X');
ylabel('Y');

sgtitle('Stress 3: High-Density 2D Raster & Grid Matrices (1.36M cells)');
drawnow;
fig_counts(3) = n_img * n_img + n_pc * n_pc;
fig_times(3) = toc(t_fig);

%% ========================================================================
%  Figure 4: Heavy 3D Scene (1,000,000 3D elements)
%  ========================================================================
t_fig = tic;
figure('Name', fig_names{4}, 'Position', [120 100 1240 540]);

n_s3 = 700;
xs3 = linspace(-4.5, 4.5, n_s3);
ys3 = linspace(-4.5, 4.5, n_s3);
[Xs, Ys] = meshgrid(xs3, ys3);
Rs = sqrt(Xs.^2 + Ys.^2) + 1e-9;
Zs = sin(1.8 * Rs) ./ (1 + 0.18 * Rs) + 0.28 * cos(1.6 * Xs) .* sin(1.4 * Ys);

subplot(1, 2, 1);
surf(Xs, Ys, Zs, 'EdgeColor', 'none');
colorbar;
grid on;
view(-38, 30);
title(sprintf('3D surf (%dx%d = %d verts)', n_s3, n_s3, n_s3 * n_s3));
xlabel('X');
ylabel('Y');
zlabel('Z');

% 350,000-pt 3D toroidal knot + 160,000-pt 3D shell scatter (total = 1,000,000)
n_knot = 350000;
u = linspace(0, 2 * pi, n_knot);
p_k = 7;
q_k = 13;
rk = 2.1 + 0.85 * cos(q_k * u);
xt = rk .* cos(p_k * u);
yt = rk .* sin(p_k * u);
zt = 0.95 * sin(q_k * u) + 0.35 * sin(3 * q_k * u);

n_sc3 = 160000;
phi3 = 2 * pi * rand(1, n_sc3);
cos_th = 2 * rand(1, n_sc3) - 1;
sin_th = sqrt(max(0, 1 - cos_th.^2));
rad3 = 2.6 + 0.45 * randn(1, n_sc3);
xc3 = rad3 .* sin_th .* cos(phi3);
yc3 = rad3 .* sin_th .* sin(phi3);
zc3 = 0.55 * rad3 .* cos_th;
cc3 = zc3;

subplot(1, 2, 2);
plot3(xt, yt, zt, 'LineWidth', 1.0);
hold on;
scatter3(xc3, yc3, zc3, 6, cc3, '.');
hold off;
grid on;
xlim([-3.5 3.5]);
ylim([-3.5 3.5]);
zlim([-2.2 2.2]);
view(-36, 26);
title(sprintf('plot3 (%dk) + scatter3 (%dk)', n_knot / 1000, n_sc3 / 1000));
xlabel('X');
ylabel('Y');
zlabel('Z');

sgtitle('Stress 4: Heavy 3D Surface, Trajectory & Shell Cloud (1.00M 3D elems)');
drawnow;
fig_counts(4) = n_s3 * n_s3 + n_knot + n_sc3;
fig_times(4) = toc(t_fig);

%% ========================================================================
%  Figure 5: 1M Log-Frequency Spectrum & Dense Polar Radar (1,250,000 pts)
%  ========================================================================
t_fig = tic;
figure('Name', fig_names{5}, 'Position', [140 120 1240 520]);

% 1,000,000 linearly-spaced frequency bins from 1 Hz to 500 kHz
f_hz = linspace(1, 5e5, N);
psd_db = -18 - 10 * log10(1 + f_hz / 400) ...
       + 14 * exp(-((log10(f_hz) - log10(180))  / 0.14).^2) ...
       + 18 * exp(-((log10(f_hz) - log10(2400)) / 0.10).^2) ...
       + 12 * exp(-((log10(f_hz) - log10(35000))/ 0.12).^2) ...
       + 1.8 * randn(1, N);

% Inject 1-bin narrowband spurs across low, mid, and high decades
spur_freqs = [50, 120, 4096, 345678];
spur_amps  = [26, 22, 30, 28];
df_hz = f_hz(2) - f_hz(1);
for k = 1:length(spur_freqs)
    si = max(1, min(N, round((spur_freqs(k) - f_hz(1)) / df_hz) + 1));
    psd_db(si) = spur_amps(k);
end

subplot(1, 2, 1);
semilogx(f_hz, psd_db, 'LineWidth', 1.0);
grid on;
xlim([1 5e5]);
ylim([-55 38]);
title(sprintf('semilogx PSD + 4 Narrowband Spurs (N = %d)', N));
xlabel('Frequency (Hz)');
ylabel('Magnitude (dB)');

% Dense polar radar (150k polarplot + 100k polarscatter)
n_pp = 150000;
th_p = linspace(0, 16 * pi, n_pp);
r_p = 0.25 + 0.72 * abs(cos(3.5 * th_p)) .* (0.65 + 0.35 * sin(0.25 * th_p));

n_ps = 100000;
th_s = 2 * pi * rand(1, n_ps);
r_s = 0.15 + 0.82 * sqrt(rand(1, n_ps));
c_s = cos(3 * th_s) .* r_s;

subplot(1, 2, 2);
polarplot(th_p, r_p, 'LineWidth', 0.9);
hold on;
polarscatter(th_s, r_s, 6, c_s, 'filled');
hold off;
title(sprintf('Polar Radar: %dk Line + %dk Scatter', n_pp / 1000, n_ps / 1000));

sgtitle('Stress 5: 1M Log-Frequency Spectrum & Dense Polar Plot (1.25M pts)');
drawnow;
fig_counts(5) = N + n_pp + n_ps;
fig_times(5) = toc(t_fig);

%% ========================================================================
%  Summary Table
%  ========================================================================
total_elapsed = toc(t_total);
total_pts = sum(fig_counts);
fprintf('\n=== Graphics 1M Stress Benchmark Summary (N = %d) ===\n', N);
for k = 1:5
    fprintf('  Fig %d | %-34s | %9.2f M pts | %6.3f s\n', ...
        k, fig_names{k}, fig_counts(k) / 1e6, fig_times(k));
end
fprintf('  -----------------------------------------------------------------\n');
fprintf('  TOTAL | %-34s | %9.2f M pts | %6.3f s\n', ...
    'All 5 figures built + drawnow', total_pts / 1e6, total_elapsed);
