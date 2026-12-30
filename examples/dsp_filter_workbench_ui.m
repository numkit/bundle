%% Interactive DSP Filter & Spectral Analysis Workbench (App Designer UI)
% Self-contained interactive engineering application built entirely with
% programmatic `uifigure`, `uigridlayout`, `uipanel`, `uitabgroup`, `uiaxes`,
% `uitable`, and typed `ValueChangedFcn` / `ButtonPushedFcn` / `CellEditCallback`
% handlers. Runs unmodified in both NumKit and MATLAB R2021a+.

close all;
rng(42);

fig = uifigure(Name='DSP Filter & Spectral Analysis Workbench', ...
               Position=[80, 80, 1180, 720]);

rootGrid = uigridlayout(fig, [2, 2], ...
    RowHeight={'1x', 185}, ...
    ColumnWidth={295, '1x'}, ...
    Padding=[12, 12, 12, 12], ...
    RowSpacing=10, ...
    ColumnSpacing=12);

%% 1. Left Control Panel
ctrlPanel = uipanel(rootGrid, Title='Filter Design & Signal Synthesis', FontWeight='bold');
ctrlPanel.Layout.Row = [1, 2];
ctrlPanel.Layout.Column = 1;

ctrlGrid = uigridlayout(ctrlPanel, [14, 1], ...
    RowHeight={24, 18, 26, 18, 28, 18, 26, 18, 28, 24, 22, 32, 18, '1x'}, ...
    ColumnWidth={'1x'}, ...
    Padding=[10, 10, 10, 10], ...
    RowSpacing=6);

% Row 1: Status lamp + label
statusGrid = uigridlayout(ctrlGrid, [1, 2], ...
    RowHeight={'1x'}, ColumnWidth={22, '1x'}, ...
    Padding=[0, 0, 0, 0], ColumnSpacing=8);
statusLamp = uilamp(statusGrid, Color=[0.16, 0.76, 0.34]);
statusLabel = uilabel(statusGrid, Text='PASSBAND STABLE (-3 dB LOCK)', ...
    FontWeight='bold', FontColor=[0.10, 0.45, 0.22]);

% Rows 2-3: Filter topology dropdown
uilabel(ctrlGrid, Text='Filter Topology:');
ddType = uidropdown(ctrlGrid, ...
    Items={'Lowpass Windowed Sinc', 'Bandpass Resonator', 'Highpass Differentiator', 'Notch 50 Hz Canceller'}, ...
    Value='Lowpass Windowed Sinc');

% Rows 4-5: Cutoff frequency slider
lblCutoff = uilabel(ctrlGrid, Text='Cutoff Frequency: 65 Hz');
sldCutoff = uislider(ctrlGrid, Limits=[15, 220], Value=65);

% Rows 6-7: Filter order spinner
uilabel(ctrlGrid, Text='FIR Kernel Taps (Order):');
spnOrder = uispinner(ctrlGrid, Limits=[8, 96], Step=4, Value=36);

% Rows 8-9: Input SNR slider
lblSnr = uilabel(ctrlGrid, Text='Input Noise Level (SNR): 16 dB');
sldSnr = uislider(ctrlGrid, Limits=[2, 36], Value=16);

% Row 10: 50 Hz line hum switch
humRow = uigridlayout(ctrlGrid, [1, 2], ...
    RowHeight={'1x'}, ColumnWidth={'1x', 95}, ...
    Padding=[0, 0, 0, 0], ColumnSpacing=6);
uilabel(humRow, Text='50 Hz Line Interference:');
swHum = uiswitch(humRow, 'slider', Items={'Off', 'On'}, Value='On');

% Row 11: Zero-phase checkbox
chkZeroPhase = uicheckbox(ctrlGrid, Text='Zero-Phase Forward-Backward Pass', Value=true);

% Row 12: Action buttons
btnRow = uigridlayout(ctrlGrid, [1, 2], ...
    RowHeight={'1x'}, ColumnWidth={'1x', '1x'}, ...
    Padding=[0, 0, 0, 0], ColumnSpacing=8);
btnApply = uibutton(btnRow, 'push', Text='Recompute DSP', ...
    BackgroundColor=[0.00, 0.45, 0.74], FontColor=[1.0, 1.0, 1.0], FontWeight='bold');
btnNorm = uibutton(btnRow, 'state', Text='Normalize Peak', Value=false);

% Rows 13-14: Telemetry summary box
uilabel(ctrlGrid, Text='Filter Diagnostics Summary:', FontWeight='bold');
txtSummary = uitextarea(ctrlGrid, Editable='off', ...
    Value={'Fs = 1000 Hz  |  N = 512 samples'; 'Initializing DSP pipeline...'});

%% 2. Top-Right Tabbed Analysis Views
tabs = uitabgroup(rootGrid);
tabs.Layout.Row = 1;
tabs.Layout.Column = 2;

tabWaveSpec = uitab(tabs, Title='Waveform & Magnitude Spectrum');
wsGrid = uigridlayout(tabWaveSpec, [1, 2], ...
    RowHeight={'1x'}, ColumnWidth={'1x', '1x'}, ...
    Padding=[8, 8, 8, 8], ColumnSpacing=10);
axTime = uiaxes(wsGrid);
axMag = uiaxes(wsGrid);

tabImpulse = uitab(tabs, Title='Impulse & Step Response');
impGrid = uigridlayout(tabImpulse, [1, 2], ...
    RowHeight={'1x'}, ColumnWidth={'1x', '1x'}, ...
    Padding=[8, 8, 8, 8], ColumnSpacing=10);
axImp = uiaxes(impGrid);
axStep = uiaxes(impGrid);

%% 3. Bottom-Right Harmonic & Stage Metrics Table
tblPanel = uipanel(rootGrid, Title='Spectral Band Measurements & Pass/Fail Thresholds', FontWeight='bold');
tblPanel.Layout.Row = 2;
tblPanel.Layout.Column = 2;

tblGrid = uigridlayout(tblPanel, [1, 1], Padding=[6, 6, 6, 6]);
metricsTable = uitable(tblGrid, ...
    ColumnName={'Band / Tone', 'Freq (Hz)', 'Input (dB)', 'Filtered (dB)', 'Gain (dB)', 'Limit (dB)', 'Pass'}, ...
    ColumnEditable=[false, false, false, false, false, true, false], ...
    RowName={});

%% 4. Store Handles & Wire Interactive Callbacks
uiState = struct();
uiState.ddType = ddType;
uiState.sldCutoff = sldCutoff;
uiState.lblCutoff = lblCutoff;
uiState.spnOrder = spnOrder;
uiState.sldSnr = sldSnr;
uiState.lblSnr = lblSnr;
uiState.swHum = swHum;
uiState.chkZeroPhase = chkZeroPhase;
uiState.btnNorm = btnNorm;
uiState.statusLamp = statusLamp;
uiState.statusLabel = statusLabel;
uiState.txtSummary = txtSummary;
uiState.axTime = axTime;
uiState.axMag = axMag;
uiState.axImp = axImp;
uiState.axStep = axStep;
uiState.metricsTable = metricsTable;
uiState.limitsDb = [-1.5; -1.5; -18.0; -20.0];
fig.UserData = uiState;

cb = @(src, ev) updateDspWorkbench(fig);
ddType.ValueChangedFcn = cb;
sldCutoff.ValueChangedFcn = cb;
spnOrder.ValueChangedFcn = cb;
sldSnr.ValueChangedFcn = cb;
swHum.ValueChangedFcn = cb;
chkZeroPhase.ValueChangedFcn = cb;
btnApply.ButtonPushedFcn = cb;
btnNorm.ValueChangedFcn = cb;
metricsTable.CellEditCallback = @(src, ev) onLimitCellEdited(fig, ev);

updateDspWorkbench(fig);
drawnow;

%% Local Callback Functions
function onLimitCellEdited(fig, ev)
    st = fig.UserData;
    r = ev.Indices(1);
    c = ev.Indices(2);
    if c == 6 && r >= 1 && r <= numel(st.limitsDb) && isnumeric(ev.NewData) && isfinite(ev.NewData)
        st.limitsDb(r) = ev.NewData;
        fig.UserData = st;
    end
    updateDspWorkbench(fig);
end

function updateDspWorkbench(fig)
    st = fig.UserData;
    fs = 1000;
    N = 512;
    t = (0:N-1) / fs;

    fc = st.sldCutoff.Value;
    M = round(st.spnOrder.Value);
    if mod(M, 2) == 1
        M = M + 1;
    end
    snrDb = st.sldSnr.Value;

    st.lblCutoff.Text = sprintf('Cutoff Frequency: %.0f Hz', fc);
    st.lblSnr.Text = sprintf('Input Noise Level (SNR): %.0f dB', snrDb);

    % Synthesize multi-tone test waveform + optional 50 Hz interference + deterministic noise
    cleanSig = 1.0 * sin(2 * pi * 20 * t) + 0.65 * sin(2 * pi * 42 * t + 0.4);
    humAmp = 0.0;
    if strcmp(st.swHum.Value, 'On')
        humAmp = 0.55;
    end
    interf = humAmp * sin(2 * pi * 50 * t) + 0.50 * sin(2 * pi * 145 * t);
    rng(42);
    noiseStd = 10 ^ (-snrDb / 20);
    rawSig = cleanSig + interf + noiseStd * randn(size(t));

    % Windowed-sinc FIR kernel synthesis (portable core math, zero toolbox requirement)
    nTap = -M/2 : M/2;
    win = 0.54 + 0.46 * cos(2 * pi * nTap / M);
    wn = fc / (fs / 2);
    hLp = 2 * (fc / fs) * sincVec(2 * (fc / fs) * nTap) .* win;
    hLp = hLp / sum(hLp);

    topo = st.ddType.Value;
    if strcmp(topo, 'Lowpass Windowed Sinc')
        h = hLp;
    elseif strcmp(topo, 'Highpass Differentiator')
        h = -hLp;
        h(M/2 + 1) = h(M/2 + 1) + 1.0;
    elseif strcmp(topo, 'Bandpass Resonator')
        bw = max(12, 0.35 * fc);
        h1 = 2 * ((fc + bw/2) / fs) * sincVec(2 * ((fc + bw/2) / fs) * nTap) .* win;
        h0 = 2 * (max(5, fc - bw/2) / fs) * sincVec(2 * (max(5, fc - bw/2) / fs) * nTap) .* win;
        h = (h1 / sum(h1)) - (h0 / sum(h0));
    else
        % 50 Hz narrow notch FIR
        f0 = 50;
        hBand = 2 * (12 / fs) * sincVec(2 * (12 / fs) * nTap) .* cos(2 * pi * f0 * nTap / fs) .* win;
        h = -hBand;
        h(M/2 + 1) = h(M/2 + 1) + 1.0;
    end

    % Apply causal or zero-phase forward-backward convolution
    yFull = conv(rawSig, h, 'same');
    if st.chkZeroPhase.Value
        yFull = fliplr(conv(fliplr(yFull), h, 'same'));
    end
    if st.btnNorm.Value
        pk = max(abs(yFull));
        if pk > 1e-9
            yFull = yFull / pk;
        end
    end

    % 1. Time-domain waveform plot
    idxShow = 1:220;
    plot(st.axTime, t(idxShow) * 1000, rawSig(idxShow), '-', ...
         'Color', [0.72, 0.76, 0.82], 'LineWidth', 1.0, 'DisplayName', 'Noisy Input');
    hold(st.axTime, 'on');
    plot(st.axTime, t(idxShow) * 1000, cleanSig(idxShow), '--', ...
         'Color', [0.20, 0.62, 0.32], 'LineWidth', 1.2, 'DisplayName', 'Clean Reference');
    plot(st.axTime, t(idxShow) * 1000, yFull(idxShow), '-', ...
         'Color', [0.00, 0.45, 0.74], 'LineWidth', 1.9, 'DisplayName', 'Filtered Output');
    hold(st.axTime, 'off');
    grid(st.axTime, 'on');
    xlim(st.axTime, [0, 220]);
    ylim(st.axTime, [-2.6, 2.6]);
    title(st.axTime, 'Time-Domain Signal Comparison (0 - 220 ms)');
    xlabel(st.axTime, 'Time (ms)');
    ylabel(st.axTime, 'Amplitude (V)');
    legend(st.axTime, 'Location', 'northeast');

    % 2. Magnitude spectrum & transfer function |H(f)|
    nFft = 512;
    fAxis = (0:(nFft/2)) * (fs / nFft);
    Xraw = abs(fft(rawSig, nFft)) / (N / 2);
    Yflt = abs(fft(yFull, nFft)) / (N / 2);
    Hf = abs(fft(h, nFft));
    if st.chkZeroPhase.Value
        Hf = Hf .^ 2;
    end
    rawDb = 20 * log10(max(Xraw(1:nFft/2+1), 1e-4));
    fltDb = 20 * log10(max(Yflt(1:nFft/2+1), 1e-4));
    hDb = 20 * log10(max(Hf(1:nFft/2+1), 1e-4));

    plot(st.axMag, fAxis, rawDb, '-', 'Color', [0.75, 0.78, 0.84], ...
         'LineWidth', 1.0, 'DisplayName', 'Input PSD (dBV)');
    hold(st.axMag, 'on');
    plot(st.axMag, fAxis, fltDb, '-', 'Color', [0.00, 0.45, 0.74], ...
         'LineWidth', 1.5, 'DisplayName', 'Filtered PSD (dBV)');
    plot(st.axMag, fAxis, hDb, '-', 'Color', [0.85, 0.33, 0.10], ...
         'LineWidth', 1.8, 'DisplayName', '|H(f)| Response');
    yline(st.axMag, -3, '--', '-3 dB', 'HandleVisibility', 'off');
    xline(st.axMag, fc, ':', sprintf('fc=%.0fHz', fc), 'HandleVisibility', 'off');
    hold(st.axMag, 'off');
    grid(st.axMag, 'on');
    xlim(st.axMag, [0, 260]);
    ylim(st.axMag, [-65, 10]);
    title(st.axMag, 'Single-Sided Spectrum & Filter Magnitude |H(f)|');
    xlabel(st.axMag, 'Frequency (Hz)');
    ylabel(st.axMag, 'Magnitude (dB)');
    legend(st.axMag, 'Location', 'northeast');

    % 3. Impulse & Step response tab
    stem(st.axImp, nTap, h, 'filled', 'Color', [0.00, 0.45, 0.74], ...
         'LineWidth', 1.2, 'MarkerSize', 4);
    grid(st.axImp, 'on');
    title(st.axImp, sprintf('FIR Kernel Impulse Response (%d Taps)', M + 1));
    xlabel(st.axImp, 'Sample Index n');
    ylabel(st.axImp, 'h[n]');

    stepResp = cumsum(h);
    stairs(st.axStep, 0:numel(h)-1, stepResp, '-', 'Color', [0.85, 0.33, 0.10], 'LineWidth', 1.7);
    grid(st.axStep, 'on');
    title(st.axStep, 'Discrete Unit-Step Response s[n]');
    xlabel(st.axStep, 'Sample Index n');
    ylabel(st.axStep, 'Amplitude');

    % 4. Populate harmonic metrics table & status lamp
    probeFreqs = [20, 42, 50, 145];
    probeNames = {'Fundamental 20 Hz', 'Harmonic 42 Hz', 'Mains Hum 50 Hz', 'HF Spur 145 Hz'};
    rows = cell(4, 7);
    allPass = true;
    for k = 1:4
        [~, idxF] = min(abs(fAxis - probeFreqs(k)));
        inVal = round(rawDb(idxF) * 10) / 10;
        outVal = round(fltDb(idxF) * 10) / 10;
        gainVal = round(hDb(idxF) * 10) / 10;
        limVal = st.limitsDb(k);
        if k <= 2
            pass = (gainVal >= limVal);
        else
            pass = (gainVal <= limVal);
        end
        allPass = allPass && pass;
        rows{k, 1} = probeNames{k};
        rows{k, 2} = probeFreqs(k);
        rows{k, 3} = inVal;
        rows{k, 4} = outVal;
        rows{k, 5} = gainVal;
        rows{k, 6} = limVal;
        rows{k, 7} = pass;
    end
    st.metricsTable.Data = rows;

    rmsIn = sqrt(mean((rawSig - cleanSig) .^ 2));
    rmsOut = sqrt(mean((yFull - cleanSig) .^ 2));
    snrGain = 20 * log10(max(rmsIn, 1e-6) / max(rmsOut, 1e-6));

    if allPass
        st.statusLamp.Color = [0.16, 0.76, 0.34];
        st.statusLabel.Text = 'SPECIFICATION MET (ALL BANDS PASS)';
        st.statusLabel.FontColor = [0.10, 0.45, 0.22];
    else
        st.statusLamp.Color = [0.92, 0.56, 0.08];
        st.statusLabel.Text = 'SPEC WARNING (CHECK BAND LIMITS)';
        st.statusLabel.FontColor = [0.72, 0.36, 0.04];
    end

    st.txtSummary.Value = { ...
        sprintf('Topology: %s (%d taps, wn=%.3f)', topo, M + 1, wn); ...
        sprintf('Tracking RMSE: %.4f V -> %.4f V', rmsIn, rmsOut); ...
        sprintf('Effective SNR Improvement: %+.2f dB', snrGain); ...
        sprintf('Zero-Phase Mode: %d  |  50 Hz Hum: %s', double(st.chkZeroPhase.Value), st.swHum.Value)};
end

function y = sincVec(x)
    y = ones(size(x));
    nz = abs(x) > 1e-12;
    y(nz) = sin(pi * x(nz)) ./ (pi * x(nz));
end
