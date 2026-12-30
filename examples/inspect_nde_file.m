%% Universal .nde (NDE Open File Format / HDF5) Loader & Multi-Modal Visualizer
% Scans a folder of .nde files (HDF5-based nondestructive testing datasets:
% Phased Array UT, ToFD, TFM/PCI, FMC, Eddy Current & ECA), unpacks metadata
% and scaled numeric tensors into Inspector-friendly Workspace variables, and
% renders an adaptive 2x2 diagnostic figure.
%
% Supported NDE format versions tested: 4.0.0, 4.2.0, 4.3.0.
%
% Quick workflow in NumKit IDE:
%   1) Run this script (or edit `fileIndex` / `selectedFile` below).
%   2) Double-click Workspace variables to inspect them:
%        - `nde_catalog`   : summary table of all .nde files in `ndeDir`
%        - `nde_h5info`    : full HDF5 hierarchy (/Public, /Private, chunks)
%        - `nde_props`     : /Properties JSON metadata
%        - `nde_setup`     : /Public/Setup JSON (probes, wedges, beams, groups)
%        - `nde_groups`    : unpacked groups with axes, raw & scaled arrays
%        - `nde_mappings`  : auxiliary datasets (e.g. encoder track), if any
%        - `primary_data`  : numeric array ready for Matrix/Tensor slice view
%   3) Inspect the reusable `NdeFileInspector` figure.

%% 1. User configuration
ndeDir       = 'C:\Users\User\Data\NDT\ndeformat';
fileIndex    = 0;        % 0 = use `selectedFile`; 1..N = pick # from catalog
selectedFile = 'CFRP_Plate_PA-Lin0_sk90-Analysis-4.2.nde';
groupIndex   = 0;        % 0 = auto (multi-group overview or 4-panel view); 1..G = specific group
maxElements  = 12e6;     % Hyperslab striding cap per dataset for fast loading

% Preset examples (copy into `selectedFile` above):
%   PA Sectorial (3D)       : 'Weld_Plate_PA-Sect_sk90-4.2.nde'
%   2x PA + ToFD (3 groups) : 'Weld_COD_2PA-ToFD-4.2.nde'
%   Single-beam ToFD        : 'Weld_Plate_ToFD_Parallel-4.2.nde'
%   4-Mode TFM (TT..5T)     : 'Weld_Plate_4TFM_sk90-4.2.nde'
%   PCI Reconstruction      : 'Weld_Plate_PCI_sk90-4.2.nde'
%   4D PA Raster (161 MB)   : 'Weld_COD_PA-Raster-4.2.nde'
%   TFM Raster (274 MB)     : 'CFRP_Plate_TFM-Raster_sk90-4.2.nde'
%   FMC 60x60 Matrix (4.0)  : 'fmc.nde'
%   32-ch ECA Array (4.3)   : 'Subsurface_ECA_18kHz-4.3.nde'
%   Dual-Freq EC (4.3)      : 'Subsurface_Dual_Freq_EC-4.3.nde'
%   Bolt-Hole EC + Encoder  : 'Bolt_Hole_EC_Figure6-4.3.nde'

%% 2. Scan folder and build `nde_catalog`
if ~isfolder(ndeDir)
    error('NDE directory not found: %s', ndeDir);
end

dirEntries = dir(fullfile(ndeDir, '*.nde'));
if isempty(dirEntries)
    error('No .nde files found in: %s', ndeDir);
end

% Sort deterministically by file name
fileNames = cell(numel(dirEntries), 1);
for i = 1:numel(dirEntries)
    fileNames{i} = dirEntries(i).name;
end
[~, sortOrder] = sort(lower(fileNames));
dirEntries = dirEntries(sortOrder);

nFiles = numel(dirEntries);
nde_catalog = repmat(struct( ...
    'index', 0, ...
    'name', '', ...
    'size_mb', 0, ...
    'format_version', '', ...
    'method', '', ...
    'scenario', '', ...
    'num_data_groups', 0, ...
    'primary_class', ''), nFiles, 1);

for i = 1:nFiles
    fp = fullfile(ndeDir, dirEntries(i).name);
    verStr = '?';
    methodStr = '?';
    scenStr = '';
    nDataGr = 0;
    primCls = '';

    try
        pTxt = readH5JsonText(fp, '/Properties');
        pObj = jsondecode(pTxt);
        if isstruct(pObj) && isfield(pObj, 'file')
            verStr = getCharFieldOr(pObj.file, 'formatVersion', '?');
        end
    catch
    end

    try
        sTxt = readH5JsonText(fp, '/Public/Setup');
        sObj = jsondecode(sTxt);
        if isstruct(sObj)
            if isfield(sObj, 'inspection')
                methodStr = getCharFieldOr(sObj.inspection, 'method', methodStr);
                scenStr   = getCharFieldOr(sObj.inspection, 'scenario', scenStr);
            end
            if isfield(sObj, 'groups')
                grList = sObj.groups;
                for gi = 1:numel(grList)
                    gr = getItem(grList, gi);
                    if isstruct(gr) && isfield(gr, 'datasets') && numel(gr.datasets) > 0
                        nDataGr = nDataGr + 1;
                        if isempty(primCls)
                            d0 = getItem(gr.datasets, 1);
                            primCls = getCharFieldOr(d0, 'dataClass', '');
                        end
                    end
                end
            end
        end
    catch
    end

    if strcmp(methodStr, '?') && ~isempty(primCls)
        if strcmp(primCls, 'Impedance')
            methodStr = 'ET';
        else
            methodStr = 'UT';
        end
    end

    nde_catalog(i).index           = i;
    nde_catalog(i).name            = dirEntries(i).name;
    nde_catalog(i).size_mb         = dirEntries(i).bytes / (1024 * 1024);
    nde_catalog(i).format_version  = verStr;
    nde_catalog(i).method          = methodStr;
    nde_catalog(i).scenario        = scenStr;
    nde_catalog(i).num_data_groups = nDataGr;
    nde_catalog(i).primary_class   = primCls;
end

% Resolve active file
activeFileIdx = 0;
if fileIndex >= 1 && fileIndex <= nFiles
    activeFileIdx = fileIndex;
else
    for i = 1:nFiles
        if strcmpi(nde_catalog(i).name, selectedFile)
            activeFileIdx = i;
            break;
        end
    end
    if activeFileIdx == 0
        if exist(selectedFile, 'file') == 2
            nde_file = selectedFile;
        else
            error('Selected file not found in %s: %s', ndeDir, selectedFile);
        end
    end
end

if activeFileIdx > 0
    nde_file = fullfile(ndeDir, nde_catalog(activeFileIdx).name);
    activeName = nde_catalog(activeFileIdx).name;
else
    [~, baseN, extN] = fileparts(nde_file);
    activeName = [baseN, extN];
end

fprintf('=== NDE Catalog (%d files in %s) ===\n', nFiles, ndeDir);
fprintf('   %2s  %-41s %8s  %-5s  %-3s  %-2s  %s\n', ...
    '#', 'File', 'MB', 'Ver', 'Mtd', 'Gr', 'Class');
for i = 1:nFiles
    mark = '  ';
    if i == activeFileIdx
        mark = '->';
    end
    c = nde_catalog(i);
    fprintf('%s %2d  %-41s %8.2f  %-5s  %-3s  %2d  %s\n', ...
        mark, c.index, c.name, c.size_mb, c.format_version, c.method, ...
        c.num_data_groups, c.primary_class);
end
fprintf('\n');

%% 3. Load HDF5 hierarchy, JSON metadata & data-bearing groups
nde_h5info = h5info(nde_file);
nde_props  = jsondecode(readH5JsonText(nde_file, '/Properties'));
nde_setup  = jsondecode(readH5JsonText(nde_file, '/Public/Setup'));

nde_groups = struct( ...
    'id', {}, ...
    'name', {}, ...
    'data_class', {}, ...
    'dataset_path', {}, ...
    'raw_size', {}, ...
    'loaded_size', {}, ...
    'stride', {}, ...
    'unit', {}, ...
    'axes', {}, ...
    'raw_data', {}, ...
    'scaled_data', {}, ...
    'status', {}, ...
    'fmc_cube', {}, ...
    'fmc_time_us', {});

if isstruct(nde_setup) && isfield(nde_setup, 'groups')
    rawGroups = nde_setup.groups;
    for gi = 1:numel(rawGroups)
        gr = getItem(rawGroups, gi);
        if ~isstruct(gr) || ~isfield(gr, 'datasets') || numel(gr.datasets) == 0
            continue;
        end

        % Prefer primary signal dataset (AScanAmplitude / TfmValue / Impedance)
        chosenDs = [];
        for di = 1:numel(gr.datasets)
            dsCand = getItem(gr.datasets, di);
            if ~isstruct(dsCand) || ~isfield(dsCand, 'path')
                continue;
            end
            dc = getCharFieldOr(dsCand, 'dataClass', '');
            if strcmp(dc, 'AScanAmplitude') || strcmp(dc, 'TfmValue') || strcmp(dc, 'Impedance')
                chosenDs = dsCand;
                break;
            end
            if isempty(chosenDs)
                chosenDs = dsCand;
            end
        end
        if isempty(chosenDs)
            continue;
        end

        dsPath   = chosenDs.path;
        dsClass  = getCharFieldOr(chosenDs, 'dataClass', 'Unknown');
        grId     = getFieldOr(gr, 'id', gi - 1);
        grName   = getCharFieldOr(gr, 'name', sprintf('Group %d', grId));
        dsInfo   = h5info(nde_file, dsPath);
        rawSize  = double(dsInfo.Dataspace.Size(:))';
        [stride, count] = computeSmartStride(rawSize, maxElements);

        if all(stride == 1)
            rawData = h5read(nde_file, dsPath);
        else
            start = ones(1, numel(rawSize));
            rawData = h5read(nde_file, dsPath, start, count, stride);
        end
        if isstruct(rawData) && isfield(rawData, 'r')
            loadedSize = size(rawData.r);
        else
            loadedSize = size(rawData);
        end

        dv = getFieldOr(chosenDs, 'dataValue', struct());
        unitStr = getCharFieldOr(dv, 'unit', '');
        scaledData = scaleDatasetValue(rawData, dv);
        axesInfo   = buildAxesInfo(chosenDs, rawSize, stride, loadedSize);

        % Optional status dataset for the same group (if present)
        statusData = [];
        for di = 1:numel(gr.datasets)
            dsCand = getItem(gr.datasets, di);
            if isstruct(dsCand) && isfield(dsCand, 'path')
                dc = getCharFieldOr(dsCand, 'dataClass', '');
                if contains(lower(dc), 'status')
                    try
                        if all(stride == 1)
                            statusData = h5read(nde_file, dsCand.path);
                        end
                    catch
                    end
                    break;
                end
            end
        end

        % Optional FMC reshape when `ultrasonicMatrixCapture` is present
        fmcCube = [];
        fmcTimeUs = [];
        if strcmp(dsClass, 'AScanAmplitude') && isfield(gr, 'processes') && ...
                ~isempty(axesInfo) && strcmp(axesInfo(1).name, 'StackedAScan')
            pList = gr.processes;
            for pi = 1:numel(pList)
                proc = getItem(pList, pi);
                if isstruct(proc) && isfield(proc, 'ultrasonicMatrixCapture')
                    umc = proc.ultrasonicMatrixCapture;
                    if isstruct(umc) && isfield(umc, 'beams')
                        nTx = numel(umc.beams);
                        if isfield(umc, 'receivers')
                            nRx = numel(umc.receivers);
                        else
                            b1 = getItem(umc.beams, 1);
                            if isstruct(b1) && isfield(b1, 'receivers')
                                nRx = numel(b1.receivers);
                            else
                                nRx = nTx;
                            end
                        end
                        nTot = numel(scaledData);
                        if nTx > 0 && nRx > 0 && mod(nTot, nTx * nRx) == 0 && ...
                                mod(rawSize(1) / (nTx * nRx), stride(1)) == 0
                            nSamp = nTot / (nTx * nRx);
                            fmcCube = reshape(scaledData, [nSamp, nRx, nTx]);
                            fs = getFieldOr(umc, 'digitizingFrequency', 0);
                            if fs > 0
                                fmcTimeUs = ((0:nSamp-1) * stride(1) / fs) * 1e6;
                            else
                                fmcTimeUs = (0:nSamp-1) * stride(1) + 1;
                            end
                        end
                    end
                    break;
                end
            end
        end

        entry = struct( ...
            'id', grId, ...
            'name', grName, ...
            'data_class', dsClass, ...
            'dataset_path', dsPath, ...
            'raw_size', rawSize, ...
            'loaded_size', loadedSize, ...
            'stride', stride, ...
            'unit', unitStr, ...
            'axes', axesInfo, ...
            'raw_data', rawData, ...
            'scaled_data', scaledData, ...
            'status', statusData, ...
            'fmc_cube', fmcCube, ...
            'fmc_time_us', fmcTimeUs);
        nde_groups(end + 1) = entry; %#ok<SAGROW>
    end
end

% Load auxiliary data mappings (e.g., encoder channels in EC files)
nde_mappings = struct('name', {}, 'data_class', {}, 'path', {}, 'data', {});
if isstruct(nde_setup) && isfield(nde_setup, 'dataMappings')
    dmList = nde_setup.dataMappings;
    for mi = 1:numel(dmList)
        dmObj = getItem(dmList, mi);
        if ~isstruct(dmObj)
            continue;
        end
        mdsList = [];
        if isfield(dmObj, 'datasets')
            mdsList = dmObj.datasets;
        elseif isfield(dmObj, 'allCycle') && isstruct(dmObj.allCycle) && isfield(dmObj.allCycle, 'datasets')
            mdsList = dmObj.allCycle.datasets;
        elseif isfield(dmObj, 'discreteGrid') && isstruct(dmObj.discreteGrid) && isfield(dmObj.discreteGrid, 'datasets')
            mdsList = dmObj.discreteGrid.datasets;
        end
        if isempty(mdsList)
            continue;
        end
        for di = 1:numel(mdsList)
            mds = getItem(mdsList, di);
            if ~isstruct(mds) || ~isfield(mds, 'path')
                continue;
            end
            try
                mInfo = h5info(nde_file, mds.path);
                mSz = double(mInfo.Dataspace.Size(:))';
                if prod(mSz) <= maxElements
                    mData = h5read(nde_file, mds.path);
                    nde_mappings(end + 1) = struct( ... %#ok<SAGROW>
                        'name', getCharFieldOr(dmObj, 'name', sprintf('Mapping %d', mi)), ...
                        'data_class', getCharFieldOr(mds, 'dataClass', ''), ...
                        'path', mds.path, ...
                        'data', mData);
                end
            catch
            end
        end
    end
end

if isempty(nde_groups)
    error('No supported datasets found in: %s', nde_file);
end

% Select primary group for direct Inspector access
if groupIndex >= 1 && groupIndex <= numel(nde_groups)
    activeGroupIdx = groupIndex;
else
    activeGroupIdx = 1;
end
primary_group = nde_groups(activeGroupIdx);

if ~isempty(primary_group.fmc_cube)
    primary_data = primary_group.fmc_cube;
elseif isstruct(primary_group.scaled_data) && isfield(primary_group.scaled_data, 'mag')
    primary_data = primary_group.scaled_data.mag;
else
    primary_data = primary_group.scaled_data;
end

fprintf('Loaded: %s (%d data group(s), %d mapping(s))\n', ...
    activeName, numel(nde_groups), numel(nde_mappings));
for gi = 1:numel(nde_groups)
    g = nde_groups(gi);
    fprintf('  [%d] %-16s  %-14s  raw=%s  loaded=%s  stride=%s', ...
        gi, g.name, g.data_class, mat2str(g.raw_size), ...
        mat2str(g.loaded_size), mat2str(g.stride));
    if ~isempty(g.fmc_cube)
        fprintf('  -> FMC %s', mat2str(size(g.fmc_cube)));
    end
    fprintf('\n');
end

%% 4. Reusable multi-modal NDT figure
figTitle = sprintf('NDE Inspector — %s', activeName);
hFig = findobj('Type', 'figure', 'Tag', 'NdeFileInspector');
if isempty(hFig)
    hFig = figure('Name', figTitle, ...
                  'NumberTitle', 'off', ...
                  'Tag', 'NdeFileInspector', ...
                  'Color', 'w');
else
    hFig = hFig(1);
    set(hFig, 'Name', figTitle);
    figure(hFig);
    clf(hFig);
end

% Classify available group indices
tfmIndices = [];
utIndices  = [];
ecIndices  = [];
for gi = 1:numel(nde_groups)
    dc = nde_groups(gi).data_class;
    if strcmp(dc, 'TfmValue')
        tfmIndices(end + 1) = gi; %#ok<SAGROW>
    elseif strcmp(dc, 'AScanAmplitude')
        utIndices(end + 1) = gi; %#ok<SAGROW>
    elseif strcmp(dc, 'Impedance')
        ecIndices(end + 1) = gi; %#ok<SAGROW>
    end
end

if ~isempty(primary_group.fmc_cube)
    plotFmcDashboard(primary_group, activeName);
elseif strcmp(primary_group.data_class, 'TfmValue')
    if groupIndex == 0 && numel(tfmIndices) > 1
        plotMultiTfmOverview(nde_groups, tfmIndices, activeName);
    else
        plotSingleTfmDashboard(primary_group, activeName);
    end
elseif strcmp(primary_group.data_class, 'Impedance')
    if groupIndex == 0 && numel(ecIndices) >= 2 && isSingleChannelEc(primary_group)
        plotDualEcOverview(nde_groups, ecIndices, activeName);
    else
        plotSingleEcDashboard(primary_group, nde_mappings, activeName);
    end
else
    if groupIndex == 0 && numel(utIndices) > 1
        plotMultiUtOverview(nde_groups, utIndices, activeName);
    else
        plotSingleUtDashboard(primary_group, activeName);
    end
end

%% ========================================================================
%  Visualization helpers
%  ========================================================================

function plotFmcDashboard(g, fileName)
    cube = g.fmc_cube;
    tUs  = g.fmc_time_us;
    nRx  = size(cube, 2);
    nTx  = size(cube, 3);
    rxIdx = 1:nRx;
    txIdx = 1:nTx;

    % Full matrix peak energy map [nRx x nTx]
    energyMap = squeeze(max(abs(cube), [], 1));
    [peakVal, peakLin] = max(energyMap(:));
    [peakRx, peakTx] = ind2sub([nRx, nTx], peakLin);

    % Subplots
    subplot(2, 2, 1);
    midTx = max(1, round(nTx / 2));
    imagesc(rxIdx, tUs, squeeze(cube(:, :, midTx)));
    set(gca, 'YDir', 'reverse');
    colorbar;
    xlabel('Receiver Element');
    ylabel('Time (us)');
    title(sprintf('%s — FMC B-Scan (Tx #%d)', g.name, midTx), 'Interpreter', 'none');

    subplot(2, 2, 2);
    nDiag = min(nRx, nTx);
    diagImg = zeros(size(cube, 1), nDiag, 'single');
    for k = 1:nDiag
        diagImg(:, k) = cube(:, k, k);
    end
    imagesc(1:nDiag, tUs, diagImg);
    set(gca, 'YDir', 'reverse');
    colorbar;
    xlabel('Element (Tx = Rx)');
    ylabel('Time (us)');
    title('Pulse-Echo Diagonal', 'Interpreter', 'none');

    subplot(2, 2, 3);
    imagesc(txIdx, rxIdx, energyMap);
    colorbar;
    xlabel('Transmitter (Tx)');
    ylabel('Receiver (Rx)');
    title(sprintf('Peak |A| Energy Map (max=%.1f %s)', peakVal, g.unit), 'Interpreter', 'none');

    subplot(2, 2, 4);
    ascan = squeeze(cube(:, peakRx, peakTx));
    plot(tUs, ascan);
    grid on;
    xlabel('Time (us)');
    ylabel(unitLabel(g.unit));
    title(sprintf('%s — Peak A-Scan (Tx=%d, Rx=%d)', fileName, peakTx, peakRx), 'Interpreter', 'none');
end

function plotMultiTfmOverview(groups, tfmIndices, fileName)
    nShow = min(4, numel(tfmIndices));
    for k = 1:nShow
        g = groups(tfmIndices(k));
        vol = g.scaled_data;
        [wVec, wLab] = getAxisVec(g, 1, size(vol, 1), 'Depth W (mm)');
        [vVec, vLab] = getAxisVec(g, 2, size(vol, 2), 'Lateral V (mm)');
        [uVec, uUnit] = getAxisVecUnit(g, 3, size(vol, 3));

        if ndims(vol) >= 3 && size(vol, 3) > 1
            uEnv = squeeze(max(max(vol, [], 1), [], 2));
            [~, pkU] = max(uEnv(:));
            frame = vol(:, :, pkU);
            uInfo = sprintf('U=%.1f %s', uVec(pkU), uUnit);
        else
            frame = vol(:, :, 1);
            uInfo = 'frame 1';
        end

        subplot(2, 2, k);
        imagesc(vVec, wVec, frame);
        set(gca, 'YDir', 'reverse');
        colorbar;
        xlabel(vLab);
        ylabel(wLab);
        title(sprintf('%s — %s (%s)', fileName, g.name, uInfo), 'Interpreter', 'none');
    end
end

function plotSingleTfmDashboard(g, fileName)
    vol = g.scaled_data;
    [wVec, wLab] = getAxisVec(g, 1, size(vol, 1), 'Depth W (mm)');
    [vVec, vLab] = getAxisVec(g, 2, size(vol, 2), 'Lateral V (mm)');
    [uVec, uLab] = getAxisVec(g, 3, size(vol, 3), 'Scan U (mm)');

    if ndims(vol) >= 3 && size(vol, 3) > 1
        cscan = squeeze(max(vol, [], 1));      % [nV x nU]
        dscan = squeeze(max(vol, [], 2));      % [nW x nU]
        uEnv  = max(cscan, [], 1);
        [~, pkU] = max(uEnv);
        frame = vol(:, :, pkU);                % [nW x nV]
    else
        frame = vol(:, :, 1);
        pkU   = 1;
        cscan = max(frame, [], 1)';
        dscan = max(frame, [], 2);
    end

    [pkVal, pkLin] = max(frame(:));
    [pkW, pkV] = ind2sub(size(frame), pkLin);

    subplot(2, 2, 1);
    imagesc(vVec, wVec, frame);
    set(gca, 'YDir', 'reverse');
    colorbar;
    xlabel(vLab);
    ylabel(wLab);
    title(sprintf('%s — %s (U idx %d, peak=%.1f)', g.name, fileName, pkU, pkVal), 'Interpreter', 'none');

    subplot(2, 2, 2);
    if size(vol, 3) > 1
        imagesc(uVec, vVec, cscan);
        colorbar;
        xlabel(uLab);
        ylabel(vLab);
        title('Top C-Scan (max over W)', 'Interpreter', 'none');
    else
        plot(vVec, frame(pkW, :));
        grid on;
        xlabel(vLab);
        ylabel(unitLabel(g.unit));
        title('Lateral Profile at Peak Depth', 'Interpreter', 'none');
    end

    subplot(2, 2, 3);
    if size(vol, 3) > 1
        imagesc(uVec, wVec, dscan);
        set(gca, 'YDir', 'reverse');
        colorbar;
        xlabel(uLab);
        ylabel(wLab);
        title('Side D-Scan (max over V)', 'Interpreter', 'none');
    else
        plot(wVec, frame(:, pkV));
        grid on;
        xlabel(wLab);
        ylabel(unitLabel(g.unit));
        title('Depth Profile at Peak Lateral', 'Interpreter', 'none');
    end

    subplot(2, 2, 4);
    plot(vVec, frame(pkW, :));
    hold on;
    plot(wVec, frame(:, pkV));
    hold off;
    grid on;
    xlabel('Position (mm)');
    ylabel(unitLabel(g.unit));
    legend('Lateral @ pk W', 'Depth @ pk V');
    title(sprintf('Peak Cross-Sections (max=%.1f %s)', pkVal, g.unit), 'Interpreter', 'none');
end

function plotMultiUtOverview(groups, utIndices, fileName)
    nShow = min(3, numel(utIndices));
    for k = 1:nShow
        g = groups(utIndices(k));
        vol = g.scaled_data;
        sz = size(vol);
        nT = sz(1);
        nB = sizeOr1(sz, 2);
        nU = sizeOr1(sz, ndims(vol));

        [tVec, tLab] = getAxisVec(g, 1, nT, 'Time (us)');
        [bVec, bLab] = getAxisVec(g, 2, nB, 'Beam / Channel');
        [uVec, uLab] = getAxisVec(g, ndims(vol), nU, 'Scan U (mm)');

        subplot(2, 2, k);
        if ndims(vol) == 4
            cscan = squeeze(max(max(abs(vol), [], 1), [], 2));
            [vVec, vLab] = getAxisVec(g, 3, sz(3), 'Index V (mm)');
            imagesc(uVec, vVec, cscan);
            colorbar;
            xlabel(uLab);
            ylabel(vLab);
            title(sprintf('%s — Raster C-Scan', g.name), 'Interpreter', 'none');
        elseif nB > 1 && nU > 1
            cscan = squeeze(max(abs(vol), [], 1));
            imagesc(uVec, bVec, cscan);
            colorbar;
            xlabel(uLab);
            ylabel(bLab);
            title(sprintf('%s — C-Scan (%d beams)', g.name, nB), 'Interpreter', 'none');
        else
            bscan = squeeze(vol(:, 1, :));
            imagesc(uVec, tVec, bscan);
            set(gca, 'YDir', 'reverse');
            colorbar;
            xlabel(uLab);
            ylabel(tLab);
            title(sprintf('%s — B-Scan / ToFD', g.name), 'Interpreter', 'none');
        end
    end

    subplot(2, 2, 4);
    legNames = cell(1, numel(utIndices));
    hold on;
    for k = 1:numel(utIndices)
        g = groups(utIndices(k));
        vol = g.scaled_data;
        [tVec, ~] = getAxisVec(g, 1, size(vol, 1), 'Time (us)');
        [~, pkLin] = max(abs(vol(:)));
        [~, pkCol] = ind2sub([size(vol, 1), numel(vol) / size(vol, 1)], pkLin);
        flat = reshape(vol, size(vol, 1), []);
        plot(tVec, flat(:, pkCol));
        legNames{k} = g.name;
    end
    hold off;
    grid on;
    xlabel('Time (us)');
    ylabel(unitLabel(groups(utIndices(1)).unit));
    legend(legNames);
    title(sprintf('%s — Peak A-Scans', fileName), 'Interpreter', 'none');
end

function plotSingleUtDashboard(g, fileName)
    vol = g.scaled_data;
    sz = size(vol);
    nd = ndims(vol);
    nT = sz(1);
    nB = sizeOr1(sz, 2);

    [tVec, tLab] = getAxisVec(g, 1, nT, 'Time (us)');

    if nd == 4
        % 4D PA raster: [nT x nB x nV x nU]
        nV = sz(3);
        nU = sz(4);
        [bVec, bLab] = getAxisVec(g, 2, nB, 'Beam / Angle');
        [vVec, vLab] = getAxisVec(g, 3, nV, 'Index V (mm)');
        [uVec, uLab] = getAxisVec(g, 4, nU, 'Scan U (mm)');

        cscan = squeeze(max(max(abs(vol), [], 1), [], 2));   % [nV x nU]
        [pkVal, pkLin] = max(cscan(:));
        [pkV, pkU] = ind2sub(size(cscan), pkLin);

        sscan = squeeze(vol(:, :, pkV, pkU));                % [nT x nB]
        [~, pkBLin] = max(abs(sscan(:)));
        [~, pkB] = ind2sub(size(sscan), pkBLin);
        dscan = squeeze(vol(:, pkB, pkV, :));                % [nT x nU]
        ascan = vol(:, pkB, pkV, pkU);

        subplot(2, 2, 1);
        imagesc(uVec, vVec, cscan);
        colorbar;
        xlabel(uLab);
        ylabel(vLab);
        title(sprintf('%s — 4D C-Scan (max=%.1f %s)', g.name, pkVal, g.unit), 'Interpreter', 'none');

        subplot(2, 2, 2);
        imagesc(bVec, tVec, sscan);
        set(gca, 'YDir', 'reverse');
        colorbar;
        xlabel(bLab);
        ylabel(tLab);
        title(sprintf('B/S-Scan @ V idx %d, U idx %d', pkV, pkU), 'Interpreter', 'none');

        subplot(2, 2, 3);
        imagesc(uVec, tVec, dscan);
        set(gca, 'YDir', 'reverse');
        colorbar;
        xlabel(uLab);
        ylabel(tLab);
        title(sprintf('D-Scan @ Beam #%d, V idx %d', pkB, pkV), 'Interpreter', 'none');

        subplot(2, 2, 4);
        plot(tVec, ascan);
        grid on;
        xlabel(tLab);
        ylabel(unitLabel(g.unit));
        title(sprintf('%s — Peak A-Scan', fileName), 'Interpreter', 'none');

    elseif nB > 1 && sizeOr1(sz, 3) > 1
        % 3D PA Sectorial / Linear: [nT x nB x nU]
        nU = sz(3);
        [bVec, bLab] = getAxisVec(g, 2, nB, 'Beam / Angle');
        [uVec, uLab] = getAxisVec(g, 3, nU, 'Scan U (mm)');

        cscan = squeeze(max(abs(vol), [], 1));               % [nB x nU]
        [pkVal, pkLin] = max(cscan(:));
        [pkB, pkU] = ind2sub(size(cscan), pkLin);

        sscan = squeeze(vol(:, :, pkU));                     % [nT x nB]
        dscan = squeeze(vol(:, pkB, :));                     % [nT x nU]
        ascan = squeeze(vol(:, pkB, pkU));

        subplot(2, 2, 1);
        imagesc(uVec, bVec, cscan);
        colorbar;
        xlabel(uLab);
        ylabel(bLab);
        title(sprintf('%s — C-Scan (max=%.1f %s)', g.name, pkVal, g.unit), 'Interpreter', 'none');

        subplot(2, 2, 2);
        imagesc(bVec, tVec, sscan);
        set(gca, 'YDir', 'reverse');
        colorbar;
        xlabel(bLab);
        ylabel(tLab);
        title(sprintf('B/S-Scan @ U=%.1f (idx %d)', uVec(pkU), pkU), 'Interpreter', 'none');

        subplot(2, 2, 3);
        imagesc(uVec, tVec, dscan);
        set(gca, 'YDir', 'reverse');
        colorbar;
        xlabel(uLab);
        ylabel(tLab);
        title(sprintf('D-Scan @ %s=%.1f (idx %d)', bLab, bVec(pkB), pkB), 'Interpreter', 'none');

        subplot(2, 2, 4);
        plot(tVec, ascan);
        grid on;
        xlabel(tLab);
        ylabel(unitLabel(g.unit));
        title(sprintf('%s — Peak A-Scan', fileName), 'Interpreter', 'none');

    else
        % Single-beam UT / ToFD: [nT x 1 x nU] or [nT x nU]
        if nd >= 3
            bscan = squeeze(vol(:, 1, :));
            [uVec, uLab] = getAxisVec(g, 3, size(bscan, 2), 'Scan U (mm)');
        else
            bscan = vol;
            [uVec, uLab] = getAxisVec(g, 2, size(bscan, 2), 'Scan U (mm)');
        end
        [pkVal, pkLin] = max(abs(bscan(:)));
        [pkT, pkU] = ind2sub(size(bscan), pkLin);
        gateEnv = max(abs(bscan), [], 1);

        subplot(2, 2, 1);
        imagesc(uVec, tVec, bscan);
        set(gca, 'YDir', 'reverse');
        colorbar;
        xlabel(uLab);
        ylabel(tLab);
        title(sprintf('%s — B-Scan / ToFD (max=%.1f %s)', g.name, pkVal, g.unit), 'Interpreter', 'none');

        subplot(2, 2, 2);
        halfT = max(8, round(size(bscan, 1) * 0.15));
        halfU = max(4, round(size(bscan, 2) * 0.15));
        r1 = max(1, pkT - halfT);
        r2 = min(size(bscan, 1), pkT + halfT);
        c1 = max(1, pkU - halfU);
        c2 = min(size(bscan, 2), pkU + halfU);
        imagesc(uVec(c1:c2), tVec(r1:r2), bscan(r1:r2, c1:c2));
        set(gca, 'YDir', 'reverse');
        colorbar;
        xlabel(uLab);
        ylabel(tLab);
        title('Zoomed Peak Indication', 'Interpreter', 'none');

        subplot(2, 2, 3);
        plot(uVec, gateEnv);
        grid on;
        xlabel(uLab);
        ylabel(['Max |A| ', unitSuffix(g.unit)]);
        title('Full-Gate Envelope vs Scan', 'Interpreter', 'none');

        subplot(2, 2, 4);
        plot(tVec, bscan(:, pkU));
        grid on;
        xlabel(tLab);
        ylabel(unitLabel(g.unit));
        title(sprintf('%s — Peak A-Scan (U idx %d)', fileName, pkU), 'Interpreter', 'none');
    end
end

function tf = isSingleChannelEc(g)
    sd = g.scaled_data;
    if isstruct(sd) && isfield(sd, 'mag')
        tf = (size(sd.mag, 2) <= 1);
    else
        tf = true;
    end
end

function plotDualEcOverview(groups, ecIndices, fileName)
    for k = 1:2
        g = groups(ecIndices(k));
        r = double(g.scaled_data.r(:, 1));
        x = double(g.scaled_data.i(:, 1));
        m = double(g.scaled_data.mag(:, 1));
        [cycVec, cycLab] = getAxisVec(g, 1, numel(r), 'Acquisition Cycle');

        subplot(2, 2, k);
        plot(r, x);
        grid on;
        xlabel(['R ', unitSuffix(g.unit)]);
        ylabel(['X ', unitSuffix(g.unit)]);
        title(sprintf('%s — %s Lissajous', fileName, g.name), 'Interpreter', 'none');

        subplot(2, 2, k + 2);
        plot(cycVec, r);
        hold on;
        plot(cycVec, x);
        plot(cycVec, m);
        hold off;
        grid on;
        xlabel(cycLab);
        ylabel(unitLabel(g.unit));
        legend('R', 'X', '|Z|');
        title(sprintf('%s — Strip Chart', g.name), 'Interpreter', 'none');
    end
end

function plotSingleEcDashboard(g, mappings, fileName)
    sd = g.scaled_data;
    r = double(sd.r);
    x = double(sd.i);
    m = double(sd.mag);
    ph = double(sd.phase_deg);
    [cycVec, cycLab] = getAxisVec(g, 1, size(m, 1), 'Acquisition Cycle');
    nCh = size(m, 2);

    if nCh > 1
        chVec = 1:nCh;
        chMax = max(m, [], 1);
        [~, pkCh] = max(chMax);

        subplot(2, 2, 1);
        imagesc(cycVec, chVec, m');
        colorbar;
        xlabel(cycLab);
        ylabel('Channel');
        title(sprintf('%s — |Z| C-Scan (%d ch)', g.name, nCh), 'Interpreter', 'none');

        subplot(2, 2, 2);
        imagesc(cycVec, chVec, x');
        colorbar;
        xlabel(cycLab);
        ylabel('Channel');
        title('Reactance X C-Scan', 'Interpreter', 'none');

        subplot(2, 2, 3);
        plot(r(:, pkCh), x(:, pkCh));
        grid on;
        xlabel(['R ', unitSuffix(g.unit)]);
        ylabel(['X ', unitSuffix(g.unit)]);
        title(sprintf('Impedance Plane (Peak Ch #%d)', pkCh), 'Interpreter', 'none');

        subplot(2, 2, 4);
        plot(cycVec, r(:, pkCh));
        hold on;
        plot(cycVec, x(:, pkCh));
        plot(cycVec, m(:, pkCh));
        hold off;
        grid on;
        xlabel(cycLab);
        ylabel(unitLabel(g.unit));
        legend('R', 'X', '|Z|');
        title(sprintf('%s — Strip Chart (Ch #%d)', fileName, pkCh), 'Interpreter', 'none');
    else
        subplot(2, 2, 1);
        plot(r(:, 1), x(:, 1));
        grid on;
        xlabel(['R ', unitSuffix(g.unit)]);
        ylabel(['X ', unitSuffix(g.unit)]);
        title(sprintf('%s — %s Impedance Plane', fileName, g.name), 'Interpreter', 'none');

        subplot(2, 2, 2);
        plot(cycVec, r(:, 1));
        hold on;
        plot(cycVec, x(:, 1));
        hold off;
        grid on;
        xlabel(cycLab);
        ylabel(unitLabel(g.unit));
        legend('R', 'X');
        title('R & X Strip Chart', 'Interpreter', 'none');

        subplot(2, 2, 3);
        plot(cycVec, m(:, 1));
        grid on;
        xlabel(cycLab);
        ylabel(['|Z| ', unitSuffix(g.unit)]);
        title('Impedance Magnitude |Z|', 'Interpreter', 'none');

        subplot(2, 2, 4);
        if ~isempty(mappings) && isnumeric(mappings(1).data) && ~isempty(mappings(1).data)
            enc = double(mappings(1).data(:));
            plot(1:numel(enc), enc);
            grid on;
            xlabel('Sample Index');
            ylabel('Encoder Value');
            title(sprintf('Mapping: %s', mappings(1).data_class), 'Interpreter', 'none');
        else
            plot(cycVec, ph(:, 1));
            grid on;
            xlabel(cycLab);
            ylabel('Phase (deg)');
            title('Impedance Phase', 'Interpreter', 'none');
        end
    end
end

%% ========================================================================
%  Schema & HDF5 utility helpers
%  ========================================================================

function txt = readH5JsonText(fp, dsPath)
    raw = h5read(fp, dsPath);
    if iscell(raw)
        raw = raw{1};
    end
    txt = char(raw);
    txt = txt(txt ~= char(0));
end

function item = getItem(arr, idx)
    if iscell(arr)
        item = arr{idx};
    else
        item = arr(idx);
    end
end

function val = getFieldOr(s, name, fallback)
    if isstruct(s) && isfield(s, name)
        val = s.(name);
    else
        val = fallback;
    end
end

function str = getCharFieldOr(s, name, fallback)
    str = fallback;
    if isstruct(s) && isfield(s, name)
        v = s.(name);
        if iscell(v) && ~isempty(v)
            v = v{1};
        end
        if ischar(v) || isstring(v)
            str = char(v);
        end
    end
end

function [stride, count] = computeSmartStride(rawSize, maxElements)
    nd = numel(rawSize);
    stride = ones(1, nd);
    count  = rawSize;
    while prod(count) > maxElements
        bestDim = 0;
        bestLen = 1;
        % Preserve dim 1 (waveform / depth) resolution whenever possible
        for d = 2:nd
            if count(d) > bestLen
                bestLen = count(d);
                bestDim = d;
            end
        end
        if bestDim == 0
            bestDim = 1;
        end
        stride(bestDim) = stride(bestDim) + 1;
        count = ceil(rawSize ./ stride);
    end
end

function scaled = scaleDatasetValue(rawData, dv)
    hasScale = isstruct(dv) && isfield(dv, 'min') && isfield(dv, 'max') && ...
               isfield(dv, 'unitMin') && isfield(dv, 'unitMax') && (dv.max > dv.min);
    if hasScale
        gain = single((dv.unitMax - dv.unitMin) / (dv.max - dv.min));
        inMin = single(dv.min);
        outMin = single(dv.unitMin);
    end

    if isstruct(rawData) && isfield(rawData, 'r') && isfield(rawData, 'i')
        r = single(rawData.r);
        x = single(rawData.i);
        if hasScale
            r = outMin + (r - inMin) * gain;
            x = outMin + (x - inMin) * gain;
        end
        scaled = struct( ...
            'r', r, ...
            'i', x, ...
            'mag', hypot(r, x), ...
            'phase_deg', atan2d(x, r));
    else
        scaled = single(rawData);
        if hasScale
            scaled = outMin + (scaled - inMin) * gain;
        end
    end
end

function axesInfo = buildAxesInfo(dsObj, rawSize, stride, loadedSize)
    nd = numel(loadedSize);
    axesInfo = repmat(struct('name', '', 'label', '', 'unit', '', 'values', []), 1, nd);
    hasDims = isstruct(dsObj) && isfield(dsObj, 'dimensions') && numel(dsObj.dimensions) > 0;
    nJsonDims = 0;
    if hasDims
        nJsonDims = numel(dsObj.dimensions);
    end

    for mDim = 1:nd
        rawLen = sizeOr1(rawSize, mDim);
        st     = sizeOr1(stride, mDim);
        ldLen  = sizeOr1(loadedSize, mDim);
        jIdx   = nJsonDims - mDim + 1;

        aName  = sprintf('Dim%d', mDim);
        aLabel = aName;
        aUnit  = 'idx';
        vals   = 1:st:rawLen;

        if hasDims && jIdx >= 1 && jIdx <= nJsonDims
            dm = getItem(dsObj.dimensions, jIdx);
            aName = getCharFieldOr(dm, 'axis', aName);

            if strcmp(aName, 'Beam') && isfield(dm, 'beams') && numel(dm.beams) >= 1
                nb = numel(dm.beams);
                angVals = zeros(1, nb);
                vOffs   = zeros(1, nb);
                hasAng = true;
                hasV   = true;
                for bi = 1:nb
                    b = getItem(dm.beams, bi);
                    if isstruct(b) && isfield(b, 'refractedAngle')
                        angVals(bi) = b.refractedAngle;
                    else
                        hasAng = false;
                    end
                    if isstruct(b) && isfield(b, 'vCoordinateOffset')
                        vOffs(bi) = b.vCoordinateOffset * 1e3;
                    else
                        hasV = false;
                    end
                end
                if hasAng && (max(angVals) - min(angVals) > 1e-3)
                    vals = angVals(1:st:nb);
                    aUnit = 'deg';
                    aLabel = 'Refracted Angle (deg)';
                elseif hasV && (max(vOffs) - min(vOffs) > 1e-3)
                    vals = vOffs(1:st:nb);
                    aUnit = 'mm';
                    aLabel = 'Beam V Offset (mm)';
                else
                    vals = 1:st:nb;
                    aUnit = 'idx';
                    aLabel = 'Beam Index';
                end

            elseif isfield(dm, 'resolution')
                off = getFieldOr(dm, 'offset', 0);
                res = getFieldOr(dm, 'resolution', 1);
                qty = getFieldOr(dm, 'quantity', rawLen);
                rawVals = off + (0:qty-1) * res;

                if strcmp(aName, 'Ultrasound')
                    vals   = rawVals(1:st:qty) * 1e6;
                    aUnit  = 'us';
                    aLabel = 'Time (us)';
                elseif strcmp(aName, 'UCoordinate')
                    if abs(res) < 0.05
                        vals = rawVals(1:st:qty) * 1e3;
                        aUnit = 'mm';
                        aLabel = 'Scan U (mm)';
                    else
                        vals = rawVals(1:st:qty);
                        aUnit = 'idx';
                        aLabel = 'Scan U';
                    end
                elseif strcmp(aName, 'VCoordinate')
                    vals   = rawVals(1:st:qty) * 1e3;
                    aUnit  = 'mm';
                    aLabel = 'Lateral V (mm)';
                elseif strcmp(aName, 'WCoordinate')
                    vals   = rawVals(1:st:qty) * 1e3;
                    aUnit  = 'mm';
                    aLabel = 'Depth W (mm)';
                else
                    vals   = rawVals(1:st:qty);
                    aUnit  = 'idx';
                    aLabel = aName;
                end
            else
                aLabel = aName;
            end
        end

        % Ensure axis vector length always matches loaded dimension
        if numel(vals) ~= ldLen
            if numel(vals) > ldLen
                vals = vals(1:ldLen);
            else
                vals = 1:ldLen;
                aUnit = 'idx';
            end
        end

        axesInfo(mDim).name   = aName;
        axesInfo(mDim).label  = aLabel;
        axesInfo(mDim).unit   = aUnit;
        axesInfo(mDim).values = vals;
    end
end

function [vec, lab] = getAxisVec(g, dimIdx, len, fallbackLabel)
    if isfield(g, 'axes') && dimIdx >= 1 && dimIdx <= numel(g.axes) && ...
            numel(g.axes(dimIdx).values) == len
        vec = g.axes(dimIdx).values;
        lab = g.axes(dimIdx).label;
    else
        vec = 1:len;
        lab = fallbackLabel;
    end
end

function [vec, unit] = getAxisVecUnit(g, dimIdx, len)
    if isfield(g, 'axes') && dimIdx >= 1 && dimIdx <= numel(g.axes) && ...
            numel(g.axes(dimIdx).values) == len
        vec  = g.axes(dimIdx).values;
        unit = g.axes(dimIdx).unit;
    else
        vec  = 1:len;
        unit = 'idx';
    end
end

function n = sizeOr1(sz, d)
    if d <= numel(sz)
        n = sz(d);
    else
        n = 1;
    end
end

function s = unitLabel(u)
    if isempty(u)
        s = 'Amplitude';
    else
        s = sprintf('Amplitude (%s)', u);
    end
end

function s = unitSuffix(u)
    if isempty(u)
        s = '';
    else
        s = sprintf('(%s)', u);
    end
end
