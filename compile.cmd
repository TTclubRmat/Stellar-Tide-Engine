@echo off
rem SPDX-License-Identifier: AGPL-3.0-only
setlocal
cd /d "%~dp0"
if not defined VSCMD_VER (
    for /f "usebackq tokens=*" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do call "%%i\VC\Auxiliary\Build\vcvars64.bat" >nul
)
if /i not "%VSCMD_ARG_TGT_ARCH%"=="x64" (
    echo Use the x64 Native Tools Command Prompt for Visual Studio 2022 or later.
    exit /b 1
)
where fxc >nul || (echo Install the Windows SDK including FXC. & exit /b 1)
if not exist build mkdir build
for %%n in (5 6 7 8 9 10) do call :shader %%n || exit /b 1
set "flags=/nologo /EHsc /std:c++20 /utf-8 /O2 /DNDEBUG /fp:fast /arch:AVX2 /MT /bigobj /Isrc\core /I."
cl %flags% src\tables.cpp /Fo:build\tables.obj /Fe:build\tables.exe || exit /b 1
build\tables.exe build\slide4.db || exit /b 1
cl %flags% /c src\main.cpp /Fo:build\engine.obj || exit /b 1
for %%v in (5 4) do (
    rc /nologo /i src /d MINOR=%%v /fo build\e%%v.res src\stellar.rc || exit /b 1
    link /nologo /Brepro /stack:8388608 build\engine.obj build\e%%v.res d3d11.lib dxgi.lib gdi32.lib user32.lib /out:"build\Stellar Tide Engine 5.%%v.exe" || exit /b 1
)
exit /b 0

:shader
set /a m=%1*%1
fxc /nologo /O3 /T cs_5_0 /E main /D N=%1 /D M=%m% /Vn net%1 /Fh build\net%1.h src\inference.hlsl
exit /b %errorlevel%
