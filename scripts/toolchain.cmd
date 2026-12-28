@echo off
rem Run in a local command scope. No changes to the user's persistent PATH.
for %%I in ("%~dp0..") do set "MYGIS_HOME=%%~fI"
if not defined MYGIS_SDK set "MYGIS_SDK=%MYGIS_HOME%\.sdk"
if not exist "%MYGIS_SDK%\Library\lib\gdal.lib" (
    echo MYGIS SDK not installed. See README.md for setup instructions.
    exit /b 2
)
set "PATH=%SystemRoot%\System32;%SystemRoot%;%SystemRoot%\System32\Wbem;%SystemRoot%\System32\WindowsPowerShell\v1.0;%ProgramFiles%\CMake\bin;%PATH%"
if not defined VSINSTALLDIR (
    for /f "usebackq tokens=*" %%I in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "MYGIS_VS=%%I"
    call :vs
    if errorlevel 1 exit /b 3
)
set "PATH=%MYGIS_SDK%\Library\bin;%MYGIS_SDK%;%VSINSTALLDIR%Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja;%PATH%"
set "QT_PLUGIN_PATH=%MYGIS_SDK%\Library\lib\qt6\plugins"
set "GDAL_DATA=%MYGIS_SDK%\Library\share\gdal"
set "PROJ_DATA=%MYGIS_SDK%\Library\share\proj"
set "PROJ_LIB=%PROJ_DATA%"
set "GDAL_DRIVER_PATH=%MYGIS_SDK%\Library\lib\gdalplugins"
exit /b 0
:vs
if not exist "%MYGIS_VS%\VC\Auxiliary\Build\vcvars64.bat" exit /b 3
call "%MYGIS_VS%\VC\Auxiliary\Build\vcvars64.bat" >nul
exit /b %errorlevel%

