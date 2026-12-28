param(
  [switch]$Rebuild,
  [switch]$NoRun
)
# Compile and link ant_ui_tool1_page_test by reusing the qmake-built objects
# (this machine has no CMake). Build artifacts go to a root-level temp folder
# because the sandbox token cannot write inside the old build directories.
$ErrorActionPreference = 'Stop'

$root = 'D:\02\ANT\ANT\ant_ui'
$build = Join-Path $root 'build-qmake-verify'
$testdir = 'D:\02\ANT\ANT\tool1-test-build'
New-Item -ItemType Directory -Force -Path $testdir | Out-Null
$env:TEMP = $testdir
$env:TMP = $testdir

$qt = 'D:\Qt5\Qt5.12.8\5.12.8\mingw73_64'
$mingw = 'D:\Qt5\Qt5.12.8\Tools\mingw730_64'
$hpsocketBin = Join-Path $root 'third_party\hp-socket\bin'
$env:PATH = "$qt\bin;$mingw\bin;$hpsocketBin;$env:PATH"
$gxx = Join-Path $mingw 'bin\g++.exe'
$gtest = 'D:\02\ANT\ANT\.build\gtest15-install'

$common = @(
  '-fno-keep-inline-dllexport', '-finput-charset=UTF-8', '-fexec-charset=UTF-8', '-Wa,-mbig-obj',
  '-O2', '-std=gnu++1z', '-fexceptions', '-mthreads',
  '-DWIN32', '-DMINGW_HAS_SECURE_API=1', '-DNOMINMAX', '-DWIN32_LEAN_AND_MEAN', '-DQT_NO_DEBUG',
  '-DQT_WIDGETS_LIB', '-DQT_GUI_LIB', '-DQT_NETWORK_LIB', '-DQT_CORE_LIB',
  '-I..\..\ant_ui', '-I.', '-I..\include', '-I..\tool_shim_win', '-I..\tool_shim', '-I..\compat',
  '-I..\..\forklift_nav_deploy\include', '-I..\third_party\hp-socket\include',
  '-I..\third_party\yaml-cpp\include', '-I..\third_party\libyaml\include',
  "-I$qt\include", "-I$qt\include\QtWidgets", "-I$qt\include\QtGui",
  "-I$qt\include\QtNetwork", "-I$qt\include\QtCore",
  '-Irelease', "-I$qt\mkspecs\win32-g++",
  "-I$(Join-Path $gtest 'include')"
)

$testObj = Join-Path $testdir 'tool1_debug_page_test.o'
$pageObj = Join-Path $testdir 'tool1_debug_page_under_test.o'
$exe = Join-Path $testdir 'tool1_debug_page_test.exe'

Push-Location $build
try {
  if ($Rebuild -or -not (Test-Path $testObj)) {
    Write-Output '=== compile tool1_debug_page_test.cpp'
    & $gxx @common -c (Join-Path $root 'test\tool1_debug_page_test.cpp') -o $testObj
    if ($LASTEXITCODE -ne 0) { throw 'compile test failed' }
  }
  if ($Rebuild -or -not (Test-Path $pageObj)) {
    Write-Output '=== compile tool1_debug_page.cpp'
    & $gxx @common -c (Join-Path $root 'src\ui\tool1_debug_page.cpp') -o $pageObj
    if ($LASTEXITCODE -ne 0) { throw 'compile page failed' }
  }

  $objects = Get-Content (Join-Path $build 'object_script.ant_ui.Release') |
    Where-Object { $_ -and ($_ -ne 'release/main.o') -and ($_ -ne 'release/tool1_debug_page.o') } |
    ForEach-Object { Join-Path $build $_ }

  $libs = @(
    (Join-Path $root 'third_party\hp-socket\lib\HPSocket4C.lib'),
    (Join-Path $root 'third_party\yaml-cpp\lib\libyaml-cpp.a'),
    (Join-Path $root 'third_party\libyaml\lib\libyaml.a'),
    '-lws2_32', '-lole32', '-loleaut32', '-luuid', '-limm32', '-lwinmm', '-lversion',
    "$qt\lib\libQt5Widgets.a", "$qt\lib\libQt5Gui.a",
    "$qt\lib\libQt5Network.a", "$qt\lib\libQt5Core.a",
    (Join-Path $build 'release\ant_ui_res.o'),
    '-lshell32',
    (Join-Path $gtest 'lib\libgtest.a')
  )

  Write-Output "=== link $exe"
  & $gxx '-static-libgcc' '-static-libstdc++' '-mthreads' '-o' $exe $testObj $pageObj @objects @libs
  if ($LASTEXITCODE -ne 0) { throw 'link failed' }

  if (-not $NoRun) {
    Write-Output "=== run $exe"
    $env:QT_QPA_PLATFORM = 'offscreen'
    & $exe
    if ($LASTEXITCODE -ne 0) { throw "test failed (exit $LASTEXITCODE)" }
  }
}
finally {
  Pop-Location
}
