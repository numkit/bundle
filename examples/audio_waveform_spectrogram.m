%% Audio Waveform & Log-Frequency Spectrogram (Linked Subplots)
% Portable DAW-style audio visualization script for NumKit and standard .m
% environments (no external toolboxes required).
%
% What this script exercises:
%   - Audio file I/O (`audiowrite`, `audioread`, `audioinfo`): loads any user
%     audio file if `audioFile` is set, otherwise synthesizes a 14 s, 48 kHz
%     stereo test .wav (672,000 samples/ch) and reads it back from disk.
%   - Top subplot (`subplot(2, 1, 1)`): mono waveform (M4 min/max decimation)
%     with 20 ms sliding +RMS / -RMS amplitude envelope overlay.
%   - Bottom subplot (`subplot(2, 1, 2)`): high-resolution STFT spectrogram
%     (`nfft = 4096`, `win = 2048`, `hop = 512` -> ~2.68M cells) rendered via
%     `pcolor(T, F_pos, S_dB); shading flat;` on a logarithmic frequency Y-axis
%     with a right-hand `colorbar`.
%   - Synchronized time axis (`linkaxes([ax1, ax2], 'x')`) with pixel-exact
%     horizontal alignment across both subplots.
%
% Interactive controls to try after running:
%   - Drag horizontally: linked pan across waveform and spectrogram.
%   - Ctrl + Wheel:      zoom time axis (X) in lockstep across both panels.
%   - Alt + Wheel:       zoom amplitude (top) or frequency band (bottom).
%   - Toggle [A] badge:  dynamic Y Auto-Fit while panning through the track.
%   - Zoom deeply:       spectrogram dynamically refines STFT detail.

%% 1. User-tunable parameters
audioFile = '';       % Set to any .wav/.flac/.ogg/.aiff path, or '' for demo .wav
demoFs    = 48000;
demoDurS  = 14.0;
winLen    = 2048;
hopLen    = 512;
nfft      = 4096;
fMinHz    = 20;
climDb    = [-95, 0];
rmsWinSec = 0.020;

rng(7);
tStart = tic;

%% 2. Load user audio file or synthesize + round-trip a rich demo .wav file
usedDemoFile = false;
if isempty(audioFile) || ~exist(audioFile, 'file')
    if ~isempty(audioFile)
        fprintf('File "%s" not found — generating synthetic demo WAV instead.\n', audioFile);
    end
    audioFile = fullfile(tempdir, 'numkit_audio_demo.wav');
    usedDemoFile = true;

    nSamp = round(demoDurS * demoFs);
    tGen  = (0:(nSamp - 1))' / demoFs;

    % 2a. Harmonic sub-bass & bassline (sharp horizontal bands at 41..400 Hz)
    bassFreqs = [41.20; 55.00; 82.41; 110.00];   % E1, A1, E2, A2
    segIdx = min(numel(bassFreqs), floor(tGen / 3.5) + 1);
    fBass  = bassFreqs(segIdx);
    fBass  = fBass(:);
    phBass = 2 * pi * cumsum(fBass) / demoFs;
    bass   = 0.24 * sin(phBass) + ...
             0.16 * sin(2 * phBass) + ...
             0.11 * sin(3 * phBass) + ...
             0.07 * sin(4 * phBass) + ...
             0.04 * sin(5 * phBass) + ...
             0.025 * sin(6 * phBass) + ...
             0.015 * sin(7 * phBass);
    bassEnv = 0.65 + 0.35 * sin(2 * pi * 0.5 * tGen);
    bass = bass .* bassEnv;

    % 2b. Midrange harmonic chord pad with gentle vibrato (3 s .. 11 s)
    padGate = 0.5 * (1 + tanh(6 * (tGen - 2.8))) .* 0.5 .* (1 - tanh(6 * (tGen - 11.2)));
    vib = 1 + 0.003 * sin(2 * pi * 4.5 * tGen);
    chordFreqs = [220.00, 277.18, 329.63, 440.00, 659.25];
    pad = zeros(nSamp, 1);
    for k = 1:numel(chordFreqs)
        ph = 2 * pi * chordFreqs(k) * cumsum(vib) / demoFs;
        pad = pad + (0.055 / sqrt(k)) * sin(ph);
    end
    pad = pad .* padGate;

    % 2c. Exponential log-frequency chirp sweep (30 Hz -> 20 kHz, straight line on log-Y)
    swStart = 1.5;
    swEnd   = 12.5;
    swDur   = swEnd - swStart;
    f0 = 30.0;
    f1 = min(20000.0, 0.45 * demoFs);
    swMask = (tGen >= swStart) & (tGen <= swEnd);
    ts = tGen(swMask) - swStart;
    ratio = f1 / f0;
    phSw = 2 * pi * f0 * (swDur / log(ratio)) * (ratio .^ (ts / swDur) - 1);
    swEnv = sin(pi * ts / swDur) .^ 0.25;
    sweep = zeros(nSamp, 1);
    sweep(swMask) = 0.14 * swEnv .* sin(phSw);

    % 2d. Percussive transients every 1.0 s (vertical full-band markers for X alignment)
    drums = zeros(nSamp, 1);
    beatTimes = 1.0:1.0:(demoDurS - 1.0);
    for b = 1:numel(beatTimes)
        t0 = beatTimes(b);
        dt = tGen - t0;
        hit = (dt >= 0) & (dt < 0.28);
        dth = dt(hit);
        % Kick pitch drop: 150 -> 45 Hz
        kickPh = 2 * pi * (45 * dth + (105 / 22) * (1 - exp(-22 * dth)));
        kick   = 0.55 * exp(-16 * dth) .* sin(kickPh);
        % Broadband snare / click burst
        snareEnv = exp(-48 * dth);
        if mod(b, 2) == 0
            snare = 0.26 * snareEnv .* randn(sum(hit), 1);
        else
            snare = 0.12 * exp(-110 * dth) .* randn(sum(hit), 1);
        end
        drums(hit) = drums(hit) + kick + snare;
    end

    % 2e. High-frequency off-beat tonal bursts (9 kHz & 15.5 kHz)
    hiBurst = zeros(nSamp, 1);
    offTimes = 1.5:1.0:(demoDurS - 1.5);
    for b = 1:numel(offTimes)
        dt = tGen - offTimes(b);
        hit = (dt >= 0) & (dt < 0.09);
        dth = dt(hit);
        env = exp(-55 * dth);
        fHi = 9000.0;
        if mod(b, 2) == 0
            fHi = 15500.0;
        end
        hiBurst(hit) = hiBurst(hit) + 0.14 * env .* sin(2 * pi * fHi * dth);
    end

    noiseFloor = 0.0012 * randn(nSamp, 1);
    yL = bass + pad + sweep + drums + hiBurst + noiseFloor;
    yR = bass + 0.92 * pad + sweep * 0.95 + drums - 0.85 * hiBurst + 0.0012 * randn(nSamp, 1);
    ySynth = [yL, yR];
    peakAmp = max(abs(ySynth(:)));
    if peakAmp > 0.92
        ySynth = ySynth * (0.92 / peakAmp);
    end

    audiowrite(audioFile, ySynth, demoFs, 'BitsPerSample', 16);
end

info = audioinfo(audioFile);
[y, fs] = audioread(audioFile);
if size(y, 2) > 1
    yMono = mean(y, 2);
else
    yMono = y(:, 1);
end

nSamples = numel(yMono);
durationSec = nSamples / fs;
tSec = (0:(nSamples - 1))' / fs;

%% 3. Fast vectorized sliding RMS envelope (20 ms window)
rmsWin = max(64, round(rmsWinSec * fs));
ySq = yMono .^ 2;
cSum = [0; cumsum(ySq)];
rmsStep = max(1, floor(nSamples / 8000));
rmsCenters = (1:rmsStep:nSamples)';
i0 = max(1, rmsCenters - floor(rmsWin / 2));
i1 = min(nSamples, rmsCenters + floor(rmsWin / 2));
rmsEnv = sqrt(max(0, (cSum(i1 + 1) - cSum(i0)) ./ (i1 - i0 + 1)));
tRms = (rmsCenters - 1) / fs;

%% 4. High-resolution STFT spectrogram (Hann window, NFFT = 4096)
winLenEff = min(winLen, max(64, 2 ^ floor(log2(max(64, nSamples)))));
hopEff    = max(1, min(hopLen, floor(winLenEff / 2)));
noverlap  = winLenEff - hopEff;
nfftEff   = max(nfft, 2 ^ ceil(log2(winLenEff)));

idxW = (0:(winLenEff - 1))';
win  = 0.5 - 0.5 * cos(2 * pi * idxW / winLenEff);
winGain = sum(win) / 2.0;

if exist('spectrogram', 'builtin') || exist('spectrogram', 'file')
    [S, F, T] = spectrogram(yMono, win, noverlap, nfftEff, fs);
    F = F(:);
    T = T(:)';
else
    nFrames = floor((nSamples - winLenEff) / hopEff) + 1;
    nBins   = floor(nfftEff / 2) + 1;
    S = complex(zeros(nBins, nFrames));
    T = ((0:(nFrames - 1)) * hopEff + winLenEff / 2) / fs;
    F = (0:(nBins - 1))' * (fs / nfftEff);
    for m = 1:nFrames
        s0 = (m - 1) * hopEff + 1;
        seg = yMono(s0:(s0 + winLenEff - 1)) .* win;
        spec = fft(seg, nfftEff);
        S(:, m) = spec(1:nBins);
    end
end

% Filter out DC (0 Hz) and sub-audible bins before taking log10 Y scale
fMaxHz  = fs / 2;
posMask = (F >= fMinHz) & (F <= fMaxHz);
F_pos   = F(posMask);
S_mag   = abs(S(posMask, :)) / winGain;
S_dB    = max(20 * log10(max(S_mag, 1e-12)), climDb(1));

%% 5. Build dual-subplot linked figure (Waveform + Log-Frequency Spectrogram)
figTag = 'AudioWaveformSpectrogram';
hFig = findobj('Type', 'figure', 'Tag', figTag);
if isempty(hFig)
    hFig = figure( ...
        'Name', 'Audio Waveform & Log-Frequency Spectrogram', ...
        'NumberTitle', 'off', ...
        'Position', [60, 60, 1280, 780], ...
        'Tag', figTag);
else
    hFig = hFig(1);
    figure(hFig);
    clf(hFig);
    set(hFig, ...
        'Name', 'Audio Waveform & Log-Frequency Spectrogram', ...
        'NumberTitle', 'off');
end

ax1 = subplot(2, 1, 1);
plot(ax1, tSec, yMono, 'LineWidth', 0.8);
hold(ax1, 'on');
plot(ax1, tRms,  rmsEnv, 'LineWidth', 1.35);
plot(ax1, tRms, -rmsEnv, 'LineWidth', 1.35);
yline(ax1, 0, ':', 'HandleVisibility', 'off');
hold(ax1, 'off');
grid(ax1, 'on');
xlim(ax1, [0, durationSec]);
yAbsMax = max(0.05, max(abs(yMono)));
ylim(ax1, [-1.08 * yAbsMax, 1.08 * yAbsMax]);
ylabel(ax1, 'Amplitude');
title(ax1, sprintf('Waveform & 20 ms RMS Envelope (%d samples @ %.1f kHz, %d ch)', ...
    nSamples, fs / 1000, info.NumChannels));
legend(ax1, 'Waveform', '+RMS (20 ms)', '-RMS (20 ms)', 'Location', 'northeast');

ax2 = subplot(2, 1, 2);
pcolor(ax2, T, F_pos, S_dB);
shading(ax2, 'flat');
set(ax2, 'YScale', 'log');
grid(ax2, 'on');
xlim(ax2, [0, durationSec]);
ylim(ax2, [fMinHz, fMaxHz]);
clim(ax2, climDb);

candTicks  = [20, 50, 100, 200, 500, 1000, 2000, 5000, 10000, 20000];
candLabels = {'20', '50', '100', '200', '500', '1k', '2k', '5k', '10k', '20k'};
keepTicks  = (candTicks >= fMinHz) & (candTicks <= fMaxHz);
yticks(ax2, candTicks(keepTicks));
yticklabels(ax2, candLabels(keepTicks));

colormap(ax2, 'turbo');
cb = colorbar(ax2);
ylabel(cb, 'Level (dBFS)');
xlabel(ax2, 'Time (s)');
ylabel(ax2, 'Frequency (Hz, log)');
title(ax2, sprintf('Log-Frequency Spectrogram (NFFT = %d, %d bins x %d frames = %.2fM cells)', ...
    nfftEff, numel(F_pos), numel(T), (numel(F_pos) * numel(T)) / 1e6));

% Link time (X) axes across both subplots
linkaxes([ax1, ax2], 'x');

if usedDemoFile
    sgtitle(sprintf('Audio Analysis: Synthetic Demo WAV (%.1f s, %.1f kHz)', durationSec, fs / 1000));
else
    [~, baseName, extName] = fileparts(audioFile);
    sgtitle(sprintf('Audio Analysis: %s%s (%.1f s, %.1f kHz)', baseName, extName, durationSec, fs / 1000));
end
drawnow;

elapsed = toc(tStart);
fprintf('Audio file:   %s\n', audioFile);
fprintf('Format:       %d Hz | %d ch | %d samples (%.2f s) | %d-bit\n', ...
    fs, info.NumChannels, nSamples, durationSec, info.BitsPerSample);
fprintf('Spectrogram:  %d freq bins (%.0f Hz - %.0f Hz) x %d frames = %d cells\n', ...
    numel(F_pos), F_pos(1), F_pos(end), numel(T), numel(F_pos) * numel(T));
fprintf('Elapsed:      %.2f s\n', elapsed);
fprintf('Controls:     Drag = linked pan | Ctrl+Wheel = X zoom | Alt+Wheel = Y zoom | [A] = Y Auto-Fit\n');
