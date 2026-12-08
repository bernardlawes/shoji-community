@echo off
rem Builds Shoji Community and its tests. Usage: build.cmd [output-dir]   (default: build)
rem Outputs: ShojiCommunity.exe and tests\ShojiReadback.exe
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
set "CORE="
for %%F in (core\*.cpp) do (
    set "SOURCES=!SOURCES! %%F"
    set "CORE=!CORE! "%OUT%\obj\%%~nF.obj""
)
for %%F in (community\*.cpp tests\*.cpp) do set "SOURCES=!SOURCES! %%F"
set "LIBS=d3d11.lib dxgi.lib d3dcompiler.lib dcomp.lib dwmapi.lib d2d1.lib dwrite.lib user32.lib gdi32.lib windowsapp.lib"
cl /nologo /c /std:c++20 /EHsc /W4 /O2 /MT /DUNICODE /D_UNICODE /DNOMINMAX /Icore /Fo"%OUT%\obj\\" !SOURCES!
if errorlevel 1 exit /b %errorlevel%
link /nologo /subsystem:windows /out:"%OUT%\ShojiCommunity.exe" !CORE! "%OUT%\obj\main.obj" %LIBS%
if errorlevel 1 exit /b %errorlevel%
link /nologo /subsystem:console /out:"%OUT%\tests\ShojiReadback.exe" !CORE! "%OUT%\obj\readback.obj" %LIBS%
exit /b %errorlevel%
:notools
echo Visual Studio 2022 C++ Build Tools were not found.
exit /b 1
