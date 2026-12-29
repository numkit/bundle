% Compute time-domain Heart Rate Variability metrics (meanBPM, SDNN_ms, RMSSD_ms)
function stats = ecg_hrv_summary(rrSec)
    rrMs = rrSec(:)' * 1000.0;
    stats = struct();
    if isempty(rrMs)
        stats.meanBPM = 0;
        stats.sdnnMs = 0;
        stats.rmssdMs = 0;
        return;
    end
    stats.meanBPM = 60000.0 / mean(rrMs);
    stats.sdnnMs = std(rrMs);
    if numel(rrMs) >= 2
        d = diff(rrMs);
        stats.rmssdMs = sqrt(mean(d .^ 2));
    else
        stats.rmssdMs = 0;
    end
end
