%% Closed-Loop PID Servo Control & Stability Simulator (App Designer UI)
% Interactive control-systems engineering console showcasing `uimenu`,
% `uitoolbar`, `uigridlayout`, `uibuttongroup`, `uislider` + numeric
% `uieditfield` synchronization, three live `uiaxes` plots (step response,
% actuator effort with saturation rails, and open-loop Bode magnitude), and
% a benchmark comparison `uitable`. Runs unmodified in NumKit and MATLAB R2021a+.

close all;

fig = uifigure(Name='PID Servo Control & Stability Simulator', ...
               Position=[90, 90, 1180, 710]);

%% 1. Window Menu Bar & Toolbar
mFile = uimenu(fig, Text='Presets');
mAggr = uimenu(mFile, Text='Fast Servo Tracking (Kp=4.2, Ki=2.4, Kd=0.95)');
mCrit = uimenu(mFile, Text='Critically Damped (Kp=2.6, Ki=1.1, Kd=1.25)');
mCons = uimenu(mFile, Text='Conservative / Low Effort (Kp=1.5, Ki=0.6, Kd=0.7)', Separator='on');

tb = uitoolbar(fig);
toolReset = uipushtool(tb, Tooltip='Reset Default Gains');
toolDist = uitoggletool(tb, Tooltip='Inject Step Load Disturbance at t = 4.5 s', State='on', Separator='on');

%% 2. Root 2x3 Responsive Grid Layout
rootGrid = uigridlayout(fig, [2, 3], ...
    RowHeight={'1x', 235}, ...
    ColumnWidth={290, '1x', '1x'}, ...
    Padding=[12, 12, 12, 12], ...
    RowSpacing=10, ...
    ColumnSpacing=12);

% Left Sidebar Container
leftGrid = uigridlayout(rootGrid, [2, 1], ...
    RowHeight={122, '1x'}, ...
    ColumnWidth={'1x'}, ...
    Padding=[0, 0, 0, 0], ...
    RowSpacing=10);
leftGrid.Layout.Row = [1, 2];
leftGrid.Layout.Column = 1;

% Plant Dynamics Radio ButtonGroup (explicit pixel Positions inside ButtonGroup)
bgPlant = uibuttongroup(leftGrid, Title='Plant Dynamics G(s)', FontWeight='bold');
rbServo = uiradiobutton(bgPlant, Text='DC Servo Motor (wn=2.4, zeta=0.45)', ...
    Position=[12, 66, 255, 22], Value=true);
rbArm = uiradiobutton(bgPlant, Text='Flexible Robot Arm (wn=3.1, zeta=0.18)', ...
    Position=[12, 39, 255, 22]);
rbThermal = uiradiobutton(bgPlant, Text='Heavy Thermal Stage (wn=1.3, zeta=0.85)', ...
    Position=[12, 12, 255, 22]);

% PID Gains & Saturation Panel
gainPanel = uipanel(leftGrid, Title='PID Controller & Actuator Limits', FontWeight='bold');
gainGrid = uigridlayout(gainPanel, [11, 2], ...
    RowHeight={24, 22, 26, 22, 26, 22, 26, 26, 24, 30, '1x'}, ...
    ColumnWidth={'1x', 78}, ...
    Padding=[10, 10, 10, 10], ...
    RowSpacing=5, ...
    ColumnSpacing=8);

% Row 1: Stability Lamp + Label
lampRow = uigridlayout(gainGrid, [1, 2], ...
    RowHeight={'1x'}, ColumnWidth={22, '1x'}, Padding=[0, 0, 0, 0], ColumnSpacing=8);
lampRow.Layout.Row = 1;
lampRow.Layout.Column = [1, 2];
stabLamp = uilamp(lampRow, Color=[0.16, 0.76, 0.34]);
stabLabel = uilabel(lampRow, Text='CLOSED-LOOP STABLE (PM = 54 deg)', ...
    FontWeight='bold', FontColor=[0.10, 0.45, 0.22]);

% Rows 2-3: Proportional Gain Kp
lblKp = uilabel(gainGrid, Text='Proportional Gain (Kp):');
lblKp.Layout.Row = 2; lblKp.Layout.Column = [1, 2];
sldKp = uislider(gainGrid, Limits=[0.2, 8.0], Value=3.2);
sldKp.Layout.Row = 3; sldKp.Layout.Column = 1;
edtKp = uieditfield(gainGrid, 'numeric', Limits=[0.2, 8.0], Value=3.2, ValueDisplayFormat='%.2f');
edtKp.Layout.Row = 3; edtKp.Layout.Column = 2;

% Rows 4-5: Integral Gain Ki
lblKi = uilabel(gainGrid, Text='Integral Gain (Ki):');
lblKi.Layout.Row = 4; lblKi.Layout.Column = [1, 2];
sldKi = uislider(gainGrid, Limits=[0.0, 5.0], Value=1.6);
sldKi.Layout.Row = 5; sldKi.Layout.Column = 1;
edtKi = uieditfield(gainGrid, 'numeric', Limits=[0.0, 5.0], Value=1.6, ValueDisplayFormat='%.2f');
edtKi.Layout.Row = 5; edtKi.Layout.Column = 2;

% Rows 6-7: Derivative Gain Kd
lblKd = uilabel(gainGrid, Text='Derivative Gain (Kd):');
lblKd.Layout.Row = 6; lblKd.Layout.Column = [1, 2];
sldKd = uislider(gainGrid, Limits=[0.0, 3.0], Value=0.95);
sldKd.Layout.Row = 7; sldKd.Layout.Column = 1;
edtKd = uieditfield(gainGrid, 'numeric', Limits=[0.0, 3.0], Value=0.95, ValueDisplayFormat='%.2f');
edtKd.Layout.Row = 7; edtKd.Layout.Column = 2;

% Row 8: Actuator Saturation Spinner
uilabel(gainGrid, Text='Actuator Limit Umax (V):');
spnUmax = uispinner(gainGrid, Limits=[2, 24], Step=1, Value=8);

% Row 9: Anti-windup Checkbox
chkAw = uicheckbox(gainGrid, Text='Back-Calculation Anti-Windup Clamping', Value=true);
chkAw.Layout.Row = 9; chkAw.Layout.Column = [1, 2];

% Row 10: Simulate / Auto-Tune Button
btnAuto = uibutton(gainGrid, 'push', Text='Apply Optimal ITAE Tuning', ...
    BackgroundColor=[0.00, 0.45, 0.74], FontColor=[1.0, 1.0, 1.0], FontWeight='bold');
btnAuto.Layout.Row = 10; btnAuto.Layout.Column = [1, 2];

% Row 11: Equation / Notes Label
lblInfo = uilabel(gainGrid, ...
    Text='u(t) = sat(Kp*e + Ki*int(e) - Kd*dy/dt)', ...
    FontAngle='italic', FontColor=[0.35, 0.38, 0.44]);
lblInfo.Layout.Row = 11; lblInfo.Layout.Column = [1, 2];

%% 3. Three Engineering Plots + Benchmark Table
axStep = uiaxes(rootGrid);
axStep.Layout.Row = 1;
axStep.Layout.Column = 2;

axEffort = uiaxes(rootGrid);
axEffort.Layout.Row = 1;
axEffort.Layout.Column = 3;

axBode = uiaxes(rootGrid);
axBode.Layout.Row = 2;
axBode.Layout.Column = 2;

benchPanel = uipanel(rootGrid, Title='Step-Response & Robustness Benchmarks', FontWeight='bold');
benchPanel.Layout.Row = 2;
benchPanel.Layout.Column = 3;
benchGrid = uigridlayout(benchPanel, [1, 1], Padding=[6, 6, 6, 6]);
benchTable = uitable(benchGrid, ...
    ColumnName={'Controller', 'Rise (s)', 'Settle (s)', 'Overshoot %', 'IAE', 'Stable'}, ...
    ColumnEditable=[false, false, false, false, false, false], ...
    RowName={});

%% 4. State & Callbacks
st = struct();
st.bgPlant = bgPlant;
st.rbServo = rbServo;
st.rbArm = rbArm;
st.rbThermal = rbThermal;
st.sldKp = sldKp; st.edtKp = edtKp;
st.sldKi = sldKi; st.edtKi = edtKi;
st.sldKd = sldKd; st.edtKd = edtKd;
st.spnUmax = spnUmax;
st.chkAw = chkAw;
st.toolDist = toolDist;
st.stabLamp = stabLamp;
st.stabLabel = stabLabel;
st.axStep = axStep;
st.axEffort = axEffort;
st.axBode = axBode;
st.benchTable = benchTable;
fig.UserData = st;

sldKp.ValueChangedFcn = @(s, e) syncGain(fig, 'Kp', s.Value);
edtKp.ValueChangedFcn = @(s, e) syncGain(fig, 'Kp', s.Value);
sldKi.ValueChangedFcn = @(s, e) syncGain(fig, 'Ki', s.Value);
edtKi.ValueChangedFcn = @(s, e) syncGain(fig, 'Ki', s.Value);
sldKd.ValueChangedFcn = @(s, e) syncGain(fig, 'Kd', s.Value);
edtKd.ValueChangedFcn = @(s, e) syncGain(fig, 'Kd', s.Value);

bgPlant.SelectionChangedFcn = @(s, e) updatePidSim(fig);
spnUmax.ValueChangedFcn = @(s, e) updatePidSim(fig);
chkAw.ValueChangedFcn = @(s, e) updatePidSim(fig);
btnAuto.ButtonPushedFcn = @(s, e) applyPreset(fig, 2.85, 1.45, 1.10);
toolReset.ClickedCallback = @(s, e) applyPreset(fig, 3.20, 1.60, 0.95);
toolDist.ClickedCallback = @(s, e) updatePidSim(fig);
mAggr.MenuSelectedFcn = @(s, e) applyPreset(fig, 4.20, 2.40, 0.95);
mCrit.MenuSelectedFcn = @(s, e) applyPreset(fig, 2.60, 1.10, 1.25);
mCons.MenuSelectedFcn = @(s, e) applyPreset(fig, 1.50, 0.60, 0.70);

updatePidSim(fig);
drawnow;

%% Local Helper & Simulation Functions
function syncGain(fig, whichGain, val)
    st = fig.UserData;
    if strcmp(whichGain, 'Kp')
        st.sldKp.Value = val; st.edtKp.Value = val;
    elseif strcmp(whichGain, 'Ki')
        st.sldKi.Value = val; st.edtKi.Value = val;
    else
        st.sldKd.Value = val; st.edtKd.Value = val;
    end
    updatePidSim(fig);
end

function applyPreset(fig, kp, ki, kd)
    st = fig.UserData;
    st.sldKp.Value = kp; st.edtKp.Value = kp;
    st.sldKi.Value = ki; st.edtKi.Value = ki;
    st.sldKd.Value = kd; st.edtKd.Value = kd;
    updatePidSim(fig);
end

function updatePidSim(fig)
    st = fig.UserData;
    sel = st.bgPlant.SelectedObject;
    if sel == st.rbArm
        wn = 3.1; zeta = 0.18; kdc = 1.15;
    elseif sel == st.rbThermal
        wn = 1.3; zeta = 0.85; kdc = 0.90;
    else
        wn = 2.4; zeta = 0.45; kdc = 1.00;
    end

    kp = st.sldKp.Value;
    ki = st.sldKi.Value;
    kd = st.sldKd.Value;
    umax = st.spnUmax.Value;
    useAw = st.chkAw.Value;
    useDist = strcmp(st.toolDist.State, 'on');

    [t, r, y, u, uP, uI] = simulateLoop(wn, zeta, kdc, kp, ki, kd, umax, useAw, useDist);
    [~, ~, yPd, ~, ~, ~] = simulateLoop(wn, zeta, kdc, 2.2, 0.0, 0.85, umax, true, useDist);

    % 1. Closed-Loop Step & Disturbance Response
    plot(st.axStep, t, r, '--', 'Color', [0.45, 0.48, 0.54], ...
         'LineWidth', 1.2, 'DisplayName', 'Setpoint r(t)');
    hold(st.axStep, 'on');
    plot(st.axStep, t, yPd, ':', 'Color', [0.85, 0.33, 0.10], ...
         'LineWidth', 1.4, 'DisplayName', 'Baseline PD (No I)');
    plot(st.axStep, t, y, '-', 'Color', [0.00, 0.45, 0.74], ...
         'LineWidth', 2.0, 'DisplayName', 'Active PID y(t)');
    yline(st.axStep, 1.02, ':', '+2%', 'HandleVisibility', 'off');
    yline(st.axStep, 0.98, ':', '-2%', 'HandleVisibility', 'off');
    if useDist
        xline(st.axStep, 4.5, '--', 'Load Dist.', 'HandleVisibility', 'off');
    end
    hold(st.axStep, 'off');
    grid(st.axStep, 'on');
    xlim(st.axStep, [0, 8]);
    ylim(st.axStep, [-0.1, max(1.45, max(y) * 1.12)]);
    title(st.axStep, 'Closed-Loop Step & Load Disturbance Response');
    xlabel(st.axStep, 'Time (s)');
    ylabel(st.axStep, 'Position y(t)');
    legend(st.axStep, 'Location', 'southeast');

    % 2. Control Effort & Saturation Rails
    plot(st.axEffort, t, u, '-', 'Color', [0.00, 0.45, 0.74], ...
         'LineWidth', 1.8, 'DisplayName', 'Total u(t)');
    hold(st.axEffort, 'on');
    plot(st.axEffort, t, uP, '--', 'Color', [0.93, 0.69, 0.13], ...
         'LineWidth', 1.2, 'DisplayName', 'P-Term');
    plot(st.axEffort, t, uI, '-', 'Color', [0.16, 0.66, 0.36], ...
         'LineWidth', 1.3, 'DisplayName', 'I-Term');
    yline(st.axEffort, umax, '--', '+Umax', 'HandleVisibility', 'off');
    yline(st.axEffort, -umax, '--', '-Umax', 'HandleVisibility', 'off');
    hold(st.axEffort, 'off');
    grid(st.axEffort, 'on');
    xlim(st.axEffort, [0, 8]);
    ylim(st.axEffort, [-umax * 1.25, umax * 1.25]);
    title(st.axEffort, 'Actuator Control Effort & Saturation Rails');
    xlabel(st.axEffort, 'Time (s)');
    ylabel(st.axEffort, 'Command u(t) (V)');
    legend(st.axEffort, 'Location', 'northeast');

    % 3. Open-Loop & Sensitivity Frequency Response (dB)
    w = linspace(0.2, 18, 240);
    jw = 1i * w;
    Gp = (kdc * wn^2) ./ (jw.^2 + 2 * zeta * wn * jw + wn^2);
    Gc = kp + ki ./ jw + (kd * jw) ./ (1 + 0.05 * jw);
    L = Gp .* Gc;
    S = 1 ./ (1 + L);
    T = L ./ (1 + L);

    Ldb = 20 * log10(max(abs(L), 1e-4));
    Sdb = 20 * log10(max(abs(S), 1e-4));
    Tdb = 20 * log10(max(abs(T), 1e-4));

    [~, idxGc] = min(abs(abs(L) - 1.0));
    L_at_gc = L(idxGc);
    phaseDeg = atan2(imag(L_at_gc), real(L_at_gc)) * (180 / pi);
    if phaseDeg > 0
        phaseDeg = phaseDeg - 360;
    end
    pmDeg = 180 + phaseDeg;

    plot(st.axBode, w, Ldb, '-', 'Color', [0.00, 0.45, 0.74], ...
         'LineWidth', 1.7, 'DisplayName', 'Loop |L(jw)|');
    hold(st.axBode, 'on');
    plot(st.axBode, w, Sdb, '--', 'Color', [0.85, 0.33, 0.10], ...
         'LineWidth', 1.4, 'DisplayName', 'Sensitivity |S|');
    plot(st.axBode, w, Tdb, '-', 'Color', [0.16, 0.66, 0.36], ...
         'LineWidth', 1.4, 'DisplayName', 'Comp. |T|');
    yline(st.axBode, 0, ':', '0 dB', 'HandleVisibility', 'off');
    hold(st.axBode, 'off');
    grid(st.axBode, 'on');
    xlim(st.axBode, [0.2, 18]);
    ylim(st.axBode, [-35, 30]);
    title(st.axBode, sprintf('Frequency Margins (w_gc = %.2f rad/s, PM = %.1f deg)', w(idxGc), pmDeg));
    xlabel(st.axBode, 'Frequency w (rad/s)');
    ylabel(st.axBode, 'Magnitude (dB)');
    legend(st.axBode, 'Location', 'northeast');

    % 4. Benchmark Comparison Table
    [rt1, st1, os1, iae1, ok1] = stepMetrics(t, r, y);
    [rt2, st2, os2, iae2, ok2] = stepMetrics(t, r, yPd);
    [~, ~, yItae, ~, ~, ~] = simulateLoop(wn, zeta, kdc, 2.85, 1.45, 1.10, umax, true, useDist);
    [rt3, st3, os3, iae3, ok3] = stepMetrics(t, r, yItae);

    st.benchTable.Data = { ...
        'Active PID',   rt1, st1, os1, iae1, ok1; ...
        'Baseline PD',  rt2, st2, os2, iae2, ok2; ...
        'ITAE Optimal', rt3, st3, os3, iae3, ok3};

    if ok1 && pmDeg >= 25
        st.stabLamp.Color = [0.16, 0.76, 0.34];
        st.stabLabel.Text = sprintf('CLOSED-LOOP STABLE (PM = %.0f deg)', pmDeg);
        st.stabLabel.FontColor = [0.10, 0.45, 0.22];
    elseif ok1
        st.stabLamp.Color = [0.94, 0.62, 0.08];
        st.stabLabel.Text = sprintf('LOW PHASE MARGIN (PM = %.0f deg)', pmDeg);
        st.stabLabel.FontColor = [0.72, 0.38, 0.04];
    else
        st.stabLamp.Color = [0.88, 0.20, 0.20];
        st.stabLabel.Text = 'OSCILLATORY / UNSTABLE RESPONSE';
        st.stabLabel.FontColor = [0.74, 0.12, 0.12];
    end
end

function [t, r, y, u, uP, uI] = simulateLoop(wn, zeta, kdc, kp, ki, kd, umax, useAw, useDist)
    dt = 0.01;
    t = 0:dt:8.0;
    n = numel(t);
    r = ones(1, n);
    r(1:20) = 0;
    y = zeros(1, n);
    ydot = zeros(1, n);
    u = zeros(1, n);
    uP = zeros(1, n);
    uI = zeros(1, n);
    integ = 0.0;
    dFilt = 0.0;

    for k = 2:n
        err = r(k - 1) - y(k - 1);
        dFilt = 0.72 * dFilt - 0.28 * kd * ydot(k - 1);
        pTerm = kp * err;
        iCand = integ + ki * err * dt;
        uUnsat = pTerm + iCand + dFilt;
        uSat = min(max(uUnsat, -umax), umax);
        if useAw
            integ = iCand + 0.8 * (uSat - uUnsat) * dt * max(ki, 0.5);
            integ = min(max(integ, -umax), umax);
        else
            integ = iCand;
        end
        dist = 0.0;
        if useDist && t(k) >= 4.5
            dist = -0.35 * umax;
        end
        yddot = kdc * (wn^2) * (uSat + dist) - 2 * zeta * wn * ydot(k - 1) - (wn^2) * y(k - 1);
        ydot(k) = ydot(k - 1) + yddot * dt;
        y(k) = y(k - 1) + ydot(k) * dt;
        u(k) = uSat;
        uP(k) = pTerm;
        uI(k) = integ;
    end
end

function [riseS, settleS, overshootPct, iaeVal, isStable] = stepMetrics(t, r, y)
    maskPreDist = (t >= 0.2) & (t < 4.4);
    tSub = t(maskPreDist) - 0.2;
    ySub = y(maskPreDist);

    idx10 = find(ySub >= 0.10, 1, 'first');
    idx90 = find(ySub >= 0.90, 1, 'first');
    if ~isempty(idx10) && ~isempty(idx90) && idx90 >= idx10
        riseS = round((tSub(idx90) - tSub(idx10)) * 100) / 100;
    else
        riseS = 4.20;
    end

    outside = find(abs(ySub - 1.0) > 0.03);
    if isempty(outside)
        settleS = 0.0;
    elseif outside(end) < numel(tSub)
        settleS = round(tSub(outside(end)) * 100) / 100;
    else
        settleS = 4.20;
    end

    overshootPct = round(max(0.0, (max(ySub) - 1.0) * 100) * 10) / 10;
    iaeVal = round(sum(abs(r - y)) * (t(2) - t(1)) * 100) / 100;
    isStable = all(isfinite(y)) && (max(abs(y)) < 3.5) && (abs(y(end) - 1.0) < 0.25);
end
