#Requires -Version 5.1
# ============================================================================
# 源码清单 / 路径 / 产物的静态校验器
#
# 为什么需要它：本项目的交付机是 Windows + Qt 5.12.8 MinGW，可能没有安装
# CMake。CMake 分支无法在那种机器上 configure，因此用本脚本静态核对
# 「构建清单里写的每个路径都真实存在」「源码树里没有构建产物残留」。
# qmake 分支能真正编译，两者互补。
#
# 用法：
#   powershell -ExecutionPolicy Bypass -File scripts\check-sources.ps1
#   powershell -ExecutionPolicy Bypass -File scripts\check-sources.ps1 -Verbose
#
# 退出码：0 = 全部通过；1 = 有失败项（失败项会列出来）
# ============================================================================
[CmdletBinding()]
param(
  [string]$RepoRoot,
  [int]$MaxReport = 40
)

$ErrorActionPreference = 'Stop'
if (-not $RepoRoot) { $RepoRoot = Split-Path -Parent (Split-Path -Parent $MyInvocation.MyCommand.Path) }
$RepoRoot = (Resolve-Path -LiteralPath $RepoRoot).Path
$AntUi = Join-Path $RepoRoot 'src/ant_ui'
if (-not (Test-Path $AntUi)) { $AntUi = Join-Path $RepoRoot 'ant_ui' }   # 兼容迁移前的布局
$Forklift = Join-Path $RepoRoot 'src/forklift_nav_deploy'
if (-not (Test-Path $Forklift)) { $Forklift = Join-Path $RepoRoot 'forklift_nav_deploy' }

$script:fail = 0
$script:pass = 0
$script:warn = New-Object System.Collections.Generic.List[string]

function Ok($msg)   { $script:pass++; if ($Verbose) { Write-Host "  PASS  $msg" -ForegroundColor Green } }
function Bad($msg)  { $script:fail++; Write-Host "  FAIL  $msg" -ForegroundColor Red }
function Warn($msg) { $script:warn.Add($msg); if ($Verbose) { Write-Host "  WARN  $msg" -ForegroundColor Yellow } }
function Section($t) { Write-Host "`n== $t" -ForegroundColor Cyan }

# ---------------------------------------------------------------- 1. 产物残留 --
Section '1. 源码树里的构建产物残留'
$junkNames = 'moc_*.cpp','moc_*.h','moc_predefs.h','qrc_*.cpp','ui_*.h',
             'object_script.*','.qmake.stash','Makefile','Makefile.Release','Makefile.Debug',
             'CMakeCache.txt','cmake_install.cmake','CTestTestfile.cmake','*.o','*.obj',
             '*.exe','*.rsp'
# IDE 本地状态（QtCreator 的 .pro.user）：应被 .gitignore 忽略，但不属于构建产物，只提示
$ideNames  = '*.pro.user','*.pro.user.*'
$junkDirs = '.build','build','build-qmake','build-qmake-check','build-qmake-verify',
            'build-test-qmake','build-v2-check','build-yaml-cpp','Debug','Release','CMakeFiles'
$hits = New-Object System.Collections.Generic.List[string]
foreach ($root in @($RepoRoot)) {
  if (-not (Test-Path $root)) { continue }
  foreach ($n in $junkNames) {
    Get-ChildItem -LiteralPath $root -Recurse -File -Force -Filter $n -ErrorAction SilentlyContinue |
      Where-Object { $_.FullName -notmatch '\\third_party\\' -and $_.FullName -notmatch '\\docs\\' -and $_.FullName -notmatch '\\include\\' } |
      ForEach-Object { $hits.Add($_.FullName.Substring($RepoRoot.Length + 1)) }
  }
  foreach ($n in $ideNames) {
    Get-ChildItem -LiteralPath $root -Recurse -File -Force -Filter $n -ErrorAction SilentlyContinue |
      ForEach-Object { Warn ('IDE 本地状态（已 gitignore）: ' + $_.FullName.Substring($RepoRoot.Length + 1)) }
  }
  foreach ($d in $junkDirs) {
    Get-ChildItem -LiteralPath $root -Recurse -Directory -Force -Filter $d -ErrorAction SilentlyContinue |
      Where-Object { $_.Name -ceq $d } |
      ForEach-Object { $hits.Add($_.FullName.Substring($RepoRoot.Length + 1) + '/') }
  }
}
if ($hits.Count -eq 0) { Ok '无产物残留' } else { $hits | Select-Object -Unique -First $MaxReport | ForEach-Object { Bad "残留产物: $_" } }

# ------------------------------------------------------- 2. 构建清单里的路径 --
Section '2. 构建清单（CMake / qmake / pri / qrc）引用的路径是否存在'
$srcExt = '\.(cpp|h|hpp|c|cmake|qrc|rc|def)$'

function Test-RefPath($pkg, $raw, $origin) {
  $t = $raw.Trim()
  if ($t -match '[*$]') { return }                       # 通配符 / 变量
  if ($t -match '^\.\./') { return }                     # 跨包（forklift_nav_deploy）
  if ($t -match '^(/|[A-Za-z]:)') { return }             # 绝对路径
  $t = $t -replace '^\$\{CMAKE_CURRENT_SOURCE_DIR\}/', '' -replace '^\$\$PWD/', '' -replace '^\./', ''
  $full = Join-Path $pkg $t
  if (Test-Path -LiteralPath $full) { Ok "exists ${origin}: $t" } else { Bad "缺失($origin): $t" }
}

foreach ($pkg in @($AntUi, $Forklift)) {
  if (-not (Test-Path $pkg)) { continue }
  $cm = Join-Path $pkg 'CMakeLists.txt'
  if (Test-Path $cm) {
    # 按行校验：只认「清单条目」——整行（或分号分隔后的一段）就是一个带扩展名的路径。
    # 不用全文正则：CMake 的说明文字里也会出现 "含 include/yaml.h" 这类描述。
    foreach ($line in [IO.File]::ReadAllLines($cm)) {
      $s = $line.Trim()
      if ($s.StartsWith('#')) { continue }
      foreach ($tok in ($s -split ';')) {
        $t2 = $tok.Trim()
        while ($t2.EndsWith(')')) { $t2 = $t2.Substring(0, $t2.Length - 1).Trim() }
        if ($t2 -match '^[\w${}./-]+\.(?:cpp|h|cmake|qrc|rc)$') { Test-RefPath $pkg $t2 'CMakeLists.txt' }
      }
    }
  }
  # .pro 递归扫描：包根与 test/qmake 等子目录都有工程文件。
  # $$PWD 相对该 .pro 所在目录；$$PKG 相对包根（test/qmake 里用这个变量指向包根）。
  foreach ($pro in Get-ChildItem -LiteralPath $pkg -Recurse -File -Filter '*.pro' -ErrorAction SilentlyContinue) {
    $text = [IO.File]::ReadAllText($pro.FullName)
    foreach ($m in [regex]::Matches($text, '\$\$PWD/([^\s\\]*?\.(?:cpp|h|qrc|rc|pri))')) {
      Test-RefPath $pro.DirectoryName $m.Groups[1].Value $pro.Name
    }
    foreach ($m in [regex]::Matches($text, '\$\$PKG/([^\s\\]*?\.(?:cpp|h|qrc|rc|pri))')) {
      Test-RefPath $pkg $m.Groups[1].Value $pro.Name
    }
  }
  $pri = Join-Path $pkg 'ant_ui_tool.pri'
  if (Test-Path $pri) {
    $text = [IO.File]::ReadAllText($pri)
    foreach ($m in [regex]::Matches($text, '\$\$PWD/[^\s\\]*?\.(?:cpp|h)')) {
      Test-RefPath $pkg $m.Value 'ant_ui_tool.pri'
    }
  }
  # qrc 里列的资源
  foreach ($qrc in Get-ChildItem -LiteralPath $pkg -File -Filter '*.qrc' -ErrorAction SilentlyContinue) {
    $text = [IO.File]::ReadAllText($qrc.FullName)
    foreach ($m in [regex]::Matches($text, '<file[^>]*>([^<]+)</file>')) {
      Test-RefPath $pkg $m.Groups[1].Value $qrc.Name
    }
  }
}

# ------------------------------------------------- 3. C++ 头文件引用可解析 --
Section '3. #include "ant_ui/..." 是否能在 include/ 下解析'
$incRoot = Join-Path $AntUi 'include'
$srcFiles = @()
foreach ($sub in 'src','include','test','shims') {
  $p = Join-Path $AntUi $sub
  if (Test-Path $p) { $srcFiles += Get-ChildItem -LiteralPath $p -Recurse -File -Include *.cpp,*.h -ErrorAction SilentlyContinue }
}
$missing = New-Object System.Collections.Generic.List[string]
foreach ($f in $srcFiles) {
  foreach ($m in [regex]::Matches([IO.File]::ReadAllText($f.FullName), '#include\s+"(ant_ui/[^"]+)"')) {
    $rel = $m.Groups[1].Value
    if (-not (Test-Path -LiteralPath (Join-Path $incRoot $rel))) { $missing.Add("$($f.Name) -> $rel") }
  }
}
if ($missing.Count -eq 0) { Ok '全部可解析' } else { $missing | Select-Object -Unique -First $MaxReport | ForEach-Object { Bad "解析不到: $_" } }

# ------------------------------------------------------ 4. 源文件清单完备性 --
Section '4. src/**/*.cpp 是否都进了 CMake 清单'
$cmText = [IO.File]::ReadAllText((Join-Path $AntUi 'CMakeLists.txt'))
$unlisted = New-Object System.Collections.Generic.List[string]
foreach ($f in Get-ChildItem -LiteralPath (Join-Path $AntUi 'src') -Recurse -File -Filter *.cpp -ErrorAction SilentlyContinue) {
  $rel = $f.FullName.Substring($AntUi.Length + 1).Replace('\', '/')          # 上游片段，仅留档不编译
  if ($rel -match '^(deprecated|tools)/') { continue }
  if (-not $cmText.Contains($rel)) { $unlisted.Add($rel) }
}
if ($unlisted.Count -eq 0) { Ok '全部已列入' } else { $unlisted | ForEach-Object { Bad "未列入 CMake: $_" } }

# ---------------------------------------------------------- 5. 分层依赖报告 --
Section '5. 分层依赖（只报告，不阻断）'
$layerHits = New-Object System.Collections.Generic.List[string]
$pairs = @(@('src/protocol', 'ant_ui/(view|ui)/'), @('src/view', 'ant_ui/ui/'))
foreach ($pair in $pairs) {
  $dir = Join-Path $AntUi $pair[0]
  if (-not (Test-Path $dir)) { continue }
  Get-ChildItem -LiteralPath $dir -Recurse -File -Include *.cpp,*.h -ErrorAction SilentlyContinue | ForEach-Object {
    $t = [IO.File]::ReadAllText($_.FullName)
    if ($t -match $pair[1]) { $layerHits.Add("$($pair[0]) -> $($pair[1])  $($_.Name)") }
  }
}
if ($layerHits.Count -eq 0) { Ok '无越层引用' } else { $layerHits | Sort-Object -Unique | ForEach-Object { Warn "越层: $_" } }

# --------------------------------------- 6. 仓库外绝对路径 --
# 交付物必须"在外不做依赖"：构建清单、qrc/rc 资源和 #include 里出现
# C:\ / D:\ / UNC 路径，说明依赖了仓库外的目录，换机器/换检出即失败。
Section '6. 构建/资源清单与 #include 不引用仓库外绝对路径'
$absHits = New-Object System.Collections.Generic.List[string]
$drivePattern = '(?<![A-Za-z0-9_.-])[A-Za-z]:[\\/]'
$uncPattern = '\\\\[A-Za-z0-9_.-]+\\'
$manifestFiles = @()
foreach ($pkg in @($AntUi, $Forklift)) {
  if (-not (Test-Path $pkg)) { continue }
  # 只查构建/资源清单本身；不扫 Makefile、*.pro.user、*.bat 等生成物或工具链默认值。
  $cmake = Join-Path $pkg 'CMakeLists.txt'
  if (Test-Path -LiteralPath $cmake) { $manifestFiles += Get-Item -LiteralPath $cmake }
  foreach ($pattern in @('*.pro', '*.pri', '*.qrc', '*.rc')) {
    $manifestFiles += Get-ChildItem -LiteralPath $pkg -Recurse -File -Filter $pattern -ErrorAction SilentlyContinue
  }
}
foreach ($f in $manifestFiles) {
  $rel = $f.FullName.Substring($RepoRoot.Length + 1)
  $lineNo = 0
  foreach ($line in [IO.File]::ReadAllLines($f.FullName)) {
    $lineNo++
    $s = $line.Trim()
    if ($s -eq '' -or $s.StartsWith('#') -or $s.StartsWith('//') -or $s.StartsWith(';')) { continue }
    # qmake 的 $$escape_expand(\\n\\t) 不是 UNC 路径；先去掉这些转义再匹配。
    $absLine = $s -replace '\\\\[nrt]', ''
    if ($absLine -match $drivePattern -or $absLine -match $uncPattern) {
      $absHits.Add("$rel`:$lineNo -> $s")
    }
  }
}
foreach ($f in $srcFiles) {
  $rel = $f.FullName.Substring($RepoRoot.Length + 1)
  $lineNo = 0
  foreach ($line in [IO.File]::ReadAllLines($f.FullName)) {
    $lineNo++
    if ($line -match '^\s*#\s*include\s*[<"]\s*(?:[A-Za-z]:[\\/]|\\\\)') {
      $absHits.Add("$rel`:$lineNo -> $($line.Trim())")
    }
  }
}
if ($absHits.Count -eq 0) {
  Ok '全部为本仓相对路径'
} else {
  $absHits | Select-Object -Unique -First $MaxReport | ForEach-Object { Bad "仓库外绝对路径: $_" }
}

# ---------------------------------------------------------- 7. Markdown 链接 --
Section '7. Markdown 相对链接'
$mdbroken = New-Object System.Collections.Generic.List[string]
foreach ($md in Get-ChildItem -LiteralPath $RepoRoot -Recurse -File -Filter *.md -ErrorAction SilentlyContinue) {
  if ($md.FullName -match '\\third_party\\|\\schema\\') { continue }
  $text = [IO.File]::ReadAllText($md.FullName)
  foreach ($m in [regex]::Matches($text, '\]\(([^)]+)\)')) {
    $t = $m.Groups[1].Value.Trim()
    if ($t -match '^(#|https?://|mailto:|/)') { continue }
    $t = ($t -split '#')[0]
    if (-not $t) { continue }
    $t = [Uri]::UnescapeDataString($t)
    $target = Join-Path $md.DirectoryName $t
    if (-not (Test-Path -LiteralPath $target)) { $mdbroken.Add("$($md.FullName.Substring($RepoRoot.Length + 1)) -> $t") }
  }
}
if ($mdbroken.Count -eq 0) { Ok '无断链' } else { $mdbroken | Select-Object -First $MaxReport | ForEach-Object { Bad "断链: $_" } }

# ------------------------------------------------------------------ 汇总 --
Write-Host "`n== 汇总" -ForegroundColor Cyan
Write-Host ("  PASS {0}" -f $script:pass) -ForegroundColor Green
Write-Host ("  FAIL {0}" -f $script:fail) -ForegroundColor $(if ($script:fail) { 'Red' } else { 'Green' })
Write-Host ("  WARN {0}（分层报告，不阻断）" -f $script:warn.Count) -ForegroundColor Yellow
if ($script:warn.Count -gt 0 -and -not $Verbose) {
  $script:warn | Sort-Object -Unique | Select-Object -First 10 | ForEach-Object { Write-Host "    warn  $_" -ForegroundColor Yellow }
}
exit $(if ($script:fail -gt 0) { 1 } else { 0 })
