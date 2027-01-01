@echo off
setlocal EnableDelayedExpansion

rem Configure and build (or clean-rebuild) the entire NumKit Bundle on Windows:
rem core runtime & integrated AOT/JIT compiler (numkit.exe: `numkit build` /
rem `numkit codegen`), Desktop IDE (numkit_ide.exe, numkit_filesystem.exe,
rem numkit_workspace.exe, numkit_figures.exe, numkit_terminal.exe), all 8
rem plugins, and tests.
rem
rem Usage:
rem   scripts\windows\build.cmd [Release|Debug|RelWithDebInfo|MinSizeRel] [options]
rem
rem Examples:
rem   scripts\windows\build.cmd
rem   scripts\windows\build.cmd --clean
rem   scripts\windows\build.cmd Debug --no-tests
rem   scripts\windows\build.cmd --check --test -R "^numkit_nk_"

for %%I in ("%~dp0..\..") do set "BUNDLE_DIR=%%~fI"
if defined NUMKIT_BUILD_DIR (
    set "BUILD_DIR=%NUMKIT_BUILD_DIR%"
) else (
    set "BUILD_DIR=%BUNDLE_DIR%\build"
)

set "CONFIG=Release"
set "CLEAN_BUILD=0"
set "FORCE_CONFIGURE=0"
set "BUILD_CLI=ON"
set "BUILD_CODEGEN=ON"
set "BUILD_IDE=ON"
set "BUILD_TESTS=ON"
set "WITH_SIMD=ON"
set "RUN_CTEST=0"
set "CTEST_FILTER="
set "RUN_CHECK=0"
set "CHECK_ONLY=0"
set "JOBS="
set "TARGETS="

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
if /I "%~1"=="-c" (
    set "CLEAN_BUILD=1"
    shift
    goto parse_args
)
if /I "%~1"=="--clean" (
    set "CLEAN_BUILD=1"
    shift
    goto parse_args
)
if /I "%~1"=="-r" (
    set "FORCE_CONFIGURE=1"
    shift
    goto parse_args
)
if /I "%~1"=="--reconfigure" (
    set "FORCE_CONFIGURE=1"
    shift
    goto parse_args
)
if /I "%~1"=="--test" (
    set "BUILD_TESTS=ON"
    set "RUN_CTEST=1"
    shift
    goto parse_args
)
if /I "%~1"=="--ctest" (
    set "BUILD_TESTS=ON"
    set "RUN_CTEST=1"
    shift
    goto parse_args
)
if /I "%~1"=="--check" (
    set "RUN_CHECK=1"
    shift
    goto parse_args
)
if /I "%~1"=="--check-only" (
    set "RUN_CHECK=1"
    set "CHECK_ONLY=1"
    shift
    goto parse_args
)
if /I "%~1"=="-R" goto parse_test_filter
if /I "%~1"=="--test-filter" goto parse_test_filter
if /I "%~1"=="--cli" (
    set "BUILD_CLI=ON"
    shift
    goto parse_args
)
if /I "%~1"=="--no-cli" (
    set "BUILD_CLI=OFF"
    shift
    goto parse_args
)
if /I "%~1"=="--tests" (
    set "BUILD_TESTS=ON"
    shift
    goto parse_args
)
if /I "%~1"=="--no-tests" (
    set "BUILD_TESTS=OFF"
    shift
    goto parse_args
)
if /I "%~1"=="--ide" (
    set "BUILD_IDE=ON"
    shift
    goto parse_args
)
if /I "%~1"=="--no-ide" (
    set "BUILD_IDE=OFF"
    shift
    goto parse_args
)
if /I "%~1"=="--codegen" (
    set "BUILD_CODEGEN=ON"
    shift
    goto parse_args
)
if /I "%~1"=="--no-codegen" (
    set "BUILD_CODEGEN=OFF"
    shift
    goto parse_args
)
if /I "%~1"=="--simd" (
    set "WITH_SIMD=ON"
    shift
    goto parse_args
)
if /I "%~1"=="--no-simd" (
    set "WITH_SIMD=OFF"
    shift
    goto parse_args
)
if /I "%~1"=="--build-dir" (
    if "%~2"=="" (
        echo [numkit-build] ERROR: --build-dir requires a path
        endlocal & exit /b 2
    )
    set "BUILD_DIR=%~2"
    shift
    shift
    goto parse_args
)
if /I "%~1"=="-t" goto parse_target
if /I "%~1"=="--target" goto parse_target
if /I "%~1"=="-j" goto parse_jobs
if /I "%~1"=="--jobs" goto parse_jobs
if /I "%~1"=="-h" goto show_help
if /I "%~1"=="--help" goto show_help

echo [numkit-build] ERROR: Unknown argument "%~1" (use --help for usage)
endlocal & exit /b 2

:parse_test_filter
if "%~2"=="" (
    echo [numkit-build] ERROR: %~1 requires a regex pattern
    endlocal & exit /b 2
)
set "BUILD_TESTS=ON"
set "RUN_CTEST=1"
set "CTEST_FILTER=%~2"
shift
shift
goto parse_args

:parse_target
if "%~2"=="" (
    echo [numkit-build] ERROR: --target requires a target name
    endlocal & exit /b 2
)
set "TARGETS=!TARGETS! %~2"
shift
shift
goto parse_args

:parse_jobs
if "%~2"=="" (
    echo [numkit-build] ERROR: --jobs requires a number
    endlocal & exit /b 2
)
set "JOBS=%~2"
shift
shift
goto parse_args

:show_help
echo Usage: scripts\windows\build.cmd [Release^|Debug^|RelWithDebInfo^|MinSizeRel] [options]
echo.
echo Options:
echo   Release^|Debug^|RelWithDebInfo^|MinSizeRel  Build configuration ^(default: Release^)
echo   -c, --clean                              Delete build directory before configuring ^(full clean rebuild^)
echo   -r, --reconfigure                        Force CMake re-configuration without deleting object files
echo   --check                                  Run check_layering.py and check_api.py before building
echo   --check-only                             Run check_layering.py and check_api.py and exit
echo   --test, --ctest                          Run CTest suite after building
echo   -R, --test-filter REGEX                  Enable tests and run CTest matching REGEX
echo   --cli / --no-cli                         Enable or disable building numkit CLI executable ^(default: ON^)
echo   --tests / --no-tests                     Enable or disable building GoogleTest ^& IDE tests ^(default: ON^)
echo   --ide / --no-ide                         Enable or disable building Desktop IDE executables ^(default: ON^)
echo   --codegen / --no-codegen                 Enable or disable AOT/JIT codegen backends ^(NUMKIT_BUILD_CODEGEN, default: ON^)
echo   --simd / --no-simd                       Enable or disable Highway SIMD acceleration ^(default: ON^)
echo   --build-dir DIR                          Override CMake build directory ^(default: ^<bundle^>\build or NUMKIT_BUILD_DIR^)
echo   -t, --target NAME                        Build specific CMake target^(s^) ^(repeatable; default: all^)
echo   -j, --jobs N                             Parallel build jobs ^(default: all CPU cores^)
echo   -h, --help                               Show this help message
endlocal & exit /b 0

:args_done
if "%RUN_CHECK%"=="1" (
    echo [numkit-build] Running check_layering.py...
    python "%BUNDLE_DIR%\scripts\check_layering.py"
    if errorlevel 1 (
        echo [numkit-build] ERROR: check_layering.py failed!
        endlocal & exit /b 1
    )
    echo [numkit-build] Running check_api.py...
    python "%BUNDLE_DIR%\scripts\check_api.py"
    if errorlevel 1 (
        echo [numkit-build] ERROR: check_api.py failed!
        endlocal & exit /b 1
    )
    if "%CHECK_ONLY%"=="1" (
        echo [numkit-build] Architecture and API checks passed.
        endlocal & exit /b 0
    )
)

echo ============================================================
echo  NumKit Bundle Build ^(%CONFIG%^)
echo  Source : %BUNDLE_DIR%
echo  Build  : %BUILD_DIR%
echo  Flags  : CLI=%BUILD_CLI% IDE=%BUILD_IDE% CODEGEN=%BUILD_CODEGEN% TESTS=%BUILD_TESTS% SIMD=%WITH_SIMD%
echo ============================================================

rem Stop running NumKit binaries if open so MSVC linker can overwrite .exe/.dll cleanly
taskkill /F /IM numkit_ide.exe >nul 2>&1
taskkill /F /IM numkit_filesystem.exe >nul 2>&1
taskkill /F /IM numkit_workspace.exe >nul 2>&1
taskkill /F /IM numkit_figures.exe >nul 2>&1
taskkill /F /IM numkit_terminal.exe >nul 2>&1
taskkill /F /IM numkit.exe >nul 2>&1

if "%CLEAN_BUILD%"=="1" (
    if exist "%BUILD_DIR%" (
        echo [numkit-build] Removing existing build directory: "%BUILD_DIR%"
        rmdir /S /Q "%BUILD_DIR%"
    )
)

set "NEEDS_CONFIGURE=%FORCE_CONFIGURE%"
if exist "%BUILD_DIR%\CMakeCache.txt" (
    for /f "tokens=2 delims==" %%R in ('findstr /B /C:"CMAKE_ROOT:INTERNAL=" "%BUILD_DIR%\CMakeCache.txt" 2^>nul') do (
        if not exist "%%~R" (
            echo [numkit-build] Installed CMake version changed ^(stale CMAKE_ROOT: %%~R^). Resetting CMake cache...
            del /F /Q "%BUILD_DIR%\CMakeCache.txt" >nul 2>&1
            if exist "%BUILD_DIR%\CMakeFiles" rmdir /S /Q "%BUILD_DIR%\CMakeFiles"
            set "NEEDS_CONFIGURE=1"
        )
    )
)
if not exist "%BUILD_DIR%\CMakeCache.txt" (
    set "NEEDS_CONFIGURE=1"
) else if "%NEEDS_CONFIGURE%"=="0" (
    findstr /B /C:"NUMKIT_WITH_SIMD:BOOL=%WITH_SIMD%" "%BUILD_DIR%\CMakeCache.txt" >nul 2>&1 || set "NEEDS_CONFIGURE=1"
    findstr /B /C:"NUMKIT_BUILD_CLI:BOOL=%BUILD_CLI%" "%BUILD_DIR%\CMakeCache.txt" >nul 2>&1 || set "NEEDS_CONFIGURE=1"
    findstr /B /C:"NUMKIT_BUILD_CODEGEN:BOOL=%BUILD_CODEGEN%" "%BUILD_DIR%\CMakeCache.txt" >nul 2>&1 || set "NEEDS_CONFIGURE=1"
    findstr /B /C:"NUMKIT_BUILD_IDE:BOOL=%BUILD_IDE%" "%BUILD_DIR%\CMakeCache.txt" >nul 2>&1 || set "NEEDS_CONFIGURE=1"
    findstr /B /C:"NUMKIT_BUILD_TESTS:BOOL=%BUILD_TESTS%" "%BUILD_DIR%\CMakeCache.txt" >nul 2>&1 || set "NEEDS_CONFIGURE=1"
)

if "%NEEDS_CONFIGURE%"=="1" (
    echo [numkit-build] Configuring CMake ^(%CONFIG%^)...
    cmake -S "%BUNDLE_DIR%" -B "%BUILD_DIR%" ^
        -DCMAKE_BUILD_TYPE=%CONFIG% ^
        -DNUMKIT_WITH_SIMD=%WITH_SIMD% ^
        -DNUMKIT_BUILD_CLI=%BUILD_CLI% ^
        -DNUMKIT_BUILD_CODEGEN=%BUILD_CODEGEN% ^
        -DNUMKIT_BUILD_IDE=%BUILD_IDE% ^
        -DNUMKIT_BUILD_TESTS=%BUILD_TESTS%
    if errorlevel 1 (
        echo [numkit-build] ERROR: CMake configuration failed!
        endlocal & exit /b 1
    )
)

set "TARGET_ARGS="
if defined TARGETS set "TARGET_ARGS=--target!TARGETS!"

set "JOB_ARGS=--parallel"
if defined JOBS set "JOB_ARGS=--parallel %JOBS%"

echo [numkit-build] Compiling targets...
cmake --build "%BUILD_DIR%" --config %CONFIG% !TARGET_ARGS! !JOB_ARGS!
if errorlevel 1 (
    echo [numkit-build] ERROR: Build failed!
    endlocal & exit /b 1
)

if "%RUN_CTEST%"=="1" (
    echo [numkit-build] Running CTest suite ^(%CONFIG%^)...
    if defined CTEST_FILTER (
        ctest --test-dir "%BUILD_DIR%" -C %CONFIG% --output-on-failure -R "!CTEST_FILTER!"
    ) else (
        ctest --test-dir "%BUILD_DIR%" -C %CONFIG% --output-on-failure
    )
    if errorlevel 1 (
        echo [numkit-build] ERROR: Some tests failed!
        endlocal & exit /b 1
    )
)

echo.
echo ============================================================
echo  NumKit Bundle build succeeded ^(%CONFIG%^)!
if exist "%BUILD_DIR%\bin\%CONFIG%" (
    echo  Binaries : %BUILD_DIR%\bin\%CONFIG%
) else (
    echo  Binaries : %BUILD_DIR%\bin
)
echo ============================================================
endlocal & exit /b 0
