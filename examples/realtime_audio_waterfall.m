%% Real-Time Audio Spectrum Analyzer & Time-Frequency Waterfall
% Captures live audio frames via `audioDeviceReader` (microphone or system
% output loopback) and updates a dual-panel figure continuously using `drawnow`:
%   - Top panel:    smoothed single-sided magnitude spectrum (dBFS) + peak hold
%   - Bottom panel: scrolling 2D time-frequency waterfall spectrogram (dBFS)
%
% Stop anytime with the Stop button or by closing the figure (close / Close Figure).
% System audio stream resources are released automatically via `onCleanup`.

clear; clc;

%% 1. User-tunable parameters
captureMode     = 'auto';     % 'auto', 'mic', or 'loopback'
samplesPerFrame = 1024;
nfft            = 2048;
maxFreqKhz      = 16;
historyRows     = 180;
climDb          = [-95, 0];
emaAlpha        = 0.35;
peakDecayDb     = 0.45;

%% 2. Discover audio device & select capture source (with stereo + fallback cascade)
devInfo = audiodevinfo();
useLive = false;
useLoopback = false;
numCh = 1;
fs = 48000;
sourceLabel = 'Synthetic multi-tone FM + chirp';

candLists = {};
candLoopbacks = [];
candIoFlags = [];
if strcmpi(captureMode, 'mic')
    if ~isempty(devInfo.input)
        candLists{end + 1} = devInfo.input;
        candLoopbacks(end + 1) = false;
        candIoFlags(end + 1) = 1;
    end
elseif strcmpi(captureMode, 'loopback')
    if ~isempty(devInfo.output)
        candLists{end + 1} = devInfo.output;
        candLoopbacks(end + 1) = true;
        candIoFlags(end + 1) = 0;
    end
else
    if ~isempty(devInfo.input)
        candLists{end + 1} = devInfo.input;
        candLoopbacks(end + 1) = false;
        candIoFlags(end + 1) = 1;
    end
    if ~isempty(devInfo.output)
        candLists{end + 1} = devInfo.output;
        candLoopbacks(end + 1) = true;
        candIoFlags(end + 1) = 0;
    end
end

reader = [];
cleanupGuard = [];
for cIdx = 1:numel(candLists)
    targetList = candLists{cIdx};
    tryLoopback = logical(candLoopbacks(cIdx));
    ioFlag = candIoFlags(cIdx);
    chosenIdx = 1;
    if isfield(targetList, 'IsDefault')
        for k = 1:numel(targetList)
            if targetList(k).IsDefault
                chosenIdx = k;
                break;
            end
        end
    end
    candDev = targetList(chosenIdx);
    if tryLoopback && isfield(candDev, 'SupportsLoopback') && ~candDev.SupportsLoopback
        continue;
    end
    candFs = 48000;
    if isfield(candDev, 'PreferredSampleRate') && candDev.PreferredSampleRate >= 8000
        candFs = candDev.PreferredSampleRate;
    elseif isfield(candDev, 'ID')
        if audiodevinfo(ioFlag, candDev.ID, 48000, 16, 1) == 1
            candFs = 48000;
        elseif audiodevinfo(ioFlag, candDev.ID, 44100, 16, 1) == 1
            candFs = 44100;
        end
    end
    candCh = 1;
    if isfield(candDev, 'NumChannels')
        candCh = min(2, max(1, candDev.NumChannels));
    elseif isfield(candDev, 'ID') && audiodevinfo(ioFlag, candDev.ID, candFs, 16, 2) == 1
        candCh = 2;
    end
    try
        if tryLoopback
            candReader = audioDeviceReader( ...
                'SampleRate', candFs, ...
                'SamplesPerFrame', samplesPerFrame, ...
                'NumChannels', candCh, ...
                'Loopback', true, ...
                'OutputDataType', 'double');
        else
            candReader = audioDeviceReader( ...
                'SampleRate', candFs, ...
                'SamplesPerFrame', samplesPerFrame, ...
                'NumChannels', candCh, ...
                'OutputDataType', 'double');
        end
        setup(candReader);
        reader = candReader;
        cleanupGuard = onCleanup(@() release(reader));
        fs = candFs;
        numCh = candCh;
        useLive = true;
        useLoopback = tryLoopback;
        sourceLabel = candDev.Name;
        if useLoopback
            sourceLabel = [sourceLabel, ' (loopback)'];
        end
        break;
    catch err
        if exist('candReader', 'var') && ~isempty(candReader)
            try
                release(candReader);
            catch
            end
        end
        fprintf('Audio source "%s" unavailable (%s), trying fallback...\n', candDev.Name, err.message);
    end
end

fprintf('Source:      %s\n', sourceLabel);
fprintf('Sample rate: %d Hz (%d ch) | Frame: %d samples | FFT: %d | Rate: %.1f fps\n', ...
    fs, numCh, samplesPerFrame, nfft, fs / samplesPerFrame);

%% 3. Precompute frequency/time axes and periodic Hann window
nBins = floor(nfft / 2) + 1;
fAxisKhz = (0:(nBins - 1)) * (fs / nfft) / 1000.0;
maxDisplayKhz = min(maxFreqKhz, (fs / 2) / 1000.0);
maxBin = max(2, sum(fAxisKhz <= maxDisplayKhz));
fShowKhz = fAxisKhz(1:maxBin);

framePeriodSec = samplesPerFrame / fs;
tAxisSec = (0:(historyRows - 1)) * framePeriodSec;

idxWin = (0:(samplesPerFrame - 1))';
win = 0.5 - 0.5 * cos(2 * pi * idxWin / samplesPerFrame);
winGain = sum(win) / 2.0;

emaDb = ones(1, maxBin) * climDb(1);
peakDb = ones(1, maxBin) * climDb(1);
waterfallDb = ones(historyRows, maxBin) * climDb(1);

%% 4. Initialize or reuse singleton dual-panel live figure (preserves toolbar settings)
figTag = 'RealtimeAudioWaterfall';
hFig = findobj('Type', 'figure', 'Tag', figTag);
if isempty(hFig)
    hFig = figure( ...
        'Name', 'Real-Time Audio Spectrum & Waterfall', ...
        'NumberTitle', 'off', ...
        'Tag', figTag);
else
    hFig = hFig(1);
    figure(hFig);
    clf(hFig);
    set(hFig, ...
        'Name', 'Real-Time Audio Spectrum & Waterfall', ...
        'NumberTitle', 'off');
end

subplot(2, 1, 1);
hSpec = plot(fShowKhz, emaDb, 'LineWidth', 1.4);
hold on;
hPeak = plot(fShowKhz, peakDb, '--', 'LineWidth', 1.0);
hold off;
grid on;
xlim([0, maxDisplayKhz]);
ylim(climDb);
xlabel('Frequency (kHz)');
ylabel('Level (dBFS)');
legend('Spectrum', 'Peak Hold');
hTitle = title('Spectrum — Peak: -- Hz | -- dBFS');

subplot(2, 1, 2);
hImg = imagesc(fShowKhz, tAxisSec, waterfallDb);
xlim([0, maxDisplayKhz]);
ylim([0, tAxisSec(end)]);
clim(climDb);
colormap('turbo');
colorbar;
xlabel('Frequency (kHz)');
ylabel('History (s)');
title('Time-Frequency Waterfall (dBFS)');

drawnow;

%% 5. Real-time capture, FFT analysis, and streaming loop
frameCount = 0;
samplePhase = 0;
totalOverruns = 0;

while ishandle(hFig)
    if useLive
        [frame, overrun] = reader();
        totalOverruns = totalOverruns + overrun;
        if size(frame, 2) > 1
            x = mean(frame, 2);
        else
            x = frame(:, 1);
        end
    else
        tVec = (samplePhase + (0:(samplesPerFrame - 1))') / fs;
        samplePhase = samplePhase + samplesPerFrame;
        fmFreq = 1800 + 900 * sin(2 * pi * 0.35 * tVec);
        chirpFreq = 4200 + 2800 * mod(tVec * 0.4, 1.0);
        x = 0.35 * sin(2 * pi * 440 * tVec) + ...
            0.28 * sin(2 * pi * fmFreq .* tVec) + ...
            0.20 * sin(2 * pi * chirpFreq .* tVec) + ...
            0.015 * randn(samplesPerFrame, 1);
        pause(framePeriodSec);
    end

    xw = x .* win;
    spec = fft(xw, nfft);
    mag = abs(spec(1:maxBin))' / winGain;
    mag(1) = mag(1) * 0.5;
    magDb = max(20 * log10(max(mag, 1e-10)), climDb(1));

    emaDb = emaAlpha * magDb + (1.0 - emaAlpha) * emaDb;
    peakDb = max(emaDb, peakDb - peakDecayDb);

    waterfallDb(2:historyRows, :) = waterfallDb(1:(historyRows - 1), :);
    waterfallDb(1, :) = emaDb;

    set(hSpec, 'YData', emaDb);
    set(hPeak, 'YData', peakDb);
    set(hImg, 'CData', waterfallDb);

    frameCount = frameCount + 1;
    if mod(frameCount, 6) == 0
        [pkVal, pkIdx] = max(emaDb);
        pkHz = fShowKhz(pkIdx) * 1000.0;
        if useLive && totalOverruns > 0
            set(hTitle, 'String', sprintf('Spectrum — Peak: %.0f Hz | %.1f dBFS | Overruns: %d', pkHz, pkVal, totalOverruns));
        else
            set(hTitle, 'String', sprintf('Spectrum — Peak: %.0f Hz | %.1f dBFS', pkHz, pkVal));
        end
    end

    drawnow;
end
