@echo off
setlocal
cd /d "%~dp0"
call "%~dp0scripts\toolchain.cmd"
if errorlevel 1 exit /b %errorlevel%
if not defined MYGIS_JOBS set "MYGIS_JOBS=5"
if not defined MYGIS_BUILD set "MYGIS_BUILD=build"
if not exist "%MYGIS_BUILD%\build.ninja" (
    cmake -S . -B "%MYGIS_BUILD%" -G Ninja -DCMAKE_CXX_COMPILER=cl.exe -DCMAKE_BUILD_TYPE=Release "-DCMAKE_PREFIX_PATH=%MYGIS_SDK%\Library"
    if not errorlevel 0 exit /b 1
    if errorlevel 1 exit /b 1
)
if "%~1"=="" (
    cmake --build "%MYGIS_BUILD%" --parallel %MYGIS_JOBS%
) else (
    cmake --build "%MYGIS_BUILD%" --parallel %MYGIS_JOBS% --target %*
)
exit /b %errorlevel%

