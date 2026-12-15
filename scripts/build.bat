@echo off
rem ===========================================================================
rem  ICP one-click build script (P0)
rem  Usage: scripts\build.bat
rem  Steps: locate CMake -> configure(vs2022) -> build(debug)
rem  NOTE: keep this file ASCII-only. cmd.exe reads it with the OEM code page,
rem        so non-ASCII comments get mangled and may be executed as commands.
rem ===========================================================================
setlocal
pushd "%~dp0.."

rem ---- Locate CMake: PATH first, then Visual Studio 2022 built-in ----------
set "CMAKE_EXE=cmake"
where cmake >nul 2>nul
if errorlevel 1 set "CMAKE_EXE="
if defined CMAKE_EXE goto have_cmake

set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
set "VS_DIR="
if exist "%VSWHERE%" for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VS_DIR=%%i"
if not defined VS_DIR goto no_cmake
set "CMAKE_EXE=%VS_DIR%\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
if not exist "%CMAKE_EXE%" goto no_cmake

:have_cmake
echo [INFO] CMake = %CMAKE_EXE%

echo.
echo [1/2] Configure (preset: vs2022) ...
"%CMAKE_EXE%" --preset vs2022
if errorlevel 1 goto build_failed

echo.
echo [2/2] Build (preset: debug) ...
"%CMAKE_EXE%" --build --preset debug
if errorlevel 1 goto build_failed

echo.
echo [OK] Build succeeded.
echo      Binaries: build\vs2022\bin\Debug
popd
exit /b 0

:no_cmake
echo [ERROR] CMake not found.
echo         Install CMake, or install Visual Studio 2022 with the
echo         "Desktop development with C++" workload.
popd
exit /b 1

:build_failed
echo.
echo [ERROR] Build failed. Read the messages above.
popd
exit /b 1
