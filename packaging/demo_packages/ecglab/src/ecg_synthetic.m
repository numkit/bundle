% Synthesize a realistic multi-wave P-QRS-T electrocardiogram signal
function [ecg, t] = ecg_synthetic(fs, durationSec, heartRateBpm)
    if nargin < 1, fs = 250; end
    if nargin < 2, durationSec = 6; end
    if nargin < 3, heartRateBpm = 72; end
    n = round(fs * durationSec);
    t = (0:(n - 1)) / fs;
    period = 60.0 / heartRateBpm;
    phase = mod(t, period) / period;
    p_wave   =  0.14 * exp(-((phase - 0.18) / 0.032) .^ 2);
    q_wave   = -0.15 * exp(-((phase - 0.31) / 0.010) .^ 2);
    r_wave   =  1.20 * exp(-((phase - 0.335) / 0.012) .^ 2);
    s_wave   = -0.26 * exp(-((phase - 0.36) / 0.012) .^ 2);
    t_wave   =  0.28 * exp(-((phase - 0.56) / 0.055) .^ 2);
    baseline =  0.04 * sin(2 * pi * 0.25 * t);
    ecg = p_wave + q_wave + r_wave + s_wave + t_wave + baseline;
end
