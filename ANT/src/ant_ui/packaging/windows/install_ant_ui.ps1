<#
.SYNOPSIS
  ant_ui one-click installer for Windows 10/11 x64.

.DESCRIPTION
  Copies the release folder to the install directory, writes a launcher and an
  uninstaller, creates a desktop shortcut, then runs the protocol self test
  (--selftest, no window).

  No admin rights, no registry writes, no service. Map data and user settings
  are never deleted by the uninstaller.

  IMPORTANT: this file is intentionally ASCII-only. Windows PowerShell 5.1
  reads .ps1 files using the current ANSI codepage (GBK on Chinese systems)
  unless the file starts with a UTF-8 BOM; non-ASCII text here would be
  mis-decoded and break the parser. Keep it ASCII.

.PARAMETER InstallDir
  Target directory. Default: $env:LOCALAPPDATA\ant_ui

.PARAMETER Portable
  Only create a launcher next to this script; copy nothing.

.PARAMETER SkipSelfTest
  Do not run ant_ui.exe --selftest.

.EXAMPLE
  powershell -ExecutionPolicy Bypass -File .\install_ant_ui.ps1

.EXAMPLE
  powershell -ExecutionPolicy Bypass -File .\install_ant_ui.ps1 -InstallDir D:\apps\ant_ui
#>
[CmdletBinding()]
param(
  [string]$InstallDir = (Join-Path $env:LOCALAPPDATA 'ant_ui'),
  [switch]$Portable,
  [switch]$SkipSelfTest
)

$ErrorActionPreference = 'Stop'
$source = Split-Path -Parent $MyInvocation.MyCommand.Path

function Write-Step([string]$text) { Write-Host "`n== $text" -ForegroundColor Cyan }
function Write-Ok([string]$text)   { Write-Host "  OK   $text" -ForegroundColor Green }
function Write-Warn([string]$text) { Write-Host "  WARN $text" -ForegroundColor Yellow }

Write-Host "============================================"
Write-Host " ant_ui installer"
Write-Host "============================================"

# ---- checks --------------------------------------------------------------
Write-Step 'Checking release folder'
if (-not [Environment]::Is64BitOperatingSystem) {
  throw '64-bit Windows is required.'
}
$exe = Join-Path $source 'ant_ui.exe'
if (-not (Test-Path -LiteralPath $exe)) {
  throw 'ant_ui.exe not found next to this script. Extract the whole release folder first.'
}
$plugin = Join-Path $source 'platforms\qwindows.dll'
if (-not (Test-Path -LiteralPath $plugin)) {
  throw 'platforms\qwindows.dll is missing: Qt cannot create a window. Extract the whole folder.'
}
Write-Ok 'ant_ui.exe and the Qt platform plugin are present'

function New-Launcher([string]$dir) {
  $path = Join-Path $dir 'start_ant_ui.bat'
  $lines = @(
    '@echo off',
    'cd /d "%~dp0"',
    'start "" "ant_ui.exe" %*'
  )
  # ASCII only, so the launcher runs under any console codepage.
  Set-Content -LiteralPath $path -Value $lines -Encoding ASCII
  Write-Ok "Launcher: $path"
}

# ---- portable ------------------------------------------------------------
if ($Portable) {
  New-Launcher $source
  Write-Host "`n[DONE] Portable mode: nothing copied." -ForegroundColor Green
  return
}

# ---- copy ----------------------------------------------------------------
Write-Step "Installing to $InstallDir"
New-Item -ItemType Directory -Force -Path $InstallDir | Out-Null

$installerNames = @('install_ant_ui.ps1', 'install_ant_ui.bat')
Get-ChildItem -LiteralPath $source -Force |
  Where-Object { $installerNames -notcontains $_.Name } |
  Copy-Item -Destination $InstallDir -Recurse -Force

$copied = (Get-ChildItem -LiteralPath $InstallDir -Recurse -File | Measure-Object).Count
Write-Ok "$copied files copied"

New-Launcher $InstallDir

# Uninstaller: the literal path is baked in so -InstallDir also uninstalls.
$uninstallPath = Join-Path $InstallDir 'uninstall.bat'
$uninstallLines = @(
  '@echo off',
  'setlocal',
  'taskkill /IM ant_ui.exe /F >nul 2>&1',
  'del /Q "%USERPROFILE%\Desktop\ant_ui.lnk" >nul 2>&1',
  'cd /d "%~dp0"',
  'cd ..',
  ('del /F /Q "' + $uninstallPath + '" >nul 2>&1'),
  ('rmdir /S /Q "' + $InstallDir.TrimEnd('\') + '" 2>nul'),
  ('if exist "' + $InstallDir.TrimEnd('\') + '" echo [WARN] Some files are still in use - delete the folder manually.'),
  'echo ant_ui removed. Map data and user settings were kept.',
  'pause'
)
Set-Content -LiteralPath $uninstallPath -Value $uninstallLines -Encoding ASCII
Write-Ok "Uninstaller: $uninstallPath"

# ---- desktop shortcut ----------------------------------------------------
Write-Step 'Creating desktop shortcut'
try {
  $desktop = [Environment]::GetFolderPath('Desktop')
  $shortcutPath = Join-Path $desktop 'ant_ui.lnk'
  $shell = New-Object -ComObject WScript.Shell
  $shortcut = $shell.CreateShortcut($shortcutPath)
  $shortcut.TargetPath = Join-Path $InstallDir 'ant_ui.exe'
  $shortcut.WorkingDirectory = $InstallDir
  $shortcut.Description = 'ant_ui'
  $shortcut.Save()
  Write-Ok $shortcutPath
} catch {
  Write-Warn "Shortcut not created ($($_.Exception.Message)). Run $InstallDir\ant_ui.exe directly."
}

# ---- self test -----------------------------------------------------------
if (-not $SkipSelfTest) {
  Write-Step 'Protocol self test (--selftest, no window)'
  # -Wait is required: ant_ui is a GUI-subsystem binary and PowerShell would
  # otherwise return immediately with a meaningless exit code.
  $proc = Start-Process -FilePath (Join-Path $InstallDir 'ant_ui.exe') `
                        -ArgumentList '--selftest' -NoNewWindow -PassThru -Wait
  if ($proc.ExitCode -ne 0) {
    Write-Warn "Self test returned $($proc.ExitCode). The GUI may still start fine."
  } else {
    Write-Ok 'Self test passed'
  }
}

Write-Host "`n============================================" -ForegroundColor Green
Write-Host ' Installation complete' -ForegroundColor Green
Write-Host "   Program  : $InstallDir\ant_ui.exe"
Write-Host '   Open map : File -> Open map directory (folder with nodes.json)'
Write-Host '   Vehicle  : Connect -> Connect to vehicle... (default 192.168.1.100:9100)'
Write-Host "   Uninstall: $InstallDir\uninstall.bat"
Write-Host '============================================' -ForegroundColor Green
