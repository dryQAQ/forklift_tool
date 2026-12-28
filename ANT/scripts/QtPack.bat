@echo off
rem ===========================================================================
rem  QtPack.bat - ant_ui one-click packager for Windows (just double-click)
rem
rem  This file holds two things in one file:
rem    1. this thin cmd wrapper - ASCII only, on purpose;
rem    2. the real packaging logic, in PowerShell, after the marker line below.
rem  The wrapper makes powershell.exe read this same file as UTF-8 and run the
rem  part after the marker, then returns its exit code: 0=ok, 1=failed,
rem  2=package incomplete.
rem
rem  Why the wrapper is ASCII only: cmd parses batch files with the console
rem  code page. On a UTF-8 console - chcp 65001 - cmd mis-splits lines that
rem  contain non-ASCII text and tries to run fragments of them as commands.
rem  All Chinese notes therefore live in the PowerShell part, which is read
rem  back explicitly as UTF-8.
rem
rem  KEEP THIS FILE UTF-8 WITHOUT BOM, WITH CRLF LINE ENDINGS:
rem    * LF only   - cmd mis-parses the PowerShell part as batch commands;
rem    * UTF-8 BOM - cmd treats the BOM as part of the first command;
rem    * GBK/ANSI  - the Chinese notes in the PowerShell part become garbage.
rem  VS Code: pick UTF-8 and CRLF in the status bar.
rem  Notepad++: Encoding > UTF-8, then Edit > EOL Conversion > Windows CR LF.
rem ===========================================================================
setlocal EnableExtensions
set "QTPACK_SELF=%~f0"
powershell -NoProfile -ExecutionPolicy Bypass -Command "$s=[IO.File]::ReadAllText($env:QTPACK_SELF,[Text.Encoding]::UTF8);$i=$s.LastIndexOf('##QTPACK-PS##');if($i -lt 0){Write-Host 'ERROR: embedded script not found';Read-Host 'press Enter';exit 1};iex $s.Substring($i)"
exit /b %ERRORLEVEL%
##QTPACK-PS##
<#
===============================================================================
 Qt 一键打包（QtPack）—— 内嵌 PowerShell 主体
===============================================================================

【干什么】
  把已经编译好的 Qt 程序，连同它全部的运行库、插件、第三方 DLL、配置文件，
  整理成一个「拷到别的机器就能双击运行」的目录，并打成 zip 发布包。

  在 ant_ui 这个工程里，双击本脚本即可，它会自己找到
    ant_ui\build-win\ant_ui.exe（或其它构建目录里最新的 ant_ui.exe）
  然后产出（默认都在本脚本同级目录）：
    dist\                                  发布目录，整目录拷走即可运行
    文件清单.txt / README-Windows.txt      （在 dist 里）现场交接说明
    ant_ui-win-x64-<版本>.zip              发布包（解压出同名文件夹）
    ant_ui-win-x64-<版本>.zip.sha256       压缩包校验和
    qtpack-<时间>.log                      运行日志（排错先看它）

【打包步骤（就是下面代码的章节顺序）】
  1. 找主程序          —— 自动挑「最新、Release、名字最像 ant_ui」的那个 exe
  2. 找 Qt 套件        —— 定位 windeployqt.exe，并校验位数与 Qt 主版本
  3. 部署 Qt           —— windeployqt 拷 Qt 运行库和插件，再把 exe 本体放进去
  4. 补 MinGW 运行时   —— windeployqt 不拷 libstdc++/libgcc/libwinpthread，必须自己补
  5. 补第三方 DLL      —— 如 HPSocket4C.dll；按位数筛选，避免拿到 x86 那份
  6. 随包文件          —— ant_ui.json、resources\、ant_ui.qrc、一键安装脚本、链路诊断脚本
  7. 自检              —— 必需文件 + 逐个 DLL 的导入表 + 位数一致性
  8. 冒烟测试          —— dist\ant_ui.exe --selftest，协议回环不开窗口
  9. 清单与说明        —— 生成 文件清单.txt / README-Windows.txt
 10. 压缩              —— zip + sha256
 11. 汇总              —— 大小、路径、下一步

【前置条件】
  · Windows 10/11 x64；
  · 已装 Qt 5.12.8 mingw73_64（含 windeployqt.exe），脚本会自动去找；
  · 程序已经编译好（本脚本只打包，不编译）。

【改配置】
  只需要改下面「可改配置」那一段，每项都有一行说明。常用的是：
    $ExePath     手动指定主程序（自动查找挑错了才需要填）
    $QtDir       手动指定 Qt 目录（装了多套 Qt、自动挑错时填）
    $ExtraDllDirs 第三方 DLL 在别的目录时填
    $Version     写进 zip 文件名的版本号（默认当天日期）
    $CopyResources / $CopyQrc   是否随包带 resources\ 与 ant_ui.qrc（默认带）

【命令行开关（环境变量，给自动化/重复打包用）】
  set QTPACK_NO_PAUSE=1      跑完不按回车（CI、批处理调用）
  set QTPACK_NO_ZIP=1        只产出 dist，不压缩
  set QTPACK_NO_TEST=1       跳过 --selftest 冒烟测试
  set QTPACK_ZIP_ANYWAY=1    即使自检发现缺 DLL 也照样压缩（默认不压）
  set QTPACK_EXE=D:\...\ant_ui.exe   同 $ExePath
  set QTPACK_QT=D:\Qt5\...\mingw73_64 同 $QtDir
  例：cmd /c "set QTPACK_NO_PAUSE=1&& QtPack.bat"

【退出码】0 = 成功；1 = 失败（看日志）；2 = 包不完整（缺 DLL，未压缩）

【文件格式（改这个文件之前必看）】
  本文件 = 批处理外壳（纯 ASCII）+ 内嵌 PowerShell（就是下面这一段）。
  · 为什么外壳只能是 ASCII：cmd 按「控制台代码页」解析批处理。在 UTF-8 控制台
    （cmd 里 chcp 65001，Windows Terminal / VS Code 终端常见）下，cmd 会把带中文
    的 rem 行拆错、把后半截当命令执行，实测报 5 条「不是内部或外部命令」。
    所以中文说明全部放在 PowerShell 段里，由 powershell 显式按 UTF-8 读回来，
    和 cmd 的代码页彻底无关。
  · 必须保持 UTF-8（无 BOM）+ CRLF：
      存成 LF        → cmd 把 PowerShell 段逐行当命令执行，满屏报错；
      存成 UTF-8 BOM → cmd 把 BOM 当成第一个命令的一部分，报「'@echo' 不是…」；
      存成 GBK/ANSI  → 下面这段中文说明变乱码（不影响逻辑，但没法维护）。

【维护提示】
  · 新增第三方 DLL：把 DLL 放到 exe 同目录，或加进 $ExtraDllDirs，
    脚本会自动带上；缺什么它会在第 7 步按导入表逐个列出来。
  · windeployqt 更新不够时：脚本会先按导入表发现缺哪个 DLL，
    然后在本工程目录里递归找同名、同位数的那一份补上。
  · 不要再手工改 dist —— dist 每次运行都会被整个删掉重建。
===============================================================================
#>

# ------------------------------ 可改配置 -----------------------------------
# 主程序路径。留空 = 自动查找（见第 1 步），一般不用填。
$ExePath            = ''
# 自动查找时优先选中的程序名（不带 .exe）。本工程是 ant_ui；别的项目改这里。
$ExeNameHint        = 'ant_ui'
# 输出目录名（相对本脚本）。每次运行都会先整个删掉再重建。
$OutDirName         = 'dist'
# 版本号，写进 zip 名：<程序名>-win-<架构>-<版本>.zip。留空 = 当天日期 yyyyMMdd。
$Version            = ''
# 是否生成 zip；是否再写一份 .sha256 校验文件。
$MakeZip            = $true
$MakeSha256         = $true
# 打包后跑一次 <exe> --selftest（协议回环，不开窗口）。能提前发现「DLL 缺了」。
$RunSelfTest        = $true
# 是否带 Qt 翻译（.qm，约 +10MB）。界面只有中文时用不到，默认不带。
$WithTranslations   = $false
# 是否保留软件 OpenGL（opengl32sw.dll，约 20MB）。
#   默认丢弃：真机有显卡驱动时用不到，省 20MB；
#   目标机是远程桌面/虚拟机、没有 OpenGL 3.3 时改 $true（程序也会显示降级提示）。
$KeepSoftwareOpenGL = $false
# 手动指定 Qt 套件目录（含 bin\windeployqt.exe 的那一层的上一级），例如：
#   'D:\Qt5\Qt5.12.8\5.12.8\mingw73_64'
$QtDir              = ''
# 额外搜索第三方 DLL 的目录（如 @('D:\ant\ANT\ANT\src\ant_ui\third_party\hp-socket\bin')）。
# 脚本默认已经会看 exe 同目录和工程里的 third_party\hp-socket\bin，通常留空即可。
$ExtraDllDirs       = @()
# 额外随包文件（相对本脚本或 exe 目录的路径），如 @('resources\icons')。
$ExtraFiles         = @()
# 随包的配置文件：程序从「exe 同目录」读它们，所以必须拷进 dist。
#   ant_ui.json = 协议/显示/话题三段统一配置（旧的 protocol.json/display.json 已废弃）。
$ConfigFiles        = @('ant_ui.json')
# 是否随包带工程资源：resources\ 文件夹 + ant_ui.qrc（默认都带）。
#   注意：程序运行时用的是「编进 exe 的 qrc 资源」（:/logo.ico、:/icons/fa-*.svg），
#   所以这两样不带也能正常启动；带上是为了现场替换图标、以及追溯这份包用了哪套资源。
#   resources\ 与 qrc 是相对关系，脚本以 qrc 所在目录为工程目录去找 resources\。
$CopyResources      = $true
$CopyQrc            = $true
$ResourceDirName    = 'resources'    # 资源目录名（相对工程目录）
$QrcFile            = 'ant_ui.qrc'   # Qt 资源清单文件名
# 是否把 ant_ui\packaging\windows 下的一键安装脚本一起打进发布包。
$CopyInstallers     = $true
# 日志保留个数（日志都叫 qtpack-*.log，多了自动删最旧的）。
$KeepLogCount       = 10
# 是否把 windeployqt 的完整输出打到控制台（默认只写日志，避免刷屏）。
$ShowWindeployqtOutput = $false
# ---------------------------------------------------------------------------

# ------------------------- 环境变量覆盖（自动化用） ------------------------
if ($env:QTPACK_EXE) { $ExePath = $env:QTPACK_EXE }
if ($env:QTPACK_QT) { $QtDir = $env:QTPACK_QT }
if ($env:QTPACK_NO_ZIP -eq '1') { $MakeZip = $false }
if ($env:QTPACK_NO_TEST -eq '1') { $RunSelfTest = $false }

# ------------------------------ 全局状态 -----------------------------------
$ErrorActionPreference = 'Stop'
$script:Utf8NoBom   = New-Object System.Text.UTF8Encoding($false)
$script:LevelColor  = @{ INFO = 'Gray'; STEP = 'Cyan'; OK = 'Green'; WARN = 'Yellow'; ERR = 'Red'; DEBUG = 'DarkGray' }
$script:LogPath     = $null
$script:StartTime   = Get-Date
# 各类文件的用途，写进 文件清单.txt（键是不带路径的文件名或相对路径）
$script:Purposes = @{
    'ant_ui.exe'                = '主程序（GUI 子系统，双击不弹黑框）'
    'HPSocket4C.dll'            = 'TCP 协议栈（HP-Socket C API）'
    'Qt5Core.dll'               = 'Qt 运行时-核心'
    'Qt5Gui.dll'                = 'Qt 运行时-图形'
    'Qt5Widgets.dll'            = 'Qt 运行时-控件'
    'Qt5Network.dll'            = 'Qt 运行时-网络（连接车体）'
    'Qt5Svg.dll'                = 'Qt 运行时-SVG（按钮图标）'
    'Qt6Core.dll'               = 'Qt 运行时-核心'
    'Qt6Gui.dll'                = 'Qt 运行时-图形'
    'Qt6Widgets.dll'            = 'Qt 运行时-控件'
    'Qt6Network.dll'            = 'Qt 运行时-网络（连接车体）'
    'Qt6Svg.dll'                = 'Qt 运行时-SVG（按钮图标）'
    'libwinpthread-1.dll'       = 'MinGW 线程运行时（Qt 的 DLL 也依赖）'
    'libstdc++-6.dll'           = 'GCC C++ 运行时（Qt 的 DLL 也依赖）'
    'libgcc_s_seh-1.dll'        = 'GCC 异常处理运行时（Qt 的 DLL 也依赖）'
    'libgcc_s_dw2-1.dll'        = 'GCC 异常处理运行时（32 位 MinGW）'
    'platforms\qwindows.dll'    = 'Qt 平台插件（缺它建不了窗口）'
    'imageformats\qico.dll'     = '窗体 logo（logo.ico）/ 导出 ICO'
    'imageformats\qsvg.dll'     = 'SVG 图标（顶栏、动作栏）'
    'imageformats\qjpeg.dll'    = '导出 JPG'
    'imageformats\qgif.dll'     = '导出 GIF'
    'imageformats\qpng.dll'     = '读写 PNG'
    'iconengines\qsvgicon.dll'  = 'SVG 图标引擎（QIcon 加载 .svg）'
    'styles\qwindowsvistastyle.dll' = 'Qt 控件风格插件'
    'ant_ui.json'               = '统一配置（协议/显示/话题，带注释）'
    'ant_ui.qrc'                = 'Qt 资源清单（编译期把 resources\ 打进 exe）'
    'install_ant_ui.bat'        = '一键安装（批处理，双击即可）'
    'install_ant_ui.ps1'        = '一键安装（PowerShell 版）'
    'link_check.ps1'            = '现场链路诊断脚本（只读，输出 link_report.txt）'
    'README-Windows.txt'        = '现场三步上手说明'
    '文件清单.txt'              = '需要转移哪些文件（本文件）'
    'opengl32sw.dll'            = '软件 OpenGL 后备（没有显卡驱动时用）'
    'D3Dcompiler_47.dll'        = 'ANGLE 依赖的着色器编译器'
    'libEGL.dll'                = 'ANGLE 的 EGL 实现'
    'libGLESv2.dll'             = 'ANGLE 的 GLES 实现'
}

# ===========================================================================
# 工具函数
# ===========================================================================

# 统一输出：控制台带颜色（方便双击时一眼看清），日志带时间戳和级别
function Write-Log {
    param([string]$Message = '', [string]$Level = 'INFO')
    $color = $script:LevelColor[$Level]
    if (-not $color) { $color = 'Gray' }
    try { Write-Host $Message -ForegroundColor $color } catch { Write-Host $Message }
    if (-not $script:LogPath) { return }
    try {
        $stamp = Get-Date -Format 'HH:mm:ss'
        $line = ('[{0}] {1,-4} {2}' -f $stamp, $Level, $Message) + "`r`n"
        [System.IO.File]::AppendAllText($script:LogPath, $line, $script:Utf8NoBom)
    } catch { }
}

# 原样写一行进日志（外部程序的输出用，不加时间戳前缀）
function Add-LogText {
    param([string]$Text)
    if (-not $script:LogPath) { return }
    try { [System.IO.File]::AppendAllText($script:LogPath, $Text + "`r`n", $script:Utf8NoBom) } catch { }
}

# 双击运行时暂停一下，让人看清结果；被脚本/CI 调用时不卡住
function Wait-Exit {
    if ($env:QTPACK_NO_PAUSE -eq '1') { return }
    try {
        if (-not [Console]::IsInputRedirected) { [void](Read-Host '按回车键退出') }
    } catch { }
}

# 致命错误：打印原因 + 日志路径，退出码 1
function Stop-Pack {
    param([string]$Message)
    Write-Log ''
    Write-Log ('[失败] ' + $Message) 'ERR'
    Write-Log ('日志：' + $script:LogPath)
    Wait-Exit
    exit 1
}

# 把字节数格式化成好读的大小
function Format-SizeText {
    param([double]$Bytes)
    if ($Bytes -ge 1MB) { return ('{0:N1} MB' -f ($Bytes / 1MB)) }
    if ($Bytes -ge 1KB) { return ('{0:N0} KB' -f ($Bytes / 1KB)) }
    return ('{0:N0} B' -f $Bytes)
}

# 求 Path 相对 Root 的路径（只用于显示，大小写不敏感）
function Get-RelativePath {
    param([string]$Root, [string]$Path)
    $prefix = $Root.TrimEnd('\') + '\'
    if ($Path.StartsWith($prefix, [System.StringComparison]::OrdinalIgnoreCase)) {
        return $Path.Substring($prefix.Length)
    }
    return $Path
}

# 写文本文件；WithBom 时加 UTF-8 BOM（记事本/Windows PowerShell 友好）
function Write-TextFile {
    param([string]$Path, [string[]]$Lines, [switch]$WithBom)
    $text = ($Lines -join "`r`n") + "`r`n"
    $enc = New-Object System.Text.UTF8Encoding -ArgumentList ([bool]$WithBom)
    [System.IO.File]::WriteAllText($Path, $text, $enc)
}

# 拷贝文本类脚本并规范 BOM：.bat 必须无 BOM，.ps1 建议带 BOM
# （Windows PowerShell 5.1 在中文系统上按 GBK 读无 BOM 的 .ps1，中文会被解坏）
function Copy-TextScript {
    param([string]$Source, [string]$Destination, [switch]$WithBom)
    $bytes = [System.IO.File]::ReadAllBytes($Source)
    if ($bytes.Length -ge 3 -and $bytes[0] -eq 0xEF -and $bytes[1] -eq 0xBB -and $bytes[2] -eq 0xBF) {
        if ($bytes.Length -gt 3) { $bytes = $bytes[3..($bytes.Length - 1)] } else { $bytes = @() }
    }
    $nonAscii = 0
    foreach ($b in $bytes) { if ($b -gt 0x7F) { $nonAscii++ } }
    if ($nonAscii -gt 0) {
        Write-Log ('  提示：' + (Split-Path -Leaf $Source) + ' 含非 ASCII 字符，个别代码页下会显示乱码') 'WARN'
    }
    $bytes = [byte[]]$bytes
    if ($WithBom) {
        $out = New-Object byte[] ($bytes.Length + 3)
        $out[0] = 0xEF; $out[1] = 0xBB; $out[2] = 0xBF
        [Array]::Copy($bytes, 0, $out, 3, $bytes.Length)
        $bytes = $out
    }
    [System.IO.File]::WriteAllBytes($Destination, $bytes)
}

# 读 PE 头里的机器类型：x64 / x86 / arm64 / arm（用来保证 DLL 位数和 exe 一致）
function Get-PeMachine {
    param([string]$Path)
    $fs = $null
    try {
        $fs = [System.IO.File]::Open($Path, [System.IO.FileMode]::Open,
                                     [System.IO.FileAccess]::Read, [System.IO.FileShare]::ReadWrite)
        $br = New-Object System.IO.BinaryReader($fs)
        # DOS 头 0x3C 处是 PE 头偏移；PE 头开头 4 字节是 "PE\0\0"
        $fs.Position = 0x3C
        $peOffset = $br.ReadInt32()
        if ($peOffset -le 0 -or $peOffset -gt ($fs.Length - 6)) { return 'unknown' }
        $fs.Position = $peOffset
        if ($br.ReadUInt32() -ne 0x00004550) { return 'unknown' }
        $machine = $br.ReadUInt16()
        switch ($machine) {
            0x8664 { return 'x64' }
            0x014C { return 'x86' }
            0xAA64 { return 'arm64' }
            0x01C4 { return 'arm' }
            default { return ('0x{0:X4}' -f $machine) }
        }
    } catch { return 'unknown' }
    finally { if ($fs) { $fs.Dispose() } }
}

# 把文件按 Latin1 读成字符串，用来在二进制里搜 "Qt5Core.dll" 这种导入名
# （Latin1 是单字节映射，搜索纯 ASCII 关键字不会漏也不会错位）
function Get-FileProbe {
    param([string]$Path)
    $bytes = [System.IO.File]::ReadAllBytes($Path)
    return [System.Text.Encoding]::GetEncoding(28591).GetString($bytes)
}

# 读 PE 导入表，返回它直接依赖的 DLL 名字。
# 这是本脚本自检的核心：不靠经验猜，直接问二进制「你需要谁」。
function Get-PeImports {
    param([string]$Path)
    $bytes = [System.IO.File]::ReadAllBytes($Path)
    if ($bytes.Length -lt 0x40) { return @() }
    $pe = [BitConverter]::ToInt32($bytes, 0x3C)
    if ($pe -le 0 -or ($pe + 24) -gt $bytes.Length) { return @() }
    if ([BitConverter]::ToUInt32($bytes, $pe) -ne 0x00004550) { return @() }

    $numSec  = [BitConverter]::ToUInt16($bytes, $pe + 6)
    $optSize = [BitConverter]::ToUInt16($bytes, $pe + 20)
    $opt     = $pe + 24
    $magic   = [BitConverter]::ToUInt16($bytes, $opt)
    # 可选头里数据目录的位置：PE32+ 是 +112，PE32 是 +96；导入表是第 2 项（+8）
    $ddOff   = if ($magic -eq 0x20B) { $opt + 112 } else { $opt + 96 }
    if (($ddOff + 8) -gt $bytes.Length) { return @() }
    $impRva  = [BitConverter]::ToUInt32($bytes, $ddOff + 8)
    if ($impRva -eq 0) { return @() }

    # 先收集节表，后面要把 RVA 换算成文件偏移
    $secOff = $opt + $optSize
    $secs = @()
    for ($i = 0; $i -lt $numSec; $i++) {
        $s = $secOff + $i * 40
        if (($s + 40) -gt $bytes.Length) { break }
        $secs += [pscustomobject]@{
            VA      = [BitConverter]::ToUInt32($bytes, $s + 12)
            VSize   = [BitConverter]::ToUInt32($bytes, $s + 8)
            RawSize = [BitConverter]::ToUInt32($bytes, $s + 16)
            RawPtr  = [BitConverter]::ToUInt32($bytes, $s + 20)
        }
    }
    function Convert-RvaToOff {
        param([uint32]$Rva)
        foreach ($s in $secs) {
            $size = [Math]::Max($s.VSize, $s.RawSize)
            if ($Rva -ge $s.VA -and $Rva -lt ($s.VA + $size)) { return [int]($s.RawPtr + ($Rva - $s.VA)) }
        }
        return -1
    }

    # 导入表每项 20 字节，Name 字段在 +12；读到最后一项（全 0）为止
    $names = @()
    $off = Convert-RvaToOff $impRva
    while ($off -gt 0 -and ($off + 20) -le $bytes.Length) {
        $nameRva = [BitConverter]::ToUInt32($bytes, $off + 12)
        if ($nameRva -eq 0) { break }
        $no = Convert-RvaToOff $nameRva
        if ($no -le 0 -or $no -ge $bytes.Length) { break }
        $sb = New-Object System.Text.StringBuilder
        while ($no -lt $bytes.Length -and $bytes[$no] -ne 0 -and $sb.Length -lt 260) {
            [void]$sb.Append([char]$bytes[$no]); $no++
        }
        if ($sb.Length -gt 0) { $names += $sb.ToString() }
        $off += 20
    }
    return $names
}

# 判断一个 PE 是用哪种工具链编的：MinGW（依赖 libstdc++/libgcc/libwinpthread）
# 还是 MSVC（依赖 msvcp140/vcruntime140）。
# 选 Qt 套件时必须和主程序一致：Qt 安装器里同一版本常有 mingw73_64 与 msvc2017_64
# 两套，装错了就会打包出「MinGW 程序 + MSVC 版 Qt」，目标机报缺 libwinpthread-1.dll。
function Get-ToolchainKind {
    param([string]$Path)
    $imports = @()
    try { $imports = @(Get-PeImports $Path) } catch { }
    foreach ($i in $imports) {
        if ($i -match '^(libstdc\+\+-6|libgcc_s_|libwinpthread-1)') { return 'mingw' }
    }
    foreach ($i in $imports) {
        if ($i -match '^(msvcp|vcruntime|ucrtbase|api-ms-win-crt)') { return 'msvc' }
    }
    return 'unknown'
}

# 在若干目录里按文件名递归找 DLL；位数必须和 exe 一致。
# （HP-Socket 同时提供 x86/x64 两份，拿错那位数目标机一启动就报缺 DLL）
function Find-DllFile {
    param([string]$Name, [string[]]$Dirs, [string]$Arch, [int]$Depth = 4)
    foreach ($d in $Dirs) {
        if ([string]::IsNullOrWhiteSpace($d)) { continue }
        if (-not (Test-Path -LiteralPath $d)) { continue }
        $hits = @(Get-ChildItem -LiteralPath $d -Filter $Name -File -Recurse -Depth $Depth -ErrorAction SilentlyContinue)
        foreach ($h in $hits) {
            if ([string]::IsNullOrWhiteSpace($Arch) -or $Arch -eq 'unknown' -or (Get-PeMachine $h.FullName) -eq $Arch) {
                return $h.FullName
            }
        }
    }
    return $null
}

# 调外部程序：返回退出码，同时把输出写进日志（Echo 时也打到控制台）。
# 必须临时把 ErrorActionPreference 调回 Continue：PowerShell 5.1 在 Stop 模式下
# 会把原生命令写到 stderr 的普通提示当成异常抛出。
function Invoke-Native {
    param([string]$FilePath, [string[]]$Arguments, [switch]$Echo)
    $prev = $ErrorActionPreference
    $ErrorActionPreference = 'Continue'
    $lines = @()
    try {
        $lines = @(& $FilePath @Arguments 2>&1 | ForEach-Object { [string]$_ })
        $code = $LASTEXITCODE
    } finally { $ErrorActionPreference = $prev }
    foreach ($l in $lines) {
        Add-LogText ('    | ' + $l)
        if ($Echo) { Write-Host ('  ' + $l) -ForegroundColor DarkGray }
    }
    return $code
}

# 找主程序：脚本目录里直接有 exe（便携用法）就用它；否则在工程里找 Qt 程序。
# 过滤掉测试/探针/安装程序，按「名字最像 → Release 优先 → 时间最新」排序。
function Find-MainExe {
    param([string]$Root, [string]$NameHint)

    $skipDirs  = @('.build', 'CMakeFiles', '.git', 'third_party', 'packaging', 'node_modules', 'dist')
    $skipNames = @('*_test', '*_tests', 'test_*', '*selftest*', '*_probe', 'probe*', 'smoke*', 'unins*', 'setup*', 'install*', 'crashpad*')
    $result = @()

    $all = @(Get-ChildItem -LiteralPath $Root -Filter '*.exe' -File -Recurse -Depth 5 -ErrorAction SilentlyContinue)
    foreach ($f in $all) {
        # 跳过构建中间目录与第三方目录
        $skip = $false
        foreach ($seg in ($f.FullName -split '\\')) {
            if ($skipDirs -contains $seg) { $skip = $true; break }
        }
        if ($skip) { continue }
        # 跳过测试程序、安装程序
        $isTest = $false
        foreach ($pat in $skipNames) { if ($f.BaseName -like $pat) { $isTest = $true; break } }
        if ($isTest) { continue }
        if ($f.Length -lt 300KB) { continue }        # 小工具/资源文件直接排除

        # 只留真正依赖 Qt 的程序（测试程序也依赖 Qt，所以上面还要按名字过滤）
        $probe = Get-FileProbe $f.FullName
        if ($probe -notmatch 'Qt[56]Cored?\.dll') { continue }

        $result += [pscustomobject]@{
            File      = $f
            IsDebug   = [bool]($probe -match 'Qt[56]Cored\.dll')
            Preferred = ($f.BaseName -ieq $NameHint)
        }
    }
    return $result
}

# 删除多余的历史日志，只保留最近 N 个
function Remove-OldLogs {
    param([string]$Dir, [int]$Keep)
    if ($Keep -lt 1) { return }
    $logs = @(Get-ChildItem -LiteralPath $Dir -Filter 'qtpack-*.log' -File -ErrorAction SilentlyContinue |
              Sort-Object LastWriteTime -Descending)
    if ($logs.Count -le $Keep) { return }
    $logs | Select-Object -Skip $Keep | ForEach-Object {
        try { Remove-Item -LiteralPath $_.FullName -Force -ErrorAction Stop } catch { }
    }
}

# 全量自检：遍历 dist 里每个 exe/dll，读它的导入表，
# 逐个确认依赖能在「dist 根目录 / 该 DLL 所在目录 / 系统目录」里找到。
# 这一步同时检查位数，避免 x86 DLL 混进 x64 包（只在运行时才炸）。
function Test-PackageDependencies {
    param([string]$Root, [string]$ExeArch)
    $systemDirs = @()
    if ($env:windir) {
        $systemDirs += (Join-Path $env:windir 'System32')
        $systemDirs += (Join-Path $env:windir 'SysWOW64')
    }
    $missing = New-Object System.Collections.Generic.List[string]
    $archBad = New-Object System.Collections.Generic.List[string]

    $binaries = @(Get-ChildItem -LiteralPath $Root -Recurse -File -ErrorAction SilentlyContinue |
                  Where-Object { $_.Extension -eq '.exe' -or $_.Extension -eq '.dll' })

    foreach ($bin in $binaries) {
        $rel = Get-RelativePath $Root $bin.FullName

        # 位数一致性：所有二进制都必须是 exe 的那一位数
        if ($ExeArch -ne 'unknown') {
            $machine = Get-PeMachine $bin.FullName
            if ($machine -ne 'unknown' -and -not $machine.StartsWith('0x') -and $machine -ne $ExeArch) {
                $archBad.Add(('{0}  ({1})' -f $rel, $machine))
            }
        }

        $deps = @()
        try { $deps = @(Get-PeImports $bin.FullName) } catch { }
        $binDir = Split-Path -Parent $bin.FullName
        foreach ($dep in $deps) {
            if ($dep -match '^(api-ms-|ext-ms-)') { continue }   # 系统 API 集转发 DLL，不参与判断
            $found = $false
            foreach ($d in (@($Root, $binDir) + $systemDirs)) {
                if (Test-Path -LiteralPath (Join-Path $d $dep)) { $found = $true; break }
            }
            if (-not $found) { $missing.Add(('{0}  ->  {1}' -f $rel, $dep)) }
        }
    }
    return [pscustomobject]@{
        Checked      = $binaries.Count
        Missing      = $missing
        ArchMismatch = $archBad
    }
}

# 冒烟测试失败时把常见 NTSTATUS 翻成人话，省得对着负数发呆
function Get-ExitCodeHint {
    param([int64]$Code)
    $hex = ('0x{0:X8}' -f ($Code -band 0xFFFFFFFF))
    switch ($hex) {
        '0xC0000135' { return ($hex + ' 缺少 DLL（DLL not found）') }
        '0xC000007B' { return ($hex + ' 映象无效（多半是 32 位 DLL 混进了 64 位包）') }
        '0xC0000142' { return ($hex + ' DLL 初始化失败') }
        '0xC0000005' { return ($hex + ' 访问冲突（崩溃）') }
        default { return ('退出码 ' + $Code + '（' + $hex + '）') }
    }
}

# 冒烟测试：在 dist 里跑 --selftest（起监听 + 客户端回环一帧）。
# exe 是 GUI 子系统，cmd 不会等它，所以必须用 Start-Process -Wait 拿退出码。
# 退出码 2 = 端口被占（自检里的 server.start 失败），换个端口重试即可。
function Invoke-SelfTest {
    param([string]$Exe, [int]$TimeoutSec = 60)
    $exeDir = Split-Path -Parent $Exe
    $lastCode = $null
    for ($attempt = 1; $attempt -le 3; $attempt++) {
        $port = 19200 + (Get-Random -Minimum 1 -Maximum 400)
        Write-Log ('  启动 --selftest（端口 ' + $port + '）……')
        $proc = $null
        try {
            $proc = Start-Process -FilePath $Exe -ArgumentList @('--selftest', [string]$port) `
                                  -WorkingDirectory $exeDir -PassThru -WindowStyle Hidden
        } catch {
            return [pscustomobject]@{ Ok = $false; Reason = ('启动失败：' + $_.Exception.Message); Code = $null }
        }
        if (-not $proc.WaitForExit($TimeoutSec * 1000)) {
            try { $proc.Kill() } catch { }
            return [pscustomobject]@{ Ok = $false; Reason = ('超过 ' + $TimeoutSec + ' 秒没退出（已终止）'); Code = $null }
        }
        $code = $proc.ExitCode
        $lastCode = $code
        if ($code -eq 0) { return [pscustomobject]@{ Ok = $true; Reason = ''; Code = 0 } }
        if ($code -eq 2) { continue }     # 端口被占用，换一个再试
        return [pscustomobject]@{ Ok = $false; Reason = (Get-ExitCodeHint $code); Code = $code }
    }
    return [pscustomobject]@{ Ok = $false; Reason = ('退出码 ' + $lastCode + '（3 个端口都被占用）'); Code = $lastCode }
}

# 压缩目录：用 .NET 的 ZipArchive 而不是 tar，原因是这里要指定压缩包里的根目录名
# （解压出来应该是 ant_ui-win-x64-<版本>\，而不是散一地）。中文文件名由 .NET 按 UTF-8 写入。
function New-ZipArchive {
    param([string]$SourceDir, [string]$ZipPath, [string]$RootName)
    # PowerShell 5.1 不会自动带出依赖程序集：ZipArchiveMode/CompressionLevel 在
    # System.IO.Compression 里，ZipFile/CreateEntryFromFile 在 .FileSystem 里，两个都要加载。
    Add-Type -AssemblyName System.IO.Compression -ErrorAction SilentlyContinue
    Add-Type -AssemblyName System.IO.Compression.FileSystem -ErrorAction Stop
    if (Test-Path -LiteralPath $ZipPath) { Remove-Item -LiteralPath $ZipPath -Force }
    $zip = [System.IO.Compression.ZipFile]::Open($ZipPath, [System.IO.Compression.ZipArchiveMode]::Create)
    try {
        $base = $SourceDir.TrimEnd('\') + '\'
        foreach ($f in @(Get-ChildItem -LiteralPath $SourceDir -Recurse -File)) {
            $rel = $f.FullName.Substring($base.Length).Replace('\', '/')
            $entryName = $rel
            if ($RootName) { $entryName = $RootName + '/' + $rel }
            [void][System.IO.Compression.ZipFileExtensions]::CreateEntryFromFile(
                $zip, $f.FullName, $entryName, [System.IO.Compression.CompressionLevel]::Optimal)
        }
    } finally { $zip.Dispose() }
}

# 查某个文件在清单里怎么写「用途」：先按相对路径查，再按文件名查，最后按目录猜
function Get-FilePurpose {
    param([string]$RelativePath)
    $key = $RelativePath.Replace('/', '\')
    if ($script:Purposes.ContainsKey($key)) { return $script:Purposes[$key] }
    $leaf = Split-Path -Leaf $key
    if ($script:Purposes.ContainsKey($leaf)) { return $script:Purposes[$leaf] }
    if ($key -like 'imageformats\*') { return '图片格式插件（导出 PNG/JPG/GIF/ICO）' }
    if ($key -like 'resources\*')    { return '工程资源（logo/图标，编译期打进 exe；现场替换）' }
    if ($key -like 'iconengines\*')  { return '图标引擎插件' }
    if ($key -like 'platforms\*')    { return 'Qt 平台插件' }
    if ($key -like 'styles\*')       { return 'Qt 控件风格插件' }
    if ($key -like 'bearer\*')       { return '网络承载插件' }
    if ($leaf -like 'Qt?*.dll')      { return 'Qt 运行时' }
    if ($leaf -like 'lib*.dll')      { return 'MinGW/GCC 运行时' }
    return '随包文件'
}

# ===========================================================================
# 主流程
# ===========================================================================
try { $Host.UI.RawUI.WindowTitle = 'Qt 一键打包 (QtPack)' } catch { }

$Here = Split-Path -Parent $env:QTPACK_SELF
if ([string]::IsNullOrWhiteSpace($Here)) { $Here = (Get-Location).Path }
# 本脚本位于 <工程根>\scripts\ 下：打包根目录取它的上一级。
# 若把脚本直接放在工程根，行为与旧版一致（根 = 脚本所在目录）。
elseif ((Split-Path -Leaf $Here) -eq 'scripts') { $Here = Split-Path -Parent $Here }
$Stamp   = Get-Date -Format 'yyyyMMdd-HHmmss'
$outDir  = Join-Path $Here $OutDirName
$packIncomplete = $false          # 自检发现缺文件 => 不压缩、退出码 2

# 日志：先建文件，再删旧日志（当前这个是最新的，不会被删）
# 开头写一个 UTF-8 BOM：记事本、Get-Content、VS Code 都会据此按 UTF-8 打开，
# 中文日志不会在中文系统上被当成 GBK 显示成乱码。
$script:LogPath = Join-Path $Here ('qtpack-{0}.log' -f $Stamp)
try { [System.IO.File]::WriteAllBytes($script:LogPath, [byte[]](0xEF, 0xBB, 0xBF)) } catch { $script:LogPath = $null }
Remove-OldLogs -Dir $Here -Keep $KeepLogCount

Write-Log '==========================================================' 'STEP'
Write-Log ' Qt 一键打包（QtPack）' 'STEP'
Write-Log '==========================================================' 'STEP'
Write-Log ('开始时间 ：' + (Get-Date -Format 'yyyy-MM-dd HH:mm:ss'))
Write-Log ('脚本目录 ：' + $Here)
Write-Log ('输出目录 ：' + $outDir)
Write-Log ('运行环境 ：PowerShell ' + $PSVersionTable.PSVersion.ToString())
Add-LogText ''
Add-LogText ('脚本：' + $env:QTPACK_SELF)
Add-LogText ('参数：ExePath=' + $ExePath + ' QtDir=' + $QtDir + ' MakeZip=' + $MakeZip + ' SelfTest=' + $RunSelfTest)

# ------------------------------------------------------------- 1. 找主程序 --
Write-Log ''
Write-Log '1/11 查找主程序……' 'STEP'

if (-not [string]::IsNullOrWhiteSpace($ExePath)) {
    # 手工指定了就只认它，找不到直接失败（比悄悄换成别的程序好排查）
    if (-not (Test-Path -LiteralPath $ExePath)) { Stop-Pack ('$ExePath 指向的文件不存在：' + $ExePath) }
    $exe = Get-Item -LiteralPath $ExePath
    Write-Log ('  使用指定的主程序：' + $exe.FullName)
} else {
    $candidates = @(Find-MainExe -Root $Here -NameHint $ExeNameHint)
    if ($candidates.Count -eq 0) {
        Stop-Pack ('在 ' + $Here + ' 下没找到依赖 Qt 的 .exe。请先编译，或把 $ExePath 写成主程序完整路径。')
    }
    # 排序：名字匹配最优先，其次 Release（非 Debug），最后按修改时间从新到旧
    $candidates = @($candidates | Sort-Object -Property @{ Expression = { $_.Preferred }; Descending = $true },
                                                        @{ Expression = { $_.IsDebug };   Descending = $false },
                                                        @{ Expression = { $_.File.LastWriteTime }; Descending = $true })
    if ($candidates.Count -gt 1) {
        Write-Log ('  找到 ' + $candidates.Count + ' 个候选程序，按「名字 → Release 优先 → 时间最新」排序：')
        $idx = 0
        foreach ($c in $candidates) {
            $idx++
            if ($idx -gt 8) { Write-Log ('    …… 其余 ' + ($candidates.Count - 8) + ' 个略') ; break }
            Write-Log ('    [{0}] {1}   {2}' -f $idx,
                       (Get-RelativePath $Here $c.File.FullName),
                       $c.File.LastWriteTime.ToString('MM-dd HH:mm'))
        }
    }
    $exe = $candidates[0].File
    Write-Log ('  选用：' + (Get-RelativePath $Here $exe.FullName)) 'OK'
    if ($candidates.Count -gt 1) {
        Write-Log ('  （不是这个？把它填到脚本顶部 $ExePath，或在资源管理器里直接运行 QtPack.bat 旁边那份）')
    }
}

# 判断 Debug / Qt 主版本 / 位数 —— 后面选 Qt 套件和校验都靠这三个值
$exeProbe  = Get-FileProbe $exe.FullName
$isDebug   = [bool]($exeProbe -match 'Qt[56]Cored\.dll')
$qtMajor   = if ($exeProbe -match 'Qt6Core') { 6 } else { 5 }
$exeArch   = Get-PeMachine $exe.FullName
$exeTool   = Get-ToolchainKind $exe.FullName
$buildKind = if ($isDebug) { 'Debug' } else { 'Release' }
$toolText  = switch ($exeTool) { 'mingw' { 'MinGW' } 'msvc' { 'MSVC' } default { '工具链未知' } }
Write-Log ('  程序：' + $exe.Name + '   Qt' + $qtMajor + ' / ' + $buildKind + ' / ' + $exeArch + ' / ' + $toolText) 'OK'
if ($exeArch -eq 'unknown') {
    Write-Log '  警告：读不出程序位数（可能不是标准 PE 文件），后面的位数校验会被跳过。' 'WARN'
}
Write-Log ('  大小：' + (Format-SizeText $exe.Length) + '，构建时间：' + $exe.LastWriteTime.ToString('yyyy-MM-dd HH:mm'))

# ------------------------------------------------------------- 2. 找 Qt 套件 --
Write-Log ''
Write-Log '2/11 查找 Qt 套件（windeployqt.exe）……' 'STEP'

# 候选 Qt bin 目录：$QtDir > QTDIR > PATH 里的 windeployqt/qmake > qmake -query > 常见安装位置
$qtRoots = New-Object System.Collections.Generic.List[string]
function Add-QtRoot {
    param([string]$Path)
    if ([string]::IsNullOrWhiteSpace($Path)) { return }
    $p = $Path.Trim().Trim('"').TrimEnd('\')
    if ([string]::IsNullOrWhiteSpace($p)) { return }
    $hasWd = Test-Path -LiteralPath (Join-Path $p 'windeployqt.exe')
    if ($hasWd -and -not $qtRoots.Contains($p)) { [void]$qtRoots.Add($p) }
}

Add-QtRoot $QtDir
Add-QtRoot $env:QTDIR
foreach ($name in @('windeployqt.exe', 'qmake.exe')) {
    $cmd = Get-Command $name -ErrorAction SilentlyContinue
    if ($cmd -and $cmd.Source) { Add-QtRoot (Split-Path -Parent $cmd.Source) }
}
$qmake = Get-Command 'qmake.exe' -ErrorAction SilentlyContinue
if ($qmake -and $qmake.Source) {
    try {
        $bins = (& $qmake.Source '-query' 'QT_INSTALL_BINS' 2>$null)
        if ($bins) { Add-QtRoot ([string]$bins).Trim() }
    } catch { }
}

# 常见安装位置：各盘符根下的 Qt*，以及 Program Files 下的 Qt
# （Qt 在线安装器默认放在 C:\Qt\<主版本>\<版本>\<套件>\，或 D:\Qt5 这类自定义目录）
$scanBase = New-Object System.Collections.Generic.List[string]
foreach ($drive in (Get-PSDrive -PSProvider FileSystem -ErrorAction SilentlyContinue)) {
    $rootPath = $drive.Root
    if (-not $rootPath) { continue }
    foreach ($fixed in @('Qt', 'Qt5', 'Qt6')) { [void]$scanBase.Add((Join-Path $rootPath $fixed)) }
    try {
        foreach ($d in (Get-ChildItem -LiteralPath $rootPath -Directory -Filter 'Qt*' -ErrorAction SilentlyContinue)) {
            [void]$scanBase.Add($d.FullName)
        }
    } catch { }
}
foreach ($pf in @($env:ProgramFiles, ${env:ProgramFiles(x86)})) {
    if ($pf) { [void]$scanBase.Add((Join-Path $pf 'Qt')) }
}

if ($qtRoots.Count -eq 0) {
    Write-Log '  开始扫描磁盘上的 Qt 安装（只找 windeployqt.exe）……'
    foreach ($base in ($scanBase | Select-Object -Unique)) {
        if (-not (Test-Path -LiteralPath $base)) { continue }
        Write-Log ('    扫描 ' + $base) 'DEBUG'
        $hits = @(Get-ChildItem -LiteralPath $base -Filter 'windeployqt.exe' -File -Recurse -Depth 6 -ErrorAction SilentlyContinue)
        foreach ($h in $hits) { Add-QtRoot (Split-Path -Parent $h.FullName) }
    }
}

if ($qtRoots.Count -eq 0) {
    Stop-Pack ('没找到 windeployqt.exe。请先安装 Qt（安装时勾选 MinGW 套件），' +
               '或把脚本顶部 $QtDir 改成你的 Qt 套件目录（含 bin\windeployqt.exe 的那一层）。')
}

# 选哪一套：显式指定的优先；否则按「Qt 主版本匹配 → 工具链匹配 → 版本从新到旧」排序。
# 为什么必须比工具链：同一版本常同时装 mingw73_64 与 msvc2017_64，两者版本号相同，
# 只看版本号会选错，结果就是「MinGW 程序 + MSVC 版 Qt」，目标机报缺 libwinpthread-1.dll。
$best = $null
foreach ($p in @($QtDir, $env:QTDIR)) {
    if ([string]::IsNullOrWhiteSpace($p)) { continue }
    $cand = $p.Trim().Trim('"').TrimEnd('\')
    if (Test-Path -LiteralPath (Join-Path $cand 'windeployqt.exe')) { $best = $cand; break }
}
if (-not $best) {
    $ranked = foreach ($dir in $qtRoots) {
        $coreName = $null
        $corePath = $null
        foreach ($cn in @('Qt6Core.dll', 'Qt5Core.dll')) {
            $cp = Join-Path $dir $cn
            if (Test-Path -LiteralPath $cp) { $coreName = $cn; $corePath = $cp; break }
        }
        $maj = 0
        $ver = [version]'0.0.0'
        $tool = 'unknown'
        if ($coreName) {
            $maj = if ($coreName -like 'Qt6*') { 6 } else { 5 }
            $tool = Get-ToolchainKind $corePath
            try {
                $fv = (Get-Item -LiteralPath $corePath).VersionInfo.FileVersion
                if ($fv) { $ver = [version](($fv -split '\s+')[0]) }
            } catch { }
        }
        # 任何一边工具链认不出来时不排除候选，交给下面的复核兜底
        $toolMatch = ($exeTool -eq 'unknown' -or $tool -eq 'unknown' -or $tool -eq $exeTool)
        [pscustomobject]@{
            Dir = $dir; Major = $maj; Version = $ver
            Match = ($maj -eq $qtMajor); Tool = $tool; ToolMatch = $toolMatch
        }
    }
    $bestObj = $ranked |
        Sort-Object -Property @{ Expression = 'Match'; Descending = $true },
                             @{ Expression = 'ToolMatch'; Descending = $true },
                             @{ Expression = 'Version'; Descending = $true } |
        Select-Object -First 1
    $best = $bestObj.Dir
}

$wtDir       = $best                                    # ...\mingw73_64\bin
$kitRoot     = Split-Path -Parent $wtDir                # ...\mingw73_64
$windeployqt = Join-Path $wtDir 'windeployqt.exe'

# 这套 Qt 自己是什么工具链编的
$kitTool = 'unknown'
foreach ($cn in @('Qt6Core.dll', 'Qt5Core.dll')) {
    $kitCore = Join-Path $wtDir $cn
    if (Test-Path -LiteralPath $kitCore) { $kitTool = Get-ToolchainKind $kitCore; break }
}
$kitToolText = switch ($kitTool) { 'mingw' { 'MinGW' } 'msvc' { 'MSVC' } default { '工具链未知' } }
Write-Log ('  Qt 套件：' + $kitRoot + '（' + $kitToolText + ' 构建）') 'OK'
Write-Log ('  windeployqt：' + $windeployqt)

# 位数必须一致：x64 的 exe 不能拿 x86 的 windeployqt 部署
$wtArch = Get-PeMachine $windeployqt
if ($exeArch -ne 'unknown' -and $wtArch -ne 'unknown' -and $exeArch -ne $wtArch) {
    Stop-Pack ('位数不匹配：' + $exe.Name + ' 是 ' + $exeArch + '，windeployqt 是 ' + $wtArch +
               '。请换用相同位数的 Qt 套件（x64 程序必须配 mingw73_64）。')
}
# Qt 主版本也要一致：Qt5 程序用 Qt6 的 windeployqt 会部署出错的运行库
$wtMajor = 0
if (Test-Path -LiteralPath (Join-Path $wtDir 'Qt6Core.dll')) { $wtMajor = 6 }
elseif (Test-Path -LiteralPath (Join-Path $wtDir 'Qt5Core.dll')) { $wtMajor = 5 }
if ($wtMajor -ne 0 -and $wtMajor -ne $qtMajor) {
    Stop-Pack ('Qt 主版本不匹配：程序是 Qt' + $qtMajor + '，选中的套件是 Qt' + $wtMajor +
               '。请在 $QtDir 里指定正确的套件目录。')
}
# 工具链也要一致：MinGW 程序配 MSVC 版 Qt，打包时看着正常，到目标机才炸
if ($exeTool -ne 'unknown' -and $kitTool -ne 'unknown' -and $exeTool -ne $kitTool) {
    Stop-Pack ('工具链不匹配：程序是 ' + $toolText + ' 构建，选中的 Qt 套件是 ' + $kitToolText +
               ' 构建。请把 $QtDir 指到对应套件（本工程应使用 mingw73_64），或设 QTPACK_QT 环境变量。')
}

# ------------------------------------------------------------- 3. 部署 Qt --
Write-Log ''
Write-Log '3/11 部署 Qt 运行库和插件……' 'STEP'

# 清空旧输出：dist 每次都是全新建，避免上一次的残留文件混进发布包
if (Test-Path -LiteralPath $outDir) {
    Write-Log ('  清理旧输出：' + $outDir)
    try {
        Remove-Item -LiteralPath $outDir -Recurse -Force -ErrorAction Stop
    } catch {
        Stop-Pack ('旧输出目录删不掉（程序可能还在运行，先关掉再试）：' + $outDir +
                   '  ' + $_.Exception.Message)
    }
}
New-Item -ItemType Directory -Path $outDir -Force | Out-Null

$wdArgs = @('--dir', $outDir)
$wdArgs += if ($isDebug) { '--debug' } else { '--release' }
$wdArgs += '--compiler-runtime'                      # MSVC 套件会带 VC 运行库；MinGW 下无副作用
if (-not $WithTranslations) { $wdArgs += '--no-translations' }
if (-not $KeepSoftwareOpenGL) { $wdArgs += '--no-opengl-sw' }   # 省 20MB，真机有显卡驱动时用不到
$wdArgs += $exe.FullName

Write-Log ('  windeployqt ' + ($wdArgs -join ' '))
$rc = Invoke-Native -FilePath $windeployqt -Arguments $wdArgs -Echo:$ShowWindeployqtOutput
if ($rc -ne 0) { Stop-Pack ('windeployqt 退出码 ' + $rc + '（输出见日志：' + $script:LogPath + '）') }

# windeployqt 只部署「依赖」，不拷 exe 本体，主程序要自己放进去
Copy-Item -LiteralPath $exe.FullName -Destination (Join-Path $outDir $exe.Name) -Force
Write-Log ('  放入主程序：' + $exe.Name) 'OK'
$deployed = @(Get-ChildItem -LiteralPath $outDir -Recurse -File)
Write-Log ('  windeployqt 部署了 ' + $deployed.Count + ' 个文件') 'OK'

# --------------------------------------------------- 4. 补 MinGW 运行时 -----
# 为什么必须单独做：windeployqt 只处理 Qt 自己的库，MinGW 的
# libstdc++-6 / libgcc_s_seh-1 / libwinpthread-1 不会自动拷，
# 而 Qt 的 DLL 恰恰依赖它们（少了目标机一启动就报「找不到 libstdc++-6.dll」）。
Write-Log ''
Write-Log '4/11 补齐 MinGW 运行时……' 'STEP'

$runtimeNames = @()
foreach ($pat in @('libgcc_s_*.dll', 'libstdc++-6.dll', 'libwinpthread-1.dll')) {
    $runtimeNames += @(Get-ChildItem -LiteralPath $wtDir -Filter $pat -File -ErrorAction SilentlyContinue |
                       ForEach-Object { $_.Name })
}
$runtimeNames = @($runtimeNames | Select-Object -Unique | Sort-Object)
$needRuntime = @($runtimeNames | Where-Object { -not (Test-Path -LiteralPath (Join-Path $outDir $_)) })

if ($runtimeNames.Count -eq 0) {
    Write-Log '  Qt 的 bin 目录里没有 MinGW 运行时（MSVC 套件就是这种情况），跳过。'
} elseif ($needRuntime.Count -eq 0) {
    Write-Log '  已随 Qt 部署，无需补。' 'OK'
} else {
    # 搜索顺序：Qt 的 bin（通常就有一份）-> Qt 安装根下的 Tools\mingw*_64\bin -> PATH
    $searchDirs = New-Object System.Collections.Generic.List[string]
    [void]$searchDirs.Add($wtDir)
    $dir = $wtDir
    for ($i = 0; $i -lt 4; $i++) {
        $dir = Split-Path -Parent $dir
        if ([string]::IsNullOrWhiteSpace($dir)) { break }
        $tools = Join-Path $dir 'Tools'      # Qt 在线安装器的布局：<Qt>\Tools\mingw730_64\bin
        if (Test-Path -LiteralPath $tools) {
            foreach ($t in (Get-ChildItem -LiteralPath $tools -Directory -Filter 'mingw*' -ErrorAction SilentlyContinue)) {
                $tb = Join-Path $t.FullName 'bin'
                if (Test-Path -LiteralPath $tb) { [void]$searchDirs.Add($tb) }
            }
        }
    }
    foreach ($p in ($env:PATH -split ';')) { if (-not [string]::IsNullOrWhiteSpace($p)) { [void]$searchDirs.Add($p.TrimEnd('\')) } }

    foreach ($name in $needRuntime) {
        $found = $false
        foreach ($dir2 in $searchDirs) {
            $src = Join-Path $dir2 $name
            if (-not (Test-Path -LiteralPath $src)) { continue }
            # 位数筛一下：32 位 MinGW 的 DLL 混进 x64 包会直接启动失败
            $m = Get-PeMachine $src
            if ($exeArch -ne 'unknown' -and $m -ne 'unknown' -and $m -ne $exeArch) { continue }
            Copy-Item -LiteralPath $src -Destination (Join-Path $outDir $name) -Force
            Write-Log ('  ' + $name) 'OK'
            $found = $true
            break
        }
        if (-not $found) { Write-Log ('  缺 ' + $name + '：所有搜索目录里都没有，目标机可能起不来') 'WARN' }
    }
}

# ------------------------------------------- 5. 补第三方 DLL（HP-Socket 等） --
Write-Log ''
Write-Log '5/11 收集第三方 DLL……' 'STEP'

$exeDir = Split-Path -Parent $exe.FullName
$dllSources = New-Object System.Collections.Generic.List[string]
[void]$dllSources.Add($exeDir)                                   # exe 同目录（构建时 QMAKE_POST_LINK 会拷 HPSocket4C.dll）
[void]$dllSources.Add($Here)                                     # 脚本目录（便携用法：exe 和 DLL 都在这里）
[void]$dllSources.Add((Join-Path $Here 'ant_ui\third_party\hp-socket\bin'))
[void]$dllSources.Add((Join-Path $Here 'third_party\hp-socket\bin'))
foreach ($d in $ExtraDllDirs) { if (-not [string]::IsNullOrWhiteSpace($d)) { [void]$dllSources.Add($d) } }

$copiedDll = 0
$skippedDll = @()
foreach ($src in $dllSources) {
    if (-not (Test-Path -LiteralPath $src)) { continue }
    foreach ($d in @(Get-ChildItem -LiteralPath $src -Filter '*.dll' -File -ErrorAction SilentlyContinue)) {
        if ($d.Name -match '^(Qt[56][A-Za-z]*|libEGL|libGLESv2|opengl32sw|D3Dcompiler_47)\.dll$') { continue }  # Qt 的 DLL 归 windeployqt 管
        $dest = Join-Path $outDir $d.Name
        if (Test-Path -LiteralPath $dest) { continue }
        # 位数不对就别拷（HP-Socket 的 x86/x64 文件夹经常被一起拷来拷去）
        $m = Get-PeMachine $d.FullName
        if ($exeArch -ne 'unknown' -and $m -ne 'unknown' -and $m -ne $exeArch) {
            $skippedDll += ('{0}（{1}，与程序的 {2} 不符）' -f $d.Name, $m, $exeArch)
            continue
        }
        Copy-Item -LiteralPath $d.FullName -Destination $dest -Force
        $copiedDll++
        Write-Log ('  ' + $d.Name + '   <- ' + $src) 'OK'
    }
}
if ($copiedDll -eq 0) { Write-Log '  没有额外的第三方 DLL。' }
if ($skippedDll.Count -gt 0) {
    Write-Log ('  跳过位数不符的 DLL：') 'WARN'
    foreach ($s in $skippedDll) { Write-Log ('    ' + $s) 'WARN' }
}

# 5b. 按导入表补漏：exe 还依赖、但 dist 里没有的 DLL，在工程里找同名的补上。
#     （典型场景：换了第三方库、构建脚本没把 DLL 拷到 exe 旁边）
$exeImports = @()
try { $exeImports = @(Get-PeImports $exe.FullName) } catch { }
$systemDirs = @()
if ($env:windir) {
    $systemDirs += (Join-Path $env:windir 'System32')
    $systemDirs += (Join-Path $env:windir 'SysWOW64')
}
$needDeps = @()
foreach ($imp in $exeImports) {
    if ($imp -match '^(api-ms-|ext-ms-)') { continue }
    if (Test-Path -LiteralPath (Join-Path $outDir $imp)) { continue }
    if (Test-Path -LiteralPath (Join-Path $exeDir $imp)) { continue }
    $sysFound = $false
    foreach ($sd in $systemDirs) { if (Test-Path -LiteralPath (Join-Path $sd $imp)) { $sysFound = $true; break } }
    if ($sysFound) { continue }
    $needDeps += $imp
}
if ($needDeps.Count -gt 0) {
    Write-Log ('  程序还依赖 ' + $needDeps.Count + ' 个没在 dist 里的 DLL，试着在工程里找……') 'WARN'
    $rescueDirs = @($Here) + @($ExtraDllDirs)
    foreach ($n in $needDeps) {
        $hit = Find-DllFile -Name $n -Dirs $rescueDirs -Arch $exeArch -Depth 5
        if (-not $hit) {
            $cmdDll = Get-Command $n -ErrorAction SilentlyContinue
            if ($cmdDll -and $cmdDll.Source) { $hit = $cmdDll.Source }
        }
        if ($hit) {
            Copy-Item -LiteralPath $hit -Destination (Join-Path $outDir $n) -Force
            Write-Log ('  补上：' + $n + '   (' + (Get-RelativePath $Here $hit) + ')') 'OK'
        }
    }
}

# --------------------------------------------------- 6. 随包文件（配置等） ---
Write-Log ''
Write-Log '6/11 收集随包文件……' 'STEP'

$copiedExtras = @()
# 6a. 配置文件：程序按「exe 目录 → 当前目录 → 用户目录」找 ant_ui.json，
#     所以发布包里必须放在 exe 旁边，否则现场打开就是内置默认值（监听 0.0.0.0:9201 等）。
$projectDir = $null      # 找到 ant_ui.json / ant_ui.qrc 的工程目录，后面找 resources\ 用
foreach ($name in $ConfigFiles) {
    $src = $null
    $probeDirs = @($exeDir, (Split-Path -Parent $exeDir), (Split-Path -Parent (Split-Path -Parent $exeDir)), $Here)
    foreach ($pd in $probeDirs) {
        if ([string]::IsNullOrWhiteSpace($pd)) { continue }
        $candidate = Join-Path $pd $name
        if (Test-Path -LiteralPath $candidate) { $src = $candidate; break }
    }
    if ($src) {
        Copy-Item -LiteralPath $src -Destination (Join-Path $outDir $name) -Force
        $copiedExtras += $name
        $projectDir = Split-Path -Parent $src
        Write-Log ('  ' + $name + '   <- ' + (Get-RelativePath $Here $src)) 'OK'
    } else {
        Write-Log ('  没找到 ' + $name + '，目标机将使用内置默认配置（通常要手工放一份进去）') 'WARN'
    }
}

# 6a-2. 工程资源：resources\ 文件夹 + ant_ui.qrc
#   这两样不影响启动（图标是编进 exe 的 qrc 资源），随包带是为了现场替换 logo/图标、
#   以及让现场能对上「这份包用的是哪套资源」。
#   qrc 里的路径是相对它自己写的（<file>resources/logo.png</file>），
#   所以以 qrc 所在目录为工程目录，只认它旁边的 resources\，不去别处乱找同名目录。
if ($CopyResources -or $CopyQrc) {
    $qrcPath = $null
    $qrcProbe = New-Object System.Collections.Generic.List[string]
    foreach ($pd in @($projectDir, (Join-Path $Here 'ant_ui'), $Here, $exeDir, (Split-Path -Parent $exeDir))) {
        if ([string]::IsNullOrWhiteSpace($pd)) { continue }
        if (-not $qrcProbe.Contains($pd)) { [void]$qrcProbe.Add($pd) }
    }
    foreach ($pd in $qrcProbe) {
        $candidate = Join-Path $pd $QrcFile
        if (Test-Path -LiteralPath $candidate) { $qrcPath = $candidate; break }
    }

    if (-not $qrcPath) {
        Write-Log ('  没找到 ' + $QrcFile + '（及它旁边的 ' + $ResourceDirName + '\），跳过资源文件。') 'WARN'
    } else {
        $assetDir = Split-Path -Parent $qrcPath
        if ($CopyQrc) {
            Copy-Item -LiteralPath $qrcPath -Destination (Join-Path $outDir $QrcFile) -Force
            $copiedExtras += $QrcFile
            Write-Log ('  ' + $QrcFile + '   <- ' + (Get-RelativePath $Here $qrcPath)) 'OK'
        }
        if ($CopyResources) {
            $resSrc = Join-Path $assetDir $ResourceDirName
            if (Test-Path -LiteralPath $resSrc) {
                $resDst = Join-Path $outDir $ResourceDirName
                if (Test-Path -LiteralPath $resDst) { Remove-Item -LiteralPath $resDst -Recurse -Force }
                Copy-Item -LiteralPath $resSrc -Destination $resDst -Recurse -Force
                $resCount = @(Get-ChildItem -LiteralPath $resDst -Recurse -File).Count
                $copiedExtras += ($ResourceDirName + '\')
                Write-Log ('  ' + $ResourceDirName + '\  （' + $resCount + ' 个文件）   <- ' + (Get-RelativePath $Here $resSrc)) 'OK'
            } else {
                Write-Log ('  ' + $QrcFile + ' 旁边没有 ' + $ResourceDirName + '\ 目录，跳过。') 'WARN'
            }
        }
    }
}

# 6b. 一键安装脚本：随包提供，现场双击即可（默认装到 %LOCALAPPDATA%\ant_ui）
if ($CopyInstallers) {
    $pkgDirs = @((Join-Path $Here 'ant_ui\packaging\windows'), (Join-Path $Here 'packaging\windows'))
    $batSrc = $null
    $ps1Src = $null
    foreach ($pd in $pkgDirs) {
        if (-not (Test-Path -LiteralPath $pd)) { continue }
        if (-not $batSrc -and (Test-Path -LiteralPath (Join-Path $pd 'install_ant_ui.bat'))) { $batSrc = Join-Path $pd 'install_ant_ui.bat' }
        if (-not $ps1Src -and (Test-Path -LiteralPath (Join-Path $pd 'install_ant_ui.ps1'))) { $ps1Src = Join-Path $pd 'install_ant_ui.ps1' }
    }
    if ($batSrc) {
        # .bat 必须无 BOM：cmd 会把 BOM 当成命令的一部分
        Copy-TextScript -Source $batSrc -Destination (Join-Path $outDir 'install_ant_ui.bat')
        $copiedExtras += 'install_ant_ui.bat'
        Write-Log '  install_ant_ui.bat' 'OK'
    }
    if ($ps1Src) {
        # .ps1 补 BOM：中文系统上 Windows PowerShell 5.1 按 GBK 读无 BOM 文件会解析失败
        Copy-TextScript -Source $ps1Src -Destination (Join-Path $outDir 'install_ant_ui.ps1') -WithBom
        $copiedExtras += 'install_ant_ui.ps1'
        Write-Log '  install_ant_ui.ps1' 'OK'
    }
    if (-not $batSrc -and -not $ps1Src) { Write-Log '  没找到一键安装脚本（ant_ui\packaging\windows），跳过。' 'WARN' }
}

# 6c. 现场链路诊断脚本（只读，输出 link_report.txt），随包带着省事
foreach ($lc in @((Join-Path $Here 'ant_ui\tools\link_check.ps1'), (Join-Path $Here 'tools\link_check.ps1'))) {
    if (Test-Path -LiteralPath $lc) {
        Copy-TextScript -Source $lc -Destination (Join-Path $outDir 'link_check.ps1')
        $copiedExtras += 'link_check.ps1'
        Write-Log '  link_check.ps1' 'OK'
        break
    }
}

# 6d. 用户额外指定的文件/目录（相对本脚本或 exe 目录）
foreach ($extra in $ExtraFiles) {
    if ([string]::IsNullOrWhiteSpace($extra)) { continue }
    $src = $extra
    if (-not [System.IO.Path]::IsPathRooted($src)) {
        foreach ($base in @($Here, $exeDir)) {
            $tryPath = Join-Path $base $src
            if (Test-Path -LiteralPath $tryPath) { $src = $tryPath; break }
        }
    }
    if (-not (Test-Path -LiteralPath $src)) { Write-Log ('  额外文件不存在，跳过：' + $extra) 'WARN'; continue }
    $dest = Join-Path $outDir (Split-Path -Leaf $src)
    if (Test-Path -LiteralPath $src -PathType Container) {
        Copy-Item -LiteralPath $src -Destination $dest -Recurse -Force
    } else {
        Copy-Item -LiteralPath $src -Destination $dest -Force
    }
    Write-Log ('  ' + (Split-Path -Leaf $src)) 'OK'
}

# ------------------------------------------------------------- 7. 自检 ------
Write-Log ''
Write-Log '7/11 自检（必需文件 / 导入表 / 位数）……' 'STEP'
$problems = New-Object System.Collections.Generic.List[string]

# 7a. 关键文件清单：这几样缺了，目标机一定起不来或功能异常
#     Qt 的 Gui/Widgets/Network 等没有逐一列出——下面的导入表扫描会把它们全查出来。
$coreName = if ($isDebug) { 'Qt' + $qtMajor + 'Cored.dll' } else { 'Qt' + $qtMajor + 'Core.dll' }
$mustHave = @()
$mustHave += [pscustomobject]@{ File = $exe.Name;                Desc = '主程序本体' }
if ($exeImports -contains 'HPSocket4C.dll') {
    $mustHave += [pscustomobject]@{ File = 'HPSocket4C.dll';      Desc = 'TCP 协议栈（程序直接导入）' }
}
$mustHave += [pscustomobject]@{ File = $coreName;                Desc = 'Qt 运行时（核心）' }
foreach ($n in $runtimeNames) {
    $mustHave += [pscustomobject]@{ File = $n;                   Desc = 'MinGW 运行时（Qt 的 DLL 依赖）' }
}
$mustHave += [pscustomobject]@{ File = 'platforms\qwindows.dll'; Desc = 'Qt 平台插件（缺了窗口都出不来）' }

foreach ($m in $mustHave) {
    if (-not (Test-Path -LiteralPath (Join-Path $outDir $m.File))) {
        $problems.Add('缺 ' + $m.File + '  —— ' + $m.Desc)
        Write-Log ('  缺 ' + $m.File + '  —— ' + $m.Desc) 'ERR'
    }
}
if ($problems.Count -eq 0) { Write-Log ('  关键文件齐全（' + $mustHave.Count + ' 项）') 'OK' }

# 7b. 全量导入表扫描：dist 里每个 exe/dll 的依赖都要能找到，位数也要一致
$scan = Test-PackageDependencies -Root $outDir -ExeArch $exeArch
Write-Log ('  扫描了 ' + $scan.Checked + ' 个二进制文件的导入表')
if ($scan.ArchMismatch.Count -gt 0) {
    foreach ($a in $scan.ArchMismatch) { $problems.Add('位数不符：' + $a) }
    Write-Log ('  位数不符：') 'ERR'
    foreach ($a in $scan.ArchMismatch) { Write-Log ('    ' + $a) 'ERR' }
}
if ($scan.Missing.Count -gt 0) {
    Write-Log ('  有 ' + $scan.Missing.Count + ' 个依赖找不到：') 'ERR'
    foreach ($x in $scan.Missing) {
        Write-Log ('    ' + $x) 'ERR'
        $problems.Add('缺依赖：' + $x)
    }
}
if ($scan.Missing.Count -eq 0 -and $scan.ArchMismatch.Count -eq 0) {
    Write-Log '  所有依赖都能解析，位数一致。' 'OK'
}

# 7c. Qt 版本一致性：dist 里的 Qt5Core 必须就是这套 Qt 里的那份，
#     混入别的 Qt 版本时程序常常表现为「启动时缺符号」。
foreach ($cn in @('Qt5Core.dll', 'Qt6Core.dll')) {
    $deployedCore = Join-Path $outDir $cn
    $kitCore = Join-Path $wtDir $cn
    if ((Test-Path -LiteralPath $deployedCore) -and (Test-Path -LiteralPath $kitCore)) {
        $v1 = (Get-Item -LiteralPath $deployedCore).VersionInfo.FileVersion
        $v2 = (Get-Item -LiteralPath $kitCore).VersionInfo.FileVersion
        if ($v1 -ne $v2) {
            Write-Log ('  Qt 版本不一致：dist 里 ' + $cn + ' = ' + $v1 + '，套件里 = ' + $v2) 'WARN'
            $problems.Add('Qt 版本不一致：' + $cn)
        }
    }
}

# 7d. 配置文件提醒（不影响启动，只影响现场参数）
if ($ConfigFiles.Count -gt 0) {
    if (-not (Test-Path -LiteralPath (Join-Path $outDir $ConfigFiles[0]))) {
        Write-Log ('  注意：dist 里没有 ' + $ConfigFiles[0] + '，目标机将使用内置默认值。') 'WARN'
    }
}

if ($problems.Count -gt 0) { $packIncomplete = $true }

# ------------------------------------------------------- 8. 冒烟测试 --------
if ($RunSelfTest) {
    Write-Log ''
    Write-Log '8/11 冒烟测试（--selftest，协议回环，不开窗口）……' 'STEP'
    $testExe = Join-Path $outDir $exe.Name
    $result = Invoke-SelfTest -Exe $testExe -TimeoutSec 60
    if ($result.Ok) {
        Write-Log '  自检通过：协议栈在本包内可正常收发。' 'OK'
    } else {
        Write-Log ('  自检失败：' + $result.Reason) 'WARN'
        Write-Log '  常见原因：缺 DLL（看第 7 步）、防火墙拦了本机回环、或程序不是 ant_ui。' 'WARN'
        Write-Log '  包本身仍会保留在 dist，先手工双击 exe 看看报什么错。' 'WARN'
    }
} else {
    Write-Log ''
    Write-Log '8/11 冒烟测试已跳过（$RunSelfTest=$false 或 QTPACK_NO_TEST=1）' 'STEP'
}

# ------------------------------------------------- 9. 清单与说明 ------------
Write-Log ''
Write-Log '9/11 生成 文件清单.txt / README-Windows.txt……' 'STEP'

# 版本号：没填就用当天日期（与 tools/package_windows.sh 的默认一致）
if ([string]::IsNullOrWhiteSpace($Version)) { $Version = Get-Date -Format 'yyyyMMdd' }
$Version = $Version.Trim()
$archLabel = if ($exeArch -eq 'unknown') { 'win' } else { 'win-' + $exeArch }
$zipRootName = ('{0}-{1}-{2}' -f $exe.BaseName, $archLabel, $Version)

# ---- 文件清单.txt ----
$allFiles = @(Get-ChildItem -LiteralPath $outDir -Recurse -File | Sort-Object FullName)
$relFiles = @($allFiles | ForEach-Object { Get-RelativePath $outDir $_.FullName })

# 「必须转移」= 主程序 + 它导入表里直接点名、且确实在包里的 DLL + Qt 的 DLL 所依赖的
# MinGW 运行时 + 平台插件。其余（SVG/ANGLE/图标插件/安装脚本…）算「建议」。
$mustList = New-Object System.Collections.Generic.List[string]
if ($relFiles -contains $exe.Name) { $mustList.Add($exe.Name) }
foreach ($imp in $exeImports) {
    if (($relFiles -contains $imp) -and -not $mustList.Contains($imp)) { $mustList.Add($imp) }
}
foreach ($n in @('libstdc++-6.dll', 'libgcc_s_seh-1.dll', 'libgcc_s_dw2-1.dll')) {
    if (($relFiles -contains $n) -and -not $mustList.Contains($n)) { $mustList.Add($n) }
}
if (($relFiles -contains 'platforms\qwindows.dll') -and -not $mustList.Contains('platforms\qwindows.dll')) {
    $mustList.Add('platforms\qwindows.dll')
}

$manifest = New-Object System.Collections.Generic.List[string]
$manifest.Add('ant_ui Windows x64 发布包')
$manifest.Add('版本      ：' + $Version)
$manifest.Add('生成时间  ：' + (Get-Date -Format 'yyyy-MM-dd HH:mm:ss'))
$manifest.Add('主程序    ：' + $exe.FullName)
$manifest.Add('Qt 套件   ：' + $kitRoot)
$manifest.Add('打包脚本  ：QtPack.bat')
$manifest.Add('')
$manifest.Add('【必须转移】—— 少一个都起不来或功能缺失')
$manifest.Add(('  {0,-40}{1,-12}{2}' -f '文件', '大小', '用途'))
$manifest.Add('  ' + ('-' * 88))
foreach ($r in $mustList) {
    $fi = Get-Item -LiteralPath (Join-Path $outDir $r)
    $manifest.Add(('  {0,-40}{1,-12}{2}' -f $r, (Format-SizeText $fi.Length), (Get-FilePurpose $r)))
}
$manifest.Add('')
$manifest.Add('【建议转移】—— 少了不影响启动，但对应功能不可用')
foreach ($r in $relFiles) {
    if ($mustList -contains $r) { continue }
    if ($r -like ($ResourceDirName + '\*')) { continue }   # 资源文件夹里几十个小图标，下面汇总成一行
    $fi = Get-Item -LiteralPath (Join-Path $outDir $r)
    $manifest.Add(('  {0,-40}{1,-12}{2}' -f $r, (Format-SizeText $fi.Length), (Get-FilePurpose $r)))
}
# resources\ 汇总成一行（逐个列会有三四十行，交接时反而看不清重点）
$resRel = @($relFiles | Where-Object { $_ -like ($ResourceDirName + '\*') })
if ($resRel.Count -gt 0) {
    $resTotal = 0
    foreach ($r in $resRel) { $resTotal += (Get-Item -LiteralPath (Join-Path $outDir $r)).Length }
    $manifest.Add(('  {0,-40}{1,-12}{2}' -f ($ResourceDirName + '\ （' + $resRel.Count + ' 个文件）'),
                    (Format-SizeText $resTotal),
                    '工程资源：logo/图标原件（编译期打进 exe，现场替换用）'))
}
# 这两个文件本身是本次打包生成的，$relFiles 里还没有它们，单独列出来
$manifest.Add(('  {0,-40}{1,-12}{2}' -f '文件清单.txt', '(本文件)', '需要转移哪些文件、每个文件干什么'))
$manifest.Add(('  {0,-40}{1,-12}{2}' -f 'README-Windows.txt', '-', '现场三步上手 + 排障'))
$manifest.Add('')
$manifest.Add('【不需要转移】')
$manifest.Add('  models\*.STL   车体模型：现场用「车体文件 → 导入 → 模型」选择，生产环境由 GlobalParam.yaml 指向')
$manifest.Add('  地图数据(JSON) 现场资产：用「车体文件 → 导入 → 地图」从车体取，或本地选目录')
$manifest.Add('')
$manifest.Add('【Windows 端不需要安装】')
$manifest.Add('  Qt 运行库安装包、Visual C++ Redistributable、MinGW 运行时安装包')
$manifest.Add('  —— 上面的 DLL 已随包提供（Qt ' + $qtMajor + '，' + $toolText + ' 构建）')
$manifest.Add('')
$totalBytes = (($allFiles | Measure-Object -Property Length -Sum).Sum)
$manifest.Add(('合计（不含本文件与 README-Windows.txt）：{0} 个文件，{1}' -f $allFiles.Count, (Format-SizeText $totalBytes)))
Write-TextFile -Path (Join-Path $outDir '文件清单.txt') -Lines $manifest -WithBom
Write-Log '  文件清单.txt' 'OK'

# ---- README-Windows.txt ----
$readme = New-Object System.Collections.Generic.List[string]
$readme.Add(('ant_ui（Windows x64，版本 ' + $Version + '）'))
$readme.Add('')
$readme.Add('1) 解压整个文件夹（不要只复制 exe）')
$readme.Add('2) 双击 install_ant_ui.bat（推荐）—— 默认装到 %LOCALAPPDATA%\ant_ui 并建桌面快捷方式')
$readme.Add('   或：install_ant_ui.bat /portable   只在当前目录生成启动脚本（U 盘直跑）')
$readme.Add('   也可用 PowerShell：powershell -ExecutionPolicy Bypass -File .\install_ant_ui.ps1')
$readme.Add('3) 启动后：文件 → 打开地图目录（选含 nodes.json 的文件夹）')
$readme.Add('           连接 → 连接车体...（默认 192.168.1.100:9100）')
$readme.Add('')
$readme.Add('要求：Windows 10/11 x64 + OpenGL 3.3（近十年显卡驱动都满足）')
$readme.Add('      没有 OpenGL 3.3 时窗口内显示降级提示，协议与地图数据功能不受影响')
$readme.Add('')
$readme.Add('现场配置：ant_ui.json 与 ant_ui.exe 放在同一目录，改协议/显示/话题都只改它。')
$readme.Add('资源原件：resources\ 与 ant_ui.qrc 只是资源来源（logo/图标已编进 exe），')
$readme.Add('          运行不需要它们；现场要换图标就改这两样并重新编译。')
$readme.Add('')
$readme.Add('排障：')
$readme.Add('  · 双击闪退 → 在该目录执行  ant_ui.exe --selftest  看协议栈是否正常')
$readme.Add('  · 报 cannot load platform plugin → platforms\qwindows.dll 没解压出来')
$readme.Add('  · 报缺 Qt5*.dll / libstdc++-6.dll → 只复制了 exe，请复制整个目录')
$readme.Add('  · install_ant_ui.ps1 报「意外的标记」→ 脚本编码被改坏，改用 install_ant_ui.bat')
$readme.Add('  · 链路不稳定 / ping 车体 100–300ms → 改 ant_ui.json 的 protocol 段，并跑 link_check.ps1')
Write-TextFile -Path (Join-Path $outDir 'README-Windows.txt') -Lines $readme -WithBom
Write-Log '  README-Windows.txt' 'OK'

# ----------------------------------------------------------- 10. 压缩 ------
$zipPath = $null
$zipHash = $null
Write-Log ''
if ($MakeZip) {
    Write-Log '10/11 生成发布包……' 'STEP'

    if ($packIncomplete -and $env:QTPACK_ZIP_ANYWAY -ne '1') {
        Write-Log '  自检发现缺文件，跳过压缩（补齐后重跑；确需强行压缩：set QTPACK_ZIP_ANYWAY=1）' 'WARN'
    } else {
        $zipPath = Join-Path $Here ($zipRootName + '.zip')
        Write-Log ('  压缩：' + (Split-Path -Leaf $zipPath) + '（包内根目录 ' + $zipRootName + '\）')
        try {
            New-ZipArchive -SourceDir $outDir -ZipPath $zipPath -RootName $zipRootName
        } catch {
            Write-Log ('  压缩失败：' + $_.Exception.Message) 'WARN'
            $zipPath = $null
        }
        if ($zipPath -and (Test-Path -LiteralPath $zipPath)) {
            # 校验一下压缩包本身能打开、条目数对得上
            # （注意：这里要重新数一遍 dist —— 清单和 README 是在第 9 步之后才写进去的）
            try {
                Add-Type -AssemblyName System.IO.Compression -ErrorAction SilentlyContinue
                Add-Type -AssemblyName System.IO.Compression.FileSystem -ErrorAction SilentlyContinue
                $z = [System.IO.Compression.ZipFile]::OpenRead($zipPath)
                $entryCount = $z.Entries.Count
                $z.Dispose()
                $nowCount = @(Get-ChildItem -LiteralPath $outDir -Recurse -File).Count
                if ($entryCount -ne $nowCount) {
                    Write-Log ('  压缩包条目数 ' + $entryCount + ' 与 dist 文件数 ' + $nowCount + ' 不一致') 'WARN'
                } else {
                    Write-Log ('  压缩完成：' + $entryCount + ' 个条目，' + (Format-SizeText (Get-Item -LiteralPath $zipPath).Length)) 'OK'
                }
            } catch {
                Write-Log ('  压缩包无法打开：' + $_.Exception.Message) 'WARN'
                $zipPath = $null
            }
        }

        # sha256：与 .zip 放在一起，现场用 Get-FileHash 比对
        if ($zipPath -and $MakeSha256) {
            try {
                $zipHash = (Get-FileHash -LiteralPath $zipPath -Algorithm SHA256).Hash.ToLower()
                $shaPath = $zipPath + '.sha256'
                $shaLine = ('{0}  {1}' -f $zipHash, (Split-Path -Leaf $zipPath))
                [System.IO.File]::WriteAllText($shaPath, $shaLine + "`r`n", $script:Utf8NoBom)
                Write-Log ('  SHA-256：' + $zipHash) 'OK'
            } catch {
                Write-Log ('  生成 sha256 失败：' + $_.Exception.Message) 'WARN'
            }
        }
    }
} else {
    Write-Log '10/11 已跳过压缩（$MakeZip=$false 或 QTPACK_NO_ZIP=1）' 'STEP'
}

# ----------------------------------------------------------- 11. 汇总 ------
$finalFiles = @(Get-ChildItem -LiteralPath $outDir -Recurse -File -ErrorAction SilentlyContinue)
$finalBytes = 0
if ($finalFiles.Count -gt 0) { $finalBytes = (($finalFiles | Measure-Object -Property Length -Sum).Sum) }
$elapsed = (Get-Date) - $script:StartTime

Write-Log ''
Write-Log '11/11 汇总' 'STEP'
Write-Log '================= 完成 =================' 'OK'
Write-Log ('输出目录：' + $outDir)
Write-Log ('文件数  ：' + $finalFiles.Count + '   大小：' + (Format-SizeText $finalBytes))
if ($zipPath) { Write-Log ('发布包  ：' + (Split-Path -Leaf $zipPath) + '   ' + (Format-SizeText (Get-Item -LiteralPath $zipPath).Length)) }
if ($zipHash) { Write-Log ('SHA-256 ：' + $zipHash) }
Write-Log ('耗时    ：' + ('{0:N1} 秒' -f $elapsed.TotalSeconds))
Write-Log ('日志    ：' + $script:LogPath)
Write-Log ''
if ($packIncomplete) {
    Write-Log '注意：这个包不完整（见上面的缺文件/缺依赖），拷到目标机会起不来。' 'ERR'
} else {
    Write-Log '下一步：' 'OK'
    Write-Log '  1. 把 dist 整个目录（或 zip）拷到目标机；'
    Write-Log '  2. 解压后双击 install_ant_ui.bat（默认装到 %LOCALAPPDATA%\ant_ui）；'
    Write-Log '  3. 目标机不需要装 Qt / MinGW。'
}

Wait-Exit
if ($packIncomplete) { exit 2 }
exit 0
