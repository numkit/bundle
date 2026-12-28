@echo off
setlocal EnableDelayedExpansion

rem Launch NumKit CLI (numkit.exe) from numkit/bundle, automatically locating
rem (and building if missing or with --build) numkit_cli and staged plugins.
rem
rem Usage:
rem   scripts\windows\run_cli.cmd [Release|Debug|RelWithDebInfo|MinSizeRel] [--build] [--build-dir DIR] [--] [numkit args...]
rem
rem Examples:
rem   scripts\windows\run_cli.cmd
rem   scripts\windows\run_cli.cmd -e "disp(2 + 2)"
rem   scripts\windows\run_cli.cmd --build build path\to\app.nk --run
rem   scripts\windows\run_cli.cmd -- --help

for %%I in ("%~dp0..\..") do set "BUNDLE_DIR=%%~fI"
if defined NUMKIT_BUILD_DIR (
    set "BUILD_DIR=%NUMKIT_BUILD_DIR%"
) else (
    set "BUILD_DIR=%BUNDLE_DIR%\build"
)
set "CONFIG=Release"
set "FORCE_BUILD=0"
set "CLI_ARGS="

:parse_args
if "%~1"=="" goto args_done
if "%~1"=="--" (
    shift
    goto collect_rest
)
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
        echo [numkit-cli] ERROR: --build-dir requires a path
        endlocal & exit /b 2
    )
    set "BUILD_DIR=%~2"
    shift
    shift
    goto parse_args
)
if /I "%~1"=="-h" goto show_help
if /I "%~1"=="--help" goto show_help
goto collect_rest

:collect_rest
if "%~1"=="" goto args_done
set "CLI_ARGS=!CLI_ARGS! %1"
shift
goto collect_rest

:show_help
echo Usage: scripts\windows\run_cli.cmd [Release^|Debug^|RelWithDebInfo^|MinSizeRel] [--build] [--build-dir DIR] [--] [numkit args...]
echo.
echo Options:
echo   Release^|Debug^|RelWithDebInfo^|MinSizeRel  Build configuration ^(default: Release^)
echo   --build                                  Build/update numkit_cli and staged plugins before launching
echo   --build-dir DIR                          Override CMake build directory ^(default: ^<bundle^>\build or NUMKIT_BUILD_DIR^)
echo   --                                       Stop runner option parsing and forward all remaining arguments to numkit.exe
echo   -h, --help                               Show this help message
echo.
echo Use -- --help to pass --help to numkit.exe.
echo Examples:
echo   scripts\windows\run_cli.cmd -e "disp(2 + 2)"
echo   scripts\windows\run_cli.cmd build app.nk --run
echo   scripts\windows\run_cli.cmd codegen app.nk
endlocal & exit /b 0

:args_done
call :resolve_cli

set "NEED_BUILD=%FORCE_BUILD%"
if not defined CLI_BIN set "NEED_BUILD=1"

if "%NEED_BUILD%"=="1" (
    taskkill /F /IM numkit.exe >nul 2>&1

    set "NEED_CONFIGURE=0"
    if not exist "%BUILD_DIR%\CMakeCache.txt" (
        set "NEED_CONFIGURE=1"
    ) else (
        findstr /B /C:"NUMKIT_BUILD_CLI:BOOL=ON" "%BUILD_DIR%\CMakeCache.txt" >nul 2>&1 || set "NEED_CONFIGURE=1"
    )
    if "!NEED_CONFIGURE!"=="1" (
        echo [numkit-cli] Configuring CMake in "%BUILD_DIR%" ^(%CONFIG%^)...
        cmake -S "%BUNDLE_DIR%" -B "%BUILD_DIR%" -DCMAKE_BUILD_TYPE=%CONFIG% -DNUMKIT_BUILD_CLI=ON
        if errorlevel 1 (
            echo [numkit-cli] ERROR: CMake configuration failed.
            endlocal & exit /b 1
        )
    )
    echo [numkit-cli] Building numkit_cli and plugins ^(%CONFIG%^)...
    cmake --build "%BUILD_DIR%" --config %CONFIG% --target numkit_cli numkit_stage_plugins --parallel
    if errorlevel 1 (
        echo [numkit-cli] ERROR: Build failed.
        endlocal & exit /b 1
    )
    call :resolve_cli
)

if not defined CLI_BIN (
    echo [numkit-cli] ERROR: numkit.exe not found under "%BUILD_DIR%\bin"
    endlocal & exit /b 1
)

"%CLI_BIN%"!CLI_ARGS!
set "EXIT_CODE=%ERRORLEVEL%"
endlocal & exit /b %EXIT_CODE%

:resolve_cli
set "CLI_BIN="
if exist "%BUILD_DIR%\bin\%CONFIG%\numkit.exe" (
    set "CLI_BIN=%BUILD_DIR%\bin\%CONFIG%\numkit.exe"
) else if exist "%BUILD_DIR%\bin\numkit.exe" (
    set "CLI_BIN=%BUILD_DIR%\bin\numkit.exe"
)
exit /b 0
