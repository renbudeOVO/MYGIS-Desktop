@echo off
setlocal
cd /d "%~dp0"
call "%~dp0scripts\toolchain.cmd"
if errorlevel 1 exit /b %errorlevel%
if not defined MYGIS_BUILD set "MYGIS_BUILD=build"
set "QT_QPA_PLATFORM=offscreen"
ctest --test-dir "%MYGIS_BUILD%" --output-on-failure %*
exit /b %errorlevel%

