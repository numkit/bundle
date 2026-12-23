@echo off
setlocal
cd /d "%~dp0..\.."

echo [numkit] Building WebAssembly bundle and launching in browser...
powershell -NoProfile -ExecutionPolicy Bypass -File "%CD%\scripts\windows\web-build.ps1" -InstallEmsdk -Serve -OpenBrowser %*
if errorlevel 1 (
    echo [numkit] Web run failed!
    exit /b 1
)

endlocal
