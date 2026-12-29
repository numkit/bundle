% Detect R-peak indices and RR intervals (seconds) from an ECG vector
function [peakIdx, rrSec] = ecg_detect_peaks(ecg, fs)
    if nargin < 2, fs = 250; end
    x = ecg(:)';
    n = numel(x);
    thr = 0.52 * max(x);
    refrac = max(1, round(0.28 * fs));
    peaks = zeros(1, n);
    cnt = 0;
    lastPk = -refrac;
    for k = 2:(n - 1)
        if x(k) > thr && x(k) >= x(k - 1) && x(k) > x(k + 1)
            if (k - lastPk) >= refrac
                cnt = cnt + 1;
                peaks(cnt) = k;
                lastPk = k;
            elseif cnt > 0 && x(k) > x(peaks(cnt))
                peaks(cnt) = k;
                lastPk = k;
            end
        end
    end
    peakIdx = peaks(1:cnt);
    if cnt >= 2
        rrSec = diff(peakIdx) / fs;
    else
        rrSec = [];
    end
end
