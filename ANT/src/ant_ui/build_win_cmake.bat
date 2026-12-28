@echo off
rem =========================================================================
rem  ant_ui  Windows x64 build script (CMake + MinGW)
rem
rem  Target : Windows 10 / Windows 11 x64  (32-bit is NOT supported)
rem  Toolchain: Qt 5.12.8 mingw73_64 + MinGW 7.3 64-bit
rem
rem  Usage:
rem    build_win_cmake.bat            configure + build  -> build-win\
rem    build_win_cmake.bat clean      remove build-win\ first
rem    build_win_cmake.bat deploy     also run windeployqt -> build-win\dist
rem
rem  Environment overrides:
rem    QTDIR     Qt kit directory   (default: C:\Qt\5.12.8\mingw73_64)
rem    MINGWDIR  MinGW directory    (default: C:\Qt\Tools\mingw730_64)
rem
rem  Requires: cmake 3.5+ on PATH, third_party\ present (shipped in source zip).
rem  Must stay pure ASCII: cmd.exe uses the OEM code page on Chinese Windows.
rem =========================================================================
setlocal enableextensions enabledelayedexpansion

set "ROOT=%~dp0"
if "%ROOT:~-1%"=="\" set "ROOT=%ROOT:~0,-1%"
set "BUILD=%ROOT%\build-win"

set "DO_CLEAN=0"
set "DO_DEPLOY=0"
for %%A in (%*) do (
  if /I "%%~A"=="clean"  set "DO_CLEAN=1"
  if /I "%%~A"=="deploy" set "DO_DEPLOY=1"
)

rem ---------------------------------------------------------------- Qt + MinGW
if not defined QTDIR set "QTDIR=C:\Qt\5.12.8\mingw73_64"
if not exist "%QTDIR%\bin\qmake.exe" (
  echo [ERROR] Qt not found: "%QTDIR%\bin\qmake.exe"
  echo         Install Qt 5.12.8 "MinGW 64-bit" or set QTDIR to that kit.
  goto :fail
)
if not defined MINGWDIR set "MINGWDIR=C:\Qt\Tools\mingw730_64"
if not exist "%MINGWDIR%\bin\g++.exe" (
  echo [ERROR] MinGW not found: "%MINGWDIR%\bin\g++.exe"
  echo         Install the Qt "MinGW 7.3.0 64-bit" toolchain or set MINGWDIR.
  goto :fail
)

rem 64-bit check via the compiler target triple. Do NOT use
rem "qmake -query QT_ARCH": some Qt builds report **Unknown** there even for a
rem 64-bit kit, which would abort this script before cmake ever runs.
for /f "usebackq delims=" %%V in (`"%MINGWDIR%\bin\g++.exe" -dumpmachine`) do set "GCC_TARGET=%%V"
echo !GCC_TARGET! | findstr /I "x86_64" >nul
if errorlevel 1 (
  echo [ERROR] MinGW is not a 64-bit target ^(g++ -dumpmachine = !GCC_TARGET!^).
  echo         This project only supports Windows 10/11 x64 with mingw73_64.
  goto :fail
)

if not exist "%ROOT%\third_party\hp-socket\lib\HPSocket4C.lib" (
  echo [ERROR] third_party not found under "%ROOT%"
  echo         Use the shipped source package, or set HPSOCKET_ROOT / ANT_UI_YAML_CPP_ROOT.
  goto :fail
)

set "PATH=%QTDIR%\bin;%MINGWDIR%\bin;%PATH%"

echo [1/3] toolchain
echo       Qt     : %QTDIR%
echo       MinGW  : %MINGWDIR%
for /f "usebackq delims=" %%V in (`g++ -dumpversion`) do echo       g++    : %%V

rem ------------------------------------------------------------------- build
if "%DO_CLEAN%"=="1" (
  echo [1/3] cleaning "%BUILD%"
  if exist "%BUILD%" rmdir /s /q "%BUILD%"
)

echo [2/3] configure + build
cmake -S "%ROOT%" -B "%BUILD%" -G "MinGW Makefiles" ^
      -DCMAKE_BUILD_TYPE=Release ^
      -DANT_UI_WITH_ROS=OFF ^
      -DCMAKE_PREFIX_PATH="%QTDIR%" ^
      -DCMAKE_MAKE_PROGRAM="%MINGWDIR%\bin\mingw32-make.exe"
if errorlevel 1 goto :fail

cmake --build "%BUILD%" -j %NUMBER_OF_PROCESSORS%
if errorlevel 1 goto :fail

rem 可现场修改的统一配置（协议/显示/点动/话题），放到 exe 旁；缺失时程序用内置默认值。
copy /y "%ROOT%\ant_ui.json" "%BUILD%\" >nul

if not exist "%BUILD%\ant_ui.exe" (
  echo [ERROR] build finished but "%BUILD%\ant_ui.exe" is missing.
  goto :fail
)

rem ------------------------------------------------------------ 64-bit check
if exist "%MINGWDIR%\bin\objdump.exe" (
  "%MINGWDIR%\bin\objdump.exe" -f "%BUILD%\ant_ui.exe" | findstr /I "pei-x86-64" >nul
  if errorlevel 1 (
    echo [ERROR] ant_ui.exe is not x86-64. Check that both Qt and MinGW are 64-bit.
    goto :fail
  )
)

echo [3/3] done
echo       exe    : %BUILD%\ant_ui.exe

if "%DO_DEPLOY%"=="1" (
  echo [3/3] windeployqt -^> "%BUILD%\dist"
  if exist "%BUILD%\dist" rmdir /s /q "%BUILD%\dist"
  "%QTDIR%\bin\windeployqt.exe" --release --compiler-runtime --no-translations ^
      --dir "%BUILD%\dist" "%BUILD%\ant_ui.exe"
  if errorlevel 1 goto :fail
  copy /y "%ROOT%\third_party\hp-socket\bin\HPSocket4C.dll" "%BUILD%\dist\" >nul
  echo       run    : %BUILD%\dist\ant_ui.exe
)

echo.
echo Build OK. Run with: "%BUILD%\ant_ui.exe" --selftest
exit /b 0

:fail
echo.
echo BUILD FAILED
exit /b 1
