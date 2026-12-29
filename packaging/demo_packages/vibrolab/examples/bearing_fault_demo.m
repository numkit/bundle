%% Bearing Outer-Race Impact Vibration Showcase (vibrolab)
fs = 4000;
t = (0:3999) / fs;
bf = vib_bearing_freqs(1800, 9, 7.94, 38.5, 0);

carrier = sin(2 * pi * 920 * t);
impulses = exp(-45 * mod(t, 1.0 / bf.bpfoHz)) .* carrier;
sig = impulses + 0.12 * sin(2 * pi * bf.shaftHz * t);
ind = vib_time_indicators(sig);

fprintf('BPFO = %.2f Hz | Crest Factor = %.2f | Kurtosis = %.2f\n', ...
    bf.bpfoHz, ind.crestFactor, ind.kurtosis);

figure('Name', 'Bearing Fault Impulse Train (vibrolab)', 'NumberTitle', 'off');
plot(t(1:800) * 1000, sig(1:800), 'LineWidth', 1.2);
grid on;
xlabel('Time (ms)');
ylabel('Acceleration (g)');
title(sprintf('Outer-Race Bearing Fault (BPFO = %.1f Hz, Kurtosis = %.2f)', bf.bpfoHz, ind.kurtosis));
