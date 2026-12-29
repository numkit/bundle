% Compute RMS, Peak, Crest Factor, and Kurtosis health metrics of a vibration signal
function ind = vib_time_indicators(x)
    v = x(:)';
    mu = mean(v);
    centered = v - mu;
    rmsVal = sqrt(mean(v .^ 2));
    pkVal  = max(abs(v));
    s2 = mean(centered .^ 2);
    ind = struct();
    ind.rms = rmsVal;
    ind.peak = pkVal;
    ind.crestFactor = pkVal / max(rmsVal, eps);
    if s2 > 0
        ind.kurtosis = mean(centered .^ 4) / (s2 ^ 2);
    else
        ind.kurtosis = 0;
    end
end
