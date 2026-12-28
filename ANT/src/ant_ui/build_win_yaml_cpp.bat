@echo off
rem =========================================================================
rem  Rebuild third_party\yaml-cpp\lib\libyaml-cpp.a with the Qt kit compiler
rem
rem  Why this script exists
rem  ----------------------
rem  ant_ui links yaml-cpp statically, so libyaml-cpp.a must be built by the
rem  same libstdc++ that links ant_ui.  A yaml-cpp built by MinGW GCC 9.x calls
rem  std::__cxx11::basic_stringstream<char>::basic_stringstream() -- the
rem  no-argument constructor.  GCC 7.3's libstdc++.a only exports the
rem  basic_stringstream(ios_base::openmode) overload, so linking with the Qt
rem  5.12.8 kit fails with:
rem
rem    undefined reference to
rem    `std::__cxx11::basic_stringstream<char, ...>::basic_stringstream()'
rem
rem  Rebuilding with the kit's GCC 7.3 makes yaml-cpp call the openmode
rem  overload instead and the link succeeds.  No CMake required: this script
rem  compiles src\*.cpp directly and packs them with ar.
rem
rem  Usage:
rem    build_win_yaml_cpp.bat                download 0.6.3 and rebuild in place
rem    build_win_yaml_cpp.bat <src-dir>      use an already extracted yaml-cpp
rem                                          source tree (contains src\ and
rem                                          include\)
rem
rem  Environment overrides:
rem    MINGWDIR  MinGW toolchain   (default: C:\Qt\Tools\mingw730_64)
rem
rem  Must stay pure ASCII: cmd.exe uses the OEM code page on Chinese Windows.
rem =========================================================================
setlocal enableextensions enabledelayedexpansion

set "ROOT=%~dp0"
if "%ROOT:~-1%"=="\" set "ROOT=%ROOT:~0,-1%"
set "BUILD=%ROOT%\build-yaml-cpp"
set "OBJ=%BUILD%\obj"
set "DST=%ROOT%\third_party\yaml-cpp\lib\libyaml-cpp.a"
set "YAML_CPP_VER=0.6.3"
set "YAML_CPP_URL=https://codeload.github.com/jbeder/yaml-cpp/zip/refs/tags/yaml-cpp-%YAML_CPP_VER%"

rem ------------------------------------------------------------- toolchain --
if not defined MINGWDIR if exist "C:\Qt\Tools\mingw730_64\bin\g++.exe" set "MINGWDIR=C:\Qt\Tools\mingw730_64"
if not defined MINGWDIR if exist "D:\Qt5\Qt5.12.8\Tools\mingw730_64\bin\g++.exe" set "MINGWDIR=D:\Qt5\Qt5.12.8\Tools\mingw730_64"
if not defined MINGWDIR set "MINGWDIR=C:\Qt\Tools\mingw730_64"
if not exist "%MINGWDIR%\bin\g++.exe" (
  echo [ERROR] MinGW not found: "%MINGWDIR%\bin\g++.exe"
  echo         Install the Qt "MinGW 7.3.0 64-bit" toolchain or set MINGWDIR.
  goto :fail
)
rem cc1plus.exe needs its DLLs, so the toolchain bin dir must be on PATH.
set "PATH=%MINGWDIR%\bin;%PATH%"

for /f "usebackq delims=" %%V in (`g++ -dumpversion`) do set "GCCVER=%%V"
if not "%GCCVER:~0,1%"=="7" (
  echo [WARN] g++ %GCCVER% found; ant_ui links with Qt 5.12.8's GCC 7.3.
  echo        A library from a newer compiler may not link; prefer MINGWDIR of the kit.
)

rem ---------------------------------------------------------------- sources --
if not "%~1"=="" (
  set "SRC=%~1"
  goto :check_src
)
set "SRC=%BUILD%\yaml-cpp-%YAML_CPP_VER%"
if exist "%SRC%\src\exp.cpp" goto :check_src

echo [1/4] fetching yaml-cpp %YAML_CPP_VER%
if not exist "%BUILD%" mkdir "%BUILD%"
if not exist "%BUILD%\yaml-cpp-%YAML_CPP_VER%.zip" (
  curl -fsSL -o "%BUILD%\yaml-cpp-%YAML_CPP_VER%.zip" "%YAML_CPP_URL%"
  if errorlevel 1 (
    echo [ERROR] download failed. Get the zip manually and pass the extracted
    echo         source directory as the first argument.
    goto :fail
  )
)
if exist "%BUILD%\unpack" rmdir /s /q "%BUILD%\unpack"
powershell -NoProfile -ExecutionPolicy Bypass -Command "Expand-Archive -Force -LiteralPath '%BUILD%\yaml-cpp-%YAML_CPP_VER%.zip' -DestinationPath '%BUILD%\unpack'"
if errorlevel 1 goto :fail
move /y "%BUILD%\unpack\yaml-cpp-yaml-cpp-%YAML_CPP_VER%" "%SRC%" >nul
if errorlevel 1 (
  echo [ERROR] unexpected archive layout under "%BUILD%\unpack".
  goto :fail
)
rmdir /s /q "%BUILD%\unpack"

:check_src
if not exist "%SRC%\src\exp.cpp" (
  echo [ERROR] "%SRC%" does not look like a yaml-cpp source tree
  echo         ^(missing src\exp.cpp^).
  goto :fail
)

echo [2/4] compiling with g++ %GCCVER%
echo       src : %SRC%
if not exist "%OBJ%" mkdir "%OBJ%"
del /q "%OBJ%\*.o" 2>nul
del /q "%OBJ%\*.a" 2>nul
set /a COUNT=0
for %%F in ("%SRC%\src\*.cpp") do (
  "%MINGWDIR%\bin\g++.exe" -c -O2 -std=c++11 -DNDEBUG -I "%SRC%\include" -o "%OBJ%\%%~nF.o" "%%~fF"
  if errorlevel 1 (
    echo [ERROR] failed: %%~nxF
    goto :fail
  )
  set /a COUNT+=1
)
if not "%COUNT%"=="28" (
  echo [WARN] compiled %COUNT% sources; yaml-cpp %YAML_CPP_VER% ships 28.
)

echo [3/4] packing libyaml-cpp.a
"%MINGWDIR%\bin\ar.exe" rcs "%OBJ%\libyaml-cpp.a" "%OBJ%\*.o"
if errorlevel 1 goto :fail

echo [4/4] installing
if not exist "%ROOT%\third_party\yaml-cpp\lib" mkdir "%ROOT%\third_party\yaml-cpp\lib"
if exist "%DST%" copy /y "%DST%" "%BUILD%\libyaml-cpp.a.bak" >nul
copy /y "%OBJ%\libyaml-cpp.a" "%DST%" >nul
if errorlevel 1 goto :fail
for %%S in ("%DST%") do set "SIZE=%%~zS"
echo       lib : %DST%
echo       size: %SIZE% bytes
echo       prev: %BUILD%\libyaml-cpp.a.bak

echo.
echo Done. Now rebuild ant_ui (qmake/CMake) so it links the new archive.
exit /b 0

:fail
echo.
echo REBUILD FAILED
exit /b 1
