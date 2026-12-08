@echo off
rem Builds Shoji Community and its tests. Usage: build.cmd [output-dir]   (default: build)
rem Outputs: ShojiCommunity.exe and tests\ShojiReadback.exe, ShojiMonitorTest.exe, ShojiUiTest.exe
setlocal EnableDelayedExpansion
cd /d "%~dp0"
if defined VCToolsInstallDir goto toolsready
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" goto notools
for /f "usebackq delims=" %%I in (`call "%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSROOT=%%I"
if not defined VSROOT goto notools
call "%VSROOT%\VC\Auxiliary\Build\vcvars64.bat" >nul
:toolsready
if not defined WindowsSDKVersion goto notools
set "OUT=build"
if not "%~1"=="" set "OUT=%~f1"
if not exist "%OUT%\obj" mkdir "%OUT%\obj"
if not exist "%OUT%\tests" mkdir "%OUT%\tests"
set "SOURCES="
rem SHARED: core plus Community code other than the entry point, linked into the app and tests.
set "SHARED="
for %%F in (core\*.cpp core\ui\*.cpp community\*.cpp) do (
    set "SOURCES=!SOURCES! %%F"
    if /i not "%%~nF"=="main" set "SHARED=!SHARED! "%OUT%\obj\%%~nF.obj""
)
for %%F in (tests\*.cpp) do set "SOURCES=!SOURCES! %%F"
set "LIBS=d3d11.lib dxgi.lib d3dcompiler.lib dcomp.lib dwmapi.lib d2d1.lib dwrite.lib user32.lib gdi32.lib comdlg32.lib shcore.lib shell32.lib psapi.lib ole32.lib windowscodecs.lib windowsapp.lib"
cl /nologo /c /utf-8 /std:c++20 /EHsc /W4 /O2 /MT /DUNICODE /D_UNICODE /DNOMINMAX /Icore /Icore\ui /Icommunity /Fo"%OUT%\obj\\" !SOURCES!
if errorlevel 1 exit /b %errorlevel%
rc /nologo /I assets\brand /I community /fo "%OUT%\obj\shoji.res" community\shoji.rc
if errorlevel 1 exit /b %errorlevel%
link /nologo /subsystem:windows /out:"%OUT%\ShojiCommunity.exe" !SHARED! "%OUT%\obj\main.obj" "%OUT%\obj\shoji.res" %LIBS%
if errorlevel 1 exit /b %errorlevel%
link /nologo /subsystem:console /out:"%OUT%\tests\ShojiReadback.exe" !SHARED! "%OUT%\obj\readback.obj" %LIBS%
if errorlevel 1 exit /b %errorlevel%
link /nologo /subsystem:console /out:"%OUT%\tests\ShojiMonitorTest.exe" !SHARED! "%OUT%\obj\monitor-lifecycle.obj" %LIBS%
if errorlevel 1 exit /b %errorlevel%
link /nologo /subsystem:console /out:"%OUT%\tests\ShojiUiTest.exe" !SHARED! "%OUT%\obj\ui-checks.obj" %LIBS%
exit /b %errorlevel%
:notools
echo Visual Studio 2022 C++ Build Tools were not found.
exit /b 1
