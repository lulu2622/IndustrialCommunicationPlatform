@echo off
rem ===========================================================================
rem  ICP 一键测试脚本（P0）
rem  用法：scripts\run_tests.bat
rem  行为：定位 CMake -> configure -> build(debug) -> ctest(debug)
rem  注意：后续阶段会在此处追加 pytest（tests/python）
rem ===========================================================================
setlocal
pushd "%~dp0.."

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
for %%i in ("%CMAKE_EXE%") do set "CTEST_EXE=%%~dpictest.exe"
if not exist "%CTEST_EXE%" set "CTEST_EXE=ctest"

echo [INFO] CMake = %CMAKE_EXE%
echo [INFO] CTest = %CTEST_EXE%

echo.
echo [1/3] Configure (preset: vs2022) ...
"%CMAKE_EXE%" --preset vs2022
if errorlevel 1 goto test_failed

echo.
echo [2/3] Build (preset: debug) ...
"%CMAKE_EXE%" --build --preset debug
if errorlevel 1 goto test_failed

echo.
echo [3/3] ctest (preset: debug) ...
"%CTEST_EXE%" --preset debug
if errorlevel 1 goto test_failed

echo.
echo [OK] All C++ tests passed.
popd
exit /b 0

:no_cmake
echo [ERROR] CMake not found. Install CMake or Visual Studio 2022 with C++ workload.
popd
exit /b 1

:test_failed
echo.
echo [ERROR] Configure / build / test failed. Read the messages above.
popd
exit /b 1
