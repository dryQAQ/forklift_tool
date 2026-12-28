@echo off
rem ===========================================================================
rem  ant_ui one-click installer for Windows 10/11 x64
rem
rem  Usage:
rem    install_ant_ui.bat                      install to %LOCALAPPDATA%\ant_ui
rem    install_ant_ui.bat /portable            only create a launcher here (no copy)
rem    install_ant_ui.bat /dir D:\apps\ant_ui  custom install directory
rem
rem  What it does:
rem    check platform -> copy program and runtime DLLs -> write uninstall.bat
rem    -> desktop shortcut (non-fatal) -> protocol self test (no window)
rem
rem  No admin rights, no registry writes, no service.
rem  NOTE: this file is intentionally ASCII-only so it runs under any codepage.
rem ===========================================================================
setlocal EnableExtensions

set "SRC_DIR=%~dp0"
set "INSTALL_DIR=%LOCALAPPDATA%\ant_ui"
set "PORTABLE=0"

:parse
if "%~1"=="" goto parsed
if /I "%~1"=="/portable" (
  set "PORTABLE=1"
  shift
  goto parse
)
if /I "%~1"=="/dir" (
  set "INSTALL_DIR=%~2"
  shift
  shift
  goto parse
)
if /I "%~1"=="/?" goto usage
if /I "%~1"=="/help" goto usage
echo Unknown argument: %~1
goto usage

:parsed
echo ============================================
echo  ant_ui installer
echo ============================================
echo.

rem ---- platform and package checks ---------------------------------------
if /I not "%PROCESSOR_ARCHITECTURE%"=="AMD64" (
  echo [ERROR] 64-bit Windows required ^(current: %PROCESSOR_ARCHITECTURE%^).
  goto fatal
)
if not exist "%SRC_DIR%ant_ui.exe" (
  echo [ERROR] ant_ui.exe not found next to this script.
  echo         Extract the WHOLE release folder first, then run again.
  goto fatal
)
if not exist "%SRC_DIR%platforms\qwindows.dll" (
  echo [ERROR] platforms\qwindows.dll is missing - Qt cannot create a window.
  echo         Extract the whole release folder, do not copy only the exe.
  goto fatal
)

rem ---- portable mode ------------------------------------------------------
if "%PORTABLE%"=="1" (
  call :write_launcher "%SRC_DIR%"
  echo.
  echo [DONE] Portable mode: launcher created in the current folder, nothing copied.
  goto done
)

rem ---- copy to install dir -----------------------------------------------
echo Install directory: %INSTALL_DIR%
if not exist "%INSTALL_DIR%" mkdir "%INSTALL_DIR%"
if not exist "%INSTALL_DIR%" (
  echo [ERROR] Cannot create the install directory.
  echo         Try: install_ant_ui.bat /dir D:\apps\ant_ui
  goto fatal
)

echo Copying program and runtime DLLs...
xcopy /E /I /Y /Q "%SRC_DIR%." "%INSTALL_DIR%\" >nul
if errorlevel 1 (
  echo [ERROR] Copy failed. Close any running ant_ui.exe and retry.
  goto fatal
)

rem Installer scripts are not needed inside the install dir.
del /Q "%INSTALL_DIR%\install_ant_ui.bat"  >nul 2>&1
del /Q "%INSTALL_DIR%\install_ant_ui.ps1"  >nul 2>&1

call :write_launcher "%INSTALL_DIR%\"
call :write_uninstaller "%INSTALL_DIR%\"

rem ---- desktop shortcut (optional) ---------------------------------------
set "SHORTCUT=%USERPROFILE%\Desktop\ant_ui.lnk"
powershell -NoProfile -ExecutionPolicy Bypass -Command ^
  "$s=(New-Object -ComObject WScript.Shell).CreateShortcut('%SHORTCUT%');" ^
  "$s.TargetPath='%INSTALL_DIR%\ant_ui.exe';" ^
  "$s.WorkingDirectory='%INSTALL_DIR%';" ^
  "$s.Description='ant_ui';" ^
  "$s.Save()" >nul 2>&1
if exist "%SHORTCUT%" (
  echo Desktop shortcut: %SHORTCUT%
) else (
  echo [INFO] Shortcut not created. Run "%INSTALL_DIR%\ant_ui.exe" directly.
)

rem ---- protocol self test (no window) ------------------------------------
rem ant_ui.exe is a GUI-subsystem binary, so cmd does not wait for it by
rem default and errorlevel would be meaningless. "start /wait" fixes that.
echo.
echo Running protocol self test (--selftest)...
start "" /wait "%INSTALL_DIR%\ant_ui.exe" --selftest
set "SELFTEST_RC=%ERRORLEVEL%"
if not "%SELFTEST_RC%"=="0" (
  echo [WARN] Self test returned %SELFTEST_RC%. The GUI may still start fine.
) else (
  echo [OK] Self test passed.
)

echo.
echo ============================================
echo  Installation complete
echo    Program  : %INSTALL_DIR%\ant_ui.exe
echo    Open map : File -^> Open map directory (folder with nodes.json)
echo    Vehicle  : Connect -^> Connect to vehicle... (default 192.168.1.100:9100)
echo    Uninstall: "%INSTALL_DIR%\uninstall.bat"
echo ============================================
goto done

rem ------------------------------------------------------------------------
:write_launcher
rem %1 = directory that contains ant_ui.exe (with trailing backslash)
> "%~1start_ant_ui.bat" echo @echo off
>>"%~1start_ant_ui.bat" echo cd /d "%%~dp0"
>>"%~1start_ant_ui.bat" echo start "" "ant_ui.exe" %%*
echo Launcher: %~1start_ant_ui.bat
exit /b 0

:write_uninstaller
rem %1 = install directory (with trailing backslash)
rem Strip the trailing backslash: a literal path ending in \ before a quote is
rem easy to get wrong in cmd, and rmdir does not need it.
set "UDIR=%~1"
if "%UDIR:~-1%"=="\" set "UDIR=%UDIR:~0,-1%"
rem The literal path is baked in so a /dir install also uninstalls correctly.
> "%~1uninstall.bat" echo @echo off
>>"%~1uninstall.bat" echo setlocal
>>"%~1uninstall.bat" echo taskkill /IM ant_ui.exe /F ^>nul 2^>^&1
>>"%~1uninstall.bat" echo del /Q "%%USERPROFILE%%\Desktop\ant_ui.lnk" ^>nul 2^>^&1
>>"%~1uninstall.bat" echo cd /d "%%~dp0"
>>"%~1uninstall.bat" echo cd ..
>>"%~1uninstall.bat" echo del /F /Q "%UDIR%\uninstall.bat" ^>nul 2^>^&1
>>"%~1uninstall.bat" echo rmdir /S /Q "%UDIR%" 2^>nul
>>"%~1uninstall.bat" echo if exist "%UDIR%" echo [WARN] Some files are still in use - delete the folder manually.
>>"%~1uninstall.bat" echo echo ant_ui removed. Map data and user settings were kept.
>>"%~1uninstall.bat" echo pause
echo Uninstaller: %~1uninstall.bat
exit /b 0

:usage
echo.
echo Usage:
echo   install_ant_ui.bat                  install to %%LOCALAPPDATA%%\ant_ui
echo   install_ant_ui.bat /portable        only create a launcher here
echo   install_ant_ui.bat /dir D:\ant_ui   custom install directory
goto fatal

:fatal
echo.
pause
endlocal
exit /b 1

:done
echo.
pause
endlocal
exit /b 0
