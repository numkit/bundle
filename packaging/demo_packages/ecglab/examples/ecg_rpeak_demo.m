%% Synthetic ECG & R-Peak HRV Showcase (ecglab)
fs = 250;
[ecg, t] = ecg_synthetic(fs, 6.0, 74);
[pk, rr] = ecg_detect_peaks(ecg, fs);
hrv = ecg_hrv_summary(rr);

fprintf('Detected %d R-peaks | Mean HR = %.1f BPM | SDNN = %.2f ms\n', ...
    numel(pk), hrv.meanBPM, hrv.sdnnMs);

figure('Name', 'ECG R-Peak Detection (ecglab)', 'NumberTitle', 'off');
plot(t, ecg, 'LineWidth', 1.4, 'DisplayName', 'Lead II ECG');
hold on;
plot(t(pk), ecg(pk), 'ro', 'MarkerSize', 6, 'DisplayName', 'Detected R-Peaks');
grid on;
xlabel('Time (s)');
ylabel('Potential (mV)');
title(sprintf('ECG R-Peak Analysis — %.1f BPM', hrv.meanBPM));
legend('show');
