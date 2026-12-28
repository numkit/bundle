@echo off
setlocal EnableDelayedExpansion

rem Launch NumKit Desktop IDE (numkit_ide.exe) from numkit/bundle, automatically
rem locating (and building if missing) both numkit_ide.exe and the matching
rem numkit.exe engine executable + staged plugins.
rem
rem Usage:
rem   scripts\windows\run_ide.cmd [Release|Debug|RelWithDebInfo] [--build] [--build-dir DIR] [IDE args...]

for %%I in ("%~dp0..\..") do set "BUNDLE_DIR=%%~fI"
if defined NUMKIT_BUILD_DIR (
    set "BUILD_DIR=%NUMKIT_BUILD_DIR%"
) else (
    set "BUILD_DIR=%BUNDLE_DIR%\build"
)
set "CONFIG=Release"
set "FORCE_BUILD=0"
set "HAS_EXPLICIT_EXE=0"
set "IDE_ARGS="

:parse_args
if "%~1"=="" goto args_done
if /I "%~1"=="Release" (
    set "CONFIG=Release"
    shift
    goto parse_args
)
if /I "%~1"=="Debug" (
    set "CONFIG=Debug"
    shift
    goto parse_args
)
if /I "%~1"=="RelWithDebInfo" (
    set "CONFIG=RelWithDebInfo"
    shift
    goto parse_args
)
if /I "%~1"=="MinSizeRel" (
    set "CONFIG=MinSizeRel"
    shift
    goto parse_args
)
if /I "%~1"=="--build" (
    set "FORCE_BUILD=1"
    shift
    goto parse_args
)
if /I "%~1"=="--build-dir" (
    if "%~2"=="" (
        echo [numkit-ide] ERROR: --build-dir requires a path
        endlocal & exit /b 2
    )
    set "BUILD_DIR=%~2"
    shift
    shift
    goto parse_args
)
if /I "%~1"=="-h" goto show_help
if /I "%~1"=="--help" goto show_help
if /I "%~1"=="--numkit-exe" (
    set "HAS_EXPLICIT_EXE=1"
    set "IDE_ARGS=!IDE_ARGS! %1"
    shift
    if not "%~1"=="" (
        set "IDE_ARGS=!IDE_ARGS! %1"
        shift
    )
    goto parse_args
)
set "ARG_CUR=%~1"
if /I "!ARG_CUR:~0,13!"=="--numkit-exe=" set "HAS_EXPLICIT_EXE=1"
set "IDE_ARGS=!IDE_ARGS! %1"
shift
goto parse_args

:show_help
echo Usage: scripts\windows\run_ide.cmd [Release^|Debug^|RelWithDebInfo] [--build] [--build-dir DIR] [IDE args...]
echo.
echo Options:
echo   Release^|Debug^|RelWithDebInfo  Build configuration (default: Release)
echo   --build                       Build/update numkit_cli, numkit_ide, and plugins before launching
echo   --build-dir DIR               Override CMake build directory (default: ^<bundle^>\build or NUMKIT_BUILD_DIR)
echo   -h, --help                    Show this help message
echo.
echo Any additional arguments (such as --light or --numkit-exe PATH) are forwarded to numkit_ide.exe.
endlocal & exit /b 0

:args_done
call :resolve_binaries

set "NEED_BUILD=%FORCE_BUILD%"
if not defined IDE_BIN set "NEED_BUILD=1"
if "%ALL_IDE_BINS_OK%"=="0" set "NEED_BUILD=1"
if "%HAS_EXPLICIT_EXE%"=="0" if not defined ENGINE_BIN set "NEED_BUILD=1"

if "%NEED_BUILD%"=="1" (
    taskkill /F /IM numkit_ide.exe >nul 2>&1
    taskkill /F /IM numkit_filesystem.exe >nul 2>&1
    taskkill /F /IM numkit_workspace.exe >nul 2>&1
    taskkill /F /IM numkit_figures.exe >nul 2>&1
    taskkill /F /IM numkit_terminal.exe >nul 2>&1
    taskkill /F /IM numkit.exe >nul 2>&1

    set "NEED_CONFIGURE=0"
    if not exist "%BUILD_DIR%\CMakeCache.txt" (
        set "NEED_CONFIGURE=1"
    ) else (
        findstr /B /C:"NUMKIT_BUILD_IDE:BOOL=ON" "%BUILD_DIR%\CMakeCache.txt" >nul 2>&1 || set "NEED_CONFIGURE=1"
        if "%HAS_EXPLICIT_EXE%"=="0" (
            findstr /B /C:"NUMKIT_BUILD_CLI:BOOL=ON" "%BUILD_DIR%\CMakeCache.txt" >nul 2>&1 || set "NEED_CONFIGURE=1"
        )
    )
    if "!NEED_CONFIGURE!"=="1" (
        echo [numkit-ide] Configuring CMake in "%BUILD_DIR%" ^(%CONFIG%^)...
        cmake -S "%BUNDLE_DIR%" -B "%BUILD_DIR%" -DCMAKE_BUILD_TYPE=%CONFIG% -DNUMKIT_BUILD_CLI=ON -DNUMKIT_BUILD_IDE=ON
        if errorlevel 1 (
            echo [numkit-ide] ERROR: CMake configuration failed.
            endlocal & exit /b 1
        )
    )
    echo [numkit-ide] Building numkit_cli, numkit_ide, numkit_filesystem, numkit_workspace, numkit_figures, numkit_terminal, and plugins ^(%CONFIG%^)...
    cmake --build "%BUILD_DIR%" --config %CONFIG% --target numkit_cli numkit_ide numkit_filesystem numkit_workspace numkit_figures numkit_terminal numkit_stage_plugins --parallel
    if errorlevel 1 (
        echo [numkit-ide] ERROR: Build failed.
        endlocal & exit /b 1
    )
    call :resolve_binaries
)

if not defined IDE_BIN (
    echo [numkit-ide] ERROR: numkit_ide.exe not found under "%BUILD_DIR%\bin"
    endlocal & exit /b 1
)

if "%HAS_EXPLICIT_EXE%"=="0" (
    if not defined ENGINE_BIN (
        echo [numkit-ide] ERROR: numkit.exe not found under "%BUILD_DIR%\bin"
        endlocal & exit /b 1
    )
    "%IDE_BIN%" --numkit-exe "%ENGINE_BIN%"!IDE_ARGS!
) else (
    "%IDE_BIN%"!IDE_ARGS!
)
set "EXIT_CODE=%ERRORLEVEL%"
endlocal & exit /b %EXIT_CODE%

:resolve_binaries
set "IDE_BIN="
set "IDE_BIN_DIR="
set "ALL_IDE_BINS_OK=0"
set "ENGINE_BIN="
if exist "%BUILD_DIR%\bin\%CONFIG%\numkit_ide.exe" (
    set "IDE_BIN_DIR=%BUILD_DIR%\bin\%CONFIG%"
    set "IDE_BIN=!IDE_BIN_DIR!\numkit_ide.exe"
) else if exist "%BUILD_DIR%\bin\numkit_ide.exe" (
    set "IDE_BIN_DIR=%BUILD_DIR%\bin"
    set "IDE_BIN=!IDE_BIN_DIR!\numkit_ide.exe"
)
if defined IDE_BIN_DIR (
    set "ALL_IDE_BINS_OK=1"
    for %%B in (numkit_ide.exe numkit_filesystem.exe numkit_workspace.exe numkit_figures.exe numkit_terminal.exe) do (
        if not exist "!IDE_BIN_DIR!\%%B" set "ALL_IDE_BINS_OK=0"
    )
)
if exist "%BUILD_DIR%\bin\%CONFIG%\numkit.exe" (
    set "ENGINE_BIN=%BUILD_DIR%\bin\%CONFIG%\numkit.exe"
) else if exist "%BUILD_DIR%\bin\numkit.exe" (
    set "ENGINE_BIN=%BUILD_DIR%\bin\numkit.exe"
)
exit /b 0
