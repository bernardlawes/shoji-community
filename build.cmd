@echo off
rem Builds Shoji Community. Usage: build.cmd [output-dir]   (default: build)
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
set "SOURCES="
for %%F in (core\*.cpp community\*.cpp) do set "SOURCES=!SOURCES! %%F"
cl /nologo /std:c++20 /EHsc /W4 /O2 /MT /DUNICODE /D_UNICODE /DNOMINMAX /Icore /Fo"%OUT%\obj\\" !SOURCES! /Fe"%OUT%\ShojiCommunity.exe" /link /subsystem:windows d3d11.lib dxgi.lib d3dcompiler.lib dcomp.lib dwmapi.lib d2d1.lib dwrite.lib user32.lib gdi32.lib windowsapp.lib
exit /b %errorlevel%
:notools
echo Visual Studio 2022 C++ Build Tools were not found.
exit /b 1
