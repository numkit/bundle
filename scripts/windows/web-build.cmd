@echo off
setlocal
cd /d "%~dp0..\.."

echo [numkit] Starting WebAssembly (Emscripten) build...
powershell -NoProfile -ExecutionPolicy Bypass -File "%CD%\scripts\windows\web-build.ps1" -InstallEmsdk %*
if errorlevel 1 (
    echo [numkit] Web build failed!
    exit /b 1
)

endlocal
