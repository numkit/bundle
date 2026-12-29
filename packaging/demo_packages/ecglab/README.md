# ecglab — Biomedical ECG Analysis Toolkit

Portable pure-script (`platform: "any"`) `.nkpkg` package providing synthetic ECG waveform generation, adaptive R-peak detection, and Heart Rate Variability (HRV) time-domain metrics (`meanBPM`, `SDNN`, `RMSSD`).

## Exported Functions
- `[ecg, t] = ecg_synthetic(fs, durationSec, heartRateBpm)`
- `[peakIdx, rrSec] = ecg_detect_peaks(ecg, fs)`
- `stats = ecg_hrv_summary(rrSec)`
