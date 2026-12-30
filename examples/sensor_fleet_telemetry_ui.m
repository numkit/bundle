%% Autonomous Fleet Sensor Telemetry & Anomaly Explorer (App Designer UI)
% Enterprise telemetry & predictive-maintenance dashboard built with
% `uifigure`, `uigridlayout`, KPI cards (`uipanel` + `uilabel` + `uilamp`),
% hierarchical asset explorer (`uitree` + `uitreenode` + `expand`), dual
% `uiaxes` plots (time-series excursion detector & spectral/histogram view),
% editable alarm-threshold `uitable`, diagnostic `uitextarea` log, and
% `uihyperlink`. Runs unmodified in both NumKit and MATLAB R2021a+.

close all;
rng(17);

fig = uifigure(Name='Autonomous Fleet Telemetry & Anomaly Explorer', ...
               Position=[70, 70, 1200, 720]);

rootGrid = uigridlayout(fig, [3, 3], ...
    RowHeight={76, '1x', 210}, ...
    ColumnWidth={255, '1x', 340}, ...
    Padding=[12, 12, 12, 12], ...
    RowSpacing=10, ...
    ColumnSpacing=12);

%% 1. Top KPI Summary Cards Row (Spans all 3 columns)
kpiRow = uigridlayout(rootGrid, [1, 4], ...
    RowHeight={'1x'}, ...
    ColumnWidth={'1x', '1x', '1x', 280}, ...
    Padding=[0, 0, 0, 0], ...
    ColumnSpacing=10);
kpiRow.Layout.Row = 1;
kpiRow.Layout.Column = [1, 3];

% KPI Card 1: Active Asset
cardAsset = uipanel(kpiRow, BorderType='line');
cg1 = uigridlayout(cardAsset, [2, 1], RowHeight={18, '1x'}, Padding=[10, 6, 10, 6], RowSpacing=2);
uilabel(cg1, Text='SELECTED SUBSYSTEM', FontSize=10, FontWeight='bold', FontColor=[0.42, 0.46, 0.52]);
lblKpiAsset = uilabel(cg1, Text='Turbine Alpha-01 / Bearing Vib', FontSize=14, FontWeight='bold');

% KPI Card 2: RMS & Peak Reading
cardPeak = uipanel(kpiRow, BorderType='line');
cg2 = uigridlayout(cardPeak, [2, 1], RowHeight={18, '1x'}, Padding=[10, 6, 10, 6], RowSpacing=2);
uilabel(cg2, Text='PEAK / RMS TELEMETRY', FontSize=10, FontWeight='bold', FontColor=[0.42, 0.46, 0.52]);
lblKpiPeak = uilabel(cg2, Text='4.82 mm/s  (RMS 2.41)', FontSize=15, FontWeight='bold', FontColor=[0.00, 0.45, 0.74]);

% KPI Card 3: Fleet Health Status
cardHealth = uipanel(kpiRow, BorderType='line');
cg3 = uigridlayout(cardHealth, [2, 2], RowHeight={18, '1x'}, ColumnWidth={22, '1x'}, Padding=[10, 6, 10, 6], RowSpacing=2, ColumnSpacing=8);
lblHTitle = uilabel(cg3, Text='ANOMALY DETECTOR STATUS', FontSize=10, FontWeight='bold', FontColor=[0.42, 0.46, 0.52]);
lblHTitle.Layout.Row = 1; lblHTitle.Layout.Column = [1, 2];
lampHealth = uilamp(cg3, Color=[0.94, 0.60, 0.08]);
lblKpiHealth = uilabel(cg3, Text='3 EXCURSIONS DETECTED', FontSize=14, FontWeight='bold', FontColor=[0.76, 0.40, 0.04]);

% KPI Card 4: Quick Filter & Mode Controls
cardCtrl = uipanel(kpiRow, BorderType='line');
cg4 = uigridlayout(cardCtrl, [2, 2], RowHeight={'1x', '1x'}, ColumnWidth={90, '1x'}, Padding=[8, 6, 8, 6], RowSpacing=4, ColumnSpacing=6);
uilabel(cg4, Text='Window:');
ddWindow = uidropdown(cg4, Items={'Last 60 sec (10 Hz)', 'Last 120 sec (10 Hz)', 'Burst 30 sec (High-Res)'}, ...
    Value='Last 60 sec (10 Hz)');
uilabel(cg4, Text='Detrend:');
swDetrend = uiswitch(cg4, 'slider', Items={'Raw', 'AC'}, Value='Raw');

%% 2. Left Asset Hierarchy Explorer (`uitree` + `uitreenode`)
treePanel = uipanel(rootGrid, Title='Fleet Subsystem Hierarchy', FontWeight='bold');
treePanel.Layout.Row = [2, 3];
treePanel.Layout.Column = 1;

treeGrid = uigridlayout(treePanel, [4, 1], ...
    RowHeight={'1x', 22, 26, 30}, ...
    ColumnWidth={'1x'}, ...
    Padding=[8, 8, 8, 8], ...
    RowSpacing=6);

assetTree = uitree(treeGrid);

nTurbine = uitreenode(assetTree, Text='Turbine Alpha-01', NodeData=1);
nVib = uitreenode(nTurbine, Text='Bearing Vibration (mm/s)', NodeData=1);
nTemp = uitreenode(nTurbine, Text='Stator Winding Temp (C)', NodeData=2);

nComp = uitreenode(assetTree, Text='Compressor Beta-02', NodeData=3);
nPress = uitreenode(nComp, Text='Discharge Pressure (bar)', NodeData=3);
nFlow = uitreenode(nComp, Text='Mass Flow Rate (kg/s)', NodeData=4);

nPower = uitreenode(assetTree, Text='Inverter Gamma-03', NodeData=5);
nBus = uitreenode(nPower, Text='DC Bus Ripple (Vpp)', NodeData=5);

expand(assetTree);
assetTree.SelectedNodes = nVib;

uilabel(treeGrid, Text='Operator Tag / Annotation:');
edtTag = uieditfield(treeGrid, 'text', Value='SHIFT-AINSPECT', Placeholder='Enter log tag...');
btnAck = uibutton(treeGrid, 'push', Text='Log Snapshot to Console', ...
    BackgroundColor=[0.00, 0.45, 0.74], FontColor=[1.0, 1.0, 1.0], FontWeight='bold');

%% 3. Center & Right Live Telemetry Axes
axStream = uiaxes(rootGrid);
axStream.Layout.Row = 2;
axStream.Layout.Column = 2;

axDist = uiaxes(rootGrid);
axDist.Layout.Row = 2;
axDist.Layout.Column = 3;

%% 4. Bottom Alarm Threshold Table & Event Log
alarmPanel = uipanel(rootGrid, Title='Channel Alarm Thresholds (Double-Click Limit to Edit)', FontWeight='bold');
alarmPanel.Layout.Row = 3;
alarmPanel.Layout.Column = 2;
alarmGrid = uigridlayout(alarmPanel, [1, 1], Padding=[6, 6, 6, 6]);

alarmTable = uitable(alarmGrid, ...
    ColumnName={'Channel', 'Unit', 'Mean', 'Peak', 'Warn Limit', 'Excursions', 'Alarm'}, ...
    ColumnEditable=[false, false, false, false, true, false, false], ...
    RowName={});

logPanel = uipanel(rootGrid, Title='Diagnostic Event Log & Incident Trace', FontWeight='bold');
logPanel.Layout.Row = 3;
logPanel.Layout.Column = 3;
logGrid = uigridlayout(logPanel, [2, 1], RowHeight={'1x', 20}, Padding=[8, 6, 8, 8], RowSpacing=4);

txtLog = uitextarea(logGrid, Editable='off', Value={'[00:00.0] Telemetry session initialized.'});
lnkSpec = uihyperlink(logGrid, Text='ISO-10816 Vibration Severity Standard Reference', ...
    URL='https://www.iso.org/standard/30192.html');

%% 5. Synthesize Multi-Channel Fleet Dataset & Wire Callbacks
st = struct();
st.names = { ...
    'Bearing Vibration', ...
    'Stator Winding Temp', ...
    'Discharge Pressure', ...
    'Mass Flow Rate', ...
    'DC Bus Ripple'};
st.units = {'mm/s', 'degC', 'bar', 'kg/s', 'Vpp'};
st.warnLimits = [4.10; 84.0; 13.2; 27.5; 1.85];
st.selectedCh = 1;
st.assetTree = assetTree;
st.ddWindow = ddWindow;
st.swDetrend = swDetrend;
st.edtTag = edtTag;
st.lblKpiAsset = lblKpiAsset;
st.lblKpiPeak = lblKpiPeak;
st.lampHealth = lampHealth;
st.lblKpiHealth = lblKpiHealth;
st.axStream = axStream;
st.axDist = axDist;
st.alarmTable = alarmTable;
st.txtLog = txtLog;
st.lnkSpec = lnkSpec;
fig.UserData = st;

assetTree.SelectionChangedFcn = @(s, e) onTreeSelected(fig, e);
ddWindow.ValueChangedFcn = @(s, e) refreshTelemetryView(fig, '');
swDetrend.ValueChangedFcn = @(s, e) refreshTelemetryView(fig, '');
alarmTable.CellEditCallback = @(s, e) onThresholdEdited(fig, e);
btnAck.ButtonPushedFcn = @(s, e) refreshTelemetryView(fig, sprintf('[SNAPSHOT %s] Logged active channel metrics.', fig.UserData.edtTag.Value));

refreshTelemetryView(fig, '[BOOT] Connected 5 telemetry streams across 3 fleet assets.');
drawnow;

%% Local Callbacks
function onTreeSelected(fig, ev)
    st = fig.UserData;
    node = ev.SelectedNodes;
    if ~isempty(node) && ~isempty(node.NodeData)
        ch = round(node.NodeData(1));
        if ch >= 1 && ch <= 5
            st.selectedCh = ch;
            fig.UserData = st;
            refreshTelemetryView(fig, sprintf('[SELECT] Switched focus to %s.', st.names{ch}));
        end
    end
end

function onThresholdEdited(fig, ev)
    st = fig.UserData;
    r = ev.Indices(1);
    c = ev.Indices(2);
    if c == 5 && r >= 1 && r <= 5 && isnumeric(ev.NewData) && isfinite(ev.NewData) && ev.NewData > 0
        st.warnLimits(r) = ev.NewData;
        st.selectedCh = r;
        fig.UserData = st;
        refreshTelemetryView(fig, sprintf('[THRESHOLD] Updated %s limit to %.2f %s.', ...
            st.names{r}, ev.NewData, st.units{r}));
    end
end

function refreshTelemetryView(fig, newLogLine)
    st = fig.UserData;
    winStr = st.ddWindow.Value;
    if strcmp(winStr, 'Last 120 sec (10 Hz)')
        N = 480; tEnd = 120;
    elseif strcmp(winStr, 'Burst 30 sec (High-Res)')
        N = 300; tEnd = 30;
    else
        N = 360; tEnd = 60;
    end
    t = linspace(0, tEnd, N);

    % Generate deterministic multi-sensor telemetry with transient anomaly bursts
    rng(17);
    S = zeros(5, N);
    S(1, :) = 2.15 + 0.55 * sin(2 * pi * 0.12 * t) + 0.28 * randn(1, N);
    S(1, round(0.58 * N):round(0.65 * N)) = S(1, round(0.58 * N):round(0.65 * N)) + 2.25;

    S(2, :) = 76.5 + 3.8 * sin(2 * pi * 0.03 * t) + 0.75 * randn(1, N);
    S(2, round(0.75 * N):round(0.80 * N)) = S(2, round(0.75 * N):round(0.80 * N)) + 5.2;

    S(3, :) = 11.4 + 0.65 * cos(2 * pi * 0.09 * t) + 0.25 * randn(1, N);
    S(4, :) = 24.2 + 1.15 * sin(2 * pi * 0.07 * t + 0.8) + 0.45 * randn(1, N);
    S(5, :) = 1.12 + 0.24 * sin(2 * pi * 0.25 * t) + 0.16 * randn(1, N);
    S(5, round(0.32 * N):round(0.36 * N)) = S(5, round(0.32 * N):round(0.36 * N)) + 0.92;

    if strcmp(st.swDetrend.Value, 'AC')
        for c = 1:5
            S(c, :) = S(c, :) - mean(S(c, :));
        end
    end

    ch = st.selectedCh;
    sig = S(ch, :);
    limVal = st.warnLimits(ch);
    if strcmp(st.swDetrend.Value, 'AC')
        limVal = 0.55 * limVal;
    end

    % Moving-average trend (15-sample boxcar)
    kWin = ones(1, 15) / 15;
    trend = conv(sig, kWin, 'same');
    excIdx = find(sig > limVal);

    % 1. Time-Series Stream Plot with Anomaly Markers
    plot(st.axStream, t, sig, '-', 'Color', [0.00, 0.45, 0.74], ...
         'LineWidth', 1.2, 'DisplayName', sprintf('%s (%s)', st.names{ch}, st.units{ch}));
    hold(st.axStream, 'on');
    plot(st.axStream, t, trend, '-', 'Color', [0.16, 0.68, 0.36], ...
         'LineWidth', 2.0, 'DisplayName', '15-pt Moving Avg');
    if ~isempty(excIdx)
        plot(st.axStream, t(excIdx), sig(excIdx), 'o', ...
             'Color', [0.86, 0.18, 0.18], 'MarkerFaceColor', [0.92, 0.24, 0.24], ...
             'MarkerSize', 5, 'DisplayName', 'Threshold Excursion');
    end
    yline(st.axStream, limVal, '--', sprintf('Warn = %.2f', limVal), 'HandleVisibility', 'off');
    hold(st.axStream, 'off');
    grid(st.axStream, 'on');
    xlim(st.axStream, [0, tEnd]);
    yPad = max(0.5, 0.2 * (max(sig) - min(sig)));
    ylim(st.axStream, [min(sig) - yPad, max(max(sig), limVal) + yPad]);
    title(st.axStream, sprintf('Live Telemetry Stream: %s', st.names{ch}));
    xlabel(st.axStream, 'Time Window (s)');
    ylabel(st.axStream, sprintf('Reading (%s)', st.units{ch}));
    legend(st.axStream, 'Location', 'northwest');

    % 2. Amplitude Distribution Histogram (14 bins)
    nBins = 14;
    edges = linspace(min(sig) - 1e-6, max(sig) + 1e-6, nBins + 1);
    centers = 0.5 * (edges(1:end-1) + edges(2:end));
    counts = zeros(1, nBins);
    for b = 1:nBins
        counts(b) = sum(sig >= edges(b) & sig < edges(b + 1));
    end
    bar(st.axDist, centers, counts, 0.82, 'FaceColor', [0.00, 0.45, 0.74], ...
        'DisplayName', 'Sample Count');
    hold(st.axDist, 'on');
    xline(st.axDist, limVal, '--', 'Warn', 'HandleVisibility', 'off');
    hold(st.axDist, 'off');
    grid(st.axDist, 'on');
    title(st.axDist, 'Amplitude Distribution & Tail Excursions');
    xlabel(st.axDist, sprintf('%s (%s)', st.names{ch}, st.units{ch}));
    ylabel(st.axDist, 'Samples');

    % 3. Populate All-Channel Threshold Table & Fleet KPIs
    rows = cell(5, 7);
    totalAlarms = 0;
    for k = 1:5
        sk = S(k, :);
        lk = st.warnLimits(k);
        if strcmp(st.swDetrend.Value, 'AC')
            lk = 0.55 * lk;
        end
        nExc = sum(sk > lk);
        isAlarm = (nExc > 0);
        if isAlarm
            totalAlarms = totalAlarms + 1;
        end
        rows{k, 1} = st.names{k};
        rows{k, 2} = st.units{k};
        rows{k, 3} = round(mean(sk) * 100) / 100;
        rows{k, 4} = round(max(sk) * 100) / 100;
        rows{k, 5} = round(st.warnLimits(k) * 100) / 100;
        rows{k, 6} = nExc;
        rows{k, 7} = isAlarm;
    end
    st.alarmTable.Data = rows;

    rmsVal = sqrt(mean(sig .^ 2));
    st.lblKpiAsset.Text = sprintf('%s (%s)', st.names{ch}, st.units{ch});
    st.lblKpiPeak.Text = sprintf('Peak %.2f %s  |  RMS %.2f', max(sig), st.units{ch}, rmsVal);

    if numel(excIdx) == 0
        st.lampHealth.Color = [0.16, 0.76, 0.34];
        st.lblKpiHealth.Text = sprintf('NOMINAL (0 EXCURSIONS, %d CH ALARMS)', totalAlarms);
        st.lblKpiHealth.FontColor = [0.10, 0.45, 0.22];
    else
        st.lampHealth.Color = [0.94, 0.56, 0.08];
        st.lblKpiHealth.Text = sprintf('%d SAMPLES OVER LIMIT (%d CH ALARMS)', numel(excIdx), totalAlarms);
        st.lblKpiHealth.FontColor = [0.76, 0.38, 0.04];
    end

    if ~isempty(newLogLine)
        prev = st.txtLog.Value;
        if ischar(prev)
            prev = {prev};
        end
        prev{end + 1, 1} = newLogLine;
        if numel(prev) > 6
            prev = prev(end-5:end);
        end
        st.txtLog.Value = prev;
    end
end
