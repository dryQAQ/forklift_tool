# QtCreator 构建与运行（Windows 10/11 x64）

本文是**源码本机构建**入口：把源码包拷到 Windows 机器，用 QtCreator + Qt 5.12.8
`mingw73_64` 直接编译运行。

> 两条交付路径不要混：
> - **源码本机构建**（本文）：现场要改代码 / 要调试时用。
> - **运行时发布包**（[Windows部署与验收.md](./Windows部署与验收.md)）：只需部署运行、
>   不需要编译时用，由 Linux 交叉编译产出 zip。

---

## 1. 目标平台与工具

| 项 | 取值 |
|---|---|
| 操作系统 | **Windows 10 x64 / Windows 11 x64** |
| 架构 | **x86_64**（只在 64 位下构建；不提供 32 位，不支持 Win7/8） |
| Qt | **5.12.8**，组件 `mingw73_64`（安装器里显示 `Desktop Qt 5.12.8 MinGW 64-bit`） |
| 编译器 | Qt 自带的 **MinGW 7.3.0 64-bit**（安装器 `Tools/MinGW 7.3.0 64-bit`） |
| 构建工具 | QtCreator（CMake ≥ 3.5 或 qmake 均可）、`cmake.exe`（方式 A 需要） |

安装 Qt 时至少要勾选：

- `Qt 5.12.8` → `MinGW 7.3.0 64-bit`
- `Developer and Designer Tools` → `MinGW 7.3.0 64-bit`、`CMake`
- QtCreator 本体

---

## 2. 源码包结构

解压后是两个**兄弟目录**（不要把 `forklift_nav_deploy` 挪走）：

```
ant_ui-win-src-<版本>\
├── README-Windows-Build.md
├── ant_ui\                     ← 打开这里的 CMakeLists.txt 或 ant_ui.pro
│   ├── CMakeLists.txt
│   ├── ant_ui.pro              ← qmake 工程
│   ├── ant_ui_tool.pri         ← 自动生成，勿手改
│   ├── build_win_cmake.bat
│   ├── build_win_qmake.bat
│   ├── third_party\            ← HP-Socket + yaml-cpp + libyaml（x64）+ pcd2grid 源码（GPL-2.0）
│   ├── compat\                 ← ROS/`sys/file.h` 的最小替身
│   ├── tool_shim\              ← rviz / PCL 替身（画布、点云控制器）
│   ├── tool_shim_win\          ← Windows 专用桩（音频试听、部署检查）
│   ├── include\  src\  test\  tools\  docs\
└── forklift_nav_deploy\        ← 部署工具源码（编译进「部署工具」页，不改一行）
```

路径建议**纯 ASCII 且不带空格**（`D:\work\ant_ui-win-src`）。MinGW 对中文/空格路径
的历史问题较多，出问题时先把工程挪到 `D:\work` 再试。

---

## 3. 方式 A：QtCreator 打开 CMakeLists.txt（推荐）

1. QtCreator → **文件 → 打开文件或项目** → 选 `ant_ui\CMakeLists.txt`。
2. 在 Kit 列表里选 **Desktop Qt 5.12.8 MinGW 64-bit**（没有就先在
   `工具 → 选项 → Kits` 里新建，编译器选 MinGW 7.3 64-bit）。
3. 配置页的构建目录建议 `D:\work\build-ant_ui-Desktop_Qt_5_12_8_MinGW_64_bit-Release`。
4. 点击 **Configure Project**，等待配置完成。
5. **构建 → 构建项目**（`Ctrl+B`）。产物在
   `<构建目录>\ant_ui.exe`。

CMake 会自动使用 `third_party/` 里的依赖，不需要再配路径。想确认识别情况，
看 QtCreator 的 **General Messages**，应有：

```
-- HP-Socket: .../third_party/hp-socket/lib/HPSocket4C.lib  [hpsocket4c (C API)]
-- Windows：已剔除 POSIX 专属源文件：mp3_file_io / signal_audio_web_* / signal_deployment_check
-- yaml-cpp: .../third_party/yaml-cpp/lib/libyaml-cpp.a
-- libyaml: .../third_party/libyaml/lib/libyaml.a
-- 部署工具页面: 工具编辑器原码（json_editor_page.cpp）
```

### 运行

QtCreator 的 **运行** 默认能直接起来（它会把 Qt 的 `bin` 放进 PATH）。
命令行运行需要满足其一：

- 用 QtCreator 的 **Projects → Run → Environment** 保证 PATH 含 `%QTDIR%\bin`；
- 或先 `windeployqt`（见 §6）。

协议自检（不开窗口）：

```bat
cd /d <构建目录>
ant_ui.exe --selftest
rem 期望输出：server received ... -> OK
```

`ant_ui.exe` 是 GUI 子系统程序，从 cmd 直接跑时它会自己 `AttachConsole`；
如果没看到输出，用 `start "" /wait ant_ui.exe --selftest`。

---

## 4. 方式 B：QtCreator 打开 ant_ui.pro

1. 打开 `ant_ui\ant_ui.pro`，Kit 同样选 **Desktop Qt 5.12.8 MinGW 64-bit**。
2. 构建即可。qmake 工程与 CMake 工程**编译同一批源文件**：
   - 自有源码用 `$$files()` 收集；
   - 工具可移植层用 `ant_ui_tool.pri`（由 `tools/gen_qmake_pri.py` 从
     `cmake/ToolSources.cmake` 生成）。
3. 产物在构建目录的 `release\ant_ui.exe`（`debug_and_release` 布局）。

> 只在你**改过工具源码清单**后才需要重新生成 `.pri`：
> `python3 tools/gen_qmake_pri.py`。Windows 上没有 Python 时，`.pri` 已在源码包里
> 生成好，可直接用；新增/删除工具源文件时才需要。

qmake 工程会自动：

- 定义 `ANT_UI_HAVE_TOOL`、`ANT_UI_DEPLOY_PAGE`；
- 剔除 POSIX 实现（`mp3_file_io`、`signal_audio_web_*`、`signal_deployment_check`），
  换成 `tool_shim_win/` 的桩，并定义 `ANT_UI_AUDIO_PREVIEW_UNAVAILABLE`、
  `ANT_UI_DEPLOYMENT_CHECK_UNAVAILABLE`；
- **去掉 `UNICODE`/`_UNICODE`**（见 §7 的 HP-Socket 说明）。

---

## 5. 命令行构建（不打开 QtCreator）

两个脚本都是纯 ASCII、无 BOM，双击或 cmd 里跑都行：

```bat
rem CMake + MinGW Makefiles -> build-win\ant_ui.exe
build_win_cmake.bat
build_win_cmake.bat deploy      rem 额外 windeployqt -> build-win\dist

rem qmake + mingw32-make -> build-qmake\release\ant_ui.exe
build_win_qmake.bat
build_win_qmake.bat deploy
```

脚本会：

1. 校验 `QTDIR`（默认 `C:\Qt\5.12.8\mingw73_64`）与 `MINGWDIR`
   （默认 `C:\Qt\Tools\mingw730_64`）；
2. 校验 `QT_ARCH == x86_64`，不是 64 位就**直接失败**；
3. 编译后用 `objdump` 复核产物是 `pei-x86-64`。

自定义安装位置：

```bat
set QTDIR=D:\Qt\5.12.8\mingw73_64
set MINGWDIR=D:\Qt\Tools\mingw730_64
build_win_cmake.bat
```

---

## 6. 生成可分发目录（windeployqt）

QtCreator 运行时会自己找到 Qt 的 DLL，**拷到别的机器就必须部署**：

```bat
"%QTDIR%\bin\windeployqt.exe" --release --compiler-runtime --no-translations ^
    --dir dist path\to\ant_ui.exe
copy /y ant_ui\third_party\hp-socket\bin\HPSocket4C.dll dist\
```

`--compiler-runtime` 会把 `libstdc++-6.dll`、`libgcc_s_seh-1.dll`、
`libwinpthread-1.dll` 一起带上（Qt 自己的 DLL 也依赖它们，漏了会启动即缺 DLL）。
两个 `.bat` 加 `deploy` 参数时会自动做这一步。

---

## 7. 依赖覆盖与环境变量

默认全部走 `third_party/`。需要换成本机安装的版本时：

| 需求 | CMake（`-D...` 或 QtCreator 的 CMake 变量） | qmake（`qmake VAR=...`） |
|---|---|---|
| HP-Socket 根目录 | `HPSOCKET_ROOT` | `HPSOCKET_ROOT` |
| yaml-cpp 前缀 | `ANT_UI_YAML_CPP_ROOT` | `ANT_UI_YAML_CPP_ROOT` |
| libyaml 前缀 | `ANT_UI_LIBYAML_ROOT` | `ANT_UI_LIBYAML_ROOT` |
| 工具源码根 | `ANT_UI_TOOL_ROOT` | `ANT_UI_TOOL_ROOT` |
| 只要主壳（不要部署工具页） | `-DANT_UI_WITH_TOOL=OFF` | 无（改 `.pro` 中的 `DEFINES`/`SOURCES`） |

例：QtCreator 里 `Projects → Build → CMake → Add Entry`，
`HPSOCKET_ROOT = D:/sdk/hp-socket-win`。

---

## 8. 常见问题

| 现象 | 原因 | 处理 |
|---|---|---|
| 启动弹「缺少 Qt5Core.dll」等 | 没有部署运行库 | 用 QtCreator 运行，或 `windeployqt --compiler-runtime` |
| `could not load the Qt platform plugin "windows"` | 缺 `platforms\qwindows.dll`，或目录被压平 | 保持 `platforms\` 子目录；`windeployqt` 会放对位置 |
| QtCreator 里 Run 立刻报「程序异常结束 / crashed」，退出码 `0xC0000135` | 缺 `HPSocket4C.dll`：它是**加载期导入**（导入表第一条），而 QtCreator 的 Run 环境只有 Qt 和 MinGW 的 `bin`，没有 `third_party\hp-socket\bin` | `ant_ui.pro` 已在链接后自动把 DLL 拷到输出目录；旧构建目录先执行一次 qmake 再链接（或手动把 DLL 拷到 exe 旁边）。`--selftest` 能过、GUI 起不来也是这个原因 |
| 控制台 / Application Output 中文乱码：`鐩戝惉宸插仠姝` 成串 `?` 或 `??δ???????` | 中文 Windows 的 ACP=936，stderr 的读者按 GBK 解码。`toUtf8()` 写出去会显示成 `鐩戝惉…`；`qInfo("%s", qPrintable(x))` 更糟：qPrintable 已是 GBK 字节，printf 风格的 `q*` 又把它当 UTF-8 解码，中文变成**不可逆**的 `?` | 统一用 `toLocal8Bit()` 和流式 API `qInfo().noquote() << QString`；约定写在 `main_window.cpp::appendCommLogSafe` 上方 |
| 启动报缺 `libstdc++-6.dll` / `libgcc_s_seh-1.dll` | 只拷了 Qt5*.dll | 这两个是 **Qt 的依赖**，必须一起部署 |
| 编译报错 `ant_ui 链接的是 HP-Socket ANSI 版...` | 编译期定义了 `UNICODE`，`LPCTSTR` 变成 `wchar_t*` | 去掉 `UNICODE`/`_UNICODE`（`.pro` 已处理；CMake 默认不定义） |
| 运行期 `HP_Server_Start` 失败、`--selftest` 退出码 2 | 同上：宽字符串传给了 ANSI 版 DLL | 同上；换 Unicode 版 SDK 时定义 `ANT_UI_HPSOCKET_UNICODE` |
| `undefined reference to std::__cxx11::basic_stringstream<...>::basic_stringstream()` | `third_party` 里的 `libyaml-cpp.a` 不是用 kit 的 GCC 7.3 编的（例如 GCC 9.x 产物：它调用无参 `basic_stringstream()`，GCC 7.3 的 libstdc++ 只导出 `openmode` 重载） | 跑 `ant_ui\build_win_yaml_cpp.bat` 用 kit 编译器重编该库，再重新构建；详见 `third_party/README.md` |
| `File too big` / 段数超限（大对象） | COFF 段数上限 | 已加 `-Wa,-mbig-obj`；若自己加了编译选项别把它覆盖掉 |
| 中文显示为方块 | 系统缺中文字体 | 安装「微软雅黑」或任意中文字体 |
| 界面全黑但有窗口 | 显卡驱动不支持 OpenGL 3.3 | 更新驱动；或设 `ANT_UI_DISABLE_GL=1` 用 2D 降级 |
| 构建目录里没有「部署工具」页 | `forklift_nav_deploy` 不在兄弟目录 | 恢复目录结构，或 `-DANT_UI_TOOL_ROOT=<路径>` |
| 找不到 `third_party` | 只拷了 `ant_ui` 目录 | 整个源码包一起拷 |
| QtCreator 提示 kit 不是 64 位 | 选了 32 位 kit | 重新选 `Desktop Qt 5.12.8 MinGW 64-bit` |

---

## 9. 与 Linux 交叉编译的关系

同一份源码、同一套业务逻辑，差别只在工具链：

| 项 | Linux 交叉编译（`tools/build_mingw_cross.sh`） | Windows 本机构建（本文） |
|---|---|---|
| 编译器 | `x86_64-w64-mingw32-g++` | Qt 自带 MinGW 7.3 |
| Qt | `~/QtWin/5.12.8/mingw73_64` | `C:\Qt\5.12.8\mingw73_64` |
| POSIX 源剔除 / 桩 | 同一条件（`WIN32`） | 同 |
| 依赖 | `~/sdk/*` 或 `third_party/` | `third_party/` |
| 产物 | `build-mingw/dist/` | `build-win*/`、`windeployqt` 输出 |

Windows 本机路径不需要 `moc/uic/rcc` 替换（Qt 的就是 Windows 程序），
这也是 CMake 里 `CMAKE_CROSSCOMPILING AND NOT CMAKE_HOST_WIN32` 分支只对交叉编译生效的原因。
