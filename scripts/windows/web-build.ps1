<#
.SYNOPSIS
    Builds NumKit IDE (WebGL2 frontend + Web Worker engine) for WebAssembly (Emscripten).

.PARAMETER BuildType
    CMake build configuration (Release or Debug). Default: Release.

.PARAMETER InstallEmsdk
    Automatically clone, install, and activate the latest Emscripten SDK into .emsdk/ if emcmake is not found.

.PARAMETER Clean
    Remove build_wasm/ and dist/web/ before building.

.PARAMETER Reconfigure
    Force CMake re-configuration even if CMakeCache.txt already exists.

.PARAMETER Serve
    Start a local HTTP server after building to preview the WebAssembly bundle.

.PARAMETER OpenBrowser
    Open the local preview URL in the default browser when -Serve is specified.

.PARAMETER SkipBuildIfPresent
    Reuse existing dist/web/ artifacts if already built.

.PARAMETER Port
    HTTP port for local preview server. Default: 8080.
#>
param(
    [ValidateSet("Release", "Debug")]
    [string]$BuildType = "Release",
    [switch]$InstallEmsdk,
    [switch]$Clean,
    [switch]$Reconfigure,
    [switch]$Serve,
    [switch]$OpenBrowser,
    [switch]$SkipBuildIfPresent,
    [int]$Port = 8080,
    [string]$Toolboxes = "signal;control;stats;wavelet;audio;comm;image;cas"
)

$ErrorActionPreference = "Stop"
$RepoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path
$BuildDir = Join-Path $RepoRoot "build_wasm"
$OutDir   = Join-Path $RepoRoot "dist\web"

function Find-Or-Activate-Emsdk {
    if (Get-Command "emcmake" -ErrorAction SilentlyContinue) {
        return
    }

    $candidates = @(
        @(
            $env:EMSDK,
            (Join-Path $RepoRoot ".emsdk"),
            (Join-Path $RepoRoot "..\..\guikit\bundle\.emsdk"),
            (Join-Path $RepoRoot "..\..\guikit\.emsdk"),
            (Join-Path $HOME "emsdk"),
            "C:\emsdk"
        ) | Where-Object { $_ -and (Test-Path (Join-Path $_ "emsdk_env.ps1")) }
    )

    if ($candidates.Count -gt 0) {
        $emsdkDir = (Resolve-Path $candidates[0]).Path
        Write-Host "[WASM] Activating Emscripten SDK from $emsdkDir ..." -ForegroundColor Cyan
        & (Join-Path $emsdkDir "emsdk_env.ps1")
        if (Get-Command "emcmake" -ErrorAction SilentlyContinue) {
            return
        }
        Write-Host "[WASM] 'emcmake' still not in PATH after emsdk_env.ps1 (SDK toolchain not installed/activated yet)." -ForegroundColor Yellow
    }

    if ($InstallEmsdk) {
        $localEmsdk = if ($candidates.Count -gt 0) { $candidates[0] } else { Join-Path $RepoRoot ".emsdk" }
        if (-not (Test-Path $localEmsdk)) {
            Write-Host "[WASM] Cloning emsdk into $localEmsdk ..." -ForegroundColor Cyan
            git clone --depth 1 https://github.com/emscripten-core/emsdk.git $localEmsdk
        }
        Push-Location $localEmsdk
        try {
            & .\emsdk.ps1 install latest
            if ($LASTEXITCODE -ne 0) { throw "emsdk install latest failed." }
            & .\emsdk.ps1 activate latest
            if ($LASTEXITCODE -ne 0) { throw "emsdk activate latest failed." }
            & .\emsdk_env.ps1
        } finally {
            Pop-Location
        }
        if (-not (Get-Command "emcmake" -ErrorAction SilentlyContinue)) {
            throw "Failed to activate 'emcmake' even after installing emsdk."
        }
        return
    }

    throw "Emscripten ('emcmake') not found in PATH. Run with -InstallEmsdk to install it automatically, or activate your emsdk environment first."
}

function Ensure-Ninja {
    if (Get-Command "ninja" -ErrorAction SilentlyContinue) {
        return
    }
    $vsNinja = Get-ChildItem -Path "C:\Program Files\Microsoft Visual Studio", "C:\Program Files (x86)\Microsoft Visual Studio" `
        -Filter "ninja.exe" -Recurse -ErrorAction SilentlyContinue | Select-Object -First 1
    if ($vsNinja) {
        $ninjaDir = Split-Path -Parent $vsNinja.FullName
        Write-Host "[WASM] Adding Visual Studio Ninja to PATH: $ninjaDir" -ForegroundColor Cyan
        $env:PATH = "$ninjaDir;$env:PATH"
    }
}

if ($Clean) {
    if (Test-Path $BuildDir) { Remove-Item -Recurse -Force $BuildDir }
    if (Test-Path $OutDir)   { Remove-Item -Recurse -Force $OutDir }
}

Ensure-Ninja
Find-Or-Activate-Emsdk

$IndexHtml  = Join-Path $OutDir "index.html"
$IdeWasm    = Join-Path $OutDir "numkit_ide.wasm"
$WorkerWasm = Join-Path $OutDir "numkit_worker.wasm"
$NeedBuild  = $Reconfigure -or (-not $SkipBuildIfPresent) -or (-not (Test-Path $IndexHtml)) -or (-not (Test-Path $IdeWasm)) -or (-not (Test-Path $WorkerWasm))

if ($NeedBuild) {
    $CacheFile = Join-Path $BuildDir "CMakeCache.txt"
    $NeedConfigure = $Reconfigure -or (-not (Test-Path $CacheFile))
    if (-not $NeedConfigure) {
        $CacheLines = Get-Content $CacheFile -ErrorAction SilentlyContinue
        $CachedType = ($CacheLines | Where-Object { $_ -like "CMAKE_BUILD_TYPE:STRING=*" } | Select-Object -First 1)
        $CachedTbx  = ($CacheLines | Where-Object { $_ -like "NUMKIT_TOOLBOXES:STRING=*" } | Select-Object -First 1)
        if ($CachedType -and $CachedType -ne "CMAKE_BUILD_TYPE:STRING=$BuildType") { $NeedConfigure = $true }
        if ($CachedTbx  -and $CachedTbx  -ne "NUMKIT_TOOLBOXES:STRING=$Toolboxes") { $NeedConfigure = $true }
    }
    if ($NeedConfigure) {
        Write-Host "[WASM] Configuring CMake ($BuildType, targets=numkit_ide numkit_worker) ..." -ForegroundColor Cyan
        & emcmake cmake -G Ninja -S $RepoRoot -B $BuildDir `
            "-DCMAKE_BUILD_TYPE=$BuildType" `
            "-DCMAKE_CXX_SCAN_FOR_MODULES=OFF" `
            "-DNUMKIT_WITH_SIMD=OFF" `
            "-DNUMKIT_WITH_THREADS=OFF" `
            "-DNUMKIT_TOOLBOXES=$Toolboxes" `
            "-DNUMKIT_BUILD_CLI=OFF" `
            "-DNUMKIT_BUILD_CODEGEN=OFF" `
            "-DNUMKIT_BUILD_IDE=ON" `
            "-DNUMKIT_BUILD_TESTS=OFF"
        if ($LASTEXITCODE -ne 0) { throw "CMake configuration failed." }
    }

    Write-Host "[WASM] Building numkit_ide and numkit_worker ..." -ForegroundColor Cyan
    & cmake --build $BuildDir --target numkit_ide numkit_worker --parallel
    if ($LASTEXITCODE -ne 0) { throw "WebAssembly build failed." }

    New-Item -ItemType Directory -Force -Path $OutDir | Out-Null

    Copy-Item (Join-Path $BuildDir "numkit_ide.html") (Join-Path $OutDir "index.html") -Force
    foreach ($artifact in @("numkit_ide.js", "numkit_ide.wasm", "numkit_ide.data", "numkit_worker.js", "numkit_worker.wasm", "numkit_worker.data")) {
        $src = Join-Path $BuildDir $artifact
        if (Test-Path $src) {
            Copy-Item $src (Join-Path $OutDir $artifact) -Force
        }
    }

    Set-Content -Path (Join-Path $OutDir ".nojekyll") -Value "" -NoNewline

    Write-Host ""
    Write-Host "[WASM] WebAssembly bundle ready in: $OutDir" -ForegroundColor Green
    Get-ChildItem $OutDir | Select-Object Name, @{Name="SizeKB";Expression={[math]::Round($_.Length / 1KB, 1)}} | Format-Table -AutoSize
} else {
    Write-Host "[WASM] Using existing WebAssembly bundle in: $OutDir" -ForegroundColor Green
}

if ($Serve) {
    $Url = "http://localhost:$Port/index.html"
    Write-Host "[WASM] Serving $Url (Ctrl+C to stop) ..." -ForegroundColor Yellow
    if ($OpenBrowser) {
        Start-Process $Url
    }
    $PythonCmd = if ($env:EMSDK_PYTHON -and (Test-Path $env:EMSDK_PYTHON)) {
        $env:EMSDK_PYTHON
    } else {
        "python"
    }
    & $PythonCmd -m http.server $Port --directory $OutDir
}
